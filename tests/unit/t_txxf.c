/* t_txxf.c -- the transform of operations on text (src/text/txxf.c), the bare
 * form, the checksum and the style numbers of a shared document. */
#include "tx_rand.h"
#include "gusos.h"
#include <stdlib.h>

#ifdef GUS_HOST
#define PAIRS 100000L
#define LISTS 15000L
#else
#define PAIRS 300L
#define LISTS 40L
#endif

static u8 op_b[TX_OP_MAX];

/* ================= calling it ================= */

static DocOps res[2];           /* what came out */
static u32 work_mem[(2 * TX_OP_MAX + 8) / 4];
static char lost[600];          /* what note was told */
static int ins_id;              /* kind_of: this one is a suggested insertion */
static int emit_rc;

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
    char id[8];

    (void)ctx;
    if (what == TX_LOST_CMT) {
        CHECK_EQ(klen, 2);
        sprintf(id, "%u", (unsigned)gus_get16(key));
        key = (const u8 *)id;
        klen = (u16)strlen(id);
    }
    sprintf(lost + strlen(lost), "%d %d %.*s=%.*s;", what, loser, (int)klen,
            (const char *)key, (int)vlen, (const char *)value);
}

static int kind_of(void *ctx, u16 id)
{
    TxComment c;

    (void)ctx;
    if (in_lists != NULL)
        return kind_in_lists(id);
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

/* ================= keyed components ================= */

static void test_keyed(void)
{
    u16 n, k, i;

    /* Properties */
    xf("%title/x %lang/de", "%title/y", "%lang/de", "%title/y");
    CHECK_STR(lost, "1 0 title=x;");
    xf("%title/x", "%title/x", "", "%title/x");
    CHECK_STR(lost, "");
    xf("%title/x %title/z", "=3 %lang/y", "%title/z", "%lang/y");
    xf("=2 -1 %a/1", "=1 +q %b/2", "=3 -1 %a/1", "=1 +q %b/2");

    /* Ranges against the walk */
    ins_id = 4;
    xf("@3/2/5", "=3 +ab", "@3/2/7", "=3 +ab");
    xf("@3/2/5", "=2 +ab", "@3/4/7", "=2 +ab");
    xf("@3/2/5", "=5 +ab", "@3/2/5", "=5 +ab");
    xf("@3/2/5", "=5 +ab/80", "@3/2/5", "=5 +ab/80");
    xf("@4/2/5", "=5 +ab/80", "@4/2/7", "=5 +ab/80");
    xf("@4/2/5", "=5 +ab", "@4/2/5", "=5 +ab");
    xf("@4/2/2", "=2 +ab/80", "@4/2/2", "=2 +ab/80");
    /* If the comment is made here, its own flags count. */
    xf("&9/2/5/10", "=5 +ab/80", "&9/2/7/10", "=5 +ab/80");
    xf("&4/2/5/1", "=5 +ab/80", "&4/2/5/1", "=5 +ab/80");

    /* A deletion names what it touches, at the ends as well. */
    xf("@3/2/5", "=3 -4", "@3/2/3", "=3 -4 @3/2/3");
    xf("@3/2/5", "=5 -1", "@3/2/5", "=5 -1 @3/2/5");
    xf("@3/2/5", "=1 -1", "@3/1/4", "=1 -1 @3/1/4");
    xf("@3/2/5", "=6 -1", "@3/2/5", "=6 -1");
    xf("@3/2/5", "=3 -1", "@3/2/4", "=3 -1");
    xf("=3 -4", "@3/2/5", "=3 -4 @3/2/3", "@3/2/3");
    /* A range set after an insertion, and the walk with both */
    xf("=1 +xx @3/2/5", "=1 +abc", "=1 +xx @3/2/8", "=3 +abc");
    xf("=1 +xx", "=1 +abc @3/2/5", "=1 +xx", "=3 +abc @3/4/7");

    /* Both about one comment: one range, that of the later */
    xf("@3/2/5", "@3/1/4", "@3/1/4", "@3/1/4");
    xf("=3 -2 @3/2/3", "=4 -2 @3/2/4", "=3 -1 @3/2/3", "=3 -1 @3/2/3");
    xf("&3/2/5/1", "&3/1/4/0", "@3/1/4", "&3/1/4/0");
    xf("&3/2/5/1", "@3/1/4", "&3/1/4/1", "@3/1/4");
    xf("@3/1/4", "&3/2/5/1", "@3/2/5", "&3/2/5/1");
    xf("&3", "&3/2/5/1", "@3/2/5", "&3/2/5/1");
    xf("&3/2/5/1", "&3", "", "&3");
    xf("&3", "&3", "", "&3");
    xf("&3", "=3 -2 @3/2/3", "&3", "=3 -2");
    xf("=3 -2 @3/2/3", "&3", "=3 -2", "&3");
    xf("&3/2/5/1", "&4/1/4/10", "&3/2/5/1", "&4/1/4/10");
    /* The text of a comment: what the earlier wrote is told of. */
    for (i = 0; i < 6; i++) {
        static const struct {
            const char *a, *b;          /* NULL: removes it */
            u8 flags;
            const char *told;
        } t[6] = {
            { "mine", "yours", 0, "2 0 300=mine;" },
            { "mine", "", 0, "2 0 300=mine;" },
            { "same", "same", 0, "" },
            { "-b", "+i", TXC_FMT, "" },
            { NULL, "yours", 0, "" },
            { "mine", NULL, 0, "" }
        };

        n = cmt(op_a, 0, TX_OP_MAX, 300, 1, 2, t[i].flags, 0, t[i].a);
        k = cmt(op_b, 0, TX_OP_MAX, 300, 1, 2, t[i].flags, 0, t[i].b);
        CHECK_EQ(transform(op_a, n, 0, op_b, k, 0, 0), GE_OK);
        CHECK_STR(lost, t[i].told);
    }
    /* Only a range: nothing is lost. */
    xf("&3/2/5/1", "@3/1/4", "&3/1/4/1", "@3/1/4");
    CHECK_STR(lost, "");
    /* Two about one in one operation: what they come to */
    xf("&3/2/5/1 @3/1/4", "=2 +x", "&3/1/5/1", "=2 +x");
    xf("=2 +x", "@5/1/1 &3/2/5/1 @3/1/4", "=2 +x", "@5/1/1 &3/1/5/1");
    n = parse("&3/2/5/1 @3/1/4 &4/2/5/10", op_a);
    CHECK_EQ(tx_op_cmt_flags(op_a, n, 3), 1);
    CHECK_EQ(tx_op_cmt_flags(op_a, n, 4), TXC_INS);
    CHECK_EQ(tx_op_cmt_flags(op_a, n, 5), -1);
    /* Ids that share a bit of the map */
    xf("@3/2/5", "@131/1/4", "@3/2/5", "@131/1/4");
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
             apply_all(d[1], &res[0], res[0].n == 1) && same(d[0], d[1]) &&
             tx_doc_checksum(d[0]) == tx_doc_checksum(d[1]);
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
    with_keys = 0;
    random_pairs(PAIRS);
}

static void test_pairs(void)
{
    with_keys = 1;
    random_pairs(PAIRS);
}

/* The same for lists, whose later operations meet what the transform made. */
static void test_lists(void)
{
    static const DocXf with = { NULL, NULL, kind_of, NULL, NULL, 0 };
    TxDoc *d[2], *base[2];
    DocOps l[2];
    long count;
    u32 from;
    u16 n, i, k;
    int bad = 0, ok;

    with_keys = 1;
    for (count = LISTS; count > 0 && bad < 5; count--) {
        from = seed;
        random_docs(d);
        memset(l, 0, sizeof l);
        /* The same again, to stay as they are */
        seed = from;
        random_docs(base);
        for (i = 0; i < 2; i++)
            for (k = (u16)(1 + rnd(4)); k > 0; k--) {
                n = random_op(d[i], op_a);
                if (n == 0)
                    continue;
                CHECK_EQ(tx_op_apply(d[i], op_a, n), GE_OK);
                CHECK_EQ(doc_ops_add(&l[i], op_a, n, 0), GE_OK);
            }
        /* An operation can be about a comment that one before it has made, so
         * the document does not know all of them. */
        kinds = base[0];
        in_lists = l;
        ok = doc_xf_lists(tx_op_transform, &l[0], &l[1], &with) == GE_OK;
        kinds = NULL;
        in_lists = NULL;
        ok = ok && apply_all(d[0], &l[1], 0) && apply_all(d[1], &l[0], 0) &&
             same(d[0], d[1]);
        gt_checks++;
        if (!ok) {
            GT_FAIL_AT();
            printf("lists, seed %lu\n", (unsigned long)from);
            bad++;
        }
        for (i = 0; i < 2; i++) {
            doc_ops_free(&l[i]);
            tx_doc_free(d[i]);
            tx_doc_free(base[i]);
        }
    }
}

/* The example of section 1.5.2: plain and joining text at the end of a
 * suggestion. */
static void test_tie(void)
{
    TxDoc *d;
    u32 from, to;
    u16 an, bn, n;
    int i;

    for (i = 0; i < 2; i++) {
        CHECK_EQ(tx_doc_new(&d), GE_OK);
        n = parse("+abcdefg &4/2/5/10", op_a);
        CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);
        an = parse("=5 +N", op_a);
        bn = parse("=5 +J/80", op_b);
        CHECK_EQ(transform(op_a, an, 0, op_b, bn, 0, 0), GE_OK);
        CHECK_EQ(tx_op_apply(d, i ? op_b : op_a, i ? bn : an), GE_OK);
        CHECK(apply_all(d, &res[!i], 0));
        CHECK_EQ(tx_char(d->text, 5), 'J');
        CHECK_EQ(tx_char(d->text, 6), 'N');
        (void)tx_cmt_range(d, 0, &from, &to);
        CHECK_EQ(from, 2);
        CHECK_EQ(to, 6);
        tx_doc_free(d);
    }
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

/* ================= styles and the checksum ================= */

static const char *const names[3] = { "note", "warn", "sign" };
static const TxDoc *from_doc;
static TxDoc *to_doc;

static int translate(void *ctx, int id)
{
    const char *name = tx_style_name(from_doc, id);

    (*(int *)ctx)++;
    return name != NULL ? tx_style_id(to_doc, name, 1) : GE_FORMAT;
}

/* One operation on its way to a replica with other numbers. */
static void carry(const TxDoc *from, TxDoc *to, u8 *op, u16 n)
{
    int calls = 0;

    from_doc = from;
    to_doc = to;
    CHECK_EQ(tx_op_styles(op, n, translate, &calls), GE_OK);
    CHECK_EQ(tx_op_validate(op, n, 0), GE_OK);
}

static u16 style_op(TxDoc *d, u8 *out)
{
    const u16 len = (u16)tx_len(d->text);
    u16 n = 0, at = rnd(len), k;

    if (at > 0)
        n = tx_op_add_retain(out, n, TX_OP_MAX, at);
    k = (u16)tx_style_id(d, names[rnd(3)], 1);
    k |= rnd(2) ? TXP_BREAK : TXP_KEEP;
    if (rnd(2))
        return tx_op_add_insert(out, n, TX_OP_MAX, (const u8 *)"\n", 1, k);
    return tx_op_add_pattr(out, n, TX_OP_MAX, (u16)(1 + rnd((u16)(len - at))),
                           TXP_STYLE | TXP_BREAK, k);
}

static void test_styles(void)
{
    TxDoc *d[2];
    DocOps mine[2];
    const u8 *op;
    u16 n, i, off;
    u8 flags;
    int round, calls = 0, differ = 0;

    /* The high bit of the first byte of a number stays. */
    n = parse("=3 +|/411 #3/ff/12 #3/4ff/412 #3/700/711 #2/ff/3 *3/ff/12", op_a);
    CHECK_EQ(tx_doc_new(&d[0]), GE_OK);
    CHECK_EQ(tx_doc_new(&d[1]), GE_OK);
    for (i = 0; i < 3; i++) {
        CHECK_EQ(tx_style_id(d[0], names[i], 1), TXS_USER + (int)i);
        CHECK_EQ(tx_style_id(d[1], names[2 - i], 1), TXS_USER + (int)i);
    }
    from_doc = d[0];
    to_doc = d[1];
    CHECK_EQ(tx_op_styles(op_a, n, translate, &calls), GE_OK);
    CHECK_EQ(calls, 3);
    doc_ops_free(&res[0]);
    CHECK_EQ(doc_ops_add(&res[0], op_a, n, 0), GE_OK);
    CHECK_STR(spelled(0),
              "=3 +|/413 #3/ff/12 #3/4ff/412 #3/700/711 #2/ff/3 *3/ff/12");
    n = parse("#3/ff/14", op_a);            /* a number without a name */
    CHECK_EQ(tx_op_styles(op_a, n, translate, &calls), GE_FORMAT);
    n = parse("#3/ff/60", op_a);            /* more than there can be */
    CHECK_EQ(tx_op_styles(op_a, n, translate, &calls), GE_FORMAT);
    n = parse("#3/f/3", op_a);              /* half a number */
    CHECK_EQ(tx_op_styles(op_a, n, translate, &calls), GE_FORMAT);

    /* Two replicas, each with its numbers, and changes that cross */
    for (round = 0; round < 60; round++) {
        memset(mine, 0, sizeof mine);
        for (i = 0; i < 2; i++) {
            n = style_op(d[i], i == 0 ? op_a : op_b);
            CHECK_EQ(tx_op_apply(d[i], i == 0 ? op_a : op_b, n), GE_OK);
            CHECK_EQ(doc_ops_add(&mine[i], i == 0 ? op_a : op_b, n, 0), GE_OK);
        }
        /* Each side transforms in its own numbers: here those of the first,
         * and the result for the second goes through the names again. */
        op = (const u8 *)mem_lock(mine[1].h);
        (void)doc_ops_at(op, mine[1].len, 0, &op, &n, &flags);
        memcpy(op_b, op, n);
        mem_unlock(mine[1].h);
        carry(d[1], d[0], op_b, n);
        op = (const u8 *)mem_lock(mine[0].h);
        (void)doc_ops_at(op, mine[0].len, 0, &op, &off, &flags);
        memcpy(op_a, op, off);
        mem_unlock(mine[0].h);
        CHECK_EQ(transform(op_a, off, 0, op_b, n, 0, 0), GE_OK);
        CHECK(apply_all(d[0], &res[1], 0));
        if (res[0].n == 1) {
            op = (const u8 *)mem_lock(res[0].h);
            (void)doc_ops_at(op, res[0].len, 0, &op, &n, &flags);
            memcpy(op_a, op, n);
            mem_unlock(res[0].h);
            carry(d[0], d[1], op_a, n);
            CHECK_EQ(tx_op_apply(d[1], op_a, n), GE_OK);
        }
        CHECK(tx_doc_checksum(d[0]) == tx_doc_checksum(d[1]));
        differ |= tx_checksum(d[0]->text) != tx_checksum(d[1]->text);
        doc_ops_free(&mine[0]);
        doc_ops_free(&mine[1]);
    }
    CHECK(differ);
    tx_doc_free(d[0]);
    tx_doc_free(d[1]);
}

/* Each change is seen; what may differ is not. */
static void test_checksum(void)
{
    static const char *const changes[] = {
        "+x", "=2 -1", "*3/1/1", "#9/ff/2", "#9/c00/800", "%title/b",
        "%lang/b", "@3/1/4", "&3/2/5/1", "&3", "&8/1/2/0", "@4/2/3"
    };
    TxDoc *d, *e;
    u32 sum, other;
    u16 n, i;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    CHECK_EQ(tx_doc_new(&e), GE_OK);
    n = parse("+abcdefgh &3/2/5/0 &4/1/3/20 &5/2/2/10", op_a);
    CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);
    n = parse("+abcdefgh &3/2/5/0 &4/1/3/20 &6/3/3/20", op_a);
    CHECK_EQ(tx_op_apply(e, op_a, n), GE_OK);
    CHECK_EQ(tx_prop_set(d, "title", "a"), GE_OK);
    CHECK_EQ(tx_prop_set(d, "lang", "en"), GE_OK);
    CHECK_EQ(tx_prop_set(e, "lang", "en"), GE_OK);
    CHECK_EQ(tx_prop_set(e, "title", "a"), GE_OK);
    CHECK_EQ(tx_prop_set(d, "rev", "12"), GE_OK);
    sum = tx_doc_checksum(d);
    CHECK(sum == tx_doc_checksum(e));
    for (i = 0; i < GUS_COUNT(changes); i++) {
        n = parse(changes[i], op_a);
        CHECK_EQ(tx_op_complete(d, op_a, n, full, sizeof full, &n), GE_OK);
        CHECK_EQ(tx_op_apply(d, full, n), GE_OK);
        other = tx_doc_checksum(d);
        if (other == sum)
            printf("  %s\n", changes[i]);
        CHECK(other != sum);
        CHECK_EQ(tx_op_invert(full, n, op_b, sizeof op_b, &n), GE_OK);
        CHECK_EQ(tx_op_apply(d, op_b, n), GE_OK);
        CHECK(tx_doc_checksum(d) == sum);
    }
    tx_doc_free(d);
    tx_doc_free(e);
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
    GT_RUN(test_keyed);
    GT_RUN(test_tie);
    GT_RUN(test_pairs);
    GT_RUN(test_lists);
    GT_RUN(test_checksum);
    GT_RUN(test_styles);
    doc_ops_free(&res[0]);
    doc_ops_free(&res[1]);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
