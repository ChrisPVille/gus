/* ffday.c -- more functions on dates: working days, and the distance of two
 * dates by several rules. */
#include "form_int.h"
#include "fmwhat.h"

typedef struct Date {
    int y, m, d;
} Date;

/* The day of argument i, without its time. */
static int day_of(FmCall *c, u8 i, i32 *day)
{
    FmNum n;
    i32 sec;
    int rc = fm_arg_num(c, i, &n);

    if (!rc)
        rc = fm_date_split(&n, day, &sec);
    if (!rc)
        fm_to_i32(&n, day);
    return rc;
}

/* 0: Monday ... 6: Sunday. */
static int weekday(i32 day)
{
    return (int)((day + 5) % 7);
}

/* The days Monday to Friday from a to b, both included; a <= b + 1. */
static i32 workdays(i32 a, i32 b)
{
    i32 n = b - a + 1, k = n / 7 * 5;

    for (a += n / 7 * 7; a <= b; a++)
        k += weekday(a) < 5;
    return k;
}

/* The day n working days after a, which itself does not count; n may be
 * negative. */
static i32 forward(i32 a, i32 n)
{
    const int step = n < 0 ? -1 : 1;
    i32 weeks;

    if (n < 0)
        n = -n;
    while (weekday(a) > 4)              /* from a weekend: as from Friday, */
        a -= step;                      /* or backwards from Monday */
    weeks = n / 5;
    a += step * weeks * 7;
    for (n %= 5; n > 0; n--)
        do
            a += step;
        while (weekday(a) > 4);
    return a;
}

/* The holidays of argument 2, those on working days, each once, into an
 * array: s.i[3] of them. */
static int holidays(FmCall *c)
{
    FmArr *a;
    FmVal v;
    FmNum n;
    i32 day;
    u16 i;
    int rc;

    if (c->phase == 1) {
        a = fm_arr_new(c->eval, FM_ARRAY_MAX, 1);
        if (!a)
            return FME_NUM;
        fm_arr_val(c->ret, a);
        c->phase = 2;
    }
    a = c->ret->u.a;
    while ((rc = fm_next_number(c, 2, 2, &v)) == 0) {
        fm_val_num(&v, &n);
        fm_floor(&n, &n);
        if (fm_to_i32(&n, &day) != FM_EXACT || day < 0 || day > FM_DAY_MAX)
            return FME_NUM;
        if (weekday(day) > 4)
            continue;
        for (i = 0; i < (u16)c->s.i[3] && a->v[i].u.i != day; i++)
            ;
        fm_charge(c->eval, (u16)(i / 16));
        if (i < (u16)c->s.i[3])
            continue;
        if (i == FM_ARRAY_MAX)
            return FME_NUM;
        a->v[i].u.i = day;
        c->s.i[3]++;
    }
    return rc == FM_LAST ? 0 : rc;
}

/* How many of the holidays are from a to b. */
static i32 among(const FmCall *c, i32 a, i32 b)
{
    const FmVal *v = c->phase > 2 ? c->ret->u.a->v : NULL;
    i32 k = 0, i;

    for (i = 0; i < c->s.i[3]; i++)
        k += v[i].u.i >= a && v[i].u.i <= b;
    return k;
}

static int working(FmCall *c)
{
    i32 a, b, n;
    int rc;

    if (c->phase == 0) {
        rc = fm_arg_value(c, 0);
        if (!rc)
            rc = fm_arg_value(c, 1);
        if (rc)
            return rc;
        c->phase = (u8)(c->argc > 2 ? 1 : 2);
    }
    if (c->argc > 2 && c->phase < 3) {
        rc = holidays(c);
        if (rc)
            return rc;
        c->phase = 3;
    }
    rc = day_of(c, 0, &a);
    if (rc)
        return rc;
    if (c->def->what == X_NETWORKDAYS) {
        rc = day_of(c, 1, &b);
        if (rc)
            return rc;
        n = a <= b ? workdays(a, b) - among(c, a, b)
            : among(c, b, a) - workdays(b, a);
        return fm_ret_int(c, n);
    }
    rc = fm_arg_int(c, 1, &n);
    if (rc)
        return rc;
    if (n > 2200000L || n < -2200000L)
        return FME_NUM;
    while (n != 0) {            /* go, then make up for the holidays passed */
        b = forward(a, n);
        if (b < 0 || b > FM_DAY_MAX)
            return FME_NUM;
        n = b > a ? among(c, a + 1, b) : -among(c, b, a - 1);
        a = b;
        fm_charge(c->eval, (u16)(c->s.i[3] / 8));
    }
    return fm_ret_int(c, a);
}

static int leap(int y)
{
    return gus_days_in_month(y, 2) == 29;
}

static i32 serial(int y, int m, int d)
{
    i32 s = 0;

    fm_date_serial(y, m, d, &s);
    return s;
}

/* Days by months of 30 days. */
static i32 days360(const Date *a, const Date *b, int european)
{
    int d = a->d, e = b->d;

    if (european) {
        d = GUS_MIN(d, 30);
        e = GUS_MIN(e, 30);
    } else {
        if (a->m == 2 && d == gus_days_in_month(a->y, 2)) {
            if (b->m == 2 && e == gus_days_in_month(b->y, 2))
                e = 30;
            d = 30;
        }
        if (e == 31 && d >= 30)
            e = 30;
        if (d == 31)
            d = 30;
    }
    return ((i32)b->y - a->y) * 360 + (b->m - a->m) * 30 + e - d;
}

/* Days in a year from a to b, as basis 1 of YEARFRAC has it: k / 1000. */
static i32 year_length(const Date *a, const Date *b, i32 from, i32 to)
{
    int y;
    i32 leaps = 0, feb;

    if (a->y == b->y || (b->y == a->y + 1 &&
                         (b->m < a->m || (b->m == a->m && b->d <= a->d)))) {
        if (a->y == b->y)
            return leap(a->y) ? 366 : 365;
        y = leap(a->y) ? a->y : leap(b->y) ? b->y : 0;
        feb = y ? serial(y, 2, 29) : 0;
        return y && feb >= from && feb <= to ? 366 : 365;
    }
    for (y = a->y; y <= b->y; y++)
        leaps += leap(y);
    return -leaps;                      /* the average of all the years */
}

static int year_part(FmCall *c, const Date *a, const Date *b, i32 from,
                     i32 to)
{
    i32 basis = 0, days, per = 360;
    FmX x, y, z;
    FmNum n;
    int rc = 0;

    if (c->argc > 2)
        rc = fm_arg_int(c, 2, &basis);
    if (rc)
        return rc;
    if (basis < 0 || basis > 4)
        return FME_NUM;
    days = basis == 0 || basis == 4 ? days360(a, b, basis == 4) : to - from;
    fx_int(&x, days);
    if (basis == 3)
        per = 365;
    else if (basis == 1)
        per = year_length(a, b, from, to);
    if (per > 0) {
        fx_int(&y, per);
    } else {                            /* 365 + leap years / years */
        fx_int(&z, (i32)b->y - a->y + 1);
        fx_int(&y, 365L * (b->y - a->y + 1) - per);
        fx_div(&y, &y, &z);
    }
    fx_div(&x, &x, &y);
    rc = fx_to(&n, &x);
    return rc ? rc : fm_ret_num(c, &n);
}

/* DATEDIF(from, to, unit): whole years, months or days, or what is left. */
static int apart(FmCall *c, const Date *a, const Date *b, i32 from, i32 to)
{
    const char *t;
    u16 len;
    int u, v, y, m, rc = fm_arg_text(c, 2, &t, &len);
    i32 months;

    if (rc)
        return rc;
    u = len ? gus_toupper((u8)t[0]) : 0;
    v = len > 1 ? gus_toupper((u8)t[1]) : 0;
    if (from > to || len > 2)
        return FME_NUM;
    months = ((i32)b->y - a->y) * 12 + b->m - a->m - (b->d < a->d);
    if (v == 0 && u == 'Y')
        return fm_ret_int(c, months / 12);
    if (v == 0 && u == 'M')
        return fm_ret_int(c, months);
    if (v == 0 && u == 'D')
        return fm_ret_int(c, to - from);
    if (u == 'Y' && v == 'M')
        return fm_ret_int(c, months % 12);
    if (u == 'M' && v == 'D') {         /* since that day of the month */
        y = b->y;
        m = b->m;
        if (b->d < a->d && --m == 0) {
            m = 12;
            y--;
        }
        return fm_ret_int(c, to - serial(y, m, GUS_MIN(a->d,
                                         gus_days_in_month(y, m))));
    }
    if (u == 'Y' && v == 'D') {         /* since that day of the year */
        y = b->y;
        if (b->m < a->m || (b->m == a->m && b->d < a->d))
            y--;
        return fm_ret_int(c, to - serial(y, a->m, GUS_MIN(a->d,
                                         gus_days_in_month(y, a->m))));
    }
    return FME_NUM;
}

int ff_day(FmCall *c)
{
    const int what = c->def->what;
    i32 a, b, k = 1;
    Date p, q, t;
    int rc, flag = 0;

    if (what == X_NETWORKDAYS || what == X_WORKDAY)
        return working(c);
    rc = day_of(c, 0, &a);
    if (rc)
        return rc;
    fm_date_civil(a, &p.y, &p.m, &p.d);
    if (what == X_WEEKNUM) {
        if (c->argc > 1)
            rc = fm_arg_int(c, 1, &k);
        if (rc)
            return rc;
        if (k != 1 && k != 2)
            return FME_NUM;
        b = serial(p.y, 1, 1);
        return fm_ret_int(c, (a - b + (weekday(b) + (k == 1)) % 7) / 7 + 1);
    }
    if (what == X_ISOWEEKNUM) {         /* the week belongs to its Thursday */
        b = a - weekday(a) + 3;
        fm_date_civil(b, &p.y, &p.m, &p.d);
        return fm_ret_int(c, (b - serial(p.y, 1, 1)) / 7 + 1);
    }
    rc = day_of(c, 1, &b);
    if (rc)
        return rc;
    fm_date_civil(b, &q.y, &q.m, &q.d);
    if (what == X_DATEDIF)
        return apart(c, &p, &q, a, b);
    if (what == X_DAYS360) {
        if (c->argc > 2)
            rc = fm_arg_bool(c, 2, &flag);
        return rc ? rc : fm_ret_int(c, days360(&p, &q, flag));
    }
    if (a > b) {                        /* the order does not matter */
        t = p;
        p = q;
        q = t;
        k = a;
        a = b;
        b = k;
    }
    return year_part(c, &p, &q, a, b);
}
