/* t_gus_links.c -- what goes from one module to another: links to any object
 * (NT-8), meeting notes (CL-15), templates and journal pages (NT-6, NT-7),
 * checklists in step with Plan (NT-12), a notebook as web pages (NT-13), and the
 * history of a contact (CD-11). */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "app_int.h"
#include "appprint.h"
#include "desk_int.h"
#include "doc_int.h"
#include "wr_int.h"
#include "nt_int.h"
#include "gusrec.h"
#include "guscards.h"
#include "cal_int.h"
#include "gusplan.h"
#include "guscalc.h"
#include "gusshow.h"

void pl_watch_end(void);          /* pl_int.h has names that cal_int.h has too */
#include "gusedit.h"
#include "tui_int.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &write_module, &notes_module, &cards_module, &cal_module,
    &plan_module, &view_module, &calc_module, &show_module, &last_module
};

#define TODAY 20816L            /* 2026-12-29, a Tuesday */

/* ---- files ---- */

static void put(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, (u16)strlen(text)), (i16)strlen(text));
    os_close(f);
}

static const char *own(const char *name)
{
    static char path[GUS_PATH_MAX];

    CHECK_EQ(rec_default_path(path, sizeof path, name), GE_OK);
    return path;
}

static const char *book(const char *dir, const char *name)
{
    static char path[GUS_PATH_MAX];
    char d[GUS_PATH_MAX];

    CHECK_EQ(nt_book_dir(d, sizeof d, dir), GE_OK);
    CHECK_EQ(os_path_join(path, sizeof path, d, name), GE_OK);
    return path;
}

static const char *file(const char *path)
{
    static char buf[4000];
    OsFile f = os_open(path, OS_RD);
    i16 n = 0;

    if (f >= 0) {
        n = os_read(f, buf, sizeof buf - 1);
        os_close(f);
    }
    buf[GUS_MAX(n, 0)] = 0;
    return buf;
}

static int has(const char *path, const char *text)
{
    return strstr(file(path), text) != NULL;
}

static void data(void)
{
    put(own("cards.grf"), "%gus rec 1\n%schema cards\n"
        "%field name text Last name\n%field given text First name\n"
        "%field email text E-mail\n%next 9\n"
        "@3\tLovelace\tAda\tada@example.org\n"
        "@4\tHopper\tGrace\tgrace@example.org\n");
    put(own("cal.grf"), "%gus rec 1\n%schema cal\n"
        "%field start stamp:16 Starts\n%field end stamp:16 Ends\n"
        "%field repeat text Repeats\n%field title text Title\n"
        "%field place text Place\n%field note memo Notes\n"
        "%field people memo Attendees\n%next 9\n"
        "@1\t2026-12-01 09:00\t2026-12-01 10:00\tFREQ=WEEKLY\tTeam\tRoom 4\t"
        "Budget\\nHiring\t? Ada Lovelace <ada@example.org>\\n"
        "+ Grace Hopper <grace@example.org>\n"
        "@2\t2027-02-03\t\t\tAda Lovelace's talk\n");
    put(own("plan.grf"), "%gus rec 1\n%schema plan\n"
        "%sort pos\n%field pos text Position\n%field level int Level\n"
        "%field title text Title\n"
        "%field status choice(todo|doing|waiting|done) Status\n"
        "%field due date Due\n%field done date Done on\n"
        "%field source text Source\n%next 9\n"
        "@1\ta\t\tCall the printer\n@2\tb\t\tPay the bill\n");
    put(own("report.gw"), "%gus write 1\n@h1 Report\nIntro\n"
        "@h2 Third Quarter\nGood.\n");
}

/* ---- the session ---- */

static u32 clock_now(void)
{
    return (u32)TODAY * 86400UL + 43200UL;
}

/* All input and idle work, as after a pause. */
static void settle(void)
{
    TuiWin *w;
    int busy, i;

    tk_drain();
    for (i = 0, busy = 1; busy && i < 3000; i++) {
        busy = 0;
        (void)tui_settled();
        if (nt_now != NULL)
            nt_now->tick_at = os_ticks() - 5000;
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (tui_win_class(w)->idle != NULL)
                busy |= tui_win_class(w)->idle(w);
    }
    CHECK(i < 3000);
    tui_update();
}

static void start(int tty)
{
    data();
    CHECK(tty ? tk_open_tty("vt100", 80, 24, 19200) : tk_open_mem(80, 25));
    app_apply_look();
    app_print_init();
    app_setting_set("user.name", "Ada");
    app_setting_set("notes.book", "general");
    app_setting_set("notes.sort", "title");
    CHECK_EQ(app_new("desk"), GE_OK);
    settle();
}

static void finish(void)
{
    tk_close();
    cl_watch_drop();
    pl_watch_end();
    ed_clip_clear();
    app_reset();
    CHECK_EQ(mem_used(), 0);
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

/* The module of the active window. */
static const char *front(void)
{
    TuiWin *w = tui_win_active();

    return w != NULL ? tui_win_class(w)->name : "";
}

/* The clipboard's text. */
static const char *clip(void)
{
    static char buf[400];
    const u16 n = ed_clip_text(0, (u8 *)buf, sizeof buf - 1);

    buf[n] = 0;
    if (n > 0 && buf[n - 1] == '\n')
        buf[n - 1] = 0;
    return buf;
}

/* The text of the note shown, '/' for paragraph marks. */
static const char *text(void)
{
    static char buf[900];
    u16 n, i;

    if (nt_now == NULL || nt_now->doc == NULL)
        return "(none)";
    n = tx_read(nt_now->tx->text, 0, (u8 *)buf, sizeof buf - 1);
    for (i = 0; i < n; i++)
        if (buf[i] == '\n')
            buf[i] = '/';
    buf[n] = 0;
    return buf;
}

/* ---- the text of links ---- */

static void test_text(void)
{
    static const char line[] =
        "see [[Other]] and [[gus:a%20b.gw#X%7cY|the b]], [[gus:c.gc]]";
    AppLink l;
    char buf[APP_LINK_MAX], path[GUS_PATH_MAX], want[GUS_PATH_MAX];
    u16 at, n;

    n = app_link_find(line, (u16)strlen(line), 0, &at);
    CHECK_EQ(n, 28);
    CHECK_EQ(at, 18);
    CHECK_EQ(app_link_find(line, (u16)strlen(line), 30, &at), 28);
    CHECK_EQ(at, 18);
    CHECK_EQ(app_link_find(line, (u16)strlen(line), 47, &at), 12);
    CHECK_EQ(app_link_find(line, 40, 47, &at), 0);
    CHECK(app_link_parse(&l, line + 18, 28));
    CHECK_STR(l.path, "a b.gw");
    CHECK_STR(l.pos, "X|Y");
    CHECK_STR(l.label, "the b");
    CHECK(!app_link_parse(&l, "[[Other]]", 9));
    CHECK(!app_link_parse(&l, "gus:", 4));
    CHECK(app_link_parse(&l, "gus:x.gw#12", 11));
    CHECK_STR(l.pos, "12");
    CHECK_STR(l.label, "");
    /* There and back. */
    CHECK_EQ(app_link_make(buf, sizeof buf, "/d/100% [x]|#.gw", "a]b",
                           "La|bel", "/d/from.gw"), GE_OK);
    CHECK(app_link_parse(&l, buf, (u16)strlen(buf)));
    CHECK_STR(l.path, "100% [x]|#.gw");
    CHECK_STR(l.pos, "a]b");
    CHECK_EQ(app_link_make(buf, 12, "/d/long name.gw", NULL, NULL, NULL),
             GE_TOOBIG);
    /* Beside the document first, then among the user's own. */
    data();
    CHECK(app_link_parse(&l, "gus:report.gw", 13));
    CHECK_EQ(app_link_path(&l, "/tmp/none/x.gw", path, sizeof path), GE_OK);
    CHECK_EQ(os_path_abs(want, sizeof want, own("report.gw")), GE_OK);
    CHECK_STR(path, want);
    CHECK(app_link_parse(&l, "gus:nothing.gw", 14));
    CHECK_EQ(app_link_path(&l, NULL, path, sizeof path), GE_NOTFOUND);
}

/* ---- copied in one module, followed from a note ---- */

static void follow(const char *link)
{
    static char title[] = "Links 0";
    char line[GUS_PATH_MAX];

    title[6]++;                         /* another note each time */
    CHECK_EQ(app_new("notes"), GE_OK);
    settle();
    CHECK_EQ(notes_add(title, link, NULL, line, sizeof line), GE_OK);
    CHECK_EQ(app_open_at(line, NULL), GE_OK);
    settle();
    CHECK_STR(front(), "notes");
    CHECK_EQ(gus_strstr(text(), link, 0) != NULL, 1);
    ed_goto(nt_now->v, tx_len(nt_now->tx->text) - 5);
    CHECK_EQ(nt_follow(nt_now), GE_OK);
    settle();
}

static void see_templates(void)
{
    CHECK(dt_sees("New from Template"));
    CHECK(dt_sees("Letter"));
}

#ifndef GUS_DOS
/* A second goes by. */
static void tick(void)
{
    TuiEvent ev;
    TuiWin *w = tui_win_active();

    memset(&ev, 0, sizeof ev);
    ev.type = TUI_EV_TICK;
    tui_win_class(w)->event(w, &ev);
    tui_update();
}
#endif

/* Desk's day is that of Cal, which goes by the zone in its settings. */
static void test_home_day(void)
{
#ifndef GUS_DOS
    char s[80];

    start(0);
    gus_fmt(s, sizeof s, "%ld 1 9:00  Before\n%ld 2 9:00  After\n", TODAY,
            TODAY + 1);
    CHECK_EQ(app_agenda_set("cal", s), GE_OK);
    CHECK_EQ(app_setting_set("cal.zone", "UTC-11:00 <-11>11"), GE_OK);
    desk_home_changed();
    tick();
    CHECK(dt_sees("Tuesday, 2026-12-29"));
    CHECK(dt_sees("Before") && !dt_sees("After"));
    CHECK_EQ(app_setting_set("cal.zone", "UTC+13:00 <+13>-13"), GE_OK);
    tick();
    CHECK(dt_sees("Wednesday, 2026-12-30"));
    CHECK(!dt_sees("Before") && dt_sees("After"));
    CHECK_EQ(app_setting_set("cal.zone", ""), GE_OK);
    cl_zone_forget();
    finish();
#endif
}

/* At the Desk, before anything of Write was used. */
static void test_desk_template(void)
{
    static const Step first[] = { { 0, 0, see_templates }, { SK_ENTER, 0, 0 } };

    start(0);
    CHECK(tui_cmd_state(CMD_FILE_TEMPLATE) & TUI_CS_ENABLED);
    ASKING(first, CHECK_EQ(tui_cmd(CMD_FILE_TEMPLATE, NULL), GE_OK));
    CHECK_STR(front(), "write");
    CHECK_STR(tui_win_title(tui_win_active()), "Untitled 1");
    finish();
}

static void test_modules(void)
{
    char link[APP_LINK_MAX];

    start(0);
    /* A contact. */
    CHECK_EQ(cards_show(3), GE_OK);
    settle();
    cmd(CMD_LINK_COPY, NULL);
    CHECK_STR(clip(), "[[gus:cards.grf#3|Ada Lovelace]]");
    gus_strlcpy(link, clip(), sizeof link);
    CHECK_EQ(cards_show(4), GE_OK);
    follow(link);
    CHECK_STR(front(), "cards");
    cmd(CMD_LINK_COPY, NULL);
    CHECK_STR(clip(), link);
    /* A task. */
    CHECK_EQ(plan_show(2), GE_OK);
    settle();
    cmd(CMD_LINK_COPY, NULL);
    CHECK_STR(clip(), "[[gus:plan.grf#2|Pay the bill]]");
    gus_strlcpy(link, clip(), sizeof link);
    CHECK_EQ(plan_show(1), GE_OK);
    follow(link);
    CHECK_STR(front(), "plan");
    cmd(CMD_LINK_COPY, NULL);
    CHECK_STR(clip(), link);
    /* One date of an event that repeats. */
    CHECK_EQ(cal_show(TODAY), GE_OK);
    settle();
    cmd(CMD_CAL_DAY, NULL);
    cmd(CMD_LINK_COPY, NULL);
    CHECK_STR(clip(), "[[gus:cal.grf#1@2026-12-29|Team]]");
    follow("[[gus:cal.grf#1@2026-12-15|Team]]");
    CHECK_STR(front(), "cal");
    cmd(CMD_LINK_COPY, NULL);
    CHECK_STR(clip(), "[[gus:cal.grf#1@2026-12-15|Team]]");
    finish();
}

/* A note, at a heading; and a document of Write, whose module may not know
 * positions yet. */
static void test_note_link(void)
{
    char path[GUS_PATH_MAX];

    start(0);
    put(book("general", "target.gw"), "%gus write 1\n@h1 Target\nText\n"
        "@h2 Second part\nMore\n");
    CHECK_EQ(app_new("notes"), GE_OK);
    settle();
    gus_strlcpy(path, book("general", "target.gw"), sizeof path);
    CHECK_EQ(app_open_at(path, "second part"), GE_OK);
    settle();
    CHECK_EQ(ed_pos(nt_now->v), 12);
    CHECK_EQ(app_open_at(path, "par 2"), GE_OK);
    CHECK_EQ(ed_pos(nt_now->v), 7);
    nt_now->focus = NT_EDIT;
    ed_goto(nt_now->v, 25);
    CHECK_EQ(cmd(CMD_LINK_COPY, NULL), GE_OK);
    CHECK(strstr(clip(), "target.gw#Second part|Second part]]") != NULL);
    follow("[[gus:report.gw]]");
    CHECK_STR(front(), "write");
    finish();
}

/* ---- templates, journal, meeting ---- */

static void test_journal(void)
{
    char path[GUS_PATH_MAX];

    start(0);
    CHECK_EQ(notes_journal_path(TODAY, path, sizeof path), GE_NOTFOUND);
    CHECK_EQ(cmd(CMD_NOTES_JOURNAL, NULL), GE_OK);
    CHECK_STR(front(), "notes");
    CHECK_STR(text(), "2026-12-29/Today//To Do/[ ] /");
    CHECK_EQ(notes_journal_path(TODAY, path, sizeof path), GE_OK);
    CHECK_STR(os_path_base(path), "20261229.gw");
    CHECK(has(path, "%tags journal"));
    /* The same page again, from the calendar. */
    ed_goto(nt_now->v, 0);
    CHECK_EQ(notes_journal(TODAY), GE_OK);
    settle();
    CHECK_STR(text(), "2026-12-29/Today//To Do/[ ] /");
    CHECK_EQ(cal_show(TODAY + 1), GE_OK);
    settle();
    cmd(CMD_CAL_JOURNAL, NULL);
    CHECK_STR(front(), "notes");
    CHECK(strncmp(text(), "2026-12-30/", 11) == 0);
    finish();
}

/* The user has changed a template, and made one himself. */
static void test_template(void)
{
    static const Step mine[] = {
        { SK_ENTER, NULL, 0 }, { 'N', NULL, 0 }, { 'e', NULL, 0 },
        { 'w', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    const TxStore *t;

    start(0);
    put(book("template", "aletter.gw"), "%gus write 1\n%tags letter\n"
        "@h1 {title}\n\\b{Dear} {title},\nWith {people}\n"
        "@li {agenda}\nby {user} {foo}\n");
    CHECK_EQ(app_new("notes"), GE_OK);
    settle();
    ASKING(mine, tui_cmd(CMD_NOTES_TEMPLATE, NULL));
    /* The lines with nobody and without an agenda are left out. */
    CHECK_STR(text(), "New/Dear New,/by Ada {foo}/");
    t = nt_now->tx->text;
    CHECK(tx_attr(t, 4) & TXA_BOLD);
    CHECK(!(tx_attr(t, 9) & TXA_BOLD));
    CHECK(has(doc_path(nt_now->doc), "%tags letter"));
    /* One with a name of its own: the note has the title that was typed. */
    put(book("template", "aletter.gw"), "%gus write 1\n"
        "@h1 A visit\n@p {title}, seen by {user}\n");
    ASKING(mine, tui_cmd(CMD_NOTES_TEMPLATE, NULL));
    CHECK_STR(text(), "New/New, seen by Ada/");
    CHECK_EQ(tx_attr(nt_now->tx->text, 3) & TXP_STYLE, TXS_H1);
    finish();
}

static void test_meeting(void)
{
    NotesFill f;

    start(0);
    CHECK_EQ(cal_show(TODAY), GE_OK);
    settle();
    cmd(CMD_CAL_DAY, NULL);
    cmd(CMD_CAL_MEETING, NULL);
    CHECK_STR(front(), "notes");
    CHECK_STR(text(), "Team, 2026-12-29/2026-12-29, 9:00-10:00, Room 4/"
              "[[gus:cal.grf#1@2026-12-29|Team]]/Attendees/"
              "Ada Lovelace <ada@example.org>/"
              "Grace Hopper <grace@example.org>/"
              "Agenda/Budget/Hiring/Notes//To Do/[ ] /");
    CHECK(strstr(doc_path(nt_now->doc), "meetings") != NULL);
    /* From the note back to the event, and to the same note again. */
    ed_goto(nt_now->v, 60);
    CHECK_EQ(nt_follow(nt_now), GE_OK);
    settle();
    CHECK_STR(front(), "cal");
    cmd(CMD_CAL_MEETING, NULL);
    CHECK_STR(front(), "notes");
    CHECK_EQ(nt_now->book.n, 1);
    /* Without a place, and without a time either: no commas for them. */
    memset(&f, 0, sizeof f);
    f.date = "2027-02-03";
    f.time = "9:00-9:30";
    f.place = "";
    CHECK_EQ(notes_page("One", "meeting", &f), GE_OK);
    settle();
    CHECK(strncmp(text(), "One/2027-02-03, 9:00-9:30/Attend", 32) == 0);
    f.time = NULL;
    f.place = "Hall";
    CHECK_EQ(notes_page("Two", "meeting", &f), GE_OK);
    settle();
    CHECK(strncmp(text(), "Two/2027-02-03, Hall/Attend", 27) == 0);
    /* The first of a list takes the comma behind it along. */
    put(book("template", "meeting.gw"), "%gus write 1\n@h1 {title}\n"
        "{time}, {place}, {date}\nAt {place}, {time}.\n");
    CHECK_EQ(notes_page("Three", "meeting", &f), GE_OK);
    settle();
    CHECK_STR(text(), "Three/Hall, 2027-02-03/At Hall./");
    finish();
}

/* ---- checklists ---- */

static u8 state(u32 id)
{
    u8 s = 9;

    CHECK_EQ(plan_states(&id, &s, 1), GE_OK);
    return s;
}

static void test_check(void)
{
    char path[GUS_PATH_MAX];

    start(0);
    put(book("general", "list.gw"), "%gus write 1\n@h1 List\n"
        "[ ] Bill [[gus:plan.grf#2|task]]\nMilk\n"
        "[x] Gone [[gus:plan.grf#77|task]]\n");
    gus_strlcpy(path, book("general", "list.gw"), sizeof path);
    CHECK_EQ(app_open_at(path, NULL), GE_OK);
    CHECK_EQ(app_new("notes"), GE_OK);
    CHECK_EQ(app_open_at(path, NULL), GE_OK);
    settle();
    CHECK_STR(front(), "notes");
    nt_now->focus = NT_EDIT;
    /* Here, and it is done in Plan. */
    ed_goto(nt_now->v, 8);
    CHECK_EQ(cmd(CMD_NOTES_CHECK, NULL), GE_OK);
    CHECK(strstr(text(), "/[x] Bill") != NULL);
    CHECK_EQ(state(2), PLAN_DONE);
    CHECK_EQ(cmd(CMD_NOTES_CHECK, NULL), GE_OK);
    CHECK(strstr(text(), "/[ ] Bill") != NULL);
    CHECK_EQ(state(2), PLAN_TODO);
    /* In Plan, and it is done here, when the note is seen again. */
    CHECK_EQ(plan_set_done(2, 1), PLAN_DONE);
    CHECK(strstr(text(), "/[ ] Bill") != NULL);
    nt_now->check = 1;
    nt_now->check_at = 0;
    settle();
    CHECK(strstr(text(), "/[x] Bill") != NULL);
    CHECK(strstr(text(), "/[x] Gone") != NULL);
    cmd(CMD_EDIT_UNDO, NULL);
    CHECK(strstr(text(), "/[ ] Bill") != NULL);
    cmd(CMD_EDIT_REDO, NULL);
    /* A line becomes one with a box, and a task. */
    ed_goto(nt_now->v, tx_para_pos(nt_now->tx->text, 2));
    CHECK_EQ(cmd(CMD_NOTES_TASK, NULL), GE_OK);
    CHECK(strstr(text(), "/[ ] Milk [[gus:") != NULL);
    CHECK(strstr(text(), "plan.grf#9|task]]/") != NULL);
    CHECK_EQ(state(9), PLAN_TODO);
    CHECK(has(own("plan.grf"), "Milk"));
    CHECK(has(own("plan.grf"), "gus:"));
    CHECK_EQ(cmd(CMD_NOTES_TASK, NULL), GE_EXISTS);
    /* One without a task. */
    ed_goto(nt_now->v, 0);
    CHECK_EQ(cmd(CMD_NOTES_CHECK, NULL), GE_OK);
    CHECK(strncmp(text(), "[ ] List/", 9) == 0);
    /* Plan leads back to the note. */
    CHECK_EQ(plan_show(9), GE_OK);
    settle();
    cmd(CMD_PLAN_SOURCE, NULL);
    CHECK_STR(front(), "notes");
    finish();
}

/* ---- web pages ---- */

static void test_publish(void)
{
    static char name[] = "notes", what[] = "--publish", dir[] = "site",
        in[] = "--book", web[] = "web";
    char *argv[6];
    const char *ext = os_names_83() ? ".htm" : ".html";
    char path[60];

    data();
    put(book("web", "one.gw"), "%gus write 1\n%tags home\n@h1 One & only\n"
        "\\b{Bold} <tag>\n@li a\n@li2 b\n@li c\n@ol first\n"
        "@p See [[Two]], [[Nobody]], [[gus:two.gw#Part|part of it]],"
        " [[gus:report.gw|the report]] and [[gus:cards.grf#3|Ada]].\n"
        "[ ] Bill [[gus:plan.grf#2|task]]\n");
    put(book("web", "two.gw"), "%gus write 1\n@h1 Two\n@h2 Part\n"
        "Back to [[One & only]]\n");
    argv[0] = name;
    argv[1] = in;
    argv[2] = web;
    argv[3] = what;
    argv[4] = dir;
    argv[5] = NULL;
    CHECK_EQ(plan_set_done(2, 1), PLAN_DONE);
    CHECK_EQ(notes_module.batch(5, argv), 0);
    gus_fmt(path, sizeof path, "site/index%s", ext);
    CHECK(has(path, "<!DOCTYPE html"));
    CHECK(has(path, "One &amp; only</a> - home"));
    CHECK(has(path, "Two</a>"));
    gus_fmt(path, sizeof path, "site/one%s", ext);
    CHECK(has(path, "<title>One &amp; only</title>"));
    CHECK(has(path, "<h1>One &amp; only</h1>"));
    CHECK(has(path, "&lt;tag&gt;"));
    CHECK(has(path, "<b>Bold</b>"));
    CHECK(has(path, "<ul>\n<li>a<ul>\n<li>b</li>\n</ul>\n</li>\n<li>c</li>\n"
              "</ul>\n<ol>\n<li>first</li>\n</ol>"));
    CHECK(has(path, os_names_83() ? "<a href=\"two.htm\">Two</a>"
              : "<a href=\"two.html\">Two</a>"));
    CHECK(has(path, ", Nobody, "));
    CHECK(has(path, "\">part of it</a>"));
    CHECK(has(path, "<a href=\"files/report.gw\">the report</a>"));
    /* Not the address book. */
    CHECK(has(path, " and Ada."));
    CHECK(has(path, "[x] Bill"));
    CHECK(has("site/files/report.gw", "Third Quarter"));
    CHECK(!has("site/files/cards.grf", "Ada"));
    gus_fmt(path, sizeof path, "site/two%s", ext);
    CHECK(has(path, "Linked from: <a href="));
    argv[4] = NULL;
    CHECK_EQ(notes_module.batch(4, argv), 1);
    pl_watch_end();
    app_reset();
    CHECK_EQ(mem_used(), 0);
}

/* ---- history ---- */

static void gold_history(void)
{
    TuiWin *w = tui_win_active();       /* the dialog */
    int i;

    for (i = 0; i < 9000 && tui_win_class(w)->idle(w); i++)
        ;
    CHECK(i < 9000);
    tui_update();
    dt_gold("cards_history_vt100");
}

/* Documents lie in the home directory, not in that of the suite. */
static void see_letter(void)
{
    TuiWin *w = tui_win_active();
    int i;

    for (i = 0; i < 9000 && tui_win_class(w)->idle(w); i++)
        ;
    tui_update();
    CHECK(dt_sees("Offer  offer.gw"));
}

/* A directory made as deep as a path of n bytes; its path in buf. */
static void dig(char *buf, u16 n)
{
    u16 k;

    CHECK_EQ(os_path_abs(buf, GUS_PATH_MAX, own("deep")), GE_OK);
    (void)os_mkdir(buf);
    while ((k = (u16)strlen(buf)) + 1U < n) {
        k = (u16)GUS_MIN(n - k - 1U, 30);
        gus_strlcat(buf, "/", GUS_PATH_MAX);
        buf[strlen(buf) + k] = 0;
        memset(buf + strlen(buf), 'd', k);
        k = (u16)os_mkdir(buf);
        CHECK(k == (u16)GE_OK || k == (u16)GE_EXISTS);
    }
}

/* Files whose paths begin alike, files with one name, and paths as long as the
 * system takes, and longer. */
static void test_publish_long(void)
{
    static char deep[GUS_PATH_MAX], path[GUS_PATH_MAX], text[1200];
    static const char tail[] = "/a-document-with-a-long-name.gw";
    NtBook *b;
    u16 files, lost;

    data();
    dig(deep, (u16)(GUS_PATH_MAX - 1 - sizeof tail));
    gus_fmt(path, sizeof path, "%s/first.gw", deep);
    put(path, "%gus write 1\nThe first\n");
    gus_fmt(path, sizeof path, "%s/second.gw", deep);
    put(path, "%gus write 1\nThe second\n");
    gus_fmt(path, sizeof path, "%s/report.gw", deep);
    put(path, "%gus write 1\nAnother report\n");
    gus_fmt(path, sizeof path, "%s%s", deep, tail);
    CHECK_EQ(strlen(path), GUS_PATH_MAX - 2);
    put(path, "%gus write 1\nThe longest\n");
    gus_fmt(text, sizeof text, "%%gus write 1\n@h1 Files\n"
            "[[gus:%s/first.gw|1st]] [[gus:%s/second.gw|2nd]]\n"
            "[[gus:report.gw|ours]] [[gus:%s/report.gw|theirs]]\n"
            "[[gus:report.gw|again]] [[gus:%s%s|longest]]\n", deep, deep,
            deep, deep, tail);
    put(book("long", "files.gw"), text);
    b = (NtBook *)mem_palloc(sizeof *b);
    CHECK_EQ(nt_book_dir(path, sizeof path, "long"), GE_OK);
    CHECK_EQ(nt_book_open(b, path, NT_BY_DATE), GE_OK);
    CHECK_EQ(nt_publish(b, "site2", NULL, &files, &lost), GE_OK);
    CHECK_EQ(lost, 0);
    CHECK_EQ(files, 7);
    CHECK(has("site2/files.html", "files/first.gw\">1st"));
    CHECK(has("site2/files.html", "files/second.gw\">2nd"));
    CHECK(has("site2/files.html", "files/report.gw\">ours"));
    CHECK(has("site2/files.html", "files/report-2.gw\">theirs"));
    CHECK(has("site2/files.html", "files/report.gw\">again"));
    CHECK(has("site2/files/first.gw", "The first"));
    CHECK(has("site2/files/second.gw", "The second"));
    CHECK(has("site2/files/report.gw", "Third Quarter"));
    CHECK(has("site2/files/report-2.gw", "Another report"));
    CHECK(has("site2/files/a-document-with-a-long-name.gw", "longest"));
    /* No room for "/files/" and the longest name: no link, and it is said. */
    CHECK_EQ(nt_publish(b, deep, NULL, &files, &lost), GE_OK);
    CHECK_EQ(lost, 1);
    gus_fmt(path, sizeof path, "%s/files.html", deep);
    CHECK(has(path, "files/first.gw\">1st"));
    CHECK(has(path, "</a> longest"));
    nt_book_close(b);
    mem_pfree(b);
    app_reset();
    CHECK_EQ(mem_used(), 0);
}

static void test_history(void)
{
    static const Step look[] = {
        { 0, NULL, gold_history }, { 0, "\r", 0 }
    };
    static const Step again[] = {
        { 0, NULL, see_letter }, { 0, "\033", 0 }
    };
    char path[GUS_PATH_MAX];

    start(1);
    put(book("general", "about.gw"), "%gus write 1\n@h1 Engines\n"
        "Ask [[gus:cards.grf#3|Ada]] about it\n");
    put(book("general", "other.gw"), "%gus write 1\n@h1 Other\nNothing\n");
    CHECK_EQ(cards_show(3), GE_OK);
    settle();
    ASKING(look, tui_cmd(CMD_CARDS_HISTORY, NULL));
    CHECK_STR(front(), "cal");
    CHECK_EQ(os_dir_home(path, sizeof path), GE_OK);
    CHECK_EQ(os_path_join(path, sizeof path, path, "offer.gw"), GE_OK);
    put(path, "%gus write 1\n%title Offer\n@p Dear Ada Lovelace,\n");
    CHECK_EQ(cards_show(3), GE_OK);
    settle();
    ASKING(again, tui_cmd(CMD_CARDS_HISTORY, NULL));
    (void)os_remove(path);
    finish();
}

/* ---- places in documents of Write, Calc and Show ---- */

/* The document of Write or Show in front: the text from the cursor on. */
static const char *here(void)
{
    static char buf[12];
    WrWin *w = (WrWin *)tui_win_data(tui_win_active());
    u16 n = tx_read(w->d->tx->text, ed_pos(w->v), (u8 *)buf, 5);

    buf[n] = 0;
    return buf;
}

static void go_para(int no)
{
    WrWin *w = (WrWin *)tui_win_data(tui_win_active());

    ed_goto(w->v, tx_para_pos(w->d->tx->text, (u32)no));
    settle();
}

static const char *copied(void)
{
    ed_clip_clear();
    CHECK(tui_cmd_state(CMD_LINK_COPY) & TUI_CS_ENABLED);
    CHECK_EQ(cmd(CMD_LINK_COPY, NULL), GE_OK);
    return clip();
}

static void test_write_link(void)
{
    char link[APP_LINK_MAX];

    start(0);
    put(own("long.gw"), "%gus write 1\nStart\n@h1 One\nFirst\n"
        "@h2 Results\nGood\n@h1 Two\nSecond\n@h2 Results\nBad.\nNear\n");
    CHECK_EQ(app_open(own("long.gw")), GE_OK);
    settle();
    CHECK_STR(copied(), "[[gus:long.gw|long.gw]]");
    go_para(2);
    CHECK_STR(copied(), "[[gus:long.gw#One|One]]");
    go_para(4);
    CHECK_STR(copied(), "[[gus:long.gw#Results|Results]]");
    /* The text of this heading stands further up, too. */
    go_para(8);
    CHECK_STR(copied(), "[[gus:long.gw#par 8|Results]]");
    gus_strlcpy(link, clip(), sizeof link);
    go_para(9);
    CHECK_EQ(cmd(CMD_INSERT_BOOKMARK, "spot"), GE_OK);
    CHECK_STR(copied(), "[[gus:long.gw#spot|spot]]");
    CHECK_EQ(cmd(CMD_FILE_SAVE, NULL), GE_OK);
    go_para(0);
    follow(link);
    CHECK_STR(front(), "write");
    CHECK_STR(here(), "Resul");
    CHECK_STR(copied(), link);
    /* From the outline to the text. */
    go_para(0);
    CHECK_EQ(cmd(CMD_VIEW_OUTLINE, NULL), GE_OK);
    follow("[[gus:long.gw#SPOT]]");
    CHECK_STR(copied(), "[[gus:long.gw#spot|spot]]");
    follow("[[gus:long.gw#results]]");
    CHECK_STR(copied(), "[[gus:long.gw#Results|Results]]");
    CHECK_EQ(app_open_at(own("long.gw"), "par 3"), GE_OK);
    CHECK_STR(here(), "First");
    /* What is not there leaves the cursor where it was. */
    CHECK_EQ(app_open_at(own("long.gw"), "Three"), GE_NOTFOUND);
    CHECK_EQ(app_open_at(own("long.gw"), "par 99"), GE_NOTFOUND);
    CHECK_STR(here(), "First");
    /* Without a heading, and without a file. */
    put(own("plain.gw"), "%gus write 1\nOne line\nAnother\n");
    CHECK_EQ(app_open(own("plain.gw")), GE_OK);
    settle();
    CHECK_STR(front(), "write");
    go_para(1);
    CHECK_STR(copied(), "[[gus:plain.gw#par 2|plain.gw]]");
    CHECK_EQ(app_new("write"), GE_OK);
    settle();
    ed_clip_clear();
    CHECK_EQ(cmd(CMD_LINK_COPY, NULL), GE_NOTFOUND);
    CHECK_STR(clip(), "");
    finish();
}

static void test_calc_link(void)
{
    char link[APP_LINK_MAX];

    start(0);
    CHECK_EQ(app_new("calc"), GE_OK);
    settle();
    CHECK_EQ(cmd(CMD_FILE_SAVEAS, own("sums.gc")), GE_OK);
    CHECK_STR(copied(), "[[gus:sums.gc#Sheet1!A1|sums.gc Sheet1!A1]]");
    CHECK_EQ(cmd(CMD_EDIT_GOTO, "B3:D9"), GE_OK);
    CHECK_STR(copied(), "[[gus:sums.gc#Sheet1!B3:D9|sums.gc Sheet1!B3:D9]]");
    gus_strlcpy(link, clip(), sizeof link);
    CHECK_EQ(cmd(CMD_CALC_SHEET_NEW, NULL), GE_OK);
    CHECK_EQ(cmd(CMD_CALC_SHEET_RENAME, "Year 2026"), GE_OK);
    CHECK_EQ(cmd(CMD_EDIT_GOTO, "C5"), GE_OK);
    CHECK_STR(copied(), "[[gus:sums.gc#'Year 2026'!C5|"
              "sums.gc 'Year 2026'!C5]]");
    /* To the other sheet and back. */
    follow(link);
    CHECK_STR(front(), "calc");
    CHECK_STR(copied(), link);
    follow("[[gus:sums.gc#'Year 2026'!A2]]");
    CHECK_STR(copied(), "[[gus:sums.gc#'Year 2026'!A2|"
              "sums.gc 'Year 2026'!A2]]");
    CHECK_EQ(app_open_at(own("sums.gc"), "Sheet9!A1"), GE_NOTFOUND);
    CHECK_STR(copied(), "[[gus:sums.gc#'Year 2026'!A2|"
              "sums.gc 'Year 2026'!A2]]");
    cmd(CMD_FILE_SAVE, NULL);
    finish();
}

static void test_show_link(void)
{
    char link[APP_LINK_MAX];

    start(0);
    put(own("talk.gs"), "%gus show 1\n@slide Hello\n@list a\n"
        "@slide Plan\n@list b\n@list c\n@slide Plan\n@list d\n@slide End\n");
    CHECK_EQ(app_open(own("talk.gs")), GE_OK);
    settle();
    CHECK_STR(front(), "show");
    CHECK_STR(copied(), "[[gus:talk.gs#Hello|Hello]]");
    cmd(CMD_SHOW_LIST, NULL);
    cmd(CMD_EDIT_DOWN, NULL);
    CHECK_STR(copied(), "[[gus:talk.gs#Plan|Plan]]");
    cmd(CMD_EDIT_DOWN, NULL);
    CHECK_STR(copied(), "[[gus:talk.gs#par 6|Plan]]");
    gus_strlcpy(link, clip(), sizeof link);
    follow("[[gus:talk.gs#end]]");
    CHECK_STR(front(), "show");
    CHECK_STR(copied(), "[[gus:talk.gs#End|End]]");
    follow(link);
    CHECK_STR(copied(), link);
    cmd(CMD_SHOW_OUTLINE, NULL);
    CHECK_EQ(app_open_at(own("talk.gs"), "par 5"), GE_OK);
    CHECK_STR(here(), "c\nPla");
    CHECK_STR(copied(), "[[gus:talk.gs#Plan|Plan]]");
    CHECK_EQ(app_open_at(own("talk.gs"), "Nowhere"), GE_NOTFOUND);
    finish();
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC";

    putenv(tz);
#endif
    dt_main(argc, argv);
    nt_clock = clock_now;
    dk_now = clock_now;
    tui_day_fixed = TODAY;
    GT_RUN(test_text);
    GT_RUN(test_desk_template);
    GT_RUN(test_home_day);
    GT_RUN(test_modules);
    GT_RUN(test_note_link);
    GT_RUN(test_write_link);
    GT_RUN(test_calc_link);
    GT_RUN(test_show_link);
    GT_RUN(test_journal);
    GT_RUN(test_template);
    GT_RUN(test_meeting);
    GT_RUN(test_check);
    GT_RUN(test_publish);
    GT_RUN(test_publish_long);
    GT_RUN(test_history);
    tk_end();
    return GT_END();
}
