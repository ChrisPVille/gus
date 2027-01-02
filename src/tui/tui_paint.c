/* tui_paint.c -- what has to be repainted, and painting it.
 *
 * Damage is kept as a short list of marks: screen rectangles that are out
 * of date in one window, in the background, or in every layer. A mark is
 * painted from the top of the z-order down: each window takes the part it
 * covers, and the up to four rectangles left around it go on to the windows
 * below. So a cell is painted once, by the window that is visible there,
 * and a window is never asked to paint what others hide.
 */
#include "gus.h"
#include "tui_int.h"
#include <string.h>

#define MARKS 12

/* An MK_SHADOW mark asks only for the shadows in it: what is below them is up
 * to date. */
enum { MK_ALL, MK_WIN, MK_BACK, MK_SHADOW };

typedef struct Mark {
    ScrRect r;
    TuiWin *w;                  /* MK_WIN */
    u8 kind;
} Mark;

static Mark marks[MARKS];
static u8 nmarks;
static u8 job;                  /* kind of the mark being painted */
static TuiWin *job_win;
static TuiWin *painting;        /* window inside its paint() */
static ScrRect paint_clip;
static TuiWin *cursor_from;
u8 tui_stale;

/* ---- rectangles ---- */

/* On the keystroke path: works on copies, as r may be a or b and the
 * compiler would read everything twice. */
int tui_rect_cut(ScrRect *r, const ScrRect *a, const ScrRect *b)
{
    i16 x0 = a->x0, y0 = a->y0, x1 = a->x1, y1 = a->y1;

    if (b->x0 > x0)
        x0 = b->x0;
    if (b->y0 > y0)
        y0 = b->y0;
    if (b->x1 < x1)
        x1 = b->x1;
    if (b->y1 < y1)
        y1 = b->y1;
    r->x0 = x0;
    r->y0 = y0;
    r->x1 = x1;
    r->y1 = y1;
    return x0 < x1 && y0 < y1;
}

int tui_rect_inside(const ScrRect *a, const ScrRect *b)
{
    return a->x0 >= b->x0 && a->x1 <= b->x1 && a->y0 >= b->y0 &&
           a->y1 <= b->y1;
}

static int has(const ScrRect *r, int x, int y)
{
    return x >= r->x0 && x < r->x1 && y >= r->y0 && y < r->y1;
}

void tui_rect_unite(ScrRect *a, const ScrRect *b)
{
    a->x0 = GUS_MIN(a->x0, b->x0);
    a->y0 = GUS_MIN(a->y0, b->y0);
    a->x1 = GUS_MAX(a->x1, b->x1);
    a->y1 = GUS_MAX(a->y1, b->y1);
}

/* 1 if the union of the two is a rectangle. */
int tui_rect_joins(const ScrRect *a, const ScrRect *b)
{
    if (a->x0 == b->x0 && a->x1 == b->x1)
        return a->y0 <= b->y1 && b->y0 <= a->y1;
    if (a->y0 == b->y0 && a->y1 == b->y1)
        return a->x0 <= b->x1 && b->x0 <= a->x1;
    return tui_rect_inside(b, a);
}

static void screen_rect(ScrRect *r)
{
    r->x0 = r->y0 = 0;
    r->x1 = (i16)scr_cols();
    r->y1 = (i16)scr_rows();
}

/* ---- marks ---- */

static void add(u8 kind, TuiWin *w, const ScrRect *r)
{
    Mark *m, *same = NULL;
    int i;

    tui_stale = 1;
    for (i = 0, m = marks; i < nmarks; i++, m++) {
        if (tui_rect_inside(r, &m->r) &&
            (m->kind == MK_ALL || (m->kind == kind && m->w == w)))
            return;
        if (m->kind == kind && m->w == w) {
            if (tui_rect_joins(&m->r, r)) {
                tui_rect_unite(&m->r, r);
                return;
            }
            same = m;
        }
    }
    if (nmarks < MARKS) {
        m->r = *r;
        m->w = w;
        m->kind = kind;
        nmarks++;
    } else if (same != NULL) {
        tui_rect_unite(&same->r, r);
    } else {
        tui_rect_unite(&marks[0].r, r);
        marks[0].kind = MK_ALL;
        marks[0].w = NULL;
    }
}

void tui_damage(const ScrRect *r)
{
    ScrRect s;

    screen_rect(&s);
    if (tui_rect_cut(&s, &s, r))
        add(MK_ALL, NULL, &s);
}

void tui_damage_win(TuiWin *w, const ScrRect *r)
{
    ScrRect s;

    if (w == NULL) {
        screen_rect(&s);
        if (tui_rect_cut(&s, &s, r))
            add(MK_BACK, NULL, &s);
    } else if (tui_rect_cut(&s, &w->vis, r)) {
        add(MK_WIN, w, &s);
    }
}

void tui_damage_shade(const ScrRect *r)
{
    ScrRect s;

    screen_rect(&s);
    if (tui_rect_cut(&s, &s, r))
        add(MK_SHADOW, NULL, &s);
}

void tui_damage_drop(TuiWin *w)
{
    int i, n = 0;

    for (i = 0; i < nmarks; i++)
        if (marks[i].w != w || marks[i].kind != MK_WIN)
            marks[n++] = marks[i];
    nmarks = (u8)n;
    if (tui_nlaters > 0)
        tui_later_forget(w, NULL);
    if (cursor_from == w)
        cursor_from = NULL;
}

void tui_damage_all(void)
{
    ScrRect r;

    nmarks = 0;
    screen_rect(&r);
    if (r.x1 > 0)
        add(MK_ALL, NULL, &r);
}

void tui_damage_move(TuiWin *w, const ScrRect *area, int dx, int dy)
{
    ScrRect s;
    Mark *m;
    int i;

    for (i = 0, m = marks; i < nmarks; i++, m++) {
        if ((m->kind != MK_ALL && m->w != w) ||
            !tui_rect_cut(&s, &m->r, area))
            continue;
        /* The part in the area moves; keeping the old place as well keeps
         * it one rectangle. */
        s.x0 = (i16)(s.x0 - dx);
        s.x1 = (i16)(s.x1 - dx);
        s.y0 = (i16)(s.y0 - dy);
        s.y1 = (i16)(s.y1 - dy);
        if (tui_rect_cut(&s, &s, area))
            tui_rect_unite(&m->r, &s);
    }
}

void tui_damage_frame(TuiWin *w, int part)
{
    ScrRect r, o;
    int bl, bt, br, bb;

    if (!(w->flags & (TW_FRAME | TW_VSCROLL | TW_HSCROLL)))
        return;
    tui_win_borders(w, &bl, &bt, &br, &bb);
    o.x0 = w->x;
    o.y0 = w->y;
    o.x1 = (i16)(w->x + w->w);
    o.y1 = (i16)(w->y + w->h);
    if (bt && (part == TF_ALL || part == TF_TITLE)) {
        r = o;
        r.y1 = (i16)(o.y0 + bt);
        tui_damage_win(w, &r);
    }
    if (bl && part == TF_ALL) {
        r = o;
        r.x1 = (i16)(o.x0 + bl);
        tui_damage_win(w, &r);
    }
    if (br && (part == TF_ALL || part == TF_VBAR)) {
        r = o;
        r.x0 = (i16)(o.x1 - br);
        tui_damage_win(w, &r);
    }
    if (bb && (part == TF_ALL || part == TF_HBAR)) {
        r = o;
        r.y0 = (i16)(o.y1 - bb);
        tui_damage_win(w, &r);
    }
}

int tui_shadow_rect(const TuiWin *w, int strip, ScrRect *r)
{
    ScrRect s;

    if (w->flags & TWI_FLAT)
        return 0;
    screen_rect(&s);
    r->x0 = (i16)(w->x + (strip ? 2 : w->w));
    r->x1 = (i16)(w->x + w->w + 2);
    r->y0 = (i16)(w->y + (strip ? w->h : 1));
    r->y1 = (i16)(w->y + w->h + strip);
    return tui_rect_cut(r, r, &s);
}

/* ---- frames ---- */

void tui_win_borders(const TuiWin *w, int *l, int *t, int *r, int *b)
{
    int edge = (w->flags & (TW_FRAME | TW_ZOOMED)) == TW_FRAME;

    *l = edge;
    *t = (w->flags & TW_FRAME) != 0;
    *r = edge || (w->flags & TW_VSCROLL);
    *b = edge || (w->flags & TW_HSCROLL);
}

void tui_bar_cell(int x, int y, int i, int n, int thumb, int vertical,
                  ScrAttr a)
{
    u8 ch = SG_SHADE;

    if (n >= 3 && i == 0)
        ch = vertical ? SG_UP : SG_LEFT;
    else if (n >= 3 && i == n - 1)
        ch = vertical ? SG_DOWN : SG_RIGHT;
    else if (thumb >= 0 && i == thumb + 1) {
        ch = SG_BLOCK;
        a = tui_attr(TR_SCROLL_THUMB);
    }
    scr_put(x, y, ch, a);
}

/* The top row of a frame. */
static void paint_title(const TuiWin *w, ScrAttr a, int active, int dbl)
{
    int popup = w->flags & TW_POPUP, len = (int)strlen(w->title);
    int x, max = w->w - 6;
    char buf[TW_CAPTION_MAX];
    const char *s = w->title;
    ScrAttr t;

    if (w->flags & TW_ZOOMED) {
        scr_hline(w->x, w->y, w->w, (u8)(dbl ? SG_DHLINE : SG_HLINE), a);
    } else {
        scr_put(w->x, w->y, (u8)(dbl ? SG_DULCORNER : SG_ULCORNER), a);
        scr_hline(w->x + 1, w->y, w->w - 2,
                  (u8)(dbl ? SG_DHLINE : SG_HLINE), a);
        scr_put(w->x + w->w - 1, w->y,
                (u8)(dbl ? SG_DURCORNER : SG_URCORNER), a);
    }
    if ((w->flags & TW_SIZABLE) && scr_caps()->mouse && w->w > 10) {
        scr_put(w->x + w->w - 3, w->y,
                (u8)(w->flags & TW_ZOOMED ? SG_DOWN : SG_UP), a);
        max -= 2;
    }
    if (len == 0 || max < 1)
        return;
    t = tui_attr(popup ? TR_DIALOG_TITLE :
                 active ? TR_TITLE_ACTIVE : TR_TITLE);
    if (len > max) {
        tui_title_fit(w, max, buf);
        s = buf;
        len = max;
    }
    x = w->x + (w->w - len) / 2;
    scr_put(x - 1, w->y, ' ', t);
    scr_putn(x, w->y, (const u8 *)s, len, t);
    scr_put(x + len, w->y, ' ', t);
}

/* Paints the part of the borders inside r, which is the clip. */
static void paint_frame(TuiWin *w, const ScrRect *r)
{
    int active = w == tui_win_active(), popup = w->flags & TW_POPUP;
    int dbl = active && !popup && scr_caps()->colors != 0;
    int right = w->x + w->w - 1, bottom = w->y + w->h - 1;
    int bl, bt, br, bb, i, n;
    ScrAttr a = tui_attr(popup ? TR_DIALOG_FRAME :
                         active ? TR_FRAME_ACTIVE : TR_FRAME);
    ScrAttr s = tui_attr(TR_SCROLL);
    u8 vl = (u8)(dbl ? SG_DVLINE : SG_VLINE);

    tui_win_borders(w, &bl, &bt, &br, &bb);
    if (bt && r->y0 <= w->y)
        paint_title(w, a, active, dbl);
    if (bl && r->x0 <= w->x)
        for (i = GUS_MAX(r->y0, w->client.y0);
             i < GUS_MIN(r->y1, w->client.y1); i++)
            scr_put(w->x, i, vl, a);
    if (br && r->x1 > right) {
        n = w->client.y1 - w->client.y0;
        for (i = GUS_MAX(r->y0, w->client.y0);
             i < GUS_MIN(r->y1, w->client.y1); i++)
            if (w->flags & TW_VSCROLL)
                tui_bar_cell(right, i, i - w->client.y0, n, w->vthumb, 1, s);
            else
                scr_put(right, i, vl, a);
    }
    if (w->edge != NULL)
        tui_edge_paint(w, r);
    if (bb && r->y1 > bottom) {
        if (bl)
            scr_put(w->x, bottom,
                    (u8)(dbl ? SG_DLLCORNER : SG_LLCORNER), a);
        n = w->client.x1 - w->client.x0;
        if (w->flags & TW_HSCROLL)
            for (i = GUS_MAX(r->x0, w->client.x0);
                 i < GUS_MIN(r->x1, w->client.x1); i++)
                tui_bar_cell(i, bottom, i - w->client.x0, n, w->hthumb, 0, s);
        else
            scr_hline(w->client.x0, bottom, n,
                      (u8)(dbl ? SG_DHLINE : SG_HLINE), a);
        if (br)
            scr_put(right, bottom,
                    (u8)(dbl ? SG_DLRCORNER : SG_LRCORNER), a);
    }
}

/* ---- painting ---- */

static void paint_win(TuiWin *w, const ScrRect *r)
{
    ScrRect c;

    if (tui_rect_inside(r, &w->client)) {
        c = *r;
    } else {
        scr_clip(r);
        paint_frame(w, r);
        if (!tui_rect_cut(&c, r, &w->client))
            return;
    }
    scr_clip(&c);
    if (w->cls->paint == NULL) {
        scr_fill(c.x0, c.y0, c.x1 - c.x0, c.y1 - c.y0, ' ',
                 tui_attr(TR_TEXT));
        return;
    }
    paint_clip = c;
    painting = w;
    w->cls->paint(w);
    painting = NULL;
}

static void paint_background(const ScrRect *r)
{
    int last = scr_rows() - 1, y0 = r->y0, y1 = r->y1;

    scr_clip(r);
    if (y0 == 0) {
        tui_menu_paint_bar();
        y0 = 1;
    }
    if (y1 > last) {
        tui_status_paint();
        y1 = last;
    }
    scr_fill(r->x0, y0, r->x1 - r->x0, y1 - y0, ' ', tui_attr(TR_DESKTOP));
}

/* Paints r in w and the windows below it, as far as the job asks for it.
 * Recursion is one level for each window at most: TW_MAX. */
static void visit(TuiWin *w, ScrRect r)
{
    ScrRect in, t;

    for (; w != NULL; w = w->next) {
        if (job == MK_SHADOW && w == job_win) {
            scr_clip(NULL);
            if (scr_caps()->colors)
                scr_recolor(r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0,
                            tui_attr(TR_SHADOW));
            else                /* there is no darker attribute */
                scr_fill(r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0, SG_SHADE,
                         tui_attr(TR_SHADOW));
            return;
        }
        if (!tui_rect_cut(&in, &r, &w->vis))
            continue;
        if (job == MK_ALL || (job == MK_WIN && w == job_win))
            paint_win(w, &in);
        if (job == MK_WIN && w == job_win)
            return;
        if (r.y0 < in.y0) {
            t = r;
            t.y1 = in.y0;
            visit(w->next, t);
        }
        if (r.x0 < in.x0) {
            t = in;
            t.x0 = r.x0;
            t.x1 = in.x0;
            visit(w->next, t);
        }
        if (in.x1 < r.x1) {
            t = in;
            t.x0 = in.x1;
            t.x1 = r.x1;
            visit(w->next, t);
        }
        if (in.y1 < r.y1) {
            t = r;
            t.y0 = in.y1;
            visit(w->next, t);
        }
        return;
    }
    if (job == MK_ALL || job == MK_BACK)
        paint_background(&r);
}

/* Shadows fall on what was just painted in r. */
static void paint_shadows(const ScrRect *r)
{
    TuiWin *w;
    ScrRect s;
    int i;

    /* Popups come first in the list. */
    if (tui_wins == NULL || !(tui_wins->flags & TW_POPUP) || !tui_shadows())
        return;
    job = MK_SHADOW;
    for (w = tui_wins; w != NULL; w = w->next)
        if (w->flags & TW_POPUP)
            for (i = 0; i < 2; i++)
                if (tui_shadow_rect(w, i, &s) && tui_rect_cut(&s, &s, r)) {
                    job_win = w;
                    visit(tui_wins, s);
                }
}

/* ---- the cursor ---- */

void tui_win_cursor_from(TuiWin *w)
{
    cursor_from = w;
    tui_stale = 1;
}

TuiWin *tui_win_keys(void)
{
    return cursor_from != NULL ? cursor_from : tui_win_active();
}

static void place_cursor(void)
{
    TuiWin *w = tui_win_keys();
    TuiWin *u;
    int x = 0, y = 0, shape = 0;

    if (w != NULL && w->cshape) {
        x = w->client.x0 + w->cx;
        y = w->client.y0 + w->cy;
        if (has(&w->client, x, y) && has(&w->vis, x, y)) {
            shape = w->cshape;
            for (u = tui_wins; u != w; u = u->next)
                if (has(&u->vis, x, y))
                    shape = 0;
        }
    }
    scr_cursor(x, y, shape);
}

void tui_update(void)
{
    Mark m;
    int left = 4 * MARKS;       /* in case painting makes new marks */

    tui_stale = 0;
    for (; nmarks > 0 && left > 0; left--) {
        m = marks[--nmarks];
        job = m.kind;
        job_win = m.w;
        if (job != MK_SHADOW)
            visit(tui_wins, m.r);
        paint_shadows(&m.r);
    }
    scr_clip(NULL);
    place_cursor();
    if (tui_linear)
        tui_lin_update();
    scr_flush();
}

/* ---- calls for window classes ---- */

void tui_win_invalidate(TuiWin *w, int x, int y, int cw, int ch)
{
    ScrRect r;

    r.x0 = (i16)(w->client.x0 + x);
    r.y0 = (i16)(w->client.y0 + y);
    r.x1 = (i16)(cw > 0 ? r.x0 + cw : w->client.x1);
    r.y1 = (i16)(ch > 0 ? r.y0 + ch : w->client.y1);
    if (tui_rect_cut(&r, &r, &w->client))
        tui_damage_win(w, &r);
    if (tui_nlaters > 0) {
        r.x0 = (i16)(r.x0 - w->client.x0);
        r.x1 = (i16)(r.x1 - w->client.x0);
        r.y0 = (i16)(r.y0 - w->client.y0);
        r.y1 = (i16)(r.y1 - w->client.y0);
        tui_later_forget(w, &r);
    }
}

/* 1 if all of an area on the screen is w's and nothing lies on it. */
static int uncovered(const TuiWin *w, const ScrRect *r)
{
    const TuiWin *u;
    ScrRect s;
    int i;

    if (!tui_rect_inside(r, &w->vis))
        return 0;
    for (u = tui_wins; u != w; u = u->next) {
        if (tui_rect_cut(&s, r, &u->vis))
            return 0;
        for (i = 0; i < 2 && (u->flags & TW_POPUP); i++)
            if (tui_shadow_rect(u, i, &s) && tui_rect_cut(&s, &s, r))
                return 0;
    }
    return 1;
}

/* CONTRACT NOTE: when more than half of an area goes, repainting all of it
 * costs less than moving the rest; but it sends more, which a serial line
 * would make up for. Borders and the scroll bar stay as they are: scr_move()
 * keeps what is beside the area. */
void tui_win_move(TuiWin *w, int x, int y, int cw, int ch, int dx, int dy)
{
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    ScrRect r, bare;

    if (cw <= 0)
        cw = tui_win_width(w) - x;
    if (ch <= 0)
        ch = tui_win_height(w) - y;
    r.x0 = (i16)(w->client.x0 + x);
    r.y0 = (i16)(w->client.y0 + y);
    r.x1 = (i16)(r.x0 + cw);
    r.y1 = (i16)(r.y0 + ch);
    if (!tui_rect_cut(&r, &r, &w->client) || (dx == 0 && dy == 0))
        return;
    if (tui_nlaters > 0)
        tui_later_move(w, &r, dx, dy);
    cw = r.x1 - r.x0;
    ch = r.y1 - r.y0;
    if (ax >= cw || ay >= ch || !uncovered(w, &r) ||
        (scr_caps()->baud == 0 && (2 * ax > cw || 2 * ay > ch))) {
        tui_damage_win(w, &r);
        return;
    }
    tui_damage_move(w, &r, dx, dy);
    scr_move(&r, dx, dy, tui_attr(TR_TEXT));
    tui_stale = 1;
    if (ay != 0) {
        bare = r;
        if (dy > 0)
            bare.y0 = (i16)(r.y1 - ay);
        else
            bare.y1 = (i16)(r.y0 + ay);
        tui_damage_win(w, &bare);
    }
    if (ax != 0) {
        bare = r;
        if (dx > 0)
            bare.x0 = (i16)(r.x1 - ax);
        else
            bare.x1 = (i16)(r.x0 + ax);
        tui_damage_win(w, &bare);
    }
}

void tui_win_scroll(TuiWin *w, int y0, int y1, int n)
{
    y0 = GUS_MAX(y0, 0);
    if (y0 < y1)
        tui_win_move(w, 0, y0, 0, y1 - y0, 0, n);
}

void tui_win_recolor(TuiWin *w, int x, int y, int cw, int ch, ScrAttr a)
{
    ScrRect r;

    r.x0 = (i16)(w->client.x0 + x);
    r.y0 = (i16)(w->client.y0 + y);
    r.x1 = (i16)(r.x0 + cw);
    r.y1 = (i16)(r.y0 + ch);
    if (!tui_rect_cut(&r, &r, &w->client) || !tui_rect_cut(&r, &r, &w->vis))
        return;
    if (!uncovered(w, &r)) {
        tui_damage_win(w, &r);
        return;
    }
    scr_clip(&r);
    scr_recolor(r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0, a);
    scr_clip(NULL);
    tui_stale = 1;
}

void tw_put(TuiWin *w, int x, int y, u8 ch, ScrAttr a)
{
    if (w == painting)
        scr_put(w->client.x0 + x, w->client.y0 + y, ch, a);
}

int tw_puts(TuiWin *w, int x, int y, const char *s, ScrAttr a)
{
    if (w == painting)
        scr_puts(w->client.x0 + x, w->client.y0 + y, s, a);
    return (int)strlen(s);
}

void tw_putn(TuiWin *w, int x, int y, const u8 *s, int n, ScrAttr a)
{
    if (w == painting)
        scr_putn(w->client.x0 + x, w->client.y0 + y, s, n, a);
}

void tw_fill(TuiWin *w, int x, int y, int cw, int ch, u8 c, ScrAttr a)
{
    if (w == painting)
        scr_fill(w->client.x0 + x, w->client.y0 + y, cw, ch, c, a);
}

void tw_recolor(TuiWin *w, int x, int y, int cw, int ch, ScrAttr a)
{
    if (w == painting)
        scr_recolor(w->client.x0 + x, w->client.y0 + y, cw, ch, a);
}

void tw_dirty_cols(TuiWin *w, int *x0, int *x1)
{
    *x0 = *x1 = 0;
    if (w == painting) {
        *x0 = paint_clip.x0 - w->client.x0;
        *x1 = paint_clip.x1 - w->client.x0;
    }
}

void tw_dirty_rows(TuiWin *w, int *y0, int *y1)
{
    *y0 = *y1 = 0;
    if (w == painting) {
        *y0 = paint_clip.y0 - w->client.y0;
        *y1 = paint_clip.y1 - w->client.y0;
    }
}
