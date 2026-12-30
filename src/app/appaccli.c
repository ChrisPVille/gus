/* appaccli.c -- the clipboard history (TK-14): what was cut or copied before,
 * in this session or another. */
#include "gus.h"
#include "guscore.h"
#include "gusapp.h"
#include "appacc.h"
#include "appclip.h"
#include "gusres.h"

static void row(void *ctx, u16 i, char *buf, u16 size)
{
    AppClipInfo info;
    char text[CLIP_FIRST];

    (void)ctx;
    buf[0] = 0;
    if (app_clip_info(i, &info) != GE_OK)
        return;
    gus_strlcpy(text, info.first, sizeof text);
    if (text[0] == 0)
        gus_fmt(text, sizeof text, tui_str(STR_AB_NOTEXT),
                (unsigned long)info.len);
    gus_fmt(buf, size, tui_str(STR_AB_ROW), info.from, text);
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    const int sel = (int)tui_dlg_get_sel(d, ID_AB_LIST);

    (void)ctx;
    if (msg == TUI_DM_ACTIVATE) {
        tui_dlg_end(d, IDOK);
        return 1;
    }
    if (msg != TUI_DM_BUTTON || (id != ID_AB_DROP && id != ID_AB_ALL))
        return 0;
    if (id == ID_AB_ALL &&
        tui_msgbox(tui_cmd_title(CMD_ACC_CLIPBOARD), tui_str(STR_AB_FORGET),
                   TUI_MB_YESNO) != IDYES)
        return 1;
    (void)app_clip_drop(id == ID_AB_ALL ? -1 : sel);
    if (app_clip_count() == 0) {
        tui_dlg_end(d, IDCANCEL);
        return 1;
    }
    tui_dlg_list(d, ID_AB_LIST, (u16)app_clip_count(), row, NULL);
    tui_dlg_set_sel(d, ID_AB_LIST,
                    (u16)GUS_MIN(sel, app_clip_count() - 1));
    return 1;
}

/* Pastes clip 0: a window by its command, so that styles, cells and records
 * come as such; a field gets the first line. */
static void paste(int in_dialog)
{
    char line[200];

    if (!in_dialog) {
        tui_cmd_post(CMD_EDIT_PASTE, 0);
        return;
    }
    app_clip_line_get(line, sizeof line);
    tui_type(line);
}

void app_acc_clip(void)
{
    const int n = app_clip_count(), over = tui_in_modal();
    TuiDlg *d;
    int r = GE_NOMEM, id, sel;

    if (n == 0) {
        tui_msgbox(tui_cmd_title(CMD_ACC_CLIPBOARD), tui_str(STR_AB_NONE),
                   TUI_MB_OK);
        return;
    }
    d = tui_dlg_create(DLG_ACC_CLIP, proc, NULL);
    if (d != NULL) {
        tui_dlg_list(d, ID_AB_LIST, (u16)n, row, NULL);
        tui_dlg_focus(d, ID_AB_LIST);
        id = tui_dlg_run(d);
        sel = (int)tui_dlg_get_sel(d, ID_AB_LIST);
        tui_dlg_free(d);
        if (id != IDOK)
            return;
        r = app_clip_use(sel);
    }
    if (r == GE_OK)
        paste(over);
    else
        tui_error(tui_str(STR_AB_CANNOT), r);
}
