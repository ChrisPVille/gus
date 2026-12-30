/* t_lin_term.c -- Term in linear mode (TK-15): what the other side writes goes
 * through line by line, also what has scrolled off by the time it is shown. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "term_int.h"
#include "t_lin.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &term_module, &last_module
};

static void take(const char *s)
{
    tm_take((const u8 *)s, (u16)strlen(s));
    tm_show();
}

static void test_through(void)
{
    char s[20];
    int i;

    tl_begin();
    CHECK_EQ(app_module_use(&term_module), GE_OK);
    CHECK_EQ(tm_show_window(), GE_OK);
    tk_drain();
    CHECK(tl_heard("Window: "));
    tl_none();
    take("login: ");
    SAID("login: ");
    take("ada");
    SAID("ada");
    take("\r\nWelcome\r\n\r\n$ ");
    SAID("\nWelcome\n$ ");
    take("ls\r\na.txt\r\nb.txt\r\n$ ");
    SAID("ls\na.txt\nb.txt\n$ ");
    /* More than the screen has, at once: nothing is left out. */
    for (i = 1; i <= 60; i++) {
        gus_fmt(s, sizeof s, "\r\nline %d", i);
        tm_take((const u8 *)s, (u16)strlen(s));
    }
    tm_show();
    tui_update();
    CHECK(tl_heard("line 1\nline 2\nline 3\n"));
    CHECK(tl_heard("line 40\nline 41\nline 42\n"));
    CHECK(tl_heard("line 59\nline 60"));
    tl_none();
    /* A program that goes about the screen: the line with the cursor. */
    take("\033[2J\033[1;1HMenu\033[5;1HChoice: ");
    CHECK(tl_heard("Choice: "));
    tl_none();
    take("\033[1;1H");
    SAID("\nMenu<<<<");
    tm_disconnect();
    tm->online = TM_OFF;
    CHECK(tui_win_close(tm->win));
    tl_end();
    app_reset();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    tl_main();
    GT_RUN(test_through);
    tk_end();
    return GT_END();
}
