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

/* Appends a path if there is room. */
static void append(const char *path)
{
    u16 n = (u16)(strlen(path) + 1);
    char *s;

    if (nrecent == APP_RECENT_MAX || (s = (char *)mem_palloc(n)) == NULL)
        return;
    memcpy(s, path, n);
    recent[nrecent++] = s;
}

static void load(void)
{
    char path[GUS_PATH_MAX];
    static u8 buf[256];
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

int app_recent_count(void)
{
    if (!loaded)
        load();
    return nrecent;
}

const char *app_recent(int i)
{
    return i >= 0 && i < app_recent_count() ? recent[i] : NULL;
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

/* Changes the list in memory only: writing the file takes half a second on
 * the 68010, and whoever opens a document is waiting for it. */
void app_recent_add(const char *path)
{
    char abs[GUS_PATH_MAX], *s;
    int i;
    u16 n;

    if (os_path_abs(abs, sizeof abs, path) != GE_OK ||
        strchr(abs, '\n') != NULL)
        return;
    if (!loaded)
        load();
    if (nrecent > 0 && same(recent[0], abs))
        return;
    n = (u16)(strlen(abs) + 1);
    s = (char *)mem_palloc(n);
    if (s == NULL)
        return;
    memcpy(s, abs, n);
    for (i = 0; i < unsaved && !same(recent[i], abs); i++)
        ;
    if (i == unsaved && unsaved < APP_RECENT_MAX)
        unsaved++;
    put_first(s);
}

/* Writes over the old file, without a sync: that is ten times cheaper than
 * replacing it safely, and what a power failure can cost is this list. */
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
            io_puts(&w, os_names_83() ? "\r\n" : "\n");
        }
        r = io_flush(&w);
        if (r == GE_OK)
            (void)os_truncate(f, io_wr_tell(&w));
        os_close(f);
    }
    mem_pfree(buf);
}

/* Reads the file again first: another session of the user may have added to
 * it. That the list cannot be saved is no reason to bother the user. */
void app_recent_flush(void)
{
    char *mine[APP_RECENT_MAX];
    u8 n = unsaved, i;

    if (n == 0)
        return;
    unsaved = 0;
    memcpy(mine, recent, n * sizeof mine[0]);
    memmove(recent, recent + n, (nrecent - n) * sizeof recent[0]);
    nrecent = (u8)(nrecent - n);
    load();
    for (i = n; i > 0; i--)
        put_first(mine[i - 1]);
    write_list();
}

void app_recent_free(void)
{
    app_recent_flush();
    forget();
}
