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
    if (status < GE_OK && status >= GE_FULL)
        return tui_str((u16)(STR_GE_NOMEM - 1 - status));
    return tui_str(STR_GE_OTHER);
}

void wr_error(u16 verb, const char *name, int status)
{
    char what[100];

    if (status == GE_CANCEL)
        return;                 /* the user knows */
    gus_fmt(what, sizeof what, tui_str(verb), name);
    tui_error(what, status);
}

/* ================= opening ================= */

/* Notes every change; what it means is worked out in idle time. */
static void on_op(void *ctx, Doc *doc, const u8 *op, u16 n, int origin)
{
    WrDoc *d = (WrDoc *)ctx;
    WrWin *w;
    WrSpan s;

    (void)doc;
    (void)origin;
    d->changes++;
    s.any = tx_op_span(op, n, &s.a, &s.b, &s.delta);
    wr_pages_op(d, op, n, &s);
    d->edited = 1;
    d->map_failed = 0;
    if (d->forms != NULL)
        wr_forms_op(d->forms, op, n);
    if (d->kind->changed != NULL)
        d->kind->changed(d, op, n);
    for (w = wr_wins; w != NULL; w = w->next)
        if (w->d == d) {
            wr_spell_op(w, op, n, &s);
            if (w->outl != NULL)
                wr_outline_op(w, op, n);
        }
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

int wr_sheet_new(GssSheet **out, const WrKind *kind, const TxDoc *tx,
                 const char *path)
{
    int rc = gss_new(out);

    /* Write adds styles for contents and index; those of Show change what is
     * built in. */
    if (rc == GE_OK && kind->sheet != NULL)
        rc = kind == &wr_kind ? gss_set_more(*out, kind->sheet(tx))
                              : gss_set_defaults(*out, kind->sheet(tx));
    if (rc != GE_NOMEM && tx_prop_get(tx, "style") != NULL)
        rc = gss_load_for(*out, tx, path);
    /* A missing or damaged sheet leaves the defaults. */
    if (rc != GE_NOMEM)
        return GE_OK;
    gss_free(*out);
    *out = NULL;
    return rc;
}

/* How much history to keep is a property of the document, in KB. */
static void keep_history(WrDoc *d)
{
    const char *s = tx_prop_get(d->tx, "history");
    i32 kb;

    if (s != NULL && gus_atoi(s, &kb) != 0 && kb >= 0 && kb <= 9999)
        doc_history_limit(d->doc, (u32)kb * 1024);
}

/* Makes a WrDoc for an open document, which is closed on an error. path is
 * where its style sheet is looked for. */
static int make(WrDoc **out, const WrKind *kind, Doc *doc, const char *path)
{
    WrDoc *d = (WrDoc *)mem_pcalloc(kind->doc_size);
    int rc;

    if (d == NULL) {
        doc_close(doc);
        return GE_NOMEM;
    }
    d->kind = kind;
    d->doc = doc;
    d->tx = (TxDoc *)doc_model(d->doc);
    rc = wr_sheet_new(&d->sheet, kind, d->tx, path);
    if (rc == GE_OK)
        rc = doc_listen(d->doc, on_op, d);
    if (rc != GE_OK) {
        gss_free(d->sheet);
        doc_close(d->doc);
        mem_pfree(d);
        return rc;
    }
    keep_history(d);
    /* The clock wr_idle() compares with: os_ticks() may be ahead of it, and
     * the time since then would wrap. */
    d->edit_at = d->tick_at = tui_clock();
    d->next = wr_docs;
    wr_docs = d;
    *out = d;
    return GE_OK;
}

static int doc_new(WrDoc **out, const WrKind *kind, const DocType *type,
                   const char *path, int flags, DocOpenInfo *info)
{
    Doc *doc;
    u8 no;
    int rc;

    *out = NULL;
    if (path == NULL)
        flags |= DOC_CREATE | DOC_KEEP | (type == kind->adopts ? DOC_MADE : 0);
    rc = doc_open(&doc, type, path, flags, info);
    if (rc != GE_OK)
        return rc;
    if (*doc_path(doc) == 0)
        path = NULL;            /* also one that was never saved */
    no = free_number();
    rc = make(out, kind, doc, path);
    if (rc == GE_OK && path == NULL)
        (*out)->number = no;
    return rc;
}

int wr_doc_wrap(WrDoc **out, const WrKind *kind, Doc *doc, const char *path,
                const char *title)
{
    int rc = make(out, kind, doc, path);

    if (rc == GE_OK)
        gus_strlcpy((*out)->source, title, sizeof (*out)->source);
    return rc;
}

int wr_doc_open_as(WrDoc **out, const WrKind *kind, const char *path,
                   int flags, DocOpenInfo *info)
{
    return doc_new(out, kind, kind->type, path, flags, info);
}

int wr_doc_open(WrDoc **out, const char *path, int flags, DocOpenInfo *info)
{
    return wr_doc_open_as(out, &wr_kind, path, flags, info);
}

/* ---- a text as a document: a type whose new documents hold it ---- */

static TxDoc *adopted;

static int create_adopted(void **model)
{
    *model = adopted;
    adopted = NULL;
    return GE_OK;
}

int wr_doc_adopt_as(WrDoc **out, const WrKind *kind, TxDoc *tx,
                    const char *source, int flags)
{
    int rc;

    /* The document keeps a pointer to its type. */
    *kind->adopts = *kind->type;
    kind->adopts->create = create_adopted;
    adopted = tx;
    rc = doc_new(out, kind, kind->adopts, NULL, flags, NULL);
    if (rc != GE_OK) {
        if (adopted != NULL)
            tx_doc_free(adopted);
        adopted = NULL;
        return rc;
    }
    gus_strlcpy((*out)->source, source, sizeof (*out)->source);
    return GE_OK;
}

int wr_doc_adopt(WrDoc **out, TxDoc *tx, const char *source, int flags)
{
    return wr_doc_adopt_as(out, &wr_kind, tx, source, flags);
}

void wr_doc_release(WrDoc *d)
{
    WrDoc **p;

    if (d->views > 0)
        return;
    if (d->kind->release != NULL)
        d->kind->release(d);
    if (d->kind->pages) {
        wr_preview_close(d);
        wr_pages_free(d);
    wr_forms_free(d->forms);
    }
    for (p = &wr_docs; *p != d; p = &(*p)->next)
        ;
    *p = d->next;
    for (p = &wr_docs; *p != NULL; p = &(*p)->next)
        if ((*p)->of == d)
            (*p)->of = NULL;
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
    char *p, title[APP_TITLE_MAX];

    if (*from == 0) {
        app_doc_title(d->doc, title, sizeof title);
        if (*title == 0 || app_name_83(buf, size, app_start_dir(),
                                       title, ext) != GE_OK)
            gus_strlcpy(buf, app_start_dir(), size);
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
    if (*name == 0)
        return wr_version_keep(d);
    if (app_doc_held(d->doc, STR_WR_CANNOT_SAVE))
        return GE_PERM;
    say_saving(name);
    return saved(d, name, doc_save_begin(d->doc));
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

/* 1 if a file of this name should hold something else. */
static int foreign(const WrDoc *d, const char *path)
{
    const char *ext = os_path_ext(path);

    if (wr_format_of(path) != WF_GW)
        return 1;
    return gus_stricmp(ext, d->kind->type->ext) != 0 &&
           (gus_stricmp(ext, "gw") == 0 || gus_stricmp(ext, "gs") == 0);
}

int wr_doc_save_as(WrDoc *d, const char *path)
{
    char buf[GUS_PATH_MAX];
    const char *ext = d->kind->type->ext;
    const char *name;
    WrWin *w;
    int rc;

    if (path == NULL) {
        wr_doc_path_for(d, buf, sizeof buf, ext);
        if (tui_file_dialog(tui_str(STR_WR_SAVEAS), buf, sizeof buf, ext,
                            TUI_FD_SAVE) != IDOK)
            return GE_CANCEL;
    } else {
        rc = os_path_abs(buf, sizeof buf, path);
        if (rc != GE_OK)
            return saved(d, path, rc);
    }
    name = os_path_base(buf);
    if (foreign(d, buf)) {
        /* A .md file with .gw in it would be of no use to anybody. */
        tui_msgboxf(tui_str(STR_WR_SAVEAS), TUI_MB_OK,
                    tui_str(STR_WR_USE_EXPORT), ext, name);
        return GE_UNSUPPORTED;
    }
    say_saving(name);
    rc = doc_save_as(d->doc, buf);
    if (rc == GE_OK) {
        d->number = 0;
        d->source[0] = 0;
        d->of = NULL;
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
    wr_doc_name(d, name, sizeof name);
    if (!doc_modified(d->doc) || doc_read_only(d->doc))
        return app_doc_leave(d->doc, name);
    if (w != NULL && tui_win_active() != w->win)
        tui_win_activate(w->win);
    id = tui_msgboxf(tui_str(STR_WR_CLOSE), TUI_MB_YESNOCANCEL,
                     tui_str(STR_WR_ASK_SAVE), name);
    if (id == IDYES)
        return wr_doc_save(d) == GE_OK && app_doc_leave(d->doc, name);
    if (id != IDNO)
        return 0;
    d->asked = d->drop = 1;
    d->asked_rev = doc_revision(d->doc);
    return 1;
}
