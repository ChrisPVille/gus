/* t_tui_loop.c -- the event loop: routing of keys, Esc for Alt, ticks,
 * idle work, posted commands, quitting; and the status line. */
#include "user_tty.h"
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
    CHECK(tk_shows(23, "now a key"));
}

static void see_menu(void)
{
    CHECK(tui_modal() != NULL);
    CHECK(tk_shows(2, "Undo"));
}

static void see_no_meta(void)
{
    CHECK(!tk_shows(23, "now a key"));
}

static void test_meta(void)
{
    static const Step slow[] = {
        { 0, "\033", 0 }, { 0, 0, see_meta }, { 0, "e", 0 },
        { 0, 0, see_menu }, { 0, "\033", 0 },       /* closes it */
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
    p->keys = 0;
    RUN(twice);
    CHECK(p->chars == 1 && p->last == 'e');
    CHECK_EQ(p->keys, 2);                   /* Esc Esc is Esc itself */
    RUN(none);
    CHECK(p->chars == 1 && p->last == (SK_ALT | 'k'));
    RUN(tab);                               /* bound: window.next */
    CHECK(tui_win_active() == a);
    /* A window that wants Esc for itself gets it. */
    panes[0].eat = TUI_EV_KEY;
    RUN(twice);
    CHECK_EQ(panes[0].keys, 2);
    CHECK_EQ(panes[0].last, 'e');
    CHECK(vterm_matches_screen(&tt_vt));
    tk_close();

    /* A terminal with Alt: a lone Esc is never a prefix, unless the setting
     * says so. */
    CHECK(tk_open_tty("xterm", 80, 24, 0));
    tk_pane(1, 0, 1, 40, 10, TW_DOC);
    CHECK(!tui_esc_first());
    RUN(none);
    CHECK(p->chars == 1 && p->last == 'k' && p->keys == 2);
    tui_esc_set(TUI_ESC_FIRST);
    RUN(none);
    CHECK(p->last == (SK_ALT | 'k'));
    tui_esc_set(TUI_ESC_AUTO);
    tk_close();
    CHECK(tk_open_tty("vt100", 80, 24, 0));
    tui_esc_set(TUI_ESC_PLAIN);
    tk_pane(1, 0, 1, 40, 10, TW_DOC);
    RUN(none);
    CHECK(p->chars == 1 && p->last == 'k');
    tui_esc_set(TUI_ESC_AUTO);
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

/* No limit in this file is one on the time that something took: a loaded
 * machine can stop a test at any place for any time. What must not come late is
 * counted in looks at the clock, or in the sleep that the loop asked for. */

static ScrDriver lazy;
static int too_soon;            /* it went to sleep with work left */

static int lazy_read(ScrEvent *ev, u16 timeout_ms)
{
    if (timeout_ms > 20 && (app_work || panes[0].idle))     /* 20: a nap */
        too_soon++;
    return scr_drv_mem.read(ev, timeout_ms);
}

/* A tick about once a second: not more often, and the first look at the clock
 * (or the second, as some keys do not read it) after a second brings one. */
static void ticks_come(int typing)
{
    const u32 from = os_ticks();
    u32 seen = from;
    int due, late = 0, worst = 0;

    panes[0].ticks = panes[1].ticks = 0;
    while (os_ticks() - from < 2300 || (panes[0].ticks < 2 && late < 20)) {
        const u16 had = panes[0].ticks;

        due = os_ticks() - seen >= 1000;
        if (typing)
            tk_type('x');
        else
            tui_step(100);
        if (panes[0].ticks != had) {
            seen = os_ticks();
            late = 0;
        } else if (due) {
            late++;
            worst = GUS_MAX(worst, late);
        }
    }
    CHECK(worst <= 1);
    CHECK(panes[0].ticks >= 2);
    CHECK((panes[0].ticks - 1) * 1000UL <= os_ticks() - from + 60);
    CHECK_EQ(panes[0].ticks, panes[1].ticks);
}

static void test_idle(void)
{
    u16 calls;
    int i;

    scr_mem_size(80, 25);
    lazy = scr_drv_mem;
    lazy.read = lazy_read;
    CHECK_EQ(tui_init(&lazy), GE_OK);
    CHECK_EQ(tui_init(&lazy), GE_BUSY);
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
    too_soon = 0;
    for (i = 0; i < 50 && (i == 0 || app_work || panes[0].idle); i++)
        CHECK_EQ(tui_step(300), 0);
    CHECK(app_work == 0 && panes[0].idle == 0);
    CHECK_EQ(too_soon, 0);
    calls = app_calls;
    CHECK_EQ(tui_step(50), 0);
    CHECK(app_calls - calls <= 1);

    /* A tick about once a second, to every window. */
    tk_pane(1, 0, 1, 40, 10, TW_DOC);
    ticks_come(0);
    /* The same while keys keep coming, though not each reads the clock. */
    ticks_come(1);
    for (i = 1; i < 12; i++)
        CHECK_EQ(tui_idle_add(app_idle, NULL), GE_OK);
    CHECK_EQ(tui_idle_add(app_idle, NULL), GE_TOOBIG);
    tk_close();
}

/* ---- several users on one machine: tui_run() on Unix ---- */

#ifndef GUS_DOS
static ScrDriver shared;            /* the memory driver with a script */
static const char *sh_keys;         /* that have been typed */
static int sh_flushes, sh_reads, sh_burst;     /* reads: those that wait */
static int sh_shown;                /* flushes before the first pause */
static u16 sh_calls;                /* of the idle work at the first pause */
static u16 sh_ticks;                /* seconds that had passed by then */
static u16 sh_longest;              /* time it was willing to sleep */
static u32 sh_slept;                /* ms in all */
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
    if (timeout_ms <= 20) {             /* between two slices of work */
        sh_naps++;
        os_sleep(timeout_ms);
        return 0;
    }
    if (sh_reads++ == 0) {
        sh_calls = app_calls;
        sh_ticks = panes[0].ticks;
        sh_shown = sh_flushes;
    }
    sh_longest = GUS_MAX(sh_longest, timeout_ms);
    if (sh_reads == sh_quit_at || timeout_ms > 2000)
        tui_quit(0);
    else {
        sh_slept += timeout_ms;
        os_sleep(timeout_ms);
    }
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
    sh_slept = 0;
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
    int i;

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
    tk_pane(0, 0, 1, 40, 10, TW_DOC);
    for (i = 0; i < 5; i++) {
        while (tui_step(0) || !tui_settled())
            ;
        panes[0].ticks = 0;
        app_work = 3;
        CHECK_EQ(tui_step(0), 0);
        if (panes[0].ticks == 0)
            break;                      /* a tick asks all of them again */
    }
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
    asked = 0;
    shared = scr_drv_mem;
    sh_run("", 0, 40);
    CHECK(sh_longest > 30000);
    CHECK(sh_reads <= 10 && sh_naps <= 10);
    CHECK(panes[0].ticks >= 5 && panes[0].ticks <= 7);
    CHECK(sh_slept < 12000);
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

/* ---- what waits for a pause comes with the pause (UX-043) ----
 * tui_step() with a timeout takes the same way as the loop on DOS. */

static ScrDriver sleeper;           /* sleeps when there is no input */
static u32 key_at, pause_at;
static int pauses_due, sleeps, naps, polls;
static u32 asleep;                  /* ms of sleep asked for since the key */

static int ending;

static int sleep_read(ScrEvent *ev, u16 timeout_ms)
{
    if (pauses_due == 2) {
        pauses_due = 1;
        memset(ev, 0, sizeof *ev);
        ev->type = SCR_EV_KEY;
        ev->key = 'x';
        key_at = os_ticks();
        return 1;
    }
    if (pauses_due == 0 && ending) {    /* the pause was noticed: enough */
        memset(ev, 0, sizeof *ev);
        ev->type = SCR_EV_KEY;
        ev->key = 'x';
        return 1;
    }
    polls += timeout_ms == 0;
    if (timeout_ms > 0) {
        /* When the machine has other work the loop naps between two slices of
         * idle work, too (pause_time()): that is no wait for the pause. */
        if (timeout_ms <= 20) {
            naps++;
        } else {
            sleeps++;
            asleep += timeout_ms;
        }
        os_sleep(timeout_ms);
    }
    return 0;
}

static int pause_idle(TuiWin *w)
{
    (void)w;
    if (pauses_due == 1 && tui_quiet()) {
        pauses_due = 0;
        pause_at = os_ticks();
    }
    return 0;
}

static const TuiWinClass pausing = {
    "pausing", 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, pause_idle
};

/* The loop does not sleep past the pause: each sleep it asks for ends with the
 * quiet time at the latest, so that all of them are no longer than that, and
 * who waits is asked before it sleeps again. That holds on any machine: if the
 * loop is stopped for a while it asks for less. */
static void test_pause(void)
{
    int i;

    sleeper = scr_drv_mem;
    sleeper.read = sleep_read;
    scr_mem_size(80, 25);
    CHECK_EQ(tui_init(&sleeper), GE_OK);
    CHECK(tui_win_open(&pausing, "Pause", 0, 1, 40, 10, TW_DOC, NULL) != NULL);
    pauses_due = ending = 0;
    tui_step(1100);                 /* just after a tick */
    for (i = 0; i < 3; i++) {
        pauses_due = 2;
        sleeps = naps = polls = 0;
        asleep = 0;
        ending = 1;
        CHECK_EQ(tui_step(10000), 1);
        CHECK_EQ(tui_step(10000), 1);
        CHECK_EQ(pauses_due, 0);
        CHECK(pause_at - key_at >= OS_TTY_QUIET - 60);
        CHECK(asleep <= OS_TTY_QUIET + 20);
        CHECK(polls <= 8);                  /* it sleeps in between, */
        CHECK(sleeps <= 4 && naps <= 4);    /* not in many small pieces */
    }
    tk_close();
}

/* ---- what wakes the loop is no pause (os_wake_add()) ---- */

#ifdef GUS_UNIX
static int feed[2];                 /* a pipe: "another machine" */
static int fed, fetched;
static u32 quiet_after, work_after;
static u32 known_at;                /* the loop has looked at the clock since */
static int feeding;                 /* 0: the first key has not come */
static int late_quiet, late_work;   /* waits begun after the quiet time */

/* Something comes every 40 ms until the pause was noticed, and some more. Then
 * a key ends the step. */
static i16 busy_read(u8 *buf, u16 n, u16 ms)
{
    i16 r;

    if (feeding && ms > 0) {
        if (fed == 1)
            known_at = os_ticks();
        if (fed > 0 && os_ticks() - known_at >= OS_TTY_QUIET) {
            late_quiet += quiet_after == 0;
            late_work += work_after == 0;
        }
        if (fed < 100 && (fed < 12 || !quiet_after || !work_after)) {
            os_sleep(40);
            CHECK_EQ(write(feed[1], "x", 1), 1);
            fed++;
        } else {
            CHECK(ut_type("q"));
        }
    }
    r = os_tty_read(buf, n, ms);
    if (!feeding && r > 0) {
        key_at = os_ticks();
        feeding = 1;
    }
    return r;
}

static int fetch_idle(TuiWin *w)
{
    char c[8];
    int n;

    (void)w;
    if (tui_quiet() && quiet_after == 0)
        quiet_after = os_ticks() - key_at;
    if (fed == fetched)
        return 0;
    n = (int)read(feed[0], c, sizeof c);
    fetched += GUS_MAX(n, 0);
    return 1;
}

static int work(void *ctx)
{
    (void)ctx;
    if (work_after == 0)
        work_after = os_ticks() - key_at;
    return 0;
}

static const TuiWinClass fetching = {
    "fetching", 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, fetch_idle
};

/* The window gets what comes at once, but background work and what waits for a
 * pause begin when nobody has typed for OS_TTY_QUIET: neither earlier, because
 * something has come, nor later, because it does not stop. (One wait may begin
 * after that time if the machine stops the loop just before it.) */
static void test_woken(void)
{
    ScrCaps caps;

    CHECK(tk_open_tty("vt100", 80, 24, 0));
    CHECK_EQ(ut_open(), GE_OK);
    CHECK_EQ(pipe(feed), 0);
    CHECK_EQ(os_wake_add(feed[0]), GE_OK);
    CHECK(tui_win_open(&fetching, "Fetch", 0, 1, 40, 10, TW_DOC, NULL) != NULL);
    CHECK_EQ(tui_idle_add(work, NULL), GE_OK);
    caps = *scr_caps();
    scr_tty_redirect(tt_sink, busy_read, &caps);
    tui_typing_ms = 1000;
    fed = fetched = feeding = late_quiet = late_work = 0;
    CHECK(ut_type("a"));
    CHECK_EQ(tui_step(0xFFFF), 1);
    quiet_after = work_after = 0;
    CHECK_EQ(tui_step(0xFFFF), 1);
    CHECK(fed >= 5);
    CHECK_EQ(fetched, fed);
    CHECK(quiet_after >= OS_TTY_QUIET - 60);
    CHECK(late_quiet <= 1);
    CHECK(work_after >= OS_TTY_QUIET - 60);
    CHECK(late_work <= 1);
    tui_typing_ms = 0;
    os_wake_remove(feed[0]);
    close(feed[0]);
    close(feed[1]);
    ut_close();
    tk_close();
}

static u32 esc_known;               /* the kit has had the lone Esc since */
static int esc_state, esc_late;     /* looks for more begun after its time */

static i16 plain_read(u8 *buf, u16 n, u16 ms)
{
    i16 r;

    if (esc_state == 2) {
        esc_known = os_ticks();
        esc_state = 3;
    }
    if (esc_state == 3 && os_ticks() - esc_known >= SCR_ESC_MS)
        esc_late++;
    r = os_tty_read(buf, n, ms);
    if (esc_state == 1 && r > 0)
        esc_state = 2;
    return r;
}

/* The sequence of a key is neither cut nor decided early by it. */
static void test_woken_esc(void)
{
    ScrCaps caps;
    ScrEvent ev;
    u32 t;
    int i, r;

    CHECK(tk_open_tty("vt100", 80, 24, 0));
    CHECK_EQ(ut_open(), GE_OK);
    CHECK_EQ(pipe(feed), 0);
    caps = *scr_caps();
    scr_tty_redirect(tt_sink, plain_read, &caps);
    esc_state = esc_late = 0;
    for (i = 0; i < OS_WAKES; i++)
        CHECK_EQ(os_wake_add(feed[0]), GE_OK);
    CHECK_EQ(os_wake_add(feed[0]), GE_TOOBIG);
    for (i = 0; i < OS_WAKES; i++)
        os_wake_remove(feed[0]);
    CHECK_EQ(os_wake_add(feed[0]), GE_OK);
    t = os_ticks();
    CHECK_EQ(scr_read(&ev, 100), 0);
    CHECK(!os_woke());
    CHECK(os_ticks() - t >= 50);            /* a system counts in ticks */
    CHECK_EQ(write(feed[1], "x", 1), 1);
    CHECK_EQ(scr_read(&ev, 5000), 0);
    CHECK(os_woke());
    CHECK_EQ(scr_read(&ev, 0), 0);          /* who does not wait is not woken */
    CHECK(!os_woke());
    CHECK(ut_type("\033"));
    CHECK_EQ(scr_read(&ev, OS_TTY_QUIET), 0);
    CHECK(os_woke());
    CHECK(ut_type("[A"));
    CHECK_EQ(scr_read(&ev, OS_TTY_QUIET), 1);
    CHECK(ev.type == SCR_EV_KEY && ev.key == SK_UP);
    t = os_ticks();
    CHECK(ut_type("\033"));
    esc_state = 1;
    while ((r = scr_read(&ev, OS_TTY_QUIET)) == 0 && esc_late < 100)
        ;
    esc_state = 0;
    CHECK_EQ(r, 1);
    CHECK(ev.type == SCR_EV_KEY && ev.key == SK_ESC);
    t = os_ticks() - t;
    CHECK(t >= SCR_ESC_MS - 10 && esc_late <= 2);
    os_wake_remove(feed[0]);
    close(feed[0]);
    close(feed[1]);
    ut_close();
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
    while (tui_win_count() > 1 && os_ticks() - t < 20000)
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

/* After a second without a key. */
static void rest(void)
{
    tk_drain();
    CHECK(tui_step(1000) >= 0);
    tk_drain();
}

static void test_status(void)
{
    int i;
    u32 n;

    CHECK(tk_open_mem(80, 25));
    tui_update();
    CHECK_STR(tk_row(24), " F1 Help  F10 Menu");
    CHECK_EQ(scr_cell(1, 24)->color, SCR_ATTR_COLOR(tui_attr(TR_STATUS_KEY)));
    CHECK_EQ(scr_cell(4, 24)->color, SCR_ATTR_COLOR(tui_attr(TR_STATUS)));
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
    /* A message has the whole line; a tilde of a value is shown. */
    tui_status_msgf("Saved %s   ~%s~ Undo", "~/LONG.GW", "F9");
    tui_update();
    CHECK_STR(tk_row(24), " Saved ~/LONG.GW   F9 Undo");
    CHECK_EQ(scr_cell(19, 24)->color,
             SCR_ATTR_COLOR(tui_attr(TR_STATUS_KEY)));
    n = scr_cells_out();
    tui_status_info("Ln 5");                /* nothing to be seen */
    tui_update();
    CHECK_EQ(scr_cells_out() - n, 0);
    for (i = 0; i < 6; i++)
        tui_status_tick();
    tui_update();
    CHECK(tk_shows(24, " Type a word"));
    CHECK(tk_shows(24, "Ln 5"));
    CHECK(tk_consistent());
    tk_close();
}

/* What cannot be done is said until a key, and the key is used as always. */
static void test_status_stays(void)
{
    int i;

    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 40, 10, TW_DOC);
    tk_drain();
    tui_status_msg("!Nothing to paste");
    for (i = 0; i < 60; i++)
        tui_status_tick();
    tk_drain();
    CHECK_STR(tk_row(24), " Nothing to paste");
    i = panes[0].chars;
    tk_type('a');
    tk_drain();
    CHECK_EQ(panes[0].chars, i + 1);
    rest();
    CHECK(tk_shows(24, "F1 Help"));
    /* A usual message goes with time as well. */
    tui_status_msg("Copied");
    for (i = 0; i < 6; i++)
        tui_status_tick();
    tk_drain();
    CHECK(tk_shows(24, "F1 Help"));
    /* One that nobody asked for cannot be typed away at once. */
    tui_status_msg("10:30 Dentist");
    tui_status_hold();
    tk_type('a');
    tui_status_info("Ln 1");
    tui_update();
    CHECK_STR(tk_row(24), " 10:30 Dentist");
    for (i = 0; i < 3; i++)
        tui_status_tick();
    tk_type('a');
    tui_status_info("Ln 2");
    tui_update();
    CHECK(tk_shows(24, "Ln 2"));
    tk_close();
}

/* A reminder stays until a key that comes after it could be read, and takes none
 * (UX2-106). */
static void test_stay(void)
{
    const u16 pause = tui_typing_ms;
    int i;

    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 40, 10, TW_DOC);
    tk_drain();
    tui_status_msg("10:30 Dentist");
    tui_status_stay();
    for (i = 0; i < 60; i++) {          /* nobody is there */
        tui_status_tick();
        tk_drain();
    }
    CHECK(tk_shows(24, "10:30 Dentist"));
    tui_typing_ms = 30000;              /* somebody types without a pause */
    for (i = 0; i < 20; i++) {
        tk_type('a');
        tui_status_tick();
    }
    rest();
    CHECK_EQ(panes[0].chars, 20);
    CHECK_EQ(tui_stays, TUI_STAY_ON);
    CHECK(tk_shows(24, "10:30 Dentist"));
    tui_typing_ms = 0;
    tui_status_over("~Enter~ Open");    /* somebody reads a menu */
    tui_status_key();
    tui_status_over(NULL);
    CHECK_EQ(tui_stays, TUI_STAY_ON);
    tk_type('b');
    CHECK_EQ(panes[0].chars, 21);
    CHECK_EQ(panes[0].last, 'b');
    CHECK_EQ(tui_stays, TUI_STAY_READ);
    rest();
    CHECK(tk_shows(24, "F1 Help"));
    /* Just shown, a key is not for it; and another message pushes it out. */
    tui_status_msg("10:45 Bank");
    tui_status_stay();
    tk_type('c');
    CHECK_EQ(tui_stays, TUI_STAY_ON);
    tui_status_msg("Saved");
    CHECK_EQ(tui_stays, TUI_STAY_OFF);
    tui_typing_ms = pause;
    tk_close();
}

static u16 bells;

static void count_bells(const u8 *bytes, u16 n)
{
    u16 i;

    for (i = 0; i < n; i++)
        bells = (u16)(bells + (bytes[i] == 7));
    tt_sink(bytes, n);
}

/* What GUS has not never goes without a word (UX2-159). It is there as its
 * number, in one piece; the bell is at once, for the first of a row; the message
 * is not taken away by what is typed behind it. */
static void test_no_char(void)
{
    static const Step one[] = { { 0, "\305", 0 }, { 0, "\201", 0 } };
    static const Step more[] = { { 0, "\305\201", 0 }, { 0, "a", 0 } };
    static const Step next[] = { { 0, "\316\251", 0 }, { 0, "a", 0 } };
    static const Step pasted[] = {
        { 0, "a\304\205b\304\231c\304\205", 0 }, { 0, "c", 0 }
    };
    static const Step list[] = { { 0, "\316\251b", 0 } };
    ScrCaps caps;
    Pane *p = &panes[0];
    int n;

    tt_set = CH_UTF8;
    CHECK(tk_open_tty("xterm", 80, 24, 0));
    scr_tty_caps("xterm", &caps);
    caps.cols = 80;
    caps.rows = 24;
    caps.charset = CH_UTF8;
    scr_tty_redirect(count_bells, tk_source, &caps);
    (void)tk_pane(0, 0, 1, 40, 10, TW_DOC);
    p->takes = TUI_TAG_IN;
    tk_drain();
    bells = 0;
    RUN(one);
    tk_drain();
    CHECK_EQ(bells, 1);
    CHECK_STR(p->line, "{u+0141}");
    CHECK_STR(tk_row(23), " L stroke is kept as {u+0141}: GUS cannot show it yet");
    for (n = 0; n < 60; n++)
        tui_status_tick();
    CHECK(tk_shows(23, "L stroke"));        /* until a key */
    /* The same once more: no bell, no message. */
    RUN(more);
    tk_drain();
    CHECK_EQ(bells, 1);
    CHECK_STR(p->line, "{u+0141}{u+0141}a");
    CHECK(!tk_shows(23, "kept"));
    /* Another one: a message, and still no bell. */
    RUN(next);
    tk_drain();
    CHECK_EQ(bells, 1);
    CHECK(tk_shows(23, "U+03A9 is kept as {u+03a9}"));
    /* Several at once are counted, each kind once. */
    p->len = 0;
    RUN(pasted);
    tk_drain();
    CHECK_EQ(bells, 1);
    CHECK(strncmp(p->line, "a{u+0105}b{u+0119}c{u+0105}c", 28) == 0);
    CHECK(tk_shows(23, "2 characters that GUS does not have"));
    /* Where no text is, it is not entered, and that rings each time. */
    p->takes = TUI_TAG_NOT;
    n = p->chars;
    RUN(list);
    tk_drain();
    CHECK_EQ(p->chars, n + 1);
    CHECK_EQ(bells, 2);
    CHECK(tk_shows(23, "U+03A9 was not entered"));
    RUN(list);
    tk_drain();
    CHECK_EQ(bells, 3);
    p->takes = TUI_TAG_FULL;
    RUN(list);
    tk_drain();
    CHECK(tk_shows(23, "no room here for {u+03a9}"));
    /* A window that has said why is not talked over. */
    p->takes = TUI_TAG_TOLD;
    tui_status_msg("Because");
    tui_no_char(0x3A9);
    tk_drain();
    CHECK_EQ(bells, 5);
    CHECK(tk_shows(23, "Because"));
    tk_close();
    tt_set = CH_AUTO;
}

/* Under a progress box it waits with the keys, and no part of it goes alone when
 * there is no room. */
static void test_no_char_ahead(void)
{
    ScrEvent ev;
    int i;

    CHECK(tk_open_mem(80, 25));
    (void)tk_pane(0, 0, 1, 40, 10, TW_DOC);
    tui_ahead_begin();
    tui_ahead_put('a');
    tui_no_char_ahead(0x141);
    for (i = 0; "a{u+0141}"[i]; i++) {
        CHECK(tui_ahead_next(&ev));
        CHECK_EQ(ev.key, "a{u+0141}"[i]);
    }
    CHECK(!tui_ahead_next(&ev));
    tui_ahead_begin();
    for (i = 0; i < 60; i++)
        tui_ahead_put('b');
    tui_no_char_ahead(0x141);
    for (i = 0; tui_ahead_next(&ev); i++)
        CHECK_EQ(ev.key, 'b');
    CHECK_EQ(i, 60);
    tk_close();
}

/* A line that grows at its end: a search box of Cards, Plan, Notes. */
static void test_tag_line(void)
{
    char s[12] = "ab";

    strcpy(tui_tag, "{u+0141}");
    CHECK(tui_tag_add(s, sizeof s));
    CHECK_STR(s, "ab{u+0141}");
    CHECK(!tui_tag_add(s, sizeof s));
    CHECK_EQ(tui_tag_did, TUI_TAG_FULL);
    CHECK_STR(s, "ab{u+0141}");
    tui_tag_back(s);
    CHECK_STR(s, "ab");
    tui_tag_back(s);
    tui_tag_back(s);
    tui_tag_back(s);
    CHECK_STR(s, "");
}

/* The note of a place gives way to a message, and comes again with it gone. */
static void test_status_note(void)
{
    CHECK(tk_open_mem(80, 25));
    tui_status_info("Ln 1");
    tui_status_note("Anna: ~not~ sure");
    tui_update();
    CHECK_STR(tk_row(24), " Anna: ~not~ sure");
    tui_status_msg("Copied");
    tui_status_note("Anna: once more");     /* not while that is there */
    tui_update();
    CHECK_STR(tk_row(24), " Copied");
    tui_status_msg("");
    tui_status_note("LATIN SMALL LETTER E WITH ACUTE");
    tui_update();
    CHECK(tk_shows(24, "WITH ACUTE"));
    tui_status_note(NULL);
    /* The name of a character: what the window has to say goes before it, and
     * neither takes the other away. */
    CHECK(tui_status_name("e acute"));
    tui_status_note(NULL);
    tui_update();
    CHECK(tui_status_named());
    CHECK_STR(tk_row(24), " e acute");
    tui_status_note("Anna: not sure");
    CHECK(!tui_status_name("e acute"));
    tui_status_name(NULL);
    tui_update();
    CHECK_STR(tk_row(24), " Anna: not sure");
    tui_status_ask("~ and ...");            /* a hint with what was typed */
    tui_update();
    CHECK_STR(tk_row(24), " ~ and ...");
    tui_status_over(NULL);
    tui_status_note(NULL);
    tui_update();
    CHECK(tk_shows(24, "Ln 1"));
    CHECK(tk_shows(24, "F1 Help"));
    tk_close();
}

/* What goes first when it is narrow: section 4 of docs/phase2a/lastline.md. */
static void test_status_narrow(void)
{
    static const char fields[] =
        "2Pg   3\n3 Par  12\n5 Ln  2\n8 Col 13     \n4  Body      \n"
        "7 bu      \n6  INS\n9 Changed  ";
    static const char *const want[] = {
        "Pg   3 Par  12 Ln  2 Col 13       Body       bu        INS Changed",
        "Ln  2 Col 13      bu        INS Changed",
        "Col 13      bu        INS Changed",
        "Col 13      bu       Changed",
        "Changed"
    };
    static const u8 cols[] = { 80, 44, 40, 34, 14 };
    u16 i;

    CHECK(tk_open_mem(80, 25));
    tui_status_hint("~F1~ Help  ~Shift+F10~ More");
    for (i = 0; i < GUS_COUNT(cols); i++) {
        tk_resize(cols[i], 10);
        tk_drain();
        tui_status_info(fields);
        tui_update();
        CHECK(tk_shows(9, want[i]));
        /* Two blanks behind the state, which is 9 wide, and the edge. */
        CHECK_EQ(scr_cell(cols[i] - 4, 9)->ch, 'd');
        /* A key is there whole or not at all. */
        CHECK(!tk_shows(9, "Shift") && !tk_shows(9, "Mor"));
        CHECK_EQ(tk_shows(9, "F1 Help"), i == 0);
        CHECK(tk_consistent());
    }
    /* A state in capitals is bold, and only that. */
    tui_status_info("2Pg   3\n9 OFFLINE  ");
    tui_update();
    CHECK_STR(tk_row(9) + strlen(tk_row(9)) - 7, "OFFLINE");
    CHECK(scr_cell(8, 9)->mono & SCR_BOLD);
    tui_status_info("2Pg   3\n9 Offline  ");
    tui_update();
    CHECK(!(scr_cell(8, 9)->mono & SCR_BOLD));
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
    GT_RUN(test_pause);
#ifdef GUS_UNIX
    GT_RUN(test_woken);
    GT_RUN(test_woken_esc);
#endif
    GT_RUN(test_fleeting);
    GT_RUN(test_quit);
    GT_RUN(test_status);
    GT_RUN(test_stay);
    GT_RUN(test_status_stays);
    GT_RUN(test_no_char);
    GT_RUN(test_no_char_ahead);
    GT_RUN(test_tag_line);
    GT_RUN(test_status_note);
    GT_RUN(test_status_narrow);
    tk_end();
    return GT_END();
}
