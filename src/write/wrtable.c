/* wrtable.c -- tables (WR-15): dialogs, sorting, text to table and back. The
 * editor itself has the commands for rows and columns (edcell.c). */
#include "wr_int.h"
#include "gusform.h"
#include "gusres.h"
#include <string.h>

#define KEY 24                  /* characters a text is sorted by */
#define MOST 2000               /* rows that can be sorted */
#define MOST_NEW 500

static u8 op[80];

/* Line `row` of a text with several. */
static void line_of(u16 res, u16 row, char *buf, u16 size)
{
    const char *s = tui_str(res);
    u16 n;

    for (; row > 0 && *s; s++)
        row = (u16)(row - (*s == '\n'));
    for (n = 0; s[n] && s[n] != '\n' && n < size - 1; n++)
        buf[n] = s[n];
    buf[n] = 0;
}

static void failed(int rc)
{
    if (rc != GE_OK && rc != GE_CANCEL && rc != GE_PERM &&
        rc != GE_UNSUPPORTED)
        wr_error(STR_WR_T_CANNOT, "", rc);
}

/* ================= a new one ================= */

static int new_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    i32 *n = (i32 *)ctx;

    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    if (tui_dlg_get_num(d, ID_WR_T_ROWS, &n[0]) && n[0] >= 1 &&
        n[0] <= MOST_NEW && tui_dlg_get_num(d, ID_WR_T_COLS, &n[1]) &&
        n[1] >= 1 && n[1] <= TX_COLS)
        return 0;
    tui_msgbox(tui_str(STR_WR_TABLE), tui_str(STR_WR_T_SIZE), TUI_MB_OK);
    tui_dlg_focus(d, ID_WR_T_ROWS);
    return 1;
}

static i32 number(const char *s)
{
    i32 n = 0;

    for (; gus_isdigit((u8)*s) && n < 10000; s++)
        n = n * 10 + (*s - '0');
    return n;
}

/* arg "4x3": rows by columns. NULL: asks. */
static int new_table(WrWin *w, const char *arg)
{
    static i32 n[2];
    TuiDlg *d;
    const char *s, *topic;
    int id;

    if (!wr_can_edit(w))
        return GE_PERM;
    if (arg != NULL) {
        s = strchr(arg, 'x');
        n[1] = 0;
        n[0] = number(arg);
        if (s != NULL)
            n[1] = number(s + 1);
        if (n[0] < 1 || n[0] > MOST_NEW || n[1] < 1 || n[1] > TX_COLS)
            return GE_RANGE;
        return ed_table_new(w->v, (int)n[0], (int)n[1]);
    }
    d = tui_dlg_create(DLG_WR_TABLE_NEW, new_proc, n);
    if (d == NULL)
        return GE_NOMEM;
    tui_dlg_set_num(d, ID_WR_T_ROWS, 3);
    tui_dlg_set_num(d, ID_WR_T_COLS, 3);
    topic = tui_help_context("write.tables");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_free(d);
    return id == IDOK ? ed_table_new(w->v, (int)n[0], (int)n[1]) : GE_CANCEL;
}

/* ================= settings ================= */

typedef struct Set {
    const TxDoc *tx;
    TxTable t;
    u16 col;                    /* shown in the dialog */
    i32 head;
} Set;

/* "column 2  Price": with its first cell. */
static void col_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Set *k = (const Set *)ctx;
    char text[24];
    u32 from, to;

    text[0] = 0;
    if (tx_cell_pos(k->tx->text, k->t.from, row, &from, &to))
        text[tx_read(k->tx->text, from, (u8 *)text,
                     (u16)GUS_MIN(to - from, (u32)sizeof text - 1))] = 0;
    gus_fmt(buf, size, tui_str(STR_WR_T_COL), (unsigned)row + 1, text);
}

static void align_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    line_of(STR_WR_T_ALIGNS, row, buf, size);
}

static void rules_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    line_of(STR_WR_T_RULES, row, buf, size);
}

static void put_col(TuiDlg *d, const Set *k)
{
    const u16 width = k->t.width[k->col];
    char v[16];

    v[0] = 0;
    if (width != 0)
        gus_fmt(v, sizeof v, "%u.%umm", (unsigned)width / 10,
                (unsigned)width % 10);
    else if (k->t.part[k->col] > 1)
        gus_fmt(v, sizeof v, "%u*", (unsigned)k->t.part[k->col]);
    tui_dlg_set_text(d, ID_WR_T_WIDTH, v);
    tui_dlg_set_sel(d, ID_WR_T_ALIGN, k->t.align[k->col]);
}

/* Takes over the controls of the column shown; 0, telling the user, if the
 * width is none. */
static int take_col(TuiDlg *d, Set *k)
{
    char v[16];
    u16 n;
    i32 len;

    tui_dlg_get_text(d, ID_WR_T_WIDTH, v, 13);
    k->t.align[k->col] = (u8)tui_dlg_get_sel(d, ID_WR_T_ALIGN);
    n = (u16)strlen(v);
    k->t.width[k->col] = 0;
    k->t.part[k->col] = 0;
    if (n == 0)
        return 1;
    if (v[n - 1] == '*') {
        v[n - 1] = 0;
        len = 1;
        if (n == 1 || (gus_atoi(v, &len) && len >= 1 && len <= 99)) {
            k->t.part[k->col] = (u8)len;
            return 1;
        }
    } else {
        if (gus_isdigit((u8)v[n - 1]))
            gus_strlcat(v, "mm", sizeof v);
        len = tx_length(v);
        if (len >= 20 && len <= 5000) {
            k->t.width[k->col] = (u16)len;
            return 1;
        }
    }
    tui_msgbox(tui_str(STR_WR_TABLE), tui_str(STR_WR_T_WIDTH), TUI_MB_OK);
    tui_dlg_focus(d, ID_WR_T_WIDTH);
    return 0;
}

static int set_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Set *k = (Set *)ctx;

    if (msg == TUI_DM_CHANGE && id == ID_WR_T_COL &&
        tui_dlg_get_sel(d, ID_WR_T_COL) != k->col) {
        if (take_col(d, k)) {
            k->col = tui_dlg_get_sel(d, ID_WR_T_COL);
            put_col(d, k);
        } else {
            tui_dlg_set_sel(d, ID_WR_T_COL, k->col);
        }
    }
    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    if (!take_col(d, k))
        return 1;
    if (!tui_dlg_get_num(d, ID_WR_T_HEAD, &k->head) || k->head < 0 ||
        k->head > (i32)k->t.rows) {
        tui_msgbox(tui_str(STR_WR_TABLE), tui_str(STR_WR_T_HEAD), TUI_MB_OK);
        tui_dlg_focus(d, ID_WR_T_HEAD);
        return 1;
    }
    return 0;
}

/* Makes the first `head` rows header rows and the others none. */
static int set_head(WrDoc *d, u32 pos, i32 head, int *join)
{
    TxTable t;
    u32 at, end;
    u16 style;
    int rc = GE_OK;

    if (!tx_table_at(d->tx, pos, &t))
        return GE_NOTFOUND;
    for (at = t.from; at < t.to && rc == GE_OK; at = end + 1, head--) {
        end = tx_para_end(d->tx->text, at);
        style = (u16)(head > 0 ? TXS_TH : TXS_TR);
        if ((tx_attr(d->tx->text, end) & TXP_STYLE) != style)
            rc = wr_apply(d, op, tx_op_pattr(op, sizeof op, end, 1, TXP_STYLE,
                                             style), join);
    }
    return rc;
}

void wr_table_dialog(WrWin *w)
{
    Set *k;
    TuiDlg *d;
    const char *topic;
    u32 was;
    int rc = GE_NOMEM, id, join;

    if (!wr_can_edit(w))
        return;
    k = (Set *)mem_pcalloc(sizeof *k);
    d = k != NULL ? tui_dlg_create(DLG_WR_TABLE, set_proc, k) : NULL;
    if (d != NULL) {
        k->tx = w->d->tx;
        rc = GE_CANCEL;
        if (tx_table_at(k->tx, ed_pos(w->v), &k->t)) {
            if (tx_is_row(tx_para_attr(k->tx->text, ed_pos(w->v))))
                (void)tx_cell_at(k->tx->text, ed_pos(w->v), &k->col);
            k->col = (u16)GUS_MIN(k->col, k->t.cols - 1);
            tui_dlg_list(d, ID_WR_T_COL, k->t.cols, col_row, k);
            tui_dlg_list(d, ID_WR_T_ALIGN, 4, align_row, NULL);
            tui_dlg_list(d, ID_WR_T_RULES, 4, rules_row, NULL);
            tui_dlg_set_sel(d, ID_WR_T_COL, k->col);
            tui_dlg_set_sel(d, ID_WR_T_RULES, k->t.rules);
            tui_dlg_set_num(d, ID_WR_T_HEAD, k->t.head);
            put_col(d, k);
            topic = tui_help_context("write.tables");
            id = tui_dlg_run(d);
            tui_help_context(topic);
            if (id == IDOK) {
                k->t.rules = (u8)tui_dlg_get_sel(d, ID_WR_T_RULES);
                was = w->d->changes;
                rc = ed_table_set(w->v, &k->t);
                join = w->d->changes != was;
                if (rc == GE_OK)
                    rc = set_head(w->d, ed_pos(w->v), k->head, &join);
                doc_undo_break(w->d->doc);
            }
        }
    }
    tui_dlg_free(d);
    mem_pfree(k);
    failed(rc);
}

/* ================= sorting ================= */

typedef struct Row {
    u32 pos;
    u16 len;                    /* with its mark */
    u8 kind;                    /* 0 a number, 1 a text, 2 empty */
    u8 pad;
    union {
        FmNum n;
        char s[KEY];
    } u;
} Row;

static void read_key(const TxStore *t, Row *r, u16 col)
{
    char text[60], *s = text;
    const char *fmt;
    FmHost h;                   /* only its dates are looked at */
    FmVal v;
    u32 from, to;

    r->kind = 2;
    if (!tx_cell_pos(t, r->pos, col, &from, &to))
        return;
    text[tx_read(t, from, (u8 *)text,
                 (u16)GUS_MIN(to - from, (u32)sizeof text - 1))] = 0;
    while (*s == ' ')
        s++;
    if (*s == 0)
        return;
    r->kind = 1;
    memset(&h, 0, sizeof h);
    if (!wr_without_math && fm_entry(&h, s, &v, &fmt) == FM_ENT_VALUE) {
        r->kind = 0;
        fm_val_num(&v, &r->u.n);
    } else {
        gus_strlcpy(r->u.s, s, KEY);
    }
}

/* < 0: a goes first. Empty cells are always last. */
static int compare(const Row *a, const Row *b, int down)
{
    int c;

    if (a->kind == 2 || b->kind == 2)
        c = (a->kind == 2) - (b->kind == 2);
    else {
        c = a->kind != b->kind ? (int)a->kind - (int)b->kind
            : a->kind == 0 ? fm_cmp(&a->u.n, &b->u.n)
                           : gus_stricmp(a->u.s, b->u.s);
        if (down)
            c = -c;
    }
    return c;
}

static void get_row(MemH h, u16 i, Row *r)
{
    *r = ((const Row *)mem_lock(h))[i];
    mem_unlock(h);
}

static void put_row(MemH h, u16 i, const Row *r)
{
    ((Row *)mem_lock(h))[i] = *r;
    mem_unlock(h);
}

/* Copies the rows in their new order in front of the old ones, which go then:
 * one undo step. */
static int move_rows(WrDoc *d, MemH h, u16 n, u32 from, u32 to)
{
    Row r;
    u32 put = 0;
    u16 i;
    int join = 0, rc = GE_OK;

    for (i = 0; i < n && rc == GE_OK; i++) {
        get_row(h, i, &r);
        rc = wr_copy_paras(d, from + put, r.pos + put, r.pos + put + r.len,
                           &join);
        if (rc == GE_OK)
            rc = wr_take_comments(d, r.pos + put + r.len,
                                  r.pos + put + 2 * (u32)r.len,
                                  (i32)from - (i32)r.pos - (i32)r.len, &join);
        put += r.len;
    }
    if (rc == GE_OK)
        rc = wr_remove_paras(d, from + put, to + put, TXS_TR, &join);
    doc_undo_break(d->doc);
    return rc;
}

static int sort_rows(WrWin *w, const TxTable *t, u16 col, int down)
{
    WrDoc *d = w->d;
    const TxStore *s = d->tx->text;
    const u16 n = (u16)(t->rows - t->head);
    Row r, x;
    u32 at = t->from, first;
    u16 i, k, gap;
    MemH h;
    int moved = 0, rc;

    if (n < 2)
        return GE_OK;
    if (n > MOST || (u32)n * sizeof r > MEM_BLOCK_MAX ||
        (h = mem_alloc((u16)(n * sizeof r))) == 0) {
        tui_msgbox(tui_str(STR_WR_T_SORT), tui_str(STR_WR_T_LONG), TUI_MB_OK);
        return GE_TOOBIG;
    }
    for (i = 0; i < t->head; i++)
        at = tx_para_end(s, at) + 1;
    first = at;
    for (i = 0; i < n; i++) {
        memset(&r, 0, sizeof r);
        r.pos = at;
        at = tx_para_end(s, at) + 1;
        if (at - r.pos > 0xFFFFUL) {
            mem_free(h);
            return GE_TOOBIG;
        }
        r.len = (u16)(at - r.pos);
        read_key(s, &r, col);
        put_row(h, i, &r);
    }
    for (gap = (u16)(n / 2); gap > 0; gap /= 2)
        for (i = gap; i < n; i++) {
            get_row(h, i, &r);
            for (k = i; k >= gap; k = (u16)(k - gap)) {
                int c;

                get_row(h, (u16)(k - gap), &x);
                c = compare(&x, &r, down);
                /* Equal ones stay in their order. */
                if (c < 0 || (c == 0 && x.pos < r.pos))
                    break;
                put_row(h, k, &x);
                moved = 1;
            }
            put_row(h, k, &r);
        }
    rc = moved ? move_rows(d, h, n, first, t->to) : GE_OK;
    mem_free(h);
    if (rc == GE_OK) {
        ed_goto(w->v, first);
        tui_status_msgf(tui_str(STR_WR_T_SORTED), (unsigned)n);
    }
    return rc;
}

/* 1 if rows can be moved: suggestions in them would be left behind. */
static int can_move(WrWin *w)
{
    if (!wr_can_edit(w))
        return 0;
    if (tx_sug_count(w->d->tx) == 0 && !ed_suggesting(w->v))
        return 1;
    tui_status_msg(tui_str(STR_NT_SUG_MOVE));
    return 0;
}

static int sort_dialog(WrWin *w)
{
    Set *k;
    TuiDlg *d;
    const char *topic;
    int rc = GE_NOMEM, id;

    if (!can_move(w))
        return GE_PERM;
    k = (Set *)mem_pcalloc(sizeof *k);
    d = k != NULL ? tui_dlg_create(DLG_WR_TABLE_SORT, NULL, NULL) : NULL;
    if (d != NULL) {
        k->tx = w->d->tx;
        rc = GE_NOTFOUND;
        if (tx_table_at(k->tx, ed_pos(w->v), &k->t)) {
            (void)tx_cell_at(k->tx->text, ed_pos(w->v), &k->col);
            tui_dlg_list(d, ID_WR_T_COL, k->t.cols, col_row, k);
            tui_dlg_set_sel(d, ID_WR_T_COL,
                            (u16)GUS_MIN(k->col, k->t.cols - 1));
            topic = tui_help_context("write.tables");
            id = tui_dlg_run(d);
            tui_help_context(topic);
            rc = id != IDOK ? GE_CANCEL
                 : sort_rows(w, &k->t, tui_dlg_get_sel(d, ID_WR_T_COL),
                             tui_dlg_get_check(d, ID_WR_T_DOWN));
        }
    }
    tui_dlg_free(d);
    mem_pfree(k);
    return rc;
}

/* ================= text and tables ================= */

/* Puts TABs in place of the commas of a paragraph and takes the quotes off
 * ("a ""b"", c"). Returns by how much it is shorter, or an error below 0. */
static i32 split_commas(WrDoc *d, u32 pos, int *join)
{
    const TxStore *t = d->tx->text;
    i32 gone = 0;
    int quoted = 0, begin = 1, c, rc = GE_OK;
    u16 n;

    while ((c = tx_char(t, pos)) != '\n' && rc == GE_OK) {
        n = 0;
        if (c == '"' && quoted && tx_char(t, pos + 1) == '"') {
            pos++;                      /* two are one */
            n = 1;
        } else if (c == '"' && (quoted || begin)) {
            quoted = !quoted;
            n = 1;
        }
        if (n > 0) {
            rc = wr_apply(d, op, tx_op_delete(op, sizeof op, pos, 1), join);
            gone++;
            begin = 0;
            continue;
        }
        begin = 0;
        if (c == ',' && !quoted) {
            n = tx_op_insert(op, sizeof op, pos, (const u8 *)"\t", 1, 0);
            n = tx_op_add_delete(op, n, sizeof op, 1);
            rc = wr_apply(d, op, n, join);
            begin = 1;
        } else if (c == '\t' && quoted) {
            quoted = 0;
        }
        pos++;
    }
    return rc != GE_OK ? (i32)rc : gone;
}

static int from_text(WrWin *w)
{
    WrDoc *d = w->d;
    const TxStore *t = d->tx->text;
    u32 a, b, pos, end;
    i32 gone;
    int join = 0, tabs = 0, rc = GE_OK;

    if (!can_move(w))
        return GE_PERM;
    if (!ed_get_selection(w->v, &a, &b)) {
        tui_status_msg(tui_str(STR_WR_T_NOTEXT));
        return GE_NOTFOUND;
    }
    a = tx_para_start(t, a);
    if (b > a && tx_char(t, b - 1) == '\n')
        b--;
    b = tx_para_end(t, b);
    for (pos = a; pos <= b; pos = tx_para_end(t, pos) + 1) {
        if (tx_is_row(tx_para_attr(t, pos)) ||
            wr_object(d->tx, tx_para_attr(t, pos)) != WO_NONE) {
            tui_status_msg(tui_str(STR_ED_NOT_HERE));
            return GE_UNSUPPORTED;
        }
        tabs |= tx_char(t, tx_cell_end(t, pos)) == '\t';
    }
    for (pos = a; pos <= b && rc == GE_OK; pos = end + 1) {
        if (!tabs) {
            gone = split_commas(d, pos, &join);
            if (gone < 0) {
                rc = (int)gone;
                break;
            }
            b -= (u32)gone;
        }
        end = tx_para_end(t, pos);
        rc = wr_apply(d, op, tx_op_pattr(op, sizeof op, end, 1, TXP_MASK,
                                         TXS_TR), &join);
    }
    /* Behind a table there is always a paragraph to go on in. */
    if (rc == GE_OK && b + 1 >= tx_len(t)) {
        rc = wr_apply(d, op, tx_op_insert(op, sizeof op, b, (const u8 *)"\n",
                                          1, TXS_TR), &join);
        if (rc == GE_OK)
            rc = wr_apply(d, op, tx_op_pattr(op, sizeof op, b + 1, 1, TXP_MASK,
                                             TXS_P), &join);
    }
    doc_undo_break(d->doc);
    ed_goto(w->v, a);
    return rc;
}

static int to_text(WrWin *w)
{
    WrDoc *d = w->d;
    TxTable t;
    u32 to, n;
    int join = 0, rc = GE_OK;

    if (!can_move(w))
        return GE_PERM;
    if (!tx_table_at(d->tx, ed_pos(w->v), &t))
        return GE_NOTFOUND;
    for (to = t.to; to > t.from && rc == GE_OK; ) {
        n = GUS_MIN(to - t.from, TX_OP_SPAN);
        to -= n;
        rc = wr_apply(d, op, tx_op_pattr(op, sizeof op, to, (u16)n, TXP_STYLE,
                                         TXS_P), &join);
    }
    if (rc == GE_OK && t.def < t.from)
        rc = wr_remove_paras(d, t.def, t.from, TXS_P, &join);
    doc_undo_break(d->doc);
    return rc;
}

int wr_table_command(WrWin *w, u16 cmd, const TuiArg *arg)
{
    int rc;

    switch (cmd) {
    case CMD_INSERT_TABLE:
        rc = new_table(w, arg->str);
        break;
    case CMD_TABLE_SETUP:
        wr_table_dialog(w);
        return GE_OK;
    case CMD_TABLE_SORT:
        rc = sort_dialog(w);
        break;
    case CMD_TABLE_FROMTEXT:
        rc = from_text(w);
        break;
    case CMD_TABLE_TOTEXT:
        rc = to_text(w);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    failed(rc);
    return rc == GE_UNSUPPORTED ? GE_CANCEL : rc;
}
