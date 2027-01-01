/* t_docmend.c -- gusdoc: documents whose file is not what was saved last, and
 * all ways to them (docmend.c); a power failure at every step in which DOS
 * replaces a file; names on DOS that belong to the user; trouble with the
 * disk. */
#include "t_doctoy.h"
#include <setjmp.h>

static u32 when = 9000;

/* The user pauses, until there is nothing more to do. */
static void rest(Doc *d)
{
    doc_tick(d, when += 10);
    doc_tick(d, when += 600);
    idle_all(d);
}

/* A document "old" that was changed to "new" and saved, but the machine
 * stopped before the file was written; more: and something was typed. */
static void leave(const char *path, int more)
{
    Doc *d;

    make_doc(path, "old");
    d = open_ok(path, 0, NULL);
    CHECK_EQ(del(d, 0, 3, 0), GE_OK);
    CHECK_EQ(ins(d, 0, "new", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    CHECK(doc_saving(d));
    if (more)
        CHECK_EQ(ins(d, 3, "er", 0), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
}

/* What a program finds that reads the file itself. */
static const char *in_file(const char *path)
{
    static char s[80];
    OsFile f = os_open(path, OS_RD);
    i16 n = f >= 0 ? os_read(f, s, sizeof s - 1) : 0;
    char *p;

    if (f >= 0)
        os_close(f);
    s[GUS_MAX(n, 0)] = '\0';
    p = strchr(s, '\n');
    return p != NULL ? p + 1 : "?";
}

static const char *as_read(const char *path)
{
    static char s[80];
    void *m;
    Toy *t;

    if (doc_read(&m, &toy_type, path) != GE_OK)
        return "?";
    t = (Toy *)m;
    memcpy(s, t->data, t->len);
    s[t->len] = '\0';
    toy_destroy(m);
    return s;
}

/* ---- the file is older than the document ---- */

static void test_settle(void)
{
    DocOpenInfo info;
    Doc *d;

    CHECK_EQ(doc_settle("none.ty"), GE_OK);
    leave("a.ty", 1);
    CHECK_STR(in_file("a.ty"), "old");
    CHECK_STR(as_read("a.ty"), "new");
    CHECK_EQ(doc_check("a.ty"), GE_BUSY);
    CHECK_EQ(doc_settle("a.ty"), GE_OK);
    CHECK_STR(in_file("a.ty"), "new");
    CHECK_EQ(doc_check("a.ty"), GE_OK);
    CHECK(doc_list == NULL);
    /* What was not saved is still there for the user. */
    d = open_ok("a.ty", 0, &info);
    CHECK(info.recovered && !info.completed && !info.journal_dropped);
    CHECK_STR(text(d), "newer");
    CHECK_EQ(doc_check("a.ty"), GE_OK);
    doc_discard(d);
    CHECK_STR(in_file("a.ty"), "new");
    check_clean("a.ty");
}

/* Opening it says what happened. */
static void test_told(void)
{
    DocOpenInfo info;
    Doc *d;

    leave("a.ty", 0);
    d = open_ok("a.ty", 0, &info);
    CHECK(info.completed && !info.recovered);
    CHECK_STR(text(d), "new");
    rest(d);
    CHECK_STR(in_file("a.ty"), "new");
    doc_close(d);
    leave("a.ty", 1);
    d = open_ok("a.ty", 0, &info);
    CHECK(info.completed && info.recovered);
    CHECK_EQ(info.recovered_ops, 1);
    doc_discard(d);
    d = open_ok("a.ty", 0, &info);
    CHECK(!info.completed && !info.recovered);
    doc_close(d);
    check_clean("a.ty");
}

static void test_settle_slices(void)
{
    Doc *d;
    int n = 0, rc;

    leave("a.ty", 0);
    while ((rc = doc_settle_slice("a.ty")) > 0 || rc == GE_BUSY) {
        CHECK(++n < 1000);
        if (n >= 1000)
            break;
        if (rc == GE_BUSY)
            os_sleep(100);
    }
    CHECK_EQ(rc, GE_OK);
    CHECK(n > 5);
    CHECK_STR(in_file("a.ty"), "new");
    CHECK(doc_list == NULL);
    CHECK_EQ(doc_settle_slice("a.ty"), GE_OK);
    /* Who wants the document meanwhile gets it, and can change it. */
    leave("a.ty", 1);
    CHECK_EQ(doc_settle_slice("a.ty"), 1);
    CHECK(doc_list != NULL);
    d = open_ok("a.ty", 0, NULL);
    CHECK(!doc_read_only(d));
    CHECK_STR(text(d), "newer");
    /* Its window completes it, not this. */
    CHECK_EQ(doc_settle_slice("a.ty"), GE_OK);
    doc_discard(d);
    leave("a.ty", 1);
    CHECK_EQ(doc_settle_slice("a.ty"), 1);
    CHECK_EQ(doc_settle("a.ty"), GE_OK);
    CHECK_STR(in_file("a.ty"), "new");
    leave("a.ty", 0);
    CHECK_EQ(doc_settle_slice("a.ty"), 1);
    doc_settle_stop();
    CHECK_STR(in_file("a.ty"), "new");
    check_clean("a.ty");
}

/* Another session has the document and has not completed the file: who reads
 * gets a copy. */
static void test_as_saved(void)
{
    char buf[GUS_PATH_MAX];
    OsStat st;
    Doc *d;

    leave("a.ty", 1);
    CHECK_EQ(doc_as_saved("a.ty", buf, sizeof buf), 0);
    CHECK_STR(in_file("a.ty"), "new");
    leave("a.ty", 1);
    other_lock("a.ty");
    CHECK_EQ(doc_check("a.ty"), GE_LOCKED);
    CHECK_EQ(doc_settle("a.ty"), GE_LOCKED);
    CHECK_EQ(doc_as_saved("a.ty", buf, sizeof buf), 1);
    CHECK_STR(in_file(buf), "new");
    CHECK_STR(in_file("a.ty"), "old");
    CHECK_EQ(os_remove(buf), GE_OK);
    other_unlock("a.ty");
    CHECK_EQ(doc_settle("a.ty"), GE_OK);
    CHECK_EQ(os_stat(side("a.ty", 't'), &st), GE_NOTFOUND);
    /* The new file waits for its name and is as long as the old one: only the
     * temporary file tells. */
    leave("a.ty", 0);
    d = open_ok("a.ty", 0, NULL);
    doc_tick(d, when += 10);
    doc_tick(d, when += 600);
    while (d->job == NULL || d->job->step != JS_RENAME)
        CHECK_EQ(doc_idle(d), 1);
    doc_abandon(d);
    CHECK_EQ(fsize("a.ty"), fsize(side("a.ty", 't')));
    CHECK_EQ(doc_check("a.ty"), GE_BUSY);
    CHECK_EQ(doc_settle("a.ty"), GE_OK);
    CHECK_STR(in_file("a.ty"), "new");
    CHECK_EQ(os_stat(side("a.ty", 't'), &st), GE_NOTFOUND);
    check_clean("a.ty");
}

/* ---- DOS replaces a file in steps ---- */

static jmp_buf power;
static int power_at;

static void fails(int place)
{
    if (place == power_at)
        longjmp(power, 1);
}

/* Saves "new" over "old" and lets the power fail after step `place`, or not at
 * all (3). quick: by doc_save_begin; else by doc_save. */
static void cut_save(int place, int quick)
{
    static Doc *d;

    wipe("w.ty");
    os_remove(side("w.ty", 'b'));
    make_doc("w.ty", "old");
    d = open_ok("w.ty", 0, NULL);
    CHECK_EQ(del(d, 0, 3, 0), GE_OK);
    CHECK_EQ(ins(d, 0, "new", 0), GE_OK);
    power_at = place;
    doc_power = fails;
    if (setjmp(power) == 0) {
        if (quick) {
            CHECK_EQ(doc_save_begin(d), GE_OK);
            rest(d);
        } else {
            CHECK_EQ(doc_save(d), GE_OK);
        }
        CHECK_EQ(place, 3);
    }
    doc_power = NULL;
    doc_abandon(d);
}

/* After whatever way in: the document is there, and nothing else. */
static void whole(const char *want)
{
    DocOpenInfo info;
    OsStat st;
    Doc *d = open_ok("w.ty", 0, &info);

    CHECK(!info.journal_dropped && !info.recovered);
    CHECK_STR(text(d), want);
    rest(d);
    CHECK_STR(in_file("w.ty"), want);
    CHECK_EQ(os_stat(side("w.ty", 't'), &st), GE_NOTFOUND);
    CHECK_EQ(os_stat(side("w.ty", 'b'), &st), GE_NOTFOUND);
    doc_close(d);
}

static void test_power(void)
{
    DocOpenInfo info;
    OsStat st;
    Doc *d;
    int place, quick, way;

    if (!os_names_83())
        return;                     /* a rename is one step there */
    for (quick = 0; quick < 2; quick++) {
        for (place = 1; place <= 3; place++) {
            for (way = 0; way < 6; way++) {
                cut_save(place, quick);
                CHECK_EQ(os_stat("w.ty", &st), place == 1 ? GE_NOTFOUND
                                                          : GE_OK);
                CHECK_EQ(os_stat(side("w.ty", 'b'), &st),
                         place == 3 ? GE_NOTFOUND : GE_OK);
                CHECK_EQ(doc_check("w.ty"), place == 1 ? GE_BUSY : GE_OK);
                switch (way) {
                case 0:
                    d = open_ok("w.ty", 0, &info);
                    CHECK_EQ(info.completed, place == 1);
                    CHECK_STR(text(d), "new");
                    doc_close(d);
                    break;
                case 1:
                    CHECK_STR(as_read("w.ty"), "new");
                    break;
                case 2:
                    CHECK_EQ(doc_settle("w.ty"), GE_OK);
                    CHECK_STR(in_file("w.ty"), "new");
                    break;
                case 3:
                    CHECK_EQ(doc_mend_beside(side("w.ty", 'b')), place == 1);
                    CHECK_STR(in_file("w.ty"), "new");
                    break;
                case 4:
                    /* The disk has lost some of the new file. */
                    if (place == 1)
                        put_file(side("w.ty", 't'), "toy 9\nne", 8);
                    CHECK_EQ(doc_settle("w.ty"), GE_OK);
                    CHECK_STR(in_file("w.ty"), "new");
                    break;
                default:
                    if (place == 1)
                        os_remove(side("w.ty", 't'));
                    CHECK_STR(as_read("w.ty"), "new");
                }
                whole("new");
            }
        }
    }
    check_clean("w.ty");
}

/* "Save As" over a file: the journal does not know of it, but nothing is
 * lost. */
static void test_power_as(void)
{
    static Doc *d;
    int place;

    if (!os_names_83())
        return;
    for (place = 1; place <= 2; place++) {
        make_doc("w.ty", "old");
        make_doc("v.ty", "x");
        d = open_ok("v.ty", 0, NULL);
        CHECK_EQ(ins(d, 0, "y", 0), GE_OK);
        CHECK_EQ(doc_flush(d), GE_OK);
        power_at = place;
        doc_power = fails;
        if (setjmp(power) == 0)
            doc_save_as(d, "w.ty");
        doc_power = NULL;
        doc_abandon(d);
        d = open_ok("v.ty", 0, NULL);
        CHECK_STR(text(d), "yx");
        doc_discard(d);
        d = open_ok("w.ty", 0, NULL);
        CHECK_STR(text(d), place == 1 ? "old" : "yx");
        doc_close(d);
        CHECK(place == 1 || strcmp(in_file(side("w.ty", 'b')), "old") == 0);
        os_remove(side("w.ty", 'b'));
        wipe("v.ty");
        wipe("w.ty");
    }
    check_clean("w.ty");
}

/* Files of the user that have the names of companions. */
static void test_names(void)
{
    static const char which[] = "tb$~o0";
    char s[4];
    OsStat st;
    Doc *d;
    u16 i;

    if (!os_names_83())
        return;
    wipe("n.ty");
    make_doc("n.ty", "old");
    for (i = 0; which[i]; i++) {
        s[0] = 'u';
        s[1] = which[i];
        put_file(side("n.ty", which[i]), s, 2);
    }
    d = open_ok("n.ty", 0, NULL);
    CHECK_EQ(ins(d, 0, "a", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    rest(d);
    CHECK_STR(in_file("n.ty"), "aold");
    CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(doc_save_as(d, "n.ty"), GE_OK);
    doc_history_limit(d, 20);       /* a smaller journal is a file, too */
    doc_close(d);
    /* A journal that is no use any more is set aside elsewhere. */
    make_doc("m.ty", "other");
    CHECK_EQ(os_remove("n.ty"), GE_OK);
    CHECK_EQ(os_rename("m.ty", "n.ty"), GE_OK);
    d = open_ok("n.ty", 0, NULL);
    CHECK_STR(text(d), "other");
    doc_close(d);
    wipe("m.ty");
    /* The user has renamed the document: it stays so. */
    os_remove(side("n.ty", 'b'));
    CHECK_EQ(os_rename("n.ty", side("n.ty", 'b')), GE_OK);
    CHECK_EQ(doc_mend_beside(side("n.ty", 'b')), 0);
    CHECK_EQ(doc_settle("n.ty"), GE_OK);
    CHECK_EQ(os_stat("n.ty", &st), GE_NOTFOUND);
    os_remove(side("n.ty", 'b'));
    for (i = 0; which[i]; i++) {
        if (which[i] == 'b')
            continue;
        CHECK_EQ(fsize(side("n.ty", which[i])), 2);
        os_remove(side("n.ty", which[i]));
    }
    os_remove(side("n.ty", '6'));
    check_clean("n.ty");
}

/* ---- the disk ---- */

static int told[3], told_rc;

static void hear(Doc *d, int what, int status)
{
    CHECK_STR(doc_path(d), "k.ty");
    told[what]++;
    told_rc = status;
}

/* The journal takes no more: the user is told before a change is refused, and
 * all that was taken is kept when there is room again. */
static void test_journal_stuck(void)
{
    OsFile good;
    Doc *d;
    int i, n, rc;

    for (i = 0; i < 2; i++) {
        make_doc("k.ty", "");
        d = open_ok("k.ty", 0, NULL);
        doc_trouble_set(hear);
        memset(told, 0, sizeof told);
        CHECK_EQ(ins(d, 0, "a", 0), GE_OK);
        CHECK_EQ(doc_flush(d), GE_OK);
        good = d->j.f;
        d->j.f = os_open("k.ty", OS_RD);    /* cannot be written */
        CHECK(d->j.f >= 0);
        for (n = 1; n < 200; n++) {
            if (i == 0)
                doc_tick(d, when += 300);
            rc = ins(d, 0, "b", 0);
            if (rc != GE_OK)
                break;
            CHECK(told[DOC_T_JOURNAL] == 0 || i == 0);
        }
        CHECK(n > 20 && n < 200);
        CHECK(rc != GE_OK && told_rc == rc);
        CHECK_EQ(doc_keep_error(d), rc);
        CHECK(told[DOC_T_JOURNAL] >= 1 && told[DOC_T_JOURNAL] < 5);
        CHECK_EQ(((Toy *)doc_model(d))->len, n);
        os_close(d->j.f);
        d->j.f = good;
        doc_tick(d, when += 600);
        doc_tick(d, when += 600);
        CHECK_EQ(told_rc, GE_OK);
        CHECK_EQ(doc_keep_error(d), GE_OK);
        CHECK_EQ(ins(d, 0, "c", 0), GE_OK);
        CHECK_EQ(doc_flush(d), GE_OK);
        doc_abandon(d);
        doc_trouble_set(NULL);
        d = open_ok("k.ty", 0, NULL);
        CHECK_EQ(((Toy *)doc_model(d))->len, n + 1);
        doc_discard(d);
    }
    check_clean("k.ty");
}

/* The file cannot be written: said once for each attempt. */
static void test_file_stuck(void)
{
    char tmp[GUS_PATH_MAX];
    Doc *d;

    make_doc("k.ty", "a");
    d = open_ok("k.ty", 0, NULL);
    doc_trouble_set(hear);
    memset(told, 0, sizeof told);
    CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    gus_strlcpy(tmp, side("k.ty", 't'), sizeof tmp);
    CHECK_EQ(os_mkdir(tmp), GE_OK);
    rest(d);
    CHECK_EQ(told[DOC_T_FILE], 1);
    CHECK(doc_saving(d) && doc_save_error(d) == told_rc && told_rc != GE_OK);
    rest(d);
    CHECK_EQ(told[DOC_T_FILE], 1);
    when += 61000UL;
    rest(d);
    CHECK_EQ(told[DOC_T_FILE], 2);
    CHECK_EQ(os_rmdir(tmp), GE_OK);
    /* The next save tries at once. */
    CHECK_EQ(doc_save_begin(d), GE_OK);
    rest(d);
    CHECK(!doc_saving(d));
    CHECK_STR(in_file("k.ty"), "ba");
    doc_trouble_set(NULL);
    doc_close(d);
    check_clean("k.ty");
}

static int shown;               /* calls for progress: somebody waits */

static int show_work(int what, u16 permille)
{
    shown++;
    return 0;
}

/* Saving by itself: nobody waits for a file, however much is changed while it
 * is written. */
static void test_save_auto(void)
{
    static const char ten[] = "0123456789";
    Doc *d;
    u16 i, n;

    make_doc("k.ty", "");
    d = open_ok("k.ty", 0, NULL);
    CHECK_EQ(doc_save_auto(d), GE_OK);
    CHECK(!doc_saving(d));              /* nothing was changed */
    for (i = 0; i < 300; i++)           /* some slices */
        CHECK_EQ(ins(d, 0, ten, 0), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_progress_set(show_work);
    shown = 0;
    CHECK_EQ(ins(d, 0, "a", 0), GE_OK);
    CHECK_EQ(doc_save_auto(d), GE_OK);
    CHECK(!doc_modified(d) && doc_saving(d));
    for (n = 0; n < 6; n++) {           /* more often than SAVES_MAX */
        doc_tick(d, when += 10);
        doc_tick(d, when += 600);
        (void)doc_idle(d);
        (void)doc_idle(d);
        CHECK(d->job != NULL);
        CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
        CHECK_EQ(doc_save_auto(d), GE_BUSY);
        for (i = 0; i < TAKE_OPS + 3; i++)
            CHECK_EQ(ins(d, 0, "c", 0), GE_OK);
        CHECK(doc_modified(d) && doc_saving(d));
        CHECK_EQ(doc_save_auto(d), GE_OK);
        CHECK(!doc_modified(d));
    }
    CHECK_EQ(shown, 0);
    rest(d);
    CHECK(!doc_saving(d));
    CHECK_EQ(shown, 0);
    /* Undo goes back over the save, and that is saved, too. */
    n = ((Toy *)doc_model(d))->len;
    CHECK_EQ(fsize("k.ty") > n, 1);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK(doc_modified(d));
    CHECK_EQ(doc_save_auto(d), GE_OK);
    rest(d);
    CHECK(!doc_modified(d) && !doc_saving(d));
    CHECK_EQ(((Toy *)doc_model(d))->len, n - 1);
    doc_close(d);
    doc_progress_set(NULL);
    d = open_ok("k.ty", DOC_READONLY, NULL);
    CHECK_EQ(((Toy *)doc_model(d))->len, n - 1);
    CHECK_EQ(doc_save_auto(d), GE_PERM);
    doc_close(d);
    check_clean("k.ty");
}

/* What cannot be split waits for a pause in all documents, or 30 s. */
static void test_pause(void)
{
    Doc *d, *e;
    int i, step;

    make_doc("a.ty", "a");
    make_doc("b.ty", "b");
    d = open_ok("a.ty", 0, NULL);
    e = open_ok("b.ty", 0, NULL);
    CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    for (i = 0; i < 100; i++) {
        when += 200;
        CHECK_EQ(ins(e, 0, "x", 0), GE_OK);     /* typing in the other */
        doc_tick(e, when);
        doc_tick(d, when);
        doc_idle(d);
        CHECK(d->job != NULL && d->job->step == JS_OPEN);
    }
    doc_tick(d, when += 600);
    doc_tick(e, when);
    CHECK_EQ(doc_idle(d), 1);
    CHECK_EQ(doc_idle(d), 1);
    CHECK_EQ(d->job->step, JS_SYNC);
    CHECK(d->take == NULL);
    /* Now in this one: in as many places as he wants. */
    for (i = 0; i < 40; i++) {
        CHECK_EQ(ins(d, (u16)(i % 2), "y", 0), GE_OK);
        doc_tick(e, when += 200);
        doc_tick(d, when);
        doc_idle(d);
        step = d->job != NULL ? d->job->step : -1;
        CHECK_EQ(step, JS_SYNC);
    }
    for (i = 0; i < 100 && doc_saving(d); i++) {
        CHECK_EQ(ins(d, 0, "z", 0), GE_OK);
        doc_tick(e, when += 200);
        doc_tick(d, when);
        doc_idle(d);
    }
    CHECK(i > 5 && i < 60);
    CHECK_STR(in_file("a.ty"), "ba");
    doc_discard(d);
    doc_discard(e);
    wipe("b.ty");
    check_clean("a.ty");
}

/* A document without a name has nothing to save, but typing in it counts. */
static void test_nameless(void)
{
    Doc *d, *e;

    make_doc("a.ty", "a");
    d = open_ok("a.ty", 0, NULL);
    e = open_ok(NULL, DOC_CREATE, NULL);
    CHECK_EQ(ins(e, 0, "x", 0), GE_OK);
    CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    doc_tick(d, when += 600);
    doc_tick(e, when);
    CHECK_EQ(ins(e, 0, "y", 0), GE_OK);
    doc_tick(d, when += 600);
    doc_tick(e, when);
    doc_idle(d);
    CHECK_EQ(d->job->step, JS_OPEN);
    doc_tick(d, when += 600);
    doc_tick(e, when);
    idle_all(d);
    CHECK(!doc_saving(d));
    CHECK_STR(in_file("a.ty"), "ba");
    doc_discard(d);
    doc_discard(e);
    check_clean("a.ty");
}

int main(int argc, char **argv)
{
    (void)held;
    (void)toy_plain;
    (void)to_disk;
    os_init(argc, argv);
    if (mem_init(150000UL, 60000UL, 0) != GE_OK)
        return 1;
    GT_RUN(test_told);              /* the type is not known yet */
    leave("a.ty", 0);
    CHECK_EQ(doc_settle("a.ty"), GE_BUSY);
    doc_type_add(&toy_type);
    doc_type_add(&toy_type);
    GT_RUN(test_settle);
    GT_RUN(test_settle_slices);
    GT_RUN(test_as_saved);
    GT_RUN(test_power);
    GT_RUN(test_power_as);
    GT_RUN(test_names);
    GT_RUN(test_journal_stuck);
    GT_RUN(test_file_stuck);
    GT_RUN(test_save_auto);
    GT_RUN(test_pause);
    GT_RUN(test_nameless);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
