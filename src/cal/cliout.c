/* cliout.c -- writing iCalendar files (RFC 5545). Times are written without a
 * zone, as they stand in the calendar: they mean local time wherever the file
 * is read. */
#include "cal_int.h"
#include <string.h>

#define FOLD_AT 75              /* bytes of a line */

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
            put_byte(o, 0xC0 | (u8)*s >> 6);
            put_byte(o, 0x80 | ((u8)*s & 0x3F));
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

/* A line begins, and it is short: it goes to the file as it is. */
static void put_time(Out *o, const char *name, i32 day, int min)
{
    char *p = o->line;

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
        put_raw(o, "RRULE:");
        put_raw(o, buf);
        end(o);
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
    if (e.secret)
        io_puts(o->w, "CLASS:PRIVATE\r\n");
    if (e.remind != CL_SILENT)
        put_alarm(o, e.remind);
    io_puts(o->w, "END:VEVENT\r\n");
}

int cl_ical_write(ClCal *c, IoWr *w)
{
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    char stamp[40];
    GusDate d;
    RecView *v = NULL;
    Out o;
    u16 row;
    int rc;

    o.rec = (u8 *)mem_palloc(REC_SIZE_MAX);
    rc = buf != NULL && o.rec != NULL ? cl_all(c) : GE_NOMEM;

    while (rc == GE_OK && cl_index_slice(c, 1000))
        ;
    if (rc == GE_OK)
        rc = rec_view_new(&v, c->set, NULL);
    if (rc == GE_OK) {
        rec_view_finish(v);
        gus_date_from_time(os_time(), &d);
        gus_fmt(stamp, sizeof stamp, "DTSTAMP:%04d%02d%02dT%02d%02d%02dZ",
                d.year, d.month, d.day, d.hour, d.min, d.sec);
        o.w = w;
        o.col = 0;
        io_puts(w, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
                "PRODID:-//GUS//Cal//EN\r\nCALSCALE:GREGORIAN\r\n");
        put_raw(&o, "X-WR-CALNAME:");
        put_text(&o, c->title);
        end(&o);
        for (row = 0; row < rec_view_count(v) && w->err == GE_OK; row++)
            put_event(&o, c, rec_view_at(v, row), stamp, buf);
        io_puts(w, "END:VCALENDAR\r\n");
        rec_view_free(v);
        rc = io_wr_err(w);
    }
    mem_pfree(o.rec);
    mem_pfree(buf);
    return rc;
}
