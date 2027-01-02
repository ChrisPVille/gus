/* t_docmem.c -- the document service when memory is full: what it keeps for a
 * save, and the buffer for a long operation, which it takes while it needs it. */
#include "t_doctoy.h"
#include "t_hog.h"
#include "gustext.h"
#include "gusedit.h"

#define LONG 5000           /* an operation that does not fit into OP_SMALL */

static u8 op[LONG + 5];

/* Inserts n bytes, from c on in the alphabet, at the beginning. */
static int put(Doc *d, u16 n, char c)
{
    u16 i;

    op[0] = 'I';
    gus_put16(op + 1, 0);
    gus_put16(op + 3, n);
    for (i = 0; i < n; i++)
        op[5 + i] = (u8)('a' + (c - 'a' + i) % 26);
    return doc_apply(d, op, (u16)(n + 5), 0);
}

static Toy *toy(Doc *d)
{
    return (Toy *)doc_model(d);
}

static u32 sum(Doc *d)
{
    return gus_crc32(0, toy(d)->data, toy(d)->len);
}

/* Full memory, but for one free block of n bytes. */
static void hog_but(u16 n)
{
    void *p = mem_palloc(n);

    CHECK(p != NULL);
    hog(16);
    mem_pfree(p);
}

/* What is taken while a document is open, and that no more stays. */
static void test_size(void)
{
    u32 was, used;
    Doc *d;

    CHECK(sizeof(DocBufs) < 13500);
    make_doc("z.ty", "");
    was = mem_used();
    d = open_ok("z.ty", 0, NULL);
    CHECK(mem_used() - was < sizeof(DocBufs) + sizeof(Toy) + sizeof(Doc) +
                                 UNDO_MIN * 4 + 100);
    used = mem_used();
    CHECK_EQ(put(d, LONG, 'a'), GE_OK);
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(del(d, 0, LONG, 0), GE_OK);
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(toy(d)->len, LONG);
    CHECK_EQ(doc_flush(d), GE_OK);
    to_disk(d);
    doc_abandon(d);
    if (os_names_83())
        os_remove(side("z.ty", 'l'));
    /* Nor does reading them for a recovery leave anything. */
    d = open_ok("z.ty", 0, NULL);
    CHECK_EQ(toy(d)->len, LONG);
    CHECK_EQ(mem_used(), used);
    doc_discard(d);
    check_clean("z.ty");
}

/* Memory is full: what there is can still be saved, in both ways. */
static void test_save(void)
{
    DocOpenInfo info;
    u32 want;
    int way;
    Doc *d;

    for (way = 0; way < 3; way++) {
        make_doc("s.ty", "old");
        d = open_ok("s.ty", 0, NULL);
        CHECK_EQ(put(d, 4000, 'c'), GE_OK);
        hog(16);
        CHECK_EQ(ins(d, 7, "the last words", 0), GE_OK);
        want = sum(d);
        CHECK_EQ(way == 0 ? doc_save(d) : way == 1 ? doc_save_begin(d)
                                        : doc_save_auto(d), GE_OK);
        CHECK(!doc_modified(d));
        CHECK_EQ(doc_finish(d), GE_OK);
        CHECK(!doc_saving(d));
        unhog();
        doc_abandon(d);
        d = open_ok("s.ty", 0, &info);
        CHECK(!info.recovered && !info.completed && !info.journal_dropped);
        CHECK_EQ(toy(d)->len, 4017);
        CHECK_EQ(sum(d), want);
        doc_close(d);
        check_clean("s.ty");
    }
}

/* The same for a text of Write under a new name, many buffers long. */
static void test_save_text(void)
{
    static u8 b[1100];
    TxDoc *t;
    Doc *d;
    u32 len;
    int i;

    wipe("t.gw");
    wipe("u.gw");
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "t.gw", DOC_CREATE, NULL), GE_OK);
    t = (TxDoc *)doc_model(d);
    memset(op, 'w', 1000);
    for (i = 0; i < 30; i++) {
        op[i] = 'x';
        if (i % 3 == 0)
            CHECK_EQ(doc_apply(d, b, tx_op_insert(b, sizeof b, 0,
                         (const u8 *)"\n", 1, 0), 0), GE_OK);
        CHECK_EQ(doc_apply(d, b, tx_op_insert(b, sizeof b, 0, op, 1000, 0), 0),
                 GE_OK);
    }
    len = tx_len(t->text);
    hog(16);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(doc_save_as(d, "u.gw"), GE_OK);
    unhog();
    doc_close(d);
    for (i = 0; i < 2; i++) {
        CHECK_EQ(doc_open(&d, &ed_doctype_write, i ? "u.gw" : "t.gw", 0, NULL),
                 GE_OK);
        CHECK_EQ(tx_len(((TxDoc *)doc_model(d))->text), len);
        doc_close(d);
    }
    wipe("t.gw");
    check_clean("u.gw");
}

/* A long operation is refused, whole, when there is no memory for it; one that
 * fits into the small buffer is not. */
static void test_apply(void)
{
    u32 rev, end, used;
    Doc *d;

    make_doc("a.ty", "end");
    d = open_ok("a.ty", 0, NULL);
    CHECK_EQ(ins(d, 0, "x", 0), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    rev = doc_revision(d);
    end = doc_journal_end(d);
    hog(16);
    used = mem_used();
    CHECK_EQ(put(d, LONG, 'a'), GE_NOMEM);
    CHECK_STR(text(d), "xend");
    CHECK_EQ(doc_revision(d), rev);
    CHECK_EQ(doc_journal_end(d), end);
    CHECK_EQ(put(d, 4000, 'a'), GE_OK);
    CHECK_EQ(del(d, 0, 4000, 0), GE_OK);
    CHECK_STR(text(d), "xend");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "xend");
    CHECK_EQ(mem_used(), used);
    unhog();
    CHECK_EQ(put(d, LONG, 'a'), GE_OK);
    CHECK_EQ(toy(d)->len, LONG + 4);
    doc_discard(d);
    check_clean("a.ty");
}

/* Nor can one be undone then, or done again; the steps stay. */
static void test_undo(void)
{
    u32 with;
    Doc *d;

    make_doc("n.ty", "end");
    d = open_ok("n.ty", 0, NULL);
    CHECK_EQ(put(d, LONG, 'a'), GE_OK);
    CHECK_EQ(ins(d, 3, "more", DOC_JOIN), GE_OK);
    with = sum(d);
    /* The step is undone in part, and that is taken back. */
    hog(16);
    CHECK_EQ(doc_undo(d), GE_NOMEM);
    CHECK_EQ(sum(d), with);
    CHECK(doc_can_undo(d) && !doc_can_redo(d));
    unhog();
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "end");
    hog(16);
    CHECK_EQ(doc_redo(d), GE_NOMEM);
    CHECK_STR(text(d), "end");
    CHECK(doc_can_redo(d));
    unhog();
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(sum(d), with);
    doc_discard(d);
    check_clean("n.ty");
}

/* A type whose deletions are six times as long as the insertion they undo. */
static int long_invert(const u8 *from, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    const u16 k = (u16)(gus_get16(from + 3) + 5);

    if (from[0] == 'I') {
        if (6UL * n > cap)
            return GE_TOOBIG;
        memset(out, 0, (u16)(6 * n));
        *outlen = (u16)(6 * n);
    } else {
        if (k > cap)
            return GE_TOOBIG;
        *outlen = k;
    }
    memcpy(out, from, k);
    out[0] = (u8)(from[0] == 'I' ? 'd' : 'I');
    return GE_OK;
}

static DocType long_type;

/* The journal cannot be written: what is refused is taken back, however long
 * the inverse is and whether or not there is memory. */
static void test_back(void)
{
    static const u16 size[] = { 600, 1200, 4000 };
    OsFile keep;
    int i, full;
    u32 was;
    Doc *d;

    for (i = 0; i < 3; i++) {
        toy_use = size[i] == 1200 ? &long_type : &toy_type;
        make_doc("b.ty", "end");
        d = open_ok("b.ty", 0, NULL);
        CHECK_EQ(ins(d, 0, "x", 0), GE_OK);
        CHECK_EQ(doc_flush(d), GE_OK);
        for (full = 0; full < 2; full++) {
            if (full)
                hog(16);
            /* The entries before it fill the buffer, so that it is written. */
            while (d->j.len < JR_BUF - 200)
                CHECK_EQ(ins(d, 0, "0123456789", DOC_JOIN), GE_OK);
            was = sum(d);
            keep = d->j.f;
            d->j.f = 60;
            CHECK(put(d, size[i], 'a') < 0);
            CHECK_EQ(sum(d), was);
            CHECK(doc_can_undo(d));
            d->j.f = keep;
            CHECK_EQ(doc_flush(d), GE_OK);
        }
        /* Without room for the inverse it is not even begun. */
        CHECK_EQ(put(d, size[i], 'a'), size[i] == 1200 ? GE_NOMEM : GE_OK);
        unhog();
        doc_discard(d);
        check_clean("b.ty");
    }
    toy_use = &toy_type;
}

/* A journal with long entries, and not enough memory to read one: the document
 * is not opened, nothing is thrown away, and later all is there. */
static void test_recover(void)
{
    DocOpenInfo info;
    u32 want, n;
    long size;
    Doc *d;

    make_doc("r.ty", "end");
    d = open_ok("r.ty", 0, NULL);
    CHECK_EQ(put(d, 300, 'a'), GE_OK);
    CHECK_EQ(put(d, LONG, 'b'), GE_OK);
    CHECK_EQ(ins(d, 0, "last", 0), GE_OK);
    want = sum(d);
    CHECK_EQ(doc_flush(d), GE_OK);
    to_disk(d);
    doc_abandon(d);
    if (os_names_83())
        os_remove(side("r.ty", 'l'));
    size = fsize(side("r.ty", 'j'));
    hog_but((u16)(sizeof(DocBufs) + sizeof(Toy) + sizeof(Doc) + 2000));
    CHECK_EQ(doc_open(&d, &toy_type, "r.ty", 0, &info), GE_NOMEM);
    CHECK_EQ(fsize(side("r.ty", 'j')), size);
    CHECK_EQ(fsize(side("r.ty", 'o')), -1);
    /* To look at it the operations are not needed. */
    CHECK_EQ(doc_journal_check(side("r.ty", 'j'), 1, &n), GE_OK);
    CHECK_EQ(n, 7);
    CHECK_EQ(fsize(side("r.ty", 'j')), size);
    unhog();
    d = open_ok("r.ty", 0, &info);
    CHECK(info.recovered && !info.journal_dropped);
    CHECK_EQ(sum(d), want);
    doc_discard(d);
    check_clean("r.ty");
}

/* Damage in a long operation is found without reading it in one piece. */
static void test_damage(void)
{
    DocOpenInfo info;
    OsFile f;
    u32 n;
    Doc *d;

    make_doc("d.ty", "end");
    d = open_ok("d.ty", 0, NULL);
    CHECK_EQ(ins(d, 0, "good ", 0), GE_OK);
    CHECK_EQ(put(d, LONG, 'b'), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    to_disk(d);
    doc_abandon(d);
    if (os_names_83())
        os_remove(side("d.ty", 'l'));
    f = os_open(side("d.ty", 'j'), OS_RDWR);
    CHECK(f >= 0);
    CHECK(os_seek(f, -60, OS_SEEK_END) > 0);
    CHECK_EQ(os_write(f, "?", 1), 1);
    os_close(f);
    CHECK_EQ(doc_journal_check(side("d.ty", 'j'), 0, &n), GE_FORMAT);
    CHECK_EQ(n, 5);
    d = open_ok("d.ty", 0, &info);
    CHECK(info.recovered);
    CHECK_STR(text(d), "good end");
    doc_discard(d);
    check_clean("d.ty");
}

static u32 when;

static void pause_for(Doc *d, u32 ms)
{
    doc_tick(d, when += 1);
    doc_tick(d, when += ms);
}

/* A save point, and what comes after it is long: writing the file goes on
 * when it can, and that it cannot is no error to tell of. */
static void test_slices(void)
{
    u32 want;
    Doc *d;

    make_doc("i.ty", "end");
    d = open_ok("i.ty", 0, NULL);
    CHECK_EQ(ins(d, 0, "saved ", 0), GE_OK);
    CHECK_EQ(doc_save_auto(d), GE_OK);
    CHECK(doc_saving(d));
    CHECK_EQ(put(d, LONG, 'q'), GE_OK);
    want = sum(d);
    hog_but(sizeof(DocTake) + 200);
    pause_for(d, 5000);
    (void)idle_all(d);
    CHECK_EQ(doc_save_error(d), GE_OK);
    CHECK(doc_saving(d));
    unhog();
    CHECK_EQ(doc_finish(d), GE_OK);
    CHECK(!doc_saving(d));
    CHECK_EQ(sum(d), want);
    doc_discard(d);
    d = open_ok("i.ty", 0, NULL);
    CHECK_STR(text(d), "saved end");
    doc_close(d);
    check_clean("i.ty");
}

/* More changes than are kept for the file being written: it is completed before
 * the next, with that in the one buffer and the long inverses in the other. */
static void test_take(void)
{
    u32 used;
    int i, redo;
    Doc *d;

    toy_use = &long_type;
    for (redo = 0; redo < 2; redo++) {
        make_doc("k.ty", "end");
        d = open_ok("k.ty", 0, NULL);
        used = mem_used();
        CHECK_EQ(ins(d, 0, "saved ", 0), GE_OK);
        CHECK_EQ(put(d, 1000, 'k'), GE_OK);
        CHECK_EQ(doc_undo(d), GE_OK);
        CHECK_EQ(doc_save_begin(d), GE_OK);
        CHECK(doc_saving(d));
        if (redo)
            CHECK_EQ(doc_redo(d), GE_OK);
        for (i = 0; i < 12 && doc_saving(d); i++)
            CHECK_EQ(put(d, i == 0 && !redo ? 1000 : 20, 'k'), GE_OK);
        CHECK(i > 1 && i < 12);
        CHECK_EQ(mem_used(), used);
        CHECK_EQ(toy(d)->len, 1000 + 9 + 20 * (i - !redo));
        doc_discard(d);
        d = open_ok("k.ty", 0, NULL);
        CHECK_STR(text(d), "saved end");
        doc_close(d);
        check_clean("k.ty");
    }
    toy_use = &toy_type;
}

/* A listener is kept from what would use the buffer that holds the operation. */
static void ask(void *ctx, Doc *d, const u8 *p, u16 n, int origin)
{
    static u8 was[32];
    DocUnsaved u;
    DocHist *h;
    u32 k;

    memcpy(was, p, n);
    CHECK_EQ(doc_hist_open(&h, d), GE_BUSY);
    CHECK_EQ(doc_journal_check(side("l.ty", 'j'), 0, &k), GE_BUSY);
    (void)doc_check("l.ty");
    (void)doc_unsaved_list(&u, 1);
    CHECK_MEM(was, p, n);
    ++*(int *)ctx;
}

static void test_listener(void)
{
    int calls = 0;
    Doc *d;

    make_doc("l.ty", "text");
    d = open_ok("l.ty", 0, NULL);
    CHECK_EQ(doc_listen(d, ask, &calls), GE_OK);
    CHECK_EQ(ins(d, 0, "some ", 0), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(calls, 3);
    doc_discard(d);
    check_clean("l.ty");
}

/* SURE_OP in gusdoc.c: the worst that a text has, every character with other
 * attributes than its neighbour. */
static void test_inverse(void)
{
    static u8 full[DOC_OP_MAX], back[DOC_OP_MAX];
    u8 b[40];
    u16 n, m, most = 0, i;
    TxDoc *t;
    void *model;

    CHECK_EQ(ed_doctype_write.create(&model), GE_OK);
    t = (TxDoc *)model;
    for (i = 0; i < 600; i++)
        CHECK_EQ(ed_doctype_write.apply(t, b, tx_op_insert(b, sizeof b, 0,
                     (const u8 *)"m", 1, i & 1 ? TXA_BOLD : 0)), GE_OK);
    for (i = 100; i <= 600; i += 50) {
        m = tx_op_attr(b, sizeof b, 0, i, TXA_CHARMASK, TXA_CHARMASK);
        CHECK(m > 0);
        CHECK_EQ(ed_doctype_write.complete(t, b, m, full, sizeof full, &n),
                 GE_OK);
        CHECK_EQ(ed_doctype_write.invert(full, n, back, sizeof back, &m),
                 GE_OK);
        CHECK(m <= 6UL * n);
        if (n <= 512)
            most = GUS_MAX(most, m);
    }
    CHECK(most > 1000 && most <= OP_SMALL);
    ed_doctype_write.destroy(t);
}

int main(int argc, char **argv)
{
    (void)other_lock;
    (void)other_unlock;
    (void)toy_plain;
    (void)held;
    (void)put_file;
    os_init(argc, argv);
    if (mem_init(120000UL, 60000UL, 0) != GE_OK)
        return 1;
    long_type = toy_type;
    long_type.invert = long_invert;
    GT_RUN(test_size);
    GT_RUN(test_save);
    GT_RUN(test_save_text);
    GT_RUN(test_apply);
    GT_RUN(test_undo);
    GT_RUN(test_back);
    GT_RUN(test_recover);
    GT_RUN(test_damage);
    GT_RUN(test_slices);
    GT_RUN(test_take);
    GT_RUN(test_listener);
    GT_RUN(test_inverse);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
