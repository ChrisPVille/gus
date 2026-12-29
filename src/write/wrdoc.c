/* wrdoc.c -- the open documents. Each is one Doc of the document service
 * with its style sheet, shown by any number of windows. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

WrDoc *wr_docs;

/* ================= messages ================= */

const char *wr_reason(int status)
{
    /* The strings are in the order of the codes. */
    if (status < GE_OK && status >= GE_BUSY)
        return tui_str((u16)(STR_GE_NOMEM - 1 - status));
    return tui_str(STR_GE_OTHER);
}

void wr_error(u16 verb, const char *name, int status)
{
    char what[100];

    gus_fmt(what, sizeof what, tui_str(verb), name);
    tui_error(what, status);
}

/* ================= opening ================= */

/* Notes every change; what it means is worked out in idle time. */
static void on_op(void *ctx, Doc *doc, const u8 *op, u16 n, int origin)
{
    WrDoc *d = (WrDoc *)ctx;
    WrWin *w;

    (void)doc;
    (void)origin;
    d->changes++;
    d->edited = 1;
    d->map_failed = 0;
    for (w = wr_wins; w != NULL; w = w->next)
        if (w->d == d)
            wr_spell_op(w, op, n);
}

/* The smallest number no untitled document has. */
static u8 free_number(void)
{
    const WrDoc *d;
    u8 no = 1;

    for (d = wr_docs; d != NULL; ) {
        if (d->number == no) {
            no++;
            d = wr_docs;
        } else {
            d = d->next;
        }
    }
    return no;
}

/* The styles of a document that are not built in, for its journal. */
static const char *style_get(void *model, int i)
{
    return tx_style_name((const TxDoc *)model, TXS_USER + i);
}

static int style_set(void *model, int i, const char *name)
{
    return tx_style_renumber((TxDoc *)model, TXS_USER + i, name);
}

static const DocNames style_names = { style_get, style_set };

/* Makes a WrDoc for an open document, which is closed on an error. path is
 * where its style sheet is looked for. */
static int make(WrDoc **out, Doc *doc, const char *path)
{
    WrDoc *d = (WrDoc *)mem_pcalloc(sizeof *d);
    int rc;

    if (d == NULL) {
        doc_close(doc);
        return GE_NOMEM;
    }
    d->doc = doc;
    d->tx = (TxDoc *)doc_model(d->doc);
    rc = gss_new(&d->sheet);
    if (rc == GE_OK && tx_prop_get(d->tx, "style") != NULL) {
        rc = gss_load_for(d->sheet, d->tx, path);
        /* A missing or damaged sheet leaves the defaults. */
        if (rc != GE_NOMEM)
            rc = GE_OK;
    }
    if (rc == GE_OK)
        rc = doc_listen(d->doc, on_op, d);
    if (rc != GE_OK) {
        gss_free(d->sheet);
        doc_close(d->doc);
        mem_pfree(d);
        return rc;
    }
    d->edit_at = d->tick_at = os_ticks();
    d->next = wr_docs;
    wr_docs = d;
    *out = d;
    return GE_OK;
}

static int doc_new(WrDoc **out, const DocType *type, const char *path,
                   int flags, DocOpenInfo *info)
{
    Doc *doc;
    u8 no;
    int rc;

    *out = NULL;
    if (path == NULL)
        flags |= DOC_CREATE;
    doc_type_names(type->name, &style_names);
    doc_type_join(type->name, tx_op_join);
    rc = doc_open(&doc, type, path, flags, info);
    if (rc != GE_OK)
        return rc;
    no = free_number();
    rc = make(out, doc, path);
    if (rc == GE_OK && path == NULL)
        (*out)->number = no;
    return rc;
}

int wr_doc_wrap(WrDoc **out, Doc *doc, const char *path, const char *title)
{
    int rc = make(out, doc, path);

    if (rc == GE_OK)
        gus_strlcpy((*out)->source, title, sizeof (*out)->source);
    return rc;
}

int wr_doc_open(WrDoc **out, const char *path, int flags, DocOpenInfo *info)
{
    return doc_new(out, &ed_doctype_write, path, flags, info);
}

/* ---- a text as a document: a type whose new documents hold it ---- */

static TxDoc *adopted;

static int create_adopted(void **model)
{
    *model = adopted;
    adopted = NULL;
    return GE_OK;
}

int wr_doc_adopt(WrDoc **out, TxDoc *tx, const char *source, int flags)
{
    static DocType type;        /* the document keeps a pointer to it */
    int rc;

    type = ed_doctype_write;
    type.create = create_adopted;
    adopted = tx;
    rc = doc_new(out, &type, NULL, flags, NULL);
    if (rc != GE_OK) {
        if (adopted != NULL)
            tx_doc_free(adopted);
        adopted = NULL;
        return rc;
    }
    gus_strlcpy((*out)->source, source, sizeof (*out)->source);
    return GE_OK;
}

/* How much history to keep is a property of the document, in KB. */
static void keep_history(WrDoc *d)
{
    const char *s = tx_prop_get(d->tx, "history");
    i32 kb;

    if (s != NULL && gus_atoi(s, &kb) != 0 && kb >= 0 && kb <= 9999)
        doc_history_limit(d->doc, (u32)kb * 1024);
}

void wr_doc_release(WrDoc *d)
{
    WrDoc **p;

    if (d->views > 0)
        return;
    wr_preview_close(d);
    wr_pages_free(d);
    for (p = &wr_docs; *p != d; p = &(*p)->next)
        ;
    *p = d->next;
    keep_history(d);
    if (d->asked && d->drop && d->asked_rev == doc_revision(d->doc))
        doc_discard(d->doc);
    else
        doc_close(d->doc);
    gss_free(d->sheet);
    mem_pfree(d);
}

WrDoc *wr_doc_find(const char *path)
{
    WrDoc *d;
    const char *p;

    for (d = wr_docs; d != NULL; d = d->next) {
        p = doc_path(d->doc);
        if (*p && (os_names_83() ? gus_stricmp(p, path)
                                 : strcmp(p, path)) == 0)
            return d;
    }
    return NULL;
}

void wr_doc_name(const WrDoc *d, char *buf, u16 size)
{
    if (d->number)
        gus_fmt(buf, size, tui_str(STR_WR_UNTITLED), (unsigned)d->number);
    else if (*doc_path(d->doc) == 0)
        gus_strlcpy(buf, d->source, size);
    else
        gus_strlcpy(buf, os_path_base(doc_path(d->doc)), size);
}

/* ================= saving ================= */

void wr_doc_path_for(const WrDoc *d, char *buf, u16 size, const char *ext)
{
    const char *from = d->number ? d->source : doc_path(d->doc);
    char *p;

    if (*from == 0) {
        gus_strlcpy(buf, app_setting("home.dir", "."), size);
        return;
    }
    gus_strlcpy(buf, from, size);
    p = buf + (os_path_ext(buf) - buf);
    if (*p)
        *p = 0;
    else
        gus_strlcat(buf, ".", size);
    gus_strlcat(buf, ext, size);
}

/* What follows a save, or its failure. */
static int saved(WrDoc *d, const char *name, int rc)
{
    if (rc != GE_OK) {
        wr_error(STR_WR_CANNOT_SAVE, name, rc);
        return rc;
    }
    wr_status_due(d);
    tui_status_msgf(tui_str(STR_WR_SAVED), name);
    return GE_OK;
}

/* A long document takes some seconds. */
static void say_saving(const char *name)
{
    tui_status_msgf(tui_str(STR_WR_SAVING), name);
    tui_update();
}

int wr_doc_save(WrDoc *d)
{
    const char *name = os_path_base(doc_path(d->doc));

    if (d->number)
        return wr_doc_save_as(d, NULL);
    say_saving(name);
    return saved(d, name, doc_save(d->doc));
}

int wr_doc_save_version(WrDoc *d, const char *label)
{
    const char *name = os_path_base(doc_path(d->doc));
    int rc = GE_OK;

    if (d->number) {
        rc = wr_doc_save_as(d, NULL);
        if (rc != GE_OK)
            return rc;
        name = os_path_base(doc_path(d->doc));
    }
    say_saving(name);
    return saved(d, name, doc_save_version(d->doc, label));
}

int wr_doc_save_as(WrDoc *d, const char *path)
{
    static char buf[GUS_PATH_MAX];
    const char *name;
    WrWin *w;
    int rc, fmt;

    if (path == NULL) {
        wr_doc_path_for(d, buf, sizeof buf, "gw");
        if (tui_file_dialog(tui_str(STR_WR_SAVEAS), buf, sizeof buf, "gw",
                            TUI_FD_SAVE) != IDOK)
            return GE_CANCEL;
    } else {
        rc = os_path_abs(buf, sizeof buf, path);
        if (rc != GE_OK)
            return saved(d, path, rc);
    }
    name = os_path_base(buf);
    fmt = wr_format_of(buf);
    if (fmt != WF_GW) {
        /* A .md file with .gw in it would be of no use to anybody. */
        tui_msgboxf(tui_str(STR_WR_SAVEAS), TUI_MB_OK,
                    tui_str(STR_WR_USE_EXPORT), name);
        return GE_UNSUPPORTED;
    }
    say_saving(name);
    rc = doc_save_as(d->doc, buf);
    if (rc == GE_OK) {
        d->number = 0;
        d->source[0] = 0;
        for (w = wr_wins; w != NULL; w = w->next)
            if (w->d == d)
                ed_set_read_only(w->v, 0);
        wr_titles(d);
        app_recent_add(buf);
    }
    return saved(d, name, rc);
}

/* ================= closing ================= */

int wr_doc_ask(WrDoc *d)
{
    char name[OS_NAME_MAX];
    WrWin *w = wr_win_of(d);
    int id;

    if (d->asked && d->asked_rev == doc_revision(d->doc))
        return 1;
    if (!doc_modified(d->doc) || doc_read_only(d->doc))
        return 1;
    if (w != NULL && tui_win_active() != w->win)
        tui_win_activate(w->win);
    wr_doc_name(d, name, sizeof name);
    id = tui_msgboxf(tui_str(STR_WR_CLOSE), TUI_MB_YESNOCANCEL,
                     tui_str(STR_WR_ASK_SAVE), name);
    if (id == IDYES)
        return wr_doc_save(d) == GE_OK;
    if (id != IDNO)
        return 0;
    d->asked = d->drop = 1;
    d->asked_rev = doc_revision(d->doc);
    return 1;
}
