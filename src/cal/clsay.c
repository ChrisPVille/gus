/* clsay.c -- linear mode (TK-15): the day of the cursor with its events, or
 * the event or hour in a list, in place of the four views. */
#include "cal_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define ROOM 1200               /* a day with its events */
#define EVENT 160
#define MOST 6                  /* events told with a day; app.read has all */

static int listed(const ClWin *w)
{
    return w->view == CL_DAY || w->view == CL_AGENDA;
}

/* "9:00-10:00 Team meeting, Room 4"; buf has EVENT bytes. */
static void event_text(const ClWin *w, u16 item, char *buf)
{
    const ClItem *t = &w->g.item[item];
    const ClCal *c = w->cal[t->cal];
    u16 n;

    cl_span(t, buf, 20);
    gus_strlcat(buf, " ", 24);
    n = (u16)strlen(buf);
    if (cl_get(c, t->no, CF_TITLE, buf + n, 80) == 0)
        gus_strlcpy(buf + n, tui_str(STR_CL_NO_TITLE), 40);
    n = (u16)strlen(buf);
    if (cl_get(c, t->no, CF_PLACE, buf + n + 2, (u16)(EVENT - n - 2)) > 0)
        memcpy(buf + n, ", ", 2);
}

/* "Friday 13 February 2026" and the events of the day, a line for each. */
static void day_text(const ClWin *w, int off, int most, char *buf)
{
    const int n = (int)cl_day_count(&w->g, off);
    char more[24];
    u16 at;
    int i;

    tui_ln_date(w->g.first + off, buf, 80);
    for (i = 0; i < n && i < most; i++) {
        at = (u16)strlen(buf);
        buf[at++] = '\n';
        event_text(w, cl_day_item(&w->g, off, i), buf + at);
    }
    if (n > i) {
        gus_fmt(more, sizeof more, tui_str(STR_CL_MORE), n - i);
        gus_strlcat(buf, "\n", ROOM);
        gus_strlcat(buf, more, ROOM);
    }
}

static void here(ClWin *w, char *buf)
{
    const int off = (int)(w->day - w->g.first);
    const i32 at = w->day * 4 + w->view;
    const ClRow *r;
    u32 id = (u32)w->view << 28 | ((u32)w->day & 0x3FFFFFUL) << 6;

    if (w->g.busy || w->stale || off < 0 || off >= (int)w->g.days) {
        tui_said();             /* when the events are there */
        return;
    }
    if (!listed(w) && w->pick < 0) {
        w->told = at;
        day_text(w, off, MOST, buf);
        tui_line(buf, -1, id | 63);
        return;
    }
    if (listed(w) && w->cur >= w->nrows) {
        tui_line(tui_str(STR_CL_NOTHING), -1, id | 62);
        return;
    }
    if (w->told != at) {        /* the first one of another day */
        w->told = at;
        tui_ln_date(w->day, buf, 80);
        tui_say(buf);
    }
    if (!listed(w)) {
        event_text(w, cl_day_item(&w->g, off, w->pick), buf);
        tui_line(buf, -1, id | (u16)GUS_MIN(w->pick, 61));
        return;
    }
    r = &w->row[w->cur];
    if (r->item != CL_NONE)
        event_text(w, r->item, buf);
    else
        cl_time((int)r->hour * 60, buf);
    tui_line(buf, -1, (u32)w->view << 28 | w->cur);
}

/* All days that have events, and what else there is about the highlighted
 * one. */
static void all(ClWin *w, char *buf)
{
    const ClItem *t = cl_marked(w);
    char *s;
    u16 i;
    int off, k;

    tui_say_rows(w->win, 0, 1);
    for (off = 0; off < (int)w->g.days && !w->g.busy; off++) {
        i = cl_day_item(&w->g, off, 0);
        if (i == CL_NONE)
            continue;
        day_text(w, off, 0, buf);
        buf[strcspn(buf, "\n")] = 0;
        tui_say(buf);
        for (; i != CL_NONE; i = w->g.item[i].next) {
            event_text(w, i, buf);
            tui_say(buf);
        }
    }
    if (w->g.n == 0 && !w->g.busy)
        tui_say(tui_str(STR_CL_NOTHING));
    for (k = 0, s = buf; t != NULL &&
         cl_line(w->cal[t->cal], t->no, t->day, 0, k, s, ROOM); k++)
        tui_say(s);
    tui_said();
}

void cl_ln(ClWin *w, u16 what)
{
    char *buf;

    if (what == TUI_LN_OPEN)
        return;
    if (what == TUI_LN_WHERE) {
        tui_say_rows(w->win, 0, 1);
        return;
    }
    buf = (char *)mem_palloc(ROOM);
    if (buf == NULL)
        return;
    if (what == TUI_LN_HERE)
        here(w, buf);
    else
        all(w, buf);
    mem_pfree(buf);
}
