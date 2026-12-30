/* wrmui.c -- the dialogs of mail merge (WR-26). */
#include "wr_int.h"
#include "gusrec.h"             /* envelopes, where the user's book is */
#include "appprint.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define LOOK_WIDTH 68           /* of a line in the preview */
#define LOOK_TEXT 6000U
#define LOOK_LINES 250

typedef struct Look {           /* the text for a record, as lines */
    WrSource *s;
    const TxDoc *form;
    u16 row, n;
    u16 at[LOOK_LINES];
    char text[LOOK_TEXT];
} Look;

static struct {                 /* kept while the program runs */
    u8 kind, across, down, size;
} last = { WR_MP_LETTERS, 3, 8, 0 };

static WrSource *data;          /* of the dialog that is open */
static struct {
    TuiDlg *d;                  /* its records are being counted, or NULL */
    char text[32];
} counting;

/* ================= the data ================= */

static void refuse(u16 text)
{
    tui_msgbox(tui_str(STR_WR_MERGE), tui_str(text), TUI_MB_OK);
}

/* The document remembers its data; a new one gets the user's own contacts. */
static void open_first(const WrDoc *d)
{
    const char *name = tx_prop_get(d->tx, "data");
    char path[GUS_PATH_MAX];
    int rc = name != NULL
        ? wr_rel_path(path, sizeof path, doc_path(d->doc), name)
        : rec_default_path(path, sizeof path, "cards.grf");

    data = NULL;
    if (rc == GE_OK)
        rc = wr_src_open(&data, path);
    if (rc != GE_OK && name != NULL)
        wr_error(STR_WR_M_CANNOT, os_path_base(name), rc);
}

/* Asks for a file. 1: there is another one. */
static int choose_data(WrDoc *d)
{
    char path[GUS_PATH_MAX];
    WrSource *s;
    int join = 0, rc;

    if (data != NULL)
        gus_strlcpy(path, data->path, sizeof path);
    else
        wr_doc_path_for(d, path, sizeof path, "csv");
    if (tui_file_dialog(tui_str(STR_WR_MERGE), path, sizeof path, "grf;csv",
                        TUI_FD_OPEN) != IDOK)
        return 0;
    rc = wr_src_open(&s, path);
    if (rc != GE_OK) {
        wr_error(STR_WR_M_CANNOT, os_path_base(path), rc);
        return 0;
    }
    wr_src_close(data);
    data = s;
    if (!doc_read_only(d->doc)) {
        rc = wr_set_prop(d, "data", wr_rel_name(doc_path(d->doc), s->path),
                         &join);
        doc_undo_break(d->doc);
    }
    return 1;
}

/* Rows of the list of fields. */
static void field_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *s = wr_src_name(data, row);

    (void)ctx;
    gus_strlcpy(buf, s != NULL ? s : "", size);
}

/* The same behind "(all)", with what the kind knows besides. */
static void where_row(void *ctx, u16 row, char *buf, u16 size)
{
    if (row == 0)
        gus_strlcpy(buf, tui_str(STR_WR_M_ALL), size);
    else if (row > data->nfields)
        gus_strlcpy(buf, tui_str(STR_WR_M_GROUP), size);
    else
        field_row(ctx, (u16)(row - 1), buf, size);
}

static void size_row(void *ctx, u16 row, char *buf, u16 size)
{
    PrLen w, h;
    const char *s = rec_envelope((int)row, &w, &h);

    (void)ctx;
    gus_strlcpy(buf, s != NULL ? s : "", size);
}

static void show_count(TuiDlg *d)
{
    char buf[80];

    buf[0] = 0;
    if (data != NULL)
        gus_fmt(buf, sizeof buf, tui_str(data->shown ? STR_WR_M_SHOWN
                                                     : STR_WR_M_COUNT),
                (unsigned)data->rows, (unsigned)data->all);
    tui_dlg_set_text(d, ID_WR_M_COUNT, buf);
}

static void show_data(TuiDlg *d)
{
    const u16 n = data != NULL ? data->nfields : 0;

    tui_dlg_set_text(d, ID_WR_M_DATA, data != NULL
                     ? os_path_base(data->path) : tui_str(STR_WR_M_NONE));
    tui_dlg_list(d, ID_WR_M_FIELDS, n, field_row, NULL);
    tui_dlg_list(d, ID_WR_M_WHERE, data == NULL ? (u16)0
                 : (u16)(n + 1 + (data->kind->pick != NULL)), where_row,
                 NULL);
    show_count(d);
}

/* ================= fields in the document ================= */

int wr_merge_field(WrWin *w, const char *name)
{
    const TxStore *t = w->d->tx->text;
    char code[64];
    TuiDlg *d;
    u32 a, b, pos = ed_pos(w->v);
    int id = IDOK;

    if (!wr_can_edit(w))
        return GE_PERM;
    gus_strlcpy(code, WR_MERGE, sizeof code);
    if (name != NULL) {
        gus_strlcat(code, name, sizeof code);
    } else {
        open_first(w->d);
        if (data == NULL && !choose_data(w->d))
            return GE_CANCEL;
        d = tui_dlg_create(DLG_WR_MFIELD, NULL, NULL);
        if (d != NULL) {
            tui_dlg_list(d, ID_WR_M_FIELDS, data->nfields, field_row, NULL);
            id = tui_dlg_run(d);
            name = wr_src_name(data, tui_dlg_get_sel(d, ID_WR_M_FIELDS));
            gus_strlcat(code, name != NULL ? name : "", sizeof code);
            tui_dlg_free(d);
        }
        wr_src_close(data);
        data = NULL;
        if (d == NULL || id != IDOK)
            return d == NULL ? GE_NOMEM : GE_CANCEL;
    }
    if (ed_get_selection(w->v, &a, &b))
        pos = b;
    if (pos > 0 && (tx_attr(t, pos - 1) & TXA_FIELD) &&
        tx_char(t, pos - 1) != '\n')
        pos = tx_part_end(t, pos - 1, TXA_FIELD);
    ed_goto(w->v, pos);
    return ed_replace_selection(w->v, (const u8 *)code, (u16)strlen(code),
                                TXA_FIELD | TXA_FIELD_1);
}

/* ================= the preview ================= */

static int lay_out(Look *k)
{
    TxDoc *tx;
    IoWr w;
    u16 i;
    int rc = wr_merge_one(&tx, k->form, k->s, k->row);

    k->n = 0;
    if (rc != GE_OK)
        return rc;
    io_wr_mem(&w, (u8 *)k->text, LOOK_TEXT - 1);
    (void)tx_txt_save(tx, &w, LOOK_WIDTH, 0);
    tx_doc_free(tx);
    k->text[w.len] = 0;
    for (i = 0; i < w.len && k->n < LOOK_LINES; i++) {
        k->at[k->n++] = i;
        while (i < w.len && k->text[i] != '\n')
            i++;
        k->text[i] = 0;
    }
    return GE_OK;
}

static void look_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Look *k = (const Look *)ctx;

    gus_strlcpy(buf, row < k->n ? k->text + k->at[row] : "", size);
}

static void show_look(TuiDlg *d, Look *k)
{
    char buf[60];

    if (lay_out(k) != GE_OK)
        return;
    gus_fmt(buf, sizeof buf, tui_str(STR_WR_M_RECORD), (unsigned)k->row + 1,
            (unsigned)k->s->rows);
    tui_dlg_set_text(d, ID_WR_M_RECORD, buf);
    tui_dlg_list(d, ID_WR_M_LINES, k->n, look_row, k);
    tui_dlg_enable(d, ID_WR_M_BACK, k->row > 0);
    tui_dlg_enable(d, IDOK, k->row + 1 < k->s->rows);
}

static int look_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Look *k = (Look *)ctx;

    if (msg != TUI_DM_BUTTON || id == IDCANCEL)
        return 0;
    if (id == IDOK && k->row + 1 < k->s->rows)
        k->row++;
    else if (id == ID_WR_M_BACK && k->row > 0)
        k->row--;
    show_look(d, k);
    return 1;
}

static void look(const WrDoc *doc)
{
    Look *k = (Look *)mem_pcalloc(sizeof *k);
    TuiDlg *d = k != NULL ? tui_dlg_create(DLG_WR_MLOOK, look_proc, k) : NULL;

    if (d != NULL) {
        k->s = data;
        k->form = doc->tx;
        show_look(d, k);
        (void)tui_dlg_run(d);
    } else {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
    }
    tui_dlg_free(d);
    mem_pfree(k);
}

/* ================= output ================= */

/* One document with all texts, to be looked through. */
static int make_document(const WrDoc *form)
{
    const u16 n = data->rows;
    TxDoc *plain = NULL, *tx;
    WrDoc *d = NULL;
    int rc;

    tui_progress_begin(tui_str(STR_WR_MERGE), tui_str(STR_WR_M_WORKING));
    rc = wr_viewed(&plain, form->tx, TXV_ACCEPTED, 0, NULL);
    if (rc == GE_OK) {
        rc = wr_merge_all(&tx, plain, data, tui_progress_update);
        tx_doc_free(plain);
    }
    tui_progress_end();
    if (rc == GE_OK)
        rc = wr_doc_adopt(&d, tx, "", 0);
    if (rc == GE_CANCEL)
        return rc;
    if (rc != GE_OK) {
        tui_error(tui_str(STR_WR_M_CANNOT_DO), rc);
        return rc;
    }
    rc = wr_show(d, rc, tui_str(STR_WR_NEW), NULL);
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_WR_M_MADE), (unsigned)n);
    return rc;
}

/* Into the queue of the printer, or to a file. The job takes the data. */
static int print(const WrDoc *form, int to_file)
{
    char path[GUS_PATH_MAX], name[OS_NAME_MAX];
    WrMergeOut how;
    AppPrint p;
    int fmt = wr_print_format(), rc;

    memset(&p, 0, sizeof p);
    if (to_file) {
        wr_doc_path_for(form, path, sizeof path, "pdf");
        if (tui_file_dialog(tui_str(STR_WR_MERGE), path, sizeof path,
                            "pdf;ps;pcl;prn", TUI_FD_SAVE) != IDOK)
            return GE_CANCEL;
        fmt = wr_format_of(path);
        if (fmt < WF_PS)
            fmt = WF_PDF;
        p.path = path;
    } else if (*app_setting("printer", "")) {
        p.printer = app_setting("printer", "");
    }
    how.kind = last.kind;
    how.across = last.across;
    how.down = last.down;
    how.envelope = last.size;
    rc = wr_mjob_new(&p.ctx, form->tx, doc_path(form->doc), data, &how);
    data = NULL;
    if (rc == GE_OK) {
        wr_doc_name(form, name, sizeof name);
        p.name = name;
        p.drv = wr_driver(fmt);
        p.begin = wr_mjob_begin;
        p.step = wr_mjob_step;
        p.pages = wr_mjob_pages;
        p.release = wr_mjob_free;
        rc = app_print_start(&p);
    }
    if (rc != GE_OK)
        tui_error(tui_str(STR_WR_M_CANNOT_DO), rc);
    return rc;
}

/* ================= the dialog ================= */

#define SLICE_MS 18

static int count_idle(void *ctx)
{
    (void)ctx;
    if (counting.d == NULL || data == NULL)
        return 0;
    if (wr_src_more(data, SLICE_MS))
        return 1;
    show_count(counting.d);
    counting.d = NULL;
    return 0;
}

/* The number of records, after another choice of them. */
static void count(TuiDlg *d)
{
    char field[64];
    const u16 row = tui_dlg_get_sel(d, ID_WR_M_WHERE);

    if (data == NULL)
        return;
    where_row(NULL, row, field, sizeof field);
    tui_dlg_get_text(d, ID_WR_M_TEXT, counting.text, sizeof counting.text);
    (void)wr_src_pick(data, field, row > 0 ? counting.text : "");
    counting.d = d;
    if (count_idle(NULL))
        tui_dlg_set_text(d, ID_WR_M_COUNT, "");
}

/* Takes over which records are wanted. 0: a message was shown. */
static int take_where(TuiDlg *d)
{
    char field[64], text[32];
    const u16 row = tui_dlg_get_sel(d, ID_WR_M_WHERE);
    int rc;

    counting.d = NULL;

    if (data == NULL) {
        refuse(STR_WR_M_NODATA);
        return 0;
    }
    where_row(NULL, row, field, sizeof field);
    tui_dlg_get_text(d, ID_WR_M_TEXT, text, sizeof text);
    rc = wr_src_where(data, field, row > 0 ? text : "");
    show_count(d);
    if (rc != GE_OK)
        tui_error(tui_str(STR_WR_M_CANNOT_DO), rc);
    else if (data->rows == 0)
        refuse(STR_WR_M_NOROWS);
    return rc == GE_OK && data->rows > 0;
}

/* Whether the fields of the document are in the data. */
static int fields_fit(const WrDoc *doc)
{
    char name[64];
    const int n = wr_merge_check(doc->tx, data, name, sizeof name);

    if (n < 0) {
        refuse(STR_WR_M_NOFIELD);
        return 0;
    }
    return n == 0 || tui_msgboxf(tui_str(STR_WR_MERGE), TUI_MB_YESNO,
                                 tui_str(STR_WR_M_UNKNOWN), name) == IDYES;
}

static int take_how(TuiDlg *d)
{
    i32 a = 1, n = 1;
    const int id = tui_dlg_get_radio(d, ID_WR_M_LETTERS);

    last.kind = (u8)(id == ID_WR_M_LABELS ? WR_MP_LABELS
                     : id == ID_WR_M_ENVELOPES ? WR_MP_ENVELOPES
                                               : WR_MP_LETTERS);
    last.size = (u8)tui_dlg_get_sel(d, ID_WR_M_SIZE);
    if (last.kind == WR_MP_LABELS &&
        (!tui_dlg_get_num(d, ID_WR_M_ACROSS, &a) || a < 1 || a > 9 ||
         !tui_dlg_get_num(d, ID_WR_M_DOWN, &n) || n < 1 || n > 30)) {
        refuse(STR_WR_M_GRID);
        tui_dlg_focus(d, ID_WR_M_ACROSS);
        return 0;
    }
    if (last.kind == WR_MP_LABELS) {
        last.across = (u8)a;
        last.down = (u8)n;
    }
    return 1;
}

static int merge_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    WrWin *w = (WrWin *)ctx;

    if (msg == TUI_DM_CHANGE && (id == ID_WR_M_ACROSS || id == ID_WR_M_DOWN))
        tui_dlg_set_radio(d, ID_WR_M_LABELS);
    if (msg == TUI_DM_CHANGE && id == ID_WR_M_SIZE)
        tui_dlg_set_radio(d, ID_WR_M_ENVELOPES);
    if (msg == TUI_DM_CHANGE && (id == ID_WR_M_WHERE || id == ID_WR_M_TEXT))
        count(d);
    if (msg == TUI_DM_ACTIVATE && id == ID_WR_M_FIELDS)
        id = ID_WR_M_INSERT;
    else if (msg != TUI_DM_BUTTON || id == IDCANCEL)
        return 0;
    switch (id) {
    case ID_WR_M_FILE:
        if (choose_data(w->d)) {
            show_data(d);
            count(d);
        }
        return 1;
    case ID_WR_M_INSERT:
        if (data == NULL)
            refuse(STR_WR_M_NODATA);
        else
            (void)wr_merge_field(w, wr_src_name(data,
                                 tui_dlg_get_sel(d, ID_WR_M_FIELDS)));
        return 1;
    }
    if (!take_where(d) || !fields_fit(w->d) || !take_how(d))
        return 1;
    if (id == IDOK) {
        look(w->d);
        return 1;
    }
    tui_dlg_end(d, id);
    return 1;
}

int wr_merge_dialog(WrWin *w)
{
    TuiDlg *d = tui_dlg_create(DLG_WR_MERGE, merge_proc, w);
    const char *topic;
    PrLen a, b;
    u16 n;
    int id, rc = GE_CANCEL;

    if (d == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return GE_NOMEM;
    }
    open_first(w->d);
    show_data(d);
    for (n = 0; rec_envelope((int)n, &a, &b) != NULL; n++)
        ;
    tui_dlg_list(d, ID_WR_M_SIZE, n, size_row, NULL);
    tui_dlg_set_sel(d, ID_WR_M_SIZE, last.size);
    tui_dlg_set_num(d, ID_WR_M_ACROSS, last.across);
    tui_dlg_set_num(d, ID_WR_M_DOWN, last.down);
    tui_dlg_set_radio(d, last.kind == WR_MP_LABELS ? ID_WR_M_LABELS
                      : last.kind == WR_MP_ENVELOPES ? ID_WR_M_ENVELOPES
                                                     : ID_WR_M_LETTERS);
    topic = tui_help_context("write.merge");
    d->idle = count_idle;
    id = tui_dlg_run(d);
    counting.d = NULL;
    tui_help_context(topic);
    tui_dlg_free(d);
    if (id == ID_WR_M_NEW)
        rc = make_document(w->d);
    else if (id == ID_WR_M_PRINT || id == ID_WR_M_TOFILE)
        rc = print(w->d, id == ID_WR_M_TOFILE);
    wr_src_close(data);
    data = NULL;
    return rc;
}
