/* plmain.c -- Plan as a module of the session: its window. Row 0 says what is
 * shown and names the four views; below are
 *
 *   list, outline   the tasks, and at the right the details of one
 *   board           a list for each status, and a line about one task
 *   chart           the tasks, bars along the time as the second column of
 *                   the list, and a line about one task
 *
 * On a serial line moving the highlight sends two titles: details and the
 * line at the foot follow when the user pauses. */
#include "pl_int.h"
#include "gusdate.h"
#include "apppeers.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define WIDE 64                 /* a narrower window has no details */
#define HEAD 1
#define PANE 4                  /* lines of the details painted at once */
#define MODES_W 38              /* names of the views in row 0 */

PlWin *pl_wins;

/* ================= places ================= */

RecList *pl_list(PlWin *w)
{
    return &w->list[w->show.mode == PL_BOARD ? w->col : 0];
}

/* The highlighted row of a column of the board. */
static void damage_mark(PlWin *w, int col)
{
    const RecList *l = &w->list[col];

    if (l->cur >= l->top && l->cur - l->top < l->h - 1)
        tui_win_invalidate(w->win, l->x, l->y + 1 + (l->cur - l->top), l->w,
                           1);
}

void pl_set_col(PlWin *w, int col)
{
    damage_mark(w, w->col);
    w->col = (u8)col;
    damage_mark(w, w->col);
}

/* Column of the details, 0 without them. */
static int details_at(const PlWin *w)
{
    int width = tui_win_width(w->win);

    return w->show.mode <= PL_OUTLINE && width >= WIDE ? width * 3 / 5 + 2
        : 0;
}

/* Rows at the foot of board and chart. */
static int foot(const PlWin *w)
{
    return w->show.mode >= PL_BOARD;
}

/* Column i of the board: where it begins, and its width. */
static int column(const PlWin *w, int i, int *width)
{
    int all = tui_win_width(w->win) - (PL_STATES - 1);
    int x = i * (all / PL_STATES + 1);

    *width = i == PL_STATES - 1 ? tui_win_width(w->win) - x
        : all / PL_STATES;
    return x;
}

static void set_col(PlWin *w, int i, int f, int width)
{
    w->list[0].col[i].field = w->map.f[f];
    w->list[0].col[i].width = (u8)width;
}

/* Columns of the list, by what is shown. */
static void set_columns(PlWin *w, int width)
{
    static const u8 group[] = { PF_LIST, PF_LIST, PF_STATUS, PF_PRIO };
    static const u8 wide[] = { 12, 12, 8, 8 };
    RecList *l = &w->list[0];
    int title;

    set_col(w, 0, PF_TITLE, 0);
    l->ncols = 2;
    if (w->show.mode == PL_LIST && width >= 40) {
        set_col(w, 1, group[w->show.group], wide[w->show.group]);
        set_col(w, 2, PF_DUE, 10);
        l->ncols = 3;
    } else if (w->show.mode == PL_CHART) {
        title = GUS_MIN(GUS_MAX(width * 3 / 8, 10), 40);
        title = GUS_MAX(title, width - 1 - PL_CELLS);
        w->scale.cells = (u8)GUS_MAX(width - title - 1, 1);
        set_col(w, 0, PF_TITLE, title);
        set_col(w, 1, PF_DUE, w->scale.cells);
    } else {
        set_col(w, 1, PF_DUE, 10);
    }
}

void pl_layout(PlWin *w)
{
    int width = tui_win_width(w->win), h = tui_win_height(w->win) - HEAD;
    int right = details_at(w), i, x, n;

    if (w->show.mode == PL_BOARD) {
        for (i = 0; i < PL_STATES; i++) {
            x = column(w, i, &n);
            w->list[i].ncols = 1;
            w->list[i].col[0].field = w->map.f[PF_TITLE];
            w->list[i].col[0].width = 0;
            rec_list_place(&w->list[i], x, HEAD, n, h - foot(w));
        }
    } else {
        n = right ? right - 2 : width;
        set_columns(w, n - (doc_peers(w->book->doc) != NULL));
        rec_list_place(&w->list[0], 0, HEAD, n, h - foot(w));
    }
    tui_win_invalidate(w->win, 0, 0, 0, 0);
    pl_put_cursor(w);
}

/* ================= row 0 ================= */

/* Line i of a string. */
void pl_line_of(u16 str, int i, char *buf, u16 size)
{
    const char *p = tui_str(str), *end;

    for (; i > 0 && p != NULL; i--) {
        p = strchr(p, '\n');
        p = p != NULL ? p + 1 : NULL;
    }
    gus_strlcpy(buf, p != NULL ? p : "", size);
    end = strchr(buf, '\n');
    if (end != NULL)
        buf[end - buf] = 0;
}

static void add(char *buf, u16 size, u16 fmt, const char *text)
{
    u16 n = (u16)strlen(buf);

    if (n < size)
        gus_fmt(buf + n, (u16)(size - n), tui_str(fmt), text);
}

/* What is shown; ends in the text looked for, where the cursor is while it
 * is typed. */
static void head_text(const PlWin *w, char *buf, u16 size)
{
    const PlShow *s = &w->show;
    int scope = s->scope;

    if (s->mode == PL_BOARD && scope == PL_OPEN)
        scope = PL_ALL;
    pl_line_of(STR_PL_SCOPES, scope, buf, size);
    if (s->list[0])
        add(buf, size, STR_PL_SHOWN_LIST, s->list);
    if (s->tag[0])
        add(buf, size, STR_PL_SHOWN_TAG, s->tag);
    if (w->finding || s->find[0])
        add(buf, size, STR_PL_FIND, s->find);
    if (w->early)
        gus_strlcat(buf, tui_str(STR_PL_SORTING), size);
}

static int modes_at(const PlWin *w)
{
    return GUS_MAX(tui_win_width(w->win) - MODES_W, 0);
}

static void paint_head(PlWin *w)
{
    int end = modes_at(w), n, i, x, width = tui_win_width(w->win);
    ScrAttr a = tui_attr(TR_TEXT);
    char buf[120];

    head_text(w, buf, sizeof buf);
    n = GUS_MIN((int)strlen(buf), end);
    tw_putn(w->win, 0, 0, (const u8 *)buf, n, a);
    tw_fill(w->win, n, 0, end - n, 1, ' ', a);
    for (i = 0, x = end; i < PL_MODES; i++) {
        pl_line_of(STR_PL_MODES, i, buf, sizeof buf);
        n = (int)strlen(buf);
        tw_put(w->win, x, 0, ' ', a);
        tw_putn(w->win, x + 1, 0, (const u8 *)buf, n,
                tui_attr(i == (int)w->show.mode ? TR_TEXT_SEL : TR_TEXT));
        x += n + 1;
    }
    tw_fill(w->win, x, 0, GUS_MAX(width - x, 0), 1, ' ', a);
}

void pl_damage_head(PlWin *w)
{
    tui_win_invalidate(w->win, 0, 0, 0, HEAD);
}

void pl_put_cursor(PlWin *w)
{
    char buf[120];

    if (!w->finding) {
        rec_list_cursor(pl_list(w));
        return;
    }
    head_text(w, buf, sizeof buf);
    tui_win_cursor(w->win, GUS_MIN((int)strlen(buf), modes_at(w) - 1), 0, 1);
}

/* ================= painting ================= */

static void paint_foot(PlWin *w)
{
    char buf[200];
    int n, y = tui_win_height(w->win) - 1, width = tui_win_width(w->win);
    ScrAttr a = tui_attr(TR_TEXT_DIM);
    RecNo no = rec_list_at(pl_list(w));

    buf[0] = 0;
    if (no != REC_NONE)
        pl_foot(w->book->set, &w->map, no, buf, sizeof buf);
    n = GUS_MIN((int)strlen(buf), width);
    tw_putn(w->win, 0, y, (const u8 *)buf, n, a);
    tw_fill(w->win, n, y, width - n, 1, ' ', a);
}

static void paint_board(PlWin *w, int titles)
{
    char buf[40];
    RecList *l;
    ScrAttr a;
    u16 cur;
    int i, n;

    for (i = 0; i < PL_STATES; i++) {
        l = &w->list[i];
        cur = l->cur;
        if (i != (int)w->col)
            l->cur = REC_NONE;          /* one highlight, not four */
        rec_list_paint(l);
        l->cur = cur;
        if (i > 0)
            tw_fill(w->win, l->x - l->lead - 1, HEAD, 1, l->h, SG_VLINE,
                    tui_attr(TR_TEXT_DIM));
        if (!titles)
            continue;
        pl_line_of(STR_PL_STATES, i, buf, 20);
        n = (int)strlen(buf);
        gus_fmt(buf + n, (u16)(sizeof buf - n), " (%u)",
                (unsigned)rec_view_count(w->view[i]));
        n = GUS_MIN((int)strlen(buf), (int)l->w);
        a = tui_attr(TR_HEADING);
        tw_putn(w->win, l->x, HEAD, (const u8 *)buf, n, a);
        tw_fill(w->win, l->x + n, HEAD, l->w - n, 1, ' ', a);
    }
}

static void paint(TuiWin *win)
{
    PlWin *w = (PlWin *)tui_win_data(win);
    int x0, x1, y0, y1, right = details_at(w), h = tui_win_height(win);
    char buf[PL_CELLS + 1];

    if (w->view[0] == NULL)
        return;
    tw_dirty_rows(win, &y0, &y1);
    tw_dirty_cols(win, &x0, &x1);
    if (y0 < HEAD)
        paint_head(w);
    if (foot(w) && y1 == h)
        paint_foot(w);
    if (w->show.mode == PL_BOARD) {
        paint_board(w, y0 <= HEAD && y1 > HEAD);
        return;
    }
    rec_list_paint(&w->list[0]);
    if (w->show.mode == PL_CHART && y0 <= HEAD && y1 > HEAD) {
        pl_scale(&w->scale, buf);
        tw_puts(win, tui_win_width(win) - (int)w->scale.cells, HEAD, buf,
                tui_attr(TR_HEADING));
    }
    if (right == 0 || x1 <= right - 2)
        return;
    tw_fill(win, right - 2, HEAD, 1, h - HEAD, SG_VLINE,
            tui_attr(TR_TEXT_DIM));
    tw_fill(win, right - 1, HEAD, 1, h - HEAD, ' ', tui_attr(TR_TEXT));
    pl_details(win, w->book->set, &w->map, rec_list_at(&w->list[0]),
               w->show.today, right, HEAD, tui_win_width(win) - right,
               h - HEAD);
}

static void cell(void *ctx, RecNo no, int col, char *buf, u16 size)
{
    const PlWin *w = (const PlWin *)ctx;
    const RecSet *s = w->book->set;

    if (w->show.mode == PL_BOARD)
        pl_card(s, &w->map, no, w->show.today, w->list[0].w, buf, size);
    else if (col == 0)
        (void)pl_head(s, &w->map, no, w->show.mode != PL_LIST, buf, size);
    else if (w->show.mode == PL_CHART)
        pl_bar(s, &w->map, no, &w->scale, w->show.today, 0, buf);
    else if (col == w->list[0].ncols - 1)
        pl_near_date(s, &w->map, no, PF_DUE, w->show.today, buf);
    else
        rec_get(s, no, w->list[0].col[col].field, buf, size);
}

static int role(void *ctx, RecNo no)
{
    const PlWin *w = (const PlWin *)ctx;

    return pl_role(w->book->set, &w->map, no, w->show.today);
}

static void moved(void *ctx)
{
    ((PlWin *)ctx)->due = 1;
}

static void show_details(PlWin *w)
{
    char buf[60], what[16], people[APP_MARKS];
    u16 n = 0;
    int i, right = details_at(w);

    w->due = 0;
    w->pane = (u8)(right ? tui_win_height(w->win) - HEAD : 0);
    if (foot(w))
        tui_win_invalidate(w->win, 0, tui_win_height(w->win) - 1, 0, 1);
    if (w->show.mode == PL_BOARD)       /* the counts */
        tui_win_invalidate(w->win, 0, HEAD, 0, 1);
    w->sign = (char)rec_book_sign(w->book);
    if (tui_win_active() != w->win)
        return;
    for (i = 0; i < PL_VIEWS(w->show.mode); i++)
        n = (u16)(n + rec_view_count(w->view[i]));
    gus_fmt(what, sizeof what, tui_str(STR_PL_COUNT), (unsigned)n,
            (unsigned)rec_count(w->book->set));
    app_marks(w->book->doc, people);
    gus_fmt(buf, sizeof buf, tui_str(STR_REC_FIELDS), what, people,
            app_state(w->book->doc, w->sign));
    tui_status_info(buf);
}

/* Paints some more lines of the details: all of them are more than a slice. */
static void paint_pane(PlWin *w)
{
    int right = details_at(w), h = tui_win_height(w->win) - HEAD;
    int from = h - (int)w->pane;

    if (right == 0 || from < 0) {
        w->pane = 0;
        return;
    }
    tui_win_invalidate(w->win, right, HEAD + from,
                       tui_win_width(w->win) - right,
                       GUS_MIN(PANE, (int)w->pane));
    w->pane = (u8)GUS_MAX((int)w->pane - PANE, 0);
}

/* ================= what is shown ================= */

/* Makes the view of column i, or gives it another order. */
static int set_view(PlWin *w, int i, const RecSort *o)
{
    RecList *l = &w->list[i];
    int rc, early;

    if (w->view[i] != NULL) {
        if (memcmp(rec_view_order(w->view[i]), o, sizeof *o) == 0)
            return GE_OK;
        return rec_view_sort(w->view[i], o);
    }
    /* A large file has yet to be read before it can be sorted. Its tasks are
     * shown meanwhile as they are found. */
    early = rec_view_busy(w->tree);
    if (early)
        w->early = 2;
    rc = rec_view_new(&w->view[i], w->book->set, early ? NULL : o);
    if (rc == GE_OK && early)
        rc = rec_view_sort(w->view[i], o);
    if (rc != GE_OK)
        return rc;
    if (early && !rec_view_busy(w->tree))
        w->early = 0;                   /* the index had it all */
    rec_list_init(l, w->win, w->view[i]);
    l->ctx = w;
    l->doc = w->book->doc;
    l->cell = cell;
    l->role = role;
    l->moved = moved;
    return GE_OK;
}

void pl_hint(const PlWin *w)
{
    static const u16 cmds[] = {
        CMD_PLAN_NEW, CMD_PLAN_EDIT, CMD_PLAN_FIND
    };
    char key[GUS_COUNT(cmds)][12], buf[120];
    u16 i;

    if (tui_win_active() != w->win)
        return;
    for (i = 0; i < GUS_COUNT(cmds); i++)
        tui_key_label(cmds[i], KC_PLAN, key[i], sizeof key[i]);
    if (w->finding || w->show.find[0])
        gus_fmt(buf, sizeof buf, tui_str(STR_PL_HINT_FIND), key[1],
                tui_esc_name());
    else
        gus_fmt(buf, sizeof buf, tui_str(STR_PL_HINT), key[0], key[1], key[2]);
    tui_status_hint(buf);
}

void pl_show(PlWin *w)
{
    RecFilter *f = (RecFilter *)mem_palloc(sizeof *f);
    RecSort o;
    int i, n = PL_VIEWS(w->show.mode), rc = f != NULL ? GE_OK : GE_NOMEM;
    u32 id = w->view[0] != NULL ? pl_list(w)->cur_id : 0;

    w->show.today = pl_today();
    pl_show_sort(&w->show, &w->map, &o);
    if (w->col >= n)
        w->col = 0;
    for (i = n; i < PL_STATES; i++) {
        rec_view_free(w->view[i]);
        w->view[i] = NULL;
    }
    for (i = 0; i < n && rc == GE_OK; i++) {
        rc = set_view(w, i, &o);
        if (rc == GE_OK && !pl_show_filter(&w->show, &w->map, i, f)) {
            tui_status_msg(tui_str(STR_PL_TOO_MUCH));
            w->show.scope = PL_OPEN;
            (void)pl_show_filter(&w->show, &w->map, i, f);
        }
        if (rc == GE_OK)
            rc = rec_view_filter(w->view[i], f);
    }
    mem_pfree(f);
    if (rec_book_did(w->book, rc) != GE_OK && w->view[n - 1] == NULL &&
        n > 1) {
        w->show.mode = PL_LIST;         /* a list needs less memory */
        pl_show(w);
        return;
    }
    pl_seek(w, id);
    pl_layout(w);
    w->due = 1;
    pl_hint(w);
}

/* Only the text to be found has changed: the lists repaint what differs. */
static void refilter(PlWin *w)
{
    RecFilter *f = (RecFilter *)mem_palloc(sizeof *f);
    int i, rc = f != NULL ? GE_OK : GE_NOMEM, ok = 1;

    for (i = 0; i < PL_VIEWS(w->show.mode) && rc == GE_OK && ok; i++) {
        ok = w->view[i] != NULL && pl_show_filter(&w->show, &w->map, i, f);
        if (ok)
            rc = rec_view_filter(w->view[i], f);
    }
    mem_pfree(f);
    if (!ok) {
        pl_show(w);                     /* it knows what to do */
        return;
    }
    (void)rec_book_did(w->book, rc);
    pl_damage_head(w);
    pl_put_cursor(w);
    w->due = 1;
}

void pl_seek(PlWin *w, u32 id)
{
    RecNo no = pl_find(w->book->set, id);
    RecList *l;

    if (no == REC_NONE)
        return;
    if (w->show.mode == PL_BOARD) {
        pl_set_col(w, GUS_MIN(pl_status(w->book->set, &w->map, no), PL_DONE));
    }
    w->early = (u8)(w->early != 0);
    l = pl_list(w);
    l->cur_id = id;
    l->stale = 1;                       /* the list looks for its row */
    l->shown = 0;
    w->due = 1;
}

/* ================= the window ================= */

static void find_mode(PlWin *w, int on)
{
    if (w->finding == on)
        return;
    w->finding = (u8)on;
    pl_hint(w);
    pl_damage_head(w);
    pl_put_cursor(w);
}

/* A key while the text to be found is typed. Returns 0 if it has another
 * use. */
static int find_key(PlWin *w, u16 key)
{
    u16 n = (u16)strlen(w->show.find);

    if (key == SK_BKSP) {
        if (n == 0) {
            find_mode(w, 0);
            return 1;
        }
        tui_tag_back(w->show.find);
    } else if (key >= ' ' && key < 256 && n < sizeof w->show.find - 1) {
        w->show.find[n] = (char)key;
        w->show.find[n + 1] = 0;
    } else {
        return 0;
    }
    refilter(w);
    return 1;
}

/* A letter when no text is being typed. */
static int letter(PlWin *w, u16 key)
{
    static const u16 modes[] = {
        CMD_PLAN_LIST, CMD_PLAN_OUTLINE, CMD_PLAN_BOARD, CMD_PLAN_CHART
    };

    if (key >= '1' && key <= '4')
        (void)pl_command(w, modes[key - '1'], NULL);
    else if (key == ' ')
        (void)pl_command(w, CMD_PLAN_DONE, NULL);
    else if (w->show.mode == PL_CHART && (key == '+' || key == '-'))
        (void)pl_command(w, key == '+' ? CMD_PLAN_ZOOMIN : CMD_PLAN_ZOOMOUT,
                         NULL);
    else if (gus_isalpha(key) || key >= 0xC0) {
        w->finding = 1;
        pl_hint(w);
        w->show.find[0] = 0;
        return find_key(w, key);
    } else
        return 0;
    return 1;
}

/* The mouse: on the names of the views, or in another column. */
static int click(PlWin *w, const TuiEvent *ev)
{
    char buf[20];
    int i, x, n;

    if (ev->mouse != SM_PRESS || ev->button != 1)
        return 0;
    if (ev->y == 0) {
        for (i = 0, x = modes_at(w); i < PL_MODES; i++) {
            pl_line_of(STR_PL_MODES, i, buf, sizeof buf);
            n = (int)strlen(buf) + 1;
            if (ev->x > x && ev->x < x + n)
                return letter(w, (u16)('1' + i));
            x += n;
        }
        return 1;
    }
    if (w->show.mode == PL_BOARD)
        for (i = 0; i < PL_STATES; i++) {
            x = column(w, i, &n);
            if (ev->x < x || ev->x >= x + n || i == (int)w->col)
                continue;
            pl_set_col(w, i);
            w->due = 1;
        }
    return 0;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    PlWin *w = (PlWin *)tui_win_data(win);

    if (w->finding && cmd == CMD_PLAN_EDIT) {
        find_mode(w, 0);                /* Enter ends the typing */
        return GE_OK;
    }
    if (cmd == CMD_EDIT_BOTTOM && !pl_ready(w))
        return GE_OK;                   /* the end is not known yet */
    if (rec_list_command(pl_list(w), cmd) == GE_OK) {
        w->early = (u8)(w->early != 0);     /* the user has gone there */
        find_mode(w, 0);
        return GE_OK;
    }
    return pl_command(w, cmd, arg);
}

static u8 cmd_state(TuiWin *win, u16 cmd)
{
    return pl_state((PlWin *)tui_win_data(win), cmd);
}

static int seek(u32 id);

static int peers(PlWin *w, int what)
{
    const int n = PL_VIEWS(w->show.mode);
    const int mine = rec_peers(w->list, n, n > 1 ? (int)w->col : 0, what);

    if (what == DOC_PRES_LIST && app_peers.d == w->book->doc) {
        pl_layout(w);
        w->due = 1;
    } else if (mine && what == PEERS_GO && app_peers.p->at.n >= 2) {
        (void)seek(app_peers.p->at.at[0]);
    }
    return mine;
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    PlWin *w = (PlWin *)tui_win_data(win);
    int r;

    if (w->view[0] == NULL)
        return 0;                       /* the window is just opening */
    switch (ev->type) {
    case TUI_EV_FOCUS:
        pl_hint(w);
        if (pl_today() != w->show.today)
            pl_show(w);                 /* another day: it is late */
        w->due = 1;
        return 0;
    case TUI_EV_BLUR:
        find_mode(w, 0);
        tui_status_hint("");
        tui_status_info("");
        return 0;
    case TUI_EV_RESIZE:
        pl_layout(w);
        return 0;
    case TUI_EV_KEY:
        if (ev->key == SK_ESC && (w->finding || w->show.find[0])) {
            w->finding = 0;
            w->show.find[0] = 0;
            pl_show(w);
            pl_put_cursor(w);
            return 1;
        }
        if (ev->key == SK_BKSP && w->show.find[0])
            find_mode(w, 1);
        return w->finding && find_key(w, ev->key);
    case TUI_EV_CHAR:
        return w->finding ? find_key(w, ev->key) : letter(w, ev->key);
    case TUI_EV_TAG:
        if (!w->finding)
            w->show.find[0] = 0;        /* as a letter */
        if (tui_tag_add(w->show.find, sizeof w->show.find)) {
            w->finding = 1;
            pl_hint(w);
            refilter(w);
        }
        return 1;
    case TUI_EV_MOUSE:
        if (click(w, ev))
            return 1;
        break;
    case TUI_EV_LINE:
        pl_ln(w, ev->key);
        return 0;
    case TUI_EV_PEERS:
        return peers(w, ev->key);
    }
    r = rec_list_event(pl_list(w), ev);
    if (r != 0)
        w->early = (u8)(w->early != 0);
    if (r == REC_L_OPEN)
        pl_edit(w, rec_list_at(pl_list(w)));
    return r != 0;
}

/* The list has got its order. Who has not moved yet wants to see its top, not
 * the task that came first in the file. */
static void sorted(PlWin *w)
{
    int top = w->early == 2;

    w->early = 0;
    pl_damage_head(w);
    if (top)
        rec_list_go(pl_list(w), 0);
}

static int idle(TuiWin *win)
{
    PlWin *w = (PlWin *)tui_win_data(win);
    RecList *l;
    int i;

    for (i = 0; i < PL_VIEWS(w->show.mode); i++) {
        l = &w->list[i];
        /* A list works for 8 ms at a time. The way round the loop takes half
         * as long again, so it is worth to do more. */
        if (w->view[i] != NULL && l->from >= l->to &&
            rec_view_busy(w->view[i]))
            (void)rec_view_slice(w->view[i], 7);
        if (w->early && !rec_view_busy(w->view[0]))
            sorted(w);
        if (w->view[i] != NULL && rec_list_idle(l)) {
            pl_put_cursor(w);
            return 1;
        }
    }
    /* The details count all tasks and name others: first find them. */
    if (w->tree != NULL && rec_view_busy(w->tree)) {
        (void)rec_view_slice(w->tree, 15);
        return 1;
    }
    if (!w->due && w->sign != rec_book_sign(w->book))
        w->due = 1;                 /* the file is written */
    if (w->due) {
        if (scr_caps()->baud && !tui_quiet())
            return 0;
        pl_put_cursor(w);
        show_details(w);
        return 1;
    }
    if (w->pane) {
        paint_pane(w);
        return 1;
    }
    return w->job != NULL && pl_sched_idle(w);
}

static int can_close(TuiWin *win)
{
    return rec_book_ask(((PlWin *)tui_win_data(win))->book);
}

static void drop(PlWin *w)
{
    int i;

    pl_sched_free(w->job);
    for (i = 0; i < PL_STATES; i++)
        rec_view_free(w->view[i]);
    rec_view_free(w->tree);
    if (w->book->uses == 1)
        pl_watch_close(w->book);
    rec_book_release(w->book);
    mem_pfree(w);
}

static void destroy(TuiWin *win)
{
    PlWin *w = (PlWin *)tui_win_data(win), **p;

    for (p = &pl_wins; *p != NULL && *p != w; p = &(*p)->next)
        ;
    if (*p != NULL)
        *p = w->next;
    drop(w);
}

static const TuiWinClass plan_class = {
    "plan", KC_PLAN, MENU_PLAN, paint, event, command, cmd_state, can_close,
    destroy, idle
};

int pl_new_window(RecBook *b, const PlShow *show)
{
    PlWin *w = (PlWin *)mem_pcalloc(sizeof *w);
    int rc = w != NULL ? GE_OK : GE_NOMEM;

    if (rc == GE_OK) {
        w->book = b;
        pl_map(&w->map, b->set);
        if (show != NULL)
            w->show = *show;
        w->scale.unit = 1;
        w->scale.from = gus_date_week(pl_today(), 1) - 7;
        rc = rec_view_new(&w->tree, b->set, NULL);
        if (rc == GE_OK)
            w->win = tui_win_open(&plan_class,
                                  os_path_base(doc_path(b->doc)), 0, 0, 0, 0,
                                  TW_DOC | TW_ZOOMED, w);
        if (rc == GE_OK && w->win == NULL)
            rc = GE_NOMEM;
        if (rc == GE_OK)
            rec_book_caption(b, w->win);
    }
    if (rc != GE_OK) {
        (void)rec_book_did(b, rc);
        if (w != NULL)
            drop(w);
        else
            rec_book_release(b);
        return rc;
    }
    w->next = pl_wins;
    pl_wins = w;
    pl_show(w);
    rec_list_begin(&w->list[0]);
    pl_hint(w);
    return GE_OK;
}

int pl_open(const char *path)
{
    char own[GUS_PATH_MAX], schema[REC_NAME_MAX];
    const GusModule *m;
    RecBook *b;
    PlWin *w;
    OsStat st;
    int rc, own_new = 0;

    if (path == NULL) {
        rc = pl_own_path(own, sizeof own);
        if (rc != GE_OK) {
            tui_error(tui_str(STR_PL_FILE), rc);
            return rc;
        }
        path = own;
        own_new = os_stat(path, &st) == GE_NOTFOUND;
    }
    b = rec_book_find(path);
    for (w = pl_wins; b != NULL && w != NULL; w = w->next)
        if (w->book == b) {
            tui_win_activate(w->win);
            return GE_OK;
        }
    /* The other personal tools have files of the same kind. */
    if (rec_file_schema(path, schema, sizeof schema) == GE_OK &&
        strcmp(schema, "plan") != 0) {
        m = app_module(schema);
        if (m == NULL || m == &plan_module) {
            tui_error(os_path_base(path), GE_UNSUPPORTED);
            return GE_UNSUPPORTED;
        }
        return app_open_in(m, path);
    }
    rc = rec_book_open(&b, &pl_type, path, 1);
    if (rc == GE_OK) {
        /* Reminders and other tools can find it from now on. */
        if (own_new && !doc_read_only(b->doc))
            (void)rec_book_did(b, doc_save(b->doc));
        pl_watch_open(b);
        rc = pl_new_window(b, NULL);
    }
    return rc;
}

/* Highlights a task in the active window of Plan. */
static int seek(u32 id)
{
    PlWin *w;
    RecNo no;

    w = tui_win_active() != NULL &&
        tui_win_class(tui_win_active()) == &plan_class
        ? (PlWin *)tui_win_data(tui_win_active()) : NULL;
    if (w == NULL || id == 0)
        return GE_OK;
    if (!pl_ready(w))
        return GE_CANCEL;
    no = pl_find(w->book->set, id);
    if (no == REC_NONE)
        return GE_NOTFOUND;
    /* What hides it goes. */
    w->show.find[0] = w->show.list[0] = w->show.tag[0] = 0;
    w->finding = 0;
    w->show.scope = (u8)(pl_status(w->book->set, &w->map, no) == PL_DONE
                         ? PL_ALL : PL_OPEN);
    pl_show(w);
    pl_seek(w, id);
    return GE_OK;
}

int plan_show(u32 id)
{
    int rc = app_module_use(&plan_module);

    if (rc == GE_OK)
        rc = pl_open(NULL);
    return rc == GE_OK ? seek(id) : rc;
}

/* AppGoFn: the position in a link is the id of a task. */
static int go(const char *pos)
{
    i32 id;

    return gus_atoi(pos, &id) > 0 && id > 0 ? seek((u32)id) : GE_RANGE;
}

/* ================= the module ================= */

static int global(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    if (cmd == CMD_PLAN_OPEN)
        return arg != NULL && arg->num > 0 ? plan_show((u32)arg->num)
            : app_new("plan");
    if (cmd == CMD_PLAN_CAPTURE) {
        (void)pl_capture(arg != NULL ? arg->str : NULL);
        return GE_OK;
    }
    return GE_UNSUPPORTED;
}

static u8 global_state(void *ctx, u16 cmd)
{
    (void)ctx;
    return cmd == CMD_PLAN_OPEN || cmd == CMD_PLAN_CAPTURE ? TUI_CS_ENABLED
        : TUI_CS_UNKNOWN;
}

static int init(void)
{
    int rc;

    pl_wins = NULL;
    doc_type_add(&pl_type);
    app_go_set("plan", go);
    /* Cards has the same work done for its books. Doing it twice would only
     * take places in the tables of the kit. */
    rc = app_module("cards") != NULL ? app_module_use(app_module("cards"))
        : rec_books_init();
    if (rc == GE_OK)
        rc = tui_cmd_handler(global, global_state, NULL);
    if (rc == GE_OK)
        rc = pl_watch_init();
    return rc;
}

static int describe(const char *path, char *buf, u16 size)
{
    const GusModule *m = app_module("cards");

    return m != NULL ? m->describe(path, buf, size) : GE_UNSUPPORTED;
}

const GusModule plan_module = {
    "plan", "Plan", "grf", init, pl_open, pl_batch, describe
};
