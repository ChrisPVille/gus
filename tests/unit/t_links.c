/* t_links.c -- modules that show what others have: tasks and birthdays in Cal
 * (CL-9, CD-9), events and tasks in Desk's home window, and the commands of
 * Cal and Plan before their first use. */
#include "gus.h"
#include "gtest.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gusdate.h"
#include "cal_int.h"
#include "tui_dt.h"
#include "guscards.h"
#include "desk_int.h"
#include "pl_int.h"
#include "tui_int.h"
#include "app_int.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &cards_module, &cal_module, &plan_module, &view_module,
    &last_module
};

extern const DocType cd_type;       /* cd_int.h and cal_int.h clash */

#define TODAY 20816L            /* 2026-12-29 */

/* Noon of that day, for Desk. */
static u32 noon(void)
{
    return (u32)TODAY * 86400UL + 43200UL;
}

static void own(char *path, const char *name)
{
    CHECK_EQ(rec_default_path(path, GUS_PATH_MAX, name), GE_OK);
}

/* An address book with one contact. */
static void put_book(const char *contact)
{
    char path[GUS_PATH_MAX];
    const char *a = tui_str(STR_CD_SCHEMA);
    OsFile f;

    own(path, "cards.grf");
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    CHECK_EQ(os_write(f, "%gus rec 1\n", 11), 11);
    CHECK_EQ(os_write(f, a, (u16)strlen(a)), (long)strlen(a));
    CHECK_EQ(os_write(f, contact, (u16)strlen(contact)),
             (long)strlen(contact));
    os_close(f);
}

static void drain(void)
{
    TuiWin *w;
    u32 from = os_ticks();
    int busy;

    tk_drain();
    do {
        busy = 0;
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (tui_win_class(w)->idle != NULL)
                busy |= tui_win_class(w)->idle(w);
    } while (busy && os_ticks() - from < 20000UL);
    tui_update();
}

static void begin(void)
{
    CHECK(tk_open_mem(80, 25));
    tui_day_fixed = TODAY;
    dk_now = pl_clock = noon;
    app_apply_look();
    CHECK_EQ(app_module_use(&desk_module), GE_OK);
    CHECK_EQ(app_new("desk"), GE_OK);
    drain();
}

static void end(void)
{
    while (cl_wins != NULL)
        tui_win_destroy(cl_wins->win);
    CHECK(cl_cals == NULL);
    cl_watch_drop();
    pl_watch_end();
    while (tui_win_first() != NULL)
        tui_win_destroy(tui_win_first());
    tk_close();
    app_reset();
}

static const char *active(void)
{
    return tui_win_class(tui_win_active())->name;
}

static void add_task(const char *title, i32 due)
{
    PlanTask t;

    memset(&t, 0, sizeof t);
    t.title = title;
    t.due = due;
    CHECK_EQ(plan_add(&t, NULL), GE_OK);
}

/* The agenda of the session, without any module. */
static int lines_n;
static char last_text[60];

static void line(void *ctx, i32 day, u32 id, const char *text)
{
    (void)ctx;
    (void)day;
    (void)id;
    lines_n++;
    gus_strlcpy(last_text, text, sizeof last_text);
}

static int lines(const char *source, i32 to)
{
    lines_n = 0;
    CHECK_EQ(app_agenda_each(source, to, line, NULL), GE_OK);
    return lines_n;
}

static void test_agenda(void)
{
    CHECK_EQ(lines("cal", 99999L), 0);
    CHECK_EQ(app_agenda_set("cal", "20816 7 9:00  Tea\n20817 8 Cake\n"), GE_OK);
    CHECK_EQ(app_agenda_set("plan", "20810 3 Paint\n"), GE_OK);
    CHECK_EQ(lines("cal", 99999L), 2);
    CHECK_STR(last_text, "Cake");
    CHECK_EQ(lines("cal", TODAY), 1);
    CHECK_STR(last_text, "9:00  Tea");
    CHECK_EQ(lines("plan", TODAY), 1);
    CHECK_EQ(lines("pla", TODAY), 0);
    CHECK_EQ(app_agenda_set("cal", ""), GE_OK);
    CHECK_EQ(lines("cal", 99999L), 0);
    CHECK_EQ(lines("plan", TODAY), 1);
    CHECK_EQ(app_agenda_set("plan", ""), GE_OK);
}

/* The same on a VT100, and what the thing to start is for (UX-002). */
static void test_home_gold(void)
{
    int i;

    app_setting_set("user.name", "Ann Example");
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    tui_day_fixed = TODAY;
    dk_now = pl_clock = noon;
    dk_version = "1.0";
    app_apply_look();
    CHECK_EQ(app_module_use(&desk_module), GE_OK);
    CHECK_EQ(app_new("desk"), GE_OK);
    drain();
    for (i = 0; i < 4 && !dt_sees("Cards: names, addresses"); i++) {
        CHECK_EQ(tui_cmd(CMD_DESK_GROUP, NULL), GE_OK);
        drain();
    }
    CHECK(dt_sees("Cards: names, addresses, telephone"));
    if (!os_names_83())
        dt_gold("desk_due_vt100");
    CHECK_EQ(tui_cmd(CMD_EDIT_RIGHT, NULL), GE_OK);
    tui_update();
    CHECK(dt_sees("Cal: appointments and reminders"));
    end();
}

/* The home window shows tasks before Plan was used, and opens them. */
static void test_home(void)
{
    begin();
    add_task("Order seeds, bulbs, pots and a new garden hose for the summer",
             TODAY - 3);
    add_task("Paint the fence", TODAY - 2);
    add_task("Call Ada", TODAY);
    add_task("Next week", TODAY + 5);
    add_task("Water the roses and all the other flowers", TODAY + 6);
    add_task("Far away", TODAY + 20);
    end();
    CHECK_EQ(app_agenda_set("cal", "20816 7 9:00  Tea\n20817 8 Cake\n"), GE_OK);
    begin();
    CHECK(dt_sees("Paint the fence (late)"));
    CHECK(dt_sees("Call Ada"));
    CHECK(dt_sees("Due soon"));
    CHECK(dt_sees("01-03  Next week"));
    CHECK(!dt_sees("Far away"));
    CHECK(!dt_sees("Mail"));            /* no program for it yet */
    app_setting_set("desk.days", "0");
    desk_home_changed();
    tui_update();
    CHECK(dt_sees("Call Ada") && !dt_sees("Next week"));
    app_setting_set("desk.days", "25");
    desk_home_changed();
    tui_update();
    CHECK(dt_sees("Far away"));
    app_setting_set("desk.days", NULL);
    /* Of a long title the end is cut, and not what says that it is late. */
    CHECK(!dt_sees("for the summer"));
    CHECK(dt_sees("Water the roses and all the ot>"));
    CHECK(dt_sees(" (late)") && dt_find(" (late)") != dt_find("fence (late)"));
    CHECK(dt_sees("9:00  Tea"));
    CHECK(!dt_sees("Cake"));
    CHECK(tui_cmd_state(CMD_PLAN_OPEN) & TUI_CS_ENABLED);
    CHECK_EQ(tui_cmd(CMD_PLAN_OPEN, NULL), GE_OK);
    drain();
    CHECK_STR(active(), "plan");
    CHECK(dt_sees("Call Ada"));
    end();
    begin();
    CHECK_EQ(tui_cmd(CMD_CAL_OPEN, NULL), GE_OK);
    drain();
    CHECK_STR(active(), "cal");
    end();
    begin();                            /* and Cards, which has no window yet */
    CHECK(tui_cmd_state(CMD_CARDS_OPEN) & TUI_CS_ENABLED);
    CHECK_EQ(tui_cmd(CMD_CARDS_OPEN, NULL), GE_OK);
    drain();
    CHECK_STR(active(), "cards");
    end();
}

/* "Saved" is said at once in all three: their files are written later. */
static void test_steps(void)
{
    static const DocType *const type[] = { &cd_type, &cl_type, &pl_type };
    u16 i;

    for (i = 0; i < GUS_COUNT(type); i++)
        CHECK(type[i]->steps == &rec_type_steps);
}

#ifdef GUS_FULL
/* Tasks and birthdays in the calendar, not on the disk. */
static void test_links(void)
{
    char path[GUS_PATH_MAX];
    OsStat st;
    ClWin *w;
    ClItem t;
    int n, seen = 0;

    put_book(
        "\n@5\tLovelace\tAda" "\t\t\t\t\t\t\t\t\t\t\t\t\t\t1815-12-29\n"
        "@7\tSomerville\tMary" "\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t"
        "1812-12-29\n");
    begin();
    CHECK_EQ(app_new("cal"), GE_OK);
    drain();
    w = cl_wins;
    CHECK(w != NULL);
    if (w == NULL)
        return;
    n = cl_files(w);
    CHECK_EQ(w->ncal, n + 2);
    CHECK_EQ(tui_cmd(CMD_CAL_DAY, NULL), GE_OK);
    drain();
    CHECK(dt_sees("Call Ada"));
    CHECK(dt_sees("Ada Lovelace, birthday"));
    CHECK(dt_sees("Mary Somerville, anniversary"));
    CHECK(!dt_sees("Paint the fence"));
    /* They cannot be changed here. */
    CHECK(!doc_modified(w->cal[n]->doc));
    /* A new task appears when the window is looked at again. */
    cl_link_drop(w);
    CHECK_EQ(w->ncal, n);
    add_task("Buy paint", TODAY);
    drain();
    CHECK(dt_sees("Buy paint"));
    CHECK_EQ(w->ncal, n + 2);
    /* A task opens in Plan. */
    memset(&t, 0, sizeof t);
    t.cal = (u8)n;
    t.no = rec_next(w->cal[n]->set, REC_NONE);
    cl_link_open(w, &t);
    drain();
    CHECK_STR(active(), "plan");
    /* A birthday and an anniversary open Cards at the contact. */
    for (; seen < 2; seen++) {
        CHECK_EQ(app_new("cal"), GE_OK);
        drain();
        w = cl_wins;
        CHECK_EQ(w->ncal, n + 2);
        if (w->ncal != n + 2)
            break;
        t.cal = (u8)(n + 1);
        t.no = rec_next(w->cal[n + 1]->set, REC_NONE);
        if (seen > 0)
            t.no = rec_next(w->cal[n + 1]->set, t.no);
        CHECK(t.no != REC_NONE);
        cl_link_open(w, &t);
        drain();
        CHECK_STR(active(), "cards");
    }
    end();
    /* Without Cards' file there are only tasks. */
    own(path, "cards.grf");
    os_remove(path);
    begin();
    CHECK_EQ(app_new("cal"), GE_OK);
    drain();
    CHECK_EQ(cl_wins->ncal, cl_files(cl_wins) + 1);
    end();
    CHECK(os_stat(path, &st) != GE_OK);
}
#endif

/* Find in Files knows records; what it finds opens in the module that has
 * them, although all have the same extension. */
static void test_find(void)
{
    char dir[GUS_PATH_MAX];
    TuiWin *w;

    begin();
    CHECK_EQ(os_dir_data(dir, sizeof dir), GE_OK);
    CHECK_EQ(desk_search(dir, "fence"), GE_OK);
    while (dk_search_busy())
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (strcmp(tui_win_class(w)->name, "search") == 0)
                tui_win_class(w)->idle(w);
    drain();
    CHECK(dt_sees("Paint the fence"));
    CHECK(!dt_sees("@1"));
    tk_type(SK_ENTER);
    drain();
    CHECK_STR(active(), "plan");
    CHECK(dt_sees("Paint the fence"));
    CHECK(!dt_sees("Call Ada"));
    CHECK(app_recent(0) != NULL);
    end();
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC";

    putenv(tz);
#endif
    dt_main(argc, argv);
    GT_RUN(test_agenda);
    GT_RUN(test_home);
    GT_RUN(test_home_gold);
#ifdef GUS_FULL
    GT_RUN(test_links);
#endif
    GT_RUN(test_steps);
    GT_RUN(test_find);
    tk_end();
    return GT_END();
}
