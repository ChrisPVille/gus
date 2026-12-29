/* t_tui_date.c -- the dialog for a date. */
#include "gus.h"
#include "gtest.h"
#include "gusdate.h"
#include "tui_dt.h"

static i32 day(const char *s)
{
    i32 d = 0;

    CHECK_EQ(gus_date_read(s, &d), 10);
    return d;
}

/* Runs the dialog from a date; "" if none was chosen. */
static const char *pick(const char *from)
{
    static char buf[12];
    i32 d = day(from);

    if (!tui_date_pick(NULL, &d)) {
        CHECK_EQ(d, day(from));
        return "";
    }
    gus_date_text(buf, d);
    return buf;
}

static void test_keys(void)
{
    static const Step enter[] = { { SK_ENTER, NULL, 0 } };
    static const Step esc[] = { { SK_LEFT, NULL, 0 }, { SK_ESC, NULL, 0 } };
    static const Step week[] = {
        { SK_DOWN, NULL, 0 }, { SK_RIGHT, NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    static const Step months[] = {
        { SK_PGDN, NULL, 0 }, { '+', NULL, 0 }, { '-', NULL, 0 },
        { SK_ENTER, NULL, 0 }
    };
    static const Step back[] = { { SK_UP, NULL, 0 }, { SK_ENTER, NULL, 0 } };
    static const Step now[] = { { 't', NULL, 0 }, { SK_ENTER, NULL, 0 } };
    i32 d = GUS_DAY_NONE;

    CHECK(tk_open_mem(80, 25));
    SCRIPT(enter);
    CHECK_STR(pick("2001-02-28"), "2001-02-28");
    SCRIPT(esc);
    CHECK_STR(pick("2001-02-28"), "");
    SCRIPT(week);
    CHECK_STR(pick("2001-02-28"), "2001-03-08");
    SCRIPT(months);
    CHECK_STR(pick("2001-01-31"), "2001-02-28");
    SCRIPT(back);
    CHECK_STR(pick("0001-01-03"), "0001-01-03");
    SCRIPT(now);
    CHECK_EQ(day(pick("2001-01-31")), tui_today());
    SCRIPT(enter);
    CHECK_EQ(tui_date_pick("Due", &d), 1);
    CHECK_EQ(d, tui_today());
    CHECK_EQ(tk_left, 0);
    tk_close();
}

static void click(void)
{
    tk_mouse(SM_PRESS, 1, tui_win_active()->client.x0 + 5,
             tui_win_active()->client.y0 + 4);
}

static void test_mouse(void)
{
    static const Step two[] = { { 0, NULL, click }, { 0, NULL, click } };

    CHECK(tk_open_mem(80, 25));
    SCRIPT(two);
    /* Third week, Tuesday. */
    CHECK_STR(pick("2001-02-28"), "2001-02-13");
    tk_close();
}

static void gold(void)
{
    dt_gold("tui_date_vt100");
    dt_start();
}

static void moved(void)
{
    tui_update();
    dt_bytes("one day on", 40);
}

static void test_screen(void)
{
    static const Step s[] = {
        { 0, NULL, gold }, { 0, "\033[C", 0 }, { 0, NULL, moved },
        { 0, "+", 0 }, { 0, "\r", 0 }
    };

    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    dt_prose();
    tui_week_set(0);
    SCRIPT(s);
    CHECK_STR(pick("2001-02-14"), "2001-03-15");
    tui_week_set(1);
    CHECK(tk_consistent());
    tk_close();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_keys);
    GT_RUN(test_mouse);
    GT_RUN(test_screen);
    tk_end();
    return GT_END();
}
