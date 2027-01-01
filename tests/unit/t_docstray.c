/* t_docstray.c -- gusdoc: documents that were never saved (docstray.c). What a
 * crash leaves of them is listed and opened again; what was closed, discarded or
 * saved leaves nothing; sessions do not take each other's; there is a bound; and
 * a power failure at any moment costs only what had not reached the disk. */
#include "t_doctoy.h"

#ifdef GUS_HOST
#define ROUNDS 60
#define STEPS 80
#define CUTS 8
#define MEMORY 400000UL
#else
#define ROUNDS 6
#define STEPS 25
#define CUTS 2
#define MEMORY 160000UL
#endif

static u32 now = 5000;
static DocUnsaved left[DOC_UNSAVED_MAX];

/* A type whose new documents begin with a text, as an imported file. */
static DocType made_type;

static int create_made(void **model)
{
    Toy *t;
    int rc = toy_create(model);

    if (rc != GE_OK)
        return rc;
    t = (Toy *)*model;
    memcpy(t->data, "imported ", 9);
    t->len = 9;
    return GE_OK;
}

static Doc *fresh(int made)
{
    Doc *d = NULL;

    made_type = toy_type;
    made_type.create = create_made;
    CHECK_EQ(doc_open(&d, made ? &made_type : &toy_type, NULL,
                      DOC_CREATE | DOC_KEEP | (made ? DOC_MADE : 0), NULL),
             GE_OK);
    if (d == NULL)
        os_exit(GT_END());
    CHECK_STR(doc_path(d), "");
    CHECK(d->stray);
    return d;
}

static const char *path_of(const char *name)
{
    static char buf[GUS_PATH_MAX];

    CHECK_EQ(doc_unsaved_path(buf, sizeof buf, name), GE_OK);
    return buf;
}

/* Files of such documents in the settings directory. */
static int files(void)
{
    char dir[GUS_PATH_MAX];
    OsDirEnt e;
    OsDir od;
    int n = 0;

    CHECK_EQ(os_dir_config(dir, sizeof dir), GE_OK);
    CHECK_EQ(os_opendir(&od, dir), GE_OK);
    while (os_readdir(&od, &e) == GE_OK)
        n += gus_strstr(e.name, "unsav", 1) != NULL;
    os_closedir(&od);
    return n;
}

/* The user pauses: what he typed reaches the disk, and idle work is done. */
static void pause(Doc *d)
{
    doc_tick(d, now += 10);
    doc_tick(d, now += 600);
    idle_all(d);
    doc_tick(d, now += 600);
}

static void nothing_left(void)
{
    CHECK_EQ(doc_unsaved_list(NULL, 0), 0);
    CHECK_EQ(files(), 0);
    CHECK_EQ(toy_models, 0);
    CHECK_EQ(mem_used(), 0);
    CHECK(doc_list == NULL);
}

static Doc *again(const char *name, DocOpenInfo *info)
{
    return open_ok(path_of(name), 0, info);
}

static void test_recover(void)
{
    DocOpenInfo info;
    Doc *d = fresh(0), *e;

    CHECK_EQ(ins(d, 0, "abc", 0), GE_OK);
    CHECK_EQ(ins(d, 3, "def", 0), GE_OK);
    pause(d);
    CHECK(d->paused);
    CHECK_EQ(doc_unsaved_list(left, DOC_UNSAVED_MAX), 0);   /* it is open */
    CHECK_EQ(doc_save(d), GE_NOTFOUND);
    CHECK_EQ(doc_save_begin(d), GE_NOTFOUND);
    doc_abandon(d);
    CHECK_EQ(doc_unsaved_list(NULL, 0), 1);
    CHECK_EQ(doc_unsaved_list(left, DOC_UNSAVED_MAX), 1);
    CHECK_EQ(left[0].ops, 2);
    CHECK_EQ(gus_stricmp(os_path_ext(left[0].name), "ty"), 0);
    /* A new document does not take its place. */
    e = fresh(0);
    CHECK_EQ(ins(e, 0, "other", 0), GE_OK);
    d = again(left[0].name, &info);
    CHECK(info.recovered && !info.read_only && !info.journal_dropped);
    CHECK_EQ(info.recovered_ops, 2);
    CHECK_STR(text(d), "abcdef");
    CHECK_STR(doc_path(d), "");
    CHECK(doc_modified(d));
    CHECK_EQ(doc_unsaved_list(NULL, 0), 0);
    /* It goes on, and is lost again. */
    CHECK_EQ(ins(d, 6, "g", 0), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(ins(d, 6, "h", 0), GE_OK);
    pause(d);
    doc_abandon(d);
    d = again(left[0].name, &info);
    CHECK_STR(text(d), "abcdefh");
    /* As when the terminal is gone: closed without an answer. */
    doc_close(d);
    CHECK_EQ(doc_unsaved_list(NULL, 0), 1);
    d = again(left[0].name, &info);
    CHECK_STR(text(d), "abcdefh");
    doc_discard(d);
    doc_discard(e);
    nothing_left();
}

/* Nothing stays of a document that ended as it should. */
static void test_gone(void)
{
    DocOpenInfo info;
    Doc *d = fresh(0);

    doc_close(d);                           /* nothing was typed */
    nothing_left();
    d = fresh(0);
    CHECK_EQ(ins(d, 0, "a", 0), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    doc_close(d);
    nothing_left();
    d = fresh(0);
    pause(d);
    doc_abandon(d);                         /* nothing to recover */
    nothing_left();
    d = fresh(0);
    CHECK_EQ(ins(d, 0, "a", 0), GE_OK);
    pause(d);
    doc_discard(d);
    nothing_left();
    /* Saved, at once and after a crash. */
    wipe("t.ty");
    d = fresh(0);
    CHECK_EQ(ins(d, 0, "abc", 0), GE_OK);
    pause(d);
    CHECK_EQ(doc_save_as(d, "t.ty"), GE_OK);
    CHECK_EQ(files(), 0);
    CHECK_STR(doc_path(d), "t.ty");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(d), "");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK(!doc_modified(d));
    CHECK_EQ(ins(d, 3, "d", 0), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    wipe("t.ty");
    d = fresh(0);
    CHECK_EQ(ins(d, 0, "xyz", 0), GE_OK);
    pause(d);
    doc_abandon(d);
    CHECK_EQ(doc_unsaved_list(left, 1), 1);
    d = again(left[0].name, &info);
    CHECK_EQ(doc_save_as(d, "t.ty"), GE_OK);
    doc_close(d);
    nothing_left();
    d = open_ok("t.ty", 0, &info);
    CHECK(!info.recovered);
    CHECK_STR(text(d), "xyz");
    doc_close(d);
    /* Dropped from the list. */
    d = fresh(0);
    CHECK_EQ(ins(d, 0, "a", 0), GE_OK);
    pause(d);
    doc_abandon(d);
    CHECK_EQ(doc_unsaved_list(left, 1), 1);
    CHECK_EQ(doc_unsaved_drop("letter.ty"), GE_RANGE);
    CHECK_EQ(doc_unsaved_drop(left[0].name), GE_OK);
    nothing_left();
    d = NULL;
    CHECK_EQ(doc_open(&d, &toy_type, path_of(left[0].name), DOC_CREATE, NULL),
             GE_NOTFOUND);
    nothing_left();
    check_clean("t.ty");
}

/* A memo in a dialog and the like: as before, no trace in the settings. */
static void test_not_kept(void)
{
    Doc *d = open_ok(NULL, DOC_CREATE, NULL);

    CHECK_EQ(files(), 0);
    CHECK_EQ(ins(d, 0, "a", 0), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    doc_close(d);
    nothing_left();
}

/* Another session has one open: it is not listed, opened, dropped, nor taken
 * for a new document. */
static void test_locked(void)
{
    char name[DOC_UNSAVED_NAME];
    Doc *d = fresh(0), *e = NULL;

    CHECK_EQ(ins(d, 0, "a", 0), GE_OK);
    pause(d);
    doc_abandon(d);
    CHECK_EQ(doc_unsaved_list(left, 1), 1);
    strcpy(name, left[0].name);
    other_lock(path_of(name));
    CHECK_EQ(doc_unsaved_list(NULL, 0), 0);
    CHECK_EQ(doc_unsaved_list(left, 1), 0);
    CHECK_EQ(doc_unsaved_drop(name), GE_LOCKED);
    CHECK_EQ(doc_open(&e, &toy_type, path_of(name), 0, NULL), GE_LOCKED);
    CHECK(e == NULL);
    e = fresh(0);
    CHECK(gus_stricmp(os_path_base(e->path), name) != 0);
    doc_close(e);
    other_unlock(path_of(name));
    CHECK_EQ(doc_unsaved_list(left, 1), 1);
    /* The same within one session. */
    d = again(name, NULL);
    CHECK_EQ(doc_open(&e, &toy_type, path_of(name), 0, NULL), GE_LOCKED);
    CHECK_EQ(doc_unsaved_drop(name), GE_LOCKED);
    CHECK_STR(text(d), "a");
    doc_discard(d);
    nothing_left();
}

/* More than there is room for: the oldest goes, never one in use. */
static void test_bound(void)
{
    static const char letters[] = "abcdefghijklmnopqrst";
    char s[2], first[DOC_UNSAVED_NAME];
    Doc *d, *live;
    int i;

    live = fresh(0);
    CHECK_EQ(ins(live, 0, "live", 0), GE_OK);
    pause(live);
    s[1] = '\0';
    for (i = 0; i < DOC_UNSAVED_MAX - 1; i++) {
        d = fresh(0);
        s[0] = letters[i];
        CHECK_EQ(ins(d, 0, s, 0), GE_OK);
        pause(d);
        doc_abandon(d);
        if (i == 0) {
            CHECK_EQ(doc_unsaved_list(left, 1), 1);
            strcpy(first, left[0].name);
            os_sleep(2100);             /* DOS counts time by two seconds */
        }
    }
    CHECK_EQ(doc_unsaved_list(NULL, 0), DOC_UNSAVED_MAX - 1);
    d = fresh(0);
    CHECK_EQ(gus_stricmp(os_path_base(d->path), first), 0);
    CHECK_EQ(ins(d, 0, "new", 0), GE_OK);
    pause(d);
    doc_abandon(d);
    CHECK_EQ(doc_unsaved_list(left, DOC_UNSAVED_MAX), DOC_UNSAVED_MAX - 1);
    for (i = 0; i < DOC_UNSAVED_MAX - 1; i++) {
        d = again(left[i].name, NULL);
        CHECK(strcmp(text(d), "a") != 0);
        doc_discard(d);
    }
    CHECK_STR(text(live), "live");
    doc_discard(live);
    nothing_left();
}

/* All places are taken by open documents: the next has undo, and no more. */
static void test_full(void)
{
    Doc *d[DOC_UNSAVED_MAX], *e = NULL;
#ifdef GUS_HOST
    const int n = DOC_UNSAVED_MAX;
#else
    const int n = 0;                    /* not enough memory for so many */
#endif
    int i;

    for (i = 0; i < n; i++)
        d[i] = fresh(0);
    if (n > 0) {
        CHECK_EQ(doc_open(&e, &toy_type, NULL, DOC_CREATE | DOC_KEEP, NULL),
                 GE_OK);
        CHECK(!e->stray);
        CHECK_EQ(ins(e, 0, "a", 0), GE_OK);
        CHECK_EQ(doc_undo(e), GE_OK);
        doc_close(e);
    }
    for (i = 0; i < n; i++)
        doc_close(d[i]);
    nothing_left();
}

/* What did not begin empty is in the recovery snapshot. */
static void test_made(void)
{
    DocOpenInfo info;
    Doc *d = fresh(1);

    pause(d);
    CHECK(!d->side);                    /* nothing was changed yet */
    CHECK_EQ(ins(d, 9, "text", 0), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    nothing_left();                     /* too soon: of no use */
    d = fresh(1);
    CHECK_EQ(ins(d, 9, "text", 0), GE_OK);
    pause(d);
    CHECK(d->side);
    CHECK_EQ(ins(d, 13, "!", 0), GE_OK);
    pause(d);
    doc_abandon(d);
    CHECK_EQ(doc_unsaved_list(left, 1), 1);
    d = again(left[0].name, &info);
    CHECK_STR(text(d), "imported text!");
    CHECK(info.recovered && doc_modified(d));
    /* And once more; the snapshot is not written over. */
    doc_side_ops = 3;
    CHECK_EQ(ins(d, 14, "1", 0), GE_OK);
    CHECK_EQ(ins(d, 15, "2", 0), GE_OK);
    CHECK_EQ(ins(d, 16, "3", 0), GE_OK);
    CHECK_EQ(ins(d, 17, "4", 0), GE_OK);
    pause(d);
    CHECK(d->job == NULL);
    doc_abandon(d);
    doc_side_ops = SIDE_OPS;
    d = again(left[0].name, &info);
    CHECK_STR(text(d), "imported text!1234");
    doc_abandon(d);
    /* Without the snapshot it cannot be had. */
    os_remove(side(path_of(left[0].name), 's'));
    d = NULL;
    CHECK_EQ(doc_open(&d, &toy_type, path_of(left[0].name), 0, NULL),
             GE_FORMAT);
    CHECK_EQ(doc_unsaved_drop(left[0].name), GE_OK);
    nothing_left();
}

/* G2-15: typing in a document without a name holds up the saves of others, and a
 * pause in it lets them go on. */
static void test_others(void)
{
    Doc *d, *e;

    make_doc("a.ty", "a");
    d = open_ok("a.ty", 0, NULL);
    e = fresh(0);
    CHECK_EQ(ins(e, 0, "x", 0), GE_OK);
    CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    doc_tick(d, now += 600);
    doc_tick(e, now);
    CHECK_EQ(ins(e, 0, "y", 0), GE_OK);
    doc_tick(d, now += 600);
    doc_tick(e, now);
    doc_idle(d);
    CHECK_EQ(d->job->step, JS_OPEN);
    doc_tick(d, now += 600);
    doc_tick(e, now);
    idle_all(d);
    CHECK(!doc_saving(d));
    doc_discard(d);
    doc_discard(e);
    wipe("a.ty");
    nothing_left();
}

/* ---- power failures ---- */

#define REVS 400
static u32 seed;
static u32 sum_at[REVS];
static u32 safe_size, safe_rev;     /* what is on the disk for certain */
static int safe_side;               /* the snapshot is, too */
static u32 copies;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

static u32 sum_of(Doc *d)
{
    Toy *t = (Toy *)doc_model(d);

    return gus_crc32(0, t->data, t->len);
}

static void heard(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    CHECK(doc_revision(d) < REVS);
    sum_at[doc_revision(d) % REVS] = sum_of(d);
}

static void copy(const char *from, const char *to, u32 most)
{
    static u8 buf[512];
    OsFile f = os_open(from, OS_RD), g;
    i16 n;

    os_remove(to);
    if (f < 0)
        return;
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

static void note_disk(Doc *d)
{
    if (d->j.f >= 0 && !d->j.unsynced) {
        safe_size = d->j.size;
        if (d->j.len == 0)
            safe_rev = doc_revision(d);
    }
    /* Its entry in the journal has to be there as well. */
    if (d->made && d->side && d->job == NULL && d->j.len == 0 &&
        !d->j.unsynced)
        safe_side = 1;
}

/* The power fails: the files are copied to another number, with less and less
 * of what was not forced to the disk, and looked at as the next start does. */
static void power_fails(Doc *d)
{
    static char other[GUS_PATH_MAX], from[GUS_PATH_MAX];
    const u32 end = d->j.f >= 0 ? d->j.size : 0;
    const int must = safe_rev > 0 && (!d->made || safe_side);
    DocOpenInfo info;
    Doc *e;
    int i, n;
    u32 rev;

    to_disk(d);
    note_disk(d);
    gus_strlcpy(other, path_of("unsav16.ty"), sizeof other);
    for (i = 0; i < CUTS; i++) {
        gus_strlcpy(from, d->jpath, sizeof from);
        copy(from, side(other, 'j'), i == 0 ? end : i == 1 ? safe_size :
             safe_size + rnd((u16)(end - safe_size + 1)));
        gus_strlcpy(from, side(d->path, 's'), sizeof from);
        copy(from, side(other, 's'), i % 3 == 0 || (d->made && safe_side)
             ? 0xFFFFFFFFUL : rnd(2000));
        copies++;
        n = doc_unsaved_list(left, DOC_UNSAVED_MAX);
        CHECK(n == 1 || (n == 0 && !must));
        if (n == 0) {
            CHECK_EQ(fsize(side(other, 'j')), -1);
            continue;
        }
        CHECK_EQ(gus_stricmp(left[0].name, "unsav16.ty"), 0);
        e = NULL;
        n = doc_open(&e, &toy_type, other, 0, &info);
        CHECK(n == GE_OK || (n == GE_FORMAT && d->made && !safe_side));
        if (n == GE_OK) {
            rev = doc_revision(e);
            CHECK(rev >= safe_rev && rev <= doc_revision(d));
            CHECK_EQ(sum_of(e), sum_at[rev % REVS]);
            CHECK(doc_modified(e) && info.recovered && !info.journal_dropped);
            if (i % 2)
                doc_discard(e);
            else
                doc_abandon(e);
        }
        if (n != GE_OK || i % 2 == 0)
            CHECK_EQ(doc_unsaved_drop("unsav16.ty"), GE_OK);
        CHECK_EQ(fsize(side(other, 'j')), -1);
        CHECK_EQ(fsize(side(other, 's')), -1);
    }
}

static void change(Doc *d)
{
    Toy *t = (Toy *)doc_model(d);
    char s[32];
    u16 k = rnd(10), i, n;

    if (k < 2 && doc_can_undo(d)) {
        CHECK_EQ(doc_undo(d), GE_OK);
    } else if (k == 3 && t->len > 40) {
        CHECK_EQ(del(d, rnd((u16)(t->len - 20)), (u16)(1 + rnd(20)), 0),
                 GE_OK);
    } else {
        n = (u16)(1 + rnd(30));
        for (i = 0; i < n; i++)
            s[i] = (char)('a' + rnd(26));
        s[n] = '\0';
        CHECK_EQ(ins(d, rnd((u16)(t->len + 1)), s, 0), GE_OK);
    }
}

static void test_power(void)
{
    Doc *d;
    int i, round;

    for (round = 0; round < ROUNDS; round++) {
        seed = 300UL + (u32)round;
        doc_side_ops = (u16)(round % 3 ? 6 + rnd(20) : SIDE_OPS);
        safe_size = safe_rev = 0;
        safe_side = 0;
        d = fresh(round % 2);
        CHECK_EQ(doc_listen(d, heard, NULL), GE_OK);
        sum_at[0] = sum_of(d);
        for (i = 0; i < STEPS; i++) {
            if (rnd(3) == 0) {
                change(d);
            } else {
                doc_tick(d, now += 10);
                d->ticked = 0;
                doc_tick(d, now += rnd(2) ? 600 : 200);
                doc_idle(d);
            }
            note_disk(d);
            if (rnd(3) == 0)
                power_fails(d);
        }
        doc_discard(d);
        nothing_left();
        if (gt_fails > 20)
            break;
    }
    doc_side_ops = SIDE_OPS;
    printf("%lu copies looked at\n", (unsigned long)copies);
}

int main(int argc, char **argv)
{
    DocUnsaved u;

    (void)toy_plain;
    (void)held;
    (void)put_file;
    os_init(argc, argv);
    if (mem_init(MEMORY, 60000UL, 0) != GE_OK)
        return 1;
    while (doc_unsaved_list(&u, 1) > 0)     /* of a run that failed */
        if (doc_unsaved_drop(u.name) != GE_OK)
            break;
    GT_RUN(test_recover);
    GT_RUN(test_gone);
    GT_RUN(test_not_kept);
    GT_RUN(test_locked);
    GT_RUN(test_bound);
    GT_RUN(test_full);
    GT_RUN(test_made);
    GT_RUN(test_others);
    GT_RUN(test_power);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
