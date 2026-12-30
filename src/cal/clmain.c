/* clmain.c -- Cal as a module of the session: which calendars the user has,
 * and opening them. */
#include "cal_int.h"
#include "gusres.h"
#include <string.h>

/* ================= the user's own calendars ================= */

int cl_is_own(const char *path)
{
    char dir[GUS_PATH_MAX], abs[GUS_PATH_MAX], own[GUS_PATH_MAX];
    u16 n = (u16)(os_path_base(path) - path);

    if (os_path_abs(abs, sizeof abs, path) != GE_OK ||
        os_dir_data(dir, sizeof dir) != GE_OK ||
        os_path_join(own, sizeof own, dir, path + n) != GE_OK ||
        os_path_abs(dir, sizeof dir, own) != GE_OK)
        return 0;
    return (os_names_83() ? gus_stricmp(dir, abs) : strcmp(dir, abs)) == 0;
}

static int by_name(const void *a, const void *b)
{
    return gus_stricmp((const char *)a, (const char *)b);
}

#define NAME 16                 /* bytes of a file name; longer ones are not
                                 * looked at (CalChoice.file) */

/* The names of calendars in the data directory but for cal.grf, at most
 * CL_CALS - 1, sorted. */
static int find_names(char (*name)[NAME])
{
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX], schema[REC_NAME_MAX];
    OsDirEnt *e = (OsDirEnt *)mem_palloc(sizeof *e);
    OsDir *d = (OsDir *)mem_palloc(sizeof *d);
    int n = 0;

    if (e != NULL && d != NULL && os_dir_data(dir, sizeof dir) == GE_OK &&
        os_opendir(d, dir) == GE_OK) {
        while (n < CL_CALS - 1 && os_readdir_quick(d, e) == GE_OK) {
            if (e->is_dir || strlen(e->name) >= NAME ||
                gus_stricmp(os_path_ext(e->name), "grf") != 0 ||
                gus_stricmp(e->name, tui_str(STR_CL_FILE)) == 0 ||
                os_path_join(path, sizeof path, dir, e->name) != GE_OK ||
                rec_file_schema(path, schema, sizeof schema) != GE_OK ||
                strcmp(schema, cl_type.name) != 0)
                continue;
            gus_strlcpy(name[n++], e->name, NAME);
        }
        os_closedir(d);
    }
    mem_pfree(d);
    mem_pfree(e);
    gus_sort(name, (u16)n, NAME, by_name);
    return n;
}

int cl_own_cals(ClCal **cal, int *n, int ui)
{
    char name[CL_CALS - 1][NAME], path[GUS_PATH_MAX];
    OsStat st;
    int rc, i, found, fresh;

    *n = 0;
    rc = rec_default_path(path, sizeof path, tui_str(STR_CL_FILE));
    fresh = rc == GE_OK && os_stat(path, &st) == GE_NOTFOUND;
    if (rc != GE_OK) {
        if (ui)
            tui_error(tui_str(STR_CL_FILE), rc);
        return rc;
    }
    if (ui || !fresh) {
        rc = cl_cal_open(&cal[0], path, ui, 0);
        if (rc != GE_OK)
            return rc;
        *n = 1;
        /* Other tools can find it from now on. */
        if (fresh && !doc_read_only(cal[0]->doc))
            (void)rec_book_did(cal[0]->book, doc_save(cal[0]->doc));
    }
    found = find_names(name);
    for (i = 0; i < found; i++) {
        if (rec_default_path(path, sizeof path, name[i]) != GE_OK)
            continue;
        rc = cl_cal_open(&cal[*n], path, ui, 0);
        if (rc == GE_OK)
            ++*n;
        else if (!ui)
            return rc;
    }
    return GE_OK;
}

/* Whether a name is an element of a list separated by ';'. */
static int in_list(const char *list, const char *name)
{
    u16 n = (u16)strlen(name);

    for (; *list; list++) {
        if (gus_strnicmp(list, name, n) == 0 &&
            (list[n] == 0 || list[n] == ';'))
            return 1;
        while (*list && *list != ';')
            list++;
        if (*list == 0)
            break;
    }
    return 0;
}

/* Under which name a calendar is in the setting cal.hide. */
static const char *hide_name(const ClCal *c)
{
    return c->link ? c->title : os_path_base(doc_path(c->doc));
}

u8 cl_hidden_get(ClCal *const *cal, int n)
{
    const char *list = app_setting("cal.hide", "");
    int i, bits = 0;

    for (i = 0; i < n; i++)
        if (in_list(list, hide_name(cal[i])))
            bits |= 1 << i;
    return (u8)bits;
}

void cl_hidden_put(const ClWin *w)
{
    char list[APP_VALUE_MAX];
    int i;

    if (!w->own)
        return;
    list[0] = 0;
    for (i = 0; i < w->ncal; i++)
        if (w->hidden >> i & 1) {
            gus_strlcat(list, list[0] ? ";" : "", sizeof list);
            gus_strlcat(list, hide_name(w->cal[i]), sizeof list);
        }
    (void)app_setting_set("cal.hide", list);
}

/* ================= opening ================= */

ClWin *cl_own(void)
{
    ClCal *cal[CL_CALS];
    ClWin *w;
    int n, i;

    for (w = cl_wins; w != NULL; w = w->next)
        if (w->own) {
            tui_win_activate(w->win);
            return w;
        }
    if (cl_own_cals(cal, &n, 1) != GE_OK) {
        for (i = 0; i < n; i++)
            cl_cal_release(cal[i]);
        return NULL;
    }
    return cl_window(cal, n, 1);
}

int cl_add_cal(ClWin *w, const char *path)
{
    ClCal *c;
    int i, rc;

    cl_link_drop(w);
    if (w->ncal >= CL_CALS) {
        tui_msgbox(tui_str(STR_CL_TITLE), tui_str(STR_CL_TOO_MANY),
                   TUI_MB_OK);
        return GE_RANGE;
    }
    rc = cl_cal_open(&c, path, 1, 1);
    if (rc != GE_OK)
        return rc;
    for (i = 0; i < w->ncal; i++)
        if (w->cal[i] == c) {
            w->opened = (u8)i;
            cl_cal_release(c);
            return GE_OK;
        }
    w->opened = w->ncal;
    w->cal[w->ncal++] = c;
    w->stale = 1;
    cl_reload(w);
    return GE_OK;
}

/* A file elsewhere gets a window of its own. */
static int open_alone(const char *path)
{
    ClWin *w;
    ClCal *c;
    int rc = cl_cal_open(&c, path, 1, 1);

    if (rc != GE_OK)
        return rc;
    for (w = cl_wins; w != NULL; w = w->next)
        if (!w->own && w->cal[0] == c) {
            tui_win_activate(w->win);
            cl_cal_release(c);
            return GE_OK;
        }
    return cl_window(&c, 1, 0) != NULL ? GE_OK : GE_NOMEM;
}

int cl_open(const char *path)
{
    char schema[REC_NAME_MAX];
    const GusModule *m;
    ClWin *w;

    if (path == NULL)
        return cl_own() != NULL ? GE_OK : GE_CANCEL;
    if (gus_stricmp(os_path_ext(path), "ics") == 0) {
        w = cl_own();
        if (w == NULL)
            return GE_CANCEL;
        cl_ask_import(w, path);
        return GE_OK;
    }
    /* The other personal tools have files of the same kind. */
    if (rec_file_schema(path, schema, sizeof schema) == GE_OK &&
        strcmp(schema, cl_type.name) != 0) {
        m = app_module(schema);
        if (m == NULL || m == &cal_module) {
            tui_error(os_path_base(path), GE_UNSUPPORTED);
            return GE_UNSUPPORTED;
        }
        return app_open_in(m, path);
    }
    if (!cl_is_own(path) || strlen(os_path_base(path)) >= NAME)
        return open_alone(path);
    w = cl_own();
    if (w != NULL)
        w->opened = 0;
    return w != NULL ? cl_add_cal(w, path) : GE_CANCEL;
}

int cal_show(i32 day)
{
    ClWin *w;
    int rc = app_module_use(&cal_module);

    if (rc != GE_OK)
        return rc;
    w = cl_own();
    if (w == NULL)
        return GE_CANCEL;
    cl_go(w, day);
    return GE_OK;
}

/* Goes to an event, "17@2026-12-29", or a day (AppGoFn): the window is there. */
static int go(const char *pos)
{
    ClWin *w = (ClWin *)tui_win_data(tui_win_active());
    const char *at = strchr(pos, '@');
    RecNo no;
    i32 id, day;
    int i;

    if (gus_date_read(pos, &day) == 10 && at == NULL) {
        cl_go(w, day);
        return GE_OK;
    }
    if (gus_atoi(pos, &id) == 0)
        return GE_RANGE;
    if (at == NULL || gus_date_read(at + 1, &day) != 10)
        day = tui_today();
    /* The calendar opened last is the one the link names. */
    i = w->opened < cl_files(w) ? (int)w->opened : 0;
    no = rec_find(w->cal[i]->set, (u32)id);
    if (no == REC_NONE || !cl_nearest(w->cal[i], no, day, &day))
        return GE_NOTFOUND;
    cl_goto_date(w, i, (u32)id, day);
    return GE_OK;
}

/* ================= the module ================= */

static int init(void)
{
    const char *s = app_setting("week.begin", "1");
    int rc;

    cl_wins = NULL;
    cl_cals = NULL;
    cl_watch_reset();
    tui_week_set(gus_isdigit((u8)*s) ? *s - '0' : 1);
    doc_type_add(&cl_type);
    app_go_set("cal", go);
    rc = rec_books_init();
    return rc;
}

static int describe(const char *path, char *buf, u16 size)
{
    OsStat st;
    int rc = os_stat(path, &st);

    if (rc == GE_OK)
        gus_fmt(buf, size, tui_str(STR_CL_DESCRIBE),
                (unsigned long)((st.size + 1023) / 1024));
    return rc;
}

const GusModule cal_module = {
    "cal", "Cal", "grf;ics", init, cl_open, cl_batch, describe
};
