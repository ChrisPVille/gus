/* t_date.c -- days and repeating dates (gusdate.h). */
#include "gus.h"
#include "gtest.h"
#include "gusdate.h"
#include "gusos.h"
#include <string.h>

static i32 day(const char *s)
{
    i32 d = 0;

    CHECK_EQ(gus_date_read(s, &d), strlen(s));
    return d;
}

static const char *text(i32 d)
{
    static char buf[12];

    gus_date_text(buf, d);
    return buf;
}

static void test_days(void)
{
    i32 d;
    int y;

    CHECK_EQ(gus_date_wday(0), 4);
    CHECK_EQ(gus_date_wday(day("2026-12-29")), 2);
    CHECK_EQ(gus_date_wday(day("1969-12-28")), 0);
    CHECK_EQ(gus_date_wday(day("1815-12-10")), 0);
    CHECK_STR(text(gus_date_week(day("2026-12-29"), 1)), "2026-12-28");
    CHECK_STR(text(gus_date_week(day("2026-12-29"), 0)), "2026-12-27");
    CHECK_STR(text(gus_date_week(day("2026-12-27"), 1)), "2026-12-21");
    CHECK_EQ(gus_date_week_no(day("2026-12-29"), &y), 53);
    CHECK_EQ(y, 2026);
    CHECK_EQ(gus_date_week_no(day("2027-01-03"), &y), 53);
    CHECK_EQ(y, 2026);
    CHECK_EQ(gus_date_week_no(day("2027-01-04"), &y), 1);
    CHECK_EQ(y, 2027);
    CHECK_EQ(gus_date_week_no(day("2024-12-30"), &y), 1);
    CHECK_EQ(y, 2025);
    CHECK_STR(text(gus_date_month(day("2028-02-29"))), "2028-02-01");
    CHECK_STR(text(gus_date_add_months(day("2027-01-31"), 1)), "2027-02-28");
    CHECK_STR(text(gus_date_add_months(day("2027-01-31"), -2)), "2026-11-30");
    CHECK_STR(text(gus_date_add_months(day("2027-01-31"), 13)), "2028-02-29");
    CHECK_STR(text(gus_date_add_months(day("0001-01-31"), -5)), "0001-01-31");
    CHECK_STR(text(gus_date_nth(2026, 12, 2, 5)), "2026-12-29");
    CHECK_EQ(gus_date_nth(2026, 12, 1, 5), GUS_DAY_NONE);
    CHECK_STR(text(gus_date_nth(2026, 12, 1, -1)), "2026-12-28");
    CHECK_STR(text(gus_date_nth(2026, 12, 2, -5)), "2026-12-01");
    CHECK_EQ(gus_date_nth(2026, 12, 1, -5), GUS_DAY_NONE);
    CHECK_STR(text(gus_date_nth(2026, 2, 0, 1)), "2026-02-01");
    CHECK_EQ(gus_date_read("20261229", &d), 8);
    CHECK_STR(text(d), "2026-12-29");
    CHECK_EQ(gus_date_read("20261229T090000Z", &d), 8);
    CHECK_EQ(gus_date_read("2026-02-29", &d), 0);
    CHECK_EQ(gus_date_read("2026-2-9", &d), 0);
    CHECK_EQ(gus_date_read("2026", &d), 0);
    CHECK_EQ(gus_date_read("", &d), 0);
    CHECK_EQ(gus_date_read("2026-1229", &d), 0);
}

static void test_text(void)
{
    static const char *const same[] = {
        "FREQ=DAILY", "FREQ=WEEKLY;INTERVAL=2;BYDAY=TU,TH",
        "FREQ=MONTHLY;COUNT=10;BYDAY=2TU,-1FR",
        "FREQ=MONTHLY;UNTIL=20271231;BYMONTHDAY=1,15,-1",
        "FREQ=YEARLY;BYMONTH=3,10;BYDAY=-1SU",
        "FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1",
        "FREQ=WEEKLY;INTERVAL=2;WKST=SU;BYDAY=MO,SU"
    };
    static const struct {
        const char *text;
        int rc;
    } bad[] = {
        { "", GE_FORMAT }, { "INTERVAL=2", GE_FORMAT },
        { "FREQ", GE_FORMAT }, { "FREQ=", GE_FORMAT },
        { "FREQ=HOURLY", GE_UNSUPPORTED },
        { "FREQ=DAILY;INTERVAL=0", GE_FORMAT },
        { "FREQ=DAILY;COUNT=x", GE_FORMAT },
        { "FREQ=WEEKLY;BYDAY=2TU", GE_UNSUPPORTED },
        { "FREQ=WEEKLY;BYDAY=XX", GE_FORMAT },
        { "FREQ=WEEKLY;BYDAY=TU,", GE_FORMAT },
        { "FREQ=YEARLY;BYWEEKNO=20", GE_UNSUPPORTED },
        { "FREQ=YEARLY;BYDAY=MO", GE_UNSUPPORTED },
        { "FREQ=MONTHLY;BYDAY=6TU", GE_UNSUPPORTED },
        { "FREQ=MONTHLY;BYDAY=0TU", GE_FORMAT },
        { "FREQ=MONTHLY;BYMONTHDAY=32", GE_FORMAT },
        { "FREQ=MONTHLY;BYMONTH=13", GE_FORMAT },
        { "FREQ=MONTHLY;BYDAY=MO;BYSETPOS=1,2", GE_UNSUPPORTED },
        { "FREQ=DAILY;UNTIL=soon", GE_FORMAT }
    };
    char buf[160], small[8];
    GusRep r;
    u16 i;

    for (i = 0; i < GUS_COUNT(same); i++) {
        CHECK_EQ(gus_rep_parse(same[i], &r), GE_OK);
        CHECK_EQ(gus_rep_text(&r, buf, sizeof buf), strlen(same[i]));
        CHECK_STR(buf, same[i]);
    }
    for (i = 0; i < GUS_COUNT(bad); i++) {
        CHECK_EQ(gus_rep_parse(bad[i].text, &r), bad[i].rc);
        CHECK_EQ(r.freq, GUS_REP_NONE);
        CHECK_EQ(gus_rep_text(&r, buf, sizeof buf), 0);
    }
    CHECK_EQ(gus_rep_parse("freq=weekly;byday=mo;until=20270101T120000Z", &r),
             GE_OK);
    CHECK_EQ(gus_rep_text(&r, small, sizeof small), 35);
    CHECK_STR(small, "FREQ=WE");
}

/* Up to n dates from a day on, as "1229 0105 ...", "$" at the end. */
static const char *dates(const char *rule, const char *start,
                         const char *from, int n)
{
    static char buf[200];
    GusRepIt it;
    GusRep r;
    i32 d;
    int rc, k = 0, idle = 0;

    CHECK_EQ(gus_rep_parse(rule, &r), GE_OK);
    gus_rep_begin(&it, &r, day(start), day(from));
    buf[0] = 0;
    while (k < n) {
        rc = gus_rep_next(&it, &d);
        if (rc < 0) {
            CHECK(++idle < 20000);
            continue;
        }
        if (k++ > 0)
            gus_strlcat(buf, " ", sizeof buf);
        gus_strlcat(buf, rc ? text(d) + 2 : "$", sizeof buf);
        if (rc == 0) {
            CHECK_EQ(gus_rep_next(&it, &d), 0);
            break;
        }
    }
    return buf;
}

static void test_dates(void)
{
    CHECK_STR(dates("FREQ=DAILY;COUNT=3", "2026-12-30", "2026-12-30", 9),
              "26-12-30 26-12-31 27-01-01 $");
    CHECK_STR(dates("FREQ=DAILY;INTERVAL=3;COUNT=1000", "2026-12-30",
                    "2035-03-13", 9), "35-03-15 $");
    CHECK_STR(dates("FREQ=DAILY;COUNT=3", "2026-12-30", "2040-01-01", 9),
              "$");
    CHECK_STR(dates("FREQ=DAILY;COUNT=1", "2026-12-30", "2026-12-01", 9),
              "26-12-30 $");
    CHECK_STR(dates("FREQ=DAILY;INTERVAL=10", "2026-12-30", "2027-01-08", 2),
              "27-01-09 27-01-19");
    CHECK_STR(dates("FREQ=DAILY;BYDAY=MO,TU,WE,TH,FR;COUNT=4", "2026-12-31",
                    "2026-01-01", 9), "26-12-31 27-01-01 27-01-04 27-01-05 $");
    CHECK_STR(dates("FREQ=WEEKLY;UNTIL=20270112", "2026-12-29", "2026-12-29",
                    9), "26-12-29 27-01-05 27-01-12 $");
    /* The example of RFC 5545: the first day of the week matters. */
    CHECK_STR(dates("FREQ=WEEKLY;INTERVAL=2;COUNT=4;BYDAY=TU,SU;WKST=MO",
                    "1997-08-05", "1997-08-05", 9),
              "97-08-05 97-08-10 97-08-19 97-08-24 $");
    CHECK_STR(dates("FREQ=WEEKLY;INTERVAL=2;COUNT=4;BYDAY=TU,SU;WKST=SU",
                    "1997-08-05", "1997-08-05", 9),
              "97-08-05 97-08-17 97-08-19 97-08-31 $");
    CHECK_STR(dates("FREQ=WEEKLY;INTERVAL=2;COUNT=4;BYDAY=TU,SU;WKST=SU",
                    "1997-08-05", "1997-08-18", 9), "97-08-19 97-08-31 $");
    CHECK_STR(dates("FREQ=WEEKLY;BYDAY=MO;COUNT=30000", "2026-12-28",
                    "2027-01-01", 2), "27-01-04 27-01-11");
    CHECK_STR(dates("FREQ=MONTHLY", "2027-01-31", "2027-02-01", 3),
              "27-03-31 27-05-31 27-07-31");
    CHECK_STR(dates("FREQ=MONTHLY;BYMONTHDAY=-1", "2027-01-31", "2027-02-01",
                    3), "27-02-28 27-03-31 27-04-30");
    CHECK_STR(dates("FREQ=MONTHLY;BYDAY=2TU,-1FR;COUNT=5", "2027-01-12",
                    "2027-01-12", 9),
              "27-01-12 27-01-29 27-02-09 27-02-26 27-03-09 $");
    CHECK_STR(dates("FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1",
                    "2027-01-29", "2027-01-30", 3),
              "27-02-26 27-03-31 27-04-30");
    CHECK_STR(dates("FREQ=MONTHLY;BYDAY=FR;BYMONTHDAY=13", "1997-09-02",
                    "1997-09-03", 4), "98-02-13 98-03-13 98-11-13 99-08-13");
    CHECK_STR(dates("FREQ=MONTHLY;INTERVAL=5", "2026-12-01", "2030-01-01", 2),
              "30-04-01 30-09-01");
    CHECK_STR(dates("FREQ=YEARLY", "2028-02-29", "2028-03-01", 2),
              "32-02-29 36-02-29");
    CHECK_STR(dates("FREQ=YEARLY;BYMONTH=3,10;BYDAY=-1SU", "2026-03-29",
                    "2026-04-01", 3), "26-10-25 27-03-28 27-10-31");
    CHECK_STR(dates("FREQ=YEARLY;INTERVAL=4;BYMONTH=11;BYDAY=TU;"
                    "BYMONTHDAY=2,3,4,5,6,7,8", "1996-11-05", "1997-01-01",
                    3), "00-11-07 04-11-02 08-11-04");
    CHECK_STR(dates("FREQ=YEARLY;INTERVAL=10", "1950-05-17", "2026-12-29", 2),
              "30-05-17 40-05-17");
    /* The first date counts though it does not fit. */
    CHECK_STR(dates("FREQ=WEEKLY;BYDAY=MO;COUNT=3", "2026-12-29",
                    "2026-12-29", 9), "26-12-29 27-01-04 27-01-11 $");
    /* Never again: it ends, without hanging. */
    CHECK_STR(dates("FREQ=MONTHLY;BYMONTH=2;BYMONTHDAY=30;UNTIL=20991231",
                    "2026-12-29", "2026-12-30", 9), "$");
}

/* Beginning later gives the same dates as beginning at the start. */
static void test_jump(void)
{
    static const char *const rules[] = {
        "FREQ=DAILY;INTERVAL=3;COUNT=40", "FREQ=DAILY;INTERVAL=7",
        "FREQ=WEEKLY;INTERVAL=3;BYDAY=MO,WE,SU;COUNT=25",
        "FREQ=WEEKLY;INTERVAL=2;BYDAY=SA;WKST=SU",
        "FREQ=WEEKLY;BYDAY=MO,FR;BYMONTH=1,4",
        "FREQ=MONTHLY;INTERVAL=2;BYMONTHDAY=30,-3;COUNT=12",
        "FREQ=MONTHLY;BYDAY=1MO,-2WE", "FREQ=YEARLY;INTERVAL=2;BYMONTH=1,12"
    };
    const i32 start = day("2026-12-29"), last = start + 400;
    GusRepIt a, b;
    GusRep r;
    i32 x, y, from;
    u16 i;
    int rx, ry;

    for (i = 0; i < GUS_COUNT(rules); i++) {
        CHECK_EQ(gus_rep_parse(rules[i], &r), GE_OK);
        for (from = start - 1; from < last; from += 23) {
            gus_rep_begin(&a, &r, start, start);
            gus_rep_begin(&b, &r, start, from);
            do {
                while ((rx = gus_rep_next(&a, &x)) < 0 || (rx && x < from))
                    ;
                while ((ry = gus_rep_next(&b, &y)) < 0)
                    ;
                CHECK_EQ(rx, ry);
                if (rx && ry)
                    CHECK_EQ(x, y);
            } while (rx && ry && x == y && x < last);
        }
    }
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    GT_RUN(test_days);
    GT_RUN(test_text);
    GT_RUN(test_dates);
    GT_RUN(test_jump);
    os_shutdown();
    return GT_END();
}
