/* appaccal.c -- the pop-up calculator (TK-14): a line for a formula in the
 * language of Calc, and the results before it. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusform.h"
#include "gusapp.h"
#include "appacc.h"
#include "appclip.h"
#include "gusres.h"
#include <string.h>

#define KEEP 20                 /* results */
#define EXPR 121                /* with the NUL: max= in the resource */
#define SHOWN 60                /* of a formula in the list */
#define VALUE 40

typedef struct Memo {
    u16 n;
    FmNum ans;                  /* the last result, if it is a number */
    u8 has_ans;
    char expr[KEEP][SHOWN];     /* the oldest first */
    char value[KEEP][VALUE];
} Memo;

static Memo *memo;              /* for the session */

void app_acc_calc_free(void)
{
    mem_pfree(memo);
    memo = NULL;
}

/* ---- the formula core's questions: only the name ANS ---- */

static i32 name_find(void *ctx, const char *name, u16 len)
{
    (void)ctx;
    return len == 3 && gus_strnicmp(name, "ans", 3) == 0 ? 0 : -1;
}

static void name_text(void *ctx, u16 id, char *buf)
{
    (void)ctx;
    (void)id;
    strcpy(buf, "ANS");
}

static int name_get(void *ctx, u16 id, FmVal *v, FmRange *r)
{
    (void)ctx;
    (void)id;
    (void)r;
    memset(v, 0, sizeof *v);
    if (memo != NULL && memo->has_ans)
        fm_val_set(v, &memo->ans);
    else
        fm_from_i32(&v->u.n, 0), v->type = FMV_NUM;
    return FM_NAME_VALUE;
}

/* No sheet is here: a cell that is named is empty. */
static int get(void *ctx, const FmCell *c, FmVal *v)
{
    (void)ctx;
    (void)c;
    memset(v, 0, sizeof *v);
    return FM_CLEAN;
}

static int next(void *ctx, const FmRange *r, FmCell *at, FmVal *v)
{
    (void)ctx;
    (void)r;
    (void)at;
    (void)v;
    return FM_END;
}

static int sheet_find(void *ctx, const char *name, u16 len)
{
    (void)ctx;
    (void)name;
    (void)len;
    return -1;
}

/* Everything that is needed only while calculating. */
typedef struct Work {
    FmHost host;
    char src[EXPR + 4];
    u8 code[FM_CODE_MAX];
} Work;

int app_acc_value(const char *src, char *buf, u16 size, u16 *at)
{
    static const FmCell nowhere = { 0, 0, 0 };
    Work *w = (Work *)mem_pcalloc(sizeof *w);
    FmEval *e;
    const FmVal *v;
    FmError err;
    u16 len, more = 0;
    int r;

    *at = 0;
    if (w == NULL)
        return GE_NOMEM;
    while (*src == ' ' || *src == '=')
        src++;
    /* "*2" goes on with the last result. */
    if (*src == '*' || *src == '/' || *src == '^' || *src == '+') {
        strcpy(w->src, "ANS");
        more = 3;
    }
    gus_strlcat(w->src, src, sizeof w->src);
    w->host.get = get;
    w->host.next = next;
    w->host.sheet_find = sheet_find;
    w->host.name_find = name_find;
    w->host.name_text = name_text;
    w->host.name_get = name_get;
    w->host.seed = os_time() ^ os_ticks();
    fm_from_time(os_time() + (u32)os_tz_offset(os_time()), &w->host.now);
    r = fm_compile(&w->host, &nowhere, w->src, w->code, &len, &err);
    if (r != GE_OK) {
        *at = (u16)(err.pos >= more ? err.pos - more : 0);
        mem_pfree(w);
        return r;
    }
    e = fm_eval_new(&w->host);
    if (e == NULL) {
        mem_pfree(w);
        return GE_NOMEM;
    }
    v = fm_eval_now(e, &nowhere, w->code, len);
    fm_format(v, "", 0, buf, size, NULL);
    if (memo != NULL && (v->type == FMV_INT || v->type == FMV_NUM)) {
        fm_val_num(v, &memo->ans);
        memo->has_ans = 1;
    }
    fm_eval_free(e);
    mem_pfree(w);
    return GE_OK;
}

/* ---- the dialog ---- */

static void row(void *ctx, u16 i, char *buf, u16 size)
{
    (void)ctx;
    gus_fmt(buf, size, "%s = %s", memo->expr[i], memo->value[i]);
}

static void show(TuiDlg *d)
{
    tui_dlg_list(d, ID_AC_LIST, memo->n, row, NULL);
    if (memo->n > 0)
        tui_dlg_set_sel(d, ID_AC_LIST, (u16)(memo->n - 1));
}

/* Calculates what is in the field. 1 if that went well. */
static int work_out(TuiDlg *d)
{
    char src[EXPR], value[VALUE], note[80];
    u16 at;
    int r;

    tui_dlg_get_text(d, ID_AC_EXPR, src, sizeof src);
    if (src[0] == 0)
        return memo->n > 0;
    r = app_acc_value(src, value, sizeof value, &at);
    if (r != GE_OK) {
        gus_fmt(note, sizeof note, tui_str(STR_AC_WRONG), at + 1);
        if (r == GE_FORMAT)
            tui_dlg_set_text(d, ID_AC_NOTE, note);
        else
            tui_error(tui_str(STR_AC_TITLE), r);
        tui_say(note);
        /* Typing goes on behind what is wrong. */
        if (tui_dlg_focused(d) != ID_AC_EXPR)
            tui_dlg_focus(d, ID_AC_EXPR);
        return 0;
    }
    if (memo->n == KEEP) {
        memmove(memo->expr, memo->expr + 1, (KEEP - 1) * SHOWN);
        memmove(memo->value, memo->value + 1, (KEEP - 1) * VALUE);
        memo->n--;
    }
    gus_strlcpy(memo->expr[memo->n], src, SHOWN);
    gus_strlcpy(memo->value[memo->n++], value, VALUE);
    show(d);
    tui_dlg_set_text(d, ID_AC_EXPR, "");
    tui_dlg_set_text(d, ID_AC_NOTE, tui_str(STR_AC_HINT));
    tui_dlg_focus(d, ID_AC_EXPR);
    tui_say(value);
    return 1;
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    const char *value;
    u16 sel;

    (void)ctx;
    switch (msg) {
    case TUI_DM_INIT:
        show(d);
        tui_dlg_set_text(d, ID_AC_NOTE, tui_str(STR_AC_HINT));
        tui_dlg_focus(d, ID_AC_EXPR);
        break;
    case TUI_DM_ACTIVATE:       /* a formula of before, to be changed */
        tui_dlg_set_text(d, ID_AC_EXPR,
                         memo->expr[tui_dlg_get_sel(d, ID_AC_LIST)]);
        tui_dlg_focus(d, ID_AC_EXPR);
        return 1;
    case TUI_DM_BUTTON:
        if (id == IDCANCEL)
            return 0;
        /* With nothing to calculate the selected result is meant. */
        if (!work_out(d)) {
            if (memo->n == 0)
                tui_dlg_set_text(d, ID_AC_NOTE, tui_str(STR_AC_NOTHING));
            return 1;
        }
        if (id == IDOK)
            return 1;
        sel = tui_dlg_get_sel(d, ID_AC_LIST);
        value = memo->value[sel];
        if (id == ID_AC_COPY) {
            (void)app_clip_put_text("acc", value, (u16)strlen(value));
            return 1;
        }
        tui_dlg_end(d, ID_AC_INSERT);
        return 1;
    }
    return 0;
}

void app_acc_calc(void)
{
    char value[VALUE];
    TuiDlg *d;
    int id;

    /* On DOS formulas are in MATH.OVL, which these two modules need. */
    if (app_module("calc") == NULL && app_module("show") == NULL) {
        tui_msgbox(tui_str(STR_AC_TITLE), tui_str(STR_AC_NOMATH), TUI_MB_OK);
        return;
    }
    if (memo == NULL)
        memo = (Memo *)mem_pcalloc(sizeof *memo);
    d = memo != NULL ? tui_dlg_create(DLG_ACC_CALC, proc, NULL) : NULL;
    if (d == NULL) {
        tui_error(tui_str(STR_AC_TITLE), GE_NOMEM);
        return;
    }
    id = tui_dlg_run(d);
    if (id == ID_AC_INSERT)
        gus_strlcpy(value, memo->value[tui_dlg_get_sel(d, ID_AC_LIST)],
                    sizeof value);
    tui_dlg_free(d);
    if (id == ID_AC_INSERT)
        tui_type(value);
}
