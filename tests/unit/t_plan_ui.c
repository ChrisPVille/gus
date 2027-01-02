/* t_plan_ui.c -- the window of Plan: the four views, what they show, changes
 * with undo, dialogs, two windows, other modules, reminders. */
#include "gus.h"
#include "gtest.h"
#include "t_plan.h"
#include "gusdesk.h"
#include "t_noted.h"
#include "appprint.h"

#define W pl_wins

static const RecSet *set(void)
{
    return W->book->set;
}

/* The ids a view shows, "5 9 6". */
static const char *rows(int col)
{
    static char buf[200];
    u16 i, n = 0;

    rec_view_finish(W->view[col]);
    buf[0] = 0;
    for (i = 0; i < rec_view_count(W->view[col]); i++) {
        if (i > 0)
            buf[n++] = ' ';
        n = (u16)(n + gus_utoa(rec_id(set(), rec_view_at(W->view[col], i)),
                               buf + n));
    }
    return buf;
}

static void test_list(void)
{
    pt_file("a.grf", pt_house);
    pt_mem("a.grf");
    /* By due date; without one at the end; done ones not at all. */
    CHECK_STR(rows(0), "5 9 6 3 8 4 1 7");
    CHECK_EQ(pt_cur(), 5);
    CHECK(dt_sees("Open tasks"));
    CHECK(dt_sees("[?] Send the report"));
    CHECK(dt_sees("days late"));
    dt_gold("plan_list");
    pt_go(3);
    CHECK(dt_sees("1:15"));
    CHECK(dt_sees("[x] Buy paint"));    /* it comes after this one */
    CHECK(dt_sees("then fine."));
    W->show.sort = PL_BY_PRIO;
    pl_show(W);
    CHECK_STR(rows(0), "9 1 5 6 3 8 4 7");
    W->show.group = PL_G_LIST;
    pl_show(W);
    CHECK_STR(rows(0), "1 3 8 4 7 9 5 6");
    pt_drain();
    CHECK_EQ(pt_cur(), 3);              /* the highlight stays with it */
    pt_end();
}

static void test_filter(void)
{
    /* "(all)", garden, errands, urgent in the order of the alphabet */
    static const Step second[] = { { SK_DOWN, NULL, 0 },
                                   { SK_ENTER, NULL, 0 } };
    static const Step third[] = { { SK_DOWN, NULL, 0 }, { SK_DOWN, NULL, 0 },
                                  { SK_ENTER, NULL, 0 } };

    pt_file("b.grf", pt_house);
    pt_mem("b.grf");
    ASKING(third, tui_cmd(CMD_PLAN_LISTS, NULL));
    CHECK_STR(W->show.list, "Office");
    CHECK_STR(rows(0), "5 9 6");
    CHECK(dt_sees("Open tasks, list Office"));
    ASKING(second, tui_cmd(CMD_PLAN_SCOPE, NULL));
    CHECK_STR(rows(0), "5 9");
    pt_type("re");                      /* letters begin a search */
    CHECK_STR(rows(0), "5");
    CHECK(dt_sees("with: re"));
    pt_key(SK_BKSP);
    pt_key(SK_BKSP);
    CHECK_STR(rows(0), "5 9");
    pt_key(SK_ENTER);
    CHECK(!W->finding);
    pt_type("re");
    CHECK(dt_sees("Esc Show all"));
    pt_key(SK_ESC);
    CHECK_STR(rows(0), "5 9");
    CHECK(!W->finding && dt_sees("Ctrl+N New"));
    tui_no_char(0x141);                 /* a letter that GUS has not, too */
    CHECK_STR(W->show.find, "{u+0141}");
    CHECK_STR(rows(0), "");
    pt_key(SK_BKSP);
    CHECK_STR(rows(0), "5 9");
    pt_key(SK_ESC);
    /* One condition too many: that of the date goes. */
    ASKING(second, tui_cmd(CMD_PLAN_TAGS, NULL));
    CHECK_STR(W->show.tag, "errands");
    pt_with(CMD_PLAN_FIND, "rent");
    CHECK_EQ(W->show.scope, PL_OPEN);
    CHECK_STR(rows(0), "");
    pt_cmd(CMD_PLAN_ALL);
    CHECK_STR(rows(0), "5 9 6 3 8 4 1 7");
    W->show.scope = PL_ALL;
    pl_show(W);
    CHECK_STR(rows(0), "5 2 9 6 3 8 4 1 7");
    pt_end();
}

static void test_outline(void)
{
    pt_file("c.grf", pt_house);
    pt_mem("c.grf");
    pt_type("2");
    CHECK_STR(rows(0), "1 3 4 5 6 7 8 9");
    CHECK(dt_sees("  [ ] Sand the boards"));
    dt_gold("plan_outline");
    pt_go(5);
    pt_key(SK_CTRL | SK_RIGHT);
    CHECK(dt_sees("  [?] Send the report"));
    CHECK_EQ(pt_cur(), 5);
    /* Over the done task, which is not shown. */
    pt_go(3);
    pt_key(SK_CTRL | SK_UP);
    CHECK_STR(pt_shape(W->tree), "1 .2 .3 .4 .5 6 7 8 9");
    CHECK(dt_sees("Already at the end"));
    pt_key(SK_CTRL | SK_DOWN);
    CHECK_STR(pt_shape(W->tree), "1 .2 .4 .3 .5 6 7 8 9");
    CHECK_EQ(pt_cur(), 3);
    pt_with(CMD_PLAN_NEW, "Varnish /+9 !low");
    CHECK_STR(pt_shape(W->tree), "1 .2 .4 .3 .10 .5 6 7 8 9");
    CHECK_EQ(pt_cur(), 10);
    pt_with(CMD_PLAN_SUB, "Choose a colour");
    CHECK_STR(pt_shape(W->tree), "1 .2 .4 .3 .10 ..11 .5 6 7 8 9");
    CHECK_STR(pt_get(set(), 11, PF_LIST), "Home");
    pt_go(1);
    pt_key(SK_DEL);
    CHECK_STR(pt_shape(W->tree), "6 7 8 9");
    CHECK(dt_sees("Deleted Paint the fence, 6 subtasks   Ctrl+Z Undo"));
    pt_key(SK_CTRL | 'Z');
    CHECK_STR(pt_shape(W->tree), "1 .2 .4 .3 .10 ..11 .5 6 7 8 9");
    pt_end();
}

static void test_board(void)
{
    pt_file("d.grf", pt_house);
    pt_mem("d.grf");
    pt_go(9);
    pt_type("3");
    CHECK_STR(rows(PL_TODO), "9 6 3 8 4 7");    /* 8 has no status */
    CHECK_STR(rows(PL_DOING), "1");
    CHECK_STR(rows(PL_WAITING), "5");
    CHECK_STR(rows(PL_DONE), "2");
    CHECK_EQ(pt_cur(), 9);
    CHECK(dt_sees("To do (6)"));
    dt_gold("plan_board");
    pt_key(SK_CTRL | SK_RIGHT);
    CHECK_EQ(W->col, PL_DOING);
    CHECK_EQ(pt_cur(), 9);
    CHECK_STR(pt_get(set(), 9, PF_STATUS), "doing");
    CHECK(dt_sees("Doing (2)"));
    pt_key(SK_RIGHT);
    CHECK_EQ(pt_cur(), 5);
    pt_key(SK_CTRL | SK_RIGHT);
    CHECK_STR(pt_get(set(), 5, PF_STATUS), "done");
    CHECK_STR(pt_get(set(), 5, PF_DONE), "2026-12-29");
    CHECK_EQ(pt_cur(), 5);
    pt_key(SK_CTRL | SK_LEFT);
    CHECK_STR(pt_get(set(), 5, PF_STATUS), "waiting");
    CHECK_STR(pt_get(set(), 5, PF_DONE), "");
    /* A new card goes into the column. */
    pt_with(CMD_PLAN_NEW, "Ask Bob");
    CHECK_STR(pt_get(set(), 10, PF_STATUS), "waiting");
    CHECK_EQ(pt_cur(), 10);
    pt_key(SK_LEFT);
    CHECK_EQ(W->col, PL_DOING);
    pt_key(SK_LEFT);
    pt_key(SK_LEFT);
    CHECK_EQ(W->col, PL_TODO);
    pt_end();
}

static void test_chart(void)
{
    i32 from;

    pt_file("e.grf", pt_house);
    pt_mem("e.grf");
    pt_type("4");
    CHECK(dt_sees("12-21"));
    dt_gold("plan_chart");
    from = W->scale.from;
    pt_key(SK_RIGHT);
    CHECK(W->scale.from > from);
    pt_cmd(CMD_PLAN_TODAY);
    CHECK_EQ(W->scale.from, from);
    pt_type("-");
    CHECK_EQ(W->scale.unit, 2);
    pt_type("--");
    CHECK_EQ(W->scale.unit, 28);
    pt_type("-");
    CHECK_EQ(W->scale.unit, 28);
    pt_type("+++");
    CHECK_EQ(W->scale.unit, 1);
    pt_go(3);
    pt_key(SK_CTRL | SK_RIGHT);
    pt_key(SK_CTRL | SK_RIGHT);
    CHECK_STR(pt_get(set(), 3, PF_START), "2026-12-31");
    CHECK_STR(pt_get(set(), 3, PF_DUE), "2027-01-02");
    /* Now painting begins too early. */
    pt_cmd(CMD_PLAN_SCHEDULE);
    CHECK_STR(pt_get(set(), 4, PF_START), "2027-01-03");
    CHECK(dt_sees("Moved: 1 task"));
    pt_end();
}

static void test_done(void)
{
    char said[80];

    pt_file("f.grf", pt_house);
    pt_mem("f.grf");
    pt_go(9);
    pt_type(" ");
    CHECK_STR(pt_get(set(), 9, PF_STATUS), "done");
    CHECK_STR(rows(0), "5 6 3 8 4 1 7");
    /* It is gone from the list: the last line says what happened. */
    gus_strlcpy(said, "Done: ", sizeof said);
    gus_strlcat(said, pt_get(set(), 9, PF_TITLE), sizeof said);
    gus_strlcat(said, "   Ctrl+Z Undo", sizeof said);
    CHECK(dt_sees(said));
    pt_go(6);
    pt_type(" ");
    CHECK(dt_sees("next due 2027-01-06   Ctrl+Z Undo"));
    CHECK_STR(rows(0), "5 3 8 4 6 1 7");
    pt_key(SK_CTRL | 'Z');
    pt_key(SK_CTRL | 'Z');
    CHECK_STR(rows(0), "5 9 6 3 8 4 1 7");
    CHECK(!doc_modified(W->book->doc));
    pt_key(SK_CTRL | 'K');
    CHECK(dt_sees("The clock is running"));
    pt_minutes = 20;
    pt_key(SK_CTRL | 'K');
    pt_minutes = 0;
    CHECK(dt_sees("Time logged: 0:20"));
    pt_end();
}

/* All at once, so before the search in the dialog has begun. */
static void ada_at_once(void)
{
    tk_key('a');
    tk_key('d');
    tk_key('a');
    tk_key(SK_ENTER);
}

/* Enter is not lost while a search still runs. */
static void test_hasty(void)
{
    static const Step depends[] = {
        { 0, NULL, ada_at_once }, { SK_ESC, NULL, 0 }
    };
    static const Step change[] = {
        { SK_END, NULL, 0 }, { '!', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };

    pt_file("h.grf", pt_house);
    pt_mem("h.grf");
    pt_go(5);
    ASKING(depends, tui_cmd(CMD_PLAN_AFTER, NULL));
    CHECK_STR(pt_get(set(), 5, PF_AFTER), "9");
    /* In the window the second Enter opens what is found. */
    CHECK_EQ(tui_cmd(CMD_PLAN_FIND, NULL), GE_OK);
    ada_at_once();
    tk_key(SK_ENTER);
    RUN(change);
    pt_drain();
    CHECK_STR(pt_get(set(), 9, PF_TITLE), "Call Ada!");
    pt_end();
}

static void test_dialogs(void)
{
    static const Step title[] = {
        { SK_END, NULL, 0 }, { '!', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    /* Status: to do -> done; a message for dates the wrong way round. */
    static const Step status[] = {
        { SK_TAB, NULL, 0 }, { ' ', NULL, 0 }, { SK_END, NULL, 0 },
        { SK_ENTER, NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    static const Step dates[] = {
        { SK_TAB, NULL, 0 }, { SK_TAB, NULL, 0 }, { SK_TAB, NULL, 0 },
        { '+', NULL, 0 }, { '9', NULL, 0 }, { '9', NULL, 0 },
        { SK_ENTER, NULL, 0 }, { SK_ENTER, NULL, 0 }, { SK_ESC, NULL, 0 }
    };
    static const Step log[] = {
        { '9', NULL, 0 }, { '9', NULL, 0 }, { 'x', NULL, 0 },
        { SK_ENTER, NULL, 0 }, { SK_ENTER, NULL, 0 },   /* no such time */
        { SK_END, NULL, 0 },
        { SK_BKSP, NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    static const Step depends[] = {
        { 'a', NULL, 0 }, { 'd', NULL, 0 }, { 'a', NULL, 0 },
        { SK_ENTER, NULL, 0 }, { SK_ESC, NULL, 0 }
    };
    static const Step circle[] = {
        { 's', NULL, 0 }, { 'e', NULL, 0 }, { 'n', NULL, 0 },
        { SK_ENTER, NULL, 0 }, { SK_ENTER, NULL, 0 }, { SK_ESC, NULL, 0 }
    };

    pt_file("g.grf", pt_house);
    pt_mem("g.grf");
    pt_go(9);
    ASKING(title, tui_cmd(CMD_PLAN_EDIT, NULL));
    CHECK_STR(pt_get(set(), 9, PF_TITLE), "Call Ada!");
    ASKING(dates, tui_cmd(CMD_PLAN_EDIT, NULL));
    CHECK_STR(pt_get(set(), 9, PF_START), "");
    ASKING(log, tui_cmd(CMD_PLAN_LOG, NULL));
    CHECK_STR(pt_get(set(), 9, PF_LOG), "2026-12-29 99");
    pt_go(5);
    ASKING(depends, tui_cmd(CMD_PLAN_AFTER, NULL));
    CHECK_STR(pt_get(set(), 5, PF_AFTER), "9");
    pt_go(9);
    ASKING(circle, tui_cmd(CMD_PLAN_AFTER, NULL));
    CHECK_STR(pt_get(set(), 9, PF_AFTER), "");
    pt_go(5);
    ASKING(depends, tui_cmd(CMD_PLAN_AFTER, NULL));
    CHECK_STR(pt_get(set(), 5, PF_AFTER), "");
    pt_go(3);
    ASKING(status, tui_cmd(CMD_PLAN_EDIT, NULL));
    CHECK_STR(pt_get(set(), 3, PF_STATUS), "done");
    CHECK_STR(pt_get(set(), 3, PF_DONE), "2026-12-29");
    pt_end();
}

static void test_two_windows(void)
{
    PlWin *a, *b;

    pt_file("h.grf", pt_house);
    pt_mem("h.grf");
    a = W;
    pt_cmd(CMD_VIEW_NEWWINDOW);
    CHECK(strstr(tui_stat_msg, "New view of ") == tui_stat_msg);
    b = W;
    CHECK(a != b && a->book == b->book && a->book->uses == 2);
    CHECK(gus_stricmp(tui_win_title(a->win), "h.grf:1") == 0);
    CHECK(gus_stricmp(tui_win_title(b->win), "h.grf:2") == 0);
    pt_type("3");
    CHECK_EQ(a->show.mode, PL_LIST);
    pt_go(5);
    pt_type(" ");
    CHECK_EQ(rec_view_count(a->view[0]), 7);
    CHECK_EQ(rec_view_count(b->view[PL_DONE]), 2);
    tui_win_destroy(b->win);
    CHECK(W == a && a->book->uses == 1);
    CHECK(gus_stricmp(tui_win_title(a->win), "h.grf") == 0);
    pt_cmd(CMD_EDIT_UNDO);
    CHECK_STR(rows(0), "5 9 6 3 8 4 1 7");
    pt_end();
}

/* What undo brings back or changes has the highlight, in the list, and on the
 * board in the column where it is then. */
static void test_back(void)
{
    pt_file("bk.grf", pt_house);
    pt_mem("bk.grf");
    pt_go(3);
    pt_type(" ");
    CHECK_STR(rows(0), "5 9 6 8 4 1 7");
    CHECK_EQ(pt_cur(), 8);
    pt_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(pt_cur(), 3);
    pt_cmd(CMD_PLAN_DELETE);
    CHECK_STR(rows(0), "5 9 6 8 4 1 7");
    pt_go(7);
    (void)tui_cmd(CMD_EDIT_UNDO, NULL);
    (void)tui_cmd(CMD_PLAN_DELETE, NULL);
    pt_drain();
    CHECK_STR(rows(0), "5 9 6 8 4 1 7");
    pt_cmd(CMD_EDIT_UNDO);
    pt_cmd(CMD_PLAN_BOARD);
    pt_go(3);
    pt_type(" ");
    pt_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(pt_cur(), 3);
    pt_end();
}

/* Keys pressed at once after a large plan was opened. */
static void test_early(void)
{
    static const u16 early[] = { CMD_EDIT_BOTTOM, CMD_PLAN_DELETE,
                                 CMD_PLAN_CHART };
    char index[GUS_PATH_MAX];
    u16 i;

    /* The name of the journal with an i. */
    CHECK_EQ(os_path_sidecar(index, sizeof index, "early.grf", 'j'), GE_OK);
    i = (u16)(strlen(index) - 1);
    index[i] = (char)(index[i] == 'J' ? 'I' : 'i');
    pt_many("early.grf");
    os_remove(index);
    /* Tasks are there before all are known and sorted. */
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    CHECK_EQ(pl_open("early.grf"), GE_OK);
    for (i = 0; i < 40 && !dt_sees("Task number 5"); i++)
        (void)tui_step(0);
    CHECK(i < 40 && rec_view_busy(W->tree));
    CHECK(dt_sees("Open tasks, being sorted"));
    CHECK(!dt_sees("Task number 650"));
    pt_drain();
    CHECK(!dt_sees("being sorted"));
    CHECK_EQ(rec_id(set(), rec_view_at(W->view[0], 0)), PT_FIRST);
    CHECK_EQ(rec_id(set(), rec_list_at(pl_list(W))), PT_FIRST);
    CHECK(dt_sees("Task number 650"));
    pt_end();
    for (i = 0; i < GUS_COUNT(early); i++) {
        os_remove(index);               /* it would all be there at once */
        CHECK(tk_open_mem(80, 25));
        app_apply_look();
        CHECK_EQ(pl_open("early.grf"), GE_OK);
        CHECK(rec_view_busy(W->tree));
        if (i == 1) {
            pt_drain();
            pt_go(1);
        }
        tui_cmd(early[i], NULL);
        CHECK(!rec_view_busy(W->tree));
        pt_drain();
        if (i == 0)
            CHECK_EQ(rec_id(set(), rec_list_at(pl_list(W))), PT_MANY);
        if (i == 1)
            CHECK_EQ(rec_count(set()), PT_MANY - 2);
        if (i == 2)
            CHECK_EQ(rec_view_count(W->view[0]), PT_MANY);
        pt_end();
    }
}

/* ================= other modules ================= */

static int due_n;
static u32 due_ids;
static void on_due(void *ctx, u32 id, const char *title, i32 due)
{
    (void)ctx;
    (void)title;
    CHECK(due != PLAN_NO_DATE);
    due_n++;
    due_ids += id;
}

static void own(char *path)
{
    char side[GUS_PATH_MAX];

    CHECK_EQ(pl_own_path(path, GUS_PATH_MAX), GE_OK);
    os_remove(path);
    CHECK_EQ(os_path_sidecar(side, sizeof side, path, 'j'), GE_OK);
    os_remove(side);
}

static void test_add(void)
{
    char path[GUS_PATH_MAX];
    PlanTask t;
    u32 id;

    own(path);
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    CHECK_EQ(plan_each_due(0, 99999L, on_due, NULL), GE_OK);    /* no file */
    CHECK_EQ(due_n, 0);
    memset(&t, 0, sizeof t);
    CHECK_EQ(plan_add(&t, NULL), GE_RANGE);
    t.title = "Answer the letter";
    t.source = "letter.txt";
    t.due = pl_today();
    CHECK_EQ(plan_add(&t, &id), GE_OK);
    CHECK_EQ(id, 1);
    CHECK(pt_has(path, "Answer the letter"));
    CHECK_EQ(plan_each_due(t.due, t.due, on_due, NULL), GE_OK);
    CHECK_EQ(due_n, 1);
    /* While a window shows the plan it goes there. */
    CHECK_EQ(plan_show(1), GE_OK);
    pt_drain();
    pt_map = W->map;
    CHECK_EQ(pt_cur(), 1);
    t.title = "Second";
    t.due = PLAN_NO_DATE;
    CHECK_EQ(plan_add(&t, &id), GE_OK);
    pt_drain();
    CHECK(dt_sees("Second"));
    CHECK(doc_modified(W->book->doc));
    pt_with(CMD_PLAN_CAPTURE, "Third /tomorrow");
    CHECK_STR(pt_get(set(), 3, PF_DUE), "2026-12-30");
    CHECK(dt_sees("Added to Plan: Third"));
    pt_with(CMD_PLAN_CAPTURE, "Fourth /someday");
    CHECK(dt_sees("No date: /someday is not a day"));
    CHECK_STR(pt_get(set(), 4, PF_TITLE), "Fourth /someday");
    pt_with(CMD_PLAN_NEW, "Fifth /12-32");      /* and in the window */
    CHECK(dt_sees("No date: /12-32 is not a day"));
    due_n = 0;
    due_ids = 0;
    CHECK_EQ(plan_each_due(0, 99999L, on_due, NULL), GE_OK);
    CHECK_EQ(due_n, 2);
    CHECK_EQ(due_ids, 4);
    CHECK_EQ(plan_show(77), GE_NOTFOUND);
    pt_end();
}

static int remind_has(const char *text)
{
    char path[GUS_PATH_MAX];
    OsStat st;

    CHECK_EQ(app_config_path(path, sizeof path, "remind"), GE_OK);
    return os_stat(path, &st) == GE_OK && st.size > 0 && pt_has(path, text);
}

/* The session keeps the reminders. It goes by the clock of the system: they
 * are in a year that has not come. */
static void test_reminders(void)
{
    char path[GUS_PATH_MAX];
    u32 from;

    own(path);
    pt_file(path, pt_house);
    pt_mem(NULL);
    CHECK_EQ(rec_set(W->book->doc, 9, pt_map.f[PF_REMIND],
                     "2091-12-29 10:30", 0), GE_OK);
    CHECK_EQ(rec_set(W->book->doc, 7, pt_map.f[PF_REMIND],
                     "2091-12-28 10:30", 0), GE_OK);
    CHECK_EQ(rec_set(W->book->doc, 2, pt_map.f[PF_REMIND],
                     "2091-12-29 09:30", 0), GE_OK);
    CHECK(!remind_has("Ada"));
    for (from = os_ticks(); os_ticks() - from < 2500; )
        (void)pl_watch_idle(NULL);
    CHECK(remind_has(" plan Reminder: Call Ada, due 2026-12-29\n"));
    CHECK(remind_has(" plan Reminder: Read a book\n"));
    CHECK(!remind_has("Buy paint"));            /* done */
    /* A change just before the end is not lost. */
    CHECK_EQ(rec_set(W->book->doc, 7, pt_map.f[PF_REMIND], "", 0), GE_OK);
    pt_end();
    CHECK(remind_has("Call Ada"));
    CHECK(!remind_has("Read a book"));
}

/* A job that has ended is in the notification centre (DK-10). */
#ifdef GUS_FULL
#define OUT_FILE "x.ics"
#else
#define OUT_FILE "x.csv"        /* DOS does not have iCalendar for Plan */
#endif

static void type_name(void)
{
    const char *s = OUT_FILE;

    for (; *s; s++)
        tk_key((u8)*s);
}

static void test_files(void)
{
    static const Step file[] = { { 0, NULL, type_name }, { SK_ENTER, NULL, 0 } };

    pt_file("n.grf", pt_house);
    pt_mem("n.grf");
    ASKING(file, tui_cmd(CMD_PLAN_EXPORT, NULL));
    CHECK(noted("Exported " OUT_FILE));
    ASKING(file, tui_cmd(CMD_PLAN_IMPORT, NULL));
    CHECK(noted("Added: "));
    pt_end();
}

#ifdef GUS_FULL
/* The job is in the queue with the tasks as they were (PR-14). */
static void type_prn(void)
{
    const char *s = "x.prn";

    for (; *s; s++)
        tk_key((u8)*s);
}

static void test_print(void)
{
    static const Step list[] = {
        { SK_ALT | 'f', NULL, 0 }, { 0, NULL, type_prn }, { SK_ENTER, NULL, 0 }
    };

    pt_file("n.grf", pt_house);
    pt_mem("n.grf");
    app_print_init();
    pt_go(9);
    SCRIPT(list);
    tui_cmd(CMD_FILE_PRINT, NULL);
    CHECK_EQ(tk_left, 0);
    CHECK_EQ(app_printing(), 1);
    CHECK_EQ(rec_delete(pl_wins->book->doc, 9, 0), GE_OK);
    tk_drain();
    CHECK(noted("Exported x.prn"));
    CHECK(strstr(pt_read("x.prn"), "Call Ada") != NULL);
    pt_end();
    os_remove("x.prn");
}
#endif

int main(int argc, char **argv)
{
    pt_main(argc, argv);
    GT_RUN(test_list);
    GT_RUN(test_filter);
    GT_RUN(test_outline);
    GT_RUN(test_board);
    GT_RUN(test_chart);
    GT_RUN(test_done);
    GT_RUN(test_dialogs);
    GT_RUN(test_hasty);
    GT_RUN(test_two_windows);
    GT_RUN(test_back);
    GT_RUN(test_early);
    GT_RUN(test_add);
    GT_RUN(test_reminders);
    GT_RUN(test_files);
#ifdef GUS_FULL
    GT_RUN(test_print);
#endif
    tk_end();
    return GT_END();
}
