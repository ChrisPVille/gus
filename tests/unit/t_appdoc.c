/* t_appdoc.c -- the session and documents in trouble (appdoc.c): what the
 * last session left is completed at the start and in the file manager, the
 * viewer shows what was saved, what cannot be written is told in a line (a box
 * would wait here for ever: nobody answers it). */
#include "t_doctoy.h"
#include "tui_dt.h"
#include "app_int.h"
#include "desk_int.h"
#include "doc_int.h"
#include <setjmp.h>
#ifdef GUS_UNIX
#include <utime.h>
#endif

static int inits;

static int toy_init(void)
{
    inits++;
    doc_type_add(&toy_type);
    return GE_OK;
}

static Doc *shown;             /* the last one that was opened */

static int toy_open(const char *path)
{
    DocOpenInfo info;
    int rc = doc_open(&shown, &toy_type, path, path == NULL
                      ? DOC_CREATE | DOC_KEEP : 0, &info);

    if (rc == GE_OK && path != NULL)
        CHECK(info.recovered);
    return rc;
}

static const GusModule toy_module = {
    "toy", "Toy", "ty", toy_init, toy_open, NULL, NULL
};
static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &toy_module, &view_module, &last_module
};

static int has(const char *path, const char *want)
{
    char s[80];
    OsFile f = os_open(path, OS_RD);
    i16 n = f >= 0 ? os_read(f, s, sizeof s - 1) : 0;
    char *p;

    if (f >= 0)
        os_close(f);
    s[GUS_MAX(n, 0)] = '\0';
    p = strchr(s, '\n');
    return p != NULL && strcmp(p + 1, want) == 0;
}

/* The last session has saved "new" here and stopped. */
static void leave(const char *path)
{
    Doc *d;

    make_doc(path, "old");
    d = open_ok(path, 0, NULL);
    CHECK_EQ(del(d, 0, 3, 0), GE_OK);
    CHECK_EQ(ins(d, 0, "newer", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    doc_abandon(d);
    CHECK(has(path, "old"));
}

static jmp_buf power;

static void fails(int place)
{
    if (place == 1)
        longjmp(power, 1);
}

/* The same on DOS, but it stopped while the file was replaced: there is none of
 * this name. */
static void leave_gap(const char *path)
{
    static Doc *d;
    static OsStat st;
    u32 t = os_ticks();

    make_doc(path, "old");
    d = open_ok(path, 0, NULL);
    CHECK_EQ(del(d, 0, 3, 0), GE_OK);
    CHECK_EQ(ins(d, 0, "newer", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    doc_power = fails;
    if (setjmp(power) == 0) {
        while (doc_saving(d) && os_ticks() - t < 30000) {
            doc_tick(d, os_ticks() + 60000UL);
            (void)doc_idle(d);
        }
        CHECK(0);                       /* it was never replaced */
    }
    doc_power = NULL;
    doc_abandon(d);
    CHECK_EQ(os_stat(path, &st), GE_NOTFOUND);
}

static const char *in_dir(const char *dir, const char *name)
{
    static char path[GUS_PATH_MAX];

    CHECK_EQ(os_path_join(path, sizeof path, dir, name), GE_OK);
    return path;
}

static void begin(void)
{
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    app_docs_start();
}

/* Idle time without keys, until the file is complete or 30 s are over. */
static void wait_for(const char *path)
{
    const u32 t = os_ticks();

    while (!has(path, "newer") && os_ticks() - t < 30000)
        tk_drain();
    tk_drain();
    tui_update();
}

static void end(void)
{
    app_docs_end();
    tk_close();
    app_reset();
}

static void test_start(void)
{
    char data[GUS_PATH_MAX], a[GUS_PATH_MAX], b[GUS_PATH_MAX],
         c[GUS_PATH_MAX], book[GUS_PATH_MAX];
    int i, told = 0;

    CHECK_EQ(os_dir_data(data, sizeof data), GE_OK);
    gus_strlcpy(b, in_dir(data, "b.ty"), sizeof b);
    gus_strlcpy(book, in_dir(data, "notes"), sizeof book);
    (void)os_mkdir(data);
    (void)os_mkdir(book);
    gus_strlcpy(book, in_dir(book, "general"), sizeof book);
    (void)os_mkdir(book);
    gus_strlcpy(c, in_dir(book, "c.ty"), sizeof c);
    CHECK_EQ(os_path_abs(a, sizeof a, "a.ty"), GE_OK);
    leave(a);
    leave(b);
    leave(c);
    app_recent_add(a);
    CHECK_EQ(inits, 0);
    begin();
    wait_for(a);
    wait_for(b);
    wait_for(c);
    CHECK(has(a, "newer") && has(b, "newer") && has(c, "newer"));
    CHECK_EQ(inits, 1);
    CHECK(doc_list == NULL);
    for (i = 0; i < APP_NOTES && app_note(i) != NULL; i++)
        told += strstr(app_note(i), "Completed ") != NULL;
    CHECK_EQ(told, 3);
    end();
    check_clean(a);
    wipe(b);
    wipe(c);
}

static void test_gap(void)
{
    char a[GUS_PATH_MAX];

    if (!os_names_83())
        return;                         /* a rename is one step there */
    CHECK_EQ(os_path_abs(a, sizeof a, "g.ty"), GE_OK);
    leave_gap(a);
    app_recent_add(a);
    begin();
    wait_for(a);
    CHECK(has(a, "newer"));
    CHECK(doc_list == NULL);
    end();
    check_clean(a);
}

/* Not known to the session, but a directory with it is shown. */
static void test_listing(void)
{
    char dir[GUS_PATH_MAX];
    int i;
    Doc *d;

    (void)os_mkdir("dir");
    CHECK_EQ(os_path_abs(dir, sizeof dir, "dir"), GE_OK);
    begin();
    leave("dir/x.ty");
    CHECK_EQ(dk_files_open(dir), GE_OK);
    wait_for("dir/x.ty");
    CHECK(has("dir/x.ty", "newer"));
    CHECK(doc_list == NULL);
    /* Leaving the program in the middle completes it, too. */
    leave("dir/y.ty");
    CHECK_EQ(app_doc_complete("dir/y.ty"), GE_OK);
    CHECK_EQ(app_doc_complete(NULL), GE_BUSY);
    for (i = 0; i < 100 && doc_list == NULL; i++)
        tk_drain();
    end();
    CHECK(has("dir/y.ty", "newer"));
    CHECK(doc_list == NULL);
    d = open_ok("dir/y.ty", 0, NULL);
    CHECK_STR(text(d), "newer");
    doc_close(d);
    wipe("dir/x.ty");
    wipe("dir/y.ty");
}

/* The viewer: the file is completed, or while another session is at it, a
 * copy is shown. */
static void test_view(void)
{
    char journal[GUS_PATH_MAX];

    begin();
    leave("v.ty");
    CHECK_EQ(desk_view("v.ty"), GE_OK);
    tk_drain();
    tui_update();
    CHECK(dt_sees("newer"));
    CHECK(has("v.ty", "newer"));
    CHECK_EQ(tui_win_close(tui_win_active()), 1);
    wipe("v.ty");
    leave("v.ty");
    other_lock("v.ty");
    CHECK_EQ(desk_view("v.ty"), GE_OK);
    tk_drain();
    tui_update();
    CHECK(dt_sees("newer"));
    CHECK(dt_sees("v.ty") || dt_sees("V.TY"));
    CHECK(has("v.ty", "old"));
    CHECK_EQ(tui_win_close(tui_win_active()), 1);
    other_unlock("v.ty");
    CHECK_EQ(os_path_sidecar(journal, sizeof journal, "v.ty", 'j'), GE_OK);
    end();
    wipe("v.ty");
}

static void see_leave(void)
{
    CHECK(dt_sees("k.ty is saved in its journal") ||
          dt_sees("K.TY is saved in its journal"));
    CHECK(dt_sees("completes the file when it is opened"));
}

/* Neither takes keys from the user; leaving explains itself. */
static void test_trouble(void)
{
    static const Step stay[] = { { 0, 0, see_leave }, { 'n', 0, 0 } };
    static const Step go[] = { { 0, 0, see_leave }, { 'y', 0, 0 } };
    char tmp[GUS_PATH_MAX];
    OsFile good;
    Doc *d;
    u32 t = 5000;
    int i, n = 0;

    begin();
    make_doc("k.ty", "a");
    d = open_ok("k.ty", 0, NULL);
    CHECK_EQ(app_doc_sign(d), ' ');
    CHECK_EQ(ins(d, 0, "b", 0), GE_OK);
    CHECK_EQ(doc_save_begin(d), GE_OK);
    CHECK_EQ(app_doc_sign(d), '+');
    gus_strlcpy(tmp, side("k.ty", 't'), sizeof tmp);
    CHECK_EQ(os_mkdir(tmp), GE_OK);
    doc_tick(d, t += 10);
    doc_tick(d, t += 600);
    idle_all(d);
    tui_update();
    CHECK_EQ(app_doc_sign(d), '!');
    CHECK(dt_sees("not written yet;"));
    CHECK(app_note(0) != NULL && strstr(app_note(0), "not written yet;") != NULL);
    SCRIPT(stay);
    CHECK_EQ(app_doc_leave(d, "k.ty"), 0);
    CHECK_EQ(tk_left, 0);
    SCRIPT(go);
    CHECK_EQ(app_doc_leave(d, "k.ty"), 1);
    CHECK_EQ(os_rmdir(tmp), GE_OK);
    CHECK_EQ(app_doc_leave(d, "k.ty"), 1);      /* there is room again */
    CHECK_EQ(app_doc_sign(d), ' ');
    CHECK(has("k.ty", "ba"));
    /* The journal. */
    CHECK_EQ(doc_flush(d), GE_OK);
    good = d->j.f;
    d->j.f = os_open("k.ty", OS_RD);
    CHECK_EQ(ins(d, 0, "c", 0), GE_OK);
    doc_tick(d, t += 10);
    doc_tick(d, t += 1100);
    tui_update();
    CHECK(dt_sees("is not safe:"));
    for (i = 0; i < APP_NOTES && app_note(i) != NULL; i++)
        n++;
    doc_tick(d, t += 10100);
    for (i = 0; i < APP_NOTES && app_note(i) != NULL; i++)
        n--;
    CHECK_EQ(n, 0);                     /* said again, but noted once */
    app_doc_error(d, "do it", GE_FULL);
    tui_update();
    CHECK(dt_sees("The disk is full: cannot do it"));
    os_close(d->j.f);
    d->j.f = good;
    doc_tick(d, t += 600);
    doc_tick(d, t += 600);
    tui_update();
    CHECK(dt_sees("changes are safe again"));
    doc_discard(d);
    end();
    check_clean("k.ty");
}

/* A path as the system shows it: with backslashes on DOS. */
static const char *as_shown(const char *path)
{
    static char s[100];

    gus_strlcpy(s, path, sizeof s);
    return os_path_show(s);
}

/* A long path loses directories in its middle, never letters of its name. */
static void test_path_fit(void)
{
    static const char deep[] = "/home/ann/papers/2026/spring/drafts/for the "
                               "printer/second round/out/report of may.gw";
    char buf[100], text[100];

    CHECK(tk_open_mem(80, 25));
    CHECK_STR(app_path_fit(buf, sizeof buf, "/home/ann/a.gw", "%s"),
              as_shown("/home/ann/a.gw"));
    CHECK_STR(app_path_fit(buf, sizeof buf, deep, "Files copied: %u, to %s"),
              as_shown("/home/.../second round/out/report of may.gw"));
    gus_fmt(text, sizeof text, "Files copied: %u, to %s", 1, buf);
    CHECK(strlen(text) < 78);
    /* No room for the beginning, or for anything but the name. */
    CHECK_STR(app_path_fit(buf, 30, deep, ""),
              as_shown("/home/.../report of may.gw"));
    CHECK_STR(app_path_fit(buf, 25, deep, ""),
              as_shown(".../out/report of may.gw"));
    CHECK_STR(app_path_fit(buf, 21, deep, ""),
              as_shown(".../report of may.gw"));
    CHECK_STR(app_path_fit(buf, 30, "C:\\GUS\\WORK\\LETTERS\\MAY\\"
                           "FIRST.GW", ""), "C:\\...\\LETTERS\\MAY\\FIRST.GW");
    /* A directory with a separator at its end; nothing to leave out. */
    CHECK_STR(app_path_fit(buf, 20, "/home/ann/papers/2026/", ""),
              as_shown("/home/.../2026/"));
    CHECK_STR(app_path_fit(buf, 12, "a-long-name-alone.gw", ""),
              "a-long-name");
    tk_close();
}

/* ---- documents that were never saved ---- */

static void leave_unsaved(const char *s)
{
    static u32 t = 90000UL;
    Doc *d = NULL;

    CHECK_EQ(doc_open(&d, &toy_type, NULL, DOC_CREATE | DOC_KEEP, NULL),
             GE_OK);
    CHECK_EQ(ins(d, 0, s, 0), GE_OK);
    CHECK_EQ(ins(d, 0, s, 0), GE_OK);
    doc_tick(d, t += 10);
    doc_tick(d, t += 600);
    doc_abandon(d);
}

#ifdef GUS_UNIX
/* 2026-03-05 11:55 and 11:50, so that the stored screen is always the same. */
static void set_times(void)
{
    DocUnsaved u[2];
    struct utimbuf t;
    char path[GUS_PATH_MAX];
    int i;

    CHECK_EQ(doc_unsaved_list(u, 2), 2);
    for (i = 0; i < 2; i++) {
        t.actime = t.modtime = 1772711700L - 300 * i;
        CHECK_EQ(doc_unsaved_path(path, sizeof path, u[i].name), GE_OK);
        CHECK_EQ(utime(side(path, 'j'), &t), 0);
    }
}

static u32 noon(void)
{
    return 1772712000UL;
}

static void gold_dialog(void)
{
    dt_gold("unsaved_list_vt100");
}

static void test_unsaved_gold(void)
{
    static const Step close[] = { { 0, 0, gold_dialog }, { 0, "\033", 0 } };
    static char tz[] = "TZ=UTC", term[] = "GUSTERM=vt100";
    char path[GUS_PATH_MAX];
    DocUnsaved u;

    putenv(tz);
    putenv(term);
    dk_now = noon;
    dk_version = "1.0";
    app_setting_set("user.name", "Ann Example");
    CHECK_EQ(app_config_path(path, sizeof path, "recent"), GE_OK);
    os_remove(path);
    app_recent_free();
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    app_apply_look();
    leave_unsaved("ab");
    leave_unsaved("xy");
    set_times();
    app_unsaved_look();
    CHECK_EQ(app_new("desk"), GE_OK);
    tk_drain();
    dt_gold("unsaved_home_vt100");
    SCRIPT(close);
    CHECK_EQ(app_unsaved(), 0);
    CHECK_EQ(tk_left, 0);
    while (doc_unsaved_list(&u, 1) > 0)
        CHECK_EQ(doc_unsaved_drop(u.name), GE_OK);
    tk_close();
    app_reset();
}
#endif

static void gold_list(void)
{
    /* The time is that of the files. */
    CHECK(dt_sees("GUS ended before these documents"));
    CHECK(dt_sees("2 changes"));
    CHECK(dt_sees("Discard"));
}

static void see_ask(void)
{
    CHECK(dt_sees("Discard this document for good?"));
    CHECK(dt_sees("2 changes"));
}

static void see_none(void)
{
    CHECK(dt_sees("There are none."));
}

static void test_unsaved(void)
{
    static const Step close[] = { { 0, 0, gold_list }, { SK_ALT | 'c', 0, 0 } };
    static const Step discard[] = {
        { 0, 0, gold_list }, { SK_ALT | 'd', 0, 0 }, { 0, 0, see_ask }, { SK_ALT | 'n', 0, 0 },
        { 0, 0, gold_list }, { SK_ALT | 'd', 0, 0 }, { SK_ALT | 'y', 0, 0 },
        { 0, 0, gold_list }, { SK_ESC, 0, 0 }
    };
    static const Step open[] = { { 0, 0, gold_list }, { SK_ENTER, 0, 0 } };
    static const Step none[] = { { 0, 0, see_none }, { SK_ENTER, 0, 0 } };
    const GusModule *toy = app_module("toy");
    int i;

    CHECK(tk_open_mem(80, 25));
    leave_unsaved("ab");
    leave_unsaved("xy");
    tk_close();
    begin();
    CHECK_EQ(app_new("desk"), GE_OK);
    /* Counted in idle time, and shown with the next tick. */
    for (i = 0; i < 100 && !dt_sees("unsaved"); i++) {
        os_sleep(50);
        tk_drain();
        tui_update();
    }
    CHECK_EQ(app_unsaved_n, 2);
    CHECK(dt_sees("2 unsaved documents from last time"));
    /* It is the first line: Up goes there, and Enter shows the list. */
    for (i = 0; i < 20; i++)
        CHECK_EQ(tui_cmd(CMD_EDIT_UP, NULL), GE_OK);
    SCRIPT(close);
    CHECK_EQ(tui_cmd(CMD_DESK_SELECT, NULL), GE_OK);
    CHECK_EQ(tk_left, 0);
    CHECK_EQ(app_unsaved_n, 2);
    SCRIPT(discard);
    CHECK_EQ(tui_cmd(CMD_DESK_SELECT, NULL), GE_OK);
    CHECK_EQ(tk_left, 0);
    CHECK_EQ(app_unsaved_n, 1);
    tui_update();
    CHECK(dt_sees("1 unsaved document from last time"));
    CHECK(tk_consistent());
    /* gus toy: the list comes by itself. */
    shown = NULL;
    CHECK_EQ(app_unsaved_offer(app_module("view")), 0);
    SCRIPT(open);
    CHECK_EQ(app_unsaved_offer(toy), 1);
    CHECK_EQ(tk_left, 0);
    CHECK(shown != NULL);
    if (shown != NULL) {
        CHECK_EQ(strlen(text(shown)), 4);
        CHECK(doc_modified(shown));
        doc_discard(shown);
    }
    CHECK_EQ(app_unsaved_n, 0);
    desk_home_changed();
    tui_update();
    CHECK(!dt_sees("from last time"));
    SCRIPT(none);
    CHECK_EQ(tui_cmd(CMD_DESK_UNSAVED, NULL), GE_OK);
    CHECK_EQ(tk_left, 0);
    CHECK_EQ(app_unsaved_offer(toy), 0);
    end();
    CHECK(doc_list == NULL);
}

/* The word on the last line, the number that says that it is another one, and whether the
 * user is asked before it closes: for one of his own and for a shared one. */
static void test_words(void)
{
    static const char *const word[] = {
        "Changed", "Shared", "Sending", "Joining", "OFFLINE", "Reading", "COPY"
    };
    u8 key[GUS_COUNT(word) + 2];
    Doc *d;
    u16 i, j;

    begin();
    (void)toy_init();
    CHECK_EQ(doc_open(&d, &toy_type, NULL, DOC_CREATE, NULL), GE_OK);
    CHECK_STR(app_state(d, 0), "");
    CHECK(!app_doc_asks(d));
    key[GUS_COUNT(word)] = APP_STATE_KEY(d);
    CHECK_EQ(ins(d, 0, "x", 0), GE_OK);
    for (i = 0; i < GUS_COUNT(word); i++) {
        d->share = (u8)i;
        CHECK_STR(app_state(d, 0), word[i]);
        CHECK_EQ(app_doc_asks(d), i == 0 || i == DOC_R_COPY);
        key[i] = APP_STATE_KEY(d);
    }
    d->share = 0;
    d->read_only = 1;
    CHECK_STR(app_state(d, 0), "Read only");
    CHECK(!app_doc_asks(d));
    key[i + 1] = APP_STATE_KEY(d);
    d->read_only = 0;
    for (i = 0; i < GUS_COUNT(key); i++) {
        CHECK(key[i] != 255);
        for (j = 0; j < i; j++)
            CHECK(key[i] != key[j]);
    }
    doc_discard(d);
    end();
}

int main(int argc, char **argv)
{
    (void)held;
    (void)toy_plain;
    (void)to_disk;
    (void)fsize;
    (void)put_file;
    dt_main(argc, argv);
    GT_RUN(test_start);
    GT_RUN(test_gap);
    GT_RUN(test_listing);
    GT_RUN(test_view);
    GT_RUN(test_trouble);
    GT_RUN(test_path_fit);
    GT_RUN(test_unsaved);
    GT_RUN(test_words);
#ifdef GUS_UNIX
    GT_RUN(test_unsaved_gold);
#endif
    tk_end();
    return GT_END();
}
