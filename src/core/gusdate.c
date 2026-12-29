/* gusdate.c -- proleptic Gregorian calendar arithmetic. See guscore.h. */
#include "guscore.h"

#define DAY_SECS 86400UL

int gus_is_leap(int y)
{
    return (y & 3) == 0 && (y % 100 != 0 || y % 400 == 0);
}

int gus_days_in_month(int y, int m)
{
    static const u8 days[12] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };

    if (m < 1 || m > 12)
        return 0;
    return m == 2 && gus_is_leap(y) ? 29 : days[m - 1];
}

/* Both conversions count years from 1 March, so that the leap day is the
 * last day of the year, in eras of 400 years (146097 days). Day 0 of era 0
 * is 0000-03-01, 719468 days before 1970-01-01. */
i32 gus_days_from_civil(int y, int m, int d)
{
    i32 yy = y, era;
    u16 yoe, doy;

    if (m <= 2)
        yy--;
    era = (yy >= 0 ? yy : yy - 399) / 400;
    yoe = (u16)(yy - era * 400);                                /* 0..399 */
    doy = (u16)((153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1); /* 0..365 */
    return era * 146097L + (i32)yoe * 365 + yoe / 4 - yoe / 100 + doy
        - 719468L;
}

void gus_civil_from_days(i32 days, int *y, int *m, int *d)
{
    i32 era;
    u32 doe;
    u16 yoe, doy, mp;

    days += 719468L;
    era = (days >= 0 ? days : days - 146096L) / 146097L;
    doe = (u32)(days - era * 146097L);                          /* 0..146096 */
    yoe = (u16)((doe - doe / 1460 + doe / 36524UL - doe / 146096UL) / 365);
    doy = (u16)(doe - ((u32)yoe * 365 + yoe / 4 - yoe / 100));  /* 0..365 */
    mp = (u16)((5 * doy + 2) / 153);                            /* 0..11 */
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(era * 400 + yoe + (*m <= 2));
}

void gus_date_from_time(u32 t, GusDate *d)
{
    u16 days = (u16)(t / DAY_SECS);     /* at most 49710 */
    u32 secs = t - days * DAY_SECS;
    u16 rest;
    int y, m, dd;

    gus_civil_from_days((i32)days, &y, &m, &dd);
    d->year = (i16)y;
    d->month = (u8)m;
    d->day = (u8)dd;
    d->hour = (u8)(secs / 3600);
    rest = (u16)(secs - (u32)d->hour * 3600);
    d->min = (u8)(rest / 60);
    d->sec = (u8)(rest % 60);
    d->wday = (u8)((days + 4U) % 7);    /* 1970-01-01 was a Thursday */
    d->yday = (u16)((i32)days - gus_days_from_civil(y, 1, 1));
}

u32 gus_date_to_time(const GusDate *d)
{
    return (u32)gus_days_from_civil(d->year, d->month, d->day) * DAY_SECS
        + (u32)d->hour * 3600 + (u16)d->min * 60U + d->sec;
}

void gus_fmt_date(char *buf, const GusDate *d)
{
    gus_fmt(buf, 11, "%04d-%02d-%02d", (int)d->year, (int)d->month,
            (int)d->day);
}

void gus_fmt_hm(char *buf, const GusDate *d)
{
    gus_fmt(buf, 6, "%02d:%02d", (int)d->hour, (int)d->min);
}
