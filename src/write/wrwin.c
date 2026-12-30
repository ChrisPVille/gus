/* wrwin.c -- the document window: an editor view, the commands of Write, the
 * status line (WR-1 to WR-3). */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>


WrWin *wr_wins;

WrWin *wr_win_of(const WrDoc *d)
{
    WrWin *w;

    for (w = wr_wins; w != NULL && w->d != d; w = w->next)
        ;
    return w;
}

/* ================= title and status line ================= */

void wr_titles(const WrDoc *d)
{
    char name[OS_NAME_MAX], title[100], own[APP_TITLE_MAX];
    WrWin *w;
    u16 n;

    wr_doc_name(d, name, sizeof name);
    for (w = wr_wins; w != NULL; w = w->next) {
        if (w->d != d)
            continue;
        app_doc_title(d->doc, own, sizeof own);
        app_caption(title, sizeof title - 24, name, own);
        n = (u16)strlen(title);
        if (d->views > 1)
            gus_fmt(title + n, (u16)(sizeof title - n), ":%u",
                    (unsigned)w->no);
        if (doc_read_only(d->doc))
            gus_strlcat(title, tui_str(STR_WR_READONLY), sizeof title);
        tui_win_set_title(w->win, title);
    }
}

void wr_status_due(const WrDoc *d)
{
    WrWin *w;

    for (w = wr_wins; w != NULL; w = w->next)
        if (w->d == d)
            w->due = 1;
}

/* The numbers have a fixed width, so that a change repaints few cells. */
static void show_status(WrWin *w)
{
    const WrDoc *d = w->d;
    EdInfo in;
    char buf[50], page[8];
    const char *style;
    u16 no;

    ed_info(w->v, &in);
    no = wr_page_at(d, in.para, in.pos - tx_para_start(d->tx->text, in.pos));
    page[0] = 0;
    if (no)
        gus_utoa(no, page);
    style = tx_style_name(d->tx, in.pattr & TXP_STYLE);
    gus_fmt(buf, sizeof buf, tui_str(STR_WR_INFO), page,
            (unsigned long)in.para + 1, (unsigned)in.line + 1,
            (unsigned)in.col + 1, style != NULL ? style : "?",
            tui_str(in.read_only ? STR_WR_RO
                    : in.suggest ? (in.overtype ? STR_WR_SOV : STR_WR_SUG)
                    : in.overtype ? STR_WR_OVR : STR_WR_INS),
            doc_modified(d->doc) ? '*' : app_doc_sign(d->doc));
    tui_status_info(buf);
}

/* ================= hooks and idle work ================= */

static void changed(void *ctx, EdView *v, int what)
{
    WrWin *w = (WrWin *)ctx;

    (void)v;
    w->due = 1;
    if (what & ED_CH_TEXT)
        w->typed = w->pause = 1;
    else if (!w->typed)
        w->pause = 0;           /* a movement shows at once */
}

int wr_win_idle(TuiWin *win)
{
    WrWin *w = (WrWin *)tui_win_data(win), *o;
    u32 a = 0, b = 0;
    int rc;

    (void)ed_idle(w->v);
    if (w->typed) {
        w->typed = 0;
        return 0;
    }
    if (w->pause) {
        if (!tui_quiet())
            return 0;
        w->pause = 0;
    }
    if (w->due && tui_win_active() == win) {
        w->due = 0;
        w->d->kind->status(w);
        if (tx_cmt_count(w->d->tx) > 0)
            wr_note_show(w);
    }
    if (w->outl != NULL)
        return wr_outline_idle(w);
    if (w->d->forms != NULL) {
        rc = wr_forms_slice(w->d->forms, &a, &b);
        if (rc == 2)
            for (o = wr_wins; o != NULL; o = o->next)
                if (o->d == w->d)
                    ed_marks_changed(o->v, a, b);
        if (rc != 0)
            return 1;
    }
    return wr_spell_slice(w);
}

/* ================= paragraphs ================= */

int wr_apply(WrDoc *d, const u8 *op, u16 n, int *join)
{
    int rc = n ? doc_apply(d->doc, op, n, *join ? DOC_JOIN : 0) : GE_TOOBIG;

    if (rc == GE_OK)
        *join = 1;
    return rc;
}

int wr_can_edit(WrWin *w)
{
    if (!doc_read_only(w->d->doc))
        return 1;
    tui_status_msg(tui_str(STR_ED_READONLY));
    return 0;
}

/* The style one level further in or out; the same if there is none. */
static u16 level_of(u16 style, int in)
{
    static const u8 first[] = { TXS_H1, TXS_LI, TXS_OL };
    static const u8 last[] = { TXS_H4, TXS_LI3, TXS_OL3 };
    u16 i;

    for (i = 0; i < GUS_COUNT(first); i++)
        if (style >= first[i] && style <= last[i])
            return (u16)(in ? GUS_MIN(style + 1, last[i])
                            : GUS_MAX(style - 1, first[i]));
    return style;
}

/* Changes the level of all headings and list items the selection touches,
 * as one undo step. */
static int change_level(WrWin *w, int in)
{
    const TxStore *t = w->d->tx->text;
    u32 pos, to;
    u16 attr, style;
    int join = 0, rc = GE_OK;

    if (!wr_can_edit(w))
        return GE_PERM;
    if (ed_get_selection(w->v, &pos, &to))
        to--;
    for (pos = tx_para_end(t, pos); rc == GE_OK; ) {
        attr = tx_attr(t, pos) & TXP_STYLE;
        style = level_of(attr, in);
        if (style != attr) {
            if (join)
                ed_join_next(w->v);
            rc = ed_change_para(w->v, pos, TXP_STYLE, style);
            join = 1;
        }
        if (pos >= to)
            break;
        pos = tx_para_end(t, pos + 1);
    }
    doc_undo_break(w->d->doc);
    if (rc != GE_OK)
        tui_error(tui_str(STR_WR_CANNOT_STYLE), rc);
    else if (!join)
        tui_status_msg(tui_str(STR_WR_NO_LEVEL));
    return rc;
}

const char *wr_style_name(const WrDoc *d, int i)
{
    int n = tx_style_count(d->tx);
    const char *s;
    u16 k;

    if (i < n)
        return tx_style_name(d->tx, i);
    for (i -= n, k = 0; (s = gss_style_name(d->sheet, k)) != NULL; k++)
        if (tx_style_id(d->tx, s, 0) < 0 && i-- == 0)
            return s;
    return NULL;
}

static void style_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *s = wr_style_name((const WrDoc *)ctx, (int)row);

    gus_strlcpy(buf, s != NULL ? s : "", size);
}

/* Lets the user choose a style for the selected paragraphs. */
static int pick_style(WrWin *w)
{
    WrDoc *d = w->d;
    TuiDlg *dlg;
    EdInfo in;
    const char *topic, *name;
    int n, id;

    if (!wr_can_edit(w))
        return GE_PERM;
    dlg = tui_dlg_create(DLG_WR_STYLE, NULL, NULL);
    if (dlg == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_STYLE), GE_NOMEM);
        return GE_NOMEM;
    }
    ed_info(w->v, &in);
    for (n = 0; wr_style_name(d, n) != NULL; n++)
        ;
    tui_dlg_list(dlg, ID_WR_STYLES, (u16)n, style_row, d);
    tui_dlg_set_sel(dlg, ID_WR_STYLES, (u16)(in.pattr & TXP_STYLE));
    topic = tui_help_context("write.styles");
    id = tui_dlg_run(dlg);
    tui_help_context(topic);
    n = (int)tui_dlg_get_sel(dlg, ID_WR_STYLES);
    tui_dlg_free(dlg);
    if (id != IDOK)
        return GE_CANCEL;
    name = wr_style_name(d, n);
    id = name != NULL ? tx_style_id(d->tx, name, 1) : GE_NOTFOUND;
    if (id < 0) {
        tui_error(tui_str(STR_WR_CANNOT_STYLE), id);
        return id;
    }
    return ed_set_style(w->v, id);
}

/* ================= the window class ================= */

void wr_win_paint(TuiWin *win)
{
    if (((WrWin *)tui_win_data(win))->outl != NULL) {
        wr_outline_paint((WrWin *)tui_win_data(win));
        return;
    }
    ed_paint(((WrWin *)tui_win_data(win))->v);
}

int wr_win_place(WrWin *w)
{
    int rc = wr_spell_place(w);

    return rc != GE_OK ? rc : ed_place(w->v, w->win, 0, 0,
                                       tui_win_width(w->win),
                                       tui_win_height(w->win));
}

/* The status line belongs to the active document window; a dialog leaves it
 * as it is. */
static void leave_status(void)
{
    TuiWin *now = tui_win_active(), *u;

    for (u = tui_win_first(); u != NULL && u != now; u = tui_win_next(u))
        ;
    if (now == NULL || u != NULL)
        tui_status_info("");
}

int wr_win_event(TuiWin *win, const TuiEvent *ev)
{
    WrWin *w = (WrWin *)tui_win_data(win);

    switch (ev->type) {
    case TUI_EV_RESIZE:
        if (wr_win_place(w) != GE_OK)
            tui_status_msg(tui_str(STR_ED_NOMEM));
        w->due = 1;
        if (w->outl != NULL)
            tui_win_invalidate(win, 0, 0, 0, 0);
        return 1;
    case TUI_EV_FOCUS:
        w->due = 1;
        w->pause = 0;
        return 1;
    case TUI_EV_BLUR:
        leave_status();
        return 1;
    case TUI_EV_CHAR:
    case TUI_EV_MOUSE:
        w->d->asked = 0;
        break;
#ifdef GUS_FULL
    case TUI_EV_LINE:
        if (w->outl == NULL && wr_chart_ln(w, ev->key))
            return 0;
#endif
    }
    return w->outl != NULL ? wr_outline_event(w, ev) : ed_event(w->v, ev);
}

/* Commands that open a file and those of the whole document. */
static int file_command(WrWin *w, u16 cmd, const TuiArg *arg)
{
    char path[GUS_PATH_MAX];
    int reflow, rc;

    switch (cmd) {
    case CMD_FILE_NEW:
        return app_new("write");
    case CMD_FILE_OPEN:
        if (arg->str != NULL)
            return app_open(arg->str);
        wr_doc_path_for(w->d, path, sizeof path, "gw");
        if (tui_file_dialog(tui_str(STR_WR_OPEN), path, sizeof path,
                            "gw;txt;md", TUI_FD_OPEN) != IDOK)
            return GE_CANCEL;
        return app_open(path);
    case CMD_FILE_CLOSE:
        return tui_cmd(CMD_WINDOW_CLOSE, NULL);
    case CMD_FILE_SAVE:
        return wr_doc_save(w->d);
    case CMD_FILE_SAVEAS:
        return wr_doc_save_as(w->d, arg->str);
    case CMD_FILE_TITLE:
        if (app_doc_title_ask(w->d->doc) == GE_OK)
            wr_titles(w->d);
        return GE_OK;
    case CMD_FILE_SAVEVERSION:
        return wr_save_version(w, arg->str);
    case CMD_FILE_VERSIONS:
        wr_versions(w);
        return GE_OK;
    case CMD_FILE_IMPORT:
        reflow = 1;
        if (arg->str != NULL)
            return wr_import(arg->str, reflow);
        wr_doc_path_for(w->d, path, sizeof path, "txt");
        if (tui_file_dialog(tui_str(STR_WR_IMPORT), path, sizeof path,
                            "txt;md;rtf", TUI_FD_OPEN) != IDOK)
            return GE_CANCEL;
        if (wr_format_of(path) == WF_TXT) {
            rc = tui_msgbox(tui_str(STR_WR_IMPORT), tui_str(STR_WR_REFLOW),
                            TUI_MB_YESNOCANCEL);
            if (rc == IDCANCEL)
                return GE_CANCEL;
            reflow = rc == IDYES;
        }
        return wr_import(path, reflow);
    case CMD_FILE_EXPORT:
        return wr_export(w, arg->str);
    case CMD_FILE_PAGESETUP:
        wr_page_setup(w);
        return GE_OK;
    case CMD_FILE_PREVIEW:
        rc = wr_preview(w->d);
        if (rc != GE_OK)
            tui_error(tui_str(STR_WR_CANNOT_PREVIEW), rc);
        return rc;
    case CMD_FILE_PRINT:
        wr_print_dialog(w);
        return GE_OK;
    }
    return GE_UNSUPPORTED;
}

int wr_win_command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    WrWin *w = (WrWin *)tui_win_data(win), *n;
    int rc;

    w->d->asked = 0;            /* the user goes on working */
    if (w->outl != NULL) {
        rc = wr_outline_command(w, cmd, arg);
        if (rc != GE_UNSUPPORTED)
            return rc;
    }
    if (cmd == CMD_EDIT_NEWLINE && wr_object_edit(w))
        return GE_OK;
    rc = ed_command(w->v, cmd, arg);
    if (rc == GE_UNSUPPORTED)
        rc = file_command(w, cmd, arg);
    if (rc != GE_UNSUPPORTED)
        return rc;
    switch (cmd) {
    case CMD_VIEW_NEWWINDOW:
        rc = wr_win_open(w->d, &n);
        if (rc != GE_OK)
            tui_error(tui_str(STR_WR_CANNOT_WINDOW), rc);
        else
            ed_goto(n->v, ed_pos(w->v));
        return rc;
    case CMD_EDIT_FIND:
        if (arg->str != NULL)
            return wr_find_text(w, arg->str);
        wr_find_dialog(w);
        return GE_OK;
    case CMD_EDIT_FINDNEXT:
        return wr_find_again(w, 0);
    case CMD_EDIT_FINDPREV:
        return wr_find_again(w, 1);
    case CMD_EDIT_REPLACE:
        wr_replace_dialog(w);
        return GE_OK;
    case CMD_EDIT_GOTO:
        return wr_goto(w, arg);
#ifdef GUS_FULL
    case CMD_LINK_COPY:
        return wr_copy_link(w);
#endif
    case CMD_PARA_PICK:
        return pick_style(w);
    case CMD_PARA_DEMOTE:
        return change_level(w, 1);
    case CMD_PARA_PROMOTE:
        return change_level(w, 0);
    case CMD_SPELL_CHECK:
        wr_spell_dialog(w);
        return GE_OK;
    case CMD_DOC_COUNT:
        return wr_count(w);
    case CMD_INSERT_FOOTNOTE:
        return wr_footnote(w, arg->str);
    case CMD_INSERT_FIELD:
        return wr_field(w, arg->str);
    case CMD_FILE_TEMPLATE:
        return wr_template(arg->str);
#ifndef GUS_DOS
    case CMD_TEXT_FILTER:
        return wr_filter(w, arg->str);
#endif
    case CMD_SUG_MODE:
        return wr_suggest(w);
    case CMD_VIEW_ACCEPTED:
        return wr_view_as(w, TXV_ACCEPTED);
    case CMD_VIEW_ORIGINAL:
        return wr_view_as(w, TXV_ORIGINAL);
    }
    rc = wr_struc_command(w, cmd, arg);
    if (rc == GE_UNSUPPORTED)
        rc = wr_ext_command(w, cmd, arg);
    return rc != GE_UNSUPPORTED ? rc : wr_note_command(w, cmd, arg);
}

u8 wr_win_state(TuiWin *win, u16 cmd)
{
    WrWin *w = (WrWin *)tui_win_data(win);
    const WrDoc *d = w->d;
    int edit = !doc_read_only(d->doc), on = 1, check = 0;
    u8 s = ed_cmd_state(w->v, cmd);

    if (!(s & TUI_CS_UNKNOWN))
        return s;
    switch (cmd) {
    case CMD_FILE_SAVE:
        /* In a version it asks what the user wants. */
        on = edit ? d->number || doc_modified(d->doc)
             : *doc_path(d->doc) == 0;
        break;
    case CMD_FILE_PAGESETUP:
    case CMD_EDIT_REPLACE:
    case CMD_PARA_PICK:
    case CMD_PARA_PROMOTE:
    case CMD_PARA_DEMOTE:
    case CMD_FILE_SAVEVERSION:
    case CMD_NOTE_ADD:
        on = edit;
        break;
    case CMD_FILE_NEW:
    case CMD_FILE_OPEN:
    case CMD_FILE_CLOSE:
    case CMD_FILE_SAVEAS:
    case CMD_FILE_TITLE:
    case CMD_FILE_IMPORT:
    case CMD_FILE_EXPORT:
    case CMD_FILE_PREVIEW:
    case CMD_FILE_PRINT:
    case CMD_VIEW_NEWWINDOW:
    case CMD_EDIT_FIND:
    case CMD_EDIT_FINDNEXT:
    case CMD_EDIT_FINDPREV:
    case CMD_EDIT_GOTO:
#ifdef GUS_FULL
    case CMD_LINK_COPY:
#endif
    case CMD_SPELL_CHECK:
    case CMD_DOC_COUNT:
    case CMD_FILE_TEMPLATE:
    case CMD_NOTE_NEXT:
    case CMD_NOTE_PREV:
        break;
    case CMD_INSERT_FOOTNOTE:
    case CMD_INSERT_FIELD:
        on = edit;
        break;
    case CMD_TEXT_FILTER:
#ifdef GUS_DOS
        on = 0;
#else
        on = edit;
#endif
        break;
    case CMD_SUG_MODE:
        on = edit;
        check = d->suggest;
        break;
    case CMD_VIEW_ACCEPTED:
    case CMD_VIEW_ORIGINAL:
        on = tx_sug_count(d->tx) > 0;
        break;
    case CMD_NOTE_LIST:
        on = tx_cmt_count(d->tx) > 0;
        break;
    case CMD_FILE_VERSIONS:
        on = *doc_path(d->doc) != 0;
        break;
    default:
        s = wr_struc_state(w, cmd);
        return s & TUI_CS_UNKNOWN ? wr_ext_state(w, cmd) : s;
    }
    return (u8)((on ? TUI_CS_ENABLED : 0) | (check ? TUI_CS_CHECKED : 0));
}

/* Leaving GUS asks about every document itself (wrmain.c). */
int wr_win_can_close(TuiWin *win)
{
    WrDoc *d = ((WrWin *)tui_win_data(win))->d;

    return d->views > 1 || wr_doc_ask(d);
}

static void win_free(WrWin *w)
{
    WrWin **p;
    WrDoc *d = w->d;

    for (p = &wr_wins; *p != NULL; p = &(*p)->next)
        if (*p == w) {
            *p = w->next;
            break;
        }
    ed_free(w->v);
    wr_outline_free(w);
    wr_spell_free(w);
    mem_pfree(w);
    d->views--;
    wr_titles(d);
    wr_doc_release(d);
    if (wr_wins == NULL) {
        wr_spell_end();
        wr_chart_end();
    }
}

void wr_win_destroy(TuiWin *win)
{
    if (tui_win_active() == win)
        tui_status_info("");
    win_free((WrWin *)tui_win_data(win));
}

static const TuiWinClass write_class = {
    "write", KC_EDIT, MENU_WRITE, wr_win_paint, wr_win_event, wr_win_command,
    wr_win_state, wr_win_can_close, wr_win_destroy, wr_win_idle
};

/* The smallest number no other window of the document has. */
static u8 free_number(const WrDoc *d)
{
    const WrWin *w;
    u8 no = 1;

    for (w = wr_wins; w != NULL; ) {
        if (w->d == d && w->no == no) {
            no++;
            w = wr_wins;
        } else {
            w = w->next;
        }
    }
    return no;
}

int wr_win_make(WrDoc *d, const TuiWinClass *cls, u16 size, WrWin **out)
{
    WrWin *w = (WrWin *)mem_pcalloc(size);
    char me[TXC_AUTHOR_MAX + 1];
    EdHooks hooks;
    int rc;

    *out = NULL;
    if (w == NULL)
        return GE_NOMEM;
    rc = ed_new(&w->v, d->doc, d->sheet);
    if (rc != GE_OK) {
        mem_pfree(w);
        return rc;
    }
    w->d = d;
    w->no = free_number(d);
    w->due = 1;
    d->views++;
    memset(&hooks, 0, sizeof hooks);
    hooks.ctx = w;
    hooks.changed = changed;
    hooks.marks = wr_marks;
    hooks.object = wr_object_line;
    hooks.cell = wr_cell_value;
    ed_set_hooks(w->v, &hooks);
    w->win = tui_win_open(cls, "", 0, 0, 0, 0, TW_DOC | TW_TICK, w);
    if (w->win == NULL) {
        d->views--;
        ed_free(w->v);
        mem_pfree(w);
        return GE_NOMEM;
    }
    w->next = wr_wins;
    wr_wins = w;
    rc = wr_win_place(w);
    if (rc != GE_OK) {
        d->views++;             /* the caller releases the document */
        (void)tui_win_close(w->win);
        d->views--;
        return rc;
    }
    if (app_setting_num("marks", 0))
        ed_show_marks(w->v, 1);
    if (d->suggest) {
        wr_me(me, sizeof me);
        ed_set_suggest(w->v, me);
    }
    wr_titles(d);
    *out = w;
    return GE_OK;
}

int wr_win_open(WrDoc *d, WrWin **out)
{
    return d->kind->open(d, out);
}

static int open_window(WrDoc *d, WrWin **out)
{
    return wr_win_make(d, &write_class, sizeof(WrWin), out);
}

static DocType adopts;

/* Contents and index: built-in styles of the sheet library are those that
 * every document has. */
static const char *sheet(const TxDoc *tx)
{
    (void)tx;
    return tui_str(STR_WR_SHEET);
}

const WrKind wr_kind = {
    &ed_doctype_write, &adopts, sizeof(WrDoc), 1, open_window, show_status,
    sheet, NULL, NULL, NULL
};
