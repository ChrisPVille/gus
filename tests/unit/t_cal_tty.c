/* t_cal_tty.c -- Cal on a VT100: stored screens of the views and dialogs, and
 * bytes on the line. */
#include "gus.h"
#include "gtest.h"
#include "t_cal.h"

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
    dt_bytes("a day to the left in the month", 60);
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

int main(int argc, char **argv)
{
    ca_main(argc, argv);
    GT_RUN(test_views);
    GT_RUN(test_dialogs);
    tk_end();
    return GT_END();
}
