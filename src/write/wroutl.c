/* wroutl.c -- the outline view (WR-17): a window of Write shows the headings
 * only, as a tree. They can be folded, made higher or lower with all that is
 * under them, and moved with their text (wrmove.c, which Show's list of slides
 * uses, too). */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define FIRST 32
#define MOST 3000               /* headings */

typedef struct Head {
    u32 pos;
    u8 level;                   /* 1 .. 4 */
    u8 folded;
    u16 pad;
} Head;

struct WrOutl {
    MemH tab;                   /* Head[] */
    u16 n, cap;
    u16 sel, top;               /* a row that shows, the first on the screen */
    u8 stale;                   /* the document has changed */
};

int wr_outlining(const WrWin *w)
{
    return w->outl != NULL;
}

static void head(const struct WrOutl *o, u16 i, Head *h)
{
    *h = ((const Head *)mem_lock(o->tab))[i];
    mem_unlock(o->tab);
}

static void put_head(const struct WrOutl *o, u16 i, const Head *h)
{
    ((Head *)mem_lock(o->tab))[i] = *h;
    mem_unlock(o->tab);
}

/* The next heading that is not deeper; o->n if there is none. */
static u16 part_end(const struct WrOutl *o, u16 i)
{
    const Head *h = (const Head *)mem_lock(o->tab);
    const u8 level = h[i].level;

    for (i++; i < o->n && h[i].level > level; i++)
        ;
    mem_unlock(o->tab);
    return i;
}

/* The row that shows behind or before row i; i itself at an end. */
static u16 next_row(const struct WrOutl *o, u16 i)
{
    Head h;
    u16 k;

    head(o, i, &h);
    k = h.folded ? part_end(o, i) : (u16)(i + 1);
    return k < o->n ? k : i;
}

static u16 prev_row(const struct WrOutl *o, u16 i)
{
    const Head *h = (const Head *)mem_lock(o->tab);
    u16 k, show;
    u8 level;

    if (i > 0) {
        /* The outermost folded one it is under shows in its place. */
        show = k = (u16)(i - 1);
        level = h[k].level;
        while (level > 1 && k > 0) {
            k--;
            if (h[k].level < level) {
                level = h[k].level;
                if (h[k].folded)
                    show = k;
            }
        }
        i = show;
    }
    mem_unlock(o->tab);
    return i;
}

/* ================= the table ================= */

static int is_folded(const struct WrOutl *o, u32 pos)
{
    const Head *h = (const Head *)mem_lock(o->tab);
    u16 lo = 0, hi = o->n, mid;
    int on;

    while (lo < hi) {
        mid = (u16)((lo + hi) >> 1);
        if (h[mid].pos < pos)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    on = lo < o->n && h[lo].pos == pos && h[lo].folded;
    mem_unlock(o->tab);
    return on;
}

/* Finds the headings again; what is folded stays so. */
static int make(WrWin *w)
{
    const TxDoc *tx = w->d->tx;
    const TxStore *t = tx->text;
    struct WrOutl *o = w->outl;
    struct WrOutl now;
    u32 pos, end, sel = 0;
    Head h;
    u16 id;

    if (o->n > 0) {
        head(o, o->sel, &h);
        sel = h.pos;
    }
    memset(&now, 0, sizeof now);
    now.cap = FIRST;
    now.top = o->top;
    now.tab = mem_alloc(FIRST * sizeof h);
    if (now.tab == 0)
        return GE_NOMEM;
    for (pos = 0; pos < tx_len(t) && now.n < MOST; pos = end + 1) {
        end = tx_para_end(t, pos);
        id = tx_attr(t, end) & TXP_STYLE;
        if (id < TXS_H1 || id > TXS_H4)
            continue;
        if (now.n == now.cap) {
            now.cap = (u16)GUS_MIN(now.cap * 2, MOST);
            if (mem_resize(now.tab, (u16)(now.cap * sizeof h)) != GE_OK) {
                mem_free(now.tab);
                return GE_NOMEM;
            }
        }
        memset(&h, 0, sizeof h);
        h.pos = pos;
        h.level = (u8)(id - TXS_H1 + 1);
        h.folded = (u8)(o->n > 0 && is_folded(o, pos));
        if (pos <= sel)
            now.sel = now.n;
        put_head(&now, now.n++, &h);
    }
    mem_free(o->tab);
    *o = now;
    return GE_OK;
}

/* Opens what a heading is under, so that it shows. */
static void reveal(struct WrOutl *o, u16 i)
{
    Head h;
    u8 level;

    head(o, i, &h);
    for (level = h.level; level > 1 && i > 0; ) {
        head(o, --i, &h);
        if (h.level < level) {
            level = h.level;
            h.folded = 0;
            put_head(o, i, &h);
        }
    }
}

/* ================= the screen ================= */

static int rows(const WrWin *w)
{
    return GUS_MAX(tui_win_height(w->win), 1);
}

static void redraw(WrWin *w)
{
    tui_win_invalidate(w->win, 0, 0, 0, 0);
}

/* Row of the window with heading i, -1 above it, rows() below it. */
static int row_of(const WrWin *w, u16 i)
{
    const struct WrOutl *o = w->outl;
    u16 k = o->top, was;
    int y;

    if (i < o->top)
        return -1;
    for (y = 0; y < rows(w) && k != i; y++) {
        was = k;
        k = next_row(o, k);
        if (k == was)
            break;
    }
    return k == i ? y : rows(w);
}

static void choose(WrWin *w, u16 i)
{
    struct WrOutl *o = w->outl;
    const u16 was = o->sel, top = o->top;
    int y = row_of(w, was), k;

    if (y >= 0 && y < rows(w))
        tui_win_recolor(w->win, 0, y, tui_win_width(w->win), 1,
                        tui_attr(TR_LIST));
    o->sel = i;
    y = row_of(w, i);
    if (y < 0) {
        o->top = i;
        if (prev_row(o, was) == i && was == top)
            tui_win_scroll(w->win, 0, rows(w), -1);
        else
            redraw(w);
    } else if (y >= rows(w)) {
        o->top = i;
        for (k = rows(w) - 1; k > 0; k--)
            o->top = prev_row(o, o->top);
        if (o->top == next_row(o, top))
            tui_win_scroll(w->win, 0, rows(w), 1);
        else
            redraw(w);
    }
    tui_win_recolor(w->win, 0, row_of(w, i), tui_win_width(w->win), 1,
                    tui_attr(TR_LIST_SEL));
    tui_win_vscroll(w->win, i, o->n > 0 ? (u32)o->n - 1 : 0);
}

/* After a change: the table and the screen. */
static void refresh(WrWin *w)
{
    struct WrOutl *o = w->outl;

    if (o->stale) {
        o->stale = 0;
        if (make(w) != GE_OK) {         /* back to the text */
            tui_status_msg(tui_str(STR_ED_NOMEM));
            wr_outline_close(w);
            return;
        }
    }
    if (o->n > 0) {
        reveal(o, o->sel);
        o->top = GUS_MIN(o->top, o->sel);
        reveal(o, o->top);
        if (row_of(w, o->sel) >= rows(w))
            o->top = o->sel;
    }
    redraw(w);
    tui_win_vscroll(w->win, o->sel, o->n > 0 ? (u32)o->n - 1 : 0);
}

static void paint_row(WrWin *w, int y, u16 i)
{
    const TxDoc *tx = w->d->tx;
    const int width = tui_win_width(w->win);
    const ScrAttr a = tui_attr(i == w->outl->sel ? TR_LIST_SEL : TR_LIST);
    char buf[132];
    Head h;
    u16 n, room;

    head(w->outl, i, &h);
    n = (u16)(3 * h.level - 2);
    memset(buf, ' ', (u16)(n + 2));
    if (h.folded)
        buf[n] = '+';
    else if (part_end(w->outl, i) > i + 1)
        buf[n] = '-';
    n = (u16)(n + 2);
    room = (u16)GUS_MIN((int)sizeof buf, width + 1);
    if (room > n + 1)
        n = (u16)(n + wr_plain_text(tx, h.pos, buf + n, (u16)(room - n)));
    n = (u16)GUS_MIN((int)n, width);
    tw_putn(w->win, 0, y, (const u8 *)buf, n, a);
    tw_fill(w->win, n, y, width - n, 1, ' ', a);
}

void wr_outline_paint(WrWin *w)
{
    const struct WrOutl *o = w->outl;
    u16 i = o->top, was;
    int y, y0, y1, more = o->n > 0;

    tui_win_cursor(w->win, 0, 0, 0);
    if (o->stale)
        return;                 /* idle work comes first and paints all */
    tw_dirty_rows(w->win, &y0, &y1);
    for (y = 0; y < y1; y++) {
        if (!more) {
            y = GUS_MAX(y, y0);
            tw_fill(w->win, 0, y, tui_win_width(w->win), y1 - y, ' ',
                    tui_attr(TR_LIST));
            if (o->n == 0 && y == 0)
                (void)tw_puts(w->win, 1, 0, tui_str(STR_WR_O_NONE),
                              tui_attr(TR_LIST));
            break;
        }
        if (y >= y0)
            paint_row(w, y, i);
        was = i;
        i = next_row(o, i);
        more = i != was;
    }
}

/* ================= open and closed ================= */

static int outline_open(WrWin *w)
{
    const u32 pos = ed_pos(w->v);
    Head h;
    u16 i;
    int rc;

    w->outl = (struct WrOutl *)mem_pcalloc(sizeof *w->outl);
    if (w->outl == NULL)
        return GE_NOMEM;
    rc = make(w);
    if (rc != GE_OK) {
        mem_pfree(w->outl);
        w->outl = NULL;
        return rc;
    }
    for (i = 0; i < w->outl->n; i++) {
        head(w->outl, i, &h);
        if (h.pos > pos)
            break;
        w->outl->sel = i;
    }
    refresh(w);
    tui_status_msg(tui_str(STR_WR_O_KEYS));
    return GE_OK;
}

void wr_outline_free(WrWin *w)
{
    if (w->outl != NULL)
        mem_free(w->outl->tab);
    mem_pfree(w->outl);
    w->outl = NULL;
}

void wr_outline_close(WrWin *w)
{
    wr_outline_free(w);
    ed_goto(w->v, ed_pos(w->v));
    w->due = 1;
    redraw(w);
}

/* Back to the text, at the heading chosen unless the cursor is in its part. */
static void go_text(WrWin *w)
{
    const struct WrOutl *o = w->outl;
    const u32 pos = ed_pos(w->v);
    u32 end = tx_len(w->d->tx->text);
    Head h, next;

    if (o->n > 0 && !o->stale) {
        head(o, o->sel, &h);
        if (o->sel + 1 < o->n) {
            head(o, (u16)(o->sel + 1), &next);
            end = next.pos;
        }
        if (pos < h.pos || pos >= end)
            ed_goto(w->v, h.pos);
    }
    wr_outline_close(w);
}

void wr_outline_op(WrWin *w, const u8 *op, u16 n)
{
    struct WrOutl *o = w->outl;
    u32 a, b;
    i32 delta;
    Head *h;
    u16 i;

    if (o == NULL || !tx_op_span(op, n, &a, &b, &delta))
        return;
    o->stale = 1;
    h = (Head *)mem_lock(o->tab);
    for (i = 0; i < o->n; i++)
        if (h[i].pos > b - (u32)delta ||
            (h[i].pos == b - (u32)delta && h[i].pos > a))
            h[i].pos += (u32)delta;
    mem_unlock(o->tab);
    redraw(w);
}

int wr_outline_idle(WrWin *w)
{
    if (w->outl->stale)
        refresh(w);
    return 0;
}

/* ================= changing the text ================= */

static void fold(WrWin *w, u16 i, int on)
{
    Head h;

    head(w->outl, i, &h);
    if ((int)h.folded == on || (on && part_end(w->outl, i) == i + 1))
        return;
    h.folded = (u8)on;
    put_head(w->outl, i, &h);
    refresh(w);
}

/* Shows headings down to this level. */
static void show_level(WrWin *w, int level)
{
    struct WrOutl *o = w->outl;
    Head h;
    u16 i;

    for (i = 0; i < o->n; i++) {
        head(o, i, &h);
        h.folded = (u8)((int)h.level >= level && level < 4);
        put_head(o, i, &h);
    }
    /* The one chosen may be hidden now: what it is under takes its place. */
    if (o->n > 0) {
        head(o, o->sel, &h);
        while ((int)h.level > level && o->sel > 0)
            head(o, --o->sel, &h);
        o->top = 0;
        if (row_of(w, o->sel) >= rows(w))
            o->top = o->sel;
    }
    redraw(w);
}

/* Heading i with all that is under it one level further in or out. */
static int change_level(WrWin *w, u16 i, int in)
{
    const u16 end = part_end(w->outl, i);
    Head h;
    u16 k;
    int rc = GE_OK;

    if (!wr_can_edit(w))
        return GE_PERM;
    for (k = i; k < end; k++) {
        head(w->outl, k, &h);
        if (in ? h.level == 4 : h.level == 1) {
            tui_status_msg(tui_str(STR_WR_NO_LEVEL));
            return GE_RANGE;
        }
    }
    for (k = i; k < end && rc == GE_OK; k++) {
        head(w->outl, k, &h);
        if (k > i)
            ed_join_next(w->v);
        rc = ed_change_para(w->v, h.pos, TXP_STYLE,
                            (u16)(TXS_H1 + h.level - 1 + (in ? 1 : -1)));
    }
    doc_undo_break(w->d->doc);
    return rc;
}

/* The part of heading i changes places with the one of its level before or
 * behind it. */
static int move_part(WrWin *w, u16 i, int down)
{
    struct WrOutl *o = w->outl;
    const u32 len = tx_len(w->d->tx->text);
    Head h, x;
    u16 a = i, b, c;
    u32 from, mid, to;
    int rc, join = 0;

    if (!wr_can_edit(w))
        return GE_PERM;
    if (tx_sug_count(w->d->tx) > 0 || ed_suggesting(w->v)) {
        tui_status_msg(tui_str(STR_NT_SUG_MOVE));
        return GE_PERM;
    }
    head(o, i, &h);
    if (down) {
        b = part_end(o, i);
        x.level = 0;
        if (b < o->n)
            head(o, b, &x);
    } else {
        x.level = 5;
        while (a > 0 && x.level > h.level)
            head(o, --a, &x);
        b = i;
    }
    if (x.level != h.level) {
        tui_status_msg(tui_str(down ? STR_WR_O_LAST : STR_WR_O_FIRST));
        return GE_RANGE;
    }
    head(o, a, &x);
    from = x.pos;
    head(o, b, &x);
    mid = x.pos;
    c = part_end(o, b);
    to = len;
    if (c < o->n) {
        head(o, c, &x);
        to = x.pos;
    }
    rc = wr_swap_paras(w->d, from, mid, to, &join);
    doc_undo_break(w->d->doc);
    if (rc != GE_OK) {
        wr_error(STR_WR_O_CANNOT, "", rc);
        return rc;
    }
    /* What is folded and the choice go along: the order is known. */
    o->stale = 1;
    rc = make(w);
    o->stale = 0;
    if (rc != GE_OK) {
        wr_outline_close(w);
        return rc;
    }
    from = down ? from + (to - mid) : from;
    for (i = 0; i < o->n; i++) {
        head(o, i, &x);
        if (x.pos == from) {
            o->sel = i;
            x.folded = h.folded;
            put_head(o, i, &x);
        }
    }
    ed_goto(w->v, from);
    refresh(w);
    return GE_OK;
}

/* ================= keys ================= */

/* Commands that need the text on the screen. */
static int wants_text(WrWin *w, u16 cmd)
{
    if (cmd == CMD_EDIT_UNDO || cmd == CMD_EDIT_REDO)
        return 0;
    switch (cmd) {
    case CMD_EDIT_FIND:
    case CMD_EDIT_FINDNEXT:
    case CMD_EDIT_FINDPREV:
    case CMD_EDIT_REPLACE:
    case CMD_EDIT_GOTO:
    case CMD_PARA_PICK:
    case CMD_SPELL_CHECK:
    case CMD_NOTE_ADD:
    case CMD_NOTE_LIST:
    case CMD_NOTE_NEXT:
    case CMD_NOTE_PREV:
        return 1;
    }
    return !(ed_cmd_state(w->v, cmd) & TUI_CS_UNKNOWN) ||
           (cmd >= CMD_INSERT_TABLE && cmd <= CMD_INSERT_REF);
}

int wr_outline_command(WrWin *w, u16 cmd, const TuiArg *arg)
{
    struct WrOutl *o = w->outl;
    u16 i, k;
    int n;
    Head h;

    (void)arg;
    if (cmd == CMD_VIEW_OUTLINE) {
        if (o != NULL)
            go_text(w);
        else if ((n = outline_open(w)) != GE_OK)
            wr_error(STR_WR_O_CANNOT, "", n);
        return GE_OK;
    }
    if (o == NULL)
        return GE_UNSUPPORTED;
    if (o->stale)
        refresh(w);
    if (w->outl == NULL)
        return GE_NOMEM;
    if (cmd == CMD_EDIT_NEWLINE) {
        go_text(w);
        return GE_OK;
    }
    if (o->n == 0) {
        if ((cmd >= CMD_EDIT_LEFT && cmd <= CMD_EDIT_BOTTOM) ||
            cmd == CMD_EDIT_TAB || cmd == CMD_PARA_PROMOTE ||
            cmd == CMD_PARA_DEMOTE)
            return GE_OK;
        if (wants_text(w, cmd))
            go_text(w);
        return GE_UNSUPPORTED;
    }
    i = o->sel;
    switch (cmd) {
    case CMD_EDIT_UP:
        choose(w, prev_row(o, i));
        break;
    case CMD_EDIT_DOWN:
        choose(w, next_row(o, i));
        break;
    case CMD_EDIT_PAGEUP:
    case CMD_EDIT_PAGEDOWN:
        for (k = i, n = rows(w) - 1; n > 0; n--)
            k = cmd == CMD_EDIT_PAGEUP ? prev_row(o, k) : next_row(o, k);
        choose(w, k);
        break;
    case CMD_EDIT_HOME:
    case CMD_EDIT_TOP:
        choose(w, 0);
        break;
    case CMD_EDIT_END:
    case CMD_EDIT_BOTTOM:
        choose(w, prev_row(o, o->n));
        break;
    case CMD_EDIT_LEFT:         /* folds it, or goes to what it is under */
        head(o, i, &h);
        if (!h.folded && part_end(o, i) > i + 1) {
            fold(w, i, 1);
        } else {
            u8 level = h.level;

            for (k = i; k > 0 && h.level >= level; )
                head(o, --k, &h);
            if (h.level < level)
                choose(w, k);
        }
        break;
    case CMD_EDIT_RIGHT:
        head(o, i, &h);
        if (h.folded)
            fold(w, i, 0);
        else
            choose(w, next_row(o, i));
        break;
    case CMD_EDIT_TAB:
    case CMD_PARA_DEMOTE:
        return change_level(w, i, 1);
    case CMD_PARA_PROMOTE:
        return change_level(w, i, 0);
    case CMD_EDIT_PARAUP:
        return move_part(w, i, 0);
    case CMD_EDIT_PARADOWN:
        return move_part(w, i, 1);
    default:
        if (wants_text(w, cmd))
            go_text(w);
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

int wr_outline_event(WrWin *w, const TuiEvent *ev)
{
    struct WrOutl *o = w->outl;
    u16 i;
    int y;
    Head h;

    if (ev->type == TUI_EV_CHAR) {
        if (ev->key >= '1' && ev->key <= '4')
            show_level(w, (int)ev->key - '0');
        else if (ev->key == '*')
            show_level(w, 4);
        else if (ev->key == '+' && o->n > 0)
            fold(w, o->sel, 0);
        else if (ev->key == '-' && o->n > 0)
            fold(w, o->sel, 1);
        else
            tui_status_msg(tui_str(STR_WR_O_KEYS));
        return 1;
    }
    if (ev->type != TUI_EV_MOUSE || o->n == 0 || o->stale)
        return 0;
    if (ev->mouse == SM_WHEEL_UP) {
        choose(w, prev_row(o, o->sel));
    } else if (ev->mouse == SM_WHEEL_DOWN) {
        choose(w, next_row(o, o->sel));
    } else if (ev->mouse == SM_PRESS) {
        for (y = 0, i = o->top; y < ev->y; y++) {
            const u16 was = i;

            i = next_row(o, i);
            if (i == was)
                return 1;
        }
        head(o, i, &h);
        if (ev->x >= 3 * h.level - 2 && ev->x <= 3 * h.level - 1) {
            choose(w, i);
            fold(w, i, !h.folded);
        } else if (i == o->sel && tui_twice) {
            go_text(w);
        } else {
            choose(w, i);
        }
    }
    return 1;
}
