/* tui_loop.c -- starting, the event loop, routing of events. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "scr_int.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define TICK_MS 1000
#define REST_MS 60000U          /* the same once nothing has happened for a */
#define LIVELY 6                /* number of ticks: then the session sleeps */
#define FOREVER 0xFFFF
#define IDLES 12
#define UNREAD 16               /* events that may go by without the clock */
#define UNREAD_SLOW 3           /* the same if no more input is waiting */
#define TOGETHER 8              /* keys that wait are shown together */
#define OWED 8                  /* slices a second of background work that is
                                 * under way, while the user goes on typing */
#define SLICES 4                /* slices of idle work between two looks at */
                                /* the clock */
#define NAP_MS 20               /* after two slices when others need the */
                                /* processor */

/* DR-19. On a machine with one user and no system calls none of it pays. */
#define QUIET_MS OS_TTY_QUIET
#ifdef GUS_DOS
#define SHARED(timeout_ms) 0
#else
#define SHARED(timeout_ms) ((timeout_ms) == FOREVER)
#endif

typedef struct Idle {
    int (*fn)(void *ctx);
    void *ctx;
} Idle;

static Idle idles[IDLES];
static u8 nidles;
static int idle_pos;            /* next source of idle work */
static int idle_quiet;          /* sources in a row that had none */
#ifndef GUS_DOS
static u8 warm;                 /* the code of dialogs has been read */
#endif
static TuiModal *modal;
static u32 last_tick;
static u32 clock_ms;            /* os_ticks() when it was read last */
static u8 clock_old;            /* time has passed since */
static u8 unread;               /* events handled since */
static u8 lively;               /* ticks until the session sleeps */
static u8 sharing;              /* 0: no step runs, 1: one does, 2: and it is
                                 * SHARED() */
static u8 calm;                 /* no input for QUIET_MS */
static u8 turn;                 /* background work may run: calm, or a second
                                 * has passed while the user types */
static u8 together;             /* keys handled since the last update */
static u8 show;                 /* another place has the keys now: the user
                                 * must see it, even if more keys wait */
static u8 slices;               /* of idle work in a row */
static u8 crowded;              /* others need the processor, too */
static u32 crowd_at;            /* when that was found out */
static u8 owed;                 /* slices of OWED that are left */
static u8 pending;              /* background work is under way */
static u32 due_at;              /* what tui_idle_in() asked for */
static u8 due;                  /* it has */
static u8 running;
static u8 quitting;
static int quit_code;
#ifndef GUS_PC_ONLY
static u8 meta;                 /* Esc was pressed: Alt for the next key */
#endif
#ifndef GUS_DOS
static u8 keys_were;            /* SCR_K_* when the keys were last shown */
#endif
static u16 first;               /* the first key of a sequence came, */
static TuiWin *first_win;       /* in this window; and its name */
static char first_name[16];
static u8 typed;                /* a key came since the clock was read, */
u8 tui_inputs;
static u32 typed_ms;            /* or then the last one did */
#ifdef GUS_DOS
static u8 rested;               /* work was done that waits for a rest */
static u8 noted;                /* tui_rest_hook(0) was called since a key */
int (*tui_rest_hook)(int back);
#endif
static u8 more_before;          /* the last event had more behind it */
static u8 idling;               /* a tick or idle work is being done, */
static TuiWin *idle_win;        /* and this window was active before */
u16 tui_typing_ms = 1000;
u8 tui_ctrl_w;
TuiWatch tui_watch;

/* ---- starting and stopping ---- */

int tui_init(const ScrDriver *drv)
{
    const char *name;
    int r;

    if (running)
        return GE_BUSY;
    if (drv != NULL) {
        r = scr_init(drv);
    } else {
        /* The PC driver opens on DOS only. */
        name = os_getenv("GUSTERM");
        if (tui_linear || (name != NULL && gus_stricmp(name, "linear") == 0))
            drv = &scr_drv_lin;
        r = scr_init(drv != NULL ? drv : &scr_drv_pc);
        if (r != GE_OK && drv == NULL)
            r = scr_init(&scr_drv_tty);
    }
    if (r != GE_OK)
        return r;
    tui_linear = (u8)(drv == &scr_drv_lin);
    running = 1;
    quitting = 0;
    quit_code = 0;
    nidles = 0;
    idle_pos = idle_quiet = 0;
    modal = NULL;
#ifndef GUS_PC_ONLY
    meta = 0;
#endif
    first = 0;
    last_tick = clock_ms = os_ticks();
    crowd_at = clock_ms - TICK_MS;
    clock_old = calm = due = together = owed = pending = show = 0;
    turn = 1;
    lively = LIVELY;
    tui_cmd_reset();
    tui_status_reset();
    tui_menu_reset();
    tui_theme_default();
    tui_keymap_set("modern");
#ifndef GUS_DOS
    keys_were = scr_caps()->keys;
#endif
    r = tui_keys_load();
    if (r)
        tui_status_msgf(tui_str(STR_KEYS_ERROR), r);
    tui_damage_all();
    typed_ms = last_tick - tui_typing_ms;
    typed = tui_nahead = idling = tui_no_chars = more_before = 0;
    return GE_OK;
}

void tui_shutdown(void)
{
    if (!running)
        return;
    tui_macro_stop();
    tui_win_close_all();
    tui_keys_free();
    tui_keymap_free();
    tui_res_free();
    if (tui_linear)
        tui_lin_end();
    scr_shutdown();
    tui_linear = 0;
    running = 0;
}

void tui_suspend(void)
{
    scr_suspend();
}

int tui_resume(void)
{
    int resized, r = scr_resume(&resized);

    if (r != GE_OK) {
        tui_quit(GE_EOF);
        return r;
    }
    if (resized)
        tui_win_screen_resized();
    tui_damage_all();
    last_tick = clock_ms = os_ticks();
    clock_old = 0;
    return GE_OK;
}

void tui_quit(int code)
{
    quitting = 1;
    quit_code = code;
}

int tui_quitting(void)
{
    return quitting;
}

int tui_run(void)
{
    while (!quitting)
        tui_step(FOREVER);
    return quit_code;
}

/* ---- idle work ---- */

int tui_idle_add(int (*fn)(void *ctx), void *ctx)
{
    if (nidles == IDLES)
        return GE_TOOBIG;
    idles[nidles].fn = fn;
    idles[nidles].ctx = ctx;
    nidles++;
    idle_quiet = 0;
    return GE_OK;
}

/* What tui_win_later() asked for. The last slice does not count as a source
 * without work: idle_find() would leave out one that was not asked. */
static int idle_paint(void *ctx)
{
    (void)ctx;
    tui_paint_slice();
    return 1;
}

/* Tells the name of the character under the cursor, if the screen has a
 * stand-in for it, once the user pauses. */
static void look_char(void)
{
    static u8 told;
    u8 c = scr_at_cursor();

    if (c < 128 || scr_stand_in(c) != CH_MARKED)
        c = 0;
    if ((c != told || (c != 0 && !tui_status_named())) && tui_quiet()) {
        told = c;
        tui_char_tell(c);       /* overlaid */
        tui_update();
    }
}

#ifdef GUS_DOS
static int idle_nothing(void *ctx)
{
    (void)ctx;
    return 0;
}
#endif

/* Nobody has anything to do for now. */
static int none(const Idle **app)
{
#ifdef GUS_DOS
    static const Idle nothing = { idle_nothing, NULL };

    if (rested) {
        /* The code of the active window comes back before the next key. */
        if (tui_rest_hook(1)) {
            *app = &nothing;    /* look for a key before the next one */
            return 1;
        }
        rested = 0;
    }
#endif
    (void)app;
    look_char();
    if (turn)
        pending = 0;
    return 0;
}

/* Moves on to the next source that may have idle work: a window or, if it is
 * their turn, an application callback. Rows that wait to be painted come
 * before all of them. Returns 0 when all have said they have none. */
static int idle_find(TuiWin **win, const Idle **app)
{
    static const Idle paint = { idle_paint, NULL };
    TuiWin *w;
    int nwin = 0, n, i;

    *win = NULL;
    *app = &paint;
    if (tui_nlaters > 0)
        return 1;
    *app = NULL;
    for (w = tui_wins; w != NULL; w = w->next)
        nwin++;
    n = nwin + (turn ? nidles : 0);
    while (idle_quiet < n) {
        if (idle_pos >= n)
            idle_pos = 0;
        if (idle_pos >= nwin) {
            *app = &idles[idle_pos - nwin];
            return 1;
        }
        for (w = tui_wins, i = idle_pos; i > 0; i--)
            w = w->next;
        if (w->cls->idle != NULL) {
            *win = w;
            return 1;
        }
        idle_pos++;
        idle_quiet++;
    }
    return none(app);
}

u32 tui_clock(void)
{
    if (clock_old || !sharing) {
        clock_ms = os_ticks();
        clock_old = 0;
        if (typed)
            typed_ms = clock_ms;
        typed = 0;
    }
    return clock_ms;
}

int tui_background(void)
{
    return turn;
}

int tui_quiet(void)
{
    return calm || (sharing < 2 && tui_clock() - typed_ms >= QUIET_MS);
}

u32 tui_still(void)
{
    return tui_clock() - typed_ms;
}

#ifndef GUS_DOS
int tui_paused(u16 ms)
{
    const u32 t = tui_clock() - typed_ms;

    if (t < ms)
        tui_idle_in((u16)(ms - t));
    return t >= ms;
}
#else
int tui_resting(void)
{
    u32 t;

    if (tui_rest_hook == NULL)          /* no overlays: a test */
        return 1;
    t = tui_clock() - typed_ms;
    if (t < TUI_REST_MS) {
        tui_idle_in((u16)(TUI_REST_MS - t));
        return 0;
    }
    if (!noted)
        tui_rest_hook(0);
    noted = 1;
    rested = 1;
    return 1;
}
#endif

/* All sources of idle work are asked again. */
static void ask_again(void)
{
    tui_status_idle();
    turn = 1;
    idle_quiet = 0;
}

int tui_settled(void)
{
    TuiWin *w;
    const Idle *app;

    if (!calm) {
        calm = 1;               /* the pause that background work waits for */
        ask_again();
    }
    return !tui_nahead && !tui_stale && !idle_find(&w, &app);
}

void tui_idle_in(u16 ms)
{
    const u32 at = ms > 0 ? tui_clock() + ms : 0;

    if (ms == 0) {
        if (!turn || !idling)   /* an idle function says it by returning 1 */
            ask_again();
    } else if (!due || (i32)(at - due_at) < 0) {
        due_at = at;
        due = 1;
    }
}

/* One slice. Returns 1 if there is more to do. */
static int idle_slice(TuiWin *w, const Idle *app)
{
    int more;

    idle_win = tui_win_active();
    idling = 1;
    more = (w != NULL ? w->cls->idle(w) : app->fn(app->ctx)) > 0;
    idling = 0;
    idle_quiet = more ? 0 : idle_quiet + 1;
    idle_pos++;
    if (more) {
        if (w == NULL && app->fn != idle_paint) {
            pending = 1;
            owed -= owed > 0;
        }
        lively = LIVELY;
        if (++slices % SLICES == 0)
            clock_old = 1;
    }
    return more;
}

/* How long to look for input between two slices. When other users need the
 * processor the session sleeps after every second slice of background work:
 * the system gives each process 100 ms before it asks the next one. */
static u16 pause_time(const Idle *app)
{
    if (!turn || tui_nlaters > 0 || (app != NULL && app->fn == idle_paint) ||
        (slices & 1) != 0)
        return 0;
    if (tui_clock() - crowd_at >= TICK_MS) {
        crowd_at = clock_ms;
        crowded = (u8)os_crowded();
    }
    return (u16)(crowded ? NAP_MS : 0);
}

/* ---- keys ---- */

/* A sequence that was begun is not to be waited for any more. */
static void forget_first(void)
{
    if (first) {
        first = 0;
        tui_status_over(NULL);
    }
}

/* The second key of a sequence. Esc gives it up. */
static void route_second(TuiWin *w, u16 key)
{
    const u16 was = first;
    const char *arg;
    u16 cmd;

    forget_first();
    if (key == SK_ESC)
        return;
    cmd = tui_key_second(w != NULL ? w->cls->key_context : KC_GLOBAL, was,
                         key, &arg);
    if (cmd)
        tui_cmd_user(cmd, arg);
    else
        scr_bell();
}

/* What a key is where it has no meaning of its own: Ctrl+I is Tab, Ctrl+M and
 * Shift+Enter are Enter, as on a terminal that cannot tell them apart. */
static u16 common_key(u16 key)
{
    const u16 base = (u16)(key & SK_BASE);

    switch (key) {
    case SK_CTRL | 'I':
        return SK_TAB;
    case SK_CTRL | 'M':
        return SK_ENTER;
    case SK_CTRL | 'H':
        return SK_BKSP;
    case SK_CTRL | ' ':
        return ' ';
    }
    if (base == SK_ENTER || base == SK_BKSP || (base == SK_TAB && key & SK_CTRL))
        key &= (u16)~(SK_SHIFT | SK_CTRL);
    return key;
}

#ifndef GUS_PC_ONLY
/* 1 if Esc is to wait for the next key. Not in a presentation or the like,
 * which has Esc in its key map, nor where what is typed goes to another
 * machine. */
static int esc_waits(TuiWin *w)
{
    return modal == NULL && tui_esc_first() &&
        (w == NULL || (!tui_key_cmd(w->cls->key_context, SK_ESC) &&
                       !tui_win_send(w, TUI_EV_ESC, 0)));
}
#endif

static void route_key(u16 key, int pressed)
{
    TuiWin *w = tui_win_active();
    const char *arg;
    u16 cmd, other;
    int context;

    if (key == SK_KP_ENTER)
        key = SK_ENTER;
    if (first && w == first_win) {
        route_second(w, key);
        return;
    }
    forget_first();
#ifdef GUS_PC_ONLY
    (void)pressed;
#else
    if (meta) {                 /* Esc Esc is Esc itself */
        meta = 0;
        tui_status_over(NULL);
        if (key != SK_ESC)
            key |= SK_ALT;
    } else if (key == SK_ESC && pressed && esc_waits(w)) {
        meta = 1;
        tui_status_over(tui_str(STR_META));
        return;
    }
#endif
    if (w != NULL && tui_win_send(w, TUI_EV_KEY, key)) {
        tui_macro_key(key);
        return;
    }
    w = tui_win_active();
    context = w != NULL ? w->cls->key_context : KC_GLOBAL;
    cmd = tui_key_lookup(context, key, &arg);
    if (cmd) {
        if (cmd == CMD_WINDOW_CLOSE && key == (SK_CTRL | 'W'))
            tui_ctrl_w = 1;
        tui_cmd_user(cmd, arg);
    } else if ((key < ' ' || key > 0xFF) && tui_key_prefix(context, key)) {
        first = key;
        first_win = w;
        tui_key_pair_name(0, key, first_name, sizeof first_name);
        tui_status_over(first_name);
    } else if ((other = common_key(key)) != key) {
        route_key(other, 0);
    } else if (key >= ' ' && key < 0x100 && key != 127) {
        if (w != NULL) {
            tui_win_send(w, TUI_EV_CHAR, key);
            tui_macro_key(key);
        }
    } else if ((key & ~SK_BASE) == SK_ALT && (key & SK_BASE) < 0x100 &&
               tui_menu_has_hot(key & SK_BASE)) {
        tui_menu_bar(key & SK_BASE);
    }
}

void tui_key(u16 key)
{
    route_key(key, 0);
}

/* ---- events ---- */

#ifndef GUS_DOS
/* Who stopped the screen with Ctrl+S, thinking of Save, is told so when it goes
 * on: nothing can be shown before (UX-008). First comes what he typed
 * meanwhile, for a key takes a message away. */
static void look_stopped(void)
{
    static u8 told = 1;
    const int r = os_tty_stopped();
    char key[16];

    if (r == OS_TTY_RESUMED)
        told = 0;
    if (r == 1 || !told)
        lively = LIVELY;        /* look again soon */
    if (!told && r != 1 && tui_quiet()) {
        told = 1;
        tui_key_label(CMD_FILE_SAVE, KC_GLOBAL, key, sizeof key);
        tui_status_msgf(tui_str(STR_STOPPED), key);
    }
}
#endif

/* About once a second: tells the windows that want it. */
static void tick(void)
{
    TuiWin *w;
    u16 gen = tui_win_gen;

    idle_win = tui_win_active();
    idling = 1;
    tui_status_tick();
    for (w = tui_wins; w != NULL; w = w->next) {
        if (w->flags & TW_TICK)
            tui_win_send(w, TUI_EV_TICK, 0);
        if (gen != tui_win_gen)
            break;              /* w may be gone */
    }
    idling = 0;
    if (lively)
        lively--;
    owed = OWED;
    ask_again();
}

/* Ticks come once a second while something goes on, and then rarely: whoever
 * waits for a time says so with tui_idle_in(). */
static u32 tick_time(u16 timeout_ms)
{
    return lively || tui_status_timed() || !SHARED(timeout_ms) ? TICK_MS
                                                              : (u32)REST_MS;
}

/* The next event: keys that wait come before those of the terminal. */
static int next_event(ScrEvent *ev, u16 timeout_ms)
{
    if (tui_nahead && tui_ahead_next(ev))
        return 1;
    return scr_read(ev, timeout_ms);
}

static void route(const ScrEvent *ev)
{
    ScrEvent own;

#ifndef GUS_DOS
    if (scr_caps()->keys != keys_were) {
        keys_were = scr_caps()->keys;
        tui_status_new_keys();
    }
#endif
    if (ev->type == SCR_EV_KEY ||
        (ev->type == SCR_EV_MOUSE && ev->mouse == SM_PRESS))
        tui_status_key();
    if (ev->type != SCR_EV_KEY)
        forget_first();
    if (ev->type == SCR_EV_RESIZE)
        tui_win_screen_resized();
    if (tui_linear && ev->type == SCR_EV_KEY && tui_lin_key(ev->key))
        return;
    if (ev->type == SCR_EV_NOCHAR) {
        /* Nothing is put into a message that opened by itself, nor where the
         * keys are not for a text: there is no cursor. */
        tui_no_char(((u32)(u16)ev->x << 16) | ev->key,
                    (scr_more || more_before) && scr_shape &&
                    !tui_ahead_guard);
        return;
    }
    if (modal != NULL) {
        if (ev->type == SCR_EV_KEY &&
            tui_key_cmd(KC_GLOBAL, ev->key) == CMD_APP_REDRAW) {
            tui_cmd(CMD_APP_REDRAW, NULL);
            return;
        }
        if (ev->type == SCR_EV_KEY) {
            own = *ev;
            own.key = common_key(own.key);
            ev = &own;
        }
        if (modal->event(modal, ev))
            return;
    }
    if (ev->type == SCR_EV_KEY)
        route_key(ev->key, 1);
    else if (ev->type == SCR_EV_MOUSE && ev->y == 0 &&
             (tui_win_at(ev->x, 0) == NULL))
        tui_menu_click(ev);
    else if (ev->type == SCR_EV_MOUSE)
        tui_win_mouse(ev);
}

/* Time that may be spent waiting: until the next tick, the time somebody asked
 * for or the end of the caller's timeout. */
static u16 wait_time(u32 now, u32 start, u16 timeout_ms)
{
    const u32 every = tick_time(timeout_ms);
    u32 t = now - last_tick, wait = t >= every ? 0 : every - t;

    if (due) {
        t = (i32)(due_at - now) > 0 ? due_at - now : 0;
        wait = GUS_MIN(wait, t);
    }
    if (timeout_ms != FOREVER) {
        t = now - start;
        t = t >= timeout_ms ? 0 : timeout_ms - t;
        wait = GUS_MIN(wait, t);
    }
    return (u16)wait;
}

/* Lets everything react to an event. What the user types ahead is shown
 * together: painting and sending take longer than the key itself. */
static void handle(const ScrEvent *ev, int shared)
{
    const TuiWin *had = tui_win_active();

    clock_old = 1;
    tui_inputs++;
    calm = 0;
    /* Background work that is under way goes on between keys: as much as
     * there is time for, or a little if others need the processor. */
    turn = tui_typing_ms == 0 || (pending && (!crowded || owed > 0));
    lively = LIVELY;
    idle_quiet = slices = 0;
    if (shared)
        idle_pos = 0;           /* what is on the screen first */
    /* What is typed on when a box opens by itself is not for the box. */
    if (ev->type != SCR_EV_KEY || !tui_ahead_guard || !tui_ahead_keep(ev->key))
        route(ev);
    more_before = scr_more;
    if (ev->type == SCR_EV_KEY)
        typed = 1;
#ifdef GUS_DOS
    noted = 0;
#endif
    tui_cmd_run_posted();
    if (tui_win_active() != had)
        show = 1;
    if (shared && !show && (scr_more || tui_nahead) && ++together < TOGETHER)
        return;
    together = show = 0;
    tui_update();
}

#ifndef GUS_DOS
/* 1 if something other than a key has ended the wait (os_wake_add()). The
 * windows are asked, for what the user waits to see; this is no pause in
 * typing, so background work is not begun. */
void (*tui_woken)(void);

static int woken(void)
{
    if (!os_woke())
        return 0;
    if (tui_woken != NULL)
        tui_woken();
    clock_old = 1;
    idle_quiet = idle_pos = 0;
    return 1;
}
#endif

/* Nothing to do: sleeps until there is input or a time has come. Returns what
 * next_event() does. */
static int rest(ScrEvent *ev, u32 start, u16 timeout_ms, int shared)
{
    u32 t;
    int r;
#ifndef GUS_DOS
    static u8 cut;              /* the last wait for a pause was woken() */

    if (shared && !calm) {
        /* The other users first: background work waits for a pause. What is
         * left of one that was cut short, or it would never come while a line
         * is busy. */
        t = QUIET_MS;
        if (cut) {
            clock_old = 1;
            t = tui_clock() - typed_ms;
            t = t < QUIET_MS ? QUIET_MS - t : 0;
        }
        r = next_event(ev, (u16)t);
        cut = (u8)(r == 0 && woken());
        if (r == 0 && !cut) {
            clock_old = calm = 1;
            ask_again();
        }
        return r;
    }
    /* The first dialog would wait 40 to 80 ms for its code to come from the
     * disk: calls that do nothing, to both ends of it (see tools/mk/cmmc.hot), have
     * it read now. On DOS they would drive another overlay out. */
    if (!warm) {
        warm = 1;
        tui_dlg_free(NULL);
        (void)tui_label_len("");
    }
#endif
    if (!calm) {
        /* Who waits for a pause is asked again when it has come, not with the
         * next tick (UX-043). */
        t = tui_clock() - typed_ms;
        tui_idle_in((u16)(t < QUIET_MS ? QUIET_MS - t : 1));
    }
    r = next_event(ev, wait_time(tui_clock(), start, timeout_ms));
    clock_old = 1;
#ifndef GUS_DOS
    if (r == 0 && woken())
        return 0;
#endif
    if (r == 0 && due && (i32)(tui_clock() - due_at) >= 0) {
        due = 0;
        calm = (u8)tui_quiet();
        lively = GUS_MAX(lively, 1);
        ask_again();
    }
    return r;
}

static int step(u16 timeout_ms)
{
    const int shared = SHARED(timeout_ms);
    TuiModal *mine = modal;
    ScrEvent ev;
    TuiWin *w;
    const Idle *app;
    u32 start, now;
    int r, stale, look = !shared || scr_more || tui_nahead || turn;

    /* Reading the clock takes a tenth of what a key may. Unless there is a
     * timeout only the tick needs it, which may be some keys late. */
    stale = scr_more ? unread < UNREAD : unread < UNREAD_SLOW &&
            (timeout_ms == 0 || timeout_ms == FOREVER);
    unread = (u8)(stale ? unread + 1 : 0);
    if (!stale)
        clock_old = 1;
    start = now = stale ? clock_ms : tui_clock();
    if (!shared)
        turn = 1;

    for (;;) {
        if (now - last_tick >= tick_time(timeout_ms)) {
            last_tick = now;
            tick();
        }
#ifndef GUS_DOS
        look_stopped();
#endif
        tui_cmd_run_posted();
        if (quitting || (mine != NULL && mine->done))
            return 0;
        /* Only another key that is there already may put this off. */
        if (tui_stale && (show ||
                          !(shared && together && (scr_more || tui_nahead)))) {
            together = show = 0;
            tui_update();
        }
        if (idle_find(&w, &app)) {
            /* Who has nothing to do says so at once: no need to look for
             * input before the next one is asked. */
            r = look || tui_nlaters > 0 ? next_event(&ev, pause_time(app)) : 0;
            if (r == 0) {
                look = idle_slice(w, app) || !shared;
                together = 0;
            }
            /* The clock is read now and then only. */
            if (r == 0 && shared && (!look || slices % SLICES != 0))
                continue;
        } else {
            r = rest(&ev, start, timeout_ms, shared);
            look = !shared;
            if (r == 0)
                together = 0;
        }
        if (r != 0)
            break;
        if (timeout_ms == 0 && !tui_nahead) {
            if (tui_stale)
                tui_update();
            return 0;
        }
        if (!shared)
            clock_old = 1;
        now = tui_clock();
        if (stale)
            start = now;
        stale = 0;
        if (timeout_ms != FOREVER && now - start >= timeout_ms &&
            !tui_nahead) {
            if (tui_stale)
                tui_update();
            return 0;
        }
    }
    if (r < 0) {
        tui_quit(GE_EOF);       /* the terminal is gone */
        return 0;
    }
    handle(&ev, shared);
    return 1;
}

int tui_step(u16 timeout_ms)
{
    const u8 was = sharing;
    int r;

    sharing = (u8)(1 + SHARED(timeout_ms));
    r = step(timeout_ms);
    sharing = was;
    return r;
}

/* ---- modal loops ---- */

TuiModal *tui_modal(void)
{
    return modal;
}

/* A box that nobody asked for must not take keys that were typed before the
 * user has seen it. */
void tui_modal_run(TuiModal *m)
{
    const u8 was = idling;

    m->done = 0;
    m->outer = modal;
    modal = m;
    forget_first();
    together = 0;               /* it is seen before it gets a key */
    if (was && tui_typing_ms && (typed || clock_ms - typed_ms < tui_typing_ms))
        tui_ahead_hold(m, m->outer, idle_win);
    idling = 0;
    while (!m->done && !quitting)
        tui_step(FOREVER);
    idling = was;
    modal = m->outer;
    show = 1;
    if (was)
        tui_ahead_closed(m);
}
