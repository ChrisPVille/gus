/* tmxfui.c -- Term: files by XMODEM and YMODEM (tmxfer.c), and on Unix by
 * ZMODEM with the programs sz and rz of the system (DK-16).
 *
 * A file that is there already is never written over: what comes gets a number
 * into its name. One that did not come completely is removed, but for rz,
 * which can continue it. */
#include "term_int.h"
#include "gusres.h"
#include <string.h>

#define SHOW_MS 250

typedef struct Job {
    Xm x;
    char dir[GUS_PATH_MAX];             /* to receive into */
    char name[OS_NAME_MAX];             /* XMODEM: what to call it */
    char path[GUS_PATH_MAX];            /* the file in hand */
    u8 given;                           /* sending: it has been given */
} Job;

/* ================= names ================= */

/* A name that comes from the other side as one of this system, in dir, that no
 * file has. */
static int free_name(const char *dir, const char *name, char *buf, u16 size)
{
    const int dos = os_names_83();
    char base[OS_NAME_MAX], ext[OS_NAME_MAX], now[OS_NAME_MAX + 8];
    const char *dot = strrchr(name, '.');
    u16 n = 0, e = 0, i, most;
    OsStat st;
    int k, r;

    if (dot == name)
        dot = NULL;
    for (i = 0; name[i] && name + i != dot && n < sizeof base - 8; i++)
        base[n++] = (char)(gus_isalnum((u8)name[i]) || name[i] == '-' ||
                           (!dos && (u8)name[i] >= '+' && name[i] != '/' &&
                            name[i] != '\\') ? name[i] : '_');
    if (n == 0)
        base[n++] = '_';
    if (dot != NULL)
        for (dot++; *dot && e < (u16)(dos ? 3 : 20); dot++)
            ext[e++] = (char)(gus_isalnum((u8)*dot) ? *dot : '_');
    ext[e] = 0;
    for (k = 0; k < 1000; k++) {
        most = (u16)(dos ? (k == 0 ? 8 : k < 10 ? 6 : k < 100 ? 5 : 4)
                         : sizeof base - 8);
        base[GUS_MIN(n, most)] = 0;
        if (k == 0)
            gus_fmt(now, sizeof now, e ? "%s.%s" : "%s", base, ext);
        else
            gus_fmt(now, sizeof now, e ? "%s-%d.%s" : "%s-%d", base, k, ext);
        r = os_path_join(buf, size, dir, now);
        if (r != GE_OK)
            return r;
        if (os_stat(buf, &st) != GE_OK)
            return GE_OK;
    }
    return GE_EXISTS;
}

/* ================= our own protocols ================= */

static i16 line_read(void *ctx, u8 *buf, u16 n)
{
    (void)ctx;
    return os_ser_read(buf, n);
}

static i16 line_write(void *ctx, const u8 *buf, u16 n)
{
    (void)ctx;
    return os_ser_write(buf, n);
}

static u32 line_clock(void *ctx)
{
    (void)ctx;
    return os_ticks();
}

static OsFile next_file(void *ctx, char *name, u16 size, u32 *len, u32 *mtime)
{
    Job *j = (Job *)ctx;
    OsStat st;

    if (j->given)
        return GE_EOF;
    j->given = 1;
    if (os_stat(j->path, &st) == GE_OK) {
        *len = st.size;
        *mtime = st.mtime;
    }
    gus_strlcpy(name, os_path_base(j->path), size);
    return os_open(j->path, OS_RD);
}

static OsFile create_file(void *ctx, const char *name, u32 len)
{
    Job *j = (Job *)ctx;
    const int r = free_name(j->dir, *name ? name : j->name, j->path,
                            sizeof j->path);

    (void)len;
    return r != GE_OK ? r : os_open(j->path, OS_WR | OS_CREATE | OS_EXCL);
}

static int file_done(void *ctx, OsFile f, int whole, u32 mtime)
{
    Job *j = (Job *)ctx;
    int r = os_close(f);

    (void)mtime;                        /* gusos cannot set it */
    if ((!whole || r != GE_OK) && !(j->x.flags & XM_SEND))
        os_remove(j->path);
    return r;
}

static void run_own(Job *j, int flags)
{
    static const XmIo io = { NULL, line_read, line_write, line_clock,
                             next_file, create_file, file_done };
    XmIo mine = io;
    u32 shown = os_ticks(), t, at = 0;
    int r;

    mine.ctx = j;
    xm_start(&j->x, flags, &mine);
    while ((r = xm_step(&j->x)) == GE_BUSY) {
        t = os_ticks();
        if (t - shown >= SHOW_MS) {
            shown = t;
            if (tui_progress_update((u16)(j->x.size == 0 ?
                    (j->x.at >> 10) % 1000 :
                    j->x.size > 4000000UL ? j->x.at / (j->x.size / 1000) :
                    j->x.at * 1000 / j->x.size)) != GE_OK) {
                xm_cancel(&j->x);
                r = GE_CANCEL;
                break;
            }
        }
        if (at == j->x.at)
            os_sleep(5);
        at = j->x.at;
    }
    tui_progress_end();
    if (r != GE_OK && r != GE_CANCEL)
        tui_error(tui_str(flags & XM_SEND ? STR_TM_SEND : STR_TM_RECV), r);
    else if (r == GE_OK && j->x.files > 0 && !(flags & XM_SEND)) {
        app_notifyf(tui_str(STR_TM_GOT_N), (int)j->x.files);
        tui_msgboxf(tui_str(STR_TM_FILES), TUI_MB_OK, tui_str(STR_TM_GOT),
                    (int)j->x.files, os_path_show(j->path),
                    (int)j->x.errors);
    }
    else if (r == GE_OK)
        app_notifyf(tui_str(STR_TM_DONE), (int)j->x.files,
                        (int)j->x.errors);
    else
        tm_say(STR_TM_STOPPED);
}

/* ================= sz and rz ================= */

/* "/": how much of how much, as sz and rz tell it. */
static u16 how_far(const char *path)
{
    char buf[121], *s;
    i32 a = 0, b = 0;
    u16 r = 0;
    OsFile f = os_open(path, OS_RD);
    i16 n;

    if (f < 0)
        return 0;
    a = os_seek(f, 0, OS_SEEK_END);
    os_seek(f, GUS_MAX(a - 120, 0), OS_SEEK_SET);
    n = os_read(f, buf, sizeof buf - 1);
    os_close(f);
    buf[n > 0 ? n : 0] = 0;
    s = strrchr(buf, '/');
    if (s != NULL && gus_atoi(s + 1, &b) > 0 && b > 0) {
        while (s > buf && gus_isdigit((u8)s[-1]))
            s--;
        if (gus_atoi(s, &a) > 0 && a <= b)
            r = (u16)(b > 2000000L ? a / (b / 1000) : a * 1000 / b);
    }
    return r;
}

/* Appends s in quotes for the shell. */
static void quoted(char *cmd, u16 size, const char *s)
{
    char c[5];

    gus_strlcat(cmd, " '", size);
    for (; *s; s++) {
        gus_strlcpy(c, "'\\''", sizeof c);
        if (*s != '\'') {
            c[0] = *s;
            c[1] = 0;
        }
        gus_strlcat(cmd, c, size);
    }
    gus_strlcat(cmd, "'", size);
}

static void run_zmodem(Job *j, int send, int resume)
{
    char tmp[GUS_PATH_MAX], cmd[2 * GUS_PATH_MAX];
    int r, st = 0, stop = 0;

    if (os_run(send ? "command -v sz >/dev/null 2>&1"
                    : "command -v rz >/dev/null 2>&1", NULL, NULL) != 0) {
        tui_msgbox(tui_str(STR_TM_FILES), tui_str(STR_TM_NO_RZ), TUI_MB_OK);
        return;
    }
    r = os_tmp_name(tmp, sizeof tmp);
    if (send) {
        gus_strlcpy(cmd, resume ? "exec sz -b -r" : "exec sz -b", sizeof cmd);
        quoted(cmd, sizeof cmd, j->path);
    } else {
        /* -E: a file that is there keeps its name, the new one gets another. */
        gus_strlcpy(cmd, "cd", sizeof cmd);
        quoted(cmd, sizeof cmd, j->dir);
        gus_strlcat(cmd, resume ? " && exec rz -b -r" : " && exec rz -b -E",
                    sizeof cmd);
    }
    if (r == GE_OK)
        r = os_ser_help(cmd, tmp);
    if (r != GE_OK) {
        tui_error(tui_str(send ? STR_TM_SEND : STR_TM_RECV), r);
        return;
    }
    tui_progress_begin(tui_str(STR_TM_FILES), tui_str(send ? STR_TM_SENDING
                                                      : STR_TM_RECEIVING));
    while ((r = os_ser_helped(&st, stop)) == 0) {
        stop = 0;
        os_sleep(100);
        if (tui_progress_update(how_far(tmp)) != GE_OK)
            stop = 1;
    }
    tui_progress_end();
    os_remove(tmp);
    if (r == 1 && st == 0)
        app_notify(tui_str(send ? STR_TM_RZ_SENT : STR_TM_RECEIVED));
    else
        tui_msgboxf(tui_str(STR_TM_FILES), TUI_MB_OK, tui_str(STR_TM_RZ_BAD),
                    st);
}

/* ================= what the user wants ================= */

static int xfer_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    const int send = *(const int *)ctx;
    char dir[GUS_PATH_MAX];

    (void)id;
    if (msg != TUI_DM_INIT)
        return 0;
    if (os_names_83())
        tui_dlg_enable(d, ID_TM_Z, 0);
    tui_dlg_set_radio(d, ID_TM_Y);
    tui_dlg_enable(d, ID_TM_XK, send);
    tui_dlg_set_text(d, ID_TM_WHAT, tui_str(send ? STR_TM_WHAT_SEND
                                                 : STR_TM_WHAT_RECV));
    if (!send && os_dir_data(dir, sizeof dir) == GE_OK)
        tui_dlg_set_text(d, ID_TM_PATH, dir);
    return 0;
}

void tm_xfer(int send)
{
    Job *j = (Job *)mem_pcalloc(sizeof *j);
    OsSerSet plain = tm->conn.set;
    TuiDlg *d = j != NULL ? tui_dlg_create(DLG_TM_XFER, xfer_proc, &send)
                          : NULL;
    const char *topic;
    int id, how, resume;
    OsStat st;

    if (d == NULL) {
        mem_pfree(j);
        tui_error(tui_str(STR_TM_FILES), GE_NOMEM);
        return;
    }
    if (send) {
        gus_strlcpy(j->path, app_start_dir(), sizeof j->path);
        if (tui_file_dialog(tui_str(STR_TM_FILES), j->path, sizeof j->path,
                            NULL, TUI_FD_OPEN) == IDOK)
            tui_dlg_set_text(d, ID_TM_PATH, j->path);
    }
    topic = tui_help_context("termfiles");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    how = tui_dlg_get_radio(d, ID_TM_Z);
    resume = tui_dlg_get_check(d, ID_TM_RESUME);
    tui_dlg_get_text(d, ID_TM_PATH, j->path, sizeof j->path);
    tui_dlg_free(d);
    if (id == IDOK && j->path[0]) {
        if (!send) {
            /* XMODEM does not tell a name: the path is that of the file. */
            gus_strlcpy(j->dir, j->path, sizeof j->dir);
            gus_strlcpy(j->name, "received", sizeof j->name);
            if ((how == ID_TM_X || how == ID_TM_XK) &&
                (os_stat(j->path, &st) != GE_OK || !st.is_dir)) {
                gus_strlcpy(j->name, os_path_base(j->path), sizeof j->name);
                id = (int)(os_path_base(j->path) - j->path);
                gus_strlcpy(j->dir, id > 0 ? j->path : ".", sizeof j->dir);
                if (id > 0)
                    j->dir[GUS_MAX(id - 1, 1)] = 0;
            }
        }
        /* All 256 values are data now. */
        plain.bits = 8;
        plain.parity = 'N';
        plain.flow &= (u8)~OS_SER_XON;
        os_ser_set(&plain);
        if (how == ID_TM_Z) {
            run_zmodem(j, send, resume);
        } else {
            tui_progress_begin(tui_str(STR_TM_FILES),
                               tui_str(send ? STR_TM_SENDING
                                            : STR_TM_RECEIVING));
            run_own(j, (send ? XM_SEND : 0) | (how == ID_TM_Y ? XM_YMODEM :
                    how == ID_TM_XK ? XM_1K : 0));
        }
        os_ser_set(&tm->conn.set);
    }
    mem_pfree(j);
}
