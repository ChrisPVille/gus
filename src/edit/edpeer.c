/* edpeer.c -- colleagues in the text of a view (docs/phase3/server.md, 5.5): the
 * character at a colleague's cursor is underlined and bold, what he has selected is
 * underlined, and his mark stands in the left border of the window.
 *
 * They go over a line that has been painted, as another look of its cells. So they
 * cost nothing where nobody else is. */
#include "ed_int.h"
#include "apppeers.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

#define EDGES 128

/* What is selected, and the cursor, within the text there is now. 0: not known. */
static int place_of(const EdView *v, const DocPlace *p, u32 *from, u32 *to,
                    u32 *cur)
{
    const u32 last = ed_last(v);

    if (p->n < 2)
        return 0;
    *cur = *from = *to = GUS_MIN(p->at[0], last);
    if (p->at[1] == 0)
        return 1;
    if (p->back)
        *to = GUS_MIN(p->at[1], last - *cur) + *cur;
    else
        *from = *cur - GUS_MIN(p->at[1], *cur);
    return 1;
}

/* As ed_col(), which reads the line: for each key that is too much. */
static int column(EdView *v, int y, u32 pos)
{
    const EdRow *r = &v->row[y];

    return r->plain && !v->show_marks && !(r->flags & ER_TALL)
        ? r->left + (int)(pos - r->pos) : ed_col(v, y, pos);
}

/* Cells x .. x1-1 of the line, as far as they have been painted. His own selection is
 * seen through it. */
static void recolor(const EdLine *l, int x, int x1, int role, int own)
{
    ScrAttr a, s;

    x = GUS_MAX(x, l->from);
    x1 = GUS_MIN(x1, l->end);
    if (x >= x1)
        return;
    a = tui_attr(role);
    if (own) {
        s = tui_attr(TR_TEXT_SEL);
        a = SCR_ATTR(SCR_ATTR_COLOR(role == TR_PRESENCE ? s : a),
                     SCR_ATTR_MONO(a) | SCR_ATTR_MONO(s));
    }
    tw_recolor(l->w, l->v->x + x, l->y, x1 - x, 1, a);
}

static void range(const EdLine *l, int y, u32 from, u32 to, int own)
{
    EdView *v = l->v;
    const EdRow *r = &v->row[y];

    from = GUS_MAX(from, r->pos);
    to = GUS_MIN(to, r[1].pos);
    if (from < to)
        recolor(l, column(v, y, from), to == r[1].pos
                    ? column(v, y, to - 1) + 1 : column(v, y, to), TR_PRESENCE, own);
}

static void line(const EdLine *l, int y)
{
    EdView *v = l->v;
    const EdRow *r = &v->row[y];
    const DocPeer *p;
    u32 from, to, cur;
    int x;

    if (r->flags & (ER_BREAK | ER_NONE))
        return;
    for (p = doc_peers(v->doc); p != NULL && !(r->flags & ER_TALL); p = p->next) {
        if (p->shown.at[1] == 0 || !place_of(v, &p->shown, &from, &to, &cur) ||
            from >= r[1].pos || to <= r->pos)
            continue;
        if (l->s0 >= l->s1) {
            range(l, y, from, to, 0);
            continue;
        }
        range(l, y, from, GUS_MIN(to, l->s0), 0);
        range(l, y, GUS_MAX(from, l->s0), GUS_MIN(to, l->s1), 1);
        range(l, y, GUS_MAX(from, l->s1), to, 0);
    }
    for (p = doc_peers(v->doc); p != NULL; p = p->next)
        if (place_of(v, &p->shown, &from, &to, &cur) && cur >= r->pos &&
            cur <= r[1].pos && ed_row_at(v, cur) == y) {
            x = column(v, y, cur);
            recolor(l, x, x + 1, TR_PRESENCE_AT, cur >= l->s0 && cur < l->s1);
        }
}

void ed_peers_paint(EdLine *l)
{
    const EdView *v = l->v;
    int y, y1;

    if (doc_peers(v->doc) == NULL)
        return;
    tw_dirty_rows(v->w, &y, &y1);
    y = GUS_MAX(y - v->y, 0);
    y1 = GUS_MIN(y1 - v->y, (int)v->h);
    for (; y < y1; y++) {
        l->y = v->y + y;
        line(l, y);
    }
}

#define LETTERS 8               /* cells of the formatting, */
#define PEOPLE 3                /* and where among them the colleagues begin, if the
                                 * letters leave them that */

/* Colleagues share the field of the formatting: a field more would push others out. */
void ed_peers_stat(const Doc *d, char *what)
{
    char mark[DOC_PRES_MARKS];
    int n = (int)strlen(what), at;

    if (doc_peers(d) == NULL || doc_share(d) == DOC_R_JOINING)
        return;
    doc_pres_marks(d, mark);
    at = LETTERS - (int)strlen(mark);
    at = GUS_MAX(GUS_MIN(PEOPLE, at), GUS_MIN(n + 1, at));
    for (; n < at; n++)
        what[n] = ' ';
    what[at - 1] = ' ';
    strcpy(what + at, mark);
}

/* The cells that show him are to be painted again. */
static void damage(EdView *v, const DocPlace *p)
{
    u32 from, to, cur;
    int y;

    if (v->w == NULL || v->row == NULL || v->stale ||
        !place_of(v, p, &from, &to, &cur))
        return;                         /* stale: all of it is */
    y = ed_row_at(v, cur);
    if (y >= 0)
        tui_win_invalidate(v->w, v->x + ed_col(v, y, cur), v->y + y, 1, 1);
    if (from < to)
        ed_inval_range(v, from, to);
}

/* The marks in the border. They follow what moves on the screen when the user rests. */
static void edge(EdView *v)
{
    u8 mark[EDGES];
    const DocPeer *p = doc_peers(v->doc);
    const int n = v->w != NULL ? GUS_MIN(tui_win_height(v->w), EDGES) : 0;
    u32 from, to, cur;
    int y;

    if (n == 0 || v->x != 0 || v->row == NULL || v->stale)
        return;
    if (p == NULL) {
        tui_win_edge(v->w, NULL, 0);
        return;
    }
    memset(mark, 0, (u16)n);
    for (; p != NULL; p = p->next) {
        if (!place_of(v, &p->shown, &from, &to, &cur))
            continue;
        y = ed_row_at(v, cur);
        if (y < 0 || v->y + y >= n)
            continue;
        y += v->y;
        mark[y] = (u8)(mark[y] ? mark[y] | TUI_EDGE_MORE : p->mark);
    }
    tui_win_edge(v->w, mark, n);
}

static int own_place(const EdView *v, DocPlace *p)
{
    p->n = 2;
    p->at[0] = v->cur;
    p->at[1] = v->cur < v->anchor ? v->anchor - v->cur : v->cur - v->anchor;
    p->back = (u8)(v->cur < v->anchor);
    return 1;
}

int ed_peers(EdView *v, int what, u8 *due)
{
    const DocPeer *p = app_peers.p;
    u32 from, to, cur;

    if (what == PEERS_WHICH) {
        app_peers.d = v->doc;
        return 1;
    }
    if (app_peers.d != v->doc)
        return 0;
    switch (what) {
    case DOC_PRES_HIDE:
    case DOC_PRES_SHOW:
        damage(v, &p->shown);
        break;
    case DOC_PRES_LIST:
        *due = 1;
        /* fall through */
    case DOC_PRES_REST:
        edge(v);
        break;
    case PEERS_ASK:
        return own_place(v, app_peers.own);
    case PEERS_WHERE:
        if (place_of(v, &p->at, &from, &to, &cur))
            gus_fmt(app_peers.buf, app_peers.size, tui_str(STR_ED_PEER_AT),
                    (unsigned long)tx_para_index(v->t, cur) + 1);
        return 1;
    case PEERS_GO:
        if (place_of(v, &p->at, &from, &to, &cur))
            ed_goto(v, cur);
        return 1;
    }
    return 0;
}
