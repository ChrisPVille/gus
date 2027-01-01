/* t_cal_tty.c -- Cal on a VT100: stored screens of the views and dialogs, and
 * bytes on the line. */
#include "gus.h"
#include "gtest.h"
#include "t_cal.h"
#include "appprint.h"

/* A stored screen. The views fill in slices; where text has come and gone on
 * the way, a blank may be left bold, which nobody sees. So the screen is sent
 * anew, from what the program thinks is on it. */
static void gold(const char *name)
{
    tui_update();
    scr_invalidate();
    scr_flush();
    dt_gold(name);
}

static void test_views(void)
{
    static const Step left[] = { { 0, "\033[D", 0 } };
    static const Step down[] = { { 0, "\033[B", 0 } };
    static const Step day[] = { { 0, "\r", 0 } };
    static const Step week[] = { { 0, "w", 0 } };
    static const Step agenda[] = { { 0, "a", 0 } };

    ca_book("v.grf");
    ca_tty("v.grf");
    CHECK_EQ(cl_wins->view, CL_MONTH);
    gold("cal_month_vt100");
    dt_start();
    RUN(left);
    /* three lines of two days in reverse: 50 ms on this line */
    dt_bytes("a day to the left in the month", 110);
    CHECK_EQ(cl_wins->day, TODAY - 1);
    ca_cmd(CMD_CAL_TODAY);
    RUN(day);
    ca_drain();
    CHECK_EQ(cl_wins->view, CL_DAY);
    gold("cal_day_vt100");
    dt_start();
    RUN(down);
    dt_bytes("a row down in the day", 60);
    RUN(week);
    ca_drain();
    gold("cal_week_vt100");
    dt_start();
    RUN(down);
    dt_bytes("an event down in the week", 60);
    RUN(agenda);
    ca_drain();
    gold("cal_agenda_vt100");
    CHECK(vterm_matches_screen(&tt_vt));
    ca_end();
}

static void gold_event(void)
{
    gold("cal_event_vt100");
}

static void gold_repeat(void)
{
    gold("cal_repeat_vt100");
}

static void gold_find(void)
{
    gold("cal_find_vt100");
}

static void gold_cals(void)
{
    gold("cal_cals_vt100");
}

static void test_dialogs(void)
{
    static const Step event[] = {
        { 0, "\0337", 0 }, { 0, NULL, gold_event }, { 0, "\033h", 0 },
        { 0, NULL, gold_repeat }, { 0, "\033", 0 }, { 0, "\033", 0 }
    };
    static const Step find[] = {
        { 0, "/", 0 }, { 0, "tr", 0 }, { 0, NULL, gold_find },
        { 0, "\r", 0 }
    };
    static const Step cals[] = {
        { 0, "\0334", 0 }, { 0, NULL, gold_cals }, { 0, "\033", 0 }
    };

    ca_book("d.grf");
    ca_tty("d.grf");
    RUN(event);
    ca_drain();
    CHECK(!doc_modified(cl_wins->cal[0]->doc));
    RUN(find);
    ca_drain();
    CHECK_EQ(cl_wins->day, TODAY);
    RUN(cals);
    ca_drain();
    ca_end();
}

static void gold_people(void)
{
    gold("cal_people_vt100");
}

#ifdef GUS_FULL
static void gold_options(void)
{
    gold("cal_options_vt100");
}
#endif

/* A new event with people and a zone; the invitation to it. */
static void test_people(void)
{
    static const Step event[] = {
        { 0, "Demo", 0 }, { 0, "\033d", 0 }, { 0, "\033w", 0 },
        { 0, "Ada <ada@example.org>", 0 }, { 0, "\r", 0 },
        { 0, "bob@example.org", 0 }, { 0, "\033a", 0 },
        { 0, "\033n", 0 }, { 0, "\033o", 0 }, { 0, "me@example.org", 0 },
        { 0, NULL, gold_people }, { 0, "\r", 0 },
#ifdef GUS_FULL
        { 0, "\033z", 0 }, { 0, "+2", 0 }, { 0, "\r", 0 },
#endif
        { 0, "\r", 0 }
    };
    static const Step invite[] = { { 0, "\025", 0 }, { 0, "inv.ics", 0 },
                                   { 0, "\r", 0 } };
    const ClItem *t;

    ca_book("i.grf");
    ca_tty("i.grf");
    ca_cmd(CMD_CAL_DAY);
    ASKING(event, tui_cmd(CMD_CAL_NEW, NULL));
    CHECK_STR(ca_get(20, CF_TITLE), "Demo");
    CHECK_STR(ca_get(20, CF_PEOPLE), "? Ada <ada@example.org>\n"
              "+ bob@example.org");
    CHECK_STR(ca_get(20, CF_ORGANIZER), "me@example.org");
#ifdef GUS_FULL
    CHECK_STR(ca_get(20, CF_ZONE), "UTC+02:00 <+0200>-2:00");
#endif
    cl_goto_event(cl_wins, 0, 20, TODAY);
    ca_drain();
    t = cl_marked(cl_wins);
    CHECK(t != NULL);
    CHECK_STR(ca_cur(), "Demo");
    ASKING(invite, tui_cmd(CMD_CAL_INVITE, NULL));
    CHECK(ca_has("inv.ics", "METHOD:REQUEST"));
    CHECK(ca_has("inv.ics", "SUMMARY:Demo"));
    CHECK(ca_has("inv.ics", "ORGANIZER"));
    ca_end();
}

/* Export: the type is chosen from the list, and a name chooses one, too; the
 * pages are those of the view. */
static void test_export(void)
{
    static const Step csv[] = { { 0, "\033[B", 0 }, { 0, "\r", 0 } };
    static const Step named[] = { { 0, "\025", 0 }, { 0, "x.ics\r", 0 } };
#ifdef GUS_FULL
    static const Step pages[] = { { 0, "\025", 0 }, { 0, "x.ps\r", 0 } };
#endif

    (void)os_remove("calendar.csv");
    ca_book("x.grf");
    ca_tty("x.grf");
    ca_cmd(CMD_CAL_MONTH);
    ASKING(csv, tui_cmd(CMD_CAL_EXPORT, NULL));
    CHECK(ca_has("calendar.csv", ","));
    ASKING(named, tui_cmd(CMD_CAL_EXPORT, NULL));
    CHECK(ca_has("x.ics", "BEGIN:VCALENDAR"));
#ifdef GUS_FULL
    app_print_init();
    ASKING(pages, tui_cmd(CMD_CAL_EXPORT, NULL));
    ca_drain();
    CHECK(ca_has("x.ps", "%!PS-Adobe"));
#endif
    ca_end();
}

#ifdef GUS_FULL
/* Working hours; holidays, which are only looked at; the next free time. */
static void test_hours(void)
{
    static const Step hours[] = {
        { 0, "10:00", 0 }, { 0, "\t", 0 }, { 0, "16:00", 0 },
        { 0, "\033c", 0 }, { 0, "utc", 0 }, { 0, "\r", 0 },
        { 0, NULL, gold_options }, { 0, "\r", 0 }
    };
    static const Step holidays[] = { { 0, "\r", 0 } };
    static const Step free_time[] = {
        { 0, "\025", 0 }, { 0, "90", 0 }, { 0, "\r", 0 },
        { 0, "Long talk", 0 }, { 0, "\r", 0 }
    };
    char path[GUS_PATH_MAX];

    CHECK_EQ(rec_default_path(path, sizeof path, "cal.grf"), GE_OK);
    ca_write(path, ca_head, ca_events);
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    tui_day_fixed = TODAY;
    app_apply_look();
    CHECK_EQ(app_module_use(&cal_module), GE_OK);
    CHECK_EQ(cal_show(TODAY), GE_OK);
    ca_drain();
    ASKING(hours, tui_cmd(CMD_CAL_OPTIONS, NULL));
    CHECK_STR(app_setting("cal.hours", ""), "10:00-16:00");
    CHECK_STR(app_setting("cal.zone", ""), "UTC UTC0");
    ASKING(holidays, tui_cmd(CMD_CAL_HOLIDAYS, NULL));
    CHECK_EQ(rec_default_path(path, sizeof path, "hol-us.grf"), GE_OK);
    CHECK(ca_has(path, "%holidays 1\n"));
    CHECK(ca_has(path, "Thanksgiving Day"));
    CHECK_EQ(cl_wins->cal[1]->holidays, 1);
    /* Night train on the 30th begins late; the day has room at ten. */
    ca_goto("2026-12-30");
    ASKING(free_time, tui_cmd(CMD_CAL_FREE, NULL));
    CHECK_STR(ca_get(20, CF_TITLE), "Long talk");
    CHECK_STR(ca_get(20, CF_START), "2026-12-30 10:00");
    CHECK_STR(ca_get(20, CF_END), "2026-12-30 11:30");
    ca_goto("2027-01-01");
    ca_cmd(CMD_CAL_WEEK);
    gold("cal_hours_vt100");
    ca_end();
}
#endif

int main(int argc, char **argv)
{
    ca_main(argc, argv);
    GT_RUN(test_views);
    GT_RUN(test_dialogs);
    GT_RUN(test_people);
    GT_RUN(test_export);
#ifdef GUS_FULL
    GT_RUN(test_hours);
#endif
    tk_end();
    return GT_END();
}
