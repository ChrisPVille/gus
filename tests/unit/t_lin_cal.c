/* t_lin_cal.c -- Cal in linear mode (TK-15): days with their events, the
 * hours of a day, the agenda as a list. */
#include "gus.h"
#include "gtest.h"
#include "t_cal.h"
#include "t_lin.h"

static void start(void)
{
    ca_book("lin.grf");
    tl_begin();
    ca_begin("lin.grf");
}

static void stop(void)
{
    ca_end();
    CHECK_EQ(strange, 0);
}

#define TUESDAY "Tuesday 29 December 2026, today\n"
#define EVENTS "9:00-10:00 Team meeting, Room 4\n" \
    "12:00-13:00 Lunch with Grace, Canteen\n" \
    "14:30-15:15 Dentist, 12 Dorset Street\n17:00 Call Alan"

static void test_views(void)
{
    start();
    ca_cmd(CMD_CAL_MONTH);
    SAID("Window: lin\n" TUESDAY EVENTS);
    tl_key(SK_RIGHT);
    SAID("\nWednesday 30 December 2026\n22:15- Night train, Main station");
    tl_key(SK_DOWN);
    SAID("\nWednesday 6 January 2027");
    ca_goto("2026-12-29");
    SAID("\n" TUESDAY EVENTS);
    ca_cmd(CMD_CAL_WEEK);
    SAID("\n" TUESDAY EVENTS);
    tl_key(SK_DOWN);                    /* into the events of the day */
    tl_none();
    tl_key(SK_DOWN);
    SAID("\n12:00-13:00 Lunch with Grace, Canteen");
    ca_cmd(CMD_CAL_DAY);
    SAID("\n" TUESDAY "12:00-13:00 Lunch with Grace, Canteen");
    tl_key(SK_DOWN);
    SAID("\n13:00");
    tl_key(SK_DOWN);
    SAID("\n14:30-15:15 Dentist, 12 Dorset Street");
    ca_cmd(CMD_CAL_AGENDA);
    CHECK(tl_heard(TUESDAY));
    tl_key(SK_END);
    tl_key(SK_HOME);
    tl_none();
    tl_key(SK_DOWN);
    SAID("\n12:00-13:00 Lunch with Grace, Canteen");
    tl_key(SK_DOWN);
    tl_key(SK_DOWN);
    tl_none();
    tl_key(SK_DOWN);                    /* another day: its date first */
    SAID("\nWednesday 30 December 2026\n22:15- Night train, Main station");
    ca_cmd(CMD_APP_WHERE);
    CHECK(tl_heard("Window: lin\n2026-12-29 to 2027-02-08\n"));
    tl_none();
    ca_cmd(CMD_APP_READ);
    CHECK(tl_heard("2026-12-29 to 2027-02-08\n" TUESDAY EVENTS "\n"
                   "Wednesday 30 December 2026\n"
                   "22:15- Night train, Main station\n"
                   "Thursday 31 December 2026\n"
                   "-7:40 Night train, Main station\nall day Payday\n"));
    stop();
}

int main(int argc, char **argv)
{
    ca_main(argc, argv);
    tl_main();
    GT_RUN(test_views);
    tk_end();
    return GT_END();
}
