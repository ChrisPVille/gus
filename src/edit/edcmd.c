/* edcmd.c -- commands and events of a view. */
#include "ed_int.h"
#include "appclip.h"
#include "gusres.h"

#define QUIET_TICKS 5           /* seconds without typing that end an undo
                                 * step */

/* Character attribute a command switches, 0 if it is another command. */
static u16 attr_of(u16 cmd)
{
    switch (cmd) {
    case CMD_TEXT_BOLD:
        return TXA_BOLD;
    case CMD_TEXT_ITALIC:
        return TXA_ITALIC;
    case CMD_TEXT_UNDER:
        return TXA_UNDER;
    case CMD_TEXT_MONO:
        return TXA_MONO;
    case CMD_TEXT_SUPER:
        return TXA_SUPER;
    case CMD_TEXT_SUB:
        return TXA_SUB;
    case CMD_TEXT_STRIKE:
        return TXA_STRIKE;
    }
    return 0;
}

/* Paragraph attribute bits a command sets: *mask 0 if it is another. */
static u16 pattr_of(u16 cmd, u16 *mask)
{
    *mask = TXP_ALIGN;
    switch (cmd) {
    case CMD_PARA_LEFT:
        return TXP_ALIGN_LEFT;
    case CMD_PARA_CENTER:
        return TXP_ALIGN_CENTER;
    case CMD_PARA_RIGHT:
        return TXP_ALIGN_RIGHT;
    case CMD_PARA_ALIGN:
        return 0;
    case CMD_PARA_BREAK:
        *mask = TXP_BREAK;
        return TXP_BREAK;
    case CMD_PARA_KEEP:
        *mask = TXP_KEEP;
        return TXP_KEEP;
    }
    *mask = 0;
    return 0;
}

/* Paragraph attribute where the selection begins. */
static u16 first_pattr(EdView *v)
{
    return tx_para_attr(v->t, GUS_MIN(v->cur, v->anchor));
}

static int style_command(EdView *v, const TuiArg *arg)
{
    const char *name = arg->str;
    int id;

    if (name == NULL)
        name = "";
    if (!ed_can_edit(v))
        return GE_PERM;
    id = tx_style_id(v->tx, name, 0);
    if (id < 0) {
        tui_status_msgf(tui_str(STR_ED_NOT_FOUND), name);
        return GE_NOTFOUND;
    }
    return ed_set_style(v, id);
}

/* Deletes from the cursor to the edge of a word, but not beyond the
 * paragraph: at its edge the mark goes. */
static int delete_word(EdView *v, int right)
{
    u32 from, to;

    if (v->cur != v->anchor)
        return ed_delete(v);
    if (ed_tall(v, tx_para_attr(v->t, v->cur))) {
        if (!ed_cell(v, v->cur, &from, &to) || v->cur == (right ? to : from))
            return right ? ed_delete(v) : ed_backspace(v);
        if (right)
            return ed_delete_range(v, v->cur,
                                   GUS_MIN(to, tx_word_next(v->t, v->cur)));
        return ed_delete_range(v, GUS_MAX(from, tx_word_start(v->t,
                                                              v->cur - 1)),
                               v->cur);
    }
    if (right) {
        to = tx_para_end(v->t, v->cur);
        if (to == v->cur)
            return ed_delete(v);
        return ed_delete_range(v, v->cur,
                               GUS_MIN(to, tx_word_next(v->t, v->cur)));
    }
    to = tx_para_start(v->t, v->cur);
    if (to == v->cur)
        return ed_backspace(v);
    return ed_delete_range(v, GUS_MAX(to, tx_word_start(v->t, v->cur - 1)),
                           v->cur);
}

/* Deletes the line on the screen, or what is before or behind the cursor in
 * it, but no paragraph mark then. */
static int delete_line(EdView *v, u16 cmd)
{
    const EdRow *r;
    u32 from, to;

    ed_reveal(v);
    if (v->row == NULL || v->cy < 0)
        return GE_OK;
    r = &v->row[v->cy];
    if (r->flags & ER_TALL) {
        if (cmd == CMD_EDIT_DELLINE || !ed_cell(v, v->cur, &from, &to))
            return ed_tall(v, r->pattr) == ED_ROW
                ? ed_table_command(v, CMD_TABLE_DELROW) : ed_delete(v);
        return ed_delete_range(v, cmd == CMD_EDIT_DELTOEND ? v->cur : from,
                               cmd == CMD_EDIT_DELTOEND ? to : v->cur);
    }
    from = cmd == CMD_EDIT_DELTOEND ? v->cur : r->pos;
    to = GUS_MIN(r[1].pos, ed_last(v));
    if (cmd == CMD_EDIT_DELTOSTART)
        to = v->cur;
    else if (cmd == CMD_EDIT_DELTOEND && (r->flags & ER_END))
        to = r[1].pos - 1;
    return from < to ? ed_delete_range(v, from, to) : GE_OK;
}

static void set_mode(EdView *v, u8 *mode)
{
    *mode ^= 1;
    ed_put_cursor(v);
    ed_note(v, ED_CH_MODE);
}

int ed_command(EdView *v, u16 cmd, const TuiArg *arg)
{
    u16 bits, mask;

    if ((bits = attr_of(cmd)) != 0)
        return ed_toggle_attr(v, bits);
    bits = pattr_of(cmd, &mask);
    if (mask != 0) {
        if (mask == TXP_ALIGN &&
            ed_tall(v, tx_para_attr(v->t, v->cur)) == ED_ROW)
            return ed_table_command(v, cmd);
        if (mask != TXP_ALIGN && (first_pattr(v) & mask))
            bits = 0;           /* a switch */
        return ed_set_para(v, mask, bits);
    }
    switch (cmd) {
    case CMD_EDIT_NEWLINE:
        return ed_newline(v);
    case CMD_EDIT_TAB:
        return ed_tab_cell(v, 1);
    case CMD_PARA_PROMOTE:      /* Shift+Tab */
        return ed_tab_cell(v, 0);
    case CMD_EDIT_BACKSPACE:
        return ed_backspace(v);
    case CMD_EDIT_DELETE:
        return ed_delete(v);
    case CMD_EDIT_DELWORDLEFT:
        return delete_word(v, 0);
    case CMD_EDIT_DELWORDRIGHT:
        return delete_word(v, 1);
    case CMD_EDIT_DELLINE:
    case CMD_EDIT_DELTOSTART:
    case CMD_EDIT_DELTOEND:
        return delete_line(v, cmd);
    case CMD_EDIT_UNDO:
        return ed_undo(v);
    case CMD_EDIT_REDO:
        return ed_redo(v);
    case CMD_EDIT_CUT:
        return ed_cut(v);
    case CMD_EDIT_COPY:
        return ed_copy(v);
    case CMD_EDIT_PASTE:
        return ed_paste(v);
    case CMD_EDIT_SELECTALL:
        ed_select(v, 0, ed_last(v));
        return GE_OK;
    case CMD_EDIT_EXTEND:
        set_mode(v, &v->extend);
        if (v->extend)
            tui_status_msgf(tui_str(STR_ED_EXTEND), tui_esc_name());
        return GE_OK;
    case CMD_EDIT_OVERTYPE:
        set_mode(v, &v->overtype);
        return GE_OK;
    case CMD_TEXT_PLAIN:
        return ed_plain(v);
    case CMD_PARA_STYLE:
        return style_command(v, arg);
    case CMD_VIEW_MARKS:
        ed_show_marks(v, !v->show_marks);
        return GE_OK;
    case CMD_SUG_ACCEPT:
    case CMD_SUG_REJECT:
    case CMD_SUG_ACCEPTALL:
    case CMD_SUG_REJECTALL:
        return ed_review(v, cmd, arg->str);
    }
    if (cmd >= CMD_TABLE_ABOVE && cmd <= CMD_PARA_ABOVE)
        return ed_table_command(v, cmd);
    return ed_move_command(v, cmd);
}

/* 1 if the editor has the command and it changes the document. */
static int is_edit(u16 cmd)
{
    return (cmd >= CMD_EDIT_NEWLINE && cmd <= CMD_EDIT_DELTOEND) ||
           (cmd >= CMD_TEXT_BOLD && cmd <= CMD_PARA_KEEP);
}

static int is_table(u16 cmd)
{
    return cmd >= CMD_TABLE_ABOVE && cmd <= CMD_TABLE_DELETE;
}

static int is_move(u16 cmd)
{
    return (cmd >= CMD_EDIT_LEFT && cmd <= CMD_EDIT_SELECT_BOTTOM) ||
           (cmd >= CMD_EDIT_PARAUP && cmd <= CMD_EDIT_SELECT_PARADOWN);
}

static u8 state(int enabled, int checked)
{
    return (u8)((enabled ? TUI_CS_ENABLED : 0) |
                (checked ? TUI_CS_CHECKED : 0));
}

u8 ed_cmd_state(EdView *v, u16 cmd)
{
    int sel = v->cur != v->anchor, edit = !v->read_only;
    u16 bits, mask, attr;

    if ((bits = attr_of(cmd)) != 0) {
        attr = ed_typing_attr(v);
        return state(edit, attr & bits);
    }
    bits = pattr_of(cmd, &mask);
    if (mask != 0)
        return state(edit, (first_pattr(v) & mask) == bits);
    if (is_edit(cmd))
        return state(edit, 0);
    if (is_move(cmd))
        return state(1, 0);
    if (is_table(cmd))
        return state(edit && tx_is_row(tx_para_attr(v->t, v->cur)),
                     cmd == CMD_TABLE_HEADER &&
                     (tx_para_attr(v->t, v->cur) & TXP_STYLE) == TXS_TH);
    if (cmd == CMD_PARA_ABOVE)
        return state(edit, 0);
    switch (cmd) {
    case CMD_EDIT_UNDO:
        return state(edit && doc_can_undo(v->doc), 0);
    case CMD_EDIT_REDO:
        return state(edit && doc_can_redo(v->doc), 0);
    case CMD_EDIT_CUT:
        return state(edit && sel, 0);
    case CMD_EDIT_COPY:
        return state(sel, 0);
    case CMD_EDIT_PASTE:
        return state(edit && (app_clip_can(CLIP_TEXT) ||
                              app_clip_can(CLIP_RICH)), 0);
    case CMD_EDIT_SELECTALL:
        return state(1, 0);
    case CMD_EDIT_EXTEND:
        return state(1, v->extend);
    case CMD_EDIT_OVERTYPE:
        return state(edit, v->overtype);
    case CMD_VIEW_MARKS:
        return state(1, v->show_marks);
    case CMD_SUG_ACCEPT:
    case CMD_SUG_REJECT:
    case CMD_SUG_ACCEPTALL:
    case CMD_SUG_REJECTALL:
        return state(edit && tx_sug_count(v->tx) > 0, 0);
    }
    return TUI_CS_UNKNOWN;
}

/* Esc: nothing is selected any more. Returns 0 if nothing was. */
static int drop_selection(EdView *v)
{
    u32 from, to;

    if (!ed_get_selection(v, &from, &to) && !v->extend)
        return 0;
    if (v->extend)
        set_mode(v, &v->extend);
    ed_goto(v, v->cur);
    return 1;
}

int ed_event(EdView *v, const TuiEvent *ev)
{
    switch (ev->type) {
    case TUI_EV_KEY:
        return ev->key == SK_ESC && drop_selection(v);
    case TUI_EV_CHAR:
        (void)ed_type(v, (u8)ev->key);
        return 1;
    case TUI_EV_TAG:
        tui_tag_did = (u8)(ed_type_tag(v, tui_tag) == GE_OK ? TUI_TAG_IN
                                                            : TUI_TAG_TOLD);
        return 1;
    case TUI_EV_MOUSE:
        if (ev->mouse == SM_RELEASE)
            return 1;
        if ((ev->mouse != SM_PRESS && ev->mouse != SM_MOVE) ||
            ev->button != 1)
            return 0;
        ed_mouse(v, ev);
        return 1;
    case TUI_EV_TICK:
        if (v->burst != BU_NONE && ++v->quiet >= QUIET_TICKS)
            v->burst = BU_NONE;
        return 0;
    }
    return 0;
}

int ed_idle(EdView *v)
{
    if (v->bar && v->w != NULL) {
        v->bar = 0;
        tui_win_vscroll(v->w, v->cur, ed_last(v));
    }
    return 0;
}
