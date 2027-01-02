/* capeer.c -- colleagues in the cells of a window (docs/phase3/server.md, 5.5): a
 * colleague's cell has his mark in its first column, bold, and is underlined; so is what
 * he has selected. They go over a line that has been painted. */
#include "ca_ui.h"
#include "apppeers.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

/* The cells a place stands for; 0: none. What came over the line is not trusted. */
static int cells_of(const DocPlace *p, FmRange *r)
{
    if (p->n < 5 || p->at[0] > 255 || p->at[1] >= FM_ROWS || p->at[2] >= FM_COLS)
        return 0;
    ca_range_set(r, (u8)p->at[0], (u16)p->at[1], (u16)p->at[2],
                 (u16)(p->at[1] + GUS_MIN(GUS_MAX(p->at[3], 1), FM_ROWS - p->at[1]) -
                       1),
                 (u16)(p->at[2] + GUS_MIN(GUS_MAX(p->at[4], 1), FM_COLS - p->at[2]) -
                       1));
    return 1;
}

/* Who else is in the same cell: 1 if somebody before him, 2 if only behind him. */
static int others(const CaWin *w, const DocPeer *me, const FmRange *r)
{
    const DocPeer *p;
    FmRange c;
    int seen = 0, behind = 0;

    for (p = doc_peers(w->d->doc); p != NULL; p = p->next)
        if (p == me)
            seen = 1;
        else if (cells_of(&p->shown, &c) && c.sheet == r->sheet && c.r0 == r->r0 &&
                 c.c0 == r->c0) {
            if (!seen)
                return 1;
            behind = 2;
        }
    return behind;
}

/* Line i. */
static void line(const CaWin *w, const DocPeer *first, u16 i, const FmRange *sel)
{
    const u16 row = w->rowno[i];
    const int y = CA_HEAD + i;
    const DocPeer *p;
    ScrAttr a, s = tui_attr(TR_TEXT_SEL);
    FmRange r;
    u16 k, col, x1;
    int own, who, pass;

    /* The marks go last: a range of another one may lie over them. */
    for (pass = 0; pass < 2; pass++)
        for (p = first; p != NULL; p = p->next) {
            if (!cells_of(&p->shown, &r) || r.sheet != w->sheet || row < r.r0 ||
                row > r.r1)
                continue;
            who = pass ? others(w, p, &r) : 0;
            for (k = 0; k < w->ncols; k++) {
                col = w->vcol[k];
                if (col < r.c0 || col > r.c1)
                    continue;
                x1 = (u16)(w->vx[k + 1] -   /* but for the divider */
                           (w->split & CP_LEFT && k + 1 == (int)w->fn));
                x1 = GUS_MIN(x1, w->width);
                if (w->vx[k] >= x1)
                    continue;
                own = row >= sel->r0 && row <= sel->r1 && col >= sel->c0 &&
                    col <= sel->c1;
                if (pass == 0) {
                    a = tui_attr(TR_PRESENCE);
                    if (own)
                        a = SCR_ATTR(SCR_ATTR_COLOR(s),
                                     SCR_ATTR_MONO(a) | SCR_ATTR_MONO(s));
                    tw_recolor(w->win, w->vx[k], y, x1 - w->vx[k], 1, a);
                } else if (row == r.r0 && col == r.c0 && who != 1) {
                    a = tui_attr(who ? TR_PRESENCE_AT : TR_PRESENCE);
                    tw_put(w->win, w->vx[k], y, p->mark,
                           SCR_ATTR(SCR_ATTR_COLOR(a), SCR_BOLD | SCR_UNDER |
                                    (own ? SCR_REVERSE : 0)));
                }
            }
        }
}

static void paint(CaWin *w, const DocPeer *first)
{
    FmRange sel;
    int y, y1;

    ca_sel(w, &sel);
    tw_dirty_rows(w->win, &y, &y1);
    y1 = GUS_MIN(y1 - CA_HEAD, (int)w->rows);
    for (y = GUS_MAX(y - CA_HEAD, 0); y < y1; y++)
        line(w, first, (u16)y, &sel);
}

/* For a key there is nothing to do, and on DOS nothing to load. */
void ca_peers_paint(CaWin *w)
{
    const DocPeer *first = doc_peers_now(w->d->doc);

    if (first != NULL)
        paint(w, first);
}

void ca_peers_stat(const CaWin *w, char *text)
{
    char mark[DOC_PRES_MARKS];
    int n = (int)strlen(text), room = CA_ROOM;

    if (doc_share(w->d->doc) == DOC_R_JOINING)
        return;
    doc_pres_marks(w->d->doc, mark);
    room -= (int)strlen(mark);
    for (; n < room; n++)
        text[n] = ' ';
    text[room - 1] = ' ';
    strcpy(text + room, mark);
}

static int meet(const FmRange *a, const FmRange *b)
{
    return a->sheet == b->sheet && a->r0 <= b->r1 && a->r1 >= b->r0 &&
        a->c0 <= b->c1 && a->c1 >= b->c0;
}

/* The user rests. A window can be newer than the colleagues; and where his cursor was
 * and where it is now, the movement took their look off the cells (recolor() of
 * cawin.c, which knows nothing of them, as it runs for each key). */
static void look(CaWin *w)
{
    const DocPeer *p = doc_peers(w->d->doc);
    FmRange r, sel;

    if (w->peers != (p != NULL)) {
        w->peers = (u8)(p != NULL);
        tui_win_invalidate(w->win, 0, 0, 0, 0);
    }
    if (p == NULL)
        return;
    memset(&sel, 0, sizeof sel);
    ca_sel(w, &sel);
    if (memcmp(&sel, &w->looked, sizeof sel) == 0)
        return;
    for (; p != NULL; p = p->next)
        if (cells_of(&p->shown, &r) && (meet(&r, &sel) || meet(&r, &w->looked)))
            ca_paint_cells(w, &r);
    w->looked = sel;
}

/* Whether he has cells of a row in this sheet, and looks there as r says. */
static int in_row(const CaWin *w, const DocPlace *p, u16 row, FmRange *r)
{
    if (!cells_of(p, r) || r->sheet != w->sheet || row < r->r0 || row > r->r1)
        return 0;
    r->r1 = (u16)(row == r->r0);        /* his letter is there */
    r->r0 = row;
    return 1;
}

/* From row y of the window on, the first where he looks different is painted. */
static int move(CaWin *w, const DocPlace *was, const DocPlace *is, int y)
{
    FmRange a, b;
    u16 row;
    int p, q;

    for (; y < (int)w->rows; y++) {
        row = w->rowno[y];
        p = in_row(w, was, row, &a);
        q = in_row(w, is, row, &b);
        if (!p && !q)
            continue;
        if (!p)
            a = b;
        if (!q)
            b = a;
        if (p && q && a.c0 == b.c0 && a.c1 == b.c1 && a.r1 == b.r1)
            continue;
        a.c0 = GUS_MIN(a.c0, b.c0);
        a.c1 = GUS_MAX(a.c1, b.c1);
        a.r1 = row;
        ca_paint_cells(w, &a);
        return y;
    }
    return -1;
}

static void where(const CaWin *w, const DocPlace *p)
{
    const CaSheet *s;
    char cell[16];
    FmRange r;

    if (!cells_of(p, &r) || (s = ca_sheet(w->d->b, r.sheet)) == NULL)
        return;
    gus_utoa(r.r0 + 1UL, cell + fm_col_name(r.c0, cell));
    gus_fmt(app_peers.buf, app_peers.size, tui_str(STR_CA_PEER_AT), s->name, cell);
}

int ca_peers(CaWin *w, int what)
{
    const DocPeer *p = app_peers.p;
    DocPlace *own = app_peers.own;
    FmRange r;
    int y;

    if (what == PEERS_WHICH) {
        app_peers.d = w->d->doc;
        return 1;
    }
    if (app_peers.d != w->d->doc)
        return 0;
    switch (what) {
    case DOC_PRES_HIDE:
        if (cells_of(&p->shown, &r) && r.sheet == w->sheet)
            ca_paint_cells(w, &r);
        if (p->row && cells_of(&p->was, &r) && r.sheet == w->sheet)
            ca_paint_cells(w, &r);
        break;
    case DOC_PRES_SHOW:
        y = move(w, &p->was, &p->shown, p->row - 1);
        return y < 0 ? 0 : y + 2;
    case DOC_PRES_LIST:
        w->due = w->due ? w->due : 1;
        /* fall through */
    case DOC_PRES_REST:
        look(w);
        break;
    case PEERS_ASK:
        ca_sel(w, &r);
        own->n = 5;
        own->at[0] = w->sheet;
        own->at[1] = r.r0;
        own->at[2] = r.c0;
        own->at[3] = (u32)(r.r1 - r.r0) + 1;
        own->at[4] = (u32)(r.c1 - r.c0) + 1;
        return 1;
    case PEERS_WHERE:
        where(w, &p->at);
        return 1;
    case PEERS_GO:
        if (w->mode == CM_READY && cells_of(&p->at, &r) &&
            ca_sheet(w->d->b, r.sheet) != NULL) {
            if (r.sheet != w->sheet)
                ca_sheet_to(w, r.sheet);
            ca_goto(w, r.r0, r.c0, 0);
        }
        return 1;
    }
    return 0;
}
