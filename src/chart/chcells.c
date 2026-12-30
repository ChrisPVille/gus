/* chcells.c -- charts of character cells.
 *
 * From the top: the title, the title of the value axis, the plot with the
 * numbers left of it, the categories, the title of their axis, the legend.
 * What does not leave three rows for the plot is left out, the last things
 * first. A row of the plot is a step of the value axis, so the top of a bar
 * is in the row of its number.
 *
 * A line goes from column to column with line-drawing characters. Its
 * points are drawn over all lines, so that they can be told apart without
 * colours. */
#if defined(__GNUC__) && !defined(__clang__)
/* The bars of a chart are narrow: a call of memset costs more than a loop. */
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif
#include "ch_int.h"
#include "gusscr.h"
#include "guscore.h"
#include <string.h>

#define MIN_ROWS 3              /* of the plot */
#define MIN_COLS 8
#define NAME 24                 /* bytes of a label or name */

/* How series and wedges are filled: apart in ASCII and without colours. */
static const u8 fills[CH_WEDGES + 1] = {
    SG_BLOCK, SG_SHADE, '/', '=', 'x', 'o', '+', '-', '%', '*', '.', '~', 0
};
static const char marks[CH_SERIES + 1] = "*ox#@%";

/* ================= the canvas ================= */

static void put(ChDraw *w, int x, int y, u8 ch, u8 look)
{
    const u16 at = (u16)((u16)y * (u16)w->c.cols + (u16)x);

    if (x < 0 || y < 0 || x >= w->c.cols || y >= w->c.rows)
        return;
    w->c.ch[at] = ch;
    w->c.look[at] = look;
}

static void row(ChDraw *w, int x, int y, int n, u8 ch, u8 look)
{
    u16 at;

    if (x < 0) {
        n += x;
        x = 0;
    }
    n = GUS_MIN(n, w->c.cols - x);
    if (n <= 0 || y < 0 || y >= w->c.rows)
        return;
    at = (u16)((u16)y * (u16)w->c.cols + (u16)x);
    memset(w->c.ch + at, ch, (u16)n);
    memset(w->c.look + at, look, (u16)n);
}

/* The n columns from x in the rows y0..y1, all of them on the canvas. */
static void block(ChDraw *w, int x, int y0, int y1, int n, u8 ch, u8 look)
{
    const u16 skip = (u16)(w->c.cols - n);
    u8 *c, *l;
    int k;

    if (y0 > y1 || n <= 0)
        return;
    k = (int)((u16)y0 * (u16)w->c.cols + (u16)x);
    c = w->c.ch + (u16)k;
    l = w->c.look + (u16)k;
    for (; y0 <= y1; y0++, c += skip, l += skip)
        for (k = n; k > 0; k--) {
            *c++ = ch;
            *l++ = look;
        }
}

/* At most n characters of s. Returns how many. */
static int text(ChDraw *w, int x, int y, const char *s, int n, u8 look)
{
    int k;

    for (k = 0; s[k] && k < n; k++)
        put(w, x + k, y, (u8)s[k], look);
    return k;
}

static void center(ChDraw *w, int x, int n, int y, const char *s, u8 look)
{
    const int len = GUS_MIN((int)strlen(s), n);

    (void)text(w, x + (n - len) / 2, y, s, len, look);
}

/* The row of the plot for a place on the value axis. */
static int row_of(const ChDraw *w, int at)
{
    return w->py + w->ph - 1 - at;
}

/* ================= axes ================= */

/* The value axis, a number in each step: they are asked for twice, first for
 * their width. */
static int value_axis(ChDraw *w)
{
    return ch_axis(&w->y, &w->lo, &w->hi, w->d,
                   w->d->kind == CH_BAR ? CH_ZERO_IN : CH_ZERO_NEAR,
                   GUS_MIN((w->ph - 1) / 2, 10), w->ph - 1);
}

static void measure_tick(ChDraw *w)
{
    char buf[NAME];
    const u16 n = ch_tick(&w->y, (int)w->i, w->d->fmt, NULL, buf, sizeof buf);

    w->longest = GUS_MAX(w->longest, n);
}

/* The line, when the width of the numbers is known. */
static int value_line(ChDraw *w)
{
    int k;

    w->px = GUS_MIN((int)w->longest, w->c.cols / 3) + 1;
    w->pw = w->c.cols - w->px - 1;
    if (w->pw < MIN_COLS)
        return GE_TOOBIG;
    w->zero = (int)ch_axis_at(&w->y, &fm_zero);
    if (w->zero >= w->ph - 1 && w->ph > 1 && w->d->kind != CH_BAR)
        w->zero = 0;            /* all is below 0: the line is at the foot */
    for (k = 0; k < w->ph; k++)
        put(w, w->px - 1, w->py + k, SG_VLINE, CH_L_AXIS);
    row(w, w->px, row_of(w, w->zero), w->pw, SG_HLINE, CH_L_AXIS);
    put(w, w->px - 1, row_of(w, w->zero),
        (u8)(w->zero ? SG_LTEE : SG_LLCORNER), CH_L_AXIS);
    return GE_OK;
}

static void value_tick(ChDraw *w)
{
    char buf[NAME];
    const int wide = w->px - 1;
    i32 at;
    int n = (int)ch_tick(&w->y, (int)w->i, w->d->fmt, &at, buf, sizeof buf);

    n = GUS_MIN(n, wide);
    (void)text(w, wide - n, row_of(w, (int)at), buf, n, CH_L_TEXT);
    put(w, wide, row_of(w, (int)at),
        (u8)((int)at != w->zero ? SG_RTEE : at ? SG_CROSS : SG_BTEE),
        CH_L_AXIS);
}

/* The axis for x of a scatter chart. */
static int x_axis(ChDraw *w)
{
    w->lastr = 0;               /* where the number before ends */
    return ch_axis(&w->x, &w->xlo, &w->xhi, NULL, CH_ZERO_NEAR,
                   GUS_MAX(1, GUS_MIN(w->pw / 10, 10)), w->pw - 1);
}

static void x_tick(ChDraw *w)
{
    char buf[NAME];
    i32 at;
    const int n = (int)ch_tick(&w->x, (int)w->i, w->d->xfmt, &at, buf,
                               sizeof buf);
    int x = w->px + (int)at - n / 2;

    put(w, w->px + (int)at, row_of(w, w->zero), SG_TTEE, CH_L_AXIS);
    x = GUS_MIN(x, w->c.cols - n);
    if (x < w->lastr)
        return;
    (void)text(w, x, w->py + w->ph, buf, n, CH_L_TEXT);
    w->lastr = x + n + 1;
}

/* ================= pie ================= */

/* Columns for the names of the wedges. */
static int pie_names(ChDraw *w)
{
    char buf[NAME];
    int k, wide = 0;

    if (!(w->d->flags & CH_F_LEGEND))
        return 0;
    for (k = 0; k < w->nwedge; k++) {
        ch_wedge_name(w, k, buf, sizeof buf);
        wide = GUS_MAX(wide, (int)strlen(buf));
    }
    return GUS_MIN(wide + 9, w->c.cols / 2);
}

/* The wedge at a place, from the centre. */
static int wedge_at(const ChDraw *w, int x, int y)
{
    const u16 a = ch_angle((i16)x, (i16)y);
    int k = 0;

    while (k < w->nwedge - 1 && a >= w->edge[k])
        k++;
    return k;
}

/* Cells x0..x1 of a row, all on one side of the centre. The angle only grows
 * or only falls there: if both ends are in one wedge, all is. */
static void pie_part(ChDraw *w, int x0, int x1, int y, int k0, int k1)
{
    int mid, k;

    while (k0 != k1 && x1 - x0 > 2) {
        mid = x0 + ((x1 - x0) / 4) * 2;
        k = wedge_at(w, mid, y);
        pie_part(w, x0, mid, y, k0, k);
        x0 = mid;
        k0 = k;
    }
    row(w, w->px + (x0 + w->pw) / 2, w->py + (int)w->i,
        k0 == k1 ? (x1 - x0) / 2 + 1 : 1, fills[k0], (u8)(CH_L_SERIES + k0));
    if (k0 != k1)
        put(w, w->px + (x1 + w->pw) / 2, w->py + (int)w->i, fills[k1],
            (u8)(CH_L_SERIES + k1));
}

/* One row of the circle. A cell is twice as high as wide; lengths are in
 * half columns. */
static int pie_row(ChDraw *w)
{
    const int r = GUS_MIN(w->pw, 2 * w->ph);
    const int y = 2 * (2 * w->i + 1 - w->ph);
    const i32 most = (i32)(i16)r * (i16)r - (i32)(i16)y * (i16)y;
    int x = 1 - w->pw, first;

    while (x <= 0 && (i32)(i16)x * (i16)x > most)
        x += 2;
    if (x <= 0) {
        /* x..-x; the middle, if there is one, belongs to the right side */
        first = w->pw % 2 ? 0 : 1;
        if (x < 0)
            pie_part(w, x, first - 2, y, wedge_at(w, x, y),
                     wedge_at(w, first - 2, y));
        pie_part(w, first, -x, y, wedge_at(w, first, y), wedge_at(w, -x, y));
    }
    return ++w->i >= (u16)w->ph;
}

static int pie_legend(ChDraw *w)
{
    const int k = w->i, x = w->c.cols - w->legend;
    char buf[NAME], pct[8];
    int n, gap;

    if (w->legend == 0)
        return 1;
    gap = w->ph >= 2 * w->nwedge ? 2 : 1;
    n = w->py + (w->ph - gap * (w->nwedge - 1)) / 2;
    n = GUS_MAX(n, w->py) + gap * k;
    row(w, x + 1, n, 2, fills[k], (u8)(CH_L_SERIES + k));
    ch_wedge_name(w, k, buf, sizeof buf);
    gus_fmt(pct, sizeof pct, "%3u%%", (unsigned)w->pct[k]);
    (void)text(w, x + 4, n, buf, w->legend - 9, CH_L_TEXT);
    (void)text(w, w->c.cols - 4, n, pct, 4, CH_L_TEXT);
    return ++w->i >= w->nwedge;
}

/* ================= layout ================= */

/* The places of all, and the titles. */
static int places(ChDraw *w)
{
    const ChDesc *d = w->d;
    const int pie = d->kind == CH_PIE;
    int top = 0, foot = pie ? 0 : 1, title, ytitle = 0, xtitle = 0;
    int legend = 0;

#define ROOM(want) ((want) && w->c.rows - top - foot > MIN_ROWS)
    title = ROOM(d->title[0]);
    top += title;
    if (!pie) {
        legend = ROOM(d->flags & CH_F_LEGEND);
        foot += legend;
        xtitle = ROOM(d->xtitle[0]);
        foot += xtitle;
        ytitle = ROOM(d->ytitle[0]);
        top += ytitle;
    }
#undef ROOM
    if (title)
        center(w, 0, w->c.cols, 0, d->title, CH_L_TITLE);
    if (title && w->c.rows >= 16) {     /* a row between them */
        if (ytitle)
            (void)text(w, 0, 2, d->ytitle, w->c.cols, CH_L_TEXT);
        top++;
    } else if (ytitle) {
        (void)text(w, 0, title, d->ytitle, w->c.cols, CH_L_TEXT);
    }
    w->py = top;
    w->ph = w->c.rows - top - foot;
    if (w->ph < MIN_ROWS || w->c.cols < MIN_COLS)
        return GE_TOOBIG;
    if (pie) {
        w->legend = pie_names(w);
        w->pw = w->c.cols - w->legend;
        return GE_OK;
    }
    w->legend = legend ? w->c.rows : 0;
    w->lcols = xtitle;                  /* of no other use here */
    return value_axis(w);
}

/* The steps of the layout; w->s says which, w->i counts numbers. Returns 1
 * after the last. */
enum { L_PLACES, L_MEASURE, L_VALUES, L_X };

static int layout(ChDraw *w)
{
    int rc = GE_OK, n = w->y.count;

    switch (w->s) {
    case L_PLACES:
        rc = places(w);
        if (rc != GE_OK || w->d->kind == CH_PIE)
            return rc != GE_OK ? rc : 1;
        w->s = L_MEASURE;
        return 0;
    case L_MEASURE:
        measure_tick(w);
        if (++w->i < (u16)n)
            return 0;
        rc = value_line(w);
        w->longest = 0;                 /* of the categories, then */
        break;
    case L_VALUES:
        value_tick(w);
        if (++w->i < (u16)n)
            return 0;
        if (w->d->kind == CH_SCATTER)
            rc = x_axis(w);
        else
            w->s = L_X;                 /* there is none */
        break;
    default:
        x_tick(w);
        if (++w->i < (u16)w->x.count)
            return 0;
        break;
    }
    if (rc != GE_OK)
        return rc;
    w->i = 0;
    if (++w->s <= L_X)
        return 0;
    if (w->lcols)
        center(w, w->px, w->pw, w->py + w->ph + 1, w->d->xtitle, CH_L_TEXT);
    return 1;
}

/* ================= categories ================= */

/* How long the labels are, for how many of them there is room. */
static int longest(ChDraw *w)
{
    const u16 n = w->data->points;
    char buf[NAME];
    u16 len;
    u32 e;

    if (w->d->kind >= CH_SCATTER)
        return 1;
    if (n > (u16)w->pw) {
        w->longest = 10;
        w->i = n;
    } else {
        *buf = 0;
        w->data->label(w->data->ctx, w->i, buf, sizeof buf);
        len = (u16)strlen(buf);
        w->longest = GUS_MAX(w->longest, len);
        w->i++;
    }
    if (w->i < n)
        return 0;
    len = (u16)(GUS_MIN(w->longest, 10) + 1);
    e = ((u32)len * n + (u16)w->pw - 1) / (u16)w->pw;
    w->every = (u16)GUS_MAX(e, 1);
    return 1;
}

static int label(ChDraw *w)
{
    char buf[NAME];
    int room, n, x;
    u32 next;

    if (w->d->kind >= CH_SCATTER)
        return 1;
    room = (int)((u32)w->every * (u16)w->pw / w->data->points) - 1;
    *buf = 0;
    w->data->label(w->data->ctx, w->i, buf, sizeof buf);
    n = GUS_MIN((int)strlen(buf), GUS_MAX(room, 1));
    x = w->px + ch_middle(w, w->i) - (n - 1) / 2;
    x = GUS_MAX(0, GUS_MIN(x, w->c.cols - n));
    (void)text(w, x, w->py + w->ph, buf, n, CH_L_TEXT);
    next = (u32)w->i + w->every;
    w->i = (u16)GUS_MIN(next, w->data->points);
    return w->i >= w->data->points;
}

/* ================= bars ================= */

static int bar(ChDraw *w, const FmNum *v)
{
    const u16 n = w->data->points;
    const int ns = w->series;
    int x = (int)ch_share(w->i, (u16)w->pw, n), at;
    int slot = (int)ch_share((u32)w->i + 1, (u16)w->pw, n) - x;
    int wide = GUS_MAX((slot - 1) / ns, 1), y, end;

    if (ns == 1 && wide > 3)
        wide -= wide / 4;
    if (wide * ns <= slot)
        x += (slot - wide * ns) / 2 + wide * w->s;
    else if (slot > 0)
        x += w->s * slot / ns;
    at = (int)ch_axis_at(&w->y, v);
    y = GUS_MIN(at, w->zero + 1);
    end = at;
    if (at < w->zero) {
        y = at;
        end = w->zero - 1;
    }
    if (y == w->zero)                   /* the line stays */
        y++;
    wide = GUS_MIN(wide, w->c.cols - w->px - x);
    block(w, w->px + x, row_of(w, end), row_of(w, y), wide, fills[w->s],
          (u8)(CH_L_SERIES + w->s));
    return GE_OK;
}

/* ================= lines and points ================= */

/* A cell of a line; points stay. */
static void line_cell(ChDraw *w, int x, int r, u8 ch)
{
    const u16 at = (u16)((u16)r * (u16)w->c.cols + (u16)(w->px + x));

    if (r < 0 || r >= w->c.rows || w->px + x >= w->c.cols ||
        (w->c.look[at] & CH_L_MARK))
        return;
    w->c.ch[at] = ch;
    w->c.look[at] = (u8)(CH_L_SERIES + w->s);
}

/* From the point before to (x, r): in column k that is (r - r0) * k / dx,
 * rounded, which is added up without a division. */
static void line_to(ChDraw *w, int x, int r)
{
    const int x0 = w->lastx, r0 = w->lasty;
    const int up = r < r0, by = 2 * (up ? r0 - r : r - r0);
    int k, y, p = r0, dx = x - x0, rest = dx, steps = 0;

    for (k = dx > 0 ? 1 : 0; k <= dx; k++) {
        y = r;
        if (dx > 0) {
            for (rest += by; rest >= 2 * dx; rest -= 2 * dx)
                steps++;
            y = up ? r0 - steps : r0 + steps;
        }
        if (y == p) {
            line_cell(w, x0 + k, y, SG_HLINE);
            continue;
        }
        line_cell(w, x0 + k, p, (u8)(y < p ? SG_LRCORNER : SG_URCORNER));
        line_cell(w, x0 + k, y, (u8)(y < p ? SG_ULCORNER : SG_LLCORNER));
        for (p += y < p ? -1 : 1; p != y; p += y < p ? -1 : 1)
            line_cell(w, x0 + k, p, SG_VLINE);
    }
}

static void mark(ChDraw *w, int x, int r)
{
    put(w, w->px + x, r, (u8)marks[w->s],
        (u8)((CH_L_SERIES + w->s) | CH_L_MARK));
}

static int point(ChDraw *w, const FmNum *v)
{
    FmNum xv;
    int x, r, rc;

    r = row_of(w, (int)ch_axis_at(&w->y, v));
    if (w->d->kind == CH_SCATTER) {
        rc = w->data->value(w->data->ctx, CH_X, w->i, &xv);
        if (rc < 0)
            return rc;
        if (rc > 0 && ch_axis_in(&w->y, v))
            mark(w, (int)ch_axis_at(&w->x, &xv), r);
        return GE_OK;
    }
    x = ch_middle(w, w->i);
    if (w->lastx >= 0)
        line_to(w, x, r);
    if (ch_axis_in(&w->y, v))
        mark(w, x, r);
    w->lastx = x;
    w->lasty = r;
    return GE_OK;
}

static int plot(ChDraw *w)
{
    FmNum v;
    int rc;

    if (w->d->kind == CH_PIE)
        return pie_row(w);
    rc = w->data->value(w->data->ctx, w->s, w->i, &v);
    if (rc > 0)
        rc = w->d->kind == CH_BAR ? bar(w, &v) : point(w, &v);
    else if (rc == 0)
        w->lastx = -1;          /* a gap in the line */
    return rc < 0 ? rc : ch_next_point(w);
}

/* ================= legend ================= */

/* All in one row: names get what room there is. */
static int legend(ChDraw *w)
{
    char buf[NAME];
    int s, n, room, x = 0, all = 0, len[CH_SERIES];

    if (w->d->kind == CH_PIE)
        return pie_legend(w);
    if (w->legend == 0)
        return 1;
    for (s = 0; s < w->series; s++) {
        ch_series_name(w, s, buf, sizeof buf);
        len[s] = (int)strlen(buf);
        all += len[s] + 5;
    }
    room = w->c.cols / w->series - 5;
    if (all - 2 > w->c.cols) {
        for (all = 0, s = 0; s < w->series; s++) {
            len[s] = GUS_MAX(GUS_MIN(len[s], room), 1);
            all += len[s] + 5;
        }
    }
    x = GUS_MAX((w->c.cols - all + 2) / 2, 0);
    for (s = 0; s < w->series; s++) {
        ch_series_name(w, s, buf, sizeof buf);
        n = CH_L_SERIES + s;
        if (w->d->kind == CH_BAR)
            row(w, x, w->legend - 1, 2, fills[s], (u8)n);
        else
            put(w, x + 1, w->legend - 1, (u8)marks[s], (u8)n);
        (void)text(w, x + 3, w->legend - 1, buf, len[s], CH_L_TEXT);
        x += len[s] + 5;
    }
    return 1;
}

int ch_cells_phase(ChDraw *w)
{
    switch (w->phase) {
    case CP_LAYOUT:
        return layout(w);
    case CP_LONGEST:
        return longest(w);
    case CP_LABELS:
        return label(w);
    case CP_PLOT:
        return plot(w);
    default:
        return legend(w);
    }
}
