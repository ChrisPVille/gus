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

static int cells_begin_doc(PrOut *o)
{
    const PrCells *c = (const PrCells *)o->user;
    u16 size = (u16)((u16)c->cols * c->rows);

    o->state = mem_pcalloc(sizeof(CellState));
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
    col = scale(x, o->page->width, c->cols);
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
    s->end = x + pr_text_width(font, size, t, n);
    s->from = col;
    if (font < PR_SYMBOL && (font & PR_F_BOLD))
        attr |= PR_R_BOLD;
    if (font < PR_SYMBOL && (font & PR_F_ITALIC))
        attr |= PR_R_ITALIC;
    if (s->row < c->rows) {
        at = (u16)((u16)s->row * c->cols + col);
        for (; n > 0 && col < c->cols; n--, col++, at++, t++) {
            c->ch[at] = (u8)(*t == PR_BULLET ? '*'
                             : *t >= 32 && *t < 127 ? *t : ' ');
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

    if (col >= c->cols)
        col = (u8)(c->cols - 1);
    for (; row < end; row++) {
        p = c->ch + (u16)((u16)row * c->cols + col);
        if (*p == ' ')
            *p = '|';
    }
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
    if (x0 == x1) {
        i = scale(y1 - 1, o->page->height, c->rows);
        vertical(c, scale(x0, o->page->width, c->cols), row,
                 (u8)GUS_MIN(i + 1, c->rows));
        return GE_OK;
    }
    if (s->seen && x0 == s->x && y0 > s->y - s->size / 2 &&
        y0 < s->y + s->size / 6) {
        /* Underline of the last text; a strike-out does not show. */
        if (y0 > s->y && c->attr != NULL && s->row < c->rows)
            for (i = s->from; i < s->col; i++)
                c->attr[(u16)((u16)s->row * c->cols + i)] |= PR_R_UNDER;
        return GE_OK;
    }
    if (s->nrules < MAX_RULES) {
        r = &s->rule[s->nrules++];
        r->row = row;
        r->from = scale(x0, o->page->width, c->cols);
        r->to = scale(x1, o->page->width, c->cols);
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
    cells_end_page, cells_end_doc
};
