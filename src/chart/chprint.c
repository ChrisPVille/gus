/* chprint.c -- charts drawn with lines, areas and text on a page (PR-10).
 *
 * All places are whole tenths of a point: that is the unit of PCL, and what
 * remains of a value's last digits after rounding is the same everywhere.
 * Series differ by shades of grey and by the shape of their points, since
 * most printers are black. */
#include "ch_int.h"
#include "scr_int.h"
#include "gusmem.h"
#include "guscore.h"
#include <string.h>

#define NAME 32
#define THIN 250L               /* lines, in 1/1000 pt */
#define FINE 500L
#define THICK 1000L
#define TALL 2                  /* points of a mark from its middle */

static const u8 greys[CH_WEDGES] = {
    80, 45, 15, 65, 30, 92, 55, 8, 73, 38, 22, 60
};

static int line(ChDraw *w, int x0, int y0, int x1, int y1, PrLen thick)
{
    return w->o->drv->rule(w->o, (w->left + x0) * 100, (w->top + y0) * 100,
                           (w->left + x1) * 100, (w->top + y1) * 100, thick);
}

static int area(ChDraw *w, PrLen *xy, int n, int grey, PrLen thick)
{
    int i;

    if (w->o->drv->area == NULL)
        return GE_OK;
    for (i = 0; i < 2 * n; i += 2) {
        xy[i] = (w->left + xy[i]) * 100;
        xy[i + 1] = (w->top + xy[i + 1]) * 100;
    }
    return w->o->drv->area(w->o, xy, n, grey, thick);
}

static int box(ChDraw *w, int x, int y, int wide, int high, int grey)
{
    PrLen xy[8];

    xy[0] = xy[6] = x;
    xy[2] = xy[4] = x + wide;
    xy[1] = xy[3] = y;
    xy[5] = xy[7] = y + high;
    return area(w, xy, 4, grey, FINE);
}

/* ================= text ================= */

static int width(const ChDraw *w, const char *s, int bold)
{
    const PrLen size = (PrLen)w->font * (bold ? 130 : 100);
    const int font = bold ? PR_HELV + PR_F_BOLD : PR_HELV;
    const u16 n = (u16)strlen(s);

    return (int)(((w->o->width != NULL
                   ? w->o->width(w->o, font, size, n)
                   : pr_text_width(font, size, (const u8 *)s, n)) + 99) / 100);
}

/* Shortens s until it is not wider than room. Returns its width. */
static int fit(const ChDraw *w, char *s, int room, int bold)
{
    int n = (int)strlen(s), is = width(w, s, bold);

    while (n > 0 && is > room) {
        s[--n] = 0;
        is = width(w, s, bold);
    }
    return is;
}

/* s with its left end (how 0), middle (1) or right end (2) at x. */
static int text(ChDraw *w, int x, int y, const char *s, int how, int bold)
{
    const u16 n = (u16)strlen(s);

    if (n == 0)
        return GE_OK;
    x -= how ? width(w, s, bold) / (3 - how) : 0;
    return w->o->drv->text(w->o, (w->left + x) * 100, (w->top + y) * 100,
                           bold ? PR_HELV + PR_F_BOLD : PR_HELV,
                           (PrLen)w->font * (bold ? 130 : 100),
                           (const u8 *)s, n);
}

/* From the middle of a line of text down to its baseline. */
static int drop(const ChDraw *w)
{
    return w->font * 35 / 100;
}

/* ================= axes ================= */

static int foot(const ChDraw *w)
{
    return w->py + w->ph;
}

static int value_axis(ChDraw *w)
{
    char buf[NAME];
    int k, wide = 0, y, rc;
    i32 at;

    rc = ch_axis(&w->y, &w->lo, &w->hi, w->d,
                 w->d->kind == CH_BAR ? CH_ZERO_IN : CH_ZERO_NEAR,
                 GUS_MIN(w->ph / (2 * w->line), 10), w->ph);
    if (rc != GE_OK)
        return rc;
    for (k = 0; k < w->y.count; k++) {
        (void)ch_tick(&w->y, k, w->d->fmt, NULL, buf, sizeof buf);
        y = width(w, buf, 0);
        wide = GUS_MAX(wide, y);
    }
    w->px = wide + w->font / 2;
    w->pw = (int)w->width - w->px - w->font / 2;
    if (w->pw < 6 * w->font)
        return GE_TOOBIG;
    w->zero = (int)ch_axis_at(&w->y, &fm_zero);
    if (w->zero >= w->ph && w->d->kind != CH_BAR)
        w->zero = 0;
    for (k = 0; rc == GE_OK && k < w->y.count; k++) {
        (void)ch_tick(&w->y, k, w->d->fmt, &at, buf, sizeof buf);
        y = foot(w) - (int)at;
        rc = text(w, wide, y + drop(w), buf, 2, 0);
        if (rc == GE_OK && (int)at != w->zero)
            rc = line(w, w->px, y, w->px + w->pw, y, THIN);
    }
    if (rc == GE_OK)
        rc = line(w, w->px, w->py, w->px, foot(w), FINE);
    if (rc == GE_OK)
        rc = line(w, w->px, foot(w) - w->zero, w->px + w->pw,
                  foot(w) - w->zero, FINE);
    return rc;
}

static int x_axis(ChDraw *w)
{
    char buf[NAME];
    int k, x, n, end = -w->font;
    i32 at;
    int rc = ch_axis(&w->x, &w->xlo, &w->xhi, NULL, CH_ZERO_NEAR,
                     GUS_MAX(1, GUS_MIN(w->pw / (5 * w->font), 10)), w->pw);

    for (k = 0; rc == GE_OK && k < w->x.count; k++) {
        (void)ch_tick(&w->x, k, w->d->xfmt, &at, buf, sizeof buf);
        x = w->px + (int)at;
        rc = line(w, x, foot(w) - w->zero, x, foot(w) - w->zero + 30, FINE);
        n = width(w, buf, 0);
        if (rc != GE_OK || x - n / 2 < end + w->font / 2)
            continue;
        rc = text(w, x, foot(w) + w->line, buf, 1, 0);
        end = x + n / 2;
    }
    return rc;
}

/* ================= layout ================= */

/* Where the legend goes: below the plot in columns; right of a pie. */
static int legend_rows(ChDraw *w)
{
    char buf[NAME];
    int s, n, wide = 0;
    const int pie = w->d->kind == CH_PIE;
    const int count = pie ? w->nwedge : w->series;

    w->legend = w->lcols = 0;
    if (!(w->d->flags & CH_F_LEGEND) || count == 0)
        return 0;
    for (s = 0; s < count; s++) {
        if (pie)
            ch_wedge_name(w, s, buf, sizeof buf);
        else
            ch_series_name(w, s, buf, sizeof buf);
        n = width(w, buf, 0);
        wide = GUS_MAX(wide, n);
    }
    wide += 3 * w->font;
    if (pie) {
        w->legend = GUS_MIN(wide, (int)w->width / 2);
        return 0;
    }
    w->legend = GUS_MIN(wide, (int)w->width);
    w->lcols = GUS_MIN((int)w->width / w->legend, count);
    return (count + w->lcols - 1) / w->lcols;
}

static int layout(ChDraw *w)
{
    const ChDesc *d = w->d;
    const int pie = d->kind == CH_PIE;
    char buf[sizeof d->title];
    int rc = GE_OK, bottom = (int)w->height, rows, y = 0;

    w->font = (int)(GUS_MIN(w->height, w->width) / 28);
    w->font = GUS_MAX(60, GUS_MIN(w->font, 100)) / 5 * 5;
    w->line = w->font * 5 / 4;
    if (d->title[0]) {
        strcpy(buf, d->title);
        (void)fit(w, buf, (int)w->width, 1);
        y = w->line * 3 / 2;
        rc = text(w, (int)w->width / 2, y - w->line / 3, buf, 1, 1);
        y += w->line / 2;
    }
    rows = legend_rows(w);
    if (pie) {
        w->py = y + w->line;
        w->ph = bottom - w->line - w->py;
        w->pw = (int)w->width - w->legend;
        return rc != GE_OK ? rc : w->ph < 4 * w->line ||
            w->pw < 4 * w->line ? GE_TOOBIG : GE_OK;
    }
    if (rc == GE_OK && d->ytitle[0]) {
        y += w->line;
        strcpy(buf, d->ytitle);
        (void)fit(w, buf, (int)w->width, 0);
        rc = text(w, 0, y - w->line / 4, buf, 0, 0);
    }
    if (rows)
        bottom -= rows * w->line + w->line / 2;
    if (d->xtitle[0])
        bottom -= w->line;
    bottom -= w->line * 3 / 2;          /* the categories */
    w->py = y + w->line / 2;
    w->ph = bottom - w->py;
    if (rc != GE_OK)
        return rc;
    if (w->ph < 3 * w->line)
        return GE_TOOBIG;
    rc = value_axis(w);
    if (rc == GE_OK && d->kind == CH_SCATTER)
        rc = x_axis(w);
    if (rc == GE_OK && d->xtitle[0]) {
        strcpy(buf, d->xtitle);
        (void)fit(w, buf, w->pw, 0);
        rc = text(w, w->px + w->pw / 2, foot(w) + w->line * 9 / 4, buf, 1, 0);
    }
    return rc;
}

/* ================= categories ================= */

static int longest(ChDraw *w)
{
    const u32 n = w->data->points;
    const int most = 10 * w->font;
    char buf[NAME];
    int len;

    if (w->d->kind >= CH_SCATTER)
        return 1;
    if (n > 200) {
        w->longest = (u16)most;
        w->i = (u16)n;
    } else {
        *buf = 0;
        w->data->label(w->data->ctx, w->i, buf, sizeof buf);
        len = GUS_MIN(width(w, buf, 0), most);
        w->longest = (u16)GUS_MAX((int)w->longest, len);
        w->i++;
    }
    if (w->i < n)
        return 0;
    w->every = (u16)(((u32)(w->longest + (u16)w->font / 2) * n +
                      (u16)w->pw - 1) / (u16)w->pw);
    w->every = (u16)GUS_MAX(w->every, 1);
    return 1;
}

static int label(ChDraw *w)
{
    char buf[NAME];
    int rc;
    u32 next;

    if (w->d->kind >= CH_SCATTER)
        return 1;
    *buf = 0;
    w->data->label(w->data->ctx, w->i, buf, sizeof buf);
    (void)fit(w, buf, (int)w->longest, 0);
    rc = text(w, w->px + ch_middle(w, w->i), foot(w) + w->line, buf, 1, 0);
    if (rc != GE_OK)
        return rc;
    next = (u32)w->i + w->every;
    w->i = (u16)GUS_MIN(next, w->data->points);
    return w->i >= w->data->points;
}

/* ================= the plot ================= */

static int bar(ChDraw *w, const FmNum *v)
{
    const u32 n = w->data->points;
    const int x = (int)((u32)w->i * (u16)w->pw / n);
    const int slot = (int)(((u32)w->i + 1) * (u16)w->pw / n) - x;
    const int wide = GUS_MAX((slot - slot / 5) / w->series, 1);
    const int at = (int)ch_axis_at(&w->y, v);
    const int top = GUS_MAX(at, w->zero), low = GUS_MIN(at, w->zero);

    if (top == low)
        return GE_OK;
    return box(w, w->px + x + (slot - wide * w->series) / 2 + wide * w->s,
               foot(w) - top, wide, top - low, greys[w->s]);
}

/* The shape of a point: 2 to 8 corners in units of a quarter of its size. */
static int mark(ChDraw *w, int x, int y)
{
    static const i8 shape[CH_SERIES][13] = {
        { 4, -4, -4, 4, -4, 4, 4, -4, 4 },              /* square */
        { 4, 0, -6, 6, 0, 0, 6, -6, 0 },                /* diamond */
        { 3, 0, -6, 5, 4, -5, 4 },                      /* triangle */
        { 6, -2, -5, 2, -5, 5, 0, 2, 5, -2, 5, -5, 0 }, /* round */
        { 3, 0, 6, 5, -4, -5, -4 },                     /* on its tip */
        { 4, -2, -6, 2, -6, 2, 6, -2, 6 }               /* upright */
    };
    static const u8 grey[CH_SERIES] = { 100, 40, 70, 15, 100, 55 };
    const i8 *p = shape[w->s];
    PrLen xy[12];
    int i, n = *p++;

    for (i = 0; i < n; i++) {
        xy[2 * i] = x + *p++ * w->font / 25;
        xy[2 * i + 1] = y + *p++ * w->font / 25;
    }
    return area(w, xy, n, grey[w->s], FINE);
}

/* Draws the mark of the point before: it goes over both of its lines. */
static int flush(ChDraw *w)
{
    if (!w->lastr)
        return GE_OK;
    w->lastr = 0;
    return mark(w, w->lastx, w->lasty);
}

static int point(ChDraw *w, const FmNum *v)
{
    const int y = foot(w) - (int)ch_axis_at(&w->y, v);
    FmNum xv;
    int x, rc;

    if (w->d->kind == CH_SCATTER) {
        rc = w->data->value(w->data->ctx, CH_X, w->i, &xv);
        if (rc <= 0 || !ch_axis_in(&w->y, v))
            return rc;
        return mark(w, w->px + (int)ch_axis_at(&w->x, &xv), y);
    }
    x = w->px + ch_middle(w, w->i);
    rc = w->lastx >= 0 ? line(w, w->lastx, w->lasty, x, y, THICK) : GE_OK;
    if (rc == GE_OK)
        rc = flush(w);
    w->lastx = x;
    w->lasty = y;
    w->lastr = ch_axis_in(&w->y, v);
    return rc;
}

/* A wedge: its middle, then the arc in steps of 1/64 of a circle. */
static int wedge(ChDraw *w)
{
    const int k = (int)w->i, half = GUS_MIN(w->pw, w->ph) / 2;
    const int r = half - half / 10;
    const int cx = w->pw / 2, cy = w->py + w->ph / 2;
    const u16 from = (u16)(k ? w->edge[k - 1] : 0), to = w->edge[k];
    char pct[8];
    u16 a = from;
    int n = 0, rc;

    if (w->nwedge > 1) {
        w->xy[n++] = cx;
        w->xy[n++] = cy;
    }
    for (;;) {
        w->xy[n++] = cx + ((i32)ch_sin(a) * r + 8192) / 16384;
        w->xy[n++] = cy - ((i32)ch_sin((u16)(a + 0x4000U)) * r + 8192) /
            16384;
        if (a == to)
            break;
        a = (u16)(to - a > 0x400 ? a + 0x400 : to);
    }
    rc = area(w, w->xy, n / 2, greys[k], FINE);
    if (rc == GE_OK && w->pct[k] >= 3 && w->nwedge > 1) {
        a = (u16)(from + (u16)(to - from) / 2);
        gus_fmt(pct, sizeof pct, "%u%%", (unsigned)w->pct[k]);
        n = r + w->font * 3 / 2;
        rc = text(w, cx + (int)((i32)ch_sin(a) * n / 16384),
                  cy - (int)((i32)ch_sin((u16)(a + 0x4000U)) * n / 16384) +
                  drop(w), pct, 1, 0);
    }
    return rc != GE_OK ? rc : ++w->i >= w->nwedge;
}

static int plot(ChDraw *w)
{
    FmNum v;
    int rc;

    if (w->d->kind == CH_PIE)
        return wedge(w);
    rc = w->data->value(w->data->ctx, w->s, w->i, &v);
    if (rc > 0) {
        rc = w->d->kind == CH_BAR ? bar(w, &v) : point(w, &v);
    } else if (rc == 0) {       /* a gap in the line */
        rc = flush(w);
        w->lastx = -1;
    }
    if (rc == GE_OK && w->i + 1 == w->data->points)
        rc = flush(w);
    return rc != GE_OK ? rc : ch_next_point(w);
}

/* ================= legend ================= */

static int legend(ChDraw *w)
{
    const int pie = w->d->kind == CH_PIE, k = (int)w->i;
    const int count = pie ? w->nwedge : w->series;
    char buf[NAME];
    int x, y, f = w->font, rc;

    if (w->legend == 0)
        return 1;
    if (pie) {
        x = (int)w->width - w->legend + f;
        y = w->py + (w->ph - count * w->line * 3 / 2) / 2 +
            k * w->line * 3 / 2 + w->line;
        ch_wedge_name(w, k, buf, sizeof buf);
    } else {
        x = ((int)w->width - w->lcols * w->legend) / 2 +
            k % w->lcols * w->legend + f / 2;
        y = (int)w->height - w->line / 4 -
            (count - 1) / w->lcols * w->line + k / w->lcols * w->line;
        ch_series_name(w, k, buf, sizeof buf);
    }
    if (pie || w->d->kind == CH_BAR) {
        rc = box(w, x, y - f * 7 / 10, f, f * 7 / 10, greys[k]);
    } else {
        w->s = (u8)k;
        rc = w->d->kind == CH_LINES
            ? line(w, x - f / 4, y - drop(w), x + f * 5 / 4, y - drop(w),
                   THICK) : GE_OK;
        if (rc == GE_OK)
            rc = mark(w, x + f / 2, y - drop(w));
    }
    (void)fit(w, buf, w->legend - f * 5 / 2, 0);
    if (rc == GE_OK)
        rc = text(w, x + f * 8 / 5, y, buf, 0, 0);
    return rc != GE_OK ? rc : ++w->i >= (u16)count;
}

int ch_print_phase(ChDraw *w)
{
    int rc;

    switch (w->phase) {
    case CP_LAYOUT:
        rc = layout(w);
        return rc == GE_OK ? 1 : rc;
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

/* ================= fixed pitch ================= */

/* A printer with characters only: its rows, from the top. */
static int print_text(ChDraw *w, const ChDesc *d, const ChData *data,
                      PrOut *o, PrLen x, PrLen y, PrLen width, PrLen height)
{
    const PrLen cw = pr_cell_w(o->page), ch = pr_cell_h(o->page);
    PrLen cols = width / cw, rows = height / ch;
    ChCanvas c;
    u16 i, n;
    int r, a, b, rc;
    u8 *p;

    cols = GUS_MIN(cols, 200L);
    rows = GUS_MIN(rows, 100L);
    if (cols < 1 || rows < 1)
        return GE_TOOBIG;
    n = (u16)(cols * rows);
    c.cols = (int)cols;
    c.rows = (int)rows;
    c.ch = mem_palloc(n);
    c.look = mem_palloc(n);
    rc = GE_NOMEM;
    if (c.ch != NULL && c.look != NULL) {
        ch_cells_begin(w, d, data, &c);
        while ((rc = ch_step(w, 100)) == 1)
            ;
        for (i = 0; i < n; i++)
            if (c.ch[i] < 32)
                c.ch[i] = (u8)scr_sg_ascii[c.ch[i]];
    }
    for (r = 0; rc == GE_OK && r < c.rows; r++) {
        p = c.ch + (u16)((u16)r * (u16)c.cols);
        for (b = c.cols; b > 0 && p[b - 1] == ' '; b--)
            ;
        for (a = 0; a < b && p[a] == ' '; a++)
            ;
        if (a < b)
            rc = o->drv->text(o, x + a * cw, y + r * ch + ch * 3 / 4,
                              PR_COURIER, ch, p + a, (u16)(b - a));
    }
    mem_pfree(c.ch);
    mem_pfree(c.look);
    return rc;
}

int ch_print(const ChDesc *d, const ChData *data, PrOut *o, PrLen x, PrLen y,
             PrLen width, PrLen height)
{
    ChDraw *w = mem_palloc(sizeof *w);
    int rc;

    if (w == NULL)
        return GE_NOMEM;
    if (o->drv->fixed_pitch) {
        rc = print_text(w, d, data, o, x, y, width, height);
    } else {
        ch_print_begin(w, d, data, o, x, y, width, height);
        while ((rc = ch_step(w, 100)) == 1)
            ;
    }
    mem_pfree(w);
    return rc;
}
