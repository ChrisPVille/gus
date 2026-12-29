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
    u16 col;
} Out;

/* A byte of UTF-8; lines are folded, but not inside a character. */
static void put_byte(Out *o, int c)
{
    if (o->col >= FOLD_AT - 2 && (c & 0xC0) != 0x80) {
        io_puts(o->w, "\r\n ");
        o->col = 1;
    }
    io_putc(o->w, c);
    o->col++;
}

/* n bytes that are characters of their own. */
static void put_run(Out *o, const char *s, u16 n)
{
    u16 k;

    for (; n > 0; s += k, n = (u16)(n - k)) {
        if (o->col >= FOLD_AT - 2) {
            io_puts(o->w, "\r\n ");
            o->col = 1;
        }
        k = (u16)(FOLD_AT - 2 - o->col);
        k = GUS_MIN(k, n);
        io_write(o->w, s, k);
        o->col = (u16)(o->col + k);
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
    io_puts(o->w, "\r\n");
    o->col = 0;
}

/* 20261229T090000, or without minutes only the date. */
static void put_when(Out *o, i32 day, int min)
{
    char d[12], buf[18];

    if (min == 1440) {
        day++;
        min = 0;
    }
    gus_date_text(d, day);
    memmove(d + 4, d + 5, 2);
    memmove(d + 6, d + 8, 3);
    memcpy(buf, d, 8);
    if (min >= 0) {
        buf[8] = 'T';
        buf[9] = (char)('0' + min / 600);
        buf[10] = (char)('0' + min / 60 % 10);
        buf[11] = (char)('0' + min % 60 / 10);
        buf[12] = (char)('0' + min % 10);
        buf[13] = buf[14] = '0';
    }
    put_run(o, buf, (u16)(min < 0 ? 8 : 15));
}

static void put_time(Out *o, const char *name, i32 day, int min)
{
    put_raw(o, name);
    put_raw(o, min < 0 ? ";VALUE=DATE:" : ":");
    put_when(o, day, min);
    end(o);
}

/* A field as text, if it has one. */
static void put_field(Out *o, const char *name, const ClCal *c, RecNo no,
                      int f, char *buf)
{
    if (rec_get(c->set, no, c->map.f[f], buf, REC_TEXT_MAX + 1) == 0)
        return;
    put_raw(o, name);
    put_text(o, buf);
    end(o);
}

/* 1 if an event takes the place of this date of the series. */
static int replaced(const ClCal *c, u32 series, i32 day)
{
    RecNo no;
    i32 v;

    for (no = 0; no < c->at; no++)
        if ((cl_flags(c, no) & CLX_PART) && rec_id(c->set, no) != 0 &&
            rec_get_num(c->set, no, c->map.f[CF_SERIES], &v) &&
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
    gus_fmt(buf, sizeof buf, "TRIGGER:%sPT%ldM", min > 0 ? "-" : "",
            (long)(min < 0 ? -min : min));
    put_raw(o, buf);
    end(o);
    io_puts(o->w, "END:VALARM\r\n");
}

static void put_event(Out *o, const ClCal *c, RecNo no, const char *stamp,
                      char *buf)
{
    RecNo series;
    ClEvent e, all;
    i32 day;

    if (!cl_event(c, no, &e))
        return;
    io_puts(o->w, "BEGIN:VEVENT\r\n");
    cl_uid(c, no, buf, 200);
    put_raw(o, "UID:");
    put_raw(o, buf);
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
    if (rec_get_num(c->set, no, c->map.f[CF_INSTEAD], &day)) {
        /* It is the time the series has that names the date. */
        series = e.series ? rec_find(c->set, e.series) : (RecNo)REC_NONE;
        if (series == REC_NONE || !cl_times(c, series, &all))
            all = e;
        put_time(o, "RECURRENCE-ID", day, all.from);
    }
    put_field(o, "SUMMARY:", c, no, CF_TITLE, buf);
    put_field(o, "LOCATION:", c, no, CF_PLACE, buf);
    put_field(o, "DESCRIPTION:", c, no, CF_NOTE, buf);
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
    int rc = buf != NULL ? cl_all(c) : GE_NOMEM;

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
    mem_pfree(buf);
    return rc;
}
