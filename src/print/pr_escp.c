/* pr_escp.c -- dot-matrix printers with their own fonts (PR-20): ESC/P as the
 * Epson FX (9 pins) and LQ (24 pins) and their many likes read it.
 *
 * Characters stand on the grid of the page: 10, 12, 15 or 17 to an inch (the
 * last is condensed type, 17.14) and 6 or 8 lines to an inch. Text of 14
 * points and more is set in double width. The FX has no 15 to the inch and
 * prints 17 then, so that all of it is on the paper though further to the left.
 * Rules are made of the line characters of code page 437 on an LQ, of - and |
 * on an FX, not all of which have them.
 *
 * Accented letters: an LQ gets those of code page 437. An FX has them only in
 * its national sets, where they take the place of brackets and the like: ESC R
 * goes to one for a character and back. Both do that for what the table lacks,
 * such as the Danish o. With the setting print.charset both get code page 437
 * or 850; the latter is loaded with a command of ESC/P 2. What is nowhere loses
 * its accent. */
#include "pr_int.h"

#define ESC "\033"

/* Characters of the national sets that an FX-80 has had since 1983: the
 * character, the number of the set, and its place there. */
static const u8 PR_CODE national[][3] = {
    { 0xA1, 7, '[' }, { 0xA3, 3, '#' }, { 0xA4, 5, '$' }, { 0xA5, 8, '\\' },
    { 0xA7, 2, '@' }, { 0xA8, 1, '~' }, { 0xB0, 1, '[' }, { 0xBF, 7, ']' },
    { 0xC4, 2, '[' }, { 0xC5, 4, ']' }, { 0xC6, 4, '[' }, { 0xC9, 5, '@' },
    { 0xD1, 7, '\\' }, { 0xD6, 2, '\\' }, { 0xD8, 4, '\\' },
    { 0xDC, 2, ']' }, { 0xDF, 2, '~' }, { 0xE0, 1, '@' }, { 0xE4, 2, '{' },
    { 0xE5, 4, '}' }, { 0xE6, 4, '{' }, { 0xE7, 1, '\\' }, { 0xE8, 1, '}' },
    { 0xE9, 1, '{' }, { 0xEC, 6, '~' }, { 0xF1, 7, '|' }, { 0xF2, 6, '|' },
    { 0xF6, 2, '|' }, { 0xF8, 4, '|' }, { 0xF9, 1, '|' }, { 0xFC, 2, '}' }
};

typedef struct EscState {
    PrGrid grid;
    u8 lq;
    u8 now;                     /* PR_G_* that are switched on */
    u8 cpi, lpi, lines;         /* set in the printer; 0: not yet */
    u8 look[PR_GRID_COLS];
    u16 row, blank;             /* next one to print, empty ones before */
} EscState;

static void esc_drop(PrOut *o)
{
    if (o->state != NULL)
        pr_grid_clear(&((EscState *)o->state)->grid);
}

static const PrDriverX esc_x = { esc_drop, NULL, NULL, NULL };

static int begin_doc(PrOut *o, u8 lq)
{
    EscState *s = (EscState *)mem_pcalloc(sizeof(EscState));

    if (s == NULL)
        return GE_NOMEM;
    o->state = s;
    o->x = &esc_x;
    s->lq = lq;
    s->grid.wide = 1;
    io_write(o->w, ESC "@" ESC "O", 4);         /* reset, no skipping over
                                                 * the perforation */
    s->grid.set = PR_CS_ASCII;
    if (lq)
        s->grid.set = PR_CS_437;
    if (pr_charset == PR_CS_437 || pr_charset == PR_CS_850)
        s->grid.set = pr_charset;
    if (s->grid.set == PR_CS_850)               /* as table 1 */
        io_write(o->w, ESC "(t\3\0\1\3\0", 8);
    if (s->grid.set != PR_CS_ASCII)     /* table 1; 128 to 159 print, too */
        io_write(o->w, ESC "t\1" ESC "6", 5);
    return io_wr_err(o->w);
}

static int fx_begin_doc(PrOut *o)
{
    return begin_doc(o, 0);
}

static int lq_begin_doc(PrOut *o)
{
    return begin_doc(o, 1);
}

/* Pitch, line spacing and page length where they change. The printer counts
 * the length in lines of the present spacing. */
static void set_page(PrOut *o)
{
    EscState *s = (EscState *)o->state;
    const PrPage *p = o->page;
    const u8 cpi = (u8)(p->cpi != 0 ? p->cpi : 10);
    const u8 lpi = (u8)(p->lpi == 8 ? 8 : 6);
    const u8 lines = (u8)GUS_MIN(s->grid.rows, 127);

    if (cpi != s->cpi) {
        s->cpi = cpi;
        io_putc(o->w, 0x12);                    /* condensed off */
        if (cpi == 15 && s->lq)
            io_write(o->w, ESC "g", 2);
        else
            io_write(o->w, cpi == 12 ? ESC "M" : ESC "P", 2);
        if (cpi == 17 || (cpi == 15 && !s->lq))
            io_putc(o->w, 0x0F);
    }
    if (lpi == s->lpi && lines == s->lines)
        return;
    s->lpi = lpi;
    s->lines = lines;
    if (lpi == 8) {
        io_write(o->w, ESC "0", 2);
    } else {                    /* in 1/216 inch, on 24 pins 1/180 */
        io_write(o->w, ESC "3", 2);
        io_putc(o->w, s->lq ? 30 : 36);
    }
    io_write(o->w, ESC "C", 2);
    io_putc(o->w, lines);
}

static int esc_begin_page(PrOut *o, u16 number)
{
    EscState *s = (EscState *)o->state;

    (void)number;
    pr_grid_begin(&s->grid, o->page);
    set_page(o);
    return io_wr_err(o->w);
}

static int esc_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                    const u8 *t, u16 n)
{
    return pr_grid_text(&((EscState *)o->state)->grid, x, y, font, size, t,
                        n);
}

static int esc_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                    PrLen width)
{
    (void)width;
    return pr_grid_rule(&((EscState *)o->state)->grid, x0, y0, x1, y1);
}

static int esc_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen width)
{
    return GE_OK;
}

/* Switches the printer's looks from s->now to those in look. */
static void set_look(PrOut *o, u8 look)
{
    static const struct {
        u8 bit;
        char on[4], off[4];     /* a length and the command */
    } cmd[] = {
        { PR_G_BOLD, "\2" ESC "E", "\2" ESC "F" },
        { PR_G_ITALIC, "\2" ESC "4", "\2" ESC "5" },
        { PR_G_UNDER, "\3" ESC "-", "\3" ESC "-" },
        { PR_G_WIDE, "\3" ESC "W", "\3" ESC "W" }
    };
    EscState *s = (EscState *)o->state;
    const char *c;
    u8 i;

    if (look == s->now)
        return;
    for (i = 0; i < GUS_COUNT(cmd); i++) {
        if (!((look ^ s->now) & cmd[i].bit))
            continue;
        c = look & cmd[i].bit ? cmd[i].on : cmd[i].off;
        io_write(o->w, c + 1, 2);
        if (c[0] == 3)
            io_putc(o->w, look & cmd[i].bit ? 1 : 0);
    }
    s->now = look;
}

static void put_sign(PrOut *o, u8 c)
{
    const EscState *s = (const EscState *)o->state;
    /* The lines of code page 437, and of 850, by the codes of pr_grid_row. */
    static const u8 PR_CODE lines[16] = {
        ' ', 0xC4, 0xC4, 0xC4, 0xB3, 0xD9, 0xC0, 0xC1,
        0xB3, 0xBF, 0xDA, 0xC2, 0xB3, 0xB4, 0xC3, 0xC5
    };
    u8 i;

    if (c < 128) {
        io_putc(o->w, c < 16 ? lines[c] : c);
        return;
    }
    if (pr_char_has(s->grid.set, c) == 0)
        for (i = 0; i < GUS_COUNT(national); i++)
            if (national[i][0] == c) {
                io_write(o->w, ESC "R", 2);
                io_putc(o->w, national[i][1]);
                io_putc(o->w, national[i][2]);
                io_write(o->w, ESC "R\0", 3);
                return;
            }
    io_putc(o->w, pr_char_in(s->grid.set, c));
}

static void put_row(PrOut *o, u8 n)
{
    EscState *s = (EscState *)o->state;
    const u8 *sign = s->grid.sign;
    u8 c, look, struck = 0;

    for (c = 0; c < n; c++) {
        struck |= s->look[c];
        if (s->look[c] & PR_G_HALF)
            continue;
        look = (u8)(s->look[c] & (PR_G_BOLD | PR_G_ITALIC | PR_G_UNDER |
                                  PR_G_WIDE));
        /* Bold and italic do not show in a blank: no need to switch. */
        if (sign[c] == ' ' && !((look | s->now) & (PR_G_UNDER | PR_G_WIDE)))
            look = s->now;
        set_look(o, look);
        put_sign(o, sign[c]);
    }
    set_look(o, 0);
    if (struck & PR_G_STRIKE) {
        while (!(s->look[n - 1] & PR_G_STRIKE))
            n--;
        io_putc(o->w, '\r');
        pr_grid_masked(o->w, &s->grid, s->look, n, PR_G_STRIKE, '-');
    }
}

static int esc_end_page(PrOut *o)
{
    EscState *s = (EscState *)o->state;
    u8 n;

    while (s->row < s->grid.used) {
        n = pr_grid_row(&s->grid, s->row++, s->look, s->lq);
        s->blank++;             /* the end of this line, too */
        if (n > 0) {
            for (; s->blank > 1; s->blank--)
                io_write(o->w, "\r\n", 2);
            put_row(o, n);
        }
        if (o->sliced)          /* one in each step */
            return GE_BUSY;
    }
    for (; s->blank > 0; s->blank--)
        io_write(o->w, "\r\n", 2);
    pr_grid_clear(&s->grid);
    s->row = 0;
    io_putc(o->w, '\f');
    return io_wr_err(o->w);
}

static int esc_end_doc(PrOut *o, u16 pages)
{
    (void)pages;
    io_write(o->w, ESC "@", 2);
    return io_flush(o->w);
}

const PrDriver pr_drv_fx = {
    "fx", 2, fx_begin_doc, esc_begin_page, esc_text, esc_rule, esc_end_page,
    esc_end_doc, esc_area
};
const PrDriver pr_drv_lq = {
    "lq", 2, lq_begin_doc, esc_begin_page, esc_text, esc_rule, esc_end_page,
    esc_end_doc, esc_area
};
