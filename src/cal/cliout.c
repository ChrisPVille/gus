/* cliout.c -- writing iCalendar files (RFC 5545), and invitations (RFC 5546).
 * Times are written as they stand in the calendar, with the zone of the event;
 * those of an event without one mean local time wherever the file is read. The
 * zones are described at the beginning. */
#include "cal_int.h"
#include "guschar.h"
#include <string.h>

#define FOLD_AT 75              /* bytes of a line */
#define ZONES 24                /* described in a file; events of others are
                                 * written in UTC */

void cl_uid(const ClCal *c, RecNo no, char *buf, u16 size)
{
    RecNo series;
    i32 id;

    if (rec_get(c->set, no, c->map.f[CF_UID], buf, size) > 0)
        return;
    if (rec_get_num(c->set, no, c->map.f[CF_SERIES], &id)) {
        series = rec_find(c->set, (u32)id);
        if (series != REC_NONE) {
            no = series;
            if (rec_get(c->set, no, c->map.f[CF_UID], buf, size) > 0)
                return;
        }
    }
    gus_fmt(buf, size, "%lu-%s@gus", (unsigned long)rec_id(c->set, no),
            os_path_base(doc_path(c->doc)));
}

void cl_new_uid(char *buf, u16 size)
{
    static u16 count;           /* several in one second */
    char host[32];

    if (os_host_name(host, sizeof host) != GE_OK)
        host[0] = 0;
    gus_fmt(buf, size, "%lx-%lx-%x@%s", (unsigned long)os_time(),
            (unsigned long)(os_ticks() & 0xFFFFFFUL), (unsigned)count++,
            host);
}

typedef struct Out {
    IoWr *w;
    u8 *rec;                    /* REC_SIZE_MAX: the record being written */
    u8 invite;                  /* it asks for an answer */
    char (*zone)[CL_ZONE_MAX];  /* ZONES */
    int nzone;
    char tz[CL_ZONE_MAX];       /* of the event being written */
    char tzid[CL_ZONE_MAX];     /* its name; "": in UTC */
    u16 col;                    /* bytes in line */
    char line[FOLD_AT + 1];
} Out;

/* The line goes out; the next one begins with s. */
static void end_with(Out *o, const char *s)
{
    char *p = o->line + o->col;

    p[0] = '\r';
    p[1] = '\n';
    io_write(o->w, o->line, (u16)(o->col + 2));
    for (o->col = 0; *s; s++)
        o->line[o->col++] = *s;
}

/* A byte of UTF-8; lines are folded, but not inside a character. */
static void put_byte(Out *o, int c)
{
    if (o->col >= FOLD_AT - 2 && (c & 0xC0) != 0x80)
        end_with(o, " ");
    o->line[o->col++] = (char)c;
}

/* A character above 127. */
static void put_high(Out *o, u8 c)
{
    u8 b[3];
    const int n = ch_put_utf8(b, c);
    int i;

    for (i = 0; i < n; i++)
        put_byte(o, b[i]);
}

/* n bytes that are characters of their own. */
static void put_run(Out *o, const char *s, u16 n)
{
    u16 k;
    char *p;

    while (n > 0) {
        if (o->col >= FOLD_AT - 2)
            end_with(o, " ");
        k = (u16)(FOLD_AT - 2 - o->col);
        k = GUS_MIN(k, n);
        n = (u16)(n - k);
        p = o->line + o->col;
        o->col = (u16)(o->col + k);
        for (; k > 0; k--)
            *p++ = *s++;
    }
}

static void put_raw(Out *o, const char *s)
{
    put_run(o, s, (u16)strlen(s));
}

/* A text with its special characters escaped. */
static void put_text(Out *o, const char *s)
{
    const char *from;

    for (; *s; s++) {
        for (from = s; (u8)*s >= ' ' && (u8)*s < 0x80 && *s != '\\' &&
             *s != ';' && *s != ','; s++)
            ;
        put_run(o, from, (u16)(s - from));
        if (*s == 0)
            break;
        if (*s == '\n') {
            put_raw(o, "\\n");
            continue;
        }
        if (*s == '\\' || *s == ';' || *s == ',')
            put_byte(o, '\\');
        if ((u8)*s >= 0x80) {
            put_high(o, (u8)*s);
        } else {
            put_byte(o, *s);
        }
    }
}

static void end(Out *o)
{
    end_with(o, "");
}

/* 20261229T090000, or without minutes only the date: at p, which is moved. */
static void put_when(char **p, i32 day, int min)
{
    static char last[12];               /* the date before this */
    static i32 last_day = GUS_DAY_NONE;
    char *q = *p;

    if (min == 1440) {
        day++;
        min = 0;
    }
    if (day != last_day) {
        gus_date_text(last, day);
        memmove(last + 4, last + 5, 2);
        memmove(last + 6, last + 8, 2);
        last_day = strlen(last) == 10 ? day : GUS_DAY_NONE;
    }
    memcpy(q, last, 8);
    q += 8;
    if (min >= 0) {
        *q++ = 'T';
        *q++ = (char)('0' + (u16)min / 600U);
        *q++ = (char)('0' + (u16)min / 60U % 10U);
        *q++ = (char)('0' + (u16)min % 60U / 10U);
        *q++ = (char)('0' + (u16)min % 10U);
        *q++ = '0';
        *q++ = '0';
    }
    *p = q;
}

/* A time in the zone of the event. */
static void put_zoned(Out *o, const char *name, i32 day, int min)
{
    char buf[24], *p = buf;
    i16 m = (i16)min;

    put_raw(o, name);
    if (o->tzid[0]) {
        const char *quote = strpbrk(o->tzid, ":;,") != NULL ? "\"" : "";

        put_raw(o, ";TZID=");
        put_raw(o, quote);
        put_raw(o, o->tzid);
        put_raw(o, quote);
        put_raw(o, ":");
    } else {
        cl_shift(&day, &m, cl_zone(o->tz), cl_zone("UTC UTC0"));
        put_raw(o, ":");
    }
    put_when(&p, day, m);
    if (o->tzid[0] == 0)
        *p++ = 'Z';
    *p = 0;
    put_raw(o, buf);
    end(o);
}

/* A line begins, and it is short: it goes to the file as it is. */
static void put_time(Out *o, const char *name, i32 day, int min)
{
    char *p = o->line;

    if (min >= 0 && o->tz[0]) {
        put_zoned(o, name, day, min);
        return;
    }
    while (*name)
        *p++ = *name++;
    for (name = min < 0 ? ";VALUE=DATE:" : ":"; *name; )
        *p++ = *name++;
    put_when(&p, day, min);
    o->col = (u16)(p - o->line);
    end(o);
}

/* A plain text of a field, as it is stored: 0 if it has something special. */
static int put_stored(Out *o, const u8 *p, u16 n)
{
    u16 i;

    for (i = 0; i < n; i++)
        if ((u8)(p[i] - ' ') >= 0x5F || p[i] == '\\' || p[i] == ';' ||
            p[i] == ',')
            return 0;
    put_run(o, (const char *)p, n);
    return 1;
}

/* The fields of a record. */
typedef struct Cols {
    const u8 *p[CF_COUNT];
    u16 n[CF_COUNT];
} Cols;

static void split(const ClMap *m, const u8 *p, u16 len, Cols *k)
{
    const u8 *end = p + len, *q;
    int col;
    u8 f;

    memset(k->n, 0, sizeof k->n);
    for (col = 0; p < end && col < REC_FIELDS; col++, p++) {
        for (q = p; p < end && *p != '\t'; p++)
            ;
        f = m->at[col];
        if (f < CF_COUNT) {
            k->p[f] = q;
            k->n[f] = (u16)(p - q);
        }
    }
}

/* A field as text, if it has one. */
static void put_field(Out *o, const char *name, const ClCal *c, RecNo no,
                      const Cols *k, int f, char *buf)
{
    if (k->n[f] == 0)
        return;
    put_raw(o, name);
    if (!put_stored(o, k->p[f], k->n[f])) {
        (void)rec_get(c->set, no, c->map.f[f], buf, REC_TEXT_MAX + 1);
        put_text(o, buf);
    }
    end(o);
}

/* 1 if an event takes the place of this date of the series. */
static int replaced(const ClCal *c, u32 series, i32 day)
{
    RecNo no = REC_NONE;
    i32 v;

    while ((no = cl_next_part(c, no)) != REC_NONE)
        if (rec_get_num(c->set, no, c->map.f[CF_SERIES], &v) &&
            (u32)v == series &&
            rec_get_num(c->set, no, c->map.f[CF_INSTEAD], &v) && v == day)
            return 1;
    return 0;
}

static void put_skips(Out *o, const ClCal *c, RecNo no, int from, char *buf)
{
    const char *s;
    i32 day;

    (void)rec_get(c->set, no, c->map.f[CF_SKIP], buf, REC_TEXT_MAX + 1);
    for (s = buf; strlen(s) >= 10; s += 10 + (s[10] != 0))
        if (gus_date_read(s, &day) == 10 &&
            !replaced(c, rec_id(c->set, no), day))
            put_time(o, "EXDATE", day, from);
}

static void put_alarm(Out *o, i32 min)
{
    char buf[40];

    io_puts(o->w, "BEGIN:VALARM\r\nACTION:DISPLAY\r\n"
            "DESCRIPTION:Reminder\r\n");
    put_raw(o, min > 0 ? "TRIGGER:-PT" : "TRIGGER:PT");
    gus_itoa(min < 0 ? -min : min, buf);
    put_raw(o, buf);
    put_raw(o, "M");
    end(o);
    io_puts(o->w, "END:VALARM\r\n");
}

/* ---- people ---- */

/* "ATTENDEE;CN="Ada";PARTSTAT=ACCEPTED:mailto:ada@example.org" */
static void put_person(Out *o, const char *what, const char *who, int state)
{
    char name[80], mail[100], *p;

    cl_person_split(who, name, sizeof name, mail, sizeof mail);
    put_raw(o, what);
    if (name[0]) {
        for (p = name; *p; p++)         /* a parameter cannot have it */
            if (*p == '"')
                *p = '\'';
        put_raw(o, ";CN=\"");
        for (p = name; *p; p++) {
            if ((u8)*p >= 0x80) {
                put_high(o, (u8)*p);
            } else {
                put_byte(o, *p);
            }
        }
        put_raw(o, "\"");
    }
    if (state) {
        put_raw(o, state == CLP_YES ? ";PARTSTAT=ACCEPTED"
                : state == CLP_NO ? ";PARTSTAT=DECLINED"
                : state == CLP_MAYBE ? ";PARTSTAT=TENTATIVE"
                : ";PARTSTAT=NEEDS-ACTION");
        if (o->invite)
            put_raw(o, ";RSVP=TRUE");
    }
    /* Somebody without an address: the value has to be a URI all the same. */
    put_raw(o, mail[0] ? ":mailto:" : ":invalid:nomail");
    put_raw(o, mail);
    end(o);
}

static void put_people(Out *o, const ClCal *c, RecNo no, char *buf)
{
    char who[160];
    int i, state;
    i32 seq;

    if (rec_get_num(c->set, no, c->map.f[CF_SEQ], &seq) && seq > 0) {
        put_raw(o, "SEQUENCE:");
        gus_itoa(seq, who);
        put_raw(o, who);
        end(o);
    }
    if (rec_get(c->set, no, c->map.f[CF_ORGANIZER], who, sizeof who) > 0)
        put_person(o, "ORGANIZER", who, 0);
    if (rec_get(c->set, no, c->map.f[CF_PEOPLE], buf, REC_TEXT_MAX + 1) > 0)
        for (i = 0; cl_person(buf, i, &state, who, sizeof who); i++)
            put_person(o, "ATTENDEE", who, state);
}

/* ---- zones ---- */

static void put_offset(Out *o, const char *name, int min)
{
    char buf[12];
    const int a = min < 0 ? -min : min;

    put_raw(o, name);
    gus_fmt(buf, sizeof buf, "%c%02d%02d", min < 0 ? '-' : '+', a / 60,
            a % 60);
    put_raw(o, buf);
    end(o);
}

static void put_zone(Out *o, const char *text)
{
    char name[CL_ZONE_MAX], when[24], *p;
    ClZonePart part;
    int i;

    io_puts(o->w, "BEGIN:VTIMEZONE\r\n");
    cl_zone_name(text, name, sizeof name);
    put_raw(o, "TZID:");
    put_raw(o, name);
    end(o);
    for (i = 0; cl_zone_part(text, i, &part); i++) {
        put_raw(o, part.summer ? "BEGIN:DAYLIGHT" : "BEGIN:STANDARD");
        end(o);
        p = when;
        put_when(&p, part.day, part.min);
        *p = 0;
        put_raw(o, "DTSTART:");
        put_raw(o, when);
        end(o);
        put_offset(o, "TZOFFSETFROM:", part.from);
        put_offset(o, "TZOFFSETTO:", part.to);
        if (part.rule[0]) {
            put_raw(o, "RRULE:FREQ=YEARLY;");
            put_raw(o, part.rule);
            end(o);
        }
        put_raw(o, part.summer ? "END:DAYLIGHT" : "END:STANDARD");
        end(o);
    }
    io_puts(o->w, "END:VTIMEZONE\r\n");
}

/* Notes and writes the zone of an event if it is a new one. */
static void see_zone(Out *o, const ClCal *c, RecNo no)
{
    char text[CL_ZONE_MAX];
    int i;

    if (!cl_event_zone(c, no, text, sizeof text) || cl_zone(text) == NULL ||
        gus_strnicmp(text, "UTC ", 4) == 0 || o->nzone == ZONES)
        return;
    for (i = 0; i < o->nzone; i++)
        if (strcmp(text, o->zone[i]) == 0)
            return;
    gus_strlcpy(o->zone[o->nzone++], text, CL_ZONE_MAX);
    put_zone(o, text);
}

/* The zone of the event to be written. */
static void take_zone(Out *o, const ClCal *c, RecNo no)
{
    int i;

    o->tz[0] = o->tzid[0] = 0;
    if (!cl_event_zone(c, no, o->tz, sizeof o->tz))
        return;
    if (cl_zone(o->tz) == NULL)
        o->tz[0] = 0;
    for (i = 0; i < o->nzone; i++)
        if (strcmp(o->tz, o->zone[i]) == 0)
            cl_zone_name(o->tz, o->tzid, sizeof o->tzid);
}

/* The last day of a rule has to be a time in UTC if the start has a zone. */
static void put_rule(Out *o, const char *rule, int from)
{
    const char *u = o->tz[0] && from >= 0
        ? gus_strstr(rule, "UNTIL=", 1) : NULL;
    char when[24], *p = when;
    i16 min = (i16)from;
    i32 day;
    int n;

    put_raw(o, "RRULE:");
    if (u != NULL && (n = gus_date_read(u + 6, &day)) > 0) {
        cl_shift(&day, &min, cl_zone(o->tz), cl_zone("UTC UTC0"));
        put_when(&p, day, min);
        *p++ = 'Z';
        *p = 0;
        u += 6;
        put_run(o, rule, (u16)(u - rule));
        put_raw(o, when);
        rule = u + n;
    }
    put_raw(o, rule);
    end(o);
}

static void put_event(Out *o, const ClCal *c, RecNo no, const char *stamp,
                      char *buf)
{
    RecNo series;
    ClEvent e, all;
    const u8 *p;
    i32 day;
    Cols k;
    u16 n;
    MemH h;

    if (!cl_event(c, no, &e))
        return;
    p = rec_lock(c->set, no, &n, &h);
    memcpy(o->rec, p, n);
    mem_unlock(h);
    split(&c->map, o->rec, n, &k);
    o->tz[0] = 0;
    if (k.n[CF_ZONE] > 0)
        take_zone(o, c, no);
    io_puts(o->w, "BEGIN:VEVENT\r\n");
    put_raw(o, "UID:");
    if (k.n[CF_UID] == 0 || !put_stored(o, k.p[CF_UID], k.n[CF_UID])) {
        cl_uid(c, no, buf, 200);
        put_raw(o, buf);
    }
    end(o);
    put_raw(o, stamp);
    end(o);
    put_time(o, "DTSTART", e.day, e.from);
    if (e.from < 0)
        put_time(o, "DTEND", e.last + 1, -1);
    else if (e.last > e.day || e.to != e.from)
        put_time(o, "DTEND", e.last, e.to);
    if (e.rule && rec_get(c->set, no, c->map.f[CF_REPEAT], buf, 200) > 0) {
        put_rule(o, buf, (int)e.from);
    }
    if (e.skips)
        put_skips(o, c, no, e.from, buf);
    if (k.n[CF_INSTEAD] > 0 &&
        rec_get_num(c->set, no, c->map.f[CF_INSTEAD], &day)) {
        /* It is the time the series has that names the date. */
        series = e.series ? rec_find(c->set, e.series) : (RecNo)REC_NONE;
        if (series == REC_NONE || !cl_times(c, series, &all))
            all = e;
        put_time(o, "RECURRENCE-ID", day, all.from);
    }
    put_field(o, "SUMMARY:", c, no, &k, CF_TITLE, buf);
    put_field(o, "LOCATION:", c, no, &k, CF_PLACE, buf);
    put_field(o, "DESCRIPTION:", c, no, &k, CF_NOTE, buf);
    if (k.n[CF_PEOPLE] + k.n[CF_ORGANIZER] + k.n[CF_SEQ] > 0)
        put_people(o, c, no, buf);
    if (e.secret)
        io_puts(o->w, "CLASS:PRIVATE\r\n");
    if (e.remind != CL_SILENT)
        put_alarm(o, e.remind);
    io_puts(o->w, "END:VEVENT\r\n");
}

/* ================= files ================= */

static void out_free(Out *o)
{
    mem_pfree(o->zone);
    mem_pfree(o->rec);
}

static int out_begin(Out *o, IoWr *w, char *stamp, u16 size)
{
    GusDate d;

    memset(o, 0, sizeof *o);
    o->w = w;
    o->rec = (u8 *)mem_palloc(REC_SIZE_MAX);
    o->zone = (char (*)[CL_ZONE_MAX])mem_palloc(ZONES * CL_ZONE_MAX);
    if (o->rec == NULL || o->zone == NULL)
        return GE_NOMEM;
    gus_date_from_time(os_time(), &d);
    gus_fmt(stamp, size, "DTSTAMP:%04d%02d%02dT%02d%02d%02dZ", d.year, d.month,
            d.day, d.hour, d.min, d.sec);
    io_puts(w, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
            "PRODID:-//GUS//Cal//EN\r\nCALSCALE:GREGORIAN\r\n");
    return GE_OK;
}

int cl_ical_write(ClCal *c, IoWr *w)
{
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    char stamp[40];
    RecView *v = NULL;
    Out *o = (Out *)mem_pcalloc(sizeof *o);
    u16 row;
    int rc;

    rc = buf != NULL && o != NULL ? cl_all(c) : GE_NOMEM;
    while (rc == GE_OK && cl_index_slice(c, 1000))
        ;
    if (rc == GE_OK)
        rc = rec_view_new(&v, c->set, NULL);
    if (rc == GE_OK) {
        rec_view_finish(v);
        rc = out_begin(o, w, stamp, sizeof stamp);
    }
    if (rc == GE_OK) {
        put_raw(o, "X-WR-CALNAME:");
        put_text(o, c->title);
        end(o);
        for (row = 0; row < rec_view_count(v); row++)
            see_zone(o, c, rec_view_at(v, row));
        for (row = 0; row < rec_view_count(v) && w->err == GE_OK; row++)
            put_event(o, c, rec_view_at(v, row), stamp, buf);
        io_puts(w, "END:VCALENDAR\r\n");
        rc = io_wr_err(w);
    }
    rec_view_free(v);
    if (o != NULL)
        out_free(o);
    mem_pfree(o);
    mem_pfree(buf);
    return rc;
}

int cl_invite_write(ClCal *c, RecNo no, IoWr *w)
{
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    char stamp[40];
    Out *o = (Out *)mem_pcalloc(sizeof *o);
    RecNo part = REC_NONE;
    i32 v;
    int rc = buf != NULL && o != NULL ? out_begin(o, w, stamp, sizeof stamp)
        : GE_NOMEM;

    if (rc == GE_OK) {
        o->invite = 1;
        io_puts(w, "METHOD:REQUEST\r\n");
        see_zone(o, c, no);
        put_event(o, c, no, stamp, buf);
        while ((part = cl_next_part(c, part)) != REC_NONE)
            if (rec_get_num(c->set, part, c->map.f[CF_SERIES], &v) &&
                (u32)v == rec_id(c->set, no))
                put_event(o, c, part, stamp, buf);
        io_puts(w, "END:VCALENDAR\r\n");
        rc = io_wr_err(w);
    }
    if (o != NULL)
        out_free(o);
    mem_pfree(o);
    mem_pfree(buf);
    return rc;
}
