/* clwatch.c -- what Cal prepares for when nobody looks at it: the reminders
 * of the next weeks, which the session gives (app_remind_set), and the events
 * of these weeks for Desk's home window (app_agenda_set).
 *
 * It works while the window of the user's own calendars is open, some seconds
 * after a change, or once a day. */
#include "cal_int.h"
#include "gusdesk.h"
#include "gusres.h"
#include <string.h>

#define QUIET_MS 3000           /* after the last change */
#define SLICE_MS 12
#define PASS 64                 /* keys looked at in a step */
#define AHEAD 31                /* days looked ahead */
#define SPAN (AHEAD + 10)       /* days on which there can be an event with a
                                 * usual reminder in this time */
#define KEEP 60                 /* reminders */
#define ROW 50                  /* bytes of a title in the agenda */
#define LINE 130
#define AGENDA 6000U            /* bytes of all */
#define PIECE 6                 /* lines written in a step */

/* What a step is worth, in thousands of cycles of the 68010: see
 * clgather.c. */
#define PASS_WORK 6
#define EVENT_WORK 24
#define LINE_WORK 14

typedef struct Note {
    i32 at;                     /* minute */
    i32 day;
    RecNo no;
    u8 cal;
} Note;

enum { W_REST, W_WAIT, W_TODAY, W_AGENDA, W_SCAN, W_REMIND };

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
    ClFrame frame;              /* SPAN days from yesterday on */
    char *text;                 /* being written: len bytes, up to day off */
    u16 len;
    u16 next;                   /* item or note */
    u8 off;
    u16 n;
    Note note[KEEP];
} Watch;

static Watch *watch;

static i32 minute(void)
{
    u32 t = os_time();

    t = (t + (u32)os_tz_offset(t)) % 86400UL;
    return cl_from_system(tui_today() * 1440 + (i32)(t / 60));
}

/* ================= the agenda ================= */

/* Writes the lines of the next events gathered: one for each day of an event.
 * Gives them to the session and returns 0 when there are no more. */
static int write_agenda(Watch *w, const ClWin *win)
{
    char *buf = w->text;
    const ClItem *t;
    u16 n = w->len, k = 0;

    while (buf != NULL && k < PIECE && w->off < w->g.days &&
           n < AGENDA - LINE) {
        if (w->next == CL_NONE) {
            if (++w->off < w->g.days)
                w->next = w->g.head[w->off];
            continue;
        }
        t = &w->g.item[w->next];
        w->next = t->next;
        k++;
        if (rec_id(win->cal[t->cal]->set, t->no) == 0)
            continue;                   /* deleted since */
        /* Without gus_fmt(): there are some hundred lines. */
        n = (u16)(n + gus_itoa(w->g.first + w->off, buf + n));
        buf[n++] = ' ';
        n = (u16)(n + gus_utoa(rec_id(win->cal[t->cal]->set, t->no),
                               buf + n));
        buf[n++] = ' ';
        cl_span(t, buf + n, LINE - ROW - 24);
        n = (u16)(n + strlen(buf + n));
        buf[n++] = ' ';
        buf[n++] = ' ';
        (void)cl_get(win->cal[t->cal], t->no, CF_TITLE, buf + n, ROW);
        n = (u16)(n + strlen(buf + n));
        buf[n++] = '\n';
        buf[n] = 0;
    }
    w->len = n;
    if (k == PIECE)
        return 1;
    cl_gather_free(&w->g);
    if (buf != NULL)
        (void)app_agenda_set("cal", buf);
    desk_home_changed();
    return 0;
}

/* ================= reminders ================= */

/* Keeps the reminder for a date if it is one of the next. */
static void keep(Watch *w, const ClCal *c, RecNo no, i32 day)
{
    ClEvent e = w->ev;
    i32 at;
    u16 i;

    (void)cl_here(c, no, &e, day);
    at = e.day * 1440 + GUS_MAX(e.from, 0) - e.remind;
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
    return w->now / 1440 + w->ev.remind / 1440 - 2;
}

static void look_at(Watch *w, const ClCal *c, RecNo no)
{
    u8 mask[(SPAN + 7) / 8], out[(SPAN + 7) / 8];
    GusRep r;
    ClKey k;
    int i;

    if (!cl_event(c, no, &w->ev) || w->ev.remind == CL_SILENT)
        return;
    cl_key(c, no, &k);
    if (!(k.flag & CLX_RULE)) {
        keep(w, c, no, w->ev.day);
        return;
    }
    if (!(k.flag & CLX_FAR) && cl_dates(&k, &w->frame, mask)) {
        memset(out, 0, sizeof out);
        if (w->ev.skips)
            cl_skips(c, no, w->frame.first, SPAN, out);
        for (i = 0; i < SPAN; i++)
            if ((mask[i >> 3] & ~out[i >> 3]) >> (i & 7) & 1)
                keep(w, c, no, w->frame.first + i);
        return;
    }
    if (!cl_rule(c, no, &r))
        return;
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
    if (rc == 0 || day > day_from(w) + AHEAD + 5) {
        w->walking = 0;
        return;
    }
    if (w->ev.skips)
        cl_skips(c, (RecNo)(w->no - 1), day, 1, &out);
    if (!out)
        keep(w, c, (RecNo)(w->no - 1), day);
}

/* Writes the lines of the next reminders; gives them to the session and
 * returns 0 when there are no more. */
static int write_reminders(Watch *w, const ClWin *win)
{
    const u16 size = KEEP * LINE;
    char *buf = w->text, name[70];
    u16 n = w->len, k;
    const ClCal *c;
    ClEvent e;

    for (k = 0; buf != NULL && k < PIECE && w->next < w->n; k++, w->next++) {
        c = win->cal[w->note[w->next].cal];
        if (!cl_times(c, w->note[w->next].no, &e))
            continue;
        n = (u16)(n + gus_itoa(cl_to_system(w->note[w->next].at),
                               buf + n));
        buf[n++] = ' ';
        (void)cl_here(c, w->note[w->next].no, &e, w->note[w->next].day);
        cl_when(&e, e.day, buf + n, 40);
        n = (u16)(n + strlen(buf + n));
        (void)cl_get(c, w->note[w->next].no, CF_TITLE, name, sizeof name);
        n = (u16)(n + gus_fmt(buf + n, (u16)(size - n), "  %s\n", name));
    }
    w->len = n;
    if (k == PIECE)
        return 1;
    if (buf != NULL)
        (void)app_remind_set("cal", buf);
    return 0;
}

/* ================= the work ================= */

/* Room for size bytes of text; none is no error, there is no list then. */
static void text_begin(Watch *w, u16 size)
{
    mem_pfree(w->text);
    w->text = size ? (char *)mem_palloc(size) : NULL;
    if (w->text != NULL)
        w->text[0] = 0;
    w->len = 0;
}

void cl_watch_again(void)
{
    if (watch == NULL)
        return;
    text_begin(watch, 0);
    watch->stage = W_WAIT;
    watch->since = tui_clock();
}

void cl_watch_drop(void)
{
    if (watch != NULL) {
        cl_gather_free(&watch->g);
        text_begin(watch, 0);
    }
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
}

static void begin(Watch *w, const ClWin *win)
{
    w->now = minute();
    w->today = w->now / 1440;
    w->n = 0;
    w->c = 0;
    w->no = 0;
    w->walking = 0;
    text_begin(w, 0);
    cl_frame(&w->frame, w->today - 1, SPAN);
    cl_gather_begin(&w->g, win->cal, cl_files(win), win->hidden, w->today,
                    AHEAD + 1);
    w->stage = W_TODAY;
}

/* The next event from w->no on that can have a reminder in this time, among
 * the next keys; REC_NONE: none of these. */
static RecNo next_flagged(Watch *w, const ClCal *c)
{
    const ClKey *k;
    RecNo no = REC_NONE;
    u16 n;
    MemH h;

    k = (const ClKey *)rec_keys_lock(c->keys, w->no, &n, &h);
    if (k == NULL) {
        w->c++;
        w->no = 0;
        return no;
    }
    for (n = (u16)GUS_MIN(n, PASS); n > 0; n--, k++, w->no++)
        if ((k->flag & CLX_REMIND) &&
            ((k->flag & CLX_FAR) ||
             (k->first <= w->frame.hi && k->last >= w->frame.lo))) {
            no = w->no++;
            break;
        }
    mem_unlock(h);
    return no;
}

/* The next piece of work of this stage. Returns what it was worth, 0 if the
 * stage is done. */
static u16 piece(Watch *w, const ClWin *win)
{
    const ClCal *c;
    RecNo no;

    if (w->stage == W_AGENDA)
        return write_agenda(w, win) ? PIECE * LINE_WORK : 0;
    if (w->stage == W_REMIND)
        return write_reminders(w, win) ? PIECE * LINE_WORK : 0;
    if ((int)w->c >= cl_files(win))
        return 0;
    c = win->cal[w->c];
    if (w->walking) {
        walk(w, c);
        return EVENT_WORK;
    }
    no = next_flagged(w, c);
    if (no != REC_NONE)
        look_at(w, c, no);
    return no != REC_NONE ? PASS_WORK + EVENT_WORK : PASS_WORK;
}

static int step(Watch *w, const ClWin *win, u16 ms)
{
    const u16 most = (u16)(ms * 8);
    u16 done, k;

    if (w->stage == W_TODAY) {
        if (cl_gather_slice(&w->g, ms))
            return 1;
        w->stage = W_AGENDA;
        text_begin(w, AGENDA);
        w->off = 0;
        w->next = w->g.head[0];
        return 1;
    }
    for (done = 0; done < most; done = (u16)(done + k)) {
        k = piece(w, win);
        if (k == 0) {
            w->stage++;
            w->next = 0;
            text_begin(w, w->stage == W_REMIND ? KEEP * LINE : 0);
            break;
        }
    }
    if (w->stage > W_REMIND)
        w->stage = W_REST;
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
        if (tui_clock() - w->since < QUIET_MS)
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

void cl_watch_tell(void)
{
    ClWin *w = (ClWin *)mem_pcalloc(sizeof *w);
    int n = 0, i;

    if (w == NULL)
        return;
    if (cl_own_cals(w->cal, &n, 0) == GE_OK) {
        w->ncal = (u8)n;
        w->hidden = cl_hidden_get(w->cal, n);
        cl_watch_again();
        cl_watch_finish(w);
    }
    for (i = 0; i < n; i++)
        cl_cal_release(w->cal[i]);
    mem_pfree(w);
}
