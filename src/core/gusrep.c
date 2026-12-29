/* gusrep.c -- repeating dates. See gusdate.h.
 *
 * A rule is walked by periods: days, weeks or months. For each one the days
 * it has are worked out as a mask of up to 31 bits, which are then given one
 * after the other. A year is twelve months of which most are passed over. */
#include "gusdate.h"
#include <string.h>

#define WORK 64                 /* of one gus_rep_next: about 600 cycles each */
#define MONTH_WORK 8
#define DAY_LAST 2932896L       /* 9999-12-31 */

static const char names[7][3] = {
    "SU", "MO", "TU", "WE", "TH", "FR", "SA"
};
static const char *const freqs[] = {
    "", "DAILY", "WEEKLY", "MONTHLY", "YEARLY"
};

/* ================= reading ================= */

static int weekday(const char *s)
{
    int i;

    for (i = 0; i < 7; i++)
        if (gus_strnicmp(s, names[i], 2) == 0)
            return i;
    return -1;
}

/* One entry of a list. */
static int day_entry(GusRep *r, const char *s, const char *end)
{
    i32 n = 0;
    int k, w;

    if (*s == '+')
        s++;
    k = gus_atoi(s, &n);
    if (end - s != k + 2)
        return GE_FORMAT;
    w = weekday(s + k);
    if (w < 0 || (k > 0 && n == 0))
        return GE_FORMAT;
    if (n < -5 || n > 5)
        return GE_UNSUPPORTED;
    r->days[w] |= (u16)(n == 0 ? GUS_REP_EACH : n > 0 ? GUS_REP_NTH((int)n)
                        : GUS_REP_LAST((int)-n));
    return GE_OK;
}

static int number_entry(GusRep *r, const char *s, const char *end, int months)
{
    i32 n;

    if (*s == '+')
        s++;
    if (gus_atoi(s, &n) != end - s || n == 0 || n > 31 || n < -31 ||
        (months && (n < 1 || n > 12)))
        return GE_FORMAT;
    if (months)
        r->months |= (u16)(1U << (int)n);
    else if (n > 0)
        r->mdays |= (u32)1 << (int)n;
    else
        r->mdays_back |= (u32)1 << (int)-n;
    return GE_OK;
}

/* The entries of a list; what: 'D' weekdays, 'd' days, 'm' months. */
static int read_list(GusRep *r, const char *s, const char *end, int what)
{
    const char *p;
    int rc = GE_OK;

    while (rc == GE_OK) {
        for (p = s; p < end && *p != ','; p++)
            ;
        rc = what == 'D' ? day_entry(r, s, p)
            : number_entry(r, s, p, what == 'm');
        if (p == end)
            break;
        s = p + 1;
    }
    return rc;
}

static int is(const char *s, u16 n, const char *name)
{
    return strlen(name) == n && gus_strnicmp(s, name, n) == 0;
}

/* Part KEY=VALUE of a rule; v .. end-1 is the value. */
static int read_part(GusRep *r, const char *key, u16 k, const char *v,
                     const char *end)
{
    u16 n = (u16)(end - v);
    i32 num;
    int i;

    if (n == 0)
        return GE_FORMAT;
    if (is(key, k, "FREQ")) {
        for (i = GUS_REP_DAILY; i <= GUS_REP_YEARLY; i++)
            if (is(v, n, freqs[i]))
                r->freq = (u8)i;
        return r->freq == GUS_REP_NONE ? GE_UNSUPPORTED : GE_OK;
    }
    if (is(key, k, "UNTIL"))
        return gus_date_read(v, &r->until) ? GE_OK : GE_FORMAT;
    if (is(key, k, "WKST")) {
        i = n == 2 ? weekday(v) : -1;
        r->week = (u8)i;
        return i < 0 ? GE_FORMAT : GE_OK;
    }
    if (is(key, k, "BYDAY"))
        return read_list(r, v, end, 'D');
    if (is(key, k, "BYMONTHDAY"))
        return read_list(r, v, end, 'd');
    if (is(key, k, "BYMONTH"))
        return read_list(r, v, end, 'm');
    i = is(key, k, "INTERVAL") ? 1 : is(key, k, "COUNT") ? 2
        : is(key, k, "BYSETPOS") ? 3 : 0;
    if (i == 0)
        return GE_UNSUPPORTED;
    if (i == 3 && memchr(v, ',', n) != NULL)
        return GE_UNSUPPORTED;
    if (gus_atoi(v, &num) != (int)n || num == 0 || (i < 3 && num < 0))
        return GE_FORMAT;
    if (i == 3 && (num > 31 || num < -31))
        return GE_UNSUPPORTED;
    num = GUS_MIN(num, 65535L);
    if (i == 1)
        r->every = (u16)num;
    else if (i == 2)
        r->count = (u16)num;
    else
        r->pos = (i8)num;
    return GE_OK;
}

/* All bits of days[]. */
static u16 day_bits(const GusRep *r)
{
    u16 all = 0;
    int i;

    for (i = 0; i < 7; i++)
        all |= r->days[i];
    return all;
}

/* Whether the parts go together. */
static int fits(const GusRep *r)
{
    int by_month = r->freq >= GUS_REP_MONTHLY;
    u16 days = day_bits(r);

    if (!by_month && ((days & ~GUS_REP_EACH) || r->pos != 0))
        return 0;
    if (r->freq == GUS_REP_WEEKLY && (r->mdays | r->mdays_back))
        return 0;
    if (r->freq == GUS_REP_YEARLY) {
        if (days && r->months == 0)
            return 0;                   /* weekdays of a whole year */
        if (r->pos != 0 && (r->months & (r->months - 1)))
            return 0;                   /* one of several months */
        if (r->pos != 0 && r->months == 0 && (r->mdays | r->mdays_back))
            return 0;
    }
    return 1;
}

int gus_rep_parse(const char *s, GusRep *r)
{
    const char *key, *v;
    int rc = GE_OK;

    memset(r, 0, sizeof *r);
    r->every = 1;
    r->week = 1;
    r->until = GUS_DAY_NONE;
    while (rc == GE_OK && *s) {
        for (key = s; *s && *s != '=' && *s != ';'; s++)
            ;
        if (*s != '=') {
            rc = GE_FORMAT;
            break;
        }
        for (v = s + 1; *s && *s != ';'; s++)
            ;
        rc = read_part(r, key, (u16)(v - 1 - key), v, s);
        if (*s == ';')
            s++;
    }
    if (rc == GE_OK)
        rc = r->freq == GUS_REP_NONE ? GE_FORMAT
            : fits(r) ? GE_OK : GE_UNSUPPORTED;
    if (rc != GE_OK)
        r->freq = GUS_REP_NONE;
    return rc;
}

/* ================= writing ================= */

typedef struct Out {
    char *buf;
    u16 size, n;
    u8 items;                   /* of the list being written */
} Out;

static void put(Out *o, const char *s)
{
    u16 room = (u16)(o->n < o->size ? o->size - o->n : 0);

    if (room > 0)
        gus_strlcpy(o->buf + o->n, s, room);
    o->n = (u16)(o->n + strlen(s));
}

/* Next entry of a list that begins with `head`: n if it is not 0, and a
 * name. */
static void item(Out *o, const char *head, int n, const char *name)
{
    char buf[12];

    put(o, o->items++ ? "," : head);
    if (n != 0) {
        gus_itoa(n, buf);
        put(o, buf);
    }
    put(o, name);
}

u16 gus_rep_text(const GusRep *r, char *buf, u16 size)
{
    char day[12];
    Out o;
    int i, n;

    o.buf = buf;
    o.size = size;
    o.n = 0;
    if (size > 0)
        buf[0] = 0;
    if (r->freq == GUS_REP_NONE || r->freq > GUS_REP_YEARLY)
        return 0;
    put(&o, "FREQ=");
    put(&o, freqs[r->freq]);
    o.items = 0;
    if (r->every > 1)
        item(&o, ";INTERVAL=", (int)r->every, "");
    if (r->count > 0) {
        put(&o, ";COUNT=");
        gus_utoa(r->count, day);
        put(&o, day);
    }
    if (r->until != GUS_DAY_NONE) {
        gus_date_text(day, r->until);
        memmove(day + 4, day + 5, 2);
        memmove(day + 6, day + 8, 3);
        put(&o, ";UNTIL=");
        put(&o, day);
    }
    if (r->week != 1) {
        put(&o, ";WKST=");
        put(&o, names[r->week % 7]);
    }
    o.items = 0;
    for (i = 1; i <= 12; i++)
        if (r->months >> i & 1)
            item(&o, ";BYMONTH=", i, "");
    o.items = 0;
    for (i = 1; i <= 31; i++)
        if (r->mdays >> i & 1)
            item(&o, ";BYMONTHDAY=", i, "");
    for (i = 1; i <= 31; i++)
        if (r->mdays_back >> i & 1)
            item(&o, ";BYMONTHDAY=", -i, "");
    o.items = 0;
    for (i = 1; i <= 7; i++) {          /* from Monday on */
        if (r->days[i % 7] & GUS_REP_EACH)
            item(&o, ";BYDAY=", 0, names[i % 7]);
        for (n = 1; n <= 5; n++) {
            if (r->days[i % 7] & GUS_REP_NTH(n))
                item(&o, ";BYDAY=", n, names[i % 7]);
            if (r->days[i % 7] & GUS_REP_LAST(n))
                item(&o, ";BYDAY=", -n, names[i % 7]);
        }
    }
    o.items = 0;
    if (r->pos != 0)
        item(&o, ";BYSETPOS=", r->pos, "");
    return o.n;
}

/* ================= the days of a period ================= */

/* Months are numbered from 0 = January of year 0. */
static void split_month(i32 month, int *y, int *m)
{
    u16 k = (u16)month;

    if (month >= 0 && month < 65536L) {
        *y = (int)(k / 12U);
        *m = (int)(k - (u16)*y * 12U) + 1;
    } else {
        *y = (int)(month / 12);
        *m = (int)(month % 12) + 1;
    }
}

static i32 month_of(i32 day)
{
    int y, m, d;

    gus_civil_from_days(day, &y, &m, &d);
    return (i32)y * 12 + m - 1;
}

/* Days of a month that begins on weekday wd, of n days, by BYDAY. */
static u32 by_weekday(const GusRep *r, int wd, int n)
{
    u32 mask = 0;
    u16 bits;
    int w, i, k;

    for (w = 0; w < 7; w++) {
        bits = r->days[w];
        if (bits == 0)
            continue;
        i = w - wd;
        if (i < 0)
            i += 7;
        for (k = 1; i < n; i += 7, k++)
            if (bits & (GUS_REP_EACH | GUS_REP_NTH(k) |
                        GUS_REP_LAST((n - 1 - i) / 7 + 1)))
                mask |= (u32)1 << i;
    }
    return mask;
}

/* Keeps only day number pos of a mask, or from the end. */
static u32 pick(u32 mask, int pos)
{
    int i, n = 0;

    for (i = 0; i < 31; i++)
        n += (int)(mask >> i & 1);
    if (pos < 0)
        pos += n + 1;
    for (i = 0; i < 31; i++)
        if ((mask >> i & 1) && --pos == 0)
            return (u32)1 << i;
    return 0;
}

static void month_days(GusRepIt *it, i32 month)
{
    const GusRep *r = &it->rule;
    int y, m, n, i;
    u32 mask, all;

    split_month(month, &y, &m);
    n = gus_days_in_month(y, m);
    all = 0xFFFFFFFFUL >> (32 - n);
    it->base = gus_days_from_civil(y, m, 1);
    if (r->mdays | r->mdays_back) {
        mask = r->mdays >> 1;
        for (i = 1; i <= n; i++)
            if (r->mdays_back >> i & 1)
                mask |= (u32)1 << (n - i);
        if (day_bits(r))
            mask &= by_weekday(r, gus_date_wday(it->base), n);
    } else if (day_bits(r)) {
        mask = by_weekday(r, gus_date_wday(it->base), n);
    } else {
        gus_civil_from_days(it->start, &y, &m, &i);
        mask = (u32)1 << (i - 1);
    }
    mask &= all;
    it->mask = r->pos != 0 ? pick(mask, r->pos) : mask;
}

/* Filters for days and weeks. */
static int day_passes(const GusRep *r, i32 day)
{
    int y, m, d;

    if (r->freq == GUS_REP_DAILY && day_bits(r) &&
        r->days[gus_date_wday(day)] == 0)
        return 0;
    if (r->months == 0 && (r->mdays | r->mdays_back) == 0)
        return 1;
    gus_civil_from_days(day, &y, &m, &d);
    if (r->months && !(r->months >> m & 1))
        return 0;
    return (r->mdays | r->mdays_back) == 0 || (r->mdays >> d & 1) ||
        (r->mdays_back >> (gus_days_in_month(y, m) - d + 1) & 1);
}

static void week_days(GusRepIt *it)
{
    const GusRep *r = &it->rule;
    int i, w = r->week;

    it->mask = 0;
    for (i = 0; i < 7; i++, w = w == 6 ? 0 : w + 1)
        if (r->days[w] & GUS_REP_EACH)
            it->mask |= (u32)1 << i;
    if (it->mask == 0)
        it->mask = (u32)1 << (int)(it->start -
                                   gus_date_week(it->start, r->week));
    if (r->months)
        for (i = 0; i < 7; i++)
            if ((it->mask >> i & 1) && !day_passes(r, it->base + i))
                it->mask &= ~((u32)1 << i);
}

/* Works out the period at it->at and goes on to the next one. Returns the
 * work it was. */
static int period(GusRepIt *it)
{
    const GusRep *r = &it->rule;
    int plain = r->months == 0 && (r->mdays | r->mdays_back) == 0, month,
        year;

    switch (r->freq) {
    case GUS_REP_DAILY:
        it->base = it->at;
        it->mask = (u32)day_passes(r, it->at);
        it->at += r->every;
        return plain ? 1 : MONTH_WORK;
    case GUS_REP_WEEKLY:
        it->base = it->at;
        week_days(it);
        it->at += (i32)r->every * 7;
        return plain ? 4 : MONTH_WORK * 4;
    case GUS_REP_MONTHLY:
        split_month(it->at, &year, &month);
        it->base = gus_days_from_civil(year, month, 1);
        it->mask = 0;
        if (r->months == 0 || (r->months >> month & 1))
            month_days(it, it->at);
        it->at += r->every;
        return MONTH_WORK;
    default:
        split_month(it->at, &year, &month);
        it->mask = 0;
        if (r->months >> month & 1)
            month_days(it, it->at);
        it->at += month == 12 ? (i32)(r->every - 1) * 12 + 1 : 1;
        return r->months >> month & 1 ? MONTH_WORK : 1;
    }
}

/* ================= one date after the other ================= */

void gus_rep_begin(GusRepIt *it, const GusRep *r, i32 start, i32 from)
{
    memset(it, 0, sizeof *it);
    it->rule = *r;
    it->start = start;
    it->from = from;
}

/* How many days of the week at it->base come after the start. */
static u16 rest_of_week(const GusRepIt *it)
{
    u16 n = 0;
    int i;

    for (i = 0; i < 7; i++)
        n = (u16)(n + ((it->mask >> i & 1) && it->base + i > it->start));
    return n;
}

/* Sets the first period: the one of the start, or the last one that begins
 * no later than `from` if those between can be left out or counted. */
static void first_period(GusRepIt *it)
{
    GusRep *r = &it->rule;
    int plain = r->months == 0 && (r->mdays | r->mdays_back) == 0;
    i32 skip = 0, months;
    u16 a, b;

    it->given = 1;
    switch (r->freq) {
    case GUS_REP_DAILY:
        it->at = it->start;
        if (it->from > it->at)
            skip = (it->from - it->at) / r->every;
        if (r->count > 0) {
            if (!plain || day_bits(r))
                break;
            skip = GUS_MIN(skip, r->count);
            it->given = (u16)GUS_MAX(skip, 1);
        }
        it->at += skip * r->every;
        break;
    case GUS_REP_WEEKLY:
        it->at = gus_date_week(it->start, r->week);
        if (it->from > it->at)
            skip = (it->from - it->at) / ((i32)r->every * 7);
        if (skip > 0 && r->count > 0) {
            if (!plain)
                break;
            it->base = it->at;
            week_days(it);
            a = rest_of_week(it);
            for (b = 0; it->mask != 0; it->mask &= it->mask - 1)
                b++;
            /* 1 + a in the first week, then b in each. */
            skip = GUS_MIN(skip, r->count / b + 1);
            months = 1 + a + (skip - 1) * b;
            it->given = (u16)GUS_MIN(months, 65535L);
        }
        it->at += skip * r->every * 7;
        break;
    case GUS_REP_YEARLY:
        if (r->months == 0) {
            months = month_of(it->start) % 12 + 1;
            r->months = (u16)(r->mdays | r->mdays_back ? 0x1FFE
                              : 1U << (int)months);
        }
        /* fall through */
    default:
        it->at = month_of(it->start);
        months = (i32)r->every * (r->freq == GUS_REP_YEARLY ? 12 : 1);
        if (r->freq == GUS_REP_YEARLY)
            it->at -= it->at % 12;
        if (r->count == 0 && it->from > it->start)
            it->at += (month_of(it->from) - it->at) / months * months;
        break;
    }
    it->mask = 0;
}

int gus_rep_next(GusRepIt *it, i32 *day)
{
    const GusRep *r = &it->rule;
    int work = 0;
    u32 m;
    i32 d;

    if (!it->begun) {
        it->begun = 1;
        if (r->freq != GUS_REP_NONE)
            first_period(it);
        if (it->start >= it->from) {
            *day = it->start;
            return 1;
        }
    }
    if (r->freq == GUS_REP_NONE)
        return 0;
    for (;;) {
        while (it->mask != 0) {
            if (r->count > 0 && it->given >= r->count)
                break;
            for (m = it->mask, d = it->base; !(m & 1); m >>= 1)
                d++;
            it->mask &= it->mask - 1;
            if (d <= it->start)
                continue;
            if (d > r->until)
                break;
            if (it->given < 65535U)
                it->given++;
            if (d < it->from)
                continue;
            *day = d;
            return 1;
        }
        if (it->mask != 0 || (r->count > 0 && it->given >= r->count))
            break;
        if (work >= WORK)
            return -1;
        work += period(it);
        if (it->base > r->until || it->base > DAY_LAST - 31)
            break;
    }
    it->rule.freq = GUS_REP_NONE;
    return 0;
}
