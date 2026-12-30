/* t_calcpow.c -- power failures while a workbook is saved in two stages
 * (DR-18), as in t_docpow.c: after every step that writes something the files
 * are copied as they are, and the copy is opened. It has to be the workbook
 * after one of the changes, at least the one that was saved. A file that says
 * that its values are right has the right ones; and what the slices do is not
 * seen in the open workbook: nothing in it is painted or calculated again. */
#define TC_RANDOM 1
#include "t_calc.h"
#include "doc_int.h"
#include "gusapp.h"
#include "t_calcrnd.h"

/* On DOS linked with the objects of GUS.EXE (OVLTESTS). */
static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &last_module };

#ifdef GUS_HOST
#define ROUNDS 60
#define STEPS 80
#else
#define ROUNDS 5
#define STEPS 30
#endif
#define REVS 1500

static u32 now = 5000;
static u32 sum_at[REVS];
static u32 base_rev, saved_rev;
static u32 looked, trusted, whole;  /* copies, with right values, complete */
static u32 painted;

static void note(void)
{
    u32 i = doc_revision(tc_doc) - base_rev;

    CHECK(i < REVS);
    if (i < REVS)
        sum_at[i] = tc_sum(tc_b, 0);
}

static void heard(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    (void)d;
    (void)origin;
    ca_op_heard((CaBook *)ctx, op, n);
    note();
}

static void on_touched(void *ctx, const FmRange *r, int layout)
{
    (void)ctx;
    (void)r;
    (void)layout;
    painted++;
}

static const char *side(const char *path, char which)
{
    static char buf[GUS_PATH_MAX];
    char j[GUS_PATH_MAX];

    CHECK_EQ(os_path_sidecar(j, sizeof j, path, which == 'l' ? 'l' : 'j'),
             GE_OK);
    if (which == 'j' || which == 'l')
        gus_strlcpy(buf, j, sizeof buf);
    else
        CHECK_EQ(jr_alt_path(buf, sizeof buf, j, which), GE_OK);
    return buf;
}

static void wipe(const char *path)
{
    static const char which[] = "jlonts";
    const char *p;

    os_remove(path);
    for (p = which; *p; p++)
        os_remove(side(path, *p));
}

static void copy(const char *from, const char *to)
{
    OsFile f = os_open(from, OS_RD), g;
    i16 n;

    if (f < 0) {
        os_remove(to);
        return;
    }
    g = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(g >= 0);
    while ((n = os_read(f, tc_io, sizeof tc_io)) > 0)
        CHECK_EQ(os_write(g, tc_io, (u16)n), n);
    os_close(f);
    os_close(g);
}

static void open_book(void)
{
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "w.gc", 0, NULL), GE_OK);
    tc_b = doc_model(tc_doc);
    CHECK_EQ(doc_listen(tc_doc, heard, tc_b), GE_OK);
    tc_b->listens = 1;
    tc_b->touched = on_touched;
}

static void calc_all(CaBook *b)
{
    ca_calc_all(b);
    while (ca_calc_slice(b, os_ticks(), 1000))
        ;
}

/* The file at path alone: if it does not ask for its formulas to be
 * calculated, that must not change anything. */
static void look_file(const char *path)
{
    OsFile f = os_open(path, OS_RD);
    IoRd r;
    void *model = NULL;
    CaBook *b;
    u32 sum;

    CHECK(f >= 0);
    io_rd_file(&r, f, tc_io, sizeof tc_io);
    CHECK_EQ(ca_gc_load(&model, &r), GE_OK);
    os_close(f);
    b = model;
    if (!b)
        return;
    CHECK_EQ(b->sources, 0);
    whole++;
    if (!ca_calc_pending(b)) {
        trusted++;
        sum = tc_sum(b, TC_VALUES);
        calc_all(b);
        CHECK(tc_sum(b, TC_VALUES) == sum);
    }
    ca_book_free(b);
}

/* The power fails now. */
static void power_fails(void)
{
    static const char which[] = "jts";
    char from[GUS_PATH_MAX];
    const char *p;
    void *model = NULL;
    u32 rev;
    Doc *d;

    if (os_names_83())
        CHECK_EQ(os_truncate(tc_doc->j.f, tc_doc->j.size), GE_OK);
    copy("w.gc", "c.gc");
    for (p = which; *p; p++) {
        gus_strlcpy(from, side("w.gc", *p), sizeof from);
        copy(from, side("c.gc", *p));
    }
    os_remove(side("c.gc", 'l'));
    looked++;
    /* others get what was saved */
    CHECK_EQ(doc_read(&model, &ca_doctype, "c.gc"), GE_OK);
    if (model) {
        CHECK(tc_sum(model, 0) == sum_at[saved_rev - base_rev]);
        ca_book_free(model);
    }
    CHECK_EQ(doc_open(&d, &ca_doctype, "c.gc", 0, NULL), GE_OK);
    rev = doc_revision(d);
    CHECK(rev >= saved_rev && rev <= doc_revision(tc_doc));
    CHECK(tc_sum(doc_model(d), 0) == sum_at[rev - base_rev]);
    CHECK_EQ(doc_modified(d), rev != saved_rev);
    doc_discard(d);
    wipe("c.gc");
}

/* Waits as a user does, and does one slice. */
static void slice(void)
{
    const u32 rev = doc_revision(tc_doc), sum = tc_sum(tc_b, TC_VALUES);
    const u32 was = painted;
    const int pending = ca_calc_pending(tc_b), saving = doc_saving(tc_doc);

    doc_tick(tc_doc, now += 10);
    tc_doc->ticked = 0;             /* or the next tick does one, too */
    doc_tick(tc_doc, now += 600);
    doc_idle(tc_doc);
    CHECK_EQ(doc_revision(tc_doc), rev);
    CHECK(tc_sum(tc_b, TC_VALUES) == sum);
    CHECK_EQ(ca_calc_pending(tc_b), pending);
    CHECK_EQ((long)painted, (long)was);
    if (saving && !doc_saving(tc_doc))
        look_file("w.gc");
}

/* As ca_doc_save does it. */
static void save(void)
{
    CHECK_EQ(doc_save_begin(tc_doc), GE_OK);
    if (doc_saving(tc_doc))
        CHECK_EQ(ca_keep_start(tc_b), GE_OK);
    saved_rev = doc_revision(tc_doc);
}

static void start(void)
{
    char text[64], name[8];
    u16 i;

    wipe("w.gc");
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "w.gc", DOC_CREATE, NULL), GE_OK);
    tc_b = doc_model(tc_doc);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    ca_set_name(&ed, 0, "rate", NULL);
    CHECK_EQ(ca_end(&ed), GE_OK);
    for (i = 0; i < 60; i++) {
        random_text(text, sizeof text);
        gus_fmt(name, sizeof name, "%c%u", 'A' + tc_rnd(8), 1 + tc_rnd(20));
        tc_type(name, text);
    }
    tc_type("H20", "=rate*2");
    tc_type("A25", "=A1&\"x\"");
    tc_calc();
    CHECK_EQ(doc_save(tc_doc), GE_OK);
    doc_close(tc_doc);
    open_book();
    base_rev = saved_rev = doc_revision(tc_doc);
    note();
}

/* Saved in one go while there is something to calculate: the file says so. */
static void t_pending(void)
{
    CaBook *c;

    tc_new();
    tc_type("A1", "2");
    tc_type("A2", "=A1*2");
    tc_type("A3", "=A2*2");
    tc_calc();
    c = tc_copy(tc_b, 0);
    CHECK(c && !ca_calc_pending(c));
    ca_book_free(c);
    tc_type("A1", "3");
    c = tc_copy(tc_b, 0);
    CHECK(c && ca_calc_pending(c));
    tc_calc();
    CHECK_STR(tc_src("A3"), "=A2*2");
    if (c) {
        while (ca_calc_slice(c, os_ticks(), 1000))
            ;
        CHECK(tc_sum(c, TC_VALUES) == tc_sum(tc_b, TC_VALUES));
    }
    ca_book_free(c);
    tc_close();
    (void)os_remove("copy.gc");
}

/* One save, with changes between all slices. */
static void t_every_step(void)
{
    char text[16];
    int typing, n;

    for (typing = 0; typing < 3; typing++) {
        tc_seed = 11;
        start();
        tc_calc();
        tc_type("A1", "3.5");
        tc_type("B1", "=A1*2");
        tc_type("C1", "=B1+1");
        tc_calc();
        save();
        for (n = 0; doc_saving(tc_doc) && n < 40; n++) {
            if (typing && n < TAKE_OPS) {
                gus_fmt(text, sizeof text, n % 2 ? "=A1*%u" : "%u",
                        (unsigned)n + 3);
                tc_type(n % 2 ? "B1" : "A1", text);
                if (typing == 2)
                    tc_calc();
            }
            slice();
            power_fails();
        }
        CHECK(n > 5 && n < 40);
        doc_discard(tc_doc);
        /* the values are those of the save, whatever came later */
        open_book();
        CHECK(!ca_calc_pending(tc_b));
        CHECK_STR(tc_val("B1"), "7");
        CHECK_STR(tc_val("C1"), "8");
        doc_close(tc_doc);
        wipe("w.gc");
    }
}

static void t_random(void)
{
    u16 round, i, k;
    int rc;

    looked = trusted = whole = 0;
    for (round = 0; round < ROUNDS && gt_fails < 10; round++) {
        tc_seed = 500UL + round;
        start();
        doc_side_ops = round % 3 ? (u16)(5 + tc_rnd(20)) : SIDE_OPS;
        for (i = 0; i < STEPS; i++) {
            k = tc_rnd(100);
            if (k < 30) {
                rc = change();
                CHECK(rc == GE_OK || rc == GE_RANGE || rc == GE_TOOBIG);
            } else if (k < 34 && doc_can_undo(tc_doc)) {
                CHECK_EQ(doc_undo(tc_doc), GE_OK);
            } else if (k < 36 && doc_can_redo(tc_doc)) {
                CHECK_EQ(doc_redo(tc_doc), GE_OK);
            } else if (k < 48) {
                (void)ca_calc_some(tc_b, tc_rnd(12));
            } else if (k < 56) {
                tc_calc();
            } else if (k < 62) {
                if (k < 60)
                    tc_calc();
                save();
            } else if (k < 63) {
                CHECK_EQ(doc_save(tc_doc), GE_OK);
                saved_rev = doc_revision(tc_doc);
                look_file("w.gc");
            } else if (k < 64) {
                CHECK_EQ(doc_finish(tc_doc), GE_OK);
                look_file("w.gc");
            } else {
                slice();
            }
            if (tc_rnd(6) == 0)
                power_fails();
        }
        doc_close(tc_doc);
        wipe("w.gc");
    }
    doc_side_ops = SIDE_OPS;
    printf("  %lu copies, %lu files, %lu with values\n",
           (unsigned long)looked, (unsigned long)whole,
           (unsigned long)trusted);
    /* It is not the exception. The few files of the small run may all be of
     * unfinished workbooks; t_every_step has files that are not. */
    CHECK(whole < 20 || trusted * 3 > whole);
}

int main(void)
{
    CHECK_EQ(mem_init(300000UL, 150000UL, 0), GE_OK);
    GT_RUN(t_pending);
    GT_RUN(t_every_step);
    GT_RUN(t_random);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
