/* t_tui_win.c -- windows: z-order, clipping, damage, placement, scrolling,
 * the move and size modes, the mouse. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "scr_golden.h"

/* Character on the virtual screen. */
static int at(int x, int y)
{
    return scr_cell(x, y)->ch;
}

static void reset_counts(void)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(panes); i++)
        panes[i].paints = panes[i].rows = 0;
}

/* ---- opening, closing, order ---- */

static void test_order(void)
{
    TuiWin *a, *b, *c, *p;
    char title[TW_CAPTION_MAX + 20];

    CHECK(tk_open_mem(80, 25));
    CHECK(tui_win_first() == NULL && tui_win_active() == NULL);
    a = tk_pane(0, 0, 1, 40, 12, TW_DOC);
    CHECK(tui_win_active() == a);
    CHECK_EQ(panes[0].focus, 1);
    b = tk_pane(1, 10, 5, 40, 12, TW_DOC);
    CHECK(tui_win_active() == b && panes[0].blur == 1);
    p = tk_pane(2, 20, 8, 20, 5, TW_POPUP | TW_FRAME);
    c = tk_pane(3, 30, 3, 40, 12, TW_DOC);
    CHECK(tui_win_active() == c);
    /* The popup stays above a window opened later, and out of the list. */
    CHECK(tui_wins == p && tui_win_first() == c);
    CHECK(tui_win_next(c) == b && tui_win_next(b) == a);
    CHECK(tui_win_next(a) == NULL);
    CHECK_EQ(tui_win_count(), 3);
    CHECK(tui_win_data(b) == &panes[1] && tui_win_class(b) == &pane_class);
    CHECK_EQ(tui_win_width(a), 38);
    CHECK_EQ(tui_win_height(a), 10);
    CHECK(tk_consistent());
    CHECK_EQ(at(25, 10), 'c');
    CHECK_EQ(at(31, 4), '0');
    CHECK_EQ(at(33, 4), 'd');
    CHECK_EQ(at(12, 7), 'b');
    CHECK_EQ(at(5, 7), 'a');

    tui_win_activate(a);
    CHECK(tui_win_first() == a && tui_win_next(a) == c);
    CHECK(panes[0].focus == 2 && panes[3].blur == 1);
    CHECK(tk_consistent());
    CHECK_EQ(at(12, 7), 'a');

    memset(title, 'T', sizeof title - 1);
    title[sizeof title - 1] = 0;
    tui_win_set_title(a, title);
    CHECK_EQ((int)strlen(tui_win_title(a)), TW_CAPTION_MAX - 1);
    CHECK(tk_consistent());

    panes[0].refuse = 1;
    CHECK_EQ(tui_win_close(a), 0);
    CHECK_EQ(tui_win_count(), 3);
    panes[0].refuse = 0;
    CHECK_EQ(tui_win_close(a), 1);
    CHECK_EQ(panes[0].destroyed, 1);
    CHECK(tui_win_active() == p);       /* the topmost one */
    CHECK_EQ(panes[2].focus, 2);
    CHECK(tk_consistent());
    tui_win_close(p);
    CHECK(tui_win_active() == c);
    CHECK(tk_consistent());
    tk_close();
    CHECK(panes[1].destroyed == 1 && panes[3].destroyed == 1);
}

static void test_many(void)
{
    int i;

    CHECK(tk_open_mem(80, 25));
    for (i = 0; i < TW_MAX; i++)
        CHECK(tk_pane(i % 12, 0, 0, 0, 0, TW_DOC) != NULL);
    CHECK(tk_pane(0, 0, 0, 0, 0, TW_DOC) == NULL);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- painting only what is needed ---- */

static void test_damage(void)
{
    TuiWin *a, *b;
    int x, y;
    u32 puts;

    CHECK(tk_open_mem(80, 25));
    a = tk_pane(0, 0, 1, 60, 15, TW_DOC);
    b = tk_pane(1, 20, 6, 60, 15, TW_DOC);
    tui_update();

    /* One row of the active window: one call, one row, one span sent. */
    reset_counts();
    tui_win_invalidate(b, 0, 3, 0, 1);
    panes[1].fill = 'B';
    puts = scr_mem_puts();
    tui_update();
    CHECK(panes[1].paints == 1 && panes[1].rows == 1);
    CHECK_EQ(panes[0].paints, 0);
    CHECK_EQ(scr_mem_puts() - puts, 1);
    CHECK_EQ(at(25, 10), 'B');
    CHECK_EQ(at(25, 11), 'b');
    /* The same mark twice, and one next to it, are painted at once. */
    tui_win_invalidate(b, 0, 3, 0, 1);
    tui_win_invalidate(b, 5, 3, 2, 1);
    tui_win_invalidate(b, 0, 4, 0, 1);
    tui_update();
    CHECK(panes[1].paints == 2 && panes[1].rows == 3);
    /* The painter is told the columns, too. */
    tui_win_invalidate(b, 5, 3, 2, 1);
    tui_update();
    CHECK(panes[1].x0 == 5 && panes[1].x1 == 7);
    tui_win_invalidate(b, 0, 3, 0, 1);
    tui_update();
    CHECK(panes[1].x0 == 0 && panes[1].x1 == tui_win_width(b));

    /* The lower window does not touch the upper one, nor the frame. */
    tui_win_invalidate(b, 0, 0, 0, 0);
    tui_update();
    reset_counts();
    panes[0].fill = 'A';
    tui_win_invalidate(a, 0, 0, 0, 0);
    tui_update();
    CHECK(panes[0].paints > 0 && panes[1].paints == 0);
    for (y = 2; y < 15; y++)
        for (x = 2; x < 59; x++)
            if (y != 6 && (x < 20 || y < 6) != (at(x, y) == 'A'))
                CHECK_EQ(at(x, y), -1);
    CHECK_EQ(at(0, 5), SG_VLINE);
    CHECK(tk_consistent());
    /* What is hidden altogether is not painted at all. */
    reset_counts();
    tui_win_invalidate(a, 19, 5, 10, 3);
    tui_update();
    CHECK_EQ(panes[0].paints, 0);

    /* Raising a window paints only what was hidden. */
    reset_counts();
    tui_win_activate(a);
    tui_update();
    CHECK(panes[0].paints >= 1 && panes[0].rows == 9);
    CHECK_EQ(panes[1].paints, 0);
    CHECK(tk_consistent());

    /* The drawing calls do nothing outside paint(). */
    tw_puts(a, 0, 0, "outside", 0);
    tw_dirty_rows(a, &x, &y);
    CHECK(x == 0 && y == 0);
    tw_dirty_cols(a, &x, &y);
    CHECK(x == 0 && y == 0);
    CHECK(tk_consistent());
    tk_close();
}

/* Random operations; the screen must always be what a repaint gives. */
static u16 rnd(u16 n)
{
    static u32 seed = 1234;

    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16) % n);
}

static void random_op(void)
{
    static const u16 cmds[] = {
        CMD_WINDOW_NEXT, CMD_WINDOW_PREV, CMD_WINDOW_ZOOM, CMD_WINDOW_TILE,
        CMD_WINDOW_CASCADE
    };
    static u8 used[12];
    TuiWin *w = tui_wins;
    int i, x = (int)rnd(90) - 10, y = (int)rnd(25);

    for (i = (int)rnd(8); i > 0 && w != NULL; i--)
        w = w->next;
    switch (rnd(9)) {
    case 0:
    case 1:
        for (i = 0; i < 12 && used[i] && !panes[i].destroyed; i++)
            ;
        if (i < 12) {
            used[i] = 1;
            tk_pane(i, x, y, 8 + (int)rnd(60), 3 + (int)rnd(15),
                    (u16)(rnd(4) ? TW_DOC | TW_HSCROLL :
                          TW_POPUP | (rnd(2) ? TW_FRAME : 0)));
        }
        break;
    case 2:
        if (w != NULL && rnd(2))
            tui_win_close(w);
        break;
    case 3:
        if (w != NULL)
            tui_win_place(w, x, y, w->w + (int)rnd(3) - 1, w->h);
        break;
    case 4:
        if (w != NULL)
            tui_win_activate(w);
        break;
    case 5:
        if (w != NULL)
            tui_win_vscroll(w, rnd(1000), 1000);
        break;
    case 6:
        tui_cmd(cmds[rnd(GUS_COUNT(cmds))], NULL);
        break;
    default:
        if (w != NULL) {
            ((Pane *)tui_win_data(w))->fill ^= 0x20;
            tui_win_invalidate(w, 0, 0, 0, 0);
        }
        break;
    }
}

static void random_run(int steps)
{
    int i, k, ok = 1;

    for (i = 0; i < steps && ok; i++) {
        for (k = (int)rnd(4); k >= 0; k--)
            random_op();
        ok = tk_consistent();
        CHECK(ok);
        if (tui_wins == NULL)
            continue;
    }
    while (tui_wins != NULL)
        tui_win_close(tui_wins);
}

static void test_random(void)
{
#ifdef GUS_HOST
    int steps = 3000;
#else
    int steps = 8;
#endif
    u16 i;

    for (i = 0; i < 12; i++)
        panes[i].destroyed = 1;
    CHECK(tk_open_mem(80, 25));
    random_run(steps);
    tk_close();
    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    random_run(steps);
    tk_close();
}

/* ---- arranging ---- */

static void check_rect(const TuiWin *w, int x, int y, int ww, int h)
{
    CHECK_EQ(w->x, x);
    CHECK_EQ(w->y, y);
    CHECK_EQ(w->w, ww);
    CHECK_EQ(w->h, h);
}

static void test_arrange(void)
{
    TuiWin *a, *b, *c, *d;

    CHECK(tk_open_mem(80, 25));
    a = tk_pane(0, 0, 0, 0, 0, TW_DOC);     /* placed by the kit */
    check_rect(a, 0, 1, 80, 23);
    b = tk_pane(1, 0, 0, 0, 0, TW_DOC);
    check_rect(b, 2, 2, 78, 22);

    tk_type(SK_CTRL | SK_F10);              /* zoom */
    CHECK(b->flags & TW_ZOOMED);
    check_rect(b, 0, 1, 80, 23);
    CHECK_EQ(panes[1].sizes, 1);
    CHECK_EQ(tui_win_width(b), 79);         /* only a scroll bar */
    CHECK_EQ(tui_win_height(b), 22);
    CHECK(tui_cmd_state(CMD_WINDOW_ZOOM) & TUI_CS_CHECKED);
    CHECK(tk_consistent());
    c = tk_pane(2, 0, 0, 0, 0, TW_DOC);     /* also zoomed */
    CHECK(c->flags & TW_ZOOMED);
    tk_type(SK_CTRL | SK_F10);
    check_rect(c, 4, 3, 76, 21);
    CHECK_EQ(tui_win_width(c), 74);
    CHECK(tk_consistent());

    CHECK_EQ(tui_cmd(CMD_WINDOW_TILE, NULL), GE_OK);
    check_rect(c, 0, 1, 80, 7);
    check_rect(b, 0, 8, 80, 8);
    check_rect(a, 0, 16, 80, 8);
    CHECK(tk_consistent());
    CHECK_EQ(at(5, 4), 'c');
    CHECK_EQ(at(5, 11), 'b');
    CHECK_EQ(at(5, 19), 'a');
    d = tk_pane(3, 5, 5, 30, 10, TW_DOC);
    CHECK_EQ(tui_cmd(CMD_WINDOW_TILE, NULL), GE_OK);
    check_rect(d, 0, 1, 40, 11);
    check_rect(a, 40, 12, 40, 12);
    CHECK(tk_consistent());

    CHECK_EQ(tui_cmd(CMD_WINDOW_CASCADE, NULL), GE_OK);
    check_rect(a, 0, 1, 74, 20);
    check_rect(d, 6, 4, 74, 20);
    CHECK(tk_consistent());

    /* Next goes round all windows, previous goes back. */
    CHECK(tui_win_active() == d);
    tk_type(SK_CTRL | (SK_F1 + 5));
    CHECK(tui_win_active() == c);
    tk_type(SK_CTRL | (SK_F1 + 5));
    CHECK(tui_win_active() == b);
    tk_type(SK_CTRL | (SK_F1 + 5));
    CHECK(tui_win_active() == a);
    CHECK(tk_consistent());
    tk_type(SK_SHIFT | SK_CTRL | (SK_F1 + 5));
    CHECK(tui_win_active() == b);
    tk_type(SK_CTRL | (SK_F1 + 3));         /* close */
    CHECK_EQ(panes[1].destroyed, 1);
    CHECK_EQ(tui_win_count(), 3);
    CHECK(tk_consistent());
    tk_close();
}

static void test_move(void)
{
    static const Step move[] = {
        { SK_CTRL | (SK_F1 + 6), 0, 0 }, { SK_LEFT, 0, 0 },
        { SK_LEFT, 0, 0 }, { SK_DOWN, 0, 0 }, { 'x', 0, 0 },
        { SK_ENTER, 0, 0 }
    };
    static const Step size[] = {
        { SK_CTRL | (SK_F1 + 7), 0, 0 }, { SK_RIGHT, 0, 0 },
        { SK_UP, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step undo[] = {
        { SK_CTRL | (SK_F1 + 6), 0, 0 }, { SK_UP, 0, 0 }, { SK_UP, 0, 0 },
        { SK_RIGHT, 0, 0 }, { SK_ESC, 0, 0 }, { 'y', 0, 0 }
    };
    TuiWin *w;
    int i;

    CHECK(tk_open_mem(80, 25));
    tk_pane(1, 0, 1, 80, 20, TW_DOC);
    w = tk_pane(0, 10, 5, 30, 10, TW_DOC);
    RUN(move);
    check_rect(w, 8, 6, 30, 10);
    CHECK(panes[0].chars == 0 && panes[0].sizes == 0);
    CHECK(tk_consistent());
    RUN(size);
    check_rect(w, 8, 6, 31, 9);
    CHECK_EQ(panes[0].sizes, 2);
    CHECK(tk_consistent());
    RUN(undo);
    check_rect(w, 8, 6, 31, 9);
    CHECK_EQ(panes[0].chars, 1);
    CHECK(tk_consistent());

    /* The title stays within reach. */
    tk_step = NULL;
    for (i = 0; i < 40; i++)
        tk_key(SK_LEFT);
    for (i = 0; i < 40; i++)
        tk_key(SK_UP);
    tk_key(SK_ENTER);
    tui_cmd(CMD_WINDOW_MOVE, NULL);
    check_rect(w, 8 - 31, 1, 31, 9);
    CHECK(tk_consistent());
    tk_close();
}

/* A window that fills the screen, as most do: the commands of the Window menu
 * work all the same, and say on the last line what to do (OWN-16). */
static TuiWin *big;

static const ScrCell *vt_cell(int x, int y)
{
    return vterm_cell(&tt_vt, x, y);
}

static void gold_move(void)
{
    CHECK(tk_shows(23, "Arrows Move  Enter OK  Esc Cancel"));
    golden_check("tuimove_vt100", vt_cell, 80, 24, tt_vt.cx, tt_vt.cy,
                 tt_vt.cursor_on);
}

static void see_size(void)
{
    CHECK(tk_shows(23, "Arrows Size  Enter OK  Esc Cancel"));
    CHECK(!(big->flags & TW_ZOOMED));
}

static void test_move_zoomed(void)
{
    /* Window, Move; Window, Size: by their letters. */
    static const Step move[] = {
        { 0, "\033w", 0 }, { 0, "m", 0 }, { 0, "\033[D", 0 },
        { 0, "\033[D", 0 }, { 0, "\033[B", 0 }, { 0, 0, gold_move },
        { 0, "\r", 0 }
    };
    static const Step size[] = {
        { 0, "\033w", 0 }, { 0, "s", 0 }, { 0, "\033[D", 0 },
        { 0, 0, see_size }, { 0, "\033", 0 }
    };

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    tk_pane(1, 0, 1, 80, 22, TW_DOC);
    big = tk_pane(0, 10, 5, 40, 10, TW_DOC | TW_ZOOMED);
    check_rect(big, 0, 1, 80, 22);
    CHECK(tui_cmd_state(CMD_WINDOW_MOVE) & TUI_CS_ENABLED);
    RUN(size);                              /* Esc puts all back */
    check_rect(big, 0, 1, 80, 22);
    CHECK(big->flags & TW_ZOOMED);
    CHECK(tk_consistent());
    RUN(move);
    check_rect(big, 8, 6, 40, 10);
    CHECK(!(big->flags & TW_ZOOMED));
    CHECK(tk_consistent());
    tk_close();
}

/* ---- scrolling ---- */

static void test_scroll(void)
{
    TuiWin *w, *pop;
    u32 bytes;

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    w = tk_pane(0, 0, 1, 80, 22, TW_DOC);
    tui_win_vscroll(w, 0, 100);
    CHECK(tk_consistent());

    reset_counts();
    bytes = tt_vt.bytes;
    panes[0].fill = 'Z';
    tui_win_scroll(w, 2, 20, 1);
    tui_update();
    CHECK_EQ(panes[0].rows, 1);             /* the row exposed */
    CHECK(tt_vt.bytes - bytes < 160);
    CHECK_EQ(at(5, 21), 'Z');
    CHECK_EQ(at(5, 20), 'a');
    CHECK_EQ(at(1, 20), '9');               /* row 19 has come up */
    CHECK_EQ(at(0, 21), SG_VLINE);
    CHECK_EQ(at(79, 2), SG_UP);
    CHECK_EQ(at(79, 21), SG_DOWN);
    CHECK(vterm_matches_screen(&tt_vt));

    /* A row marked before the scroll is painted at its new place. */
    reset_counts();
    tui_win_invalidate(w, 0, 10, 0, 1);
    tui_win_scroll(w, 0, 20, -2);
    tui_update();
    CHECK(panes[0].rows <= 2 + 3);
    CHECK_EQ(at(5, 2 + 12), 'Z');
    CHECK_EQ(at(5, 2), 'Z');
    CHECK_EQ(at(5, 4), 'a');
    CHECK(vterm_matches_screen(&tt_vt));
    tui_win_invalidate(w, 0, 0, 0, 0);

    /* Under another window all rows are painted. */
    pop = tk_pane(1, 30, 5, 20, 6, TW_POPUP | TW_FRAME);
    tui_update();
    reset_counts();
    tui_win_scroll(w, 0, 20, 1);
    tui_update();
    CHECK(panes[0].rows >= 20 && panes[1].paints == 0);
    CHECK(tk_consistent());
    tui_win_close(pop);
    tui_win_place(w, 0, 1, 79, 22);         /* not the whole width */
    tui_update();
    reset_counts();
    tui_win_scroll(w, 0, 20, 1);
    tui_update();
    CHECK_EQ(panes[0].rows, 1);             /* the rest is moved all the same */
    CHECK(at(5, 21) == 'Z' && at(1, 20) == '9' && at(78, 2) == SG_UP);
    CHECK(vterm_matches_screen(&tt_vt));
    tk_close();
}

/* ---- scroll bars, cursor ---- */

static void test_bars(void)
{
    TuiWin *w;
    int x, y, shape;

    CHECK(tk_open_mem(80, 25));
    w = tk_pane(0, 10, 5, 30, 12, TW_DOC | TW_HSCROLL);
    tui_update();
    CHECK(at(39, 6) == SG_UP && at(39, 15) == SG_DOWN);
    CHECK_EQ(at(39, 7), SG_SHADE);          /* no thumb yet */
    CHECK(at(11, 16) == SG_LEFT && at(38, 16) == SG_RIGHT);
    tui_win_vscroll(w, 0, 100);
    tui_win_hscroll(w, 100000UL, 200000UL);
    tui_update();
    CHECK_EQ(at(39, 7), SG_BLOCK);
    CHECK_EQ(at(12 + 12, 16), SG_BLOCK);
    reset_counts();
    tui_win_vscroll(w, 100, 100);
    tui_update();
    CHECK_EQ(at(39, 7), SG_SHADE);
    CHECK_EQ(at(39, 14), SG_BLOCK);
    CHECK_EQ(panes[0].paints, 0);

    tui_win_cursor(w, 3, 2, 1);
    tui_update();
    scr_mem_cursor(&x, &y, &shape);
    CHECK(x == 14 && y == 8 && shape == 1);
    tui_win_cursor(w, 30, 2, 1);            /* outside: not shown */
    tui_update();
    scr_mem_cursor(&x, &y, &shape);
    CHECK_EQ(shape, 0);
    tui_win_cursor(w, 3, 2, 1);
    tk_pane(1, 0, 0, 30, 10, TW_POPUP);
    tui_win_activate(w);
    tui_update();                           /* under the popup */
    scr_mem_cursor(&x, &y, &shape);
    CHECK_EQ(shape, 0);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- the screen changes its size ---- */

static void test_resize(void)
{
    TuiWin *a, *b, *z;

    CHECK(tk_open_mem(80, 25));
    a = tk_pane(0, 40, 10, 40, 14, TW_DOC);
    b = tk_pane(1, 2, 2, 20, 5, TW_DOC);
    z = tk_pane(2, 5, 5, 30, 10, TW_DOC | TW_ZOOMED);
    tui_update();
    tk_resize(60, 20);
    tk_drain();
    CHECK(scr_cols() == 60 && scr_rows() == 20);
    check_rect(z, 0, 1, 60, 18);
    check_rect(a, 20, 5, 40, 14);
    check_rect(b, 2, 2, 20, 5);
    CHECK(panes[2].sizes == 1 && panes[0].sizes == 0);
    CHECK(tk_consistent());
    tk_resize(30, 8);
    tk_drain();
    check_rect(a, 0, 1, 30, 6);
    CHECK_EQ(panes[0].sizes, 1);
    CHECK(tk_consistent());
    tk_resize(100, 40);
    tk_drain();
    check_rect(z, 0, 1, 100, 38);
    tui_cmd(CMD_WINDOW_ZOOM, NULL);
    check_rect(z, 5, 5, 30, 10);
    CHECK(tk_consistent());
    tk_resize(5, 2);                        /* no room for anything */
    tk_drain();
    CHECK(tk_consistent());
    tk_close();
}

/* ---- the mouse ---- */

static void test_mouse(void)
{
    TuiWin *a, *b;

    CHECK(tk_open_mem(80, 25));
    a = tk_pane(0, 0, 1, 40, 12, TW_DOC);
    b = tk_pane(1, 20, 5, 40, 12, TW_DOC);
    tui_win_vscroll(a, 50, 100);
    tui_update();
    tk_mouse(SM_PRESS, 1, 5, 4);            /* activates and arrives */
    tk_drain();
    CHECK(tui_win_active() == a);
    CHECK(panes[0].mice == 1 && panes[0].mx == 4 && panes[0].my == 2);
    tk_mouse(SM_MOVE, 1, 50, 20);           /* may leave the window */
    tk_drain();
    CHECK(panes[0].mx == 49 && panes[0].my == 18);

    tk_mouse(SM_PRESS, 1, 39, 2);           /* arrow up */
    tk_drain();
    CHECK_EQ(panes[0].last, SK_UP);
    tk_mouse(SM_PRESS, 1, 39, 11);
    tk_drain();
    CHECK_EQ(panes[0].last, SK_DOWN);
    tk_mouse(SM_PRESS, 1, 39, 3);
    tk_drain();
    CHECK_EQ(panes[0].last, SK_PGUP);
    tk_mouse(SM_PRESS, 1, 39, 10);
    tk_drain();
    CHECK_EQ(panes[0].last, SK_PGDN);
    panes[0].keys = 0;
    tk_mouse(SM_WHEEL_UP, 0, 5, 5);
    tk_drain();
    CHECK(panes[0].keys == 3 && panes[0].last == SK_UP);

    /* Dragging the title, then the corner. */
    tk_mouse(SM_PRESS, 1, 10, 1);
    tk_mouse(SM_MOVE, 1, 15, 3);
    tk_mouse(SM_MOVE, 1, 16, 4);
    tk_mouse(SM_RELEASE, 1, 16, 4);
    tk_drain();
    check_rect(a, 6, 4, 40, 12);
    tk_mouse(SM_PRESS, 1, 45, 15);
    tk_mouse(SM_MOVE, 1, 40, 13);
    tk_mouse(SM_RELEASE, 1, 40, 13);
    tk_drain();
    check_rect(a, 6, 4, 35, 10);
    CHECK(tui_modal() == NULL);
    CHECK(tk_consistent());
    tk_mouse(SM_PRESS, 1, 6 + 35 - 3, 4);   /* the zoom mark */
    tk_drain();
    CHECK(a->flags & TW_ZOOMED);
    CHECK(tk_consistent());
    tk_mouse(SM_PRESS, 1, 77, 1);
    tk_drain();
    CHECK(!(a->flags & TW_ZOOMED));
    CHECK(tui_win_next(a) == b);
    tk_close();
}

/* A view that scrolls by itself gets no keys from the wheel and the scroll bar,
 * and the bar of a window that fills the screen has both its arrows (UX2-141,
 * UX2-142). */
static void test_wheel(void)
{
    TuiWin *a;

    CHECK(tk_open_mem(80, 25));
    a = tk_pane(0, 0, 1, 40, 12, TW_DOC);
    panes[0].eat = TUI_EV_SCROLL;
    tui_win_vscroll(a, 50, 100);
    tui_update();
    tk_mouse(SM_WHEEL_DOWN, 0, 5, 5);
    tk_drain();
    CHECK(panes[0].lines == 3 && panes[0].mx == 4 && panes[0].my == 3);
    tk_mouse(SM_WHEEL_UP, 0, 5, 5);
    tk_drain();
    CHECK_EQ(panes[0].lines, 0);
    tk_mouse(SM_PRESS, 1, 39, 2);
    tk_drain();
    CHECK_EQ(panes[0].lines, -1);
    tk_mouse(SM_PRESS, 1, 39, 10);
    tk_drain();
    CHECK_EQ(panes[0].lines, -1 + 9);
    CHECK(panes[0].keys == 0 && panes[0].mice == 0);
    panes[0].lines = 0;
    tui_cmd(CMD_WINDOW_ZOOM, NULL);
    tk_drain();
    CHECK(a->flags & TW_ZOOMED);
    tk_mouse(SM_PRESS, 1, 79, a->client.y1 - 1);
    tk_drain();
    CHECK_EQ(panes[0].lines, 1);
    panes[0].eat = 0;
    tk_mouse(SM_PRESS, 1, 79, a->client.y1 - 1);
    tk_drain();
    CHECK(panes[0].keys == 1 && panes[0].last == SK_DOWN);
    CHECK(tui_modal() == NULL);
    tk_close();
}

static u32 press_at;

static u32 press_clock(void)
{
    return press_at;
}

static int twice(u32 later, int x, int y)
{
    press_at += later;
    tk_mouse(SM_PRESS, 1, x, y);
    tk_mouse(SM_RELEASE, 1, x, y);
    tk_drain();
    return tui_twice;
}

static void test_twice(void)
{
    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 40, 12, TW_DOC);
    tui_press_clock = press_clock;
    press_at = 100000;
    CHECK_EQ(twice(0, 5, 5), 0);
    CHECK_EQ(twice(100, 6, 5), 2);      /* a hand is not that steady */
    CHECK_EQ(twice(100, 6, 5), 0);      /* the third begins anew */
    CHECK_EQ(twice(100, 20, 5), 1);     /* enough for a line of a list */
    CHECK_EQ(twice(5000, 20, 5), 0);
    CHECK_EQ(twice(100, 20, 6), 0);
    tui_press_clock = os_ticks;
    tk_close();
}

/* ---- what the titles say (UX-066, OWN-10) ---- */

static const char *fit(const TuiWin *w, int max)
{
    static char buf[TW_CAPTION_MAX];

    tui_title_fit(w, max, buf);
    CHECK((int)strlen(buf) <= max);
    return buf;
}

static void test_caption(void)
{
    static const char garden[] =
        "The Garden in Its First Year, with a Long Title and a Second Part";
    static const int doc = 0, other = 0;
    char name[200];
    TuiWin *a, *b, *c, *d;
    int i;

    CHECK(tk_open_mem(80, 25));
    a = tk_pane(0, 0, 1, 80, 20, TW_DOC);
    tui_win_caption(a, &doc, "garden.gw", 0, garden);
    CHECK_STR(tui_win_title(a), "garden.gw - The Garden in Its First Year, "
              "with a Long Title and a Second Part");
    tui_update();
    CHECK(tk_shows(1, " garden.gw - The Garden in Its First Year, with a Long "
                   "Title and a Secon> "));
    /* One more window: both have a number, in front of what may be cut. */
    b = tk_pane(1, 0, 3, 40, 10, TW_DOC);
    tui_win_caption(b, &doc, "garden.gw", 0, garden);
    CHECK(strncmp(tui_win_title(a), "garden.gw:1 - The", 17) == 0);
    CHECK(strncmp(tui_win_title(b), "garden.gw:2 - The", 17) == 0);
    tui_update();
    CHECK(tk_shows(3, " garden.gw:2 - The Garden in Its> "));
    CHECK(tk_consistent());
    /* Windows of others are not counted. */
    c = tk_pane(2, 0, 5, 40, 10, TW_DOC);
    tui_win_caption(c, &other, "garden.gw", 1, "GARDEN.GW");
    CHECK_STR(tui_win_title(c), "garden.gw (read only)");
    /* A new name, or that it may not be written, goes to all of them. */
    tui_win_caption(a, &doc, "a.gw", 1, "");
    CHECK_STR(tui_win_title(a), "a.gw:1 (read only)");
    CHECK_STR(tui_win_title(b), "a.gw:2 (read only)");
    /* A number stays until its window is closed, and is given again. */
    d = tk_pane(3, 0, 7, 40, 10, TW_DOC);
    tui_win_caption(d, &doc, "a.gw", 0, NULL);
    CHECK_STR(tui_win_title(d), "a.gw:3");
    tui_win_close(a);
    CHECK_STR(tui_win_title(b), "a.gw:2");
    CHECK_STR(tui_win_title(d), "a.gw:3");
    tui_win_close(d);
    CHECK_STR(tui_win_title(b), "a.gw");
    tui_update();
    CHECK(tk_consistent());
    d = tk_pane(3, 0, 7, 40, 10, TW_DOC);
    tui_win_caption(d, &doc, "a.gw", 0, NULL);
    CHECK_STR(tui_win_title(d), "a.gw:1");
    CHECK_STR(tui_win_title(b), "a.gw:2");

    /* What is cut first. */
    tui_win_caption(b, &doc, "averylongname.gw", 1, "Title");
    CHECK_STR(tui_win_title(b), "averylongname.gw:2 (read only) - Title");
    CHECK_STR(fit(b, 80), "averylongname.gw:2 (read only) - Title");
    CHECK_STR(fit(b, 38), "averylongname.gw:2 (read only) - Title");
    CHECK_STR(fit(b, 37), "averylongname.gw:2 (read only) - Tit>");
    CHECK_STR(fit(b, 31), "averylongname.gw:2 (read only)>");
    CHECK_STR(fit(b, 30), "averylongname.g>:2 (read only)");
    CHECK_STR(fit(b, 16), "a>:2 (read only)");
    CHECK_STR(fit(b, 15), "averylongnam>:2");
    CHECK_STR(fit(b, 6), "ave>:2");
    CHECK_STR(fit(b, 4), "a>:2");
    CHECK_STR(fit(b, 3), "av>");
    CHECK_STR(fit(b, 1), ">");
    /* Nor are the marks lost where the title is kept. */
    for (i = 0; i < 199; i++)
        name[i] = 'n';
    name[199] = 0;
    tui_win_caption(b, &doc, name, 1, garden);
    CHECK_EQ((int)strlen(tui_win_title(b)), TW_CAPTION_MAX - 2);
    CHECK_STR(tui_win_title(b) + TW_CAPTION_MAX - 18, "n>:2 (read only)");
    tui_win_caption(b, &doc, "a.gw", 1, name);
    CHECK_STR(tui_win_title(b) + TW_CAPTION_MAX - 4, "n>");
    /* A title of another kind has no marks. */
    tui_win_set_title(b, "Plain title");
    CHECK_STR(tui_win_title(b), "Plain title");
    CHECK_STR(fit(b, 8), "Plain t>");
    tui_update();
    CHECK(tk_consistent());
    tk_close();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    GT_RUN(test_order);
    GT_RUN(test_many);
    GT_RUN(test_caption);
    GT_RUN(test_damage);
    GT_RUN(test_random);
    GT_RUN(test_arrange);
    GT_RUN(test_move);
    GT_RUN(test_move_zoomed);
    GT_RUN(test_scroll);
    GT_RUN(test_bars);
    GT_RUN(test_resize);
    GT_RUN(test_mouse);
    GT_RUN(test_wheel);
    GT_RUN(test_twice);
    tk_end();
    return GT_END();
}
