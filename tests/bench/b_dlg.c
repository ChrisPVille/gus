/* b_dlg.c -- cost of dialogs on the CMMC-68 (8 cycles per microsecond), on
 * a VT100 with the output thrown away. The time of the serial line is not
 * in it: see the bytes.
 *
 *     make build/cmmc/bench/b_dlg, then run it with tools/rig/simrun.py
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "tui_int.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

#define BURST 201               /* the field takes 255 */

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    (void)n;
}

/* The serial driver, with keys that arrive without system calls. */
static ScrDriver drv;
static u16 next_key;
static int burst;               /* characters to type without a pause */
static u32 burst_ms;

static int read_key(ScrEvent *ev, u16 timeout_ms)
{
    (void)timeout_ms;
    if (burst > 0) {
        if (burst == BURST)
            burst_ms = os_ticks();
        if (--burst == 0)
            burst_ms = os_ticks() - burst_ms;
        memset(ev, 0, sizeof *ev);
        ev->type = SCR_EV_KEY;
        ev->key = (u16)('a' + burst % 26);
        return 1;
    }
    if (next_key == 0)
        return 0;
    memset(ev, 0, sizeof *ev);
    ev->type = SCR_EV_KEY;
    ev->key = next_key;
    next_key = 0;
    return 1;
}

/* ---- keys for a modal loop, each measured until it waits again ---- */

#define MAX_KEYS 16

static const u16 *keys;
static int nkeys, at;
static u32 since, bytes;
static u32 ms[MAX_KEYS + 2], out[MAX_KEYS + 2];

static void lap(void)
{
    ms[at] += os_ticks() - since;
    out[at] += scr_bytes_out() - bytes;
}

static void start(void)
{
    bytes = scr_bytes_out();
    since = os_ticks();
}

static int typing;

static int feed(void *ctx)
{
    (void)ctx;
    if (tui_modal() == NULL)
        return 0;
    if (typing) {
        if (burst_ms == 0)
            burst = BURST;
        else
            next_key = SK_ESC;
        return 1;
    }
    if (at >= nkeys)
        return 0;
    lap();
    next_key = keys[at++];
    start();
    return 1;
}

static void show(const char *what, int i, int times)
{
    printf("  %-40s %8lu cycles %5lu bytes\n", what,
           (unsigned long)(ms[i] * 8000UL / (u32)times),
           (unsigned long)(out[i] / (u32)times));
}

/* Lap 0 opens the dialog, lap i is key i, the last one closes it. */
static void run(void (*fn)(void), const u16 *k, int n, int times)
{
    int i;

    memset(ms, 0, sizeof ms);
    memset(out, 0, sizeof out);
    keys = k;
    nkeys = n;
    for (i = 0; i < times; i++) {
        at = 0;
        start();
        fn();
        tui_update();
        lap();
    }
}

static void message(void)
{
    tui_msgbox("Close", "LETTER.GW has been changed.\n"
               "Save it before closing?", TUI_MB_YESNOCANCEL);
}

static void prompt(void)
{
    static char buf[260];

    buf[0] = 0;
    tui_prompt("Rename", "&New name:", buf, sizeof buf);
}

static void eight(void)
{
    TuiDlg *d = tui_dlg_create(DLG_TEST_EIGHT, NULL, NULL);

    tui_dlg_run(d);
    tui_dlg_free(d);
}

static void paint(TuiWin *w)
{
    int y, y1;

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++)
        tw_fill(w, 0, y, tui_win_width(w), 1, (u8)('a' + y),
                tui_attr(TR_TEXT));
}

static const TuiWinClass plain = {
    "plain", KC_EDIT, MENU_DEMO, paint, NULL, NULL, NULL, NULL, NULL, NULL
};

int main(int argc, char **argv)
{
    static const u16 esc[] = { SK_ESC };
    static const u16 filter[] = { 'w', 'i', 'n', 'd', SK_BKSP, SK_ESC };
    ScrCaps caps;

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
    tui_win_open(&plain, "LETTER.GW", 0, 1, 80, 22, TW_DOC, NULL);
    tui_update();
    tui_idle_add(feed, NULL);

    run(message, esc, 1, 10);
    show("open a message box", 0, 10);
    show("close it", 1, 10);
    run(eight, esc, 1, 10);
    show("open a 50x12 dialog with 7 controls", 0, 10);
    show("close it", 1, 10);
    /* One character in twelve or so moves the text in the field on. */
    typing = 1;
    prompt();
    printf("  %-40s %8lu cycles\n", "type a character in a field",
           (unsigned long)(burst_ms * 8000UL / (BURST - 1)));
    typing = 0;
    run(tui_palette, filter, 6, 5);
    printf("  (%u commands)\n", (unsigned)tui_cmd_count());
    show("open the palette", 0, 5);
    show("filter by the first character", 1, 5);
    show("by the second", 2, 5);
    show("by the third", 3, 5);
    show("by the fourth", 4, 5);
    show("take one away", 5, 5);
    /* The rest of the list follows in idle slices, so the laps above end
     * when the first rows are shown. Here they end when all is found. */
    tui_pal_slice = 0xFFFF;
    run(tui_palette, filter, 6, 5);
    show("open the palette, whole list", 0, 5);
    show("filter by the first character, whole", 1, 5);
    show("by the second, whole", 2, 5);
    show("take one away, whole", 5, 5);
    tui_shutdown();
    mem_shutdown();
    os_shutdown();
    return 0;
}
