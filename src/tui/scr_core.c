/* scr_core.c -- the screen engine: virtual screen, drawing, differencing.
 *
 * Both screens are arrays of row pointers, so scrolling rotates pointers.
 * Each row has a range of columns touched since the last flush; outside it
 * the virtual and the shown row look the same. A pending scroll is applied
 * to the terminal and to the shown rows at the next flush; dirty ranges
 * travel with their rows, so any net amount of scrolling leaves that
 * invariant intact. What only a serial terminal can do (moving the rest of a
 * row, rows that moved without anybody saying so) is in scr_move.c.
 */
#include "gus.h"
#include "gusscr.h"
#include "gusmem.h"
#include "scr_int.h"
#include <string.h>

#ifdef __GNUC__             /* as in src/text/txbuild.c */
#pragma GCC optimize ("no-ivopts", "no-tree-slsr", "no-tree-forwprop")
#define APART __attribute__((noinline))     /* has registers of its own */
#else
#define APART
#endif

#define GAP_MAX 4       /* unchanged cells rewritten rather than skipped */
#define ERASE_MIN 4     /* blanks worth an erase to the end of the row */
#define SHIFT_MIN 14    /* changed cells worth trying a character insert */
#define EDGE_MAX 8      /* columns beside a moved area that may stay when the
                         * terminal scrolls whole rows */
#define ONE_BY_ONE 8    /* equal cells looked at before comparing CHUNK */
#define CHUNK 16
#define FIND_MIN 4      /* touched rows worth looking for a scroll */
#define TOGETHER 8      /* rows in one block of memory */
#define CLEAN_LO 255
#define ROTATE_MAX 32   /* rows taken out of a band at once */

u8 scr_see;
void (*scr_insdel)(int x, int y, const ScrCell *ins, int n);
u8 scr_more;
u32 scr_nbytes;

static const ScrDriver *drv;
static ScrCaps caps;
static int cols, rows;
ScrCell **scr_vrow;             /* the virtual screen */
ScrCell **scr_srow;             /* what the terminal shows */
#define vrow scr_vrow
#define srow scr_srow
static u8 dlo[256], dhi[256];   /* touched columns; CLEAN_LO, 0 = none */
static int ymin, ymax;          /* rows that may be touched */
static ScrRect clip;
static int pend_top, pend_bot, pend_n;  /* scroll not yet sent */
static u8 repaint;              /* nothing is known of the terminal */
static u8 away;                 /* scr_suspend: the driver is closed */
static int cur_x, cur_y;
int scr_shape;
#define cur_shape scr_shape
static u32 ncells;
static u8 told;                 /* scr_move() or scr_scroll() said what moved */
ScrShift scr_shift;             /* the last move sideways since the flush */

/* ---- buffers ---- */

/* The rows come in blocks of TOGETHER, which are listed behind them: scrolling
 * changes the order of the rows. */
static void free_rows(ScrCell **r, int n)
{
    int i;

    if (r == NULL)
        return;
    for (i = 0; i * TOGETHER < n; i++)
        mem_pfree(r[n + i]);
    mem_pfree(r);
}

static ScrCell **alloc_rows(int w, int h)
{
    ScrCell **r = (ScrCell **)mem_pcalloc(
        (u16)((h + h / TOGETHER + 1) * sizeof(ScrCell *)));
    int y, n;

    if (r == NULL)
        return NULL;
    for (y = 0; y < h; y++) {
        if (y % TOGETHER != 0) {
            r[y] = r[y - 1] + w;
            continue;
        }
        n = GUS_MIN(h - y, TOGETHER);
        r[y] = (ScrCell *)mem_palloc((u16)(n * w * (int)sizeof(ScrCell)));
        r[h + y / TOGETHER] = r[y];
        if (r[y] == NULL) {
            free_rows(r, h);
            return NULL;
        }
    }
    return r;
}

/* Makes n cells blank. */
static void blank_cells(ScrCell *c, int count, ScrAttr a)
{
    int done = 1, n;

    c->ch = ' ';
    c->mono = SCR_ATTR_MONO(a);
    c->color = SCR_ATTR_COLOR(a);
    for (; done < count; done += n) {   /* copying is faster than storing */
        n = GUS_MIN(done, count - done);
        memcpy(c + done, c, (u16)(n * (int)sizeof *c));
    }
}

static void blank_row(ScrCell *c, ScrAttr a)
{
    blank_cells(c, cols, a);
}

static void touch(int y, int lo, int hi)
{
    if (lo < dlo[y])
        dlo[y] = (u8)lo;
    if (hi > dhi[y])
        dhi[y] = (u8)hi;
    if (y < ymin)
        ymin = y;
    if (y > ymax)
        ymax = y;
}

static void touch_rows(int top, int bot)
{
    for (; top <= bot; top++)
        touch(top, 0, cols - 1);
}

static void clean_all(void)
{
    memset(dlo, CLEAN_LO, sizeof dlo);
    memset(dhi, 0, sizeof dhi);
    ymin = 255;
    ymax = -1;
}

/* Allocates blank screens of a new size and drops the old ones. On failure
 * nothing changes. */
static int set_size(int w, int h)
{
    ScrCell **v = alloc_rows(w, h);
    ScrCell **s = alloc_rows(w, h);
    int y;

    if (v == NULL || s == NULL) {
        free_rows(v, h);
        free_rows(s, h);
        return GE_NOMEM;
    }
    free_rows(vrow, rows);
    free_rows(srow, rows);
    vrow = v;
    srow = s;
    cols = w;
    rows = h;
    caps.cols = (u8)w;
    caps.rows = (u8)h;
    for (y = 0; y < h; y++) {
        blank_row(v[y], SCR_ATTR_DEF);
        /* scr_flush() blanks the others when it clears the terminal. */
    }
    clean_all();
    scr_clip(NULL);
    cur_x = cur_y = 0;
    scr_invalidate();
    return GE_OK;
}

int scr_init(const ScrDriver *d)
{
    int r;

    if (drv != NULL)
        return GE_BUSY;
    memset(&caps, 0, sizeof caps);
    scr_see = SCR_SEE_ALL;
    scr_insdel = NULL;
    scr_more = 0;
    scr_nbytes = ncells = 0;
    r = d->open(&caps);
    if (r != GE_OK)
        return r;
    r = caps.cols && caps.rows ? set_size(caps.cols, caps.rows) : GE_RANGE;
    if (r != GE_OK) {
        d->close();
        return r;
    }
    cur_shape = 1;
    drv = d;
    return GE_OK;
}

void scr_shutdown(void)
{
    if (drv == NULL)
        return;
    if (!away)
        drv->close();
    away = 0;
    drv = NULL;
    free_rows(vrow, rows);
    free_rows(srow, rows);
    vrow = srow = NULL;
    cols = rows = 0;
    scr_insdel = NULL;
}

void scr_suspend(void)
{
    if (drv != NULL && !away) {
        drv->close();
        away = 1;
    }
}

int scr_resume(int *resized)
{
    ScrCaps old = caps;
    int r;

    *resized = 0;
    if (drv == NULL || !away)
        return GE_OK;
    scr_see = SCR_SEE_ALL;
    scr_insdel = NULL;
    memset(&caps, 0, sizeof caps);
    r = drv->open(&caps);
    if (r != GE_OK) {
        caps = old;
        return r;
    }
    away = 0;
    if (caps.cols != old.cols || caps.rows != old.rows) {
        /* Without memory for the new size the old one stays. */
        if (caps.cols && caps.rows &&
            set_size(caps.cols, caps.rows) == GE_OK) {
            *resized = 1;
        } else {
            caps.cols = old.cols;
            caps.rows = old.rows;
        }
    }
    scr_invalidate();
    return GE_OK;
}

#ifndef GUS_DOS
void scr_keys_are(u8 clear, u8 set)
{
    caps.keys = (u8)((caps.keys & ~clear) | set);
}
#endif

const ScrCaps *scr_caps(void)
{
    return &caps;
}

int scr_cols(void)
{
    return cols;
}

int scr_rows(void)
{
    return rows;
}

/* ---- drawing ---- */

void scr_clip(const ScrRect *r)
{
    clip.x0 = clip.y0 = 0;
    clip.x1 = (i16)cols;
    clip.y1 = (i16)rows;
    if (r != NULL) {
        clip.x0 = GUS_MAX(clip.x0, r->x0);
        clip.y0 = GUS_MAX(clip.y0, r->y0);
        clip.x1 = GUS_MIN(clip.x1, r->x1);
        clip.y1 = GUS_MIN(clip.y1, r->y1);
    }
}

void scr_get_clip(ScrRect *r)
{
    *r = clip;
}

/* Cuts the run of *n cells at (*x, y) to the clip rectangle. Returns 0 if
 * nothing is left. */
static int cut(int *x, int y, int *n)
{
    const int x0 = GUS_MAX(*x, (int)clip.x0);

    if (y < clip.y0 || y >= clip.y1)
        return 0;
    *n = GUS_MIN(*x + *n, (int)clip.x1) - x0;
    *x = x0;
    return *n > 0;
}

/* Draws n cells: the bytes at s, or if s is NULL the character ch. All
 * drawing goes through here, so the loops are written for the 68010: cells
 * are taken as their three bytes, cells at both ends that stay as they are
 * are skipped, and those between are stored without looking. A dialog makes
 * some 200 calls: what each costs before the first cell counts as well. */
static void run(int x, int y, const u8 *s, u8 ch, int n, ScrAttr a)
{
    const u8 mono = SCR_ATTR_MONO(a), color = SCR_ATTR_COLOR(a);
    u8 *c, *e, k;
    u16 left;

    if (y < clip.y0 || y >= clip.y1)
        return;
    n += x;                     /* the column behind the last */
    if (x < clip.x0) {
        if (s != NULL)
            s += clip.x0 - x;
        x = clip.x0;
    }
    if (n > clip.x1)
        n = clip.x1;
    if (x >= n)
        return;
    c = &vrow[y][x].ch;
    left = (u16)(n - x);
    if (s == NULL) {
        if (ch == 0)
            ch = ' ';
        while (*c == ch && c[1] == mono && c[2] == color) {
            c += sizeof(ScrCell);
            if (--left == 0)
                return;
        }
        x = n - (int)left;
        e = c + left * sizeof(ScrCell);
        do {
            e -= sizeof(ScrCell);
        } while (*e == ch && e[1] == mono && e[2] == color && --left != 0);
        touch(y, x, x + (int)left - 1);
        do {
            *c++ = ch;
            *c++ = mono;
            *c++ = color;
        } while (--left != 0);
        return;
    }
    /* A NUL differs from the blank it is stored as: that only costs time. */
    while (*c == *s && c[1] == mono && c[2] == color) {
        c += sizeof(ScrCell);
        s++;
        if (--left == 0)
            return;
    }
    x = n - (int)left;
    e = c + left * sizeof(ScrCell);
    do {
        e -= sizeof(ScrCell);
    } while (left > 1 && *e == s[left - 1] && e[1] == mono &&
             e[2] == color && --left != 0);
    touch(y, x, x + (int)left - 1);
    do {
        k = *s++;
        if (k == 0)
            k = ' ';
        *c++ = k;
        *c++ = mono;
        *c++ = color;
    } while (--left != 0);
}

void scr_put(int x, int y, u8 ch, ScrAttr a)
{
    run(x, y, NULL, ch, 1, a);
}

int scr_puts(int x, int y, const char *s, ScrAttr a)
{
    int n = (int)strlen(s);

    run(x, y, (const u8 *)s, 0, n, a);
    return n;
}

void scr_putn(int x, int y, const u8 *s, int n, ScrAttr a)
{
    run(x, y, s, 0, n, a);
}

void scr_fill(int x, int y, int w, int h, u8 ch, ScrAttr a)
{
    for (; h > 0 && y < clip.y1; h--, y++)
        run(x, y, NULL, ch, w, a);
}

void scr_recolor(int x, int y, int w, int h, ScrAttr a)
{
    const u8 mono = SCR_ATTR_MONO(a), color = SCR_ATTR_COLOR(a);
    ScrCell *c;
    int cx, n;

    for (; h > 0 && y < clip.y1; h--, y++) {
        cx = x;
        n = w;
        if (!cut(&cx, y, &n))
            continue;
        c = vrow[y] + cx;
        for (; n > 0 && c->mono == mono && c->color == color; n--, cx++)
            c++;                /* one that has it already costs nothing */
        if (n > 0)
            touch(y, cx, cx + n - 1);
        for (; n > 0; n--, c++) {
            c->mono = mono;
            c->color = color;
        }
    }
}

void scr_hline(int x, int y, int w, u8 ch, ScrAttr a)
{
    run(x, y, NULL, ch, w, a);
}

void scr_vline(int x, int y, int h, u8 ch, ScrAttr a)
{
    scr_fill(x, y, 1, h, ch, a);
}

void scr_box(int x, int y, int w, int h, int dbl, ScrAttr a)
{
    u8 hl = dbl ? SG_DHLINE : SG_HLINE;
    u8 vl = dbl ? SG_DVLINE : SG_VLINE;
    u8 corner = dbl ? SG_DULCORNER : SG_ULCORNER;

    if (w < 2 || h < 2)
        return;
    scr_put(x, y, corner, a);
    scr_hline(x + 1, y, w - 2, hl, a);
    scr_put(x + w - 1, y, (u8)(corner + 1), a);
    scr_vline(x, y + 1, h - 2, vl, a);
    scr_vline(x + w - 1, y + 1, h - 2, vl, a);
    scr_put(x, y + h - 1, (u8)(corner + 2), a);
    scr_hline(x + 1, y + h - 1, w - 2, hl, a);
    scr_put(x + w - 1, y + h - 1, (u8)(corner + 3), a);
}

const ScrCell *scr_cell(int x, int y)
{
    return vrow[y] + x;
}

const ScrCell *scr_shown(int x, int y)
{
    return srow[y] + x;
}

/* ---- scrolling ---- */

/* Rotates rows top..bot up by one (or down). */
static void rotate(ScrCell **r, int top, int bot, int k, int up)
{
    ScrCell *t[ROTATE_MAX];
    const int h = bot - top + 1 - k;    /* those that are not taken out */

    memcpy(t, up ? r + top : r + bot + 1 - k, k * sizeof *r);
    memmove(up ? r + top : r + top + k, up ? r + top + k : r + top,
            h * sizeof *r);
    memcpy(up ? r + top + h : r + top, t, k * sizeof *r);
}

static void apply_scroll(void)
{
    int n = pend_n, up = n > 0, k, y;

    pend_n = 0;
    if (n == 0)
        return;
    /* Vacated rows are asked for in the default rendition, the only one
     * every terminal delivers; the caller's fill is painted if different. */
    drv->scroll(pend_top, pend_bot, n, SCR_ATTR_DEF);
    for (n = up ? n : -n; n > 0; n -= k) {
        k = GUS_MIN(n, ROTATE_MAX);
        rotate(srow, pend_top, pend_bot, k, up);
        for (y = 0; y < k; y++)
            blank_row(srow[up ? pend_bot - y : pend_top + y], SCR_ATTR_DEF);
    }
}

/* After the rows top..bot rotated by k: puts the cells of columns x0..x1-1
 * back, so that they stay where they were. */
static void hold_edge(int top, int bot, int k, int up, int x0, int x1)
{
    ScrCell out[ROTATE_MAX], *to;
    const ScrCell *from;
    ScrCell **row;
    const int d = up ? -1 : 1, dk = d * k, stay = bot - top + 1 - k;
    int i, y;

    for (; x0 < x1; x0++) {
        /* From the rows that came in on: each takes the cell of the one that
         * is k further on, the last k those of the first. */
        y = up ? bot : top;
        row = vrow + y;
        for (i = 0; i < k; i++)
            out[i] = row[d * i][x0];
        for (i = -stay; i < k; i++, y += d, row += d) {
            from = i < 0 ? row[dk] + x0 : out + i;
            to = *row + x0;
            if (to->ch != from->ch || to->mono != from->mono ||
                to->color != from->color) {
                *to = *from;
                touch(y, x0, x0);
            }
        }
    }
}

/* scr_scroll() for the columns x0..x1-1; those beside them stay. */
static void scroll_band(int top, int bot, int n, int x0, int x1, ScrAttr fill)
{
    int up = n > 0, h = bot - top + 1, k = up ? n : -n, y, i, left;

    if (k > h || k < 0)
        k = h;
    if (pend_n != 0 && (pend_top != top || pend_bot != bot))
        apply_scroll();
    told = 1;
    pend_top = top;
    pend_bot = bot;
    pend_n += up ? k : -k;

    ymin = GUS_MIN(ymin, top);
    ymax = GUS_MAX(ymax, bot);
    for (left = k; left > 0; left -= k) {
        k = GUS_MIN(left, ROTATE_MAX);
        if (k < h) {
            rotate(vrow, top, bot, k, up);
            memmove(up ? dlo + top : dlo + top + k,
                    up ? dlo + top + k : dlo + top, h - k);
            memmove(up ? dhi + top : dhi + top + k,
                    up ? dhi + top + k : dhi + top, h - k);
            hold_edge(top, bot, k, up, 0, x0);
            hold_edge(top, bot, k, up, x1, cols);
        }
        for (i = 0; i < k; i++) {
            y = up ? bot - i : top + i;
            blank_cells(vrow[y] + x0, x1 - x0, fill);
            touch(y, 0, cols - 1);
        }
    }
    if (repaint || drv->scroll == NULL || !caps.scroll_region ||
        pend_n >= h || pend_n <= -h) {
        touch_rows(top, bot);
        pend_n = 0;
    }
}

void scr_scroll(int top, int bot, int n, ScrAttr fill)
{
    top = GUS_MAX(top, 0);
    bot = GUS_MIN(bot, rows - 1);
    if (top <= bot && n != 0)
        scroll_band(top, bot, n, 0, cols, fill);
}

/* Puts w cells into row y at x, from another row or this one. */
static void copy_cells(int y, int x, const ScrCell *from, int w)
{
    const u16 size = (u16)(w * (int)sizeof *from);
    ScrCell *to = vrow[y] + x;

    if (memcmp(to, from, size) == 0)
        return;                 /* as with empty rows */
    memmove(to, from, size);
    touch(y, x, x + w - 1);
}

static void blank_part(int y, int x, int w, ScrAttr fill)
{
    blank_cells(vrow[y] + x, w, fill);
    touch(y, x, x + w - 1);
}

/* Moves cells up by n rows by copying them. */
static void copy_rows(const ScrRect *r, int n, ScrAttr fill)
{
    const int up = n > 0, w = r->x1 - r->x0;
    int left = r->y1 - r->y0, y = up ? r->y0 : r->y1 - 1;

    for (; left > 0; left--, y += up ? 1 : -1)
        if (y + n >= r->y0 && y + n < r->y1)
            copy_cells(y, r->x0, vrow[y + n] + r->x0, w);
        else
            blank_part(y, r->x0, w, fill);
}

/* Moves cells left by n columns. */
static void copy_cols(const ScrRect *r, int n, ScrAttr fill)
{
    const int k = n > 0 ? n : -n, w = r->x1 - r->x0 - k;
    int y;

    for (y = r->y0; y < r->y1; y++)
        if (w <= 0) {
            blank_part(y, r->x0, w + k, fill);
        } else if (n > 0) {
            copy_cells(y, r->x0, vrow[y] + r->x0 + k, w);
            blank_part(y, r->x0 + w, k, fill);
        } else {
            copy_cells(y, r->x0 + k, vrow[y] + r->x0, w);
            blank_part(y, r->x0, k, fill);
        }
    if (scr_shift.n != 0 && scr_shift.r.x0 == r->x0 &&
        scr_shift.r.x1 == r->x1 && scr_shift.r.y0 == r->y0 &&
        scr_shift.r.y1 == r->y1)
        n += scr_shift.n;
    scr_shift.r = *r;
    scr_shift.n = (i16)(w > 0 ? n : 0);
}

void scr_move(const ScrRect *area, int dx, int dy, ScrAttr fill)
{
    ScrRect r;

    r.x0 = GUS_MAX(area->x0, 0);
    r.y0 = GUS_MAX(area->y0, 0);
    r.x1 = GUS_MIN(area->x1, (i16)cols);
    r.y1 = GUS_MIN(area->y1, (i16)rows);
    if (r.x0 >= r.x1 || r.y0 >= r.y1)
        return;
    told = 1;
    if (dy != 0) {
        if (r.x0 + (cols - r.x1) <= EDGE_MAX && !repaint &&
            drv->scroll != NULL && caps.scroll_region)
            scroll_band(r.y0, r.y1 - 1, dy, r.x0, r.x1, fill);
        else
            copy_rows(&r, dy, fill);
    }
    if (dx != 0)
        copy_cols(&r, dx, fill);
}

/* ---- flushing ---- */

/* For cells of the same character in different attributes: 1 if the
 * terminal cannot tell. */
int scr_alike(const ScrCell *a, const ScrCell *b)
{
    u8 d;

    if (scr_see == SCR_SEE_ALL)
        return 0;
    if (scr_see == SCR_SEE_MONO) {
        d = (u8)(a->mono ^ b->mono);
        if (a->ch == ' ' &&
            !((a->mono | b->mono) & (SCR_UNDER | SCR_REVERSE)))
            return 1;
    } else {
        d = (u8)(a->color ^ b->color);
        d &= a->ch == ' ' ? 0x70 : 0x7F;
    }
    return d == 0;
}

#define SAME(a, b) SCR_SAME(a, b)

/* First column from which the row is blank to its end, if at least
 * ERASE_MIN of the columns up to hi would be erased, else cols. */
static int find_tail(const ScrCell *v, int lo, int hi)
{
    int t = cols;

    if (scr_see == SCR_SEE_ALL || hi - lo + 1 < ERASE_MIN ||
        !SCR_BLANK(v + hi))
        return cols;
    /* A cell and the ones before it that are the same: all of them blank. */
    while (t - lo > CHUNK && SCR_BLANK(v + t - 1) &&
           memcmp(v + t - CHUNK - 1, v + t - CHUNK,
                  CHUNK * sizeof *v) == 0)
        t -= CHUNK;
    while (t > lo && SCR_BLANK(v + t - 1))
        t--;
    return hi - t + 1 < ERASE_MIN ? cols : t;
}

/* The first column from x to hi whose cells look different, else hi + 1. */
static APART int skip_same(const ScrCell *v, const ScrCell *s, int x, int hi)
{
    const u8 mono = (u8)(scr_see == SCR_SEE_MONO);
    u16 left;
    u8 same = 0;

    if (x > hi)
        return x;
    left = (u16)(hi - x + 1);
    v += x;
    s += x;
    do {
        if (v->ch != s->ch || ((v->mono != s->mono ||
            (!mono && v->color != s->color)) && !scr_alike(v, s)))
            break;
        v++;
        s++;
        if (++same == ONE_BY_ONE) {
            /* Most gaps end before this; what does not is long. */
            same = 0;
            while (left > CHUNK && memcmp(v, s, CHUNK * sizeof *v) == 0) {
                v += CHUNK;
                s += CHUNK;
                left -= CHUNK;
            }
        }
    } while (--left != 0);
    return hi + 1 - (int)left;
}

/* Sends columns x..hi of a row where they differ; column x and column hi do.
 * Blanks from column tail on are erased. The spans are found in one pass, as
 * most are a few cells long: a call for each would cost more than its cells.
 * Unchanged cells that are few, plain and in the rendition of those before
 * them (the spaces of a new text) are cheaper to rewrite than to jump over.
 * On a PC screen (SCR_SEE_ALL) they are not. */
static APART void send_spans(int y, int x, int hi, int tail)
{
    const u8 all = (u8)(scr_see == SCR_SEE_ALL);
    const u8 at = (u8)(scr_see == SCR_SEE_MONO ? 1 : 2);
    /* What can be seen of an attribute, on a character and on a blank. Without
     * colours all of it is on a blank with one of these flags, else nothing. */
    const u8 text = (u8)(scr_see == SCR_SEE_COLOR ? 0x7F : 0xFF);
    const u8 blank = (u8)(all ? 0xFF : scr_see == SCR_SEE_COLOR ? 0x70
                                     : SCR_UNDER | SCR_REVERSE);
    const u8 *v = &vrow[y][x].ch, *s = &srow[y][x].ch, *r;
    const int stop = GUS_MIN(tail, hi);         /* nothing after it counts */
    i16 left = (i16)(stop - x);                 /* cells up to there */
    int a, last;
    u8 gap, d;

/* 1 if the cells at v and s, whose characters are the same, look different */
#define ATTR_DIFFERS() ((d = (u8)(v[at] ^ s[at])) != 0 ? \
    ((*v != ' ' ? d & text : at == 1 ? (v[1] | s[1]) & blank : \
      d & blank) != 0) || (all && v[1] != s[1]) : \
    all && v[1] != s[1])
#define NEXT() (v += sizeof(ScrCell), s += sizeof(ScrCell), left--)

    for (;;) {
        /* This cell differs: a span begins. */
        a = stop - left;
        for (;;) {
            if (left <= 0) {
                last = stop - left;
                break;
            }
            do {
                NEXT();
            } while (*v != *s && left != 0);
            if (*v != *s || ATTR_DIFFERS())
                continue;
            last = stop - left - 1;
            r = v - sizeof(ScrCell);
            gap = (u8)(all ? 0 : GAP_MAX);
            while (gap != 0 && *v >= ' ' && v[1] == r[1] && v[2] == r[2]) {
                NEXT();
                if (*v != *s || ATTR_DIFFERS()) {
                    gap = 255;
                    break;
                }
                gap--;
            }
            if (gap != 255)
                break;
        }
        if (last >= tail)
            last = cols - 1;
        drv->put(a, y, vrow[y] + a, last - a + 1);
        ncells += (u16)(last - a + 1);
        if (last >= hi)
            return;
        /* This one does not: look for the next, which is hi at the latest. */
        gap = ONE_BY_ONE;
        do {
            NEXT();
            if (--gap == 0) {
                a = skip_same(vrow[y], srow[y], stop - left, hi);
                left = (i16)(stop - a);
                v = &vrow[y][a].ch;
                s = &srow[y][a].ch;
                break;
            }
        } while (*v == *s && !ATTR_DIFFERS());
    }
#undef ATTR_DIFFERS
#undef NEXT
}

/* The last column from lo to hi whose cells look different; there is one. */
static int last_diff(const ScrCell *v, const ScrCell *s, int lo, int hi)
{
    /* A row that scrolled is touched up to its end: that goes fast. */
    while (hi - lo >= CHUNK && memcmp(v + hi - (CHUNK - 1),
                    s + hi - (CHUNK - 1), CHUNK * sizeof *v) == 0)
        hi -= CHUNK;
    while (SAME(v + hi, s + hi))
        hi--;
    return hi;
}

/* Sends the differences in one row. */
static void flush_row(int y)
{
    ScrCell *v = vrow[y], *s = srow[y];
    int lo = dlo[y], hi = dhi[y];

    dlo[y] = CLEAN_LO;
    dhi[y] = 0;
    lo = skip_same(v, s, lo, hi);
    if (lo > hi)
        return;
    hi = last_diff(v, s, lo, hi);
    if (scr_insdel != NULL && hi - lo >= SHIFT_MIN &&
        scr_shift_row(y, &lo, hi)) {
        hi = cols - 1;
        lo = skip_same(v, s, lo, hi);
        if (lo > hi)
            return;
        hi = last_diff(v, s, lo, hi);
    }
    send_spans(y, lo, hi, find_tail(v, lo, hi));
    memcpy(s + lo, v + lo, (hi - lo + 1) * sizeof *s);
}

/* Many rows are to be sent and nobody said that they moved: looks whether
 * they did (a line inserted, a list painted anew one row further). Looking
 * takes as long as sending some 20 bytes at 9600 baud: without a serial line
 * it does not pay, nor for a menu or a dialog that comes or goes. */
static void find_scroll(void)
{
    int n = 0, y, top, bot;

    for (y = ymin; y <= ymax; y++)
        if (dlo[y] != CLEAN_LO && dhi[y] - dlo[y] >= cols - cols / 4)
            n++;
    if (n < FIND_MIN)
        return;
    n = scr_find_scroll(ymin, ymax, &top, &bot);
    if (n == 0)
        return;
    pend_top = top;
    pend_bot = bot;
    pend_n = n;
    touch_rows(top, bot);
}

void scr_flush(void)
{
    int y;

    if (drv == NULL || away)
        return;
    if (repaint) {
        drv->clear(SCR_ATTR_DEF);
        for (y = 0; y < rows; y++)
            blank_row(srow[y], SCR_ATTR_DEF);
        touch_rows(0, rows - 1);
        repaint = 0;
    } else {
        if (!told && caps.baud != 0 && ymax - ymin >= FIND_MIN - 1 &&
            drv->scroll != NULL && caps.scroll_region)
            find_scroll();
        apply_scroll();
    }
    for (y = ymin; y <= ymax; y++)
        if (dlo[y] != CLEAN_LO)
            flush_row(y);
    ymin = 255;
    ymax = -1;
    scr_shift.n = 0;
    told = 0;
    drv->cursor(cur_x, cur_y, cur_shape);
    drv->flush();
}

void scr_invalidate(void)
{
    repaint = 1;
    pend_n = 0;
    told = 0;
    scr_shift.n = 0;
}

int scr_stand_in(u8 c)
{
    const u8 k = scr_out[c - 128];

    if (k < ' ' || k >= 128)
        return CH_REAL;
    return (c <= 0xA0 && (k == ' ' || k == '"' || k == '\'' || k == '-')) ||
        c == 0xAD || c == 0x82 ? CH_PLAIN : CH_MARKED;
}

u8 scr_at_cursor(void)
{
    return (u8)(cur_shape ? scr_cell(cur_x, cur_y)->ch : 0);
}

void scr_cursor(int x, int y, int shape)
{
    cur_x = GUS_MAX(0, GUS_MIN(x, cols - 1));
    cur_y = GUS_MAX(0, GUS_MIN(y, rows - 1));
    cur_shape = shape;
}

void scr_bell(void)
{
    if (drv != NULL && !away) {
        drv->bell();
        drv->flush();
    }
}

u32 scr_bytes_out(void)
{
    return scr_nbytes;
}

u32 scr_cells_out(void)
{
    return ncells;
}

/* CONTRACT NOTE: the contract does not say who adapts the virtual screen
 * after a resize. It is done here: when SCR_EV_RESIZE is returned the
 * virtual screen has the new size, is blank and will be repainted; the
 * caller only redraws. Without memory for it the old size stays. */
int scr_read(ScrEvent *ev, u16 timeout_ms)
{
    int r;

    if (drv == NULL)
        return GE_EOF;
    r = drv->read(ev, timeout_ms);
    if (r == 1 && ev->type == SCR_EV_RESIZE) {
        if (ev->x < 1 || ev->x > 255 || ev->y < 1 || ev->y > 255 ||
            set_size(ev->x, ev->y) != GE_OK) {
            ev->x = (i16)cols;
            ev->y = (i16)rows;
        }
    }
    return r;
}
