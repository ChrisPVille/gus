/* ntout.c -- the outline of a note (NT-3): its paragraphs one line each,
 * indented by their level, with branches that can be hidden and moved.
 *
 * There is one NtLine for each paragraph, in their order. The levels come
 * from the styles: headings 0 to 3, text and list items below them. */
#include "nt_int.h"
#include "gusres.h"
#include <string.h>

#define LINES 8000              /* paragraphs */
#define F_CLOSED 0x01           /* its branch is not shown */

/* ================= levels ================= */

static u8 level_of(u16 style)
{
    if (style == TXS_TITLE)
        return 0;
    if (style >= TXS_H1 && style <= TXS_H4)
        return (u8)(style - TXS_H1);
    if (style >= TXS_LI && style <= TXS_LI3)
        return (u8)(4 + style - TXS_LI);
    if (style >= TXS_OL && style <= TXS_OL3)
        return (u8)(4 + style - TXS_OL);
    return 4;
}

/* The style one level further in or out; the same if there is none. */
static u16 next_style(u16 style, int in)
{
    static const u8 first[] = { TXS_H1, TXS_LI, TXS_OL };
    static const u8 last[] = { TXS_H4, TXS_LI3, TXS_OL3 };
    u16 i;

    for (i = 0; i < GUS_COUNT(first); i++)
        if (style >= first[i] && style <= last[i])
            return (u16)(in ? GUS_MIN(style + 1, last[i])
                            : GUS_MAX(style - 1, first[i]));
    return style;
}

static NtLine *lines(const Notes *n)
{
    return (NtLine *)mem_lock(n->line);
}

/* First paragraph after the branch of i. */
static u16 end_of(const NtLine *l, u16 count, u16 i)
{
    u16 j = (u16)(i + 1);

    while (j < count && l[j].level > l[i].level)
        j++;
    return j;
}

static u16 branch_end(const Notes *n, u16 i)
{
    const u16 j = end_of(lines(n), n->nline, i);

    mem_unlock(n->line);
    return j;
}

/* The line shown after i; nline if there is none. */
static u16 next_line(const Notes *n, u16 i)
{
    const NtLine *l = lines(n);

    i = l[i].flags & F_CLOSED ? end_of(l, n->nline, i) : (u16)(i + 1);
    mem_unlock(n->line);
    return i;
}

/* The line shown that i is in: itself, or the closed one it is under. */
static u16 shown(const Notes *n, u16 i)
{
    const NtLine *l = lines(n);
    u16 k = i, res = i;
    u8 level = l[i].level;

    while (k > 0 && level > 0) {
        k--;
        if (l[k].level < level) {
            level = l[k].level;
            if (l[k].flags & F_CLOSED)
                res = k;
        }
    }
    mem_unlock(n->line);
    return res;
}

/* Reads the levels of all paragraphs; what is closed stays so. */
static void read_levels(Notes *n)
{
    const TxStore *t = n->tx->text;
    NtLine *l;
    u32 pos = 0;
    u16 i;
    u8 level;

    for (i = 0; i < n->nline; i++) {
        pos = tx_para_end(t, pos);
        level = level_of(tx_attr(t, pos) & TXP_STYLE);
        l = lines(n);
        l[i].level = level;
        mem_unlock(n->line);
        pos++;
    }
}

/* ================= opening ================= */

int nt_out_open(Notes *n)
{
    const u32 count = tx_para_count(n->tx->text);

    if (n->line != 0 && count != n->nline)
        nt_out_close(n);
    if (n->line == 0) {
        if (count > LINES)
            return GE_TOOBIG;
        n->line = mem_calloc((u16)(count * sizeof(NtLine)));
        if (n->line == 0)
            return GE_NOMEM;
        n->nline = (u16)count;
        n->lcur = (u16)tx_para_index(n->tx->text, ed_pos(n->v));
        n->ltop = 0;
    }
    read_levels(n);
    nt_out_cursor(n);
    nt_damage_note(n);
    return GE_OK;
}

void nt_out_close(Notes *n)
{
    mem_free(n->line);
    n->line = 0;
}

void nt_out_changed(Notes *n)
{
    if (nt_out_open(n) != GE_OK) {
        n->outline = 0;
        nt_focus(n, NT_LIST);
    }
}

/* ================= the screen ================= */

/* Scrolls so that the highlighted line shows; returns its row. */
static int fit(Notes *n)
{
    int x, y, w, h, row = 0;
    u16 i;

    nt_text_rect(n, &x, &y, &w, &h);
    n->ltop = shown(n, GUS_MIN(n->ltop, (u16)(n->nline - 1)));
    n->lcur = shown(n, GUS_MIN(n->lcur, (u16)(n->nline - 1)));
    if (n->lcur < n->ltop) {
        n->ltop = n->lcur;
        nt_damage_note(n);
    }
    for (i = n->ltop; i < n->lcur; i = next_line(n, i))
        row++;
    if (row >= h)
        nt_damage_note(n);
    for (; row >= h; row--)
        n->ltop = next_line(n, n->ltop);
    return row;
}

void nt_out_cursor(Notes *n)
{
    int x, y, w, h, row;

    if (n->line == 0)
        return;
    row = fit(n);
    nt_text_rect(n, &x, &y, &w, &h);
    if (n->focus == NT_OUTLINE)
        tui_win_cursor(n->win, x, y + row, !scr_caps()->hide_cursor);
}

static void damage_line(Notes *n)
{
    int x, y, w, h;
    const int row = fit(n);

    nt_text_rect(n, &x, &y, &w, &h);
    tui_win_invalidate(n->win, x, y + row, w, 1);
}

void nt_out_paint(Notes *n, int y0, int y1)
{
    const TxStore *t = n->tx->text;
    const ScrAttr text = tui_attr(TR_TEXT);
    char buf[260];
    int x, y, w, h, indent, k, depth = 0;
    u16 i = n->ltop, next, len;
    u32 pos;
    NtLine l;
    ScrAttr a;

    nt_text_rect(n, &x, &y, &w, &h);
    /* Text is one step further in than the heading it is under. */
    while (i > 0 && depth == 0) {
        l = lines(n)[--i];
        mem_unlock(n->line);
        depth = l.level < 4 ? l.level + 1 : 0;
    }
    i = n->ltop;
    for (h += y; y < h; y++) {
        if (i >= n->nline) {
            if (y >= y0 && y < y1)
                tw_fill(n->win, x, y, w, 1, ' ', text);
            continue;
        }
        next = next_line(n, i);
        l = lines(n)[i];
        mem_unlock(n->line);
        if (l.level < 4)
            depth = l.level + 1;
        if (y >= y0 && y < y1) {
            indent = 2 * (l.level < 4 ? l.level : depth + l.level - 4);
            indent = GUS_MIN(indent, w / 2);
            tw_fill(n->win, x, y, indent + 2, 1, ' ', text);
            if (l.flags & F_CLOSED)
                tw_put(n->win, x + indent, y, '+', text);
            else if (branch_end(n, i) > i + 1)
                tw_put(n->win, x + indent, y, '-', text);
            pos = tx_para_pos(t, i);
            len = (u16)GUS_MIN(tx_para_end(t, pos) - pos,
                               sizeof buf - 1UL);
            len = tx_read(t, pos, (u8 *)buf, len);
            for (k = 0; k < (int)len; k++)
                if ((u8)buf[k] < ' ')
                    buf[k] = ' ';
            if (len == 0)
                buf[len++] = ' ';       /* for the highlight */
            buf[len] = 0;
            a = i == n->lcur ? tui_attr(n->focus == NT_OUTLINE
                                        ? TR_LIST_SEL : TR_LIST_SEL_BLUR)
                : l.level < 4 ? tui_text_attr(TUI_TA_BOLD) : text;
            nt_cell(n, x + indent + 2, y, w - indent - 2, buf, a, text);
        }
        i = next;
    }
}

/* ================= moving about ================= */

static void go(Notes *n, u16 i)
{
    damage_line(n);
    n->lcur = i;
    damage_line(n);
    nt_out_cursor(n);
}

static void up_down(Notes *n, int by)
{
    u16 i = n->lcur, next;

    for (; by > 0; by--) {
        next = next_line(n, i);
        if (next >= n->nline)
            break;
        i = next;
    }
    for (; by < 0 && i > 0; by++)
        i = shown(n, (u16)(i - 1));
    go(n, i);
}

/* Closes or opens the branch; on a line without one, or already closed, the
 * highlight goes to the line it is under. */
static void set_closed(Notes *n, int closed)
{
    NtLine *l = lines(n);
    const u8 level = l[n->lcur].level, was = l[n->lcur].flags;
    u16 i = n->lcur;

    if (end_of(l, n->nline, i) == i + 1)
        closed = closed ? -1 : 0;
    else if (closed && was)
        closed = -1;
    else
        l[i].flags = (u8)(closed ? F_CLOSED : 0);
    while (closed < 0 && i > 0 && l[i].level >= level)
        i--;
    mem_unlock(n->line);
    if (closed < 0)
        go(n, i);
    else if (l != NULL)
        nt_damage_note(n);
}

void nt_out_click(Notes *n, int y)
{
    int x, y0, w, h;
    u16 i = n->ltop;

    nt_text_rect(n, &x, &y0, &w, &h);
    for (; y > y0 && i < n->nline; y--)
        i = next_line(n, i);
    if (i >= n->nline)
        return;
    if (n->focus != NT_OUTLINE)
        nt_focus(n, NT_OUTLINE);
    go(n, i);
}

/* ================= changing ================= */

static int apply(Notes *n, const u8 *op, u16 len, int *join)
{
    const int rc = len ? doc_apply(n->doc, op, len, *join ? DOC_JOIN : 0)
                       : GE_TOOBIG;

    *join = 1;
    return rc;
}

/* Puts the paragraphs b .. c-1 in front of paragraph a. */
static int move_text(Notes *n, u16 a, u16 b, u16 c)
{
    const TxStore *t = n->tx->text;
    u8 op[300], buf[240];
    u32 dst = tx_para_pos(t, a), src = tx_para_pos(t, b), left, total;
    const int last = c == n->nline;
    const u16 before = tx_attr(t, src - 1);
    u16 k, attr;
    int join = 0, rc = GE_OK;

    total = (last ? tx_len(t) : tx_para_pos(t, c)) - src;
    for (left = total; left > 0 && rc == GE_OK; left -= k) {
        k = tx_run(t, src, buf, (u16)GUS_MIN(left, sizeof buf), &attr);
        rc = apply(n, op, tx_op_insert(op, sizeof op, dst, buf, k, attr),
                   &join);
        dst += k;
        src += 2UL * k;
    }
    /* The last paragraph mark of a text cannot go: the one before goes, and
     * the last one takes its place. */
    src -= total + (u32)last;
    for (left = total; left > 0 && rc == GE_OK; left -= k) {
        k = (u16)GUS_MIN(left, TX_OP_SPAN);
        rc = apply(n, op, tx_op_delete(op, sizeof op, src, k), &join);
    }
    if (last && rc == GE_OK)
        rc = apply(n, op, tx_op_pattr(op, sizeof op, tx_len(t) - 1, 1,
                                      0xFFFFU, before), &join);
    doc_undo_break(n->doc);
    if (rc != GE_OK && join)
        doc_cancel(n->doc);     /* nothing half done */
    return rc;
}

static int move_branch(Notes *n, int down)
{
    const NtLine *l;
    NtLine keep, *m;
    u16 a, b, c, k, i, to;
    int ok, rc;

    if (!nt_need_write(n))
        return GE_PERM;
    /* Moved text would leave its suggestions behind. */
    if (n->suggest || tx_sug_count(n->tx) > 0) {
        tui_status_msg(tui_str(STR_NT_SUG_MOVE));
        return GE_PERM;
    }
    l = lines(n);
    i = n->lcur;
    if (down) {
        a = i;
        b = end_of(l, n->nline, i);
        ok = b < n->nline && l[b].level == l[i].level;
        c = ok ? end_of(l, n->nline, b) : b;
        to = (u16)(a + c - b);
    } else {
        b = i;
        c = end_of(l, n->nline, i);
        for (a = i; a > 0 && l[a - 1].level > l[i].level; a--)
            ;
        ok = a > 0 && l[a - 1].level == l[i].level;
        a = (u16)(ok ? a - 1 : a);
        to = a;
    }
    mem_unlock(n->line);
    if (!ok) {
        tui_status_msg(tui_str(STR_NT_NO_MOVE));
        return GE_RANGE;
    }
    rc = move_text(n, a, b, c);
    if (rc != GE_OK) {
        nt_error(STR_NT_CANNOT_MOVE, "", rc);
        nt_out_changed(n);
        return rc;
    }
    m = lines(n);
    for (; b < c; a++, b++) {   /* what is closed goes along */
        keep = m[b];
        for (k = b; k > a; k--)
            m[k] = m[k - 1];
        m[a] = keep;
    }
    mem_unlock(n->line);
    n->lcur = to;
    nt_out_cursor(n);
    nt_damage_note(n);
    return GE_OK;
}

static int change_level(Notes *n, u32 pos, int in, int *join)
{
    const TxStore *t = n->tx->text;
    u16 attr, style;

    attr = tx_para_attr(t, pos) & TXP_STYLE;
    style = next_style(attr, in);
    if (style == attr)
        return GE_OK;
    if (*join)
        ed_join_next(n->v);
    *join = 1;
    return ed_change_para(n->v, pos, TXP_STYLE, style);
}

int nt_level(Notes *n, u32 pos, int in)
{
    int join = 0, rc;

    if (!nt_need_write(n))
        return GE_PERM;
    rc = change_level(n, pos, in, &join);
    doc_undo_break(n->doc);
    if (rc == GE_OK && !join)
        tui_status_msg(tui_str(STR_WR_NO_LEVEL));
    return rc;
}

/* The same for the highlighted line and all under it. */
static int branch_level(Notes *n, int in)
{
    const u16 end = branch_end(n, n->lcur);
    u16 i;
    int join = 0, rc = GE_OK;

    if (!nt_need_write(n))
        return GE_PERM;
    for (i = n->lcur; i < end && rc == GE_OK; i++)
        rc = change_level(n, tx_para_pos(n->tx->text, i), in, &join);
    doc_undo_break(n->doc);
    if (!join)
        tui_status_msg(tui_str(STR_WR_NO_LEVEL));
    nt_out_changed(n);
    return rc;
}

/* ================= commands ================= */

int nt_out_command(Notes *n, u16 cmd)
{
    int x, y, w, h, rc;
    u32 pos;

    nt_text_rect(n, &x, &y, &w, &h);
    switch (cmd) {
    case CMD_EDIT_UP:
        up_down(n, -1);
        return GE_OK;
    case CMD_EDIT_DOWN:
        up_down(n, 1);
        return GE_OK;
    case CMD_EDIT_PAGEUP:
        up_down(n, 1 - h);
        return GE_OK;
    case CMD_EDIT_PAGEDOWN:
        up_down(n, h - 1);
        return GE_OK;
    case CMD_EDIT_TOP:
        go(n, 0);
        return GE_OK;
    case CMD_EDIT_BOTTOM:
        go(n, shown(n, (u16)(n->nline - 1)));
        return GE_OK;
    case CMD_EDIT_LEFT:
        set_closed(n, 1);
        return GE_OK;
    case CMD_EDIT_RIGHT:
        set_closed(n, 0);
        return GE_OK;
    case CMD_EDIT_PARAUP:
        return move_branch(n, 0);
    case CMD_EDIT_PARADOWN:
        return move_branch(n, 1);
    case CMD_PARA_PROMOTE:
        return branch_level(n, 0);
    case CMD_PARA_DEMOTE:
        return branch_level(n, 1);
    case CMD_EDIT_UNDO:
    case CMD_EDIT_REDO:
        if (!n->write)
            return GE_NOTFOUND;
        rc = cmd == CMD_EDIT_UNDO ? ed_undo(n->v) : ed_redo(n->v);
        nt_out_changed(n);
        return rc;
    case CMD_NOTES_SELECT:
        /* Into the text, at this paragraph. */
        pos = tx_para_pos(n->tx->text, n->lcur);
        if (!nt_show(n, 1))
            return GE_CANCEL;
        nt_out_close(n);
        n->outline = 0;
        nt_focus(n, NT_EDIT);
        ed_goto(n->v, pos);
        nt_damage_note(n);
        return GE_OK;
    }
    return GE_UNSUPPORTED;
}
