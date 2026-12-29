/* t_cal_dates.c -- the dates of rules from the keys of Cal's index are those
 * that walking the rules gives. */
#include "gus.h"
#include "gtest.h"
#include "cal_int.h"
#include <string.h>

static u32 seed = 7;

static int rnd(int n)
{
    seed = seed * 1103515245UL + 12345;
    return (int)((seed >> 16) & 0x7FFF) % n;
}

static int easy, walked;

static void compare(const char *rule, i32 start, i32 first, int n)
{
    ClEvent e;
    ClKey k;
    ClFrame f;
    GusRep r;
    GusRepIt it;
    u8 mask[8], want[8];
    char a[12], b[12];
    i32 day;
    int rc;

    memset(&e, 0, sizeof e);
    e.day = e.last = start;
    e.rule = 1;
    e.remind = CL_SILENT;
    memset(&k, 0, sizeof k);
    cl_key_event(&k, &e, rule);
    CHECK_EQ(gus_rep_parse(rule, &r), GE_OK);
    cl_frame(&f, first, n);
    memset(want, 0, sizeof want);
    gus_rep_begin(&it, &r, start, first);
    while ((rc = gus_rep_next(&it, &day)) != 0) {
        if (rc < 0)
            continue;
        if (day >= first + n)
            break;
        if (day >= first)
            want[(day - first) >> 3] |= (u8)(1 << ((day - first) & 7));
    }
    memset(mask, 0, sizeof mask);
    if (!cl_dates(&k, &f, mask)) {
        walked++;
    } else {
        easy++;
        if (memcmp(mask, want, sizeof want) != 0) {
            gus_date_text(a, start);
            gus_date_text(b, first);
            printf("%s from %s, %d days from %s\n", rule, a, n, b);
        }
        CHECK(memcmp(mask, want, sizeof want) == 0);
    }
    /* What is not in the range of the key is on no day. */
    if (k.first > f.hi || k.last < f.lo)
        for (rc = 0; rc < 8; rc++)
            CHECK_EQ(want[rc], 0);
}

static const char *const rules[] = {
    "FREQ=DAILY", "FREQ=DAILY;INTERVAL=3", "FREQ=DAILY;COUNT=10",
    "FREQ=WEEKLY", "FREQ=WEEKLY;INTERVAL=2", "FREQ=WEEKLY;BYDAY=MO",
    "FREQ=WEEKLY;INTERVAL=2;BYDAY=TU,TH;UNTIL=20271231",
    "FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR", "FREQ=WEEKLY;INTERVAL=3;BYDAY=SU,MO",
    "FREQ=WEEKLY;INTERVAL=2;WKST=SU;BYDAY=SU,MO", "FREQ=WEEKLY;COUNT=5",
    "FREQ=WEEKLY;COUNT=100", "FREQ=WEEKLY;INTERVAL=36",
    "FREQ=MONTHLY", "FREQ=MONTHLY;INTERVAL=5", "FREQ=MONTHLY;BYMONTHDAY=31",
    "FREQ=MONTHLY;BYDAY=1MO", "FREQ=MONTHLY;BYDAY=4SU;INTERVAL=2",
    "FREQ=MONTHLY;BYDAY=-1FR", "FREQ=MONTHLY;BYDAY=-4SA",
    "FREQ=MONTHLY;BYDAY=5TU", "FREQ=MONTHLY;BYDAY=MO", "FREQ=MONTHLY;COUNT=7",
    "FREQ=MONTHLY;BYMONTHDAY=-1", "FREQ=MONTHLY;BYMONTHDAY=1,15",
    "FREQ=MONTHLY;BYMONTH=3", "FREQ=MONTHLY;BYDAY=FR;BYMONTHDAY=13",
    "FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1",
    "FREQ=YEARLY", "FREQ=YEARLY;INTERVAL=2", "FREQ=YEARLY;INTERVAL=21",
    "FREQ=YEARLY;INTERVAL=40", "FREQ=YEARLY;BYMONTH=11;BYDAY=4TH",
    "FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU", "FREQ=YEARLY;BYMONTH=12;BYMONTHDAY=29",
    "FREQ=YEARLY;BYMONTHDAY=5", "FREQ=YEARLY;BYMONTH=2",
    "FREQ=YEARLY;BYMONTH=1,7", "FREQ=YEARLY;UNTIL=20200101"
};

static void test_rules(void)
{
    static const i32 base[] = { 10957, 20816, 16436, -20000, 40000, -30000 };
    int i, k;
    i32 start;

    for (i = 0; i < (int)GUS_COUNT(rules); i++)
        for (k = 0; k < 400; k++) {
            start = base[rnd(GUS_COUNT(base))] + rnd(1500);
            compare(rules[i], start, start - 100 + rnd(k % 2 ? 200 : 8000),
                    k % 3 == 0 ? 42 : 1 + rnd(64));
        }
    CHECK(easy > 5000);
}

static void test_flags(void)
{
    ClEvent e;
    ClKey k;

    memset(&e, 0, sizeof e);
    e.day = 20816;
    e.last = 20818;
    e.remind = 15;
    memset(&k, 0, sizeof k);
    cl_key_event(&k, &e, "");
    CHECK_EQ(k.flag, CLX_REMIND);
    CHECK_EQ(k.last - k.first, 2);
    e.remind = -30;
    e.series = 7;
    e.skips = 1;
    memset(&k, 0, sizeof k);
    cl_key_event(&k, &e, "");
    CHECK_EQ(k.flag, CLX_REMIND | CLX_FAR | CLX_PART | CLX_SKIP);
    /* A rule nobody understands: the event is there once. */
    e.rule = 1;
    memset(&k, 0, sizeof k);
    cl_key_event(&k, &e, "FREQ=HOURLY");
    CHECK_EQ(k.flag & CLX_RULE, 0);
    CHECK_EQ(k.last - k.first, 2);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    GT_RUN(test_rules);
    GT_RUN(test_flags);
    os_shutdown();
    return GT_END();
}
