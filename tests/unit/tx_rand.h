/* tx_rand.h -- for the tests of the transform and of the map of changes:
 * operations written as words, random documents and operations that could have
 * been made on them, and the comparison of two documents. Everything is static:
 * a test includes it once. */
#ifndef TX_RAND_H
#define TX_RAND_H

#include "tx_int.h"
#include "guscore.h"
#include "docxf.h"
#include "gtest.h"

static u8 op_a[TX_OP_MAX], full[TX_OP_MAX], bare[TX_OP_MAX];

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

/* ================= what comments are ================= */

static const TxDoc *kinds;      /* those of this document */
static const DocOps *in_lists;  /* or what this and these two lists say */

#define IDS 8
/* What the comment with a number is, for good. 7 answers 1. */
static const u8 id_kind[IDS + 1] = {
    0, 0, 0, TXC_INS, TXC_INS, TXC_DEL, TXC_FMT, 0, TXC_INS
};

static int kind_in_lists(u16 id)
{
    TxComment c;
    const u8 *p, *op;
    u16 off, n;
    u8 flags;
    int i, k = -1;

    if (tx_cmt_get(kinds, tx_cmt_find(kinds, id), &c) == GE_OK)
        return c.flags;
    for (i = 0; i < 2 && k < 0; i++) {
        p = (const u8 *)mem_lock(in_lists[i].h);
        for (off = 0; k < 0 && off < in_lists[i].len; ) {
            off = doc_ops_at(p, in_lists[i].len, off, &op, &n, &flags);
            k = tx_op_cmt_flags(op, n, id);
        }
        mem_unlock(in_lists[i].h);
    }
    return k;
}

/* ================= random documents and operations ================= */

static u32 seed = 1;
static u16 reach = 5;           /* how far from the last place the next one is */

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)((seed >> 16) & 0x7FFF) % n);
}

static const char *const keys[3] = { "title", "lang", "page" };

static u32 end_of(u16 id, u32 len)
{
    return (id_kind[id] & TXC_FMT) ? len : len - 1;
}

static u16 random_cmt(u8 *buf, u16 len, u16 cap, u16 id, u32 text)
{
    static const char *const say[3] = { "", "yes", "no\nbut" };
    u32 from = rnd((u16)(end_of(id, text) + 1));
    u32 to = from + rnd((u16)(end_of(id, text) - from + 1));

    return cmt(buf, len, cap, id, from, to,
               (u8)(id_kind[id] | (id_kind[id] == 0 && rnd(4) == 0 ? TXC_DONE : 0)),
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

static int with_keys;           /* 0: text only */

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
    if (!with_keys)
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
    return from + rnd((u16)GUS_MIN(len - from, reach));
}

/* An operation that could have been made on d, in its bare form. */
static u16 random_op(const TxDoc *d, u8 *out)
{
    static u8 buf[2000];
    const u32 len = tx_len(d->text);
    u32 pos = 0, at, now;
    u16 n = 0, k, m, id;
    int sites = rnd(6) == 0 && with_keys ? 0 : 1 + rnd(3) * rnd(2);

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
    for (k = with_keys ? rnd(4) : 0; k > 0; k--) {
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

#endif
