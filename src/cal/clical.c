/* clical.c -- reading iCalendar files (RFC 5545).
 *
 * An event keeps the zone its start has: from the zone database if it knows the
 * name, or else made of what the file says about it. A single event in UTC is
 * put into the user's local time, for nobody means UTC. The other times of an
 * event are put into its zone at its end, when all is known. An event replaces
 * the one there is with its UID, unless it is an older version of it. Changed
 * dates of a series may come before the series itself: they are tied to it at
 * the end. What Cal has no field for (a web page) goes to the notes. A file with
 * METHOD:REPLY changes nothing but what the attendees have answered. */
#include "cal_int.h"
#include "gusres.h"
#include <string.h>

#define VALUE REC_TEXT_MAX      /* longest value read */
#define LINE_BYTES (VALUE + 128U)
#define TEXT_CUT 120            /* titles and places, as the dialog has them */
#define ZONES 12
#define Z_NONE (-1)             /* When.z: the clock on the wall */
#define Z_UTC (-2)
#define CHANGES 8               /* of a zone */
#define HASHES 2048U
#define NEXT_BITS 9             /* numbers in a block of Ical.next */
#define NEXT (1U << NEXT_BITS)

typedef struct Change {         /* from when on a zone has an offset */
    i32 day;
    i16 min;
    i32 offset;                 /* seconds east of UTC */
    u8 summer;
    GusRep rep;
} Change;

typedef struct Zone {
    char name[48];
    char text[CL_ZONE_MAX];     /* as events keep it; "": it cannot be said */
    u8 asked;                   /* text is what it is */
    u8 n;
    Change c[CHANGES];
} Zone;

typedef struct When {
    i32 day;
    i16 min;                    /* -1: a date */
    i8 z;                       /* number of a Zone, or Z_ */
} When;

typedef struct Ical {
    ClCal *c;
    IoRd *r;
    ClImport *res;
    RecDraft *draft;
    RecBulk *bulk;              /* the events added last */
    u32 began;                  /* ClCal.changes at first */
    char *room;                 /* LINE_BYTES: a line put together */
    char *line;                 /* there, or in the buffer of the file */
    char *params, *value;       /* in it */
    char *val;                  /* VALUE + 1: a value, decoded */
    char *note;                 /* the same: the notes so far */
    char *skip;                 /* the same: dates left out, as in the file */
    char *people;               /* the same: who takes part */
    Zone *zone;                 /* ZONES */
    int nzones;
    /* Records by a hash of their UID: the first number + 1 for each value, and
     * by number the next one + 1. */
    u16 *hash;
    u16 *next[(REC_MAX + NEXT - 1) / NEXT];
    u8 known[(REC_MAX + 7) / 8];    /* it is among them */
    u16 top;                    /* they are below this one */
    u8 waits[HASHES / 8];       /* hashes of those in bulk */
    u16 nwaiting;
    u32 first;                  /* id of the first one in bulk */
    u8 parts;                   /* there are changed dates of a series */
    u8 cut;                     /* the line did not fit */
    u8 reply, call_off;         /* METHOD */
    /* the event being read */
    u8 odd, has_start, has_end, cancelled, moved;
    When start, end, instead;
    u8 secret;
    char title[TEXT_CUT + 1], place[TEXT_CUT + 1];
    char uid[120];
    char rule[200];
    i32 remind;
    i32 length;                 /* minutes, from DURATION; -1: none */
    u8 shifted;                 /* its date is another one in local time */
    char tz[CL_ZONE_MAX];       /* its zone, "": none */
    char organizer[120];
    i32 seq;
    char stamp[20];             /* DTSTAMP: 20261229T100000Z, or "" */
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
            x->room[n++] = (char)ch;
        else
            x->cut = 1;
    }
    x->room[n] = 0;
    return (i16)n;
}

/* The first line end in p .. end - 1, NULL if there is none: memchr() in half
 * the time or less. */
static char *line_end(char *p, char *end)
{
#if UINT_MAX > 0xFFFFU
    const u32 *w;
    u32 x;

    for (; ((size_t)p & 3) != 0 && p < end; p++)
        if (*p == '\n')
            return p;
    for (w = (const u32 *)(const void *)p; end - (const char *)w >= 4; w++) {
        x = *w ^ 0x0A0A0A0AUL;
        if (((x - 0x01010101UL) & 0x80808080UL & ~x) != 0)
            break;
    }
    p += (const char *)w - p;
#endif
    return (char *)memchr(p, '\n', (size_t)(end - p));
}

/* Most lines are in the buffer of the file as a whole, and end there: they are
 * not copied. 0: this one is not such. */
static int line_at_once(Ical *x)
{
    IoRd *r = x->r;
    char *p, *end;
    u16 left = (u16)(r->len - r->pos);

    if (r->buf == NULL || left < 2)
        return 0;
    p = (char *)r->buf + r->pos;
    end = line_end(p, p + left - 1);
    if (end == NULL || end[1] == ' ' || end[1] == '\t' ||
        end - p >= (long)LINE_BYTES)
        return 0;
    r->pos = (u16)(r->pos + (end - p) + 1);
    if (end > p && end[-1] == '\r')
        end--;
    *end = 0;
    x->line = p;
    x->params = x->value = end;
    return 1;
}

/* The same with its continuation lines, into x->room. */
static int line_in_parts(Ical *x)
{
    i16 n = add_line(x, 0), more;
    int ch;

    if (n < 0)
        return 0;
    while ((ch = io_peek(x->r)) == ' ' || ch == '\t') {
        (void)io_getc(x->r);
        more = add_line(x, (u16)n);
        if (more < 0)
            break;
        n = more;
    }
    x->line = x->room;
    x->params = x->value = x->line + n;
    return 1;
}

/* Reads a property: the name stays in x->line, params and value point behind
 * it. Returns 0 at the end. */
static int next_prop(Ical *x)
{
    int quoted = 0;
    char *s;

    x->cut = 0;
    if (!line_at_once(x) && !line_in_parts(x))
        return 0;
    for (s = x->line; *s && *s != ':' && *s != ';'; s++)
        ;
    if (*s == ';') {
        *s++ = 0;
        x->params = s;
        for (; *s && (quoted || *s != ':'); s++)
            quoted ^= *s == '"';
    }
    if (*s) {
        *s = 0;
        x->value = s + 1;
    }
    return 1;
}

/* Most differ in the first letter. */
#define is(s, name) (((u8)(*(s) ^ *(name)) & 0xDF) == 0 && same(s, name))

static int same(const char *s, const char *name)
{
    /* The names are letters and '-'. */
    for (; *name; s++, name++)
        if (((u8)(*s ^ *name) & 0xDF) != 0)
            return 0;
    return *s == 0;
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

/* The value as text: where it is if nothing in it is special, or in
 * x->val. */
static const char *text_value(Ical *x)
{
    const char *s = x->value;
    char *q = x->val, *end = q + VALUE;

    for (; (u8)(*s - ' ') < 0x5F && *s != '\\'; s++)
        ;
    if (*s == 0 && s - x->value <= (long)VALUE)
        return x->value;
    s = x->value;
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

/* gus_date_read() for one after the other: many have the month of the one
 * before. */
static int read_date(const char *s, i32 *day)
{
    static char month[7];
    static i32 base;            /* the day before its first */
    u8 a, b;
    int n;

    if (*s == 0)
        return 0;
    if (memcmp(s, month, 6) == 0 && gus_isdigit((u8)s[6]) &&
        gus_isdigit((u8)s[7])) {
        a = (u8)((s[6] - '0') * 10 + s[7] - '0');
        if (a >= 1 && a <= 28) {
            *day = base + a;
            return 8;
        }
    }
    n = gus_date_read(s, day);
    if (n == 8) {
        a = (u8)(s[6] - '0');
        b = (u8)(s[7] - '0');
        memcpy(month, s, 6);
        base = *day - a * 10 - b;
    }
    return n;
}

/* Reads 20261229 or 20261229T090000 with an optional Z. */
static int read_when(const char *s, When *w, int *utc)
{
    int n = read_date(s, &w->day);

    *utc = 0;
    w->min = -1;
    w->z = Z_NONE;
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

/* Makes the text of a zone of what the file says about it: the last change to
 * summer time and the last one back. */
static void own_zone(Zone *z)
{
    const Change *on = NULL, *off = NULL, *c;
    int i;

    for (i = 0; i < (int)z->n; i++) {
        c = &z->c[i];
        if (c->summer)
            on = c;
        else
            off = c;
    }
    if (off == NULL)
        off = on, on = NULL;
    if (on != NULL && on->rep.freq == GUS_REP_NONE)
        on = NULL;                      /* it has none any more */
    if (off == NULL ||
        !cl_zone_compose(z->name, (int)(off->offset / 60),
                         on != NULL ? (int)(on->offset / 60) : 0,
                         on != NULL ? &on->rep : NULL,
                         on != NULL ? (int)on->min : 0, &off->rep,
                         (int)off->min, z->text, sizeof z->text))
        z->text[0] = 0;
}

/* The number of the zone the property read last names, Z_NONE: none, or nobody
 * knows it. */
static int zone_of(Ical *x)
{
    char name[48];
    const char *p;
    Zone *z;
    int i;

    param(x, "TZID", name, sizeof name);
    if (name[0] == 0)
        return Z_NONE;
    for (i = 0; i < x->nzones && !is(name, x->zone[i].name); i++)
        ;
    if (i == x->nzones) {
        if (i == ZONES)
            return Z_NONE;
        x->nzones++;
        memset(&x->zone[i], 0, sizeof x->zone[i]);
        gus_strlcpy(x->zone[i].name, name, sizeof x->zone[i].name);
    }
    z = &x->zone[i];
    if (!z->asked) {
        z->asked = 1;
        /* Some put their own name before it, "/example.org/Europe/Berlin". */
        for (p = z->name; p != NULL; p = strchr(p, '/')) {
            p += *p == '/';
            if (cl_zone_make(p, z->text, sizeof z->text) == GE_OK)
                break;
            z->text[0] = 0;
        }
        if (z->text[0] == 0)
            own_zone(z);
    }
    return z->text[0] || z->n > 0 ? i : Z_NONE;
}

/* A time of the property read last, as it stands there. */
static int own_when(Ical *x, const char *s, When *w)
{
    int utc;

    if (!read_when(s, w, &utc))
        return 0;
    if (w->min >= 0)
        w->z = (i8)(utc ? Z_UTC : zone_of(x));
    return 1;
}

/* Puts a time into zone tz, "": that of the user. */
static void convert(const Ical *x, When *w, const char *tz)
{
    const Zone *z = w->z >= 0 ? &x->zone[w->z] : NULL;
    i32 at = w->day * 1440 + w->min;

    if (w->min < 0 || w->z == Z_NONE ||
        (z != NULL && tz[0] && strcmp(z->text, tz) == 0))
        return;
    if (z != NULL)
        at = z->text[0] ? cl_zone_utc(cl_zone(z->text), at)
            : at - zone_offset(z, w->day, w->min) / 60;
    at = cl_zone_wall(tz[0] ? cl_zone(tz) : cl_zone_here(), at);
    w->day = at / 1440;
    if (w->day * 1440 > at)
        w->day--;
    w->min = (i16)(at - w->day * 1440);
    w->z = Z_NONE;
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
            c->summer = (u8)is(x->value, "DAYLIGHT");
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

/* Dates left out: they are put into the zone of the event at its end. */
static void take_skips(Ical *x)
{
    const u16 n = (u16)strlen(x->skip);

    if (n + strlen(x->value) + 2 > VALUE) {
        x->odd = 1;
        return;
    }
    if (n > 0)
        gus_strlcat(x->skip, ",", VALUE + 1);
    gus_strlcat(x->skip, x->value, VALUE + 1);
}

/* The mail address and name of a person. */
static void read_person(Ical *x, char *buf, u16 size)
{
    char name[60];
    const char *s = x->value;

    param(x, "CN", name, sizeof name);
    cl_from_utf8(name);
    if (gus_strnicmp(s, "mailto:", 7) == 0)
        s += 7;
    if (name[0] && !is(name, s))
        gus_fmt(buf, size, "%s <%s>", name, s);
    else
        gus_strlcpy(buf, s, size);
}

static void take_attendee(Ical *x)
{
    char who[150], state[16];

    param(x, "PARTSTAT", state, sizeof state);
    read_person(x, who, sizeof who);
    if (!cl_person_add(x->people, VALUE + 1, is(state, "ACCEPTED")
                       ? CLP_YES : is(state, "DECLINED") ? CLP_NO
                       : is(state, "TENTATIVE") ? CLP_MAYBE : CLP_ASKED, who))
        x->odd = 1;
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
    const char *name = x->line;

    if (is(name, "DTSTAMP")) {
        if (strlen(x->value) == 16 && x->value[15] == 'Z')
            gus_strlcpy(x->stamp, x->value, sizeof x->stamp);
    } else if (is(name, "DTSTART")) {
        x->has_start = (u8)own_when(x, x->value, &x->start);
    } else if (is(name, "DTEND")) {
        x->has_end = (u8)own_when(x, x->value, &x->end);
    } else if (is(name, "DURATION")) {
        if (!read_duration(x->value, &x->length) || x->length < 0)
            x->length = -1;
    } else if (is(name, "RECURRENCE-ID")) {
        x->moved = (u8)own_when(x, x->value, &x->instead);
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
        gus_strlcpy(x->title, text_value(x), sizeof x->title);
    } else if (is(name, "LOCATION")) {
        gus_strlcpy(x->place, text_value(x), sizeof x->place);
    } else if (is(name, "DESCRIPTION")) {
        add_note(x, "", text_value(x));
    } else if (is(name, "URL")) {
        add_note(x, "URL", x->value);
    } else if (is(name, "CLASS")) {
        x->secret = (u8)!is(x->value, "PUBLIC");
    } else if (is(name, "STATUS")) {
        x->cancelled = (u8)is(x->value, "CANCELLED");
    } else if (is(name, "ORGANIZER")) {
        read_person(x, x->organizer, sizeof x->organizer);
    } else if (is(name, "ATTENDEE")) {
        take_attendee(x);
    } else if (is(name, "SEQUENCE")) {
        (void)gus_atoi(x->value, &x->seq);
    } else if (is(name, "RDATE")) {
        x->odd = 1;                     /* dates added one by one */
    }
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
        if (utc) {
            w.z = Z_UTC;
            convert(x, &w, x->tz);
        }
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

static u16 uid_hash(const char *uid)
{
    u16 h = 0;

    for (; *uid; uid++)
        h = (u16)((h << 5) - h + (u8)*uid);
    return (u16)((h ^ h >> 7) & (HASHES - 1));
}

static u16 *next_of(const Ical *x, RecNo no)
{
    return &x->next[no >> NEXT_BITS][no & (NEXT - 1)];
}

/* Notes a record by its UID. */
static int uid_put(Ical *x, RecNo no)
{
    u16 **block = &x->next[no >> NEXT_BITS];
    char uid[120];
    u16 *at, i;

    if (*block == NULL)
        *block = (u16 *)mem_pcalloc((u16)(NEXT * sizeof(u16)));
    if (*block == NULL)
        return GE_NOMEM;

    /* The number may be that of a record deleted since. */
    if (no < x->top && x->known[no >> 3] >> (no & 7) & 1)
        for (i = 0; i < HASHES; i++) {
            for (at = &x->hash[i]; *at != 0 && *at != no + 1U;
                 at = next_of(x, (RecNo)(*at - 1)))
                ;
            if (*at != 0)
                *at = *next_of(x, no);
        }
    cl_uid(x->c, no, uid, sizeof uid);
    at = &x->hash[uid_hash(uid)];
    *next_of(x, no) = *at;
    *at = (u16)(no + 1);
    x->known[no >> 3] |= (u8)(1 << (no & 7));
    x->top = (u16)GUS_MAX(x->top, no + 1U);
    return GE_OK;
}

/* The events in x->bulk become records. */
static int flush(Ical *x)
{
    int rc = rec_bulk_flush(x->bulk);
    u16 i;

    for (i = 0; i < x->nwaiting && rc == GE_OK; i++)
        rc = uid_put(x, rec_find(x->c->set, x->first + i));
    memset(x->waits, 0, sizeof x->waits);
    x->nwaiting = 0;
    return rc;
}

/* The first change is a new undo step. */
static int joined(const Ical *x)
{
    return x->c->changes != x->began ? DOC_JOIN : 0;
}

/* Adds the draft as a new event. */
static int add_event(Ical *x)
{
    const u16 h = uid_hash(x->uid);
    u32 id;
    int rc = GE_OK;

    if (!rec_bulk_fits(x->bulk, x->draft))
        rc = flush(x);
    if (rc == GE_OK)
        rc = rec_bulk_add(x->bulk, x->draft, joined(x), &id);
    if (rc != GE_OK)
        return rc;
    if (x->nwaiting++ == 0)
        x->first = id;
    x->waits[h >> 3] |= (u8)(1 << (h & 7));
    return GE_OK;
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

    for (i = x->hash[uid_hash(uid)]; i != 0; i = *next_of(x, no)) {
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

    if (!x->parts)
        return rc;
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
    x->shifted = x->secret = 0;
    x->title[0] = x->place[0] = 0;
    x->uid[0] = x->rule[0] = x->note[0] = x->skip[0] = 0;
    x->people[0] = x->organizer[0] = x->tz[0] = 0;
    x->seq = 0;
    x->stamp[0] = 0;
    x->remind = CL_SILENT;
    x->length = -1;
    x->start.z = x->end.z = x->instead.z = Z_NONE;
    x->start.min = -1;
}

/* Which zone the event is kept in, and all its times in that. */
static void settle(Ical *x)
{
    const i8 z = x->start.z;
    const i32 day = x->start.day;
    char other[CL_ZONE_MAX];
    RecNo no;

    if (x->start.min >= 0 && z >= 0)
        gus_strlcpy(x->tz, x->zone[z].text, sizeof x->tz);
    else if (x->start.min >= 0 && z == Z_UTC &&
             (x->rule[0] || !cl_here_known()))
        (void)cl_zone_make("UTC", x->tz, sizeof x->tz);
    convert(x, &x->start, x->tz);
    if (x->has_end)
        convert(x, &x->end, x->tz);
    x->shifted = (u8)(x->tz[0] == 0 && x->start.day != day);
    if (!x->moved || x->instead.z == Z_NONE)
        return;
    /* The date is that of the series, which most files have before it. */
    gus_strlcpy(other, x->tz, sizeof other);
    if (x->uid[0] && (x->nwaiting == 0 || flush(x) == GE_OK)) {
        no = look_up(x, x->uid, 0, 0);
        if (no != REC_NONE &&
            !cl_event_zone(x->c, no, other, sizeof other))
            other[0] = 0;
    }
    convert(x, &x->instead, other);
}

/* The dates left out as Cal keeps them. */
static void settle_skips(Ical *x)
{
    const char *s;
    char *q = x->val;
    When w;
    int utc;

    for (s = x->skip; *s; s += *s == ',') {
        if (read_when(s, &w, &utc) && q - x->val < (long)VALUE - 12) {
            if (utc) {
                w.z = Z_UTC;
                convert(x, &w, x->tz);
            }
            if (q > x->val)
                *q++ = ',';
            gus_date_text(q, w.day);
            q += strlen(q);
        }
        while (*s && *s != ',')
            s++;
    }
    *q = 0;
    gus_strlcpy(x->skip, x->val, VALUE + 1);
}

/* The values of the event into the draft, which is empty: in the order of the
 * fields that is quick. */
static int fill(Ical *x)
{
    static const u8 field[] = {
        CF_REPEAT, CF_SKIP, CF_REMIND, CF_PRIVATE, CF_INSTEAD, CF_TITLE,
        CF_PLACE, CF_UID, CF_NOTE, CF_ZONE, CF_PEOPLE, CF_ORGANIZER, CF_SEQ,
        CF_STAMP
    };
    const char *val[GUS_COUNT(field)];
    char remind[16], instead[16], seq[14];
    ClEvent e;
    int rc;
    u16 i;

    settle(x);
    settle_skips(x);
    remind[0] = instead[0] = seq[0] = 0;
    if (x->seq > 0)
        gus_itoa(x->seq, seq);
    if (x->remind != CL_SILENT)
        gus_itoa(x->remind, remind);
    if (x->moved)
        gus_date_text(instead, x->instead.day);
    event_times(x, &e);
    if (x->rule[0])
        put_rule(x);
    val[0] = x->moved ? "" : x->rule;
    val[1] = x->skip;
    val[2] = remind;
    val[3] = x->secret ? "1" : "";
    val[4] = instead;
    val[5] = x->title;
    val[6] = x->place;
    val[7] = x->uid;
    val[8] = x->note;
    val[9] = x->tz;
    val[10] = x->people;
    val[11] = x->organizer;
    val[12] = seq;
    val[13] = x->people[0] || x->organizer[0] ? x->stamp : "";
    rc = cl_put_times(x->draft, &x->c->map, &e);
    for (i = 0; i < GUS_COUNT(field) && rc == GE_OK; i++)
        if (val[i][0])
            rc = put(x, field[i], val[i]);
    return rc;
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

/* The event with the UID of the one read and all that there is. */
static int find_same(Ical *x, RecNo *no)
{
    const u16 h = uid_hash(x->uid);
    int rc = GE_OK;

    *no = REC_NONE;
    if (x->uid[0] == 0)
        return rc;
    if (x->waits[h >> 3] >> (h & 7) & 1)
        rc = flush(x);
    if (rc == GE_OK && x->hash[h] != 0)
        *no = look_up(x, x->uid, x->moved, x->instead.day);
    return rc;
}

/* An event that does not take place: it goes. A cancelled date of a series is
 * one that is left out. */
static int cancel(Ical *x, RecNo no)
{
    ClCal *c = x->c;
    int rc = GE_OK;

    if (no != REC_NONE)
        rc = rec_delete(c->doc, rec_id(c->set, no), joined(x));
    no = x->moved ? look_up(x, x->uid, 0, 0) : (RecNo)REC_NONE;
    if (rc == GE_OK && no != REC_NONE)
        rc = cl_skip_add(c, rec_id(c->set, no), x->instead.day, joined(x));
    return rc;
}

/* What the attendees of a reply say goes to the event that they are asked to:
 * one date if they answer for that. */
static int answer(Ical *x)
{
    ClCal *c = x->c;
    char *buf = x->skip;
    RecNo no;
    int rc;

    settle(x);
    rc = find_same(x, &no);
    if (rc != GE_OK)
        return rc;
    if (no == REC_NONE && x->moved)
        no = look_up(x, x->uid, 0, 0);
    if (no == REC_NONE) {
        x->res->odd++;
        return GE_OK;
    }
    (void)rec_get(c->set, no, c->map.f[CF_PEOPLE], buf, VALUE + 1);
    if (cl_people_answer(buf, VALUE + 1, x->people) == 0) {
        x->res->odd++;
        return GE_OK;
    }
    rc = rec_set(c->doc, rec_id(c->set, no), c->map.f[CF_PEOPLE], buf,
                 joined(x));
    if (rc == GE_OK)
        x->res->answers++;
    return rc;
}

/* An event of the file against the one there is: 1 if it was sent before it, as
 * an invitation that is found again after the change of it (RFC 5546, 2.1.5). */
static int is_older(const Ical *x, RecNo no)
{
    const RecSet *s = x->c->set;
    const u8 *f = x->c->map.f;
    char had[20];
    i32 seq = 0;

    (void)rec_get_num(s, no, f[CF_SEQ], &seq);
    if (x->seq != seq)
        return x->seq < seq;
    return x->stamp[0] && rec_get(s, no, f[CF_STAMP], had, sizeof had) > 0 &&
           strcmp(x->stamp, had) < 0;
}

/* Adds the draft, or puts it in the place of the event with its UID. */
static int commit(Ical *x)
{
    ClCal *c = x->c;
    RecNo no;
    int rc = find_same(x, &no);

    if (rc != GE_OK)
        return rc;
    if (no != REC_NONE && is_older(x, no)) {
        x->res->older++;
        return GE_OK;
    }
    if (x->cancelled || x->call_off)
        return cancel(x, no);
    x->parts |= x->moved;
    if (no == REC_NONE) {
        rc = add_event(x);
    } else {
        rc = flush(x);
        if (rc == GE_OK)
            rc = replace(x, no);
        if (rc == GE_OK)
            rc = rec_draft_commit(c->doc, x->draft, joined(x), NULL);
    }
    if (rc != GE_OK)
        return rc;
    if (no != REC_NONE)
        x->res->changed++;
    else
        x->res->added++;
    x->res->odd = (u16)(x->res->odd + x->odd);
    return GE_OK;
}

/* Reads a VEVENT up to its end, and adds it. */
static int read_event(Ical *x)
{
    char kind[16];
    int rc = GE_OK;

    rec_draft_clear(x->draft);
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
    if (rc == GE_OK && x->reply)
        return x->uid[0] ? answer(x) : rc;
    if (rc == GE_OK && x->has_start) {
        rc = fill(x);
        if (rc == GE_OK)
            rc = commit(x);
    }
    return rc;
}

static void ical_free(Ical *x)
{
    u16 i;

    mem_pfree(x->room);
    mem_pfree(x->val);
    mem_pfree(x->note);
    mem_pfree(x->skip);
    mem_pfree(x->people);
    mem_pfree(x->zone);
    mem_pfree(x->hash);
    for (i = 0; i < GUS_COUNT(x->next); i++)
        mem_pfree(x->next[i]);
    rec_draft_free(x->draft);
    rec_bulk_free(x->bulk);
    mem_pfree(x);
}

/* Memory for all, and the events there are. */
static int ical_begin(Ical *x)
{
    ClCal *c = x->c;
    RecNo no;
    i32 day;
    int rc = cl_all(c);

    x->began = c->changes;
    x->room = (char *)mem_palloc(LINE_BYTES);
    x->val = (char *)mem_palloc(VALUE + 1);
    x->note = (char *)mem_palloc(VALUE + 1);
    x->skip = (char *)mem_palloc(VALUE + 1);
    x->people = (char *)mem_palloc(VALUE + 1);
    x->zone = (Zone *)mem_palloc(ZONES * sizeof(Zone));
    x->hash = (u16 *)mem_pcalloc((u16)(HASHES * sizeof(u16)));
    if (x->room == NULL || x->val == NULL || x->note == NULL ||
        x->skip == NULL || x->people == NULL || x->zone == NULL ||
        x->hash == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK)
        rc = rec_draft_new(&x->draft, c->set, REC_NONE);
    if (rc == GE_OK)
        rc = rec_bulk_new(&x->bulk, c->doc);
    for (no = REC_NONE; rc == GE_OK &&
         (no = rec_next(c->set, no)) != REC_NONE; ) {
        rc = uid_put(x, no);
        x->parts |= (u8)rec_get_num(c->set, no, c->map.f[CF_INSTEAD], &day);
    }
    return rc;
}

/* The UID of the first event of a file, "" if there is none. */
static void first_uid(IoRd *r, char *uid, u16 size)
{
    char line[130];
    int more = 0, start, event = 0, got = 0;
    i16 n;

    uid[0] = 0;
    for (;;) {
        start = !more;                  /* not the rest of a long line */
        n = io_get_line(r, line, sizeof line, &more);
        if (n < 0 && n != GE_TOOBIG)
            return;
        if (got) {                      /* a long one goes on after a blank */
            if (!start || line[0] == ' ' || line[0] == '\t')
                gus_strlcat(uid, line + start, size);
            else
                return;
        } else if (start && gus_stricmp(line, "BEGIN:VEVENT") == 0) {
            event = 1;
        } else if (start && event && gus_strnicmp(line, "UID:", 4) == 0) {
            gus_strlcpy(uid, line + 4, size);
            got = 1;
        }
    }
}

int cl_ical_home(ClCal *const *cal, int n, IoRd *r)
{
    char uid[120], other[120];
    RecNo no;
    int i;

    first_uid(r, uid, sizeof uid);
    for (i = 0; i < n && uid[0]; i++)
        for (no = REC_NONE; (no = rec_next(cal[i]->set, no)) != REC_NONE; ) {
            cl_uid(cal[i], no, other, sizeof other);
            if (strcmp(uid, other) == 0)
                return i;
        }
    return 0;
}

int cl_ical_read(ClCal *c, IoRd *r, ClImport *res, RecStepFn step, void *ctx)
{
    Ical *x = (Ical *)mem_pcalloc(sizeof *x);
    int rc, found = 0, end;

    if (x == NULL)
        return GE_NOMEM;
    x->c = c;
    x->r = r;
    x->res = res;
    rc = ical_begin(x);
    while (rc == GE_OK && next_prop(x)) {
        if (is(x->line, "METHOD")) {
            x->reply = (u8)is(x->value, "REPLY");
            x->call_off = (u8)is(x->value, "CANCEL");
        }
        if (!is(x->line, "BEGIN"))
            continue;
        if (is(x->value, "VCALENDAR")) {
            found = 1;
        } else if (is(x->value, "VTIMEZONE")) {
            read_zone(x);
        } else if (is(x->value, "VEVENT")) {
            found = 1;
            rc = read_event(x);
            if (rc == GE_OK && step != NULL)
                rc = step(ctx, (u16)(res->added + res->changed));
        }
    }
    if (rc == GE_OK)
        rc = io_rd_err(r);
    if (x->nwaiting > 0) {              /* they count already */
        end = flush(x);
        rc = rc == GE_OK ? end : rc;
    }
    if (rc == GE_OK && found)
        rc = tie(x);
    ical_free(x);
    return rc == GE_OK && !found ? GE_FORMAT : rc;
}
