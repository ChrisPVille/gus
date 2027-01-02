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
    u16 root = root_len(path), at = (u16)(os_path_base(path) - path), n;

    if (path[at] == 0 || at < root)
        return NULL;
    if (at > root) {
        path[at - 1] = 0;
        return path + at;
    }
    /* Keep the '/' of a root: the element moves up by one. */
    n = (u16)GUS_MIN(strlen(path + at), (u16)(GUS_PATH_MAX - 2 - at));
    memmove(path + at + 1, path + at, n);
    path[at] = path[at + 1 + n] = 0;
    return path + at + 1;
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

static DocLockInfo holder;      /* whom in_use() found, and for what */
static const char *held;

/* GE_LOCKED if a session has this document open for writing: then failed()
 * says which. */
static int in_use(const char *path)
{
    held = path;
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

/* "Cannot <copy NAME>: <why>." 1: the user has gone to the window of this GUS
 * that has it open. */
static int failed(u16 what, const char *name, int status)
{
    char buf[100];

    gus_fmt(buf, sizeof buf, tui_str(what), name);
    if (status == GE_BUSY) {
        tui_msgboxf(tui_str(STR_ERROR_TITLE), TUI_MB_ERROR,
                    tui_str(STR_UNFINISHED), buf);
        return 0;
    }
    if (status != GE_LOCKED) {
        tui_error(buf, status);
        return 0;
    }
    return app_doc_in_use(buf, held, &holder);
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
    u16 dirs;                   /* directories that were */
    u16 left;                   /* of a directory: what was not copied */
    u8 tree, stopped;           /* a directory is being copied; Esc */
    char dest[GUS_PATH_MAX];
    int to_dir;                 /* dest is a directory */
    char from[GUS_PATH_MAX];
    char to[GUS_PATH_MAX];
    char name[OS_NAME_MAX];     /* of the directory */
    char out[OS_NAME_MAX];      /* the one that cannot be put into itself */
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
    (void)os_path_show(c->dest);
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

/* While a directory is copied the progress box stays from file to file: it gives
 * way to another box (off), and comes back. */
static void box(const Copy *c, int off)
{
    if (c->tree && off)
        tui_progress_end();
    else if (c->tree)
        tui_progress_begin(tui_str(c->title), c->name);
}

/* Asks before a file is replaced. Returns IDYES, IDNO or IDCANCEL. */
static int may_replace(const Copy *c, const char *name)
{
    OsStat st;
    int r;

    if (os_stat(c->to, &st) != GE_OK)
        return IDYES;
    if (st.is_dir) {
        box(c, 1);
        (void)failed((u16)(c->move ? STR_CANNOT_MOVE : STR_CANNOT_COPY), name,
               GE_EXISTS);
        box(c, 0);
        return IDNO;
    }
    box(c, 1);
    r = tui_msgboxf(tui_str(c->title),
                    c->n > 1 ? TUI_MB_YESNOCANCEL : TUI_MB_YESNO,
                    tui_str(STR_REPLACE), os_path_base(c->to));
    box(c, 0);
    return r;
}

/* Moves c->from to c->to: by its name if possible, else with its bytes. */
static int move_file(Copy *c)
{
    int r = os_rename(c->from, c->to);

    if (r == GE_OK || r == GE_NOTFOUND)
        return r;
    r = app_copy_file(c->from, c->to, progress, c);
    return r == GE_OK ? os_remove(c->from) : r;
}

/* Copies or moves the file c->from to c->to. Returns 0 to stop the whole
 * operation. Of the files of a directory only the first that cannot be copied
 * is told of, the others are counted. */
static int put_file(Copy *c, const DkEnt *e)
{
    u16 what = (u16)(c->move ? STR_CANNOT_MOVE : STR_CANNOT_COPY);
    int r = in_use(c->to);

    if (r == GE_OK && c->move)
        r = in_use(c->from);
    c->saved[0] = 0;
    if (r == GE_OK)
        r = complete(c->from);
    if (r == GE_PERM && !c->move) {
        /* It cannot be written, but what was saved can be copied. */
        r = doc_as_saved(c->from, c->saved, sizeof c->saved);
        if (r != 1)
            c->saved[0] = 0;
        r = GUS_MIN(r, GE_OK);
    }
    if (r == GE_OK) {
        r = may_replace(c, e->name);
        if (r != IDYES) {
            if (c->saved[0])
                os_remove(c->saved);
            c->left++;
            return r == IDNO;
        }
        if (!c->tree)
            tui_progress_begin(tui_str(c->title), e->name);
        r = c->move && !c->tree ? move_file(c)
            : app_copy_file(c->saved[0] ? c->saved : c->from, c->to,
                            progress, c);
        if (!c->tree)
            tui_progress_end();
        if (c->saved[0])
            os_remove(c->saved);
        if (r == GE_OK && c->move && !c->tree)
            move_journal(c->from, c->to);
    }
    if (r == GE_CANCEL) {
        c->stopped = 1;
        return 0;
    }
    if (r != GE_OK) {
        if (c->left++ > 0 && c->tree)
            return r != GE_FULL && r != GE_IO;
        box(c, 1);
        r = failed(what, e->name, r) || (c->tree && (r == GE_FULL ||
                                                     r == GE_IO));
        box(c, 0);
        return !r;
    }
    c->ok++;
    return 1;
}

/* ================= directories with what is in them =================
 * A walk visits a directory, first its files and then, one after the other, its
 * directories. Nothing but the two paths and a number for each level is
 * remembered: DOS has not many searches at once, and the stack is small. */

typedef struct Walk {
    Copy *c;
    u16 nth[DK_DEPTH];          /* directories visited, by level */
    u16 level, seen;            /* directories in all */
    u16 files, dirs;            /* counted by the first walk */
    u16 room;                   /* characters for the new paths */
    u8 big;                     /* there is one that is longer */
    DkEnt e;
    OsDir od;
    OsDirEnt d;
} Walk;

/* What is done with a file, when a directory is entered and when it is left. They
 * return GE_OK, or what ends the walk. */
typedef struct WalkDo {
    int (*file)(Walk *w);
    int (*enter)(Walk *w);
    int (*leave)(Walk *w);
} WalkDo;

/* Goes down to an entry: in both paths. */
static int down(Walk *w, const char *name)
{
    Copy *c = w->c;
    int r = os_path_join(c->from, sizeof c->from, c->from, name);

    return r == GE_OK ? os_path_join(c->to, sizeof c->to, c->to, name) : r;
}

static void up(Walk *w)
{
    dk_cut_last(w->c->from);
    dk_cut_last(w->c->to);
}

static int visit_files(Walk *w, const WalkDo *todo)
{
    int r = os_opendir(&w->od, w->c->from);

    while (r == GE_OK && os_readdir(&w->od, &w->d) == GE_OK) {
        if (w->d.is_dir) {
            w->c->left = (u16)(w->c->left + (w->d.is_link && todo->enter));
            continue;
        }
        memset(&w->e, 0, sizeof w->e);
        gus_strlcpy(w->e.name, w->d.name, sizeof w->e.name);
        r = down(w, w->d.name);
        if (r == GE_OK) {
            r = todo->file(w);
            if (r == GE_OK)     /* else the paths tell which */
                up(w);
        }
        if (r == GE_OK)
            r = tui_progress_update((u16)((u32)w->c->done * 1000 /
                                          GUS_MAX(w->c->n, 1)));
    }
    os_closedir(&w->od);
    return r;
}

/* The name of the nth directory in w->d; 0: there are no more. Links to others
 * are not followed: they could lead round in a circle. */
static int find_dir(Walk *w, u16 nth)
{
    int found = 0;

    if (os_opendir(&w->od, w->c->from) != GE_OK)
        return 0;
    while (!found && os_readdir(&w->od, &w->d) == GE_OK)
        found = w->d.is_dir && !w->d.is_link && nth-- == 0;
    os_closedir(&w->od);
    return found;
}

/* gone: the directories are gone when they are left, so the next is always the
 * first. */
static int walk(Walk *w, const WalkDo *todo, int gone)
{
    int r = GE_OK, fresh = 1;

    w->level = w->seen = 0;
    w->nth[0] = 0;
    for (;;) {
        if (fresh) {
            w->seen++;
            if (todo->enter != NULL)
                r = todo->enter(w);
            if (r == GE_OK)
                r = visit_files(w, todo);
            if (r != GE_OK)
                return r;
        }
        fresh = find_dir(w, gone ? 0 : w->nth[w->level]++);
        if (fresh) {
            if (w->level + 1 >= DK_DEPTH)
                return GE_TOOBIG;
            r = down(w, w->d.name);
            if (r != GE_OK)
                return r;
            w->nth[++w->level] = 0;
            continue;
        }
        if (todo->leave != NULL) {
            r = todo->leave(w);
            if (r != GE_OK)
                return r;
        }
        if (w->level-- == 0)
            return GE_OK;
        up(w);
    }
}

/* ---- the first walk: how much it is, and whether it can be done ---- */

/* Journals and locks go with their documents. The journal of a copy would be
 * the history of the other document: it has none, as with a single file. */
static int is_side(const Walk *w)
{
    static const char *const heads[] = { "GUSJ", "gus-" };
    const char *name = w->e.name, *ext = os_path_ext(name);
    const u16 n = (u16)strlen(ext);
    char head[4];
    int lock, yes;
    OsFile f;

    if (n == 0 || (!os_names_83() && name[0] != '.'))
        return 0;
    lock = gus_tolower((u8)ext[n - 1]);
    lock = lock == 'l' || lock == 'k' ? 1 : lock == 'j' ? 0 : -1;
    if (lock < 0 || (lock == 0 && w->c->move))
        return 0;
    f = os_open(w->c->from, OS_RD);
    if (f < 0)
        return 0;
    yes = os_read(f, head, 4) == 4 && memcmp(head, heads[lock], 4) == 0;
    os_close(f);
    return yes;
}

/* A path that is too long is noted only: a move by name does not mind, but has
 * to know of every document that is in use. */
static int fits(Walk *w)
{
    w->big |= strlen(w->c->to) >= w->room;
    return GE_OK;
}

static int count_file(Walk *w)
{
    if (w->c->move && in_use(w->c->from) != GE_OK)
        return GE_LOCKED;
    if (is_side(w))
        return GE_OK;
    w->files++;
    return fits(w);
}

static int count_dir(Walk *w)
{
    w->dirs++;
    return fits(w);
}

/* ---- the second: the copy; the third: what was moved goes ---- */

static int copy_file(Walk *w)
{
    if (is_side(w))
        return GE_OK;
    if (!put_file(w->c, &w->e))
        return GE_CANCEL;
    w->c->done++;
    return GE_OK;
}

static int copy_dir(Walk *w)
{
    int r = os_mkdir(w->c->to);
    OsStat st;

    /* More than were counted: one of them leads back into the copy. */
    if (w->seen > w->dirs)
        return GE_TOOBIG;
    if (r == GE_EXISTS && os_stat(w->c->to, &st) == GE_OK && st.is_dir)
        r = GE_OK;
    w->c->dirs = (u16)(w->c->dirs + (r == GE_OK));
    return r;
}

static int drop_file(Walk *w)
{
    return os_remove(w->c->from);
}

static int drop_dir(Walk *w)
{
    return os_rmdir(w->c->from);
}

static const WalkDo counting = { count_file, count_dir, NULL };
static const WalkDo copying = { copy_file, copy_dir, NULL };
static const WalkDo dropping = { drop_file, NULL, drop_dir };

/* 1 if b is a or lies inside it. */
static int inside(const char *a, const char *b)
{
    const u16 n = (u16)strlen(a);

    return (os_names_83() ? gus_strnicmp(a, b, n) : strncmp(a, b, n)) == 0 &&
        (b[n] == 0 || is_sep(b[n]));
}

/* The walks change c->from and c->to, which are as they were when one went to
 * its end; else the lengths bring them back. */
static int tree_walks(Copy *c, Walk *w, int there)
{
    const u16 nfrom = (u16)strlen(c->from), nto = (u16)strlen(c->to);
    const u16 n = c->n, done = c->done;
    int r;

    w->c = c;
    r = walk(w, &counting, 0);
    if (r == GE_LOCKED)         /* before the name that failed() needs goes */
        return r;
    c->from[nfrom] = c->to[nto] = 0;
    c->left = 0;
    if (r == GE_OK && w->big)
        r = GE_TOOBIG;
    if (r != GE_OK && (r != GE_TOOBIG || !c->move))
        return r;
    if (c->move && !there) {
        if (os_rename(c->from, c->to) == GE_OK) {
            c->ok = (u16)(c->ok + w->files);
            c->dirs = (u16)(c->dirs + w->dirs);
            return GE_OK;
        }
        if (r != GE_OK)
            return r;
    }
    /* The bar is for the files of this directory. */
    c->n = (u16)GUS_MAX(w->files, 1);
    c->done = 0;
    r = walk(w, &copying, 0);
    c->n = n;
    c->done = done;
    c->from[nfrom] = c->to[nto] = 0;
    if (r == GE_OK && c->move && c->left == 0) {
        r = walk(w, &dropping, 1);
        c->from[nfrom] = c->to[nto] = 0;
    }
    return r;
}

/* A directory with all in it. Returns 0 to stop the whole operation. */
static int copy_tree(Copy *c, const DkEnt *e)
{
    const u16 what = (u16)(c->move ? STR_CANNOT_MOVE : STR_CANNOT_COPY);
    OsStat st;
    Walk *w;
    int r, there;

    if (inside(c->from, c->to)) {
        gus_strlcpy(c->out, e->name, sizeof c->out);
        if (c->n > 1)           /* said at the end, with what was done */
            return 1;
        tui_msgboxf(tui_str(c->title), TUI_MB_OK, tui_str(STR_TREE_SELF),
                    e->name);
        return 1;
    }
    there = os_stat(c->to, &st) == GE_OK;
    if (there && !st.is_dir) {
        (void)failed(what, e->name, GE_EXISTS);
        return 1;
    }
    if (there) {
        r = tui_msgboxf(tui_str(c->title), c->n > 1 ? TUI_MB_YESNOCANCEL
                        : TUI_MB_YESNO, tui_str(STR_TREE_THERE),
                        os_path_base(c->to));
        if (r != IDYES)
            return r == IDNO;
    }
    w = (Walk *)mem_pcalloc(sizeof *w);
    if (w == NULL) {
        (void)failed(what, e->name, GE_NOMEM);
        return 0;
    }
    /* DOS: 66 letters for a directory, 13 for a file; GUS: and room for the
     * name that a copy has at first. */
    w->room = (u16)(os_names_83() && !os_names_long(c->dest) ? 80
                    : GUS_PATH_MAX - 13);
    c->tree = 1;
    gus_strlcpy(c->name, e->name, sizeof c->name);
    box(c, 0);
    r = tree_walks(c, w, there);
    box(c, 1);
    c->tree = 0;
    c->stopped = (u8)(r == GE_CANCEL);
    if (r == GE_TOOBIG)
        tui_msgboxf(tui_str(c->title), TUI_MB_OK, tui_str(STR_TREE_DEEP),
                    e->name, (unsigned)w->room - 1, (unsigned)DK_DEPTH);
    else if (r == GE_LOCKED)
        r = failed(what, os_path_base(c->from), r) ? GE_CANCEL : r;
    else if (r != GE_OK && r != GE_CANCEL)
        (void)failed(what, e->name, r);
    else if (c->left > 0 && !c->stopped)
        tui_msgboxf(tui_str(c->title), TUI_MB_OK,
                    tui_str((u16)(c->move ? STR_TREE_STAYS : STR_TREE_LEFT)),
                    (unsigned)c->left, e->name);
    mem_pfree(w);
    return r != GE_CANCEL;
}

/* One entry. Returns 0 to stop the whole operation. */
static int copy_one(Copy *c, const DkEnt *e)
{
    int r = GE_OK;

    if (c->to_dir)
        r = os_path_join(c->to, sizeof c->to, c->dest, e->name);
    else
        gus_strlcpy(c->to, c->dest, sizeof c->to);
    if (r != GE_OK)
        return !failed((u16)(c->move ? STR_CANNOT_MOVE : STR_CANNOT_COPY),
                       e->name, r);
    if (same_path(c->from, c->to)) {
        tui_msgboxf(tui_str(c->title), TUI_MB_OK, tui_str(STR_SAME_FILE),
                    e->name);
        return 1;
    }
    c->left = 0;
    return e->flags & DKF_DIR ? copy_tree(c, e) : put_file(c, e);
}

/* What was done, for the status line and the messages of the home window. */
static void tell_done(Copy *c)
{
    char what[60], name[30];

    if (c->out[0] && !c->stopped) {     /* instead of where the others went */
        if (c->dirs == 0)
            gus_fmt(what, sizeof what, tui_str((u16)(c->move ? STR_MOVED_N
                    : STR_COPIED_N)), (unsigned)c->ok);
        else
            gus_fmt(what, sizeof what, tui_str((u16)(c->move ? STR_TREE_MOVED
                    : STR_TREE_COPIED)), (unsigned)c->ok, (unsigned)c->dirs);
        gus_strlcpy(name, c->out, sizeof name);
        app_notifyf(tui_str(STR_TREE_OUT), what, name);
        return;
    }
    if (c->dirs == 0 && !c->stopped) {
        app_notifyf(tui_str((u16)(c->move ? STR_MOVED : STR_COPIED)), c->ok,
                    app_path_fit(c->from, sizeof c->from, c->dest,
                                 tui_str(STR_COPIED)));
        return;
    }
    gus_fmt(what, sizeof what, tui_str((u16)(c->stopped ? STR_TREE_STOPPED
            : c->move ? STR_TREE_MOVED : STR_TREE_COPIED)), (unsigned)c->ok,
            (unsigned)c->dirs);
    app_notifyf(tui_str(STR_COPY_DONE), what, app_path_fit(c->from, sizeof c->from,
                                                c->dest, what));
}

int dk_op_copy(DkPane *from, const DkPane *to, int move)
{
    DkEnt e;             /* the name is shown while it works */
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
        tui_update();           /* the dialog goes: what follows may be silent */
        for (; i >= 0; i = next_target(from, (u16)(i + 1), ntag, &e)) {
            if (dk_pane_path(from, (u16)i, c->from, sizeof c->from) !=
                GE_OK || !copy_one(c, &e))
                break;
            c->done++;
        }
        if (c->ok > 0 || c->dirs > 0 || c->stopped || (c->out[0] && c->n > 1))
            tell_done(c);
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
    DkEnt e;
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
        else if (r != GE_OK && failed(STR_CANNOT_DELETE, e.name, r))
            break;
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
    DkEnt e;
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
                os_path_show(path), kind, (unsigned long)st.size, date, time,
                tui_str((u16)(st.read_only ? STR_INFO_RO : STR_INFO_RW)));
}
