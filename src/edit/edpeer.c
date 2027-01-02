/* edpeer.c -- colleagues in the text of a view (docs/phase3/server.md, 5.5): the
 * character at a colleague's cursor is underlined and bold, what he has selected is
 * underlined, and his mark stands in the border of the window.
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

void ed_peers_paint(EdLine *l)
{
    EdView *v = l->v;
    const DocPeer *first = doc_peers_now(v->doc), *p;
    u32 from, to, cur;
    int y, y0, y1, x;

    if (first == NULL)
        return;
    tw_dirty_rows(v->w, &y0, &y1);
    y0 = GUS_MAX(y0 - v->y, 0);
    y1 = GUS_MIN(y1 - v->y, (int)v->h);
    if (y0 >= y1)
        return;
    for (p = first; p != NULL; p = p->next) {
        if (p->shown.at[1] == 0 || !place_of(v, &p->shown, &from, &to, &cur))
            continue;
        for (y = y0; y < y1 && v->row[y].pos < to; y++) {
            if (v->row[y + 1].pos <= from ||
                (v->row[y].flags & (ER_BREAK | ER_NONE | ER_TALL)))
                continue;
            l->y = v->y + y;
            if (l->s0 >= l->s1) {
                range(l, y, from, to, 0);
                continue;
            }
            range(l, y, from, GUS_MIN(to, l->s0), 0);
            range(l, y, GUS_MAX(from, l->s0), GUS_MIN(to, l->s1), 1);
            range(l, y, GUS_MAX(from, l->s1), to, 0);
        }
    }
    for (p = first; p != NULL; p = p->next) {
        if (!place_of(v, &p->shown, &from, &to, &cur) || cur < v->row[y0].pos ||
            cur > v->row[y1].pos)
            continue;
        y = ed_row_at(v, cur);
        if (y < y0 || y >= y1 || (v->row[y].flags & (ER_BREAK | ER_NONE)))
            continue;
        l->y = v->y + y;
        x = column(v, y, cur);
        recolor(l, x, x + 1, TR_PRESENCE_AT, cur >= l->s0 && cur < l->s1);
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

/* What he has of a row: cells x0 .. x1-1 selected, and the cursor in x; -1: nothing. */
typedef struct Part {
    int x0, x1, x;
} Part;

/* Where he is, as positions. */
typedef struct Span {
    u32 from, to, cur;
    int y;                      /* the cursor's row, -1: none */
} Span;

static void span(EdView *v, const DocPlace *p, Span *s)
{
    if (!place_of(v, p, &s->from, &s->to, &s->cur)) {
        s->from = s->to = 0;
        s->y = -1;
    } else {
        s->y = ed_row_at(v, s->cur);
    }
}

static int selects(const EdRow *r, const Span *s)
{
    return s->from < r[1].pos && s->to > r->pos;
}

static void part(EdView *v, int y, const Span *s, Part *p)
{
    const EdRow *r = &v->row[y];

    p->x0 = p->x1 = p->x = -1;
    if (r->flags & (ER_BREAK | ER_NONE))
        return;
    if (s->y == y)
        p->x = column(v, y, s->cur);
    if (selects(r, s) && !(r->flags & ER_TALL)) {
        p->x0 = column(v, y, GUS_MAX(s->from, r->pos));
        p->x1 = column(v, y, GUS_MIN(s->to, r[1].pos) - 1) + 1;
    }
}

static void wider(int *x0, int *x1, int a, int b)
{
    if (a < 0 || a == b)
        return;
    *x0 = GUS_MIN(*x0, GUS_MIN(a, b));
    *x1 = GUS_MAX(*x1, GUS_MAX(a, b));
}

/* From row y on, the first where he looks different there and here is to be painted:
 * as far as it does. Its number, or -1. */
static int move(EdView *v, const DocPlace *was, const DocPlace *is, int y)
{
    Span a, b;
    Part p, q;
    int x0 = 32767, x1 = -1;

    if (v->w == NULL || v->row == NULL || v->stale)
        return -1;                      /* stale: all of it is painted */
    span(v, was, &a);
    span(v, is, &b);
    for (; y < v->h; y++) {
        if (y != a.y && y != b.y && !selects(&v->row[y], &a) && !selects(&v->row[y], &b))
            continue;
        part(v, y, &a, &p);
        part(v, y, &b, &q);
        if (p.x != q.x) {
            wider(&x0, &x1, p.x, p.x + 1);
            wider(&x0, &x1, q.x, q.x + 1);
        }
        if (p.x0 < 0 || q.x0 < 0 || p.x1 <= q.x0 || q.x1 <= p.x0) {
            wider(&x0, &x1, p.x0, p.x1);
            wider(&x0, &x1, q.x0, q.x1);
        } else {
            wider(&x0, &x1, p.x0, q.x0);
            wider(&x0, &x1, p.x1, q.x1);
        }
        if (x1 >= 0) {
            tui_win_invalidate(v->w, v->x + x0, v->y + y, x1 - x0, 1);
            return y;
        }
    }
    return -1;
}

/* The marks in the border. They follow what moves on the screen when the user rests.
 * 1: the lines are not known now. */
static int edge(EdView *v)
{
    u8 mark[EDGES];
    const DocPeer *p = doc_peers(v->doc);
    const int n = v->w != NULL ? GUS_MIN(tui_win_height(v->w), EDGES) : 0;
    u32 from, to, cur;
    int y;

    if (n == 0 || v->x != 0 || v->row == NULL)
        return 0;
    if (p == NULL) {
        tui_win_edge(v->w, NULL, 0);
        return 0;
    }
    if (v->stale)
        return 1;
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
    return 0;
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
    DocPlace nowhere;
    const DocPeer *p = app_peers.p;
    u32 from, to, cur;
    int y;

    if (what == PEERS_WHICH) {
        app_peers.d = v->doc;
        return 1;
    }
    if (app_peers.d != v->doc)
        return 0;
    switch (what) {
    case DOC_PRES_HIDE:
        nowhere.n = 0;
        for (y = 0; (y = move(v, &nowhere, &p->shown, y)) >= 0; y++)
            ;
        for (y = 0; p->row && (y = move(v, &nowhere, &p->was, y)) >= 0; y++)
            ;
        break;
    case DOC_PRES_SHOW:
        y = move(v, &p->was, &p->shown, p->row - 1);
        return y < 0 ? 0 : y + 2;
    case DOC_PRES_LIST:
        *due = 1;
        (void)edge(v);
        break;
    case DOC_PRES_REST:
        return edge(v);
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
