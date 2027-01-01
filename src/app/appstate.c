/* appstate.c -- what all programs say alike on the last line: the state of a
 * document, the keys, and that something can be undone. */
#include "gusapp.h"
#include "gusres.h"
#include <string.h>

int app_doc_sign(const Doc *d)
{
    return !doc_saving(d) ? ' ' : doc_save_error(d) == GE_OK ? '+' : '!';
}

const char *app_state(const Doc *d, int sign)
{
    u16 s = STR_ST_SAVED;

    if (sign == 0)
        sign = doc_modified(d) ? '*' : app_doc_sign(d);
    if (doc_read_only(d))
        s = STR_ST_READONLY;
    else if (sign == '*')
        s = STR_ST_CHANGED;
    else if (sign == '!')
        s = STR_ST_NOTSAVED;
    else if (sign != ' ')
        s = STR_ST_SAVING;
    else if (*doc_path(d) == 0)
        return "";
    return tui_str(s);
}

void app_undo_msgf(const char *fmt, ...)
{
    const TuiWin *w = tui_win_active();
    char buf[100], key[16], after[40];
    va_list ap;
    int room;

    va_start(ap, fmt);
    gus_vfmt(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (!(tui_cmd_state(CMD_EDIT_UNDO) & TUI_CS_ENABLED)) {
        tui_status_msg(buf);
        return;
    }
    tui_key_label(CMD_EDIT_UNDO, w != NULL ? tui_win_class(w)->key_context
                                           : KC_GLOBAL, key, sizeof key);
    room = (int)gus_fmt(after, sizeof after, tui_str(STR_UNDO_KEY), "", key);
    room = GUS_MIN(scr_cols(), 80) - room;      /* its two tildes: the edges */
    if (room > 1 && (int)strlen(buf) > room) {
        buf[room - 1] = '>';
        buf[room] = 0;
    }
    tui_status_msgf(tui_str(STR_UNDO_KEY), buf, key);
}

void app_hint(u16 fmt, int context, const u16 *cmds)
{
    char key[6][12], buf[100];
    int i;

    memset(key, 0, sizeof key);
    for (i = 0; i < 6 && cmds[i]; i++)
        tui_key_label(cmds[i], context, key[i], sizeof key[i]);
    gus_fmt(buf, sizeof buf, tui_str(fmt), key[0], key[1], key[2], key[3],
            key[4], key[5]);
    tui_status_hint(buf);
}
