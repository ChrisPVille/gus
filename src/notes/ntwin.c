/* ntwin.c -- the window of the notes: the list on the left, the note on the
 * right, below it the notes that link to it. */
#include "nt_int.h"
#include "gusres.h"
#include <string.h>

#define LIST_W 28               /* columns of the list */
#define DATE_W 5
#define TOP 1                   /* row of the first note */
#define SLICE_MS 8

Notes *nt_now;
u32 (*nt_clock)(void) = os_time;

/* ================= places ================= */

int nt_list_width(const Notes *n)
{
    const int w = tui_win_width(n->win);

    return n->hide ? 0 : GUS_MIN(LIST_W, w / 2);
}

static int text_x(const Notes *n)
{
    const int w = nt_list_width(n);

    return w > 0 ? w + 2 : 0;
}

void nt_text_rect(const Notes *n, int *x, int *y, int *w, int *h)
{
    *x = text_x(n);
    *y = TOP;
    *w = GUS_MAX(tui_win_width(n->win) - *x, 4);
    *h = GUS_MAX(tui_win_height(n->win) - 2, 1);
}

static int rows(const Notes *n)
{
    return GUS_MAX(tui_win_height(n->win) - TOP, 1);
}

void nt_damage_note(Notes *n)
{
    tui_win_invalidate(n->win, text_x(n), 0, 0, 0);
}

void nt_damage_foot(Notes *n)
{
    tui_win_invalidate(n->win, text_x(n), tui_win_height(n->win) - 1, 0, 1);
}

static void damage_head(Notes *n)
{
    if (!n->hide)
        tui_win_invalidate(n->win, 0, 0, nt_list_width(n), 1);
}

/* The title of the note in a row of the list. */
static void damage_row(Notes *n, i32 row)
{
    if (!n->hide && row >= n->top && row < n->top + rows(n))
        tui_win_invalidate(n->win, 0, (int)(TOP + row - n->top),
                           nt_list_width(n) - DATE_W - 1, 1);
}

static void put_cursor(Notes *n)
{
    if (n->focus == NT_LIST)
        tui_win_cursor(n->win, 0, n->hide ? 0 : TOP + n->cur - n->top,
                       !n->hide && !scr_caps()->hide_cursor);
    else if (n->focus == NT_OUTLINE)
        nt_out_cursor(n);
}

/* ================= the hints ================= */

static void hint(Notes *n)
{
    static const u16 cmds[4][4] = {
        { CMD_NOTES_SELECT, CMD_NOTES_NEW, CMD_NOTES_DELETE,
          CMD_NOTES_TAGS },
        { CMD_NOTES_OTHER, CMD_NOTES_FOLLOW, CMD_NOTES_OUTLINE,
          CMD_NOTES_TAGS },
        { CMD_NOTES_SELECT, CMD_NOTES_OUTLINE, CMD_PARA_PROMOTE,
          CMD_PARA_DEMOTE },
        /* the list, while there are words to find */
        { CMD_NOTES_SELECT, CMD_NOTES_UNFILTER, 0, 0 }
    };
    static const u16 text[4] = {
        STR_NT_HINT_LIST, STR_NT_HINT_EDIT, STR_NT_HINT_OUT, STR_NT_HINT_FIND
    };
    const int what = n->focus == NT_LIST && n->book.filter[0] ? 3 : n->focus;
    const int context = n->focus == NT_EDIT ? KC_NOTE : KC_NOTES;
    char key[4][12], buf[100];
    int i;

    for (i = 0; i < 4; i++)
        if (cmds[what][i] != 0)
            tui_key_label(cmds[what][i], context, key[i], sizeof key[i]);
    gus_fmt(buf, sizeof buf, tui_str(text[what]), key[0], key[1], key[2],
            key[3]);
    tui_status_hint(buf);
}

/* ================= the highlight ================= */

void nt_go(Notes *n, i32 row)
{
    const u16 count = nt_rows(&n->book), was = n->cur, top = n->top;

    if (count == 0)
        return;
    row = GUS_MAX(GUS_MIN(row, (i32)count - 1), 0);
    if (row != was)
        n->dir = (i8)(row > was ? 1 : -1);
    n->cur = (u16)row;
    if (n->cur < n->top)
        n->top = n->cur;
    else if (n->cur >= n->top + rows(n))
        n->top = (u16)(n->cur - rows(n) + 1);
    n->sel = nt_row(&n->book, n->cur);
    n->want[0] = 0;
    if (n->top != top) {
        if (!n->hide)
            tui_win_invalidate(n->win, 0, TOP, nt_list_width(n), 0);
    } else if (n->cur != was) {
        damage_row(n, was);
        damage_row(n, n->cur);
    }
    if ((n->doc == NULL || n->id != n->sel) &&
        (n->sel != n->bad || n->cur != was)) {
        n->behind = 1;
        n->bad = NT_NONE;
    }
    put_cursor(n);
}

void nt_list_changed(Notes *n)
{
    NtBook *b = &n->book;
    const int w = nt_list_width(n);
    u16 row = NT_NONE, id;

    if (n->want[0]) {
        id = nt_id_of(b, n->want);
        row = id != NT_NONE ? nt_row_of(b, id) : NT_NONE;
        if (row != NT_NONE)
            n->sel = id;
    }
    if (row == NT_NONE && n->sel != NT_NONE)
        row = nt_row_of(b, n->sel);
    if (row == NT_NONE && !n->want[0] && nt_rows(b) > 0)
        row = b->filter[0] ? 0 : GUS_MIN(n->cur, (u16)(nt_rows(b) - 1));
    if (nt_rows(b) == 0)
        n->cur = n->top = 0;
    if (b->n == 0 && !nt_book_loading(b))
        n->sel = NT_NONE;
    if (!n->hide && b->low < n->top + rows(n))
        tui_win_invalidate(n->win, 0, TOP + GUS_MAX((int)b->low - n->top, 0),
                           w, 0);
    b->low = NT_NONE;
    if (row != NT_NONE)
        nt_go(n, row);
    damage_head(n);
}

int nt_select(Notes *n, const char *name)
{
    const u16 id = nt_id_of(&n->book, name);
    u16 row;

    if (id == NT_NONE) {
        gus_strlcpy(n->want, name, sizeof n->want);
        return GE_NOTFOUND;
    }
    if (n->book.filter[0])      /* it may hide the note */
        nt_unfilter(n);
    row = nt_row_of(&n->book, id);
    n->want[0] = 0;
    nt_go(n, row);
    return GE_OK;
}

/* Shows all notes again. */
void nt_unfilter(Notes *n)
{
    nt_filter(&n->book, "");
    nt_list_changed(n);
    if (tui_win_active() == n->win)
        hint(n);
}

/* ================= painting ================= */

/* A text in w cells, cut with an ellipsis. */
void nt_cell(Notes *n, int x, int y, int w, const char *s, ScrAttr a,
             ScrAttr rest)
{
    const int len = (int)strlen(s);

    if (w <= 0)
        return;
    if (len > w) {
        tw_putn(n->win, x, y, (const u8 *)s, w - 1, a);
        tw_put(n->win, x + w - 1, y, SG_ELLIPSIS, a);
        return;
    }
    tw_putn(n->win, x, y, (const u8 *)s, len, a);
    tw_fill(n->win, x + len, y, w - len, 1, ' ', rest);
}

/* os_tz_offset() takes 70 K cycles on the CMMC-68: it is asked only for the
 * ends of spans of 24 days, unless the clocks are changed in one. */
static i32 zone(u32 t)
{
    static struct {
        u32 no;                 /* of the span, + 1 */
        i32 from, to;
    } span[8];
    const u32 no = t >> 21;
    const u16 i = (u16)(no & 7);

    if (span[i].no != no + 1) {
        span[i].no = no + 1;
        span[i].from = os_tz_offset(no << 21);
        span[i].to = os_tz_offset((no + 1) << 21);
    }
    return span[i].from == span[i].to ? span[i].from : os_tz_offset(t);
}

static i32 day_of(u32 t)
{
    return (i32)((t + (u32)zone(t)) / 86400UL);
}

/* The time of a note changed today, else "12-29", else the year. */
static void date_text(const Notes *n, u32 t, char *buf)
{
    char full[12];
    GusDate d;

    gus_date_from_time(t + (u32)zone(t), &d);
    if (day_of(t) == n->today) {
        gus_fmt_hm(buf, &d);
        return;
    }
    gus_fmt_date(full, &d);
    if (n->today - day_of(t) > 330)
        gus_fmt(buf, DATE_W + 1, " %d", d.year);
    else
        gus_strlcpy(buf, full + 5, DATE_W + 1);
}

static void paint_head(Notes *n, int w)
{
    const NtBook *b = &n->book;
    char buf[80];

    if (b->filter[0])
        gus_fmt(buf, sizeof buf, tui_str(STR_NT_FILTER), b->filter);
    else if (nt_book_loading(b))
        gus_fmt(buf, sizeof buf, tui_str(STR_NT_READING), os_path_base(b->dir));
    else
        gus_fmt(buf, sizeof buf, tui_str(b->full ? STR_NT_FULL : STR_NT_COUNT),
                os_path_base(b->dir), (unsigned)b->n);
    nt_cell(n, 0, 0, w, buf, tui_attr(TR_HEADING), tui_attr(TR_TEXT));
}

/* What a list without notes says. */
static u16 none_text(const Notes *n)
{
    const NtBook *b = &n->book;

    return !b->filter[0] || nt_rows(b) > 0 ? STR_NT_NONE
        : b->texts != NT_T_DONE ? STR_NT_LOOKING : STR_NT_NO_MATCH;
}

static void paint_offer(Notes *n, int y, int w)
{
    char key[12], buf[60];

    tui_key_label(CMD_NOTES_SELECT, KC_NOTES, key, sizeof key);
    gus_fmt(buf, sizeof buf, tui_str(STR_NT_OFFER), key);
    nt_cell(n, 1, y, w - 1, buf, tui_attr(TR_TEXT_DIM), tui_attr(TR_TEXT));
}

/* date: also the time of the change. */
static void paint_item(Notes *n, int y, int w, int date_too)
{
    const u16 row = (u16)(n->top + y - TOP), id = nt_row(&n->book, row);
    const ScrAttr text = tui_attr(TR_TEXT);
    ScrAttr a = text;
    char title[NT_TITLE], date[8];
    u32 mtime;
    const int flags = nt_flags(&n->book, id, &mtime);

    if (flags < 0) {
        tw_fill(n->win, 0, y, w, 1, ' ', text);
        if (row == 0 && nt_rows(&n->book) == 0 && !nt_book_loading(&n->book))
            nt_cell(n, 1, y, w - 1, tui_str(none_text(n)),
                 tui_attr(TR_TEXT_DIM), text);
        if (row == 1 && none_text(n) == STR_NT_NO_MATCH)
            paint_offer(n, y, w);
        return;
    }
    if (row == n->cur)
        a = tui_attr(n->focus == NT_LIST ? TR_LIST_SEL : TR_LIST_SEL_BLUR);
    tw_put(n->win, 0, y, (u8)(flags & NTF_PIN ? '*' : ' '), text);
    nt_str(&n->book, id, NT_S_TITLE, title, sizeof title);
    nt_cell(n, 1, y, w - DATE_W - 3, title, a, text);
    if (!date_too)
        return;
    date_text(n, mtime, date);
    tw_fill(n->win, w - DATE_W - 2, y, DATE_W + 2, 1, ' ', text);
    tw_puts(n->win, w - DATE_W - 1, y, date, tui_attr(TR_TEXT_DIM));
}

static void paint_edges(Notes *n, int y0, int y1)
{
    const int x = text_x(n), w = tui_win_width(n->win) - x;
    const int last = tui_win_height(n->win) - 1;
    const ScrAttr text = tui_attr(TR_TEXT);
    char buf[120], tags[NT_TAGS];

    if (y0 <= 0) {
        buf[0] = 0;
        if (n->doc != NULL && nt_str(&n->book, n->id, NT_S_TAGS, tags,
                                     sizeof tags) == GE_OK)
            gus_fmt(buf, sizeof buf, tui_str(STR_NT_TAGS), tags);
        nt_cell(n, x, 0, w, buf, tui_attr(TR_TEXT_DIM), text);
    }
    if (y1 > last && last > 0) {
        buf[0] = 0;
        if (n->doc != NULL && n->back[0])
            gus_fmt(buf, sizeof buf, tui_str(STR_NT_BACK), n->back);
        nt_cell(n, x, last, w, buf, tui_attr(TR_TEXT_DIM), text);
    }
}

static void paint(TuiWin *win)
{
    Notes *n = (Notes *)tui_win_data(win);
    const int w = nt_list_width(n), last = tui_win_height(win) - 1;
    int y, y0, y1, x0, x1;

    tw_dirty_rows(win, &y0, &y1);
    tw_dirty_cols(win, &x0, &x1);
    if (x0 <= w && w > 0) {
        for (y = y0; y < y1; y++) {
            if (y == 0)
                paint_head(n, w);
            else
                paint_item(n, y, w, x1 > w - DATE_W - 1);
            tw_put(win, w, y, SG_VLINE, tui_attr(TR_TEXT_DIM));
            tw_put(win, w + 1, y, ' ', tui_attr(TR_TEXT));
        }
    }
    if (x1 <= text_x(n))
        return;
    paint_edges(n, y0, y1);
    y0 = GUS_MAX(y0, TOP);
    y1 = GUS_MIN(y1, last);
    if (y0 >= y1)
        return;
    if (n->doc == NULL)
        tw_fill(win, text_x(n), y0, tui_win_width(win) - text_x(n), y1 - y0,
                ' ', tui_attr(TR_TEXT));
    else if (n->outline)
        nt_out_paint(n, y0, y1);
    else
        ed_paint(n->v);
    put_cursor(n);
}

/* ================= the window class ================= */

static void class_context(int focus);

void nt_focus(Notes *n, int focus)
{
    if (n->focus == NT_LIST || focus == NT_LIST)
        damage_row(n, n->cur);
    n->focus = (u8)focus;
    class_context(focus);
    n->due = 1;
    if (tui_win_active() == n->win)
        hint(n);
    if (focus == NT_EDIT && n->v != NULL)
        ed_goto(n->v, ed_pos(n->v));    /* puts the cursor */
    else
        put_cursor(n);
}

void nt_layout(Notes *n)
{
    int x, y, w, h;

    if (n->v != NULL) {
        nt_text_rect(n, &x, &y, &w, &h);
        if (ed_place(n->v, n->win, x, y, w, h) != GE_OK)
            tui_status_msg(tui_str(STR_ED_NOMEM));
    }
    nt_go(n, n->cur);
    if (n->outline)
        nt_out_cursor(n);
    tui_win_invalidate(n->win, 0, 0, 0, 0);
}

static void type_filter(Notes *n, u16 key)
{
    char text[sizeof n->book.filter];
    u16 len = gus_strlcpy(text, n->book.filter, sizeof text);

    if (key == SK_BKSP) {
        if (len == 0)
            return;
        tui_tag_back(text);
    } else if (key == 0) {              /* tui_tag */
        if (!tui_tag_add(text, sizeof text))
            return;
    } else {
        if (len + 1 >= (u16)sizeof text || (len == 0 && key == ' '))
            return;
        text[len] = (char)key;
        text[len + 1] = 0;
    }
    nt_filter(&n->book, text);
    if (len == 0 || text[0] == 0)
        hint(n);
    n->cur = n->top = 0;
    damage_head(n);
    if (text[0] == 0)
        nt_list_changed(n);     /* no slice has to look at them */
}

static int in_window_list(const TuiWin *w)
{
    const TuiWin *u;

    for (u = tui_win_first(); u != NULL && u != w; u = tui_win_next(u))
        ;
    return u != NULL;
}

static void click(Notes *n, const TuiEvent *ev)
{
    const int w = nt_list_width(n);
    const i32 row = (i32)n->top + ev->y - TOP;

    if (ev->x < w) {
        if (ev->mouse != SM_PRESS || ev->button != 1 || ev->y < TOP)
            return;
        if (row >= (i32)nt_rows(&n->book)) {
            if (row == 1 && none_text(n) == STR_NT_NO_MATCH)
                (void)nt_none_there(n);
            return;
        }
        if (n->focus != NT_LIST)
            nt_focus(n, NT_LIST);
        else if (row == n->cur && tui_twice)
            tui_cmd(CMD_NOTES_SELECT, NULL);
        nt_go(n, row);
    } else if (n->doc != NULL && n->outline) {
        if (ev->mouse == SM_PRESS)
            nt_out_click(n, ev->y);
    } else if (n->doc != NULL) {
        if (n->focus != NT_EDIT && ev->mouse == SM_PRESS && nt_show(n, 1))
            nt_focus(n, NT_EDIT);
        if (n->focus == NT_EDIT)
            ed_event(n->v, ev);
    }
}

/* ================= linear mode ================= */

/* "Shopping, pinned, 12-29, home, 2 of 9"; buf has 200 bytes. */
static void item_text(const Notes *n, u16 row, char *buf)
{
    const u16 id = nt_row(&n->book, row);
    char part[NT_TAGS];
    u32 mtime = 0;
    const int flags = nt_flags(&n->book, id, &mtime);

    nt_str(&n->book, id, NT_S_TITLE, buf, 120);
    if (flags > 0 && (flags & NTF_PIN))
        gus_strlcat(buf, tui_str(STR_NT_LN_PIN), 200);
    date_text(n, mtime, part);
    gus_strlcat(buf, ", ", 200);
    gus_strlcat(buf, part + (part[0] == ' '), 200);
    if (nt_str(&n->book, id, NT_S_TAGS, part, sizeof part) == GE_OK &&
        part[0]) {
        gus_strlcat(buf, ", ", 200);
        gus_strlcat(buf, part, 200);
    }
    gus_fmt(part, 24, tui_str(STR_LN_OF), (unsigned)row + 1,
            (unsigned)nt_rows(&n->book));
    gus_strlcat(buf, part, 200);
}

/* The list has a line for each note; what is written in one is told by the
 * editor and the outline. */
static void line(Notes *n, u16 what)
{
    const int h = tui_win_height(n->win), w = nt_list_width(n);
    const u16 rows = nt_rows(&n->book);
    char buf[200];
    u16 i;

    if (what == TUI_LN_OPEN || (what == TUI_LN_HERE && n->focus != NT_LIST))
        return;
    if (what == TUI_LN_HERE) {
        if (n->cur < rows) {
            item_text(n, n->cur, buf);
            tui_line(buf, -1, nt_row(&n->book, n->cur));
        } else if (nt_book_loading(&n->book) ||
                   n->book.tested < n->book.n ||
                   none_text(n) == STR_NT_LOOKING) {
            tui_said();         /* when they are there */
        } else {
            tui_line(tui_str(none_text(n)), -1, 0x10000UL);
        }
        return;
    }
    if (w > 0)
        tui_say_cells(n->win, 0, 0, w, 1);  /* the notebook, or the filter */
    if (what == TUI_LN_WHERE)
        return;
    if (n->focus == NT_LIST)
        for (i = n->top; i < rows && i < n->top + h - TOP; i++) {
            item_text(n, i, buf);
            tui_say(buf);
        }
    tui_say_cells(n->win, text_x(n), 0, tui_win_width(n->win), h);
    tui_said();
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    Notes *n = (Notes *)tui_win_data(win);
    i32 day;

    switch (ev->type) {
    case TUI_EV_RESIZE:
        nt_layout(n);
        return 1;
    case TUI_EV_FOCUS:
        n->due = 1;
        n->pause = 0;
        hint(n);
        if (n->away) {
            nt_book_refresh(&n->book, 0);
            n->check = 1;       /* tasks may have been ticked in Plan */
            n->check_at = 0;
        }
        n->away = 0;
        return 1;
    case TUI_EV_BLUR:
        if (tui_win_active() == NULL || in_window_list(tui_win_active())) {
            n->away = 1;
            tui_status_info("");
            tui_status_hint("");
        }
        return 1;
    case TUI_EV_TICK:
        day = day_of(nt_clock());
        if (day != n->today) {
            n->today = day;
            tui_win_invalidate(win, 0, 0, 0, 0);
        }
        break;
    case TUI_EV_MOUSE:
        click(n, ev);
        return 1;
    case TUI_EV_SCROLL:
        if (n->outline)
            return 0;
        break;
    case TUI_EV_LINE:
        line(n, ev->key);
        return 0;
    case TUI_EV_KEY:
        if (n->focus == NT_LIST && ev->key == SK_BKSP) {
            type_filter(n, ev->key);
            return 1;
        }
        if (n->focus == NT_LIST && ev->key == SK_ESC && n->book.filter[0]) {
            (void)nt_command(n, CMD_NOTES_UNFILTER, NULL);
            return 1;
        }
        break;
    case TUI_EV_CHAR:
        if (n->focus == NT_LIST) {
            type_filter(n, ev->key);
            return 1;
        }
        break;
    case TUI_EV_TAG:
        if (n->focus == NT_LIST) {
            type_filter(n, 0);
            return 1;
        }
        break;
    }
    return n->v != NULL && (n->focus == NT_EDIT || ev->type == TUI_EV_TICK)
        ? ed_event(n->v, ev) : 0;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    return nt_command((Notes *)tui_win_data(win), cmd, arg);
}

static u8 cmd_state(TuiWin *win, u16 cmd)
{
    return nt_cmd_state((Notes *)tui_win_data(win), cmd);
}

static int can_close(TuiWin *win)
{
    return nt_leave((Notes *)tui_win_data(win));
}

static void destroy(TuiWin *win)
{
    Notes *n = (Notes *)tui_win_data(win);

    nt_leave(n);
    nt_keep_end(n);
    nt_texts_end(n);
    nt_book_close(&n->book);
    gss_free(n->sheet);
    mem_pfree(n);
    nt_now = NULL;
}

/* One thing at a time: the note that is highlighted, the list, the rest. */
static int idle(TuiWin *win)
{
    Notes *n = (Notes *)tui_win_data(win);
    int what;

    if (n->behind) {
        nt_catch_up(n);
        put_cursor(n);
        return 1;
    }
    if (nt_note_idle(n))
        return 1;
    /* The user waits for the list, but not for what follows. */
    if (!tui_background() && !nt_book_loading(&n->book))
        return 0;
    /* The cache is written once, when the notes saved are complete. */
    n->book.wait = (u8)(n->nkept > 0 || n->save.on);
    what = nt_book_busy(&n->book) ? nt_book_slice(&n->book, SLICE_MS) : 0;
    if (what & NT_CHANGED)
        nt_list_changed(n);
    if (what == 0 && n->book.texts != NT_T_DONE)
        return nt_texts_slice(n, 0);
    if (what == 0 && n->ahead != 0)
        return nt_ahead(n);
    return what & NT_MORE;
}

/* Not constant: which keys count depends on where the input goes. */
static TuiWinClass notes_class = {
    "notes", KC_NOTES, MENU_NOTES, paint, event, command, cmd_state,
    can_close, destroy, idle
};

static void class_context(int focus)
{
    notes_class.key_context = (u8)(focus == NT_EDIT ? KC_NOTE : KC_NOTES);
}

/* ================= opening ================= */

static int open_window(void)
{
    char dir[GUS_PATH_MAX];
    Notes *n = (Notes *)mem_pcalloc(sizeof *n);
    int rc;

    if (n == NULL)
        return GE_NOMEM;
    n->sel = n->id = n->bad = NT_NONE;
    n->dir = 1;
    n->today = day_of(nt_clock());
    rc = nt_book_dir(dir, sizeof dir, NULL);
    if (rc == GE_OK)
        rc = gss_new(&n->sheet);
    if (rc == GE_OK)
        rc = nt_book_open(&n->book, dir,
                          strcmp(app_setting("notes.sort", "date"), "title")
                          == 0 ? NT_BY_TITLE : NT_BY_DATE);
    if (rc == GE_OK) {
        class_context(NT_LIST);
        n->win = tui_win_open(&notes_class, tui_str(STR_NT_TITLE), 0, 0, 0, 0,
                              TW_DOC | TW_TICK | TW_ZOOMED, n);
        if (n->win == NULL)
            rc = GE_NOMEM;
    }
    if (rc != GE_OK) {
        nt_book_close(&n->book);
        gss_free(n->sheet);
        mem_pfree(n);
        return rc;
    }
    nt_now = n;
    if (nt_book_slice(&n->book, SLICE_MS) & NT_CHANGED)
        nt_list_changed(n);     /* the first screen is there at once */
    nt_focus(n, NT_LIST);
    return GE_OK;
}

int nt_open(const char *path)
{
    char dir[GUS_PATH_MAX], root[GUS_PATH_MAX];
    const char *base;
    u16 len;
    int rc = GE_OK;

    if (nt_now == NULL)
        rc = open_window();
    else
        tui_win_activate(nt_now->win);
    if (rc != GE_OK) {
        nt_error(STR_CANNOT_OPEN, tui_str(STR_NT_TITLE), rc);
        return rc;
    }
    if (path == NULL)
        return GE_OK;
    /* <root>/<book>/<file> */
    gus_strlcpy(dir, path, sizeof dir);
    base = os_path_base(path);
    dir[base - path > 0 ? base - path - 1 : 0] = 0;
    rc = nt_root(root, sizeof root);
    len = (u16)strlen(root);
    if (rc == GE_OK &&
        (strncmp(dir, root, len) != 0 || dir[len] != '/' ||
         strchr(dir + len + 1, '/') != NULL))
        rc = GE_NOTFOUND;
    if (rc == GE_OK && strcmp(dir, nt_now->book.dir) != 0)
        rc = nt_switch_book(nt_now, dir + len + 1);
    if (rc != GE_OK) {
        nt_error(STR_CANNOT_OPEN, base, rc);
        return rc;
    }
    if (nt_select(nt_now, base) != GE_OK) {
        nt_book_finish(&nt_now->book);
        nt_list_changed(nt_now);
        rc = nt_select(nt_now, base);
    }
    if (rc == GE_OK && nt_show(nt_now, 0)) {
        nt_focus(nt_now, NT_LIST);
        tui_cmd(CMD_NOTES_SELECT, NULL);
    }
    return rc;
}
