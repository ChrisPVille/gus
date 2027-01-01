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

/* A date as it is typed on 2026-12-29; "" if it is none. */
static const char *typed(const char *s)
{
    static char buf[12];
    i32 d = -7777777L;

    if (!tui_date_read(s, day("2026-12-29"), &d)) {
        CHECK_EQ(d, -7777777L);
        return "";
    }
    gus_date_text(buf, d);
    return buf;
}

static void test_typed(void)
{
    static const char *const birthday[] = {
        "1980-03-12", "1980-3-12", "1980/3/12", "1980.03.12", "80-3-12",
        "12 March 1980", "12 Mar 1980", "12 mar 80", "12-Mar-1980", "12. March 1980",
        "12march1980", "March 12, 1980", "MAR 12 1980", "Mar. 12, 80", "march 12,1980",
        "12.3.1980", "12.03.80", "12. 3. 1980", " 3/12/1980 ", "3/12/80"
    };
    static const char *const none[] = {
        "", " ", "12", "1980", "March", "March 1980", "12 March 180", "30 Feb 2026",
        "29.2.2025", "2025-02-29", "13/1/2026", "0.3.1980", "12.13.1980", "12-3-80",
        "12 Ma 1980", "12 Marsh 1980", "12 March 1980 x", "x 12 March", "12.3.1980.",
        "12,3,1980", "1980-03", "1980-03-12-", "1980-03-123", "12345-01-01",
        "198-03-12", "+", "+x", "+7 days", "-7", "+100000", "someday", "today!",
        "99999999999999999999", "3/12/", "3//12", "--", "12 12 March",
        "1980-03-12 1980-03-12 1980-03-12 1980-03-12"
    };
    u16 i;

    for (i = 0; i < GUS_COUNT(birthday); i++) {
        if (strcmp(typed(birthday[i]), "1980-03-12") != 0)
            printf("%s\n", birthday[i]);
        CHECK_STR(typed(birthday[i]), "1980-03-12");
    }
    for (i = 0; i < GUS_COUNT(none); i++) {
        if (*typed(none[i]))
            printf("taken: %s\n", none[i]);
        CHECK_STR(typed(none[i]), "");
    }
    CHECK_STR(typed("12-29"), "2026-12-29");
    CHECK_STR(typed("29 Dec"), "2026-12-29");
    CHECK_STR(typed("December 9"), "2026-12-09");
    CHECK_STR(typed("29.12."), "2026-12-29");
    CHECK_STR(typed("9.12"), "2026-12-09");
    CHECK_STR(typed("12/9"), "2026-12-09");
    CHECK_STR(typed("Today"), "2026-12-29");
    CHECK_STR(typed("TOMORROW"), "2026-12-30");
    CHECK_STR(typed("+7"), "2027-01-05");
    CHECK_STR(typed("+99999"), "2300-10-13");
    /* two digits */
    CHECK_STR(typed("1.1.29"), "2029-01-01");
    CHECK_STR(typed("1.1.30"), "1930-01-01");
    CHECK_STR(typed("1.1.00"), "2000-01-01");
    /* the order of the settings is for / only */
    CHECK_EQ(tui_date_dmy, 0);
    tui_date_dmy = 1;
    CHECK_STR(typed("12/3/1980"), "1980-03-12");
    CHECK_STR(typed("29/12"), "2026-12-29");
    CHECK_STR(typed("3/13/1980"), "");
    CHECK_STR(typed("12.3.1980"), "1980-03-12");
    CHECK_STR(typed("12-29"), "2026-12-29");
    tui_date_dmy = 0;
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
    GT_RUN(test_typed);
    GT_RUN(test_keys);
    GT_RUN(test_mouse);
    GT_RUN(test_screen);
    tk_end();
    return GT_END();
}
