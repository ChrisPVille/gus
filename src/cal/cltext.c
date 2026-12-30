/* cltext.c -- times, rules and events in words. */
#include "cal_int.h"
#include "gusres.h"
#include <string.h>

/* Line i of a resource text. */
static void word(u16 id, int i, char *buf, u16 size)
{
    const char *s = tui_str(id);
    u16 n = 0;

    for (; i > 0 && *s; s++)
        i -= *s == '\n';
    for (; s[n] && s[n] != '\n' && n + 1U < size; n++)
        buf[n] = s[n];
    buf[n] = 0;
}

void cl_time(int min, char *buf)
{
    const u16 h = (u16)min / 60U, m = (u16)min % 60U;

    if (h >= 10)
        *buf++ = (char)('0' + h / 10U);
    *buf++ = (char)('0' + h % 10U);
    *buf++ = ':';
    *buf++ = (char)('0' + m / 10U);
    *buf++ = (char)('0' + m % 10U);
    *buf = 0;
}

void cl_span(const ClItem *t, char *buf, u16 size)
{
    char a[16];
    u16 n = 0;
    const int whole = CLI_BEFORE | CLI_AFTER;

    if ((t->flags & CLI_ALL) || (t->flags & whole) == whole) {
        gus_strlcpy(buf, tui_str(STR_CL_ALL_DAY), size);
        return;
    }
    if (!(t->flags & CLI_BEFORE)) {
        cl_time((int)t->from, a);
        n = (u16)strlen(a);
    }
    if (t->flags & whole || t->from != t->to)
        a[n++] = '-';
    a[n] = 0;
    if (!(t->flags & CLI_AFTER) && n > 0 && a[n - 1] == '-')
        cl_time((int)t->to, a + n);
    gus_strlcpy(buf, a, size);
}

void cl_when(const ClEvent *e, i32 day, char *buf, u16 size)
{
    char d[12], a[6], b[6];
    i32 last = day + (e->last - e->day);

    gus_date_text(d, day);
    gus_strlcpy(buf, d, size);
    if (e->from >= 0) {
        cl_time(e->from, a);
        gus_strlcat(buf, " ", size);
        gus_strlcat(buf, a, size);
    }
    if (last > day) {
        gus_date_text(d, last);
        gus_strlcat(buf, " - ", size);
        gus_strlcat(buf, d, size);
    } else if (e->from < 0) {
        gus_strlcat(buf, ", ", size);
        gus_strlcat(buf, tui_str(STR_CL_ALL_DAY), size);
    }
    if (e->from >= 0 && (last > day || e->to != e->from)) {
        cl_time(e->to, b);
        gus_strlcat(buf, last > day ? " " : "-", size);
        gus_strlcat(buf, b, size);
    }
}

void cl_long_date(i32 day, char *buf, u16 size)
{
    char name[16], d[12];

    tui_wday_name(gus_date_wday(day), name, sizeof name);
    gus_date_text(d, day);
    gus_fmt(buf, size, "%s, %s", name, d);
}

/* ================= rules ================= */

typedef struct List {
    char *buf;
    u16 size;
    int n;
} List;

/* Adds an entry with what separates it from the one before. */
static void enter(List *l, const char *s)
{
    gus_strlcat(l->buf, l->n++ ? ", " : " ", l->size);
    gus_strlcat(l->buf, s, l->size);
}

static void ordinal(int n, char *buf, u16 size)
{
    if (n > 5 || n < -5)
        gus_fmt(buf, size, "%d.", n);
    else
        word(n > 0 ? STR_CL_NTH : STR_CL_NTH_LAST, (n > 0 ? n : -n) - 1, buf,
             size);
}

/* The weekdays of a rule. */
static void days_words(const GusRep *r, List *l)
{
    char day[4], nth[12], both[20];
    int i, w, n;

    for (i = 0; i < 7; i++) {
        w = (tui_week_begin() + i) % 7;
        tui_wday_name(w, day, sizeof day);
        if (r->days[w] & GUS_REP_EACH)
            enter(l, day);
        for (n = 1; n <= 10; n++) {
            if (!(r->days[w] & (n <= 5 ? GUS_REP_NTH(n)
                                : GUS_REP_LAST(n - 5))))
                continue;
            ordinal(n <= 5 ? n : 5 - n, nth, sizeof nth);
            gus_fmt(both, sizeof both, "%s %s", nth, day);
            enter(l, both);
        }
    }
}

static int is_weekdays(const GusRep *r)
{
    int i;

    for (i = 0; i < 7; i++)
        if (r->days[i] != (i > 0 && i < 6 ? GUS_REP_EACH : 0))
            return 0;
    return r->every == 1 && r->pos == 0 && r->months == 0 &&
        (r->freq == GUS_REP_WEEKLY || r->freq == GUS_REP_DAILY);
}

static void month_words(const GusRep *r, char *buf, u16 size)
{
    char s[16];
    List l;
    int i;

    l.buf = buf;
    l.size = size;
    l.n = 0;
    gus_strlcat(buf, tui_str(STR_CL_IN), size);
    for (i = 1; i <= 12; i++)
        if (r->months >> i & 1) {
            tui_month_name(i, s, 4);
            enter(&l, s);
        }
}

void cl_rule_words(const GusRep *r, i32 start, char *buf, u16 size)
{
    char s[24], one[16];
    List l;
    int i, any = 0;

    (void)start;
    buf[0] = 0;
    if (r->freq == GUS_REP_NONE)
        return;
    l.buf = buf;
    l.size = size;
    l.n = 0;
    for (i = 0; i < 7; i++)
        any |= r->days[i] != 0;
    if (is_weekdays(r)) {
        gus_strlcpy(buf, tui_str(STR_CL_WEEKDAYS), size);
        any = 0;
    } else {
        word(r->every == 1 ? STR_CL_EVERY : STR_CL_EVERY_N, r->freq - 1, s,
             sizeof s);
        gus_fmt(buf, size, s, (unsigned)r->every);
    }
    if (any || (r->mdays | r->mdays_back))
        gus_strlcat(buf, tui_str(STR_CL_ON), size);
    if (r->pos != 0) {
        ordinal(r->pos, one, sizeof one);
        enter(&l, one);
        gus_strlcat(buf, tui_str(STR_CL_OF), size);
        l.n = 0;
    }
    days_words(r, &l);
    for (i = 1; i <= 31; i++)
        if (r->mdays >> i & 1) {
            gus_fmt(s, sizeof s, tui_str(STR_CL_DAY_N), i);
            enter(&l, s);
        }
    for (i = 31; i >= 1; i--)
        if (r->mdays_back >> i & 1) {
            if (i <= 5)
                ordinal(-i, one, sizeof one);
            else
                gus_fmt(one, sizeof one, "%d.", -i);
            gus_fmt(s, sizeof s, tui_str(STR_CL_NTH_DAY), one);
            enter(&l, s);
        }
    if (r->months)
        month_words(r, buf, size);
    if (r->until != GUS_DAY_NONE) {
        gus_date_text(one, r->until);
        gus_strlcat(buf, tui_str(STR_CL_UNTIL), size);
        gus_strlcat(buf, one, size);
    } else if (r->count > 0) {
        gus_fmt(s, sizeof s, tui_str(STR_CL_TIMES), (unsigned)r->count);
        gus_strlcat(buf, s, size);
    }
}

/* ================= reminders ================= */

void cl_remind_words(i32 m, int allday, char *buf, u16 size)
{
    char at[6];
    i32 days;
    u16 id;

    if (m == CL_SILENT) {
        gus_strlcpy(buf, tui_str(STR_CL_NO_REMINDER), size);
        return;
    }
    if (allday) {
        /* 9:00 on the day, or some days before at a time of day. */
        days = m > 0 ? (m + 1439) / 1440 : -(-m / 1440);
        cl_time((int)(days * 1440 - m), at);
        if (days < 0)
            gus_fmt(buf, size, tui_str(STR_CL_R_AFTER), (long)-m);
        else if (days == 0)
            gus_fmt(buf, size, tui_str(STR_CL_R_SAME), at);
        else if (days == 1)
            gus_fmt(buf, size, tui_str(STR_CL_R_EVE), at);
        else
            gus_fmt(buf, size, tui_str(STR_CL_R_DAYS_AT), (long)days, at);
        return;
    }
    if (m == 0) {
        gus_strlcpy(buf, tui_str(STR_CL_R_START), size);
        return;
    }
    if (m < 0) {
        gus_fmt(buf, size, tui_str(STR_CL_R_AFTER), (long)-m);
        return;
    }
    id = STR_CL_R_MIN;
    if (m % 1440 == 0) {
        id = m == 1440 ? STR_CL_R_DAY : STR_CL_R_DAYS;
        m /= 1440;
    } else if (m % 60 == 0) {
        id = m == 60 ? STR_CL_R_HOUR : STR_CL_R_HOURS;
        m /= 60;
    }
    gus_fmt(buf, size, tui_str(id), (long)m);
}

/* ================= an event line by line ================= */

int cl_line(const ClCal *c, RecNo no, i32 day, int marks, int i, char *buf,
            u16 size)
{
    char zone[CL_ZONE_MAX];
    ClEvent e, own;
    GusRep r;
    u16 n;

    if (!cl_event(c, no, &e))
        return 0;
    if (i == 0) {
        if (cl_get(c, no, CF_TITLE, buf, size) == 0)
            gus_strlcpy(buf, tui_str(STR_CL_NO_TITLE), size);
        return 1;
    }
    if (i == 1) {
        (void)cl_here(c, no, &e, day);
        cl_when(&e, e.day, buf, size);
        return 1;
    }
    i -= 2;
    if (e.from >= 0 && cl_event_zone(c, no, zone, sizeof zone) && i-- == 0) {
        /* What it is on the clock there, if that is another one. */
        own = e;
        n = 0;
        if (cl_here(c, no, &own, day) &&
            (own.from != e.from || own.day != day)) {
            cl_when(&e, day, buf, size);
            n = (u16)strlen(buf);
        }
        if (n + 3U < size) {
            if (n > 0)
                buf[n++] = ' ';
            cl_zone_name(zone, buf + n, (u16)(size - n));
        }
        return 1;
    }
    if (cl_get(c, no, CF_PLACE, buf, size) > 0 && i-- == 0)
        return 1;
    if (e.rule && i-- == 0) {
        if (cl_rule(c, no, &r))
            cl_rule_words(&r, e.day, buf, size);
        else
            gus_strlcpy(buf, tui_str(STR_CL_ODD_RULE), size);
        return 1;
    }
    if (rec_get(c->set, no, (int)c->map.f[CF_PEOPLE], NULL, 0) > 0 &&
        i-- == 0) {
        char *text = (char *)mem_palloc(REC_TEXT_MAX + 1);

        buf[0] = 0;
        if (text != NULL) {
            (void)rec_get(c->set, no, (int)c->map.f[CF_PEOPLE], text,
                          REC_TEXT_MAX + 1);
            cl_people_words(text, buf, size);
        }
        mem_pfree(text);
        return 1;
    }
    if (e.remind != CL_SILENT && i-- == 0) {
        n = gus_strlcpy(buf, tui_str(STR_CL_REMINDER), size);
        if (n < size)
            cl_remind_words(e.remind, e.from < 0, buf + n, (u16)(size - n));
        return 1;
    }
    if (e.secret && i-- == 0) {
        gus_strlcpy(buf, tui_str(STR_CL_PRIVATE), size);
        return 1;
    }
    if (marks && i-- == 0) {
        gus_fmt(buf, size, tui_str(STR_CL_IN_CAL), c->mark, c->title);
        return 1;
    }
    return rec_get(c->set, no, (int)c->map.f[CF_NOTE], buf, size) > 0 &&
        i == 0;
}
