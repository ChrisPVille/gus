/* tui_edge.c -- marks in the border of a window: colleagues in a shared document
 * (docs/phase3/server.md, 5.5). */
#include "gus.h"
#include "tui_int.h"
#include "gusmem.h"

/* The column for them: the left border, or if there is none the one at the right with
 * the scroll bar. -1: there is neither. */
static int edge_at(const TuiWin *w)
{
    int l, t, r, b;

    tui_win_borders(w, &l, &t, &r, &b);
    return l ? w->x : r ? w->x + w->w - 1 : -1;
}

void tui_edge_paint(const TuiWin *w, const ScrRect *r)
{
    const int x = edge_at(w);
    int y, more;
    u8 mark;

    if (x < 0 || r->x0 > x || r->x1 <= x)
        return;
    for (y = GUS_MAX(r->y0, w->client.y0); y < GUS_MIN(r->y1, w->client.y1); y++) {
        mark = y - w->client.y0 < (int)w->edge_n ? w->edge[y - w->client.y0] : (u8)0;
        more = mark & TUI_EDGE_MORE;
        if (mark)
            scr_put(x, y, (u8)(mark & ~TUI_EDGE_MORE),
                    SCR_ATTR(SCR_ATTR_COLOR(tui_attr(more ? TR_PRESENCE_AT
                                                          : TR_PRESENCE)),
                             more ? SCR_BOLD : 0));
    }
}

void tui_win_edge(TuiWin *w, const u8 *marks, int n)
{
    ScrRect r;
    const int x = edge_at(w);
    int i;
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
    for (i = 0; i < (int)w->edge_n; i++) {
        was = w->edge[i];
        now = (u8)(marks != NULL ? marks[i] : 0);
        if (was == now)
            continue;
        w->edge[i] = now;
        if (x < 0)
            continue;
        r.x0 = (i16)x;
        r.x1 = (i16)(x + 1);
        r.y0 = (i16)(w->client.y0 + i);
        r.y1 = (i16)(r.y0 + 1);
        tui_damage_win(w, &r);
    }
    if (marks == NULL) {
        mem_pfree(w->edge);
        w->edge = NULL;
    }
}
