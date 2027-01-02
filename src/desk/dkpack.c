/* dkpack.c -- archives and DOS floppies in the file manager (DK-16): a front
 * end to tar and gzip, and to the mtools. Desk in the DOS edition has none of
 * this (spec: "GUS for DOS leaves out"), only the packets at the end.
 *
 * Both are the same thing here: a list of names that a program writes, of which
 * one or all can be taken out. An archive is made under another name beside its
 * place and gets its own when it is complete. */
#include "desk_int.h"
#include "gusres.h"
#include "gussync.h"
#include <string.h>

#define CMD_MAX 8000U           /* characters of a command line */
#define ROWS_MAX 4000U
#define SYNC_DOCS 40

#ifdef GUS_FULL
typedef struct Pack {
    char from[GUS_PATH_MAX];    /* the archive; "" for a floppy */
    char dest[GUS_PATH_MAX];    /* directory for what is taken out */
    char list[GUS_PATH_MAX];    /* file with the names, a line each */
    char *cmd;                  /* CMD_MAX */
    OsFile f;                   /* the list, open for reading */
    u32 *at;                    /* where each row begins */
    u16 n;
    u8 over;                    /* the command line did not fit */
    u8 more;                    /* there are more than ROWS_MAX */
    DkPane *pane;               /* what can be put on the floppy, or NULL */
    u16 ntag;
} Pack;

/* ================= command lines ================= */

/* Appends text, in quotes for the shell if quote is set. Returns 0 if it does
 * not fit. */
static int add(Pack *k, const char *s, int quote)
{
    u16 n = (u16)strlen(k->cmd);

    if (quote && n < CMD_MAX - 8)
        k->cmd[n++] = '\'';
    for (; *s; s++) {
        if (n > CMD_MAX - 8) {
            k->over = 1;
            return 0;
        }
        if (quote && *s == '\'') {
            memcpy(k->cmd + n, "'\\'", 3);
            n = (u16)(n + 3);
        }
        k->cmd[n++] = *s;
    }
    if (quote)
        k->cmd[n++] = '\'';
    k->cmd[n] = 0;
    k->over |= n > CMD_MAX - 8;
    return !k->over;
}

/* The name of a file as an argument: never an option. */
static int add_name(Pack *k, const char *s)
{
    return add(k, " ", 0) && (*s != '-' || add(k, "./", 0)) && add(k, s, 1);
}

static int packed(const char *path)
{
    const char *e = os_path_ext(path);

    return gus_stricmp(e, "tar") != 0;
}

/* The start of a command that works in a directory. */
static void begin(Pack *k, const char *dir)
{
    k->cmd[0] = 0;
    k->over = 0;
    add(k, "cd ", 0);
    add(k, dir, 1);
    add(k, " && ", 0);
}

/* Runs k->cmd; what it writes goes to k->list, also the complaints of each
 * program in it. Returns its status. */
static int run(Pack *k)
{
    static const char all[] = "exec 2>&1; ";
    int r;

    if (k->over)                /* nothing is run by halves */
        return GE_TOOBIG;
    tui_status_msg(tui_str(STR_PK_WAIT));
    tui_update();
    memmove(k->cmd + sizeof all - 1, k->cmd, strlen(k->cmd) + 1);
    memcpy(k->cmd, all, sizeof all - 1);
    r = os_run(k->cmd, NULL, k->list);
    tui_status_msg("");
    return r;
}

/* What went wrong: the last line the program wrote. */
static void complain(Pack *k, u16 what, int status)
{
    char buf[160], *s = buf;
    OsFile f;
    i32 size;
    i16 n = 0;

    if (status == 127) {
        tui_msgbox(tui_str(what), tui_str(k->from[0] ? STR_PK_NO_TAR
                                                    : STR_PK_NO_MTOOLS),
                   TUI_MB_OK);
        return;
    }
    if (status < 0) {
        tui_error(tui_str(what), status);
        return;
    }
    f = os_open(k->list, OS_RD);
    if (f >= 0) {
        size = os_seek(f, 0, OS_SEEK_END);
        os_seek(f, GUS_MAX(size - (i32)sizeof buf + 1, 0), OS_SEEK_SET);
        n = os_read(f, buf, sizeof buf - 1);
        os_close(f);
    }
    n = GUS_MAX(n, 0);
    while (n > 0 && (u8)buf[n - 1] <= ' ')
        n--;
    buf[n] = 0;
    if (strrchr(buf, '\n') != NULL)
        s = strrchr(buf, '\n') + 1;
    tui_msgboxf(tui_str(what), TUI_MB_ERROR, tui_str(STR_PK_FAILED), status,
                s);
}

/* ================= the list of names ================= */

static void close_list(Pack *k)
{
    if (k->f >= 0)
        os_close(k->f);
    k->f = -1;
    k->n = 0;
}

/* Asks the program for the names and finds the rows. */
static int read_list(Pack *k)
{
    u8 buf[256];
    u32 pos = 0;
    i16 got, i;
    int start = 1, r;

    close_list(k);
    k->more = 0;
    k->cmd[0] = 0;
    k->over = 0;
    if (k->from[0] == 0) {
        add(k, "mdir -b a:", 0);
    } else if (packed(k->from)) {
        add(k, "gzip -dc <", 0);
        add(k, k->from, 1);
        add(k, " | tar -tf -", 0);
    } else {
        add(k, "tar -tf ", 0);
        add(k, k->from, 1);
    }
    r = run(k);
    if (r != 0)
        return r;
    k->f = os_open(k->list, OS_RD);
    if (k->f < 0)
        return (int)k->f;
    while ((got = os_read(k->f, buf, sizeof buf)) > 0)
        for (i = 0; i < got; i++, pos++) {
            if (start && buf[i] != '\n') {
                if (k->n == ROWS_MAX) {
                    k->more = 1;
                    return 0;
                }
                k->at[k->n++] = pos;
            }
            start = buf[i] == '\n';
        }
    return got < 0 ? (int)got : 0;
}

static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    const Pack *k = (const Pack *)ctx;
    i16 n;
    char *e;

    buf[0] = 0;
    if (row >= k->n || os_seek(k->f, (i32)k->at[row], OS_SEEK_SET) < 0)
        return;
    n = os_read(k->f, buf, (u16)(size - 1));
    buf[GUS_MAX(n, 0)] = 0;
    e = strchr(buf, '\n');
    if (e != NULL)
        *e = 0;
}

/* ================= taking out ================= */

/* The first file that would be replaced: 1 and its name. Each tar has its own
 * idea of an option that keeps files, and that of NetBSD does not keep them. */
static int in_the_way(Pack *k, int sel, char *name, u16 size)
{
    char path[GUS_PATH_MAX], dir[GUS_PATH_MAX];
    OsStat st;
    u16 i, n = 0;

    dir[0] = 0;
    if (sel >= 0) {
        row_text(k, (u16)sel, dir, sizeof dir);
        n = (u16)strlen(dir);
        if (n > 0 && dir[n - 1] != '/')
            n = 0;                      /* a file: only this row */
    }
    for (i = 0; i < k->n; i++) {
        if (sel >= 0 && n == 0 && i != (u16)sel)
            continue;
        row_text(k, i, name, size);
        if ((n > 0 && strncmp(name, dir, n) != 0) || name[0] == 0 ||
            name[strlen(name) - 1] == '/')
            continue;
        if (os_path_join(path, sizeof path, k->dest, k->from[0] ? name
                         : os_path_base(name)) == GE_OK &&
            os_stat(path, &st) == GE_OK && !st.is_dir)
            return 1;
    }
    return 0;
}

/* sel: the row, or -1 for all. */
static void take_out(Pack *k, int sel, int replace)
{
    char name[GUS_PATH_MAX];
    int r;

    if (!replace && in_the_way(k, sel, name, sizeof name)) {
        tui_msgboxf(tui_str(STR_PK_CANNOT_TAKE), TUI_MB_OK,
                    tui_str(STR_PK_THERE), name);
        return;
    }
    name[0] = 0;
    if (sel >= 0)
        row_text(k, (u16)sel, name, sizeof name);
    if (doc_finish_all() == GE_CANCEL)
        return;
    begin(k, k->dest);
    if (k->from[0] == 0) {
        add(k, "mcopy -sn ", 0);        /* asks nothing */
        add(k, sel >= 0 ? name : "a:*", 1);
        add(k, " . </dev/null", 0);
    } else {
        if (packed(k->from)) {
            add(k, "gzip -dc <", 0);
            add(k, k->from, 1);
            add(k, " | tar -xf -", 0);
        } else {
            add(k, "tar -xf ", 0);
            add(k, k->from, 1);
        }
        if (sel >= 0)
            add_name(k, name);
    }
    /* The list must live: the messages go elsewhere. */
    os_close(k->f);
    k->f = -1;
    gus_strlcpy(name, k->list, sizeof name);
    if (os_tmp_name(k->list, sizeof k->list) != GE_OK)
        gus_strlcpy(k->list, name, sizeof k->list);
    r = run(k);
    if (r != 0)
        complain(k, STR_PK_CANNOT_TAKE, r);
    else
        app_notifyf(tui_str(STR_PK_TAKEN),
                    app_path_fit(k->cmd, GUS_PATH_MAX, k->dest,
                                 tui_str(STR_PK_TAKEN)));
    if (strcmp(k->list, name) != 0)
        os_remove(k->list);
    gus_strlcpy(k->list, name, sizeof k->list);
    k->f = os_open(k->list, OS_RD);
}

/* The tagged files of the pane, or the highlighted one, as arguments. */
static int add_files(Pack *k)
{
    DkEnt e;
    u16 i, n = 0;

    for (i = 0; i < k->pane->count; i++) {
        dk_pane_get(k->pane, i, &e);
        if (k->ntag > 0 ? !(e.flags & DKF_TAG)
                        : i != k->pane->cur || (e.flags & DKF_UP))
            continue;
        if (!add_name(k, e.name))
            return GE_TOOBIG;
        n++;
    }
    return n > 0 ? GE_OK : GE_NOTFOUND;
}

/* Copies them to the floppy. */
static int put_in(Pack *k, int replace)
{
    char dir[GUS_PATH_MAX];
    int r = dk_pane_dir(k->pane, dir, sizeof dir);

    if (r != GE_OK || doc_finish_all() == GE_CANCEL)
        return r;
    begin(k, dir);
    add(k, replace ? "mcopy -so" : "mcopy -s", 0);
    r = add_files(k);
    if (r == GE_OK) {
        add(k, " a: </dev/null", 0);
        close_list(k);
        r = run(k);
    }
    if (r != 0)
        complain(k, STR_PK_CANNOT_PUT, r);
    return r;
}

/* ================= the dialog ================= */

static int pack_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Pack *k = (Pack *)ctx;
    char dir[GUS_PATH_MAX];
    const int replace = msg == TUI_DM_INIT ? 0
        : tui_dlg_get_check(d, ID_PK_REPLACE);
    int r;

    if (msg == TUI_DM_INIT) {
        tui_dlg_list(d, ID_PK_LIST, k->n, row_text, k);
        tui_dlg_set_text(d, ID_PK_DEST, os_path_show(k->dest));
        tui_dlg_enable(d, ID_PK_PUT, k->from[0] == 0 && k->pane != NULL);
        return 0;
    }
    if (msg != TUI_DM_BUTTON || id == IDCANCEL)
        return 0;
    if (id == ID_PK_PUT) {
        put_in(k, replace);
        r = read_list(k);
        tui_dlg_list(d, ID_PK_LIST, k->n, row_text, k);
        if (r != 0)
            complain(k, STR_PK_CANNOT_READ, r);
        return 1;
    }
    tui_dlg_get_text(d, ID_PK_DEST, dir, sizeof dir);
    r = dk_resolve(k->dest, sizeof k->dest, k->dest, dir);
    if (r == GE_OK && k->n > 0)
        take_out(k, id == ID_PK_ALL ? -1 : (int)tui_dlg_get_sel(d, ID_PK_LIST),
                 replace);
    tui_dlg_refresh(d, ID_PK_LIST);
    return 1;
}

static Pack *new_pack(void)
{
    Pack *k = (Pack *)mem_pcalloc(sizeof *k);

    if (k == NULL)
        return NULL;
    k->f = -1;
    k->cmd = (char *)mem_palloc(CMD_MAX + 16);   /* see run() */
    if (k->cmd == NULL || os_tmp_name(k->list, sizeof k->list) != GE_OK) {
        mem_pfree(k->cmd);
        mem_pfree(k);
        return NULL;
    }
    return k;
}

static void free_pack(Pack *k)
{
    close_list(k);
    os_remove(k->list);
    mem_pfree(k->at);
    mem_pfree(k->cmd);
    mem_pfree(k);
}

static void browse(Pack *k)
{
    TuiDlg *d;
    const char *topic;
    int r;

    k->at = (u32 *)mem_palloc((u16)(ROWS_MAX * sizeof *k->at));
    r = k->at == NULL ? GE_NOMEM : read_list(k);
    if (r != 0) {
        complain(k, STR_PK_CANNOT_READ, r);
        return;
    }
    if (k->more)
        tui_status_msgf(tui_str(STR_PK_MORE), (unsigned)ROWS_MAX);
    d = tui_dlg_create((u16)(k->from[0] ? DLG_PK_ARCHIVE : DLG_PK_FLOPPY),
                       pack_proc, k);
    if (d == NULL)
        return;
    topic = tui_help_context("archive");
    tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_free(d);
}

/* 1 if this system has no such programs, which was said. */
static int none_here(void)
{
    if (!os_names_83())
        return 0;
    tui_msgbox(tui_str(STR_PK_ARCHIVE), tui_str(STR_PK_NOT_HERE), TUI_MB_OK);
    return 1;
}

/* ================= commands of the file manager ================= */

/* Packs the files into a new archive. Returns 1 if there is one. */
static int make_archive(Pack *k)
{
    char dir[GUS_PATH_MAX], tmp[GUS_PATH_MAX], name[OS_NAME_MAX];
    OsStat st;
    DkEnt e;
    int r;

    dk_pane_get(k->pane, k->pane->cur, &e);
    gus_fmt(name, sizeof name, "%s.tar", k->ntag == 0 ? e.name : "files");
    r = dk_pane_dir(k->pane, dir, sizeof dir);
    if (r != GE_OK || (k->ntag == 0 && (e.flags & DKF_UP)))
        return 0;
    if (tui_prompt_file(tui_str(STR_PK_ARCHIVE), tui_str(STR_PK_NAME), name,
                   sizeof name) != IDOK || name[0] == 0)
        return 0;
    r = dk_resolve(k->from, sizeof k->from, dir, name);
    if (r == GE_OK && os_stat(k->from, &st) == GE_OK) {
        if (st.is_dir)
            r = GE_EXISTS;
        else if (tui_msgboxf(tui_str(STR_PK_ARCHIVE), TUI_MB_YESNO,
                             tui_str(STR_REPLACE), name) != IDYES)
            return 0;
    }
    if (doc_finish_all() == GE_CANCEL)
        return 0;
    if (r == GE_OK && gus_fmt(tmp, sizeof tmp, "%s.new", k->from) >=
        sizeof tmp - 1)
        r = GE_TOOBIG;
    begin(k, dir);
    add(k, "tar -cf ", 0);
    add(k, tmp, 1);
    if (r == GE_OK)
        r = add_files(k);
    if (r == GE_OK && packed(k->from)) {
        add(k, " && gzip ", 0);
        add(k, tmp, 1);
        add(k, " && mv ", 0);
        add(k, tmp, 1);
        add(k, ".gz ", 0);
        add(k, tmp, 1);
    }
    if (r == GE_OK)
        r = run(k);
    if (r == 0)
        r = os_rename(tmp, k->from);
    if (r != 0) {
        os_remove(tmp);
        complain(k, STR_PK_CANNOT_MAKE, r);
        return 0;
    }
    app_notifyf(tui_str(STR_PK_MADE), name);
    return 1;
}

#endif

/* The tagged documents, or the highlighted one, for another machine. */
static int for_another(DkPane *p)
{
    const char *doc[SYNC_DOCS];
    char dir[GUS_PATH_MAX], *names, *at;
    DkEnt e;
    u16 i;
    int n = 0, r = dk_pane_dir(p, dir, sizeof dir);

    names = r == GE_OK ? (char *)mem_palloc(SYNC_DOCS * GUS_PATH_MAX) : NULL;
    if (names == NULL)
        return 0;
    for (i = 0; i < p->count; i++) {
        dk_pane_get(p, i, &e);
        if ((p->ntag > 0 ? !(e.flags & DKF_TAG) : i != p->cur) ||
            (e.flags & DKF_DIR))
            continue;
        at = names + n * GUS_PATH_MAX;
        /* All of them or none: nobody would miss one here. */
        if (n == SYNC_DOCS ||
            os_path_join(at, GUS_PATH_MAX, dir, e.name) != GE_OK) {
            tui_error(tui_str(STR_SY_EXPORT), GE_TOOBIG);
            mem_pfree(names);
            return 0;
        }
        doc[n++] = at;
    }
    r = n > 0 && app_module("sync") != NULL ? sync_export_ask(dir, doc, n) : 0;
    if (n == 0)
        scr_bell();
    mem_pfree(names);
    return r;
}

int dk_pack_command(u16 cmd, DkPane *p)
{
#ifdef GUS_FULL
    Pack *k;
    int r = 0;
#endif

    if (cmd == CMD_SYNC_EXPORT) {
        dk_pane_finish(p);
        return for_another(p);
    }
#ifdef GUS_FULL
    if (none_here())
        return 0;
    dk_pane_finish(p);
    k = new_pack();
    if (k == NULL) {
        tui_error(tui_str(STR_PK_ARCHIVE), GE_NOMEM);
        return 0;
    }
    k->pane = p;
    k->ntag = p->ntag;
    if (cmd == CMD_PACK_ARCHIVE) {
        r = make_archive(k);
    } else if (dk_pane_dir(p, k->dest, sizeof k->dest) == GE_OK) {
        browse(k);
        r = 1;
    }
    free_pack(k);
    return r;
#else
    return 0;
#endif
}

#ifdef GUS_FULL
/* ================= the module that opens archives ================= */

static int archive_init(void)
{
    return GE_OK;
}

static int archive_open(const char *path)
{
    Pack *k;

    if (path == NULL || none_here())
        return GE_CANCEL;
    k = new_pack();
    if (k == NULL) {
        tui_error(tui_str(STR_PK_CANNOT_READ), GE_NOMEM);
        return GE_NOMEM;
    }
    gus_strlcpy(k->from, path, sizeof k->from);
    gus_strlcpy(k->dest, path, sizeof k->dest);
    dk_cut_last(k->dest);
    browse(k);
    free_pack(k);
    return GE_CANCEL;           /* no window */
}

const GusModule archive_module = {
    "archive", "Archive", ";tar;tgz;taz;gz;z", archive_init, archive_open,
    NULL, NULL
};
#endif
