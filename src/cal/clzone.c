/* clzone.c -- time zones (CL-10).
 *
 * A zone is kept in an event as its name and its rule, "Europe/Berlin
 * CET-1CEST,M3.5.0,M10.5.0/3": the rule is what POSIX has for the variable TZ
 * and what the zone database has for all years to come. So the times of an event
 * are right on a system without a database, DOS say. Where there is one, its
 * table is read too, by ourselves (TZif, RFC 8536): it knows the changes that
 * were made otherwise in the past.
 *
 * Times are minutes since 1970 in an i32: of UTC, or of a clock on the wall. */
#include "cal_int.h"
#include "gusres.h"
#include <string.h>

#define TABLE 400               /* changes kept of a table */
#define ZONES 4                 /* zones in memory */
#define LIB "/usr/share/zoneinfo"

typedef struct Turn {           /* a day of the year on which clocks change */
    u8 kind;                    /* 'M': the week-th wday of a month, 5 being the
                                 * last; 'J': a day that is the same date every
                                 * year; 'N': a day counted from 0 */
    u8 month, week, wday;
    u16 day;
    i16 at;                     /* minutes after midnight, before it or on
                                 * another day too */
} Turn;

typedef struct Rule {
    i16 std, dst;               /* minutes east of UTC */
    u8 two;                     /* there is a summer time */
    Turn on, off;
} Rule;

struct ClZone {
    char text[CL_ZONE_MAX];     /* as it was asked for */
    u8 bad;
    u16 used;
    Rule rule;
    u16 n;                      /* changes in the table */
    i32 *at;                    /* minutes UTC */
    i16 *to;                    /* the offset from then on */
    i16 before;                 /* the offset before all of them */
};

static ClZone *cache[ZONES];
static u16 uses;

/* ================= rules ================= */

/* A number of hours with minutes and seconds, "5:30"; *min gets minutes. */
static const char *read_hours(const char *s, i16 *min)
{
    int minus = *s == '-', v = 0, part, n = 0;

    if (*s == '-' || *s == '+')
        s++;
    if (!gus_isdigit((u8)*s))
        return NULL;
    for (part = 0; part < 3; part++) {
        for (n = 0; gus_isdigit((u8)*s) && n < 1000; s++)
            n = n * 10 + (*s - '0');
        if (part == 0 && n > 167)
            return NULL;
        v += part == 0 ? n * 60 : part == 1 ? n : 0;
        if (*s != ':')
            break;
        s++;
    }
    *min = (i16)(minus ? -v : v);
    return s;
}

/* The name of a time, "CET" or "<+0530>". */
static const char *read_name(const char *s)
{
    int n = 0;

    if (*s == '<') {
        while (*s && *s != '>')
            s++;
        return *s ? s + 1 : NULL;
    }
    for (; gus_isalpha((u8)*s); s++)
        n++;
    return n >= 3 ? s : NULL;
}

static const char *read_turn(const char *s, Turn *t)
{
    i32 v[3];
    int i, n;

    memset(t, 0, sizeof *t);
    t->at = 120;
    if (*s == 'M') {
        t->kind = 'M';
        for (i = 0, s++; i < 3; i++) {
            n = gus_atoi(s, &v[i]);
            if (n == 0 || v[i] < 0 || (i < 2 && s[n] != '.'))
                return NULL;
            s += n + (i < 2);
        }
        if (v[0] < 1 || v[0] > 12 || v[1] < 1 || v[1] > 5 || v[2] > 6)
            return NULL;
        t->month = (u8)v[0];
        t->week = (u8)v[1];
        t->wday = (u8)v[2];
    } else {
        t->kind = (u8)(*s == 'J' ? 'J' : 'N');
        s += *s == 'J';
        n = gus_atoi(s, &v[0]);
        if (n == 0 || v[0] < (t->kind == 'J') || v[0] > 365)
            return NULL;
        t->day = (u16)v[0];
        s += n;
    }
    return *s == '/' ? read_hours(s + 1, &t->at) : s;
}

/* Reads a whole rule; 0 if it is none. */
static int read_rule(const char *s, Rule *r)
{
    static const char usual[] = ",M3.2.0,M11.1.0";

    memset(r, 0, sizeof *r);
    s = read_name(s);
    if (s == NULL || (s = read_hours(s, &r->std)) == NULL)
        return 0;
    r->std = (i16)-r->std;              /* POSIX counts to the west */
    r->dst = (i16)(r->std + 60);
    if (*s == 0)
        return 1;
    r->two = 1;
    s = read_name(s);
    if (s == NULL)
        return 0;
    if (*s && *s != ',') {
        s = read_hours(s, &r->dst);
        if (s == NULL)
            return 0;
        r->dst = (i16)-r->dst;
    }
    if (*s == 0)
        s = usual;
    if (*s != ',' || (s = read_turn(s + 1, &r->on)) == NULL || *s != ',' ||
        (s = read_turn(s + 1, &r->off)) == NULL)
        return 0;
    return *s == 0;
}

/* The minute on the clock at which it changes in a year. */
static i32 turn_in(const Turn *t, int year)
{
    i32 day;

    if (t->kind == 'M') {
        day = gus_date_nth(year, t->month, t->wday, t->week == 5 ? -1
                           : (int)t->week);
    } else {
        day = gus_days_from_civil(year, 1, 1) + t->day;
        if (t->kind == 'J' && !(gus_is_leap(year) && t->day >= 60))
            day--;
    }
    return day * 1440 + t->at;
}

static int by_rule(const Rule *r, i32 utc)
{
    i32 on, off, day;
    int y, m, d, summer;

    if (!r->two)
        return r->std;
    day = (utc + r->std) / 1440;
    if (day * 1440 > utc + r->std)
        day--;
    gus_civil_from_days(day, &y, &m, &d);
    on = turn_in(&r->on, y) - r->std;
    off = turn_in(&r->off, y) - r->dst;
    summer = on < off ? utc >= on && utc < off : utc >= on || utc < off;
    return summer ? r->dst : r->std;
}

/* ================= the database ================= */

/* A 64-bit time as minutes. 0: it is before 1902 or after 2106. */
static int read_time(IoRd *r, int wide, i32 *min)
{
    u8 b[8];
    u32 hi, lo;

    if (io_read(r, b, (u16)(wide ? 8 : 4)) != GE_OK)
        return 0;
    lo = gus_get32(b + (wide ? 4 : 0));
    hi = wide ? gus_get32(b) : lo & 0x80000000UL ? 0xFFFFFFFFUL : 0;
    if (hi == 0) {
        *min = (i32)(lo / 60);
        return 1;
    }
    if (hi != 0xFFFFFFFFUL || !(lo & 0x80000000UL))
        return 0;
    *min = -(i32)((0 - lo + 59) / 60);
    return 1;
}

static void skip(IoRd *r, u32 n)
{
    while (n-- > 0 && io_getc(r) >= 0)
        ;
}

/* The counts of a header: isut, isstd, leap, time, type, char. */
static int read_head(IoRd *r, u32 *count, int *version)
{
    u8 b[44];
    int i;

    if (io_read(r, b, sizeof b) != GE_OK || memcmp(b, "TZif", 4) != 0)
        return 0;
    *version = b[4];
    for (i = 0; i < 6; i++)
        count[i] = gus_get32(b + 20 + 4 * i);
    return count[3] < 5000 && count[4] > 0 && count[4] <= 256 &&
        count[5] < 5000 && count[2] < 500;
}

/* Reads the table; z may be NULL. rule gets the text behind it. */
static int read_table(IoRd *r, ClZone *z, char *rule, u16 size)
{
    u32 count[6], i, first = 0;
    u8 b[6], seen = 0;
    int version, wide = 0, k, c;
    i16 off;
    i32 min;
    u16 n = 0;

    rule[0] = 0;
    if (!read_head(r, count, &version))
        return 0;
    if (version != 0) {
        /* The first part is for old readers. */
        skip(r, count[3] * 5 + count[4] * 6 + count[5] + count[2] * 8 +
             count[1] + count[0]);
        wide = 1;
        if (!read_head(r, count, &version))
            return 0;
    }
    if (z != NULL && count[3] > 0) {
        z->at = (i32 *)mem_palloc(TABLE * sizeof(i32));
        z->to = (i16 *)mem_palloc(TABLE * sizeof(i16));
        if (z->at == NULL || z->to == NULL)
            return 0;
    }
    /* The latest ones count if there are too many. */
    if (count[3] > TABLE)
        first = count[3] - TABLE;
    for (i = 0; i < count[3]; i++) {
        c = read_time(r, wide, &min);
        if (z == NULL || i < first)
            continue;
        z->at[n++] = c ? min : -0x7FFFFFFFL;
    }
    for (i = 0; i < count[3]; i++) {
        c = io_getc(r);
        if (z != NULL && i >= first)
            z->to[i - first] = (i16)c;
    }
    /* The kinds of time: the table has their numbers until now. */
    for (k = 0; k < (int)count[4]; k++) {
        if (io_read(r, b, 6) != GE_OK)
            return 0;
        min = (i32)gus_get32(b);
        off = (i16)(min < 0 ? -((-min + 30) / 60) : (min + 30) / 60);
        if (z == NULL)
            continue;
        if (k == 0 || (!b[4] && !seen)) {
            z->before = off;
            seen = !b[4];
        }
        /* Offsets are marked so that they are no numbers of kinds. */
        for (i = 0; i < n; i++)
            if (z->to[i] == k)
                z->to[i] = (i16)(off + 10000);
    }
    for (i = 0; z != NULL && i < n; i++)
        z->to[i] = (i16)(z->to[i] - 10000);
    if (z != NULL)
        z->n = n;
    if (!wide)
        return io_rd_err(r) == GE_OK;
    skip(r, count[5] + count[2] * 12 + count[1] + count[0]);
    if (io_getc(r) != '\n')
        return 0;
    for (n = 0; (c = io_getc(r)) > ' '; )
        if (n + 1U < size)
            rule[n++] = (char)c;
    rule[n] = 0;
    return c == '\n';
}

/* A name of the database, and no way out of it. */
static int good_name(const char *s)
{
    if (*s == '/' || *s == '.' || *s == 0)
        return 0;
    for (; *s; s++)
        if (!gus_isalnum((u8)*s) && strchr("/_-+", *s) == NULL)
            return 0;
    return 1;
}

/* Looks a name up; z and rule as above. */
static int look_up(const char *name, ClZone *z, char *rule, u16 size)
{
    char path[GUS_PATH_MAX];
    const char *dir = os_getenv("TZDIR");
    u8 *buf;
    IoRd r;
    OsFile f;
    int ok;

    rule[0] = 0;
    if (os_names_83() && dir == NULL)
        return 0;
    if (!good_name(name) ||
        os_path_join(path, sizeof path, dir != NULL ? dir : LIB, name) !=
        GE_OK ||
        (f = os_open(path, OS_RD)) < 0)
        return 0;
    buf = (u8 *)mem_palloc(1024);
    ok = buf != NULL;
    if (ok) {
        io_rd_file(&r, f, buf, 1024);
        ok = read_table(&r, z, rule, size);
    }
    os_close(f);
    mem_pfree(buf);
    return ok;
}

/* ================= zones ================= */

static void drop(ClZone *z)
{
    if (z == NULL)
        return;
    mem_pfree(z->at);
    mem_pfree(z->to);
    mem_pfree(z);
}

void cl_zone_forget(void)
{
    int i;

    for (i = 0; i < ZONES; i++) {
        drop(cache[i]);
        cache[i] = NULL;
    }
}

/* Name and rule of a zone's text. A text without a blank is either. */
static void split(const char *text, char *name, u16 size, const char **rule)
{
    const char *p = strrchr(text, ' ');

    gus_strlcpy(name, text, size);
    *rule = text;
    if (p != NULL) {
        name[GUS_MIN((u16)(p - text), size - 1)] = 0;
        *rule = p + 1;
    }
}

void cl_zone_name(const char *text, char *buf, u16 size)
{
    const char *rule;

    split(text, buf, size, &rule);
}

const ClZone *cl_zone(const char *text)
{
    char name[CL_ZONE_MAX], rule[60];
    const char *given;
    ClZone *z;
    int i, old = 0, ok;

    if (*text == 0)
        return NULL;
    for (i = 0; i < ZONES; i++) {
        if (cache[i] == NULL) {
            old = i;
            break;
        }
        if (strcmp(cache[i]->text, text) == 0) {
            cache[i]->used = ++uses;
            return cache[i]->bad ? NULL : cache[i];
        }
        if ((u16)(uses - cache[i]->used) > (u16)(uses - cache[old]->used))
            old = i;
    }
    z = (ClZone *)mem_pcalloc(sizeof *z);
    if (z == NULL)
        return NULL;
    gus_strlcpy(z->text, text, sizeof z->text);
    split(text, name, sizeof name, &given);
    ok = look_up(name, z, rule, sizeof rule);
    if (!ok) {
        mem_pfree(z->at);
        mem_pfree(z->to);
        z->at = NULL;
        z->to = NULL;
        z->n = 0;
    }
    /* The database of this system is newer than the event, or as old. */
    if (!(ok && rule[0] && read_rule(rule, &z->rule)) &&
        !read_rule(given, &z->rule)) {
        z->bad = (u8)(z->n == 0);
        z->rule.std = z->n > 0 ? z->to[z->n - 1] : 0;
        z->rule.two = 0;
    }
    z->used = ++uses;
    drop(cache[old]);
    cache[old] = z;
    return z->bad ? NULL : z;
}

const ClZone *cl_zone_here(void)
{
    return cl_zone(app_setting("cal.zone", ""));
}

int cl_here_known(void)
{
    return !os_names_83() || cl_zone_here() != NULL;
}

/* The offset at a time in UTC; z NULL: the zone of the system. */
static int offset(const ClZone *z, i32 utc)
{
    u16 lo, hi, mid;

    if (z == NULL) {
        utc = GUS_MAX(utc, 0);
        utc = GUS_MIN(utc, 71000000L);          /* 2104 */
        return (int)(os_tz_offset((u32)utc * 60) / 60);
    }
    if (z->n == 0 || utc >= z->at[z->n - 1])
        return z->n > 0 && z->rule.two == 0 ? z->to[z->n - 1]
            : by_rule(&z->rule, utc);
    if (utc < z->at[0])
        return z->before;
    for (lo = 0, hi = (u16)(z->n - 1); hi - lo > 1; ) {
        mid = (u16)((lo + hi) / 2);
        if (z->at[mid] <= utc)
            lo = mid;
        else
            hi = mid;
    }
    return z->to[lo];
}

i32 cl_zone_wall(const ClZone *z, i32 utc)
{
    return utc + offset(z, utc);
}

i32 cl_zone_utc(const ClZone *z, i32 wall)
{
    const int a = offset(z, wall - 1440 - 720), b = offset(z, wall + 1440 + 720);

    /* A time that comes twice is the first of them; one that is left out counts
     * from before the change: so says RFC 5545. */
    if (a == b || offset(z, wall - a) == a || offset(z, wall - b) != b)
        return wall - a;
    return wall - b;
}

/* ================= now ================= */

#ifndef GUS_DOS
/* Desk asks each second: with a zone the system's is not needed. */
i32 cal_day_at(u32 utc)
{
    const ClZone *here = cl_zone_here();

    if (here != NULL)
        return cl_zone_wall(here, (i32)(utc / 60)) / 1440;
    return (i32)((utc + (u32)os_tz_offset(utc)) / 86400UL);
}

i32 cl_from_system(i32 at)
{
    const ClZone *here = cl_zone_here();

    return here == NULL ? at : cl_zone_wall(here, cl_zone_utc(NULL, at));
}

i32 cl_to_system(i32 at)
{
    const ClZone *here = cl_zone_here();

    return here == NULL ? at : cl_zone_wall(NULL, cl_zone_utc(here, at));
}

i32 cl_today(void)
{
    u32 now = os_time();

    now = (now + (u32)os_tz_offset(now)) % 86400UL;
    return cl_from_system(tui_today() * 1440 + (i32)(now / 60)) / 1440;
}
#endif

/* ================= events ================= */

void cl_shift(i32 *day, i16 *min, const ClZone *from, const ClZone *to)
{
    const i32 at = cl_zone_wall(to, cl_zone_utc(from, *day * 1440 + *min));

    *day = at / 1440;
    if (*day * 1440 > at)
        --*day;
    *min = (i16)(at - *day * 1440);
}

int cl_event_zone(const ClCal *c, RecNo no, char *text, u16 size)
{
    return rec_get(c->set, no, c->map.f[CF_ZONE], text, size) > 0;
}

int cl_here(const ClCal *c, RecNo no, ClEvent *e, i32 day)
{
    char text[CL_ZONE_MAX];
    const ClZone *z, *here;
    const i32 by = day - e->day;

    e->day += by;
    e->last += by;
    if (e->from < 0 || !cl_event_zone(c, no, text, sizeof text) ||
        !cl_here_known())
        return 0;
    /* The one asked for last is not thrown out by the next. */
    here = cl_zone_here();
    z = cl_zone(text);
    if (z == NULL)
        return 0;
    cl_shift(&e->day, &e->from, z, here);
    cl_shift(&e->last, &e->to, z, here);
    if (e->to == 0 && e->last > e->day) {
        e->last--;
        e->to = 1440;
    }
    /* One that begins in an hour that comes twice may seem to end before. */
    if (e->last < e->day || (e->last == e->day && e->to < e->from)) {
        e->last = e->day;
        e->to = e->from;
    }
    return 1;
}

/* ================= what a user types ================= */

/* "+5:30", "UTC+5", "GMT-3" as minutes east. */
static int fixed(const char *s, i16 *min)
{
    const char *end;

    if (gus_strnicmp(s, "UTC", 3) == 0 || gus_strnicmp(s, "GMT", 3) == 0)
        s += 3;
    *min = 0;
    if (*s == 0)
        return 1;
    if (*s != '+' && *s != '-')
        return 0;
    /* "+0530" has no colon. */
    if (strlen(s) == 5 && strchr(s, ':') == NULL) {
        i32 v;

        if (gus_atoi(s + 1, &v) != 4)
            return 0;
        *min = (i16)(v / 100 * 60 + v % 100);
        if (*s == '-')
            *min = (i16)-*min;
        return 1;
    }
    end = read_hours(s, min);
    return end != NULL && *end == 0 && *min >= -900 && *min <= 900;
}

int cl_zone_make(const char *typed, char *text, u16 size)
{
    char rule[60], name[60];
    const char *p;
    Rule r;
    i16 min;
    int a;

    while (*typed == ' ')
        typed++;
    if (*typed == 0) {
        text[0] = 0;
        return GE_OK;
    }
    /* It has its rule already. */
    p = strrchr(typed, ' ');
    if (p != NULL)
        return read_rule(p + 1, &r) &&
            gus_strlcpy(text, typed, size) < size ? GE_OK : GE_NOTFOUND;
    if (fixed(typed, &min)) {
        if (min == 0) {
            gus_strlcpy(text, "UTC UTC0", size);
            return GE_OK;
        }
        a = min < 0 ? -min : min;
        gus_fmt(name, sizeof name, "%c%02d%02d", min < 0 ? '-' : '+', a / 60,
                a % 60);
        gus_fmt(text, size, "UTC%c%02d:%02d <%s>%c%d:%02d",
                min < 0 ? '-' : '+', a / 60, a % 60, name,
                min < 0 ? '+' : '-', a / 60, a % 60);
        return GE_OK;
    }
    if (look_up(typed, NULL, rule, sizeof rule) && rule[0] &&
        read_rule(rule, &r)) {
        gus_fmt(text, size, "%s %s", typed, rule);
        return GE_OK;
    }
    if (!read_rule(typed, &r) || strlen(typed) * 2 + 2 > size)
        return GE_NOTFOUND;
    gus_fmt(text, size, "%s %s", typed, typed);
    return GE_OK;
}

/* ================= as others write it ================= */

/* "BYMONTH=3;BYDAY=-1SU" for a turn; first gets a date before all others. */
static void turn_rule(const Turn *t, char *buf, u16 size, i32 *first,
                      int *min)
{
    static const char days[] = "SUMOTUWETHFRSA";
    int y, m, d, shift = t->at < 0 ? -1 : t->at / 1440, w, from;
    char list[40];

    *first = turn_in(t, 1970);
    *min = (int)(*first - (*first / 1440) * 1440);
    *first /= 1440;
    gus_civil_from_days(*first, &y, &m, &d);
    if (t->kind != 'M') {
        gus_fmt(buf, size, "BYMONTH=%d;BYMONTHDAY=%d", m, d);
        return;
    }
    w = ((int)t->wday + shift + 7) % 7;
    if (shift == 0) {
        gus_fmt(buf, size, "BYMONTH=%d;BYDAY=%d%c%c", (int)t->month,
                t->week == 5 ? -1 : (int)t->week, days[2 * w],
                days[2 * w + 1]);
        return;
    }
    /* The day before the last Sunday, say: a Saturday among seven dates. */
    from = t->week == 5 ? gus_days_in_month(1970, t->month) - 6
        : 7 * (int)t->week - 6;
    from += shift;
    if (from < 1)
        from = 1;
    list[0] = 0;
    for (d = 0; d < 7; d++) {
        const u16 n = (u16)strlen(list);

        gus_fmt(list + n, (u16)(sizeof list - n), d ? ",%d" : "%d", from + d);
    }
    gus_fmt(buf, size, "BYMONTH=%d;BYDAY=%c%c;BYMONTHDAY=%s", (int)t->month,
            days[2 * w], days[2 * w + 1], list);
}

int cl_zone_part(const char *text, int i, ClZonePart *p)
{
    char name[CL_ZONE_MAX];
    const char *rule;
    Rule r;

    split(text, name, sizeof name, &rule);
    if (!read_rule(rule, &r) || i > (int)r.two)
        return 0;
    p->summer = (u8)(i == 1);
    p->from = i ? r.std : r.two ? r.dst : r.std;
    p->to = i ? r.dst : r.std;
    p->rule[0] = 0;
    p->day = 0;
    p->min = 0;
    if (r.two)
        turn_rule(i ? &r.on : &r.off, p->rule, sizeof p->rule, &p->day,
                  &p->min);
    return 1;
}

/* An offset as a rule has it: "<+0530>-5:30". */
static void put_offset(int min, char *buf, u16 size)
{
    const int a = min < 0 ? -min : min;

    gus_fmt(buf, size, "<%c%02d%02d>%c%d:%02d", min < 0 ? '-' : '+', a / 60,
            a % 60, min < 0 ? '+' : '-', a / 60, a % 60);
}

int cl_zone_compose(const char *name, int std, int dst, const GusRep *on,
                    int on_min, const GusRep *off, int off_min, char *text,
                    u16 size)
{
    const GusRep *r;
    char part[40];
    int i, w, m, week;
    u16 bits;

    gus_strlcpy(text, name, size);
    for (i = 0; text[i]; i++)
        if (text[i] == ' ')
            text[i] = '_';
    gus_strlcat(text, " ", size);
    put_offset(std, part, sizeof part);
    gus_strlcat(text, part, size);
    if (on != NULL) {
        put_offset(dst, part, sizeof part);
        gus_strlcat(text, part, size);
        for (i = 0; i < 2; i++) {
            r = i ? off : on;
            if (r->freq != GUS_REP_YEARLY || r->every != 1)
                return 0;
            for (m = 1; m <= 12 && r->months != 1U << m; m++)
                ;
            for (w = 0; w < 7 && r->days[w] == 0; w++)
                ;
            if (m > 12 || w == 7)
                return 0;
            bits = r->days[w];
            for (week = 1; week <= 4 && bits != GUS_REP_NTH(week); week++)
                ;
            if (week == 5 && bits != GUS_REP_LAST(1) && bits != GUS_REP_NTH(5))
                return 0;
            gus_fmt(part, sizeof part, ",M%d.%d.%d/%d:%02d", m, week, w,
                    (i ? off_min : on_min) / 60, (i ? off_min : on_min) % 60);
            gus_strlcat(text, part, size);
        }
    }
    return strlen(text) + 1 < size;
}

/* ================= which there are ================= */

int cl_zone_list(char *buf, u16 size, const char *want)
{
    char path[GUS_PATH_MAX], line[160], name[60], *p, *q;
    const char *dir = os_getenv("TZDIR");
    u8 *io = NULL;
    IoRd r;
    OsFile f;
    u16 n = 0, k;
    int count = 0;

    buf[0] = 0;
    /* People write New York, the database New_York. */
    gus_strlcpy(name, want, sizeof name);
    for (p = name; *p; p++)
        if (*p == ' ')
            *p = '_';
    if ((os_names_83() && dir == NULL) ||
        os_path_join(path, sizeof path, dir != NULL ? dir : LIB, "zone.tab") !=
        GE_OK || (f = os_open(path, OS_RD)) < 0)
        return 0;
    io = (u8 *)mem_palloc(1024);
    if (io != NULL) {
        io_rd_file(&r, f, io, 1024);
        /* Country, place, NAME, remarks, separated by tabs. */
        while (io_get_line(&r, line, sizeof line, NULL) >= 0) {
            if (line[0] == '#' || (p = strchr(line, '\t')) == NULL ||
                (p = strchr(p + 1, '\t')) == NULL)
                continue;
            q = strchr(++p, '\t');
            if (q != NULL)
                *q = 0;
            if (gus_strstr(p, name, 1) == NULL)
                continue;
            k = (u16)strlen(p);
            if (n + k + 2U > size)
                break;
            memcpy(buf + n, p, k);
            n = (u16)(n + k);
            buf[n++] = '\n';
            buf[n] = 0;
            count++;
        }
    }
    os_close(f);
    mem_pfree(io);
    return count;
}
