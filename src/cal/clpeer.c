/* clpeer.c -- colleagues in the lists of Cal, the day and the agenda
 * (docs/phase3/server.md, 5.5): the column at their left has the mark of who is on an
 * event. The month and the week show none. A window can show several calendars, each
 * with other people. */
#include "cal_int.h"
#include "apppeers.h"
#include <string.h>

int cl_lead(const ClWin *w)
{
    int i;

    for (i = 0; i < w->ncal; i++)
        if (doc_peers(w->cal[i]->doc) != NULL)
            return 1;
    return 0;
}

static u32 id_of(const ClWin *w, const ClItem *t)
{
    return rec_id(w->cal[t->cal]->set, t->no);
}

u8 cl_row_mark(const ClWin *w, int row)
{
    const ClItem *t;

    if (row >= (int)w->nrows || w->row[row].item == CL_NONE)
        return 0;
    t = &w->g.item[w->row[row].item];
    return rec_peer_mark(w->cal[t->cal]->doc, id_of(w, t), 0);
}

static void damage(const ClWin *w, int cal, u32 id)
{
    const ClItem *t;
    const int n = tui_win_height(w->win) - CL_HEAD;
    int i;

    if ((w->view != CL_DAY && w->view != CL_AGENDA) || w->g.busy)
        return;
    for (i = 0; i < n && (int)w->top + i < (int)w->nrows; i++) {
        if (w->row[w->top + i].item == CL_NONE)
            continue;
        t = &w->g.item[w->row[w->top + i].item];
        if ((int)t->cal == cal && id_of(w, t) == id)
            tui_win_invalidate(w->win, 0, CL_HEAD + i, 1, 1);
    }
}

int cl_peers(ClWin *w, int what)
{
    const DocPeer *p = app_peers.p;
    DocPlace *own = app_peers.own;
    const ClItem *t;
    RecNo no;
    i32 day;
    int i;

    if (what == PEERS_WHICH) {
        app_peers.d = w->cal[w->last]->doc;
        return 1;
    }
    for (i = 0; i < w->ncal && w->cal[i]->doc != app_peers.d; i++)
        ;
    if (i == w->ncal)
        return 0;
    switch (what) {
    case DOC_PRES_HIDE:
    case DOC_PRES_SHOW:
        if (p->shown.n >= 2)
            damage(w, i, p->shown.at[0]);
        if (p->row && p->was.n >= 2)
            damage(w, i, p->was.at[0]);
        break;
    case DOC_PRES_LIST:
        tui_win_invalidate(w->win, 0, CL_HEAD, 0, 0);
        w->due = 1;
        break;
    case PEERS_ASK:
        t = w->g.busy ? NULL : cl_marked(w);
        own->n = 2;                     /* 0: in none of its events */
        own->at[0] = t != NULL && (int)t->cal == i ? id_of(w, t) : 0;
        own->at[1] = 0;
        return 1;
    case PEERS_WHERE:
    case PEERS_GO:
        no = p->at.n >= 2 ? rec_find(w->cal[i]->set, p->at.at[0]) : REC_NONE;
        if (no == REC_NONE)
            return 1;
        if (what == PEERS_WHERE)
            (void)cl_get(w->cal[i], no, CF_TITLE, app_peers.buf, app_peers.size);
        else if (cl_nearest(w->cal[i], no, w->day, &day))
            cl_goto_date(w, i, p->at.at[0], day);
        return 1;
    }
    return 0;
}
