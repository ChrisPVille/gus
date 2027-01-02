/* appfile.c -- files of the session: safe replacement of settings files,
 * copying, the trash. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "tui_dlg.h"
#include "app_int.h"
#include <string.h>

#define COPY_BUF 4096

int app_config_path(char *buf, u16 size, const char *name)
{
    char dir[GUS_PATH_MAX];
    int r = os_dir_config(dir, sizeof dir);

    return r == GE_OK ? os_path_join(buf, size, dir, name) : r;
}

void app_dir_text(char *buf, u16 size, const char *path, u16 len)
{
    char home[GUS_PATH_MAX];
    u16 n = 0;

    /* Without the '/' at the end, unless it is the root. */
    if (len > 1 && path[len - 1] == '/' && path[len - 2] != ':')
        len--;
    buf[0] = 0;
    if (size < 4)
        return;
    if (!os_names_83() && os_dir_home(home, sizeof home) == GE_OK)
        n = (u16)strlen(home);
    if (n > 1 && len >= n && memcmp(path, home, n) == 0 &&
        (len == n || path[n] == '/')) {
        path += n - 1;                  /* one character is the ~ */
        len = (u16)(len - n + 1);
    } else {
        n = 0;
    }
    if (len > size - 1) {
        path += len - (size - 1);
        len = (u16)(size - 1);
        n = 0;
        home[0] = '>';
    } else {
        home[0] = '~';
    }
    memcpy(buf, path, len);
    buf[len] = 0;
    if (n > 0 || home[0] == '>')
        buf[0] = home[0];
    (void)os_path_show(buf);
}

/* ---- what dialogs were left with ---- */

static void *kept[KEPT_COUNT];

void *app_kept(int which, u16 size, const char *title)
{
    if (kept[which] == NULL) {
        kept[which] = mem_pcalloc(size);
        if (kept[which] == NULL)
            tui_error(title, GE_NOMEM);
    }
    return kept[which];
}

void app_kept_free(void)
{
    int i;

    for (i = 0; i < KEPT_COUNT; i++) {
        mem_pfree(kept[i]);
        kept[i] = NULL;
    }
}

/* ---- where documents go ---- */

u8 app_no_file;

const char *app_start_dir(void)
{
    char dir[GUS_PATH_MAX];
    const char *set;

    if (tui_file_last == NULL) {
        set = app_setting("home.dir", "");
        if (*set)
            return set;
        if (app_no_file && os_in_home() && os_dir_data(dir, sizeof dir) == GE_OK)
            tui_file_at(dir);
    }
    return tui_file_last != NULL ? tui_file_last : ".";
}

/* ---- replacing a settings file ---- */

AppSave *app_save_begin(const char *name, int *status)
{
    AppSave *s = (AppSave *)mem_palloc(sizeof *s);
    int r;

    if (s == NULL) {
        *status = GE_NOMEM;
        return NULL;
    }
    r = app_config_path(s->path, sizeof s->path, name);
    if (r == GE_OK)
        r = app_config_path(s->tmp, sizeof s->tmp, "gus.tmp");
    if (r == GE_OK) {
        s->f = os_open(s->tmp, OS_WR | OS_CREATE | OS_TRUNC);
        r = s->f < 0 ? s->f : GE_OK;
    }
    *status = r;
    if (r != GE_OK) {
        mem_pfree(s);
        return NULL;
    }
    io_wr_file(&s->w, s->f, s->buf, sizeof s->buf);
    return s;
}

int app_save_end(AppSave *s)
{
    int r = io_flush(&s->w), k;

    if (r == GE_OK)
        r = os_sync(s->f);
    k = os_close(s->f);
    if (r == GE_OK)
        r = k;
    if (r == GE_OK) {
        /* A file the user made private stays private. A new one has no
         * permissions to copy. */
        k = os_copy_mode(s->path, s->tmp);
        r = k == GE_OK || k == GE_NOTFOUND ? os_rename(s->tmp, s->path) : k;
    }
    if (r != GE_OK)
        os_remove(s->tmp);
    mem_pfree(s);
    return r;
}

/* ---- copying ---- */

static int copy_bytes(OsFile in, OsFile out, u32 size, u8 *buf,
                      AppProgressFn fn, void *ctx)
{
    u32 done = 0, unit = size / 1000 + 1;
    i16 n;
    int r;

    for (;;) {
        n = os_read(in, buf, COPY_BUF);
        if (n <= 0)
            return n;
        if ((r = os_write(out, buf, (u16)n)) < 0)
            return r;
        done += (u16)n;
        r = fn != NULL ? fn(ctx, (u16)GUS_MIN(done / unit, 1000)) : GE_OK;
        if (r != GE_OK)
            return r;
    }
}

/* The copy gets a name of its own first: if both paths lead to the same
 * file through a link, or the copy fails, the target is still whole. */
int app_copy_file(const char *from, const char *to, AppProgressFn fn,
                  void *ctx)
{
    char tmp[GUS_PATH_MAX];
    OsStat st;
    OsFile in, out;
    u8 *buf;
    int r, k;

    r = os_stat(from, &st);
    if (r != GE_OK)
        return r;
    if (st.is_dir)
        return GE_UNSUPPORTED;
    k = (int)(os_path_base(to) - to);
    if (k + 13 > GUS_PATH_MAX)
        return GE_TOOBIG;
    memcpy(tmp, to, (u16)k);
    gus_strlcpy(tmp + k, "guscopy.tmp", (u16)(GUS_PATH_MAX - k));
    buf = (u8 *)mem_palloc(COPY_BUF);
    if (buf == NULL)
        return GE_NOMEM;
    in = os_open(from, OS_RD);
    if (in < 0) {
        mem_pfree(buf);
        return in;
    }
    out = os_open(tmp, OS_WR | OS_CREATE | OS_TRUNC);
    if (out < 0) {
        r = out;
    } else {
        r = copy_bytes(in, out, st.size, buf, fn, ctx);
        /* The file it replaces, or a move deletes, may be the only other. */
        k = os_close_sync(out);
        if (r == GE_OK)
            r = k;
        if (r == GE_OK)
            r = os_rename(tmp, to);
        if (r == GE_OK)
            os_copy_mode(from, to);     /* the contents matter more */
        else
            os_remove(tmp);
    }
    os_close(in);
    mem_pfree(buf);
    return r;
}

/* ---- the trash ---- */

int app_trash_dir(char *buf, u16 size)
{
    char dir[GUS_PATH_MAX];
    int r = os_dir_data(dir, sizeof dir);

    if (r == GE_OK)
        r = os_path_join(buf, size, dir, "trash");
    if (r == GE_OK) {
        r = os_mkdir(buf);
        if (r == GE_EXISTS)
            r = GE_OK;
    }
    return r;
}

/* Finds a free name in the trash like `base`: "report.gw", "report~1.gw",
 * and on DOS "LONGNA~1.TXT". */
static int free_name(char *path, u16 size, const char *dir, const char *base)
{
    char name[OS_NAME_MAX], num[8];
    const char *ext = os_path_ext(base);
    u16 stem = (u16)(*ext ? ext - base - 1 : (int)strlen(base));
    u16 most = (u16)(os_names_83() ? 8 : OS_NAME_MAX - 2 - (int)strlen(ext));
    u16 n, len;
    OsStat st;
    int r;

    if (strlen(ext) > 40)
        return GE_TOOBIG;
    num[0] = 0;
    for (n = 1; n < 10000; n++) {
        len = (u16)(most - strlen(num));
        len = GUS_MIN(stem, len);
        memcpy(name, base, len);
        name[len] = 0;
        gus_strlcat(name, num, sizeof name);
        if (*ext) {
            gus_strlcat(name, ".", sizeof name);
            gus_strlcat(name, ext, sizeof name);
        }
        r = os_path_join(path, size, dir, name);
        if (r != GE_OK)
            return r;
        if (gus_stricmp(name, "index") != 0 &&
            os_stat(path, &st) == GE_NOTFOUND)
            return GE_OK;
        gus_fmt(num, sizeof num, "~%u", (unsigned)n);
    }
    return GE_EXISTS;
}

/* 1 if nothing is in a directory. */
static int dir_is_empty(const char *path)
{
    OsDirEnt e;
    OsDir d;
    int r;

    if (os_opendir(&d, path) != GE_OK)
        return 0;
    r = os_readdir(&d, &e);
    os_closedir(&d);
    return r == GE_EOF;
}

/* Moves by renaming, or where that is impossible (another disk; on DOS a
 * directory) by making it anew. */
static int move_there(const char *from, const char *to, int is_dir)
{
    int r = os_rename(from, to);

    if (r == GE_OK || r == GE_NOTFOUND)
        return r;
    r = is_dir ? os_mkdir(to) : app_copy_file(from, to, NULL, NULL);
    if (r != GE_OK)
        return r;
    r = is_dir ? os_rmdir(from) : os_remove(from);
    if (r != GE_OK) {
        if (is_dir)
            os_rmdir(to);
        else
            os_remove(to);
    }
    return r;
}

/* CONTRACT NOTE: a directory that is not empty gives GE_EXISTS. The time in
 * the index is in seconds since 1970, as in journals and locks. */
int app_trash(const char *path)
{
    char dir[GUS_PATH_MAX], from[GUS_PATH_MAX], to[GUS_PATH_MAX];
    char line[OS_NAME_MAX + GUS_PATH_MAX + 16];
    OsStat st;
    OsFile f;
    u16 n;
    int r;

    r = os_stat(path, &st);
    if (r != GE_OK)
        return r;
    if (st.is_dir && !dir_is_empty(path))
        return GE_EXISTS;
    r = os_path_abs(from, sizeof from, path);
    if (r == GE_OK)
        r = app_trash_dir(dir, sizeof dir);
    if (r == GE_OK)
        r = free_name(to, sizeof to, dir, os_path_base(from));
    if (r == GE_OK)
        r = os_path_join(dir, sizeof dir, dir, "index");
    if (r != GE_OK)
        return r;
    /* Opened first: without the index nothing could be found again. */
    f = os_open(dir, OS_WR | OS_CREATE | OS_APPEND);
    if (f < 0)
        return f;
    r = move_there(from, to, st.is_dir);
    if (r == GE_OK) {
        n = gus_fmt(line, sizeof line, "%s\t%s\t%lu\n", os_path_base(to),
                    from, (unsigned long)os_time());
        if (os_write(f, line, n) != (i16)n) {
            r = GE_IO;
            move_there(to, from, st.is_dir);
        }
    }
    os_close(f);
    return r;
}
