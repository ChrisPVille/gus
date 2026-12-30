/* scr_move.c -- what the engine asks of a serial terminal besides painting:
 * moving the rest of a row sideways, and finding out that rows moved up or
 * down. Neither is needed on a PC, where scr_drv_pc writes to memory.
 *
 * All this only chooses what is sent. scr_core.c keeps account of what the
 * terminal shows then and sends the rest, so a wrong guess costs bytes and
 * nothing else.
 */
#include "gus.h"
#include "gusscr.h"
#include "scr_int.h"
#include <string.h>

#define GAIN 12         /* cells that moving a part of a row has to save */
#define EDGE_GAIN 8     /* more of them if columns at its right stay */
#define SLACK 4         /* cells in which rows that moved may differ */
#define PROBES 2        /* rows looked for elsewhere */

/* ================= sideways ================= */

/* Number of cells that look different, or any number above limit. */
static int count_diff(const ScrCell *a, const ScrCell *b, int n, int limit)
{
    int d = 0;

    for (; n > 0; n--, a++, b++)
        if (!SCR_SAME(a, b) && ++d > limit)
            break;
    return d;
}

/* 1 if the three cells at a and b look the same. */
static int same3(const ScrCell *a, const ScrCell *b)
{
    return SCR_SAME(a, b) && SCR_SAME(a + 1, b + 1) && SCR_SAME(a + 2, b + 2);
}

/* Moves cells x0..x1-1 of row y left by n (n < 0: right) on the terminal,
 * and in the account of it. Cells that come in are those of the virtual
 * screen; only at the end of the row they are blank. */
static void shift(int y, int x0, int x1, int n)
{
    const int k = n > 0 ? n : -n, w = x1 - x0 - k;
    const ScrCell *v = scr_vrow[y];
    ScrCell *s = scr_srow[y];
    int blank, at, i;

    if (n < 0) {
        if (x1 < scr_cols())
            scr_insdel(x1 - k, y, NULL, k);
        scr_insdel(x0, y, v + x0, k);
        memmove(s + x0 + k, s + x0, (u16)(w * (int)sizeof *s));
        memcpy(s + x0, v + x0, (u16)(k * (int)sizeof *s));
        return;
    }
    at = x1 - k;
    scr_insdel(x0, y, NULL, k);
    if (x1 < scr_cols()) {
        memmove(s + x0, s + x0 + k, (u16)(w * (int)sizeof *s));
        scr_insdel(at, y, v + at, k);
        memcpy(s + at, v + at, (u16)(k * (int)sizeof *s));
        return;
    }
    /* Some terminals give the new last cells the old one's rendition. */
    blank = SCR_BLANK(s + x1 - 1);
    memmove(s + x0, s + x0 + k, (u16)(w * (int)sizeof *s));
    for (i = at; i < x1; i++) {
        s[i].ch = (u8)(blank ? ' ' : 0);
        s[i].mono = 0;
        s[i].color = 0x07;
    }
}

/* Does what scr_move() has noted, if that helps in row y. */
static int shift_noted(int y, int *lo, int hi)
{
    const ScrRect *r = &scr_shift.r;
    const int n = scr_shift.n, k = n > 0 ? n : -n;
    const int w = r->x1 - r->x0 - k;
    const ScrCell *v = scr_vrow[y] + r->x0, *s = scr_srow[y] + r->x0;
    int gain = GAIN + k, was;

    if (n == 0 || y < r->y0 || y >= r->y1 || *lo >= r->x1 || hi < r->x0 ||
        w <= 0)
        return 0;
    if (r->x1 < scr_cols())
        gain += EDGE_GAIN;
    was = count_diff(v, s, r->x1 - r->x0, 127);
    if (was <= gain)
        return 0;
    if (n > 0)
        s += k;
    else
        v += k;
    if (memcmp(v, s, (u16)(w * (int)sizeof *v)) != 0 &&
        count_diff(v, s, w, was - gain) + gain > was)
        return 0;
    shift(y, r->x0, r->x1, n);
    *lo = GUS_MIN(*lo, (int)r->x0);
    return 1;
}

int scr_shift_row(int y, int *lo, int hi)
{
    const ScrCell *v = scr_vrow[y] + *lo, *s = scr_srow[y] + *lo;
    int n = scr_cols() - 1 - *lo;       /* cells after the first */
    int ins, was;

    if (shift_noted(y, lo, hi))
        return 1;
    /* A character was typed or deleted. */
    ins = same3(v + 1, s);
    if (!ins && !same3(v, s + 1))
        return 0;
    was = count_diff(v, s, hi - *lo + 1, 255);
    if (was < GAIN || count_diff(ins ? v + 1 : v, ins ? s : s + 1, n,
                                 was - GAIN) + GAIN > was)
        return 0;
    shift(y, *lo, scr_cols(), ins ? -1 : 1);
    return 1;
}

/* ================= up and down ================= */

/* 1 if row y of the virtual screen has the characters of row k of the
 * terminal, but for a few (a scroll bar). */
static int moved_from(int y, int k)
{
    const ScrCell *v = scr_vrow[y], *s = scr_srow[k];
    int left = scr_cols(), d = 0;

    if (memcmp(v, s, (u16)(left * (int)sizeof *v)) == 0)
        return 1;               /* half as long, and mostly so */
    for (; left > 0; left--, v++, s++)
        if (v->ch != s->ch && ++d > SLACK)
            return 0;
    return 1;
}

/* 1 if the three cells at a and b have the same characters. */
static int match3(const ScrCell *a, const ScrCell *b)
{
    return a->ch == b->ch && a[1].ch == b[1].ch && a[2].ch == b[2].ch;
}

/* Row k that row y came from, between y0 and y1: the nearest. -1 if there is
 * none, or if the row need not be sent. */
static int origin(int y, int y0, int y1)
{
    const ScrCell *v = scr_vrow[y], *s = scr_srow[y];
    int x, d;

    for (x = 0; v[x].ch == s[x].ch; x++)
        if (x == scr_cols() - 3)
            return -1;
    x = GUS_MIN(x, scr_cols() - 3);
    /* First where the row changed: nearly all that are others differ there. */
    for (d = 1; y - d >= y0 || y + d <= y1; d++) {
        if (y + d <= y1 && match3(v + x, scr_srow[y + d] + x) &&
            moved_from(y, y + d))
            return y + d;
        if (y - d >= y0 && match3(v + x, scr_srow[y - d] + x) &&
            moved_from(y, y - d))
            return y - d;
    }
    return -1;
}

int scr_find_scroll(int y0, int y1, int *top, int *bot)
{
    const int cols = scr_cols();
    int i, y, a, b, k = -1, n, gain;

    if (cols < 3)
        return 0;
    for (i = 1, y = 0; i <= PROBES && k < 0; i++) {
        y = y0 + (y1 - y0) * i / (PROBES + 1);
        k = origin(y, y0, y1);
    }
    if (k < 0)
        return 0;
    n = k - y;
    for (a = y; a > y0 && a - 1 + n >= y0 && moved_from(a - 1, a - 1 + n); )
        a--;
    for (b = y; b < y1 && b + 1 + n <= y1 && moved_from(b + 1, b + 1 + n); )
        b++;
    /* The rows that come in are sent whole. */
    gain = -(n > 0 ? n : -n) * (cols / 2) - 2 * GAIN;
    for (y = a; y <= b && gain <= 0; y++)
        gain += count_diff(scr_vrow[y], scr_srow[y], cols, -gain);
    if (gain <= 0)
        return 0;
    *top = GUS_MIN(a, a + n);
    *bot = GUS_MAX(b, b + n);
    return n;
}
