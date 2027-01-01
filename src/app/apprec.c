/* apprec.c -- the list of recent documents, <config>/recent. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "app_int.h"
#include <string.h>

#define WRITE_BUF 2048      /* the usual list goes out in one piece */

static char *recent[APP_RECENT_MAX];
static u8 nrecent;
static u8 loaded;
static u8 unsaved;          /* so many at the front are not in the file yet */

static void forget(void)
{
    while (nrecent > 0)
        mem_pfree(recent[--nrecent]);
    loaded = 0;
}

/* An entry: the path with its NUL, then the title with its NUL. */
static char *make(const char *path, const char *title)
{
    u16 n = (u16)(strlen(path) + 1), k = (u16)(strlen(title) + 1);
    char *s = (char *)mem_palloc((u16)(n + k));

    if (s != NULL) {
        memcpy(s, path, n);
        memcpy(s + n, title, k);
    }
    return s;
}

/* 1 if opening the file from the list would be more than looking at it. Up to
 * 0.2.0-alpha1 others were noted, too: they are left out. */
static int for_work(const char *path)
{
    const GusModule *m = app_module_for(path);

    return m == NULL || app_module_works(m);
}

/* Appends a line of the file if there is room. */
static void append(char *line)
{
    char *tab = strchr(line, '\t'), *s;

    if (tab != NULL)
        *tab++ = 0;
    if (nrecent == APP_RECENT_MAX || !for_work(line) ||
        (s = make(line, tab != NULL ? tab : "")) == NULL)
        return;
    recent[nrecent++] = s;
}

static void load(void)
{
    char path[GUS_PATH_MAX + APP_TITLE_MAX];
    u8 buf[256];
    IoRd r;
    OsFile f;
    int more;
    i16 n;

    forget();
    loaded = 1;
    if (app_config_path(path, sizeof path, "recent") != GE_OK)
        return;
    f = os_open(path, OS_RD);
    if (f < 0)
        return;
    io_rd_file(&r, f, buf, sizeof buf);
    for (;;) {
        n = io_get_line(&r, path, sizeof path, &more);
        if (n < 0 && n != GE_TOOBIG)
            break;
        if (n > 0)
            append(path);
        while (n == GE_TOOBIG)
            n = io_get_line(&r, path, sizeof path, &more);
    }
    os_close(f);
}

static int same(const char *a, const char *b)
{
    return (os_names_83() ? gus_stricmp(a, b) : strcmp(a, b)) == 0;
}

/* Puts an allocated path at the front, in place of its old entry or, if the
 * list is full, of the last. */
static void put_first(char *path)
{
    int i;

    for (i = 0; i < nrecent && !same(recent[i], path); i++)
        ;
    if (i == nrecent && nrecent < APP_RECENT_MAX)
        nrecent++;
    else
        mem_pfree(recent[i == nrecent ? --i : i]);
    memmove(recent + 1, recent, i * sizeof recent[0]);
    recent[0] = path;
}

/* Reads the file (again), but keeps what is not in it yet at the front. */
static void reload(void)
{
    char *mine[APP_RECENT_MAX];
    u8 i;

    memcpy(mine, recent, unsaved * sizeof mine[0]);
    memmove(recent, recent + unsaved, (nrecent - unsaved) * sizeof recent[0]);
    nrecent = (u8)(nrecent - unsaved);
    load();
    for (i = unsaved; i > 0; i--)
        put_first(mine[i - 1]);
}

int app_recent_count(void)
{
    if (!loaded)
        reload();
    return nrecent;
}

const char *app_recent(int i)
{
    return i >= 0 && i < app_recent_count() ? recent[i] : NULL;
}

const char *app_recent_title(int i)
{
    const char *s = app_recent(i);

    return s != NULL ? s + strlen(s) + 1 : "";
}

/* Changes the list in memory only, without even reading the file: writing it
 * takes half a second on the 68010, and whoever opens a document is waiting
 * for it. */
void app_recent_add(const char *path)
{
    char abs[GUS_PATH_MAX], *s;
    int i;

    if (os_path_abs(abs, sizeof abs, path) != GE_OK ||
        strchr(abs, '\n') != NULL || !for_work(abs))
        return;
    if (nrecent > 0 && same(recent[0], abs))
        return;
    s = make(abs, "");
    if (s == NULL)
        return;
    for (i = 0; i < unsaved && !same(recent[i], abs); i++)
        ;
    if (i == unsaved && unsaved < APP_RECENT_MAX)
        unsaved++;
    put_first(s);
}

/* Writes over the old file, which is cheaper than replacing it safely: what a
 * power failure can cost is this list. It is forced to disk, as the next start
 * finds by it the documents whose files were not complete (appdoc.c). */
static void write_list(void)
{
    char path[GUS_PATH_MAX];
    IoWr w;
    OsFile f;
    u8 *buf;
    int i, r;

    if (app_config_path(path, sizeof path, "recent") != GE_OK ||
        (buf = (u8 *)mem_palloc(WRITE_BUF)) == NULL)
        return;
    f = os_open(path, OS_RDWR | OS_CREATE);
    if (f >= 0) {
        io_wr_file(&w, f, buf, WRITE_BUF);
        for (i = 0; i < nrecent; i++) {
            io_puts(&w, recent[i]);
            if (*app_recent_title(i)) {
                io_putc(&w, '\t');
                io_puts(&w, app_recent_title(i));
            }
            io_puts(&w, os_names_83() ? "\r\n" : "\n");
        }
        r = io_flush(&w);
        if (r == GE_OK)
            (void)os_truncate(f, io_wr_tell(&w));
        (void)os_close_sync(f);
    }
    mem_pfree(buf);
}

/* Reads the file again first: another session of the user may have added to
 * it. That the list cannot be saved is no reason to bother the user. */
void app_recent_flush(void)
{
    char title[APP_TITLE_MAX], *s;
    int i;

    if (unsaved == 0)
        return;
    reload();
    /* Only now: nobody waits. */
    for (i = 0; i < unsaved; i++)
        if (app_title(recent[i], title, sizeof title) &&
            (s = make(recent[i], title)) != NULL) {
            mem_pfree(recent[i]);
            recent[i] = s;
        }
    unsaved = 0;
    write_list();
}

void app_recent_free(void)
{
    app_recent_flush();
    forget();
}
