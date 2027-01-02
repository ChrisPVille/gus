/* caxtabui.c -- the dialog for crosstabs (CA-23), and making them again. */
#include "ca_ui.h"
#include "ca_more.h"
#include "ca_rule.h"
#include "gusres.h"

typedef struct Ask {
    CaWin *w;
    CaCross x;
    u8 fresh;                   /* onto a new sheet */
} Ask;

/* "B  Region": the columns of the list. */
static void column_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Ask *a = ctx;
    const u16 col = (u16)(a->x.list.c0 + row);
    CaCell c;
    char name[4];

    (void)fm_col_name(col, name);
    (void)ca_st_value(&ca_sheet(a->w->d->b, a->x.list.sheet)->st,
                      a->x.list.r0, col, &c);
    gus_fmt(buf, size, "%-2s ", name);
    if (c.v.type == FMV_TEXT && size > 4) {
        row = GUS_MIN(c.v.len, (u16)(size - 4));
        memcpy(buf + 3, c.v.u.t, row);
        buf[3 + row] = 0;
    }
}

static void across_row(void *ctx, u16 row, char *buf, u16 size)
{
    if (row == 0)
        gus_strlcpy(buf, tui_str(STR_CX_NO_COLUMN), size);
    else
        column_row(ctx, (u16)(row - 1), buf, size);
}

static void func_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, tui_str((u16)(STR_CX_F_SUM + row)), size);
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Ask *a = ctx;
    char buf[60];
    FmRange r;
    u16 k;

    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    a->x.row = (u8)(a->x.list.c0 + tui_dlg_get_sel(d, ID_CX_ROWS));
    k = tui_dlg_get_sel(d, ID_CX_COLS);
    a->x.no_col = (u8)(k == 0);
    a->x.col = (u8)(a->x.list.c0 + (k ? k - 1 : 0));
    a->x.val = (u8)(a->x.list.c0 + tui_dlg_get_sel(d, ID_CX_VALUES));
    a->x.fn = (u8)tui_dlg_get_sel(d, ID_CX_FUNC);
    tui_dlg_get_text(d, ID_CX_TO, buf, sizeof buf);
    a->fresh = (u8)(buf[0] == 0);
    if (a->fresh)
        return 0;
    if (ca_range_parse(a->w->d->b, buf, a->w->sheet, &r) != GE_OK) {
        ca_refuse(STR_CX_BAD_CELL);
        tui_dlg_focus(d, ID_CX_TO);
        return 1;
    }
    a->x.to.sheet = r.sheet;
    a->x.to.row = r.r0;
    a->x.to.col = r.c0;
    return 0;
}

static int tell(CaWin *w, int rc)
{
    if (rc == GE_RANGE)
        ca_refuse(STR_CX_NO_DATA);
    else if (rc == GE_EXISTS)
        ca_refuse(STR_CX_IN_WAY);
    else if (rc == GE_TOOBIG)
        ca_refuse(STR_CX_TOO_MANY);
    else if (rc == GE_CANCEL)
        tui_status_msg(tui_str(STR_CA_CANCELLED));
    else
        return ca_changed_rc(w, rc);
    doc_undo_break(w->d->doc);
    return rc;
}

/* Within a change: a new sheet behind this one, for the result. */
static void new_sheet(CaWin *w, CaEdit *e, FmCell *to)
{
    char name[FM_NAME_MAX + 1];
    const int id = ca_sheet_free_id(e->b);
    u16 n = 0;

    if (id < 0) {
        e->rc = ca_no_number(e->b);
        return;
    }
    do
        gus_fmt(name, sizeof name, tui_str(STR_CX_SHEET), (unsigned)++n);
    while (ca_sheet_find(e->b, name, (u16)strlen(name)) >= 0);
    ca_set_sheet(e, (u8)id, name, ca_sheet_place(e->b, w->sheet) + 1);
    to->sheet = (u8)id;
    to->row = 0;
    to->col = 0;
}

/* Makes it, and remembers it as number no; 0: a new one. */
static void make(CaEdit *e, CaCross *x, u16 no)
{
    char *buf, key[16];

    if (ca_cross_run(e, x, tui_progress_update) != GE_OK)
        return;
    if (no == 0)
        no = ca_tool_new(e->b, x->to.sheet, "cross");
    buf = no != CA_NO_NUMBER ? mem_palloc(CA_TOOL_MAX) : NULL;
    if (buf == NULL) {
        e->rc = no == CA_NO_NUMBER ? CA_RC_NO_NUMBER : GE_NOMEM;
        return;
    }
    ca_cross_text(e->b, x, buf, CA_TOOL_MAX);
    ca_tool_key(key, "cross", no);
    ca_set_prop(e, x->to.sheet, key, buf);
    mem_pfree(buf);
}

int ca_cross_dialog(CaWin *w)
{
    char buf[FM_NAME_MAX + 30];
    Ask a;
    TuiDlg *d;
    CaEdit e;
    FmRange r;
    u16 n;
    int id, rc;

    memset(&a, 0, sizeof a);
    a.w = w;
    a.x.was.sheet = 255;
    ca_block(w, &a.x.list);
    if (a.x.list.r0 >= a.x.list.r1) {
        tui_status_msg(tui_str(STR_CA_NO_ROWS));
        return GE_RANGE;
    }
    d = ca_dlg_make(DLG_CX_CROSS, proc, &a);
    if (d == NULL)
        return GE_NOMEM;
    n = (u16)(a.x.list.c1 - a.x.list.c0 + 1);
    (void)ca_range_text(w->d->b, &a.x.list, 0, 0, buf, sizeof buf);
    tui_dlg_set_text(d, ID_CX_RANGE, buf);
    tui_dlg_list(d, ID_CX_ROWS, n, column_row, &a);
    tui_dlg_list(d, ID_CX_COLS, (u16)(n + 1), across_row, &a);
    tui_dlg_list(d, ID_CX_VALUES, n, column_row, &a);
    tui_dlg_list(d, ID_CX_FUNC, XF_COUNT_OF, func_row, NULL);
    tui_dlg_set_sel(d, ID_CX_COLS, (u16)(n > 2 ? 2 : 0));
    tui_dlg_set_sel(d, ID_CX_VALUES, (u16)(n - 1));
    id = ca_dlg_run(d, "calc.crosstab");
    tui_dlg_free(d);
    if (id != IDOK)
        return GE_CANCEL;
    (void)ca_calculate(w->d->b);
    tui_progress_begin(tui_str(STR_CX_CROSS), tui_str(STR_CA_WORKING));
    ca_begin(&e, w->d->doc);
    if (a.fresh)
        new_sheet(w, &e, &a.x.to);
    make(&e, &a.x, 0);
    rc = ca_end(&e);
    tui_progress_end();
    if (rc == GE_OK) {
        if (a.x.to.sheet != w->sheet)
            ca_sheet_to(w, a.x.to.sheet);
        ca_range_set(&r, a.x.to.sheet, a.x.to.row, a.x.to.col, a.x.to.row,
                     a.x.to.col);
        ca_select(w, &r);
    }
    return tell(w, rc);
}

int ca_cross_again(CaWin *w)
{
    char key[16];
    CaCross x;
    CaEdit e;
    u16 no = 0, n = 0;
    int rc;

    if (ca_tool_next(w->d->b, w->sheet, "cross", 0) == 0) {
        tui_status_msg(tui_str(STR_CX_NO_CROSS));
        return GE_NOTFOUND;
    }
    (void)ca_calculate(w->d->b);
    tui_progress_begin(tui_str(STR_CX_CROSS), tui_str(STR_CA_WORKING));
    ca_begin(&e, w->d->doc);
    while (e.rc == GE_OK &&
           (no = ca_tool_next(e.b, w->sheet, "cross", no)) != 0) {
        ca_tool_key(key, "cross", no);
        if (ca_cross_parse(e.b, w->sheet, ca_prop(e.b, w->sheet, key),
                           &x) == GE_OK) {
            make(&e, &x, no);
            n++;
        }
    }
    rc = ca_end(&e);
    tui_progress_end();
    rc = tell(w, rc);
    if (rc == GE_OK)
        tui_status_msgf(tui_str(STR_CX_AGAIN), (unsigned)n);
    return rc;
}
