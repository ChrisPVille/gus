/* clpaint.c -- the four views.
 *
 * On a monochrome line the highlight covers little (the number of the day, the
 * time of an event), so that moving it sends few bytes. */
#include "cal_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define WIDE 64                 /* a narrower window has no details */
#define NAMES 1                 /* rows for weekdays above a month */
#define TIME_W 11               /* "10:00-11:30" */
#define HOUR_W 3
#define DATE_W 10               /* "Tue 12-29 " */

int cl_shown(const ClWin *w)
{
    int i, n = 0;

    for (i = 0; i < w->ncal; i++)
        n += !(w->hidden >> i & 1);
    return n;
}

int cl_files(const ClWin *w)
{
    int n = w->ncal;

    while (n > 0 && w->cal[n - 1]->link)
        n--;
    return n;
}

int cl_weeks(const ClWin *w)
{
    return GUS_MAX(w->g.days / 7, 1);
}

int cl_right(const ClWin *w)
{
    int width = tui_win_width(w->win);

    return w->view == CL_DAY && width >= WIDE ? width * 3 / 5 + 2 : 0;
}

void cl_cell(const ClWin *w, int off, int *x, int *y, int *cw, int *ch)
{
    int width = tui_win_width(w->win), h = tui_win_height(w->win), slot;

    if (w->view == CL_MONTH) {
        h = GUS_MAX((h - CL_HEAD - NAMES) / cl_weeks(w), 1);
        *cw = width / 7;
        *ch = h;
        *x = off % 7 * *cw;
        *y = CL_HEAD + NAMES + off / 7 * h;
        return;
    }
    /* Two columns of three days; the last two share a place. */
    h = GUS_MAX(h - CL_HEAD, 3);
    slot = h / 3;
    *cw = (width - 1) / 2;
    *x = off < 3 ? 0 : *cw + 1;
    *y = CL_HEAD + (off < 3 ? off : off == 6 ? 2 : off - 3) * slot;
    *ch = off == 2 || off >= 5 ? h - 2 * slot : slot;
    if (off >= 5) {
        slot = *ch;
        *ch = off == 5 ? (slot + 1) / 2 : slot / 2;
        *y += off == 6 ? (slot + 1) / 2 : 0;
    }
}

/* ================= pieces of text ================= */

/* Writes s, cut or filled up to n cells. */
static void put(const ClWin *w, int x, int y, int n, const char *s, ScrAttr a)
{
    int k = (int)strlen(s);

    if (n <= 0)
        return;
    k = GUS_MIN(k, n);
    if (k > 0)
        tw_putn(w->win, x, y, (const u8 *)s, k, a);
    if (k < n)
        tw_fill(w->win, x + k, y, n - k, 1, ' ', a);
}

/* Mark, time and title of an event for a narrow cell. */
static void short_text(const ClWin *w, const ClItem *t, char *buf, u16 size)
{
    const ClCal *c = w->cal[t->cal];
    u16 n = 0;

    if (w->ncal > 1) {
        buf[n++] = c->mark[0];
        buf[n] = 0;
    }
    if (t->flags & CLI_BEFORE) {
        gus_strlcpy(buf + n, "..", (u16)(size - n));
        n = (u16)(n + 2);
    } else if (!(t->flags & CLI_ALL)) {
        cl_time((int)t->from, buf + n);
        n = (u16)(n + strlen(buf + n));
        if (t->from % 60 == 0)
            n -= 3;                     /* "19" is enough */
        buf[n++] = ' ';
    } else if (n > 0) {
        buf[n++] = ' ';
    }
    (void)cl_get(c, t->no, CF_TITLE, buf + n, (u16)(size - n));
}

/* Mark and title, and the place if there is room for it. */
static void long_text(const ClWin *w, const ClItem *t, int width, char *buf,
                      u16 size)
{
    const ClCal *c = w->cal[t->cal];
    u16 n = 0;

    if (w->ncal > 1) {
        buf[n++] = c->mark[0];
        buf[n++] = ' ';
    }
    if (cl_get(c, t->no, CF_TITLE, buf + n, (u16)(size - n)) == 0)
        gus_strlcpy(buf + n, tui_str(STR_CL_NO_TITLE), (u16)(size - n));
    n = (u16)strlen(buf);
    if ((int)n + 6 < width && n + 3U < size &&
        cl_get(c, t->no, CF_PLACE, buf + n + 2, (u16)(size - n - 2)) > 0) {
        buf[n] = ',';
        buf[n + 1] = ' ';
    }
}

/* ================= the head ================= */

static void paint_head(const ClWin *w)
{
    char buf[90], a[20], b[12];
    int width = tui_win_width(w->win), y, m, d;
    ScrAttr attr = tui_attr(TR_HEADING);
    const char *s;

    switch (w->view) {
    case CL_MONTH:
        gus_civil_from_days(w->day, &y, &m, &d);
        tui_month_name(m, a, sizeof a);
        gus_fmt(buf, sizeof buf, "%s %d", a, y);
        break;
    case CL_WEEK:
        gus_date_text(a, w->g.first);
        gus_date_text(b, w->g.first + 6);
        gus_fmt(buf, sizeof buf, tui_str(STR_CL_WEEK_HEAD),
                gus_date_week_no(w->g.first + 3, NULL), a, b);
        break;
    case CL_DAY:
        cl_long_date(w->day, buf, sizeof buf);
        break;
    default:
        gus_date_text(a, w->g.first);
        gus_date_text(b, w->g.first + w->g.days - 1);
        gus_fmt(buf, sizeof buf, tui_str(STR_CL_AGENDA_HEAD), a, b);
        break;
    }
    if (w->day == w->today && w->view == CL_DAY)
        gus_strlcat(buf, tui_str(STR_CL_TODAY), sizeof buf);
    put(w, 0, 0, width, buf, attr);
    s = w->g.busy || w->fill < tui_win_height(w->win) ? tui_str(STR_CL_BUSY) : w->g.full ? tui_str(STR_CL_FULL)
        : cl_shown(w) < w->ncal ? tui_str(STR_CL_HIDDEN) : "";
    d = (int)strlen(s);
    if (d > 0 && d + 1 < width - (int)strlen(buf))
        put(w, width - d, 0, d, s, tui_attr(TR_TEXT_DIM));
}

/* ================= month ================= */

#define BIG_COLS 120            /* on a smaller screen a day says how much there */
#define BIG_ROWS 40             /* is in it, not only what has room */
#define STRIP_X 4               /* behind "29* " */

int cl_brief(int ch)
{
    const ScrCaps *c = scr_caps();

    return ch > 1 && ((int)c->cols < BIG_COLS || (int)c->rows < BIG_ROWS);
}

/* The strip as characters. The light shade of a serial terminal is its medium
 * one, so empty is a dot everywhere. */
static int strip_text(const ClWin *w, int off, char *buf)
{
    static const char block[3] = { '.', SG_SHADE, SG_BLOCK };
    const ScrCaps *c = scr_caps();
    const char *s = c->colors || c->tier == 2 ? block : ".:#";
    u8 level[CL_STRIP];
    int k;

    if (!cl_strip(&w->g, off, level))
        return 0;
    for (k = 0; k < CL_STRIP; k++)
        buf[k] = s[level[k]];
    buf[k] = 0;
    return 1;
}

/* 1 if "all day" is what cl_span() says of it. */
static int whole_day(const ClItem *t)
{
    const int both = CLI_BEFORE | CLI_AFTER;

    return (t->flags & CLI_ALL) || (t->flags & both) == both;
}

/* Line `line` of the `lines` under the number of a day: its events if they all
 * have room. If not, one line is for those that last all day and the others for
 * those with a time (or all for the one kind there is), and the last of each
 * says how many more there are. */
static void brief_line(const ClWin *w, int off, int line, int lines, char *buf,
                       u16 size)
{
    int n[2], all;
    u16 i;

    n[0] = n[1] = 0;
    for (i = w->g.head[off]; i != CL_NONE; i = w->g.item[i].next)
        n[whole_day(&w->g.item[i])]++;
    i = CL_NONE;
    if (n[0] + n[1] <= lines) {
        i = cl_day_item(&w->g, off, line);
    } else if (lines == 1 && n[0] && n[1]) {
        gus_fmt(buf, size, tui_str(STR_CL_COUNT), n[0] + n[1]);
    } else {
        all = n[1] > 0 && (n[0] == 0 || line == 0);
        if (all && n[0] > 0) {
            lines = 1;
        } else if (n[0] > 0 && n[1] > 0) {
            line--;
            lines--;
        }
        if (line < lines - 1 || n[all] == line + 1) {
            for (i = w->g.head[off]; i != CL_NONE; i = w->g.item[i].next)
                if (whole_day(&w->g.item[i]) == all && line-- == 0)
                    break;
        } else if (n[all] > line) {
            gus_fmt(buf, size, tui_str(all ? STR_CL_N_ALL_DAY : STR_CL_N_TIMED),
                    line ? "+" : "", n[all] - line);
        }
    }
    if (i != CL_NONE)
        short_text(w, &w->g.item[i], buf, size);
}

static void month_line(const ClWin *w, int y)
{
    char buf[40], more[8];
    int x, y0, cw, ch, line, off, k, day, yy, m, month, n, from, to, brief;
    i32 d;
    ScrAttr a;
    u16 i;

    cl_cell(w, 0, &x, &y0, &cw, &ch);
    off = (y - y0) / ch * 7;
    line = (y - y0) % ch;
    brief = cl_brief(ch);
    if (off >= w->g.days) {
        tw_fill(w->win, 0, y, tui_win_width(w->win), 1, ' ',
                tui_attr(TR_TEXT));
        return;
    }
    if (line > 0 && (w->g.busy || y >= (int)w->fill)) {
        tw_fill(w->win, 0, y, tui_win_width(w->win), 1, ' ',
                tui_attr(TR_TEXT));
        return;
    }
    tw_dirty_cols(w->win, &from, &to);
    gus_civil_from_days(w->day, &yy, &month, &day);
    gus_civil_from_days(w->g.first + off, &yy, &m, &day);
    for (k = 0; k < 7; k++, off++, day++) {
        d = w->g.first + off;
        if (k > 0 && day > gus_days_in_month(yy, m)) {
            day = 1;
            m = m == 12 ? 1 : m + 1;
        }
        x = k * cw;
        if (x >= to || x + cw <= from)
            continue;
        a = tui_attr(m == month ? TR_TEXT : TR_TEXT_DIM);
        if (line > 0) {
            buf[0] = 0;
            n = GUS_MIN(cw, (int)sizeof buf);
            i = brief ? (u16)CL_NONE : cl_day_item(&w->g, off, line - 1);
            if (brief)
                brief_line(w, off, line - 1, ch - 1, buf, (u16)n);
            else if (i != CL_NONE)
                short_text(w, &w->g.item[i], buf, (u16)n);
            put(w, x, y, cw - 1, buf, d == w->day ? tui_attr(TR_TEXT_SEL) : a);
        } else {
            buf[0] = (char)(day < 10 ? ' ' : '0' + (u16)day / 10U);
            buf[1] = (char)('0' + (u16)day % 10U);
            buf[2] = (char)(d == w->today ? '*' : 0);
            buf[3] = 0;
            n = d == w->today ? 3 : 2;
            i = brief || w->g.busy || y >= (int)w->fill ? (u16)0
                : cl_day_count(&w->g, off);
            if (brief && !w->g.busy && y < (int)w->fill &&
                cw > STRIP_X + CL_STRIP &&
                strip_text(w, off, buf + STRIP_X)) {
                while (n < STRIP_X)
                    buf[n++] = ' ';
            } else if ((int)i > ch - 1) {
                more[0] = '+';
                gus_utoa((u32)(i - (ch - 1)), more + 1);
                while (n + (int)strlen(more) < cw - 1 && n < 30)
                    buf[n++] = ' ';
                gus_strlcpy(buf + n, more, (u16)(sizeof buf - n));
                n += (int)strlen(more);
            }
            put(w, x, y, cw - 1, buf, d == w->day ? tui_attr(TR_TEXT_SEL)
                : m == month ? tui_attr(TR_HEADING) : a);
        }
        tw_put(w->win, x + cw - 1, y, ' ', tui_attr(TR_TEXT));
    }
    k = tui_win_width(w->win) - 7 * cw;
    if (k > 0)
        tw_fill(w->win, 7 * cw, y, k, 1, ' ', tui_attr(TR_TEXT));
}

static void month_names(const ClWin *w)
{
    char name[4];
    int i, cw = tui_win_width(w->win) / 7;

    for (i = 0; i < 7; i++) {
        tui_wday_name((tui_week_begin() + i) % 7, name, sizeof name);
        put(w, i * cw, CL_HEAD, i < 6 ? cw : tui_win_width(w->win) - 6 * cw,
            name, tui_attr(TR_TEXT_DIM));
    }
}

/* ================= week ================= */

/* The first event shown of a day and how many lines there are for them. */
static int first_line(const ClWin *w, int off, int lines)
{
    return w->g.first + off == w->day && w->pick >= lines
        ? w->pick - lines + 1 : 0;
}

/* Without colours, and so perhaps on a serial line, only the first column of a
 * row is highlighted: the same as in the lists of the kit. */
static void week_day(const ClWin *w, int off, int y0, int y1)
{
    int x, y, cw, ch, line, k, top, here = w->g.first + off == w->day, n;
    char buf[100], name[12];
    ScrAttr sel = tui_attr(TR_TEXT_SEL), a = tui_attr(TR_TEXT);
    const ClItem *t;
    u16 i;

    cl_cell(w, off, &x, &y, &cw, &ch);
    top = first_line(w, off, ch - 1);
    n = w->g.busy ? 0 : (int)cl_day_count(&w->g, off);
    for (line = GUS_MAX(y0 - y, 0); line < ch && y + line < y1; line++) {
        if (line == 0) {
            tui_wday_name(gus_date_wday(w->g.first + off), buf, 4);
            gus_date_text(name, w->g.first + off);
            gus_strlcat(buf, " ", sizeof buf);
            gus_strlcat(buf, name + 5, sizeof buf);
            if (w->g.first + off == w->today)
                gus_strlcat(buf, "*", sizeof buf);
            put(w, x, y, DATE_W, buf, here && w->pick < 0 ? sel
                : tui_attr(cl_work_day(w->g.first + off) &&
                           !cl_holiday(w, off) ? TR_HEADING : TR_TEXT_DIM));
            put(w, x + DATE_W, y, cw - DATE_W, "",
                here && w->pick < 0 && scr_caps()->colors ? sel : a);
            continue;
        }
        k = top + line - 1;
        if (k >= n || y + line >= (int)w->fill) {
            put(w, x, y + line, cw, "", a);
            continue;
        }
        if (line == ch - 1 && k < n - 1 && !(here && w->pick == k)) {
            gus_fmt(buf, sizeof buf, tui_str(STR_CL_MORE), n - k);
            put(w, x, y + line, cw, buf, tui_attr(TR_TEXT_DIM));
            continue;
        }
        i = cl_day_item(&w->g, off, k);
        t = &w->g.item[i];
        cl_span(t, buf, sizeof buf);
        a = here && w->pick == k ? sel : tui_attr(TR_TEXT);
        put(w, x, y + line, TIME_W, buf, a);
        if (!scr_caps()->colors)
            a = tui_attr(TR_TEXT);
        long_text(w, t, cw - TIME_W - 1, buf, sizeof buf);
        put(w, x + TIME_W, y + line, 1, "", a);
        put(w, x + TIME_W + 1, y + line, cw - TIME_W - 1, buf, a);
        a = tui_attr(TR_TEXT);
    }
}

/* ================= day and agenda ================= */

/* 1 if an event that began earlier goes on in this hour. */
static int goes_on(const ClWin *w, int hour)
{
    u16 i = cl_day_item(&w->g, (int)(w->day - w->g.first), 0);

    for (; i != CL_NONE; i = w->g.item[i].next)
        if ((int)w->g.item[i].from < hour * 60 &&
            (int)w->g.item[i].to > hour * 60 &&
            !(w->g.item[i].flags & CLI_ALL))
            return 1;
    return 0;
}

/* 1 if one works in an hour of the day shown. */
static int working(const ClWin *w, int hour)
{
    i16 from, to;

    if (hour == CL_NOHOUR)
        return 1;
    if (!cl_work_day(w->day) || cl_holiday(w, (int)(w->day - w->g.first)))
        return 0;
    cl_work_hours(&from, &to);
    return hour * 60 + 59 >= from && hour * 60 < to;
}

static void row_line(const ClWin *w, int row, int y, int x0, int width)
{
    const ClRow *r;
    const ClItem *t = NULL;
    char buf[140];
    ScrAttr a = tui_attr(TR_TEXT);
    int x = x0 + (w->view == CL_DAY ? HOUR_W : DATE_W), sel = row == (int)w->cur;

    if (row >= (int)w->nrows) {
        buf[0] = 0;
        if (row == 0 && w->nrows == 0 && !w->g.busy)
            gus_strlcpy(buf, tui_str(STR_CL_NOTHING), sizeof buf);
        put(w, x0, y, width - x0, buf, a);
        return;
    }
    r = &w->row[row];
    if (r->item != CL_NONE)
        t = &w->g.item[r->item];
    buf[0] = 0;
    if (w->view == CL_DAY && r->head && r->hour < CL_NOHOUR) {
        gus_fmt(buf, sizeof buf, "%2d", (int)r->hour);
    } else if (w->view == CL_AGENDA && t != NULL &&
               (r->head || row == (int)w->top)) {
        tui_wday_name(gus_date_wday(w->g.first + t->off), buf, 4);
        buf[3] = ' ';
        gus_date_text(buf + 4, w->g.first + t->off);
        memmove(buf + 4, buf + 9, 6);
    }
    put(w, x0, y, x - x0, buf, sel && (t == NULL || scr_caps()->colors) ? tui_attr(TR_TEXT_SEL)
        : tui_attr(w->view == CL_DAY && !working(w, (int)r->hour)
                   ? TR_TEXT_DIM : TR_HEADING));
    if (t == NULL) {
        buf[0] = 0;
        put(w, x, y, width - x, goes_on(w, (int)r->hour) ? "|" : "",
            sel && scr_caps()->colors ? tui_attr(TR_TEXT_SEL) : a);
        return;
    }
    cl_span(t, buf, sizeof buf);
    put(w, x, y, TIME_W, buf, sel ? tui_attr(TR_TEXT_SEL) : a);
    x += TIME_W;
    if (sel && scr_caps()->colors)
        a = tui_attr(TR_TEXT_SEL);
    put(w, x, y, 1, "", a);
    x++;
    long_text(w, t, width - x, buf, sizeof buf);
    put(w, x, y, width - x, buf, a);
}

/* The event of the highlighted row at the right of the day. */
static void paint_details(const ClWin *w, int x)
{
    int width = tui_win_width(w->win) - x, h = tui_win_height(w->win);
    int y = CL_HEAD, i, n;
    const ClItem *t = cl_marked(w);
    ScrAttr a = tui_attr(TR_TEXT);
    const char *s, *next;
    char *buf = t != NULL ? (char *)mem_palloc(REC_TEXT_MAX + 1) : NULL;

    for (i = 0; buf != NULL && y < h &&
         cl_line(w->cal[t->cal], t->no, t->day, w->ncal > 1, i, buf,
                 REC_TEXT_MAX + 1); i++)
        for (s = buf; s != NULL && y < h; s = next, y++) {
            n = tui_wrap(s, width, &next);
            tw_putn(w->win, x, y, (const u8 *)s, n,
                    i == 0 ? tui_attr(TR_HEADING) : a);
            tw_fill(w->win, x + n, y, width - n, 1, ' ', a);
        }
    mem_pfree(buf);
    if (y < h)
        tw_fill(w->win, x, y, width, h - y, ' ', a);
}

static void paint_rows(const ClWin *w, int y0, int y1)
{
    int right = cl_right(w), width, x0, x1, y;
    const int lead = cl_lead(w);

    width = right ? right - 2 : tui_win_width(w->win);
    tw_dirty_cols(w->win, &x0, &x1);
    if (x0 < width)
        for (y = GUS_MAX(y0, CL_HEAD); y < y1; y++) {
            if (y < (int)w->fill || w->nrows == 0) {
                row_line(w, (int)w->top + y - CL_HEAD, y, lead, width);
                if (lead)
                    rec_peer_put(w->win, 0, y,
                                 cl_row_mark(w, (int)w->top + y - CL_HEAD));
            } else
                put(w, 0, y, width, "", tui_attr(TR_TEXT));
        }
    if (right == 0 || x1 <= width || y1 <= CL_HEAD)
        return;
    y = tui_win_height(w->win) - CL_HEAD;
    tw_fill(w->win, width, CL_HEAD, 1, y, SG_VLINE, tui_attr(TR_TEXT_DIM));
    tw_fill(w->win, width + 1, CL_HEAD, 1, y, ' ', tui_attr(TR_TEXT));
    paint_details(w, right);
}

/* ================= all ================= */

void cl_paint(TuiWin *win)
{
    const ClWin *w = (const ClWin *)tui_win_data(win);
    int y0, y1, y, off, x, cw, ch, x0, x1;

    tw_dirty_rows(win, &y0, &y1);
    tw_dirty_cols(win, &x0, &x1);
    if (y0 < CL_HEAD)
        paint_head(w);
    if (w->view == CL_DAY || w->view == CL_AGENDA) {
        paint_rows(w, y0, y1);
        return;
    }
    if (w->view == CL_MONTH) {
        for (y = GUS_MAX(y0, CL_HEAD); y < y1; y++) {
            if (y < CL_HEAD + NAMES)
                month_names(w);
            else
                month_line(w, y);
        }
        return;
    }
    for (off = 0; off < 7; off++) {
        cl_cell(w, off, &x, &y, &cw, &ch);
        if (y < y1 && y + ch > y0 && x < x1 && x + cw > x0)
            week_day(w, off, y0, y1);
    }
    cl_cell(w, 0, &x, &y, &cw, &ch);
    x = cw;
    if (x0 <= x && x1 > x)
        tw_fill(win, x, CL_HEAD, 1, tui_win_height(win) - CL_HEAD, SG_VLINE,
                tui_attr(TR_TEXT_DIM));
    x = 2 * cw + 1;
    if (x < tui_win_width(win) && x < x1)
        tw_fill(win, x, CL_HEAD, tui_win_width(win) - x,
                tui_win_height(win) - CL_HEAD, ' ', tui_attr(TR_TEXT));
}

int cl_hit(const ClWin *w, int x, int y, int *pick)
{
    int off, cx, cy, cw, ch, days = w->view == CL_MONTH ? w->g.days : 7;

    for (off = 0; off < days; off++) {
        cl_cell(w, off, &cx, &cy, &cw, &ch);
        if (x < cx || x >= cx + cw || y < cy || y >= cy + ch)
            continue;
        *pick = -1;
        if (w->view == CL_WEEK && y > cy) {
            *pick = first_line(w, off, ch - 1) + y - cy - 1;
            if (*pick >= (int)cl_day_count(&w->g, off))
                *pick = -1;
        }
        return off;
    }
    return -1;
}
