/* t_txxf.c -- the transform of operations on text (src/text/txxf.c) and the bare
 * form of a shared document. */
#include "tx_int.h"
#include "gusos.h"
#include "guscore.h"
#include "docxf.h"
#include "gtest.h"
#include <stdlib.h>

#ifdef GUS_HOST
#define PAIRS 100000L
#else
#define PAIRS 300L
#endif

static u8 op_a[TX_OP_MAX], op_b[TX_OP_MAX], full[TX_OP_MAX], bare[TX_OP_MAX];

/* ================= operations as text =================
 * Words with a blank between them, numbers in decimal and after "/" in hex:
 *   =N retain   -N delete   +TEXT/ATTR insert ("|" is a paragraph mark)
 *   *N/MASK/VALUE characters   #N/MASK/VALUE marks   %KEY/VALUE property
 *   @ID/FROM/TO anchor   &ID/FROM/TO/FLAGS comment   &ID removes it */

static u32 word_num(const char **s, int base)
{
    u32 v = 0;
    int c;

    for (;; (*s)++) {
        c = (u8)**s;
        if (gus_isdigit((u8)c))
            c -= '0';
        else if (base == 16 && c >= 'a' && c <= 'f')
            c -= 'a' - 10;
        else
            break;
        v = v * (u32)base + (u32)c;
    }
    if (**s == '/')
        (*s)++;
    return v;
}

static u16 cmt(u8 *buf, u16 len, u16 cap, u16 id, u32 from, u32 to, u8 flags,
               u16 parent, const char *text)
{
    TxComment c;

    memset(&c, 0, sizeof c);
    c.id = id;
    c.from = from;
    c.to = to;
    c.flags = flags;
    c.parent = parent;
    c.time = 7;
    c.author = "ann";
    c.text = text;
    return tx_op_add_cmt(buf, len, cap, &c);
}

static u16 put_prop(u8 *buf, u16 len, u16 cap, const char *key,
                    const char *value)
{
    u16 n = tx_op_prop(full, sizeof full, key, value);

    if (n > (u16)(cap - len))
        return 0;
    memcpy(buf + len, full, n);
    return (u16)(len + n);
}

static u16 parse(const char *s, u8 *buf)
{
    char word[64], key[16];
    u16 len = 0, n, k, m;
    u32 a, b;
    const char *p;
    u8 what;

    while (*s != '\0') {
        what = (u8)*s++;
        p = s;
        if (what == '+') {
            for (n = 0; *s != '/' && *s != ' ' && *s != '\0'; s++)
                word[n++] = (char)(*s == '|' ? '\n' : *s);
            a = *s == '/' ? (s++, word_num(&s, 16)) : 0;
            len = tx_op_add_insert(buf, len, TX_OP_MAX, (const u8 *)word, n,
                                   (u16)a);
        } else if (what == '%') {
            for (n = 0; *s != '/'; s++)
                key[n++] = *s;
            key[n] = '\0';
            for (n = 0, s++; *s != ' ' && *s != '\0'; s++)
                word[n++] = *s;
            word[n] = '\0';
            len = put_prop(buf, len, TX_OP_MAX, key, word);
        } else {
            a = word_num(&s, 10);
            if (what == '=') {
                len = tx_op_add_retain(buf, len, TX_OP_MAX, a);
            } else if (what == '-') {
                len = tx_op_add_delete(buf, len, TX_OP_MAX, a);
            } else if (what == '*' || what == '#') {
                k = (u16)word_num(&s, 16);
                m = (u16)word_num(&s, 16);
                len = what == '*' ? tx_op_add_attr(buf, len, TX_OP_MAX, a, k, m)
                                  : tx_op_add_pattr(buf, len, TX_OP_MAX, a, k, m);
            } else if (what == '&' && (p[1] == ' ' || p[1] == '\0')) {
                len = cmt(buf, len, TX_OP_MAX, (u16)a, 0, 0, 0, 0, NULL);
            } else {
                b = word_num(&s, 10);
                k = (u16)word_num(&s, 10);
                len = what == '@'
                    ? tx_op_add_anchor(buf, len, TX_OP_MAX, (u16)a, b, k)
                    : cmt(buf, len, TX_OP_MAX, (u16)a, b, k,
                          (u8)word_num(&s, 16), 0, "t");
            }
        }
        CHECK(len > 0);
        while (*s == ' ')
            s++;
    }
    return len;
}

/* Appends op in words, behind "; " if something is there. */
static void spell(char *out, const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    TxCmt m;
    const u8 *a, *t;
    u16 na, nt, i;
    const char *const start = out;
    int rc;

    out += strlen(out);
    if (out > start)
        *out++ = ';';
    *out = '\0';
    s.p = op;
    s.end = op + n;
    while ((rc = tx_comp_next(&s, &c)) > 0) {
        if (out > start)
            *out++ = ' ';
        switch (c.tag) {
        case TXO_RETAIN:
            sprintf(out, "=%ld", (long)c.n);
            break;
        case TXO_DELETE:
            sprintf(out, "-%ld", (long)c.n);
            break;
        case TXO_INSERT:
            *out++ = '+';
            for (i = 0; i < c.size; i++)
                *out++ = (char)(c.data[i] == '\n' ? '|' : c.data[i]);
            *out = '\0';
            if (c.attr != 0)
                sprintf(out, "/%x", (unsigned)c.attr);
            break;
        case TXO_ATTR:
        case TXO_PATTR:
            sprintf(out, "%c%ld/%x/%x", c.tag == TXO_ATTR ? '*' : '#',
                    (long)c.n, (unsigned)c.mask, (unsigned)c.value);
            break;
        case TXO_PROP:
            sprintf(out, "%%%.*s/%.*s", (int)c.klen, (const char *)c.key,
                    (int)c.size, (const char *)c.data);
            break;
        case TXO_ANCHOR:
            sprintf(out, "@%u/%ld/%ld", (unsigned)c.attr, (long)c.at[0],
                    (long)c.at[1]);
            break;
        case TXO_CMT:
            if (c.size == 0) {
                sprintf(out, "&%u", (unsigned)c.attr);
                break;
            }
            CHECK(tx_cmt_decode(c.data, c.size, &m, &a, &na, &t, &nt));
            sprintf(out, "&%u/%ld/%ld/%x", (unsigned)c.attr, (long)m.from,
                    (long)m.to, (unsigned)m.flags);
            break;
        default:
            strcpy(out, "?");
        }
        out += strlen(out);
    }
    CHECK_EQ(rc, 0);
}

/* ================= calling it ================= */

static DocOps res[2];           /* what came out */
static u32 work_mem[(2 * TX_OP_MAX + 8) / 4];
static char lost[200];          /* what note was told */
static int ins_id;              /* kind_of: this one is a suggested insertion */
static const TxDoc *kinds;      /* or those of this document */
static int emit_rc;

#define IDS 8
/* What the comment with a number is, for good. 7 answers 1. */
static const u8 kind[IDS + 1] = {
    0, 0, 0, TXC_INS, TXC_INS, TXC_DEL, TXC_FMT, 0, TXC_INS
};

static int emit(void *ctx, int side, const u8 *op, u16 n, u8 flags)
{
    (void)ctx;
    CHECK(n > 0);
    CHECK_EQ(tx_op_validate(op, n, 0), GE_OK);
    CHECK_EQ(doc_ops_add(&res[side], op, n, flags), GE_OK);
    return emit_rc;
}

static void note(void *ctx, int what, int loser, const u8 *key, u16 klen,
                 const u8 *value, u16 vlen)
{
    (void)ctx;
    sprintf(lost + strlen(lost), "%d %d %.*s=%.*s;", what, loser, (int)klen,
            (const char *)key, (int)vlen, (const char *)value);
}

static int kind_of(void *ctx, u16 id)
{
    TxComment c;

    (void)ctx;
    if (kinds != NULL)
        return tx_cmt_get(kinds, tx_cmt_find(kinds, id), &c) == GE_OK
            ? (int)c.flags : -1;
    return id == ins_id ? TXC_INS : -1;
}

/* room 0: what doc_xf_lists() would give. */
static int transform(const u8 *a, u16 an, u8 af, const u8 *b, u16 bn, u8 bf,
                     u16 room)
{
    DocXf x;
    u32 want = 2 * ((u32)an + bn) + 512;
    u8 *w = (u8 *)work_mem;
    int rc;

    doc_ops_free(&res[0]);
    doc_ops_free(&res[1]);
    memset(&x, 0, sizeof x);
    x.emit = emit;
    x.note = note;
    x.kind_of = kind_of;
    x.room = room != 0 ? room : (u16)GUS_MIN(want, 2UL * DOC_OP_MAX);
    x.work = w;
    lost[0] = '\0';
    w[x.room] = 0xA5;
    rc = tx_op_transform(a, an, af, b, bn, bf, &x);
    CHECK_EQ(w[x.room], 0xA5);
    return rc;
}

static const char *spelled(int side)
{
    static char buf[2][400];
    const u8 *p, *op;
    u16 off = 0, n;
    u8 flags;

    buf[side][0] = '\0';
    if (res[side].len == 0)
        return "";
    p = (const u8 *)mem_lock(res[side].h);
    while (off < res[side].len &&
           (off = doc_ops_at(p, res[side].len, off, &op, &n, &flags)) != 0)
        spell(buf[side], op, n);
    mem_unlock(res[side].h);
    return buf[side];
}

static void xf(const char *a, const char *b, const char *a2, const char *b2)
{
    u16 an = parse(a, op_a), bn = parse(b, op_b);

    CHECK_EQ(transform(op_a, an, 0, op_b, bn, 0, 0), GE_OK);
    CHECK_STR(spelled(0), a2);
    CHECK_STR(spelled(1), b2);
}

/* ================= the table of 1.5.2 ================= */

static void test_table(void)
{
    /* Insertion against all */
    xf("=3 +ab", "=3 +xyz", "=3 +ab", "=5 +xyz");
    xf("=3 +xyz", "=3 +ab", "=3 +xyz", "=6 +ab");
    xf("=3 +ab", "=4 +x", "=3 +ab", "=6 +x");
    xf("=5 +ab", "=3 +x", "=6 +ab", "=3 +x");
    xf("=3 +ab", "=1 -5", "=1 +ab", "=1 -2 =2 -3");
    xf("=3 +ab/1", "=1 *5/2/2", "=3 +ab/1", "=1 *2/2/2 =2 *3/2/2");
    xf("=3 +|/5", "=1 #5/ff/2", "=3 +|/5", "=1 #2/ff/2 =1 #3/ff/2");
    xf("=3 +ab", "=9", "=3 +ab", "");
    /* Deletion */
    xf("=1 -5", "=3 +ab", "=1 -2 =2 -3", "=1 +ab");
    xf("=1 -5", "=1 +ab", "=3 -5", "=1 +ab");
    xf("=1 -5", "=6 +ab", "=1 -5", "=1 +ab");
    xf("=2 -4", "=4 -5", "=2 -2", "=2 -3");
    xf("=2 -4", "=2 -4", "", "");
    xf("=2 -4", "=3 -1", "=2 -3", "");
    xf("=2 -4", "=4 *5/3/1", "=2 -4", "=2 *3/3/1");
    xf("=2 -4", "=4 #5/ff/1", "=2 -4", "=2 #3/ff/1");
    xf("=2 -4", "=9 +x", "=2 -4", "=5 +x");
    /* Characters' attributes: the later wins the bits that both set */
    xf("=1 *5/2/2", "=3 +ab/1", "=1 *2/2/2 =2 *3/2/2", "=3 +ab/1");
    xf("=4 *5/3/1", "=2 -4", "=2 *3/3/1", "=2 -4");
    xf("=1 *4/3/3", "=3 *4/1/0", "=1 *2/3/3 *2/2/2", "=3 *4/1/0");
    xf("=1 *4/1/1", "=1 *4/1/0", "", "=1 *4/1/0");
    xf("=1 *4/1/1", "=1 *4/2/2", "=1 *4/1/1", "=1 *4/2/2");
    xf("*9/3/3", "#9/c00/400", "*9/3/3", "#9/c00/400");
    xf("=1 *2/1/1", "=7", "=1 *2/1/1", "");
    /* Paragraphs: a style is won as one */
    xf("=1 #5/ff/2", "=3 +|/5", "=1 #2/ff/2 =1 #3/ff/2", "=3 +|/5");
    xf("=4 #5/ff/1", "=2 -4", "=2 #3/ff/1", "=2 -4");
    xf("#9/c00/c00", "*9/c00/400", "#9/c00/c00", "*9/c00/400");
    xf("#9/4ff/402", "#9/ff/1", "#9/400/400", "#9/ff/1");
    xf("#9/ff/2", "#4/300/100", "#9/ff/2", "#4/300/100");
    /* Retaining */
    xf("=4", "=2 -4", "", "=2 -4");
    xf("", "=2 -4", "", "=2 -4");
    /* Several places, and what belongs together is written as one. */
    xf("=1 -1 =1 -1 +q", "=2 +x =2 +y", "=1 -1 =2 -1 +q", "=1 +x =2 +y");
    xf("=1 -1 =2 -1", "=2 -2", "=1 -2", "=1 -2");
    xf("*2/1/1 =2 *2/1/1", "=2 -2", "*4/1/1", "=2 -2");
    /* The tie that is none: what joins a suggestion stands at it. */
    xf("=3 +ab", "=3 +xyz/80", "=6 +ab", "=3 +xyz/80");
    xf("=3 +ab/80", "=3 +xyz", "=3 +ab/80", "=5 +xyz");
    xf("=3 +ab/80", "=3 +xyz/80", "=3 +ab/80", "=5 +xyz/80");
    xf("=3 +|", "=3 +|/1000", "=4 +|", "=3 +|/1000");
}

/* Flags go along; errors come back. */
static void test_calls(void)
{
    const u8 *op;
    u16 an, bn, n, off;
    u8 flags;

    an = parse("=3 +ab", op_a);
    bn = parse("=1 -1", op_b);
    CHECK_EQ(transform(op_a, an, DOC_JOIN, op_b, bn, DOC_DERIVED, 0), GE_OK);
    CHECK_EQ(res[0].n, 1);
    (void)doc_ops_at((const u8 *)mem_lock(res[0].h), res[0].len, 0, &op, &n,
                     &flags);
    CHECK_EQ(flags, DOC_JOIN);
    mem_unlock(res[0].h);
    (void)doc_ops_at((const u8 *)mem_lock(res[1].h), res[1].len, 0, &op, &n,
                     &flags);
    CHECK_EQ(flags, DOC_DERIVED);
    mem_unlock(res[1].h);

    emit_rc = GE_NOMEM;
    CHECK_EQ(transform(op_a, an, 0, op_b, bn, 0, 0), GE_NOMEM);
    emit_rc = GE_OK;
    CHECK_EQ(transform(op_a, (u16)(an - 1), 0, op_b, bn, 0, 0), GE_FORMAT);
    CHECK_EQ(transform(op_b, bn, 0, op_a, (u16)(an - 1), 0, 0), GE_FORMAT);
    op_b[bn - 2] = TXO_DELETE_F;
    CHECK_EQ(transform(op_a, an, 0, op_b, bn, 0, 0), GE_FORMAT);
    bn = parse("=1 -1", op_b);
    CHECK_EQ(transform(op_a, an, 0, op_b, bn, 0, 8), GE_TOOBIG);
    /* Cut into small pieces: each begins at the front again. */
    an = parse("=200 *3/1/1 *3/2/2 *3/3/3 *3/1/1", op_a);
    CHECK_EQ(transform(op_a, an, 0, op_b, bn, 0, 30), GE_OK);
    CHECK_STR(spelled(0), "=199 *3/1/1 *3/2/2 *3/3/3; =208 *3/1/1");
    off = 0;
    op = (const u8 *)mem_lock(res[0].h);
    off = doc_ops_at(op, res[0].len, off, &op, &n, &flags);
    CHECK_EQ(flags, 0);
    mem_unlock(res[0].h);
    op = (const u8 *)mem_lock(res[0].h);
    (void)doc_ops_at(op, res[0].len, off, &op, &n, &flags);
    CHECK_EQ(flags, DOC_JOIN);
    mem_unlock(res[0].h);
}

/* ================= random documents and operations ================= */

static u32 seed = 1;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)((seed >> 16) & 0x7FFF) % n);
}

static const char *const keys[3] = { "title", "lang", "page" };

static u32 end_of(u16 id, u32 len)
{
    return (kind[id] & TXC_FMT) ? len : len - 1;
}

static u16 random_cmt(u8 *buf, u16 len, u16 cap, u16 id, u32 text)
{
    static const char *const say[3] = { "", "yes", "no\nbut" };
    u32 from = rnd((u16)(end_of(id, text) + 1));
    u32 to = from + rnd((u16)(end_of(id, text) - from + 1));

    return cmt(buf, len, cap, id, from, to,
               (u8)(kind[id] | (kind[id] == 0 && rnd(4) == 0 ? TXC_DONE : 0)),
               id == 7 ? 1 : 0, say[rnd(3)]);
}

static const u16 attrs[6] = { 0, 1, 3, TXA_SUG_INS, TXA_SUG_INS, TXA_SUG_DEL };
static const u16 pattrs[6] = {
    0, 3, TXS_USER, TXP_SUG_INS, TXP_SUG_INS | 1, TXP_BREAK
};

static u16 random_insert(u8 *buf, u16 len, u16 cap)
{
    u8 t[4];
    u16 n = (u16)(1 + rnd(3)), i;

    if (rnd(4) == 0)
        return tx_op_add_insert(buf, len, cap, (const u8 *)"\n", 1,
                                pattrs[rnd(6)]);
    for (i = 0; i < n; i++)
        t[i] = (u8)('a' + rnd(26));
    return tx_op_add_insert(buf, len, cap, t, n, attrs[rnd(6)]);
}

static int what;                /* 0: text only */

/* Two documents that are alike. */
static void random_docs(TxDoc *d[2])
{
    u16 n = 0, i, k = rnd(5);
    u32 len;

    for (i = 0; i < k; i++)
        n = random_insert(op_a, n, sizeof op_a);
    for (i = 0; i < 2; i++) {
        CHECK_EQ(tx_doc_new(&d[i]), GE_OK);
        CHECK_EQ(tx_style_id(d[i], "mine", 1), TXS_USER);
        tx_doc_share(d[i], 1);
        if (n > 0)
            CHECK_EQ(tx_op_apply(d[i], op_a, n), GE_OK);
    }
    if (!what)
        return;
    len = tx_len(d[0]->text);
    for (i = 1, n = 0; i <= IDS; i++)
        if (rnd(3) != 0)
            n = random_cmt(op_a, n, sizeof op_a, i, len);
    for (i = 0; i < 3; i++)
        if (rnd(2))
            n = put_prop(op_a, n, sizeof op_a, keys[i], "old");
    for (i = 0; n > 0 && i < 2; i++)
        CHECK_EQ(tx_op_apply(d[i], op_a, n), GE_OK);
}

/* A place, most often one where a range ends. */
static u32 random_place(const TxDoc *d, u32 from)
{
    const u32 len = tx_len(d->text);
    TxComment c;
    u32 pos;

    if (tx_cmt_count(d) > 0 && rnd(3) != 0) {
        CHECK_EQ(tx_cmt_get(d, (int)rnd((u16)tx_cmt_count(d)), &c), GE_OK);
        pos = rnd(2) ? c.from : c.to;
        if (pos >= from && pos < len)
            return pos;
    }
    return from + rnd((u16)GUS_MIN(len - from, 5));
}

/* An operation that could have been made on d, in its bare form. */
static u16 random_op(const TxDoc *d, u8 *out)
{
    static u8 buf[2000];
    const u32 len = tx_len(d->text);
    u32 pos = 0, at, now;
    u16 n = 0, k, m, id;
    int sites = rnd(6) == 0 && what ? 0 : 1 + rnd(3) * rnd(2);

    for (; sites > 0 && pos < len; sites--) {
        at = random_place(d, pos);
        if (at > pos)
            n = tx_op_add_retain(buf, n, sizeof buf, at - pos);
        pos = at;
        k = rnd(10);
        m = (u16)(len - pos);
        if (k < 4) {
            n = random_insert(buf, n, sizeof buf);
            if (rnd(4) == 0)
                n = random_insert(buf, n, sizeof buf);
        } else if (k < 7 && m > 1) {
            k = (u16)(1 + rnd((u16)GUS_MIN(m - 1, 5)));
            n = tx_op_add_delete(buf, n, sizeof buf, k);
            pos += k;
        } else {
            k = (u16)(1 + rnd((u16)GUS_MIN(m, 6)));
            if (rnd(2))
                n = tx_op_add_attr(buf, n, sizeof buf, k,
                                   (u16)(1 + rnd(7)), rnd(8));
            else
                n = tx_op_add_pattr(buf, n, sizeof buf, k,
                                    rnd(2) ? 0x4FF : TXP_ALIGN | TXP_KEEP,
                                    (u16)(rnd(2) ? 0x502 : TXS_USER));
            pos += k;
        }
    }
    now = (u32)((i32)len + tx_op_delta(buf, n));
    for (k = what ? rnd(4) : 0; k > 0; k--) {
        id = (u16)(1 + rnd(IDS));
        switch (rnd(5)) {
        case 0:
            n = random_cmt(buf, n, sizeof buf, id, now);
            break;
        case 1:
            n = cmt(buf, n, sizeof buf, id, 0, 0, 0, 0, NULL);
            break;
        case 2:
        case 3:
            if (tx_cmt_find(d, id) >= 0) {
                at = rnd((u16)(end_of(id, now) + 1));
                n = tx_op_add_anchor(buf, n, sizeof buf, id, at, at +
                                     rnd((u16)(end_of(id, now) - at + 1)));
            }
            break;
        default:
            n = put_prop(buf, n, sizeof buf, keys[rnd(3)],
                         rnd(4) == 0 ? "" : rnd(2) ? "one" : "two");
        }
    }
    CHECK_EQ(tx_op_complete(d, buf, n, full, sizeof full, &m), GE_OK);
    CHECK_EQ(tx_op_bare(full, m, out, TX_OP_MAX, &k), GE_OK);
    return k;
}

static int same_str(const char *a, const char *b)
{
    return a == NULL || b == NULL ? a == b : strcmp(a, b) == 0;
}

/* Everything that is in the two. */
static int same(const TxDoc *a, const TxDoc *b)
{
    TxComment x, y;
    u32 pos, f1, t1, f2, t2;
    int i;

    if (tx_len(a->text) != tx_len(b->text) || tx_check(a->text) != GE_OK ||
        tx_check(b->text) != GE_OK || tx_cmt_count(a) != tx_cmt_count(b) ||
        tx_sug_count(a) != tx_sug_count(b))
        return 0;
    for (pos = 0; pos < tx_len(a->text); pos++)
        if (tx_char(a->text, pos) != tx_char(b->text, pos) ||
            tx_attr(a->text, pos) != tx_attr(b->text, pos))
            return 0;
    for (i = 0; i < tx_cmt_count(a); i++) {
        if (tx_cmt_get(a, i, &x) != GE_OK || tx_cmt_get(b, i, &y) != GE_OK ||
            x.id != y.id || x.parent != y.parent || x.flags != y.flags ||
            x.time != y.time || !same_str(x.author, y.author) ||
            !same_str(x.text, y.text))
            return 0;
        if (x.parent != 0)
            continue;
        (void)tx_cmt_range(a, i, &f1, &t1);
        (void)tx_cmt_range(b, i, &f2, &t2);
        if (f1 != f2 || t1 != t2 || f1 > t1 ||
            t1 > end_of(x.id, tx_len(a->text)))
            return 0;
    }
    for (i = 0; i < 3; i++)
        if (!same_str(tx_prop_get(a, keys[i]), tx_prop_get(b, keys[i])))
            return 0;
    return 1;
}

/* Applies a list as a replica does; exact: completing adds nothing. */
static int apply_all(TxDoc *d, const DocOps *l, int exact)
{
    const u8 *p, *op;
    u16 off = 0, n, k, m;
    u8 flags;
    int ok = 1;

    if (l->len == 0)
        return 1;
    p = (const u8 *)mem_lock(l->h);
    while (ok && off < l->len) {
        off = doc_ops_at(p, l->len, off, &op, &n, &flags);
        ok = off != 0 &&
             tx_op_complete(d, op, n, full, sizeof full, &k) == GE_OK &&
             tx_op_bare(full, k, bare, sizeof bare, &m) == GE_OK &&
             (!exact || (m == n && memcmp(bare, op, n) == 0)) &&
             tx_op_apply(d, full, k) == GE_OK;
    }
    mem_unlock(l->h);
    return ok;
}

static void show_pair(u32 from, u16 an, u16 bn)
{
    static char s[800];

    s[0] = '\0';
    spell(s, op_a, an);
    printf("  seed %lu: a %s\n", (unsigned long)from, s);
    s[0] = '\0';
    spell(s, op_b, bn);
    printf("  b %s\n  a' %s\n  b' %s\n", s, spelled(0), spelled(1));
}

/* S, a, b' is S, b, a'. */
static void random_pairs(long count)
{
    TxDoc *d[2];
    u32 from;
    u16 an, bn, room;
    int bad = 0, ok;

    for (; count > 0 && bad < 5; count--) {
        from = seed;
        random_docs(d);
        an = random_op(d[0], op_a);
        bn = random_op(d[0], op_b);
        kinds = d[0];
        /* One in four with little room, so that results are cut. */
        room = rnd(4) == 0 ? (u16)(64 + rnd(40)) : 0;
        ok = transform(op_a, an, 0, op_b, bn, 0, room) == GE_OK;
        kinds = NULL;
        ok = ok && tx_op_apply(d[0], op_a, an) == GE_OK &&
             tx_op_apply(d[1], op_b, bn) == GE_OK &&
             apply_all(d[0], &res[1], res[1].n == 1) &&
             apply_all(d[1], &res[0], res[0].n == 1) && same(d[0], d[1]);
        gt_checks++;
        if (!ok) {
            GT_FAIL_AT();
            printf("pair\n");
            show_pair(from, an, bn);
            bad++;
        }
        tx_doc_free(d[0]);
        tx_doc_free(d[1]);
    }
}

static void test_pairs_text(void)
{
    what = 0;
    random_pairs(PAIRS);
}

/* ================= results at the size limit ================= */

/* n bytes of operation: an insertion behind `at` characters. */
static u16 long_insert(u8 *buf, u32 at, u16 n, u8 c)
{
    static u8 t[TX_OP_MAX];
    u16 len = tx_op_add_retain(buf, 0, TX_OP_MAX, at);

    memset(t, c, sizeof t);
    len = tx_op_add_insert(buf, len, TX_OP_MAX, t, (u16)(n - len - 4), 0);
    CHECK_EQ(len, n);
    return len;
}

static void limit_pair(u16 an, u16 bn, u16 na, u16 nb)
{
    TxDoc *d[2];
    u16 i, k;

    for (i = 0; i < 2; i++) {
        CHECK_EQ(tx_doc_new(&d[i]), GE_OK);
        for (k = 0; k < 4; k++)
            CHECK_EQ(tx_insert(d[i]->text, 0, (const u8 *)
                               "0123456789012345678901234567890123456789012345"
                               "67890123456789012345678901234567890123456789",
                               90, 0), GE_OK);
    }
    CHECK_EQ(transform(op_a, an, 0, op_b, bn, 0, 0), GE_OK);
    CHECK_EQ(res[0].n, na);
    CHECK_EQ(res[1].n, nb);
    CHECK_EQ(tx_op_apply(d[0], op_a, an), GE_OK);
    CHECK_EQ(tx_op_apply(d[1], op_b, bn), GE_OK);
    CHECK(apply_all(d[0], &res[1], 0));
    CHECK(apply_all(d[1], &res[0], 0));
    CHECK(same(d[0], d[1]));
    tx_doc_free(d[0]);
    tx_doc_free(d[1]);
}

static void test_limit(void)
{
    u16 an, bn, i;

    /* As long as can be, and it stays so. */
    an = long_insert(op_a, 100, TX_OP_MAX, 'a');
    bn = parse("=200 -3", op_b);
    limit_pair(an, bn, 1, 1);
    /* Its place needs one more byte: 127 and 128. */
    an = long_insert(op_a, 127, TX_OP_MAX, 'a');
    bn = parse("=5 +x", op_b);
    limit_pair(an, bn, 2, 1);
    /* Both */
    bn = long_insert(op_b, 90, TX_OP_MAX, 'b');
    an = long_insert(op_a, 100, TX_OP_MAX, 'a');
    limit_pair(an, bn, 2, 1);
    /* Each letter put in cuts the deletion and the attributes. */
    for (i = bn = 0; i < 300; i++) {
        bn = tx_op_add_retain(op_b, bn, TX_OP_MAX, 1);
        bn = tx_op_add_insert(op_b, bn, TX_OP_MAX, (const u8 *)"x", 1, 0);
    }
    an = parse("=3 -350", op_a);
    limit_pair(an, bn, 1, 1);
    an = parse("=3 *350/3f/15", op_a);
    limit_pair(an, bn, 1, 1);
    an = parse("=3 *350/3fff/15", op_a);
    CHECK_EQ(transform(op_a, an, 0, op_b, bn, 0, 1500), GE_OK);
    CHECK(res[0].n > 1 && res[1].n > 1);
}

/* ================= the bare form ================= */

static void test_bare(void)
{
    static const char text[] = "one two three";
    TxDoc *d;
    char s[300];
    u16 n, k, m;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    CHECK_EQ(tx_insert(d->text, 0, (const u8 *)text, 13, 1), GE_OK);
    n = parse("&3/2/5/0 &4/5/9/10 %lang/en", op_a);
    CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);

    n = parse("=1 +ab/2 -2 =1 *3/3/2 #6/ff/2 %lang/de &4", op_a);
    CHECK_EQ(tx_op_complete(d, op_a, n, full, sizeof full, &k), GE_OK);
    CHECK_EQ(tx_op_bare(full, k, bare, sizeof bare, &m), GE_OK);
    s[0] = '\0';
    spell(s, bare, m);
    CHECK_STR(s, "=1 +ab/2 -2 =1 *3/3/2 #6/ff/2 %lang/de &4 @3/3/5");
    /* Completed again it is what it was. */
    CHECK_EQ(tx_op_complete(d, bare, m, op_b, sizeof op_b, &n), GE_OK);
    CHECK(n == k && memcmp(op_b, full, k) == 0);
    /* Bare already */
    CHECK_EQ(tx_op_bare(bare, m, op_b, sizeof op_b, &n), GE_OK);
    CHECK(n == m && memcmp(op_b, bare, m) == 0);
    CHECK_EQ(tx_op_bare(full, k, op_b, (u16)(m - 1), &n), GE_TOOBIG);
    CHECK_EQ(tx_op_bare(full, (u16)(k - 1), op_b, sizeof op_b, &n), GE_FORMAT);

    /* At the ends of a range is touching it. */
    n = parse("=5 -1", op_a);
    CHECK_EQ(tx_op_complete(d, op_a, n, full, sizeof full, &k), GE_OK);
    CHECK_EQ(tx_op_bare(full, k, bare, sizeof bare, &m), GE_OK);
    s[0] = '\0';
    spell(s, bare, m);
    CHECK_STR(s, "=5 -1 @3/2/5 @4/5/8");

    /* The end of a suggestion taken back: only who shares the document has to
     * know where it ends. */
    n = parse("=9 +xy/80", op_a);
    CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);
    n = parse("=10 -1", op_a);
    for (k = 0; k < 2; k++) {
        tx_doc_share(d, (int)k);
        CHECK_EQ(tx_op_complete(d, op_a, n, full, sizeof full, &m), GE_OK);
        CHECK_EQ(tx_op_bare(full, m, bare, sizeof bare, &m), GE_OK);
        s[0] = '\0';
        spell(s, bare, m);
        CHECK_STR(s, k ? "=10 -1 @4/5/10" : "=10 -1");
    }
    tx_doc_free(d);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(120000UL, 90000UL, 0) != GE_OK)
        return 1;
    if (argc > 1)
        seed = (u32)strtoul(argv[1], NULL, 10);
    GT_RUN(test_table);
    GT_RUN(test_calls);
    GT_RUN(test_bare);
    GT_RUN(test_limit);
    GT_RUN(test_pairs_text);
    doc_ops_free(&res[0]);
    doc_ops_free(&res[1]);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
