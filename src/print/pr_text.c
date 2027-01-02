/* pr_text.c -- line printer driver (PR-6): plain characters on the grid of the
 * page, 10 to an inch and 6 lines to an inch unless it says otherwise (and the
 * printer is set to that). Bold, underline and strike-out are printed over the
 * line after a carriage return. Rules are made of - and |; areas are left out.
 * Characters outside ASCII are in the set of the setting print.charset. */
#include "pr_int.h"

#define ROWS 3                  /* printed in one step */

typedef struct TextState {
    PrGrid grid;
    u16 pages;
    u8 look[PR_GRID_COLS];
    u16 row, blank;             /* next one to print, empty ones before */
} TextState;

static void text_drop(PrOut *o)
{
    if (o->state != NULL)
        pr_grid_clear(&((TextState *)o->state)->grid);
}

static const PrDriverX text_x = { text_drop, NULL, NULL, NULL };

/* Prints over the line where look a is set: ch, or with 0 the characters
 * themselves. */
static void overstrike(PrOut *o, u8 n, u8 a, u8 ch)
{
    const TextState *s = (const TextState *)o->state;
    const u8 *sign = s->grid.sign;

    if (o->plain)
        return;
    while (n > 0 && (!(s->look[n - 1] & a) ||
                     (ch == 0 && sign[n - 1] == ' ')))
        n--;
    if (n == 0)
        return;
    io_putc(o->w, '\r');
    pr_grid_masked(o->w, &s->grid, s->look, n, a, ch);
}

static void put_signs(PrOut *o, u8 n)
{
    const PrGrid *g = &((const TextState *)o->state)->grid;
    const u8 *p = g->sign, *end = p + n, *from;

    while (p < end) {
        for (from = p; p < end && *p < 128; p++)
            ;
        io_write(o->w, from, (u16)(p - from));
        if (p < end)
            pr_put_char(o->w, g->set, *p++);
    }
}

static int text_begin_doc(PrOut *o)
{
    TextState *s = (TextState *)mem_pcalloc(sizeof(TextState));

    if (s == NULL)
        return GE_NOMEM;
    o->state = s;
    o->x = &text_x;
    s->grid.set = pr_text_set();
    return GE_OK;
}

static int text_begin_page(PrOut *o, u16 number)
{
    TextState *s = (TextState *)o->state;

    (void)number;
    if (s->pages++ > 0)
        io_putc(o->w, '\f');
    pr_grid_begin(&s->grid, o->page);
    return io_wr_err(o->w);
}

static int text_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                     const u8 *t, u16 n)
{
    return pr_grid_text(&((TextState *)o->state)->grid, x, y, font, size, t,
                        n);
}

static int text_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                     PrLen width)
{
    (void)width;
    return pr_grid_rule(&((TextState *)o->state)->grid, x0, y0, x1, y1);
}

static int text_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen width)
{
    return GE_OK;
}

static int text_end_page(PrOut *o)
{
    TextState *s = (TextState *)o->state;
    u16 left = ROWS;
    u8 n, k;

    for (; s->row < s->grid.used; s->row++) {
        if (o->sliced && left-- == 0)
            return GE_BUSY;
        n = pr_grid_row(&s->grid, s->row, s->look, 0);
        if (n == 0) {
            s->blank++;
            continue;
        }
        for (; s->blank > 0; s->blank--)
            io_write(o->w, "\r\n", 2);
        for (k = n; k > 0 && s->grid.sign[k - 1] == ' '; k--)
            ;
        put_signs(o, k);
        overstrike(o, n, PR_G_BOLD, 0);
        overstrike(o, n, PR_G_UNDER, '_');
        overstrike(o, n, PR_G_STRIKE, '-');
        io_write(o->w, "\r\n", 2);
    }
    pr_grid_clear(&s->grid);
    s->row = s->blank = 0;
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
