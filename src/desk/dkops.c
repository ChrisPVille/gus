/* dkops.c -- the operations of the file manager: copy, move, rename, make
 * directory, delete, properties; and path arithmetic. */
#include "gus.h"
#include "guscore.h"
#include "gusdoc.h"
#include "app_int.h"
#include "desk_int.h"
#include "gusres.h"
#include <string.h>

/* ================= paths ================= */

static int is_sep(int c)
{
    return c == '/' || (c == '\\' && os_names_83());
}

/* Length of the root of a full path ("/" or "C:/"), 0 if it is relative. */
static u16 root_len(const char *s)
{
    if (is_sep(*s))
        return 1;
    if (os_names_83() && gus_isalpha((u8)*s) && s[1] == ':')
        return (u16)(is_sep(s[2]) ? 3 : 2);
    return 0;
}

int dk_is_root(const char *path)
{
    return path[root_len(path)] == 0;
}

const char *dk_cut_last(char *path)
{
    static char last[GUS_PATH_MAX];
    u16 root = root_len(path), at = (u16)(os_path_base(path) - path);

    if (path[at] == 0 || at < root)
        return NULL;
    gus_strlcpy(last, path + at, sizeof last);
    path[at > root ? at - 1 : root] = 0;
    return last;
}

int dk_resolve(char *buf, u16 size, const char *dir, const char *typed)
{
    char full[GUS_PATH_MAX];
    u16 n, len, root = root_len(typed);
    int r;

    if (root) {
        r = os_path_abs(full, sizeof full, typed);
        if (r != GE_OK)
            return r;
        typed += root;
        full[GUS_MAX(root_len(full), 1)] = 0;
    } else {
        gus_strlcpy(full, dir, sizeof full);
    }
    while (*typed) {
        while (is_sep(*typed))
            typed++;
        for (len = 0; typed[len] && !is_sep(typed[len]); len++)
            ;
        if (len == 2 && typed[0] == '.' && typed[1] == '.') {
            dk_cut_last(full);
        } else if (len > 0 && !(len == 1 && typed[0] == '.')) {
            n = (u16)strlen(full);
            if (n + len + 2U > sizeof full)
                return GE_TOOBIG;
            if (n > 0 && !is_sep(full[n - 1]))
                full[n++] = '/';
            memcpy(full + n, typed, len);
            full[n + len] = 0;
        }
        typed += len;
    }
    return gus_strlcpy(buf, full, size) < size ? GE_OK : GE_TOOBIG;
}

static int same_path(const char *a, const char *b)
{
    return (os_names_83() ? gus_stricmp(a, b) : strcmp(a, b)) == 0;
}

/* ================= journals =================
 * The history of a document lies in a hidden file beside it, which has to go
 * where the document goes. On DOS its name could be that of another file of
 * the user, so its first bytes are checked. */

static int has_journal(const char *path, char *journal, u16 size)
{
    char head[4];
    OsFile f;
    int yes;

    if (os_path_sidecar(journal, size, path, 'j') != GE_OK)
        return 0;
    f = os_open(journal, OS_RD);
    if (f < 0)
        return 0;
    yes = os_read(f, head, 4) == 4 && memcmp(head, "GUSJ", 4) == 0;
    os_close(f);
    return yes;
}

/* Renames or moves the journal along with its document. That it fails does
 * no harm but the loss of the history. */
static void move_journal(const char *from, const char *to)
{
    char a[GUS_PATH_MAX], b[GUS_PATH_MAX];

    if (!has_journal(from, a, sizeof a) ||
        os_path_sidecar(b, sizeof b, to, 'j') != GE_OK)
        return;
    if (os_rename(a, b) != GE_OK &&
        app_copy_file(a, b, NULL, NULL) == GE_OK)
        os_remove(a);
}

static DocLockInfo holder;      /* whom in_use() found */

/* GE_LOCKED if a session has this document open for writing: then failed()
 * says which. */
static int in_use(const char *path)
{
    doc_settle_stop();          /* idle work would count as such a session */
    return doc_lock_query(path, &holder) == GE_OK && !holder.stale
        ? GE_LOCKED : GE_OK;
}

/* The file of a document may not be complete yet though it is saved: it has
 * to be before its bytes are copied or its journal is left behind. GE_LOCKED
 * if another session is at it. */
static int complete(const char *path)
{
    int r = doc_settle(path);

    return r == GE_LOCKED ? in_use(path) : r;
}

/* ================= what to work on ================= */

/* The next entry an operation applies to, from i on: the tagged ones or, if
 * there are none, the highlighted one. -1 = no more. */
static int next_target(const DkPane *p, u16 i, u16 ntag, DkEnt *e)
{
    if (ntag == 0) {
        dk_pane_get(p, p->cur, e);
        return i <= p->cur && p->count > 0 && !(e->flags & DKF_UP) &&
            !(p->tree && p->cur == 0) ? (int)p->cur : -1;
    }
    for (; i < p->count; i++) {
        dk_pane_get(p, i, e);
        if (e->flags & DKF_TAG)
            return (int)i;
    }
    return -1;
}

/* "Cannot <copy NAME>: <why>." */
static void failed(u16 what, const char *name, int status)
{
    char buf[100], day[11], hm[6];
    GusDate t;

    gus_fmt(buf, sizeof buf, tui_str(what), name);
    if (status == GE_BUSY) {
        tui_msgboxf(tui_str(STR_ERROR_TITLE), TUI_MB_ERROR,
                    tui_str(STR_UNFINISHED), buf);
        return;
    }
    if (status != GE_LOCKED) {
        tui_error(buf, status);
        return;
    }
    gus_date_from_time(holder.time + (u32)os_tz_offset(holder.time), &t);
    gus_fmt_date(day, &t);
    gus_fmt_hm(hm, &t);
    tui_msgboxf(tui_str(STR_ERROR_TITLE), TUI_MB_ERROR, tui_str(STR_IN_USE),
                buf, holder.user, holder.host, day, hm);
}

/* Question or prompt text for one file or several. */
static void count_text(char *buf, u16 size, u16 one, u16 many,
                       const char *name, u16 n)
{
    if (n > 1)
        gus_fmt(buf, size, tui_str(many), (unsigned)n);
    else
        gus_fmt(buf, size, tui_str(one), name);
}

/* ================= copy and move ================= */

typedef struct Copy {
    int move;
    u16 title;
    u16 n, done;                /* files in all and finished */
    u16 ok;                     /* that were copied or moved */
    char dest[GUS_PATH_MAX];
    int to_dir;                 /* dest is a directory */
    char from[GUS_PATH_MAX];
    char to[GUS_PATH_MAX];
    char saved[GUS_PATH_MAX];   /* copied instead of from, if not "" */
} Copy;

static int progress(void *ctx, u16 permille)
{
    const Copy *c = (const Copy *)ctx;

    return tui_progress_update((u16)(((u32)c->done * 1000 + permille) /
                                     c->n));
}

/* Asks where to. Returns 0 if the user gave up or the place is no good. */
static int ask_dest(Copy *c, DkPane *from, const DkPane *to, const char *name)
{
    char label[60], dir[GUS_PATH_MAX];
    OsStat st;
    int r;

    count_text(label, sizeof label,
               (u16)(c->move ? STR_MOVE_ONE : STR_COPY_ONE),
               (u16)(c->move ? STR_MOVE_MANY : STR_COPY_MANY), name, c->n);
    if (dk_pane_dir(to, c->dest, sizeof c->dest) != GE_OK)
        c->dest[0] = 0;
    if (tui_prompt(tui_str(c->title), label, c->dest, sizeof c->dest) !=
        IDOK || c->dest[0] == 0)
        return 0;
    gus_strlcpy(c->to, c->dest, sizeof c->to);
    r = from->tree ? dk_pane_path(from, dk_pane_parent(from, from->cur),
                                  dir, sizeof dir)
                   : dk_pane_dir(from, dir, sizeof dir);
    if (r == GE_OK)
        r = dk_resolve(c->dest, sizeof c->dest, dir, c->to);
    if (r == GE_OK) {
        c->to_dir = os_stat(c->dest, &st) == GE_OK && st.is_dir;
        /* Several files need a directory. */
        if (c->n > 1 && !c->to_dir)
            r = GE_NOTFOUND;
    }
    if (r != GE_OK)
        tui_error(tui_str(STR_CANNOT_DIR), r);
    return r == GE_OK;
}

/* Asks before a file is replaced. Returns IDYES, IDNO or IDCANCEL. */
static int may_replace(const Copy *c, const DkEnt *e)
{
    OsStat st;

    if (os_stat(c->to, &st) != GE_OK)
        return IDYES;
    if (st.is_dir || (e->flags & DKF_DIR)) {
        failed((u16)(c->move ? STR_CANNOT_MOVE : STR_CANNOT_COPY), e->name,
               GE_EXISTS);
        return IDNO;
    }
    return tui_msgboxf(tui_str(c->title),
                       c->n > 1 ? TUI_MB_YESNOCANCEL : TUI_MB_YESNO,
                       tui_str(STR_REPLACE), os_path_base(c->to));
}

/* Moves c->from to c->to: by its name if possible, else with its bytes. */
static int move_file(Copy *c, int is_dir)
{
    int r = os_rename(c->from, c->to);

    if (r == GE_OK || is_dir || r == GE_NOTFOUND)
        return r;
    r = app_copy_file(c->from, c->to, progress, c);
    return r == GE_OK ? os_remove(c->from) : r;
}

/* One file. Returns 0 to stop the whole operation. */
static int copy_one(Copy *c, const DkEnt *e)
{
    u16 what = (u16)(c->move ? STR_CANNOT_MOVE : STR_CANNOT_COPY);
    int r, is_dir = (e->flags & DKF_DIR) != 0;

    if (is_dir && !c->move) {
        return tui_msgboxf(tui_str(c->title), TUI_MB_OKCANCEL,
                           tui_str(STR_DIR_COPY), e->name) == IDOK;
    }
    r = GE_OK;
    if (c->to_dir)
        r = os_path_join(c->to, sizeof c->to, c->dest, e->name);
    else
        gus_strlcpy(c->to, c->dest, sizeof c->to);
    if (r == GE_OK && same_path(c->from, c->to)) {
        tui_msgboxf(tui_str(c->title), TUI_MB_OK, tui_str(STR_SAME_FILE),
                    e->name);
        return 1;
    }
    if (r == GE_OK && !is_dir)
        r = in_use(c->to);
    if (r == GE_OK && !is_dir && c->move)
        r = in_use(c->from);
    c->saved[0] = 0;
    if (r == GE_OK && !is_dir)
        r = complete(c->from);
    if (r == GE_PERM && !is_dir && !c->move) {
        /* It cannot be written, but what was saved can be copied. */
        r = doc_as_saved(c->from, c->saved, sizeof c->saved);
        if (r != 1)
            c->saved[0] = 0;
        r = GUS_MIN(r, GE_OK);
    }
    if (r == GE_OK) {
        r = may_replace(c, e);
        if (r != IDYES) {
            if (c->saved[0])
                os_remove(c->saved);
            return r == IDNO;
        }
        tui_progress_begin(tui_str(c->title), e->name);
        r = c->move ? move_file(c, is_dir)
                    : app_copy_file(c->saved[0] ? c->saved : c->from, c->to,
                                    progress, c);
        tui_progress_end();
        if (c->saved[0])
            os_remove(c->saved);
        if (r == GE_OK && c->move && !is_dir)
            move_journal(c->from, c->to);
    }
    if (r == GE_CANCEL)
        return 0;
    if (r != GE_OK)
        failed(what, e->name, r);
    else
        c->ok++;
    return 1;
}

int dk_op_copy(DkPane *from, const DkPane *to, int move)
{
    static DkEnt e;             /* the name is shown while it works */
    Copy *c;
    u16 ntag;
    int i, changed = 0;

    dk_pane_finish(from);
    ntag = from->ntag;
    i = next_target(from, 0, ntag, &e);
    if (i < 0) {
        scr_bell();
        return 0;
    }
    c = (Copy *)mem_pcalloc(sizeof *c);
    if (c == NULL) {
        failed((u16)(move ? STR_CANNOT_MOVE : STR_CANNOT_COPY), e.name,
               GE_NOMEM);
        return 0;
    }
    c->move = move;
    c->title = (u16)(move ? STR_MOVE_TITLE : STR_COPY_TITLE);
    c->n = GUS_MAX(ntag, 1);
    if (ask_dest(c, from, to, e.name)) {
        changed = 1;
        for (; i >= 0; i = next_target(from, (u16)(i + 1), ntag, &e)) {
            if (dk_pane_path(from, (u16)i, c->from, sizeof c->from) !=
                GE_OK || !copy_one(c, &e))
                break;
            c->done++;
        }
        if (c->ok > 0)
            app_notifyf(tui_str((u16)(move ? STR_MOVED : STR_COPIED)),
                        c->ok, c->dest);
    }
    mem_pfree(c);
    return changed;
}

/* ================= delete ================= */

/* 1 if a path lies inside the trash. */
static int in_trash(const char *path)
{
    char trash[GUS_PATH_MAX], dir[GUS_PATH_MAX];
    u16 n;

    if (app_trash_dir(trash, sizeof trash) != GE_OK ||
        os_path_abs(dir, sizeof dir, trash) != GE_OK)
        return 0;
    n = (u16)strlen(dir);
    return (os_names_83() ? gus_strnicmp(path, dir, n)
                          : strncmp(path, dir, n)) == 0 && path[n] == '/';
}

/* One file. Returns a status. */
static int delete_one(const char *path, int is_dir, int erase)
{
    char journal[GUS_PATH_MAX];
    int r, with;

    if (erase)
        return is_dir ? os_rmdir(path) : os_remove(path);
    if (!is_dir && in_use(path) != GE_OK)
        return GE_LOCKED;
    with = !is_dir && has_journal(path, journal, sizeof journal);
    r = app_trash(path);
    if (r == GE_OK && with)
        app_trash(journal);
    return r;
}

int dk_op_delete(DkPane *p)
{
    static DkEnt e;
    char path[GUS_PATH_MAX], text[100];
    u16 ntag;
    int i, r, erase;

    dk_pane_finish(p);
    ntag = p->ntag;
    i = next_target(p, 0, ntag, &e);
    if (i < 0 || dk_pane_path(p, (u16)i, path, sizeof path) != GE_OK) {
        scr_bell();
        return 0;
    }
    erase = in_trash(path);
    count_text(text, sizeof text, (u16)(erase ? STR_ERASE_ONE :
               STR_DELETE_ONE), (u16)(erase ? STR_ERASE_MANY :
               STR_DELETE_MANY), e.name, ntag);
    if (tui_msgbox(tui_str(STR_DELETE_TITLE), text, TUI_MB_YESNO) != IDYES)
        return 0;
    for (; i >= 0; i = next_target(p, (u16)(i + 1), ntag, &e)) {
        r = dk_pane_path(p, (u16)i, path, sizeof path);
        if (r == GE_OK)
            r = delete_one(path, e.flags & DKF_DIR, erase);
        if (r == GE_EXISTS && (e.flags & DKF_DIR))
            tui_msgboxf(tui_str(STR_DELETE_TITLE), TUI_MB_ERROR,
                        tui_str(STR_NOT_EMPTY), e.name);
        else if (r != GE_OK)
            failed(STR_CANNOT_DELETE, e.name, r);
    }
    return 1;
}

/* ================= rename, make directory ================= */

/* 1 if a typed name is a name and not a path. */
static int is_name(const char *s)
{
    return *s && strcmp(s, ".") != 0 && strcmp(s, "..") != 0 &&
        os_path_base(s) == s;
}

int dk_op_rename(DkPane *p, char *name, u16 size)
{
    static DkEnt e;
    char from[GUS_PATH_MAX], to[GUS_PATH_MAX], label[60];
    OsStat st;
    int i, r;

    dk_pane_finish(p);
    i = next_target(p, 0, 0, &e);
    if (i < 0 || dk_pane_path(p, (u16)i, from, sizeof from) != GE_OK) {
        scr_bell();
        return 0;
    }
    gus_strlcpy(name, e.name, size);
    gus_fmt(label, sizeof label, tui_str(STR_RENAME_LABEL), e.name);
    if (tui_prompt(tui_str(STR_RENAME_TITLE), label, name, size) != IDOK ||
        strcmp(name, e.name) == 0)
        return 0;
    gus_strlcpy(to, from, sizeof to);
    dk_cut_last(to);
    r = is_name(name) ? os_path_join(to, sizeof to, to, name) : GE_RANGE;
    if (r == GE_OK && !(e.flags & DKF_DIR))
        r = in_use(from);
    if (r == GE_OK && !(e.flags & DKF_DIR))
        r = complete(from);
    if (r == GE_OK && !same_path(from, to) && os_stat(to, &st) == GE_OK)
        r = GE_EXISTS;
    if (r == GE_OK)
        r = os_rename(from, to);
    if (r != GE_OK) {
        failed(STR_CANNOT_RENAME, e.name, r);
        return 0;
    }
    if (!(e.flags & DKF_DIR))
        move_journal(from, to);
    return 1;
}

int dk_op_mkdir(DkPane *p, char *name, u16 size)
{
    char path[GUS_PATH_MAX];
    int r;

    name[0] = 0;
    if (tui_prompt(tui_str(STR_MKDIR_TITLE), tui_str(STR_MKDIR_LABEL), name,
                   size) != IDOK || name[0] == 0)
        return 0;
    r = is_name(name) ? dk_pane_dir(p, path, sizeof path) : GE_RANGE;
    if (r == GE_OK)
        r = os_path_join(path, sizeof path, path, name);
    if (r == GE_OK)
        r = os_mkdir(path);
    if (r != GE_OK)
        failed(STR_CANNOT_MKDIR, name, r);
    return r == GE_OK;
}

/* ================= properties ================= */

/* CONTRACT NOTE: gusos cannot change permissions, so they are only shown. */
void dk_op_info(DkPane *p)
{
    char path[GUS_PATH_MAX], kind[80], date[11], time[6];
    const GusModule *m;
    GusDate d;
    OsStat st;
    int r = dk_pane_path(p, p->cur, path, sizeof path);

    if (r == GE_OK)
        (void)doc_settle(path);         /* so that its size is right */
    if (r == GE_OK)
        r = os_stat(path, &st);
    if (r != GE_OK) {
        failed(STR_CANNOT_OPEN, os_path_base(path), r);
        return;
    }
    gus_strlcpy(kind, tui_str((u16)(st.is_dir ? STR_INFO_DIR :
                                    STR_INFO_FILE)), sizeof kind);
    m = st.is_dir ? NULL : app_module_for(path);
    if (m != NULL && m->describe != NULL && app_module_use(m) == GE_OK)
        m->describe(path, kind, sizeof kind);
    gus_date_from_time(st.mtime + (u32)os_tz_offset(st.mtime), &d);
    gus_fmt_date(date, &d);
    gus_fmt_hm(time, &d);
    tui_msgboxf(tui_str(STR_INFO_TITLE), TUI_MB_OK, tui_str(STR_INFO_TEXT),
                path, kind, (unsigned long)st.size, date, time,
                tui_str((u16)(st.read_only ? STR_INFO_RO : STR_INFO_RW)));
}
