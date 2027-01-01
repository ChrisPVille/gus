/* t_lin_desk.c -- Desk in linear mode (TK-15): the sections of the home
 * window, files and the tree, a text in the viewer. */
#include "gus.h"
#include "gtest.h"
#include "t_desk.h"
#include "t_lin.h"

static void test_home(void)
{
    td_tree();
    tl_begin();
    app_apply_look();
    app_recent_add("work/alpha.toy");
    app_recent_add("work/zeta.toy");
    td_begin();
    td_settle();
    CHECK(tl_heard("Window: GUS Desk\nRecent documents\nzeta.toy  "));
    CHECK(tl_heard("work, 1 of 2"));
    tl_none();
    tl_key(SK_DOWN);
    CHECK(tl_heard("\nalpha.toy  "));
    CHECK(!tl_heard("Recent"));
    tl_none();
    tl_key(SK_TAB);                     /* the others have nothing */
    SAID("\nStart\nToy, 1 of 3");
    td_cmd(CMD_APP_READ, NULL);
    CHECK(tl_heard("Thursday, 2026-03-05"));
    CHECK(tl_heard("Today: (none)\nTasks due: (none)\nMail: (none)\n"
                   "Start:\nToy\nFiles\nSettings\n"));
    td_end();
    CHECK_EQ(strange, 0);
}

static void test_files(void)
{
    static char text[1200];
    int i;

    td_tree();
    for (i = 1; i <= 40; i++)
        gus_fmt(text + strlen(text), 20, "Line %d\n", i);
    tl_begin();
    app_apply_look();
    td_begin();
    td_cmd(CMD_DESK_FILES, NULL);
    CHECK(tl_heard("\nWindow: File Manager\n"));
    tl_none();
    td_cmd(CMD_FILES_GOTO, "work");
    CHECK(tl_heard("work\n..") || tl_heard("WORK\n.."));
    CHECK(tl_heard(", directory, 1 of 7"));
    tl_none();
    tl_key(SK_END);
    CHECK(tl_heard(", 1 byte, 20"));
    CHECK(tl_heard(", 7 of 7"));
    tl_none();
    tl_key(SK_INS);                     /* the rest of the line changes */
    SAID("<<<<<<tagged, 7 of 7");
    tl_key(SK_TAB);                     /* the other pane: its directory */
    CHECK(tl_heard(", 1 of "));
    tl_key(SK_TAB);
    tl_none();
    td_cmd(CMD_APP_READ, NULL);
    CHECK(tl_heard(", 10 bytes, 20"));
    CHECK(tl_heard(", tagged\n"));
    td_cmd(CMD_FILES_TREE, NULL);
    CHECK(tl_heard(", closed, ") || tl_heard(", open, "));
    /* A text: what comes into view is told once. */
    td_write("lines", text);
    CHECK_EQ(desk_view("lines"), GE_OK);
    td_settle();
    CHECK(tl_heard("Window: View lines\nLine 1\nLine 2\n"));
    CHECK(tl_heard("Line 20\n") && !tl_heard("Line 21"));
    tl_none();
    tl_key(SK_DOWN);
    SAID("Line 21\n");
    tl_key(SK_UP);
    SAID("Line 1\n");
    td_end();
    CHECK_EQ(strange, 0);
}

int main(int argc, char **argv)
{
    td_main(argc, argv);
    tl_main();
    (void)td_mem;
    (void)td_tty;
    GT_RUN(test_home);
    GT_RUN(test_files);
    tk_end();
    return GT_END();
}
