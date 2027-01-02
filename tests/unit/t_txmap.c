/* t_txmap.c -- the map of changes (src/text/txmap.c): what it writes for many
 * operations has the effect of those, one by one. */
#include "tx_rand.h"
#include "gusos.h"
#include <stdlib.h>

#ifdef GUS_HOST
#define ROUNDS 20000L
#define MERGES 20000L
#else
#define ROUNDS 60L
#define MERGES 40L
#endif

static DocOps out;              /* what it has written */
static int emit_rc;
static u8 buf[TX_OP_MAX];

static int emit(void *ctx, const u8 *op, u16 n)
{
    int rc = doc_ops_add(&out, op, n, (u8)(out.n > 0 ? DOC_JOIN : 0));

    (void)ctx;
    CHECK(n > 0);
    CHECK_EQ(tx_op_validate(op, n, 0), GE_OK);
    CHECK_EQ(rc, GE_OK);
    return rc != GE_OK ? rc : emit_rc;
}

static int write_map(TxMap *m, const TxDoc *d, u16 cap)
{
    doc_ops_free(&out);
    return tx_map_write(m, d, buf, cap, emit, NULL);
}

static const char *spelled(const DocOps *l)
{
    static char s[4000];
    const u8 *p, *op;
    u16 off = 0, n;
    u8 flags;

    s[0] = '\0';
    if (l->len == 0)
        return s;
    p = (const u8 *)mem_lock(l->h);
    while (off < l->len && strlen(s) < sizeof s - 1200) {
        off = doc_ops_at(p, l->len, off, &op, &n, &flags);
        if (n > 300)
            strcat(s, "; (long)");
        else
            spell(s, op, n);
    }
    mem_unlock(l->h);
    return s;
}

/* ================= by hand ================= */

/* Operations separated by ';' on a text with "abcdefgh" and comments 3 (2 to
 * 5), 4 (the same, a suggested insertion) and 7, an answer to 3. */
static void folds(const char *ops, const char *want)
{
    char one[100];
    TxDoc *d, *e;
    TxMap *m;
    u16 n, i;

    for (i = 0; i < 2; i++) {
        CHECK_EQ(tx_doc_new(i ? &e : &d), GE_OK);
        tx_doc_share(i ? e : d, 1);
        n = parse("+abcd +efgh/1 &3/2/5/0 &4/2/5/10 %lang/en", op_a);
        n = cmt(op_a, n, sizeof op_a, 7, 0, 0, 0, 3, "re");
        CHECK_EQ(tx_op_apply(i ? e : d, op_a, n), GE_OK);
    }
    CHECK_EQ(tx_map_new(&m, tx_len(d->text)), GE_OK);
    while (*ops != '\0') {
        for (i = 0; *ops != ';' && *ops != '\0'; ops++)
            one[i++] = *ops;
        one[i] = '\0';
        while (*ops == ';' || *ops == ' ')
            ops++;
        n = parse(one, op_a);
        CHECK_EQ(tx_op_complete(d, op_a, n, full, sizeof full, &n), GE_OK);
        CHECK_EQ(tx_op_apply(d, full, n), GE_OK);
        CHECK_EQ(tx_map_op(m, full, n), GE_OK);
    }
    CHECK_EQ(write_map(m, d, sizeof buf), GE_OK);
    CHECK_STR(spelled(&out), want);
    CHECK(apply_all(e, &out, 1));
    CHECK(same(d, e));
    CHECK(tx_doc_checksum(d) == tx_doc_checksum(e));
    tx_map_free(m);
    tx_doc_free(d);
    tx_doc_free(e);
}

static void test_hand(void)
{
    folds("", "");
    folds("=7 +xy; =8 +z; =7 -3", "");
    folds("=7 +xy; =8 +z", "=7 +xzy");
    folds("=6 -1; =6 -1", "=6 -2");
    folds("=7 +xy; =9 -1; =7 -1", "=7 +y -1");
    folds("*8/2/2; =6 *1/2/0; =7 *1/4/4", "*6/2/2 *1/2/0 *1/6/6");
    folds("=6 *1/2/2; =7 *1/2/2", "=6 *2/2/2");
    folds("=7 +x; =6 *3/2/2", "=6 *1/2/2 +x/2 *1/2/2");
    folds("#9/ff/2; =7 +|/5", "=7 +|/5 =1 #1/ff/2");
    folds("#9/ff/2; *9/2/2", "*8/2/2 #1/ff/2");
    folds("%title/a; %title/b; %lang/", "%title/b %lang/");
    /* Only its range was set: others may change its text meanwhile. */
    folds("@3/1/4", "@3/1/4");
    folds("@7/1/4", "");            /* an answer has none */
    folds("@3/1/4; &3/2/2/1", "&3/2/2/1");
    folds("&3/2/2/1; @3/1/4", "&3/1/4/1");
    folds("&3; &1/1/2/0; &1", "&1 &3");
    folds("&1/1/2/0; =1 +x", "=1 +x &1/2/3/0");
    /* No operation names the range of 3 or 4, and yet its end is at what has
     * gone: x is put in there, and then what is behind x goes. */
    folds("=5 +x; =6 -1", "=5 +x -1 @3/2/5 @4/2/5");
    folds("=2 +x; =1 -1", "=1 +x -1 @3/2/5 @4/2/5");
}

/* What joins the suggestion, and then something in front of that: a single
 * operation does not see that the range has grown before. */
static void test_growth(void)
{
    folds("=5 +J/80; =5 +N", "=5 +N +J/80 @4/2/7");
    folds("=5 +N; =5 *1/80/80", "=5 +N/80 @4/2/5");
    folds("=5 +N; =5 +J/80", "=5 +J/80 +N @4/2/6");
}

/* ================= random ================= */

/* A longer text, on both. */
static void lengthen(TxDoc *d[2], u16 to)
{
    u16 n = 0, i, k;

    for (k = 0; k < to; k += 50) {
        for (i = 0; i < 49; i++)
            buf[i] = (u8)('a' + rnd(26));
        n = tx_op_add_insert(op_a, n, sizeof op_a, buf, 49, rnd(3));
        n = tx_op_add_insert(op_a, n, sizeof op_a, (const u8 *)"\n", 1, rnd(4));
    }
    for (i = 0; n > 0 && i < 2; i++)
        CHECK_EQ(tx_op_apply(d[i], op_a, n), GE_OK);
}

static u16 how_many(void)
{
    switch (rnd(40)) {
    case 0:
        return (u16)(100 + rnd(300));
    case 1:
    case 2:
    case 3:
    case 4:
        return (u16)(10 + rnd(50));
    default:
        return (u16)(1 + rnd(8));
    }
}

static int long_ones;

/* Documents for one round */
static void two_docs(TxDoc *d[2])
{
    random_docs(d);
    reach = 5;
    if (rnd(3) == 0) {
        reach = (u16)(20 + rnd(300));
        lengthen(d, (u16)(50 * rnd(12)));
    }
}

/* Makes k operations on d and gives them to a map; as bare ones or full. */
static int work(TxDoc *d, TxMap *m, u16 k)
{
    u16 n, len;
    int rc = GE_OK;

    for (; k > 0 && rc == GE_OK; k--) {
        n = random_op(d, op_a);
        CHECK_EQ(tx_op_complete(d, op_a, n, full, sizeof full, &len), GE_OK);
        rc = rnd(2) ? tx_map_op(m, op_a, n) : tx_map_op(m, full, len);
        if (rc == GE_OK)
            rc = tx_op_apply(d, full, len);
    }
    return rc;
}

static u16 some_room(void)
{
    /* Enough for a comment of these tests */
    return (u16)(rnd(4) == 0 ? 100 + rnd(100) : TX_OP_MAX);
}

static void test_random(void)
{
    TxDoc *d[2];
    TxMap *m;
    long count;
    u32 from;
    int bad = 0, ok;
    u16 k;

    with_keys = 1;
    for (count = ROUNDS; count > 0 && bad < 5; count--) {
        from = seed;
        with_keys = rnd(5) != 0;
        two_docs(d);
        CHECK_EQ(tx_map_new(&m, tx_len(d[0]->text)), GE_OK);
        k = how_many();
        ok = work(d[0], m, k) == GE_OK &&
             write_map(m, d[0], some_room()) == GE_OK;
        long_ones += out.n > 1;
        /* One operation is complete: it names all it has to. */
        ok = ok && apply_all(d[1], &out, out.n == 1) && same(d[0], d[1]) &&
             tx_doc_checksum(d[0]) == tx_doc_checksum(d[1]);
        gt_checks++;
        if (!ok) {
            GT_FAIL_AT();
            printf("seed %lu, %u operations\n  %s\n", (unsigned long)from,
                   (unsigned)k, spelled(&out));
            bad++;
        }
        tx_map_free(m);
        tx_doc_free(d[0]);
        tx_doc_free(d[1]);
    }
    CHECK(long_ones > 0);
}

static int kind_of(void *ctx, u16 id)
{
    (void)ctx;
    return kind_in_lists(id);
}

/* What the map writes goes through the transform against what a colleague has
 * done since the same state: a list as it was made, or by a map as well. Either
 * can be the earlier. */
static void test_merge(void)
{
    static const DocXf with = { NULL, NULL, kind_of, NULL, NULL, 0 };
    TxDoc *d[2], *base[2];
    TxMap *m;
    DocOps l[2];
    long count;
    u32 from;
    u16 n, i, k;
    int bad = 0, ok;

    with_keys = 1;
    for (count = MERGES; count > 0 && bad < 5; count--) {
        from = seed;
        two_docs(d);
        seed = from;
        two_docs(base);
        memset(l, 0, sizeof l);
        ok = 1;
        for (i = 0; i < 2; i++) {
            k = (u16)(1 + rnd(rnd(4) == 0 ? 20 : 4));
            if (i == 0 || rnd(2)) {
                CHECK_EQ(tx_map_new(&m, tx_len(d[i]->text)), GE_OK);
                ok = ok && work(d[i], m, k) == GE_OK &&
                     write_map(m, d[i], some_room()) == GE_OK;
                tx_map_free(m);
                l[i] = out;
                memset(&out, 0, sizeof out);
                continue;
            }
            for (; k > 0; k--) {
                n = random_op(d[i], op_a);
                if (n == 0)
                    continue;
                CHECK_EQ(tx_op_apply(d[i], op_a, n), GE_OK);
                CHECK_EQ(doc_ops_add(&l[i], op_a, n, 0), GE_OK);
            }
        }
        kinds = base[0];
        in_lists = l;
        i = rnd(2);
        ok = ok && doc_xf_lists(tx_op_transform, &l[i], &l[!i], &with) == GE_OK;
        ok = ok && apply_all(d[0], &l[1], 0) && apply_all(d[1], &l[0], 0) &&
             same(d[0], d[1]) &&
             tx_doc_checksum(d[0]) == tx_doc_checksum(d[1]);
        gt_checks++;
        if (!ok) {
            GT_FAIL_AT();
            printf("merge, seed %lu\n  0: %s\n", (unsigned long)from,
                   spelled(&l[0]));
            printf("  1: %s\n", spelled(&l[1]));
            bad++;
        }
        for (i = 0; i < 2; i++) {
            doc_ops_free(&l[i]);
            tx_doc_free(d[i]);
            tx_doc_free(base[i]);
        }
    }
    reach = 5;
}

/* ================= limits ================= */

/* A document with n characters in paragraphs of 100, each with another
 * attribute than its neighbours: the most that can be recorded of it. */
static TxDoc *long_doc(u16 n)
{
    TxDoc *d;
    u16 k = 0, i;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    tx_doc_share(d, 1);
    while (n > 0) {
        for (i = k = 0; i < 500 && n > 0; i++, n--)
            k = tx_op_add_insert(op_a, k, sizeof op_a, (const u8 *)
                                 (i % 100 == 99 ? "\n" : "x"), 1,
                                 (u16)(0x0800 | (i & 1)));
        CHECK_EQ(tx_op_apply(d, op_a, k), GE_OK);
    }
    return d;
}

/* What is written short is long when it is completed: a deletion of 5 bytes
 * records all that it takes away. */
static void test_long(void)
{
    static const char *const ops[4] = { "=3 -500", "=3 *500/fff/805",
                                        "=3 #500/fff/805", "=3 +" };
    TxDoc *d, *e;
    TxMap *m;
    u16 way, n, i;

    for (way = 0; way < 4; way++) {
        d = long_doc((u16)(way == 3 ? 50 : 5000));
        e = long_doc((u16)(way == 3 ? 50 : 5000));
        CHECK_EQ(tx_map_new(&m, tx_len(d->text)), GE_OK);
        for (i = 0; i < 9; i++) {
            if (way == 3) {
                memset(buf, 'a' + i, 1000);
                n = tx_op_insert(op_a, sizeof op_a, 3, buf, 1000, 0);
            } else {
                n = parse(ops[way], op_a);
                if (way > 0)           /* the next place */
                    n = (way == 1 ? tx_op_attr : tx_op_pattr)
                        (op_a, sizeof op_a, 3 + 500UL * i, 500, 0xFFF, 0x805);
            }
            CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);
            CHECK_EQ(tx_map_op(m, op_a, n), GE_OK);
        }
        CHECK_EQ(write_map(m, d, sizeof buf), GE_OK);
        CHECK(way == 3 ? out.n == 2 : out.n > 1 && out.n <= 4);
        CHECK(apply_all(e, &out, 1));
        CHECK(same(d, e));
        tx_map_free(m);
        tx_doc_free(d);
        tx_doc_free(e);
    }
    doc_ops_free(&out);
}

/* 64 properties, one goes and one comes: not in one operation. */
static void test_tight(void)
{
    TxDoc *d[2];
    TxMap *m;
    char key[8];
    u16 i, k, n;

    for (k = 0; k < 2; k++) {
        CHECK_EQ(tx_doc_new(&d[k]), GE_OK);
        for (i = 0; i < TX_PROPS_MAX; i++) {
            sprintf(key, "k%u", (unsigned)i);
            CHECK_EQ(tx_prop_set(d[k], key, "v"), GE_OK);
        }
    }
    CHECK_EQ(tx_map_new(&m, 1), GE_OK);
    for (i = 0; i < 2; i++) {
        n = parse(i ? "%new/v" : "%k5/", op_a);
        CHECK_EQ(tx_op_apply(d[0], op_a, n), GE_OK);
        CHECK_EQ(tx_map_op(m, op_a, n), GE_OK);
    }
    CHECK_EQ(write_map(m, d[0], sizeof buf), GE_OK);
    CHECK_STR(spelled(&out), "%k5/; %new/v");
    CHECK(apply_all(d[1], &out, 0));
    CHECK(tx_doc_checksum(d[0]) == tx_doc_checksum(d[1]));
    tx_map_free(m);
    tx_doc_free(d[0]);
    tx_doc_free(d[1]);
    doc_ops_free(&out);
}

/* A document that has as many comments as it can. */
static TxDoc *full_doc(void)
{
    TxDoc *d;
    u16 i, n;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    for (i = 1; i <= TXC_MAX; ) {
        for (n = 0; n < 2000 && i <= TXC_MAX; i++)
            n = cmt(op_a, n, sizeof op_a, i, 0, 0, 0, 0, "t");
        CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);
    }
    return d;
}

/* The same with comments. Not where pointers are so long that the table of all
 * of them is no block. */
static void test_tight_cmts(void)
{
    TxDoc *d;
    TxMap *m;
    u32 sum;
    u16 i, n;

    if (sizeof(TxCmts) + TXC_MAX * (sizeof(TxCmt) + 4UL) > MEM_BLOCK_MAX)
        return;
    d = full_doc();
    CHECK_EQ(tx_map_new(&m, 1), GE_OK);
    for (i = 0; i < 2; i++) {
        n = parse(i ? "&2000/0/0/0" : "&5", op_a);
        CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);
        CHECK_EQ(tx_map_op(m, op_a, n), GE_OK);
    }
    CHECK_EQ(write_map(m, d, sizeof buf), GE_OK);
    CHECK_STR(spelled(&out), "&5; &2000/0/0/0");
    tx_map_free(m);
    sum = tx_doc_checksum(d);
    tx_doc_free(d);
    d = full_doc();                 /* one at a time: they are large */
    CHECK(apply_all(d, &out, 0));
    CHECK(tx_doc_checksum(d) == sum);
    tx_doc_free(d);
    doc_ops_free(&out);
}

/* After an error that leaves it in the middle of an operation the map says so
 * for good. */
static void is_over(TxMap *m, const TxDoc *d, int rc)
{
    u16 n = parse("=1 +x", op_a);

    CHECK_EQ(tx_map_op(m, op_a, n), rc);
    CHECK_EQ(write_map(m, d, sizeof buf), rc);
    CHECK_EQ(out.n, 0);
}

static void test_bounds(void)
{
    const u32 before = mem_used();
    TxDoc *d;
    TxMap *m;
    char key[8];
    u16 i, n, k;
    int rc;

    CHECK_EQ(tx_doc_new(&d), GE_OK);

    /* Each letter makes two pieces more, the first one only one before the
     * end: 1 + 2 * 1023 = 2047 of 2048. */
    CHECK_EQ(tx_map_new(&m, 5000), GE_OK);
    for (k = 0, rc = GE_OK; rc == GE_OK && k < 2000; k++) {
        n = tx_op_insert(op_a, sizeof op_a, 1 + 2UL * k, (const u8 *)"x", 1, 0);
        rc = tx_map_op(m, op_a, n);
    }
    CHECK_EQ(rc, GE_TOOBIG);
    CHECK_EQ(k, 1024);
    is_over(m, d, GE_TOOBIG);
    tx_map_free(m);

    /* Properties */
    CHECK_EQ(tx_map_new(&m, 1), GE_OK);
    for (i = 0; i <= TX_PROPS_MAX; i++) {
        sprintf(key, "k%u", (unsigned)i);
        n = tx_op_prop(op_a, sizeof op_a, key, "v");
        CHECK_EQ(tx_map_op(m, op_a, n), i < TX_PROPS_MAX ? GE_OK : GE_TOOBIG);
        if (i == 7)
            CHECK_EQ(tx_map_op(m, op_a, n), GE_OK);     /* not one more */
    }
    is_over(m, d, GE_TOOBIG);
    tx_map_free(m);

    /* Comments, from the last one to the first */
    CHECK_EQ(tx_map_new(&m, 1), GE_OK);
    for (i = 0; i <= TXC_MAX; i++) {
        n = tx_op_add_anchor(op_a, 0, sizeof op_a, (u16)(3000 - i), 0, 0);
        rc = tx_map_op(m, op_a, n);
        if (rc != (i < TXC_MAX ? GE_OK : GE_TOOBIG))
            break;
    }
    CHECK_EQ(i, TXC_MAX + 1);
    is_over(m, d, GE_TOOBIG);
    tx_map_free(m);

    /* An operation that is not one for this text changes nothing. */
    CHECK_EQ(tx_map_new(&m, 1), GE_OK);
    n = parse("+ab =2 +c", op_a);
    CHECK_EQ(tx_map_op(m, op_a, n), GE_RANGE);
    n = parse("+ab", op_a);
    CHECK_EQ(tx_map_op(m, op_a, (u16)(n - 1)), GE_FORMAT);
    CHECK_EQ(write_map(m, d, sizeof buf), GE_OK);
    CHECK_EQ(out.n, 0);
    CHECK_EQ(tx_map_op(m, op_a, n), GE_OK);
    CHECK_EQ(write_map(m, d, sizeof buf), GE_RANGE);    /* not applied yet */
    CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);
    emit_rc = GE_CANCEL;
    CHECK_EQ(write_map(m, d, sizeof buf), GE_CANCEL);
    emit_rc = GE_OK;
    /* Written, it can take more. */
    CHECK_EQ(write_map(m, d, sizeof buf), GE_OK);
    CHECK_STR(spelled(&out), "+ab");
    n = parse("=1 +c", op_a);
    CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);
    CHECK_EQ(tx_map_op(m, op_a, n), GE_OK);
    CHECK_EQ(write_map(m, d, sizeof buf), GE_OK);
    CHECK_STR(spelled(&out), "+acb");
    /* A comment that does not fit */
    n = cmt(op_a, 0, sizeof op_a, 9, 1, 2, 0, 0, "twenty characters or");
    CHECK_EQ(tx_op_apply(d, op_a, n), GE_OK);
    CHECK_EQ(tx_map_op(m, op_a, n), GE_OK);
    CHECK_EQ(write_map(m, d, 40), GE_TOOBIG);
    CHECK_EQ(write_map(m, d, 80), GE_OK);
    tx_map_free(m);
    tx_map_free(NULL);

    tx_doc_free(d);
    doc_ops_free(&out);
    CHECK_EQ(mem_used(), before);
}

/* No memory, at each place where the map takes some. */
static void test_memory(void)
{
    static MemH hold[400];
    const u32 before = mem_used();
    TxDoc *d;
    TxMap *m;
    u16 i, k, n, size;
    int rc, way;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    for (way = 0; way < 4; way++) {
        if (way < 3)
            CHECK_EQ(tx_map_new(&m, 5000), GE_OK);
        for (k = 0, size = 30000; k < 400 && size >= 8; )
            if ((hold[k] = mem_alloc(size)) != 0)
                k++;
            else
                size /= 2;
        if (way == 3) {
            CHECK_EQ(tx_map_new(&m, 5000), GE_NOMEM);
        } else {
            for (i = 0, rc = GE_OK; rc == GE_OK && i < 100; i++) {
                if (way == 0)
                    n = tx_op_insert(op_a, sizeof op_a, 1 + 2UL * i,
                                     (const u8 *)"x", 1, 0);
                else if (way == 1)
                    n = tx_op_add_anchor(op_a, 0, sizeof op_a,
                                         (u16)(i + 1), 0, 0);
                else
                    n = tx_op_prop(op_a, sizeof op_a, "k", "v");
                rc = tx_map_op(m, op_a, n);
            }
            CHECK_EQ(rc, GE_NOMEM);
        }
        while (k > 0)
            mem_free(hold[--k]);
        if (way < 3)
            is_over(m, d, GE_NOMEM);    /* also with memory again */
        tx_map_free(m);
    }
    tx_doc_free(d);
    CHECK_EQ(mem_used(), before);
    CHECK_EQ(mem_check(), GE_OK);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(120000UL, 90000UL, 0) != GE_OK)
        return 1;
    if (argc > 1)
        seed = (u32)strtoul(argv[1], NULL, 10);
    GT_RUN(test_hand);
    GT_RUN(test_growth);
    GT_RUN(test_random);
    GT_RUN(test_merge);
    GT_RUN(test_long);
    GT_RUN(test_tight);
    GT_RUN(test_tight_cmts);
    GT_RUN(test_bounds);
    GT_RUN(test_memory);
    doc_ops_free(&out);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
