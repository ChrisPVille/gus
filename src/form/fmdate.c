/* fmdate.c -- serial numbers of dates and times, and reading them. */
#include "form_int.h"

static const char *const months[12] = {
    "JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE", "JULY",
    "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"
};
static const char *const days[7] = {
    "SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY",
    "SATURDAY"
};

const char *fm_month_name(int i)
{
    return months[i];
}

const char *fm_day_name(int i)
{
    return days[i];
}

/* Months and days outside their range carry over, as in DATE(2026,14,-3). */
int fm_date_serial(i32 y, i32 m, i32 d, i32 *serial)
{
    i32 s;

    if (y < 0 || y > 9999 || m > 120000L || m < -120000L ||
        d > 4000000L || d < -4000000L)
        return FME_NUM;
    m += y * 12 - 1;
    if (m < 0)
        return FME_NUM;
    y = m / 12;
    if (y > 9999)
        return FME_NUM;
    s = gus_days_from_civil((int)y, (int)(m - y * 12) + 1, 1) +
        FM_DAY_1970 + d - 1;
    if (s < 0 || s > FM_DAY_MAX)
        return FME_NUM;
    *serial = s;
    return 0;
}

void fm_date_civil(i32 day, int *y, int *m, int *d)
{
    gus_civil_from_days(day - FM_DAY_1970, y, m, d);
}

int fm_date_split(const FmNum *n, i32 *day, i32 *sec)
{
    static const FmNum day_secs = { 0x40F51800UL, 0 };      /* 86400 */
    static const FmNum half = { 0x3FE00000UL, 0 };
    FmNum f;
    int rc = fm_to_i32(n, day);

    if ((n->hi & 0x80000000UL) || rc == FME_NUM || *day > FM_DAY_MAX)
        return FME_NUM;
    *sec = 0;
    if (rc == FM_EXACT)
        return 0;
    fm_from_i32(&f, *day);
    fm_sub(&f, n, &f);
    fm_mul(&f, &f, &day_secs);
    fm_add(&f, &f, &half);
    fm_to_i32(&f, sec);
    if (*sec >= 86400L) {
        *sec = 0;
        if (++*day > FM_DAY_MAX)
            return FME_NUM;
    }
    return 0;
}

void fm_time_serial(FmNum *r, i32 day, i32 sec)
{
    FmNum a, b;

    fm_from_i32(&a, sec);
    fm_from_i32(&b, 86400L);
    fm_div(&a, &a, &b);
    fm_from_i32(&b, day);
    fm_add(r, &a, &b);
}

void fm_from_time(u32 t, FmNum *n)
{
    u32 day = t / 86400UL;

    fm_time_serial(n, (i32)day + FM_DAY_1970, (i32)(t - day * 86400UL));
}

/* ---- reading ---- */

typedef struct In {
    const char *s;
    u16 len, i;
} In;

static int peek(const In *in)
{
    return in->i < in->len ? (u8)in->s[in->i] : 0;
}

static void spaces(In *in)
{
    while (peek(in) == ' ')
        in->i++;
}

/* An unsigned number of at most four digits; returns how many, 0 if none. */
static u16 number(In *in, i32 *v)
{
    u16 n = 0;

    *v = 0;
    while (gus_isdigit(peek(in))) {
        if (++n > 4)
            return 0;
        *v = *v * 10 + (peek(in) - '0');
        in->i++;
    }
    return n;
}

/* A month by its first three letters or its whole name: 1..12, or 0. */
static i32 month(In *in)
{
    u16 n = 0, i, all;

    while (gus_isalpha(in->i + n < in->len ? (u8)in->s[in->i + n] : 0))
        n++;
    for (i = 0; i < 12; i++) {
        all = (u16)strlen(months[i]);
        if ((n == 3 || n == all) &&
            gus_strnicmp(in->s + in->i, months[i], n) == 0) {
            in->i = (u16)(in->i + n);
            return i + 1;
        }
    }
    return 0;
}

static i32 full_year(i32 y, u16 digits)
{
    if (digits > 2)
        return y;
    return y < 30 ? 2000 + y : 1900 + y;
}

static i32 this_year(const FmNum *now)
{
    i32 day, sec;
    int y, m, d;

    if (fm_date_split(now, &day, &sec) || day == 0)
        return -1;
    fm_date_civil(day, &y, &m, &d);
    return y;
}

/* Returns 0 and sets y, m, d and the format, or -1. */
static int read_date(In *in, int dmy, const FmNum *now, i32 *y, i32 *m,
                     i32 *d, const char **fmt)
{
    i32 a, b, t;
    u16 n, k;
    int sep;

    *m = month(in);
    if (*m) {                               /* mmm d[, yyyy], mmm yyyy */
        while (peek(in) == ' ' || peek(in) == '-')
            in->i++;
        n = number(in, &a);
        if (n == 0)
            return -1;
        *d = 1;
        *y = a;
        *fmt = "mmm yyyy";
        if (n > 2)
            return 0;
        *d = a;
        *fmt = "d mmm yyyy";
        if (peek(in) == ',')
            in->i++;
        spaces(in);
        k = in->i;
        n = number(in, &a);
        if (n == 0 || peek(in) == ':') {    /* that was a time */
            in->i = k;
            *y = this_year(now);
        } else {
            *y = full_year(a, n);
        }
        return 0;
    }
    n = number(in, &a);
    sep = peek(in);
    if (n == 0 || (sep != '-' && sep != '/' && sep != ' '))
        return -1;
    in->i++;
    if (sep == ' ')
        spaces(in);
    *m = month(in);
    if (*m) {                               /* d mmm [yyyy] */
        *d = a;
        *fmt = "d mmm yyyy";
        if (n > 2)
            return -1;
        k = in->i;
        if (peek(in) == '-' || peek(in) == ' ') {
            in->i++;
            n = number(in, &a);
            if (n && peek(in) != ':') {
                *y = full_year(a, n);
                return 0;
            }
        }
        in->i = k;
        *y = this_year(now);
        return 0;
    }
    if (sep == ' ' || number(in, &b) == 0)
        return -1;
    if (n > 2) {                            /* yyyy-mm-dd */
        if (peek(in) != sep)
            return -1;
        in->i++;
        *y = a;
        *m = b;
        *fmt = "yyyy-mm-dd";
        return number(in, d) ? 0 : -1;
    }
    if (sep != '/')
        return -1;
    *fmt = dmy ? "d/m/yyyy" : "m/d/yyyy";
    if (dmy) {
        t = a;
        a = b;
        b = t;
    }
    *m = a;
    *d = b;
    if (peek(in) == '/') {
        in->i++;
        n = number(in, &a);
        if (n == 0)
            return -1;
        *y = full_year(a, n);
    } else {
        *y = this_year(now);
    }
    return 0;
}

/* h:mm[:ss] [AM|PM] or h AM: seconds, or -1. */
static i32 read_time(In *in, const char **fmt)
{
    i32 h, m = 0, s = 0;
    int c, half = 0, colon = 0;
    u16 k;

    if (number(in, &h) == 0)
        return -1;
    *fmt = "h:mm";
    if (peek(in) == ':') {
        colon = 1;
        in->i++;
        if (number(in, &m) != 2 || m > 59)
            return -1;
        if (peek(in) == ':') {
            in->i++;
            if (number(in, &s) != 2 || s > 59)
                return -1;
            *fmt = "h:mm:ss";
        }
    }
    k = in->i;
    spaces(in);
    c = gus_toupper(peek(in));
    if (c == 'A' || c == 'P') {
        half = c;
        in->i++;
        if (gus_toupper(peek(in)) == 'M')
            in->i++;
    } else {
        in->i = k;
    }
    if (!half)
        return colon ? h * 3600 + m * 60 + s : -1;
    if (h < 1 || h > 12)
        return -1;
    *fmt = "h:mm AM/PM";
    return (h % 12 + (half == 'P' ? 12 : 0)) * 3600 + m * 60 + s;
}

u16 fm_date_parse(const char *s, u16 len, int dmy, const FmNum *now,
                  FmNum *n, const char **fmt)
{
    In in;
    i32 y, m, d, serial = 0, sec;
    const char *time_fmt;

    in.s = s;
    in.len = len;
    in.i = 0;
    sec = read_time(&in, fmt);
    if (sec >= 0) {
        if (sec >= 86400L)
            *fmt = "[h]:mm:ss";
        fm_time_serial(n, 0, sec);
        return in.i;
    }
    in.i = 0;
    if (read_date(&in, dmy, now, &y, &m, &d, fmt) || y < 0 || m < 1 ||
        m > 12 || d < 1 || d > gus_days_in_month((int)y, (int)m) ||
        fm_date_serial(y, m, d, &serial))
        return 0;
    sec = 0;
    if (peek(&in) == ' ' || peek(&in) == 'T') {
        u16 k = in.i++;

        spaces(&in);
        sec = read_time(&in, &time_fmt);
        if (sec < 0 || sec >= 86400L) {
            in.i = k;
            sec = 0;
        } else {
            *fmt = "yyyy-mm-dd hh:mm";
        }
    }
    fm_time_serial(n, serial, sec);
    return in.i;
}
