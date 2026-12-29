/* clwatch.c -- what Cal prepares for when nobody looks at it: the reminders
 * of the next weeks, which the session gives (app_remind_set), and the events
 * of today for Desk's home window.
 *
 * It works while the window of the user's own calendars is open, some seconds
 * after a change, or once a day. */
#include "cal_int.h"
#include "gusdesk.h"
#include "gusres.h"
#include <string.h>

#define QUIET_MS 3000           /* after the last change */
#define SLICE_MS 12
#define EVENT_WORK 24           /* an event with a reminder; 1: any other */
#define LOOK_WORK 100           /* between looks at the clock */
#define AHEAD 31                /* days looked ahead */
#define KEEP 60                 /* reminders */
#define ROWS 10                 /* events of today */
#define ROW 64
#define LINE 130
#define FLAGGED (CLX_REMIND)

typedef struct Note {
    i32 at;                     /* minute */
    i32 day;
    RecNo no;
    u8 cal;
} Note;

enum { W_REST, W_WAIT, W_TODAY, W_SCAN };

typedef struct Watch {
    u8 stage;
    u8 c;                       /* where the scan is */
    u16 no;
    u8 walking;
    GusRepIt it;
    ClEvent ev;                 /* of the rule walked */
    i32 today, now;             /* day and minute it began */
    u32 since;
    ClGather g;
    u16 n;
    Note note[KEEP];
    u8 rows;
    char row[ROWS][ROW];
} Watch;

static Watch *watch;

static i32 minute(void)
{
    u32 t = os_time();

    t = (t + (u32)os_tz_offset(t)) % 86400UL;
    return tui_today() * 1440 + (i32)(t / 60);
}

/* ================= Desk's home window ================= */

static int home_count(void *ctx)
{
    (void)ctx;
    return watch != NULL && watch->today == tui_today() ? watch->rows : 0;
}

static void home_row(void *ctx, int i, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, watch->row[i], size);
}

static int home_open(void *ctx, int i)
{
    (void)ctx;
    (void)i;
    return cal_show(tui_today());
}

static const DeskHomeProvider provider = {
    home_count, home_row, home_open, NULL
};

static void take_today(Watch *w, const ClWin *win)
{
    const ClItem *t;
    char span[12];
    u16 i, n;

    w->rows = 0;
    for (i = w->g.head[0]; i != CL_NONE && w->rows < ROWS; i = t->next) {
        t = &w->g.item[i];
        cl_span(t, span, sizeof span);
        n = gus_fmt(w->row[w->rows], ROW, "%s  ", span);
        (void)cl_get(win->cal[t->cal], t->no, CF_TITLE, w->row[w->rows] + n,
                     (u16)(ROW - n));
        w->rows++;
    }
    cl_gather_free(&w->g);
    desk_home_changed();
}

/* ================= reminders ================= */

/* Keeps the reminder for a date if it is one of the next. */
static void keep(Watch *w, RecNo no, const ClEvent *e, i32 day)
{
    i32 at = day * 1440 + GUS_MAX(e->from, 0) - e->remind;
    u16 i;

    if (at < w->now || at > w->now + AHEAD * 1440L)
        return;
    if (w->n == KEEP && at >= w->note[KEEP - 1].at)
        return;
    if (w->n < KEEP)
        w->n++;
    for (i = (u16)(w->n - 1); i > 0 && w->note[i - 1].at > at; i--)
        w->note[i] = w->note[i - 1];
    w->note[i].at = at;
    w->note[i].day = day;
    w->note[i].no = no;
    w->note[i].cal = w->c;
}

/* First and last day that can have a reminder now. */
static i32 day_from(const Watch *w)
{
    return w->now / 1440 + w->ev.remind / 1440 - 1;
}

static void look_at(Watch *w, const ClCal *c, RecNo no)
{
    GusRep r;

    if (!cl_event(c, no, &w->ev) || w->ev.remind == CL_SILENT)
        return;
    if (!w->ev.rule || !cl_rule(c, no, &r)) {
        keep(w, no, &w->ev, w->ev.day);
        return;
    }
    gus_rep_begin(&w->it, &r, w->ev.day, day_from(w));
    w->walking = 1;
}

static void walk(Watch *w, const ClCal *c)
{
    u8 out = 0;
    i32 day;
    int rc = gus_rep_next(&w->it, &day);

    if (rc < 0)
        return;
    if (rc == 0 || day > day_from(w) + AHEAD + 3) {
        w->walking = 0;
        return;
    }
    if (w->ev.skips)
        cl_skips(c, (RecNo)(w->no - 1), day, 1, &out);
    if (!out)
        keep(w, (RecNo)(w->no - 1), &w->ev, day);
}

/* Gives the list to the session. */
static void hand_over(const Watch *w, const ClWin *win)
{
    const u16 size = KEEP * LINE;
    char *buf = (char *)mem_palloc(size), name[70];
    u16 n = 0, i;
    ClEvent e;

    if (buf == NULL)
        return;
    buf[0] = 0;
    for (i = 0; i < w->n; i++) {
        const ClCal *c = win->cal[w->note[i].cal];

        if (!cl_times(c, w->note[i].no, &e))
            continue;
        n = (u16)(n + gus_fmt(buf + n, (u16)(size - n), "%ld ",
                              (long)w->note[i].at));
        cl_when(&e, w->note[i].day, buf + n, 40);
        n = (u16)(n + strlen(buf + n));
        (void)cl_get(c, w->note[i].no, CF_TITLE, name, sizeof name);
        n = (u16)(n + gus_fmt(buf + n, (u16)(size - n), "  %s\n", name));
    }
    (void)app_remind_set("cal", buf);
    mem_pfree(buf);
}

/* ================= the work ================= */

void cl_watch_again(void)
{
    if (watch == NULL)
        return;
    watch->stage = W_WAIT;
    watch->since = os_ticks();
}

void cl_watch_drop(void)
{
    if (watch != NULL)
        cl_gather_free(&watch->g);
    mem_pfree(watch);
    watch = NULL;
}

void cl_watch_reset(void)
{
    cl_watch_drop();                    /* the last session's, in tests */
    watch = (Watch *)mem_pcalloc(sizeof *watch);
    if (watch == NULL)
        return;
    cl_watch_again();
    desk_home_provider(DESK_HOME_TODAY, &provider);
}

static void begin(Watch *w, const ClWin *win)
{
    w->now = minute();
    w->today = w->now / 1440;
    w->n = 0;
    w->c = 0;
    w->no = 0;
    w->walking = 0;
    cl_gather_begin(&w->g, win->cal, win->ncal, win->hidden, w->today, 1);
    w->stage = W_TODAY;
}

/* Goes through the events with a reminder for some time. */
static int scan(Watch *w, const ClWin *win, u16 ms)
{
    const u32 from = os_ticks();
    const ClCal *c;
    u16 k = 0;

    while (w->c < win->ncal) {
        c = win->cal[w->c];
        k++;
        if (w->walking) {
            walk(w, c);
            k = (u16)(k + EVENT_WORK);
        } else if (w->no >= c->at) {
            w->c++;
            w->no = 0;
        } else if (cl_flags(c, w->no++) & FLAGGED) {
            look_at(w, c, (RecNo)(w->no - 1));
            k = (u16)(k + EVENT_WORK);
        }
        if (k >= LOOK_WORK) {           /* the clock takes a while itself */
            k = 0;
            if (os_ticks() - from >= ms)
                return 1;
        }
    }
    return 0;
}

static int step(Watch *w, const ClWin *win, u16 ms)
{
    if (w->stage == W_TODAY) {
        if (!cl_gather_slice(&w->g, ms)) {
            take_today(w, win);
            w->stage = W_SCAN;
        }
    } else if (!scan(w, win, ms)) {
        w->stage = W_REST;
        hand_over(w, win);
    }
    return w->stage != W_REST;
}

int cl_watch_slice(ClWin *win)
{
    Watch *w = watch;

    if (w == NULL)
        return 0;
    if (w->stage == W_REST) {
        if (win->today != w->today)
            cl_watch_again();
        return 0;
    }
    if (w->stage == W_WAIT) {
        if (os_ticks() - w->since < QUIET_MS)
            return 0;
        begin(w, win);
        return 1;
    }
    return step(w, win, SLICE_MS);
}

void cl_watch_finish(ClWin *win)
{
    Watch *w = watch;

    if (w == NULL || w->stage == W_REST)
        return;
    begin(w, win);
    while (step(w, win, 1000))
        ;
}
