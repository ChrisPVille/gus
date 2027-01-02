/* appdoc.c -- the session and the document service: what the user is told when
 * saving has trouble, and the files that the last session did not complete. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusdoc.h"
#include "tui_dlg.h"
#include "app_int.h"
#include "appremote.h"
#include "gusres.h"
#include <string.h>

/* Such a line starts with the cause: the fields of a module cover its end. */
static void line(char *buf, u16 size, u16 text, int status, const char *what)
{
    gus_fmt(buf, size, tui_str(text), tui_reason(status), what);
    buf += *buf == '!';                 /* see tui_status_msg() */
    *buf = (char)gus_toupper((u8)*buf);
}

/* ================= trouble =================
 * It shows while the user is typing, so nothing here opens a box. The first
 * time it goes to the messages of the home window, too. */

static void trouble(Doc *d, int what, int status)
{
    static const Doc *who;
    static int before;
    char buf[160];
    const char *name = os_path_base(doc_path(d));
    const int code = what * 100 - status;
    u16 text;

    if (what == DOC_T_JOURNAL)
        text = status == GE_OK ? STR_DOC_KEPT_AGAIN : STR_DOC_NOT_KEPT;
    else
        text = status == GE_LOCKED ? STR_DOC_TAKEN : STR_DOC_LATER;
    if (text == STR_DOC_NOT_KEPT || text == STR_DOC_LATER)
        line(buf, sizeof buf, text, status, name);
    else
        gus_fmt(buf, sizeof buf, tui_str(text), name);
    if (d == who && code == before) {
        tui_status_msg(buf);
        if (what == DOC_T_FILE)
            return;                     /* once a minute, without the bell */
    } else {
        app_notify(buf);
    }
    who = d;
    before = code;
    if (status != GE_OK)
        scr_bell();
}

const char *app_path_fit(char *buf, u16 size, const char *path,
                         const char *fmt)
{
    const int width = scr_cols() - 3 - (int)strlen(fmt);
    const int room = GUS_MIN(width, (int)size - 1), len = (int)strlen(path);
    int head, tail, at;

    /* The separators: one that ends the path belongs to its last part. */
    for (tail = len - 1; tail > 0 && path[tail - 1] != '/' &&
         path[tail - 1] != '\\'; tail--)
        ;
    for (head = 1; head < tail && path[head - 1] != '\\' &&
         (head == 1 || path[head - 1] != '/'); head++)
        ;
    if (len <= room || head >= tail) {
        gus_strlcpy(buf, path, size);
        return os_path_show(buf);
    }
    if (head + 4 + len - tail > room)
        head = 0;
    for (at = tail - 1; at > head && head + 3 + len - at + 1 <= room; at--)
        if (path[at - 1] == '/' || path[at - 1] == '\\')
            tail = at;
    gus_strlcpy(buf, path, (u16)GUS_MIN(head + 1, (int)size));
    gus_strlcat(buf, "...", size);
    gus_strlcat(buf, path + tail - 1, size);
    return os_path_show(buf);
}

void app_doc_error(const Doc *d, const char *what, int status)
{
    char buf[120];

    if (doc_keep_error(d) == GE_OK) {
        tui_error(what, status);
        return;
    }
    line(buf, sizeof buf, STR_DOC_REFUSED, status, what);
    tui_status_msg(buf);
    scr_bell();
}

int app_is_note(const char *path)
{
    char data[GUS_PATH_MAX], dir[GUS_PATH_MAX], file[GUS_PATH_MAX];

    return gus_stricmp(os_path_ext(path), "gw") == 0 &&
           os_dir_data(data, sizeof data) == GE_OK &&
           os_path_abs(dir, sizeof dir, data) == GE_OK &&
           os_path_abs(file, sizeof file, path) == GE_OK &&
           gus_strlcat(dir, "/notes/", sizeof dir) < sizeof dir &&
           strncmp(file, dir, strlen(dir)) == 0;
}

/* other: a note that Notes itself asks about. */
static int go_to(const char *path, int other)
{
    char abs[GUS_PATH_MAX];
    const GusModule *m = app_is_note(path) ? app_module("notes") : NULL;
    const char *s;
    int i;

    if (m != NULL && !other)
        return app_open_in(m, path);
    /* One that was opened in another module than that for its extension. */
    if (os_path_abs(abs, sizeof abs, path) != GE_OK || other)
        return app_open(path);
    for (i = 0; (s = app_recent(i)) != NULL; i++)
        if ((os_names_83() ? gus_stricmp(s, abs) : strcmp(s, abs)) == 0)
            return app_recent_open(i);
    return app_open(abs);
}

int app_doc_mine(const char *name, const char *path, int notes)
{
    if (tui_msgboxf(tui_str(STR_OPEN_TITLE), TUI_MB_YESNO,
                    tui_str(STR_MINE_READ), name) != IDYES)
        return 0;
    (void)go_to(path, notes);
    return 1;
}

int app_doc_in_use(const char *what, const char *path, const DocLockInfo *who)
{
    char day[11], hm[6];
    GusDate t;

    if (who->mine) {
        if (tui_msgboxf(tui_str(STR_ERROR_TITLE), TUI_MB_YESNO,
                        tui_str(STR_MINE), what) != IDYES)
            return 0;
        (void)go_to(path, 0);
        return 1;
    }
    gus_date_from_time(who->time + (u32)os_tz_offset(who->time), &t);
    gus_fmt_date(day, &t);
    gus_fmt_hm(hm, &t);
    tui_msgboxf(tui_str(STR_ERROR_TITLE), TUI_MB_ERROR, tui_str(STR_IN_USE),
                what, who->user, who->host, day, hm);
    return 0;
}

int app_doc_held(const Doc *d, u16 verb)
{
    DocLockInfo who;
    char what[100];

    if (!doc_read_only(d) || doc_lock_query(doc_path(d), &who) != GE_OK ||
        who.stale)
        return 0;
    gus_fmt(what, sizeof what, tui_str(verb), os_path_base(doc_path(d)));
    (void)app_doc_in_use(what, doc_path(d), &who);
    return 1;
}

int app_doc_asks(const Doc *d)
{
    return doc_modified(d) && !doc_read_only(d) &&
        (doc_share(d) == 0 || doc_share(d) == DOC_R_COPY);
}

int app_doc_leave(Doc *d, const char *name)
{
    int rc;

    if (!doc_saving(d) || doc_save_error(d) == GE_OK)
        return 1;
    rc = doc_finish(d);                 /* perhaps there is room by now */
    if (rc == GE_OK || !doc_saving(d))
        return 1;
    return tui_msgboxf(tui_str(STR_DOC_SAVE), TUI_MB_YESNO | TUI_MB_ERROR,
                       tui_str(STR_DOC_LEAVE), name, tui_reason(rc)) == IDYES;
}

int app_doc_completed(const char *name, const DocOpenInfo *info)
{
    if (!info->completed)
        return 0;
    if (info->recovered_ops > 0)
        tui_msgboxf(tui_str(STR_DOC_RECOVERY), TUI_MB_OK,
                    tui_str(STR_DOC_COMPLETED_OPS), name,
                    (unsigned long)info->recovered_ops);
    else
        tui_msgboxf(tui_str(STR_DOC_RECOVERY), TUI_MB_OK,
                    tui_str(STR_DOC_COMPLETED), name);
    return 1;
}

/* ================= files the last session left =================
 * After a crash between the two stages of a save (DR-18) a file is older than
 * its document. Those the user will most likely ask for are completed without
 * him: the recent ones, those of the suite, the notes of his notebook. Before
 * that those are counted that have no file at all. */

enum { L_UNSAVED, L_RECENT, L_DATA, L_BOOK, L_END };

typedef struct Left {
    u8 stage;
    u8 reading;                 /* od is open */
    u8 begun;                   /* path is being completed */
    u8 worked;                  /* and there was something to do */
    u8 i;                       /* of the recent list */
    OsDir od;
    char dir[GUS_PATH_MAX];
    char path[GUS_PATH_MAX];
} Left;

static Left *left;

/* Opens the directory of this stage. */
static int open_dir(Left *l)
{
    char data[GUS_PATH_MAX];
    int rc = os_dir_data(l->dir, sizeof l->dir);

    if (rc == GE_OK && l->stage == L_BOOK) {
        rc = os_path_join(data, sizeof data, l->dir, "notes");
        if (rc == GE_OK)
            rc = os_path_join(l->dir, sizeof l->dir, data,
                              app_setting("notes.book", "general"));
    }
    return rc == GE_OK ? os_opendir(&l->od, l->dir) : rc;
}

/* Puts the next file to look at into l->path. 1: there is one, 0: call again,
 * -1: that was all. */
static int next_file(Left *l)
{
    OsDirEnt e;
    const GusModule *m;

    if (l->stage == L_END)
        return -1;
    if (l->stage == L_UNSAVED) {
        app_unsaved_say();
        l->stage++;
        return 0;
    }
    if (l->stage == L_RECENT) {
        if (l->i < app_recent_count()) {
            gus_strlcpy(l->path, app_recent(l->i++), sizeof l->path);
            return 1;
        }
        l->stage++;
        return 0;
    }
    if (!l->reading) {
        l->reading = open_dir(l) == GE_OK;
        l->stage = (u8)(l->stage + !l->reading);
        return 0;
    }
    if (os_readdir_quick(&l->od, &e) != GE_OK) {
        os_closedir(&l->od);
        l->reading = 0;
        l->stage++;
        return 0;
    }
    if (e.is_dir || e.name[0] == '.' ||
        os_path_join(l->path, sizeof l->path, l->dir, e.name) != GE_OK)
        return 0;
    m = app_module_for(e.name);
    if (m != NULL && app_module_creates(m))
        return 1;
    (void)doc_mend_beside(l->path);
    return 0;
}

static void left_free(void)
{
    if (left != NULL && left->reading)
        os_closedir(&left->od);
    mem_pfree(left);
    left = NULL;
}

/* Opening a long document takes a while, so the user is told first. */
static void begin(Left *l)
{
    tui_status_msgf(tui_str(STR_DOC_COMPLETING), os_path_base(l->path));
    l->begun = 1;
    l->worked = 0;
}

/* One slice: looks at one file, or works on one. */
static int left_idle(void *ctx)
{
    Left *l = left;
    char buf[160];
    int rc;

    (void)ctx;
    if (l == NULL || !tui_resting())
        return 0;
    if (!l->begun) {
        rc = next_file(l);
        if (rc < 0)
            left_free();
        if (rc <= 0)
            return rc == 0;
        if (doc_check(l->path) != GE_BUSY)
            return 1;
        begin(l);
        return 1;
    }
    /* No box: the user may be typing something else. */
    doc_progress_set(NULL);
    rc = doc_settle_slice(l->path);
    doc_progress_set(app_doc_progress);
    if (rc == 1 || rc == GE_BUSY) {
        l->worked = 1;
        return rc == 1;
    }
    l->begun = 0;
    if (rc == GE_OK && l->worked) {
        gus_fmt(buf, sizeof buf, tui_str(STR_DOC_MENDED),
                os_path_base(l->path));
        app_notify(buf);
    }
    return 1;
}

int app_doc_complete(const char *path)
{
    Left *l = left;

    if (l != NULL && l->begun)
        return GE_BUSY;
    if (path == NULL)
        return GE_OK;
    if (l == NULL) {
        l = left = (Left *)mem_pcalloc(sizeof *left);
        if (l == NULL)
            return GE_NOMEM;
        l->stage = L_END;
    }
    gus_strlcpy(l->path, path, sizeof l->path);
    begin(l);
    return GE_OK;
}

void app_import_tags(void)
{
    if (io_tags > 0)
        app_notifyf(tui_str(STR_CH_TAGS), (unsigned)io_tags);
    io_tags = 0;
}

/* ================= start and end ================= */

/* The document service has found a document of a module not used so far. */
static void all_types(void)
{
    int i;

    for (i = 0; gus_modules[i]->name != NULL; i++)
        if (app_module_creates(gus_modules[i]))
            (void)app_module_use(gus_modules[i]);
}

void app_docs_types(void)
{
    doc_types_set(all_types);
}

void app_docs_start(void)
{
    app_docs_types();
    doc_trouble_set(trouble);
    doc_progress_set(app_doc_progress);
#ifdef GUS_DOS
    doc_rest_hook = tui_resting;
#endif
    left_free();
    left = (Left *)mem_pcalloc(sizeof *left);
    tui_idle_add(left_idle, NULL);
    app_remote_start();
}

void app_docs_end(void)
{
    doc_settle_stop();
    left_free();
    doc_progress_set(NULL);
    doc_trouble_set(NULL);
}
