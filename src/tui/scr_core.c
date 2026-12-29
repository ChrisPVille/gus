/* scr_core.c -- the screen engine: virtual screen, drawing, differencing.
 *
 * Both screens are arrays of row pointers, so scrolling rotates pointers.
 * Each row has a range of columns touched since the last flush; outside it
 * the virtual and the shown row look the same. A pending scroll is applied
 * to the terminal and to the shown rows at the next flush; dirty ranges
 * travel with their rows, so any net amount of scrolling leaves that
 * invariant intact.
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
#define SHIFT_GAIN 12   /* cells it has to save */
#define CLEAN_LO 255

u8 scr_see;
void (*scr_insdel)(int x, int y, const ScrCell *ins);
u8 scr_more;
u32 scr_nbytes;

static const ScrDriver *drv;
static ScrCaps caps;
static int cols, rows;
static ScrCell **vrow;          /* the virtual screen */
static ScrCell **srow;          /* what the terminal shows */
static u8 dlo[256], dhi[256];   /* touched columns; CLEAN_LO, 0 = none */
static int ymin, ymax;          /* rows that may be touched */
static ScrRect clip;
static int pend_top, pend_bot, pend_n;  /* scroll not yet sent */
static u8 repaint;              /* nothing is known of the terminal */
static u8 away;                 /* scr_suspend: the driver is closed */
static int cur_x, cur_y, cur_shape;
static u32 ncells;

/* ---- buffers ---- */

static void free_rows(ScrCell **r, int n)
{
    int y;

    if (r == NULL)
        return;
    for (y = 0; y < n; y++)
        mem_pfree(r[y]);
    mem_pfree(r);
}

static ScrCell **alloc_rows(int w, int h)
{
    ScrCell **r = (ScrCell **)mem_pcalloc((u16)(h * sizeof(ScrCell *)));
    int y;

    if (r == NULL)
        return NULL;
    for (y = 0; y < h; y++) {
        r[y] = (ScrCell *)mem_palloc((u16)(w * sizeof(ScrCell)));
        if (r[y] == NULL) {
            free_rows(r, h);
            return NULL;
        }
    }
    return r;
}

static void blank_row(ScrCell *c, ScrAttr a)
{
    int done = 1, n;

    c->ch = ' ';
    c->mono = SCR_ATTR_MONO(a);
    c->color = SCR_ATTR_COLOR(a);
    for (; done < cols; done += n) {    /* copying is faster than storing */
        n = GUS_MIN(done, cols - done);
        memcpy(c + done, c, (u16)(n * (int)sizeof *c));
    }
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
        blank_row(s[y], SCR_ATTR_DEF);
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

/* Cuts the run of *n cells at (*x, y) to the clip rectangle. Returns the
 * number of cells cut off on the left, or -1 if nothing is left. */
static int cut(int *x, int y, int *n)
{
    int skip = 0;

    if (y < clip.y0 || y >= clip.y1 || *n <= 0 || *x >= clip.x1)
        return -1;
    if (*x < clip.x0) {
        skip = clip.x0 - *x;
        if (skip >= *n)
            return -1;
        *n -= skip;
        *x = clip.x0;
    }
    if (*n > clip.x1 - *x)
        *n = clip.x1 - *x;
    return skip;
}

/* Draws n cells: the bytes at s, or if s is NULL the character ch. All
 * drawing goes through here, so the loops are written for the 68010: cells
 * are taken as their three bytes, cells at both ends that stay as they are
 * are skipped, and those between are stored without looking. */
static void run(int x, int y, const u8 *s, u8 ch, int n, ScrAttr a)
{
    const u8 mono = SCR_ATTR_MONO(a), color = SCR_ATTR_COLOR(a);
    u8 *c, *e, k;
    u16 left;
    int skip = cut(&x, y, &n);

    if (skip < 0)
        return;
    c = &vrow[y][x].ch;
    left = (u16)n;
    if (s == NULL) {
        if (ch == 0)
            ch = ' ';
        while (*c == ch && c[1] == mono && c[2] == color) {
            c += sizeof(ScrCell);
            if (--left == 0)
                return;
        }
        x += n - (int)left;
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
    s += skip;
    /* A NUL differs from the blank it is stored as: that only costs time. */
    while (*c == *s && c[1] == mono && c[2] == color) {
        c += sizeof(ScrCell);
        s++;
        if (--left == 0)
            return;
    }
    x += n - (int)left;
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
    u8 mono = SCR_ATTR_MONO(a), color = SCR_ATTR_COLOR(a);
    ScrCell *c;
    int cx, n;

    for (; h > 0 && y < clip.y1; h--, y++) {
        cx = x;
        n = w;
        if (cut(&cx, y, &n) < 0)
            continue;
        touch(y, cx, cx + n - 1);
        for (c = vrow[y] + cx; n > 0; n--, c++) {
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
static void rotate(ScrCell **r, int top, int bot, int up)
{
    ScrCell *t;
    u16 n = (u16)((bot - top) * sizeof *r);

    if (up) {
        t = r[top];
        memmove(r + top, r + top + 1, n);
        r[bot] = t;
    } else {
        t = r[bot];
        memmove(r + top + 1, r + top, n);
        r[top] = t;
    }
}

/* Sends the pending scroll to the terminal. */
static void apply_scroll(void)
{
    int n = pend_n, up = n > 0;

    pend_n = 0;
    if (n == 0)
        return;
    /* Vacated rows are asked for in the default rendition, the only one
     * every terminal delivers; the caller's fill is painted if different. */
    drv->scroll(pend_top, pend_bot, n, SCR_ATTR_DEF);
    for (n = up ? n : -n; n > 0; n--) {
        rotate(srow, pend_top, pend_bot, up);
        blank_row(srow[up ? pend_bot : pend_top], SCR_ATTR_DEF);
    }
}

void scr_scroll(int top, int bot, int n, ScrAttr fill)
{
    int up = n > 0, h, k, y;

    top = GUS_MAX(top, 0);
    bot = GUS_MIN(bot, rows - 1);
    h = bot - top + 1;
    if (h <= 0 || n == 0)
        return;
    k = up ? n : -n;
    if (k > h || k < 0)
        k = h;
    if (pend_n != 0 && (pend_top != top || pend_bot != bot))
        apply_scroll();
    pend_top = top;
    pend_bot = bot;
    pend_n += up ? k : -k;

    ymin = GUS_MIN(ymin, top);
    ymax = GUS_MAX(ymax, bot);
    for (; k > 0; k--) {
        rotate(vrow, top, bot, up);
        if (up) {
            memmove(dlo + top, dlo + top + 1, h - 1);
            memmove(dhi + top, dhi + top + 1, h - 1);
        } else {
            memmove(dlo + top + 1, dlo + top, h - 1);
            memmove(dhi + top + 1, dhi + top, h - 1);
        }
        y = up ? bot : top;
        blank_row(vrow[y], fill);
        touch(y, 0, cols - 1);
    }
    if (repaint || drv->scroll == NULL || !caps.scroll_region ||
        pend_n >= h || pend_n <= -h) {
        touch_rows(top, bot);
        pend_n = 0;
    }
}

/* ---- flushing ---- */

/* For cells of the same character in different attributes: 1 if the
 * terminal cannot tell. */
static int alike(const ScrCell *a, const ScrCell *b)
{
    u8 d;

    if (scr_see == SCR_SEE_ALL)
        return 0;
    if (scr_see == SCR_SEE_MONO) {
        d = (u8)(a->mono ^ b->mono);
        if (a->ch == ' ')
            d &= SCR_UNDER | SCR_REVERSE;
    } else {
        d = (u8)(a->color ^ b->color);
        d &= a->ch == ' ' ? 0x70 : 0x7F;
    }
    return d == 0;
}

#define SAME(a, b) ((a)->ch == (b)->ch && (((a)->mono == (b)->mono && \
    (a)->color == (b)->color) || alike(a, b)))

/* Number of cells that look different. */
static int count_diff(const ScrCell *a, const ScrCell *b, int n)
{
    int d = 0;

    for (; n > 0; n--, a++, b++)
        if (!SAME(a, b))
            d++;
    return d;
}

/* 1 if the three cells at a and b look the same. */
static int same3(const ScrCell *a, const ScrCell *b)
{
    return SAME(a, b) && SAME(a + 1, b + 1) && SAME(a + 2, b + 2);
}

/* Moves the rest of the row on the terminal by one character if that saves
 * repainting most of lo..hi. Returns 1 if it did. */
static int shift_row(int y, int lo, int hi)
{
    ScrCell *v = vrow[y] + lo, *s = srow[y] + lo;
    int n = cols - 1 - lo;      /* cells after the first */
    int ins = same3(v + 1, s);
    int blank;

    if (!ins && !same3(v, s + 1))
        return 0;
    if (count_diff(ins ? v + 1 : v, ins ? s : s + 1, n) + SHIFT_GAIN >
        count_diff(v, s, hi - lo + 1))
        return 0;
    if (ins) {
        scr_insdel(lo, y, v);
        memmove(s + 1, s, n * sizeof *s);
        *s = *v;
    } else {
        /* Some terminals give the new last cell the old one's rendition. */
        blank = SCR_BLANK(s + n);
        scr_insdel(lo, y, NULL);
        memmove(s, s + 1, n * sizeof *s);
        s[n].ch = (u8)(blank ? ' ' : 0);
        s[n].mono = 0;
        s[n].color = 0x07;
    }
    return 1;
}

/* First column from which the row is blank to its end, if at least
 * ERASE_MIN of the columns up to hi would be erased, else cols. */
static int find_tail(const ScrCell *v, int lo, int hi)
{
    int t = cols;

    if (scr_see == SCR_SEE_ALL || hi - lo + 1 < ERASE_MIN ||
        !SCR_BLANK(v + hi))
        return cols;
    while (t > lo && SCR_BLANK(v + t - 1))
        t--;
    return hi - t + 1 < ERASE_MIN ? cols : t;
}

/* 1 if the unchanged cells between columns a and b are cheaper to rewrite
 * than to jump over: few, plain and in the rendition of cell a. */
static int small_gap(const ScrCell *v, int a, int b)
{
    const ScrCell *c = v + a;

    if (b - a > GAP_MAX + 1 || scr_see == SCR_SEE_ALL)
        return 0;
    for (a++; a < b; a++)
        if (v[a].ch < ' ' || v[a].mono != c->mono || v[a].color != c->color)
            return 0;
    return 1;
}

/* Last column of the run of different cells after column x, not beyond end: a
 * fast path for repainting. Single equal ones among them that small_gap would
 * allow (the spaces of a new text) do not end the run, nor do characters that
 * are now in reverse, such as the blanks of a menu over an empty line. */
static APART int changed_run(const ScrCell *v, const ScrCell *s, int x, int end)
{
    const u8 rev = (u8)(scr_see == SCR_SEE_MONO ? SCR_REVERSE : 0);
    u16 left = (u16)(end - x);

    v += x;
    s += x;
    if (left != 0) do {
        v++;
        s++;
        if (v->ch != s->ch || ((v->mono ^ s->mono) & rev))
            continue;
        if (left == 1 || v[1].ch == s[1].ch || v->ch < ' ' ||
            v->mono != v[-1].mono || v->color != v[-1].color ||
            scr_see == SCR_SEE_ALL)
            break;
    } while (--left != 0);
    return end - (int)left;
}

/* The first column from x to hi whose cells look different, else hi + 1. */
static APART int skip_same(const ScrCell *v, const ScrCell *s, int x, int hi)
{
    const u8 mono = (u8)(scr_see == SCR_SEE_MONO);
    u16 left;

    if (x > hi)
        return x;
    left = (u16)(hi - x + 1);
    v += x;
    s += x;
    do {
        if (v->ch != s->ch || ((v->mono != s->mono ||
            (!mono && v->color != s->color)) && !alike(v, s)))
            break;
        v++;
        s++;
    } while (--left != 0);
    return hi + 1 - (int)left;
}

/* Sends the differences in one row. */
static void flush_row(int y)
{
    ScrCell *v = vrow[y], *s = srow[y];
    int lo = dlo[y], hi = dhi[y];
    int x, a, last, tail;

    dlo[y] = CLEAN_LO;
    dhi[y] = 0;
    lo = skip_same(v, s, lo, hi);
    if (lo > hi)
        return;
    while (SAME(v + hi, s + hi))
        hi--;
    if (scr_insdel != NULL && hi - lo >= SHIFT_MIN && shift_row(y, lo, hi)) {
        hi = cols - 1;
        lo = skip_same(v, s, lo, hi);
        if (lo > hi)
            return;
        while (SAME(v + hi, s + hi))
            hi--;
    }
    tail = find_tail(v, lo, hi);
    for (x = lo; x <= hi; ) {
        /* v[x] differs: extend the span while the next change is near. */
        a = last = x;
        while (last < tail) {
            last = changed_run(v, s, last, hi);
            x = skip_same(v, s, last + 1, hi);
            if (x > hi || (x > last + 1 && !small_gap(v, last, x)))
                break;
            last = x;
        }
        if (last >= tail)
            last = x = cols - 1;
        drv->put(a, y, v + a, last - a + 1);
        ncells += last - a + 1;
        if (x == last)
            break;
    }
    memcpy(s + lo, v + lo, (hi - lo + 1) * sizeof *s);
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
        apply_scroll();
    }
    for (y = ymin; y <= ymax; y++)
        if (dlo[y] != CLEAN_LO)
            flush_row(y);
    ymin = 255;
    ymax = -1;
    drv->cursor(cur_x, cur_y, cur_shape);
    drv->flush();
}

void scr_invalidate(void)
{
    repaint = 1;
    pend_n = 0;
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
