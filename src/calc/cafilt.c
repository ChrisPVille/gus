/* cafilt.c -- the dialogs and commands for filters, subtotals, groups and
 * conditional formats. The work is done in cahide.c and catest.c. */
#include "ca_ui.h"
#include "ca_rule.h"
#include "ca_chart.h"
#include "gusres.h"

/* ================= filters ================= */

static void begin(u16 what)
{
    tui_progress_begin(tui_str(what), tui_str(STR_CA_WORKING));
    ca_say = tui_progress_update;
}

static int finish(CaWin *w, CaEdit *e)
{
    int rc;

    ca_say = NULL;
    tui_progress_end();
    rc = ca_end(e);
    if (rc == GE_CANCEL) {
        doc_undo_break(w->d->doc);
        tui_status_msg(tui_str(STR_CA_CANCELLED));
        return rc;
    }
    return ca_changed_rc(w, rc);
}

/* How many rows of the list are left. */
static void say_rows(CaWin *w)
{
    FmRange r;

    if (ca_filter_get(w->d->b, w->sheet, &r) && r.r1 > r.r0)
        tui_status_msgf(tui_str(STR_CA_FILTERED),
                        (unsigned)ca_rows_shown(ca_sheet(w->d->b, w->sheet),
                                                (u16)(r.r0 + 1), r.r1),
                        (unsigned)(r.r1 - r.r0));
}

static int col_filled(CaWin *w, const FmRange *in, u16 col)
{
    FmRange r = *in;
    FmCell at;
    u8 flags;

    r.c0 = r.c1 = at.col = (u8)col;
    at.sheet = r.sheet;
    at.row = r.r0;
    return ca_st_next(&ca_sheet(w->d->b, w->sheet)->st, &r, &at, CA_FILLED,
                      &flags);
}

/* The list at the cursor: up to an empty row, and an empty column. */
static int list_here(CaWin *w, FmRange *r)
{
    u16 c0 = w->col, c1 = w->col;

    ca_block(w, r);
    if (!w->sel && c0 >= r->c0 && c0 <= r->c1) {
        while (c0 > r->c0 && col_filled(w, r, (u16)(c0 - 1)))
            c0--;
        while (c1 < r->c1 && col_filled(w, r, (u16)(c1 + 1)))
            c1++;
        r->c0 = (u8)c0;
        r->c1 = (u8)c1;
    }
    if (r->r0 >= r->r1) {
        tui_status_msg(tui_str(STR_CA_NO_ROWS));
        return 0;
    }
    return 1;
}

/* Turns it on, or off with all its conditions. */
static int filter(CaWin *w)
{
    FmRange r;
    CaEdit e;

    if (ca_filter_get(w->d->b, w->sheet, &r)) {
        ca_begin(&e, w->d->doc);
        ca_filter_off(&e, w->sheet);
        tui_status_msg(tui_str(STR_CA_FILTER_OFF));
        return ca_changed_rc(w, ca_end(&e));
    }
    if (!list_here(w, &r))
        return GE_RANGE;
    ca_begin(&e, w->d->doc);
    ca_filter_on(&e, &r);
    if (w->sel)
        ca_filter_exact(&e, &r);
    tui_status_msg(tui_str(STR_CA_FILTER_ON));
    return ca_changed_rc(w, ca_end(&e));
}

static int again(CaWin *w)
{
    FmRange r;
    CaEdit e;
    int rc;

    if (!ca_filter_get(w->d->b, w->sheet, &r)) {
        tui_status_msg(tui_str(STR_CA_NO_FILTER));
        return GE_NOTFOUND;
    }
    (void)ca_calculate(w->d->b);
    begin(STR_CA_FILTER);
    ca_begin(&e, w->d->doc);
    ca_filter_apply(&e, w->sheet);
    rc = finish(w, &e);
    if (rc == GE_OK)
        say_rows(w);
    return rc;
}

typedef struct Cond {
    CaWin *w;
    FmRange r;
    char *text;                 /* CA_PROP_MAX */
} Cond;

static void cond_fields(TuiDlg *d, int id_op, int id_a)
{
    const int n = ca_op_args(tui_dlg_get_sel(d, id_op));

    tui_dlg_enable(d, id_a, n > 0);
    tui_dlg_enable(d, id_a + 1, n > 1);
}

static int sift_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Cond *c = ctx;

    if (msg == TUI_DM_INIT || (msg == TUI_DM_CHANGE && id == ID_CA_F_OP))
        cond_fields(d, ID_CA_F_OP, ID_CA_F_A);
    if (msg == TUI_DM_BUTTON && id == ID_CA_F_ALL)
        tui_dlg_end(d, id);
    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    c->text[0] = 0;
    return ca_op_text(c->w, d, tui_dlg_get_sel(d, ID_CA_F_OP), ID_CA_F_A,
                      &c->r, c->text, CA_PROP_MAX) != GE_OK;
}

/* The words op, a and b of a rule into three controls. */
static void cond_show(TuiDlg *d, const CaRule *q, int id_op, int id_a)
{
    char arg[CA_ARG_MAX];

    (void)ca_word(q->text, "op", arg, sizeof arg);
    tui_dlg_set_sel(d, id_op, (u16)ca_op_find(arg));
    (void)ca_word(q->text, "a", arg, sizeof arg);
    tui_dlg_set_text(d, id_a, arg);
    (void)ca_word(q->text, "b", arg, sizeof arg);
    tui_dlg_set_text(d, id_a + 1, arg);
}

/* What the cell of the cursor shows. */
static void shown_here(CaWin *w, char *buf, u16 size)
{
    CaSheet *s = ca_sheet(w->d->b, w->sheet);
    CaCell c;

    (void)ca_st_value(&s->st, w->row, w->col, &c);
    (void)ca_show(w->d->b, s, w->col, &c, 0, buf, size, NULL);
}

static int by_column(CaWin *w)
{
    CaBook *b = w->d->b;
    CaRule *q = NULL;
    char title[CA_ARG_MAX], name[4];
    CaSheet *s = ca_sheet(b, w->sheet);
    CaCell cell;
    TuiDlg *d;
    CaEdit e;
    Cond c;
    int id, rc;

    if (!ca_filter_get(b, w->sheet, &c.r) || w->col < c.r.c0 ||
        w->col > c.r.c1) {
        if (!list_here(w, &c.r))
            return GE_RANGE;
    }
    c.w = w;
    c.text = mem_palloc(CA_PROP_MAX);
    d = c.text == NULL ? NULL : ca_dlg_make(DLG_CA_FILTER, sift_proc, &c);
    if (d == NULL) {
        mem_pfree(c.text);
        return GE_NOMEM;
    }
    (void)fm_col_name(w->col, name);
    (void)ca_st_value(&s->st, c.r.r0, w->col, &cell);
    (void)ca_show(b, s, w->col, &cell, 0, title, 40, NULL);
    gus_fmt(c.text, 60, "%s  %s", name, title);
    tui_dlg_set_text(d, ID_CA_F_WHAT, c.text);
    tui_dlg_list(d, ID_CA_F_OP, CT_FORMULA + 1, ca_op_row, NULL);
    while ((q = ca_rule_next(b, CR_SIFT, w->sheet, q)) != NULL)
        if (q->r.c0 == w->col)
            break;
    if (q != NULL) {
        cond_show(d, q, ID_CA_F_OP, ID_CA_F_A);
    } else {
        tui_dlg_set_sel(d, ID_CA_F_OP, CT_EQ);
        if (w->row > c.r.r0) {
            shown_here(w, title, sizeof title);
            tui_dlg_set_text(d, ID_CA_F_A, title);
        }
    }
    id = ca_dlg_run(d, "calc.filter");
    tui_dlg_free(d);
    if (id != IDOK && id != ID_CA_F_ALL) {
        mem_pfree(c.text);
        return GE_CANCEL;
    }
    (void)ca_calculate(b);
    begin(STR_CA_FILTER);
    ca_begin(&e, w->d->doc);
    if (!ca_filter_get(b, w->sheet, &c.r) || w->col < c.r.c0 ||
        w->col > c.r.c1) {
        (void)list_here(w, &c.r);
        ca_filter_on(&e, &c.r);
        if (w->sel)
            ca_filter_exact(&e, &c.r);
    }
    ca_filter_column(&e, w->sheet, (u8)w->col,
                     id == IDOK && strcmp(c.text, "op=any") != 0 ? c.text
                                                                 : NULL);
    ca_filter_apply(&e, w->sheet);
    rc = finish(w, &e);
    mem_pfree(c.text);
    if (rc == GE_OK) {
        ca_goto(w, w->row, w->col, 0);          /* to a row that shows */
        say_rows(w);
    }
    return rc;
}

/* ================= subtotals ================= */

/* Name i of the functions, in the order of SUBTOTAL's numbers. */
static void func_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *p = tui_str(STR_CA_FUNCS);
    u16 n;

    (void)ctx;
    for (; row > 0 && *p; p++)
        row = (u16)(row - (*p == ' '));
    for (n = 0; p[n] && p[n] != ' ' && n + 1U < size; n++)
        buf[n] = p[n];
    buf[n] = 0;
}

static int sub_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    CaSubtotal *s = ctx;
    char buf[60], one[4];
    const char *p = buf;
    u16 n;
    int c;

    if (msg != TUI_DM_BUTTON)
        return 0;
    if (id == ID_CA_S_DROP)
        tui_dlg_end(d, id);
    if (id != IDOK)
        return 0;
    tui_dlg_get_text(d, ID_CA_S_KEY, buf, sizeof buf);
    c = strlen(buf) > 2 ? -1 : ca_column_of(buf);
    if (c < s->r.c0 || c > s->r.c1) {
        ca_bad_key(3);
        tui_dlg_focus(d, ID_CA_S_KEY);
        return 1;
    }
    s->key = (u8)c;
    memset(s->sums, 0, sizeof s->sums);
    tui_dlg_get_text(d, ID_CA_S_COLS, buf, sizeof buf);
    for (c = -1; *p; ) {
        if (*p == ' ' || *p == ',' || *p == ';') {
            p++;
            continue;
        }
        for (n = 0; gus_isalpha(p[n]) && n < 3; n++)
            one[n] = p[n];
        one[n] = 0;
        c = n == 0 || n == 3 ? -1 : ca_column_of(one);
        if (c < s->r.c0 || c > s->r.c1 || c == s->key) {
            c = -1;
            break;
        }
        s->sums[c >> 3] |= (u8)(1 << (c & 7));
        p += n;
    }
    if (c < 0) {
        ca_refuse(STR_CA_BAD_COLS);
        tui_dlg_focus(d, ID_CA_S_COLS);
        return 1;
    }
    s->func = (u8)(tui_dlg_get_sel(d, ID_CA_S_FUNC) + 1);
    return 0;
}

/* The columns that have a number in the first row below the titles. */
static void guess_cols(CaWin *w, const FmRange *r, u16 key, char *buf,
                       u16 size)
{
    CaSheet *s = ca_sheet(w->d->b, w->sheet);
    CaCell c;
    char name[4];
    u16 k;

    buf[0] = 0;
    for (k = r->c0; k <= r->c1; k++) {
        (void)ca_st_value(&s->st, (u16)(r->r0 + 1), k, &c);
        if (k == key || c.v.type == FMV_TEXT || c.v.type == FMV_EMPTY)
            continue;
        (void)fm_col_name(k, name);
        if (strlen(buf) + 4 >= size)
            break;
        if (buf[0])
            gus_strlcat(buf, ",", size);
        gus_strlcat(buf, name, size);
    }
}

static int subtotals(CaWin *w, int remove)
{
    char buf[60], total[24], grand[24];
    CaSubtotal s;
    TuiDlg *d;
    CaEdit e;
    int id = ID_CA_S_DROP, rc;
    u16 gone = 0;

    memset(&s, 0, sizeof s);
    if (!list_here(w, &s.r))
        return GE_RANGE;
    if (!remove) {
        d = ca_dlg_make(DLG_CA_SUBTOTALS, sub_proc, &s);
        if (d == NULL)
            return GE_NOMEM;
        (void)ca_range_text(w->d->b, &s.r, 0, 0, buf, sizeof buf);
        tui_dlg_set_text(d, ID_CA_S_RANGE, buf);
        (void)fm_col_name(s.r.c0, buf);
        tui_dlg_set_text(d, ID_CA_S_KEY, buf);
        guess_cols(w, &s.r, s.r.c0, buf, sizeof buf);
        tui_dlg_set_text(d, ID_CA_S_COLS, buf);
        tui_dlg_list(d, ID_CA_S_FUNC, 11, func_row, NULL);
        tui_dlg_set_sel(d, ID_CA_S_FUNC, 8);            /* SUM */
        id = ca_dlg_run(d, "calc.subtotals");
        tui_dlg_free(d);
    }
    if (id != IDOK && id != ID_CA_S_DROP)
        return GE_CANCEL;
    (void)ca_calculate(w->d->b);
    begin(STR_CA_SUBTOTALS);
    ca_begin(&e, w->d->doc);
    if (id != IDOK) {
        gone = ca_subtotal_remove(&e, &s.r);
    } else {                            /* which removes those before */
        gus_strlcpy(total, tui_str(STR_CA_TOTAL), sizeof total);
        gus_strlcpy(grand, tui_str(STR_CA_GRAND), sizeof grand);
        s.total = total;
        s.grand = grand;
        rc = ca_subtotal(&e, &s);
        if (e.rc == GE_OK)
            e.rc = rc;
    }
    rc = finish(w, &e);
    if (rc == GE_OK && id == ID_CA_S_DROP)
        app_undo_msgf(tui_str(STR_CA_SUB_GONE), (unsigned)gone);
    return rc;
}

/* ================= groups ================= */

/* how: 1 folds, 0 unfolds, -1 turns; all of them, or that at the cursor. */
static int fold(CaWin *w, int all, int how)
{
    CaEdit e;
    int rc = GE_OK;

    if (ca_rule_next(w->d->b, CR_GROUP, w->sheet, NULL) == NULL)
        rc = GE_NOTFOUND;
    if (rc == GE_OK) {
        ca_begin(&e, w->d->doc);
        if (all)
            ca_fold_level(&e, w->sheet, how ? 2 : 0);
        else
            rc = ca_fold(&e, w->sheet, w->row, how);
        if (rc == GE_NOTFOUND)
            (void)ca_end(&e);
        else
            rc = ca_changed_rc(w, ca_end(&e));
    }
    if (rc == GE_NOTFOUND)
        tui_status_msg(tui_str(STR_CA_NO_GROUP));
    else if (rc == GE_OK)
        ca_goto(w, w->row, w->col, 0);
    return rc;
}

/* ================= conditional formats ================= */

static CaRule *cond_no(CaBook *b, u8 sheet, u16 i)
{
    CaRule *q = NULL;

    while ((q = ca_rule_next(b, CR_COND, sheet, q)) != NULL && i > 0)
        i--;
    return q;
}

static void cond_row(void *ctx, u16 row, char *buf, u16 size)
{
    Cond *c = ctx;
    const CaRule *q = cond_no(c->w->d->b, c->w->sheet, row);
    char range[24], arg[20], style[30], color[12], op[24];

    buf[0] = 0;
    if (q == NULL)
        return;
    (void)ca_range_text(c->w->d->b, &q->r, 0, 0, range, sizeof range);
    (void)ca_word(q->text, "op", op, sizeof op);
    gus_strlcpy(op, tui_str((u16)(STR_CA_OP_ANY + ca_op_find(op))),
                sizeof op);
    (void)ca_word(q->text, "a", arg, sizeof arg);
    (void)ca_word(q->text, "style", style, sizeof style);
    (void)ca_word(q->text, "color", color, sizeof color);
    gus_fmt(buf, size, "%-11s %s %s: %s %s", range, op, arg, style, color);
}

static void color_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, tui_str((u16)(STR_CA_COLOR_NONE + row)), size);
}

static void cond_fill(TuiDlg *d, Cond *c)
{
    u16 n = 0;

    while (cond_no(c->w->d->b, c->w->sheet, n) != NULL)
        n++;
    tui_dlg_list(d, ID_CA_C_LIST, n, cond_row, c);
}

static const char style_words[] = "bold underline dim reverse";
static const int style_id[] = {
    ID_CA_C_BOLD, ID_CA_C_UNDER, ID_CA_C_DIM, ID_CA_C_REVERSE
};

static void cond_pick(TuiDlg *d, Cond *c)
{
    const CaRule *q = cond_no(c->w->d->b, c->w->sheet,
                              tui_dlg_get_sel(d, ID_CA_C_LIST));
    char buf[40], color[12];
    u8 f;
    int i;

    if (q == NULL)
        return;
    (void)ca_range_text(c->w->d->b, &q->r, 0, 0, buf, sizeof buf);
    tui_dlg_set_text(d, ID_CA_C_RANGE, buf);
    cond_show(d, q, ID_CA_C_OP, ID_CA_C_A);
    (void)ca_word(q->text, "style", buf, sizeof buf);
    (void)ca_word(q->text, "color", color, sizeof color);
    f = ca_flags_parse(buf, color);
    for (i = 0; i < 4; i++)
        tui_dlg_set_check(d, style_id[i], f >> i & 1);
    tui_dlg_set_sel(d, ID_CA_C_COLOR, (u16)(f >> CF_COLOR_AT));
    cond_fields(d, ID_CA_C_OP, ID_CA_C_A);
}

/* The rule in the fields. GE_FORMAT: the user was told. */
static int cond_text(TuiDlg *d, Cond *c)
{
    char buf[40];
    const char *p = style_words;
    int i, rc;
    u16 n, color = tui_dlg_get_sel(d, ID_CA_C_COLOR);

    tui_dlg_get_text(d, ID_CA_C_RANGE, buf, sizeof buf);
    if (ca_range_parse(c->w->d->b, buf, c->w->sheet, &c->r) != GE_OK ||
        c->r.sheet != c->w->sheet) {
        ca_refuse(STR_CA_BAD_RANGE);
        tui_dlg_focus(d, ID_CA_C_RANGE);
        return GE_FORMAT;
    }
    (void)ca_range_text(c->w->d->b, &c->r, 0, 0, buf, sizeof buf);
    c->text[0] = 0;
    rc = ch_put(c->text, CA_PROP_MAX, "range", buf);
    if (rc == GE_OK)
        rc = ca_op_text(c->w, d, tui_dlg_get_sel(d, ID_CA_C_OP), ID_CA_C_A,
                        &c->r, c->text, CA_PROP_MAX);
    if (rc != GE_OK)
        return rc;
    for (buf[0] = 0, i = 0; i < 4; i++) {
        for (n = 0; p[n] > ' '; n++)
            ;
        if (tui_dlg_get_check(d, style_id[i])) {
            if (buf[0])
                strcat(buf, " ");
            strncat(buf, p, n);
        }
        p += n + 1;
    }
    if (buf[0] == 0 && color == 0) {
        ca_refuse(STR_CA_NO_STYLE);
        tui_dlg_focus(d, ID_CA_C_BOLD);
        return GE_FORMAT;
    }
    if (buf[0])
        rc = ch_put(c->text, CA_PROP_MAX, "style", buf);
    if (rc == GE_OK && color)
        rc = ch_put(c->text, CA_PROP_MAX, "color", ca_color_word(color));
    return rc;
}

static int cond_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Cond *c = ctx;
    CaBook *b = c->w->d->b;
    const CaRule *q;
    CaEdit e;
    u16 no;

    if (msg == TUI_DM_CHANGE && id == ID_CA_C_LIST)
        cond_pick(d, c);
    if (msg == TUI_DM_INIT || (msg == TUI_DM_CHANGE && id == ID_CA_C_OP))
        cond_fields(d, ID_CA_C_OP, ID_CA_C_A);
    if (msg != TUI_DM_BUTTON || id == IDCANCEL)
        return 0;
    if (!ca_can_edit(c->w))
        return 1;
    q = cond_no(b, c->w->sheet, tui_dlg_get_sel(d, ID_CA_C_LIST));
    if (id == ID_CA_C_DROP) {
        if (q == NULL)
            return 1;
        c->text[0] = 0;
        no = q->no;
    } else {
        if (id == ID_CA_C_CHANGE && q == NULL)
            id = ID_CA_C_ADD;
        no = id == ID_CA_C_CHANGE ? q->no
                                  : ca_rule_new(b, CR_COND, c->w->sheet);
        if (cond_text(d, c) != GE_OK)
            return 1;
    }
    ca_begin(&e, c->w->d->doc);
    ca_rule_put(&e, CR_COND, c->w->sheet, no,
                c->text[0] ? c->text : NULL);
    (void)ca_changed_rc(c->w, ca_end(&e));
    cond_fill(d, c);
    return 1;
}

static int conditional(CaWin *w)
{
    char buf[24];
    TuiDlg *d;
    Cond c;

    c.w = w;
    ca_sel(w, &c.r);
    c.text = mem_palloc(CA_PROP_MAX);
    d = c.text == NULL ? NULL : ca_dlg_make(DLG_CA_COND, cond_proc, &c);
    if (d == NULL) {
        mem_pfree(c.text);
        return GE_NOMEM;
    }
    tui_dlg_list(d, ID_CA_C_OP, CT_FORMULA + 1, ca_op_row, NULL);
    tui_dlg_list(d, ID_CA_C_COLOR, 15, color_row, NULL);
    cond_fill(d, &c);
    (void)ca_range_text(w->d->b, &c.r, 0, 0, buf, sizeof buf);
    tui_dlg_set_text(d, ID_CA_C_RANGE, buf);
    tui_dlg_set_sel(d, ID_CA_C_OP, CT_GT);
    (void)ca_dlg_run(d, "calc.conditional");
    tui_dlg_free(d);
    mem_pfree(c.text);
    return GE_OK;
}

/* ================= commands ================= */

int ca_filt_command(CaWin *w, u16 cmd, const TuiArg *arg)
{
    (void)arg;
    switch (cmd) {
    case CMD_CALC_FILTER:
        return filter(w);
    case CMD_CALC_FILTER_COLUMN:
        return by_column(w);
    case CMD_CALC_FILTER_AGAIN:
        return again(w);
    case CMD_CALC_SUBTOTALS:
        return subtotals(w, 0);
    case CMD_CALC_SUBTOTALS_REMOVE:
        return subtotals(w, 1);
    case CMD_CALC_FOLD:
        return fold(w, 0, -1);
    case CMD_CALC_FOLD_ALL:
        return fold(w, 1, 1);
    case CMD_CALC_FOLD_NONE:
        return fold(w, 1, 0);
    case CMD_CALC_CONDITIONAL:
        return conditional(w);
    }
    return GE_UNSUPPORTED;
}
