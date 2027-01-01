/* clwin.c -- the window: moving about, keys and the mouse, idle work.
 *
 * A move inside the days that are gathered only marks what changes on the
 * screen. Any other gathers first, for a while at once (WAIT_MS), so that as a
 * rule the screen is painted only once, and else goes on in idle time. */
#include "cal_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define WAIT_MS 20
#define WIPE 1                  /* rows of a slice */
#define SLICE_MS 8
#define LOOK_MS 20000UL         /* between looks at the date */
#define CLICK_MS 500
#define NO_FILL 255             /* ClWin.fill: all rows are as they should be */
#define DAY_FROM 8              /* hours a day shows at least */
#define DAY_TO 18
#define DAY_MIN (-719162L)      /* 0001-01-01 */
#define DAY_MAX 2932800L        /* near the end of 9999 */

ClWin *cl_wins;

static int listed(const ClWin *w)
{
    return w->view == CL_DAY || w->view == CL_AGENDA;
}

/* ================= the highlight ================= */

const ClItem *cl_marked(const ClWin *w)
{
    u16 i = CL_NONE;

    if (w->g.busy || w->g.n == 0)
        return NULL;
    if (listed(w))
        i = w->cur < w->nrows ? w->row[w->cur].item : (u16)CL_NONE;
    else if (w->view == CL_WEEK && w->pick >= 0)
        i = cl_day_item(&w->g, (int)(w->day - w->g.first), w->pick);
    return i == CL_NONE ? NULL : &w->g.item[i];
}

const ClItem *cl_chosen(ClWin *w)
{
    const ClItem *t;
    const char *item[20];
    char *buf, span[12];
    int off, n, i;

    cl_finish(w);
    t = cl_marked(w);
    if (t != NULL || w->g.n == 0 || w->view == CL_DAY)
        return t;
    off = (int)(w->day - w->g.first);
    n = off < 0 || off >= (int)w->g.days ? 0 : (int)cl_day_count(&w->g, off);
    if (n <= 1)
        return n ? &w->g.item[cl_day_item(&w->g, off, 0)] : NULL;
    n = GUS_MIN(n, (int)GUS_COUNT(item));
    buf = (char *)mem_palloc((u16)(n * 60));
    if (buf == NULL)
        return NULL;
    for (i = 0; i < n; i++) {
        t = &w->g.item[cl_day_item(&w->g, off, i)];
        cl_span(t, span, sizeof span);
        gus_fmt(buf + i * 60, 60, "%-11s ", span);
        (void)cl_get(w->cal[t->cal], t->no, CF_TITLE, buf + i * 60 + 12, 48);
        item[i] = buf + i * 60;
    }
    i = tui_pick(tui_str(STR_CL_WHICH), item, n, 0);
    mem_pfree(buf);
    return i < 0 ? NULL : &w->g.item[cl_day_item(&w->g, off, i)];
}

static void put_cursor(const ClWin *w)
{
    /* A block on one cell of the highlight would spoil it. */
    const int shape = !scr_caps()->hide_cursor;
    int x, y, cw, ch, off = (int)(w->day - w->g.first);

    if (listed(w)) {
        tui_win_cursor(w->win, 0, CL_HEAD + (int)w->cur - (int)w->top, shape);
        return;
    }
    if (off < 0 || off >= (int)w->g.days)
        return;
    cl_cell(w, off, &x, &y, &cw, &ch);
    if (w->view == CL_WEEK && w->pick >= 0)
        y += GUS_MIN(w->pick + 1, ch - 1);
    tui_win_cursor(w->win, x, y, shape);
}

/* Marks where the highlight is for painting: it goes, or comes (on). */
static void damage(const ClWin *w, int on)
{
    int x, y, cw, ch, off = (int)(w->day - w->g.first);

    if (listed(w)) {
        x = cl_right(w);
        tui_win_invalidate(w->win, 0, CL_HEAD + (int)w->cur - (int)w->top,
                           x ? x - 2 : tui_win_width(w->win), 1);
        return;
    }
    if (off < 0 || off >= (int)w->g.days)
        return;
    cl_cell(w, off, &x, &y, &cw, &ch);
    /* All of a day in the month; another attribute is all that changes, and
     * making the texts again would take too long for a key. */
    if (w->view == CL_MONTH && !w->g.busy && w->fill == NO_FILL) {
        tui_win_recolor(w->win, x, y, cw - 1, 1,
                        tui_attr(on ? TR_TEXT_SEL : TR_HEADING));
        if (ch > 1)
            tui_win_recolor(w->win, x, y + 1, cw - 1, ch - 1,
                            tui_attr(on ? TR_TEXT_SEL : TR_TEXT));
        return;
    }
    if (w->view == CL_MONTH || (w->view == CL_WEEK && w->pick >= ch - 2)) {
        tui_win_invalidate(w->win, x, y, cw, ch);   /* it may scroll */
        return;
    }
    tui_win_invalidate(w->win, x, y + (w->view == CL_WEEK ? w->pick + 1 : 0),
                       cw, 1);
}

static void damage_all(ClWin *w)
{
    w->fill = w->wipe = NO_FILL;
    if (listed(w)) {
        tui_win_invalidate(w->win, 0, 0, 0, 0);
        return;
    }
    /* A month takes 3 M cycles: from the top, in idle time. */
    tui_win_invalidate(w->win, 0, 0, 0, CL_HEAD);
    tui_win_later(w->win, 0, CL_HEAD, 0, 0);
}

/* The details and the status line are of something else now. */
static void moved(ClWin *w)
{
    w->due = 1;
    put_cursor(w);
}

static int page_rows(const ClWin *w)
{
    return GUS_MAX(tui_win_height(w->win) - CL_HEAD, 1);
}

static void bar(const ClWin *w)
{
    int n = (int)w->nrows - page_rows(w);

    tui_win_vscroll(w->win, listed(w) ? w->top : 0,
                    (u32)(listed(w) && n > 0 ? n : 0));
}

/* Brings the highlighted row into view. Returns how far the rows moved. */
static int fit(ClWin *w)
{
    int h = page_rows(w), was = (int)w->top, top = was;

    if ((int)w->cur < top)
        top = (int)w->cur;
    if ((int)w->cur >= top + h)
        top = (int)w->cur - h + 1;
    w->top = (u16)top;
    if (top != was)
        bar(w);
    return top - was;
}

/* Highlights a row of the day or agenda. */
static void row_go(ClWin *w, int row)
{
    int by, h = page_rows(w);

    if (w->nrows == 0)
        return;
    row = GUS_MAX(GUS_MIN(row, (int)w->nrows - 1), 0);
    if (row == (int)w->cur)
        return;
    damage(w, 0);
    w->cur = (u16)row;
    by = fit(w);
    if (by != 0 && (cl_right(w) || by >= h || by <= -h)) {
        tui_win_invalidate(w->win, 0, CL_HEAD, 0, 0);
    } else if (by != 0) {
        tui_win_scroll(w->win, CL_HEAD, CL_HEAD + h, by);
        /* The first row shows its date whatever is above it. */
        tui_win_invalidate(w->win, 0, CL_HEAD, 0, 1);
        if (by < 0)
            tui_win_invalidate(w->win, 0, CL_HEAD - by, 0, 1);
    }
    damage(w, 1);
    if (w->view == CL_AGENDA && w->row[row].item != CL_NONE)
        w->day = w->g.first + w->g.item[w->row[row].item].off;
    moved(w);
}

/* ================= the rows of the day and the agenda ================= */

static void add_row(ClWin *w, u16 item, int hour, int head)
{
    ClRow *r;

    if (w->nrows >= w->rcap)
        return;
    r = &w->row[w->nrows++];
    r->item = item;
    r->hour = (u8)hour;
    r->head = (u8)head;
}

static int hour_of(const ClItem *t)
{
    return t->flags & (CLI_ALL | CLI_BEFORE) ? CL_NOHOUR
        : (int)(t->from / 60);
}

static void day_rows(ClWin *w)
{
    int h, h0 = DAY_FROM, h1 = DAY_TO, first = 1;
    u16 i;

    for (i = w->g.head[0]; i != CL_NONE; i = w->g.item[i].next) {
        h = hour_of(&w->g.item[i]);
        if (h != CL_NOHOUR) {
            h0 = GUS_MIN(h0, h);
            h1 = GUS_MAX(h1, h);
        }
    }
    i = w->g.head[0];
    for (; i != CL_NONE && hour_of(&w->g.item[i]) == CL_NOHOUR;
         i = w->g.item[i].next, first = 0)
        add_row(w, i, CL_NOHOUR, first);
    for (h = h0; h <= h1; h++) {
        first = 1;
        for (; i != CL_NONE && hour_of(&w->g.item[i]) == h;
             i = w->g.item[i].next, first = 0)
            add_row(w, i, h, first);
        if (first)
            add_row(w, CL_NONE, h, 1);
    }
}

/* Makes the rows of what was gathered. */
static void make_rows(ClWin *w)
{
    u16 need = (u16)(w->g.n + 24), i;
    int off, first;

    w->nrows = 0;
    if (!listed(w))
        return;
    if (w->rcap < need) {
        mem_pfree(w->row);
        w->row = (ClRow *)mem_palloc((u16)(need * sizeof(ClRow)));
        w->rcap = w->row != NULL ? need : (u16)0;
        if (w->row == NULL)
            w->g.full = 1;
    }
    if (w->view == CL_DAY) {
        day_rows(w);
        return;
    }
    for (off = 0; off < (int)w->g.days; off++)
        for (i = w->g.head[off], first = 1; i != CL_NONE;
             i = w->g.item[i].next, first = 0)
            add_row(w, i, CL_NOHOUR, first);
}

/* The row to begin with: the event wanted, or the first one on w->day, or in
 * a day without events 9:00. */
static u16 first_row(const ClWin *w)
{
    u16 r, best = CL_NONE;
    const ClItem *t;

    for (r = 0; r < w->nrows; r++) {
        if (w->row[r].item == CL_NONE) {
            if (best == CL_NONE && w->g.head[0] == CL_NONE && w->row[r].hour == 9)
                best = r;
            continue;
        }
        t = &w->g.item[w->row[r].item];
        if (w->g.first + t->off < w->day)
            continue;
        if (best == CL_NONE)
            best = r;
        if (w->want == 0)
            break;
        if (t->cal == w->want_cal && w->g.first + t->off == w->day &&
            rec_id(w->cal[t->cal]->set, t->no) == w->want)
            return r;
    }
    return best != CL_NONE ? best : w->nrows ? (u16)(w->nrows - 1) : (u16)0;
}

/* The number on its day of the event wanted. */
static int wanted_pick(const ClWin *w)
{
    int k, off = (int)(w->day - w->g.first);
    const ClItem *t;
    u16 i;

    for (k = 0; (i = cl_day_item(&w->g, off, k)) != CL_NONE; k++) {
        t = &w->g.item[i];
        if (t->cal == w->want_cal &&
            rec_id(w->cal[t->cal]->set, t->no) == w->want)
            return k;
    }
    return w->pick < k ? w->pick : k - 1;
}

/* Marks the days that cl_gather_fix() has changed. */
static void damage_touched(ClWin *w)
{
    int off, x, y, cw, ch;

    for (off = 0; off < (int)w->g.days; off++)
        if (w->g.touched[off]) {
            cl_cell(w, off, &x, &y, &cw, &ch);
            tui_win_invalidate(w->win, x, y, cw, ch);
        }
}

enum { ALL, PART, SLOWLY };

/* All events are there. PART: only some days changed, the highlight has not
 * moved or its places are marked. SLOWLY: the screen shows none of them, they
 * come row by row in idle time (fill_row). */
static void gathered(ClWin *w, int how)
{
    int n;

    make_rows(w);
    if (listed(w)) {
        if (w->land || w->want != 0)
            w->cur = first_row(w);
        else if (w->cur >= w->nrows)
            w->cur = w->nrows ? (u16)(w->nrows - 1) : (u16)0;
        if (w->land)
            w->top = 0;
        n = (int)w->nrows - page_rows(w);
        w->top = (u16)GUS_MIN((int)w->top, GUS_MAX(n, 0));
        (void)fit(w);
        /* A list begins with the day it is for. */
        if (w->land && w->view == CL_AGENDA)
            w->top = (u16)GUS_MAX(GUS_MIN((int)w->cur, n), 0);
        if (w->view == CL_AGENDA && w->cur < w->nrows)
            w->day = w->g.first + w->g.item[w->row[w->cur].item].off;
    } else if (w->want != 0 && w->view == CL_WEEK) {
        w->pick = wanted_pick(w);
    } else if (w->view == CL_WEEK) {
        n = (int)cl_day_count(&w->g, (int)(w->day - w->g.first));
        w->pick = GUS_MIN(w->pick, n - 1);
    }
    w->want = 0;
    w->land = 0;
    bar(w);
    if (how == PART && !listed(w) && w->fill == NO_FILL) {
        damage_touched(w);
        damage(w, 1);
    } else if (how == SLOWLY) {
        w->fill = CL_HEAD;
        damage(w, 1);
    } else {
        damage_all(w);
    }
    moved(w);
}

/* Rows without the details beside them. */
static void damage_rows(ClWin *w, int y, int n)
{
    const int x = cl_right(w);

    tui_win_invalidate(w->win, 0, y, x ? x - 2 : 0, n);
}

/* Whether a row shows something of an event. */
static int has_events(const ClWin *w, int y)
{
    int off = 0, end = (int)w->g.days, x, y0, cw, ch, line = 1;

    if (listed(w))
        return (int)w->top + y - CL_HEAD < (int)w->nrows;
    cl_cell(w, 0, &x, &y0, &cw, &ch);
    if (w->view == CL_MONTH) {
        if (y < y0)
            return 0;
        off = (y - y0) / ch * 7;
        end = GUS_MIN(end, off + 7);
        line = (y - y0) % ch;
        line = line ? line : ch;        /* the first has the number of those
                                         * that there is no room for */
    }
    for (; off < end; off++)
        if (cl_day_item(&w->g, off, line - 1) != CL_NONE)
            return 1;
    return 0;
}

/* The next row gets its events. Returns 0 if all have them. */
static int fill_row(ClWin *w)
{
    const int h = tui_win_height(w->win);

    if (w->fill == NO_FILL)
        return 0;
    while ((int)w->fill < h && w->fill < w->wipe &&
           !has_events(w, (int)w->fill))
        w->fill++;
    if ((int)w->fill >= h) {
        w->fill = w->wipe = NO_FILL;
        tui_win_invalidate(w->win, 0, 0, 0, 1);
        return 1;
    }
    damage_rows(w, (int)w->fill++, 1);
    return 1;
}

/* The next rows lose what was there before. Returns 0 if all have. */
static int wipe_rows(ClWin *w)
{
    if (w->wipe == NO_FILL)
        return 0;
    if ((int)w->wipe >= tui_win_height(w->win)) {
        w->wipe = NO_FILL;
        return 0;
    }
    damage_rows(w, (int)w->wipe, WIPE);
    w->wipe += WIPE;
    return 1;
}

/* ================= gathering ================= */

/* The days the view shows if it shows w->day. */
static void window_of(const ClWin *w, i32 *first, int *days)
{
    i32 month;

    switch (w->view) {
    case CL_DAY:
        *first = w->day;
        *days = 1;
        break;
    case CL_WEEK:
        *first = gus_date_week(w->day, tui_week_begin());
        *days = 7;
        break;
    case CL_MONTH:
        month = gus_date_month(w->day);
        *first = gus_date_week(month, tui_week_begin());
        *days = (int)(gus_date_week(gus_date_add_months(month, 1) - 1,
                                    tui_week_begin()) - *first) + 7;
        break;
    default:
        *first = w->base;
        *days = CL_DAYS;
        break;
    }
}

/* What changed since is worked into what is there, if that is enough. */
static int follow(ClWin *w, i32 first, int days)
{
    int i;

    if (w->stale || w->g.busy || w->g.first != first ||
        (int)w->g.days != days || w->g.hidden != w->hidden ||
        w->g.ncal != w->ncal)
        return 0;
    memset(w->g.touched, 0, sizeof w->g.touched);
    for (i = 0; i < w->ncal; i++)
        if (!cl_gather_fix(&w->g, i, w->seen[i]))
            return 0;
    return 1;
}

static void gather(ClWin *w, int part)
{
    i32 first;
    int days, i, done, first_time;

    first_time = w->g.days == 0;
    window_of(w, &first, &days);
    done = follow(w, first, days);
    for (i = 0; i < w->ncal; i++)
        if (w->seen[i] != w->cal[i]->changes) {
            w->seen[i] = w->cal[i]->changes;
            w->last = (u8)i;
            if (w->own)
                cl_watch_again();
        }
    w->stale = 0;
    if (done) {
        gathered(w, part ? PART : ALL);
        return;
    }
    cl_gather_begin(&w->g, w->cal, w->ncal, w->hidden, first, days);
    w->nrows = 0;
    if (first_time) {
        damage_all(w);
        if (!cl_gather_slice(&w->g, WAIT_MS))
            gathered(w, ALL);
        return;
    }
    /* The head says at once where the user is, the rows follow in idle time:
     * with their events if these are there already. */
    tui_win_invalidate(w->win, 0, 0, 0, 1);
    w->fill = NO_FILL;
    w->wipe = CL_HEAD;
    put_cursor(w);
    if (!cl_gather_slice(&w->g, WAIT_MS))
        gathered(w, SLOWLY);
}

void cl_finish(ClWin *w)
{
    if (!w->g.busy)
        return;
    while (cl_gather_slice(&w->g, 1000))
        ;
    gathered(w, ALL);
}

void cl_reload(ClWin *w)
{
    const ClItem *t;

    if (w->want == 0 && !w->g.busy && (t = cl_marked(w)) != NULL) {
        w->want = rec_id(w->cal[t->cal]->set, t->no);
        w->want_cal = t->cal;
    }
    damage(w, 0);
    gather(w, 1);
}

void cl_sync(ClWin *w)
{
    int i, old = w->stale;

    for (i = 0; i < w->ncal; i++)
        old |= w->seen[i] != w->cal[i]->changes;
    if (old)
        cl_reload(w);
}

void cl_go(ClWin *w, i32 day)
{
    i32 first;
    int days;

    day = GUS_MAX(GUS_MIN(day, DAY_MAX), DAY_MIN);
    if (w->view == CL_AGENDA) {
        w->day = day;
        if (day < w->base || day >= w->base + CL_DAYS)
            w->base = day;
        w->land = 1;
        if (w->base != w->g.first || w->g.days != CL_DAYS)
            gather(w, 0);
        else if (!w->g.busy)
            gathered(w, ALL);
        return;
    }
    damage(w, 0);
    w->day = day;
    w->pick = -1;
    window_of(w, &first, &days);
    if (first != w->g.first || days != (int)w->g.days || w->stale) {
        w->land = 1;
        gather(w, 0);
        return;
    }
    damage(w, 1);
    moved(w);
}

void cl_view(ClWin *w, int view)
{
    const ClItem *t = cl_marked(w);

    if (t != NULL) {
        w->want = rec_id(w->cal[t->cal]->set, t->no);
        w->want_cal = t->cal;
    }
    w->view = (u8)view;
    w->base = w->day;
    w->pick = -1;
    w->cur = w->top = 0;
    w->land = 1;
    gather(w, 0);
}

void cl_goto_event(ClWin *w, int cal, u32 id, i32 day)
{
    damage(w, 0);
    w->hidden = (u8)(w->hidden & ~(1 << cal));
    w->day = day;
    w->want = id;
    w->want_cal = (u8)cal;
    w->pick = -1;
    w->land = 1;
    if (w->view == CL_AGENDA && (day < w->base || day >= w->base + CL_DAYS))
        w->base = day;
    gather(w, 1);
}

void cl_goto_date(ClWin *w, int cal, u32 id, i32 day)
{
    const RecNo no = rec_find(w->cal[cal]->set, id);
    ClEvent e;

    if (no != REC_NONE && cl_times(w->cal[cal], no, &e)) {
        (void)cl_here(w->cal[cal], no, &e, day);
        day = e.day;
    }
    cl_goto_event(w, cal, id, day);
}

void cl_turn(ClWin *w, int by)
{
    if (w->view == CL_MONTH) {
        cl_go(w, gus_date_add_months(w->day, by));
    } else if (w->view == CL_AGENDA) {
        w->base = GUS_MAX(w->g.first + (i32)by * CL_DAYS, DAY_MIN);
        w->day = by > 0 ? w->base : w->base + CL_DAYS - 1;
        w->land = 1;
        gather(w, 0);
    } else {
        cl_go(w, w->day + (w->view == CL_WEEK ? 7 * by : by));
    }
}

/* ================= keys ================= */

/* Up and down in the week: through the events of a day, then on. */
static void week_line(ClWin *w, int by)
{
    int n = (int)cl_day_count(&w->g, (int)(w->day - w->g.first));

    if (w->g.busy)
        n = 0;
    if ((by < 0 && w->pick < 0) || (by > 0 && w->pick >= n - 1)) {
        cl_go(w, w->day + by);
        if (by < 0 && !w->g.busy) {
            damage(w, 0);
            w->pick = (int)cl_day_count(&w->g, (int)(w->day - w->g.first))
                - 1;
            damage(w, 1);
            put_cursor(w);
        }
        return;
    }
    damage(w, 0);
    w->pick += by;
    damage(w, 1);
    moved(w);
}

static void line(ClWin *w, int by)
{
    if (w->view == CL_MONTH) {
        cl_go(w, w->day + 7 * by);
    } else if (w->view == CL_WEEK) {
        week_line(w, by);
    } else if (w->view == CL_AGENDA && !w->g.busy &&
               (w->nrows == 0 || (by < 0 ? w->cur == 0
                                  : w->cur + 1 >= w->nrows))) {
        cl_turn(w, by);
    } else {
        row_go(w, (int)w->cur + by);
    }
}

/* The first or the last day, or row. */
static void edge(ClWin *w, int end)
{
    i32 month = gus_date_month(w->day);

    if (listed(w))
        row_go(w, end ? (int)w->nrows - 1 : 0);
    else if (w->view == CL_WEEK)
        cl_go(w, w->g.first + (end ? 6 : 0));
    else
        cl_go(w, end ? gus_date_add_months(month, 1) - 1 : month);
}

/* Returns 0 if a command is not about moving. */
static int move(ClWin *w, u16 cmd)
{
    int h = page_rows(w) - 1;

    switch (cmd) {
    case CMD_EDIT_UP:
        line(w, -1);
        break;
    case CMD_EDIT_DOWN:
        line(w, 1);
        break;
    case CMD_EDIT_LEFT:
        cl_go(w, w->day - 1);
        break;
    case CMD_EDIT_RIGHT:
        cl_go(w, w->day + 1);
        break;
    case CMD_EDIT_PAGEUP:
        if (w->view == CL_AGENDA && w->cur > 0)
            row_go(w, (int)w->cur - h);
        else
            cl_turn(w, -1);
        break;
    case CMD_EDIT_PAGEDOWN:
        if (w->view == CL_AGENDA && w->cur + 1 < w->nrows)
            row_go(w, (int)w->cur + h);
        else
            cl_turn(w, 1);
        break;
    case CMD_EDIT_TOP:
        edge(w, 0);
        break;
    case CMD_EDIT_BOTTOM:
        edge(w, 1);
        break;
    default:
        return 0;
    }
    return 1;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    ClWin *w = (ClWin *)tui_win_data(win), *p;
    int rc;

    if (move(w, cmd))
        return GE_OK;
    rc = cl_command(w, cmd, arg);
    for (p = cl_wins; p != NULL && p != w; p = p->next)
        ;
    if (p != NULL)                      /* it may have closed */
        cl_sync(w);
    return rc;
}

static u8 state(TuiWin *win, u16 cmd)
{
    return cl_state((const ClWin *)tui_win_data(win), cmd);
}

/* ================= events ================= */

static void click(ClWin *w, const TuiEvent *ev)
{
    int off, pick = -1, again = tui_clock() - w->click_at < CLICK_MS;

    if (ev->mouse == SM_WHEEL_UP || ev->mouse == SM_WHEEL_DOWN) {
        line(w, ev->mouse == SM_WHEEL_UP ? -1 : 1);
        return;
    }
    if (ev->mouse != SM_PRESS || ev->button != 1 || ev->y < CL_HEAD)
        return;
    w->click_at = tui_clock();
    if (listed(w)) {
        off = (int)w->top + ev->y - CL_HEAD;
        if (off >= (int)w->nrows)
            return;
        again = again && off == (int)w->cur;
        row_go(w, off);
    } else {
        off = cl_hit(w, ev->x, ev->y, &pick);
        if (off < 0 || w->g.busy)
            return;
        again = again && w->g.first + off == w->day && pick == w->pick;
        if (w->g.first + off != w->day)
            cl_go(w, w->g.first + off);
        if (pick != w->pick) {
            damage(w, 0);
            w->pick = pick;
            damage(w, 1);
            moved(w);
        }
    }
    if (again)
        tui_cmd_post(CMD_CAL_EDIT, 0);
}

static void hint(void)
{
    static const u16 cmds[] = {
        CMD_CAL_EDIT, CMD_CAL_NEW, CMD_CAL_DELETE
    };
    char key[GUS_COUNT(cmds)][12], buf[120];
    u16 i;

    for (i = 0; i < GUS_COUNT(cmds); i++)
        tui_key_label(cmds[i], KC_CAL, key[i], sizeof key[i]);
    gus_fmt(buf, sizeof buf, tui_str(STR_CL_HINT), key[0], key[1], key[2]);
    tui_status_hint(buf);
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    ClWin *w = (ClWin *)tui_win_data(win);

    if (w->win == NULL)
        return 0;                       /* it is just opening */
    switch (ev->type) {
    case TUI_EV_FOCUS:
        hint();
        moved(w);
        w->relink = w->own;
        return 0;
    case TUI_EV_BLUR:
        tui_status_hint("");
        tui_status_info("");
        return 0;
    case TUI_EV_RESIZE:
        if (!w->g.busy) {
            (void)fit(w);
            bar(w);
        }
        damage_all(w);
        put_cursor(w);
        return 0;
    case TUI_EV_MOUSE:
        click(w, ev);
        return 1;
    case TUI_EV_LINE:
        cl_ln(w, ev->key);
        return 0;
    default:
        return 0;
    }
}

/* ================= idle work ================= */

/* rec_book_sign() for all files: the one that is most behind. */
static char cl_sign(const ClWin *w)
{
    char sign = ' ';
    int i, one;

    for (i = 0; i < cl_files(w); i++) {
        one = rec_book_sign(w->cal[i]->book);
        if (one == '*')
            return '*';
        if (one != ' ' && sign != '!')
            sign = (char)one;
    }
    return sign;
}

/* How many events the day has and whether all is saved. */
void cl_status(ClWin *w)
{
    char buf[60];
    const Doc *d = w->cal[w->last]->doc;
    int off = (int)(w->day - w->g.first), n = 0;

    w->sign = cl_sign(w);
    if (tui_win_active() != w->win)
        return;
    if (!w->g.busy && off >= 0 && off < (int)w->g.days)
        n = (int)cl_day_count(&w->g, off);
    gus_date_text(buf, w->day);
    gus_fmt(buf + 10, (u16)(sizeof buf - 10),
            tui_str(n == 1 ? STR_CL_COUNT_1 : STR_CL_COUNT), n);
    gus_strlcat(buf, tui_str(w->sign == '*' ? STR_CL_CHANGED :
                             w->sign == '+' ? STR_REC_WRITING :
                             w->sign == '!' ? STR_REC_UNWRITTEN :
                             w->sign == '~' ? STR_REC_INDEXING :
                             doc_read_only(d) ? STR_CL_RO : STR_CL_SAVED),
                sizeof buf);
    tui_status_info(buf);
}

/* Midnight has passed while the window was open. */
static void look_at_date(ClWin *w)
{
    i32 today;

    if (tui_clock() - w->looked < LOOK_MS)
        return;
    w->looked = tui_clock();
    today = cl_today();
    if (today == w->today)
        return;
    w->today = today;
    damage_all(w);
}

static int idle(TuiWin *win)
{
    ClWin *w = (ClWin *)tui_win_data(win);
    int x;

    cl_sync(w);
    if (w->g.busy && wipe_rows(w))
        return 1;
    if (w->g.busy) {
        if (!cl_gather_slice(&w->g, SLICE_MS))
            gathered(w, SLOWLY);
        return 1;
    }
    if (fill_row(w))
        return 1;
    if (!w->due && w->sign != cl_sign(w))
        w->due = 1;                 /* a file is written */
    if (w->due) {
        if (scr_caps()->baud && !tui_quiet())
            return 0;
        w->due = 0;
        x = cl_right(w);
        if (x)
            tui_win_invalidate(w->win, x - 2, CL_HEAD, 0, 0);
        cl_status(w);
        return 1;
    }
    look_at_date(w);
    return w->own && tui_background() &&
           (cl_watch_slice(w) || (w->relink && cl_link_slice(w)));
}

/* ================= the window ================= */

static int can_close(TuiWin *win)
{
    ClWin *w = (ClWin *)tui_win_data(win);
    int i;

    for (i = 0; i < cl_files(w); i++)
        if (w->cal[i]->uses == 1 && !rec_book_ask(w->cal[i]->book))
            return 0;
    return 1;
}

static void destroy(TuiWin *win)
{
    ClWin *w = (ClWin *)tui_win_data(win), **p;
    int i, n = cl_files(w);

    for (p = &cl_wins; *p != NULL && *p != w; p = &(*p)->next)
        ;
    if (*p != NULL)
        *p = w->next;
    /* What the user does not want to keep is not worth a reminder. */
    for (i = 0; i < n && !w->cal[i]->book->drop; i++)
        ;
    if (w->own && i == n)
        cl_watch_finish(w);
    else if (w->own)
        cl_watch_again();               /* what it began has our calendars */
    cl_gather_free(&w->g);
    mem_pfree(w->row);
    for (i = 0; i < w->ncal; i++)
        cl_cal_release(w->cal[i]);
    mem_pfree(w);
}

const TuiWinClass cl_class = {
    "cal", KC_CAL, MENU_CAL, cl_paint, event, command, state, can_close,
    destroy, idle
};

ClWin *cl_window(ClCal *const *cal, int n, int own)
{
    ClWin *w = (ClWin *)mem_pcalloc(sizeof *w);
    const char *title;
    TuiWin *win = NULL;
    int i;

    if (w != NULL) {
        for (i = 0; i < n; i++)
            w->cal[i] = cal[i];
        w->ncal = (u8)n;
        w->own = (u8)own;
        w->hidden = own ? cl_hidden_get(cal, n) : (u8)0;
        w->view = (u8)app_setting_num("cal.view", CL_MONTH);
        if (w->view >= CL_VIEWS)
            w->view = CL_MONTH;
        w->today = w->day = w->base = cl_today();
        w->looked = tui_clock();
        w->pick = -1;
        title = own ? tui_str(STR_CL_TITLE) : cal[0]->title;
        win = tui_win_open(&cl_class, title, 0, 0, 0, 0,
                           TW_DOC | TW_ZOOMED, w);
    }
    if (win == NULL) {
        tui_error(tui_str(STR_CL_TITLE), GE_NOMEM);
        for (i = 0; i < n; i++)
            cl_cal_release(cal[i]);
        mem_pfree(w);
        return NULL;
    }
    w->win = win;
    tui_win_caption(win, own ? (const void *)&cl_class : cal[0], title, 0,
                    NULL);
    w->next = cl_wins;
    cl_wins = w;
    w->land = 1;
    w->relink = w->own;
    gather(w, 0);
    hint();
    return w;
}
