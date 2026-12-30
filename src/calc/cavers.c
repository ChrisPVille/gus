/* cavers.c -- the past of a workbook on the screen: who changed a cell and
 * when, versions that were saved, what differs between one and now. The work
 * is done in cahist.c. */
#include "ca_ui.h"
#include "ca_rule.h"
#include "ca_hist.h"
#include "gusres.h"

static void begin(void)
{
    tui_progress_begin(tui_str(STR_CA_VERSIONS), tui_str(STR_CA_READING));
    ca_say = tui_progress_update;
}

static void done(void)
{
    ca_say = NULL;
    tui_progress_end();
}

static int failed(const CaWin *w, u16 verb, int rc)
{
    char name[OS_NAME_MAX];

    ca_doc_name(w->d, name, sizeof name);
    if (rc == GE_CANCEL)
        tui_status_msg(tui_str(STR_CA_CANCELLED));
    else if (rc == GE_BUSY)
        tui_msgboxf(tui_str(STR_CA_VERSIONS), TUI_MB_OK,
                    tui_str(STR_CA_VER_BUSY), name);
    else if (rc != GE_OK)
        tui_error(tui_str(verb), rc);
    return rc;
}

/* ================= a cell ================= */

static void past_row(void *ctx, u16 row, char *buf, u16 size)
{
    const CaPast *p = ctx;
    const CaChange *c = &p->change[p->n - 1 - row];     /* the last first */
    const char *who = c->author < CA_AUTHORS ? p->author[c->author] : NULL;
    char when[20], name[11], was[21];

    ca_when(when, sizeof when, c->time);
    gus_strlcpy(name, who != NULL ? who : "", sizeof name);
    gus_strlcpy(was, c->text, sizeof was);
    gus_fmt(buf, size, "%s %-10s%c%-20s %s", when, name, c->undo ? '<' : ' ',
            was, c->text + strlen(c->text) + 1);
}

static int past(CaWin *w)
{
    char where[FM_NAME_MAX + 80];
    CaPast *p;
    FmCell at;
    FmRange r;
    TuiDlg *d;
    int rc;

    ca_cell_at(w, &at);
    begin();
    rc = ca_past_open(&p, w->d->doc, &at);
    done();
    if (rc == GE_NOTFOUND || (rc == GE_OK && p->n == 0)) {
        ca_past_free(p);
        tui_msgbox(tui_str(STR_CA_VERSIONS), tui_str(STR_CA_NO_PAST),
                   TUI_MB_OK);
        return GE_NOTFOUND;
    }
    if (rc != GE_OK)
        return failed(w, STR_CA_CANNOT_VERSION, rc);
    d = ca_dlg_make(DLG_CA_PAST, NULL, NULL);
    if (d != NULL) {
        ca_range_set(&r, at.sheet, at.row, at.col, at.row, at.col);
        (void)ca_range_text(w->d->b, &r, 1, 0, where, FM_NAME_MAX + 30);
        tui_dlg_set_text(d, ID_CA_H_WHERE, where);
        tui_dlg_set_text(d, ID_CA_H_MORE,
                         tui_str(p->damaged ? STR_CA_VER_DAMAGED
                                 : p->more ? STR_CA_PAST_MORE
                                 : STR_CA_NOTHING));
        tui_dlg_list(d, ID_CA_H_LIST, p->n, past_row, p);
        (void)ca_dlg_run(d, "calc.history");
        tui_dlg_free(d);
    }
    ca_past_free(p);
    return GE_OK;
}

/* ================= two versions ================= */

typedef struct Diff {
    CaDiff d;
    CaBook *old, *now;
} Diff;

static void text_of(CaBook *b, const FmCell *at, char *buf, u16 size)
{
    char *const text = ca_room->cmd_text;
    CaSheet *s = ca_sheet(b, at->sheet);
    CaCell c;

    buf[0] = 0;
    if (s == NULL || !ca_st_read(&s->st, at->row, at->col, &c))
        return;
    ca_edit_text(b, at, &c, text);
    gus_strlcpy(buf, text, size);
}

static void diff_row(void *ctx, u16 row, char *buf, u16 size)
{
    Diff *f = ctx;
    const FmCell *at = &f->d.at[row];
    CaBook *b = ca_sheet(f->now, at->sheet) != NULL ? f->now : f->old;
    char where[FM_NAME_MAX + 30], was[25], now[40];
    FmRange r;

    ca_range_set(&r, at->sheet, at->row, at->col, at->row, at->col);
    (void)ca_range_text(b, &r, b->nsheets > 1, 0, where, sizeof where);
    text_of(f->old, at, was, sizeof was);
    text_of(f->now, at, now, sizeof now);
    gus_fmt(buf, size, "%-14s %-24s %s", where, was, now);
}

static int diff_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)id;
    (void)ctx;
    if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(d, IDOK);
    return 0;
}

static int compare(CaWin *w, Doc *v, u32 time)
{
    Diff *f = mem_palloc(sizeof *f);
    char when[20], text[80];
    TuiDlg *d;
    FmCell at;
    FmRange r;
    u16 sel;
    int id, rc = GE_NOMEM;

    if (f != NULL) {
        f->old = doc_model(v);
        f->now = w->d->b;
        begin();
        rc = ca_diff(f->old, f->now, &f->d);
        done();
    }
    if (rc != GE_OK || f->d.n == 0) {
        if (rc == GE_OK)
            tui_msgbox(tui_str(STR_CA_VERSIONS), tui_str(STR_CA_VER_SAME),
                       TUI_MB_OK);
        mem_pfree(f);
        return rc;
    }
    d = ca_dlg_make(DLG_CA_DIFF, diff_proc, NULL);
    if (d == NULL) {
        mem_pfree(f);
        return GE_OK;
    }
    ca_when(when, sizeof when, time);
    gus_fmt(text, sizeof text, tui_str(f->d.more ? STR_CA_DIFF_MORE
                                                 : STR_CA_DIFF_ALL),
            (unsigned)f->d.n, when);
    tui_dlg_set_text(d, ID_CA_H_WHERE, text);
    tui_dlg_list(d, ID_CA_H_LIST, f->d.n, diff_row, f);
    id = ca_dlg_run(d, "calc.versions");
    sel = tui_dlg_get_sel(d, ID_CA_H_LIST);
    tui_dlg_free(d);
    at = f->d.at[sel];
    mem_pfree(f);
    if (id == IDOK && ca_sheet(w->d->b, at.sheet) != NULL) {
        ca_range_set(&r, at.sheet, at.row, at.col, at.row, at.col);
        ca_select(w, &r);
    }
    return GE_OK;
}

/* ================= one version ================= */

/* v is taken over. */
static int show(CaWin *w, Doc *v, u32 time)
{
    char name[OS_NAME_MAX], when[20], title[OS_NAME_MAX + 24];
    CaDoc *d;
    CaWin *n;
    int rc;

    ca_doc_name(w->d, name, sizeof name);
    ca_when(when, sizeof when, time);
    gus_fmt(title, sizeof title, tui_str(STR_CA_VER_NAME), name, when);
    rc = ca_doc_wrap(&d, v, title);
    if (rc != GE_OK)
        return rc;
    rc = ca_win_open(d, &n);
    if (rc != GE_OK)
        ca_doc_release(d);
    return rc;
}

static int restore(CaWin *w, Doc *v, u32 time)
{
    char when[20];
    int rc;

    begin();
    rc = doc_restore(w->d->doc, v, ca_morph);
    done();
    doc_undo_break(w->d->doc);
    if (rc != GE_OK)
        return rc;
    ca_when(when, sizeof when, time);
    tui_status_msgf(tui_str(STR_CA_VER_RESTORED), when);
    return GE_OK;
}

static int act(CaWin *w, DocHist *h, u16 i, int id)
{
    DocVersion *ver = mem_palloc(sizeof *ver);
    Doc *v = NULL;
    int rc = GE_NOMEM;
    u32 time = 0;

    tui_status_msg(tui_str(STR_CA_READING));
    tui_update();
    if (ver != NULL)
        rc = doc_hist_get(h, i, ver);
    if (rc == GE_OK) {
        time = ver->time;
        rc = doc_hist_load(h, i, &v);
    }
    mem_pfree(ver);
    if (rc == GE_OK) {
        tui_status_msg("");
        if (id == IDOK) {
            rc = show(w, v, time);
        } else {
            rc = id == ID_CA_H_COMPARE ? compare(w, v, time)
                                       : restore(w, v, time);
            doc_close(v);
        }
    }
    return failed(w, (u16)(id == ID_CA_H_RESTORE ? STR_CA_CANNOT_RESTORE
                                                 : STR_CA_CANNOT_VERSION),
                  rc);
}

/* ================= the list ================= */

typedef struct Vers {
    CaWin *w;
    DocHist *h;
    DocVersion v;
} Vers;

static void vers_row(void *ctx, u16 row, char *buf, u16 size)
{
    Vers *t = ctx;
    char when[20];

    buf[0] = 0;
    if (doc_hist_get(t->h, row, &t->v) != GE_OK)
        return;
    ca_when(when, sizeof when, t->v.time);
    t->v.author[10] = 0;                /* the width of its column */
    gus_fmt(buf, size, "%s  %-10s %7u  %s", when, t->v.author,
            (unsigned)t->v.ops, t->v.label);
}

static int vers_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    const Vers *t = ctx;
    i32 kb;

    if (msg == TUI_DM_INIT && doc_read_only(t->w->d->doc)) {
        tui_dlg_enable(d, ID_CA_H_LIMIT, 0);
        tui_dlg_enable(d, ID_CA_H_RESTORE, 0);
        tui_dlg_enable(d, ID_CA_H_SAVE, 0);
    }
    if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(d, IDOK);
    if (msg != TUI_DM_BUTTON || id == IDCANCEL)
        return 0;
    if (!tui_dlg_get_num(d, ID_CA_H_LIMIT, &kb) || kb < 0 || kb > 9999) {
        ca_refuse(STR_CA_VER_LIMIT);
        tui_dlg_focus(d, ID_CA_H_LIMIT);
        return 1;
    }
    if (id != IDOK)
        tui_dlg_end(d, id);
    return 0;
}

static void set_limit(CaWin *w, i32 kb)
{
    char num[12];
    CaEdit e;

    if (kb == ca_doc_history(w->d) || doc_read_only(w->d->doc))
        return;
    gus_itoa(kb, num);
    ca_begin(&e, w->d->doc);
    ca_set_prop(&e, CA_BOOK, "history", num);
    if (ca_changed_rc(w, ca_end(&e)) == GE_OK)
        doc_history_limit(w->d->doc, (u32)kb * 1024);
}

static int save_version(CaWin *w, const char *label)
{
    char buf[DOC_LABEL_MAX];

    if (!ca_can_edit(w))
        return GE_PERM;
    if (label == NULL) {
        buf[0] = 0;
        if (tui_prompt(tui_str(STR_CA_VER_SAVE), tui_str(STR_CA_VER_LABEL),
                       buf, sizeof buf) != IDOK)
            return GE_CANCEL;
        label = buf;
    }
    return ca_doc_save_version(w->d, label);
}

static int versions(CaWin *w)
{
    char name[OS_NAME_MAX];
    Vers *t = mem_pcalloc(sizeof *t);
    TuiDlg *d;
    i32 kb;
    u16 sel = 0;
    int id = IDCANCEL, rc = GE_NOMEM;

    if (t != NULL)
        rc = doc_hist_open(&t->h, w->d->doc);
    if (rc != GE_OK) {
        mem_pfree(t);
        return failed(w, STR_CA_CANNOT_VERSION, rc);
    }
    t->w = w;
    if (doc_hist_count(t->h) == 0) {
        ca_doc_name(w->d, name, sizeof name);
        tui_msgboxf(tui_str(STR_CA_VERSIONS), TUI_MB_OK,
                    tui_str(STR_CA_VER_NONE), name);
    } else if ((d = ca_dlg_make(DLG_CA_VERSIONS, vers_proc, t)) != NULL) {
        if (doc_hist_damaged(t->h))
            tui_status_msg(tui_str(STR_CA_VER_DAMAGED));
        tui_dlg_list(d, ID_CA_H_LIST, doc_hist_count(t->h), vers_row, t);
        tui_dlg_set_num(d, ID_CA_H_LIMIT, ca_doc_history(w->d));
        id = ca_dlg_run(d, "calc.versions");
        sel = tui_dlg_get_sel(d, ID_CA_H_LIST);
        if (id != IDCANCEL && tui_dlg_get_num(d, ID_CA_H_LIMIT, &kb))
            set_limit(w, kb);
        tui_dlg_free(d);
    }
    if (id == IDOK || id == ID_CA_H_COMPARE || id == ID_CA_H_RESTORE)
        rc = act(w, t->h, sel, id);
    doc_hist_close(t->h);
    mem_pfree(t);
    return id == ID_CA_H_SAVE ? save_version(w, NULL) : rc;
}

int ca_vers_command(CaWin *w, u16 cmd, const TuiArg *arg)
{
    switch (cmd) {
    case CMD_CALC_HISTORY:
        return past(w);
    case CMD_FILE_VERSIONS:
        return versions(w);
    case CMD_FILE_SAVEVERSION:
        return save_version(w, arg != NULL ? arg->str : NULL);
    }
    return GE_UNSUPPORTED;
}
