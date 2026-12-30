/* b_tui.c -- cost of the TUI kit on the CMMC-68 (8 cycles per microsecond)
 * above the screen engine, on a VT100 with the output thrown away.
 *
 *     make build/cmmc/bench/b_tui, then run it with tools/rig/simrun.py
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "tui_int.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    (void)n;
}

/* ---- the serial driver with keys that arrive without system calls ---- */

static ScrDriver drv;
static u16 next_key;

static int read_key(ScrEvent *ev, u16 timeout_ms)
{
    (void)timeout_ms;
    if (next_key == 0)
        return 0;
    memset(ev, 0, sizeof *ev);
    ev->type = SCR_EV_KEY;
    ev->key = next_key;
    next_key = 0;
    return 1;
}

/* ---- a trivial editor of one line ---- */

static char line[80];
static int len;
static int step;

static void insert(u16 key)
{
    if (len == 70)
        len = 0;
    line[len++] = (char)key;
}

static int letter;              /* changes what the window shows */

static void paint(TuiWin *w)
{
    int y, y1, width = tui_win_width(w);
    ScrAttr a = tui_attr(TR_TEXT);

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        if (y == 3) {
            tw_putn(w, 0, y, (const u8 *)line, len, a);
            tw_fill(w, len, y, width - len, 1, ' ', a);
        } else {
            tw_fill(w, 0, y, width, 1, (u8)('a' + (y + letter) % 26), a);
        }
    }
}

static int event(TuiWin *w, const TuiEvent *ev)
{
    if (ev->type != TUI_EV_CHAR)
        return 0;
    insert(ev->key);
    tui_win_invalidate(w, 0, 3, 0, 1);
    tui_win_cursor(w, len, 3, 1);
    return 1;
}

static const TuiWinClass editor = {
    "editor", KC_EDIT, MENU_DEMO, paint, event, NULL, NULL, NULL, NULL, NULL
};

/* ---- what is measured ---- */

static void key_kit(void)
{
    next_key = (u16)('a' + step++ % 26);
    tui_step(0);
}

/* The same insertion, drawing and flush without the kit. */
static void key_bare(void)
{
    ScrRect r;
    ScrAttr a = tui_attr(TR_TEXT);

    insert((u16)('a' + step++ % 26));
    r.x0 = 1;
    r.x1 = 79;
    r.y0 = 5;
    r.y1 = 6;
    scr_clip(&r);
    scr_putn(1, 5, (const u8 *)line, len, a);
    scr_fill(1 + len, 5, 78 - len, 1, ' ', a);
    scr_clip(NULL);
    scr_cursor(1 + len, 5, 1);
    scr_flush();
}

/* An editor keeps the status line and the scroll bar up to date as well. */
static void key_status(void)
{
    char buf[24];

    gus_fmt(buf, sizeof buf, "Ln 4 Col %d", len);
    tui_status_info(buf);
    key_kit();
}

static void key_bar(void)
{
    tui_win_vscroll(tui_win_active(), (u32)step, 5000);
    key_kit();
}

static void key_unbound(void)
{
    next_key = SK_F1 + 1;
    tui_step(0);
}

static void ticks(void)
{
    os_ticks();
}

static void switch_win(void)
{
    tui_cmd(CMD_WINDOW_NEXT, NULL);
    tui_update();
}

static u32 total[3];            /* opening, moving down, closing */
static u8 phase;
static u32 since;

/* Drives the menu's own loop, one phase each time it waits. */
static int menu_idle(void *ctx)
{
    u32 t = os_ticks();
    static const u16 keys[] = { SK_DOWN, SK_PF1 };

    (void)ctx;
    if (tui_modal() == NULL)
        return 0;
    total[phase] += t - since;
    next_key = keys[phase++];
    since = os_ticks();
    return 1;
}

static void menus(int times)
{
    int i;

    tui_idle_add(menu_idle, NULL);
    for (i = 0; i < times; i++) {
        phase = 0;
        next_key = SK_ALT | 'f';
        since = os_ticks();
        tui_step(0);
        total[2] += os_ticks() - since;
    }
    printf("  %-34s %8lu cycles\n", "open a pull-down of 10 lines",
           (unsigned long)(total[0] * 8000UL / (u32)times));
    printf("  %-34s %8lu cycles\n", "move its highlight",
           (unsigned long)(total[1] * 8000UL / (u32)times));
    printf("  %-34s %8lu cycles\n", "close it",
           (unsigned long)(total[2] * 8000UL / (u32)times));
}

static u32 measure(const char *what, void (*fn)(void), int times)
{
    u32 t, b;
    int i;

    tui_update();
    b = scr_bytes_out();
    t = os_ticks();
    for (i = 0; i < times; i++)
        fn();
    t = (os_ticks() - t) * 8000UL / (u32)times;
    b = scr_bytes_out() - b;
    printf("  %-34s %8lu cycles %6lu bytes\n", what, (unsigned long)t,
           (unsigned long)(b / (u32)times));
    return t;
}

/* All of a window painted in idle time. */
static void slices(TuiWin *w)
{
    u32 t, all = 0, most = 0;
    int n = 0;

    letter++;
    tui_win_later(w, 0, 0, 0, 0);
    while (tui_win_waiting(w)) {
        t = os_ticks();
        tui_paint_slice();
        t = os_ticks() - t;
        all += t;
        most = GUS_MAX(most, t);
        n++;
    }
    printf("  a window later: %d slices, %lu K cycles, the longest %lu K\n", n,
           (unsigned long)(all * 8), (unsigned long)(most * 8));
}

int main(int argc, char **argv)
{
    int i;
    ScrCaps caps;
    TuiWin *w;
    u32 a, b, c;

    os_init(argc, argv);
    if (mem_init(120000UL, 60000UL, 0) != GE_OK)
        return 1;
    scr_tty_caps("vt100", &caps);
    caps.baud = 38400UL;
    scr_tty_redirect(sink, NULL, &caps);
    drv = scr_drv_tty;
    drv.read = read_key;
    if (tui_init(&drv) != GE_OK)
        return 1;
    w = tui_win_open(&editor, "LETTER.GW", 0, 1, 80, 22, TW_DOC, NULL);
    c = measure("os_ticks()", ticks, 500);
    measure("tui_update, nothing to do", tui_update, 500);
    a = measure("insert a character, engine only", key_bare, 490);
    len = step = 0;
    b = measure("insert a character through the kit", key_kit, 490);
    printf("  kit overhead for a key: %ld cycles\n", (long)b - (long)a);
    printf("  of which reading the clock before waiting: %ld\n", (long)c);
    measure("the same with a new column number", key_status, 490);
    measure("the same with a new scroll position", key_bar, 490);
    measure("a key that does nothing", key_unbound, 490);
    for (i = 0; i < 4; i++)
        slices(w);
    menus(20);
    tui_win_place(w, 0, 1, 60, 15);
    tui_win_open(&editor, "REPORT.GW", 16, 7, 60, 15, TW_DOC, NULL);
    measure("switch between 60x15 windows", switch_win, 20);
    tui_shutdown();
    mem_shutdown();
    os_shutdown();
    return 0;
}
