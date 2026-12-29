/* pldate.c -- today, dates as they are typed, the series of repeating tasks.
 *
 * A series is not one of gusrep.c: there, as in iCalendar, a task of the 31st
 * would not come up in months that are shorter. Here it is due on their last
 * day. */
#include "pl_int.h"
#include "gusdate.h"
#include "gusres.h"
#include <string.h>

#define FURTHEST 2932896L       /* 9999-12-31, the last date a file holds */

u32 (*pl_clock)(void) = os_time;

i32 pl_minute(void)
{
    u32 t = pl_clock();

    return (i32)((t + (u32)os_tz_offset(t)) / 60);
}

i32 pl_today(void)
{
    return pl_minute() / 1440;
}

static int weekend(i32 day)
{
    int w = gus_date_wday(day);

    return w == 0 || w == 6;
}

i32 pl_nth(int rule, int every, i32 anchor, i32 k)
{
    i32 day = anchor;

    every = GUS_MAX(every, 1);
    k = GUS_MIN(k, FURTHEST / every);
    switch (rule) {
    case PL_WEEKDAYS:
        for (k = GUS_MIN(k, 10000); k > 0; k--)
            do
                day++;
            while (weekend(day));
        break;
    case PL_WEEKLY:
        k = GUS_MIN(k, FURTHEST / 7 / every);
        day += k * every * 7;
        break;
    case PL_MONTHLY:
        day = gus_date_add_months(anchor, k * every);
        break;
    case PL_YEARLY:
        k = GUS_MIN(k, 10000 / every);
        day = gus_date_add_months(anchor, k * every * 12);
        break;
    default:
        day += k * every;
        break;
    }
    return GUS_MIN(day, FURTHEST);
}

i32 pl_next(int rule, int every, i32 anchor, i32 after)
{
    int y, m, d, y2, m2, step;
    i32 k, day;

    if (after < anchor)
        return anchor;
    every = GUS_MAX(every, 1);
    if (rule == PL_WEEKDAYS) {
        for (day = after + 1; weekend(day); day++)
            ;
        return GUS_MIN(day, FURTHEST);
    }
    if (rule == PL_MONTHLY || rule == PL_YEARLY) {
        gus_civil_from_days(anchor, &y, &m, &d);
        gus_civil_from_days(after, &y2, &m2, &d);
        k = ((i32)(y2 - y) * 12 + (m2 - m)) / every;
        if (rule == PL_YEARLY)
            k /= 12;
        /* In that month it may be over already. */
        day = pl_nth(rule, every, anchor, k);
        return day > after ? day : pl_nth(rule, every, anchor, k + 1);
    }
    step = rule == PL_WEEKLY ? 7 : 1;
    return pl_nth(rule, every, anchor,
                  (after - anchor) / ((i32)every * step) + 1);
}

/* The day of the week that s is the beginning of, -1 if none. */
static int day_named(const char *s)
{
    char name[16];
    u16 n = (u16)strlen(s);
    int i;

    for (i = 0; n >= 2 && i < 7; i++) {
        tui_wday_name(i, name, sizeof name);
        if (gus_strnicmp(name, s, n) == 0)
            return i;
    }
    return -1;
}

int pl_day_typed(const char *s, i32 today, i32 *day)
{
    static const RecField date = { "", "", "", REC_T_DATE, 0 };
    char buf[28];
    int w = day_named(s);

    if (w >= 0) {
        *day = today + 1 + (w - gus_date_wday(today + 1) + 7) % 7;
        return 1;
    }
    return *s && rec_check(&date, s, today, buf, sizeof buf) == GE_OK &&
        rec_num_parse(REC_T_DATE, "", buf, day);
}
