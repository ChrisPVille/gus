/* recpeer.c -- colleagues in the lists and forms of the record modules
 * (docs/phase3/server.md, 5.5). While anybody else is there a list has one column less,
 * and that column, at its left, has the mark of who is on a record. In a form the mark
 * stands in front of the field. */
#include "rec_int.h"
#include "apppeers.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

const Doc *rec_form_doc;

u8 rec_peer_mark(const Doc *d, u32 id, u32 field)
{
    const DocPeer *p;
    u8 mark = 0;

    for (p = doc_peers(d); p != NULL; p = p->next)
        if (p->shown.n >= 2 && id != 0 && p->shown.at[0] == id &&
            (field == 0 || p->shown.at[1] == field)) {
            if (mark)
                return (u8)(mark | TUI_EDGE_MORE);
            mark = p->mark;
        }
    return mark;
}

void rec_peer_put(TuiWin *w, int x, int y, u8 mark)
{
    const int more = mark & TUI_EDGE_MORE;
    const ScrAttr a = tui_attr(mark == 0 ? TR_TEXT : more ? TR_PRESENCE_AT
                                                          : TR_PRESENCE);

    tw_put(w, x, y, (u8)(mark ? mark & ~TUI_EDGE_MORE : ' '),
           SCR_ATTR(SCR_ATTR_COLOR(a), more ? SCR_BOLD : 0));
}

/* Rows y0 .. y1-1 of the window. */
void rec_peers_paint(const RecList *l, int y0, int y1)
{
    RecNo no;
    int y;

    for (y = y0; y < y1; y++) {
        if (y == l->y) {
            tw_put(l->win, l->x - 1, y, ' ', tui_attr(TR_HEADING));
            continue;
        }
        no = rec_view_at(l->view, (u16)(l->top + (y - l->y - 1)));
        rec_peer_put(l->win, l->x - 1, y, no == REC_NONE ? (u8)0
                     : rec_peer_mark(l->doc, rec_id(rec_view_set(l->view), no), 0));
    }
}

static void damage(RecList *l, u32 id)
{
    u16 row;

    if (!l->lead || l->stale)
        return;                         /* stale: all the rows are painted */
    row = rec_view_row(l->view, rec_find(rec_view_set(l->view), id));
    if (row != REC_NONE && row >= l->top && (int)(row - l->top) < l->h - 1)
        tui_win_invalidate(l->win, l->x - 1, l->y + 1 + (int)(row - l->top), 1, 1);
}

/* What the record is called in this list. */
static void where(const RecList *l, u32 id)
{
    RecSet *s = rec_view_set(l->view);
    const RecNo no = rec_find(s, id);

    if (no == REC_NONE)
        return;
    if (l->cell != NULL)
        l->cell(l->ctx, no, 0, app_peers.buf, app_peers.size);
    else
        rec_get(s, no, l->col[0].field, app_peers.buf, app_peers.size);
}

int rec_peers(RecList *l, int n, int cur, int what)
{
    const DocPeer *p = app_peers.p;
    DocPlace *own = app_peers.own;
    int i;

    if (what == PEERS_WHICH) {
        app_peers.d = l->doc;
        return l->doc != NULL;
    }
    if (app_peers.d != l->doc)
        return 0;
    switch (what) {
    case DOC_PRES_HIDE:
    case DOC_PRES_SHOW:
        for (i = 0; i < n; i++) {
            if (p->shown.n >= 2)
                damage(&l[i], p->shown.at[0]);
            if (p->row && p->was.n >= 2)
                damage(&l[i], p->was.at[0]);
        }
        /* fall through */
    case DOC_PRES_LIST:
        if (rec_form_doc == l->doc)
            rec_form_peers();
        break;
    case PEERS_ASK:
        own->n = 2;
        if (rec_form_doc == l->doc) {
            rec_form_place(own);
        } else {
            own->at[0] = l[cur].cur_id;
            own->at[1] = 0;
        }
        return 1;
    case PEERS_WHERE:
        if (p->at.n >= 2)
            where(&l[cur], p->at.at[0]);
        return 1;
    case PEERS_GO:
        return 1;
    }
    return 0;
}
