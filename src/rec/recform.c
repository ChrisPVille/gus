/* recform.c -- a dialog for a record, made from its schema, and the window
 * for texts of several lines. */
#include "rec_int.h"
#include "gusedit.h"
#include "docpres.h"
#include "gusos.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define MOST 32                 /* fields of a form */
#define LABEL_W 12
#define ID_FIELD 5000           /* + place in the form */
#define ID_BUTTON 5100          /* of a memo or a reference */
#define ID_MARK 5200            /* a colleague in a field */
#define EDIT_MAX 255
#define PICK_W 7                /* width of the button for a reference */

typedef struct Form {
    const RecForm *f;
    RecDraft *r;
    u8 field[MOST];
    const RecField *info[MOST];
    int n;
    char buf[EDIT_MAX + 1];
    char now[EDIT_MAX + 1];
    TuiDlg *d;
} Form;

static Form *open_form;         /* the one of a shared document, or NULL */

static const RecField *info(const Form *m, int i)
{
    return rec_field_info(m->r->set, m->field[i]);
}

/* ================= values ================= */

/* A value as a field shows it: one line. */
static void shown(const Form *m, int i, char *buf)
{
    char *p;

    rec_draft_get(m->r, m->field[i], buf, EDIT_MAX + 1);
    for (p = buf; *p; p++)
        if (*p == '\n' || *p == '\t')
            *p = ' ';
}

/* Rows of the list of a choice: none, and the words. ctx is an entry of
 * Form.info. */
static void choice_row(void *ctx, u16 row, char *buf, u16 size)
{
    const RecField *f = *(const RecField *const *)ctx;

    if (row == 0)
        gus_strlcpy(buf, tui_str(STR_REC_NONE), size);
    else
        rec_num_text(REC_T_CHOICE, f->args, (i32)row - 1, buf, size);
}

static u16 choices(const RecField *f)
{
    const char *p;
    u16 n = 1;

    for (p = f->args; *p; p++)
        n = (u16)(n + (*p == '|'));
    return (u16)(*f->args ? n : 0);
}

static void fill(TuiDlg *d, Form *m, int i)
{
    const RecField *f = info(m, i);
    char buf[EDIT_MAX + 1];
    int id = ID_FIELD + i;
    i32 v;

    shown(m, i, buf);
    switch (f->type) {
    case REC_T_BOOL:
        tui_dlg_set_check(d, id, buf[0] != 0);
        break;
    case REC_T_CHOICE:
        tui_dlg_list(d, id, (u16)(choices(f) + 1), choice_row,
                     &m->info[i]);
        tui_dlg_set_sel(d, id, (u16)(rec_num_parse(REC_T_CHOICE, f->args, buf,
                                                   &v) ? v + 1 : 0));
        break;
    default:
        tui_dlg_set_text(d, id, buf);
        break;
    }
}

/* What the control has now, as fill() would have shown it. */
static void read_ctl(TuiDlg *d, Form *m, int i, char *buf)
{
    const RecField *f = info(m, i);
    int id = ID_FIELD + i;
    u16 row;

    buf[0] = 0;
    switch (f->type) {
    case REC_T_BOOL:
        gus_strlcpy(buf, tui_dlg_get_check(d, id) ? "1" : "", 2);
        break;
    case REC_T_CHOICE:
        row = tui_dlg_get_sel(d, id);
        if (row > 0)
            choice_row(&m->info[i], row, buf, EDIT_MAX + 1);
        break;
    default:
        tui_dlg_get_text(d, id, buf, EDIT_MAX + 1);
        break;
    }
}

/* 1 for a day that is long ago, as a birthday: then the examples are, too. */
static int long_ago(const RecField *f)
{
    return strcmp(f->name, "bday") == 0 || strcmp(f->name, "anniv") == 0;
}

static int refuse(TuiDlg *d, const Form *m, int i, int type)
{
    u16 why = (u16)(type < 0 ? STR_REC_TOO_LONG
                    : type == REC_T_DATE && long_ago(info(m, i))
                        ? STR_REC_BAD_DAY
                    : type == REC_T_DATE ? STR_REC_BAD_DATE
                    : type == REC_T_TIME ? STR_REC_BAD_TIME
                    : type == REC_T_STAMP ? STR_REC_BAD_STAMP
                    : STR_REC_BAD_NUM);

    tui_msgboxf(d->title, TUI_MB_OK, tui_str(why), info(m, i)->label);
    tui_dlg_focus(d, ID_FIELD + i);
    return 0;
}

/* Puts what was changed into the draft. Returns 0 after telling the user
 * what is wrong. What was not touched stays as it is, even if a field cannot
 * show it. */
static int take(TuiDlg *d, Form *m)
{
    const RecField *f;
    i32 v, w;
    int i;

    for (i = 0; i < m->n; i++) {
        f = info(m, i);
        if (f->type == REC_T_MEMO)
            continue;
        shown(m, i, m->now);
        read_ctl(d, m, i, m->buf);
        if (strcmp(m->now, m->buf) == 0 ||
            (f->type == REC_T_CHOICE && !m->buf[0] &&
             !rec_num_parse(REC_T_CHOICE, f->args, m->now, &v)) ||
            (f->type == REC_T_CHOICE &&
             rec_num_parse(REC_T_CHOICE, f->args, m->now, &v) &&
             rec_num_parse(REC_T_CHOICE, f->args, m->buf, &w) && v == w))
            continue;
        if (rec_check(f, m->buf, tui_today(), m->buf, sizeof m->buf) != GE_OK)
            return refuse(d, m, i, f->type);
        if (rec_draft_set(m->r, m->field[i], m->buf) != GE_OK)
            return refuse(d, m, i, -1);
    }
    return m->f->check == NULL || m->f->check(m->f->ctx, m->r);
}

/* ================= colleagues ================= */

void rec_form_peers(void)
{
    Form *m = open_form;
    char buf[2];
    int i;

    buf[1] = 0;
    for (i = 0; i < m->n; i++) {
        buf[0] = (char)(rec_peer_mark(m->f->doc, m->r->id, 1UL + m->field[i]) &
                        ~TUI_EDGE_MORE);
        tui_dlg_set_text(m->d, ID_MARK + i, buf);
    }
}

void rec_form_place(DocPlace *own)
{
    const Form *m = open_form;
    int id;

    own->at[0] = m->r->id;
    own->at[1] = 0;
    id = m->d->focus >= 0 ? (int)m->d->ctl[m->d->focus].id : 0;
    if (id >= ID_BUTTON && id < ID_BUTTON + m->n)
        id -= ID_BUTTON - ID_FIELD;
    if (id >= ID_FIELD && id < ID_FIELD + m->n)
        own->at[1] = 1UL + m->field[id - ID_FIELD];
}

/* ================= the dialog ================= */

static void edit_memo(TuiDlg *d, Form *m, int i)
{
    char *text = (char *)mem_palloc(REC_TEXT_MAX + 1);

    if (text == NULL) {
        tui_error(tui_str(STR_REC_CANNOT_FORM), GE_NOMEM);
        return;
    }
    rec_draft_get(m->r, m->field[i], text, REC_TEXT_MAX + 1);
    if (rec_memo_edit(info(m, i)->label, text, REC_TEXT_MAX + 1) == IDOK) {
        if (rec_draft_set(m->r, m->field[i], text) != GE_OK)
            refuse(d, m, i, -1);
        fill(d, m, i);
    }
    mem_pfree(text);
}

static int form_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Form *m = (Form *)ctx;
    int i = id - ID_BUTTON;

    if (msg == TUI_DM_INIT)
        for (i = 0; i < m->n; i++)
            fill(d, m, i);
    if (msg != TUI_DM_BUTTON)
        return 0;
    if (id == IDOK)
        return !take(d, m);
    if (i < 0 || i >= m->n)
        return 0;
    if (info(m, i)->type == REC_T_MEMO) {
        edit_memo(d, m, i);
    } else {
        tui_dlg_get_text(d, ID_FIELD + i, m->buf, sizeof m->buf);
        if (m->f->pick(m->f->ctx, m->field[i], m->buf, sizeof m->buf))
            tui_dlg_set_text(d, ID_FIELD + i, m->buf);
        tui_dlg_focus(d, ID_FIELD + i);
    }
    return 1;
}

static ResCtl *add(ResCtl *c, int kind, int id, int x, int y, int w,
                   const char *label)
{
    c->kind = (u8)kind;
    c->id = (u16)id;
    c->x = (u8)x;
    c->y = (u8)y;
    c->w = (u8)w;
    c->h = 1;
    c->label = label;
    return c + 1;
}

/* The controls of field i in a column that is w wide. */
static ResCtl *add_field(ResCtl *c, const Form *m, int i, int x, int y, int w)
{
    const RecField *f = info(m, i);
    int at = x + LABEL_W + 1, wide = w - LABEL_W - 1, id = ID_FIELD + i;
    int pick = f->type == REC_T_REF && m->f->pick != NULL;

    if (f->type == REC_T_BOOL)
        return add(c, RC_CHECK, id, at, y, wide, f->label);
    if (f->type == REC_T_MEMO) {
        c = add(c, RC_BUTTON, ID_BUTTON + i, x, y, LABEL_W, f->label);
        return add(c, RC_TEXT, id, at, y, wide, "");
    }
    c = add(c, RC_LABEL, 0, x, y, LABEL_W, f->label);
    if (f->type == REC_T_CHOICE)
        return add(c, RC_COMBO, id, at, y, wide, "");
    c = add(c, RC_EDIT, id, at, y, wide - (pick ? PICK_W + 1 : 0), "");
    c[-1].max = EDIT_MAX;
    if (pick)
        c = add(c, RC_BUTTON, ID_BUTTON + i, x + w - PICK_W, y, PICK_W,
                tui_str(STR_REC_MORE));
    return c;
}

int rec_form_run(const RecForm *f, RecDraft *r)
{
    int most = rec_field_count(r->set), rows, cols, i, w, id = IDCANCEL;
    const int shared = f->doc != NULL && doc_share(f->doc) != 0;
    Form *m = (Form *)mem_pcalloc(sizeof *m);
    ResCtl *ctl, *c;
    const char *topic;
    TuiDlg *d = NULL;
    ResDlg rd;

    if (f->fields != NULL)
        most = f->nfields;
    else
        for (most = i = 0; i < rec_field_count(r->set); i++)
            most += !rec_hidden(rec_field_info(r->set, i));
    ctl = (ResCtl *)mem_pcalloc((u16)((3 * MOST + 2) * sizeof *ctl));
    if (m != NULL && ctl != NULL) {
        m->f = f;
        m->r = r;
        m->n = GUS_MIN(most, MOST);
        for (i = w = 0; i < m->n; i++, w++) {
            while (f->fields == NULL && rec_hidden(rec_field_info(r->set, w)))
                w++;
            m->field[i] = (u8)(f->fields != NULL ? f->fields[i] : w);
            m->info[i] = info(m, i);
        }
        cols = m->n > scr_rows() - 9 ? 2 : 1;
        rows = (m->n + cols - 1) / cols;
        w = cols == 2 ? 36 : 52;
        c = ctl;
        for (i = 0; i < m->n; i++)
            c = add_field(c, m, i, 2 + i / rows * (w + 2), 1 + i % rows, w);
        for (i = 0; i < m->n && shared; i++)
            c = add(c, RC_TEXT, ID_MARK + i, 1 + i / rows * (w + 2), 1 + i % rows, 1,
                    "");
        memset(&rd, 0, sizeof rd);
        rd.title = f->title;
        rd.w = (u8)(cols * (w + 2) + 4);
        rd.h = (u8)(rows + 5);
        c = add(c, RC_BUTTON, IDOK, rd.w / 2 - 13, rows + 2, 10,
                tui_str(STR_REC_OK));
        c[-1].flags = RCF_DEFAULT;
        c = add(c, RC_BUTTON, IDCANCEL, rd.w / 2 + 1, rows + 2, 10,
                tui_str(STR_REC_CANCEL));
        rd.count = (u16)(c - ctl);
        d = tui_dlg_build(&rd, ctl, form_proc, m);
    }
    if (d == NULL) {
        tui_error(tui_str(STR_REC_CANNOT_FORM), GE_NOMEM);
    } else {
        for (i = 0; i < m->n; i++)
            if (m->field[i] == f->first)
                tui_dlg_focus(d, info(m, i)->type == REC_T_MEMO
                              ? ID_BUTTON + i : ID_FIELD + i);
        topic = tui_help_context(f->topic);
        m->d = d;
        if (shared) {
            open_form = m;
            rec_form_doc = f->doc;
            rec_form_peers();
        }
        id = tui_dlg_run(d);
        open_form = NULL;
        rec_form_doc = NULL;
        tui_help_context(topic);
    }
    tui_dlg_free(d);
    mem_pfree(ctl);
    mem_pfree(m);
    return id;
}

/* ================= texts of several lines ================= */

typedef struct Memo {
    TuiModal m;                 /* first */
    TuiWin *win;
    EdView *v;
    u8 keep;
} Memo;

static void memo_paint(TuiWin *w)
{
    ed_paint(((Memo *)tui_win_data(w))->v);
}

static int memo_event(TuiWin *w, const TuiEvent *ev)
{
    Memo *e = (Memo *)tui_win_data(w);
    char key[3][12], buf[100];

    if (e->v == NULL)
        return 0;
    if (ev->type == TUI_EV_FOCUS) {
        tui_key_label(CMD_FILE_SAVE, KC_EDIT, key[0], sizeof key[0]);
        tui_key_label(CMD_WINDOW_CLOSE, KC_EDIT, key[1], sizeof key[1]);
        tui_key_label(CMD_APP_MENU, KC_EDIT, key[2], sizeof key[2]);
        gus_fmt(buf, sizeof buf, tui_str(STR_REC_MEMO_HINT), key[0], key[1],
                key[2]);
        tui_status_hint(buf);
    }
    if (ev->type == TUI_EV_BLUR)
        tui_status_hint("");
    if (ev->type == TUI_EV_RESIZE)
        ed_place(e->v, w, 0, 0, tui_win_width(w), tui_win_height(w));
    return ed_event(e->v, ev);
}

/* Commands that have their usual meaning in the window. */
static int passes_on(u16 cmd)
{
    return cmd == CMD_APP_MENU || cmd == CMD_APP_HELP ||
        cmd == CMD_APP_REDRAW;
}

/* The window works alone, like a dialog: other commands do nothing. */
static int memo_command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    Memo *e = (Memo *)tui_win_data(w);
    int id;

    if (passes_on(cmd))
        return GE_UNSUPPORTED;
    if (cmd == CMD_FILE_SAVE || cmd == CMD_WINDOW_CLOSE ||
        cmd == CMD_FILE_CLOSE) {
        e->keep = 1;
        if (cmd != CMD_FILE_SAVE && (ed_cmd_state(e->v, CMD_EDIT_UNDO) &
                                     TUI_CS_ENABLED)) {
            id = tui_msgbox(tui_win_title(w), tui_str(STR_REC_MEMO_ASK),
                            TUI_MB_YESNOCANCEL);
            if (id == IDCANCEL)
                return GE_OK;
            e->keep = id == IDYES;
        }
        e->m.done = 1;
        return GE_OK;
    }
    if (ed_command(e->v, cmd, arg) == GE_UNSUPPORTED)
        scr_bell();
    return GE_OK;
}

static u8 memo_state(TuiWin *w, u16 cmd)
{
    u8 st;

    if (passes_on(cmd))
        return TUI_CS_UNKNOWN;
    if (cmd == CMD_FILE_SAVE || cmd == CMD_WINDOW_CLOSE)
        return TUI_CS_ENABLED;
    st = ed_cmd_state(((Memo *)tui_win_data(w))->v, cmd);
    return (u8)(st == TUI_CS_UNKNOWN ? 0 : st);
}

static int memo_idle(TuiWin *w)
{
    return ed_idle(((Memo *)tui_win_data(w))->v);
}

static const TuiWinClass memo_class = {
    "memo", KC_EDIT, MENU_MEMO, memo_paint, memo_event, memo_command,
    memo_state, NULL, NULL, memo_idle
};

/* Keys take their normal way; the mouse only inside the window. */
static int memo_modal(TuiModal *m, const ScrEvent *ev)
{
    const TuiWin *w = ((Memo *)m)->win;

    return ev->type == SCR_EV_MOUSE &&
        (ev->x < w->x || ev->x >= w->x + w->w || ev->y < w->y ||
         ev->y >= w->y + w->h);
}

/* Runs the editor on a document. Returns 1 if its text is to be kept. */
static int run_memo(const char *title, Doc *d, const GssSheet *sheet)
{
    Memo e;
    ScrRect a;
    int w, h, dialogs;

    memset(&e, 0, sizeof e);
    if (ed_new(&e.v, d, sheet) != GE_OK)
        return -1;
    e.m.event = memo_modal;
    e.m.through = 1;
    tui_work_area(&a);
    /* Enter is a new line here, not the OK of the dialog below. */
    dialogs = tui_status_dialogs(0);
    w = GUS_MIN(a.x1 - a.x0 - 4, 70);
    h = GUS_MIN(a.y1 - a.y0 - 2, 16);
    e.win = tui_win_open(&memo_class, title, a.x0 + (a.x1 - a.x0 - w) / 2,
                         a.y0 + (a.y1 - a.y0 - h) / 2, w, h,
                         TW_POPUP | TW_DOC | TW_TICK, &e);
    if (e.win == NULL) {
        (void)tui_status_dialogs(dialogs);
        ed_free(e.v);
        return -1;
    }
    ed_place(e.v, e.win, 0, 0, tui_win_width(e.win), tui_win_height(e.win));
    tui_modal_run(&e.m);
    tui_win_destroy(e.win);
    (void)tui_status_dialogs(dialogs);
    ed_free(e.v);
    return e.keep;
}

/* Fills an empty document. A line and the end of one are inserted apart. */
static int load_memo(TxStore *t, const char *text)
{
    const char *p;
    u32 pos = 0;
    u16 n;
    int rc = GE_OK;

    for (; *text && rc == GE_OK; text += n, pos += n) {
        for (p = text; *p && *p != '\n' && p - text < TX_CHUNK; p++)
            ;
        n = (u16)GUS_MAX(p - text, 1);
        rc = tx_insert(t, pos, (const u8 *)text, n, 0);
    }
    return rc;
}

int rec_memo_edit(const char *title, char *text, u16 size)
{
    Doc *d = NULL;
    GssSheet *sheet = NULL;
    TxStore *t;
    u32 len;
    int rc = doc_open(&d, &ed_doctype_write, NULL, DOC_CREATE, NULL), keep;
    int id = IDCANCEL;

    if (rc == GE_OK)
        rc = gss_new(&sheet);
    if (rc == GE_OK) {
        t = ((TxDoc *)doc_model(d))->text;
        rc = load_memo(t, text);
        keep = rc == GE_OK ? run_memo(title, d, sheet) : 0;
        if (keep < 0)
            rc = GE_NOMEM;
        if (keep > 0) {
            len = tx_len(t) - 1;        /* without the last paragraph mark */
            if (len >= size) {
                rc = GE_TOOBIG;
            } else {
                len = tx_read(t, 0, (u8 *)text, (u16)len);
                text[len] = 0;
                id = IDOK;
            }
        }
    }
    gss_free(sheet);
    if (d != NULL)
        doc_discard(d);
    if (rc != GE_OK)
        tui_error(tui_str(STR_REC_CANNOT_FORM), rc);
    return id;
}
