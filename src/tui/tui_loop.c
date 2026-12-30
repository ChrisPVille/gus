/* tui_loop.c -- starting, the event loop, routing of events. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "scr_int.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define TICK_MS 1000
#define FOREVER 0xFFFF
#define IDLES 12
#define UNREAD 16               /* events that may go by without the clock */
#define UNREAD_SLOW 1           /* the same if no more input is waiting */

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
static u8 unread;               /* events handled since */
static u8 running;
static u8 quitting;
static int quit_code;
static u8 meta;                 /* Esc was pressed: Alt for the next key */

/* ---- starting and stopping ---- */

int tui_init(const ScrDriver *drv)
{
    int r;

    if (running)
        return GE_BUSY;
    if (drv != NULL) {
        r = scr_init(drv);
    } else {
        /* The PC driver opens on DOS only. */
        r = scr_init(&scr_drv_pc);
        if (r != GE_OK)
            r = scr_init(&scr_drv_tty);
    }
    if (r != GE_OK)
        return r;
    running = 1;
    quitting = 0;
    quit_code = 0;
    nidles = 0;
    idle_pos = idle_quiet = 0;
    modal = NULL;
    meta = 0;
    last_tick = os_ticks();
    tui_cmd_reset();
    tui_status_reset();
    tui_menu_reset();
    tui_theme_default();
    tui_keymap_set(scr_caps()->tier == 2 ? "cua" : "vt100");
    r = tui_keys_load();
    if (r)
        tui_status_msgf(tui_str(STR_KEYS_ERROR), r);
    tui_damage_all();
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
    scr_shutdown();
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
    last_tick = os_ticks();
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

/* Moves on to the next source that may have idle work: a window or an
 * application callback. Rows that wait to be painted come before all of
 * them. Returns 0 when all have said they have none. */
static int idle_find(TuiWin **win, const Idle **app)
{
    static const Idle paint = { idle_paint, NULL };
    TuiWin *w;
    int nwin = 0, i;

    *win = NULL;
    *app = &paint;
    if (tui_nlaters > 0)
        return 1;
    *app = NULL;
    for (w = tui_wins; w != NULL; w = w->next)
        nwin++;
    while (idle_quiet < nwin + nidles) {
        if (idle_pos >= nwin + nidles)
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
    return 0;
}

/* ---- keys ---- */

static void route_key(u16 key)
{
    TuiWin *w = tui_win_active();
    const char *arg;
    u16 cmd;

    if (key == SK_KP_ENTER)
        key = SK_ENTER;
    if (meta) {
        meta = 0;
        tui_status_over(NULL);
        if (key == SK_ESC)
            return;
        key |= SK_ALT;
    }
    if (w != NULL && tui_win_send(w, TUI_EV_KEY, key)) {
        tui_macro_key(key);
        return;
    }
    w = tui_win_active();
    cmd = tui_key_lookup(w != NULL ? w->cls->key_context : KC_GLOBAL, key,
                         &arg);
    if (cmd) {
        tui_cmd_user(cmd, arg);
    } else if (key == SK_ESC && modal == NULL) {
        meta = 1;
        tui_status_over(tui_str(STR_META));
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
    route_key(key);
}

/* ---- events ---- */

/* About once a second: tells the windows that want it. */
static void tick(void)
{
    TuiWin *w;
    u16 gen = tui_win_gen;

    tui_status_tick();
    for (w = tui_wins; w != NULL; w = w->next) {
        if (w->flags & TW_TICK)
            tui_win_send(w, TUI_EV_TICK, 0);
        if (gen != tui_win_gen)
            break;              /* w may be gone */
    }
    idle_quiet = 0;
}

static void route(const ScrEvent *ev)
{
    if (ev->type == SCR_EV_KEY)
        tui_status_key();
    if (ev->type == SCR_EV_RESIZE)
        tui_win_screen_resized();
    if (modal != NULL) {
        if (ev->type == SCR_EV_KEY &&
            tui_key_cmd(KC_GLOBAL, ev->key) == CMD_APP_REDRAW) {
            tui_cmd(CMD_APP_REDRAW, NULL);
            return;
        }
        if (modal->event(modal, ev))
            return;
    }
    if (ev->type == SCR_EV_KEY)
        route_key(ev->key);
    else if (ev->type == SCR_EV_MOUSE && ev->y == 0 &&
             (tui_win_at(ev->x, 0) == NULL))
        tui_menu_click(ev);
    else if (ev->type == SCR_EV_MOUSE)
        tui_win_mouse(ev);
}

/* Time that may be spent waiting: until the next tick or the end of the
 * caller's timeout. */
static u16 wait_time(u32 now, u32 start, u16 timeout_ms)
{
    u32 t = now - last_tick, wait = t >= TICK_MS ? 0 : TICK_MS - t;

    if (timeout_ms != FOREVER) {
        t = now - start;
        t = t >= timeout_ms ? 0 : timeout_ms - t;
        wait = GUS_MIN(wait, t);
    }
    return (u16)wait;
}

int tui_step(u16 timeout_ms)
{
    TuiModal *mine = modal;
    ScrEvent ev;
    TuiWin *w;
    const Idle *app;
    u32 start, now;
    int r, stale;

    /* Reading the clock takes a tenth of what a key may. Unless there is a
     * timeout only the tick needs it, which may be a key late, or a few
     * while more are waiting (pasting, typing ahead). */
    stale = scr_more ? unread < UNREAD : unread < UNREAD_SLOW &&
            (timeout_ms == 0 || timeout_ms == FOREVER);
    unread = (u8)(stale ? unread + 1 : 0);
    if (!stale)
        clock_ms = os_ticks();
    start = now = clock_ms;

    for (;;) {
        if (now - last_tick >= TICK_MS) {
            last_tick = now;
            tick();
        }
        tui_cmd_run_posted();
        if (quitting || (mine != NULL && mine->done))
            return 0;
        if (tui_stale)
            tui_update();
        if (idle_find(&w, &app)) {
            r = scr_read(&ev, 0);
            if (r == 0) {
                /* One slice, then look for input again. */
                r = w != NULL ? w->cls->idle(w) : app->fn(app->ctx);
                idle_quiet = r > 0 ? 0 : idle_quiet + 1;
                idle_pos++;
                r = 0;
            }
        } else {
#ifndef GUS_DOS
            /* The first dialog would wait 40 to 80 ms for its code to come
             * from the disk: calls that do nothing, to both ends of it (see
             * mk/cmmc.hot), have it read now. On DOS they would drive another
             * overlay out. */
            if (!warm) {
                warm = 1;
                tui_dlg_free(NULL);
                (void)tui_label_len("");
            }
#endif
            r = scr_read(&ev, wait_time(now, start, timeout_ms));
        }
        if (r != 0)
            break;
        now = clock_ms = os_ticks();
        if (stale)
            start = now;
        stale = 0;
        if (timeout_ms != FOREVER && now - start >= timeout_ms) {
            if (tui_stale)
                tui_update();
            return 0;
        }
    }
    if (r < 0) {
        tui_quit(GE_EOF);       /* the terminal is gone */
        return 0;
    }
    route(&ev);
    idle_quiet = 0;
    tui_cmd_run_posted();
    tui_update();
    return 1;
}

/* ---- modal loops ---- */

TuiModal *tui_modal(void)
{
    return modal;
}

void tui_modal_run(TuiModal *m)
{
    m->done = 0;
    m->outer = modal;
    modal = m;
    while (!m->done && !quitting)
        tui_step(FOREVER);
    modal = m->outer;
}
