/* t_tui_loop.c -- the event loop: routing of keys, Esc for Alt, ticks,
 * idle work, posted commands, quitting; and the status line. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"

static void test_route(void)
{
    Pane *p = &panes[0];

    CHECK(tk_open_mem(80, 25));
    tk_type('q');                           /* nobody there */
    tk_pane(0, 0, 1, 40, 10, TW_DOC);
    tk_type('a');
    CHECK(p->keys == 1 && p->chars == 1 && p->last == 'a');
    CHECK(tk_shows(2, "|a "));
    tk_type(0xE4);
    CHECK_EQ(p->chars, 2);
    tk_type(SK_CTRL | 'X');                 /* bound in KC_EDIT */
    CHECK_EQ(p->cmd, CMD_EDIT_CUT);
    CHECK_EQ(p->chars, 2);
    tk_type(SK_F1 + 1);                     /* bound to nothing */
    tk_type(SK_TAB);
    CHECK_EQ(p->chars, 2);
    tk_type(SK_CTRL | 'P');                 /* nobody does file.print */
    CHECK(tk_shows(24, "Print... is not available here"));
    tk_type('b');                           /* a key removes the message */
    CHECK(!tk_shows(24, "Print... is"));
    p->eat = TUI_EV_KEY;
    p->cmd = 0;
    tk_type(SK_CTRL | 'X');
    tk_type(SK_F10);
    CHECK(p->cmd == 0 && p->last == SK_F10);
    p->eat = 0;
    tk_type(SK_KP_ENTER);
    CHECK_EQ(p->last, SK_ENTER);
    tk_close();
}

/* ---- Esc stands in for Alt ---- */

static void see_meta(void)
{
    CHECK(tk_shows(23, "press a letter"));
}

static void see_menu(void)
{
    CHECK(tui_modal() != NULL);
    CHECK(tk_shows(2, "Undo"));
}

static void see_no_meta(void)
{
    CHECK(!tk_shows(23, "press a letter"));
}

static void test_meta(void)
{
    static const Step slow[] = {
        { 0, "\033", 0 }, { 0, 0, see_meta }, { 0, "e", 0 },
        { 0, 0, see_menu }, { 0, "\033", 0 }, { 0, "\033", 0 },
        { 0, 0, see_no_meta }
    };
    static const Step fast[] = {
        { 0, "\033e", 0 }, { 0, 0, see_menu }, { 0, "\033OP", 0 }
    };
    static const Step twice[] = {
        { 0, "\033", 0 }, { 0, "\033", 0 }, { 0, 0, see_no_meta },
        { 0, "e", 0 }
    };
    static const Step tab[] = { { 0, "\033", 0 }, { 0, "\t", 0 } };
    static const Step none[] = { { 0, "\033", 0 }, { 0, "k", 0 } };
    TuiWin *a;
    Pane *p = &panes[1];

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    a = tk_pane(0, 0, 1, 40, 10, TW_DOC);
    tk_pane(1, 20, 5, 40, 10, TW_DOC);
    RUN(slow);
    CHECK(p->chars == 0 && tui_modal() == NULL);
    RUN(fast);
    CHECK_EQ(p->chars, 0);
    RUN(twice);
    CHECK(p->chars == 1 && p->last == 'e');
    RUN(none);
    CHECK(p->chars == 1 && p->last == (SK_ALT | 'k'));
    RUN(tab);                               /* bound: window.next */
    CHECK(tui_win_active() == a);
    /* A window that wants Esc for itself gets it. */
    panes[0].eat = TUI_EV_KEY;
    RUN(twice);
    CHECK_EQ(panes[0].keys, 3);
    CHECK_EQ(panes[0].last, 'e');
    CHECK(vterm_matches_screen(&tt_vt));
    tk_close();
}

/* ---- time and idle work ---- */

static u8 app_work;
static u16 app_calls;

static int app_idle(void *ctx)
{
    (void)ctx;
    app_calls++;
    if (app_work == 0)
        return 0;
    app_work--;
    return app_work > 0;
}

static void test_idle(void)
{
    u32 t;
    u16 calls;
    int i;

    scr_mem_size(80, 25);
    CHECK_EQ(tui_init(&scr_drv_mem), GE_OK);
    CHECK_EQ(tui_init(&scr_drv_mem), GE_BUSY);
    CHECK_EQ(tui_idle_add(app_idle, NULL), GE_OK);
    tk_pane(0, 0, 1, 40, 10, TW_DOC);
    app_work = 5;
    app_calls = 0;
    panes[0].idle = 3;
    /* With input waiting there is no idle work. */
    tk_key('a');
    tk_key('b');
    CHECK_EQ(tui_step(0), 1);
    CHECK_EQ(tui_step(0), 1);
    CHECK(app_calls == 0 && panes[0].idle == 3);
    /* One slice for each round, in turn. */
    CHECK_EQ(tui_step(0), 0);
    CHECK_EQ(app_calls + 3 - panes[0].idle, 1);
    CHECK_EQ(tui_step(0), 0);
    CHECK_EQ(app_calls + 3 - panes[0].idle, 2);
    /* All of it is done before the loop waits, and then it is quiet. */
    CHECK_EQ(tui_step(300), 0);
    CHECK(app_work == 0 && panes[0].idle == 0);
    calls = app_calls;
    CHECK_EQ(tui_step(50), 0);
    CHECK(app_calls - calls <= 1);

    /* A tick about once a second, to every window. */
    tk_pane(1, 0, 1, 40, 10, TW_DOC);
    panes[0].ticks = panes[1].ticks = 0;
    t = os_ticks();
    while (os_ticks() - t < 2300)
        tui_step(100);
    CHECK(panes[0].ticks >= 2 && panes[0].ticks <= 3);
    CHECK_EQ(panes[0].ticks, panes[1].ticks);
    /* The same while keys keep coming, though not each reads the clock. */
    panes[0].ticks = 0;
    t = os_ticks();
    while (os_ticks() - t < 2300)
        tk_type('x');
    CHECK(panes[0].ticks >= 2 && panes[0].ticks <= 3);
    for (i = 1; i < 12; i++)
        CHECK_EQ(tui_idle_add(app_idle, NULL), GE_OK);
    CHECK_EQ(tui_idle_add(app_idle, NULL), GE_TOOBIG);
    tk_close();
}

/* A window that closes itself when it is told of a tick or a new size. */
static int fleeting_event(TuiWin *w, const TuiEvent *ev)
{
    if (ev->type != TUI_EV_TICK && ev->type != TUI_EV_RESIZE)
        return 0;
    tui_win_close(w);
    return 1;
}

static const TuiWinClass fleeting = {
    "fleeting", 0, 0, NULL, fleeting_event, NULL, NULL, NULL, NULL, NULL
};

static void test_fleeting(void)
{
    u32 t;

    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 40, 10, TW_DOC);
    tui_win_open(&fleeting, "Gone", 0, 0, 0, 0, TW_DOC | TW_TICK, NULL);
    t = os_ticks();
    while (os_ticks() - t < 1200)
        tui_step(100);
    CHECK_EQ(tui_win_count(), 1);
    tui_win_open(&fleeting, "Gone", 0, 0, 0, 0, TW_DOC | TW_TICK, NULL);
    tk_resize(60, 20);
    tk_drain();
    CHECK_EQ(tui_win_count(), 1);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- quitting ---- */

static void test_quit(void)
{
    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 40, 10, TW_DOC);
    tk_pane(1, 0, 1, 40, 10, TW_DOC);
    panes[0].refuse = 1;
    tk_type(SK_ALT | 'x');
    CHECK(!tui_quitting());
    panes[0].refuse = 0;
    tk_key('a');
    tk_key(SK_ALT | 'X');
    tk_key('b');
    CHECK_EQ(tui_run(), 0);
    CHECK_EQ(panes[1].chars, 1);
    CHECK(tui_quitting());
    tk_close();
    CHECK_EQ(panes[0].destroyed, 1);

    CHECK(tk_open_mem(80, 25));
    tui_quit(7);
    CHECK_EQ(tui_run(), 7);
    tk_close();
}

/* ---- the status line ---- */

static void test_status(void)
{
    int i;
    u32 n;

    CHECK(tk_open_mem(80, 25));
    tui_update();
    CHECK_STR(tk_row(24), " F10 Menu  F1 Help");
    CHECK_EQ(scr_cell(1, 24)->color, SCR_ATTR_COLOR(tui_attr(TR_STATUS_KEY)));
    CHECK_EQ(scr_cell(5, 24)->color, SCR_ATTR_COLOR(tui_attr(TR_STATUS)));
    tui_status_hint("Type ~a~ word");
    tui_status_info("Ln 3 Col 12");
    tui_update();
    CHECK(tk_shows(24, " Type a word"));
    CHECK_STR(tk_row(24) + 68, "Ln 3 Col 12");
    n = scr_cells_out();
    tui_status_info("Ln 3 Col 13");         /* one cell */
    tui_update();
    CHECK_EQ(scr_cells_out() - n, 1);
    tui_status_info("Ln 4");
    tui_update();
    CHECK_STR(tk_row(24) + 60, "               Ln 4");
    tui_status_msgf("Saved %s", "~/LONG.GW");
    tui_update();
    CHECK(tk_shows(24, " Saved ~/LONG.GW"));
    CHECK(!tk_shows(24, "Type"));
    CHECK(tk_shows(24, "Ln 4"));
    for (i = 0; i < 6; i++)
        tui_status_tick();
    tui_update();
    CHECK(tk_shows(24, " Type a word"));
    CHECK(tk_consistent());
    /* On a narrow screen the right part wins. */
    tui_status_info("0123456789012345678901234");
    tk_resize(30, 10);
    tk_drain();
    CHECK_STR(tk_row(9), " Ty 0123456789012345678901234");
    CHECK(tk_consistent());
    tk_close();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    GT_RUN(test_route);
    GT_RUN(test_meta);
    GT_RUN(test_idle);
    GT_RUN(test_fleeting);
    GT_RUN(test_quit);
    GT_RUN(test_status);
    tk_end();
    return GT_END();
}
