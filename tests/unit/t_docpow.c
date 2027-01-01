/* t_docpow.c -- gusdoc: power failures while a document is saved in two
 * stages, while recovery snapshots are written and while the journal is made
 * smaller (DR-18). After every step that writes something the files are
 * copied as they would be found if the machine had stopped then, also with
 * less of what was not forced to disk, and the copy is opened: it has to be
 * the document as it was after one of the changes that had reached the disk,
 * and what was saved has to be there. */
#include "t_doctoy.h"

#ifdef GUS_HOST
#define ROUNDS 100
#define STEPS 120
#define CUTS 12
#else
#define ROUNDS 30
#define STEPS 40
#define CUTS 2
#endif
#define REVS 1000

static u32 now = 5000;
static u32 seed;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

/* What must be found: the checksum of the text at every revision. */
static u32 sum_at[REVS];
static u32 base_rev;            /* revision of sum_at[0] */
static u32 saved_rev;           /* at the last save */
static u32 safe_rev;            /* on the disk for certain */
static u32 safe_size;           /* bytes of the journal that are */
static OsFile safe_file;        /* which file that is */
static u32 opened;              /* copies looked at */

static u32 sum_of(Doc *d)
{
    Toy *t = (Toy *)doc_model(d);

    return gus_crc32(0, t->data, t->len);
}

static u32 want(u32 rev)
{
    CHECK(rev >= base_rev && rev - base_rev < REVS);
    return rev >= base_rev && rev - base_rev < REVS ? sum_at[rev - base_rev]
                                                    : 0;
}

/* After every change. */
static void note(Doc *d)
{
    u32 i = doc_revision(d) - base_rev;

    CHECK(i < REVS);
    if (i < REVS)
        sum_at[i] = sum_of(d);
}

/* The parts of an undo step reach the disk one by one, too. */
static void heard(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    note(d);
}

static Doc *open_heard(void)
{
    DocOpenInfo info;
    Doc *d = open_ok("w.ty", 0, &info);

    CHECK(!info.journal_dropped);
    CHECK_EQ(doc_listen(d, heard, NULL), GE_OK);
    return d;
}

/* After whatever may have written the journal. */
static void note_disk(Doc *d)
{
    if (d->j.f != safe_file) {
        safe_file = d->j.f;             /* a smaller one: all of it is */
        safe_size = d->j.size;
    }
    if (!d->j.unsynced) {
        safe_size = d->j.size;
        if (d->j.len == 0)
            safe_rev = doc_revision(d);
    }
}

/* Copies the first `most` bytes of a file, or removes the copy. */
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

#define ALL 0xFFFFFFFFUL

/* Copies the companion `which` of w.ty to that of c.ty. */
static void copy_side(char which, u32 most)
{
    char from[GUS_PATH_MAX];

    gus_strlcpy(from, side("w.ty", which), sizeof from);
    copy(from, side("c.ty", which), most);
}

/* What the file was before it was replaced last, as p.ty: a file system may
 * bring the change of the name to the disk later than the journal. */
static FileId file_now;
static u8 file_old;             /* p.ty exists and belongs to the journal */

static void note_file(void)
{
    FileId id;
    static u8 was_saved;

    CHECK_EQ(doc_file_id("w.ty", &id), GE_OK);
    if (was_saved && !doc_same_file(&id, &file_now)) {
        copy("q.ty", "p.ty", ALL);
        file_old = 1;
    }
    copy("w.ty", "q.ty", ALL);
    file_now = id;
    was_saved = 1;
}

/* Every version is what the document was. */
static void look_versions(Doc *d)
{
    DocVersion v;
    DocHist *h;
    Doc *x;
    u16 i;

    CHECK_EQ(doc_hist_open(&h, d), GE_OK);
    CHECK(!doc_hist_damaged(h));
    for (i = 0; i < doc_hist_count(h); i++) {
        CHECK_EQ(doc_hist_get(h, i, &v), GE_OK);
        if (v.rev < base_rev)
            break;
        CHECK_EQ(doc_hist_load(h, i, &x), GE_OK);
        CHECK_EQ(sum_of(x), want(v.rev));
        doc_close(x);
    }
    doc_hist_close(h);
}

/* The power fails while unsaved work is taken out of the journal of c.ty by
 * writing over the first of it. was: the journal before that, as j.ty. */
static void half_cut(void)
{
    static u8 a[4096], b[4096];
    const char *path = side("c.ty", 'j');
    DocOpenInfo info;
    OsFile f = os_open("j.ty", OS_RD);
    i16 m = os_read(f, b, sizeof b), n;
    Doc *d;

    os_close(f);
    f = os_open(path, OS_RD);
    n = os_read(f, a, sizeof a);
    os_close(f);
    if (n + 2 >= m || m == (i16)sizeof b)
        return;
    a[n] = a[n + 1] = 0;
    memcpy(b, a, (u16)(n + 2));
    put_file(path, b, (u16)m);
    d = open_ok("c.ty", 0, &info);
    CHECK(!info.recovered && !info.journal_dropped);
    CHECK_EQ(sum_of(d), want(saved_rev));
    doc_abandon(d);
}

/* Opens the copy c.ty and compares. */
static void look(int thorough)
{
    DocOpenInfo info;
    Doc *d;
    u32 rev;

    opened++;
    /* Others get what was saved last. */
    d = open_ok("c.ty", DOC_READONLY, &info);
    CHECK_EQ(sum_of(d), want(saved_rev));
    CHECK(!info.recovered);
    doc_close(d);
    d = open_ok("c.ty", 0, &info);
    rev = doc_revision(d);
    CHECK(!info.journal_dropped);
    CHECK(rev >= safe_rev);
    CHECK_EQ(sum_of(d), want(rev));
    CHECK_EQ(doc_modified(d), rev != saved_rev);
    CHECK_EQ(info.recovered, rev != saved_rev);
    if (thorough) {
        int apart;

        if (rnd(3) == 0)
            look_versions(d);
        /* The slices go on where they were, and "Don't save" leaves what was
         * saved in the file itself. */
        if (rnd(2)) {
            doc_tick(d, now);
            doc_tick(d, now + 600);
            idle_all(d);
            CHECK_EQ(sum_of(d), want(rev));
        }
        apart = d->snap_apart && !doc_saving(d) && doc_modified(d);
        CHECK_EQ(doc_flush(d), GE_OK);
        copy(side("c.ty", 'j'), "j.ty", ALL);
        doc_discard(d);
        if (apart)
            half_cut();
        if (os_names_83())
            os_remove(side("c.ty", 'l'));
        os_remove(side("c.ty", 'j'));
        d = open_ok("c.ty", DOC_READONLY, &info);
        CHECK_EQ(sum_of(d), want(saved_rev));
        doc_close(d);
    } else {
        doc_abandon(d);
    }
}

/* The power fails now. */
static void power_fails(Doc *d)
{
    u32 end = d->j.size;
    int i;

    to_disk(d);
    note_disk(d);
    note_file();
    CHECK(safe_size <= end);
    for (i = 0; i < CUTS; i++) {
        copy(i == 1 && file_old ? "p.ty" : "w.ty", "c.ty", ALL);
        /* First all of the journal is there, then only what must be, then
         * anything between. */
        copy_side('j', i == 0 ? end : i == 1 ? safe_size
                       : safe_size + rnd((u16)(end - safe_size + 1)));
        copy_side('t', i % 3 == 0 ? ALL : rnd(2000));
        copy_side('s', i % 3 == 0 ? ALL : rnd(2000));
        if (os_names_83())
            os_remove(side("c.ty", 'l'));
        look(i < 2);
        if (end == safe_size && i > 1)
            break;
    }
}

static void change(Doc *d)
{
    Toy *t = (Toy *)doc_model(d);
    char s[32];
    u16 k = rnd(10), i, n;

    if (k < 2 && doc_can_undo(d)) {
        CHECK_EQ(doc_undo(d), GE_OK);
    } else if (k == 2 && doc_can_redo(d)) {
        CHECK_EQ(doc_redo(d), GE_OK);
    } else if (k == 3 && t->len > 40) {
        CHECK_EQ(del(d, rnd((u16)(t->len - 20)), (u16)(1 + rnd(20)), 0),
                 GE_OK);
    } else {
        n = (u16)(1 + rnd(k == 4 ? 30 : 3));
        for (i = 0; i < n; i++)
            s[i] = (char)('a' + rnd(26));
        s[n] = '\0';
        CHECK_EQ(ins(d, rnd((u16)(t->len + 1)), s, k > 7 ? DOC_JOIN : 0),
                 GE_OK);
    }
}

static u32 shrunk, sides;       /* slices of such work */

/* Waits as a user does, and does one slice. */
static void slice(Doc *d)
{
    u32 rev = doc_revision(d), sum = sum_of(d);
    u8 had;

    doc_tick(d, now += 10);
    d->ticked = 0;                  /* or the next tick does one, too */
    doc_tick(d, now += 600);
    had = d->side;
    shrunk += d->shrink != NULL;
    doc_idle(d);
    sides += d->side && !had;
    CHECK_EQ(doc_revision(d), rev);
    CHECK_EQ(sum_of(d), sum);
}

static Doc *start(u16 bytes)
{
    Doc *d;
    u16 i;

    make_doc("w.ty", "");
    d = open_ok("w.ty", 0, NULL);
    for (i = 0; i < bytes; i += 40)
        CHECK_EQ(ins(d, 0, "0123456789012345678901234567890123456789", 0),
                 GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    d = open_heard();
    base_rev = saved_rev = safe_rev = doc_revision(d);
    safe_file = -1;
    file_old = 0;
    note(d);
    note_file();
    file_old = 0;
    return d;
}

/* The straight way: one save, and changes between all slices of it. */
static void test_every_step(void)
{
    Doc *d;
    int typing, n;

    for (typing = 0; typing < 2; typing++) {
        seed = 7;
        d = start(1200);
        change(d);
        power_fails(d);
        CHECK_EQ(doc_save_begin(d), GE_OK);
        saved_rev = doc_revision(d);
        power_fails(d);
        for (n = 0; doc_saving(d) && n < 40; n++) {
            if (typing && n < TAKE_OPS)
                change(d);
            slice(d);
            power_fails(d);
        }
        CHECK(n > 7 && n < 40);
        change(d);
        power_fails(d);
        doc_discard(d);
        os_remove(side("w.ty", 'j'));
        d = open_ok("w.ty", 0, NULL);
        CHECK_EQ(sum_of(d), want(saved_rev));
        doc_close(d);
        wipe("c.ty");
        check_clean("w.ty");
    }
}

/* Everything in any order. */
static void test_random(void)
{
    Doc *d;
    int i, k;
    u16 round, limit;

    for (round = 0; round < ROUNDS; round++) {
        seed = 1000UL + round;
        d = start((u16)(rnd(4) * 400));
        limit = round % 2 ? (u16)(300 + rnd(600)) : (u16)60000U;
        doc_side_ops = round % 3 ? (u16)(5 + rnd(20)) : SIDE_OPS;
        doc_history_limit(d, limit);
        for (i = 0; i < STEPS; i++) {
            k = rnd(100);
            if (k < 45) {
                change(d);
            } else if (k < 53) {
                /* Half of the rounds save by themselves: then often while the
                 * file of the save before is being written. */
                if (k < 50 && round % 4 > 1) {
                    int was = doc_modified(d), rc = doc_save_auto(d);

                    CHECK(rc == GE_OK || rc == GE_BUSY);
                    if (rc == GE_BUSY || !was)
                        continue;
                } else {
                    CHECK_EQ(k < 51 ? doc_save_begin(d) :
                             k < 52 ? doc_save(d) : doc_save_version(d, "v"),
                             GE_OK);
                }
                saved_rev = doc_revision(d);
            } else if (k < 55) {
                CHECK_EQ(doc_finish(d), GE_OK);
            } else if (k < 57) {
                /* Another session, with the old one's work or without. */
                if (k == 55) {
                    CHECK_EQ(doc_flush(d), GE_OK);
                    doc_close(d);
                    d = open_heard();
                    safe_rev = doc_revision(d);
                } else {
                    doc_discard(d);
                    d = open_heard();
                    CHECK_EQ(doc_revision(d), saved_rev);
                    safe_rev = saved_rev;
                }
                doc_history_limit(d, limit);
                safe_file = -1;             /* its number may be the same */
                CHECK_EQ(sum_of(d), want(doc_revision(d)));
                CHECK_EQ(doc_modified(d), doc_revision(d) != saved_rev);
            } else {
                slice(d);
            }
            if (doc_revision(d) == saved_rev)
                CHECK(!doc_modified(d));
            note_file();
            if (d->j.f != safe_file)
                file_old = 0;       /* the smaller journal does not know it */
            note_disk(d);
            if (rnd(4) == 0)
                power_fails(d);
        }
        doc_close(d);
        wipe("c.ty");
        os_remove("p.ty");
        os_remove("q.ty");
        os_remove("j.ty");
        check_clean("w.ty");
        if (gt_fails > 20)
            break;
    }
#ifdef GUS_HOST
    CHECK(shrunk > 0 && sides > 0);
#endif
    printf("%lu smaller journals, %lu recovery snapshots\n",
           (unsigned long)shrunk, (unsigned long)sides);
    printf("%lu copies opened\n", (unsigned long)opened);
}

int main(int argc, char **argv)
{
    (void)other_lock;
    (void)other_unlock;
    (void)held;
    (void)toy_plain;
    (void)text;
    (void)fsize;
        os_init(argc, argv);
    if (mem_init(120000UL, 60000UL, 0) != GE_OK)
        return 1;
    GT_RUN(test_every_step);
    GT_RUN(test_random);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
