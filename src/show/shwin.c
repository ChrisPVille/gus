/* shwin.c -- the window of a deck: the outline, which is Write's editor; the
 * slide as the audience sees it (SH-2); and the list of slides, with the one
 * chosen next to it.
 *
 * Slides are drawn on a canvas when the window is painted. When another
 * window changes the deck that waits for a pause in the typing; then, and
 * next to the list, the slide follows in idle time: it is drawn a paragraph
 * at a time and shown by rows. */
#include "sh_int.h"
#include "appprint.h"
#include "gusres.h"
#include <string.h>

#define LIST_MIN 28             /* cells for the list ... */
#define SHOW_MIN 36             /* ... and at least so many for the slide */
#define SCROLL_MAX 3            /* rows it is moved by, not painted again */

/* ShWin.stale */
#define ST_NOW 1                /* draw it for the next paint */
#define ST_IDLE 2               /* draw it when nothing else is to do */
#define ST_NEW 3                /* changed since the last idle call */
#define ST_WAIT 4               /* when nobody has typed for a while */
#define ST_TITLES 5             /* the list is being painted again */
#define ST_STEPS 6              /* the slide is being drawn */
#define ST_ROWS 7               /* and shown */

static ShWin *data(const TuiWin *win)
{
    return (ShWin *)tui_win_data(win);
}

static void redraw(ShWin *w)
{
    w->stale = ST_NOW;
    tui_win_invalidate(w->w.win, 0, 0, 0, 0);
}

/* ================= the canvas ================= */

/* Where the canvas starts: 0, or behind the list. */
static int canvas_x(const ShWin *w)
{
    const int width = tui_win_width(w->w.win);

    if (w->view != SV_LIST)
        return 0;
    return width < LIST_MIN + 1 + SHOW_MIN ? width
                                           : GUS_MAX(LIST_MIN, width * 2 / 5);
}

/* Cells and rows of the canvas; 0 if there is no room for one. */
static int canvas_size(const ShWin *w, int *rows)
{
    int x = canvas_x(w), cols = tui_win_width(w->w.win) - x;

    *rows = tui_win_height(w->w.win);
    if (w->view != SV_LIST)
        return cols;
    if (--cols <= 0)
        return 0;
    /* Next to the list the slide has the shape of a screen. */
    *rows = GUS_MIN(*rows, cols * 3 / 8 + 2);
    return cols;
}

static void draw(ShWin *w)
{
    ShSlide s;
    int rows, cols = canvas_size(w, &rows);

    w->stale = 0;
    if (w->c.ch == NULL || w->c.cols != cols || w->c.rows != rows) {
        sh_canvas_free(&w->c);
        if (cols <= 0 || sh_canvas_new(&w->c, cols, rows) != GE_OK)
            return;
    } else {
        mem_pfree(w->c.was);    /* all is painted from the canvas now */
        w->c.was = NULL;
        sh_canvas_clear(&w->c);
    }
    sh_slide(sh_deck(w), w->sel, &s);
    (void)sh_draw(&w->c, 0, 0, cols, rows, sh_deck(w), &s,
                  doc_path(w->w.d->doc), SH_ALL, NULL);
}

/* ================= the list ================= */

static int list_rows(const ShWin *w)
{
    return GUS_MAX(tui_win_height(w->w.win) - 1, 1);
}

static void paint_row(ShWin *w, int y, u16 no)
{
    TuiWin *win = w->w.win;
    ShDeck *k = sh_deck(w);
    const int width = canvas_x(w);
    const ScrAttr a = tui_attr(no == w->sel && no < sh_count(k) ? TR_LIST_SEL
                                                                : TR_LIST);
    char buf[96];
    char *title = buf + 6;      /* behind the number, in the column "No" */
    u16 v = (u16)(no + 1);
    int n = 0, i;

    if (no < sh_count(k)) {
        n = (int)sh_title_no(k, no, title, 80);
        if (n == 0)
            n = (int)gus_strlcpy(title, tui_str(STR_SH_EMPTY), 80);
        n = GUS_MIN(n + 6, width);
        memset(buf, ' ', 6);
        for (i = 3; v > 0 && i >= 0; i--) {
            buf[i] = (char)('0' + v % 10);
            v = (u16)(v / 10);
        }
        tw_putn(win, 0, y, (const u8 *)buf, n, a);
    }
    tw_fill(win, n, y, width - n, 1, ' ', a);
}

static void paint_list(ShWin *w)
{
    TuiWin *win = w->w.win;
    const char *head = tui_str(STR_SH_HEAD);
    const int width = canvas_x(w);
    int y, y1;

    tw_dirty_rows(win, &y, &y1);
    for (; y < y1; y++)
        if (y == 0) {
            tw_fill(win, 0, 0, width, 1, ' ', tui_attr(TR_HEADING));
            tw_putn(win, 0, 0, (const u8 *)head,
                    GUS_MIN((int)strlen(head), width), tui_attr(TR_HEADING));
        } else {
            paint_row(w, y, (u16)(w->top + y - 1));
        }
}

/* The canvas starts here in the window. */
static int slide_x(const ShWin *w)
{
    return w->view == SV_LIST ? canvas_x(w) + 1 : 0;
}

/* Moves the list by n rows. The terminal can only move whole rows: the slide
 * next to it goes with them until another one is shown there, which is the
 * next thing to happen. */
static void scroll_list(ShWin *w, int n)
{
    TuiWin *win = w->w.win;
    const int x = canvas_x(w);

    if (n < -SCROLL_MAX || n > SCROLL_MAX) {
        tui_win_invalidate(win, 0, 1, x, 0);
        return;
    }
    tui_win_scroll(win, 1, tui_win_height(win), n);
    if (x >= tui_win_width(win))
        return;
    if (w->c.ch == NULL || !sh_canvas_moved(&w->c))
        tui_win_invalidate(win, x, 0, 0, 0);
    else if (n < 0)             /* its last rows are below its place */
        tui_win_invalidate(win, x, w->c.rows, 0, -n);
}

/* Scrolls the list so that the slide chosen is in it. */
static void show_row(ShWin *w)
{
    const int rows = list_rows(w);
    const u16 was = w->top;
    u16 top = was;

    if (w->sel < top)
        top = w->sel;
    if (w->sel >= top + rows)
        top = (u16)(w->sel - rows + 1);
    if (top == w->top)
        return;
    w->top = top;
    scroll_list(w, (int)top - (int)was);
}

/* Gives the row of slide no in the list another look; its text stays. */
static void light(ShWin *w, u16 no, u8 role)
{
    if (no >= w->top && no < w->top + list_rows(w))
        tui_win_recolor(w->w.win, 0, no - w->top + 1, canvas_x(w), 1,
                        tui_attr(role));
}

/* ================= painting ================= */

static void paint(TuiWin *win)
{
    ShWin *w = data(win);
    int x, x0, x1, y, y1;

    if (w->view == SV_OUTLINE) {
        wr_win_paint(win);
        return;
    }
    tui_win_cursor(win, 0, 0, 0);
    if (w->stale == ST_NOW)
        draw(w);
    x = canvas_x(w);
    tw_dirty_cols(win, &x0, &x1);
    if (w->view == SV_LIST && x0 < x)
        paint_list(w);
    if (x1 <= x || x >= tui_win_width(win))
        return;
    tw_dirty_rows(win, &y, &y1);
    if (w->view == SV_LIST) {
        tw_fill(win, x, y, 1, y1 - y, SG_VLINE, tui_attr(TR_LIST));
        x++;
        y = GUS_MAX(y, (int)w->c.rows);
    }
    if (w->c.ch != NULL)
        sh_canvas_paint(win, &w->c, sh_theme(w->w.d->tx), x);
    else
        y = 0;                  /* no memory for it */
    if (y < y1 && (w->view == SV_LIST || w->c.ch == NULL))
        tw_fill(win, x, y, tui_win_width(win) - x, y1 - y, ' ',
                tui_attr(TR_LIST));
}

/* ================= where the user is ================= */

u16 sh_current(ShWin *w)
{
    const u16 n = sh_count(sh_deck(w));

    if (w->view == SV_OUTLINE)
        return sh_slide_at(sh_deck(w), ed_pos(w->w.v));
    if (w->sel >= n)
        w->sel = (u16)(n - 1);
    return w->sel;
}

void sh_go(ShWin *w, u16 no)
{
    const u16 n = sh_count(sh_deck(w)), old = w->sel;
    ShSlide s;

    no = GUS_MIN(no, (u16)(n - 1));
    w->sel = no;
    w->w.due = 1;
    if (w->view == SV_OUTLINE) {
        sh_slide(sh_deck(w), no, &s);
        ed_goto(w->w.v, s.from);
    } else if (w->view == SV_SLIDE) {
        redraw(w);
    } else {
        if (w->stale == ST_NEW)         /* the titles are others, too */
            tui_win_invalidate(w->w.win, 0, 1, canvas_x(w), 0);
        show_row(w);
        light(w, old, TR_LIST);
        light(w, no, TR_LIST_SEL);
        w->stale = ST_IDLE;
    }
    tui_win_vscroll(w->w.win, no, (u32)(n - 1));
}

void sh_changed(ShWin *w, u16 no)
{
    w->w.due = 1;
    if (w->view != SV_OUTLINE) {
        redraw(w);
        sh_go(w, no);
    }
}

void sh_view(ShWin *w, u8 view)
{
    const u16 no = sh_current(w);

    if (view == w->view)
        return;
    w->view = view;
    if (view != SV_OUTLINE) {
        redraw(w);
        sh_go(w, no);
        return;
    }
    sh_canvas_free(&w->c);
    /* The cursor stays if it is on the slide. */
    if (sh_slide_at(sh_deck(w), ed_pos(w->w.v)) != no)
        sh_go(w, no);
    else
        ed_goto(w->w.v, ed_pos(w->w.v));
    w->w.due = 1;
    tui_win_invalidate(w->w.win, 0, 0, 0, 0);
}

/* ================= the kind of document ================= */

/* The keys; in a deck with nothing in it yet, what to do. */
static void hint(ShWin *w)
{
    static const u16 hints[] = {
        CMD_APP_HELP, CMD_NOTES_OTHER, CMD_NOTES_OUTLINE, 0
    };

    w->blank = (u8)(w->view == SV_OUTLINE && tx_len(sh_deck(w)->tx->text) <= 1);
    app_hint(w->blank ? STR_SH_HINT_NEW : STR_SH_HINT, KC_SHOW, hints);
}

static void status(WrWin *ww)
{
    ShWin *w = (ShWin *)(void *)ww;
    ShDeck *k = sh_deck(w);
    char buf[100], layout[13], no[12], what[10];
    EdInfo in;
    ShSlide s;

    sh_slide(k, sh_current(w), &s);
    sh_row(STR_SH_LAYOUTS, s.layout, layout, sizeof layout);
    ed_info(ww->v, &in);
    gus_fmt(no, sizeof no, "%u/%u", (unsigned)s.no + 1, (unsigned)sh_count(k));
    ed_letters(in.attr, what);
    if (w->blank != (w->view == SV_OUTLINE && tx_len(k->tx->text) <= 1))
        hint(w);
    gus_fmt(buf, sizeof buf, tui_str(STR_SH_FIELDS), no, layout, what,
            tui_macro_recording() ? tui_str(STR_ED_REC) : ed_mode_word(&in),
            ed_state_word(ww->v));
    if (w->blank)               /* the hint needs the room */
        gus_fmt(buf, sizeof buf, tui_str(STR_SH_FIELDS_NEW),
                tui_macro_recording() ? tui_str(STR_ED_REC) : ed_mode_word(&in),
                ed_state_word(ww->v));
    tui_status_info(buf);
}

/* 1 if the operation may change a property: looks for the byte. */
static int sets_prop(const u8 *op, u16 n)
{
    return n > 0 && (op[0] == TXO_PROP || op[0] == TXO_PROP_F);
}

static void changed(WrDoc *d, const u8 *op, u16 n)
{
    ShDoc *sd = (ShDoc *)(void *)d;
    WrWin *w;

    sh_deck_op(&sd->k, op, n);
    if (sets_prop(op, n))
        sd->props = 1;
    for (w = wr_wins; w != NULL; w = w->next)
        if (w->d == d && ((ShWin *)(void *)w)->view != SV_OUTLINE)
            ((ShWin *)(void *)w)->stale = ST_NEW;
}

static void release(WrDoc *d)
{
    sh_present_close(d);
    sh_deck_free(&((ShDoc *)(void *)d)->k);
}

static DocType adopts;

const WrKind sh_kind_deck = {
    &sh_doctype, &adopts, sizeof(ShDoc), 0, sh_win_open, status,
    sh_theme_sheet, changed, release, &sh_printer, sh_obj_line
};

/* The theme or the style sheet may be another one now. */
static void new_sheet(ShDoc *sd)
{
    WrDoc *d = &sd->w;
    WrWin *w;

    sd->props = 0;
    if (gss_set_defaults(d->sheet, sh_theme_sheet(d->tx)) != GE_OK)
        return;
    (void)gss_load_for(d->sheet, d->tx, doc_path(d->doc));
    for (w = wr_wins; w != NULL; w = w->next)
        if (w->d == d)
            ed_set_sheet(w->v, d->sheet);
}

/* ================= events ================= */

/* Begins to draw the slide chosen. What is on the screen stays meanwhile;
 * without memory for that all is done at once. */
static void begin_slide(ShWin *w)
{
    ShSlide s;
    int rows, cols = canvas_size(w, &rows);

    if (w->c.ch != NULL && w->c.cols == cols && w->c.rows == rows)
        sh_canvas_keep(&w->c);
    if (w->c.ch == NULL || w->c.was == NULL || w->c.cols != cols ||
        w->c.rows != rows) {
        w->stale = ST_NOW;
        tui_win_invalidate(w->w.win, canvas_x(w), 0, 0, 0);
        return;
    }
    sh_canvas_clear(&w->c);
    sh_slide(sh_deck(w), sh_current(w), &s);
    sh_draw_begin(&w->draw, &w->c, 0, 0, cols, rows, sh_deck(w), &s,
                  doc_path(w->w.d->doc), SH_ALL);
    w->stale = ST_STEPS;
}

/* Work of the slide view and the list. */
static int idle_view(ShWin *w)
{
    if (w->stale == ST_NEW)
        w->stale = ST_WAIT;
    if (w->w.due && tui_win_active() == w->w.win) {
        w->w.due = 0;
        status(&w->w);
        return w->stale != 0;
    }
    switch (w->stale) {
    case ST_WAIT:
        if (!tui_quiet())
            return 0;
        (void)sh_current(w);    /* there may be fewer slides now */
        show_row(w);
        w->row = 1;
        w->stale = (u8)(w->view == SV_LIST ? ST_TITLES : ST_IDLE);
        return 1;
    case ST_TITLES:
        tui_win_invalidate(w->w.win, 0, w->row, canvas_x(w), 1);
        if (++w->row > list_rows(w))
            w->stale = ST_IDLE;
        return 1;
    case ST_IDLE:
        begin_slide(w);
        return 1;
    case ST_STEPS:
        if (!sh_draw_step(&w->draw))
            w->stale = ST_ROWS;
        return 1;
    case ST_ROWS:
        if (!sh_canvas_show(w->w.win, &w->c, slide_x(w), 1))
            w->stale = 0;
        return 1;
    }
    return 0;
}

/* Tells that slides just printed lack some of their text. The message that the
 * job is done came first; the line has room for one, and this says both. */
static void tell_lost(void)
{
    char buf[100];
    u16 first;
    const u16 n = sh_print_lost(&first);

    if (n == 0)
        return;
    gus_fmt(buf, sizeof buf, tui_str(STR_SH_LOST), (unsigned)first,
            (unsigned)n);
    app_notify(buf);
}

/* This and event() also run while the user works in another window: on DOS
 * they stay in memory, and have to do without the rest if there is nothing to
 * do. */
static int idle(TuiWin *win)
{
    ShWin *w = (ShWin *)tui_win_data(win);

    if (sh_lost && app_printing() == 0) {
        tell_lost();
        return 1;
    }
    if (SH_DOC(w)->props) {
        new_sheet(SH_DOC(w));
        return 1;
    }
    if (!w->w.typed && !w->w.pause && w->stale != ST_NEW &&
        w->stale != ST_WAIT && SH_DECK_OLD(sh_deck(w)))
        return sh_deck_slice(sh_deck(w), 20);
    if (w->view == SV_OUTLINE)
        return wr_win_idle(win);
    return w->stale || w->w.due ? idle_view(w) : 0;
}

static void click(ShWin *w, const TuiEvent *ev)
{
    const u16 no = sh_current(w);

    if (ev->mouse == SM_WHEEL_UP && no > 0) {
        sh_go(w, (u16)(no - 1));
    } else if (ev->mouse == SM_WHEEL_DOWN) {
        sh_go(w, (u16)(no + 1));
    } else if (ev->mouse == SM_PRESS && w->view == SV_LIST && ev->y > 0 &&
               ev->x < canvas_x(w) &&
               w->top + ev->y - 1 < (int)sh_count(sh_deck(w))) {
        if (w->top + ev->y - 1 == no && tui_twice)
            sh_view(w, SV_OUTLINE);
        else
            sh_go(w, (u16)(w->top + ev->y - 1));
    }
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    ShWin *w = (ShWin *)tui_win_data(win);

    if (ev->type == TUI_EV_LINE)
        sh_ln(w, ev->key);
    if (ev->type == TUI_EV_FOCUS) {
        (void)wr_win_event(win, ev);
        hint(w);
        return 1;
    }
    if (w->view == SV_OUTLINE)
        return wr_win_event(win, ev);
    switch (ev->type) {
    case TUI_EV_RESIZE:
        (void)wr_win_event(win, ev);
        show_row(w);
        redraw(w);
        return 1;
    case TUI_EV_BLUR:
        return wr_win_event(win, ev);
    case TUI_EV_MOUSE:
        click(w, ev);
        return 1;
    }
    return ev->type != TUI_EV_KEY && ev->type != TUI_EV_SCROLL;
}

/* ================= commands ================= */

static int ask_path(ShWin *w, u16 title, const char *ext, const char *exts,
                    char *path)
{
    wr_doc_path_for(w->w.d, path, GUS_PATH_MAX, ext);
    return tui_file_dialog(tui_str(title), path, GUS_PATH_MAX, exts,
                           TUI_FD_OPEN) == IDOK;
}

/* Commands of Write that mean something else here. */
static int own_file(ShWin *w, u16 cmd, const char *str)
{
    char path[GUS_PATH_MAX];

    switch (cmd) {
    case CMD_FILE_NEW:
        return app_new("show");
    case CMD_FILE_OPEN:
        if (str == NULL && !ask_path(w, STR_SH_OPEN, "gs", "gs;gt", path))
            return GE_CANCEL;
        return app_open(str != NULL ? str : path);
    case CMD_FILE_IMPORT:
        if (str == NULL && !ask_path(w, STR_SH_IMPORT, "gw", "gw;md", path))
            return GE_CANCEL;
        return sh_import(str != NULL ? str : path);
    case CMD_SHOW_TEMPLATE:
        if (str == NULL && !ask_path(w, STR_SH_TEMPLATE, "gt", "gt;gs", path))
            return GE_CANCEL;
        return sh_template(str != NULL ? str : path);
    case CMD_FILE_EXPORT:
        return sh_export(w, str);
    case CMD_FILE_PRINT:
        sh_print_dialog(w);
        return GE_OK;
    case CMD_FILE_PREVIEW:
        sh_view(w, SV_SLIDE);
        return GE_OK;
    }
    return GE_UNSUPPORTED;
}

static int go_to(ShWin *w, const TuiArg *arg)
{
    char buf[8];
    i32 no = arg->num;

    if (!arg->has_num) {
        gus_utoa((u32)sh_current(w) + 1, buf);
        if (tui_prompt(tui_str(STR_SH_GOTO), tui_str(STR_SH_NUMBER), buf,
                       sizeof buf) != IDOK)
            return GE_CANCEL;
        if (gus_atoi(buf, &no) != (int)strlen(buf))
            no = 0;
    }
    if (no < 1 || no > (i32)sh_count(sh_deck(w))) {
        tui_status_msg(tui_str(STR_SH_NO_SLIDE));
        return GE_RANGE;
    }
    sh_go(w, (u16)(no - 1));
    return GE_OK;
}

#ifdef GUS_FULL
/* A slide is named by its title; if that is not enough, by the number of its
 * first paragraph. */
int sh_go_pos(const char *pos)
{
    ShWin *w = data(tui_win_active());
    ShDeck *k = sh_deck(w);
    const u16 count = sh_count(k);
    char buf[APP_POS_MAX];
    i32 n = 0;
    u16 no;
    ShSlide s;

    if (gus_strnicmp(pos, "par ", 4) == 0 && gus_atoi(pos + 4, &n) > 0 &&
        n > 0 && (u32)n <= tx_para_count(k->tx->text)) {
        for (no = count - 1; no > 0; no--) {
            sh_slide(k, no, &s);
            if (s.para < (u32)n)
                break;
        }
        sh_go(w, no);
        if (w->view == SV_OUTLINE)
            ed_goto(w->w.v, tx_para_pos(k->tx->text, (u32)n - 1));
        return GE_OK;
    }
    for (no = 0; no < count; no++)
        if (sh_title_no(k, no, buf, sizeof buf) > 0 &&
            gus_stricmp(buf, pos) == 0) {
            sh_go(w, no);
            return GE_OK;
        }
    return GE_NOTFOUND;
}

static int copy_link(ShWin *w)
{
    ShDeck *k = sh_deck(w);
    const u16 at = sh_current(w);
    const char *path = doc_path(w->w.d->doc);
    char pos[APP_POS_MAX], buf[APP_POS_MAX], label[APP_LABEL_MAX];
    u16 no;
    ShSlide s;

    (void)sh_title_no(k, at, pos, sizeof pos);
    gus_strlcpy(label, pos[0] ? pos : os_path_base(path), sizeof label);
    for (no = 0; no < at; no++) {
        (void)sh_title_no(k, no, buf, sizeof buf);
        if (gus_stricmp(buf, pos) == 0)
            break;
    }
    if (no < at || (pos[0] == 0 && at > 0)) {
        sh_slide(k, at, &s);
        gus_fmt(pos, sizeof pos, "par %lu", (unsigned long)s.para + 1);
    }
    return app_link_copy(path, pos, label);
}
#endif

static int show_command(ShWin *w, u16 cmd, const TuiArg *arg)
{
    switch (cmd) {
    case CMD_SHOW_PRESENT:
        return sh_present(w, 0);
    case CMD_SHOW_HERE:
        return sh_present(w, sh_current(w));
    case CMD_SHOW_OUTLINE:
        sh_view(w, SV_OUTLINE);
        return GE_OK;
    case CMD_SHOW_SLIDE:
        sh_view(w, SV_SLIDE);
        return GE_OK;
    case CMD_SHOW_LIST:
        sh_view(w, SV_LIST);
        return GE_OK;
    case CMD_NOTES_OTHER:
        sh_view(w, (u8)(w->view == SV_OUTLINE ? SV_SLIDE : SV_OUTLINE));
        return GE_OK;
    case CMD_NOTES_OUTLINE:
        sh_view(w, (u8)(w->view == SV_LIST ? SV_OUTLINE : SV_LIST));
        return GE_OK;
    case CMD_SHOW_NEW:
        return sh_new_slide(w);
    case CMD_SHOW_DUPLICATE:
        return sh_duplicate(w);
    case CMD_SHOW_DELETE:
        return sh_delete_slide(w);
    case CMD_SHOW_UP:
        return sh_move_slide(w, 0);
    case CMD_SHOW_DOWN:
        return sh_move_slide(w, 1);
    case CMD_SHOW_LAYOUT:
        return sh_layout(w, arg->str);
    case CMD_SHOW_NOTES:
        return sh_notes(w);
    case CMD_SHOW_SOURCE:
        return sh_source(w, !w->source);
    case CMD_SHOW_SETUP:
        sh_setup(w);
        return GE_OK;
#ifdef GUS_FULL
    case CMD_SHOW_CHART:
        return sh_chart(w);
    case CMD_SHOW_TABLE:
        return sh_table(w);
#endif
    case CMD_SHOW_PICTURE:
        return sh_picture(w, arg->str);
    case CMD_SHOW_REFRESH:
        sh_objects_refresh();
        sh_changed(w, sh_current(w));
        return GE_OK;
    case CMD_EDIT_GOTO:
        return go_to(w, arg);
#ifdef GUS_FULL
    case CMD_LINK_COPY:
        return copy_link(w);
#endif
    case CMD_PARA_DEMOTE:
    case CMD_PARA_PROMOTE:
        sh_view(w, SV_OUTLINE);
        return sh_level(w, cmd == CMD_PARA_DEMOTE);
    }
    return own_file(w, cmd, arg->str);
}

/* Movements of the editor choose slides where there is no text. Returns
 * GE_UNSUPPORTED for other commands. */
static int move(ShWin *w, u16 cmd)
{
    const u16 no = sh_current(w), last = (u16)(sh_count(sh_deck(w)) - 1);
    const int page = w->view == SV_LIST ? list_rows(w) - 1 : 1;

    switch (cmd) {
    case CMD_EDIT_UP:
    case CMD_EDIT_LEFT:
        sh_go(w, (u16)(no ? no - 1 : 0));
        break;
    case CMD_EDIT_DOWN:
    case CMD_EDIT_RIGHT:
        sh_go(w, (u16)(no + 1));
        break;
    case CMD_EDIT_PAGEUP:
        sh_go(w, (u16)GUS_MAX((int)no - page, 0));
        break;
    case CMD_EDIT_PAGEDOWN:
        sh_go(w, (u16)GUS_MIN((int)no + page, (int)last));
        break;
    case CMD_EDIT_HOME:
    case CMD_EDIT_TOP:
        sh_go(w, 0);
        break;
    case CMD_EDIT_END:
    case CMD_EDIT_BOTTOM:
        sh_go(w, last);
        break;
    case CMD_EDIT_NEWLINE:
        sh_view(w, SV_OUTLINE);
        break;
    case CMD_EDIT_DELETE:
        return w->view == SV_LIST ? sh_delete_slide(w) : GE_OK;
    default:
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

/* Commands that need the text on the screen. */
static int wants_text(ShWin *w, u16 cmd)
{
    if (cmd == CMD_EDIT_UNDO || cmd == CMD_EDIT_REDO)
        return 0;
    return !(ed_cmd_state(w->w.v, cmd) & TUI_CS_UNKNOWN) ||
           cmd == CMD_EDIT_FIND || cmd == CMD_EDIT_FINDNEXT ||
           cmd == CMD_EDIT_FINDPREV || cmd == CMD_EDIT_REPLACE ||
           cmd == CMD_PARA_PICK || cmd == CMD_SPELL_CHECK ||
           cmd == CMD_NOTE_ADD || cmd == CMD_NOTE_LIST ||
           cmd == CMD_NOTE_NEXT || cmd == CMD_NOTE_PREV;
}

static int new_window(ShWin *w)
{
    WrWin *n;
    int rc = sh_win_open(w->w.d, &n);

    if (rc != GE_OK)
        tui_error(tui_str(STR_WR_CANNOT_WINDOW), rc);
    else
        ed_goto(n->v, ed_pos(w->w.v));
    app_view_msg(w->w.d->doc, w->w.win);
    return rc;
}

/* The slide that undo or redo changed; before it there were `was`. */
static u16 touched(ShWin *w, u16 was)
{
    ShDeck *k = sh_deck(w);
    const u32 pos = ed_pos(w->w.v);     /* behind what came back */
    ShSlide s;

    if (sh_count(k) > was && pos > 0)
        return sh_slide_at(k, pos - 1);
    sh_slide(k, sh_slide_at(k, pos), &s);
    /* Two that change places end there. */
    return sh_count(k) == was && s.from == pos ? w->sel : s.no;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    ShWin *w = data(win);
    u16 was = 0;
    int rc;

    if (w->view == SV_OUTLINE) {
        rc = cmd == CMD_EDIT_NEWLINE ? sh_newline(w)
             : cmd == CMD_EDIT_TAB ? sh_tab(w, 1) : GE_UNSUPPORTED;
        if (rc != GE_UNSUPPORTED)
            return rc;
        if (!(ed_cmd_state(w->w.v, cmd) & TUI_CS_UNKNOWN))
            return wr_win_command(win, cmd, arg);
    } else {
        rc = move(w, cmd);
        if (rc != GE_UNSUPPORTED)
            return rc;
    }
    if (cmd == CMD_VIEW_NEWWINDOW)
        return new_window(w);
    /* No suggest mode for decks: slides are inserted, moved and laid out as
     * wholes, and one whose title is only suggested to go would still be
     * there. What a comparison suggests can be accepted or rejected. */
    if (cmd == CMD_SUG_MODE) {
        tui_status_msg(tui_str(STR_SH_NO_SUGGEST));
        return GE_UNSUPPORTED;
    }
    w->w.d->asked = 0;
    rc = show_command(w, cmd, arg);
    if (rc != GE_UNSUPPORTED)
        return rc;
    if (w->view != SV_OUTLINE && wants_text(w, cmd))
        sh_view(w, SV_OUTLINE);
    if (w->view != SV_OUTLINE)
        was = sh_count(sh_deck(w));
    rc = wr_win_command(win, cmd, arg);
    if (w->view != SV_OUTLINE && w->stale == ST_NEW)
        sh_changed(w, cmd == CMD_EDIT_UNDO || cmd == CMD_EDIT_REDO
                      ? touched(w, was) : w->sel);
    return rc;
}

static u8 cmd_state(TuiWin *win, u16 cmd)
{
    ShWin *w = data(win);
    int on = 1, checked = 0;

    switch (cmd) {
    case CMD_SHOW_OUTLINE:
        checked = w->view == SV_OUTLINE;
        break;
    case CMD_SHOW_SLIDE:
        checked = w->view == SV_SLIDE;
        break;
    case CMD_SHOW_LIST:
        checked = w->view == SV_LIST;
        break;
    case CMD_SHOW_SOURCE:
        checked = w->source;
        break;
    case CMD_SHOW_PRESENT:
    case CMD_SHOW_HERE:
    case CMD_SHOW_TEMPLATE:
    case CMD_SHOW_NOTES:
    case CMD_SHOW_PICTURE:
    case CMD_SHOW_REFRESH:
    case CMD_NOTES_OTHER:
    case CMD_NOTES_OUTLINE:
        break;
    case CMD_SUG_MODE:
        on = 0;
        break;
    case CMD_SHOW_NEW:
    case CMD_SHOW_DUPLICATE:
    case CMD_SHOW_DELETE:
    case CMD_SHOW_UP:
    case CMD_SHOW_DOWN:
    case CMD_SHOW_LAYOUT:
#ifdef GUS_FULL
    case CMD_SHOW_CHART:
    case CMD_SHOW_TABLE:
#endif
    case CMD_SHOW_SETUP:
        on = !doc_read_only(w->w.d->doc);
        break;
    default:
        return wr_win_state(win, cmd);
    }
    return (u8)((on ? TUI_CS_ENABLED : 0) | (checked ? TUI_CS_CHECKED : 0));
}

static void destroy(TuiWin *win)
{
    sh_canvas_free(&data(win)->c);
    wr_win_destroy(win);
}

static const TuiWinClass show_class = {
    "show", KC_SHOW, MENU_SHOW, paint, event, command, cmd_state,
    wr_win_can_close, destroy, idle
};

int sh_win_open(WrDoc *d, WrWin **out)
{
    ShDoc *sd = (ShDoc *)(void *)d;
    int rc;

    if (sd->k.tx == NULL)
        sh_deck_init(&sd->k, d->tx);
    rc = wr_win_make(d, &show_class, sizeof(ShWin), out);
    if (rc == GE_OK)
        ed_no_suggestions((*out)->v);
    return rc;
}
