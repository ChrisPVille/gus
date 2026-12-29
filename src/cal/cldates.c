/* cldates.c -- what the index knows of an event (ClKey), and on which days it
 * has a date.
 *
 * Nearly all rules that people make are of five simple kinds: every n days (or
 * weeks), some weekdays of every n-th week, a day of the month, the n-th and
 * the n-th last weekday of every n-th month; a year is twelve months. These fit
 * into the key, and their dates are found by a division, without reading the
 * event. The others are walked (gusrep.c). */
#include "cal_int.h"
#include <string.h>

#define SINCE 25567L            /* 1900-01-01 before 1970 */
#define COUNTED 60              /* dates counted to find the last one */
#define RULE_TEXT 200
#define NEAR (7 * 1440L)        /* minutes: a usual reminder */

enum { K_NONE, K_DAYS, K_WEEK, K_MDAY, K_NTH, K_LAST };
#define KIND(k) ((k)->rule >> 5)
#define ARG(k) ((k)->rule & 31)
#define RULE(kind, arg) ((u8)((kind) << 5 | (arg)))

/* Of numbers of 16 bits: written like this the 68010 divides itself, which
 * takes a tenth of what calling the function for int does. */
#define DIV(a, b) ((u16)((unsigned)(u16)(a) / (unsigned)(u16)(b)))
#define MOD(a, b) ((u16)((unsigned)(u16)(a) % (unsigned)(u16)(b)))

u16 cl_short(i32 day)
{
    day += SINCE;
    return (u16)(day < 0 ? 0 : day > (i32)CL_SHORT_MAX ? CL_SHORT_MAX
                 : (u16)day);
}

i32 cl_long(u16 day)
{
    return (i32)day - SINCE;
}

/* ================= making keys ================= */

/* A rule with a count gets the last date instead, if it is soon found. */
static void count_out(GusRep *r, i32 start)
{
    GusRepIt it;
    i32 d, last = start;
    int i, rc = 1;

    if (r->count == 0 || r->count > COUNTED)
        return;
    gus_rep_begin(&it, r, start, start);
    for (i = 0; i < 2 * COUNTED && rc != 0; i++) {
        rc = gus_rep_next(&it, &d);
        if (rc > 0)
            last = d;
    }
    if (rc == 0) {
        r->count = 0;
        r->until = last;
    }
}

/* The number of the only bit of v, -1 if there are none or more. */
static int only_bit(u32 v)
{
    int i = 0;

    if (v == 0 || (v & (v - 1)) != 0)
        return -1;
    for (; (v & 1) == 0; v >>= 1)
        i++;
    return i;
}

/* The one n-th weekday of a month: kind and argument; 0 if it is not one. */
static u8 nth_rule(const GusRep *r)
{
    int w, i, day = -1;

    for (w = 0; w < 7; w++)
        if (r->days[w] != 0) {
            if (day >= 0)
                return 0;
            day = w;
        }
    i = day < 0 ? -1 : only_bit(r->days[day]);
    if (i >= 1 && i <= 4)
        return RULE(K_NTH, (i - 1) * 7 + day);
    if (i >= 9 && i <= 12)              /* GUS_REP_LAST(1) is bit 9 */
        return RULE(K_LAST, (i - 9) * 7 + day);
    return 0;
}

/* Rules of months and years. */
static void month_rule(ClKey *k, const GusRep *r, i32 start)
{
    const u32 every = (u32)r->every * (r->freq == GUS_REP_YEARLY ? 12 : 1);
    int y, m, d, by_day = 0, i;

    for (i = 0; i < 7; i++)
        by_day |= r->days[i] != 0;
    if (every > 255 || r->pos != 0 || r->mdays_back != 0 ||
        (by_day && r->mdays != 0) ||
        (r->freq == GUS_REP_YEARLY && r->mdays != 0 && r->months == 0))
        return;
    gus_civil_from_days(start, &y, &m, &d);
    if (r->mdays != 0)
        d = only_bit(r->mdays);
    if (r->months != 0) {
        m = r->freq == GUS_REP_YEARLY ? only_bit(r->months) : -1;
        if (m < 0)
            return;
    }
    if (d < 0)
        return;
    k->rule = by_day ? nth_rule(r) : RULE(K_MDAY, d);
    k->every = (u8)every;
    k->more = (u8)((u16)(y * 12 + m - 1) % (u16)every);
}

/* Puts a rule of a simple kind into the key. */
static void easy_rule(ClKey *k, const GusRep *r, i32 start)
{
    u8 mask = 0;
    int i;

    k->rule = 0;
    if (r->count != 0 || k->first == 0 || k->first >= CL_SHORT_MAX)
        return;
    if (r->freq >= GUS_REP_MONTHLY) {
        month_rule(k, r, start);
        return;
    }
    for (i = 0; i < 7; i++)
        mask |= (u8)(r->days[i] ? 1 << i : 0);
    if (r->months != 0 || r->mdays != 0 || r->mdays_back != 0 ||
        r->week != 1 || r->every > 36 ||
        (r->freq == GUS_REP_DAILY && mask != 0))
        return;
    if (mask != 0 && mask != 1 << gus_date_wday(start)) {
        k->rule = RULE(K_WEEK, 0);
        k->every = (u8)r->every;
        k->more = mask;
    } else {
        k->rule = RULE(K_DAYS, 0);
        k->every = (u8)(r->freq == GUS_REP_DAILY ? r->every : r->every * 7);
    }
}

void cl_key_event(ClKey *k, const ClEvent *e, const char *rule)
{
    const i32 span = e->last - e->day;
    GusRep r;

    k->first = cl_short(e->day);
    k->last = cl_short(e->last);
    k->flag = (u8)((e->series != 0 ? CLX_PART : 0) |
                   (e->skips ? CLX_SKIP : 0));
    if (e->remind != CL_SILENT)
        k->flag |= (u8)(e->remind < 0 || e->remind > NEAR
                        ? CLX_REMIND | CLX_FAR : CLX_REMIND);
    if (!e->rule || gus_rep_parse(rule, &r) != GE_OK)
        return;
    k->flag |= CLX_RULE;
    count_out(&r, e->day);
    k->last = r.until == GUS_DAY_NONE ? CL_SHORT_MAX
        : cl_short(r.until + GUS_MIN(span, 65535L));
    if (r.until < e->day)               /* the first date always counts */
        k->last = cl_short(e->last);
    if (span == 0)
        easy_rule(k, &r, e->day);
}

/* ================= dates ================= */

void cl_frame(ClFrame *f, i32 first, int n)
{
    int y, m, d, off, i;

    f->first = first;
    f->n = (u8)n;
    f->lo = cl_short(first);
    f->hi = cl_short(first + n - 1);
    f->wday = (u8)gus_date_wday(first);
    gus_civil_from_days(first, &y, &m, &d);
    off = 1 - d;
    for (i = 0; i < CL_FRAME_MONTHS && off < n; i++) {
        f->month[i].off = (i8)off;
        f->month[i].len = (u8)gus_days_in_month(y, m);
        f->month[i].wday = (u8)((f->wday + 35 + off) % 7);
        f->month[i].no = (u16)(y * 12 + m - 1);
        off += (int)f->month[i].len;
        if (++m > 12) {
            m = 1;
            y++;
        }
    }
    f->months = (u8)i;
}

/* The day of a month, from 0, by the n-th weekday; -1: it has none. */
static int nth_day(const ClKey *k, int wday, int len)
{
    const int w = (int)MOD(ARG(k), 7), n = (int)DIV(ARG(k), 7);
    int d = w - wday;

    if (d < 0)
        d += 7;
    if (KIND(k) == K_NTH)
        return d + 7 * n;               /* the 4th is there always */
    d += 28;
    if (d >= len)
        d -= 7;
    return d - 7 * n;
}

#define MARK(mask, d) ((mask)[(d) >> 3] |= (u8)(1 << ((d) & 7)))

static void months_of(const ClKey *k, const ClFrame *f, int lo, int hi,
                      u8 *mask)
{
    int i, d;

    for (i = 0; i < (int)f->months; i++) {
        if (k->every > 1 && MOD(f->month[i].no, k->every) != k->more)
            continue;
        d = KIND(k) == K_MDAY ? ARG(k) - 1
            : nth_day(k, (int)f->month[i].wday, (int)f->month[i].len);
        if (d >= (int)f->month[i].len)
            continue;
        d += f->month[i].off;
        if (d >= lo && d <= hi)
            MARK(mask, d);
    }
}

/* Weeks begin on Monday, and 1900-01-01 was one. */
static void weeks_of(const ClKey *k, const ClFrame *f, int lo, int hi,
                     u8 *mask)
{
    u16 week = (u16)(DIV(f->lo + (u16)lo, 7) - DIV(k->first, 7));
    int d = lo, w = (int)MOD(f->wday + (u16)lo, 7), on;

    on = k->every == 1 || MOD(week, k->every) == 0;
    for (; d <= hi; d++) {
        if (on && (k->more >> w & 1))
            MARK(mask, d);
        if (++w == 7)
            w = 0;
        if (w == 1)
            on = k->every == 1 || MOD(++week, k->every) == 0;
    }
}

int cl_dates(const ClKey *k, const ClFrame *f, u8 *mask)
{
    int lo = 0, hi = (int)f->n - 1;
    u16 rest;

    if (KIND(k) == K_NONE || f->lo == 0 || f->hi >= CL_SHORT_MAX)
        return 0;
    memset(mask, 0, (u16)((f->n + 7) / 8));
    if (k->first > f->hi || k->last < f->lo)
        return 1;
    if (k->last < f->hi)
        hi = (int)(k->last - f->lo);
    if (k->first >= f->lo) {
        lo = (int)(k->first - f->lo);
        MARK(mask, lo);                 /* whether it fits the rule or not */
    }
    if (KIND(k) == K_DAYS) {
        if (k->first < f->lo) {
            rest = MOD(f->lo - k->first, k->every);
            lo = rest ? (int)(k->every - rest) : 0;
        }
        for (; lo <= hi; lo += k->every)
            MARK(mask, lo);
    } else if (KIND(k) == K_WEEK) {
        weeks_of(k, f, lo, hi, mask);
    } else {
        months_of(k, f, lo, hi, mask);
    }
    return 1;
}
