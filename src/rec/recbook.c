/* recbook.c -- open record files, shared by the windows of a module. */
#include "rec_int.h"
#include "gusapp.h"
#include "gusos.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define TICK_MS 240             /* between looks at a journal */
/* Whether the question if an index must be written was answered with no lately:
 * on DOS its code is read from the disk for that. */
#ifdef GUS_DOS
#define ASKED(at) ((at) != 0 && tui_clock() - (at) < 10000)
#else
#define ASKED(at) ((void)(at), 0)
#endif
#define AGAIN_MS 30000U         /* until saving is tried again after an error */

u16 rec_rest_ms = REC_REST_MS;

static RecBook *books;

/* Says what failed, with the name of the file if verb has a %s. */
static int fail(u16 verb, const char *path, int status)
{
    char what[100];

    gus_fmt(what, sizeof what, tui_str(verb), os_path_base(path));
    if (status != GE_CANCEL)
        tui_error(what, status);
    return status;
}

/* ================= opening ================= */

/* What the user should know about how a file was opened. */
static void tell(const char *path, const DocOpenInfo *info)
{
    const char *name = os_path_base(path);
    char day[12], hm[8];
    GusDate t;

    if (info->locked_by_other && !info->lock.mine) {
        gus_date_from_time(info->lock.time +
                           (u32)os_tz_offset(info->lock.time), &t);
        gus_fmt_date(day, &t);
        gus_fmt_hm(hm, &t);
        tui_msgboxf(tui_str(STR_REC_LOCK_TITLE), TUI_MB_OK,
                    tui_str(STR_REC_LOCKED), name, info->lock.user,
                    info->lock.host, day, hm);
    }
    if (info->no_journal)
        tui_msgboxf(tui_str(STR_REC_OPEN), TUI_MB_OK,
                    tui_str(STR_REC_NO_JOURNAL), name);
    if (!app_doc_completed(name, info) && info->recovered)
        tui_msgboxf(tui_str(STR_REC_RECOVER_TITLE), TUI_MB_OK,
                    tui_str(STR_REC_RECOVERED), name,
                    (unsigned long)info->recovered_ops);
    if (info->journal_dropped)
        tui_msgboxf(tui_str(STR_REC_RECOVER_TITLE), TUI_MB_OK,
                    tui_str(STR_REC_DROPPED), name);
}

RecBook *rec_book_find(const char *path)
{
    char abs[GUS_PATH_MAX];
    RecBook *b;
    const char *p;

    if (os_path_abs(abs, sizeof abs, path) != GE_OK)
        return NULL;
    for (b = books; b != NULL; b = b->next) {
        p = doc_path(b->doc);
        if ((os_names_83() ? gus_stricmp(p, abs) : strcmp(p, abs)) == 0)
            return b;
    }
    return NULL;
}

int rec_book_open(RecBook **out, const DocType *type, const char *path,
                  int create)
{
    char abs[GUS_PATH_MAX];
    DocOpenInfo info;
    RecBook *b = rec_book_find(path);
    int rc;

    *out = b;
    if (b != NULL) {
        b->uses++;
        return GE_OK;
    }
    rc = os_path_abs(abs, sizeof abs, path);
    b = (RecBook *)mem_pcalloc(sizeof *b);
    if (b == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK) {
        rec_ix_hint(abs);
        rc = doc_open(&b->doc, type, abs, create ? DOC_CREATE : 0, &info);
        rec_ix_hint(NULL);
    }
    if (rc != GE_OK) {
        mem_pfree(b);
        return fail(STR_REC_CANNOT_OPEN, path, rc);
    }
    b->set = rec_of(b->doc);
    b->set->doc = b->doc;
    rec_ix_named(b->set, abs);
    b->uses = 1;
    b->next = books;
    books = b;
    *out = b;
    tell(path, &info);
    return GE_OK;
}

int rec_book_peek(RecBook **out, const DocType *type, const char *path)
{
    char abs[GUS_PATH_MAX];
    RecBook *b = rec_book_find(path);
    int rc;

    *out = b;
    if (b != NULL) {
        b->uses++;
        return GE_OK;
    }
    rc = os_path_abs(abs, sizeof abs, path);
    b = (RecBook *)mem_pcalloc(sizeof *b);
    if (b == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK) {
        rec_ix_hint(abs);
        rc = doc_open(&b->doc, type, abs, DOC_READONLY | DOC_NOJOURNAL, NULL);
        rec_ix_hint(NULL);
    }
    if (rc != GE_OK) {
        mem_pfree(b);
        return rc;
    }
    b->set = rec_of(b->doc);
    b->set->doc = b->doc;
    rec_ix_named(b->set, abs);
    b->uses = 1;
    b->next = books;
    books = b;
    *out = b;
    return GE_OK;
}

/* Whether the user has said that the changes can go. */
static int dropped(const RecBook *b)
{
    return b->drop && b->drop_rev == doc_revision(b->doc);
}

/* Whether the set is what its file holds, and the index can be written. */
static int index_wanted(const RecBook *b)
{
    return !doc_modified(b->doc) && !doc_read_only(b->doc) &&
        !doc_saving(b->doc);
}

void rec_book_release(RecBook *b)
{
    RecBook **p;

    if (b == NULL || --b->uses > 0)
        return;
    for (p = &books; *p != NULL && *p != b; p = &(*p)->next)
        ;
    if (*p != NULL)
        *p = b->next;
    if (!dropped(b))
        (void)doc_finish(b->doc);       /* with the index */
    if (index_wanted(b))
        rec_ix_finish(b->set, doc_path(b->doc));
    if (dropped(b))
        doc_discard(b->doc);
    else
        doc_close(b->doc);
    mem_pfree(b);
}

int rec_default_path(char *buf, u16 size, const char *name)
{
    char dir[GUS_PATH_MAX];
    int rc = os_dir_data(dir, sizeof dir);

    return rc == GE_OK ? os_path_join(buf, size, dir, name) : rc;
}

/* ================= saving ================= */

static int saved(RecBook *b, const char *path, int rc)
{
    if (rc != GE_OK)
        return fail(STR_REC_CANNOT_SAVE, path, rc);
    tui_status_msgf(tui_str(STR_REC_SAVED), os_path_base(path));
    return GE_OK;
}

int rec_book_save(RecBook *b)
{
    OsStat st;
    int rc = GE_OK;

    if (app_doc_held(b->doc, STR_REC_CANNOT_SAVE))
        return GE_PERM;
    /* If it has just saved itself there is nothing left to do. */
    if (doc_modified(b->doc) || doc_save_error(b->doc) != GE_OK ||
        os_stat(doc_path(b->doc), &st) == GE_NOTFOUND)
        rc = doc_save_begin(b->doc);
    b->failed = (i8)rc;
    b->tried_at = tui_clock();
    return saved(b, doc_path(b->doc), rc);
}

/* Whether a changed book is to be saved now. */
static int save_due(RecBook *b, u32 now)
{
    u32 wait;

    if (doc_revision(b->doc) != b->seen_rev) {
        b->seen_rev = doc_revision(b->doc);
        b->seen_at = now;
    }
    if (doc_read_only(b->doc) || b->set->err != GE_OK)
        return 0;
    wait = rec_rest_ms - GUS_MIN(now - b->seen_at, rec_rest_ms);
    if (b->failed != GE_OK)
        wait = GUS_MAX(wait, AGAIN_MS - GUS_MIN(now - b->tried_at, AGAIN_MS));
    if (wait > 0)
        tui_idle_in((u16)GUS_MAX(wait, TICK_MS));
    return wait == 0;
}

/* Saves a book that was changed, once the user pauses. Nobody asked for it, so
 * he is told of an error on the status line, the first time and when it is
 * another one; the sign stays. Only to be called if tui_quiet(). */
static void save_itself(RecBook *b, u32 now)
{
    char buf[120];
    int rc;

    if (dropped(b))
        return;
    rc = doc_save_auto(b->doc);
    if (rc == GE_BUSY)
        return;
    b->tried_at = now;
    if (rc != GE_OK && rc != b->failed) {
        gus_fmt(buf, sizeof buf, tui_str(STR_REC_NOT_SAVED),
                os_path_base(doc_path(b->doc)), tui_reason(rc));
        tui_status_msg(buf);
        scr_bell();
    }
    b->failed = (i8)rc;
    if (rc == GE_OK)
        tui_idle_in(1);         /* there is a file to be written */
}

int rec_book_sign(const RecBook *b)
{
    if (doc_share(b->doc) != 0)
        return 'A' + doc_share(b->doc);     /* app_state() has the word */
    return doc_modified(b->doc) ? (b->failed != GE_OK ||
                                   doc_save_error(b->doc) != GE_OK ? '!' : '*')
        : doc_saving(b->doc) ? app_doc_sign(b->doc)
        : rec_indexing(b->set) ? '~' : ' ';
}

void rec_book_caption(const RecBook *b, TuiWin *w)
{
    char own[APP_TITLE_MAX];

    rec_prop(b->set, "title", own, sizeof own);
    tui_win_caption(w, b->doc, os_path_base(doc_path(b->doc)),
                    doc_read_only(b->doc), own);
}

int rec_book_save_as(RecBook *b)
{
    char path[GUS_PATH_MAX];
    int rc;

    gus_strlcpy(path, doc_path(b->doc), sizeof path);
    if (tui_file_dialog(tui_str(STR_REC_SAVEAS), path, sizeof path,
                        doc_type(b->doc)->ext, TUI_FD_SAVE) != IDOK)
        return GE_CANCEL;
    rc = doc_save_as(b->doc, path);
    if (rc == GE_OK) {
        rec_ix_named(b->set, doc_path(b->doc));
        app_recent_add(path);
    }
    return saved(b, path, rc);
}

/* Saves the changes, and asks about them if that cannot be done. 0: stay. */
static int ask(RecBook *b)
{
    int id, rc;
    const char *name = os_path_base(doc_path(b->doc));

    if (dropped(b))
        return 1;
    if (!doc_modified(b->doc) || doc_read_only(b->doc))
        return app_doc_leave(b->doc, name);
    rc = b->set->err != GE_OK ? b->set->err : doc_save_begin(b->doc);
    if (rc == GE_OK)
        return app_doc_leave(b->doc, name);
    (void)fail(STR_REC_CANNOT_SAVE, name, rc);
    id = tui_msgboxf(tui_str(STR_REC_CLOSE), TUI_MB_YESNOCANCEL,
                     tui_str(STR_REC_ASK_SAVE), name);
    if (id == IDYES)
        return rec_book_save(b) == GE_OK && app_doc_leave(b->doc, name);
    if (id != IDNO)
        return 0;
    b->drop = 1;
    b->drop_rev = doc_revision(b->doc);
    return 1;
}

int rec_book_ask(RecBook *b)
{
    return b->uses > 1 || ask(b);
}

/* ================= changes ================= */

int rec_book_did(RecBook *b, int status)
{
    if (status == GE_PERM) {
        tui_status_msg(tui_str(STR_REC_READONLY));
        scr_bell();
    } else if (status != GE_OK) {
        app_doc_error(b->doc, tui_str(STR_REC_CANNOT_DO), status);
    }
    return status;
}

u32 rec_book_undo(RecBook *b, int redo)
{
    int rc;

    b->set->hit = 0;
    rc = redo ? doc_redo(b->doc) : doc_undo(b->doc);
    if (rc == GE_NOTFOUND)
        tui_status_msg(tui_str(redo ? STR_REC_NO_REDO : STR_REC_NO_UNDO));
    else
        rec_book_did(b, rc);
    return rc == GE_OK && rec_find(b->set, b->set->hit) != REC_NONE
           ? b->set->hit : 0;
}

/* ================= for the session ================= */

/* A problem that shows late. Returns 1 if the user was told: the list of books
 * may have changed. */
static int tell_error(RecBook *b)
{
    const char *name = os_path_base(doc_path(b->doc));

    if (b->set->err == GE_OK || b->set->told)
        return 0;
    b->set->told = 1;
    if (b->set->strange)                /* the file is not what it was */
        tui_msgboxf(tui_str(STR_REC_OPEN), TUI_MB_OK,
                    tui_str(STR_REC_STRANGE), name);
    else
        fail(STR_REC_CANNOT_OPEN, doc_path(b->doc), b->set->err);
    return 1;
}

/* A slice of writing the file. What it undoes and does again is not told to
 * the windows, which would paint for nothing. */
static int save_slice(RecBook *b)
{
    const u32 rev = doc_revision(b->doc);
    int more;

    rec_views_quiet(1);
    more = doc_idle(b->doc);
    rec_views_quiet(0);
    if (doc_revision(b->doc) != rev)    /* without memory something is lost */
        rec_views_tell(b->set);
    return more;
}

#define GO_OVER 48              /* records that go over in a slice */

/* The work that a saved file leaves. 1: there is more. */
static int after_save(RecBook *b)
{
    RecSet *s = b->set;

    if (doc_saving(b->doc) || !s->text[!s->cur].done ||
        !tui_resting())
        return 0;
    if (os_names_83()) {
        rec_text_settle(s);             /* the old file is gone */
        return 1;
    }
    return rec_text_switch(s, GO_OVER);
}

static int idle(void *ctx)
{
    static u32 last, none_at;
    static u8 skipped;
    u32 now;
    RecBook *b;

    (void)ctx;
    if (books == NULL)
        return 0;
    for (b = books; b != NULL; b = b->next)
        if (!rec_views_busy(b->set) && (save_slice(b) || after_save(b)))
            return 1;
    for (b = books; b != NULL; b = b->next) {
        if (!index_wanted(b)) {
            none_at = 0;
        } else if (rec_ix_due(b->set) && !ASKED(none_at) && tui_resting()) {
            if (rec_ix_slice(b->set, doc_path(b->doc)))
                return 1;
            none_at = tui_clock() | 1;
        }
    }
    /* Reading the clock costs as much as a part of a slice of a filter. */
    for (b = books; b != NULL; b = b->next)
        if (rec_views_busy(b->set) && (++skipped & 7) != 0)
            return 0;
    now = tui_clock();
    if (now - last < TICK_MS)
        return 0;
    last = now;
    for (b = books; b != NULL; b = b->next) {
        rec_views_quiet(1);
        doc_tick(b->doc, now);
        rec_views_quiet(0);
        /* Only then: on DOS save_itself may have to be loaded, which must not
         * be while the user works on in another module. */
        if (doc_modified(b->doc) && tui_quiet() && save_due(b, now) &&
            tui_resting())
            save_itself(b, now);
    }
    for (b = books; b != NULL; b = b->next)
        if (tell_error(b))
            break;
    return 0;
}

static int command(void *ctx, u16 cmd, const TuiArg *arg)
{
    RecBook *b;

    (void)ctx;
    (void)arg;
    if (cmd != CMD_APP_QUIT)
        return GE_UNSUPPORTED;
    for (b = books; b != NULL; b = b->next)
        if (!ask(b))
            return GE_OK;               /* taken: nobody else leaves */
    return GE_UNSUPPORTED;
}

int rec_books_init(void)
{
    int rc = tui_cmd_handler(command, NULL, NULL);

    return rc != GE_OK ? rc : tui_idle_add(idle, NULL);
}
