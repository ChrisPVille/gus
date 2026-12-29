/* gusdate.c -- proleptic Gregorian calendar arithmetic. See guscore.h and
 * gusdate.h. */
#include "gusdate.h"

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
/* From 1900-03-01 for 179 years a day fits in 16 bits and every fourth year
 * is a leap year: the 68010 and the 8086 divide such numbers at once, longer
 * ones in software. */
#define NEAR_DAY (-25508L)      /* 1900-03-01 */
#define NEAR_DAYS 65000U

i32 gus_days_from_civil(int y, int m, int d)
{
    i32 yy = y, era;
    u16 yoe, doy;

    if (m <= 2)
        yy--;
    if (yy >= 1900 && yy < 2077 && m >= 1 && m <= 12 && d >= 0 && d < 256) {
        yoe = (u16)((u16)yy - 1900U);
        doy = (u16)((153U * (u16)(m > 2 ? m - 3 : m + 9) + 2U) / 5U
                    + (u16)d);
        return NEAR_DAY - 1 + (u16)(yoe * 365U + (yoe >> 2) + doy);
    }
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
    u16 yoe, doy, mp, n, r;

    if (days >= NEAR_DAY && days < NEAR_DAY + (i32)NEAR_DAYS) {
        n = (u16)(days - NEAR_DAY);
        yoe = (u16)(n / 1461U);
        r = (u16)(n - yoe * 1461U);
        n = (u16)(r / 365U);
        if (n == 4)
            n = 3;                              /* February 29 */
        doy = (u16)(r - n * 365U);
        mp = (u16)((5U * doy + 2U) / 153U);
        *d = (int)(u16)(doy - (153U * mp + 2U) / 5U + 1U);
        *m = (int)(mp < 10 ? mp + 3U : mp - 9U);
        *y = (int)(1900U + yoe * 4U + n + (mp >= 10));
        return;
    }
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

/* ================= days: see gusdate.h ================= */

int gus_date_wday(i32 day)
{
    /* 1970-01-01 was a Thursday. */
    int r;

    if (day >= NEAR_DAY && day < NEAR_DAY + (i32)NEAR_DAYS)
        return (int)((u16)((u16)(day - NEAR_DAY) + 4U) % 7U);
    r = (int)((day + 4) % 7);
    return r < 0 ? r + 7 : r;
}

i32 gus_date_week(i32 day, int first)
{
    int back = gus_date_wday(day) - first;

    return day - (back < 0 ? back + 7 : back);
}

int gus_date_week_no(i32 day, int *year)
{
    i32 thursday = gus_date_week(day, 1) + 3;
    int y, m, d;

    gus_civil_from_days(thursday, &y, &m, &d);
    if (year != NULL)
        *year = y;
    return (int)(thursday - gus_days_from_civil(y, 1, 1)) / 7 + 1;
}

i32 gus_date_month(i32 day)
{
    int y, m, d;

    gus_civil_from_days(day, &y, &m, &d);
    return day - d + 1;
}

i32 gus_date_add_months(i32 day, i32 n)
{
    int y, m, d, last;

    gus_civil_from_days(day, &y, &m, &d);
    n += (i32)y * 12 + m - 1;
    if (n < 12)
        n = 12;                         /* year 1 */
    if (n > 9999L * 12 + 11)
        n = 9999L * 12 + 11;
    y = (int)(n / 12);
    m = (int)(n % 12) + 1;
    last = gus_days_in_month(y, m);
    return gus_days_from_civil(y, m, GUS_MIN(d, last));
}

i32 gus_date_nth(int year, int month, int wday, int n)
{
    int days = gus_days_in_month(year, month), d;
    i32 first;

    if (days == 0 || n == 0)
        return GUS_DAY_NONE;
    first = gus_days_from_civil(year, month, 1);
    d = wday - gus_date_wday(first);
    if (d < 0)
        d += 7;                         /* the first one, from 0 */
    if (n > 0)
        d += (n - 1) * 7;
    else
        d += (days - 1 - d) / 7 * 7 + (n + 1) * 7;
    return d >= 0 && d < days ? first + d : GUS_DAY_NONE;
}

void gus_date_text(char *buf, i32 day)
{
    int y, m, d;

    gus_civil_from_days(day, &y, &m, &d);
    gus_fmt(buf, 11, "%04d-%02d-%02d", y, m, d);
}

/* n digits at s, -1 if they are not. */
static int digits(const char *s, int n)
{
    int v = 0;

    for (; n > 0; n--, s++) {
        if (!gus_isdigit((u8)*s))
            return -1;
        v = v * 10 + (*s - '0');
    }
    return v;
}

int gus_date_read(const char *s, i32 *day)
{
    int y = digits(s, 4), m, d, sep;

    if (y < 1)
        return 0;
    sep = s[4] == '-';
    m = digits(s + 4 + sep, 2);
    if (m < 1 || (sep && s[7] != '-'))
        return 0;
    d = digits(s + 6 + 2 * sep, 2);
    if (d < 1 || d > gus_days_in_month(y, m))
        return 0;
    *day = gus_days_from_civil(y, m, d);
    return 8 + 2 * sep;
}
