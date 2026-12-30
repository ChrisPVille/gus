/* tui_slice.c -- painting a large area in idle time, some rows at a time
 * (tui_win_later). */
#include "gus.h"
#include "gusos.h"
#include "tui_int.h"

#define LATERS 4
#define SLICE_MS 12             /* what a slice may take; 20 is the limit */
#define ROWS_FIRST 2            /* rows of the first slice */
#define ROWS_MAX 8              /* the clock of DOS goes in steps of 55 ms */

/* An area that is painted from the top down, some rows at a time. Client
 * coordinates; `rows` of a slice follow from what the last one took. */
typedef struct Later {
    TuiWin *w;
    ScrRect r;
    u8 rows;
} Later;

static Later laters[LATERS];
u8 tui_nlaters;

static void later_drop(int i)
{
    tui_nlaters--;
    for (; i < tui_nlaters; i++)
        laters[i] = laters[i + 1];
}

/* Areas inside r (NULL: all) of w need no painting later. */
void tui_later_forget(const TuiWin *w, const ScrRect *r)
{
    int i;

    for (i = tui_nlaters - 1; i >= 0; i--)
        if (laters[i].w == w && (r == NULL || tui_rect_inside(&laters[i].r, r)))
            later_drop(i);
}

/* What waits to be painted moves with the contents of an area (on the
 * screen). */
void tui_later_move(TuiWin *w, const ScrRect *area, int dx, int dy)
{
    ScrRect a, s;
    int i;

    a.x0 = (i16)(area->x0 - w->client.x0);
    a.y0 = (i16)(area->y0 - w->client.y0);
    a.x1 = (i16)(area->x1 - w->client.x0);
    a.y1 = (i16)(area->y1 - w->client.y0);
    for (i = 0; i < tui_nlaters; i++) {
        if (laters[i].w != w || !tui_rect_cut(&s, &laters[i].r, &a))
            continue;
        s.x0 = (i16)(s.x0 - dx);
        s.x1 = (i16)(s.x1 - dx);
        s.y0 = (i16)(s.y0 - dy);
        s.y1 = (i16)(s.y1 - dy);
        if (tui_rect_cut(&s, &s, &a))
            tui_rect_unite(&laters[i].r, &s);
    }
}

void tui_win_later(TuiWin *w, int x, int y, int cw, int ch)
{
    ScrRect r;
    int i;

    r.x0 = (i16)x;
    r.y0 = (i16)y;
    r.x1 = (i16)(cw > 0 ? x + cw : tui_win_width(w));
    r.y1 = (i16)(ch > 0 ? y + ch : tui_win_height(w));
    if (r.x0 >= r.x1 || r.y0 >= r.y1)
        return;
    for (i = 0; i < tui_nlaters; i++)
        if (laters[i].w == w && (tui_rect_joins(&laters[i].r, &r) ||
                                 tui_rect_inside(&laters[i].r, &r))) {
            tui_rect_unite(&laters[i].r, &r);
            return;
        }
    if (tui_nlaters == LATERS) {
        tui_win_invalidate(w, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0);
        return;
    }
    laters[tui_nlaters].w = w;
    laters[tui_nlaters].r = r;
    laters[tui_nlaters++].rows = ROWS_FIRST;
}

int tui_win_waiting(const TuiWin *w)
{
    int i;

    for (i = 0; i < tui_nlaters; i++)
        if (laters[i].w == w)
            return 1;
    return 0;
}

int tui_paint_slice(void)
{
    Later *l = laters;
    TuiWin *w;
    ScrRect r;
    u32 t;
    int n;

    if (tui_nlaters == 0)
        return 0;
    w = l->w;
    r = l->r;
    n = GUS_MIN((int)l->rows, r.y1 - r.y0);
    l->r.y0 = (i16)(r.y0 + n);
    if (l->r.y0 >= l->r.y1)
        later_drop(0);
    t = os_ticks();
    tui_win_invalidate(w, r.x0, r.y0, r.x1 - r.x0, n);
    tui_update();
    t = os_ticks() - t;
    /* l may be another one by now: painting can ask for more. */
    for (l = laters; l < laters + tui_nlaters && l->w != w; l++)
        ;
    if (l < laters + tui_nlaters) {
        if (t > SLICE_MS)
            n = GUS_MAX(1, (int)((u32)n * SLICE_MS / t));
        else if (2 * t < SLICE_MS)
            n = GUS_MIN(n + (n + 1) / 2, ROWS_MAX);
        l->rows = (u8)n;
    }
    return tui_nlaters > 0;
}
