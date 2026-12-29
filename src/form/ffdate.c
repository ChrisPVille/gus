/* ffdate.c -- functions on dates and times. */
#include "form_int.h"
#include "fmwhat.h"

static int ret_day(FmCall *c, i32 y, i32 m, i32 d)
{
    i32 s;
    int rc = fm_date_serial(y, m, d, &s);

    return rc ? rc : fm_ret_int(c, s);
}

static int now(FmCall *c)
{
    const FmNum *t = &c->eval->host->now;
    i32 day;

    if (c->def->what == D_NOW)
        return fm_ret_num(c, t);
    fm_to_i32(t, &day);
    return fm_ret_int(c, day);
}

/* DATE and TIME: three whole numbers. */
static int compose(FmCall *c)
{
    i32 v[3];
    FmNum n;
    u8 i;
    int rc;

    for (i = 0; i < 3; i++) {
        rc = fm_arg_int(c, i, &v[i]);
        if (rc)
            return rc;
    }
    if (c->def->what == D_DATE)
        return ret_day(c, v[0] >= 0 && v[0] < 1900 ? v[0] + 1900 : v[0],
                       v[1], v[2]);
    for (i = 0; i < 3; i++)
        if (v[i] > 32767 || v[i] < -32767)
            return FME_NUM;
    v[2] += v[0] * 3600 + v[1] * 60;
    if (v[2] < 0)
        return FME_NUM;
    fm_time_serial(&n, 0, v[2] % 86400L);
    return fm_ret_num(c, &n);
}

/* DATEVALUE and TIMEVALUE: one part of what a text says. */
static int from_text(FmCall *c)
{
    const FmHost *h = c->eval->host;
    const char *s, *fmt;
    u16 len;
    FmNum n, day;
    int rc = fm_arg_text(c, 0, &s, &len);

    if (rc)
        return rc;
    while (len && *s == ' ') {
        s++;
        len--;
    }
    while (len && s[len - 1] == ' ')
        len--;
    if (len == 0 || fm_date_parse(s, len, h->dmy, &h->now, &n, &fmt) != len)
        return FME_VALUE;
    fm_floor(&day, &n);
    if (c->def->what == D_DATEVALUE)
        return fmt[0] == 'h' || fmt[0] == '[' ? FME_VALUE
                                              : fm_ret_num(c, &day);
    fm_sub(&n, &n, &day);
    return fm_ret_num(c, &n);
}

int ff_date(FmCall *c)
{
    FmNum n;
    i32 day, sec, k = 1;
    int y, m, d, rc, what = c->def->what;

    switch (what) {
    case D_TODAY:
    case D_NOW:
        return now(c);
    case D_DATE:
    case D_TIME:
        return compose(c);
    case D_DATEVALUE:
    case D_TIMEVALUE:
        return from_text(c);
    default:
        break;
    }
    rc = fm_arg_num(c, 0, &n);
    if (!rc)
        rc = fm_date_split(&n, &day, &sec);
    if (!rc && (what == D_YEAR || what == D_MONTH || what == D_DAY ||
                what == D_WEEKDAY || what == D_EDATE || what == D_EOMONTH ||
                what == D_DAYS))
        fm_to_i32(&n, &day);        /* 23:59:59.9 is still the same day */
    if (!rc && c->argc > 1)
        rc = fm_arg_int(c, 1, &k);
    if (rc)
        return rc;
    fm_date_civil(day, &y, &m, &d);
    switch (what) {
    case D_YEAR:
        return fm_ret_int(c, y);
    case D_MONTH:
        return fm_ret_int(c, m);
    case D_DAY:
        return fm_ret_int(c, d);
    case D_WEEKDAY:                 /* 1: Sunday = 1; 2: Monday = 1; 3: = 0 */
        if (k < 1 || k > 3)
            return FME_NUM;
        d = (int)((day + 6) % 7);   /* 0 = Sunday */
        return fm_ret_int(c, k == 1 ? d + 1 : k == 2 ? (d + 6) % 7 + 1
                                                     : (d + 6) % 7);
    case D_HOUR:
        return fm_ret_int(c, sec / 3600);
    case D_MINUTE:
        return fm_ret_int(c, sec / 60 % 60);
    case D_SECOND:
        return fm_ret_int(c, sec % 60);
    case D_DAYS:                    /* DAYS(end, start) */
        return fm_ret_int(c, day - k);
    default:
        break;
    }
    if (k > 120000L || k < -120000L)
        return FME_NUM;
    if (what == D_EOMONTH)
        return ret_day(c, y, m + k + 1, 0);
    /* EDATE: the same day, or the last of a shorter month */
    k += (i32)y * 12 + m - 1;
    if (k < 0 || k / 12 > 9999)
        return FME_NUM;
    y = (int)(k / 12);
    m = (int)(k % 12) + 1;
    return ret_day(c, y, m, GUS_MIN(d, gus_days_in_month(y, m)));
}
