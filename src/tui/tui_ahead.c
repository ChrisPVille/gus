/* tui_ahead.c -- keys typed while they cannot be used: under a progress box,
 * or when a message opens by itself in the middle of the typing. They are kept
 * and go where they were meant to go, or the user is told that they did not. */
#include "gus.h"
#include "gusos.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define KEYS 64
#define PAUSE_MS 500            /* so long without a key: the message is seen */

u8 tui_nahead;
u8 tui_ahead_guard;
TuiWin *tui_ahead_win;

static u16 keys[KEYS];
static u8 nkeys, given;         /* there, and of these handed out */
static u16 lost;                /* that came when it was full */
static const TuiModal *place;   /* the loop they were typed in */
static u8 released;             /* the first has been handed out */
static const TuiModal *box;     /* a message they wait for */
static u32 last_ms;             /* the last key under it */

static void reset(void)
{
    nkeys = given = tui_nahead = 0;
    lost = 0;
}

/* From now on keys are kept for the window that is active now. Those that
 * still wait from the task before keep their place. */
void tui_ahead_begin(void)
{
    if (nkeys > given && !released)
        return;
    place = tui_modal();
    tui_ahead_win = tui_win_active();
    released = 0;
}

static void lose(void)
{
    if (lost++ == 0) {
        scr_bell();
        tui_status_msg(tui_str(STR_AHEAD_FULL));
    }
}

void tui_ahead_put(u16 key)
{
    u8 i;

    if (given > 0) {
        for (i = given; i < nkeys; i++)
            keys[i - given] = keys[i];
        nkeys = (u8)(nkeys - given);
        given = 0;
    }
    tui_nahead = (u8)(box == NULL);
    if (nkeys < KEYS)
        keys[nkeys++] = key;
    else
        lose();
}

int tui_ahead_room(u16 n)
{
    if (nkeys - given + n <= KEYS)
        return 1;
    lose();
    return 0;
}

int tui_ahead_next(ScrEvent *ev)
{
    const u16 n = (u16)(nkeys - given + lost);

    if (given == nkeys || (!released && (tui_modal() != place ||
                                         tui_win_active() != tui_ahead_win))) {
        /* All are used, or something else has come up instead. */
        if (n > 0)
            tui_status_msgf(tui_str(STR_AHEAD_LOST), (int)n);
        reset();
        return 0;
    }
    released = 1;
    memset(ev, 0, sizeof *ev);
    ev->type = SCR_EV_KEY;
    ev->key = keys[given++];
    if (given == nkeys && lost == 0)
        reset();
    return 1;
}

/* ---- messages that open by themselves ---- */

void tui_ahead_hold(const TuiModal *m, TuiModal *outer, TuiWin *active)
{
    if (nkeys == given || released) {
        place = outer;
        tui_ahead_win = active;
        released = 0;
    }
    box = m;
    tui_nahead = 0;
    tui_ahead_guard = 1;
    last_ms = os_ticks();
}

int tui_ahead_keep(u16 key)
{
    const u32 t = os_ticks();

    if (t - last_ms >= PAUSE_MS) {
        tui_ahead_guard = 0;
        return 0;
    }
    last_ms = t;
    if (nkeys == given)
        tui_status_msg(tui_str(STR_AHEAD_KEPT));
    tui_ahead_put(key);
    return 1;
}

void tui_ahead_closed(const TuiModal *m)
{
    if (box == m) {
        box = NULL;
        tui_nahead = (u8)(nkeys > given);
        tui_ahead_guard = 0;
    }
}
