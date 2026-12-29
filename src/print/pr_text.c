/* pr_text.c -- line printer driver (PR-6): 10 characters per inch, 6 lines
 * per inch. The layout uses the same grid, so every text starts in a cell of
 * its own. Lines come from the top to the bottom of the page and only the
 * current one is kept. Bold, underline and strike-out are printed over the
 * line after a carriage return.
 */
#include "pr_int.h"
#include <string.h>

#define MAX_COLS 240
#define UNDER_FROM 9000L        /* a rule this deep in a cell underlines */

#define AT_BOLD 1
#define AT_UNDER 2
#define AT_STRIKE 4

typedef struct TextState {
    u16 row;                    /* of the line in the buffer */
    u16 pages;
    u8 cols;                    /* width of the page */
    u8 used;                    /* columns in use */
    u8 ch[MAX_COLS];
    u8 at[MAX_COLS];
} TextState;

static void clear_line(TextState *s)
{
    memset(s->ch, ' ', sizeof s->ch);
    memset(s->at, 0, sizeof s->at);
    s->used = 0;
}

/* Prints over the line where attribute a is set: ch, or with 0 the
 * characters themselves. */
static void overstrike(PrOut *o, u8 a, u8 ch)
{
    const TextState *s = (const TextState *)o->state;
    u8 i, n = 0;

    for (i = 0; i < s->used; i++)
        if ((s->at[i] & a) && (ch != 0 || s->ch[i] != ' '))
            n = (u8)(i + 1);
    if (n == 0)
        return;
    io_putc(o->w, '\r');
    for (i = 0; i < n; i++)
        io_putc(o->w, !(s->at[i] & a) ? ' ' : ch != 0 ? ch : s->ch[i]);
}

static void put_line(PrOut *o)
{
    TextState *s = (TextState *)o->state;
    u8 n = s->used;

    if (n == 0)
        return;
    while (n > 0 && s->ch[n - 1] == ' ')
        n--;
    io_write(o->w, s->ch, n);
    overstrike(o, AT_BOLD, 0);
    overstrike(o, AT_UNDER, '_');
    overstrike(o, AT_STRIKE, '-');
    io_write(o->w, "\r\n", 2);
    clear_line(s);
    s->row++;
}

/* Moves down to the row of y. */
static void go_row(PrOut *o, PrLen y)
{
    TextState *s = (TextState *)o->state;
    u16 row = (u16)(GUS_MAX(y, 0L) / PR_CELL_H);

    if (row <= s->row)
        return;
    put_line(o);
    while (s->row < row) {
        io_write(o->w, "\r\n", 2);
        s->row++;
    }
}

static u8 col_of(const TextState *s, PrLen x)
{
    PrLen c = GUS_MAX(x, 0L) / PR_CELL_W;

    return (u8)GUS_MIN(c, (PrLen)s->cols);
}

static int text_begin_doc(PrOut *o)
{
    TextState *s = (TextState *)mem_pcalloc(sizeof(TextState));
    PrLen cols = o->page->width / PR_CELL_W;

    if (s == NULL)
        return GE_NOMEM;
    o->state = s;
    s->cols = (u8)GUS_MIN(cols, (PrLen)MAX_COLS);
    return GE_OK;
}

static int text_begin_page(PrOut *o, u16 number)
{
    TextState *s = (TextState *)o->state;

    if (s->pages++ > 0)
        io_putc(o->w, '\f');
    s->row = 0;
    clear_line(s);
    return io_wr_err(o->w);
}

static int text_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                     const u8 *t, u16 n)
{
    TextState *s = (TextState *)o->state;
    u8 c, bold = font < PR_SYMBOL && (font & PR_F_BOLD) ? AT_BOLD : 0;

    go_row(o, y);
    for (c = col_of(s, x); n > 0 && c < s->cols; n--, c++, t++) {
        if (*t == ' ')
            continue;
        s->ch[c] = (u8)(*t == PR_BULLET ? '*'
                        : *t > 32 && *t < 127 ? *t : ' ');
        s->at[c] = (u8)((s->at[c] & ~AT_BOLD) | bold);
        if (c >= s->used)
            s->used = (u8)(c + 1);
    }
    return io_wr_err(o->w);
}

/* A vertical rule covers the rows that it runs through from top to bottom
 * and is drawn as '|'. A horizontal one is an underline, a line of dashes,
 * or, through text, a strike-out. */
static int text_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                     PrLen width)
{
    TextState *s = (TextState *)o->state;
    u8 c, end;
    int under;

    if (x0 == x1) {
        for (c = col_of(s, x0); y0 < y1; y0 += PR_CELL_H) {
            go_row(o, y0);
            if (c < s->cols && s->ch[c] == ' ') {
                s->ch[c] = '|';
                s->used = (u8)GUS_MAX(s->used, c + 1);
            }
        }
        return io_wr_err(o->w);
    }
    go_row(o, y0);
    under = y0 % PR_CELL_H >= UNDER_FROM;
    end = col_of(s, x1);
    for (c = col_of(s, x0); c < end; c++) {
        if (under)
            s->at[c] |= AT_UNDER;
        else if (s->ch[c] == ' ')
            s->ch[c] = '-';
        else
            s->at[c] |= AT_STRIKE;
    }
    s->used = (u8)GUS_MAX(s->used, end);
    return io_wr_err(o->w);
}

static int text_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen width)
{
    return GE_OK;
}

static int text_end_page(PrOut *o)
{
    put_line(o);
    return io_wr_err(o->w);
}

static int text_end_doc(PrOut *o, u16 pages)
{
    return io_flush(o->w);
}

const PrDriver pr_drv_text = {
    "text", 1, text_begin_doc, text_begin_page, text_text, text_rule,
    text_end_page, text_end_doc, text_area
};
