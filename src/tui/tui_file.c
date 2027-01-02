/* tui_file.c -- the file dialog.
 *
 * One list shows the directories (".." first) and the files. Its entries
 * lie in one gusmem block: from the front, for each a byte that is 1 for a
 * directory and the name with its NUL; from the end downwards their
 * offsets, which are sorted. What does not fit is left out, and a note says
 * so.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define BLOCK 16384U
#define BLOCK_LOW 4096U         /* when memory is short */

typedef struct FileDlg {
    TuiDlg *d;
    TuiExpDlg *x;               /* of the export dialog, or NULL */
    const char *exts;           /* "gw;txt", NULL = all; "*;gw;gc" = all, and
                                 * these are tried on a name without one */
    int mode;
    MemH h;
    u16 size;                   /* of the block */
    u16 used, count;            /* bytes at the front, entries */
    u8 cut;                     /* some entries are missing */
    char dir[GUS_PATH_MAX];     /* directory shown, absolute */
    char path[GUS_PATH_MAX];    /* the choice; scratch before */
    char name[GUS_PATH_MAX];    /* scratch: the name field */
} FileDlg;

char *tui_file_last;

void tui_file_at(const char *dir)
{
    mem_pfree(tui_file_last);
    tui_file_last = NULL;
    if (dir != NULL)
        tui_file_last = (char *)mem_palloc((u16)(strlen(dir) + 1));
    if (tui_file_last != NULL)
        strcpy(tui_file_last, dir);
}

static int (*title_of)(const char *, char *, u16);
static int (*make_name)(char *, u16, const char *, const char *,
                        const char *);

void tui_file_names(int (*title)(const char *, char *, u16),
                    int (*name)(char *, u16, const char *, const char *,
                                const char *))
{
    title_of = title;
    make_name = name;
}

/* ================= paths ================= */

static int is_sep(int c)
{
    return c == '/' || (c == '\\' && os_names_83());
}

/* Length of the root of an absolute path ("/" or "C:/"), 0 if relative. */
static u16 root_len(const char *s)
{
    if (is_sep(*s))
        return 1;
    if (os_names_83() && gus_isalpha((u8)*s) && s[1] == ':')
        return (u16)(is_sep(s[2]) ? 3 : 2);
    return 0;
}

/* Cuts the last element off a path that has no '/' at its end. Returns the
 * element, or NULL at the root. It stays in the GUS_PATH_MAX bytes of path, behind
 * the end of what is left. */
static const char *cut_last(char *path)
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

/* Full path of what was typed, seen from dir: "." and ".." and double or
 * trailing separators are resolved. */
static int full_path(char *buf, const char *dir, const char *typed)
{
    u16 n, len, root = root_len(typed);
    int r;

    if (root) {
        r = os_path_abs(buf, GUS_PATH_MAX, typed);
        if (r != GE_OK)
            return r;
        /* Go over its elements again from the root. */
        typed += root;
        buf[GUS_MAX(root_len(buf), 1)] = 0;
    } else {
        gus_strlcpy(buf, dir, GUS_PATH_MAX);
    }
    while (*typed) {
        while (is_sep(*typed))
            typed++;
        for (len = 0; typed[len] && !is_sep(typed[len]); len++)
            ;
        if (len == 2 && typed[0] == '.' && typed[1] == '.') {
            cut_last(buf);
        } else if (len > 0 && !(len == 1 && typed[0] == '.')) {
            n = (u16)strlen(buf);
            if (n + len + 2 > GUS_PATH_MAX)
                return GE_TOOBIG;
            if (n > 0 && !is_sep(buf[n - 1]))
                buf[n++] = '/';
            memcpy(buf + n, typed, len);
            buf[n + len] = 0;
        }
        typed += len;
    }
    return GE_OK;
}

/* ================= the entries ================= */

/* Offset i is kept at the end of the block, the first one last. */
static u16 *offsets(const FileDlg *f, u8 *b)
{
    return (u16 *)(void *)(b + f->size) - f->count;
}

static const u8 *sort_base;

/* Directories first, ".." before all, then by name. */
static int compare(const void *a, const void *b)
{
    const u8 *x = sort_base + *(const u16 *)a;
    const u8 *y = sort_base + *(const u16 *)b;
    const char *s = (const char *)x + 1, *t = (const char *)y + 1;
    int d;

    if (*x != *y)
        return *y - *x;
    if (*x && (strcmp(s, "..") == 0 || strcmp(t, "..") == 0))
        return strcmp(s, "..") == 0 ? -1 : 1;
    d = gus_stricmp(s, t);
    return d ? d : strcmp(s, t);
}

/* 1 if a file is one of the kinds asked for. */
static int wanted(const FileDlg *f, const char *name)
{
    const char *ext = os_path_ext(name), *s = f->exts, *end;
    u16 n = (u16)strlen(ext);

    if (s == NULL || *s == 0 || *s == '*')
        return 1;
    for (; ; s = end + 1) {
        for (end = s; *end && *end != ';'; end++)
            ;
        if (end - s == (int)n && gus_strnicmp(s, ext, n) == 0)
            return 1;
        if (*end == 0)
            return 0;
    }
}

static void add(FileDlg *f, u8 *b, const char *name, int is_dir)
{
    u16 n = (u16)(strlen(name) + 1);

    /* One byte may be lost to keep the offsets apart. */
    if (f->used + n + 2 + (f->count + 1) * sizeof(u16) > f->size) {
        f->cut = 1;
        return;
    }
    b[f->used] = (u8)is_dir;
    memcpy(b + f->used + 1, name, n);
    f->count++;
    *offsets(f, b) = f->used;
    f->used = (u16)(f->used + 1 + n);
}

/* Name of row i; *is_dir may be NULL. */
static void entry(const FileDlg *f, u16 i, char *buf, u16 size, int *is_dir)
{
    u8 *b = (u8 *)mem_lock(f->h);
    const u8 *e = b + offsets(f, b)[i];

    gus_strlcpy(buf, (const char *)e + 1, size);
    if (is_dir != NULL)
        *is_dir = *e;
    mem_unlock(f->h);
}

static void file_row(void *ctx, u16 row, char *buf, u16 size)
{
    int is_dir;

    entry((const FileDlg *)ctx, row, buf, size, &is_dir);
    if (is_dir)
        gus_strlcat(buf, os_names_83() ? "\\" : "/", size);
}

/* Row of a name, 0 if it is not there. */
static u16 row_of(const FileDlg *f, const char *name)
{
    char buf[OS_NAME_MAX];
    u16 i;

    for (i = 0; i < f->count; i++) {
        entry(f, i, buf, sizeof buf, NULL);
        if (gus_stricmp(buf, name) == 0)
            return i;
    }
    return 0;
}

/* Reads the entries of an open directory. */
static void read_dir(FileDlg *f, OsDir *od)
{
    OsDirEnt e;
    u8 *b = (u8 *)mem_lock(f->h);

    f->used = f->count = 0;
    f->cut = 0;
    if (f->dir[root_len(f->dir)])
        add(f, b, "..", 1);
    while (os_readdir(od, &e) == GE_OK) {
        if (e.name[0] == '.')
            continue;           /* hidden */
        if (e.is_dir || (f->mode != TUI_FD_DIR && wanted(f, e.name)))
            add(f, b, e.name, e.is_dir);
    }
    sort_base = b;
    gus_sort(offsets(f, b), f->count, sizeof(u16), compare);
    mem_unlock(f->h);
}

/* ================= the dialog ================= */

/* Shows where we are; of a long path the end. */
static void show_dir(FileDlg *f)
{
    char buf[59];
    const char *s = f->dir;
    u16 n = (u16)strlen(s), room = 54;

    gus_fmt(f->name, sizeof f->name, "%s%s", n > room ? "..." : "",
            n > room ? s + n - room + 3 : s);
    gus_fmt(buf, sizeof buf, tui_str(STR_FD_DIR), os_path_show(f->name));
    tui_dlg_set_text(f->d, ID_FILE_DIR, buf);
    tui_dlg_set_text(f->d, ID_FILE_NOTE,
                     f->cut ? tui_str(STR_FD_MANY) : "");
}

/* Changes to a directory given by its full path and selects an entry
 * there. The old one stays if it cannot be read. */
static int go(FileDlg *f, const char *dir, const char *select)
{
    OsDir *od = (OsDir *)mem_palloc(sizeof *od);
    int r = od == NULL ? GE_NOMEM : os_opendir(od, dir);

    if (r != GE_OK) {
        mem_pfree(od);
        return r;
    }
    if (dir != f->dir)
        gus_strlcpy(f->dir, dir, sizeof f->dir);
    read_dir(f, od);
    os_closedir(od);
    mem_pfree(od);
    tui_dlg_list(f->d, ID_FILE_LIST, f->count, file_row, f);
    tui_dlg_set_sel(f->d, ID_FILE_LIST,
                    select != NULL ? row_of(f, select) : 0);
    show_dir(f);
    return GE_OK;
}

/* The user opens a directory: the name field is done with. */
static void enter(FileDlg *f, const char *dir, const char *select)
{
    int r = go(f, dir, select);

    if (r != GE_OK)
        tui_error(tui_str(STR_CANNOT_DIR), r);
    else
        tui_dlg_set_text(f->d, ID_FILE_NAME, "");
}

/* Enters the directory in the selected row. Returns 0 if it is a file. */
static int enter_row(FileDlg *f)
{
    int is_dir;
    const char *from = NULL;

    if (f->count == 0)
        return 1;
    entry(f, tui_dlg_get_sel(f->d, ID_FILE_LIST), f->name, sizeof f->name,
          &is_dir);
    if (!is_dir)
        return 0;
    if (strcmp(f->name, "..") == 0) {
        gus_strlcpy(f->path, f->dir, sizeof f->path);
        from = cut_last(f->path);
    } else if (full_path(f->path, f->dir, f->name) != GE_OK) {
        tui_error(tui_str(STR_CANNOT_DIR), GE_TOOBIG);
        return 1;
    }
    enter(f, f->path, from);
    return 1;
}

/* The extensions of a name that has none: the first one counts. */
static const char *own_ext(const FileDlg *f)
{
    return f->x != NULL ? tui_exp_ext(f->x) : f->exts;
}

/* Appends the first extension of the filter to a path without one. */
static void add_ext(FileDlg *f)
{
    const char *s = own_ext(f);
    u16 n = (u16)strlen(f->path);

    if (s == NULL || *s == 0 || *os_path_ext(f->path))
        return;
    if (f->path[n - 1] != '.' && n < GUS_PATH_MAX - 1)
        f->path[n++] = '.';
    while (*s && *s != ';' && n < GUS_PATH_MAX - 1)
        f->path[n++] = *s++;
    f->path[n] = 0;
}

/* There is no such file to open: with the endings of the program, one after the
 * other, if it has none. Returns the status of the last; the path is as it was
 * if none is there. */
static int try_exts(FileDlg *f, OsStat *st)
{
    const char *s = own_ext(f);
    const u16 n = (u16)strlen(f->path);
    u16 k;
    int r = GE_NOTFOUND;

    if (s == NULL || *os_path_ext(f->path) || f->path[n - 1] == '.')
        return r;
    while (*s && r == GE_NOTFOUND) {
        for (k = (u16)(n + 1); *s && *s != ';'; s++)
            if (k < GUS_PATH_MAX - 1)
                f->path[k++] = *s;
        f->path[n] = '.';
        f->path[k] = 0;
        s += *s == ';';
        if (f->path[n + 1] != '*')
            r = os_stat(f->path, st);
        if (r == GE_OK && st->is_dir)
            r = GE_NOTFOUND;
    }
    if (r == GE_NOTFOUND)
        f->path[n] = 0;
    return r;
}

static int cannot_open(FileDlg *f, int status)
{
    char what[GUS_PATH_MAX + 20];

    gus_fmt(what, sizeof what, tui_str(STR_CANNOT_OPEN), f->name);
    tui_error(what, status);
    return 1;
}

/* DOS: a name to save under that is too long, or has blanks, becomes one that
 * DOS takes. It is shown first: returns 1. */
static int new_name(FileDlg *f)
{
    char ext[5];
    const char *s = own_ext(f);
    u16 n;

    if (f->mode != TUI_FD_SAVE || make_name == NULL || s == NULL)
        return 0;
    for (n = 0; s[n] && s[n] != ';' && n < sizeof ext - 1; n++)
        ext[n] = s[n];
    ext[n] = 0;
    if (os_path_base(f->name) != f->name ||
        make_name(f->path, sizeof f->path, f->dir, f->name, ext) != GE_OK)
        return 0;
    tui_dlg_set_text(f->d, ID_FILE_NAME, os_path_base(f->path));
    tui_dlg_set_text(f->d, ID_FILE_NOTE, tui_str(STR_FD_SHORT));
    return 1;
}

/* Takes what is in the name field. Returns 1 to keep the dialog open. */
static int accept(FileDlg *f)
{
    OsStat st;
    int r;

    tui_dlg_get_text(f->d, ID_FILE_NAME, f->name, sizeof f->name);
    if (f->name[0] == 0 && f->mode != TUI_FD_DIR) {
        if (!enter_row(f))
            scr_bell();
        return 1;
    }
    if (f->x != NULL && tui_exp_done(f->x, f->d))
        return 1;
    if (new_name(f))
        return 1;
    r = full_path(f->path, f->dir, f->name);
    if (r != GE_OK)
        return cannot_open(f, r);
    r = os_stat(f->path, &st);
    if (r == GE_OK && st.is_dir) {
        if (f->mode == TUI_FD_DIR)
            return 0;
        enter(f, f->path, NULL);
        return 1;
    }
    if (f->mode == TUI_FD_DIR)
        return cannot_open(f, GE_NOTFOUND);
    if (f->mode != TUI_FD_SAVE && r == GE_NOTFOUND)
        r = try_exts(f, &st);
    if (f->mode == TUI_FD_SAVE) {
        add_ext(f);
        r = os_stat(f->path, &st);
        if (r != GE_OK)
            return 0;           /* new: saving tells if it cannot be made */
        if (st.is_dir)
            return cannot_open(f, GE_EXISTS);
        return tui_msgboxf(f->d->title, TUI_MB_YESNO, tui_str(STR_REPLACE),
                           os_path_base(f->path)) != IDYES;
    }
    return r != GE_OK || st.is_dir ? cannot_open(f, r ? r : GE_NOTFOUND) : 0;
}

/* The title of the selected document in the line for notes. */
static void show_title(FileDlg *f, int is_dir)
{
    char title[56];

    if (title_of == NULL)
        return;
    title[0] = 0;
    if (!is_dir && full_path(f->path, f->dir, f->name) == GE_OK)
        (void)title_of(f->path, title, sizeof title);
    tui_dlg_set_text(f->d, ID_FILE_NOTE,
                     title[0] ? title : f->cut ? tui_str(STR_FD_MANY) : "");
}

/* The name of the selected file goes into the field. */
static void put_name(FileDlg *f)
{
    tui_dlg_set_text(f->d, ID_FILE_NAME, f->name);
    if (f->x != NULL)
        tui_exp_change(f->x, f->d, ID_FILE_NAME);
}

static int file_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    FileDlg *f = (FileDlg *)ctx;
    int is_dir;

    if (msg == TUI_DM_CHANGE && id == ID_FILE_LIST) {
        entry(f, tui_dlg_get_sel(d, id), f->name, sizeof f->name, &is_dir);
        if (!is_dir)
            put_name(f);
        show_title(f, is_dir);
    } else if (msg == TUI_DM_CHANGE && f->x != NULL) {
        tui_exp_change(f->x, d, id);
    } else if (msg == TUI_DM_ACTIVATE && id == ID_FILE_LIST) {
        if (enter_row(f))
            return 1;
        put_name(f);
    } else if (msg == TUI_DM_BUTTON && id == IDOK) {
        return accept(f);
    }
    return 0;
}

/* Finds the first directory to show and the name in the field. */
static void start(FileDlg *f, const char *path)
{
    OsStat st;
    const char *name = NULL;
    char last[OS_NAME_MAX];

    if (os_getcwd(f->name, sizeof f->name) != GE_OK)
        gus_strlcpy(f->name, "/", sizeof f->name);
    if (full_path(f->path, f->name, path) != GE_OK)
        gus_strlcpy(f->path, f->name, sizeof f->path);
    if (os_stat(f->path, &st) != GE_OK || !st.is_dir)
        name = cut_last(f->path);
    if (name != NULL) {                 /* f->path is needed for others */
        gus_strlcpy(last, name, sizeof last);
        name = last;
    }
    if (go(f, f->path, name) != GE_OK) {
        /* It is gone: start from where we are. */
        os_getcwd(f->path, sizeof f->path);
        go(f, f->path, NULL);
    }
    if (name != NULL)
        tui_dlg_set_text(f->d, ID_FILE_NAME, name);
}

/* CONTRACT NOTE: without a directory that can be read at all, or without
 * memory, the user is told and the result is IDCANCEL. Names starting with
 * a dot are not listed but can be typed. */
static int ask(const char *title, char *path, u16 size, const char *exts,
               int mode, TuiExport *x)
{
    FileDlg *f = (FileDlg *)mem_pcalloc(sizeof *f);
    const char *topic;
    int id = IDCANCEL;

    if (f != NULL) {
        f->exts = exts;
        f->mode = mode;
        if (x != NULL)
            f->x = tui_exp_new(x);
        if (f->x != NULL)
            f->exts = tui_exp_exts(f->x);
        f->size = BLOCK;
        f->h = mem_alloc(BLOCK);
        if (f->h == 0) {
            f->size = BLOCK_LOW;
            f->h = mem_alloc(BLOCK_LOW);
        }
        if (f->h != 0 && (x == NULL || f->x != NULL))
            f->d = tui_dlg_create(x != NULL ? DLG_EXPORT : DLG_FILE,
                                  file_proc, f);
    }
    if (f == NULL || f->d == NULL) {
        tui_error(tui_str(STR_CANNOT_DIR), GE_NOMEM);
    } else {
        tui_dlg_title(f->d, title);
        start(f, path);
        if (f->x != NULL)
            tui_exp_begin(f->x, f->d);
        topic = tui_help_context(x != NULL ? "export" : "files");
        for (;;) {
            id = tui_dlg_run(f->d);
            if (id != IDOK || strlen(f->path) < size)
                break;
            tui_error(tui_str(STR_CANNOT_DIR), GE_TOOBIG);
        }
        tui_help_context(topic);
        if (id == IDOK) {
            gus_strlcpy(path, f->path, size);
            if (mode != TUI_FD_DIR)
                (void)cut_last(f->path);
            tui_file_at(f->path);
        }
    }
    if (f != NULL) {
        tui_dlg_free(f->d);
        mem_free(f->h);
        mem_pfree(f->x);
        mem_pfree(f);
    }
    return id;
}

int tui_file_dialog(const char *title, char *path, u16 size,
                    const char *exts, int mode)
{
    return ask(title, path, size, exts, mode, NULL);
}

int tui_export_dialog(TuiExport *x, char *path, u16 size)
{
    char title[TW_TITLE_MAX];

    gus_strlcpy(title, tui_str(x->title), sizeof title);
    return ask(title, path, size, NULL, TUI_FD_SAVE, x);
}
