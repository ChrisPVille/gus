/* appmod.c -- the modules: finding them, first use, opening documents. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "app_int.h"
#include "appparts.h"
#include "gusres.h"
#include <string.h>

static u32 used;                /* bit i: gus_modules[i] is initialised */

void app_modules_reset(void)
{
    used = 0;
}

const GusModule *app_module(const char *name)
{
    int i;

    for (i = 0; gus_modules[i]->name != NULL; i++)
        if (gus_stricmp(gus_modules[i]->name, name) == 0)
            return app_module_there(gus_modules[i]) ? gus_modules[i] : NULL;
    return NULL;
}

/* 1 if ext is an element of the list "gw;txt". */
static int in_list(const char *list, const char *ext)
{
    u16 n = (u16)strlen(ext), k;

    for (; list != NULL && *list; list += k + (list[k] == ';')) {
        for (k = 0; list[k] && list[k] != ';'; k++)
            ;
        if (k == n && gus_strnicmp(list, ext, n) == 0)
            return 1;
    }
    return 0;
}

const GusModule *app_module_for(const char *path)
{
    const char *ext = os_path_ext(path);
    int i;

    for (i = 0; *ext && gus_modules[i]->name != NULL; i++)
        if (in_list(gus_modules[i]->exts, ext) &&
            app_module_there(gus_modules[i]))
            return gus_modules[i];
    for (i = 0; gus_modules[i]->name != NULL; i++)
        if (in_list(gus_modules[i]->exts, "*"))
            return gus_modules[i];
    return NULL;
}

int app_module_use(const GusModule *m)
{
    int i, r;

    if (!app_module_there(m))
        return GE_NOTFOUND;
    for (i = 0; gus_modules[i] != m; i++)
        if (gus_modules[i]->name == NULL)
            return GE_NOTFOUND;
    if (used & ((u32)1 << i))
        return GE_OK;
    r = m->init != NULL ? m->init() : GE_OK;
    if (r == GE_OK)
        used |= (u32)1 << i;
    return r;
}

int app_module_creates(const GusModule *m)
{
    return m->exts != NULL && *m->exts != '*' && *m->exts != ';' &&
           m->open != NULL && app_module_there(m);
}

/* 1 if documents are worked on in it. Others show a file ("*") or do something
 * with it (";"). */
int app_module_works(const GusModule *m)
{
    return m->exts == NULL || (*m->exts != '*' && *m->exts != ';');
}

/* A failure that the module did not report itself. */
static int failed(const char *name, int r)
{
    char what[GUS_PATH_MAX + 20];

    gus_fmt(what, sizeof what, tui_str(STR_CANNOT_OPEN), name);
    tui_error(what, r);
    return r;
}

int app_open_in(const GusModule *m, const char *path)
{
    char abs[GUS_PATH_MAX];
    int r = os_path_abs(abs, sizeof abs, path);

    if (r == GE_OK)
        r = app_module_use(m);
    if (r != GE_OK)
        return failed(os_path_base(path), r);
    if (tui_watch != NULL)
        tui_watch(TUI_W_OPEN, 0, abs);
    r = m->open(abs);
    if (r == GE_OK) {
        if (app_module_works(m))
            app_recent_add_in(abs, m);
        if (tui_watch != NULL)
            tui_watch(TUI_W_OPENED, 0, abs);
    }
    return r;
}

/* CONTRACT NOTE: a directory opens in Desk's file manager and does not
 * enter the recent list. All errors are reported to the user, those of the
 * session here and the others by the module. */
int app_open(const char *path)
{
    const GusModule *m = app_module_for(path), *desk = app_module("desk");
    OsStat st;

    if (desk != NULL && os_stat(path, &st) == GE_OK && st.is_dir) {
        int r = app_module_use(desk);

        return r == GE_OK ? desk->open(path)
                          : failed(os_path_base(path), r);
    }
    if (m == NULL || m->open == NULL)
        return failed(os_path_base(path), GE_UNSUPPORTED);
    return app_open_in(m, path);
}

int app_new(const char *module)
{
    const GusModule *m = app_module(module);
    int r;

    if (m == NULL || m->open == NULL)
        return failed(module, GE_UNSUPPORTED);
    r = app_module_use(m);
    return r == GE_OK ? m->open(NULL) : failed(m->title, r);
}
