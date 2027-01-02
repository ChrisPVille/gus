/* edcell.c -- tables under the hands of the user (WR-15): from cell to cell,
 * what may be deleted, rows and columns. In suggest mode rows and what is in
 * cells are suggested; columns cannot be changed there. */
#include "ed_int.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

#define DEF_MAX 256
#define ROW_CELLS 60            /* most cells of a new row */

static u8 kind_at(EdView *v, u32 pos)
{
    return ed_tall(v, tx_para_attr(v->t, pos));
}

/* ================= the cursor ================= */

/* Within an object there is one place, its beginning. */
u32 ed_snap(EdView *v, u32 pos, int on)
{
    u32 start;
    const u8 kind = kind_at(v, pos);

    if (kind != ED_OBJECT && kind != ED_DEF)
        return tx_tag_edge(v->t, pos, on);
    start = tx_para_start(v->t, pos);
    if (on && pos > start && tx_para_end(v->t, pos) < ed_last(v))
        return tx_para_end(v->t, pos) + 1;
    return start;
}

/* A formula shows its text while the cursor is in it, else its value. */
static void value_shows(EdView *v, u32 pos, u32 other)
{
    u32 from, to;

    if (!ed_cell(v, pos, &from, &to) || (other >= from && other <= to) ||
        tx_char(v->t, from) != '=')
        return;
    (void)ed_tall_change(v, pos, pos, 0);
}

void ed_cell_moved(EdView *v, u32 was)
{
    if (v->hooks.cell == NULL || v->row == NULL || v->stale)
        return;
    value_shows(v, GUS_MIN(was, ed_last(v)), v->cur);
    value_shows(v, v->cur, was);
}

/* Tab where there is no table. In front of a list item it is Lower Level, as
 * Shift+Tab is Raise Level: both are the host's. */
static int tab(EdView *v)
{
    const u16 style = tx_para_attr(v->t, v->cur) & TXP_STYLE;
    int rc = GE_UNSUPPORTED;

    if (style >= TXS_LI && style <= TXS_OL3 && v->cur == v->anchor &&
        v->cur == tx_para_start(v->t, v->cur))
        rc = tui_cmd(CMD_PARA_DEMOTE, NULL);
    return rc == GE_UNSUPPORTED ? ed_type(v, '\t') : rc;
}

/* Tab and Shift+Tab: the next cell, its text selected; behind the last one a
 * new row. */
int ed_tab_cell(EdView *v, int on)
{
    u32 from, to, row;

    if (!ed_cell(v, v->cur, &from, &to))
        return on ? tab(v) : GE_UNSUPPORTED;
    if (on) {
        if (tx_char(v->t, to) == '\n') {
            row = to + 1;
            if (row >= tx_len(v->t) || kind_at(v, row) != ED_ROW)
                return ed_table_command(v, CMD_TABLE_BELOW);
        }
        from = to + 1;
    } else {
        if (from == 0 || kind_at(v, from - 1) != ED_ROW)
            return GE_OK;
        from--;
    }
    (void)ed_cell(v, from, &from, &to);
    ed_select(v, from, to);
    return GE_OK;
}

/* ================= deleting ================= */

/* Empties the cells of a row from .. to-1. */
static int clear(EdView *v, u32 from, u32 to)
{
    u16 col;
    u32 s;
    int rc = GE_OK;

    if (kind_at(v, from) != ED_ROW)
        return GE_OK;
    while (to > from && rc == GE_OK) {
        s = GUS_MAX(from, tx_cell_at(v->t, to, &col));
        if (s < to)
            rc = ed_remove_plain(v, s, to);
        if (s <= from)
            break;
        to = s - 1;
    }
    return rc;
}

/* Removes characters so that no row loses or gets cells and no object a part of
 * its text: of a row that is not selected as a whole only the texts of the
 * cells go, and nothing is joined with it. */
int ed_remove_range(EdView *v, u32 from, u32 to)
{
    u32 sa, ea, sb, at = from;
    u8 a, b;
    int rc = GE_OK;

    to = GUS_MIN(to, ed_last(v));
    if (from >= to)
        return GE_OK;
    a = kind_at(v, from);
    b = kind_at(v, to);
    if (a == 0 && b == 0)
        return ed_remove_plain(v, from, to);
    sa = tx_para_start(v->t, from);
    ea = tx_para_end(v->t, from);
    sb = tx_para_start(v->t, to);
    if (sa == sb) {
        rc = clear(v, from, to);
    } else {
        if (b != 0 && to > sb) {
            rc = clear(v, sb, to);
            to = sb;
        }
        if (a != 0 && from > sa) {
            if (rc == GE_OK && ea + 1 < to)
                rc = ed_remove_plain(v, ea + 1, to);
            if (rc == GE_OK)
                rc = clear(v, from, ea);
        } else if (a == 0 && b != 0 && from > sa) {
            if (rc == GE_OK && ea + 1 < to)
                rc = ed_remove_plain(v, ea + 1, to);
            if (rc == GE_OK && from < ea)
                rc = ed_remove_plain(v, from, ea);
        } else if (rc == GE_OK) {
            rc = ed_remove_plain(v, from, to);
        }
    }
    if (!v->suggest) {
        ed_put_at(v, GUS_MIN(at, ed_last(v)));
    }
    return rc;
}

/* Takes out the paragraph that starts at `start`; the last one of the text
 * becomes an empty one of style p. */
int ed_remove_para(EdView *v, u32 start)
{
    const u32 end = tx_para_end(v->t, start);
    int rc;

    if (end < ed_last(v))
        return ed_remove_plain(v, start, end + 1);
    rc = start < end ? ed_remove_plain(v, start, end) : GE_OK;
    if (rc == GE_OK)
        rc = ed_set_mark(v, start, TXS_P);
    return rc;
}

/* 1 if no cell of the row has text. */
static int row_empty(const EdView *v, u32 start, u32 end)
{
    for (; start < end; start++)
        if (tx_char(v->t, start) != '\t')
            return 0;
    return 1;
}

/* Backspace and Delete at the edges of cells, rows and objects. Returns 1 if
 * that is all there is to do, 2 if the paragraph at *para is to go. */
int ed_delete_edge(EdView *v, int back, u32 *para)
{
    const u32 cur = v->cur, start = tx_para_start(v->t, cur);
    const u32 end = tx_para_end(v->t, cur);
    const u8 kind = kind_at(v, cur);
    u8 other;

    *para = start;
    if (kind == ED_OBJECT || kind == ED_DEF)
        return kind == ED_DEF && end < ed_last(v) &&
               kind_at(v, end + 1) == ED_ROW ? 1 : 2;
    if (back ? cur > start && (kind == 0 || tx_char(v->t, cur - 1) != '\t')
        : cur < end && (kind == 0 || tx_char(v->t, cur) != '\t'))
        return 0;
    if (back && cur > start) {
        ed_move(v, cur - 1, 0);     /* the end of the cell before */
        return 1;
    }
    if (back ? cur == 0 : cur >= ed_last(v))
        return kind == ED_ROW && row_empty(v, start, end) ? 2 : 1;
    other = back ? kind_at(v, start - 1)
                 : cur == end ? kind_at(v, end + 1) : kind;
    if (kind == 0 && other == 0)
        return 0;
    if (kind == ED_ROW ? back && row_empty(v, start, end) : start == end)
        return 2;
    if (back)
        ed_move(v, ed_snap(v, cur - 1, 0), 0);
    return 1;
}

/* ================= rows and columns ================= */

/* Puts a paragraph in at the start `at` of another one, or behind the last one
 * (at = length of the text): text of n characters and a mark. */
int ed_put_para(EdView *v, u32 at, const u8 *text, u16 n, u16 pattr)
{
    static const u8 mark[1] = { '\n' };
    const u16 attr = v->suggest ? TXA_SUG_INS : 0;
    const int last = at >= tx_len(v->t);
    u16 len, m = pattr;
    int rc;

    if (last) {
        at--;
        m = tx_attr(v->t, at) & TXP_MASK;
    }
    if (v->suggest)
        m |= TXP_SUG_INS;
    if (last || n == 0)
        len = tx_op_insert(ed_op, ED_OP_BUF, at, mark, 1, m);
    else
        len = tx_op_insert(ed_op, ED_OP_BUF, at, text, n, attr);
    if (n > 0 && len > 0)
        len = last ? tx_op_add_insert(ed_op, len, ED_OP_BUF, text, n, attr)
                   : tx_op_add_insert(ed_op, len, ED_OP_BUF, mark, 1, m);
    if (v->suggest && len > 0) {
        len = ed_sug_claim(v, ed_op, len, ED_OP_BUF, at, (u16)(n + 1));
        if (len == 0)
            return GE_CANCEL;
    }
    rc = ed_apply(v, len, at + last);
    return rc != GE_OK || !last ? rc : ed_set_mark(v, ed_last(v), pattr);
}

static int add_row(EdView *v, int below)
{
    const u32 start = tx_para_start(v->t, v->cur);
    const u32 end = tx_para_end(v->t, v->cur);
    u16 pattr = tx_attr(v->t, end) & TXP_MASK, n;
    u8 tabs[ROW_CELLS];

    n = (u16)GUS_MIN(tx_row_cells(v->t, start) - 1, ROW_CELLS);
    memset(tabs, '\t', sizeof tabs);
    if (below && (pattr & TXP_STYLE) == TXS_TH)
        pattr = TXS_TR;
    return ed_put_para(v, below ? end + 1 : start, tabs, n,
                       (u16)(pattr & ~TXP_BREAK));
}

static int del_rows(EdView *v)
{
    TxTable t;
    u32 from, to;

    (void)ed_get_selection(v, &from, &to);
    if (!tx_table_at(v->tx, from, &t))
        return GE_NOTFOUND;
    from = tx_para_start(v->t, from);
    to = GUS_MIN(tx_para_end(v->t, to) + 1, t.to);
    if (from == t.from && to == t.to)
        from = t.def;
    if (to > ed_last(v)) {
        /* The last mark of the text cannot go. */
        if (tx_para_start(v->t, to - 1) > from)
            (void)ed_remove_plain(v, from, tx_para_start(v->t, to - 1));
        return ed_remove_para(v, from);
    }
    return ed_remove_plain(v, from, to);
}

/* Gives the paragraph that starts at pos, of a table or an object, another
 * text of k characters. */
static int put_text(EdView *v, u32 pos, const char *s, u16 k, u32 target)
{
    u32 n = tx_para_end(v->t, pos) - pos;
    u16 len = 0;
    int rc = GE_OK;

    while (n > TX_OP_SPAN && rc == GE_OK) {
        n -= TX_OP_SPAN;
        rc = ed_apply(v, tx_op_delete(ed_op, ED_OP_BUF, pos + n, TX_OP_SPAN),
                      pos);
    }
    if (rc != GE_OK || (n == 0 && k == 0))
        return rc;
    if (pos > 0)
        len = tx_op_add_retain(ed_op, len, ED_OP_BUF, pos);
    if (n > 0)
        len = tx_op_add_delete(ed_op, len, ED_OP_BUF, n);
    if (k > 0)
        len = tx_op_add_insert(ed_op, len, ED_OP_BUF, (const u8 *)s, k, 0);
    return ed_apply(v, len, target);
}

/* Gives a table the settings of t, whose def and from are its own. */
static int table_store(EdView *v, const TxTable *t)
{
    char def[DEF_MAX], old[DEF_MAX];
    const int has = t->def < t->from;
    const u32 cur = v->cur;
    const u16 n = (u16)(has ? tx_def_text(v->tx, t->def, def, sizeof def) : 0);
    int id, rc;
    u16 k;

    def[n] = 0;
    strcpy(old, def);
    tx_table_format(t, def, sizeof def);
    k = (u16)strlen(def);
    if (strcmp(old, def) == 0)
        return GE_OK;
    if (!has) {
        id = tx_style_id(v->tx, "table", 1);
        if (id < 0)
            return id;
        rc = ed_put_para(v, t->from, (const u8 *)def, k, (u16)id);
        ed_tab_drop(v);
        ed_put_at(v, cur + k + 1);
        return rc;
    }
    rc = put_text(v, t->def, def, k, cur + k - n);
    ed_tab_drop(v);
    return rc;
}

/* 1, telling the user, in suggest mode: some changes of a table are nothing
 * that could be taken back in part. */
static int no_suggest(EdView *v)
{
    if (!v->suggest)
        return 0;
    tui_status_msg(tui_str(STR_ED_NO_SUGGEST));
    return 1;
}

int ed_put_object(EdView *v, const char *style, const char *text)
{
    const int id = tx_style_id(v->tx, style, 1);
    u32 at;
    int rc, last, empty;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (id < 0)
        return id;
    ed_begin(v);
    v->cur = v->anchor = GUS_MAX(v->cur, v->anchor);
    at = tx_para_start(v->t, v->cur);
    empty = at == tx_para_end(v->t, v->cur);
    if (kind_at(v, v->cur) == ED_ROW) {
        TxTable t;

        if (tx_table_at(v->tx, v->cur, &t))
            at = t.to;                  /* behind the table */
    } else if (!empty && v->cur > at) {
        at = tx_para_end(v->t, v->cur) + 1;
    }
    last = at >= tx_len(v->t);
    rc = ed_put_para(v, at, (const u8 *)text, (u16)strlen(text), (u16)id);
    /* Text can go on behind it. */
    if (rc == GE_OK && last)
        rc = ed_put_para(v, tx_len(v->t), NULL, 0, TXS_P);
    if (rc == GE_OK)
        ed_put_at(v, tx_para_end(v->t, at) + 1);
    return ed_finish(v, rc);
}

int ed_set_object(EdView *v, u32 pos, const char *text)
{
    u32 i;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (no_suggest(v))
        return GE_UNSUPPORTED;
    pos = tx_para_start(v->t, pos);
    for (i = 0; text[i] && text[i] == (char)tx_char(v->t, pos + i); i++)
        ;
    if (text[i] == 0 && pos + i == tx_para_end(v->t, pos))
        return GE_OK;                   /* nothing to undo */
    ed_begin(v);
    return ed_finish(v, put_text(v, pos, text, (u16)strlen(text), pos));
}

int ed_table_set(EdView *v, const TxTable *t)
{
    if (!ed_can_edit(v))
        return GE_PERM;
    if (no_suggest(v))
        return GE_UNSUPPORTED;
    ed_begin(v);
    return ed_finish(v, table_store(v, t));
}

/* Settings of the columns from col on move by one: a column came (d = 1) or
 * went (-1). */
static void shift_cols(TxTable *t, int col, int d)
{
    int i;

    if (d > 0)
        for (i = TX_COLS - 1; i > col; i--) {
            t->width[i] = t->width[i - 1];
            t->part[i] = t->part[i - 1];
            t->align[i] = t->align[i - 1];
        }
    else
        for (i = col; i < TX_COLS - 1; i++) {
            t->width[i] = t->width[i + 1];
            t->part[i] = t->part[i + 1];
            t->align[i] = t->align[i + 1];
        }
    if (d > 0 && col < TX_COLS) {
        t->width[col] = 0;
        t->part[col] = t->align[col] = 0;
    }
    t->cols = (u8)(t->cols + d);
}

/* Puts in a column in front of number col, or takes it out: from the last row
 * to the first. */
static int change_col(EdView *v, TxTable *t, int col, int add)
{
    u32 at, from, to;
    int rc = GE_OK, has, row = 0;

    for (at = t->from; (at = tx_para_end(v->t, at) + 1) <= v->cur; row++)
        ;
    at = t->to;
    while (at > t->from && rc == GE_OK) {
        at = tx_para_start(v->t, at - 1);
        has = tx_cell_pos(v->t, at, (u16)col, &from, &to);
        if (add) {
            if (!has && tx_row_cells(v->t, at) != (u16)col)
                continue;
            rc = ed_apply(v, tx_op_insert(ed_op, ED_OP_BUF, has ? from : to,
                                          (const u8 *)"\t", 1, 0),
                          has ? from : to + 1);
        } else if (has) {
            if (col > 0)
                from--;
            else if (tx_char(v->t, to) == '\t')
                to++;
            while (from < to && rc == GE_OK) {
                const u32 n = GUS_MIN(to - from, TX_OP_SPAN);

                to -= n;
                rc = ed_apply(v, tx_op_delete(ed_op, ED_OP_BUF, to, n), to);
            }
        }
    }
    ed_tab_drop(v);
    if (rc != GE_OK)
        return rc;
    for (at = t->from; row > 0; row--)
        at = tx_para_end(v->t, at) + 1;
    if (!tx_cell_pos(v->t, at, (u16)col, &from, &to) && col > 0)
        (void)tx_cell_pos(v->t, at, (u16)(col - 1), &from, &to);
    ed_put_at(v, from);
    if (t->def < t->from) {
        shift_cols(t, col, add ? 1 : -1);
        rc = table_store(v, t);
    }
    return rc;
}

/* The rows down to that of the cursor become header rows, or this one and those
 * below it no longer. */
static int set_header(EdView *v, const TxTable *t)
{
    const u32 end = tx_para_end(v->t, v->cur), cur = v->cur;
    const int off = (tx_attr(v->t, end) & TXP_STYLE) == TXS_TH;
    const u32 from = off ? tx_para_start(v->t, cur) : t->from;
    u32 to = off ? t->to : end + 1, n;
    int rc = GE_OK;

    while (to > from && rc == GE_OK) {
        n = GUS_MIN(to - from, TX_OP_SPAN);
        to -= n;
        rc = ed_apply(v, tx_op_pattr(ed_op, ED_OP_BUF, to, n, TXP_STYLE,
                                     (u16)(off ? TXS_TR : TXS_TH)), cur);
    }
    return rc;
}

int ed_table_new(EdView *v, int rows, int cols)
{
    u8 tabs[TX_COLS];
    u16 pattr;
    u32 at, first;
    int i, rc;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (kind_at(v, v->cur) != 0) {
        tui_status_msg(tui_str(STR_ED_NOT_HERE));
        return GE_UNSUPPORTED;
    }
    cols = GUS_MAX(1, GUS_MIN(cols, TX_COLS));
    rc = ed_step(v);
    pattr = tx_para_attr(v->t, v->cur) & TXP_MASK;
    /* Behind the paragraph, or in the place of an empty one. */
    at = tx_para_end(v->t, v->cur);
    if (rc == GE_OK && at == ed_last(v))
        rc = ed_put_para(v, at + 1, NULL, 0, (u16)(pattr & TXP_STYLE &&
                         at == tx_para_start(v->t, at) ? pattr : TXS_P));
    first = at == tx_para_start(v->t, at) ? at : at + 1;
    memset(tabs, '\t', sizeof tabs);
    for (i = rows; i > 0 && rc == GE_OK; i--)
        rc = ed_put_para(v, first, tabs, (u16)(cols - 1),
                         (u16)(i == 1 && rows > 1 ? TXS_TH : TXS_TR));
    if (rc == GE_OK && first == at)
        rc = ed_remove_plain(v, first + (u32)rows * (u32)cols,
                             first + (u32)rows * (u32)cols + 1);
    ed_put_at(v, first);
    return ed_finish(v, rc);
}

/* Enter: a cell holds one paragraph, so it goes to the cell below, its text
 * selected; from the last row to the first cell of a new one; and in an empty
 * last row the table ends. */
int ed_row_enter(EdView *v)
{
    const u32 start = tx_para_start(v->t, v->cur);
    const u32 end = tx_para_end(v->t, v->cur);
    const int last = end >= ed_last(v) || kind_at(v, end + 1) != ED_ROW;
    u32 from, to;
    u16 col;

    if (!last) {
        (void)tx_cell_at(v->t, v->cur, &col);
        while (!tx_cell_pos(v->t, end + 1, col, &from, &to) && col > 0)
            col--;                      /* a shorter row */
        ed_finish(v, GE_OK);
        ed_select(v, from, to);
        return GE_OK;
    }
    if (last && start > 0 && kind_at(v, start - 1) == ED_ROW &&
        row_empty(v, start, end)) {
        int rc = start < end ? ed_remove_plain(v, start, end) : GE_OK;

        if (rc == GE_OK)
            rc = ed_set_mark(v, start, TXS_P);
        return ed_finish(v, rc);
    }
    return ed_finish(v, add_row(v, 1));
}

/* Sets the alignment of the columns the selection touches, 0 .. 3. */
static int align_cols(EdView *v, TxTable *t, int align)
{
    u16 a, b;
    u32 from, to;

    (void)ed_get_selection(v, &from, &to);
    (void)tx_cell_at(v->t, from, &a);
    (void)tx_cell_at(v->t, to, &b);
    if (tx_para_start(v->t, from) != tx_para_start(v->t, to)) {
        a = 0;                  /* whole rows */
        b = (u16)(t->cols - 1);
    }
    for (; a <= b && a < TX_COLS; a++)
        t->align[a] = (u8)align;
    return table_store(v, t);
}

int ed_table_command(EdView *v, u16 cmd)
{
    TxTable t;
    u16 col;
    int rc = GE_OK;

    if (cmd == CMD_PARA_ABOVE) {
        if (!ed_can_edit(v))
            return GE_PERM;
        ed_begin(v);
        return ed_finish(v, ed_put_para(v, tx_table_at(v->tx, v->cur, &t)
                                        ? t.def : tx_para_start(v->t, v->cur),
                                        NULL, 0, TXS_P));
    }
    if (kind_at(v, v->cur) != ED_ROW)
        return GE_UNSUPPORTED;
    if (!ed_can_edit(v))
        return GE_PERM;
    if (!tx_table_at(v->tx, v->cur, &t))
        return GE_UNSUPPORTED;
    if (cmd != CMD_TABLE_ABOVE && cmd != CMD_TABLE_BELOW &&
        cmd != CMD_TABLE_DELROW && cmd != CMD_TABLE_DELETE && no_suggest(v))
        return GE_UNSUPPORTED;
    (void)tx_cell_at(v->t, v->cur, &col);
    ed_begin(v);
    v->tattr_ok = 0;
    switch (cmd) {
    case CMD_TABLE_ABOVE:
    case CMD_TABLE_BELOW:
        rc = add_row(v, cmd == CMD_TABLE_BELOW);
        break;
    case CMD_TABLE_DELROW:
        rc = del_rows(v);
        break;
    case CMD_TABLE_LEFT:
    case CMD_TABLE_RIGHT:
        if (t.cols >= TX_COLS) {
            tui_status_msg(tui_str(STR_ED_COLS));
            return GE_TOOBIG;
        }
        rc = change_col(v, &t, col + (cmd == CMD_TABLE_RIGHT), 1);
        break;
    case CMD_TABLE_DELCOL:
        if (t.cols > 1) {
            rc = change_col(v, &t, (int)col, 0);
            break;
        }
        /* fallthrough */
    case CMD_TABLE_DELETE:
        if (t.to > ed_last(v)) {
            t.to = tx_para_start(v->t, t.to - 1);
            if (t.to > t.def)
                rc = ed_remove_plain(v, t.def, t.to);
            if (rc == GE_OK)
                rc = ed_remove_para(v, t.def);
        } else {
            rc = ed_remove_plain(v, t.def, t.to);
        }
        break;
    case CMD_TABLE_HEADER:
        rc = set_header(v, &t);
        break;
    case CMD_PARA_ALIGN:
        rc = align_cols(v, &t, 0);
        break;
    case CMD_PARA_LEFT:
        rc = align_cols(v, &t, 1);
        break;
    case CMD_PARA_CENTER:
        rc = align_cols(v, &t, 2);
        break;
    case CMD_PARA_RIGHT:
        rc = align_cols(v, &t, 3);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    return ed_finish(v, rc);
}

/* ================= putting in ================= */

/* What is put in fills cells: a TAB goes on to the next one, a paragraph mark
 * to the row below, which is made if there is none. The cells the text comes
 * to lose what they had. Called with nothing waiting in the operation. */
void ed_ins_cell(EdIns *in, u8 ch)
{
    EdView *v = in->v;
    u32 from, to;

    if (ch == '\n') {
        to = tx_para_end(v->t, in->pos);
        if (to >= ed_last(v) || kind_at(v, to + 1) != ED_ROW) {
            ed_put_at(v, in->pos);
            in->rc = add_row(v, 1);
        }
        if (in->rc != GE_OK)
            return;
        (void)tx_cell_pos(v->t, to + 1, in->col, &from, &to);
    } else {
        to = tx_cell_end(v->t, in->pos);
        if (tx_char(v->t, to) != '\t') {
            in->cells = 0;      /* no more cells: the rest goes in here */
            ed_ins_add(in, (const u8 *)" ", 1, 0);
            in->cells = 1;
            return;
        }
        from = to + 1;
        to = tx_cell_end(v->t, from);
    }
    if (from < to)
        in->rc = ed_remove_plain(v, from, to);
    in->pos = from;
    ed_put_at(v, from);
}
