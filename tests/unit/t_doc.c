/* t_doc.c -- gusdoc: opening, changing, undo, saving, listeners. */
#include "t_doctoy.h"

#ifdef GUS_HOST
#define MANY 20000
#else
#define MANY 700
#endif

static void test_basic(void)
{
    DocOpenInfo info;
    Doc *d;

    wipe("a.ty");
    CHECK_EQ(doc_open(&d, &toy_type, "a.ty", 0, &info), GE_NOTFOUND);
    CHECK(d == NULL);
    CHECK_EQ(fsize(side("a.ty", 'l')), -1);
    CHECK_EQ(doc_open(&d, &toy_type, NULL, 0, &info), GE_RANGE);

    d = open_ok("a.ty", DOC_CREATE, &info);
    CHECK(!info.read_only && !info.recovered && !info.journal_dropped);
    CHECK_STR(doc_path(d), "a.ty");
    CHECK(doc_type(d) == &toy_type);
    CHECK(!doc_modified(d) && !doc_read_only(d));
    CHECK(held("a.ty"));
    CHECK_EQ(fsize(side("a.ty", 'l')) > 0, os_names_83());
    CHECK_EQ(ins(d, 0, "hello world", 0), GE_OK);
    CHECK_EQ(del(d, 0, 6, 0), GE_OK);
    CHECK_STR(text(d), "world");
    CHECK(doc_modified(d));
    CHECK_EQ(doc_revision(d), 2);
    CHECK_EQ(del(d, 3, 9, 0), GE_RANGE);        /* refused, no trace */
    CHECK_EQ(doc_revision(d), 2);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK(!doc_modified(d));
    CHECK_EQ(fsize(side("a.ty", 't')), -1);
    doc_close(d);
    CHECK(!held("a.ty"));
    CHECK_EQ(fsize(side("a.ty", 'l')), -1);
    CHECK(fsize(side("a.ty", 'j')) > 0);        /* the history stays */

    d = open_ok("a.ty", 0, &info);
    CHECK(!info.recovered && !info.journal_dropped && !info.read_only);
    CHECK_STR(text(d), "world");
    CHECK_EQ(doc_revision(d), 2);
    CHECK(!doc_modified(d) && !doc_can_undo(d) && !doc_can_redo(d));
    doc_close(d);
    check_clean("a.ty");
}

static void test_created_only(void)
{
    Doc *d;

    wipe("b.ty");
    d = open_ok("b.ty", DOC_CREATE, NULL);
    doc_close(d);
    CHECK_EQ(fsize("b.ty"), -1);
    CHECK_EQ(fsize(side("b.ty", 'j')), -1);     /* history of nothing */
    CHECK_EQ(fsize(side("b.ty", 'l')), -1);
    check_clean("b.ty");
}

static void test_bad_file(void)
{
    Doc *d;

    wipe("bad.ty");
    put_file("bad.ty", "nonsense\n", 9);
    CHECK_EQ(doc_open(&d, &toy_type, "bad.ty", 0, NULL), GE_FORMAT);
    CHECK_EQ(fsize(side("bad.ty", 'l')), -1);
    CHECK_EQ(fsize(side("bad.ty", 'j')), -1);
    CHECK_EQ(doc_open(&d, &toy_type, ".", 0, NULL), GE_PERM);
    check_clean("bad.ty");
}

static void test_undo(void)
{
    Doc *d;

    make_doc("u.ty", "base");
    d = open_ok("u.ty", 0, NULL);
    CHECK_EQ(doc_undo(d), GE_NOTFOUND);
    CHECK_EQ(doc_redo(d), GE_NOTFOUND);
    ins(d, 4, "1", 0);
    ins(d, 5, "2", DOC_JOIN);
    ins(d, 6, "3", DOC_JOIN);
    del(d, 0, 2, 0);
    CHECK_STR(text(d), "se123");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "base123");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "base");
    CHECK(!doc_modified(d));                    /* back to the saved state */
    CHECK(!doc_can_undo(d) && doc_can_redo(d));
    CHECK_EQ(doc_undo(d), GE_NOTFOUND);         /* the open state, no further */
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_STR(text(d), "base123");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_STR(text(d), "se123");
    CHECK_EQ(doc_redo(d), GE_NOTFOUND);
    CHECK_EQ(doc_undo(d), GE_OK);
    /* JOIN after an undo cannot join; it also clears the redo list. */
    CHECK_EQ(ins(d, 0, "x", DOC_JOIN), GE_OK);
    CHECK(!doc_can_redo(d));
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "base123");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_STR(text(d), "xbase123");
    /* doc_undo_break splits joined operations. */
    ins(d, 0, "a", 0);
    doc_undo_break(d);
    ins(d, 0, "b", DOC_JOIN);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "axbase123");
    /* NOUNDO operations are left alone. */
    ins(d, 9, "!", DOC_NOUNDO);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "xbase123!");
    CHECK(doc_modified(d));
    doc_discard(d);
    check_clean("u.ty");
}

static void test_undo_across_save(void)
{
    Doc *d;

    make_doc("s.ty", "");
    d = open_ok("s.ty", 0, NULL);
    ins(d, 0, "one", 0);
    ins(d, 3, "two", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    ins(d, 6, "three", DOC_JOIN);               /* a save ends the step */
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "onetwo");
    CHECK(!doc_modified(d));
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK(doc_modified(d));
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK(!doc_modified(d));
    /* Leaving the branch the saved state was on. */
    CHECK_EQ(doc_undo(d), GE_OK);
    ins(d, 0, "z", 0);
    CHECK(doc_modified(d));
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK(doc_modified(d));
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    d = open_ok("s.ty", 0, NULL);
    CHECK_STR(text(d), "one");
    doc_close(d);
    check_clean("s.ty");
}

/* Undone changes leave nothing to recover. */
static void test_close_undone(void)
{
    DocOpenInfo info;
    Doc *d;

    make_doc("c.ty", "keep");
    d = open_ok("c.ty", 0, NULL);
    ins(d, 0, "x", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK(!doc_modified(d));
    doc_close(d);
    d = open_ok("c.ty", 0, &info);
    CHECK(!info.recovered);
    CHECK_STR(text(d), "keep");
    CHECK_EQ(doc_revision(d), 1);
    doc_close(d);
    check_clean("c.ty");
}

/* Pseudo-random numbers, the same on every target. */
static u16 rnd(u16 n)
{
    static u32 seed = 12345;

    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16) % n);
}

/* Many edits in steps of random length, all the way back and forth. */
static void test_undo_random(void)
{
    static u8 end[TOY_MAX];
    u16 endlen;
    Toy *t;
    Doc *d;
    u32 clock = 0;
    int i;

    make_doc("r.ty", "The quick brown fox");
    d = open_ok("r.ty", 0, NULL);
    t = (Toy *)doc_model(d);
    for (i = 0; i < MANY; i++) {
        char s[20];
        u16 k = (u16)(1 + rnd(18));
        int join = rnd(3) ? DOC_JOIN : 0;

        if (t->len > 5000 || (t->len > 40 && rnd(2))) {
            CHECK_EQ(del(d, rnd((u16)(t->len - 30)), (u16)(k + 10), join),
                     GE_OK);
        } else {
            memset(s, 'a' + i % 26, k);
            s[k] = '\0';
            CHECK_EQ(ins(d, rnd((u16)(t->len + 1)), s, join), GE_OK);
        }
        if (rnd(20) == 0)
            doc_tick(d, clock += 1000);
        if (rnd(25) == 0) {
            CHECK_EQ(doc_undo(d), GE_OK);
            if (rnd(2))
                CHECK_EQ(doc_redo(d), GE_OK);
        }
    }
    endlen = t->len;
    memcpy(end, t->data, endlen);
    while (doc_can_undo(d))
        if (doc_undo(d) != GE_OK) {
            CHECK(0);
            break;
        }
    CHECK_STR(text(d), "The quick brown fox");
    CHECK(!doc_modified(d));
    while (doc_can_redo(d))
        if (doc_redo(d) != GE_OK) {
            CHECK(0);
            break;
        }
    CHECK_EQ(t->len, endlen);
    CHECK_MEM(t->data, end, endlen);
    doc_discard(d);
    check_clean("r.ty");
}

/* One step of more operations than the small ring holds, with and without
 * memory for a bigger one. */
static void test_long_step(void)
{
    MemH hog[8];
    Doc *d;
    int i, n, pass;

    make_doc("l.ty", "");
    d = open_ok("l.ty", 0, NULL);
    ins(d, 0, "first", 0);
    for (i = 0; i < 300; i++)
        ins(d, (u16)(i % 5), i & 1 ? "ab" : "c", i ? DOC_JOIN : 0);
    for (pass = 0; pass < 2; pass++) {
        n = 0;
        if (pass)
            while (n < 8 && mem_largest() > 300 &&
                   (hog[n] = mem_alloc((u16)(mem_largest() - 16))) != 0)
                n++;
        CHECK_EQ(doc_undo(d), GE_OK);
        CHECK_STR(text(d), "first");
        while (n > 0)
            mem_free(hog[--n]);
        CHECK_EQ(doc_redo(d), GE_OK);
        CHECK_EQ(((Toy *)doc_model(d))->len, 455);
    }
    doc_discard(d);
    check_clean("l.ty");
}

/* A failure in the middle of a step leaves the document as it was. */
static void test_undo_failure(void)
{
    Doc *d;

    make_doc("f.ty", "");
    d = open_ok("f.ty", 0, NULL);
    ins(d, 0, "a", 0);
    ins(d, 1, "b", DOC_JOIN);
    ins(d, 2, "c", DOC_JOIN);
    ins(d, 3, "d", DOC_JOIN);
    toy_fail = 3;
    CHECK_EQ(doc_undo(d), GE_NOMEM);
    CHECK_STR(text(d), "abcd");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "");
    toy_fail = 4;
    CHECK_EQ(doc_redo(d), GE_NOMEM);
    CHECK_STR(text(d), "");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_STR(text(d), "abcd");
    toy_fail = 1;
    CHECK_EQ(ins(d, 0, "x", 0), GE_NOMEM);
    CHECK_STR(text(d), "abcd");
    doc_flush(d);
    doc_abandon(d);                 /* and the journal tells the same story */
    d = open_ok("f.ty", 0, NULL);
    CHECK_STR(text(d), "abcd");
    doc_discard(d);
    check_clean("f.ty");
}

/* The oldest steps go when the index is full. */
static void test_undo_limit(void)
{
#ifdef GUS_HOST
    Doc *d;
    int i, n = 0;

    make_doc("m.ty", "");
    d = open_ok("m.ty", 0, NULL);
    CHECK_EQ(doc_save(d), GE_OK);
    for (i = 0; i < UNDO_MAX + 10; i++) {
        ins(d, 0, "x", 0);
        del(d, 0, 1, DOC_JOIN);
    }
    while (doc_undo(d) == GE_OK)
        n++;
    CHECK_EQ(n, UNDO_MAX / 2 + 10);
    CHECK(doc_modified(d));         /* the saved state was forgotten */
    doc_discard(d);
    check_clean("m.ty");
#endif
}

/* ---- big operations and a full disk ---- */

static u8 bigop[4005];

static int big_insert(Doc *d, u16 n, u8 c)
{
    bigop[0] = 'I';
    gus_put16(bigop + 1, 0);
    gus_put16(bigop + 3, n);
    memset(bigop + 5, c, n);
    return doc_apply(d, bigop, (u16)(n + 5), 0);
}

static void test_big_ops(void)
{
    DocOpenInfo info;
    OsFile keep;
    Toy *t;
    Doc *d;

    make_doc("g.ty", "end");
    d = open_ok("g.ty", 0, NULL);
    t = (Toy *)doc_model(d);
    ins(d, 0, "small", 0);
    CHECK_EQ(big_insert(d, 4000, 'B'), GE_OK);
    CHECK_EQ(del(d, 1, 3990, 0), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(t->len, 4008);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "smallend");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(t->len, 4008);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    /* The journal cannot be written: the change is refused. */
    keep = d->j.f;
    d->j.f = 60;
    CHECK(big_insert(d, 3000, 'C') < 0);
    CHECK_STR(text(d), "smallend");
    CHECK(doc_can_undo(d) && doc_can_redo(d));
    d->j.f = keep;
    CHECK_EQ(big_insert(d, 3000, 'D'), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    d = open_ok("g.ty", 0, &info);
    CHECK(info.recovered && !info.journal_dropped);
    t = (Toy *)doc_model(d);
    CHECK_EQ(t->len, 3008);
    CHECK(t->data[0] == 'D' && t->data[2999] == 'D' && t->data[3000] == 's');
    doc_discard(d);
    check_clean("g.ty");
}

/* ---- listeners ---- */

typedef struct Heard {
    int calls, origin, busy;
    u8 op[32];
    u16 n;
    int tag;
} Heard;

static int order[8], order_n;

static void hear(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    Heard *h = (Heard *)ctx;

    h->calls++;
    h->origin = origin;
    h->n = n;
    memcpy(h->op, op, GUS_MIN(n, sizeof h->op));
    h->busy = ins(d, 0, "no", 0) == GE_BUSY && doc_undo(d) == GE_BUSY &&
              doc_redo(d) == GE_BUSY && doc_save(d) == GE_BUSY;
    if (order_n < 8)
        order[order_n++] = h->tag;
}

static void hear_once(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    hear(ctx, d, op, n, origin);
    doc_unlisten(d, hear_once, ctx);
}

static void test_listeners(void)
{
    static Heard h[3];
    Doc *d;
    int i;

    for (i = 0; i < 3; i++)
        h[i].tag = i;
    make_doc("h.ty", "text");
    d = open_ok("h.ty", 0, NULL);
    CHECK_EQ(doc_listen(d, hear, &h[0]), GE_OK);
    CHECK_EQ(doc_listen(d, hear_once, &h[1]), GE_OK);
    CHECK_EQ(doc_listen(d, hear, &h[2]), GE_OK);
    del(d, 1, 2, 0);
    CHECK_EQ(order_n, 3);
    CHECK(order[0] == 0 && order[1] == 1 && order[2] == 2);
    CHECK_EQ(h[0].origin, DOC_FROM_LOCAL);
    CHECK_EQ(h[0].n, 7);                        /* the full form */
    CHECK_MEM(h[0].op, "d\0\1\0\2ex", 7);
    CHECK(h[0].busy && h[2].busy);
    CHECK_STR(text(d), "tt");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(h[2].origin, DOC_FROM_UNDO);
    CHECK_MEM(h[2].op, "I\0\1\0\2ex", 7);
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(h[2].origin, DOC_FROM_REDO);
    CHECK_MEM(h[2].op, "d\0\1\0\2ex", 7);
    CHECK_EQ(h[0].calls, 3);
    CHECK_EQ(h[1].calls, 1);                    /* removed itself */
    CHECK_EQ(h[2].calls, 3);
    doc_unlisten(d, hear, &h[0]);
    ins(d, 0, "q", 0);
    CHECK_EQ(h[0].calls, 3);
    CHECK_EQ(h[2].calls, 4);
    for (i = 1; i < DOC_LISTEN_MAX; i++)
        CHECK_EQ(doc_listen(d, hear, &h[0]), GE_OK);
    CHECK_EQ(doc_listen(d, hear, &h[0]), GE_NOMEM);
    doc_discard(d);
    check_clean("h.ty");
}

/* ---- saving ---- */

static void test_save_as(void)
{
    DocOpenInfo info;
    Doc *d, *e;

    make_doc("o.ty", "old");
    make_doc("held.ty", "held");
    wipe("n.ty");
    d = open_ok("o.ty", 0, NULL);
    e = open_ok("held.ty", 0, NULL);
    ins(d, 3, "+new", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    CHECK_EQ(doc_save_as(d, "held.ty"), GE_LOCKED);
    CHECK_STR(doc_path(d), "o.ty");
    CHECK(doc_modified(d));
    doc_close(e);
    CHECK_EQ(doc_save_as(d, "n.ty"), GE_OK);
    CHECK_STR(doc_path(d), "n.ty");
    CHECK(!doc_modified(d));
    CHECK(!held("o.ty") && held("n.ty"));
    /* Undo goes on working in the new journal. */
    ins(d, 0, "*", 0);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK(!doc_modified(d));
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "old");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_STR(text(d), "old+new");
    CHECK_EQ(doc_save_as(d, "n.ty"), GE_OK);    /* the same: a plain save */
    doc_close(d);
    /* The old document is as it was last saved. */
    d = open_ok("o.ty", 0, &info);
    CHECK(!info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "old");
    doc_close(d);
    d = open_ok("n.ty", 0, &info);
    CHECK(!info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "old+new");
    doc_close(d);
    /* A read-only document can be saved elsewhere, then edited. */
    d = open_ok("n.ty", DOC_READONLY, NULL);
    CHECK_EQ(doc_save_as(d, "o.ty"), GE_OK);
    CHECK_EQ(ins(d, 0, "1", 0), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    doc_close(d);
    CHECK_EQ(doc_open(&d, &toy_type, "o.ty", 0, &info), GE_OK);
    CHECK(!info.journal_dropped && !info.recovered);
    CHECK_STR(text(d), "old+new");
    doc_close(d);
    wipe("held.ty");
    wipe("n.ty");
    check_clean("o.ty");
}

static void test_untitled(void)
{
    char tmp[GUS_PATH_MAX];
    DocOpenInfo info;
    Doc *d;

    wipe("t.ty");
    d = open_ok(NULL, DOC_CREATE, &info);
    CHECK_STR(doc_path(d), "");
    CHECK(!info.read_only);
    gus_strlcpy(tmp, d->jpath, sizeof tmp);
    CHECK(fsize(tmp) >= 0);
    ins(d, 0, "abc", 0);
    ins(d, 3, "def", 0);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "abc");
    CHECK_EQ(doc_save(d), GE_NOTFOUND);
    CHECK_EQ(doc_save_as(d, "t.ty"), GE_OK);
    CHECK_EQ(fsize(tmp), -1);
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_STR(text(d), "abcdef");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    d = open_ok("t.ty", 0, &info);
    CHECK(!info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "abc");
    doc_close(d);
    /* Closed without a name: nothing stays behind. */
    d = open_ok(NULL, DOC_CREATE, NULL);
    gus_strlcpy(tmp, d->jpath, sizeof tmp);
    ins(d, 0, "gone", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_close(d);
    CHECK_EQ(fsize(tmp), -1);
    check_clean("t.ty");
}

static void test_batch(void)
{
    static u8 buf[64];
    IoWr w;
    Doc *d;

    wipe("j.ty");
    d = open_ok("j.ty", DOC_CREATE | DOC_NOJOURNAL, NULL);
    CHECK_EQ(fsize(side("j.ty", 'l')), -1);
    CHECK_EQ(ins(d, 0, "batch", 0), GE_OK);
    CHECK(!doc_can_undo(d) && doc_modified(d));
    CHECK_EQ(doc_undo(d), GE_NOTFOUND);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK(!doc_modified(d));
    CHECK_EQ(fsize(side("j.ty", 'j')), -1);
    io_wr_mem(&w, buf, sizeof buf);
    CHECK_EQ(doc_write(d, &w, 1), GE_OK);
    CHECK_EQ(w.len, 12);
    CHECK_MEM(buf, "toy 1\r\nbatch", 12);
    io_wr_mem(&w, buf, 4);
    CHECK_EQ(doc_write(d, &w, 0), GE_TOOBIG);
    doc_close(d);
    check_clean("j.ty");
}

/* Length of the journal including what is still in memory. */
static u32 journal_bytes(const Doc *d)
{
    return d->j.size + d->j.len;
}

/* What one inserted character costs in the journal, and when the entries are
 * written and forced to disk. The clock is ours. */
static void test_tick(void)
{
    Doc *d;
    u32 t = 100000UL, before, syncs;
    long size;
    int i;

    make_doc("k.ty", "");
    syncs = jr_syncs;
    d = open_ok("k.ty", 0, NULL);
    CHECK(held("k.ty") && d->later);
    if (os_names_83()) {
        /* Opening leaves two things for the first pauses; the lock is not
         * one of them. */
        CHECK_EQ(fsize(side("k.ty", 'j')), -1);
        doc_tick(d, t);
        CHECK(d->lock_new);
        doc_tick(d, t += 500);
        CHECK(!d->lock_new && d->j.f < 0);
        doc_tick(d, t += 250);
        CHECK(!d->later);
    } else {
        /* The journal is there, and as long as nothing is changed there is
         * nothing to write or to force to disk. */
        size = fsize(side("k.ty", 'j'));
        CHECK(size > 0 && size == (long)d->j.size);
        doc_tick(d, t);
        doc_tick(d, t += 500);
        doc_tick(d, t += 5000);
        CHECK(d->later && d->j.len == 0);
        /* Nor does the first change wait for the disk. */
        ins(d, 0, "a", 0);
        CHECK(!d->later && d->j.len > 0);
        CHECK_EQ(d->j.size, size);
        CHECK_EQ(jr_syncs, syncs);
        doc_tick(d, t);
        doc_tick(d, t += 500);
        CHECK(d->j.len == 0 && (long)d->j.size > size);
        CHECK_EQ(jr_syncs, syncs + 1);
    }
    CHECK_EQ(doc_save(d), GE_OK);
    doc_tick(d, t += 250);
    doc_tick(d, t += 500);
    size = (long)d->j.size;
    CHECK(size > 0);
    before = journal_bytes(d);
    syncs = jr_syncs;
    doc_tick(d, t += 10000);                    /* nothing to do */
    CHECK_EQ(jr_syncs, syncs);
    ins(d, 0, "x", 0);
    printf("one character: %lu bytes of journal\n",
           (unsigned long)(journal_bytes(d) - before));
    CHECK_EQ(journal_bytes(d) - before, 19);
    CHECK_EQ(d->j.size, size);
    /* A pause: 500 ms after the tick that found the entry. */
    doc_tick(d, t += 1000);
    doc_tick(d, t + 499);
    CHECK_EQ(d->j.size, size);
    CHECK_EQ(jr_syncs, syncs);
    doc_tick(d, t += 500);
    CHECK_EQ(d->j.size, size + 19);
    CHECK(!d->j.unsynced);
    CHECK_EQ(jr_syncs, ++syncs);
    /* emu2 shows the size of a file being written one write late. */
    if (!os_names_83())
        CHECK_EQ(fsize(side("k.ty", 'j')), size + 19);
    doc_tick(d, t += 5000);
    CHECK_EQ(jr_syncs, syncs);
    /* Typing without a pause, a key and a tick every 250 ms: written after a
     * second, forced after five, and again five seconds later. */
    for (i = 0; i <= 41; i++) {
        ins(d, 0, "y", 0);
        doc_tick(d, t + (u32)i * 250);
        if (i == 3)
            CHECK_EQ(d->j.size, size + 19);
        if (i == 4)
            CHECK_EQ(d->j.size, size + 19 + 5 * 19);
        if (i == 19)
            CHECK_EQ(jr_syncs, syncs);
        if (i == 20 || i == 40)
            CHECK_EQ(jr_syncs, syncs + 1);
    }
    CHECK_EQ(jr_syncs, syncs + 2);
    syncs = jr_syncs;
    /* doc_flush waits for nothing. */
    ins(d, 0, "z", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    CHECK(d->j.len == 0 && !d->j.unsynced);
    CHECK_EQ(jr_syncs, syncs + 1);
    /* A clock that wraps. */
    ins(d, 0, "w", 0);
    doc_tick(d, 0xFFFFFF00UL);
    CHECK_EQ(jr_syncs, syncs + 1);
    doc_tick(d, 0x100UL);
    CHECK_EQ(jr_syncs, syncs + 2);
    doc_discard(d);
    CHECK_EQ(fsize(side("k.ty", 'j')), size);
    check_clean("k.ty");
}

static int no_save(void *model, IoWr *w, int crlf)
{
    (void)model;
    (void)crlf;
    io_puts(w, "half a file");
    return GE_IO;
}

/* A save that fails leaves the old file, also where the temporary name would
 * be the file's own (NOTES.TXT on DOS). */
static void test_save_failure(void)
{
    static DocType broken;
    Doc *d;

    broken = toy_type;
    broken.save = no_save;
    make_doc("s.txt", "text");
    CHECK_EQ(doc_open(&d, &broken, "s.txt", 0, NULL), GE_OK);
    ins(d, 0, "more ", 0);
    CHECK_EQ(doc_save(d), GE_IO);
    CHECK(doc_modified(d));
    doc_discard(d);
    d = open_ok("s.txt", 0, NULL);
    CHECK_STR(text(d), "text");
    doc_close(d);
    CHECK_EQ(fsize(side("s.txt", '$')), -1);
    check_clean("s.txt");
}

/* The type reads less than the file has: the journal still matches. */
static int short_load(void **model, IoRd *r)
{
    char line[32];

    io_get_line(r, line, sizeof line, NULL);
    return toy_create(model);
}

static void test_partial_load(void)
{
    static DocType lazy;
    DocOpenInfo info;
    Doc *d;

    lazy = toy_type;
    lazy.load = short_load;
    make_doc("q.ty", "");
    d = open_ok("q.ty", 0, NULL);
    big_insert(d, 3000, 'q');
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    CHECK_EQ(doc_open(&d, &lazy, "q.ty", 0, &info), GE_OK);
    CHECK(!info.journal_dropped && !info.recovered);
    doc_close(d);
    check_clean("q.ty");
}

/* Saving keeps the permissions of the file. */
static void test_mode(void)
{
#ifdef GUS_HOST
    Doc *d;

    make_doc("p.ty", "text");
    CHECK_EQ(os_run("chmod 640 p.ty", NULL, NULL), 0);
    d = open_ok("p.ty", 0, NULL);
    ins(d, 0, "x", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(os_run("test $(stat -c %a p.ty) = 640", NULL, NULL), 0);
    doc_close(d);
    check_clean("p.ty");
#endif
}

/* ---- saving in two stages ---- */

static u32 when;

/* Lets the user pause. */
static void pause_for(Doc *d, u32 ms)
{
    doc_tick(d, when += 1);
    doc_tick(d, when += ms);
}

/* The text in the file as it is on the disk, without its first line. */
static const char *on_disk(const char *path)
{
    static char buf[400];
    OsFile f = os_open(path, OS_RD);
    char *p;
    i16 n = f < 0 ? 0 : os_read(f, buf, sizeof buf - 1);

    if (f >= 0)
        os_close(f);
    buf[n < 0 ? 0 : n] = '\0';
    p = strchr(buf, '\n');
    return p != NULL ? p + 1 : "(nothing)";
}

/* What someone else who opens the document gets. */
static const char *by_others(const char *path, int flags)
{
    static char s[512];
    DocOpenInfo info;
    Doc *d = open_ok(path, flags, &info);

    CHECK(!info.recovered && !doc_modified(d));
    gus_strlcpy(s, text(d), sizeof s);
    doc_close(d);
    return s;
}

static int stop_it;             /* progress says so */
static int told[6];

static int tell(int what, u16 permille)
{
    CHECK(what > 0 && what < 6 && permille <= 1000);
    told[what]++;
    return stop_it && permille < 1000;
}

static void test_stages(void)
{
    Doc *d;

    make_doc("s.ty", "old");
    d = open_ok("s.ty", 0, NULL);
    CHECK_EQ(ins(d, 3, "+new", 0), GE_OK);
    CHECK(doc_modified(d));
    CHECK_EQ(doc_save_begin(d), GE_OK);
    CHECK(!doc_modified(d) && doc_saving(d));
    CHECK_EQ(doc_save_error(d), GE_OK);
    CHECK_STR(on_disk("s.ty"), "old");
    to_disk(d);
    CHECK_STR(by_others("s.ty", DOC_READONLY), "old+new");
    CHECK_STR(by_others("s.ty", DOC_NOJOURNAL | DOC_READONLY), "old+new");
    CHECK_EQ(doc_idle(d), 0);                   /* no pause yet */
    /* What is typed meanwhile is not in the file. */
    CHECK_EQ(ins(d, 0, "later ", 0), GE_OK);
    pause_for(d, 600);
    CHECK_EQ(doc_idle(d), 1);
    CHECK_EQ(ins(d, 0, "much ", 0), GE_OK);
    CHECK_EQ(doc_idle(d), 0);
    CHECK_STR(text(d), "much later old+new");
    pause_for(d, 600);
    CHECK(idle_all(d) > 2);
    CHECK(!doc_saving(d) && doc_modified(d));
    CHECK_STR(on_disk("s.ty"), "old+new");
    CHECK_STR(text(d), "much later old+new");
    CHECK_EQ(fsize(side("s.ty", 't')), -1);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK(!doc_modified(d));
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "old");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_STR(text(d), "later old+new");
    doc_discard(d);
    CHECK_STR(by_others("s.ty", 0), "old+new");

    /* Closed at once: the file is completed, with or without later work. */
    d = open_ok("s.ty", 0, NULL);
    CHECK_EQ(del(d, 0, 4, 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    CHECK_EQ(ins(d, 0, "x", 0), GE_OK);
    CHECK_EQ(ins(d, 2, "y", 0), GE_OK);
    doc_discard(d);
    CHECK_STR(on_disk("s.ty"), "new");
    CHECK_STR(by_others("s.ty", 0), "new");

    /* A type without steps, a new document, one without a journal. */
    toy_use = &toy_plain;
    d = open_ok("s.ty", 0, NULL);
    CHECK_EQ(ins(d, 0, "at once ", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    CHECK(!doc_saving(d) && !doc_modified(d));
    CHECK_STR(on_disk("s.ty"), "at once new");
    doc_close(d);
    toy_use = &toy_type;
    wipe("s.ty");
    d = open_ok("s.ty", DOC_CREATE, NULL);
    CHECK_EQ(ins(d, 0, "first", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    CHECK(!doc_saving(d));
    CHECK_STR(on_disk("s.ty"), "first");
    doc_close(d);
    check_clean("s.ty");
}

/* Completing in the foreground: by request, by too many changes, by too many
 * saves; and Esc. */
static void test_finish(void)
{
    char s[20];
    Doc *d;
    int i;

    make_doc("f.ty", "");
    d = open_ok("f.ty", 0, NULL);
    for (i = 0; i < 40; i++)
        CHECK_EQ(ins(d, 0, "0123456789012345678901234567890123456789", 0),
                 GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    doc_progress_set(tell);
    stop_it = 1;
    CHECK_EQ(ins(d, 0, "!", 0), GE_OK);
    CHECK_EQ(doc_settle("f.ty"), GE_CANCEL);
    CHECK(told[DOC_P_SAVE] >= 2 && doc_saving(d));
    CHECK_EQ(fsize(side("f.ty", 't')), -1);
    CHECK_EQ(text(d)[0], '!');
    /* Closing cannot do more: the next opening has it still to do. */
    doc_discard(d);
    CHECK(fsize("f.ty") < 20);
    CHECK_EQ(doc_settle("f.ty"), GE_BUSY);
    stop_it = 0;
    d = open_ok("f.ty", 0, NULL);
    CHECK(doc_saving(d) && !doc_modified(d));
    CHECK_EQ(doc_settle("f.ty"), GE_OK);
    CHECK(!doc_saving(d));
    CHECK(fsize("f.ty") > 1600);
    CHECK_EQ(doc_settle("f.ty"), GE_OK);

    /* Changes in many places. */
    CHECK_EQ(doc_save_begin(d), GE_OK);
    for (i = 0; doc_saving(d) && i < 50; i++)
        CHECK_EQ(ins(d, (u16)(i * 3), "#", 0), GE_OK);
    CHECK_EQ(i, TAKE_OPS + 1);
    CHECK(strchr(on_disk("f.ty"), '#') == NULL);
    CHECK_EQ(text(d)[0], '#');
    /* So many saves in a row that slices never come to an end. */
    for (i = 0; i < 4; i++) {
        gus_fmt(s, sizeof s, "%d.", i);
        CHECK_EQ(ins(d, 0, s, 0), GE_OK);
        CHECK_EQ(doc_save_begin(d), GE_OK);
        CHECK_EQ(doc_saving(d), i < 3);
    }
    CHECK_EQ(strncmp(on_disk("f.ty"), "3.2.1.0.#", 9), 0);
    doc_progress_set(NULL);
    doc_close(d);
    check_clean("f.ty");
}

static void test_late(void)
{
    char tmp[GUS_PATH_MAX];
    Doc *d;
    int i;

    /* A user who never pauses. */
    make_doc("p.ty", "a");
    d = open_ok("p.ty", 0, NULL);
    CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    CHECK_EQ(ins(d, 0, "c", 0), GE_OK);
    for (i = 0; doc_saving(d) && i < 400; i++) {
        d->j.fresh = 1;
        doc_tick(d, when += 200);
        doc_idle(d);
    }
    CHECK(i > 145 && i < 165);
    CHECK_STR(on_disk("p.ty"), "ba");
    CHECK_STR(text(d), "cba");

    /* The file cannot be written: the document is safe all the same. */
    CHECK_EQ(doc_save_begin(d), GE_OK);
    gus_strlcpy(tmp, side("p.ty", 't'), sizeof tmp);
    CHECK_EQ(os_mkdir(tmp), GE_OK);
    pause_for(d, 600);
    idle_all(d);
    CHECK(doc_saving(d) && doc_save_error(d) != GE_OK && !doc_modified(d));
    to_disk(d);
    CHECK_STR(by_others("p.ty", DOC_READONLY), "cba");
    CHECK_EQ(ins(d, 0, "d", 0), GE_OK);
    CHECK_EQ(os_rmdir(tmp), GE_OK);
    pause_for(d, 600);
    CHECK_EQ(doc_idle(d), 0);
    pause_for(d, 61000UL);
    CHECK_EQ(doc_save_error(d), GE_OK);
    idle_all(d);
    CHECK(!doc_saving(d));
    CHECK_STR(on_disk("p.ty"), "cba");
    CHECK_STR(text(d), "dcba");
    doc_close(d);
    d = open_ok("p.ty", 0, NULL);
    CHECK_STR(text(d), "dcba");
    doc_discard(d);
    check_clean("p.ty");
}

/* No memory in a slice, at every operation it applies; `more`: nor when it is
 * tried again. Then the operations are undone, and the journal knows. */
static void slice_fails(int more)
{
    char s[40];
    Doc *d;
    int i, n, lost = 0;

    for (n = 1; n < 40; n++) {
        make_doc("m.ty", "saved");
        d = open_ok("m.ty", 0, NULL);
        CHECK_EQ(ins(d, 5, ".", 0), GE_OK);
        CHECK_EQ(doc_save_begin(d), GE_OK);
        for (i = 0; i < 4; i++)
            CHECK_EQ(ins(d, (u16)(2 * i), "-", 0), GE_OK);
        pause_for(d, 600);
        toy_fail = n;
        toy_more = more;
        idle_all(d);
        i = toy_fail > 0 && toy_more == more;
        toy_fail = toy_more = 0;
        gus_strlcpy(s, text(d), sizeof s);
        if (strcmp(s, "-s-a-v-ed.") != 0) {
            lost++;
            CHECK(strlen(s) >= 6 && !doc_can_undo(d));
        }
        CHECK_EQ(doc_flush(d), GE_OK);
        doc_abandon(d);
        d = open_ok("m.ty", 0, NULL);
        CHECK_STR(text(d), s);
        doc_discard(d);
        CHECK_STR(on_disk("m.ty"), "saved.");
        if (i)
            break;                      /* there were not so many */
    }
    CHECK(n > 8 && n < 40);
    CHECK(more ? lost > 0 : lost == 0);
    check_clean("m.ty");
}

static void test_slice_fails(void)
{
    slice_fails(0);
    slice_fails(1);
}

/* DOS renames over a file in two steps. Between them the document has no
 * name but that of the temporary file. */
static void test_mend(void)
{
    char tmp[GUS_PATH_MAX];
    DocOpenInfo info;
    OsStat st;
    Doc *d;

    make_doc("m.ty", "a");
    d = open_ok("m.ty", 0, NULL);
    CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    gus_strlcpy(tmp, side("m.ty", 't'), sizeof tmp);
    CHECK_EQ(os_rename("m.ty", tmp), GE_OK);
    d = open_ok("m.ty", 0, &info);
    CHECK(!info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "ba");
    CHECK(!doc_modified(d));
    doc_close(d);
    CHECK_EQ(os_stat(tmp, &st), GE_NOTFOUND);
    /* A temporary file that is not the one described is not taken. */
    put_file(tmp, "other", 5);
    CHECK_EQ(os_remove("m.ty"), GE_OK);
    CHECK_EQ(doc_open(&d, &toy_type, "m.ty", 0, NULL), GE_NOTFOUND);
    os_remove(tmp);
    os_remove(side("m.ty", 'j'));
}

/* A journal that takes long to replay says so and can be stopped; nothing is
 * lost by that. */
static int said;

static int say_no(int what, u16 permille)
{
    said = what;
    return permille > 0 && permille < 1000;
}

static void test_replay_stopped(void)
{
    DocOpenInfo info;
    Doc *d;
    int i;

    make_doc("y.ty", "a");
    d = open_ok("y.ty", 0, NULL);
    for (i = 0; i < 900; i++)
        CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    said = 0;
    doc_progress_set(say_no);
    CHECK_EQ(doc_open(&d, &toy_type, "y.ty", 0, NULL), GE_CANCEL);
    CHECK_EQ(said, DOC_P_REPLAY);
    doc_progress_set(NULL);
    d = open_ok("y.ty", 0, &info);
    CHECK_EQ(info.recovered_ops, 900);
    doc_discard(d);
    check_clean("y.ty");
}

/* A long file tells how far it is, and Esc leaves everything as it was. */
static void test_open_stopped(void)
{
    static char line[101];
    OsFile f = os_open("l.ty", OS_WR | OS_CREATE | OS_TRUNC);
    Doc *d = NULL;
    int i;

    memset(line, 'x', sizeof line - 1);
    CHECK_EQ(os_write(f, "toy 0\n", 6), 6);
    for (i = 0; i < 600; i++)
        CHECK_EQ(os_write(f, line, 100), 100);
    os_close(f);
    said = 0;
    doc_progress_set(say_no);
    CHECK_EQ(doc_open(&d, &toy_type, "l.ty", 0, NULL), GE_CANCEL);
    CHECK_EQ(said, DOC_P_OPEN);
    CHECK(d == NULL);
    CHECK_EQ(fsize("l.ty"), 60006);
    check_clean("l.ty");                /* no lock and no journal is left */
    /* Nobody waits for one that is only looked into. */
    said = 0;
    (void)doc_open(&d, &toy_type, "l.ty", DOC_READONLY | DOC_NOJOURNAL, NULL);
    CHECK_EQ(said, 0);
    if (d != NULL)
        doc_discard(d);
    doc_progress_set(NULL);
}

int main(int argc, char **argv)
{
    (void)other_lock;
    (void)other_unlock;
    os_init(argc, argv);
    if (mem_init(120000UL, 60000UL, 0) != GE_OK)
        return 1;
    GT_RUN(test_basic);
    GT_RUN(test_created_only);
    GT_RUN(test_bad_file);
    GT_RUN(test_undo);
    GT_RUN(test_undo_across_save);
    GT_RUN(test_close_undone);
    GT_RUN(test_undo_random);
    GT_RUN(test_long_step);
    GT_RUN(test_undo_failure);
    GT_RUN(test_undo_limit);
    GT_RUN(test_big_ops);
    GT_RUN(test_listeners);
    GT_RUN(test_save_as);
    GT_RUN(test_untitled);
    GT_RUN(test_batch);
    GT_RUN(test_tick);
    GT_RUN(test_save_failure);
    GT_RUN(test_partial_load);
    GT_RUN(test_mode);
    GT_RUN(test_stages);
    GT_RUN(test_finish);
    GT_RUN(test_late);
    GT_RUN(test_mend);
    GT_RUN(test_replay_stopped);
    GT_RUN(test_open_stopped);
    GT_RUN(test_slice_fails);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
