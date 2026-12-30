/* pr_grid.c -- a page of characters, for the drivers whose printer has fonts
 * of its own on a fixed grid (pr_text.c, pr_escp.c).
 *
 * The whole page is kept until it ends, since columns, notes and the lines
 * between columns do not come from the top to the bottom. Rows are allocated
 * in blocks of BLOCK_ROWS when something is put into them: a full A4 page
 * takes about 11 KB. */
#include "pr_int.h"
#include <string.h>

#define BLOCK_ROWS 8
#define UNDER_FROM(ch) ((ch) / 4 * 3)   /* a rule this deep in a cell
                                         * underlines */

/* Address of a row in its block, which is locked; NULL if there is no such row
 * or, with make = 0, nothing in it. */
static u8 *row_lock(PrGrid *g, u16 row, int make)
{
    MemH *h;
    u8 *p;

    if (row >= g->rows)
        return NULL;
    h = &g->block[row / BLOCK_ROWS];
    if (*h == 0) {
        if (!make)
            return NULL;
        *h = mem_calloc((u16)(2 * BLOCK_ROWS * g->cols));
        if (*h == 0) {
            g->err = GE_NOMEM;
            return NULL;
        }
    }
    p = (u8 *)mem_lock(*h);
    if (make && row >= g->used)
        g->used = (u16)(row + 1);
    return p + (u16)(2 * g->cols * (row % BLOCK_ROWS));
}

static void row_unlock(PrGrid *g, u16 row)
{
    mem_unlock(g->block[row / BLOCK_ROWS]);
}

/* ---- a page ---- */

void pr_grid_clear(PrGrid *g)
{
    u16 i;

    for (i = 0; i < PR_GRID_BLOCKS; i++) {
        mem_free(g->block[i]);
        g->block[i] = 0;
    }
    g->used = 0;
}

void pr_grid_begin(PrGrid *g, const PrPage *p)
{
    PrLen n;

    pr_grid_clear(g);
    g->cw = pr_cell_w(p);
    g->ch = pr_cell_h(p);
    n = p->width / g->cw;
    g->cols = (u8)GUS_MIN(n, (PrLen)PR_GRID_COLS);
    n = p->height / g->ch;
    g->rows = (u16)GUS_MIN(n, (PrLen)PR_GRID_BLOCKS * BLOCK_ROWS);
}

static u8 col_of(const PrGrid *g, PrLen x)
{
    PrLen c = GUS_MAX(x, 0L) / g->cw;

    return (u8)GUS_MIN(c, (PrLen)g->cols);
}

static u16 row_of(const PrGrid *g, PrLen y)
{
    PrLen r = GUS_MAX(y, 0L) / g->ch;

    return (u16)GUS_MIN(r, 65535L);
}

int pr_grid_text(PrGrid *g, PrLen x, PrLen y, int font, PrLen size,
                 const u8 *t, u16 n)
{
    const u16 row = row_of(g, y);
    u8 *p = row_lock(g, row, 1);
    /* The layout asks for characters of twice the width. */
    const u8 wide = g->wide && size * 6 / 10 >= 2 * g->cw;
    u8 c, look = 0;

    if (p == NULL)
        return g->err;
    if (font < PR_SYMBOL && (font & PR_F_BOLD))
        look |= PR_G_BOLD;
    if (font < PR_SYMBOL && (font & PR_F_ITALIC))
        look |= PR_G_ITALIC;
    for (c = col_of(g, x); n > 0 && c + wide < g->cols; n--, t++, c++) {
        if (*t != ' ') {
            p[2 * c] = (u8)(*t == PR_BULLET ? '*'
                            : *t < 32 || *t == 127 || *t == 0xA0 ? ' '
                            : *t == 0xAD ? '-' : *t);
            p[2 * c + 1] = (u8)((p[2 * c + 1] & (PR_G_UNDER | PR_G_STRIKE)) |
                                look | (wide ? PR_G_WIDE : 0));
        }
        if (wide) {
            c++;
            if (*t != ' ') {
                p[2 * c] = 0;
                p[2 * c + 1] |= PR_G_HALF;
            }
        }
    }
    row_unlock(g, row);
    return GE_OK;
}

static int is_free(const u8 *cell)
{
    return cell[0] == 0 && !(cell[1] & (PR_G_ACROSS | PR_G_DOWN | PR_G_HALF));
}

int pr_grid_rule(PrGrid *g, PrLen x0, PrLen y0, PrLen x1, PrLen y1)
{
    u16 row = row_of(g, y0);
    u8 c = col_of(g, x0), end = col_of(g, x1);
    u8 *p;
    int under;

    if (x0 == x1) {
        for (; y0 < y1 && c < g->cols; y0 += g->ch) {
            row = row_of(g, y0);
            p = row_lock(g, row, 1);
            if (p == NULL)
                return g->err;
            if (is_free(p + 2 * c))
                p[2 * c + 1] |= PR_G_DOWN;
            row_unlock(g, row);
        }
        return GE_OK;
    }
    p = row_lock(g, row, 1);
    if (p == NULL)
        return g->err;
    under = y0 % g->ch >= UNDER_FROM(g->ch);
    for (; c < end; c++) {
        if (under)
            p[2 * c + 1] |= PR_G_UNDER;
        else if (is_free(p + 2 * c))
            p[2 * c + 1] |= PR_G_ACROSS;
        else
            p[2 * c + 1] |= PR_G_STRIKE;
    }
    row_unlock(g, row);
    return GE_OK;
}

/* ---- reading it ---- */

/* Sets bit in to[c] where a rule goes down through row. */
static void see_down(PrGrid *g, u16 row, u8 *to, u8 bit)
{
    const u8 *p = row_lock(g, row, 0);
    u8 c;

    if (p == NULL)
        return;
    for (c = 0; c < g->cols; c++)
        if (p[2 * c + 1] & PR_G_DOWN)
            to[c] |= bit;
    row_unlock(g, row);
}

/* Puts codes of lines for the rules of row p, joined to those of the rows
 * above and below: sides is 4 and 8 where they have one. A
 * rule ends in the cell before the edge of its table: the corner goes into the
 * edge's column. */
static void join(PrGrid *g, const u8 *p, const u8 *sides)
{
    u8 c, k;

    for (c = 0; c < g->cols; c++) {
        if (p[2 * c] != 0 || (p[2 * c + 1] & PR_G_HALF))
            continue;
        if (p[2 * c + 1] & PR_G_DOWN) {
            g->sign[c] = 12;
            continue;
        }
        k = (u8)((c > 0 && (p[2 * c - 1] & PR_G_ACROSS) ? 1 : 0) |
                 (p[2 * c + 1] & PR_G_ACROSS ? 2 : 0));
        if (k == 0)
            continue;
        k |= sides[c];
        if (k != 1)             /* 1: beyond the end of the rule */
            g->sign[c] = k;
    }
}

u8 pr_grid_row(PrGrid *g, u16 row, u8 *look, int lines)
{
    u8 *p;
    u8 c, n = 0;

    memset(g->sign, ' ', sizeof g->sign);
    memset(look, 0, g->cols);
    if (lines) {                /* one row is locked at a time */
        if (row > 0)
            see_down(g, (u16)(row - 1), look, 4);
        see_down(g, (u16)(row + 1), look, 8);
    }
    p = row_lock(g, row, 0);
    if (p == NULL)
        return 0;
    if (lines)
        join(g, p, look);
    for (c = 0; c < g->cols; c++) {
        if (p[2 * c] != 0)
            g->sign[c] = p[2 * c];
        else if (!lines && (p[2 * c + 1] & (PR_G_ACROSS | PR_G_DOWN)))
            g->sign[c] = p[2 * c + 1] & PR_G_DOWN ? '|' : '-';
        look[c] = p[2 * c + 1];
        if (g->sign[c] != ' ' ||
            (look[c] & (PR_G_UNDER | PR_G_STRIKE)))
            n = (u8)(c + 1);
    }
    row_unlock(g, row);
    return n;
}

void pr_grid_masked(IoWr *w, const PrGrid *g, const u8 *look, u8 n, u8 a,
                    u8 ch)
{
    u8 i;

    for (i = 0; i < n; i++)
        pr_put_char(w, g->set, (u8)(!(look[i] & a) ? ' '
                                    : ch != 0 ? ch : g->sign[i]));
}
