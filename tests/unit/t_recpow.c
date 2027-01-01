/* t_recpow.c -- record files: power failures while one is saved in two stages
 * with its text in the old file, and with its index written beside it. After
 * every step the files are copied as they would be found if the machine had
 * stopped then, with less of what was not forced to disk, and the copy is
 * opened: it must be the records as they were after one of the changes that had
 * reached the disk, with what was saved, and in order, whatever the index is.
 * See t_docpow.c, which does this for gusdoc itself. */
#include "t_doctoy.h"
#include "t_rec.h"

#ifdef GUS_HOST
#define ROUNDS 60
#define STEPS 90
#define CUTS 6
#else
#define ROUNDS 6
#define STEPS 30
#define CUTS 2
#endif
#define REVS 700
#define RECORDS 60U
#define ALL 0xFFFFFFFFUL

static const RecSort by_size = { 2, { F_SIZE, F_NAME, 0 }, 0 };

static u32 now = 5000;
static u32 sum_at[REVS];        /* of the records, at every revision */
static u32 base_rev, saved_rev, safe_rev;
static u32 safe_size;           /* bytes of the journal on the disk */
static OsFile safe_file;
static u32 opened, with_index;

/* All records, whatever their order. */
static u32 sum_of(Doc *d)
{
    const RecSet *s = rec_of(d);
    u32 sum = 0;
    const u8 *p;
    RecNo no;
    u16 len;
    MemH h;

    for (no = REC_NONE; (no = rec_next(s, no)) != REC_NONE; ) {
        p = rec_lock(s, no, &len, &h);
        sum += gus_crc32(rec_id(s, no), p, len);
        mem_unlock(h);
    }
    CHECK_EQ(s->err, GE_OK);
    return sum;
}

static u32 want(u32 rev)
{
    CHECK(rev >= base_rev && rev - base_rev < REVS);
    return rev >= base_rev && rev - base_rev < REVS ? sum_at[rev - base_rev]
                                                    : 0;
}

/* The parts of an undo step reach the disk one by one, too. */
static void heard(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    const u32 i = doc_revision(d) - base_rev;

    (void)ctx;
    (void)op;
    (void)n;
    (void)origin;
    CHECK(i < REVS);
    if (i < REVS)
        sum_at[i] = sum_of(d);
}

static void open_set(Doc **d, const char *path, int flags, DocOpenInfo *info)
{
    char abs[GUS_PATH_MAX];

    CHECK_EQ(os_path_abs(abs, sizeof abs, path), GE_OK);
    rec_ix_hint(abs);                   /* as rec_book_open() does */
    CHECK_EQ(doc_open(d, &tr_type, abs, flags, info), GE_OK);
    rec_ix_hint(NULL);
    rec_ix_named(rec_of(*d), abs);
    rec_of(*d)->doc = *d;
}

/* The rows are in the order they should have, with the index or without. */
static void look_order(Doc *d)
{
    RecSet *s = rec_of(d);
    RecView *v;
    u16 i, n;

    CHECK_EQ(rec_view_new(&v, s, &by_size), GE_OK);
    rec_view_finish(v);
    n = rec_view_count(v);
    CHECK_EQ(n, rec_count(s));
    for (i = 1; i < n; i++)
        CHECK(rec_cmp(s, &by_size, rec_view_at(v, (u16)(i - 1)),
                      rec_view_at(v, i)) < 0);
    rec_view_free(v);
}

static void copy(const char *from, const char *to, u32 most)
{
    static u8 buf[1024];
    OsFile f = os_open(from, OS_RD), g;
    i16 n;

    if (f < 0) {
        os_remove(to);
        return;
    }
    g = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(g >= 0);
    while (most > 0 &&
           (n = os_read(f, buf, (u16)GUS_MIN(most, sizeof buf))) > 0) {
        CHECK_EQ(os_write(g, buf, (u16)n), n);
        most -= (u32)n;
    }
    os_close(f);
    os_close(g);
}

/* The path of a companion, with 'i' for the index. */
static const char *beside(const char *path, char which)
{
    static char buf[GUS_PATH_MAX];

    if (which != 'i')
        return side(path, which);
    CHECK_EQ(os_path_sidecar(buf, sizeof buf, path, 'j'), GE_OK);
    buf[strlen(buf) - 1] = (char)(os_names_83() ? 'I' : 'i');
    return buf;
}

static void copy_side(char which, u32 most)
{
    char from[GUS_PATH_MAX];

    gus_strlcpy(from, beside("w.grf", which), sizeof from);
    copy(from, beside("c.grf", which), most);
}

static void note_disk(Doc *d)
{
    if (d->j.f != safe_file) {
        safe_file = d->j.f;
        safe_size = d->j.size;
    }
    if (!d->j.unsynced) {
        safe_size = d->j.size;
        if (d->j.len == 0)
            safe_rev = doc_revision(d);
    }
}

/* Opens the copy and compares. */
static void look(void)
{
    DocOpenInfo info;
    Doc *d;
    u32 rev;

    opened++;
    open_set(&d, "c.grf", DOC_READONLY, &info);
    CHECK_EQ(sum_of(d), want(saved_rev));
    doc_close(d);
    open_set(&d, "c.grf", 0, &info);
    rev = doc_revision(d);
    CHECK(!info.journal_dropped);
    CHECK(rev >= safe_rev);
    CHECK_EQ(sum_of(d), want(rev));
    CHECK_EQ(doc_modified(d), rev != saved_rev);
    if (tr_rand(3) == 0) {
        look_order(d);
        with_index += rec_of(d)->ix != NULL;
    }
    if (tr_rand(3) == 0) {              /* and it can go on */
        CHECK_EQ(doc_save(d), GE_OK);
        rec_text_settle(rec_of(d));
        CHECK_EQ(sum_of(d), want(rev));
    }
    doc_abandon(d);
}

static void power_fails(Doc *d)
{
    const u32 end = d->j.size;
    int i;

    to_disk(d);
    note_disk(d);
    for (i = 0; i < CUTS; i++) {
        copy("w.grf", "c.grf", ALL);
        copy_side('j', i == 0 ? end : i == 1 ? safe_size
                       : safe_size + tr_rand((u16)(end - safe_size + 1)));
        copy_side('t', i % 3 == 0 ? ALL : tr_rand(4000));
        copy_side('s', i % 3 == 0 ? ALL : tr_rand(4000));
        copy_side('i', i % 3 == 0 ? ALL : tr_rand(2000));
        if (os_names_83())
            os_remove(beside("c.grf", 'l'));
        look();
        if (gt_fails > 20)
            return;
    }
}

static void change(Doc *d)
{
    const RecSet *s = rec_of(d);
    const u16 k = tr_rand(12);
    char buf[24];
    RecNo no;

    do
        no = tr_rand(s->top);
    while (rec_id(s, no) == 0);
    gus_fmt(buf, sizeof buf, "n%u", tr_rand(1000));
    if (k < 2 && doc_can_undo(d))
        CHECK_EQ(doc_undo(d), GE_OK);
    else if (k == 2 && doc_can_redo(d))
        CHECK_EQ(doc_redo(d), GE_OK);
    else if (k == 3 && rec_count(s) > 20)
        CHECK_EQ(rec_delete(d, rec_id(s, no), 0), GE_OK);
    else if (k < 6)
        (void)tr_add(d, buf, "new", tr_rand(500), 0);
    else if (k < 8)
        CHECK_EQ(rec_set_num(d, rec_id(s, no), F_SIZE, tr_rand(500), 0),
                 GE_OK);
    else
        CHECK_EQ(rec_set(d, rec_id(s, no), k < 10 ? F_NAME : F_NOTE, buf,
                         k == 9 ? DOC_JOIN : 0), GE_OK);
}

/* Waits as a user does, and does one slice, as the books do. */
static void slice(Doc *d)
{
    RecSet *s = rec_of(d);
    const u32 rev = doc_revision(d), sum = sum_of(d);

    doc_tick(d, now += 10);
    d->ticked = 0;
    doc_tick(d, now += 600);
    if (!doc_idle(d) && !doc_saving(d) && s->text[!s->cur].done)
        (void)rec_text_switch(s, (u16)(os_names_83() ? REC_MAX : 7));
    CHECK_EQ(doc_revision(d), rev);
    CHECK_EQ(sum_of(d), sum);
}

static Doc *start(void)
{
    char name[24];
    Doc *d;
    u16 i;

    CHECK_EQ(doc_open(&d, &tr_type, "w.grf", DOC_CREATE, NULL), GE_OK);
    for (i = 0; i < RECORDS; i++) {
        gus_fmt(name, sizeof name, "%c%u", 'a' + tr_rand(26), i);
        (void)tr_add(d, name, "someone", tr_rand(500), 0);
    }
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    os_remove(beside("w.grf", 'j'));
    open_set(&d, "w.grf", 0, NULL);
    CHECK(!rec_of(d)->text[0].held);
    CHECK_EQ(doc_listen(d, heard, NULL), GE_OK);
    base_rev = saved_rev = safe_rev = doc_revision(d);
    sum_at[0] = sum_of(d);
    safe_file = -1;
    return d;
}

static void done(Doc *d)
{
    static const char which[] = "jtsil";
    int i;

    doc_abandon(d);
    for (i = 0; which[i]; i++) {
        os_remove(beside("w.grf", which[i]));
        os_remove(beside("c.grf", which[i]));
    }
    os_remove("w.grf");
    os_remove("c.grf");
}

/* One save, with changes between the slices or without. */
static void test_every_step(void)
{
    Doc *d;
    int typing, n;

    for (typing = 0; typing < 2; typing++) {
        tr_seed = 7;
        d = start();
        change(d);
        power_fails(d);
        CHECK_EQ(doc_save_begin(d), GE_OK);
        saved_rev = doc_revision(d);
        power_fails(d);
        for (n = 0; (doc_saving(d) || rec_of(d)->text[!rec_of(d)->cur].done) &&
             n < 300; n++) {
            if (typing && n < 6)
                change(d);
            slice(d);
            power_fails(d);
        }
        CHECK(n > 5 && n < 300);  /* a slow machine takes more of them */
        CHECK_EQ(rec_of(d)->cur, 1);
        change(d);
        power_fails(d);
        done(d);
    }
}

static void test_random(void)
{
    Doc *d;
    int i, k;
    u16 round;

    for (round = 0; round < ROUNDS; round++) {
        tr_seed = 1000UL + round;
        rec_brief = (u8)(os_names_83() || round % 2 ? 2 : 1);
        rec_blocks_max = (u8)(round % 3 ? 3 : 24);
        d = start();
        for (i = 0; i < STEPS; i++) {
            k = tr_rand(100);
            if (k < 45) {
                change(d);
            } else if (k < 53) {
                if (k < 51 && round % 2) {  /* as the books do by themselves */
                    int was = doc_modified(d), rc = doc_save_auto(d);

                    CHECK(rc == GE_OK || rc == GE_BUSY);
                    if (rc == GE_BUSY || !was)
                        continue;
                } else {
                    CHECK_EQ(k < 51 ? doc_save_begin(d) : doc_save(d), GE_OK);
                }
                saved_rev = doc_revision(d);
            } else if (k < 55) {
                CHECK_EQ(doc_finish(d), GE_OK);
            } else if (k < 57) {
                CHECK_EQ(doc_flush(d), GE_OK);
                doc_close(d);
                open_set(&d, "w.grf", 0, NULL);
                CHECK_EQ(doc_listen(d, heard, NULL), GE_OK);
                CHECK_EQ(sum_of(d), want(doc_revision(d)));
                safe_rev = doc_revision(d);
                safe_file = -1;
            } else {
                slice(d);
            }
            note_disk(d);
            if (tr_rand(5) == 0)
                power_fails(d);
        }
        done(d);
        if (gt_fails > 20)
            break;
    }
    rec_brief = 0;
    rec_blocks_max = 24;
#ifdef GUS_HOST
    CHECK(with_index > 0);
#endif
    printf("%lu copies opened, %lu with an index\n", (unsigned long)opened,
           (unsigned long)with_index);
}

int main(int argc, char **argv)
{
    (void)toy_plain;
    (void)ins;
    (void)del;
    (void)text;
    (void)open_ok;
    (void)idle_all;
    (void)fsize;
    (void)put_file;
    (void)wipe;
    (void)make_doc;
    (void)check_clean;
    (void)other_lock;
    (void)other_unlock;
    (void)held;
    os_init(argc, argv);
    if (mem_init(150000UL, 60000UL, 0) != GE_OK)
        return 1;
    rec_lazy = 0;
    rec_piece = 300;
    GT_RUN(test_every_step);
    GT_RUN(test_random);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
