/* pr_table.c -- widths of the columns of a table from what is in its cells
 * (PR-13), for sources. */
#include "pr_int.h"
#include <string.h>

/* What the layout takes off a column, with rules and without, and a little so
 * that rounding does not break a line. */
#define ROOM (2 * PR_CELL_PAD + 100)

void pr_table_begin(PrTable *t, int ncols)
{
    memset(t, 0, sizeof *t);
    t->ncols = (u8)GUS_MAX(1, GUS_MIN(ncols, PR_MAX_COLS));
}

static void end_word(PrTable *t)
{
    t->least[t->col] = GUS_MAX(t->least[t->col], t->word);
    t->word = 0;
}

void pr_table_cell(PrTable *t, int col)
{
    end_word(t);
    t->want[t->col] = GUS_MAX(t->want[t->col], t->line);
    t->line = 0;
    t->col = (u8)GUS_MAX(0, GUS_MIN(col, t->ncols - 1));
}

void pr_table_text(PrTable *t, int font, PrLen size, const u8 *s, u16 n)
{
    PrLen w;
    u16 k;

    while (n > 0) {
        if (*s == ' ' || *s == '\t') {
            end_word(t);
            t->line += pr_text_width(font, size, s, 1);
            s++;
            n--;
            continue;
        }
        for (k = 1; k < n && s[k] != ' ' && s[k] != '\t'; k++)
            ;
        w = pr_text_width(font, size, s, k);
        t->word += w;
        t->line += w;
        s += k;
        n = (u16)(n - k);
    }
}

void pr_table_widths(PrTable *t, PrLen avail, PrLen most, PrLen *width)
{
    PrLen wants = 0, needs = 0, w, all;
    u8 i;

    pr_table_cell(t, 0);
    for (i = 0; i < t->ncols; i++) {
        w = t->want[i] + ROOM;
        if (most > 0)
            w = GUS_MIN(w, most);
        width[i] = w;
        wants += w;
        needs += GUS_MIN(t->least[i] + ROOM, w);
    }
    for (; i < PR_MAX_COLS; i++)
        width[i] = 0;
    if (wants <= avail)
        return;
    if (needs >= avail) {       /* words will have to be broken */
        for (i = 0; i < t->ncols; i++) {
            w = GUS_MIN(t->least[i] + ROOM, width[i]);
            width[i] = pr_ratio(avail, w, needs);
        }
        return;
    }
    all = wants - needs;
    for (i = 0; i < t->ncols; i++) {
        w = GUS_MIN(t->least[i] + ROOM, width[i]);
        width[i] = w + pr_ratio(avail - needs, width[i] - w, all);
    }
}
