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

/* ---- several users on one machine: tui_run() on Unix ---- */

#ifndef GUS_DOS
static ScrDriver shared;            /* the memory driver with a script */
static const char *sh_keys;         /* that have been typed */
static int sh_flushes, sh_reads, sh_burst;
static int sh_shown;                /* flushes before the first pause */
static u16 sh_calls;                /* of the idle work at the first pause */
static u16 sh_ticks;                /* seconds that had passed by then */
static u16 sh_longest;              /* time it was willing to sleep */
static int sh_naps;                 /* short ones: others need the machine */
static int sh_quit_at;              /* pauses, then the end */

static void sh_flush(void)
{
    sh_flushes++;
}

static int sh_read(ScrEvent *ev, u16 timeout_ms)
{
    scr_more = 0;
    if (*sh_keys) {
        memset(ev, 0, sizeof *ev);
        ev->type = SCR_EV_KEY;
        ev->key = (u8)*sh_keys++;
        scr_more = (u8)(sh_burst && *sh_keys != 0);
        return 1;
    }
    if (timeout_ms == 0)
        return 0;
    sh_naps += timeout_ms <= 20;
    if (sh_reads++ == 0) {
        sh_calls = app_calls;
        sh_ticks = panes[0].ticks;
        sh_shown = sh_flushes;
    }
    sh_longest = GUS_MAX(sh_longest, timeout_ms);
    if (sh_reads == sh_quit_at || timeout_ms > 2000)
        tui_quit(0);
    else
        os_sleep(timeout_ms);
    return 0;
}

static void sh_run(const char *keys, int burst, int pauses)
{
    shared = scr_drv_mem;
    shared.read = sh_read;
    shared.flush = sh_flush;
    scr_mem_size(80, 25);
    CHECK_EQ(tui_init(&shared), GE_OK);
    CHECK_EQ(tui_idle_add(app_idle, NULL), GE_OK);
    tui_typing_ms = 1000;
    tk_pane(0, 0, 1, 40, 10, TW_DOC);
    app_work = 5;
    app_calls = 0;
    tui_update();
    sh_keys = keys;
    sh_burst = burst;
    sh_flushes = sh_reads = sh_naps = 0;
    sh_longest = 0;
    sh_quit_at = pauses;
    CHECK_EQ(tui_run(), 0);
    tui_typing_ms = 0;
}

/* The same within a second. Each second gives background work a turn, also
 * while the user types; on the CMMC-68 a round takes 0.2 s, but NetBSD can stop
 * a program for longer than one second when it has to find memory. */
static void sh_run_fast(const char *keys, int burst, int pauses)
{
    int i;

    for (i = 0; i < 5; i++) {
        if (i > 0)
            tk_close();
        sh_run(keys, burst, pauses);
        if (sh_ticks == 0)
            return;
    }
    CHECK_EQ(sh_ticks, 0);
}

/* Keys that wait are handled together: one picture and one write for all of
 * them, and the same screen as one by one. Background work waits until the
 * user pauses, and is finished then. */
static void test_together(void)
{
    u32 one;

    sh_run_fast("hello", 0, 3);
    CHECK_EQ(panes[0].chars, 5);
    CHECK(sh_flushes >= 5);
    CHECK_EQ(sh_calls, 0);
    CHECK_EQ(app_work, 0);
    one = tk_hash();
    tk_close();
    sh_run_fast("hello", 1, 3);
    CHECK_EQ(panes[0].chars, 5);
    CHECK_EQ(sh_flushes, 1);
    CHECK_EQ(sh_calls, 0);
    CHECK_EQ(tk_hash(), one);
    /* All have said that they have nothing to do, and then there is work. */
    tk_close();
    CHECK(tk_open_mem(80, 25));
    CHECK_EQ(tui_idle_add(app_idle, NULL), GE_OK);
    while (tui_step(0) || !tui_settled())
        ;
    app_work = 3;
    CHECK_EQ(tui_step(0), 0);
    CHECK_EQ(app_work, 3);
    tui_idle_in(0);
    while (tui_step(0) || !tui_settled())
        ;
    CHECK_EQ(app_work, 0);
    tk_close();
    /* A long burst is shown now and then. */
    sh_run("abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz", 1, 3);
    CHECK_EQ(panes[0].chars, 52);
    CHECK_EQ(sh_flushes, 7);
    tk_close();
}

/* A key that waits with others opens a box, in which the next ones are not for
 * its caller: the box is on the screen when the first of them is handled, and
 * the window again when the first after it is. */
static int box_seen, back_seen, box_keys;
static TuiModal box_loop;

static int box_event(TuiModal *m, const ScrEvent *ev)
{
    if (ev->type != SCR_EV_KEY)
        return 0;
    if (box_keys++ == 0)
        box_seen = sh_flushes;
    if (ev->key == 'z')
        m->done = 1;
    return 1;
}

static int opener_event(TuiWin *w, const TuiEvent *ev)
{
    if (ev->type != TUI_EV_CHAR)
        return 0;
    tui_win_invalidate(w, 0, 0, 0, 0);
    if (ev->key == '!') {
        memset(&box_loop, 0, sizeof box_loop);
        box_loop.event = box_event;
        tui_modal_run(&box_loop);
        back_seen = sh_flushes;
    }
    return 1;
}

static const TuiWinClass opener = {
    "opener", 0, 0, NULL, opener_event, NULL, NULL, NULL, NULL, NULL
};

static void test_together_box(void)
{
    int k;

    /* The user pauses after the box has opened, or types on. */
    for (k = 0; k < 2; k++) {
        shared = scr_drv_mem;
        shared.read = sh_read;
        shared.flush = sh_flush;
        scr_mem_size(80, 25);
        CHECK_EQ(tui_init(&shared), GE_OK);
        CHECK(tui_win_open(&opener, "Opener", 0, 1, 40, 10, TW_DOC, NULL) !=
              NULL);
        tui_update();
        tui_typing_ms = 1000;
        sh_keys = k ? "ab!yzcd" : "ab!";
        sh_burst = 1;
        sh_flushes = sh_reads = box_keys = box_seen = back_seen = 0;
        sh_quit_at = 2;
        CHECK_EQ(tui_run(), 0);
        CHECK_EQ(box_keys, k ? 2 : 0);
        if (k) {
            CHECK_EQ(box_seen, 1);
            CHECK(sh_flushes > back_seen);
            CHECK_EQ(sh_flushes, 3);        /* box, window, end of the keys */
        } else {
            CHECK_EQ(sh_shown, 1);          /* it does not wait for a key */
        }
        tui_typing_ms = 0;
        tk_close();
    }
}

static u16 asked;

static int asks(void *ctx)
{
    (void)ctx;
    if (asked < 3) {
        asked++;
        tui_idle_in(100);
    }
    return 0;
}

/* Nothing happens: some ticks, and then it sleeps for as long as it can. What
 * waits for a time gets it. */
static void test_rest(void)
{
    const u32 t = os_ticks();

    asked = 0;
    shared = scr_drv_mem;
    sh_run("", 0, 40);
    CHECK(sh_longest > 30000);
    CHECK(sh_reads - sh_naps <= 10 && sh_naps <= 10);
    CHECK(panes[0].ticks >= 5 && panes[0].ticks <= 7);
    CHECK(os_ticks() - t < 12000);
    CHECK_EQ(tui_quitting(), 1);
    tk_close();
    sh_keys = "";
    sh_reads = 0;
    sh_longest = 0;
    sh_quit_at = 5;
    CHECK_EQ(tui_init(&shared), GE_OK);
    CHECK_EQ(tui_idle_add(asks, NULL), GE_OK);
    CHECK_EQ(tui_run(), 0);
    CHECK_EQ(asked, 3);
    tk_close();
}
#endif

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
#ifndef GUS_DOS
    GT_RUN(test_together);
    GT_RUN(test_together_box);
    GT_RUN(test_rest);
#endif
    GT_RUN(test_fleeting);
    GT_RUN(test_quit);
    GT_RUN(test_status);
    tk_end();
    return GT_END();
}
