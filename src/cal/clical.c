/* clical.c -- reading iCalendar files (RFC 5545).
 *
 * Times are kept in local time. Those in UTC are converted, and so are those
 * of a time zone that the file describes; a zone it only names is taken for
 * the local one. An event replaces the one there is with its UID. Changed
 * dates of a series may come before the series itself: they are tied to it at
 * the end. What Cal has no field for (organizer, attendees, web page) goes to
 * the notes. */
#include "cal_int.h"
#include "gusres.h"
#include <string.h>

#define VALUE REC_TEXT_MAX      /* longest value read */
#define LINE_BYTES (VALUE + 128U)
#define TEXT_CUT 120            /* titles and places, as the dialog has them */
#define ZONES 6
#define CHANGES 8               /* of a zone */

typedef struct Change {         /* from when on a zone has an offset */
    i32 day;
    i16 min;
    i32 offset;                 /* seconds east of UTC */
    GusRep rep;
} Change;

typedef struct Zone {
    char name[48];
    u8 n;
    Change c[CHANGES];
} Zone;

typedef struct When {
    i32 day;
    i16 min;                    /* -1: a date */
} When;

typedef struct Ical {
    ClCal *c;
    IoRd *r;
    ClImport *res;
    RecDraft *draft;
    char *line;                 /* LINE_BYTES: a line put together */
    char *params, *value;       /* in it */
    char *val;                  /* VALUE + 1: a value, decoded */
    char *note;                 /* the same: the notes so far */
    char *skip;                 /* the same: dates left out */
    Zone *zone;                 /* ZONES */
    int nzones;
    /* Records by a hash of their UID: the first number + 1 for each value, and
     * by number the next one + 1. */
    u16 *hash, *next;
    u8 known[(REC_MAX + 7) / 8];    /* it is among them */
    u16 top;                    /* they are below this one */
    u8 cut;                     /* the line did not fit */
    /* the event being read */
    u8 odd, has_start, has_end, cancelled, moved;
    When start, end, instead;
    char uid[120];
    char rule[200];
    i32 remind;
    i32 length;                 /* minutes, from DURATION; -1: none */
    u8 shifted;                 /* its date is another one in local time */
} Ical;

/* ================= lines ================= */

/* Adds the next line of the file to x->line from n on. Returns the new
 * length, -1 at the end. */
static i16 add_line(Ical *x, u16 n)
{
    int ch = io_getc(x->r);

    if (ch < 0)
        return -1;
    for (; ch >= 0 && ch != '\n'; ch = io_getc(x->r)) {
        if (ch == '\r' || ch == 0)
            continue;
        if (n < LINE_BYTES - 1)
            x->line[n++] = (char)ch;
        else
            x->cut = 1;
    }
    x->line[n] = 0;
    return (i16)n;
}

/* Reads a property with its continuation lines: the name stays in x->line,
 * params and value point behind it. Returns 0 at the end. */
static int next_prop(Ical *x)
{
    i16 n, more;
    int ch, quoted = 0;
    char *s;

    x->cut = 0;
    n = add_line(x, 0);
    if (n < 0)
        return 0;
    while ((ch = io_peek(x->r)) == ' ' || ch == '\t') {
        (void)io_getc(x->r);
        more = add_line(x, (u16)n);
        if (more < 0)
            break;
        n = more;
    }
    x->params = x->value = x->line + n;
    for (s = x->line; *s; s++) {
        if (*s == '"')
            quoted = !quoted;
        else if (*s == ';' && !quoted && *x->params == 0) {
            *s = 0;
            x->params = s + 1;
        } else if (*s == ':' && !quoted) {
            *s = 0;
            x->value = s + 1;
            break;
        }
    }
    return 1;
}

static int is(const char *s, const char *name)
{
    /* Most differ in the first letter. */
    return ((u8)(*s ^ *name) & 0xDF) == 0 && gus_stricmp(s, name) == 0;
}

/* Value of a parameter, without quotes. */
static void param(const Ical *x, const char *name, char *buf, u16 size)
{
    const char *s = x->params;
    u16 k = (u16)strlen(name), n = 0;
    int quoted = 0;

    while (*s && !(gus_strnicmp(s, name, k) == 0 && s[k] == '=')) {
        for (; *s && (quoted || *s != ';'); s++)
            quoted ^= *s == '"';
        if (*s)
            s++;
    }
    if (*s)
        for (s += k + 1; *s && (quoted || *s != ';'); s++) {
            if (*s == '"')
                quoted = !quoted;
            else if (n + 1U < size)
                buf[n++] = *s;
        }
    buf[n] = 0;
}

/* UTF-8 to Latin-1 in place. Bytes that are no UTF-8 are taken for Latin-1;
 * what Latin-1 lacks becomes '?', but for quotes and dashes. */
void cl_from_utf8(char *s)
{
    u8 *p = (u8 *)s, *q = p;
    int more, i;

    while (*p) {
        more = *p >= 0xF0 ? 3 : *p >= 0xE0 ? 2 : *p >= 0xC2 ? 1 : 0;
        for (i = 1; i <= more; i++)
            if ((p[i] & 0xC0) != 0x80)
                break;
        if (more == 0 || i <= more) {
            *q++ = *p++;
            continue;
        }
        if (more == 1 && *p <= 0xC3)
            *q = (u8)(*p << 6 | (p[1] & 0x3F));
        else if (more == 2 && *p == 0xE2 && p[1] == 0x80)
            *q = (u8)(p[2] <= 0x95 ? '-' : p[2] <= 0x9B ? '\''
                      : p[2] <= 0x9F ? '"' : '?');
        else
            *q = '?';
        q++;
        p += more + 1;
    }
    *q = 0;
}

/* The value as text, into x->val. */
static const char *text_value(Ical *x)
{
    const char *s = x->value;
    char *q = x->val, *end = q + VALUE;

    for (; *s && q < end; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            *q++ = (char)(*s == 'n' || *s == 'N' ? '\n' : *s);
        } else {
            *q++ = *s;
        }
    }
    *q = 0;
    cl_from_utf8(x->val);
    return x->val;
}

/* Adds a line to the notes, as much as fits. */
static void add_note(Ical *x, const char *label, const char *s)
{
    u16 n = (u16)strlen(x->note);

    if (*s == 0)
        return;
    if (n + strlen(label) + strlen(s) + 4 > VALUE)
        x->odd = 1;
    if (n > 0)
        gus_strlcat(x->note, "\n", VALUE + 1);
    if (*label) {
        gus_strlcat(x->note, label, VALUE + 1);
        gus_strlcat(x->note, ": ", VALUE + 1);
    }
    gus_strlcat(x->note, s, VALUE + 1);
}

/* ================= times ================= */

/* Puts minutes that are too many or below 0 into the day. */
static void carry_min(i32 *day, i32 *min)
{
    while (*min < 0) {
        *min += 1440;
        --*day;
    }
    while (*min >= 1440) {
        *min -= 1440;
        ++*day;
    }
}

/* Offset of a zone at a time of its own clock, in seconds. */
static i32 zone_offset(const Zone *z, i32 day, int min)
{
    const Change *c;
    i32 best = 0, offset = 0, at, d;
    GusRepIt it;
    int i, rc, found = 0;

    for (i = 0; i < (int)z->n; i++) {
        c = &z->c[i];
        if (!found && i == 0)
            offset = c->offset;         /* before all changes */
        at = GUS_DAY_NONE;
        if (c->rep.freq == GUS_REP_NONE) {
            at = c->day;
        } else {
            /* The last one of these that is not later. */
            gus_rep_begin(&it, &c->rep, c->day, day - 800);
            while ((rc = gus_rep_next(&it, &d)) != 0)
                if (rc > 0) {
                    if (d > day || (d == day && c->min > min))
                        break;
                    at = d;
                }
        }
        if (at == GUS_DAY_NONE || at > day || (at == day && c->min > min))
            continue;
        if (!found || at >= best) {
            best = at;
            offset = c->offset;
            found = 1;
        }
    }
    return offset;
}

/* From UTC to local time. */
static void to_local(When *w)
{
    i32 min = w->min;

    if (w->day < 0 || w->day > 49000L)
        return;                         /* beyond what the system knows */
    min += os_tz_offset((u32)w->day * 86400UL + (u32)w->min * 60U) / 60;
    carry_min(&w->day, &min);
    w->min = (i16)min;
}

/* Reads 20261229 or 20261229T090000 with an optional Z. */
static int read_when(const char *s, When *w, int *utc)
{
    int n = gus_date_read(s, &w->day);

    *utc = 0;
    w->min = -1;
    if (n == 0)
        return 0;
    s += n;
    if (*s != 'T' && *s != 't')
        return 1;
    for (n = 1; n <= 4; n++)
        if (!gus_isdigit((u8)s[n]))
            return 0;
    w->min = (i16)(((s[1] - '0') * 10 + s[2] - '0') * 60 +
                   (s[3] - '0') * 10 + s[4] - '0');
    for (s += 5; gus_isdigit((u8)*s); s++)
        ;
    *utc = *s == 'Z' || *s == 'z';
    return w->min < 1440;
}

/* A time of the property read last, as local time. */
static int local_when(Ical *x, const char *s, When *w)
{
    char zone[48];
    int utc, i;
    i32 min, day;

    if (!read_when(s, w, &utc))
        return 0;
    day = w->day;
    if (w->min < 0)
        return 1;
    if (!utc) {
        param(x, "TZID", zone, sizeof zone);
        for (i = 0; i < x->nzones && !is(zone, x->zone[i].name); i++)
            ;
        if (zone[0] == 0 || i == x->nzones)
            return 1;
        min = w->min - zone_offset(&x->zone[i], w->day, w->min) / 60;
        carry_min(&w->day, &min);
        w->min = (i16)min;
    }
    to_local(w);
    if (w->day != day)
        x->shifted = 1;
    return 1;
}

/* A duration such as -P1DT2H30M in minutes. */
static int read_duration(const char *s, i32 *min)
{
    i32 n, sum = 0;
    int k, minus = *s == '-', time = 0;

    if (*s == '-' || *s == '+')
        s++;
    if (*s != 'P' && *s != 'p')
        return 0;
    for (s++; *s; s++) {
        if (*s == 'T' || *s == 't') {
            time = 1;
            continue;
        }
        k = gus_atoi(s, &n);
        if (k == 0 || n > 100000L)
            return 0;
        s += k;
        switch (gus_toupper((u8)*s)) {
        case 'W':
            sum += n * 10080;
            break;
        case 'D':
            sum += n * 1440;
            break;
        case 'H':
            sum += n * 60;
            break;
        case 'M':
            sum += time ? n : 0;
            break;
        case 'S':
            break;
        default:
            return 0;
        }
    }
    *min = minus ? -sum : sum;
    return 1;
}

/* ================= time zones ================= */

/* +0130 or -080000 in seconds. */
static i32 read_offset(const char *s)
{
    i32 v = 0;
    int minus = *s == '-', n;

    if (*s == '-' || *s == '+')
        s++;
    for (n = 0; gus_isdigit((u8)s[n]); n++)
        v = v * 10 + (s[n] - '0');
    if (n == 6)
        v /= 100;
    v = v / 100 * 3600 + v % 100 * 60;
    return minus ? -v : v;
}

/* Reads a VTIMEZONE up to its end. */
static void read_zone(Ical *x)
{
    Zone *z = x->nzones < ZONES ? &x->zone[x->nzones] : NULL;
    Change *c = NULL;
    When w;
    int utc;

    if (z != NULL)
        memset(z, 0, sizeof *z);
    while (next_prop(x) && !(is(x->line, "END") && is(x->value, "VTIMEZONE"))) {
        if (z == NULL)
            continue;
        if (is(x->line, "TZID")) {
            gus_strlcpy(z->name, x->value, sizeof z->name);
        } else if (is(x->line, "BEGIN")) {
            /* Of a zone with a long history the last part counts. */
            if (z->n == CHANGES) {
                memmove(z->c, z->c + 1, (CHANGES - 1) * sizeof z->c[0]);
                z->n--;
            }
            c = &z->c[z->n++];
            memset(c, 0, sizeof *c);
        } else if (c != NULL && is(x->line, "DTSTART")) {
            if (read_when(x->value, &w, &utc)) {
                c->day = w.day;
                c->min = GUS_MAX(w.min, 0);
            }
        } else if (c != NULL && is(x->line, "TZOFFSETTO")) {
            c->offset = read_offset(x->value);
        } else if (c != NULL && is(x->line, "RRULE")) {
            (void)gus_rep_parse(x->value, &c->rep);
        }
    }
    if (z != NULL && z->n > 0)
        x->nzones++;
}

/* ================= an event ================= */

/* Dates left out, in local time. */
static void take_skips(Ical *x)
{
    char *s = x->value;
    char buf[12];
    When w;
    u16 n;

    while (*s) {
        if (local_when(x, s, &w)) {
            n = (u16)strlen(x->skip);
            if (n + 12U < VALUE) {
                gus_date_text(buf, w.day);
                if (n > 0)
                    x->skip[n++] = ',';
                gus_strlcpy(x->skip + n, buf, 12);
            }
        }
        while (*s && *s != ',')
            s++;
        if (*s)
            s++;
    }
}

/* The mail address or name of a person. */
static void take_person(Ical *x, const char *label)
{
    char name[60];
    const char *s = x->value;

    param(x, "CN", name, sizeof name);
    cl_from_utf8(name);
    if (gus_strnicmp(s, "mailto:", 7) == 0)
        s += 7;
    if (name[0] && !is(name, s))
        gus_fmt(x->val, 200, "%s <%s>", name, s);
    else
        gus_strlcpy(x->val, s, 200);
    add_note(x, label, x->val);
}

static void take_alarm(Ical *x)
{
    char rel[8], kind[12];
    i32 min;

    param(x, "RELATED", rel, sizeof rel);
    param(x, "VALUE", kind, sizeof kind);
    if (x->remind != CL_SILENT)
        return;                         /* the first one counts */
    if (is(rel, "END") || is(kind, "DATE-TIME") ||
        !read_duration(x->value, &min))
        x->odd = 1;
    else
        x->remind = -min;
}

static int put(Ical *x, int f, const char *s)
{
    return rec_draft_set(x->draft, x->c->map.f[f], s);
}

/* A line of an event. */
static int take_prop(Ical *x)
{
    static const char *const ignored[] = {
        "DTSTAMP", "CREATED", "LAST-MODIFIED", "SEQUENCE", "TRANSP",
        "PRIORITY", "COMMENT", "CATEGORIES", "GEO", "RESOURCES", "RDATE"
    };
    const char *name = x->line;
    char label[24];
    u16 i;

    if (is(name, "DTSTART")) {
        x->has_start = (u8)local_when(x, x->value, &x->start);
    } else if (is(name, "DTEND")) {
        x->has_end = (u8)local_when(x, x->value, &x->end);
    } else if (is(name, "DURATION")) {
        if (!read_duration(x->value, &x->length) || x->length < 0)
            x->length = -1;
    } else if (is(name, "RECURRENCE-ID")) {
        x->moved = (u8)local_when(x, x->value, &x->instead);
    } else if (is(name, "EXDATE")) {
        take_skips(x);
    } else if (is(name, "RRULE")) {
        if (x->rule[0])
            x->odd = 1;
        else if (gus_strlcpy(x->rule, x->value, sizeof x->rule) >=
                 sizeof x->rule)
            x->rule[0] = 0, x->odd = 1;
    } else if (is(name, "UID")) {
        gus_strlcpy(x->uid, x->value, sizeof x->uid);
    } else if (is(name, "SUMMARY")) {
        (void)text_value(x);
        x->val[TEXT_CUT] = 0;
        return put(x, CF_TITLE, x->val);
    } else if (is(name, "LOCATION")) {
        (void)text_value(x);
        x->val[TEXT_CUT] = 0;
        return put(x, CF_PLACE, x->val);
    } else if (is(name, "DESCRIPTION")) {
        add_note(x, "", text_value(x));
    } else if (is(name, "URL")) {
        add_note(x, "URL", x->value);
    } else if (is(name, "CLASS")) {
        return put(x, CF_PRIVATE, is(x->value, "PUBLIC") ? "" : "1");
    } else if (is(name, "STATUS")) {
        x->cancelled = (u8)is(x->value, "CANCELLED");
    } else if (is(name, "ORGANIZER") || is(name, "ATTENDEE")) {
        gus_strlcpy(label, tui_str(*name == 'O' || *name == 'o'
                                   ? STR_CL_ORGANIZER : STR_CL_ATTENDEE),
                    sizeof label);
        take_person(x, label);
    }
    for (i = 0; i < GUS_COUNT(ignored); i++)
        if (is(name, ignored[i]) && i == GUS_COUNT(ignored) - 1)
            x->odd = 1;                 /* dates added one by one */
    return GE_OK;
}

/* The rule in the form Cal keeps, with its last day in local time. */
static void put_rule(Ical *x)
{
    const char *until = gus_strstr(x->rule, "UNTIL=", 1);
    GusRep r;
    When w;
    int utc, i;

    if (gus_rep_parse(x->rule, &r) != GE_OK) {
        x->odd = 1;                     /* the text stays as it is */
        return;
    }
    if (until != NULL && read_when(until + 6, &w, &utc)) {
        if (utc)
            to_local(&w);
        r.until = w.day;
        if (w.min >= 0 && x->start.min > w.min)
            r.until--;
    }
    if (x->shifted)
        for (i = 0; i < 7; i++)
            if (r.days[i] != 0)
                x->odd = 1;             /* weekdays of another zone */
    (void)gus_rep_text(&r, x->rule, sizeof x->rule);
}

static void event_times(const Ical *x, ClEvent *e)
{
    i32 min;

    memset(e, 0, sizeof *e);
    e->day = e->last = x->start.day;
    e->from = e->to = x->start.min;
    if (e->from < 0) {
        e->to = 1440;
        /* The day after the last one is given. */
        if (x->has_end)
            e->last = GUS_MAX(x->end.day - 1, e->day);
        else if (x->length >= 1440)
            e->last = e->day + x->length / 1440 - 1;
        return;
    }
    if (x->has_end && x->end.min >= 0) {
        e->last = x->end.day;
        e->to = x->end.min;
    } else if (x->length > 0) {
        min = x->start.min + x->length;
        e->last += min / 1440;
        e->to = (i16)(min % 1440);
    }
    if (e->last < e->day || (e->last == e->day && e->to < e->from)) {
        e->last = e->day;
        e->to = e->from;
    }
}

/* ================= events there are ================= */

#define HASHES 512U

static u16 uid_hash(const char *uid)
{
    u16 h = 0;

    for (; *uid; uid++)
        h = (u16)((h << 5) - h + (u8)*uid);
    return (u16)((h ^ h >> 9) & (HASHES - 1));
}

/* Notes the UID of a record that was added. */
static void uid_put(Ical *x, RecNo no)
{
    char uid[120];
    u16 *at, i;

    /* The number may be that of a record deleted since. */
    if (no < x->top && x->known[no >> 3] >> (no & 7) & 1)
        for (i = 0; i < HASHES; i++) {
            for (at = &x->hash[i]; *at != 0 && *at != no + 1U;
                 at = &x->next[*at - 1])
                ;
            if (*at != 0)
                *at = x->next[no];
        }
    cl_uid(x->c, no, uid, sizeof uid);
    at = &x->hash[uid_hash(uid)];
    x->next[no] = *at;
    *at = (u16)(no + 1);
    x->known[no >> 3] |= (u8)(1 << (no & 7));
    x->top = (u16)GUS_MAX(x->top, no + 1U);
}

/* The event with a UID; with moved the one that takes the place of a date of
 * it. */
static RecNo look_up(const Ical *x, const char *uid, int moved, i32 instead)
{
    const RecSet *s = x->c->set;
    const u8 *f = x->c->map.f;
    char other[120];
    u16 i;
    RecNo no;
    i32 day;
    int is_part;

    for (i = x->hash[uid_hash(uid)]; i != 0; i = x->next[no]) {
        no = (RecNo)(i - 1);
        if (rec_id(s, no) == 0)
            continue;
        is_part = rec_get_num(s, no, f[CF_INSTEAD], &day);
        if (is_part != moved || (moved && day != instead))
            continue;
        cl_uid(x->c, no, other, sizeof other);
        if (strcmp(uid, other) == 0)
            return no;
    }
    return REC_NONE;
}

/* Ties changed dates to their series and leaves these dates out of it. */
static int tie(Ical *x)
{
    ClCal *c = x->c;
    const u8 *f = c->map.f;
    RecNo no, series;
    char uid[120];
    i32 day, v;
    int rc = GE_OK;

    for (no = REC_NONE; rc == GE_OK &&
         (no = rec_next(c->set, no)) != REC_NONE; ) {
        if (!rec_get_num(c->set, no, f[CF_INSTEAD], &day))
            continue;
        /* One may be tied already, but its series was read again without its
         * exceptions. */
        series = rec_get_num(c->set, no, f[CF_SERIES], &v)
            ? rec_find(c->set, (u32)v) : (RecNo)REC_NONE;
        if (series == REC_NONE) {
            cl_uid(c, no, uid, sizeof uid);
            series = look_up(x, uid, 0, 0);
            if (series == REC_NONE)
                continue;
            rc = rec_set_num(c->doc, rec_id(c->set, no), f[CF_SERIES],
                             (i32)rec_id(c->set, series), DOC_JOIN);
        }
        if (rc == GE_OK)
            rc = cl_skip_add(c, rec_id(c->set, series), day, DOC_JOIN);
    }
    return rc;
}

/* ================= reading ================= */

static void event_begin(Ical *x)
{
    x->odd = x->has_start = x->has_end = x->cancelled = x->moved = 0;
    x->shifted = 0;
    x->uid[0] = x->rule[0] = x->note[0] = x->skip[0] = 0;
    x->remind = CL_SILENT;
    x->length = -1;
}

/* The values of the event into the draft. */
static int fill(Ical *x)
{
    char buf[16];
    ClEvent e;
    int rc;

    event_times(x, &e);
    if (x->rule[0])
        put_rule(x);
    rc = cl_put_times(x->draft, &x->c->map, &e);
    if (rc == GE_OK)
        rc = put(x, CF_REPEAT, x->moved ? "" : x->rule);
    if (rc == GE_OK)
        rc = put(x, CF_SKIP, x->skip);
    if (rc == GE_OK)
        rc = put(x, CF_UID, x->uid);
    if (rc == GE_OK)
        rc = put(x, CF_NOTE, x->note);
    buf[0] = 0;
    if (x->remind != CL_SILENT)
        gus_itoa(x->remind, buf);
    if (rc == GE_OK)
        rc = put(x, CF_REMIND, buf);
    buf[0] = 0;
    if (x->moved)
        gus_date_text(buf, x->instead.day);
    return rc == GE_OK ? put(x, CF_INSTEAD, buf) : rc;
}

/* The draft becomes one of a record that is there, which keeps its id, the
 * series it belongs to, and fields that Cal does not know. */
static int replace(Ical *x, RecNo no)
{
    const u8 *f = x->c->map.f;
    RecDraft *r;
    int i, rc = rec_draft_new(&r, x->c->set, no);

    if (rc != GE_OK)
        return rc;
    for (i = 0; i < CF_COUNT && rc == GE_OK; i++)
        if (i != CF_SERIES) {
            (void)rec_draft_get(x->draft, f[i], x->val, VALUE + 1);
            rc = rec_draft_set(r, f[i], x->val);
        }
    rec_draft_free(x->draft);
    x->draft = r;
    return rc;
}

/* Adds the draft, or puts it in the place of the event with its UID. */
static int commit(Ical *x, int flags)
{
    ClCal *c = x->c;
    RecNo no = x->uid[0] ? look_up(x, x->uid, x->moved, x->instead.day)
        : (RecNo)REC_NONE;
    u32 id;
    int rc;

    if (x->cancelled && no != REC_NONE)
        rc = rec_delete(c->doc, rec_id(c->set, no), flags);
    else
        rc = GE_OK;
    if (x->cancelled) {
        /* A cancelled date of a series is one that is left out. */
        no = x->moved ? look_up(x, x->uid, 0, 0) : (RecNo)REC_NONE;
        if (rc == GE_OK && no != REC_NONE)
            rc = cl_skip_add(c, rec_id(c->set, no), x->instead.day, flags);
        return rc;
    }
    if (no != REC_NONE) {
        rc = replace(x, no);
    }
    if (rc == GE_OK)
        rc = rec_draft_commit(c->doc, x->draft, flags, &id);
    if (rc != GE_OK)
        return rc;
    if (no != REC_NONE)
        x->res->changed++;
    else
        x->res->added++;
    x->res->odd = (u16)(x->res->odd + x->odd);
    if (no == REC_NONE)
        uid_put(x, rec_find(c->set, id));
    return GE_OK;
}

/* Reads a VEVENT up to its end, and adds it. */
static int read_event(Ical *x, int flags)
{
    char kind[16];
    int rc = rec_draft_new(&x->draft, x->c->set, REC_NONE);

    event_begin(x);
    kind[0] = 0;
    while (rc == GE_OK && next_prop(x)) {
        if (is(x->line, "BEGIN")) {
            gus_strlcpy(kind, x->value, sizeof kind);
        } else if (is(x->line, "END")) {
            if (is(x->value, "VEVENT"))
                break;
            kind[0] = 0;
        } else if (kind[0] == 0) {
            rc = take_prop(x);
            x->odd |= x->cut;
        } else if (is(kind, "VALARM") && is(x->line, "TRIGGER")) {
            take_alarm(x);
        }
    }
    if (rc == GE_OK && x->has_start) {
        rc = fill(x);
        if (rc == GE_OK)
            rc = commit(x, flags);
    }
    rec_draft_free(x->draft);
    x->draft = NULL;
    return rc;
}

int cl_ical_read(ClCal *c, IoRd *r, ClImport *res, RecStepFn step, void *ctx)
{
    Ical *x = (Ical *)mem_pcalloc(sizeof *x);
    RecNo no;
    int rc = GE_NOMEM, found = 0, flags = 0;
    u32 was;

    if (x == NULL)
        return rc;
    x->c = c;
    x->r = r;
    x->res = res;
    x->line = (char *)mem_palloc(LINE_BYTES);
    x->val = (char *)mem_palloc(VALUE + 1);
    x->note = (char *)mem_palloc(VALUE + 1);
    x->skip = (char *)mem_palloc(VALUE + 1);
    x->zone = (Zone *)mem_palloc(ZONES * sizeof(Zone));
    x->hash = (u16 *)mem_pcalloc((u16)(HASHES * sizeof(u16)));
    x->next = (u16 *)mem_pcalloc((u16)(REC_MAX * sizeof(u16)));
    if (x->line != NULL && x->val != NULL && x->note != NULL &&
        x->skip != NULL && x->zone != NULL && x->hash != NULL &&
        x->next != NULL)
        rc = cl_all(c);
    for (no = REC_NONE; rc == GE_OK &&
         (no = rec_next(c->set, no)) != REC_NONE; )
        uid_put(x, no);
    while (rc == GE_OK && next_prop(x)) {
        if (!is(x->line, "BEGIN"))
            continue;
        if (is(x->value, "VCALENDAR")) {
            found = 1;
        } else if (is(x->value, "VTIMEZONE")) {
            read_zone(x);
        } else if (is(x->value, "VEVENT")) {
            found = 1;
            was = c->changes;
            rc = read_event(x, flags);
            if (c->changes != was)
                flags = DOC_JOIN;
            if (rc == GE_OK && step != NULL)
                rc = step(ctx, (u16)(res->added + res->changed));
        }
    }
    if (rc == GE_OK)
        rc = io_rd_err(r);
    if (rc == GE_OK && found)
        rc = tie(x);
    mem_pfree(x->line);
    mem_pfree(x->val);
    mem_pfree(x->note);
    mem_pfree(x->skip);
    mem_pfree(x->zone);
    mem_pfree(x->hash);
    mem_pfree(x->next);
    mem_pfree(x);
    return rc == GE_OK && !found ? GE_FORMAT : rc;
}
