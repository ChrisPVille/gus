/* appabout.c -- "About GUS": what this program is and what it runs on. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "app_int.h"
#include "appman.h"
#include "gusres.h"
#include <string.h>

#define TEXT 700

void app_about_text(char *buf, u16 size)
{
    char term[24], set[48], doc[48], path[GUS_PATH_MAX];
    const int dos = os_names_83();
    const char *s = os_getenv("GUSTERM");

    if (dos)
        gus_strlcpy(term, tui_str(STR_AB_SCREEN), sizeof term);
    else
        gus_strlcpy(term, s != NULL && *s ? s : os_tty_type(), sizeof term);
    set[0] = doc[0] = 0;
    if (os_dir_config(path, sizeof path) == GE_OK)
        app_dir_text(set, sizeof set, path, (u16)strlen(path));
    if (os_dir_data(path, sizeof path) == GE_OK)
        app_dir_text(doc, sizeof doc, path, (u16)strlen(path));
    gus_fmt(buf, size, tui_str(STR_AB_ABOUT), GUS_VERSION_STR,
            dos ? "DOS" : "Unix", term, scr_cols(), scr_rows(),
            (unsigned long)(mem_avail() >> 10),
            (unsigned long)(mem_total() >> 10), set, doc);
}

void (*app_about_fill)(char *buf, u16 size) = app_about_text;

int app_about(void)
{
    TuiDlg *d = tui_dlg_create(DLG_ABOUT, NULL, NULL);
    char *buf = (char *)mem_palloc(TEXT);

    if (d != NULL && buf != NULL) {
        app_about_fill(buf, TEXT);
        tui_dlg_set_text(d, ID_AB_TEXT, buf);
        tui_dlg_run(d);
    } else {
        tui_error(tui_cmd_title(CMD_APP_ABOUT), GE_NOMEM);
    }
    mem_pfree(buf);
    tui_dlg_free(d);
    return GE_OK;
}
