/* edview.c -- creating views, following the document, cursor and
 * selection. */
#include "ed_int.h"
#include "guscore.h"
#include "gusmem.h"
#include <string.h>

#define MANY_OPS 4              /* updates of the lines between two paintings */

u32 ed_last(const EdView *v)
{
    return tx_len(v->t) - 1;
}

void ed_note(EdView *v, int what)
{
    v->changes |= (u8)what;
    if (what & (ED_CH_TEXT | ED_CH_CURSOR))
        v->bar = 1;
    if (v->hooks.changed != NULL)
        v->hooks.changed(v->hooks.ctx, v, what);
}

/* ================= following the document ================= */

/* The first component that changes something, *pos its position; NULL if
 * there is none. */
static const u8 *first_change(const u8 *op, u16 n, u32 *pos)
{
    const u8 *end = op + n;
    u32 k;

    *pos = 0;
    while (op < end && *op == TXO_RETAIN) {
        op += 1 + gus_vget(op + 1, end, &k);
        *pos += k;
    }
    return op < end ? op : NULL;
}

/* 1 if paragraph marks may be put in, taken out or changed by what begins at
 * p: a full operation shows every mark it concerns as a line feed or has a
 * component for them. Other bytes may look the same, which only costs time. */
static int touches_marks(const EdView *v, const u8 *p, const u8 *end)
{
    u16 n = (u16)(end - p);

    return tx_para_count(v->t) != v->lines ||
           memchr(p, TXO_PATTR_F, n) != NULL || memchr(p, '\n', n) != NULL;
}

#define RANGES (1U << TXO_CMT | 1U << TXO_ANCHOR)

/* A character put in or taken out by itself, as typing does: returns it, 0
 * for any other operation. Changes of suggestions may follow. */
static u8 one_char(const u8 *p, const u8 *end)
{
    u32 n = 1, attr, len;
    u8 kind = *p++;

    if (kind == TXO_DELETE_F)
        p += gus_vget(p, end, &n);
    else if (kind != TXO_INSERT)
        return 0;
    p += gus_vget(p, end, &attr);
    p += gus_vget(p, end, &len);
    return (u8)(n == 1 && len == 1 &&
                (p + 1 == end || p[1] == TXO_CMT_F || p[1] == TXO_ANCHOR_F)
                ? *p : 0);
}

/* Follows the typing or deleting of one character the quick way; returns 0
 * if that is not possible. */
static int one_step(EdView *v, u32 at, u8 ch, int inserted)
{
    u32 was = v->cur;

    if (inserted ? !ed_rows_insert(v, at, ch) : !ed_rows_delete(v, at, ch))
        return 0;
    ed_tab_shift(v, at, inserted ? 1 : -1);
    if (v->self) {
        v->cur = v->anchor = v->target;
        if (inserted && v->cy >= 0)
            v->cx++;
        else if (v->cur < was && v->cy >= 0)
            v->cx--;
        return 1;
    }
    if (v->cur > at)
        v->cur = inserted ? v->cur + 1 : v->cur - 1;
    if (v->anchor > at)
        v->anchor = inserted ? v->anchor + 1 : v->anchor - 1;
    if (v->cy >= 0)
        v->cx = (i16)ed_col(v, v->cy, v->cur);
    v->tattr_ok = 0;
    ed_put_cursor(v);
    return 1;
}

/* Cell of the change at `at` if it is next to the cursor, as in typing: then
 * it costs nothing. -1 if not. gone is the character if just one was taken
 * out, else 0. */
static int cell_of(EdView *v, u32 at, u8 gone)
{
    const EdRow *r;
    int x = v->cx;

    if (v->stale || v->row == NULL || v->cy < 0 || v->cy >= v->h ||
        v->show_marks)          /* a tag may come or go in front */
        return -1;
    r = &v->row[v->cy];
    if (at < r->pos || x - r->left >= v->width -
        ed_text_left(v, r->pattr, r->flags & ER_START))
        return -1;              /* blanks hang over the edge */
    if (at == v->cur)
        return x;
    return at + 1 == v->cur && gone >= ' ' ? x - 1 : -1;
}

/* Moves cursor and anchor through an operation. */
static void map_cursor(EdView *v, const u8 *op, u16 n, u32 to, int text)
{
    if (v->self) {
        v->cur = v->anchor = v->target;
    } else if (v->undoing && text) {
        v->cur = v->anchor = to;
        v->undoing = 2;
    } else {
        v->cur = tx_op_map(op, n, v->cur, 0);
        v->anchor = tx_op_map(op, n, v->anchor, 0);
    }
}

/* Follows a change of nothing but character attributes. */
static void looks_changed(EdView *v, const u8 *op, u16 n)
{
    u32 from, to;

    if (!tx_op_extent(op, n, &from, &to))
        return;
    if (v->undoing == 1)
        v->undo_at = from;
    if (v->show_marks && v->row != NULL && !v->stale) {
        if (v->hold || v->ops >= MANY_OPS) {
            ed_go_stale(v);
        } else {                /* tags come and go */
            v->ops++;
            v->edit_x = -1;
            ed_rows_change(v, from, to, 0, 0);
            ed_locate(v);
        }
    } else if (!v->hold) {
        ed_inval_range(v, from, to);
    }
    if (!v->self)
        v->tattr_ok = 0;
    ed_note(v, ED_CH_TEXT | ED_CH_CURSOR);
}

/* Repaints the last column, where a bar shows suggestions, of the lines from
 * .. to is in. */
static void bar(EdView *v, u32 from, u32 to)
{
    int y;

    if (v->stale || v->hold || v->row == NULL || v->w == NULL)
        return;
    for (y = 0; y < v->h && v->row[y].pos <= to; y++)
        if (ed_reaches(v, y, from))
            tui_win_invalidate(v->w, v->x + v->cw - 1, v->y + y, 1, 1);
}

/* The same for lines that the operation gave a suggestion or may have taken
 * one from. */
static void bars(EdView *v, const u8 *op, u16 n)
{
    u32 from, to;
    u16 i = 0;

    while (tx_op_ranges(op, n, &i, &from, &to))
        bar(v, from, to);
}

/* Brings lines and cursor up to date; p is the first change, at `at`, and
 * kinds says what else the operation consists of if that is known. */
static void follow(EdView *v, const u8 *op, u16 n, const u8 *p, u32 at, u8 ch,
                   u16 kinds)
{
    u32 from, to;
    i32 delta;
    int marks, sel, tab, def;   /* def: a table may look different */

    if ((kinds & ~RANGES) == 1U << TXO_ATTR) {
        /* No line changes: that is most of what suggesting to delete is. */
        looks_changed(v, op, n);
        return;
    }
    if (ch != 0 && one_step(v, at, ch, *p == TXO_INSERT)) {
        v->lines = tx_para_count(v->t);
        ed_note(v, ED_CH_TEXT | ED_CH_CURSOR);
        return;
    }

    if (!tx_op_span(op, n, &from, &to, &delta))
        return;                 /* properties only */
    marks = touches_marks(v, p, op + n);
    v->lines = tx_para_count(v->t);
    sel = v->cur != v->anchor;
    if (sel && !v->hold)
        ed_inval_range(v, GUS_MIN(v->cur, v->anchor),
                       GUS_MAX(v->cur, v->anchor) + 1);
    if (v->undoing == 1)
        v->undo_at = from;
    tab = memchr(p, '\t', (u16)(op + n - p)) != NULL;
    if (marks) {
        def = v->row != NULL && !v->stale && ed_any_tall(v);
    } else if (tab || tx_style_name(v->tx, TXS_USER) != NULL) {
        def = ed_tall(v, tx_para_attr(v->t, from));
        def = def == ED_DEF || (def == ED_ROW && tab);
    } else {
        def = 0;                /* only a style of the document's own is one */
    }
    if (marks || def || tab)
        ed_tab_drop(v);         /* the columns may be others now */
    else
        ed_tab_shift(v, from, delta);
    v->edit_x = (i16)cell_of(v, at, (u8)(*p == TXO_INSERT ? 0 : ch));
    map_cursor(v, op, n, to, *p == TXO_INSERT || *p == TXO_DELETE_F);
    if (!v->self)
        v->tattr_ok = 0;
    if (v->row != NULL) {
        if (v->hold || (!v->stale && (def || v->ops >= MANY_OPS))) {
            v->row[0].pos = tx_op_map(op, n, v->row[0].pos, 0);
            ed_go_stale(v);
        } else if (v->stale) {
            v->row[0].pos = tx_op_map(op, n, v->row[0].pos, 0);
        } else {
            v->ops++;
            ed_rows_change(v, from, to, delta, marks);
        }
        if (!v->self && !v->undoing && !v->hold)
            ed_locate(v);
    }
    ed_note(v, ED_CH_TEXT | ED_CH_CURSOR);
}

/* The same during a long change: the lines are laid out when it is over. */
static void follow_held(EdView *v, const u8 *op, u16 n)
{
    const int sel = v->cur != v->anchor;

    v->lines = tx_para_count(v->t);
    ed_tab_drop(v);
    if (v->self) {
        v->cur = v->anchor = v->target;
    } else {
        v->cur = tx_op_map(op, n, v->cur, 0);
        v->anchor = sel ? tx_op_map(op, n, v->anchor, 0) : v->cur;
        v->tattr_ok = 0;
    }
    if (v->row != NULL) {
        v->row[0].pos = tx_op_map(op, n, v->row[0].pos, 0);
        if (!v->stale)
            ed_go_stale(v);
    }
    ed_note(v, ED_CH_TEXT | ED_CH_CURSOR);
}

static void on_op(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    EdView *v = (EdView *)ctx;
    const u8 *p;
    u16 kinds = 0;
    u32 at;
    u8 ch;
    int y;

    (void)d;
    (void)origin;
    v->away_ok = 0;
    if (v->hold && !v->undoing) {
        follow_held(v, op, n);
        return;
    }
    p = first_change(op, n, &at);
    if (p == NULL)
        return;
    ch = v->stale || v->hold || v->undoing || v->row == NULL
         ? (u8)0 : one_char(p, op + n);
    /* In a text with comments or suggestions their changes can follow. */
    if (op + n - p > 6 || ch == 0)
        kinds = tx_op_kinds(op, n);
    follow(v, op, n, p, at, ch, kinds);
    if ((kinds & RANGES) && !v->stale && !v->hold)
        bars(v, op, n);
    /* A suggestion that goes on in a line, or no longer does. */
    if (ch != 0 && op + n - p > 4 && (y = ed_row_at(v, at)) >= 0 &&
        v->row[y].pos == at)
        bar(v, at, at);
}

/* ================= creating ================= */

int ed_new(EdView **out, Doc *d, const GssSheet *sheet)
{
    EdView *v = (EdView *)mem_pcalloc(sizeof(EdView));
    int rc;

    *out = NULL;
    if (v == NULL)
        return GE_NOMEM;
    v->doc = d;
    v->tx = (TxDoc *)doc_model(d);
    v->t = v->tx->text;
    v->sheet = sheet;
    v->cy = v->goal = -1;
    v->top_line = NO_LINE;
    v->lines = tx_para_count(v->t);
    v->read_only = (u8)(doc_read_only(d) != 0);
    v->bar = 1;
    rc = doc_listen(d, on_op, v);
    if (rc != GE_OK) {
        mem_pfree(v);
        return rc;
    }
    *out = v;
    return GE_OK;
}

void ed_free(EdView *v)
{
    if (v == NULL)
        return;
    doc_unlisten(v->doc, on_op, v);
    mem_pfree(v->row);
    mem_pfree(v->tab);
    mem_pfree(v);
}

void ed_set_hooks(EdView *v, const EdHooks *hooks)
{
    v->hooks = *hooks;
    memset(v->screen, 0, sizeof v->screen);     /* some may be objects */
    v->away_ok = 0;
    ed_inval_rows(v, 0, v->h);
}

int ed_place(EdView *v, TuiWin *w, int x, int y, int width, int height)
{
    EdRow *rows;
    u32 top = 0;
    int seen;

    width = GUS_MAX(1, GUS_MIN(width, 255));
    height = GUS_MAX(1, GUS_MIN(height, 255));
    ed_fix(v);
    seen = v->row == NULL || v->cy >= 0;
    if (v->row != NULL)
        top = v->row[0].pos;
    if (v->row == NULL || height != v->h) {
        /* Both sets of rows, in one block. */
        rows = (EdRow *)mem_pcalloc((u16)(2 * (height + 1) *
                                          (int)sizeof(EdRow)));
        if (rows == NULL)
            return GE_NOMEM;
        mem_pfree(v->row);
        v->row = rows;
        v->spare = rows + height + 1;
        v->h = (i16)height;
    }
    v->w = w;
    v->x = (i16)x;
    v->y = (i16)y;
    v->cw = (i16)width;
    v->width = (i16)GUS_MAX(width - 1, 1);
    v->bar = 1;
    v->away_ok = 0;
    ed_rebuild(v, top);
    if (seen)
        ed_reveal(v);
    else
        ed_locate(v);
    return GE_OK;
}

void ed_set_sheet(EdView *v, const GssSheet *sheet)
{
    int seen = v->cy >= 0;

    v->sheet = sheet;
    v->away_ok = 0;
    memset(v->screen, 0, sizeof v->screen);
    ed_tab_drop(v);
    if (v->row == NULL)
        return;
    ed_go_stale(v);
    if (seen)
        ed_reveal(v);
    else
        ed_locate(v);
}

void ed_set_read_only(EdView *v, int on)
{
    v->read_only = (u8)(on || doc_read_only(v->doc));
    ed_note(v, ED_CH_MODE);
}

void ed_show_marks(EdView *v, int on)
{
    const int seen = v->cy >= 0;

    v->show_marks = (u8)(on != 0);
    v->away_ok = 0;             /* tags are cells of the lines */
    ed_go_stale(v);
    if (seen)
        ed_reveal(v);
    else
        ed_locate(v);
}

/* ================= cursor and selection ================= */

u32 ed_pos(const EdView *v)
{
    return v->cur;
}

int ed_get_selection(const EdView *v, u32 *from, u32 *to)
{
    *from = GUS_MIN(v->cur, v->anchor);
    *to = GUS_MAX(v->cur, v->anchor);
    return v->cur != v->anchor;
}

/* Marks where two selections differ in what is highlighted, with the cells of
 * the cursor. */
static void inval_selection(EdView *v, u32 cur, u32 anchor)
{
    if (anchor == v->anchor) {
        ed_inval_range(v, GUS_MIN(cur, v->cur), GUS_MAX(cur, v->cur) + 1);
        return;
    }
    ed_inval_range(v, GUS_MIN(cur, anchor), GUS_MAX(cur, anchor) + 1);
    ed_inval_range(v, GUS_MIN(v->cur, v->anchor),
                   GUS_MAX(v->cur, v->anchor) + 1);
}

/* Puts cursor and anchor somewhere and shows the cursor. */
static void set_selection(EdView *v, u32 cur, u32 anchor)
{
    u32 was = v->cur, was_anchor = v->anchor, last = ed_last(v);

    v->cur = GUS_MIN(cur, last);
    v->anchor = GUS_MIN(anchor, last);
    if (was != was_anchor || v->cur != v->anchor)
        inval_selection(v, was, was_anchor);
    v->burst = BU_NONE;
    if (v->cur != was) {
        v->tattr_ok = 0;
        ed_cell_moved(v, was);
    }
    ed_reveal(v);
    ed_note(v, ED_CH_CURSOR);
}

void ed_move(EdView *v, u32 pos, int extend)
{
    set_selection(v, pos, extend ? v->anchor : pos);
}

void ed_goto(EdView *v, u32 pos)
{
    v->goal = -1;
    v->extend = 0;
    set_selection(v, pos, pos);
}

void ed_select(EdView *v, u32 from, u32 to)
{
    v->goal = -1;
    set_selection(v, to, from);
}

void ed_marks_changed(EdView *v, u32 from, u32 to)
{
    ed_inval_range(v, from, to);
}

int ed_changes(EdView *v)
{
    int c = v->changes;

    v->changes = 0;
    return c;
}

/* The cursor is not on the screen: its place is looked for once. */
static void info_away(EdView *v, EdInfo *info)
{
    info->pattr = tx_para_attr(v->t, v->cur);
    if (v->row == NULL) {
        info->para = tx_para_index(v->t, v->cur);
        info->para_pos = tx_para_start(v->t, v->cur);
        return;
    }
    if (!v->away_ok || v->away.pos != v->cur) {
        ed_find_place(v, v->cur, &v->away);
        v->away_ok = 1;
    }
    info->para = v->away.para;
    info->para_pos = v->away.para_pos;
    info->line = v->away.line;
    info->col = v->away.col;
}

void ed_info(EdView *v, EdInfo *info)
{
    EdPlace p;
    int y = -1;

    memset(info, 0, sizeof *info);
    info->pos = v->cur;
    info->len = tx_len(v->t);
    info->overtype = v->overtype;
    info->extend = v->extend;
    info->read_only = v->read_only;
    info->suggest = v->suggest;
    (void)ed_get_selection(v, &info->sel_from, &info->sel_to);
    if (v->row != NULL) {
        ed_fix(v);
        y = v->cy >= 0 ? v->cy : ed_row_at(v, v->cur);
    }
    if (y < 0) {
        info_away(v, info);
    } else {
        ed_row_place(v, y, &p);
        info->para = p.para;
        info->para_pos = p.para_pos;
        info->line = p.line;
        info->col = v->cy >= 0 && !v->show_marks
                    ? (u16)(v->cx - v->row[y].left)
                    : ed_text_col(v, &v->row[y], v->cur);
        info->pattr = v->row[y].pattr;
    }
    info->attr = ed_typing_attr(v);
}
