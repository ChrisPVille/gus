/* t_docxf.c -- lists of operations against lists (src/doc/docxf.c), with a toy
 * type: a register, where the later writer wins, and two counters that can be
 * added to and doubled. An addition and a doubling made on the same state
 * give additions of twice as much, sometimes as two operations, so that lists
 * grow on both sides. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "docxf.h"
#include "gtest.h"

#ifdef GUS_HOST
#define PAIRS 100000L
#else
#define PAIRS 300L
#endif

/* Operations; bytes behind them are carried along and mean nothing.
 *   'R' value(2)               sets the register
 *   'C' doubled add0(2) add1(2)    counter i is doubled if bit i of doubled is
 *                              set, then add[i] is added; with SETS in
 *                              doubled it sets the register, too, to its last byte
 *   'Z'                        two of these do not go together
 *   'E' level                  does nothing; two of these with levels above 0
 *                              become two each, one level lower
 *   'X'                        against anything: an error
 *   'W' need(2)              needs so many bytes of work
 *   'Q'                        against anything: emits something and ignores
 *                              what emit returned */
#define SETS 4

typedef struct Toy {
    u16 reg;
    u16 c[2];
} Toy;

static long calls;              /* of the transform */
static long most;               /* the longest list met */

static void toy_apply(Toy *t, const u8 *op, u16 n)
{
    int i;

    if (op[0] == 'R') {
        CHECK(n >= 3);
        t->reg = gus_get16(op + 1);
    } else if (op[0] == 'C') {
        CHECK(n >= 6);
        for (i = 0; i < 2; i++)
            t->c[i] = (u16)((op[1] >> i & 1 ? 2U * t->c[i] : t->c[i]) +
                            gus_get16(op + 2 + 2 * i));
        if (op[1] & SETS)
            t->reg = op[n - 1];
    }
}

static int toy_list(Toy *t, const DocOps *l)
{
    const u8 *p, *op;
    u16 off = 0, n, count = 0;
    u8 flags;

    if (l->len == 0)
        return l->n == 0;
    p = (const u8 *)mem_lock(l->h);
    while (off < l->len && (off = doc_ops_at(p, l->len, off, &op, &n,
                                             &flags)) != 0) {
        toy_apply(t, op, n);
        count++;
    }
    mem_unlock(l->h);
    return off == l->len && count == l->n;
}

static int put_c(DocXf *x, int side, const u8 *op, u16 n, u8 flags, int doubled,
                 u16 k0, u16 k1)
{
    u8 *w = x->work + (side == DOC_XF_A ? 0 : x->room / 2);

    if (doubled == 0 && k0 == 0 && k1 == 0)
        return GE_OK;
    memcpy(w, op, n);
    w[1] = (u8)doubled;
    gus_put16(w + 2, k0);
    gus_put16(w + 4, k1);
    return x->emit(x->ctx, side, w, n, flags);
}

/* What the counter operation op becomes after one that doubles `by`. lost: it
 * does not set the register any more. */
static int scale(DocXf *x, int side, const u8 *op, u16 n, u8 flags, int by,
                 int lost)
{
    int what = lost ? op[1] & ~SETS : op[1];
    u16 k[2], rest[2];
    int i, rc, split = 0;

    for (i = 0; i < 2; i++) {
        k[i] = gus_get16(op + 2 + 2 * i);
        rest[i] = 0;
        if (!(by >> i & 1))
            continue;
        if (k[i] & 1) {                 /* in two, with even numbers */
            rest[i] = (u16)(k[i] - 1);
            k[i]++;
            split = 1;
        } else {
            k[i] = (u16)(2U * k[i]);
        }
    }
    rc = put_c(x, side, op, n, flags, what, k[0], k[1]);
    if (rc == GE_OK && split)
        rc = put_c(x, side, op, n, flags, 0, rest[0], rest[1]);
    return rc;
}

static int sets(const u8 *op)
{
    return op[0] == 'R' || (op[0] == 'C' && (op[1] & SETS));
}

static int after(DocXf *x, int side, const u8 *op, u16 n, u8 flags,
                 const u8 *other, int lost)
{
    if (op[0] == 'C')
        return scale(x, side, op, n, flags,
                     other[0] == 'C' ? other[1] & 3 : 0, lost);
    return lost ? GE_OK : x->emit(x->ctx, side, op, n, flags);
}

static int toy_xf(const u8 *a, u16 an, u8 aflags, const u8 *b, u16 bn,
                  u8 bflags, DocXf *x)
{
    u8 e[2];
    int rc = GE_OK, i, lost = -1;

    calls++;
    if (a[0] == 'X' || b[0] == 'X')
        return GE_FORMAT;
    if (a[0] == 'Q' || b[0] == 'Q') {
        (void)x->emit(x->ctx, DOC_XF_A, a, 0, aflags);
        return x->emit(x->ctx, DOC_XF_B, b, bn, bflags);
    }
    if (b[0] == 'W') {
        if (gus_get16(b + 1) > x->room)
            return GE_TOOBIG;
        memset(x->work, 0xAA, gus_get16(b + 1));
    }
    if (a[0] == 'Z' && b[0] == 'Z')
        return DOC_XF_REFUSE;
    if (a[0] == 'E' && b[0] == 'E' && a[1] > 0 && b[1] > 0) {
        e[0] = 'E';
        for (i = 0; i < 4 && rc == GE_OK; i++) {
            e[1] = (u8)((i < 2 ? a[1] : b[1]) - 1);
            rc = x->emit(x->ctx, i < 2 ? DOC_XF_A : DOC_XF_B, e, 2, 0);
        }
        return rc;
    }
    if (sets(a) && sets(b)) {
        /* The later wins, but for a fix-up against one that is not. */
        lost = (bflags & DOC_DERIVED) && !(aflags & DOC_DERIVED)
                   ? DOC_XF_B : DOC_XF_A;
        if (x->note != NULL)
            x->note(x->ctx, x->kind_of(x->ctx, 7), lost, (const u8 *)"reg", 3,
                    (lost == DOC_XF_A ? a : b) + 1, 2);
    }
    rc = after(x, DOC_XF_A, a, an, aflags, b, lost == DOC_XF_A);
    return rc != GE_OK ? rc
                       : after(x, DOC_XF_B, b, bn, bflags, a, lost == DOC_XF_B);
}

/* ---- helpers ---- */

static void add_r(DocOps *l, unsigned v, u8 flags)
{
    u8 op[3];

    op[0] = 'R';
    gus_put16(op + 1, (u16)v);
    CHECK_EQ(doc_ops_add(l, op, 3, flags), GE_OK);
}

static void add_c(DocOps *l, int doubled, unsigned k0, unsigned k1)
{
    static u8 stamp;
    u8 op[7];

    op[0] = 'C';
    op[1] = (u8)doubled;
    gus_put16(op + 2, (u16)k0);
    gus_put16(op + 4, (u16)k1);
    op[6] = ++stamp;
    CHECK_EQ(doc_ops_add(l, op, 7, 0), GE_OK);
}

static void add_1(DocOps *l, int kind, int level)
{
    u8 op[2];

    op[0] = (u8)kind;
    op[1] = (u8)level;
    CHECK_EQ(doc_ops_add(l, op, 2, 0), GE_OK);
}

/* Operation number i of the list; -1 if there is none. */
static int nth(const DocOps *l, int i, u8 *buf, u8 *flags)
{
    const u8 *p, *op;
    u16 off = 0, n = 0;

    if (i >= (int)l->n)
        return -1;
    p = (const u8 *)mem_lock(l->h);
    for (; i >= 0; i--)
        off = doc_ops_at(p, l->len, off, &op, &n, flags);
    memcpy(buf, op, n);
    mem_unlock(l->h);
    return off != 0 ? (int)n : -1;
}

static u32 sum(const DocOps *l)
{
    u32 crc = 0;

    if (l->h != 0) {
        crc = gus_crc32(0, (const u8 *)mem_lock(l->h), l->len);
        mem_unlock(l->h);
    }
    return crc;
}

/* doc_xf_over() for a part of a list, with and without work of its own, has to
 * give what doc_xf_lists() has given: rc and, if that is GE_OK, b. */
static u32 over_work[256];

static void over(const DocOps *a, const DocOps *b, DocOps *o, int room, int *rc)
{
    DocOps in = { 0, 0, 0 }, spare = { 0, 0, 0 };
    DocXf with;
    u16 off, end;
    u32 was;

    memset(&with, 0, sizeof with);
    with.work = room != 0 ? (u8 *)over_work : NULL;
    with.room = (u16)room;
    memset(o, 0, sizeof *o);
    CHECK_EQ(doc_ops_add(&in, (const u8 *)"Zfront", 6, 0), GE_OK);
    off = in.len;
    CHECK_EQ(doc_ops_append(&in, a), GE_OK);
    end = in.len;
    CHECK_EQ(doc_ops_add(&in, (const u8 *)"Zback", 5, 0), GE_OK);
    CHECK_EQ(doc_ops_append(o, b), GE_OK);
    was = sum(&in);
    *rc = doc_xf_over(toy_xf, &in, off, end, o, &spare, &with);
    CHECK_EQ(sum(&in), was);
    doc_ops_free(&in);
    doc_ops_free(&spare);
    CHECK_EQ(mem_locks(), 0);
}

static int lists(DocOps *a, DocOps *b)
{
    DocOps o[2];
    const long were = calls;
    int rc, i, rco[2];

    if (a->len + b->len > 4000)         /* as much memory as there is */
        return doc_xf_lists(toy_xf, a, b, NULL);
    over(a, b, &o[0], 0, &rco[0]);
    over(a, b, &o[1], sizeof over_work, &rco[1]);
    calls = were;
    rc = doc_xf_lists(toy_xf, a, b, NULL);
    for (i = 0; i < 2; i++) {
        /* Damage behind what made b nothing is not looked for. */
        if (rc != GE_FORMAT || rco[i] != GE_OK || o[i].n > 0)
            CHECK_EQ(rco[i], rc);
        if (rc == GE_OK)
            CHECK(o[i].len == b->len && o[i].n == b->n && sum(&o[i]) == sum(b));
        doc_ops_free(&o[i]);
    }
    return rc;
}

/* The transform is expected to give rc and not to touch the lists; nor does it
 * leave memory behind. */
static void unchanged(DocOps *a, DocOps *b, int rc)
{
    DocOps a0 = *a, b0 = *b;
    u32 sa = sum(a), sb = sum(b), used = mem_used();

    CHECK_EQ(lists(a, b), rc);
    CHECK(a->h == a0.h && a->len == a0.len && a->n == a0.n && sum(a) == sa);
    CHECK(b->h == b0.h && b->len == b0.len && b->n == b0.n && sum(b) == sb);
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(mem_locks(), 0);
}

static void done(DocOps *a, DocOps *b)
{
    doc_ops_free(a);
    doc_ops_free(b);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_locks(), 0);
    CHECK_EQ(mem_check(), GE_OK);
}

static int plain;               /* there are no fix-ups in the lists */

/* S, a, b' against S, b, a', and whether the later won. Returns what the transform returned. */
static int converge(DocOps *a, DocOps *b)
{
    Toy ab, ba;
    u16 later;
    int rc;

    ab.reg = 5000;              /* that no operation sets */
    ab.c[0] = 5;
    ab.c[1] = 1000;
    ba = ab;
    CHECK(toy_list(&ab, a));
    CHECK(toy_list(&ba, b));
    later = ba.reg;
    rc = lists(a, b);
    if (rc != GE_OK)
        return rc;
    CHECK(toy_list(&ab, b));
    CHECK(toy_list(&ba, a));
    CHECK(ab.reg == ba.reg && ab.c[0] == ba.c[0] && ab.c[1] == ba.c[1]);
    if (plain && later != 5000)
        CHECK_EQ(ab.reg, later);
    most = GUS_MAX(most, (long)GUS_MAX(a->n, b->n));
    return rc;
}

/* ---- tests ---- */

static void test_list(void)
{
    static const u8 bad[] = { 0, 2, 0, 'R', 0, 0 };
    static u8 big[DOC_OP_MAX];
    DocOps l = { 0, 0, 0 }, o = { 0, 0, 0 };
    const u8 *op;
    u8 buf[8], flags;
    u16 n;
    int i;

    CHECK_EQ(doc_ops_add(&l, big, 0, 0), GE_RANGE);
    CHECK_EQ(doc_ops_add(&l, big, DOC_OP_MAX + 1, 0), GE_RANGE);
    CHECK(l.h == 0 && l.n == 0);
    add_r(&l, 1, DOC_JOIN);
    add_r(&l, 2, DOC_DERIVED);
    CHECK_EQ(l.len, 12);
    CHECK_EQ(nth(&l, 1, buf, &flags), 3);
    CHECK(buf[0] == 'R' && buf[2] == 2 && flags == DOC_DERIVED);
    CHECK_EQ(nth(&l, 0, buf, &flags), 3);
    CHECK(buf[2] == 1 && flags == DOC_JOIN);
    doc_ops_free(&l);
    /* One block and no more. */
    for (i = 0; i < 3; i++)
        CHECK_EQ(doc_ops_add(&l, big, DOC_OP_MAX, 0), GE_OK);
    CHECK_EQ(doc_ops_add(&l, big, DOC_OP_MAX, 0), GE_TOOBIG);
    CHECK_EQ(l.n, 3);
    CHECK_EQ(l.len, 3 * (DOC_OP_MAX + 3));
    doc_ops_free(&l);
    /* Damaged records: cut off, of length 0, too long. */
    CHECK_EQ(doc_ops_at(bad, 5, 0, &op, &n, &flags), 5);
    CHECK_EQ(doc_ops_at(bad, 4, 0, &op, &n, &flags), 0);
    CHECK_EQ(doc_ops_at(bad, 3, 0, &op, &n, &flags), 0);
    CHECK_EQ(doc_ops_at(bad, 6, 5, &op, &n, &flags), 0);
    CHECK_EQ(doc_ops_at(bad, 6, 7, &op, &n, &flags), 0);
    add_r(&l, 1, 0);
    add_r(&l, 2, 0);
    add_r(&o, 3, 0);
    ((u8 *)mem_lock(l.h))[7] = 9;
    mem_unlock(l.h);
    unchanged(&l, &o, GE_FORMAT);
    unchanged(&o, &l, GE_FORMAT);
    done(&l, &o);
}

static void test_short(void)
{
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };
    u8 buf[8], flags;

    /* Against nothing nothing changes. */
    calls = 0;
    unchanged(&a, &b, GE_OK);
    add_r(&a, 1, 0);
    unchanged(&a, &b, GE_OK);
    unchanged(&b, &a, GE_OK);
    CHECK_EQ(calls, 0);
    /* One against one: the earlier loses and is nothing any more. */
    add_r(&b, 2, DOC_JOIN);
    CHECK_EQ(converge(&a, &b), GE_OK);
    CHECK(a.n == 0 && a.len == 0 && a.h == 0);
    CHECK_EQ(b.n, 1);
    CHECK_EQ(nth(&b, 0, buf, &flags), 3);
    CHECK(buf[2] == 2 && flags == DOC_JOIN);
    doc_ops_free(&b);
    /* The flags come to the type's function: a fix-up loses though later. */
    add_r(&a, 1, 0);
    add_r(&b, 2, DOC_DERIVED);
    CHECK_EQ(converge(&a, &b), GE_OK);
    CHECK(a.n == 1 && b.n == 0);
    done(&a, &b);
}

static void test_many(void)
{
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };
    u8 buf[8], flags;

    /* One operation becomes two, which go through the rest. */
    add_c(&a, 0, 7, 0);
    add_c(&b, 1, 0, 0);
    add_c(&b, 1, 0, 0);
    calls = 0;
    CHECK_EQ(converge(&a, &b), GE_OK);
    CHECK_EQ(calls, 3);
    CHECK(a.n == 2 && b.n == 2);
    CHECK_EQ(nth(&a, 0, buf, &flags), 7);
    CHECK_EQ(gus_get16(buf + 2), 16);
    CHECK_EQ(nth(&a, 1, buf, &flags), 7);
    CHECK_EQ(gus_get16(buf + 2), 12);
    doc_ops_free(&a);
    doc_ops_free(&b);
    /* The same on the other side. */
    add_c(&b, 0, 7, 0);
    add_c(&a, 1, 0, 0);
    add_c(&a, 1, 0, 0);
    CHECK_EQ(converge(&a, &b), GE_OK);
    CHECK(a.n == 2 && b.n == 2);
    doc_ops_free(&a);
    doc_ops_free(&b);
    /* Both sides become several. */
    add_c(&a, 2, 3, 0);
    add_c(&a, 2, 5, 0);
    add_c(&b, 1, 0, 7);
    add_c(&b, 1, 0, 9);
    add_r(&a, 1, 0);
    add_r(&b, 2, 0);
    CHECK_EQ(converge(&a, &b), GE_OK);
    CHECK(a.n > 3 && b.n > 3);
    doc_ops_free(&a);
    doc_ops_free(&b);
    /* Something that becomes nothing half-way: the rest is copied. */
    add_r(&a, 1, 0);
    add_c(&a, 0, 1, 1);
    add_r(&b, 2, DOC_DERIVED);
    add_r(&b, 3, 0);
    CHECK_EQ(converge(&a, &b), GE_OK);
    CHECK_EQ(a.n, 1);
    CHECK_EQ(b.n, 1);
    done(&a, &b);
}

static void test_refused(void)
{
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };

    /* In the last pair of all, when both lists have changed. */
    add_c(&a, 0, 3, 0);
    add_1(&a, 'Z', 0);
    add_c(&b, 1, 0, 0);
    add_1(&b, 'Z', 0);
    unchanged(&a, &b, DOC_XF_REFUSE);
    doc_ops_free(&b);
    add_c(&b, 1, 0, 0);
    add_1(&b, 'X', 0);
    unchanged(&a, &b, GE_FORMAT);
    doc_ops_free(&b);
    /* What emit did not take is an error even if nobody looks. */
    add_c(&b, 1, 0, 0);
    add_1(&b, 'Q', 0);
    unchanged(&a, &b, GE_RANGE);
    done(&a, &b);
}

/* How deep lists of 'E' get was worked out with a model of the procedure. */
static void test_depth(void)
{
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };
    int turn, last;

    for (turn = 0; turn < 2; turn++)
        for (last = 2; last <= 3; last++) {
            add_1(&a, 'E', 3);
            if (turn)
                add_1(&a, 'E', 0);
            add_1(&b, 'E', 1);
            add_1(&b, 'E', last);
            if (last == 2) {            /* exactly DOC_XF_DEPTH */
                CHECK_EQ(doc_xf_lists(toy_xf, &a, &b, NULL), GE_OK);
                CHECK(a.n > 2 && b.n > 2);
            } else {                    /* one more */
                unchanged(&a, &b, DOC_XF_REFUSE);
            }
            done(&a, &b);
        }
}

static int noted, noted_value;

static void on_note(void *ctx, int what, int loser, const u8 *key, u16 klen,
                    const u8 *value, u16 vlen)
{
    CHECK(ctx == (void *)&noted);
    CHECK(what == 42 && loser == DOC_XF_A && klen == 3 && vlen == 2);
    CHECK_MEM(key, "reg", 3);
    CHECK_EQ(mem_locks(), 2);
    noted_value = (int)gus_get16(value);
    noted++;
}

static int on_kind(void *ctx, u16 id)
{
    CHECK(ctx == (void *)&noted);
    return id == 7 ? 42 : -1;
}

static void test_hooks(void)
{
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };
    DocXf with;

    memset(&with, 0, sizeof with);
    with.note = on_note;
    with.kind_of = on_kind;
    with.ctx = &noted;
    add_r(&a, 300, 0);
    add_r(&b, 2, 0);
    add_r(&b, 3, 0);
    CHECK_EQ(doc_xf_lists(toy_xf, &a, &b, &with), GE_OK);
    CHECK_EQ(noted, 1);                 /* then a is nothing */
    CHECK_EQ(noted_value, 300);
    done(&a, &b);
}

/* Too little memory: an error, and everything as before, wherever it fails. */
static void test_memory(void)
{
    static u8 op[3000];
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };
    MemH fill[64];
    u16 left, got;
    int i, n, failed = 0, rc = GE_NOMEM;

    memset(op, 'x', sizeof op);
    memset(op, 0, 6);
    op[0] = 'C';
    op[3] = 3;
    for (i = 0; i < 3; i++) {
        CHECK_EQ(doc_ops_add(&a, op, 600, 0), GE_OK);
        add_c(&b, 1, 0, 0);
    }
    /* All memory is taken, but for `left` bytes more each time. */
    for (left = 100; rc == GE_NOMEM && left < 32000; left += 100) {
        MemH gap = mem_alloc(left);

        CHECK(gap != 0);
        for (n = 0; n < 64; n++) {
            got = mem_largest();
            fill[n] = got == 0 ? 0 : mem_alloc(got);
            if (fill[n] == 0)
                break;
        }
        CHECK(n < 64);
        mem_free(gap);
        {
            DocOps a0 = a, b0 = b;
            u32 sa = sum(&a), sb = sum(&b), used = mem_used();

            rc = doc_xf_lists(toy_xf, &a, &b, NULL);
            if (rc != GE_OK) {
                failed++;
                CHECK_EQ(rc, GE_NOMEM);
                CHECK(a.h == a0.h && a.len == a0.len && sum(&a) == sa);
                CHECK(b.h == b0.h && b.len == b0.len && sum(&b) == sb);
                CHECK_EQ(mem_used(), used);
            }
        }
        while (n-- > 0)
            mem_free(fill[n]);
        CHECK_EQ(mem_locks(), 0);
        CHECK_EQ(mem_check(), GE_OK);
    }
    CHECK_EQ(rc, GE_OK);
    CHECK(failed > 32);
    doc_ops_free(&a);
    doc_ops_free(&b);
    /* A list that outgrows its block. */
    for (i = 0; i < 8; i++)
        CHECK_EQ(doc_ops_add(&a, op, sizeof op, 0), GE_OK);
    add_c(&b, 1, 0, 0);
    unchanged(&a, &b, GE_TOOBIG);
    done(&a, &b);
}

/* A typed letter against another needs little, and nothing like the work of
 * two operations of the greatest length. */
static void test_small(void)
{
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };
    MemH fill[64], gap;
    u32 used;
    u16 got;
    int n;

    add_c(&a, 0, 3, 0);
    add_c(&b, 1, 0, 0);
    used = mem_used();
    mem_peak_reset();
    gap = mem_alloc(1000);
    for (n = 0; n < 64; n++) {
        got = mem_largest();
        fill[n] = got == 0 ? 0 : mem_alloc(got);
        if (fill[n] == 0)
            break;
    }
    CHECK(gap != 0 && n < 64);
    mem_free(gap);
    CHECK(mem_largest() < 1100);
    CHECK_EQ(converge(&a, &b), GE_OK);
    CHECK(a.n == 2 && b.n == 1);
    while (n-- > 0)
        mem_free(fill[n]);
    doc_ops_free(&a);
    doc_ops_free(&b);
    add_c(&a, 0, 3, 0);
    add_c(&b, 1, 0, 0);
    mem_peak_reset();
    CHECK_EQ(doc_xf_lists(toy_xf, &a, &b, NULL), GE_OK);
    printf("a small pair: %lu bytes\n", (unsigned long)(mem_peak() - used));
    CHECK(mem_peak() - used < 1000);
    done(&a, &b);
}

/* What the type's function may use, and that it can say that it is not enough. */
static void test_room(void)
{
    static u8 big[DOC_OP_MAX];
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };
    u16 need;
    int turn;

    for (turn = 0; turn < 2; turn++) {
        /* 3 and 3 bytes; then two of the greatest length. */
        u16 n = (u16)(turn ? DOC_OP_MAX : 3);
        u16 room = (u16)(turn ? 2 * DOC_OP_MAX : 2 * (3 + 3) + 512);

        big[0] = 'E';
        big[1] = 0;
        CHECK_EQ(doc_ops_add(&a, big, n, 0), GE_OK);
        for (need = room; need <= room + 1; need++) {
            big[0] = 'W';
            gus_put16(big + 1, need);
            CHECK_EQ(doc_ops_add(&b, big, n, 0), GE_OK);
            if (need == room)
                CHECK_EQ(doc_xf_lists(toy_xf, &a, &b, NULL), GE_OK);
            else
                unchanged(&a, &b, GE_TOOBIG);
            doc_ops_free(&b);
        }
        done(&a, &b);
    }
}

/* ---- random lists ---- */

static u32 seed = 20270101UL;

static unsigned rnd(unsigned n)
{
    seed = (seed * 1103515245UL + 12345UL) & 0xFFFFFFFFUL;
    return (unsigned)((seed >> 16) & 0x7FFF) % n;
}

static void random_list(DocOps *l)
{
    static const u8 lengths[] = { 0, 1, 1, 2, 2, 3, 4, 6 };
    int n = lengths[rnd(8)];

    while (n-- > 0)
        switch (rnd(8)) {
        case 0: case 1:
            add_r(l, rnd(1000), (u8)(!plain && rnd(2) ? DOC_DERIVED : 0));
            break;
        case 2:
            add_c(l, 1 + (int)rnd(7), 0, 0);
            break;
        case 3:
            add_c(l, (int)rnd(8), rnd(9), rnd(9));
            break;
        default:
            add_c(l, 0, rnd(9), rnd(9));
        }
}

static void test_random(void)
{
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };
    long i, before = gt_fails;
    int rc;

    calls = most = 0;
    for (i = 0; i < PAIRS && gt_fails == before; i++) {
        plain = (int)(i & 1);
        random_list(&a);
        random_list(&b);
        rc = converge(&a, &b);
        CHECK_EQ(rc, GE_OK);            /* nor is any too deep */
        doc_ops_free(&a);
        doc_ops_free(&b);
    }
    if (gt_fails != before)
        printf("pair %ld\n", i - 1);
    CHECK(most > 6);
    printf("%ld pairs of lists, %ld calls, longest %ld\n", i,
           calls, most);
    done(&a, &b);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(120000UL, 90000UL, 0) != GE_OK)
        return 1;
    GT_RUN(test_list);
    GT_RUN(test_short);
    GT_RUN(test_many);
    GT_RUN(test_refused);
    GT_RUN(test_depth);
    GT_RUN(test_hooks);
    GT_RUN(test_memory);
    GT_RUN(test_small);
    GT_RUN(test_room);
    GT_RUN(test_random);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
