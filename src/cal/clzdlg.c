/* clzdlg.c -- the dialogs for time zones and for what the user's working week
 * is like. */
#include "cal_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define LIST 12000U             /* bytes of all names of the database */
#define FIXED 27                /* hours from -12 to +14 */

typedef struct Zones {
    TuiDlg *d;
    char *list;                 /* a name a line; "": there is no database */
    u16 n;
    u8 fixed;
    char *text;                 /* the result */
    u16 size;
} Zones;

static void row_name(const Zones *x, u16 row, char *buf, u16 size)
{
    const char *s = x->list;
    int h;
    u16 n = 0;

    if (row == 0) {
        buf[0] = 0;
        return;
    }
    row--;
    if (x->fixed) {
        h = (int)row - 12;
        gus_fmt(buf, size, h < 0 ? "UTC-%d" : "UTC+%d", h < 0 ? -h : h);
        return;
    }
    for (; row > 0 && *s; s++)
        row = (u16)(row - (*s == '\n'));
    for (; s[n] && s[n] != '\n' && n + 1U < size; n++)
        buf[n] = s[n];
    buf[n] = 0;
}

static void zone_row(void *ctx, u16 row, char *buf, u16 size)
{
    if (row == 0)
        gus_strlcpy(buf, tui_str(STR_CL_NO_ZONE), size);
    else
        row_name((const Zones *)ctx, row, buf, size);
}

/* Lists the names with what was typed in them. */
static void look(Zones *x)
{
    char want[60];

    tui_dlg_get_text(x->d, ID_CL_Z_FIND, want, sizeof want);
    x->n = (u16)cl_zone_list(x->list, LIST, want);
    if (x->n == 0 && want[0] == 0) {
        x->fixed = 1;
        x->n = FIXED;
    }
    tui_dlg_list(x->d, ID_CL_Z_LIST, (u16)(x->n + 1), zone_row, x);
    if (want[0] && x->n > 0)
        tui_dlg_set_sel(x->d, ID_CL_Z_LIST, 1);
}

static int zone_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Zones *x = (Zones *)ctx;
    char name[CL_ZONE_MAX];

    if (msg == TUI_DM_INIT) {
        x->d = d;
        look(x);
    } else if (msg == TUI_DM_CHANGE && id == ID_CL_Z_FIND && !x->fixed) {
        look(x);
    } else if (msg == TUI_DM_BUTTON && id == IDOK) {
        /* What was typed may be a whole name, an offset or a rule. */
        tui_dlg_get_text(d, ID_CL_Z_FIND, name, sizeof name);
        if (name[0] && cl_zone_make(name, x->text, x->size) == GE_OK)
            return 0;
        if (name[0] == 0 || x->n > 0) {
            row_name(x, tui_dlg_get_sel(d, ID_CL_Z_LIST), name, sizeof name);
            if (cl_zone_make(name, x->text, x->size) == GE_OK)
                return 0;
        }
        tui_msgbox(d->title, tui_str(STR_CL_BAD_ZONE), TUI_MB_OK);
        tui_dlg_focus(d, ID_CL_Z_FIND);
        return 1;
    }
    return 0;
}

int cl_zone_run(char *text, u16 size)
{
    const char *topic;
    char *got = (char *)mem_palloc(CL_ZONE_MAX);
    Zones x;
    int id = IDCANCEL;

    memset(&x, 0, sizeof x);
    x.text = got;
    x.size = CL_ZONE_MAX;
    x.list = (char *)mem_palloc(LIST);
    if (x.list != NULL && got != NULL)
        x.d = tui_dlg_create(DLG_CL_ZONE, zone_proc, &x);
    if (x.d == NULL) {
        tui_error(tui_str(STR_CL_EVENT), GE_NOMEM);
    } else {
        tui_dlg_link(x.d, ID_CL_Z_LIST);
        topic = tui_help_context("cal.zones");
        id = tui_dlg_run(x.d);
        tui_help_context(topic);
        tui_dlg_free(x.d);
        if (id == IDOK)
            gus_strlcpy(text, got, size);
    }
    mem_pfree(x.list);
    mem_pfree(got);
    return id;
}

/* ================= options ================= */

typedef struct Options {
    TuiDlg *d;
    char zone[CL_ZONE_MAX];
} Options;

static const u16 wday_id[] = {
    ID_CL_O_D0, ID_CL_O_D1, ID_CL_O_D2, ID_CL_O_D3, ID_CL_O_D4, ID_CL_O_D5,
    ID_CL_O_D6
};

static void show_zone(const Options *x)
{
    char name[CL_ZONE_MAX];

    cl_zone_name(x->zone, name, sizeof name);
    tui_dlg_set_text(x->d, ID_CL_O_ZONE, name[0] ? name
                     : tui_str(os_names_83() ? STR_CL_ZONE_UNSET
                               : STR_CL_ZONE_SYSTEM));
}

static void fill(Options *x)
{
    const char *days = app_setting("cal.workdays", "12345");
    char buf[12];
    i16 from, to;
    int i, w;

    cl_work_hours(&from, &to);
    cl_time(from, buf);
    tui_dlg_set_text(x->d, ID_CL_O_FROM, buf);
    cl_time(to, buf);
    tui_dlg_set_text(x->d, ID_CL_O_TO, buf);
    /* From Sunday on: in this order each finds a letter that is free. */
    for (w = 0; w < 7; w++) {
        i = (w + 7 - tui_week_begin()) % 7;
        tui_wday_name(w, buf, 4);
        tui_dlg_mark(x->d, wday_id[i], buf);
        tui_dlg_set_check(x->d, wday_id[i], strchr(days, '0' + w) != NULL);
    }
    show_zone(x);
}

static int keep(const Options *x)
{
    char a[8], b[8], days[10], hours[20];
    i32 from, to;
    int i, n = 0;

    tui_dlg_get_text(x->d, ID_CL_O_FROM, a, sizeof a);
    tui_dlg_get_text(x->d, ID_CL_O_TO, b, sizeof b);
    if (!cl_typed(REC_T_TIME, a, &from) || !cl_typed(REC_T_TIME, b, &to) ||
        from >= to) {
        tui_msgbox(x->d->title, tui_str(STR_CL_BAD_HOURS), TUI_MB_OK);
        tui_dlg_focus(x->d, ID_CL_O_FROM);
        return 1;
    }
    cl_time((int)from, a);
    cl_time((int)to, b);
    gus_fmt(hours, sizeof hours, "%s-%s", a, b);
    for (i = 0; i < 7; i++)
        if (tui_dlg_get_check(x->d, wday_id[i]))
            days[n++] = (char)('0' + (tui_week_begin() + i) % 7);
    if (n == 0)
        days[n++] = '-';                /* "" would be the usual ones */
    days[n] = 0;
    (void)app_setting_set("cal.hours", hours);
    (void)app_setting_set("cal.workdays", days);
    (void)app_setting_set("cal.zone", x->zone);
    return 0;
}

static int options_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Options *x = (Options *)ctx;

    if (msg == TUI_DM_INIT) {
        x->d = d;
        fill(x);
    } else if (msg == TUI_DM_BUTTON && id == ID_CL_O_CHANGE) {
        if (cl_zone_run(x->zone, sizeof x->zone) == IDOK)
            show_zone(x);
        return 1;
    } else if (msg == TUI_DM_BUTTON && id == IDOK) {
        return keep(x);
    }
    return 0;
}

void cl_options_run(void)
{
    const char *topic;
    Options x;
    TuiDlg *d;
    ClWin *w;
    int id;

    gus_strlcpy(x.zone, app_setting("cal.zone", ""), sizeof x.zone);
    d = tui_dlg_create(DLG_CL_OPTIONS, options_proc, &x);
    if (d == NULL) {
        tui_error(tui_str(STR_CL_TITLE), GE_NOMEM);
        return;
    }
    topic = tui_help_context("cal.zones");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_free(d);
    if (id != IDOK)
        return;
    cl_zone_forget();
    for (w = cl_wins; w != NULL; w = w->next) {
        w->stale = 1;
        w->today = cl_today();
        cl_reload(w);
        tui_win_invalidate(w->win, 0, 0, 0, 0);
    }
    cl_watch_again();
}
