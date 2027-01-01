/* t_desk_more.c -- Desk's tools: the print queue (DK-9), notifications (DK-10),
 * comparing (DK-11), taking over a lock (DK-12), activity (DK-15), the search
 * index from the menu (DK-17), history settings (SY-19). lpq and lprm are small
 * scripts here. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "app_int.h"
#include "appprint.h"
#include "desk_int.h"
#include "doc_int.h"
#include "gusdesk.h"
#include "gusedit.h"
#include "gusfind.h"
#include "guswrite.h"
#include "guscalc.h"
#include "guscards.h"
#include "t_lockhelp.h"
#include "t_noted.h"

#ifdef GUS_UNIX
extern int putenv(char *);
#endif

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &write_module, &calc_module, &cards_module, &view_module,
    &last_module
};

static void put_file(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    os_write(f, text, (u16)strlen(text));
    os_close(f);
}

/* 2026-03-05 12:00, a Thursday. */
static u32 some_day(void)
{
    return 1772712000UL;
}

/* All that is left for idle time. */
static void settle(void)
{
    TuiWin *w;
    int more = 1;

    tk_drain();
    while (more)
        for (more = 0, w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (strcmp(tui_win_class(w)->name, "activity") == 0)
                more |= tui_win_class(w)->idle(w);
    tk_drain();
    tui_update();
}

static void begin(int tty)
{
    CHECK(tty ? tk_open_tty("vt100", 80, 24, 19200) : tk_open_mem(80, 25));
    app_apply_look();
    app_setting_set("user.name", "Ada");
    CHECK_EQ(app_new("desk"), GE_OK);
    tui_update();
}

static void end(void)
{
    tk_close();
    app_reset();
}

static int cmd(u16 c, const char *arg)
{
    TuiArg a;
    int rc;

    memset(&a, 0, sizeof a);
    a.str = arg;
    rc = tui_cmd(c, &a);
    settle();
    return rc;
}

#define ASKING(steps, call) \
    do { SCRIPT(steps); call; CHECK_EQ(tk_left, 0); settle(); } while (0)

static const char *abs_of(const char *path)
{
    static char buf[GUS_PATH_MAX];

    os_path_abs(buf, sizeof buf, path);
    return buf;
}

static int seen;
static const char *looked;

static void look(void)
{
    seen += dt_sees(looked);
    if (os_getenv("SHOW") != NULL) {
        int y;

        for (y = 0; y < 24; y++)
            printf("%.80s\n", tk_row(y));
    }
}

/* ================= the print queue ================= */

static void test_lpq(void)
{
    static const char *const bsd[] = {
        "lp is ready and printing",
        "Rank   Owner      Job  Files                         Total Size",
        "active ann        12   report.ps                     12345 bytes",
        "1st    bob        13   my letter.ps, b.ps            900 bytes"
    };
    /* As lpq of NetBSD has it (lpr/common_source/displayq.c): what the daemon
     * says first, a name of a user that fills its column, a long list of files
     * cut off. */
    static const char *const netbsd[] = {
        "mill: Warning: lp is down: out of paper",
        "Rank   Owner      Job  Files                                 "
        "Total Size",
        "active administrator 7    (standard input)                      "
        "81 bytes",
        "1st    ann        118  a.ps, b.ps ...                        "
        "1048576 bytes"
    };
    static const char *const lprng[] = {
        "Printer: lp@mill 'the laser'",
        " Queue: 1 printable job",
        " Rank   Owner/ID               Pr/Class Job Files      Size Time",
        "active  ann@mill+12              A    12 (stdin)      2048 12:01:59"
    };
    DkJob j;
    char line[100];
    int kind = 0, i, n = 0;

    for (i = 0; i < 4; i++) {
        gus_strlcpy(line, bsd[i], sizeof line);
        n += dk_lpq_line(line, &kind, &j);
    }
    CHECK_EQ(n, 2);
    CHECK_STR(j.rank, "1st");
    CHECK_STR(j.owner, "bob");
    CHECK_EQ(j.number, 13);
    CHECK_STR(j.file, "my letter.ps, b.ps");
    CHECK_EQ(j.size, 900);
    for (kind = n = i = 0; i < 4; i++) {
        gus_strlcpy(line, lprng[i], sizeof line);
        n += dk_lpq_line(line, &kind, &j);
    }
    CHECK_EQ(n, 1);
    CHECK_STR(j.owner, "ann");
    CHECK_EQ(j.number, 12);
    CHECK_STR(j.file, "(stdin)");
    CHECK_EQ(j.size, 2048);
    for (kind = n = i = 0; i < 4; i++) {
        gus_strlcpy(line, netbsd[i], sizeof line);
        n += dk_lpq_line(line, &kind, &j);
        if (i == 2) {
            CHECK_EQ(j.number, 7);
            CHECK_STR(j.file, "(standard input)");
            CHECK_EQ(j.size, 81);
        }
    }
    CHECK_EQ(n, 2);
    CHECK_STR(j.owner, "ann");
    CHECK_EQ(j.number, 118);
    CHECK_STR(j.file, "a.ps, b.ps ...");
    CHECK_EQ(j.size, 1048576UL);
    kind = 0;
    gus_strlcpy(line, "no entries", sizeof line);
    CHECK_EQ(dk_lpq_line(line, &kind, &j), 0);
}

static void shot_queue(void)
{
    dt_gold("dk_queue");
}

static void test_queue(void)
{
    static const Step none[] = { { 0, 0, look }, { SK_ESC, 0, 0 } };
#ifdef GUS_UNIX
    static const Step jobs[] = { { 0, 0, shot_queue }, { 0, "\033", 0 } };
    static const Step mine[] = {
        { SK_DOWN, 0, 0 }, { SK_ALT | 'a', 0, 0 }, { 0, 0, look },
        { SK_ALT | 'y', 0, 0 }, { SK_ESC, 0, 0 }
    };
    static const Step other[] = {
        { SK_ALT | 'a', 0, 0 }, { 0, 0, look }, { SK_ENTER, 0, 0 },
        { SK_ESC, 0, 0 }
    };
    /* The superuser may cancel the jobs of others: he is asked, and says no. */
    static const Step root[] = {
        { SK_ALT | 'a', 0, 0 }, { 0, 0, look }, { SK_ALT | 'n', 0, 0 },
        { SK_ESC, 0, 0 }
    };
    char me[32], text[400];
    OsStat st;
    OsFile f;
    i16 n;
#endif

    begin(0);
    seen = 0;
    if (os_names_83()) {
        looked = "Jobs of this session.";
        ASKING(none, cmd(CMD_DESK_QUEUE, NULL));
        CHECK_EQ(seen, 1);
        end();
        return;
    }
#ifdef GUS_UNIX
    app_setting_set("print.list", "/no/such/lpq");
    looked = "There is no print spooler";
    ASKING(none, cmd(CMD_DESK_QUEUE, NULL));
    CHECK_EQ(seen, 1);
    put_file("jobs", "Rank   Owner      Job  Files          Total Size\n"
             "active zoe        41   thesis.ps      1234567 bytes\n");
    app_setting_set("print.list", "echo laser is ready; cat jobs");
    app_setting_set("print.cancel", "echo %j %p > gone; echo no such job; "
                    "exit 1");
    app_setting_set("printer", "laser2");
    end();
    begin(1);
    ASKING(jobs, cmd(CMD_DESK_QUEUE, NULL));
    end();
    begin(0);
    CHECK_EQ(os_user_name(me, sizeof me), GE_OK);
    seen = 0;
    if (strcmp(me, "root") == 0) {
        looked = "Cancel job 41, thesis.ps?";
        ASKING(root, cmd(CMD_DESK_QUEUE, NULL));
        CHECK_EQ(os_stat("gone", &st), GE_NOTFOUND);
    } else {
        looked = "belongs to zoe";
        ASKING(other, cmd(CMD_DESK_QUEUE, NULL));
    }
    CHECK_EQ(seen, 1);
    gus_fmt(text, sizeof text, "Rank   Owner      Job  Files\n"
            "active zoe        41   thesis.ps      1234567 bytes\n"
            "1st    %s      42   mine.ps        99 bytes\n", me);
    put_file("jobs", text);
    app_setting_set("print.cancel", "echo %j %p > gone");
    looked = "Cancel job 42, mine.ps?";
    seen = 0;
    ASKING(mine, cmd(CMD_DESK_QUEUE, NULL));
    CHECK_EQ(seen, 1);
    f = os_open("gone", OS_RD);
    n = os_read(f, text, 40);
    os_close(f);
    text[GUS_MAX(n, 0)] = 0;
    CHECK_STR(text, "42 laser2\n");
    /* A name that the shell would take for more is not passed on. */
    app_setting_set("printer", "x; touch bad");
    looked = "The spooler cannot be asked";
    app_setting_set("print.list", "echo %p");
    seen = 0;
    ASKING(none, cmd(CMD_DESK_QUEUE, NULL));
    CHECK_EQ(seen, 1);
    app_setting_set("printer", "");
#endif
    end();
}

/* ================= notifications ================= */

static void shot_notices(void)
{
    looked = "Printed LETTER";
    look();
    looked = "Dentist";
    look();
}

static void test_notices(void)
{
    static const Step empty[] = { { 0, 0, look }, { SK_ESC, 0, 0 } };
    static const Step some[] = {
        { 0, 0, shot_notices }, { SK_ALT | 'l', 0, 0 }, { SK_ESC, 0, 0 }
    };

    begin(0);
    app_notes_clear();
    seen = 0;
    looked = "Nothing has happened";
    ASKING(empty, cmd(CMD_DESK_NOTICES, NULL));
    CHECK_EQ(seen, 1);
    app_notify("Dentist at 14:00");
    app_notify("Printed LETTER.GW, 3 pages");
    seen = 0;
    ASKING(some, cmd(CMD_DESK_NOTICES, NULL));
    CHECK_EQ(seen, 2);
    CHECK(app_note(0) == NULL);
    end();
}

/* ================= comparing ================= */

#ifdef GUS_FULL
static void test_compare(void)
{
    static const Step ok[] = { { 0, 0, look }, { SK_ENTER, 0, 0 } };
    TuiWin *w;

    put_file("a.txt", "The garden in spring\nSnowdrops come first.\n"
             "Then the crocus.\nNobody waters them.\nLast line\n");
    put_file("b.txt", "The garden in spring\nA new line.\n"
             "Snowdrops come first.\nThen the blue crocus.\nLast line\n");
    begin(1);
    CHECK_EQ(dk_compare(abs_of("a.txt"), "b.txt"), GE_OK);
    settle();
    CHECK_STR(tui_win_class(tui_win_active())->name, "compare");
    dt_gold("dk_compare");
    CHECK(dt_sees("3 differences") || dt_sees("2 differences"));
    cmd(CMD_LIST_ONLY, NULL);
    CHECK(!dt_sees("Last line"));
    CHECK(dt_sees("Nobody waters them."));
    cmd(CMD_LIST_ONLY, NULL);
    CHECK(dt_sees("Last line"));
    cmd(CMD_LIST_NEXT, NULL);
    cmd(CMD_LIST_NEXT, NULL);
    cmd(CMD_LIST_NEXT, NULL);
    CHECK(dt_sees("No more differences"));
    cmd(CMD_LIST_PREV, NULL);
    w = tui_win_active();
    cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK(tui_win_active() != w);
    end();
    /* A line more at the end: the one before is the same. */
    put_file("c.txt", "The garden in spring\nLast line\n");
    put_file("d.txt", "The garden in spring\nLast line\nOne more\nAnd one\n");
    begin(1);
    CHECK_EQ(dk_compare("c.txt", "d.txt"), GE_OK);
    settle();
    CHECK(dt_sees("1 difference"));
    CHECK(dt_sees("| Last line"));
    CHECK(dt_sees("> One more"));
    CHECK(dt_sees("> And one"));
    cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK_EQ(dk_compare("d.txt", "c.txt"), GE_OK);
    settle();
    cmd(CMD_LIST_ONLY, NULL);
    CHECK(!dt_sees("Last line"));
    CHECK(dt_sees("One more"));
    cmd(CMD_WINDOW_CLOSE, NULL);
    end();
    begin(0);
    looked = "No differences between";
    seen = 0;
    ASKING(ok, dk_compare("a.txt", "a.txt"));
    CHECK_EQ(seen, 1);
    end();
    begin(1);

    put_file("a.gc", "%gus calc 1\n%sheet 0 Costs\nA1\t\"Bolt\nB1\t2\n"
             "B2\t=B1*2\n%sheet 1 Old\nA1\t1\n");
    put_file("b.gc", "%gus calc 1\n%sheet 3 New\nA1\t1\n%sheet 0 Costs\n"
             "A1\t\"Bolt\nB1\t3\nB2\t=B1*2\nC9\t7\n");
    CHECK_EQ(dk_compare("a.gc", "b.gc"), GE_OK);
    settle();
    dt_gold("dk_cmpcalc");
    CHECK(dt_sees("4 differences"));
    CHECK(!dt_sees("Bolt"));
    cmd(CMD_WINDOW_CLOSE, NULL);

    put_file("a.grf", "%gus rec 1\n%schema cards\n"
             "%field name text:18 Last name\n%field given text:14 First name\n"
             "%field note memo Notes\n%next 5\n"
             "@1\tBabbage\tCharles\tOwes me\\na machine\n@3\tLovelace\tAda\n"
             "@4\tGone\tNow\n");
    put_file("b.grf", "%gus rec 1\n%schema cards\n"
             "%field given text:14 First name\n%field name text:18 Last name\n"
             "%field note memo Notes\n%next 6\n"
             "@1\tCharles\tBabbage\tPaid\n@3\tAda\tLovelace\n"
             "@5\tGrace\tHopper\n");
    CHECK_EQ(dk_compare("a.grf", "b.grf"), GE_OK);
    settle();
    dt_gold("dk_cmprec");
    CHECK(dt_sees("3 differences"));
    CHECK(!dt_sees("Lovelace"));
    cmd(CMD_WINDOW_CLOSE, NULL);
    end();
    begin(0);
    looked = "cannot be compared";
    seen = 0;
    ASKING(ok, dk_compare("a.grf", "b.txt"));
    CHECK_EQ(seen, 1);
    end();
}
#endif

/* ================= versions, activity ================= */

#ifdef GUS_FULL
/* A document with some history. */
static void history(const char *path)
{
    static const char *const text[] = {
        "First thoughts.", " Second thoughts.", " Third."
    };
    DocOpenInfo info;
    u8 op[100];
    Doc *d;
    int i;

    put_file(path, "%gus write 1\n@p \n");
    memset(&info, 0, sizeof info);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, path, 0, &info), GE_OK);
    for (i = 0; i < 3; i++) {
        const u16 n = tx_op_insert(op, sizeof op,
                        tx_len(((TxDoc *)doc_model(d))->text) - 1,
                        (const u8 *)text[i], (u16)strlen(text[i]), 0);

        CHECK_EQ(doc_apply(d, op, n, 0), GE_OK);
        CHECK_EQ(doc_save_version(d, i == 1 ? "for Bob" : ""), GE_OK);
    }
    doc_close(d);
}

static void test_versions(void)
{
    static const Step older[] = { { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 } };
    static const Step none[] = { { 0, 0, look }, { SK_ENTER, 0, 0 } };

    begin(0);
    history("hist.gw");
    ASKING(older, dk_compare_version(abs_of("hist.gw")));
    CHECK_STR(tui_win_class(tui_win_active())->name, "compare");
    CHECK(dt_sees("1 difference"));
    CHECK(dt_sees("First thoughts. Second"));
    cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK_EQ(desk_compare_version(abs_of("hist.gw"), 1), GE_OK);
    settle();
    CHECK(dt_sees("Third."));
    cmd(CMD_WINDOW_CLOSE, NULL);
    looked = "There is no earlier version";
    seen = 0;
    ASKING(none, dk_compare_version("a.txt"));
    CHECK_EQ(seen, 1);
    end();
}

static void test_activity(void)
{
    char me[32];

    os_mkdir("act");
    os_mkdir("act/sub");
    begin(0);
    history("act/plan.gw");
    history("act/sub/idea.gw");
    put_file("act/notes.txt", "x\n");
    CHECK_EQ(dk_activity("act"), GE_OK);
    settle();
    CHECK(dt_sees("2 changed documents below"));
    CHECK(dt_sees("3 changes, saved 3 times"));
    CHECK(dt_sees("plan.gw"));
    CHECK(dt_sees("sub/idea.gw"));
    /* That a file is there is nothing that anyone did to it. */
    CHECK(!dt_sees("notes.txt"));
    CHECK(!dt_sees("file written"));
    CHECK_EQ(os_author_name(me, sizeof me), GE_OK);
    CHECK(dt_sees(me));
    /* One that was asked for has at least a date. */
    CHECK_EQ(dk_activity("act/notes.txt"), GE_OK);
    settle();
    CHECK(dt_sees("file written; not in history"));
    cmd(CMD_WINDOW_CLOSE, NULL);
    /* One document: a row for each save. */
    CHECK_EQ(dk_activity("act/plan.gw"), GE_OK);
    settle();
    CHECK(dt_sees("saved, 1 change  for Bob"));
    cmd(CMD_EDIT_BOTTOM, NULL);
    CHECK_EQ(cmd(CMD_DESK_SELECT, NULL), GE_OK);
    CHECK_STR(tui_win_class(tui_win_active())->name, "write");
    end();
}

/* What was listed, looked at, or opened and left alone is no activity (OWN-21).
 * Nor is a journal without a change, as other versions may have left. */
static void test_browsing(void)
{
    static const Step pick[] = {
        { SK_DOWN, 0, 0 }, { SK_UP, 0, 0 }, { SK_ESC, 0, 0 }
    };
    char side[GUS_PATH_MAX];
    OsFile f;
    u8 buf[JR_HEAD_MAX];
    u16 n;

    os_mkdir("seen");
    os_mkdir("seen/deep");
    os_mkdir("seen/deep/er");
    put_file("seen/readme.md", "x\n");
    put_file("seen/deep/a.txt", "x\n");
    put_file("seen/deep/er/b.gw", "%gus write 1\n@p \n");
    put_file("seen/old.gw", "%gus write 1\n@p \n");

    begin(0);
    CHECK_EQ(dk_files_open("seen"), GE_OK);
    settle();
    CHECK_EQ(dk_files_open("deep"), GE_OK);
    settle();
    ASKING(pick, cmd(CMD_FILE_OPEN, NULL));
    CHECK_EQ(desk_view("seen/readme.md"), GE_OK);
    settle();
    cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK_EQ(app_open("seen/deep/er/b.gw"), GE_OK);
    settle();
    CHECK_STR(tui_win_class(tui_win_active())->name, "write");
    cmd(CMD_WINDOW_CLOSE, NULL);
    n = jr_head_put(buf, "write", NULL);
    CHECK_EQ(os_path_sidecar(side, sizeof side, "seen/old.gw", 'j'), GE_OK);
    f = os_open(side, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    CHECK_EQ(os_write(f, buf, n), n);
    os_close(f);
    CHECK_EQ(dk_activity("seen"), GE_OK);
    settle();
    CHECK(dt_sees("No document with a history below"));
    CHECK(!dt_sees("readme.md"));
    CHECK(!dt_sees("deep"));
    CHECK(!dt_sees("old.gw"));
    end();
}

/* Closing does not wait for the reading (OWN-22), and Esc ends it. */
static void test_activity_stop(void)
{
    TuiWin *w;

    begin(0);
    CHECK_EQ(dk_activity("act"), GE_OK);
    w = tui_win_active();
    CHECK_EQ(tui_win_class(w)->idle(w), 1);
    tui_update();
    CHECK(dt_sees("Reading, Esc stops"));
    tk_type(SK_ESC);
    CHECK(dt_sees("Stopped:"));
    CHECK_EQ(tui_win_class(w)->idle(w), 0);
    tk_type('q');
    CHECK_STR(tui_win_class(tui_win_active())->name, "desk");
    CHECK_EQ(dk_activity("act"), GE_OK);
    w = tui_win_active();
    CHECK_EQ(tui_win_class(w)->idle(w), 1);
    tk_type('q');
    CHECK_STR(tui_win_class(tui_win_active())->name, "desk");
    end();
}

/* Behind damage the reading goes on with the next save, in pieces. */
static void test_activity_damage(void)
{
    char side[GUS_PATH_MAX];
    OsFile f;
    JrHead h;
    u8 buf[JR_HEAD_MAX];
    i16 n;

    begin(0);
    history("seen/hurt.gw");
    CHECK_EQ(os_path_sidecar(side, sizeof side, "seen/hurt.gw", 'j'), GE_OK);
    f = os_open(side, OS_RDWR);
    CHECK(f >= 0);
    n = os_read(f, buf, sizeof buf);
    CHECK_EQ(jr_head_get(buf, (u16)GUS_MAX(n, 0), &h), GE_OK);
    CHECK(os_seek(f, (i32)h.len + 2, OS_SEEK_SET) >= 0);
    CHECK_EQ(os_write(f, "\377\377\377", 3), 3);
    os_close(f);
    CHECK_EQ(dk_activity("seen/hurt.gw"), GE_OK);
    settle();
    CHECK(dt_sees("saved, 1 change"));
    end();
}
#endif

/* ================= locks ================= */

static void test_lock(void)
{
    static const Step ok[] = { { 0, 0, look }, { SK_ENTER, 0, 0 } };
    static const Step yes[] = { { 0, 0, look }, { SK_ALT | 'y', 0, 0 } };
    static const Step no[] = { { 0, 0, look }, { SK_ALT | 'n', 0, 0 } };

    begin(0);
    seen = 0;
    looked = "Nobody has";
    ASKING(ok, dk_unlock("hist.gw"));
    CHECK_EQ(seen, 1);
    other_lock("hist.gw");
    CHECK(held("hist.gw"));
    seen = 0;
    looked = "someone on elsewhere";
    if (os_names_83()) {
        ASKING(no, dk_unlock("hist.gw"));
        CHECK(held("hist.gw"));
        ASKING(yes, dk_unlock("hist.gw"));
        CHECK_EQ(seen, 2);
        CHECK(!held("hist.gw"));
    } else {                            /* a living session keeps it */
        ASKING(ok, dk_unlock("hist.gw"));
        CHECK_EQ(seen, 1);
        CHECK(held("hist.gw"));
        other_unlock("hist.gw");
    }
    (void)yes;
    (void)no;
    end();
}

/* ================= how long versions stay ================= */

static void test_keep(void)
{
    static const Step set[] = {
        { SK_ALT | 'h', 0, 0 }, { '3', 0, 0 }, { SK_ALT | 'd', 0, 0 },
        { '1', 0, 0 }, { '0', 0, 0 }, { SK_ALT | 'k', 0, 0 }, { '1', 0, 0 },
        { '2', 0, 0 }, { '8', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    const u32 now = 1772712000UL, day = 86400UL;
    const u32 noon = now - 5 * day, old = now - 20 * day;

    begin(0);
    /* The usual: hourly after 7 days, daily after 30. */
    CHECK(dk_keep_version(now, noon, noon + 1));
    CHECK(!dk_keep_version(now, old, old + 60));
    CHECK(dk_keep_version(now, old, old + 3600));
    CHECK(dk_keep_version(now, 0, old));
    ASKING(set, cmd(CMD_DESK_KEEP, NULL));
    CHECK_EQ(app_setting_num("history.hourly", 0), 3);
    CHECK_EQ(app_setting_num("history.daily", 0), 10);
    CHECK_EQ(dk_keep_bytes(), 128UL * 1024);
    CHECK(!dk_keep_version(now, noon, noon + 1));
    CHECK(!dk_keep_version(now, old, old + 3600));
    CHECK(dk_keep_version(now, old, old + day));
    app_setting_set("history.hourly", "0");
    app_setting_set("history.daily", "0");
    CHECK(dk_keep_version(now, old, old + 1));
    end();
}

/* ================= the index ================= */

#ifdef GUS_FULL
static void test_index(void)
{
    static const Step make[] = {
        { SK_ALT | 'y', 0, 0 }, { 0, 0, look }, { SK_ENTER, 0, 0 }
    };
    char dir[GUS_PATH_MAX];
    const char *root[1];
    FindHit h;
    Find *f;
    u32 files;
    int n, rc;

    begin(0);
    gus_strlcpy(dir, abs_of("act"), sizeof dir);
    app_setting_set("index.dirs", dir);
    looked = "3 files, 3 of them read";
    seen = 0;
    ASKING(make, cmd(CMD_DESK_INDEX, NULL));
    CHECK_EQ(seen, 1);
    CHECK(noted("Search index made: 3 files"));
    dk_index_use();
    CHECK(find_index_time(&files) != 0);
    CHECK_EQ(files, 3);
    find_index_set(NULL, NULL);
    root[0] = dir;                      /* as Cards asks for a contact */
    put_file("act/link.txt", "see [[gus:cards.grf#17|Ada]]\n");
    CHECK_EQ(desk_find_links(&f, "/x/cards.grf", "17", root, 1), GE_OK);
    for (n = 0; (rc = find_next(f, 1000, &h)) != GE_EOF; )
        n += rc == GE_OK;
    find_end(f);
    CHECK_EQ(n, 1);
    end();
}
#endif

/* The menu of the file manager. */
static void test_files(void)
{
    (void)os_mkdir("act");
    put_file("act/menu.txt", "a\n");
    begin(0);
    CHECK_EQ(cmd(CMD_DESK_FILES, NULL), GE_OK);
    CHECK_EQ(cmd(CMD_FILES_GOTO, abs_of("act")), GE_OK);
    cmd(CMD_EDIT_BOTTOM, NULL);
    CHECK(tui_cmd_state(CMD_FILES_COMPARE) & TUI_CS_ENABLED);
#ifdef GUS_FULL
    CHECK_EQ(cmd(CMD_FILES_ACTIVITY, NULL), GE_OK);
    CHECK_STR(tui_win_class(tui_win_active())->name, "activity");
#endif
    end();
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC", term[] = "GUSTERM=vt100";

    putenv(tz);
    putenv(term);
#endif
    dt_main(argc, argv);
    dk_now = some_day;
    dk_version = "1.0";
    GT_RUN(test_lpq);
    GT_RUN(test_queue);
    GT_RUN(test_notices);
#ifdef GUS_FULL
    GT_RUN(test_compare);
    GT_RUN(test_versions);
    GT_RUN(test_activity);
    GT_RUN(test_browsing);
    GT_RUN(test_activity_stop);
    GT_RUN(test_activity_damage);
#endif
    GT_RUN(test_lock);
    GT_RUN(test_keep);
#ifdef GUS_FULL
    GT_RUN(test_index);
#endif
    GT_RUN(test_files);
    tk_end();
    return GT_END();
}
