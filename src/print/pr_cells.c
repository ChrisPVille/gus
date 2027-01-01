/* pr_cells.c -- preview driver (PR-7): one page as character cells.
 *
 * The layout is that of the real printer fonts, so the line and page breaks
 * are the true ones. A character cell is usually wider than a printed
 * character: a text that would start on top of the one before it on the same
 * line moves right until it is free, and what passes the right edge is cut.
 */
#include "pr_int.h"
#include <string.h>

#define SAME_LINE PR_PT(5)      /* superscripts belong to their line */
#define MAX_RULES 48

/* A horizontal rule, drawn when the page is complete and it is known which
 * cells are free. */
typedef struct CellRule {
    u8 row, from, to;
} CellRule;

typedef struct CellState {
    u8 on;                      /* this is the wanted page */
    u8 seen;                    /* there was a text on it */
    u8 row, col;                /* cell after the last text */
    u8 from;                    /* its first cell */
    u8 nrules;
    PrLen x, end, y, size;      /* start, end, baseline and font size */
    CellRule rule[MAX_RULES];
} CellState;

static u8 scale(PrLen v, PrLen size, u8 cells)
{
    PrLen c = GUS_MAX(v, 0L) / 10 * cells / (size / 10);

    return (u8)GUS_MIN(c, (PrLen)cells);
}

#define PAGE_COLS(c) ((c)->page ? (c)->page : (c)->cols)

/* The column of a place on the page. */
static u8 across(const PrOut *o, PrLen x)
{
    return scale(x, o->page->width, PAGE_COLS((const PrCells *)o->user));
}

static int cells_begin_doc(PrOut *o)
{
    const PrCells *c = (const PrCells *)o->user;
    u16 size = (u16)((u16)c->cols * c->rows);

    o->state = mem_pcalloc(sizeof(CellState));
    o->x = NULL;
    if (o->state == NULL)
        return GE_NOMEM;
    memset(c->ch, ' ', size);
    if (c->attr != NULL)
        memset(c->attr, 0, size);
    return GE_OK;
}

static int cells_begin_page(PrOut *o, u16 number)
{
    CellState *s = (CellState *)o->state;

    memset(s, 0, sizeof *s);
    s->on = ((const PrCells *)o->user)->want_page == number;
    return GE_OK;
}

static int cells_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                      const u8 *t, u16 n)
{
    const PrCells *c = (const PrCells *)o->user;
    CellState *s = (CellState *)o->state;
    u8 col, attr = 0;
    u16 at;

    if (!s->on || n == 0)
        return GE_OK;
    col = across(o, x);
    if (s->seen && y - s->y < SAME_LINE && s->y - y < SAME_LINE) {
        /* One blank if there was a gap, none within a word. */
        if (x >= s->end - 10 && x <= s->end + 10)
            col = s->col;
        else if (x > s->end && col <= s->col)
            col = (u8)GUS_MIN(s->col + 1, c->cols);
    } else {
        s->row = scale(y, o->page->height, c->rows);
        s->y = y;
    }
    s->seen = 1;
    s->x = x;
    s->size = size;
    s->end = x + pr_page_text_width(o->page, font, size, t, n);
    s->from = col;
    if (font < PR_SYMBOL && (font & PR_F_BOLD))
        attr |= PR_R_BOLD;
    if (font < PR_SYMBOL && (font & PR_F_ITALIC))
        attr |= PR_R_ITALIC;
    if (s->row < c->rows) {
        at = (u16)((u16)s->row * c->cols + col);
        for (; n > 0 && col < c->cols; n--, col++, at++, t++) {
            /* The screen has Latin-1. */
            c->ch[at] = (u8)(*t >= 32 && *t < 127 ? *t
                             : pr_char_in(PR_CS_LATIN1, *t));
            if (c->attr != NULL)
                c->attr[at] = attr;
        }
    }
    s->col = col;
    return GE_OK;
}

static void vertical(const PrCells *c, u8 col, u8 row, u8 end)
{
    u8 *p;

    if (col >= PAGE_COLS(c))
        col = (u8)(PAGE_COLS(c) - 1);
    for (; row < end; row++) {
        p = c->ch + (u16)((u16)row * c->cols + col);
        if (*p == ' ')
            *p = '|';
    }
}

/* Cells that a slanted line comes through, one for each row or column. */
static void slanted(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1)
{
    const PrCells *c = (const PrCells *)o->user;
    const int a = across(o, x0);
    const int b = scale(y0, o->page->height, c->rows);
    const int dx = across(o, x1) - a;
    const int dy = scale(y1, o->page->height, c->rows) - b;
    const int n = GUS_MAX(dx < 0 ? -dx : dx, dy < 0 ? -dy : dy);
    int i, x, y;
    u8 *p;

    for (i = 0; i <= n; i++) {
        x = a + (n ? (int)((i32)dx * i / n) : 0);
        y = b + (n ? (int)((i32)dy * i / n) : 0);
        if (x >= c->cols || y >= c->rows)
            continue;
        p = c->ch + (u16)((u16)y * c->cols + (u16)x);
        if (*p == ' ')
            *p = '.';
    }
}

static u8 shade(int grey)
{
    return (u8)(grey >= 75 ? '#' : grey >= 50 ? '%' : grey >= 35 ? '='
                : grey >= 20 ? ':' : '.');
}

/* Where the edges of an area cross the height y, from left to right. */
static int crossings(const PrLen *xy, int n, PrLen y, PrLen *at, int most)
{
    PrLen xa, ya, xb, yb, dy, t;
    int i, k, found = 0;

    xa = xy[2 * n - 2];
    ya = xy[2 * n - 1];
    for (i = 0; i < n; i++, xa = xb, ya = yb) {
        xb = xy[2 * i];
        yb = xy[2 * i + 1];
        if ((ya > y) == (yb > y) || found == most)
            continue;
        /* 1/100 pt keep the product within 32 bits. */
        dy = (yb - ya) / 100;
        t = dy != 0 ? xa + (xb - xa) / 100 * ((y - ya) / 100) / dy * 100 : xa;
        for (k = found++; k > 0 && at[k - 1] > t; k--)
            at[k] = at[k - 1];
        at[k] = t;
    }
    return found;
}

/* Fills the cells whose middle is in the area; but at least one in a row,
 * and one row. */
static int cells_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen width)
{
    const PrCells *c = (const PrCells *)o->user;
    const PrLen cw = o->page->width / PAGE_COLS(c), ch = o->page->height / c->rows;
    PrLen at[8], top = xy[1], low = xy[1], y;
    int i, r, r1, x, x1, found;

    if (!((const CellState *)o->state)->on)
        return GE_OK;
    for (i = 1; i < n; i++) {
        top = GUS_MIN(top, xy[2 * i + 1]);
        low = GUS_MAX(low, xy[2 * i + 1]);
    }
    top = GUS_MAX(top, 0L);
    r = (int)((top + ch / 2) / ch);
    r1 = (int)((low + ch / 2) / ch);
    if (r1 <= r) {
        r = (int)((top + low) / 2 / ch);
        r1 = r + 1;
    }
    for (; r < r1 && r < c->rows; r++) {
        y = r * ch + ch / 2;
        if (y <= top || y >= low)
            y = (top + low) / 2;
        found = crossings(xy, n, y, at, 8);
        for (i = 0; i + 1 < found; i += 2) {
            x = (int)((GUS_MAX(at[i], 0L) + cw / 2) / cw);
            x1 = (int)((GUS_MAX(at[i + 1], 0L) + cw / 2) / cw);
            if (x1 <= x) {
                x = (int)(GUS_MAX((at[i] + at[i + 1]) / 2, 0L) / cw);
                x1 = x + 1;
            }
            for (; x < x1 && x < c->cols; x++)
                c->ch[(u16)((u16)r * c->cols + (u16)x)] = shade(grey);
        }
    }
    return GE_OK;
}

static int cells_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                      PrLen width)
{
    const PrCells *c = (const PrCells *)o->user;
    CellState *s = (CellState *)o->state;
    CellRule *r;
    u8 i, row = scale(y0, o->page->height, c->rows);

    if (!s->on)
        return GE_OK;
    if (x0 != x1 && y0 != y1) {
        slanted(o, x0, y0, x1, y1);
        return GE_OK;
    }
    if (x0 == x1) {
        /* A change bar comes behind the text of its line, and stands in the row
         * of that. A line may begin and end in others. */
        if (width == PR_BAR_W && s->seen && s->y >= y0 && s->y < y1 &&
            y1 - y0 < 2 * (o->page->height / c->rows)) {
            vertical(c, across(o, x0), s->row,
                     (u8)GUS_MIN(s->row + 1, c->rows));
            return GE_OK;
        }
        i = scale(y1 - 1, o->page->height, c->rows);
        vertical(c, across(o, x0), row,
                 (u8)GUS_MIN(i + 1, c->rows));
        return GE_OK;
    }
    if (s->seen && x0 == s->x && y0 > s->y - s->size / 2 &&
        y0 < s->y + s->size / 6) {
        /* A line under the last text, or through it. */
        if (c->attr != NULL && s->row < c->rows)
            for (i = s->from; i < s->col; i++)
                c->attr[(u16)((u16)s->row * c->cols + i)] |=
                    y0 > s->y ? PR_R_UNDER : PR_R_STRIKE;
        return GE_OK;
    }
    if (s->nrules < MAX_RULES) {
        r = &s->rule[s->nrules++];
        r->row = row;
        r->from = across(o, x0);
        r->to = across(o, x1);
    }
    return GE_OK;
}

/* Draws a rule into a row if it has no text there. */
static int draw_free(const PrCells *c, const CellRule *r, u8 row)
{
    u8 *p = c->ch + (u16)((u16)row * c->cols);
    u8 i;

    for (i = r->from; i < r->to; i++)
        if (p[i] != ' ' && p[i] != '|' && p[i] != '-')
            return 0;
    for (i = r->from; i < r->to; i++)
        p[i] = '-';
    return 1;
}

/* Puts each horizontal rule into its row or the one above, or underlines
 * the text above it when neither is free. */
static int cells_end_page(PrOut *o)
{
    const PrCells *c = (const PrCells *)o->user;
    const CellState *s = (const CellState *)o->state;
    const CellRule *r;
    u8 i, k, row;

    for (i = 0; i < s->nrules; i++) {
        r = &s->rule[i];
        row = (u8)GUS_MIN(r->row, c->rows - 1);
        if (draw_free(c, r, row))
            continue;
        if (row > 0)
            row--;
        if (draw_free(c, r, row) || c->attr == NULL)
            continue;
        for (k = r->from; k < r->to; k++)
            c->attr[(u16)((u16)row * c->cols + k)] |= PR_R_UNDER;
    }
    return GE_OK;
}

static int cells_end_doc(PrOut *o, u16 pages)
{
    return GE_OK;
}

const PrDriver pr_drv_cells = {
    "cells", 0, cells_begin_doc, cells_begin_page, cells_text, cells_rule,
    cells_end_page, cells_end_doc, cells_area
};
