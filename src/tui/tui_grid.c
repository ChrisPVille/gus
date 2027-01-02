/* tui_grid.c -- grids: cells in rows and columns under a line of titles, with a
 * cell cursor and typing into a cell. For dialogs (tui_dlg.c) and windows.
 *
 * A column takes its width and one blank. The first one shown is always
 * whole; of the last one there may be room for a part only. Where there are
 * more rows than fit, the last cell of each row is a scroll bar.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "tui_int.h"
#include "gusres.h"
#include "guschar.h"
#include <string.h>

#define ABS(n) ((n) < 0 ? -(n) : (n))
#define HEAD 1                  /* rows of titles */

/* ---- places ---- */

/* Rows of cells there is room for. */
static int body(const TuiGrid *g)
{
    return GUS_MAX(g->ch - HEAD, 1);
}

static int has_bar(const TuiGrid *g)
{
    return (int)g->rows > body(g);
}

/* Cells for the columns. */
static int room(const TuiGrid *g)
{
    return g->cw - (has_bar(g) ? 1 : 0);
}

static int width_of(const TuiGrid *g, u16 col)
{
    return GUS_MAX(g->host->width(g->ctx, col) & 0x7F, 1);
}

/* Where column col begins, from the left of the grid; it is not left of the
 * first one shown. */
static int col_x(const TuiGrid *g, u16 col)
{
    int x = 0;
    u16 c;

    for (c = g->left; c < col; c++)
        x += width_of(g, c) + 1;
    return x;
}

/* Marks w cells at x of the row y rows below the titles (-1: these). */
static void damage(const TuiGrid *g, int x, int y, int w, int h)
{
    if (g->w == NULL)
        return;
    w = GUS_MIN(w, g->cw - x);
    if (w > 0 && h > 0)
        tui_win_invalidate(g->w, g->x + x, g->y + HEAD + y, w, h);
}

static void damage_all(const TuiGrid *g)
{
    damage(g, 0, -HEAD, g->cw, g->ch);
}

void tui_grid_damage(TuiGrid *g, u16 row, u16 col)
{
    int y = (int)row - (int)g->top;

    if (row == TUI_GRID_HEAD)
        damage(g, 0, -HEAD, g->cw, HEAD);
    else if (row < g->top || y >= body(g))
        return;
    else if (col == 0xFFFF)
        damage(g, 0, y, room(g), 1);
    else if (col >= g->left)
        damage(g, col_x(g, col), y, width_of(g, col), 1);
}

/* ---- the look ---- */

static ScrAttr look(const TuiGrid *g, u16 row, u16 col)
{
    if (row != g->row || col != g->col)
        return tui_attr(TR_LIST);
    return tui_attr(g->edit != NULL ? TR_FIELD_FOCUS :
                    g->focus ? TR_LIST_SEL : TR_LIST_SEL_BLUR);
}

/* Titles are in bold, or on a colour screen in the colour of hot letters. */
static ScrAttr head_look(void)
{
    return SCR_ATTR(SCR_ATTR_COLOR(tui_attr(TR_LABEL_HOT)), SCR_BOLD);
}

/* One cell, w cells wide of which `max` can be seen. */
static void paint_cell(const TuiGrid *g, u16 row, u16 col, int x, int y,
                       int w, int max)
{
    char buf[82];
    const char *s = buf;
    ScrAttr a = row == TUI_GRID_HEAD ? head_look() : look(g, row, col);
    int n, lead = 0;

    buf[0] = 0;
    if (g->edit != NULL && row == g->row && col == g->col)
        s = g->edit + g->from;
    else
        g->host->cell(g->ctx, row, col, buf, sizeof buf);
    n = GUS_MIN((int)strlen(s), w);
    if (s == buf && (g->host->width(g->ctx, col) & TUI_GRID_RIGHT))
        lead = w - n;
    w = GUS_MIN(w, max);
    lead = GUS_MIN(lead, w);
    n = GUS_MIN(n, w - lead);
    tw_fill(g->w, x, y, lead, 1, ' ', a);
    tw_putn(g->w, x + lead, y, (const u8 *)s, n, a);
    tw_fill(g->w, x + lead + n, y, w - lead - n, 1, ' ', a);
}

/* A row, or that of the titles, in line y of the window. */
static void paint_row(const TuiGrid *g, u16 row, int y, int x0, int x1)
{
    const ScrAttr a = tui_attr(TR_LIST);
    const int all = room(g);
    int x = 0, w;
    u16 col;

    if (row == TUI_GRID_HEAD || row < g->rows)
        for (col = g->left; col < g->cols && x < all; col++) {
            w = width_of(g, col);
            if (g->x + x < x1 && g->x + x + w >= x0) {
                paint_cell(g, row, col, g->x + x, y, w, all - x);
                if (x + w < all)
                    tw_put(g->w, g->x + x + w, y, ' ', a);
            }
            x += w + 1;
        }
    if (x < all)
        tw_fill(g->w, g->x + x, y, all - x, 1, ' ', a);
}

void tui_grid_paint(TuiGrid *g)
{
    int y, y0, y1, x0, x1, n, thumb;
    const int h = body(g);

    if (g->w == NULL)
        return;
    tw_dirty_rows(g->w, &y0, &y1);
    tw_dirty_cols(g->w, &x0, &x1);
    thumb = has_bar(g) ? tui_bar_thumb(g->top, (u32)(g->rows - h), h) : 0;
    for (y = GUS_MAX(0, y0 - g->y); y < g->ch && g->y + y < y1; y++) {
        n = y - HEAD;
        paint_row(g, n < 0 ? TUI_GRID_HEAD : (u16)(g->top + n), g->y + y, x0,
                  x1);
        if (!has_bar(g) || x1 <= g->x + g->cw - 1)
            continue;
        if (n < 0)
            tw_put(g->w, g->x + g->cw - 1, g->y, ' ', tui_attr(TR_LIST));
        else
            tui_bar_cell(g->w->client.x0 + g->x + g->cw - 1,
                         g->w->client.y0 + g->y + y, n, h, thumb, 1,
                         tui_attr(TR_SCROLL));
    }
}

/* ---- the cell cursor ---- */

/* The cursor of the window: in the text being typed, or on the cell where the
 * terminal cannot hide it. */
static void put_cursor(const TuiGrid *g)
{
    int x, y, w;

    if (g->w == NULL || !g->focus)
        return;
    x = g->rows && g->cols ? col_x(g, g->col) : 0;
    y = HEAD + g->row - g->top;
    w = g->cols ? width_of(g, g->col) : 1;
    if (g->edit != NULL)
        x += GUS_MIN(g->cur - g->from, w - 1);
    tui_win_cursor(g->w, g->x + GUS_MIN(x, room(g) - 1), g->y + y,
                   g->edit != NULL || !scr_caps()->hide_cursor);
}

/* First row and column so that the cursor's cell is seen, whole if there is
 * room. */
static void fit(TuiGrid *g)
{
    const int h = body(g);
    int x;

    if (g->row < g->top)
        g->top = g->row;
    else if ((int)(g->row - g->top) >= h)
        g->top = (u16)(g->row - h + 1);
    if ((int)g->rows <= h)
        g->top = 0;
    else if (g->top > g->rows - h)
        g->top = (u16)(g->rows - h);
    if (g->cols == 0 || g->col < g->left)
        g->left = g->col;
    x = g->cols ? col_x(g, g->col) + width_of(g, g->col) : 0;
    while (g->left < g->col && x > room(g))
        x -= width_of(g, g->left++) + 1;
}

/* What was scrolled is moved on the screen, not painted again. */
static void scroll_from(TuiGrid *g, u16 top, u16 left)
{
    int dx = 0, dy = (int)g->top - (int)top, was;
    u16 c;

    if (g->w == NULL || (g->top == top && g->left == left))
        return;
    for (c = left; c < g->left; c++)
        dx += width_of(g, c) + 1;
    for (c = g->left; c < left; c++)
        dx -= width_of(g, c) + 1;
    was = ABS(dy) < body(g) && ABS(dx) < room(g);
    if (!was) {
        damage_all(g);
        return;
    }
    if (dy)
        tui_win_move(g->w, g->x, g->y + HEAD, room(g), body(g), 0, dy);
    if (dx) {
        tui_win_move(g->w, g->x, g->y, room(g), g->ch, dx, 0);
        /* A column that was cut off at the right edge has more to show. */
        damage(g, GUS_MAX(room(g) - 80 - ABS(dx), 0), -HEAD, g->cw, g->ch);
    }
    if (dy && has_bar(g))
        damage(g, g->cw - 1, 0, 1, body(g));
}

/* Gives the cell of the cursor the look it has now. */
static void recolor(TuiGrid *g, u16 row, u16 col)
{
    int x, w, y = (int)row - (int)g->top;

    if (g->w == NULL || row < g->top || y >= body(g) || col < g->left ||
        row >= g->rows)
        return;
    x = col_x(g, col);
    w = GUS_MIN(width_of(g, col), room(g) - x);
    if (w > 0)
        tui_win_recolor(g->w, g->x + x, g->y + HEAD + y, w, 1,
                        look(g, row, col));
}

void tui_grid_go(TuiGrid *g, u16 row, u16 col)
{
    const u16 was_row = g->row, was_col = g->col, top = g->top;
    const u16 left = g->left;

    if (g->rows == 0 || g->cols == 0)
        return;
    g->row = (u16)GUS_MIN(row, g->rows - 1);
    g->col = (u16)GUS_MIN(col, g->cols - 1);
    if (g->row == was_row && g->col == was_col)
        return;
    recolor(g, was_row, was_col);
    fit(g);
    scroll_from(g, top, left);
    recolor(g, g->row, g->col);
    put_cursor(g);
}

/* n rows and k columns on, as far as there are any. */
static void go_by(TuiGrid *g, int n, int k)
{
    i32 row = (i32)g->row + n, col = (i32)g->col + k;

    row = GUS_MAX(0, GUS_MIN(row, (i32)g->rows - 1));
    col = GUS_MAX(0, GUS_MIN(col, (i32)g->cols - 1));
    tui_grid_go(g, (u16)row, (u16)col);
}

/* The next cell in reading order, or the one before. */
static void go_next(TuiGrid *g, int dir)
{
    if (dir > 0 && g->col + 1 >= g->cols && g->row + 1 < g->rows)
        tui_grid_go(g, (u16)(g->row + 1), 0);
    else if (dir < 0 && g->col == 0 && g->row > 0)
        tui_grid_go(g, (u16)(g->row - 1), (u16)(g->cols - 1));
    else
        go_by(g, 0, dir);
}

/* ---- typing ---- */

/* Shows the text as far as the cursor needs. */
static void show_text(TuiGrid *g)
{
    const int w = width_of(g, g->col);

    if (g->cur < g->from)
        g->from = g->cur;
    else if (g->cur - g->from >= w)
        g->from = (u8)(g->cur - w + 1);
    tui_grid_damage(g, g->row, g->col);
    put_cursor(g);
}

/* Begins with the text of the cell; the next character replaces it if
 * `whole`. */
static int begin(TuiGrid *g, int whole)
{
    if (g->host->change == NULL || g->row >= g->rows || g->col >= g->cols) {
        scr_bell();
        return 0;
    }
    g->edit = (char *)mem_pcalloc(TUI_GRID_TEXT);
    if (g->edit == NULL) {
        scr_bell();
        return 0;
    }
    g->host->cell(g->ctx, g->row, g->col, g->edit, TUI_GRID_TEXT);
    g->len = g->cur = (u8)strlen(g->edit);
    g->from = 0;
    g->whole = (u8)whole;
    show_text(g);
    return 1;
}

int tui_grid_done(TuiGrid *g, int accept)
{
    if (g->edit == NULL)
        return 1;
    if (accept && g->host->change(g->ctx, g->row, g->col, g->edit) != GE_OK) {
        scr_bell();
        return 0;
    }
    mem_pfree(g->edit);
    g->edit = NULL;
    tui_grid_damage(g, g->row, g->col);
    put_cursor(g);
    return 1;
}

/* Puts in n characters, or none of them: 0. */
static int insert(TuiGrid *g, const char *s, u16 n)
{
    if (g->whole)
        g->len = g->cur = 0;
    g->whole = 0;
    if (g->len + n >= TUI_GRID_TEXT) {
        scr_bell();
        return 0;
    }
    memmove(g->edit + g->cur + n, g->edit + g->cur, (u16)(g->len - g->cur));
    memcpy(g->edit + g->cur, s, n);
    g->cur = (u8)(g->cur + n);
    g->len = (u8)(g->len + n);
    g->edit[g->len] = 0;
    show_text(g);
    return 1;
}

/* A place in the text, which is not inside a tag like {u+0141}. */
static u8 place(const TuiGrid *g, int to, int right)
{
    u16 at = (u16)GUS_MAX(0, GUS_MIN(to, (int)g->len)), end;

    if (memchr(g->edit, '{', at) == NULL)
        return (u8)at;
    at = ch_tag_in((const u8 *)g->edit, g->len, at, &end);
    return (u8)(right ? end : at);
}

/* Takes out the character before or behind the cursor. */
static void take_out(TuiGrid *g, int back)
{
    u8 at = back ? place(g, g->cur - 1, 0) : g->cur;
    u8 to = back ? g->cur : place(g, g->cur + 1, 1);

    if (g->whole) {
        at = 0;
        to = g->len;
    }
    g->whole = 0;
    if (at >= to)
        return;
    memmove(g->edit + at, g->edit + to, (u16)(g->len - to));
    g->len = (u8)(g->len - (to - at));
    g->edit[g->len] = 0;
    g->cur = at;
    show_text(g);
}

static void text_to(TuiGrid *g, int to)
{
    g->whole = 0;
    g->cur = place(g, to, to > g->cur);
    show_text(g);
}

/* A key while a text is typed. All are used: none does something else. */
static void text_key(TuiGrid *g, u16 key)
{
    const char c = (char)key;

    switch (key) {
    case SK_ESC:
        (void)tui_grid_done(g, 0);
        return;
    case SK_ENTER:
        (void)tui_grid_done(g, 1);
        return;
    case SK_TAB:
    case SK_SHIFT | SK_TAB:
        if (tui_grid_done(g, 1))
            go_next(g, key == SK_TAB ? 1 : -1);
        return;
    case SK_UP:
    case SK_DOWN:
        if (tui_grid_done(g, 1))
            go_by(g, key == SK_UP ? -1 : 1, 0);
        return;
    case SK_LEFT:
        text_to(g, g->cur - 1);
        return;
    case SK_RIGHT:
        text_to(g, g->cur + 1);
        return;
    case SK_HOME:
        text_to(g, 0);
        return;
    case SK_END:
        text_to(g, g->len);
        return;
    case SK_BKSP:
        take_out(g, 1);
        return;
    case SK_DEL:
        take_out(g, 0);
        return;
    }
    if (key >= ' ' && key < 0x100 && key != 127)
        (void)insert(g, &c, 1);
}

void tui_grid_tag(TuiGrid *g)
{
    if (g->edit != NULL || (g->host->change != NULL && begin(g, 1)))
        tui_tag_did = (u8)(insert(g, tui_tag, (u16)strlen(tui_tag))
                           ? TUI_TAG_IN : TUI_TAG_FULL);
}

/* ---- keys and mouse ---- */

/* Keys that move the cell cursor: 1 if it is one. */
static int move_key(TuiGrid *g, u16 key)
{
    const int page = GUS_MAX(body(g) - 1, 1);

    switch (key) {
    case SK_UP:
        go_by(g, -1, 0);
        return 1;
    case SK_DOWN:
        go_by(g, 1, 0);
        return 1;
    case SK_LEFT:
        go_by(g, 0, -1);
        return 1;
    case SK_RIGHT:
        go_by(g, 0, 1);
        return 1;
    case SK_PGUP:
        go_by(g, -page, 0);
        return 1;
    case SK_PGDN:
        go_by(g, page, 0);
        return 1;
    case SK_HOME:
        tui_grid_go(g, g->row, 0);
        return 1;
    case SK_END:
        tui_grid_go(g, g->row, (u16)(g->cols - 1));
        return 1;
    case SK_CTRL | SK_HOME:
        tui_grid_go(g, 0, 0);
        return 1;
    case SK_CTRL | SK_END:
        tui_grid_go(g, (u16)(g->rows - 1), (u16)(g->cols - 1));
        return 1;
    case SK_TAB:
        go_next(g, 1);
        return 1;
    case SK_SHIFT | SK_TAB:
        go_next(g, -1);
        return 1;
    }
    return 0;
}

int tui_grid_key(TuiGrid *g, u16 key)
{
    if (g->edit != NULL) {
        text_key(g, key);
        return 1;
    }
    if (move_key(g, key))
        return 1;
    if (g->host->change == NULL)
        return 0;
    if (key == SK_ENTER || key == SK_F1 + 1) {
        (void)begin(g, 0);
        return 1;
    }
    if (key == SK_DEL) {
        if (g->row < g->rows && g->col < g->cols &&
            g->host->change(g->ctx, g->row, g->col, "") != GE_OK)
            scr_bell();
        tui_grid_damage(g, g->row, g->col);
        return 1;
    }
    if (key < ' ' || key >= 0x100 || key == 127)
        return 0;
    if (begin(g, 1))
        text_key(g, key);
    return 1;
}

/* Cell at a place in the grid; 0 if there is none. */
static int cell_at(const TuiGrid *g, int x, int y, u16 *row, u16 *col)
{
    int at = 0;

    *row = (u16)(g->top + y - HEAD);
    if (y < HEAD || y >= g->ch || x < 0 || x >= room(g) || *row >= g->rows)
        return 0;
    for (*col = g->left; *col < g->cols; ++*col) {
        at += width_of(g, *col) + 1;
        if (x < at)
            return 1;
    }
    return 0;
}

int tui_grid_mouse(TuiGrid *g, const TuiEvent *ev)
{
    const int x = ev->x - g->x, y = ev->y - g->y;
    u16 row, col;
    int thumb;

    if (x < 0 || y < 0 || x >= g->cw || y >= g->ch)
        return 0;
    if (ev->mouse == SM_WHEEL_UP || ev->mouse == SM_WHEEL_DOWN) {
        if (g->edit == NULL)
            go_by(g, ev->mouse == SM_WHEEL_UP ? -3 : 3, 0);
        return 1;
    }
    if ((ev->mouse != SM_PRESS && ev->mouse != SM_MOVE) || ev->button != 1)
        return 0;
    if (has_bar(g) && x == g->cw - 1) {
        if (ev->mouse != SM_PRESS || y < HEAD || !tui_grid_done(g, 1))
            return 1;
        thumb = 1 + tui_bar_thumb(g->top, (u32)(g->rows - body(g)), body(g));
        row = (u16)(y - HEAD);
        go_by(g, row == 0 ? -1 : (int)row == body(g) - 1 ? 1 :
              (int)row < thumb ? -body(g) : (int)row > thumb ? body(g) : 0, 0);
        return 1;
    }
    if (!cell_at(g, x, y, &row, &col))
        return 1;
    if (row == g->row && col == g->col) {
        if (ev->mouse != SM_PRESS || g->edit != NULL)
            return 1;
        if (g->host->change != NULL)
            (void)begin(g, 0);
        return 2;
    }
    if (tui_grid_done(g, 1))
        tui_grid_go(g, row, col);
    return 1;
}

/* ---- setting up ---- */

void tui_grid_init(TuiGrid *g, const TuiGridHost *host, void *ctx, u16 rows,
                   u16 cols)
{
    memset(g, 0, sizeof *g);
    g->host = host;
    g->ctx = ctx;
    g->rows = rows;
    g->cols = cols;
}

void tui_grid_place(TuiGrid *g, TuiWin *w, int x, int y, int cw, int ch)
{
    if (w == NULL) {
        g->w = NULL;            /* it may be gone */
        (void)tui_grid_done(g, 0);
        return;
    }
    g->w = w;
    g->x = (i16)x;
    g->y = (i16)y;
    g->cw = (i16)cw;
    g->ch = (i16)ch;
    fit(g);
    damage_all(g);
    put_cursor(g);
}

void tui_grid_count(TuiGrid *g, u16 rows, u16 cols)
{
    (void)tui_grid_done(g, 0);
    g->rows = rows;
    g->cols = cols;
    if (g->row >= rows)
        g->row = (u16)(rows ? rows - 1 : 0);
    if (g->col >= cols)
        g->col = (u16)(cols ? cols - 1 : 0);
    fit(g);
    damage_all(g);
    put_cursor(g);
}

void tui_grid_focus(TuiGrid *g, int on)
{
    g->focus = (u8)on;
    recolor(g, g->row, g->col);
    put_cursor(g);
}

/* ================= linear mode ================= */

int tui_grid_line(const TuiGrid *g, char *buf, u16 size)
{
    char head[40], line[50];
    u16 n;

    if (g->rows == 0 || g->cols == 0) {
        gus_strlcat(buf, tui_str(STR_LN_EMPTY), size);
        return -1;
    }
    g->host->cell(g->ctx, TUI_GRID_HEAD, g->col, head, sizeof head);
    gus_fmt(line, sizeof line, tui_str(STR_LN_CELL), head, g->row + 1);
    gus_strlcat(buf, line, size);
    n = (u16)strlen(buf);
    if (g->edit != NULL) {
        gus_strlcat(buf, g->edit, size);
        return n + g->cur;
    }
    if (n + 1 < size)
        g->host->cell(g->ctx, g->row, g->col, buf + n, (u16)(size - n));
    return -1;
}
