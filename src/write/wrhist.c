/* wrhist.c -- versions of a document (SY-6): saving one with a comment, and
 * the dialog to look at, compare and restore them. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

int wr_save_version(WrWin *w, const char *label)
{
    char buf[DOC_LABEL_MAX];

    if (!wr_can_edit(w))
        return GE_PERM;
    if (label == NULL) {
        buf[0] = 0;
        if (tui_prompt(tui_str(STR_WR_VERSION), tui_str(STR_WR_VER_LABEL),
                       buf, sizeof buf) != IDOK)
            return GE_CANCEL;
        label = buf;
    }
    return wr_doc_save_version(w->d, label);
}

/* ================= what can be done with one ================= */

static void failed(const WrDoc *d, u16 verb, int rc)
{
    char name[OS_NAME_MAX];

    wr_doc_name(d, name, sizeof name);
    if (rc == GE_BUSY)
        tui_msgboxf(tui_str(STR_WR_VERSIONS), TUI_MB_OK,
                    tui_str(STR_WR_VER_BUSY), name);
    else
        tui_error(tui_str(verb), rc);
}

/* Shows a version, or a comparison with one, in a window. v is taken over. */
static int show(WrDoc *d, Doc *v, u16 title, u32 time)
{
    char name[OS_NAME_MAX], when[20], buf[OS_NAME_MAX + 40];
    WrDoc *vd;
    WrWin *w;
    int rc;

    wr_doc_name(d, name, sizeof name);
    wr_when(when, sizeof when, time);
    gus_fmt(buf, sizeof buf, tui_str(title), name, when);
    rc = wr_doc_wrap(&vd, d->kind, v, doc_path(d->doc), buf);
    if (rc != GE_OK)
        return rc;
    vd->of = d;
    vd->of_time = title == STR_WR_VER_NAME ? time : 0;
    rc = wr_win_open(vd, &w);
    if (rc != GE_OK)
        wr_doc_release(vd);
    return rc;
}

/* Shows how the comparison of two texts goes on, which takes seconds. */
static void comparing(int on)
{
    if (on)
        tui_progress_begin(tui_str(STR_WR_VERSIONS),
                           tui_str(STR_WR_VER_COMPARING));
    else
        tui_progress_end();
    tx_diff_progress(on ? tui_progress_update : NULL);
}

#define WHOS 1000               /* passages by another, or saved apart */

/* Who made the changes since a version, from the journal. */
typedef struct Makers {
    TxBlame *b;
    TxWho *who;
    u16 n;
    u16 saved;                  /* those before are of versions */
} Makers;

/* A change, or a version that has those before it: they get its time. */
static int made(void *ctx, const u8 *op, u16 n, const char *author, u32 time)
{
    Makers *m = (Makers *)ctx;

    if (op == NULL) {
        for (; m->saved < m->n; m->saved++)
            m->who[m->saved].time = time;
        return GE_OK;
    }
    if (m->saved == m->n ||
        strcmp(m->who[m->n - 1].author, author) != 0) {
        if (m->n == WHOS)
            return GE_TOOBIG;
        m->who[m->n++].author = author;     /* stays as long as the list */
    }
    m->who[m->n - 1].time = time;
    return tx_blame_op(m->b, op, n, (u16)(m->n - 1));
}

/* Makes suggestions of the n differences h marked in v, with who made them
 * and the time of the version that brought them. If the journal does not
 * tell, they are all of the comparison. */
static int adopt(const WrDoc *d, DocHist *hist, u16 i, TxDoc *v, u32 was,
                 const TxHunk *h, u16 n)
{
    char name[40];
    Makers m;
    TxWho other;
    int rc;

    gus_strlcpy(name, tui_str(STR_WR_VER_AUTHOR), sizeof name);
    other.author = name;
    other.time = os_time();
    memset(&m, 0, sizeof m);
    m.who = (TxWho *)mem_palloc(WHOS * sizeof *m.who);
    rc = m.who != NULL ? tx_blame_new(&m.b, was) : GE_NOMEM;
    if (rc == GE_OK)
        rc = doc_hist_ops(hist, i, made, &m);
    if (rc == GE_OK && tx_blame_len(m.b) == tx_len(d->tx->text))
        rc = tx_blame_adopt(m.b, v, h, n, m.who, m.n, &other);
    else
        rc = tx_sug_adopt(v, name, other.time);
    tx_blame_free(m.b);
    mem_pfree(m.who);
    return rc;
}

/* Shows v, version i of the list, with what has changed since. */
static int compare(WrDoc *d, DocHist *hist, u16 i, Doc *v, u32 time)
{
    TxDoc *const old = (TxDoc *)doc_model(v);
    const u32 was = tx_len(old->text);
    TxHunk *h;
    u16 n;
    int rc;

    comparing(1);
    rc = tx_diff_mark_all(old, d->tx, &h, &n);
    comparing(0);

    /* The changes are suggestions, which a copy saved under another name
     * lets the user accept or reject. With too many only their looks show. */
    if (rc == GE_OK && n > 0)
        rc = adopt(d, hist, i, old, was, h, n);
    mem_pfree(h);
    if (rc == GE_TOOBIG)
        rc = GE_OK;
    if (rc != GE_OK || n == 0) {
        doc_close(v);
        if (rc == GE_OK)
            tui_msgbox(tui_str(STR_WR_VERSIONS), tui_str(STR_WR_VER_SAME),
                       TUI_MB_OK);
        return rc;
    }
    rc = show(d, v, STR_WR_VER_SINCE, time);
    if (rc == GE_OK)
        tui_status_msgf(tui_str(STR_WR_VER_CHANGES), (unsigned)n);
    return rc;
}

static int emit(void *ctx, const u8 *op, u16 n)
{
    return n ? doc_apply((Doc *)ctx, op, n, DOC_JOIN) : GE_TOOBIG;
}

static int morph(Doc *live, Doc *old)
{
    return tx_morph((TxDoc *)doc_model(live), (const TxDoc *)doc_model(old),
                    emit, live);
}

static int restore(WrDoc *d, Doc *v, u32 time)
{
    char when[20];
    WrWin *w;
    int rc;

    comparing(1);
    rc = doc_restore(d->doc, v, morph);
    comparing(0);

    for (w = wr_wins; w != NULL; w = w->next)
        if (w->d == d)
            ed_marks_changed(w->v, 0, tx_len(d->tx->text));
    wr_status_due(d);
    if (rc != GE_OK)
        return rc;
    wr_when(when, sizeof when, time);
    app_undo_msgf(tui_str(STR_WR_VER_RESTORED), when);
    return GE_OK;
}

int wr_version_keep(WrDoc *d)
{
    WrDoc *const of = d->of;
    int id, rc;

    if (of == NULL || d->of_time == 0 || doc_read_only(of->doc)) {
        id = tui_msgboxf(tui_str(STR_WR_VERSIONS), TUI_MB_YESNO,
                         tui_str(STR_WR_VER_KEEP), d->source);
        return id == IDYES ? wr_doc_save_as(d, NULL) : GE_CANCEL;
    }
    id = tui_msgboxf(tui_str(STR_WR_VERSIONS), TUI_MB_YESNOCANCEL,
                     tui_str(STR_WR_VER_KEEP_OR), d->source);
    if (id == IDNO)
        return wr_doc_save_as(d, NULL);
    if (id != IDYES)
        return GE_CANCEL;
    tui_win_activate(wr_win_of(of)->win);
    rc = restore(of, d->doc, d->of_time);
    if (rc != GE_OK && rc != GE_CANCEL)
        failed(of, STR_WR_CANNOT_RESTORE, rc);
    return rc;
}

static int time_of(DocHist *h, u16 i, u32 *time)
{
    DocVersion v;
    int rc = doc_hist_get(h, i, &v);

    *time = rc == GE_OK ? v.time : 0;
    return rc;
}

/* Does what the button id says with version i. */
static void act(WrDoc *d, DocHist *h, u16 i, int id)
{
    u32 time;
    Doc *v;
    int rc;

    tui_status_msg(tui_str(STR_WR_VER_READING));
    tui_update();
    rc = time_of(h, i, &time);
    if (rc == GE_OK)
        rc = doc_hist_load(h, i, &v);
    if (rc == GE_OK && id == ID_WR_V_COMPARE)
        rc = compare(d, h, i, v, time);
    else if (rc == GE_OK && id == ID_WR_V_RESTORE) {
        rc = restore(d, v, time);
        doc_close(v);
    } else if (rc == GE_OK)
        rc = show(d, v, STR_WR_VER_NAME, time);
    if (rc == GE_CANCEL)
        tui_status_msg("");
    else if (rc != GE_OK)
        failed(d, id == ID_WR_V_RESTORE ? STR_WR_CANNOT_RESTORE
                                        : STR_WR_CANNOT_VERSION, rc);
}

/* ================= the dialog ================= */

static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    DocVersion v;
    char when[20];

    buf[0] = 0;
    if (doc_hist_get((DocHist *)ctx, row, &v) != GE_OK)
        return;
    wr_when(when, sizeof when, v.time);
    v.author[10] = 0;           /* the width of its column */
    gus_fmt(buf, size, tui_str(STR_WR_VER_ROW), when, v.author,
            (unsigned)v.ops, v.label);
}

/* The limit as the document has it, in KB. */
static i32 limit_of(const TxDoc *tx)
{
    const char *s = tx_prop_get(tx, "history");
    i32 kb;

    return s != NULL && gus_atoi(s, &kb) != 0 ? kb
                                              : app_setting_num("history.kb", 64);
}

static int check_limit(TuiDlg *dlg, i32 *kb)
{
    if (tui_dlg_get_num(dlg, ID_WR_V_LIMIT, kb) && *kb >= 0 && *kb <= 9999)
        return 1;
    tui_msgbox(tui_str(STR_WR_VERSIONS), tui_str(STR_WR_VER_LIMIT),
               TUI_MB_OK);
    tui_dlg_focus(dlg, ID_WR_V_LIMIT);
    return 0;
}

static int proc(TuiDlg *dlg, int msg, int id, void *ctx)
{
    const WrWin *w = (const WrWin *)ctx;
    i32 kb;

    if (msg == TUI_DM_INIT && doc_read_only(w->d->doc)) {
        tui_dlg_enable(dlg, ID_WR_V_LIMIT, 0);
        tui_dlg_enable(dlg, ID_WR_V_RESTORE, 0);
        tui_dlg_enable(dlg, ID_WR_V_SAVE, 0);
    }
    if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(dlg, IDOK);
    if (msg != TUI_DM_BUTTON)
        return 0;
    /* Close, which is also Esc, always closes. */
    if (id != IDCANCEL && !check_limit(dlg, &kb))
        return 1;
    if (id != IDOK && id != IDCANCEL)
        tui_dlg_end(dlg, id);
    return 0;
}

static void set_limit(WrDoc *d, i32 kb)
{
    u8 op[40];
    char num[12];
    int join = 0, rc;

    if (kb == limit_of(d->tx) || doc_read_only(d->doc))
        return;
    gus_itoa(kb, num);
    rc = wr_apply(d, op, tx_op_prop(op, sizeof op, "history", num), &join);
    doc_undo_break(d->doc);
    if (rc != GE_OK)
        tui_error(tui_str(STR_WR_CANNOT_SETUP), rc);
}

/* Runs the dialog; *sel is the version chosen. */
static int run(WrWin *w, DocHist *h, u16 *sel)
{
    TuiDlg *dlg = tui_dlg_create(DLG_WR_VERSIONS, proc, w);
    const char *topic;
    i32 kb = limit_of(w->d->tx);
    int id;

    if (dlg == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return IDCANCEL;
    }
    tui_dlg_list(dlg, ID_WR_V_LIST, doc_hist_count(h), row_text, h);
    tui_dlg_set_num(dlg, ID_WR_V_LIMIT, kb);
    topic = tui_help_context("write.versions");
    id = tui_dlg_run(dlg);
    tui_help_context(topic);
    *sel = tui_dlg_get_sel(dlg, ID_WR_V_LIST);
    if (tui_dlg_get_num(dlg, ID_WR_V_LIMIT, &kb) && kb >= 0 && kb <= 9999)
        set_limit(w->d, kb);
    tui_dlg_free(dlg);
    return id;
}

void wr_versions(WrWin *w)
{
    char name[OS_NAME_MAX];
    WrDoc *d = w->d;
    DocHist *h;
    u16 sel = 0;
    int id, rc = doc_hist_open(&h, d->doc);

    if (rc != GE_OK) {
        failed(d, STR_WR_CANNOT_VERSION, rc);
        return;
    }
    if (doc_hist_count(h) == 0) {
        doc_hist_close(h);
        wr_doc_name(d, name, sizeof name);
        tui_msgboxf(tui_str(STR_WR_VERSIONS), TUI_MB_OK,
                    tui_str(STR_WR_VER_NONE), name);
        return;
    }
    if (doc_hist_damaged(h))
        tui_status_msg(tui_str(STR_WR_VER_DAMAGED));
    id = run(w, h, &sel);
    if (id == IDOK || id == ID_WR_V_COMPARE || id == ID_WR_V_RESTORE)
        act(d, h, sel, id);
    doc_hist_close(h);
    if (id == ID_WR_V_SAVE)
        (void)wr_save_version(w, NULL);
}
