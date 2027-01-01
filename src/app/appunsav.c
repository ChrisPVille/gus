/* appunsav.c -- documents that a crash left and that had never been saved
 * (doc_unsaved_list): how many there are, and the list to open or discard
 * them. Desk shows it, and GUS when it is started for one module. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusdoc.h"
#include "gusos.h"
#include "app_int.h"
#include "gusres.h"
#include <string.h>

u8 app_unsaved_n;
static u8 shown;                /* the user has seen the list */

typedef struct Left {
    DocUnsaved doc[DOC_UNSAVED_MAX];
    int n;
} Left;

void app_unsaved_look(void)
{
    app_unsaved_n = (u8)doc_unsaved_list(NULL, 0);
}

void app_unsaved_say(void)
{
    const TuiWin *w = tui_win_active();

    app_unsaved_look();
    if (app_unsaved_n > 0 && !shown && w != NULL &&
        strcmp(tui_win_class(w)->name, "desk") != 0)
        app_notifyf(tui_str(STR_UNSAVED_NOTE), (unsigned)app_unsaved_n);
}

/* ================= the list ================= */

/* "Write     2026-12-29 14:20   12 changes" */
static void row(void *ctx, u16 i, char *buf, u16 size)
{
    const DocUnsaved *u = &((const Left *)ctx)->doc[i];
    const GusModule *m = app_module_for(u->name);
    char day[12], hm[8];
    GusDate t;

    gus_date_from_time(u->time + (u32)os_tz_offset(u->time), &t);
    gus_fmt_date(day, &t);
    gus_fmt_hm(hm, &t);
    gus_fmt(buf, size, tui_str(STR_UNSAVED_ROW),
            m != NULL ? m->title : u->name, day, hm, (unsigned long)u->ops);
}

static void fill(TuiDlg *d, Left *l)
{
    l->n = doc_unsaved_list(l->doc, DOC_UNSAVED_MAX);
    tui_dlg_list(d, ID_UNSAVED_LIST, (u16)l->n, row, l);
}

/* Asks, and removes the document of row i. */
static void discard(TuiDlg *d, Left *l, u16 i)
{
    char what[80];
    int rc;

    row(l, i, what, sizeof what);
    if (tui_msgboxf(tui_str(STR_UNSAVED_TITLE), TUI_MB_YESNO,
                    tui_str(STR_UNSAVED_ASK), what) != IDYES)
        return;
    rc = doc_unsaved_drop(l->doc[i].name);
    if (rc != GE_OK)
        tui_error(tui_str(STR_UNSAVED_CANNOT), rc);
    fill(d, l);
    if (l->n == 0)
        tui_dlg_end(d, IDCANCEL);
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Left *l = (Left *)ctx;

    if (msg == TUI_DM_INIT)
        fill(d, l);
    else if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(d, IDOK);
    else if (msg == TUI_DM_BUTTON && id == ID_UNSAVED_DROP && l->n > 0)
        discard(d, l, tui_dlg_get_sel(d, ID_UNSAVED_LIST));
    return 0;
}

static int open_left(const char *name)
{
    const GusModule *m = app_module_for(name);
    char path[GUS_PATH_MAX];
    int rc = m != NULL ? app_module_use(m) : GE_UNSUPPORTED;

    if (rc == GE_OK)
        rc = doc_unsaved_path(path, sizeof path, name);
    if (rc == GE_OK)
        return m->open(path) == GE_OK;      /* it tells what fails */
    gus_fmt(path, sizeof path, tui_str(STR_CANNOT_OPEN), name);
    tui_error(path, rc);
    return 0;
}

int app_unsaved(void)
{
    Left *l = (Left *)mem_pcalloc(sizeof *l);
    TuiDlg *d = l != NULL ? tui_dlg_create(DLG_UNSAVED, proc, l) : NULL;
    const char *was;
    int id = IDCANCEL, opened = 0;
    u16 i;

    if (d == NULL) {
        mem_pfree(l);
        tui_error(tui_str(STR_UNSAVED_SHOW), GE_NOMEM);
        return 0;
    }
    shown = 1;
    l->n = doc_unsaved_list(NULL, 0);
    if (l->n > 0) {
        was = tui_help_context("unsaved");
        id = tui_dlg_run(d);
        tui_help_context(was);
    } else {
        tui_msgbox(tui_str(STR_UNSAVED_TITLE), tui_str(STR_UNSAVED_NONE),
                   TUI_MB_OK);
    }
    i = tui_dlg_get_sel(d, ID_UNSAVED_LIST);
    tui_dlg_free(d);
    if (id == IDOK && (int)i < l->n)
        opened = open_left(l->doc[i].name);
    mem_pfree(l);
    app_unsaved_look();
    return opened;
}

int app_unsaved_offer(const GusModule *m)
{
    Left *l = (Left *)mem_pcalloc(sizeof *l);
    int i, mine = 0;

    if (l == NULL)
        return 0;
    l->n = doc_unsaved_list(l->doc, DOC_UNSAVED_MAX);
    for (i = 0; i < l->n; i++)
        mine |= app_module_for(l->doc[i].name) == m;
    mem_pfree(l);
    return mine && app_unsaved();
}
