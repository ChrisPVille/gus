/* t_lin_plan.c -- Plan in linear mode (TK-15): tasks as lines in the four
 * views, and the details of one. */
#include "gus.h"
#include "gtest.h"
#include "t_plan.h"
#include "t_lin.h"

#define COATS "Apply two coats: 2027-01-02 - 2027-01-05, Home, " \
    "after Sand the boards, 4 days,\nTo do, level 2"

static void test_views(void)
{
    pt_file("lin.grf", pt_house);
    tl_begin();
    pt_begin("lin.grf");
    SAID("Window: lin.grf\nList\n"
         "Send the report, Waiting, 2026-12-22 (7 days late), Office, 1 of 8");
    tl_key(SK_DOWN);
    SAID("\nCall Ada, To do, high, 2026-12-29 (today), Office, 2 of 8");
    tl_key('2');                        /* the outline has levels */
    SAID("\nOutline\n"
         "Call Ada, To do, high, 2026-12-29 (today), Office, 8 of 8");
    tl_key(SK_HOME);
    tl_none();
    tl_key(SK_DOWN);
    SAID("\nSand the boards, To do, 2026-12-31 (in 2 days), Home, level 2, "
         "2 of 8");
    tl_key('3');
    tl_none();
    tl_key(SK_RIGHT);                   /* the board: another column */
    SAID("\nPaint the fence, Doing, high, 2027-01-08 (in 10 days), Home, "
         "1 of 1");
    tl_key('4');                        /* the chart: how long, after what */
    tl_key(SK_HOME);
    tl_key(SK_DOWN);
    tl_none();
    tl_key(SK_DOWN);
    SAID("\n" COATS ", 3 of 8");
    pt_cmd(CMD_APP_WHERE);
    CHECK(tl_heard("Window: lin.grf\nChart\nOpen tasks"));
    tl_none();
    pt_cmd(CMD_APP_READ);
    CHECK(tl_heard("Weekly meeting: 2026-12-30, Office, 1 day, To do\n"));
    CHECK(tl_heard("The highlighted task:\nTitle: Apply two coats\n"
                   "Status: todo\nStart: 2027-01-02\n"
                   "Due: 2027-01-05 (in 7 days)\nList: Home\n"
                   "Depends on: [ ] Sand the boards\n" COATS));
    pt_end();
    CHECK_EQ(strange, 0);
}

int main(int argc, char **argv)
{
    pt_main(argc, argv);
    tl_main();
    GT_RUN(test_views);
    tk_end();
    return GT_END();
}
