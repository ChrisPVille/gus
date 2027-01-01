/* camore.c -- what the parts of ca_more.h need of windows: commands, their
 * state, typing, messages. */
#include "ca_ui.h"
#include "ca_more.h"
#include "gusres.h"

int ca_array_told(int status)
{
    if (status != GE_UNSUPPORTED)
        return 0;
    tui_msgbox(tui_str(STR_CA_CALCNAME), tui_str(STR_CX_ARRAY_PART),
               TUI_MB_OK);
    return 1;
}

#ifdef GUS_FULL
/* A formula may name another workbook: its cells are read at once. */
static int links_in(CaWin *w, CaEdit *e, const char *text)
{
    u16 made = 0;
    int rc;

    if (*text != '=' && *text != '{')
        return GE_OK;
    rc = ca_link_sheets(e, text, &made);
    if (made > 0)
        w->due = 2;
    return rc;
}

int ca_type_in(CaWin *w, CaEdit *e, const FmCell *at, const char *text,
               FmError *err)
{
    FmRange r;
    u16 read = 0, missing = 0;
    int rc, array = text[0] == '{' && text[1] == '=';
    const int link = strchr(text, '[') != NULL && (array || *text == '=');

    if (link) {
        rc = links_in(w, e, text);
        if (rc == GE_TOOBIG || rc == GE_FORMAT) {
            err->why = (u8)(rc == GE_FORMAT ? FMP_SHEET : FMP_LONG);
            err->pos = (u16)(strchr(text, '[') - text);
            return GE_FORMAT;
        }
        if (rc != GE_OK)
            return rc;
    }
    ca_sel(w, &r);
    if (array)
        rc = ca_array_type(e, at, w->sel ? &r : NULL, text, err);
    else
        rc = ca_type(e, at, text, err);
    if (link && rc == GE_OK) {
        ca_flush(e);
        rc = ca_link_refresh(e, doc_path(w->d->doc), &read, &missing);
        if (missing > 0)
            tui_status_msg(tui_str(STR_CX_LINK_MISSING));
    }
    return rc;
}
#else
int ca_type_in(CaWin *w, CaEdit *e, const FmCell *at, const char *text,
               FmError *err)
{
    (void)w;
    return ca_type(e, at, text, err);
}
#endif

#ifdef GUS_FULL
/* The entry, or the formula of the cell, for all selected cells. */
static int array_command(CaWin *w)
{
    char *text;
    int typing = w->mode != CM_READY, rc = GE_OK;

    if (!ca_can_edit(w))
        return GE_PERM;
    if (!typing)
        ca_line_begin(w, CM_EDIT, 0);
    if (w->mode == CM_READY)
        return GE_PERM;
    text = w->text;
    if (*text != '=' && *text != '{') {
        ca_line_cancel(w);
        tui_status_msg(tui_str(STR_CX_ARRAY_FIRST));
        return GE_FORMAT;
    }
    if (*text == '=' && w->len + 2 < FM_SRC_MAX) {
        memmove(text + 1, text, w->len + 1U);
        *text = '{';
        w->len++;
        text[w->len++] = '}';
        text[w->len] = 0;
    }
    w->same = 0;
    if (!ca_line_accept(w))
        rc = GE_FORMAT;
    return rc;
}

static int links_again(CaWin *w)
{
    CaEdit e;
    u16 read = 0, missing = 0, n = 0;
    int rc;

    ca_begin(&e, w->d->doc);
    e.rc = GUS_MIN(e.rc, 0);
    tui_progress_begin(tui_cmd_title(CMD_CALC_LINKS), tui_str(STR_CX_LINK_READING));
    (void)ca_link_refresh(&e, doc_path(w->d->doc), &read, &missing);
    (void)ca_query_refresh(&e, &n);
    tui_progress_end();
    rc = ca_changed_rc(w, ca_end(&e));
    if (rc == GE_OK)
        tui_status_msgf(tui_str(read + missing + n == 0 ? STR_CX_LINK_NONE
                                : missing ? STR_CX_LINK_SOME
                                : STR_CX_LINK_READ),
                        (unsigned)(read + n), (unsigned)missing);
    return rc;
}

void ca_more_opened(CaDoc *d)
{
    CaWin *w = ca_win_of(d);

    if (w != NULL && !doc_read_only(d->doc) &&
        ca_link_old(d->b, doc_path(d->doc)))
        (void)links_again(w);
}

void ca_more_closed(const CaDoc *d)
{
    ca_what_closed(d);
}

int ca_more_idle(void)
{
    return ca_what_idle();
}
#endif

int ca_more_edits(u16 cmd)
{
#ifdef GUS_FULL
    return cmd == CMD_CALC_CROSS || cmd == CMD_CALC_CROSS_AGAIN ||
        cmd == CMD_CALC_GOAL || cmd == CMD_CALC_WHATIF ||
        cmd == CMD_CALC_WHATIF_AGAIN || cmd == CMD_CALC_LINKS;
#else
    (void)cmd;
    return 0;
#endif
}

int ca_more_state(CaWin *w, u16 cmd)
{
    (void)w;
#ifdef GUS_FULL
    if (ca_more_edits(cmd) || cmd == CMD_CALC_ARRAY)
        return TUI_CS_ENABLED;
#endif
    return cmd == CMD_CALC_SLASH ? TUI_CS_ENABLED : -1;
}

int ca_more_command(CaWin *w, u16 cmd, const TuiArg *arg)
{
    const char *s = arg != NULL ? arg->str : NULL;

    if (cmd == CMD_CALC_SLASH) {
        if (w->mode != CM_READY) {      /* it is typed: 7/2 */
            ca_line_char(w, '/');
            return GE_OK;
        }
        return ca_slash(w, s);
    }
#ifdef GUS_FULL
    if (cmd == CMD_CALC_ARRAY)
        return array_command(w);
    if (!ca_more_edits(cmd))
        return GE_UNSUPPORTED;
    if (w->mode != CM_READY && !ca_line_accept(w))
        return GE_OK;
    if (!ca_can_edit(w))
        return GE_PERM;
    switch (cmd) {
    case CMD_CALC_CROSS:
        return ca_cross_dialog(w);
    case CMD_CALC_CROSS_AGAIN:
        return ca_cross_again(w);
    case CMD_CALC_GOAL:
        return ca_goal_dialog(w, s);
    case CMD_CALC_WHATIF:
        return ca_what_dialog(w, s);
    case CMD_CALC_WHATIF_AGAIN:
        return ca_what_again(w);
    }
    return links_again(w);
#else
    return GE_UNSUPPORTED;
#endif
}
