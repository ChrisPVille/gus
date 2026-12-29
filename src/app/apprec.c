/* apprec.c -- the list of recent documents, <config>/recent. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "app_int.h"
#include <string.h>

static char *recent[APP_RECENT_MAX];
static u8 nrecent;
static u8 loaded;

void app_recent_free(void)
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

    app_recent_free();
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

/* Reads the file again first: another session of the user may have added to
 * it. That the list cannot be saved is no reason to bother the user. */
void app_recent_add(const char *path)
{
    char abs[GUS_PATH_MAX];
    AppSave *s;
    char *t;
    int i, r;

    if (os_path_abs(abs, sizeof abs, path) != GE_OK ||
        strchr(abs, '\n') != NULL)
        return;
    load();
    if (nrecent > 0 && same(recent[0], abs))
        return;
    for (i = 0; i < nrecent && !same(recent[i], abs); i++)
        ;
    if (i == nrecent) {
        if (nrecent == APP_RECENT_MAX)
            mem_pfree(recent[--nrecent]);
        append(abs);
        i = nrecent - 1;
        if (i < 0 || !same(recent[i], abs))
            return;             /* no memory */
    }
    t = recent[i];
    memmove(recent + 1, recent, i * sizeof recent[0]);
    recent[0] = t;
    s = app_save_begin("recent", &r);
    if (s == NULL)
        return;
    for (i = 0; i < nrecent; i++) {
        io_puts(&s->w, recent[i]);
        io_puts(&s->w, os_names_83() ? "\r\n" : "\n");
    }
    app_save_end(s);
}
