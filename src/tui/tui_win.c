/* tui_win.c -- windows: the z-order, opening and closing, placement. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define MIN_W 12                /* smallest size a user can give a window */
#define MIN_H 4
#define KEEP 8                  /* columns that stay on the screen */
#define STEPS 6                 /* places for overlapping windows */

/* The list keeps popups above all other windows. */
TuiWin *tui_wins;
u16 tui_win_gen;
static TuiWin *active;
static u8 nwins;

void tui_work_area(ScrRect *r)
{
    r->x0 = 0;
    r->y0 = 1;
    r->x1 = (i16)scr_cols();
    r->y1 = (i16)GUS_MAX(scr_rows() - 1, 1);
}

static int normal(const TuiWin *w)
{
    return !(w->flags & TW_POPUP);
}

/* First normal window at or below w. */
static TuiWin *skip_popups(TuiWin *w)
{
    while (w != NULL && !normal(w))
        w = w->next;
    return w;
}

TuiWin *tui_win_first(void)
{
    return skip_popups(tui_wins);
}

TuiWin *tui_win_next(const TuiWin *w)
{
    return skip_popups(w->next);
}

int tui_win_count(void)
{
    TuiWin *w;
    int n = 0;

    for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
        n++;
    return n;
}

TuiWin *tui_win_active(void)
{
    return active;
}

TuiWin *tui_win_at(int x, int y)
{
    TuiWin *w;

    for (w = tui_wins; w != NULL; w = w->next)
        if (x >= w->vis.x0 && x < w->vis.x1 && y >= w->vis.y0 &&
            y < w->vis.y1)
            break;
    return w;
}

int tui_win_send(TuiWin *w, int type, u16 key)
{
    TuiEvent ev;

    if (w->cls->event == NULL)
        return 0;
    ev.type = (u8)type;
    ev.mouse = ev.button = 0;
    ev.key = key;
    ev.x = ev.y = 0;
    return w->cls->event(w, &ev);
}

int tui_win_going(const TuiWin *w)
{
    return (w->flags & TWI_GOING) != 0;
}

/* ---- marks in the left border ---- */

void tui_edge_paint(const TuiWin *w, const ScrRect *r)
{
    int y, more;
    int l, t, right, b;
    u8 mark;

    tui_win_borders(w, &l, &t, &right, &b);
    if (!l || r->x0 > w->x)
        return;
    for (y = GUS_MAX(r->y0, w->client.y0); y < GUS_MIN(r->y1, w->client.y1); y++) {
        mark = y - w->client.y0 < (int)w->edge_n ? w->edge[y - w->client.y0] : (u8)0;
        more = mark & TUI_EDGE_MORE;
        if (mark)
            scr_put(w->x, y, (u8)(mark & ~TUI_EDGE_MORE),
                    SCR_ATTR(SCR_ATTR_COLOR(tui_attr(more ? TR_PRESENCE_AT
                                                          : TR_PRESENCE)),
                             more ? SCR_BOLD : 0));
    }
}

void tui_win_edge(TuiWin *w, const u8 *marks, int n)
{
    ScrRect r;
    int l, t, right, b, i;
    u8 was, now;

    if (w->edge == NULL && marks == NULL)
        return;
    n = GUS_MIN(n, 255);
    if (w->edge == NULL || (marks != NULL && n != (int)w->edge_n)) {
        /* Another height: the whole window is painted anyway. */
        mem_pfree(w->edge);
        w->edge = (u8 *)mem_pcalloc((u16)GUS_MAX(n, 1));
        w->edge_n = (u8)n;
        if (w->edge == NULL)
            return;
    }
    tui_win_borders(w, &l, &t, &right, &b);
    for (i = 0; i < (int)w->edge_n; i++) {
        was = w->edge[i];
        now = (u8)(marks != NULL ? marks[i] : 0);
        if (was == now)
            continue;
        w->edge[i] = now;
        if (!l)
            continue;
        r.x0 = w->x;
        r.x1 = (i16)(w->x + 1);
        r.y0 = (i16)(w->client.y0 + i);
        r.y1 = (i16)(r.y0 + 1);
        tui_damage_win(w, &r);
    }
    if (marks == NULL) {
        mem_pfree(w->edge);
        w->edge = NULL;
    }
}

/* ---- the z-order ---- */

static void unlink_win(TuiWin *w)
{
    TuiWin **p = &tui_wins;

    while (*p != w)
        p = &(*p)->next;
    *p = w->next;
    tui_win_gen++;
}

/* Puts w on top of its kind. */
static void link_top(TuiWin *w)
{
    TuiWin **p = &tui_wins;

    if (normal(w))
        while (*p != NULL && !normal(*p))
            p = &(*p)->next;
    w->next = *p;
    *p = w;
    tui_win_gen++;
}

/* Marks the place of w's shadow; fresh: the shadow falls there now, and
 * nothing else changes. */
static void damage_shadow(const TuiWin *w, int fresh)
{
    ScrRect r;
    int i;

    if (!(w->flags & TW_POPUP) || !tui_shadows())
        return;
    for (i = 0; i < 2; i++) {
        if (!tui_shadow_rect(w, i, &r))
            continue;
        if (fresh)
            tui_damage_shade(&r);
        else
            tui_damage(&r);
    }
}

/* Brings w to the top of its kind; only what was hidden is repainted. */
static void raise_win(TuiWin *w)
{
    TuiWin *u = normal(w) ? tui_win_first() : tui_wins;
    ScrRect r;
    int i;

    if (u == w)
        return;
    for (; u != w; u = u->next) {
        tui_damage_win(w, &u->vis);
        for (i = 0; i < 2 && !normal(u); i++)
            if (tui_shadow_rect(u, i, &r))
                tui_damage_win(w, &r);
    }
    damage_shadow(w, 0);
    unlink_win(w);
    link_top(w);
}

/* Sends w to the bottom. */
static void lower_win(TuiWin *w)
{
    TuiWin *u;

    for (u = w->next; u != NULL; u = u->next)
        tui_damage_win(u, &w->vis);
    unlink_win(w);
    for (u = tui_wins; u->next != NULL; u = u->next)
        ;
    u->next = w;
    w->next = NULL;
}

/* Repaints what shows whether a window is active. */
static void damage_look(TuiWin *w)
{
    tui_damage_frame(w, scr_caps()->colors ? TF_ALL : TF_TITLE);
}

static void set_active(TuiWin *w)
{
    TuiWin *old = active;

    if (old == w)
        return;
    active = w;
    tui_menu_sync();
    if (old != NULL) {
        damage_look(old);
        tui_win_send(old, TUI_EV_BLUR, 0);
    }
    if (w != NULL && active == w) {
        damage_look(w);
        tui_win_send(w, TUI_EV_FOCUS, 0);
    }
}

void tui_win_activate(TuiWin *w)
{
    raise_win(w);
    set_active(w);
}

/* ---- placement ---- */

i16 tui_bar_thumb(u32 pos, u32 max, int len)
{
    len -= 2;                   /* the arrows */
    if (max == 0 || len < 1)
        return -1;
    if (pos >= max)
        return (i16)(len - 1);
    while (max > 0xFFFFUL) {
        max >>= 1;
        pos >>= 1;
    }
    return (i16)(pos * (u32)(len - 1) / max);
}

static void set_thumbs(TuiWin *w)
{
    w->vthumb = tui_bar_thumb(w->vpos, w->vmax, w->client.y1 - w->client.y0);
    w->hthumb = tui_bar_thumb(w->hpos, w->hmax, w->client.x1 - w->client.x0);
}

/* Gives w a rectangle, without repainting or telling it. */
static void set_rect(TuiWin *w, int x, int y, int ww, int wh)
{
    ScrRect area, o;
    int l, t, r, b;

    w->x = (i16)x;
    w->y = (i16)y;
    w->w = (i16)ww;
    w->h = (i16)wh;
    o.x0 = w->x;
    o.y0 = w->y;
    o.x1 = (i16)(x + ww);
    o.y1 = (i16)(y + wh);
    tui_work_area(&area);
    if (!normal(w)) {
        area.y0 = 0;
        area.y1 = (i16)scr_rows();
    }
    if (!tui_rect_cut(&w->vis, &area, &o))
        w->vis.x1 = w->vis.x0;
    tui_win_borders(w, &l, &t, &r, &b);
    w->client.x0 = (i16)(o.x0 + l);
    w->client.y0 = (i16)(o.y0 + t);
    w->client.x1 = (i16)GUS_MAX(o.x1 - r, w->client.x0);
    w->client.y1 = (i16)GUS_MAX(o.y1 - b, w->client.y0);
    set_thumbs(w);
}

/* Marks what is in a but not in b. */
static void damage_rest(const ScrRect *a, const ScrRect *b)
{
    ScrRect in, r;

    if (!tui_rect_cut(&in, a, b)) {
        tui_damage(a);
        return;
    }
    r = *a;
    r.y1 = in.y0;
    tui_damage(&r);
    r = *a;
    r.y0 = in.y1;
    tui_damage(&r);
    r = in;
    r.x0 = a->x0;
    r.x1 = in.x0;
    tui_damage(&r);
    r.x0 = in.x1;
    r.x1 = a->x1;
    tui_damage(&r);
}

/* CONTRACT NOTE: while a window is zoomed this changes the place it has
 * after zooming back. */
void tui_win_place(TuiWin *w, int x, int y, int ww, int wh)
{
    ScrRect old = w->vis, area;
    int cw = tui_win_width(w), ch = tui_win_height(w);

    if (w->flags & TW_ZOOMED) {
        w->rx = (i16)x;
        w->ry = (i16)y;
        w->rw = (i16)ww;
        w->rh = (i16)wh;
        tui_work_area(&area);
        x = area.x0;
        y = area.y0;
        ww = area.x1 - area.x0;
        wh = area.y1 - area.y0;
    }
    damage_shadow(w, 0);
    set_rect(w, x, y, ww, wh);
    damage_rest(&old, &w->vis);
    damage_shadow(w, 0);
    tui_damage_win(w, &w->vis);
    if (cw != tui_win_width(w) || ch != tui_win_height(w))
        tui_win_send(w, TUI_EV_RESIZE, 0);
}

/* Moves and sizes a normal window so that its title can be reached. */
static void place_user(TuiWin *w, int x, int y, int ww, int wh)
{
    ScrRect a;

    tui_work_area(&a);
    ww = GUS_MIN(GUS_MAX(ww, MIN_W), a.x1);
    wh = GUS_MIN(GUS_MAX(wh, MIN_H), a.y1 - a.y0);
    x = GUS_MIN(GUS_MAX(x, KEEP - ww), a.x1 - KEEP);
    y = GUS_MIN(GUS_MAX(y, a.y0), a.y1 - 1);
    if (x != w->x || y != w->y || ww != w->w || wh != w->h)
        tui_win_place(w, x, y, ww, wh);
}

static void set_zoom(TuiWin *w, int on)
{
    if (((w->flags & TW_ZOOMED) != 0) == on)
        return;
    if (on) {
        w->flags |= TW_ZOOMED;
        tui_win_place(w, w->x, w->y, w->w, w->h);
    } else {
        w->flags &= (u16)~TW_ZOOMED;
        tui_win_place(w, w->rx, w->ry, w->rw, w->rh);
    }
}

void tui_win_screen_resized(void)
{
    ScrRect a;
    TuiWin *w;
    u16 gen = tui_win_gen;
    int x, y, ww, wh;

    tui_work_area(&a);
    for (w = tui_wins; w != NULL; w = w->next) {
        x = w->x;
        ww = w->w;
        wh = w->h;
        if (w->flags & TW_ZOOMED) {
            x = w->rx;
            y = w->ry;
            ww = w->rw;
            wh = w->rh;
        } else if (normal(w)) {
            ww = GUS_MIN(ww, a.x1);
            wh = GUS_MIN(wh, a.y1 - a.y0);
            y = GUS_MAX(GUS_MIN(w->y, a.y1 - wh), a.y0);
        } else {
            y = GUS_MAX(GUS_MIN(w->y, scr_rows() - wh), 0);
        }
        if (!(w->flags & TW_ZOOMED))
            x = GUS_MAX(GUS_MIN(x, a.x1 - ww), 0);
        tui_win_place(w, x, y, ww, wh);
        if (gen != tui_win_gen)
            break;              /* w may be gone */
    }
    tui_damage_all();
}

/* ---- titles ---- */

/* Shows the number of w behind the name, or not. */
static void put_number(TuiWin *w, int on)
{
    char no[6], *at = w->title + w->name_n;
    u8 n = 0;

    no[0] = 0;
    if (on)
        n = (u8)gus_fmt(no, sizeof no, ":%u", (unsigned)w->no);
    if (n == w->no_n)
        return;                 /* it keeps its number */
    memmove(at + n, at + w->no_n, strlen(at + w->no_n) + 1);
    memcpy(at, no, n);
    w->no_n = n;
    tui_damage_frame(w, TF_TITLE);
}

/* The windows of a document show their numbers if there are several. */
static void number_all(const void *doc)
{
    TuiWin *w;
    int n = 0;

    for (w = tui_wins; w != NULL; w = w->next)
        n += w->doc == doc;
    for (w = tui_wins; w != NULL; w = w->next)
        if (w->doc == doc)
            put_number(w, n > 1);
}

/* The smallest number no other window of the document has. */
static u8 free_number(const void *doc)
{
    const TuiWin *w;
    u8 no = 1;

    for (w = tui_wins; w != NULL; ) {
        if (w->doc == doc && w->no == no) {
            no++;
            w = tui_wins;
        } else {
            w = w->next;
        }
    }
    return no;
}

/* Ends a text that did not fit. */
static void mark_cut(char *buf, const char *s, u16 size)
{
    if (strlen(s) >= size)
        buf[size - 2] = '>';
}

#define NUMBER 3                /* room for ":24" */

void tui_win_caption(TuiWin *w, const void *doc, const char *name,
                     int read_only, const char *title)
{
    const char *ro = read_only ? tui_str(STR_READONLY) : "";
    const u16 size = (u16)(TW_CAPTION_MAX - NUMBER);
    const u16 room = (u16)(size - strlen(ro));
    u16 n, all;

    if (w->doc != doc) {
        w->doc = NULL;
        w->no = free_number(doc);
        w->doc = doc;
    }
    for (w = tui_wins; w != NULL; w = w->next) {
        if (w->doc != doc)
            continue;
        gus_strlcpy(w->title, name, room);
        mark_cut(w->title, name, room);
        w->name_n = (u8)strlen(w->title);
        w->no_n = 0;
        w->ro_n = (u8)strlen(ro);
        gus_strlcat(w->title, ro, size);
        if (title != NULL && *title && gus_stricmp(title, name) != 0) {
            gus_strlcat(w->title, " - ", size);
            n = (u16)strlen(w->title);
            all = (u16)(size - n);
            gus_strlcat(w->title, title, size);
            if (all > 1)
                mark_cut(w->title + n, title, all);
        }
        tui_damage_frame(w, TF_TITLE);
    }
    number_all(doc);
}

void tui_title_fit(const TuiWin *w, int max, char *buf)
{
    const int len = (int)strlen(w->title);
    int marks = w->no_n + w->ro_n;

    gus_strlcpy(buf, w->title, TW_CAPTION_MAX);
    if (len <= max)
        return;
    buf[max] = 0;
    buf[max - 1] = '>';
    if (w->name_n + marks < max)
        return;
    /* The name is too long: what follows it stays if there is a letter of the
     * name left, or at least the number. */
    if (marks + 2 > max)
        marks = w->no_n;
    if (marks == 0 || marks + 2 > max)
        return;
    buf[max - marks - 1] = '>';
    memcpy(buf + max - marks, w->title + w->name_n, (u16)marks);
}

/* ---- opening and closing ---- */

TuiWin *tui_win_create(const TuiWinClass *cls, const char *title, int x,
                       int y, int w, int h, u16 flags, void *data)
{
    TuiWin *n, *top = tui_win_first();
    ScrRect a;
    int k;

    if (nwins == TW_MAX)
        return NULL;
    n = (TuiWin *)mem_pcalloc(sizeof *n);
    if (n == NULL)
        return NULL;
    n->cls = cls;
    n->data = data;
    n->flags = flags;
    gus_strlcpy(n->title, title != NULL ? title : "", TW_CAPTION_MAX);
    tui_work_area(&a);
    if (w == 0) {
        k = tui_win_count() % STEPS;
        x = 2 * k;
        y = a.y0 + k;
        w = a.x1 - x;
        h = a.y1 - y;
        /* Next to a zoomed window a new one is zoomed as well. */
        if (normal(n) && (flags & TW_SIZABLE) && top != NULL &&
            (top->flags & TW_ZOOMED))
            n->flags |= TW_ZOOMED;
    }
    if (tui_linear && normal(n) && (n->flags & TW_SIZABLE))
        n->flags |= TW_ZOOMED;  /* one at a time, all the width */
    if (n->flags & TW_ZOOMED) {
        n->rx = (i16)x;
        n->ry = (i16)y;
        n->rw = (i16)w;
        n->rh = (i16)h;
        set_rect(n, a.x0, a.y0, a.x1 - a.x0, a.y1 - a.y0);
    } else {
        set_rect(n, x, y, w, h);
    }
    link_top(n);
    nwins++;
    tui_damage_win(n, &n->vis);
    damage_shadow(n, 1);
    return n;
}

TuiWin *tui_win_open(const TuiWinClass *cls, const char *title, int x, int y,
                     int w, int h, u16 flags, void *data)
{
    TuiWin *n = tui_win_create(cls, title, x, y, w, h, flags, data);

    if (n != NULL)
        set_active(n);
    return n;
}

TuiWin *tui_win_hint(const TuiWin *w, const TuiWinClass *cls, int x, int y,
                     int cw, int ch, void *data)
{
    return tui_win_create(cls, NULL, w->client.x0 + x, w->client.y0 + y, cw, ch,
                          TW_POPUP | TW_FRAME | TWI_PASSIVE, data);
}

void tui_win_destroy(TuiWin *w)
{
    TuiWin *u;

    w->flags |= TWI_GOING;
    if (w->cls->destroy != NULL)
        w->cls->destroy(w);
    if (tui_ahead_win == w)
        tui_ahead_win = NULL;
    damage_shadow(w, 0);
    unlink_win(w);
    tui_damage_drop(w);
    tui_damage(&w->vis);
    nwins--;
    if (w->doc != NULL)
        number_all(w->doc);     /* the last one needs no number */
    if (active == w) {
        active = NULL;
        for (u = tui_wins; u != NULL && (u->flags & TWI_PASSIVE); )
            u = u->next;
        set_active(u);
    }
    tui_menu_sync();
    mem_pfree(w->edge);
    mem_pfree(w);
}

int tui_win_close(TuiWin *w)
{
    if (w->cls->can_close != NULL && !w->cls->can_close(w))
        return 0;
    tui_win_destroy(w);
    return 1;
}

void tui_win_close_all(void)
{
    active = NULL;              /* no more focus events */
    while (tui_wins != NULL)
        tui_win_destroy(tui_wins);
}

/* ---- properties ---- */

void *tui_win_data(const TuiWin *w)
{
    return w->data;
}

const TuiWinClass *tui_win_class(const TuiWin *w)
{
    return w->cls;
}

const char *tui_win_title(const TuiWin *w)
{
    return w->title;
}

void tui_win_set_title(TuiWin *w, const char *title)
{
    if (strncmp(w->title, title, TW_CAPTION_MAX - 1) == 0)
        return;
    gus_strlcpy(w->title, title, TW_CAPTION_MAX);
    w->doc = NULL;
    w->name_n = w->no_n = w->ro_n = 0;
    tui_damage_frame(w, TF_TITLE);
}

int tui_win_width(const TuiWin *w)
{
    return w->client.x1 - w->client.x0;
}

int tui_win_height(const TuiWin *w)
{
    return w->client.y1 - w->client.y0;
}

/* Marks the cell of a scroll bar where the thumb is or was (without a thumb
 * that is the arrow, which does no harm). */
static void damage_thumb(TuiWin *w, int x, int y)
{
    ScrRect r;

    r.x0 = (i16)x;
    r.y0 = (i16)y;
    r.x1 = (i16)(x + 1);
    r.y1 = (i16)(y + 1);
    tui_damage_win(w, &r);
}

void tui_win_vscroll(TuiWin *w, u32 pos, u32 max)
{
    i16 old = w->vthumb;

    if (pos == w->vpos && max == w->vmax)
        return;
    w->vpos = pos;
    w->vmax = max;
    w->vthumb = tui_bar_thumb(pos, max, tui_win_height(w));
    if (w->vthumb != old && (w->flags & TW_VSCROLL)) {
        damage_thumb(w, w->x + w->w - 1, w->client.y0 + 1 + old);
        damage_thumb(w, w->x + w->w - 1, w->client.y0 + 1 + w->vthumb);
    }
}

void tui_win_hscroll(TuiWin *w, u32 pos, u32 max)
{
    i16 old = w->hthumb;

    if (pos == w->hpos && max == w->hmax)
        return;
    w->hpos = pos;
    w->hmax = max;
    w->hthumb = tui_bar_thumb(pos, max, tui_win_width(w));
    if (w->hthumb != old && (w->flags & TW_HSCROLL)) {
        damage_thumb(w, w->client.x0 + 1 + old, w->y + w->h - 1);
        damage_thumb(w, w->client.x0 + 1 + w->hthumb, w->y + w->h - 1);
    }
}

void tui_win_cursor(TuiWin *w, int x, int y, int shape)
{
    w->cx = (i16)x;
    w->cy = (i16)y;
    w->cshape = (u8)shape;
    tui_stale = 1;
}

/* ---- arranging ---- */

/* Collects the windows that can be arranged, from the top; they are no
 * longer zoomed. */
static int arrangeable(TuiWin **list)
{
    TuiWin *w;
    int n = 0, i;

    for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
        if (w->flags & TW_SIZABLE)
            list[n++] = w;
    for (i = 0; i < n; i++)
        set_zoom(list[i], 0);
    return n;
}

/* Up to three windows lie one above the other, so that lines keep their
 * full width; more in two or three columns. */
static void tile(void)
{
    TuiWin *list[TW_MAX];
    ScrRect a;
    int n = arrangeable(list), cols, rows, c, i, k, x0, x1, y0, y1;

    tui_work_area(&a);
    cols = n <= 3 ? 1 : n <= 8 ? 2 : 3;
    for (i = 0, c = 0; c < cols; c++) {
        rows = (n - i) / (cols - c);
        x0 = a.x1 * c / cols;
        x1 = a.x1 * (c + 1) / cols;
        for (k = 0; k < rows; k++) {
            y0 = a.y0 + (a.y1 - a.y0) * k / rows;
            y1 = a.y0 + (a.y1 - a.y0) * (k + 1) / rows;
            place_user(list[i++], x0, y0, x1 - x0, y1 - y0);
        }
    }
}

static void cascade(void)
{
    TuiWin *list[TW_MAX];
    ScrRect a;
    int n = arrangeable(list), steps = GUS_MIN(n, STEPS), i, k;

    tui_work_area(&a);
    for (i = n - 1; i >= 0; i--) {
        k = (n - 1 - i) % STEPS;
        place_user(list[i], 2 * k, a.y0 + k, a.x1 - 2 * (steps - 1),
                   a.y1 - a.y0 - (steps - 1));
    }
}

/* ---- moving and sizing by the user ---- */

typedef struct Drag {
    TuiModal m;                 /* must be first */
    TuiWin *w;
    int x, y, ww, wh;           /* for Esc */
    int dx, dy;                 /* pointer less corner or size */
    u8 sizing;
    u8 zoomed;                  /* it was, before */
} Drag;

static int is_open(const TuiWin *w)
{
    const TuiWin *u;

    for (u = tui_wins; u != NULL; u = u->next)
        if (u == w)
            return 1;
    return 0;
}

static void drag_by(Drag *d, int dx, int dy)
{
    TuiWin *w = d->w;

    if (d->sizing)
        place_user(w, w->x, w->y, w->w + dx, w->h + dy);
    else
        place_user(w, w->x + dx, w->y + dy, w->w, w->h);
}

static int drag_key(Drag *d, u16 key)
{
    switch (key) {
    case SK_LEFT:
        drag_by(d, -1, 0);
        break;
    case SK_RIGHT:
        drag_by(d, 1, 0);
        break;
    case SK_UP:
        drag_by(d, 0, -1);
        break;
    case SK_DOWN:
        drag_by(d, 0, 1);
        break;
    case SK_ESC:
        place_user(d->w, d->x, d->y, d->ww, d->wh);
        set_zoom(d->w, d->zoomed);
        d->m.done = 1;
        break;
    case SK_ENTER:
    case SK_KP_ENTER:
        d->m.done = 1;
        break;
    }
    return 1;
}

static int drag_event(TuiModal *m, const ScrEvent *ev)
{
    Drag *d = (Drag *)m;
    TuiWin *w = d->w;

    if (!is_open(w)) {
        m->done = 1;
        return 0;
    }
    if (ev->type == SCR_EV_KEY)
        return drag_key(d, ev->key);
    if (ev->type != SCR_EV_MOUSE)
        return 0;
    if (ev->mouse != SM_MOVE)
        m->done = 1;
    else if (d->sizing)
        drag_by(d, ev->x - d->dx - w->w, ev->y - d->dy - w->h);
    else
        drag_by(d, ev->x - d->dx - w->x, ev->y - d->dy - w->y);
    return 1;
}

/* Lets the user move or size w until Enter, Esc or the button is up. One that
 * fills the screen gets the size it has otherwise first: most windows are
 * zoomed, and the commands would seem never to work. */
static void drag(TuiWin *w, int sizing, const ScrEvent *ev)
{
    Drag d;

    memset(&d, 0, sizeof d);
    d.m.event = drag_event;
    d.w = w;
    d.zoomed = (u8)((w->flags & TW_ZOOMED) != 0);
    set_zoom(w, 0);
    d.x = w->x;
    d.y = w->y;
    d.ww = w->w;
    d.wh = w->h;
    d.sizing = (u8)sizing;
    if (ev != NULL) {
        d.dx = ev->x - (sizing ? w->w : w->x);
        d.dy = ev->y - (sizing ? w->h : w->y);
    }
    tui_status_over(tui_str((u16)(sizing ? STR_SIZE_HINT : STR_MOVE_HINT)));
    tui_modal_run(&d.m);
    tui_status_over(NULL);
}

/* ---- commands ---- */

u8 tui_win_cmd_state(u16 cmd)
{
    u16 f = (u16)(active != NULL ? active->flags : 0);
    int ok = 0;

    switch (cmd) {
    case CMD_WINDOW_NEXT:
    case CMD_WINDOW_PREV:
        ok = tui_win_count() > 1;
        break;
    case CMD_WINDOW_CLOSE:
        ok = active != NULL && !(f & TW_NOCLOSE);
        break;
    case CMD_WINDOW_ZOOM:
        ok = (f & (TW_SIZABLE | TW_POPUP)) == TW_SIZABLE;
        break;
    case CMD_WINDOW_MOVE:
        ok = (f & TW_MOVABLE) && !(tui_linear && (f & TW_ZOOMED));
        break;
    case CMD_WINDOW_SIZE:
        ok = (f & TW_SIZABLE) && !(tui_linear && (f & TW_ZOOMED));
        break;
    case CMD_WINDOW_TILE:
    case CMD_WINDOW_CASCADE:
    case CMD_WINDOW_LIST:
        ok = tui_win_count() > 0;
        break;
    }
    if (!ok)
        return 0;
    return (u8)(cmd == CMD_WINDOW_ZOOM && (f & TW_ZOOMED) ?
                TUI_CS_ENABLED | TUI_CS_CHECKED : TUI_CS_ENABLED);
}

int tui_win_command(u16 cmd)
{
    TuiWin *w, *u;

    if (!tui_win_cmd_state(cmd))
        return GE_UNSUPPORTED;
    switch (cmd) {
    case CMD_WINDOW_NEXT:
        w = tui_win_first();
        if (w == active)
            lower_win(w);
        tui_win_activate(tui_win_first());
        break;
    case CMD_WINDOW_PREV:
        for (w = u = tui_win_first(); u != NULL; u = tui_win_next(u))
            w = u;
        tui_win_activate(w);
        break;
    case CMD_WINDOW_CLOSE:
        tui_win_close(active);
        break;
    case CMD_WINDOW_ZOOM:
        set_zoom(active, !(active->flags & TW_ZOOMED));
        break;
    case CMD_WINDOW_MOVE:
        drag(active, 0, NULL);
        break;
    case CMD_WINDOW_SIZE:
        drag(active, 1, NULL);
        break;
    case CMD_WINDOW_TILE:
        tile();
        break;
    case CMD_WINDOW_CASCADE:
        cascade();
        break;
    case CMD_WINDOW_LIST:
        tui_menu_windows();
        break;
    }
    return GE_OK;
}

/* ---- the mouse ---- */

/* Sends a mouse event in client coordinates. */
static int send_mouse(TuiWin *w, const ScrEvent *ev)
{
    TuiEvent e;

    if (w->cls->event == NULL)
        return 0;
    memset(&e, 0, sizeof e);
    e.type = TUI_EV_MOUSE;
    e.mouse = ev->mouse;
    e.button = ev->button;
    e.key = ev->key;
    e.x = (i16)(ev->x - w->client.x0);
    e.y = (i16)(ev->y - w->client.y0);
    return w->cls->event(w, &e);
}

/* Key for a click on cell i of a scroll bar of n cells; 0 = none. */
static u16 bar_key(int i, int n, int at, u16 back, u16 on, u16 page_back,
                   u16 page_on)
{
    if (n < 3 || at < 0)
        return 0;
    if (i == 0)
        return back;
    if (i == n - 1)
        return on;
    return (u16)(i <= at ? page_back : i > at + 1 ? page_on : 0);
}

/* The left button went down on the border of the active window. */
static void click_border(TuiWin *w, const ScrEvent *ev)
{
    int right = ev->x == w->x + w->w - 1;
    int bottom = ev->y == w->y + w->h - 1;
    int fixed = w->flags & TW_ZOOMED;
    u16 key = 0;

    if (ev->y == w->y) {
        if (ev->x == w->x + w->w - 3 && tui_win_cmd_state(CMD_WINDOW_ZOOM))
            set_zoom(w, !fixed);
        else if ((w->flags & TW_MOVABLE) && !fixed)
            drag(w, 0, ev);
    } else if (right && bottom) {
        if ((w->flags & TW_SIZABLE) && !fixed)
            drag(w, 1, ev);
    } else if (right && (w->flags & TW_VSCROLL)) {
        key = bar_key(ev->y - w->client.y0, tui_win_height(w), w->vthumb,
                      SK_UP, SK_DOWN, SK_PGUP, SK_PGDN);
    } else if (bottom && (w->flags & TW_HSCROLL)) {
        key = bar_key(ev->x - w->client.x0, tui_win_width(w), w->hthumb,
                      SK_LEFT, SK_RIGHT, 0, 0);
    }
    if (key)
        tui_key(key);
}

u8 tui_twice;
u32 (*tui_press_clock)(void) = os_ticks;

/* Sets it. Who shows lists asks for it: a click selects a row, and only two
 * open it. */
static void press_time(int y)
{
    static u32 at;
    static i16 row;
    const u32 now = tui_press_clock();

    tui_twice = (u8)(y == row && at != 0 && now + 1 - at <= TUI_TWICE_MS);
    at = tui_twice ? 0 : now | 1;       /* 0 is none; may be 1 ms ahead */
    row = (i16)y;
}

/* CONTRACT NOTE: moves and releases go to the active window wherever the
 * pointer is, so that a selection can be dragged out of the window: client
 * coordinates may lie outside it. A wheel the class ignores becomes three
 * presses of an arrow key. */
void tui_win_mouse(const ScrEvent *ev)
{
    TuiWin *w;
    ScrRect at, c;
    int i;

    if (ev->mouse == SM_MOVE || ev->mouse == SM_RELEASE) {
        if (active != NULL)
            send_mouse(active, ev);
        return;
    }
    w = tui_win_at(ev->x, ev->y);
    if (w == NULL || (w->flags & TWI_PASSIVE))
        return;
    if (ev->mouse == SM_PRESS) {
        press_time(ev->y);
        if (w != active)
            tui_win_activate(w);
        at.x0 = ev->x;
        at.y0 = ev->y;
        at.x1 = (i16)(at.x0 + 1);
        at.y1 = (i16)(at.y0 + 1);
        if (tui_rect_cut(&c, &at, &w->client)) {
            if (!send_mouse(w, ev) && ev->button == 2)
                tui_menu_context(ev->x, ev->y);
        } else if (ev->button == 1)
            click_border(w, ev);
        return;
    }
    if (!send_mouse(w, ev) && w == active)
        for (i = 0; i < 3; i++)
            tui_key((u16)(ev->mouse == SM_WHEEL_UP ? SK_UP : SK_DOWN));
}
