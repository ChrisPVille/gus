/* cadoc.c -- the open workbooks. Each is one Doc of the document service,
 * shown by any number of windows. */
#include "ca_ui.h"
#include "ca_more.h"
#include "gusres.h"

CaDoc *ca_docs;

/* ================= messages ================= */

const char *ca_reason(int status)
{
    /* The strings are in the order of the codes. */
    if (status < GE_OK && status >= GE_FULL)
        return tui_str((u16)(STR_GE_NOMEM - 1 - status));
    return tui_str(STR_GE_OTHER);
}

void ca_error(u16 verb, const char *name, int status)
{
    char what[100];

    if (status == GE_CANCEL)
        return;                 /* the user knows */
    gus_fmt(what, sizeof what, tui_str(verb), name);
    tui_error(what, status);
}

/* ================= formats ================= */

static const char *const ext[] = {
    "", "gc", "csv", "tsv",
#ifdef GUS_DOS
    "", "", "", "",
#else
    "wk1", "slk", "dbf", "sc",
#endif
    "ps", "pdf", "pcl", "text"
};

int ca_format_name(const char *word)
{
    int i;

    for (i = CF_GC; i <= CF_TEXT; i++)
        if (*ext[i] && gus_stricmp(word, ext[i]) == 0)
            return i;
    return CF_NONE;
}

int ca_format_by(const char *e)
{
    int fmt = ca_format_name(e);

    if (fmt == CF_NONE && (gus_stricmp(e, "txt") == 0 ||
                           gus_stricmp(e, "prn") == 0))
        fmt = CF_TEXT;
    return fmt == CF_NONE ? CF_GC : fmt;
}

int ca_format_of(const char *path)
{
    return ca_format_by(os_path_ext(path));
}

const char *ca_format_ext(int fmt)
{
    return fmt == CF_TEXT ? "txt" : ext[fmt];
}

/* ================= opening ================= */

/* The smallest number no untitled workbook has. */
static u8 free_number(void)
{
    const CaDoc *d;
    u8 no = 1;

    for (d = ca_docs; d != NULL; ) {
        if (d->number == no) {
            no++;
            d = ca_docs;
        } else {
            d = d->next;
        }
    }
    return no;
}

/* An operation that counts was applied; ctx is the book. */
static void on_op(void *ctx, Doc *doc, const u8 *op, u16 n, int origin)
{
    (void)doc;
    (void)origin;
    ca_op_heard(ctx, op, n);
}

/* How much history to keep is a property of the workbook, in KB. */
i32 ca_doc_history(const CaDoc *d)
{
    const char *s = ca_prop(d->b, CA_BOOK, "history");
    i32 kb;

    return s != NULL && gus_atoi(s, &kb) != 0 && kb >= 0 && kb <= 9999
        ? kb : app_setting_num("history.kb", 64);
}

/* doc is closed on an error. */
static int doc_wrap(CaDoc **out, Doc *doc, const char *path)
{
    CaDoc *d = mem_pcalloc(sizeof *d);
    int rc = GE_NOMEM;

    *out = NULL;
    if (d != NULL) {
        d->doc = doc;
        d->b = doc_model(doc);
        rc = doc_listen(doc, on_op, d->b);
    }
    if (rc != GE_OK) {
        doc_close(doc);
        mem_pfree(d);
        return rc;
    }
    d->b->listens = 1;
    d->b->touched = ca_touched;
    d->b->touched_ctx = d;
    if (path == NULL)
        d->number = free_number();
    d->tick_at = os_ticks();
    d->next = ca_docs;
    ca_docs = d;
    *out = d;
    return GE_OK;
}

static int doc_new(CaDoc **out, const DocType *type, const char *path,
                   int flags, DocOpenInfo *info)
{
    Doc *doc;
    int rc;

    *out = NULL;
    if (path == NULL)
        flags |= DOC_CREATE | DOC_KEEP | (type != &ca_doctype ? DOC_MADE : 0);
    rc = doc_open(&doc, type, path, flags, info);
    if (rc == GE_OK)
        rc = doc_wrap(out, doc, *doc_path(doc) ? path : NULL);
    if (rc == GE_OK && ca_prop((*out)->b, CA_BOOK, "history") != NULL)
        doc_history_limit(doc, (u32)ca_doc_history(*out) * 1024);
    return rc;
}

int ca_doc_wrap(CaDoc **out, Doc *v, const char *name)
{
    int rc = doc_wrap(out, v, NULL);

    if (rc == GE_OK) {
        (*out)->old = 1;
        gus_strlcpy((*out)->source, name, sizeof (*out)->source);
    }
    return rc;
}

int ca_doc_open(CaDoc **out, const char *path, int flags, DocOpenInfo *info)
{
    return doc_new(out, &ca_doctype, path, flags, info);
}

/* ---- a workbook as a document: a type whose new documents are it ---- */

static CaBook *adopted;

static int create_adopted(void **model)
{
    *model = adopted;
    adopted = NULL;
    return GE_OK;
}

int ca_doc_adopt(CaDoc **out, CaBook *b, const char *source, int flags)
{
    static DocType type;        /* the document keeps a pointer to it */
    int rc;

    type = ca_doctype;
    type.create = create_adopted;
    adopted = b;
    rc = doc_new(out, &type, NULL, flags, NULL);
    if (rc != GE_OK) {
        if (adopted != NULL)
            ca_book_free(adopted);
        adopted = NULL;
        return rc;
    }
    gus_strlcpy((*out)->source, source, sizeof (*out)->source);
    return GE_OK;
}

int ca_import_book(CaBook **out, IoRd *r, int sep)
{
    char name[FM_NAME_MAX + 1];
    CaBook *b;
    int rc = ca_book_new(&b);

    *out = NULL;
    if (rc != GE_OK)
        return rc;
    gus_fmt(name, sizeof name, tui_str(STR_CA_SHEET), 1);
    rc = ca_sheet_make(b, 0, name, 0);
    if (rc == GE_OK)
        rc = ca_csv_load(b, 0, r, sep);
    if (rc != GE_OK && rc != GE_TOOBIG) {
        ca_book_free(b);
        return rc;
    }
    *out = b;
    return rc;                  /* GE_TOOBIG: something was left out */
}

void ca_doc_release(CaDoc *d)
{
    CaDoc **p;

    if (d->views > 0)
        return;
    for (p = &ca_docs; *p != d; p = &(*p)->next)
        ;
    *p = d->next;
    ca_clip_closed(d);
    ca_more_closed(d);
    d->b->touched = NULL;
    if (d->asked && d->drop && d->asked_rev == doc_revision(d->doc))
        doc_discard(d->doc);
    else
        doc_close(d->doc);
    mem_pfree(d);
    if (ca_docs == NULL)
        ca_clip_free();
}

CaDoc *ca_doc_find(const char *path)
{
    CaDoc *d;
    const char *p;

    for (d = ca_docs; d != NULL; d = d->next) {
        p = doc_path(d->doc);
        if (*p && (os_names_83() ? gus_stricmp(p, path)
                                 : strcmp(p, path)) == 0)
            return d;
    }
    return NULL;
}

void ca_doc_name(const CaDoc *d, char *buf, u16 size)
{
    if (d->old)
        gus_strlcpy(buf, d->source, size);
    else if (d->number)
        gus_fmt(buf, size, tui_str(STR_CA_UNTITLED), (unsigned)d->number);
    else
        gus_strlcpy(buf, os_path_base(doc_path(d->doc)), size);
}

/* ================= saving ================= */

void ca_doc_path_for(const CaDoc *d, char *buf, u16 size, const char *e)
{
    const char *from = d->old ? "" : d->number ? d->source : doc_path(d->doc);
    char *p, title[APP_TITLE_MAX];

    if (*from == 0) {
        app_doc_title(d->doc, title, sizeof title);
        if (*title == 0 || app_name_83(buf, size, app_start_dir(),
                                       title, e) != GE_OK)
            gus_strlcpy(buf, app_start_dir(), size);
        return;
    }
    gus_strlcpy(buf, from, size);
    p = buf + (os_path_ext(buf) - buf);
    if (*p)
        *p = 0;
    else
        gus_strlcat(buf, ".", size);
    gus_strlcat(buf, e, size);
}

/* What follows a save, or its failure. */
static int saved(CaDoc *d, const char *name, int rc)
{
    if (rc == GE_CANCEL) {
        tui_status_msg(tui_str(STR_CA_CANCELLED));
        return rc;
    }
    if (rc != GE_OK) {
        ca_error(STR_CA_CANNOT_SAVE, name, rc);
        return rc;
    }
    ca_status_due(d);
    tui_status_msgf(tui_str(STR_CA_SAVED), name);
    return GE_OK;
}

static void say_saving(const char *name)
{
    tui_status_msgf(tui_str(STR_CA_SAVING), name);
    tui_update();
}

int ca_doc_save(CaDoc *d)
{
    const char *name = os_path_base(doc_path(d->doc));
    int rc;

    if (d->number)
        return ca_doc_save_as(d, NULL);
    if (app_doc_held(d->doc, STR_CA_CANNOT_SAVE))
        return GE_PERM;
    say_saving(name);
    tui_progress_begin(tui_str(STR_CA_SAVE), name);
    rc = doc_save_begin(d->doc);        /* mostly at once */
    tui_progress_end();
    /* The file gets the values of now, whatever is calculated until it is
     * written. */
    if (rc == GE_OK && doc_saving(d->doc))
        (void)ca_keep_start(d->b);
    return saved(d, name, rc);
}

int ca_doc_save_version(CaDoc *d, const char *label)
{
    const char *name;
    int rc = GE_OK;

    if (d->number)
        rc = ca_doc_save_as(d, NULL);
    if (rc != GE_OK)
        return rc;
    name = os_path_base(doc_path(d->doc));
    say_saving(name);
    tui_progress_begin(tui_str(STR_CA_SAVE), name);
    rc = doc_save_version(d->doc, label);
    tui_progress_end();
    if (!doc_saving(d->doc))
        ca_keep_end(d->b);
    return saved(d, name, rc);
}

int ca_doc_save_as(CaDoc *d, const char *path)
{
    char buf[GUS_PATH_MAX];
    const char *name;
    int rc;

    if (path == NULL) {
        ca_doc_path_for(d, buf, sizeof buf, "gc");
        if (tui_file_dialog(tui_str(STR_CA_SAVEAS), buf, sizeof buf, "gc",
                            TUI_FD_SAVE) != IDOK)
            return GE_CANCEL;
    } else {
        rc = os_path_abs(buf, sizeof buf, path);
        if (rc != GE_OK)
            return saved(d, path, rc);
    }
    name = os_path_base(buf);
    if (ca_format_of(buf) != CF_GC) {
        /* A .csv file with a workbook in it would be of no use. */
        tui_msgboxf(tui_str(STR_CA_SAVEAS), TUI_MB_OK,
                    tui_str(STR_CA_USE_EXPORT), name);
        return GE_UNSUPPORTED;
    }
    say_saving(name);
    tui_progress_begin(tui_str(STR_CA_SAVE), name);
    rc = doc_save_as(d->doc, buf);
    tui_progress_end();
    if (!doc_saving(d->doc))
        ca_keep_end(d->b);          /* of a save before, which this replaces */
    if (rc == GE_OK) {
        d->number = d->old = 0;
        d->source[0] = 0;
        ca_titles(d);
        app_recent_add(buf);
    }
    return saved(d, name, rc);
}

/* ================= closing ================= */

int ca_doc_ask(CaDoc *d)
{
    char name[OS_NAME_MAX];
    CaWin *w = ca_win_of(d);
    int id;

    if (d->asked && d->asked_rev == doc_revision(d->doc))
        return 1;
    ca_doc_name(d, name, sizeof name);
    if (!doc_modified(d->doc) || doc_read_only(d->doc))
        return app_doc_leave(d->doc, name);
    if (w != NULL && tui_win_active() != w->win)
        tui_win_activate(w->win);
    id = tui_msgboxf(tui_str(STR_CA_CLOSE), TUI_MB_YESNOCANCEL,
                     tui_str(STR_CA_ASK_SAVE), name);
    if (id == IDYES)
        return ca_doc_save(d) == GE_OK && app_doc_leave(d->doc, name);
    if (id != IDNO)
        return 0;
    d->asked = d->drop = 1;
    d->asked_rev = doc_revision(d->doc);
    return 1;
}
