/* cawin.c -- the window of a workbook: the grid, the cursor and the
 * selection, scrolling, the status line.
 *
 *     row 0     the entry line (caline.c)
 *     row 1     the letters of the columns
 *     others    cells, with the numbers of the rows at the left
 *
 * Making the text of a cell takes 20,000 to 40,000 cycles, so each row of the
 * screen is kept as text (CaLine). Moving the cursor only paints from it, and
 * scrolling moves it along; a cell that changes makes its part be done
 * again. */
#include "ca_ui.h"
#include "gusres.h"

CaWin *ca_wins;

/* ================= places ================= */

CaWin *ca_win_of(const CaDoc *d)
{
    CaWin *w;

    for (w = ca_wins; w != NULL && w->d != d; w = w->next)
        ;
    return w;
}

void ca_sel(const CaWin *w, FmRange *r)
{
    r->sheet = w->sheet;
    r->r0 = r->r1 = w->row;
    r->c0 = r->c1 = (u8)w->col;
    if (w->sel) {
        r->r0 = GUS_MIN(w->row, w->arow);
        r->r1 = GUS_MAX(w->row, w->arow);
        r->c0 = (u8)GUS_MIN(w->col, w->acol);
        r->c1 = (u8)GUS_MAX(w->col, w->acol);
    }
    if (w->whole & CW_ROWS) {
        r->c0 = 0;
        r->c1 = FM_COLS - 1;
    }
    if (w->whole & CW_COLS) {
        r->r0 = 0;
        r->r1 = FM_ROWS - 1;
    }
}

void ca_cell_at(const CaWin *w, FmCell *at)
{
    at->sheet = w->sheet;
    at->row = w->row;
    at->col = (u8)w->col;
}

/* What is shown as selected: while pointing, the cells pointed at. */
static void marked(const CaWin *w, FmRange *r)
{
    ca_sel(w, r);
    if (w->mode == CM_POINT)
        ca_range_set(r, w->sheet, GUS_MIN(w->prow, w->parow),
                     GUS_MIN(w->pcol, w->pacol), GUS_MAX(w->prow, w->parow),
                     GUS_MAX(w->pcol, w->pacol));
}

static CaSheet *sheet_of(const CaWin *w)
{
    return ca_sheet(w->d->b, w->sheet);
}

/* The row of the sheet on line i, and the line of a row or -1. */
static u16 row_at(const CaWin *w, u16 i)
{
    return i < w->frow ? i : (u16)(w->top + (i - w->frow));
}

static int line_of(const CaWin *w, u16 row)
{
    if (row < w->frow)
        return row < w->rows ? row : -1;
    if (row < w->top || row - w->top + w->frow >= w->rows)
        return -1;
    return row - w->top + w->frow;
}

/* Which columns are shown where. */
static void columns(CaWin *w)
{
    const CaSheet *s = sheet_of(w);
    u16 x = CA_LABEL, c = w->fcol ? 0 : w->left, n = 0, wide;

    w->full = 0;
    while (n < CA_VCOLS && x < w->width && c < FM_COLS) {
        wide = ca_col_width(s, c);
        w->vcol[n] = (u8)c;
        w->vx[n++] = (u8)x;
        x = (u16)(x + wide);
        if (x <= w->width)
            w->full = (u8)n;
        c++;
        if (c == w->fcol && w->left > c)
            c = w->left;
    }
    w->ncols = (u8)n;
    w->vx[n] = (u8)GUS_MIN(x, w->width);
}

/* The first shown column that is not before col. */
static u16 index_of(const CaWin *w, u16 col)
{
    u16 i;

    for (i = 0; i < w->ncols && w->vcol[i] < col; i++)
        ;
    return i;
}

/* ================= lines ================= */

static void lines_free(CaWin *w)
{
    u16 i;

    for (i = 0; i < CA_VROWS; i++) {
        mem_pfree(w->line[i]);
        w->line[i] = NULL;
    }
}

static int lines_make(CaWin *w)
{
    u16 i;

    for (i = 0; i < w->rows; i++) {
        w->line[i] = mem_palloc((u16)(sizeof(CaLine) + 2 * w->width));
        if (w->line[i] == NULL) {
            w->rows = i;                /* a lower window, then */
            return i > w->frow ? GE_OK : GE_NOMEM;
        }
        w->line[i]->text = (u8 *)(w->line[i] + 1);
        w->line[i]->bad = 1;
        w->line[i]->d0 = 1;
        w->line[i]->d1 = 0;
    }
    return GE_OK;
}

/* Everything is made and painted again. */
static void all_bad(CaWin *w)
{
    u16 i;

    columns(w);
    for (i = 0; i < w->rows; i++)
        w->line[i]->bad = 1;
    tui_win_invalidate(w->win, 0, 1, 0, 0);
}

/* The characters from..n-1 of buf into a line, at x. */
static void put_chars(CaWin *w, CaLine *l, u16 x, const char *buf, u16 n,
                      u8 bits)
{
    u8 *to = l->text + x, *fl = to + w->width, c;

    if (x >= w->width)
        return;
    n = (u16)GUS_MIN(n, w->width - x);
    if (bits) {
        memset(fl, bits, n);
        l->marked = 1;
    }
    while (n--) {
        c = (u8)*buf++;
        *to++ = (u8)(c < ' ' ? ' ' : c);
    }
}

/* The rest of a text that is longer than its cell, shown column i: it goes on
 * over empty cells at its right. It is still in win_text. */
static void put_over(CaWin *w, CaLine *l, u16 i, u16 n, u8 bits)
{
    CaSheet *s = sheet_of(w);
    const u16 from = ca_col_width(s, w->vcol[i]);
    u16 room = from, k;

    for (k = (u16)(i + 1); k < w->ncols && room < n; k++) {
        if (w->vcol[k] != w->vcol[k - 1] + 1 || (l->info[k] & CI_FILLED))
            break;
        l->info[k] = CI_COVER;
        room = (u16)(room + ca_col_width(s, w->vcol[k]));
    }
    n = GUS_MIN(n, room);
    if (n > from)
        put_chars(w, l, (u16)(w->vx[i] + from), ca_room->win_text + from,
                  (u16)(n - from), bits);
}

/* Puts the text of a cell into a line. Returns its length if it is longer
 * than the cell, or 0. */
static u16 put_cell(CaWin *w, CaSheet *s, CaLine *l, u16 i, const CaCell *c,
                    u8 *bits)
{
    char *const buf = ca_room->win_text;
    CaBook *b = w->d->b;
    const CaLook *look;
    const u16 wide = (u16)(i + 1U < w->ncols && w->vcol[i + 1] ==
                           w->vcol[i] + 1 ? w->vx[i + 1] - w->vx[i]
                           : ca_col_width(s, w->vcol[i]));
    u16 x = w->vx[i], n, room, own = c->look;
    int num = c->v.type == FMV_INT || c->v.type == FMV_NUM;
    u8 align, *to;
    const char *from;

    if (own == 0 && s->cols)
        own = ca_look_at(s, w->vcol[i], 0);
    look = ca_look_get(b, own);
    if (num && look->general && look->bits == 0 && wide > 1 &&
        x + wide <= w->width) {         /* most cells */
        room = (u16)(wide - 1);
        n = c->v.type == FMV_NUM ? fm_general(&c->v.u.n, room, buf)
            : (u16)(c->v.u.i >= 0 ? fm_utext((u32)c->v.u.i, buf)
                                  : gus_itoa(c->v.u.i, buf));
        if (n && n <= room) {
            to = l->text + x + (room - n);
            from = buf;
            do
                *to++ = (u8)*from++;
            while (--n);
            *bits = 0;
            return 0;
        }
    }

    /* A number has a blank behind it, to stand off from a text. */
    room = (u16)(num && wide > 1 ? wide - 1 : wide);
    n = ca_show(b, s, w->vcol[i], c, room, buf, FM_TEXT_MAX + 1, &align);
    *bits = (u8)(look->bits & CL_BOLD ? TUI_TA_BOLD : 0);
    if (n > room) {
        l->info[i] |= CI_WANTS;
        put_chars(w, l, x, buf, GUS_MIN(n, wide), *bits);
        return n;
    }
    if (align == FM_ALIGN_RIGHT)
        x = (u16)(x + room - n);
    else if (align == FM_ALIGN_CENTER)
        x = (u16)(x + (wide - n) / 2);
    put_chars(w, l, x, buf, n, *bits);
    return 0;
}

/* Makes the text of the shown columns i0..i1 of a line. */
static void make_line(CaWin *w, CaLine *l, u16 row, u16 i0, u16 i1)
{
    CaSheet *s = sheet_of(w);
    CaWalk walk;
    CaCell c;
    u16 i = i0, x = w->vx[i0], n = (u16)(w->vx[i1 + 1] - x);
    u16 over = 0, was = 0, r, col;      /* a longer text, in column `was` */
    u8 bits = 0;

    if (!l->bad) {
        memset(l->text + x, ' ', n);
        if (l->marked)
            memset(l->text + w->width + x, 0, n);
    }
    memset(l->info + i0, 0, (u16)(i1 - i0 + 1));
    if (s == NULL || s->st.cells == 0)
        return;
    ca_walk_at(&walk, &s->st, row, w->vcol[i0]);
    while (ca_walk(&walk, &r, &col, &c) && r == row) {
        while (i <= i1 && w->vcol[i] < col)
            i++;
        if (i > i1)
            break;
        if (w->vcol[i] != col ||
            (c.v.type == FMV_EMPTY && !(c.flags & CE_CODE)))
            continue;
        l->info[i] = CI_FILLED;
        if (over)
            put_over(w, l, was, over, bits);
        c.code = NULL;
        over = put_cell(w, s, l, i, &c, &bits);
        was = i;
    }
    ca_walk_end(&walk);
    if (over)
        put_over(w, l, was, over, bits);
}

static void renew(CaWin *w, u16 i)
{
    CaLine *l = w->line[i];

    if (w->ncols == 0)
        return;
    if (l->bad) {
        memset(l->text, ' ', w->width);
        memset(l->text + w->width, 0, w->width);
        l->marked = 0;
        make_line(w, l, row_at(w, i), 0, (u16)(w->ncols - 1));
    } else if (l->d0 <= l->d1) {
        make_line(w, l, row_at(w, i), l->d0, l->d1);
    }
    l->bad = 0;
    l->d0 = 1;
    l->d1 = 0;
}

/* Cells of row line i, shown columns i0..i1, have changed: takes in what a
 * longer text may cover or uncover, and asks for painting. */
static void line_bad(CaWin *w, u16 i, u16 i0, u16 i1)
{
    CaLine *l = w->line[i];

    if (!l->bad) {
        if (i0 > 0 && (l->info[i0 - 1] & (CI_WANTS | CI_COVER)))
            i0--;
        while (i0 > 0 && (l->info[i0] & CI_COVER))
            i0--;
        while (i1 + 1 < w->ncols && !(l->info[i1 + 1] & CI_FILLED))
            i1++;
        if (l->d0 <= l->d1) {
            i0 = GUS_MIN(i0, l->d0);
            i1 = GUS_MAX(i1, l->d1);
        }
        l->d0 = (u8)i0;
        l->d1 = (u8)i1;
    }
    tui_win_invalidate(w->win, w->vx[i0], CA_HEAD + i,
                       w->vx[i1 + 1] - w->vx[i0], 1);
}

/* ================= painting ================= */

/* The area of cells on the screen: lines y0..y1-1, shown columns i0..i1-1. */
static int area(const CaWin *w, const FmRange *r, u16 *y0, u16 *y1, u16 *i0,
                u16 *i1)
{
    u16 y;

    for (y = 0; y < w->rows && row_at(w, y) < r->r0; )
        if (y < w->frow)
            y++;
        else
            y = (u16)GUS_MIN(r->r0 - w->top + w->frow, w->rows);
    *y0 = y;
    if (y < w->rows && r->r1 >= w->top &&
        r->r1 - w->top + (u32)w->frow >= w->rows)
        y = w->rows;
    else
        while (y < w->rows && row_at(w, y) <= r->r1)
            y++;
    *y1 = y;
    *i0 = index_of(w, r->c0);
    *i1 = index_of(w, (u16)(r->c1 + 1));
    return *y0 < *y1 && *i0 < *i1;
}

void ca_paint_cells(CaWin *w, const FmRange *r)
{
    u16 y0, y1, i0, i1;

    if (area(w, r, &y0, &y1, &i0, &i1))
        tui_win_invalidate(w->win, w->vx[i0], CA_HEAD + y0,
                           w->vx[i1] - w->vx[i0], y1 - y0);
}

void ca_touched(void *ctx, const FmRange *r, int layout)
{
    CaDoc *d = ctx;
    CaWin *w;
    u16 y, y0, y1, i0, i1;

    d->last = *r;
    if (ca_chart_windows)
        ca_chart_touched(d, r, layout);
    if (layout == CA_PROPERTY)
        return;
    for (w = ca_wins; w != NULL; w = w->next) {
        if (w->d != d)
            continue;
        if (layout)
            w->due = 2;                 /* and look at the sheet again */
        if (r->sheet != w->sheet)
            continue;
        if (layout) {
            all_bad(w);
        } else if (area(w, r, &y0, &y1, &i0, &i1)) {
            for (y = y0; y < y1; y++)
                line_bad(w, y, i0, (u16)(i1 - 1));
        }
        if (w->row >= r->r0 && w->row <= r->r1 && w->col >= r->c0 &&
            w->col <= r->c1)
            w->line_due = 1;
    }
}

/* Characters x0..x1-1 of a line in one state of selection. */
static void put_part(CaWin *w, const CaLine *l, int y, u16 x0, u16 x1,
                     int sel)
{
    const u8 *t = l->text, *fl = l->text + w->width;
    u16 x;
    ScrAttr a;

    if (!l->marked && x0 < x1) {
        tw_putn(w->win, x0, y, t + x0, x1 - x0,
                sel ? tui_text_attr(TUI_TA_SEL) : tui_attr(TR_TEXT));
        return;
    }
    while (x0 < x1) {
        for (x = (u16)(x0 + 1); x < x1 && fl[x] == fl[x0]; x++)
            ;
        a = fl[x0] || sel ? tui_text_attr(fl[x0] | (sel ? TUI_TA_SEL : 0))
                          : tui_attr(TR_TEXT);
        tw_putn(w->win, x0, y, t + x0, x - x0, a);
        x0 = x;
    }
}

static void paint_line(CaWin *w, u16 i, int x0, int x1, const FmRange *sel,
                       u16 s0, u16 s1)
{
    const u16 row = row_at(w, i);
    const int y = CA_HEAD + i;
    CaLine *l = w->line[i];
    char no[CA_LABEL + 1], num[6];
    int n;
    u16 a = (u16)GUS_MAX(x0, CA_LABEL), b = (u16)GUS_MIN(x1, w->width);

    if (l->bad || l->d0 <= l->d1)
        renew(w, i);
    if (x0 < CA_LABEL) {
        memset(no, ' ', CA_LABEL);
        no[CA_LABEL] = 0;
        if (row < FM_ROWS) {
            n = fm_utext((u32)row + 1, num);
            memcpy(no + CA_LABEL - 1 - n, num, (u16)n);
        }
        tw_puts(w->win, 0, y, no, tui_attr(TR_STATUS));
    }
    if (row < sel->r0 || row > sel->r1 || s1 <= a || s0 >= b || s0 >= s1) {
        put_part(w, l, y, a, b, 0);
        return;
    }
    s0 = GUS_MAX(s0, a);
    s1 = GUS_MIN(s1, b);
    put_part(w, l, y, a, s0, 0);
    put_part(w, l, y, s0, s1, 1);
    put_part(w, l, y, s1, b, 0);
}

static void paint_heads(CaWin *w)
{
    const ScrAttr a = tui_attr(TR_STATUS);
    char name[4];
    u16 i, x, wide, n;

    tw_fill(w->win, 0, 1, w->width, 1, ' ', a);
    for (i = 0; i < w->ncols; i++) {
        x = w->vx[i];
        wide = ca_col_width(sheet_of(w), w->vcol[i]);
        n = (u16)fm_col_name(w->vcol[i], name);
        tw_puts(w->win, x + (wide > n ? (wide - n) / 2 : 0), 1, name, a);
    }
}

static void paint(TuiWin *win)
{
    CaWin *w = tui_win_data(win);
    FmRange sel;
    u16 i0, i1, s0, s1;
    int y0, y1, x0, x1, y;

    tw_dirty_rows(win, &y0, &y1);
    tw_dirty_cols(win, &x0, &x1);
    if (y0 == 0)
        ca_line_paint(w);
    if (y0 <= 1 && y1 > 1)
        paint_heads(w);
    marked(w, &sel);
    i0 = index_of(w, sel.c0);
    i1 = index_of(w, (u16)(sel.c1 + 1));
    s0 = w->vx[i0];
    s1 = w->vx[i1];
    for (y = GUS_MAX(y0, CA_HEAD); y < y1; y++)
        if (y - CA_HEAD < (int)w->rows)
            paint_line(w, (u16)(y - CA_HEAD), x0, x1, &sel, s0, s1);
        else
            tw_fill(win, 0, y, tui_win_width(win), 1, ' ',
                    tui_attr(TR_TEXT));
}

/* The terminal's cursor stands in the cell. */
void ca_cursor(CaWin *w)
{
    u16 row = w->row, col = w->col, i;
    int y;

    if (w->mode != CM_READY) {
        ca_line_cursor(w);
        return;
    }
    y = line_of(w, row);
    i = index_of(w, col);
    if (y < 0 || i >= w->ncols || w->vcol[i] != col)
        tui_win_cursor(w->win, 0, 0, 0);
    else
        tui_win_cursor(w->win, w->vx[i], CA_HEAD + y, 1);
}

/* ================= scrolling ================= */

static void reverse(CaLine **l, u16 n)
{
    CaLine *t;
    u16 i;

    for (i = 0; i < n / 2; i++) {
        t = l[i];
        l[i] = l[n - 1U - i];
        l[n - 1U - i] = t;
    }
}

static void scroll_to(CaWin *w, u16 top)
{
    const u16 n = (u16)(w->rows - w->frow);
    const u16 by = (u16)(top > w->top ? top - w->top : w->top - top);
    const int down = top > w->top;
    CaLine **l = w->line + w->frow;
    u16 i;

    if (by == 0)
        return;
    w->top = top;
    if (by >= n) {
        for (i = 0; i < n; i++)
            l[i]->bad = 1;
        tui_win_invalidate(w->win, 0, CA_HEAD + w->frow, w->width, n);
        return;
    }
    i = (u16)(down ? by : n - by);
    reverse(l, i);
    reverse(l + i, (u16)(n - i));
    reverse(l, n);
    for (i = 0; i < by; i++)
        l[down ? n - 1U - i : i]->bad = 1;
    tui_win_scroll(w->win, CA_HEAD + w->frow, CA_HEAD + w->rows,
                   down ? (int)by : -(int)by);
}

static void bars(CaWin *w)
{
    CaSheet *s = sheet_of(w);
    u16 last = 0;

    /* The thumb stands for the rows used, or gone to. */
    if (s != NULL && s->st.n)
        last = (u16)GUS_MAX(100, w->row);
    tui_win_vscroll(w->win, w->top, last);
}

/* Another first column. What stays on the screen moves, in the lines as well;
 * the columns that come in are made, and those that a longer text covered
 * which has gone, or covers now. */
static void scroll_cols(CaWin *w, u16 left)
{
    const u16 f = index_of(w, w->fcol), was = w->left, right = w->vx[w->ncols];
    const u16 x = w->fcol ? w->vx[f] : CA_LABEL, n = w->ncols;
    const int on = left > was;
    const CaSheet *s = sheet_of(w);
    CaLine *l;
    u16 i, k, by = 0, c, keep, to, from, d0, d1;

    for (c = GUS_MIN(left, was); c < GUS_MAX(left, was) && by < w->width; c++)
        by = (u16)(by + ca_col_width(s, c));
    k = (u16)(on ? left - was : was - left);
    w->left = left;
    if (x + by >= w->width || right < w->width || f + k >= n) {
        all_bad(w);
        return;
    }
    columns(w);
    if (f + k >= w->ncols || w->vx[w->ncols] < w->width) {
        all_bad(w);
        return;
    }
    keep = (u16)(w->width - x - by);
    from = (u16)(on ? x + by : x);
    to = (u16)(on ? x : x + by);
    tui_win_move(w->win, x, CA_HEAD - 1, w->width - x, w->rows + 1,
                 on ? (int)by : -(int)by, 0);
    /* The columns that come in, also those that were cut. */
    d0 = f;
    d1 = (u16)(f + k - 1);
    if (on) {
        d1 = (u16)(w->ncols - 1);
        for (d0 = d1; d0 > f && w->vx[d0] > x + keep; d0--)
            ;
    }
    for (i = 0; i < w->rows; i++) {
        l = w->line[i];
        if (l->bad)
            continue;
        if (l->d0 <= l->d1) {           /* it waits to be painted */
            l->bad = 1;
            tui_win_invalidate(w->win, 0, CA_HEAD + i, 0, 1);
            continue;
        }
        memmove(l->text + to, l->text + from, keep);
        memset(l->text + (on ? x + keep : x), ' ', by);
        if (l->marked) {
            memmove(l->text + w->width + to, l->text + w->width + from, keep);
            memset(l->text + w->width + (on ? x + keep : x), 0, by);
        }
        c = (u16)(GUS_MIN(n, w->ncols + (on ? k : 0)) - f - (on ? k : 0));
        c = (u16)GUS_MIN(c, w->ncols - f - (on ? 0 : k));
        memmove(l->info + f + (on ? 0 : k), l->info + f + (on ? k : 0), c);
        if (on && (l->info[f] & CI_COVER))
            line_bad(w, i, f, f);
        line_bad(w, i, d0, d1);
    }
}

void ca_show_cell(CaWin *w, u16 row, u16 col)
{
    u16 n = (u16)(w->rows - w->frow), top = w->top, left = w->left, i, wide;
    const CaSheet *s = sheet_of(w);

    if (row >= w->frow) {
        if (row < top)
            top = row;
        else if (row - top >= n)
            /* A step scrolls by one row, a jump puts it in the middle. */
            top = (u16)(row - top < n + n / 2 ? row - n + 1
                                                   : row - n / 2);
        scroll_to(w, top);
    }
    if (col >= w->fcol && w->ncols > 0) {
        if (col < left) {
            left = col;
        } else {
            /* As far to the left as it goes with this column whole. */
            i = index_of(w, col);
            if (i >= w->full || w->vcol[i] != col) {
                wide = (u16)(w->width - CA_LABEL);
                for (i = 0; i < w->fcol; i++)
                    wide = (u16)(wide - GUS_MIN(wide, ca_col_width(s, i)));
                left = col;
                wide = (u16)(wide - GUS_MIN(wide, ca_col_width(s, col)));
                while (left > w->left && left > w->fcol &&
                       ca_col_width(s, (u16)(left - 1)) <= wide) {
                    left--;
                    wide = (u16)(wide - ca_col_width(s, left));
                }
            }
        }
        if (left != w->left)
            scroll_cols(w, left);
    }
}

/* ================= the cursor ================= */

/* The cursor leaves a cell, or comes to it: only the colour is another one. */
static void recolor(CaWin *w, const FmRange *r, int sel)
{
    u16 y0, y1, i0, i1;
    const CaLine *l;

    if (!area(w, r, &y0, &y1, &i0, &i1))
        return;
    l = w->line[y0];
    if (l->bad || l->marked || l->d0 <= l->d1)
        ca_paint_cells(w, r);
    else
        tui_win_recolor(w->win, w->vx[i0], CA_HEAD + y0,
                        w->vx[i1] - w->vx[i0], 1,
                        sel ? tui_text_attr(TUI_TA_SEL) : tui_attr(TR_TEXT));
}

/* Paints what is selected now and was not, or the other way round. */
static void repaint_sel(CaWin *w, const FmRange *was)
{
    FmRange now, r;

    marked(w, &now);
    if (now.r0 == now.r1 && now.c0 == now.c1 && was->r0 == was->r1 &&
        was->c0 == was->c1) {
        if (now.r0 != was->r0 || now.c0 != was->c0) {
            recolor(w, was, 0);
            recolor(w, &now, 1);
        }
        return;
    }
    if (now.c0 == was->c0 && now.c1 == was->c1 &&
        (now.r0 == was->r0 || now.r1 == was->r1)) {
        /* only rows differ, at one end */
        if (now.r0 == was->r0 && now.r1 == was->r1)
            return;
        r = now;
        if (now.r0 == was->r0) {
            r.r0 = (u16)(GUS_MIN(now.r1, was->r1) + 1);
            r.r1 = GUS_MAX(now.r1, was->r1);
        } else {
            r.r0 = GUS_MIN(now.r0, was->r0);
            r.r1 = (u16)(GUS_MAX(now.r0, was->r0) - 1);
        }
        ca_paint_cells(w, &r);
        return;
    }
    ca_paint_cells(w, was);
    ca_paint_cells(w, &now);
}

void ca_goto(CaWin *w, u16 row, u16 col, int extend)
{
    FmRange was;

    row = GUS_MIN(row, FM_ROWS - 1);
    col = GUS_MIN(col, FM_COLS - 1);
    marked(w, &was);
    if (!extend) {
        w->sel = w->whole = w->extend = 0;
    } else if (!w->sel) {
        w->sel = 1;
        w->arow = w->row;
        w->acol = w->col;
    }
    w->row = row;
    w->col = col;
    if (w->sel && row == w->arow && col == w->acol)
        w->sel = 0;
    repaint_sel(w, &was);
    ca_show_cell(w, row, col);
    w->line_due = 1;
    ca_cursor(w);
}

void ca_select(CaWin *w, const FmRange *r)
{
    FmRange was;

    if (r->sheet != w->sheet)
        ca_sheet_to(w, r->sheet);
    marked(w, &was);
    w->row = r->r0;
    w->col = r->c0;
    w->arow = r->r1;
    w->acol = r->c1;
    w->sel = r->r0 != r->r1 || r->c0 != r->c1;
    w->whole = 0;
    if (w->sel && r->c0 == 0 && r->c1 == FM_COLS - 1)
        w->whole |= CW_ROWS;
    if (w->sel && r->r0 == 0 && r->r1 == FM_ROWS - 1)
        w->whole |= CW_COLS;
    w->extend = 0;
    repaint_sel(w, &was);
    ca_show_cell(w, w->row, w->col);
    w->line_due = 1;
    ca_cursor(w);
}

/* Frozen rows and columns are a property of the sheet: "rows columns". */
static void read_freeze(CaWin *w)
{
    const char *s = ca_prop(w->d->b, w->sheet, "freeze");
    i32 rows = 0, cols = 0;
    int n;

    if (s != NULL) {
        n = gus_atoi(s, &rows);
        if (n > 0 && s[n] == ' ')
            (void)gus_atoi(s + n + 1, &cols);
    }
    /* Something must be left to move. */
    w->frow = (u16)(rows < 0 || rows + 3 > (i32)w->rows ? 0 : rows);
    w->fcol = (u16)(cols < 0 || cols > 20 ? 0 : cols);
    w->top = GUS_MAX(w->top, w->frow);
    w->left = GUS_MAX(w->left, w->fcol);
}

void ca_sheet_to(CaWin *w, u8 sheet)
{
    if (ca_sheet(w->d->b, sheet) == NULL)
        return;
    w->sheet = sheet;
    w->row = w->col = w->top = w->left = 0;
    w->sel = w->whole = w->extend = 0;
    read_freeze(w);
    all_bad(w);
    w->line_due = w->due = 1;
    bars(w);
    ca_cursor(w);
}

/* ---- jumps ---- */

static int filled(CaWin *w, u16 row, u16 col)
{
    FmRange r;
    FmCell at;
    u8 flags;

    ca_range_set(&r, w->sheet, row, col, row, col);
    at.sheet = w->sheet;
    at.row = row;
    at.col = (u8)col;
    return ca_st_next(&sheet_of(w)->st, &r, &at, CA_FILLED, &flags);
}

/* The last filled cell above a row in a column, or the first row. */
static u16 filled_above(CaWin *w, u16 row, u16 col)
{
    FmRange r;
    FmCell at;
    u32 step = 32;
    u16 end = row, found = 0;
    int any;
    u8 flags;

    while (end > 0) {
        ca_range_set(&r, w->sheet, (u16)(end > step ? end - step : 0), col,
                     (u16)(end - 1), col);
        at.sheet = w->sheet;
        at.row = r.r0;
        at.col = (u8)col;
        for (any = 0; at.row <= r.r1 &&
                 ca_st_next(&sheet_of(w)->st, &r, &at, CA_FILLED, &flags);
             at.row++) {
            any = 1;
            found = at.row;
        }
        if (any)
            return found;
        end = r.r0;
        step <<= 3;
    }
    return 0;
}

/* To the end of a block of filled cells, or to the next one. */
static void jump(CaWin *w, int dr, int dc, int extend)
{
    const u16 last = (u16)(dr ? FM_ROWS - 1 : FM_COLS - 1);
    FmRange r;
    FmCell at;
    u16 row = w->row, col = w->col, p = dr ? row : col;
    int on;
    u8 flags;

#define AT(p) filled(w, dr ? (p) : row, dr ? col : (p))
    if (dr + dc > 0) {
        if (p == last)
            return;
        on = AT(p) && AT((u16)(p + 1));
        if (on) {
            while (p < last && AT((u16)(p + 1)))
                p++;
        } else {
            ca_range_set(&r, w->sheet, dr ? (u16)(p + 1) : row,
                         dr ? col : (u16)(p + 1), dr ? last : row,
                         dr ? col : last);
            at.sheet = w->sheet;
            at.row = r.r0;
            at.col = r.c0;
            p = ca_st_next(&sheet_of(w)->st, &r, &at, CA_FILLED, &flags)
                ? dr ? at.row : at.col : last;
        }
    } else {
        if (p == 0)
            return;
        on = AT(p) && AT((u16)(p - 1));
        if (on)
            while (p > 0 && AT((u16)(p - 1)))
                p--;
        else if (dr)
            p = filled_above(w, p, col);
        else
            for (p--; p > 0 && !AT(p); p--)
                ;
    }
#undef AT
    ca_goto(w, dr ? p : row, dr ? col : p, extend);
}

int ca_move_command(CaWin *w, u16 cmd)
{
    static const u16 cmds[][2] = {
        { CMD_EDIT_LEFT, CMD_EDIT_SELECT_LEFT },
        { CMD_EDIT_RIGHT, CMD_EDIT_SELECT_RIGHT },
        { CMD_EDIT_UP, CMD_EDIT_SELECT_UP },
        { CMD_EDIT_DOWN, CMD_EDIT_SELECT_DOWN },
        { CMD_EDIT_WORDLEFT, CMD_EDIT_SELECT_WORDLEFT },
        { CMD_EDIT_WORDRIGHT, CMD_EDIT_SELECT_WORDRIGHT },
        { CMD_EDIT_PARAUP, CMD_EDIT_SELECT_PARAUP },
        { CMD_EDIT_PARADOWN, CMD_EDIT_SELECT_PARADOWN },
        { CMD_EDIT_PAGEUP, CMD_EDIT_SELECT_PAGEUP },
        { CMD_EDIT_PAGEDOWN, CMD_EDIT_SELECT_PAGEDOWN },
        { CMD_EDIT_HOME, CMD_EDIT_SELECT_HOME },
        { CMD_EDIT_END, CMD_EDIT_SELECT_END },
        { CMD_EDIT_TOP, CMD_EDIT_SELECT_TOP },
        { CMD_EDIT_BOTTOM, CMD_EDIT_SELECT_BOTTOM }
    };
    const u16 page = (u16)GUS_MAX(w->rows - w->frow - 1, 1);
    u16 row = w->row, col = w->col, i, top;
    FmRange r;
    FmCell at;
    int ext;
    u8 flags;

    for (i = 0; i < GUS_COUNT(cmds); i++)
        if (cmd == cmds[i][0] || cmd == cmds[i][1])
            break;
    if (i == GUS_COUNT(cmds))
        return 0;
    ext = cmd == cmds[i][1] || w->extend;
    switch (cmds[i][0]) {
    case CMD_EDIT_LEFT:
        col = (u16)(col ? col - 1 : 0);
        break;
    case CMD_EDIT_RIGHT:
        col++;
        break;
    case CMD_EDIT_UP:
        row = (u16)(row ? row - 1 : 0);
        break;
    case CMD_EDIT_DOWN:
        row++;
        break;
    case CMD_EDIT_WORDLEFT:
        jump(w, 0, -1, ext);
        return 1;
    case CMD_EDIT_WORDRIGHT:
        jump(w, 0, 1, ext);
        return 1;
    case CMD_EDIT_PARAUP:
        jump(w, -1, 0, ext);
        return 1;
    case CMD_EDIT_PARADOWN:
        jump(w, 1, 0, ext);
        return 1;
    case CMD_EDIT_PAGEUP:
        /* The rows shown and the cursor move together. */
        top = (u16)(w->top > w->frow + page ? w->top - page : w->frow);
        if (row >= w->frow)
            scroll_to(w, top);
        row = (u16)(row > page ? row - page : 0);
        break;
    case CMD_EDIT_PAGEDOWN:
        if (row >= w->frow && w->top + 2UL * page < FM_ROWS)
            scroll_to(w, (u16)(w->top + page));
        row = (u16)(row + page);
        break;
    case CMD_EDIT_HOME:
        col = w->fcol <= col ? w->fcol : 0;
        break;
    case CMD_EDIT_END:
        ca_range_set(&r, w->sheet, row, 0, row, FM_COLS - 1);
        at.sheet = w->sheet;
        at.row = row;
        at.col = 0;
        col = 0;
        while (ca_st_next(&sheet_of(w)->st, &r, &at, CA_FILLED, &flags)) {
            col = at.col;
            if (at.col == FM_COLS - 1)
                break;
            at.col++;
        }
        break;
    case CMD_EDIT_TOP:
        row = w->frow;
        col = w->fcol;
        break;
    case CMD_EDIT_BOTTOM:
        if (ca_st_used(&sheet_of(w)->st, CA_FILLED, &r)) {
            row = r.r1;
            col = r.c1;
        } else {
            row = col = 0;
        }
        break;
    }
    ca_goto(w, row, col, ext);
    return 1;
}

/* ================= title and status line ================= */

void ca_titles(const CaDoc *d)
{
    char name[OS_NAME_MAX], title[100];
    CaWin *w;
    u16 n;

    if (ca_chart_windows)
        ca_chart_titles(d);
    ca_doc_name(d, name, sizeof name);
    for (w = ca_wins; w != NULL; w = w->next) {
        if (w->d != d)
            continue;
        n = gus_strlcpy(title, name, sizeof title);
        if (d->views > 1)
            gus_fmt(title + n, (u16)(sizeof title - n), ":%u",
                    (unsigned)w->no);
        if (doc_read_only(d->doc))
            gus_strlcat(title, tui_str(STR_CA_READONLY), sizeof title);
        tui_win_set_title(w->win, title);
    }
}

void ca_status_due(const CaDoc *d)
{
    CaWin *w;

    for (w = ca_wins; w != NULL; w = w->next)
        if (w->d == d && w->due == 0)
            w->due = 1;
}

/* Of fixed width, so that a change repaints few cells. */
static void show_status(CaWin *w)
{
    CaDoc *d = w->d;
    const CaSheet *s = sheet_of(w);
    char buf[50], name[13];

    d->stale_shown = (u8)(!d->busy && ca_calc_pending(d->b));
    gus_strlcpy(name, s->name, sizeof name);
    gus_fmt(buf, sizeof buf, "%-12s %-6s %-5s%c", name,
            tui_str(d->busy_shown ? STR_CA_CALC
                    : d->stale_shown ? STR_CA_STALE
                    : d->b->manual ? STR_CA_MANUAL : STR_CA_NOTHING),
            tui_str((u16)(w->mode == CM_READY && w->extend ? STR_CA_EXT
                          : doc_read_only(d->doc) ? STR_CA_RO
                          : STR_CA_READY + w->mode)),
            doc_modified(d->doc) ? '*' : doc_saving(d->doc) ? '+' : ' ');
    tui_status_info(buf);
}

static int idle(TuiWin *win)
{
    CaWin *w = tui_win_data(win);

    if (w->due == 2) {              /* sheets, rows or columns differ */
        w->due = 1;
        if (sheet_of(w) == NULL) {
            if (w->mode != CM_READY)
                ca_line_cancel(w);
            ca_sheet_to(w, w->d->b->order[0]);
        } else {
            read_freeze(w);
            all_bad(w);
            ca_cursor(w);
        }
    }
    if (w->line_due && w->mode == CM_READY) {
        w->line_due = 0;
        ca_line_fill(w);
        ca_paint_line(w, 0);
        bars(w);
    }
    if (w->due && tui_win_active() == win) {
        w->due = 0;
        show_status(w);
    }
    return 0;
}

/* ================= the window class ================= */

int ca_can_edit(CaWin *w)
{
    if (!doc_read_only(w->d->doc))
        return 1;
    tui_status_msg(tui_str(STR_ED_READONLY));
    return 0;
}

static int place(CaWin *w)
{
    int h = tui_win_height(w->win) - CA_HEAD, wide = tui_win_width(w->win);
    int rc;

    lines_free(w);
    w->width = (u16)GUS_MAX(GUS_MIN(wide, 250), CA_LABEL + 1);
    w->rows = (u16)GUS_MAX(GUS_MIN(h, CA_VROWS), 1);
    read_freeze(w);
    rc = lines_make(w);
    if (rc != GE_OK) {
        lines_free(w);
        w->rows = 0;
    }
    all_bad(w);
    if (w->rows > 0)
        ca_show_cell(w, w->row, w->col);
    ca_paint_line(w, 0);
    ca_cursor(w);
    return rc;
}

/* The status line belongs to the active document window; a dialog leaves it
 * as it is. */
static void leave_status(void)
{
    TuiWin *now = tui_win_active(), *u;

    for (u = tui_win_first(); u != NULL && u != now; u = tui_win_next(u))
        ;
    if (now == NULL || u != NULL)
        tui_status_info("");
}

static void mouse(CaWin *w, const TuiEvent *ev)
{
    FmRange r;
    u16 i, y;

    if ((ev->mouse != SM_PRESS && ev->mouse != SM_MOVE) ||
        ev->button != 1 || ev->x < 0 || ev->y < 0)
        return;
    if (ev->y == 0) {
        if (w->mode == CM_READY && ev->mouse == SM_PRESS)
            ca_line_begin(w, CM_EDIT, 0);
        return;
    }
    if (w->mode != CM_READY && !ca_line_accept(w))
        return;
    for (i = 0; i + 1 < w->ncols && w->vx[i + 1] <= ev->x; i++)
        ;
    y = (u16)GUS_MAX(ev->y - CA_HEAD, 0);
    if (y >= w->rows || w->ncols == 0)
        return;
    if (ev->y == 1 || ev->x < CA_LABEL) {
        ca_range_set(&r, w->sheet, ev->y == 1 ? 0 : row_at(w, y),
                     ev->x < CA_LABEL ? 0 : w->vcol[i],
                     ev->y == 1 ? FM_ROWS - 1 : row_at(w, y),
                     ev->x < CA_LABEL ? FM_COLS - 1 : w->vcol[i]);
        ca_select(w, &r);
        return;
    }
    ca_goto(w, row_at(w, y), w->vcol[i],
            ev->mouse == SM_MOVE || w->extend);
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    CaWin *w = tui_win_data(win);
    u16 key = ev->key;

    switch (ev->type) {
    case TUI_EV_RESIZE:
        if (place(w) != GE_OK)
            tui_status_msg(tui_str(STR_ED_NOMEM));
        w->due = 1;
        return 1;
    case TUI_EV_FOCUS:
        w->due = 1;
        return 1;
    case TUI_EV_BLUR:
        ca_clip_text();
        leave_status();
        return 1;
    case TUI_EV_MOUSE:
        w->d->asked = 0;
        mouse(w, ev);
        return 1;
    case TUI_EV_KEY:
        if (w->mode != CM_READY)
            return ca_line_key(w, key);
        if (key == SK_ESC && (w->sel || w->extend)) {
            ca_goto(w, w->row, w->col, 0);
            w->due = 1;
            return 1;
        }
        if (key == SK_ENTER || key == SK_KP_ENTER)
            ca_goto(w, (u16)(w->row + 1), w->col, 0);
        else if (key == (SK_ENTER | SK_SHIFT))
            ca_goto(w, (u16)(w->row ? w->row - 1 : 0), w->col, 0);
        else if (key == SK_TAB)
            ca_goto(w, w->row, (u16)(w->col + 1), 0);
        else if (key == (SK_TAB | SK_SHIFT))
            ca_goto(w, w->row, (u16)(w->col ? w->col - 1 : 0), 0);
        else
            return 0;
        return 1;
    case TUI_EV_CHAR:
        w->d->asked = 0;
        if (w->mode != CM_READY)
            ca_line_char(w, key);
        else if (key >= ' ' && ca_can_edit(w))
            ca_line_begin(w, CM_ENTER, key);
        ca_cursor(w);
        return 1;
    }
    return 0;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    CaWin *w = tui_win_data(win);
    int rc;

    w->d->asked = 0;            /* the user goes on working */
    if (w->mode == CM_READY && ca_move_command(w, cmd))
        return GE_OK;
    rc = ca_command(w, cmd, arg);
    /* The window may be gone. */
    for (w = ca_wins; w != NULL; w = w->next)
        if (w->win == win)
            ca_cursor(w);
    return rc;
}

static u8 cmd_state(TuiWin *win, u16 cmd)
{
    return ca_cmd_state(tui_win_data(win), cmd);
}

/* Leaving GUS asks about every workbook itself (camain.c). */
static int can_close(TuiWin *win)
{
    CaWin *w = tui_win_data(win);

    if (w->mode != CM_READY && !ca_line_accept(w))
        return 0;
    return w->d->views > 1 || ca_doc_ask(w->d);
}

static void destroy(TuiWin *win)
{
    CaWin *w = tui_win_data(win), **p;
    CaDoc *d = w->d;

    if (d->views == 1)
        ca_charts_close(d);
    if (tui_win_active() == win)
        tui_status_info("");
    for (p = &ca_wins; *p != NULL; p = &(*p)->next)
        if (*p == w) {
            *p = w->next;
            break;
        }
    lines_free(w);
    mem_pfree(w);
    d->views--;
    ca_titles(d);
    ca_doc_release(d);
}

static const TuiWinClass calc_class = {
    "calc", KC_CALC, MENU_CALC, paint, event, command, cmd_state,
    can_close, destroy, idle
};

/* The smallest number no other window of the workbook has. */
static u8 free_number(const CaDoc *d)
{
    const CaWin *w;
    u8 no = 1;

    for (w = ca_wins; w != NULL; ) {
        if (w->d == d && w->no == no) {
            no++;
            w = ca_wins;
        } else {
            w = w->next;
        }
    }
    return no;
}

int ca_win_open(CaDoc *d, CaWin **out)
{
    CaWin *w = mem_pcalloc(sizeof *w);
    int rc;

    *out = NULL;
    if (w == NULL)
        return GE_NOMEM;
    w->d = d;
    w->no = free_number(d);
    w->sheet = d->b->order[0];
    w->due = w->line_due = 1;
    w->win = tui_win_open(&calc_class, "", 0, 0, 0, 0, TW_DOC, w);
    if (w->win == NULL) {
        mem_pfree(w);
        return GE_NOMEM;
    }
    d->views++;
    w->next = ca_wins;
    ca_wins = w;
    rc = place(w);
    if (rc != GE_OK) {
        d->views++;             /* the caller releases the document */
        (void)tui_win_close(w->win);
        d->views--;
        return rc;
    }
    ca_titles(d);
    *out = w;
    return GE_OK;
}

void ca_paint_line(CaWin *w, int from)
{
    tui_win_invalidate(w->win, from, 0, tui_win_width(w->win) - from, 1);
}
