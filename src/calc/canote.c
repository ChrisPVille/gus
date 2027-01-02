/* canote.c -- what belongs to single cells: notes, checks of what is typed,
 * and the protection of a sheet. The rules themselves are in carule.c and
 * catest.c. */
#include "ca_ui.h"
#include "ca_rule.h"
#include "ca_chart.h"
#include "gusdate.h"
#include "gusres.h"

#define NOTE_WIDE 56            /* of its text in the dialog */
#define NOTE_LINES 5
#define ITEMS 200               /* of a list to choose from */

void ca_when(char *buf, u16 size, u32 time)
{
    char day[12], hm[8];
    GusDate t;

    gus_date_from_time(time + (u32)os_tz_offset(time), &t);
    gus_fmt_date(day, &t);
    gus_fmt_hm(hm, &t);
    gus_fmt(buf, size, "%s %s", day, hm);
}

/* ================= the status line ================= */

/* Why a cell shows #LITE!: the function that GUS-Lite has not, in its formula or in
 * that of a cell it refers to. 0: it does not. */
static int lacks(CaBook *b, const FmCell *at, char *buf, u16 size)
{
    const char *name = NULL;
    CaCell c;

    if (!ca_st_read(&ca_sheet(b, at->sheet)->st, at->row, at->col, &c) ||
        c.v.type != FMV_ERR || c.v.err != FME_LITE)
        return 0;
    if ((c.flags & CE_FORMULA) && !ca_secret(b, at))
        name = fm_code_lacks(c.code, c.clen);
    if (name != NULL)
        gus_fmt(buf, size, tui_str(STR_CA_LITE), name);
    else
        gus_strlcpy(buf, tui_str(STR_CA_LITE_FROM), size);
    return 1;
}

void ca_hint(CaWin *w)
{
    CaBook *b = w->d->b;
    const CaRule *q;
    char text[80], who[24], all[120];
    FmCell at;
    u32 here;
    int lite;

    ca_cell_at(w, &at);
    here = ((u32)at.sheet << 24 | (u32)at.row << 8 | at.col) + 1;
    lite = lacks(b, &at, all, sizeof all);
    if (lite)
        here |= 0x80000000UL;           /* it can become so under the cursor */
    if (here == w->seen)
        return;
    w->seen = here;
    if (lite) {
        tui_status_note(all);
        return;
    }
    q = ca_rule_at(b, CR_NOTE, &at);
    if (q != NULL) {
        (void)ca_word(q->text, "by", who, sizeof who);
        (void)ca_word(q->text, "text", text, sizeof text);
        gus_fmt(all, sizeof all, tui_str(STR_CA_NOTE_SAYS), who, text);
        tui_status_note(all);
        return;
    }
    q = ca_rule_at(b, CR_VALID, &at);
    if (q != NULL && ca_word(q->text, "prompt", text, sizeof text) &&
        text[0])
        tui_status_note(text);
    else
        tui_status_note(NULL);
}

/* ================= notes ================= */

/* The text in lines of the dialog. */
static void wrap(const char *s, char *out)
{
    u16 n, line;

    for (line = 0; *s && line < NOTE_LINES; line++) {
        n = (u16)strlen(s);
        if (n > NOTE_WIDE) {
            for (n = NOTE_WIDE; n > 0 && s[n] != ' '; n--)
                ;
            n = n ? n : NOTE_WIDE;
        }
        memcpy(out, s, n);
        out += n;
        *out++ = '\n';
        for (s += n; *s == ' '; s++)
            ;
    }
    *out = 0;
}

static int note_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    char *const buf = ctx;      /* CA_NOTE_MAX, and as much for the lines */

    if (msg == TUI_DM_INIT || (msg == TUI_DM_CHANGE && id == ID_CA_NT_TEXT)) {
        tui_dlg_get_text(d, ID_CA_NT_TEXT, buf, CA_NOTE_MAX);
        wrap(buf, buf + CA_NOTE_MAX);
        tui_dlg_set_text(d, ID_CA_NT_SHOWN, buf + CA_NOTE_MAX);
    }
    if (msg == TUI_DM_BUTTON && id == ID_CA_NT_DROP)
        tui_dlg_end(d, id);
    return 0;
}

static int note_put(CaWin *w, const FmCell *at, const char *text)
{
    CaEdit e;

    ca_begin(&e, w->d->doc);
    ca_note_set(&e, at, text);
    return ca_changed_rc(w, ca_end(&e));
}

static int note(CaWin *w, const char *arg)
{
    const CaRule *q;
    char *buf, who[40], when[20], line[FM_NAME_MAX + 80];
    FmRange r;
    FmCell at;
    TuiDlg *d;
    int id, rc = GE_CANCEL;

    ca_cell_at(w, &at);
    if (arg != NULL)
        return note_put(w, &at, arg);
    q = ca_rule_at(w->d->b, CR_NOTE, &at);
    if (q == NULL && !ca_can_edit(w))
        return GE_PERM;
    buf = mem_palloc(2 * CA_NOTE_MAX + NOTE_LINES);
    d = buf == NULL ? NULL : ca_dlg_make(DLG_CA_NOTE, note_proc, buf);
    if (d == NULL) {
        mem_pfree(buf);
        return GE_NOMEM;
    }
    ca_range_set(&r, at.sheet, at.row, at.col, at.row, at.col);
    (void)ca_range_text(w->d->b, &r, 1, 0, line, FM_NAME_MAX + 30);
    if (q != NULL) {
        (void)ca_word(q->text, "text", buf, CA_NOTE_MAX);
        tui_dlg_set_text(d, ID_CA_NT_TEXT, buf);
        (void)ca_word(q->text, "by", who, sizeof who);
        (void)ca_word(q->text, "on", when, sizeof when);
        gus_strlcat(line, "  ", sizeof line);
        gus_strlcat(line, who, sizeof line);
        gus_strlcat(line, "  ", sizeof line);
        gus_strlcat(line, when, sizeof line);
    }
    tui_dlg_set_text(d, ID_CA_NT_WHERE, line);
    if (doc_read_only(w->d->doc)) {
        tui_dlg_enable(d, IDOK, 0);
        tui_dlg_enable(d, ID_CA_NT_DROP, 0);
    }
    id = ca_dlg_run(d, "calc.notes");
    tui_dlg_get_text(d, ID_CA_NT_TEXT, buf, CA_NOTE_MAX);
    tui_dlg_free(d);
    if (id == IDOK || id == ID_CA_NT_DROP)
        rc = note_put(w, &at, id == IDOK ? buf : NULL);
    mem_pfree(buf);
    return rc;
}

/* ---- all of them ---- */

typedef struct Notes {
    CaBook *b;
    u16 n;
} Notes;

/* Note number i of the workbook, by sheets as their tabs stand. */
static CaRule *note_no(CaBook *b, u16 i)
{
    CaRule *q = NULL;
    u16 s;

    for (s = 0; s < b->nsheets; s++)
        while ((q = ca_rule_next(b, CR_NOTE, b->order[s], q)) != NULL)
            if (i-- == 0)
                return q;
    return NULL;
}

static void note_row(void *ctx, u16 row, char *buf, u16 size)
{
    Notes *l = ctx;
    const CaRule *q = note_no(l->b, row);
    char where[FM_NAME_MAX + 30], who[12], when[20], text[60];

    buf[0] = 0;
    if (q == NULL)
        return;
    (void)ca_range_text(l->b, &q->r, l->b->nsheets > 1, 0, where,
                        sizeof where);
    (void)ca_word(q->text, "by", who, 9);
    (void)ca_word(q->text, "on", when, 11);
    (void)ca_word(q->text, "text", text, sizeof text);
    gus_fmt(buf, size, "%-12s %-8s %-10s %s", where, who, when, text);
}

static int ends_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)ctx;
    if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(d, IDOK);
    if (msg == TUI_DM_BUTTON && id != IDOK && id != IDCANCEL)
        tui_dlg_end(d, id);
    return 0;
}

static int note_list(CaWin *w)
{
    const CaRule *q;
    FmRange r;
    TuiDlg *d;
    Notes l;
    int id;
    u16 sel;

    l.b = w->d->b;
    for (l.n = 0; note_no(l.b, l.n) != NULL; l.n++)
        ;
    if (l.n == 0) {
        tui_status_msg(tui_str(STR_CA_NOTE_NONE));
        return GE_NOTFOUND;
    }
    d = ca_dlg_make(DLG_CA_NOTES, ends_proc, NULL);
    if (d == NULL)
        return GE_NOMEM;
    tui_dlg_list(d, ID_CA_NT_LIST, l.n, note_row, &l);
    id = ca_dlg_run(d, "calc.notes");
    sel = tui_dlg_get_sel(d, ID_CA_NT_LIST);
    tui_dlg_free(d);
    q = note_no(l.b, sel);
    if ((id != IDOK && id != ID_CA_NT_EDIT) || q == NULL)
        return GE_CANCEL;
    r = q->r;
    ca_select(w, &r);
    return id == IDOK ? GE_OK : note(w, NULL);
}

/* ================= conditions in dialogs ================= */

void ca_op_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, tui_str((u16)(STR_CA_OP_ANY + row)), size);
}

int ca_op_text(CaWin *w, TuiDlg *d, int op, int id_a, const FmRange *r,
               char *buf, u16 size)
{
    char *arg;
    CaTest *t;
    int i, rc;

    rc = ch_put(buf, size, "op", ca_op_word(op));
    arg = mem_palloc(CA_ARG_MAX);
    if (arg == NULL)
        return GE_NOMEM;
    for (i = 0; i < ca_op_args(op) && rc == GE_OK; i++) {
        tui_dlg_get_text(d, id_a + i, arg, CA_ARG_MAX);
        if (op == CT_FORMULA && arg[0] != '=' && arg[0]) {
            memmove(arg + 1, arg, CA_ARG_MAX - 1);
            arg[0] = '=';
            arg[CA_ARG_MAX - 1] = 0;
        }
        if (arg[0] == 0)
            rc = GE_FORMAT;
        else
            rc = ch_put(buf, size, i ? "b" : "a", arg);
    }
    mem_pfree(arg);
    if (rc == GE_OK) {
        rc = ca_test_make(w->d->b, &t, r, buf);
        ca_test_free(t);
        i = 1;
    }
    if (rc == GE_FORMAT) {
        ca_refuse(STR_CA_BAD_TEST);
        tui_dlg_focus(d, id_a + i - 1);
    }
    return rc;
}

/* ================= checks of entries ================= */

int ca_entry_ok(CaWin *w)
{
    CaBook *b = w->d->b;
    CaRule *q;
    FmCell at;
    char say[121], warn[8];

    ca_cell_at(w, &at);
    if (ca_rule_at(b, CR_VALID, &at) == NULL)
        return 1;
    (void)ca_calculate(b);
    q = ca_rule_at(b, CR_VALID, &at);
    if (q == NULL || ca_valid_text(b, q, &at, w->text))
        return 1;
    (void)ca_word(q->text, "warn", warn, sizeof warn);
    if (!ca_word(q->text, "error", say, sizeof say) || say[0] == 0)
        gus_strlcpy(say, tui_str(STR_CA_INVALID), sizeof say);
    if (strcmp(warn, "yes") == 0)
        return tui_msgboxf(tui_str(STR_CA_CALCNAME), TUI_MB_YESNO,
                           tui_str(STR_CA_INVALID_ASK), say) == IDYES;
    tui_msgbox(tui_str(STR_CA_CALCNAME), say, TUI_MB_OK);
    return 0;
}

static int choose(CaWin *w)
{
    CaBook *b = w->d->b;
    CaRule *q;
    char **items;
    char item[80];
    FmCell at;
    CaEdit e;
    u16 n = 0;
    int i, rc = GE_CANCEL;

    ca_cell_at(w, &at);
    q = ca_rule_at(b, CR_VALID, &at);
    if (q == NULL || !ca_valid_item(b, q, 0, item, sizeof item)) {
        tui_status_msg(tui_str(STR_CA_NO_LIST));
        return GE_NOTFOUND;
    }
    items = mem_palloc(ITEMS * sizeof *items);
    if (items == NULL)
        return ca_changed_rc(w, GE_NOMEM);
    while (n < ITEMS && ca_valid_item(b, q, n, item, sizeof item)) {
        char *p = mem_palloc((u16)(strlen(item) + 1));

        if (p == NULL)
            break;
        strcpy(p, item);
        items[n++] = p;
    }
    i = n == 0 ? -1 : tui_pick(tui_str(STR_CA_CHOOSE),
                               (const char *const *)items, (int)n, 0);
    if (i >= 0) {
        ca_begin(&e, w->d->doc);
        (void)ca_type(&e, &at, items[i], NULL);
        rc = ca_changed_rc(w, ca_end(&e));
    }
    while (n > 0)
        mem_pfree(items[--n]);
    mem_pfree(items);
    return rc;
}

/* ---- the dialog ---- */

typedef struct Valid {
    CaWin *w;
    FmRange r;
    char *text;                 /* CA_PROP_MAX, the new rule; "": none */
} Valid;

static void kind_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, tui_str((u16)(STR_CA_V_ANY + row)), size);
}

/* What the fields are for, by the kind that is chosen. */
static void valid_fields(TuiDlg *d)
{
    const int kind = tui_dlg_get_sel(d, ID_CA_V_KIND);
    const int op = tui_dlg_get_sel(d, ID_CA_V_OP);
    const int cmp = kind != CV_ANY && kind != CV_LIST && kind != CV_FORMULA;
    const int n = kind == CV_FORMULA || kind == CV_LIST ? 1
        : cmp ? ca_op_args(op) : 0;

    tui_dlg_enable(d, ID_CA_V_OP, cmp);
    tui_dlg_enable(d, ID_CA_V_A, n > 0);
    tui_dlg_enable(d, ID_CA_V_B, n > 1);
    tui_dlg_set_text(d, ID_CA_V_WHAT,
                     tui_str(kind == CV_LIST ? STR_CA_V_ITEMS
                             : kind == CV_FORMULA ? STR_CA_V_TRUE
                             : STR_CA_NOTHING));
}

static int put_field(TuiDlg *d, int id, const char *key, char *buf)
{
    char text[121];

    tui_dlg_get_text(d, id, text, sizeof text);
    return text[0] ? ch_put(buf, CA_PROP_MAX, key, text) : GE_OK;
}

static int valid_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Valid *v = ctx;
    const int kind = tui_dlg_get_sel(d, ID_CA_V_KIND);
    char range[24], list[CA_ARG_MAX];
    FmRange r;
    int op, rc;

    if (msg == TUI_DM_INIT || (msg == TUI_DM_CHANGE &&
                               (id == ID_CA_V_KIND || id == ID_CA_V_OP)))
        valid_fields(d);
    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    v->text[0] = 0;
    if (kind == CV_ANY)
        return 0;
    (void)ca_range_text(v->w->d->b, &v->r, 0, 0, range, sizeof range);
    rc = ch_put(v->text, CA_PROP_MAX, "range", range);
    if (rc == GE_OK)
        rc = ch_put(v->text, CA_PROP_MAX, "kind", ca_valid_word(kind));
    if (kind == CV_LIST) {
        tui_dlg_get_text(d, ID_CA_V_A, list, sizeof list);
        if (list[0] == 0 ||
            (list[0] == '=' && ca_range_parse(v->w->d->b, list + 1,
                                              v->r.sheet, &r) != GE_OK)) {
            ca_refuse(STR_CA_BAD_LIST);
            tui_dlg_focus(d, ID_CA_V_A);
            return 1;
        }
        if (rc == GE_OK)
            rc = ch_put(v->text, CA_PROP_MAX, "list", list);
    } else {
        op = kind == CV_FORMULA ? CT_FORMULA
                                : (int)tui_dlg_get_sel(d, ID_CA_V_OP);
        rc = ca_op_text(v->w, d, op, ID_CA_V_A, &v->r, v->text, CA_PROP_MAX);
    }
    if (rc == GE_OK)
        rc = put_field(d, ID_CA_V_PROMPT, "prompt", v->text);
    if (rc == GE_OK)
        rc = put_field(d, ID_CA_V_ERROR, "error", v->text);
    if (rc == GE_OK && tui_dlg_get_check(d, ID_CA_V_WARN))
        rc = ch_put(v->text, CA_PROP_MAX, "warn", "yes");
    if (rc == GE_OK && tui_dlg_get_check(d, ID_CA_V_FILLED))
        rc = ch_put(v->text, CA_PROP_MAX, "blank", "no");
    if (rc != GE_OK && rc != GE_FORMAT)
        tui_error(tui_str(STR_CA_CANNOT_CHANGE), rc);
    return rc != GE_OK;
}

static void valid_show(TuiDlg *d, const CaRule *q)
{
    char *buf = mem_palloc(CA_PROP_MAX);
    int kind;

    if (buf == NULL)
        return;
    (void)ca_word(q->text, "kind", buf, CA_PROP_MAX);
    kind = ca_valid_find(buf);
    tui_dlg_set_sel(d, ID_CA_V_KIND, (u16)kind);
    (void)ca_word(q->text, "op", buf, CA_PROP_MAX);
    if (kind != CV_FORMULA)
        tui_dlg_set_sel(d, ID_CA_V_OP, (u16)ca_op_find(buf));
    (void)ca_word(q->text, kind == CV_LIST ? "list" : "a", buf, CA_PROP_MAX);
    tui_dlg_set_text(d, ID_CA_V_A, buf);
    (void)ca_word(q->text, "b", buf, CA_PROP_MAX);
    tui_dlg_set_text(d, ID_CA_V_B, buf);
    (void)ca_word(q->text, "prompt", buf, CA_PROP_MAX);
    tui_dlg_set_text(d, ID_CA_V_PROMPT, buf);
    (void)ca_word(q->text, "error", buf, CA_PROP_MAX);
    tui_dlg_set_text(d, ID_CA_V_ERROR, buf);
    (void)ca_word(q->text, "warn", buf, CA_PROP_MAX);
    tui_dlg_set_check(d, ID_CA_V_WARN, strcmp(buf, "yes") == 0);
    (void)ca_word(q->text, "blank", buf, CA_PROP_MAX);
    tui_dlg_set_check(d, ID_CA_V_FILLED, strcmp(buf, "no") == 0);
    mem_pfree(buf);
}

/* Gives the cells r the rule in text, or none: rules that are only about them
 * go, one that is about others, too, is overruled. */
static int valid_put(CaWin *w, const FmRange *r, const char *text)
{
    CaBook *b = w->d->b;
    CaRule *q = NULL;
    char any[40];
    CaEdit e;
    int rest = 0;

    ca_begin(&e, w->d->doc);
    while (e.rc == GE_OK &&
           (q = ca_rule_next(b, CR_VALID, r->sheet, q)) != NULL)
        if (q->r.r0 >= r->r0 && q->r.r1 <= r->r1 && q->r.c0 >= r->c0 &&
            q->r.c1 <= r->c1) {
            ca_rule_put(&e, CR_VALID, r->sheet, q->no, NULL);
            ca_flush(&e);
            q = NULL;
            rest = 0;
        } else if (q->r.r0 <= r->r1 && q->r.r1 >= r->r0 &&
                   q->r.c0 <= r->c1 && q->r.c1 >= r->c0) {
            rest = 1;
        }
    if (text[0] == 0 && rest) {
        strcpy(any, "range=");
        (void)ca_range_text(b, r, 0, 0, any + 6, 24);
        strcat(any, " kind=any");
        text = any;
    }
    if (text[0])
        ca_rule_put(&e, CR_VALID, r->sheet, ca_rule_new(b, CR_VALID,
                                                        r->sheet), text);
    return ca_changed_rc(w, ca_end(&e));
}

static int validation(CaWin *w)
{
    CaBook *b = w->d->b;
    CaRule *q;
    char range[24];
    FmCell at;
    TuiDlg *d;
    Valid v;
    int id, rc = GE_CANCEL;

    v.w = w;
    ca_sel(w, &v.r);
    ca_cell_at(w, &at);
    q = ca_rule_at(b, CR_VALID, &at);
    if (q != NULL && !w->sel)
        v.r = q->r;                     /* all of its cells */
    v.text = mem_palloc(CA_PROP_MAX);
    d = v.text == NULL ? NULL : ca_dlg_make(DLG_CA_VALID, valid_proc, &v);
    if (d == NULL) {
        mem_pfree(v.text);
        return GE_NOMEM;
    }
    v.text[0] = 0;
    (void)ca_range_text(b, &v.r, 0, 0, range, sizeof range);
    tui_dlg_set_text(d, ID_CA_V_RANGE, range);
    tui_dlg_list(d, ID_CA_V_KIND, CV_KINDS, kind_row, NULL);
    tui_dlg_list(d, ID_CA_V_OP, CT_OUTSIDE + 1, ca_op_row, NULL);
    if (q != NULL)
        valid_show(d, q);
    id = ca_dlg_run(d, "calc.validation");
    tui_dlg_free(d);
    if (id == IDOK)
        rc = valid_put(w, &v.r, v.text);
    mem_pfree(v.text);
    return rc;
}

/* ================= protection ================= */

static int protect(CaWin *w, const char *arg)
{
    CaBook *b = w->d->b;
    const char *was = ca_prop(b, w->sheet, "protect");
    char pass[41], text[CA_PROT_MAX];
    TuiDlg *d;
    CaEdit e;
    int id;

    pass[0] = 0;
    if (arg != NULL) {
        gus_strlcpy(pass, arg, sizeof pass);
    } else if (was == NULL || !ca_protect_opens(was, "")) {
        d = ca_dlg_make((u16)(was != NULL ? DLG_CA_UNPROTECT
                                          : DLG_CA_PROTECT), NULL, NULL);
        if (d == NULL)
            return GE_NOMEM;
        id = ca_dlg_run(d, "calc.protection");
        tui_dlg_get_text(d, ID_CA_PASSWORD, pass, sizeof pass);
        tui_dlg_free(d);
        if (id != IDOK)
            return GE_CANCEL;
    }
    if (was != NULL && !ca_protect_opens(was, pass)) {
        ca_refuse(STR_CA_WRONG_PASS);
        return GE_PERM;
    }
    ca_protect_text(text, pass);
    ca_begin(&e, w->d->doc);
    e.force = 1;
    ca_set_prop(&e, w->sheet, "protect", was != NULL ? NULL : text);
    id = ca_changed_rc(w, ca_end(&e));
    if (id == GE_OK)
        tui_status_msg(tui_str(was != NULL ? STR_CA_PROT_OFF
                                           : STR_CA_PROT_ON));
    w->line_due = 1;                    /* hidden formulas */
    return id;
}

/* ================= commands ================= */

int ca_note_command(CaWin *w, u16 cmd, const TuiArg *arg)
{
    FmCell at;

    switch (cmd) {
    case CMD_CALC_NOTE:
        return note(w, arg != NULL ? arg->str : NULL);
    case CMD_CALC_NOTE_DELETE:
        ca_cell_at(w, &at);
        if (ca_rule_at(w->d->b, CR_NOTE, &at) == NULL) {
            tui_status_msg(tui_str(STR_CA_NOTE_HERE));
            return GE_NOTFOUND;
        }
        return note_put(w, &at, NULL);
    case CMD_CALC_NOTE_LIST:
        return note_list(w);
    case CMD_CALC_VALIDATION:
        return validation(w);
    case CMD_CALC_CHOOSE:
        return choose(w);
    case CMD_CALC_MARKS:
        ca_marks(w);
        return GE_OK;
    case CMD_CALC_PROTECT:
        return protect(w, arg != NULL ? arg->str : NULL);
    }
    return GE_UNSUPPORTED;
}
