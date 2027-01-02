/* cagoalui.c -- dialogs for goal seek and what-if tables (CA-24); the tables
 * are calculated in idle time. */
#include "ca_ui.h"
#include "ca_more.h"
#include "ca_rule.h"
#include "gusres.h"

/* A cell in a field, or in a word of a macro. */
static int cell_from(CaWin *w, const char *s, FmCell *at)
{
    FmRange r;

    if (*s == 0 || ca_range_parse(w->d->b, s, w->sheet, &r) != GE_OK)
        return 0;
    at->sheet = r.sheet;
    at->row = r.r0;
    at->col = r.c0;
    return 1;
}

static int cell_in(CaWin *w, TuiDlg *d, int id, FmCell *at)
{
    char buf[60];

    tui_dlg_get_text(d, id, buf, sizeof buf);
    if (cell_from(w, buf, at))
        return 1;
    ca_refuse(STR_CX_BAD_CELL);
    tui_dlg_focus(d, id);
    return 0;
}

static int is_formula(const CaBook *b, const FmCell *at)
{
    CaCell c;

    return ca_st_value(&ca_sheet(b, at->sheet)->st, at->row, at->col, &c) &&
        (c.flags & CE_CODE);
}

/* The next word of an argument, parted by blanks. 0: there is none. */
static int word(const char **s, char *buf, u16 size)
{
    u16 n = 0;

    while (**s == ' ')
        ++*s;
    for (; **s && **s != ' '; ++*s)
        if (n + 1 < size)
            buf[n++] = **s;
    buf[n] = 0;
    return n > 0;
}

/* ================= goal seek ================= */

typedef struct GoalAsk {
    CaWin *w;
    CaGoal g;
} GoalAsk;

static int number(CaWin *w, const char *s, FmNum *n)
{
    const char *fmt;
    FmVal v;

    if (fm_entry(&w->d->b->host, s, &v, &fmt) != FM_ENT_VALUE ||
        (v.type != FMV_INT && v.type != FMV_NUM))
        return 0;
    fm_val_num(&v, n);
    return 1;
}

static int goal_ok(GoalAsk *a, u16 *why)
{
    if (!is_formula(a->w->d->b, &a->g.target))
        *why = STR_CX_NO_FORMULA;
    else if (is_formula(a->w->d->b, &a->g.input))
        *why = STR_CX_INPUT;
    else
        return 1;
    return 0;
}

static int goal_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    GoalAsk *a = ctx;
    char buf[40];
    u16 why;

    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    if (!cell_in(a->w, d, ID_CX_TARGET, &a->g.target) ||
        !cell_in(a->w, d, ID_CX_INPUT, &a->g.input))
        return 1;
    tui_dlg_get_text(d, ID_CX_GOAL, buf, sizeof buf);
    if (!number(a->w, buf, &a->g.goal)) {
        ca_refuse(STR_CX_NUMBER);
        tui_dlg_focus(d, ID_CX_GOAL);
        return 1;
    }
    if (!goal_ok(a, &why)) {
        ca_refuse(why);
        tui_dlg_focus(d, why == STR_CX_INPUT ? ID_CX_INPUT : ID_CX_TARGET);
        return 1;
    }
    return 0;
}

static void shown(const FmNum *n, char *buf)
{
    (void)fm_general(n, 14, buf);
}

int ca_goal_dialog(CaWin *w, const char *arg)
{
    char buf[60], x[FM_NUMTEXT], y[FM_NUMTEXT];
    GoalAsk a;
    FmRange r;
    CaEdit e;
    CaCell c;
    TuiDlg *d;
    u16 why;
    int id, rc;

    memset(&a, 0, sizeof a);
    a.w = w;
    ca_cell_at(w, &a.g.target);
    if (arg != NULL && *arg) {          /* from a macro: C5 1000 B2 */
        if (!word(&arg, buf, sizeof buf) || !cell_from(w, buf, &a.g.target) ||
            !word(&arg, buf, sizeof buf) || !number(w, buf, &a.g.goal) ||
            !word(&arg, buf, sizeof buf) || !cell_from(w, buf, &a.g.input) ||
            !goal_ok(&a, &why))
            return GE_FORMAT;
    } else {
        arg = NULL;
        d = ca_dlg_make(DLG_CX_GOAL, goal_proc, &a);
        if (d == NULL)
            return GE_NOMEM;
        ca_range_set(&r, w->sheet, w->row, w->col, w->row, w->col);
        (void)ca_range_text(w->d->b, &r, 0, 0, buf, sizeof buf);
        tui_dlg_set_text(d, ID_CX_TARGET, buf);
        id = ca_dlg_run(d, "calc.goal");
        tui_dlg_free(d);
        if (id != IDOK)
            return GE_CANCEL;
    }
    rc = ca_calculate(w->d->b);
    if (rc != GE_OK)
        return rc;
    tui_progress_begin(tui_str(STR_CX_GOAL), tui_str(STR_CX_SEEKING));
    rc = ca_goal_run(w->d->b, &a.g, tui_progress_update);
    tui_progress_end();
    if (rc == GE_CANCEL)
        tui_status_msg(tui_str(STR_CA_CANCELLED));
    else if (rc == GE_FORMAT)
        ca_refuse(STR_CX_NO_NUMBER);
    else if (rc != GE_OK && rc != GE_NOTFOUND)
        tui_error(tui_str(STR_CA_CANNOT_CHANGE), rc);
    if (rc != GE_OK && rc != GE_NOTFOUND)
        return rc;
    shown(&a.g.x, x);
    shown(&a.g.y, y);
    if (arg == NULL || rc == GE_NOTFOUND) {
        if (arg != NULL)
            return rc;
        if (tui_msgboxf(tui_str(STR_CX_GOAL), TUI_MB_YESNO,
                        tui_str(rc == GE_OK ? STR_CX_FOUND : STR_CX_NEAREST),
                        x, y) != IDYES)
            return GE_CANCEL;
    }
    ca_begin(&e, w->d->doc);
    (void)ca_st_value(&ca_sheet(w->d->b, a.g.input.sheet)->st, a.g.input.row,
                      a.g.input.col, &c);
    fm_val_set(&c.v, &a.g.x);
    ca_put(&e, &a.g.input, &c);
    return ca_changed_rc(w, ca_end(&e));
}

/* ================= what-if tables ================= */

/* The one being calculated. */
typedef struct Work {
    CaDoc *d;
    CaWhatJob *j;               /* NULL: to be started */
    u8 sheet;
    u8 all;                     /* then the others of the sheet */
    u16 no;
    u32 rev;
    u16 said;                   /* permille */
} Work;
static Work *work;

static void stop(void)
{
    if (work != NULL)
        ca_whatjob_free(work->j);
    mem_pfree(work);
    work = NULL;
}

static int begin(CaDoc *d, u8 sheet, u16 no, int all)
{
    stop();
    work = mem_pcalloc(sizeof *work);
    if (work == NULL)
        return GE_NOMEM;
    work->d = d;
    work->sheet = sheet;
    work->no = no;
    work->all = (u8)all;
    tui_status_msg(tui_str(STR_CX_TABLE_WORK));
    return GE_OK;
}

void ca_what_closed(const CaDoc *d)
{
    if (work != NULL && work->d == d)
        stop();
}

static void finish(CaWin *w)
{
    CaEdit e;
    int rc;

    ca_begin(&e, work->d->doc);
    ca_whatjob_put(work->j, &e);
    rc = ca_end(&e);
    if (rc == GE_OK && work->all &&
        (work->no = ca_tool_next(work->d->b, work->sheet, "whatif",
                                 work->no)) != 0) {
        ca_whatjob_free(work->j);
        work->j = NULL;
        return;
    }
    stop();
    if (w != NULL && ca_changed_rc(w, rc) == GE_OK)
        app_notify(tui_str(STR_CX_TABLE_DONE));
}

int ca_what_idle(void)
{
    char key[16];
    const char *prop;
    CaBook *b;
    CaWhat t;
    u16 done;
    int rc;

    if (work == NULL)
        return 0;
    b = work->d->b;
    if (ca_calc_pending(b) && !b->manual)
        return 1;                       /* first the workbook itself */
    if (work->j != NULL && work->rev != doc_revision(work->d->doc)) {
        ca_whatjob_free(work->j);       /* it has changed: again */
        work->j = NULL;
    }
    if (work->j == NULL) {
        ca_tool_key(key, "whatif", work->no);
        prop = ca_sheet(b, work->sheet) != NULL
            ? ca_prop(b, work->sheet, key) : NULL;
        if (prop == NULL || ca_what_parse(b, work->sheet, prop, &t)) {
            stop();
            return 0;
        }
        work->rev = doc_revision(work->d->doc);
        work->said = 0;
        work->j = ca_whatjob_new(b, &t);
        if (work->j == NULL) {
            stop();
            tui_status_msg(tui_str(STR_CA_CALC_FULL));
            return 0;
        }
        return 1;
    }
    rc = ca_whatjob_step(work->j, 20);
    if (rc < 0) {
        stop();
        tui_status_msg(tui_str(STR_CA_CALC_FULL));
        return 0;
    }
    if (rc == 0) {
        finish(ca_win_of(work->d));
        return work != NULL;
    }
    done = ca_whatjob_done(work->j);
    if (done >= work->said + 100) {
        work->said = done;
        tui_status_msgf(tui_str(STR_CX_TABLE_AT), (unsigned)(done / 10));
    }
    return 1;
}

typedef struct WhatAsk {
    CaWin *w;
    CaWhat t;
} WhatAsk;

/* down: the input for the values below each other. */
static int what_ok(WhatAsk *a, int down, int right, u16 *why)
{
    CaWhat *t = &a->t;
    CaBook *b = a->w->d->b;

    t->two = (u8)(down && right);
    t->across = (u8)(!down && right);
    if (t->across)
        t->in[0] = t->in[1];
    *why = STR_CX_ONE_INPUT;
    if (!down && !right)
        return 0;
    *why = STR_CX_INPUT;
    return !is_formula(b, &t->in[0]) &&
        !(t->two && is_formula(b, &t->in[1]));
}

static int what_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    WhatAsk *a = ctx;
    char down[60], right[60];
    u16 why;

    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    tui_dlg_get_text(d, ID_CX_DOWN, down, sizeof down);
    tui_dlg_get_text(d, ID_CX_RIGHT, right, sizeof right);
    if ((down[0] && !cell_in(a->w, d, ID_CX_DOWN, &a->t.in[0])) ||
        (right[0] && !cell_in(a->w, d, ID_CX_RIGHT, &a->t.in[1])))
        return 1;
    if (what_ok(a, down[0] != 0, right[0] != 0, &why))
        return 0;
    ca_refuse(why);
    return 1;
}

int ca_what_dialog(CaWin *w, const char *arg)
{
    char buf[FM_NAME_MAX + 30], key[16], *text;
    const char *prop;
    CaWhat was;
    WhatAsk a;
    CaEdit e;
    TuiDlg *d;
    u16 no = 0, why;
    int id, rc;

    memset(&a, 0, sizeof a);
    a.w = w;
    if (arg != NULL && *arg) {          /* A1:D9 B1 [B2]; - for none */
        int down, right;

        if (!word(&arg, buf, sizeof buf) ||
            ca_range_parse(w->d->b, buf, w->sheet, &a.t.r) != GE_OK)
            return GE_FORMAT;
        down = word(&arg, buf, sizeof buf) &&
            cell_from(w, buf, &a.t.in[0]);
        right = word(&arg, buf, sizeof buf) &&
            cell_from(w, buf, &a.t.in[1]);
        if (!what_ok(&a, down, right, &why))
            return GE_FORMAT;
    } else {
        arg = NULL;
        ca_block(w, &a.t.r);
    }
    if (a.t.r.r0 == a.t.r.r1 || a.t.r.c0 == a.t.r.c1 ||
        a.t.r.sheet != w->sheet) {
        tui_status_msg(tui_str(STR_CX_SELECT));
        return GE_RANGE;
    }
    if (arg == NULL) {
        d = ca_dlg_make(DLG_CX_WHAT, what_proc, &a);
        if (d == NULL)
            return GE_NOMEM;
        (void)ca_range_text(w->d->b, &a.t.r, 0, 0, buf, sizeof buf);
        tui_dlg_set_text(d, ID_CX_RANGE, buf);
        id = ca_dlg_run(d, "calc.whatif");
        tui_dlg_free(d);
        if (id != IDOK)
            return GE_CANCEL;
    }
    /* a table that is there gets other inputs */
    while ((no = ca_tool_next(w->d->b, w->sheet, "whatif", no)) != 0) {
        ca_tool_key(key, "whatif", no);
        prop = ca_prop(w->d->b, w->sheet, key);
        if (ca_what_parse(w->d->b, w->sheet, prop, &was) == GE_OK &&
            was.r.r0 == a.t.r.r0 && was.r.c0 == a.t.r.c0)
            break;
    }
    if (no == 0)
        no = ca_tool_new(w->d->b, w->sheet, "whatif");
    if (no == CA_NO_NUMBER)
        return ca_changed_rc(w, CA_RC_NO_NUMBER);
    ca_tool_key(key, "whatif", no);
    text = mem_palloc(CA_TOOL_MAX);
    if (text == NULL)
        return ca_changed_rc(w, GE_NOMEM);
    ca_what_text(w->d->b, &a.t, text, CA_TOOL_MAX);
    ca_begin(&e, w->d->doc);
    ca_set_prop(&e, w->sheet, key, text);
    rc = ca_changed_rc(w, ca_end(&e));
    mem_pfree(text);
    return rc == GE_OK ? begin(w->d, w->sheet, no, 0) : rc;
}

int ca_what_again(CaWin *w)
{
    const u16 no = ca_tool_next(w->d->b, w->sheet, "whatif", 0);

    if (no == 0) {
        tui_status_msg(tui_str(STR_CX_NO_TABLE));
        return GE_NOTFOUND;
    }
    return begin(w->d, w->sheet, no, 1);
}
