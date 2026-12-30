/* b_show.c -- Show on the CMMC-68 (8 cycles per microsecond) against the
 * budgets of docs/spec.md: what the user waits for. The whole program below the
 * terminal line, whose bytes are counted and thrown away.
 *
 *     make build/cmmc/bench/b_show, then run it with tools/rig/simrun.py in a
 *     directory that can be written, with GUSLIB and a HOME of its own.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "app_int.h"
#include "gusscr.h"
#include "sh_int.h"
#include "scr_int.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

#define SLIDES 50
#define L1 200UL                /* K cycles */
#define L2 2400UL
#define OPEN 8000UL
#define PAGE 16000UL
#define SLICE 160UL

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &write_module, &show_module, &last_module
};

/* ---- the serial driver with keys that arrive without system calls ----
 * The bytes for the line are counted and thrown away. */

static void sink(const u8 *data, u16 n)
{
    (void)data;
    (void)n;
}

static ScrDriver drv;
static u16 next_key;
static const u16 *script;       /* keys for a dialog, which has a loop of its */
static u32 lap[6];              /* own; when it asked for each */
static u16 laps;

static int read_key(ScrEvent *ev, u16 timeout_ms)
{
    (void)timeout_ms;
    if (script != NULL && *script != 0) {
        lap[laps++] = os_ticks();
        next_key = *script++;
    }
    if (next_key == 0)
        return 0;
    memset(ev, 0, sizeof *ev);
    ev->type = SCR_EV_KEY;
    ev->key = next_key;
    next_key = 0;
    return 1;
}

/* ---- measuring ---- */

/* A profiling emulator starts and stops at these two addresses: around what
 * has the first argument of the program in its name. "pieces" lists the slow
 * pieces of the print jobs. */
volatile int prof_marks;
#ifdef __GNUC__
__attribute__((noinline))
#endif
void sim_on(void)
{
    prof_marks++;
}

#ifdef __GNUC__
__attribute__((noinline))
#endif
void sim_off(void)
{
    prof_marks += 2;
}

static const char *profile = "none", *name;
static int each;                /* list the slow pieces */
static u32 since, bytes, slowest;

static void start(const char *what)
{
    name = what;
    bytes = scr_bytes_out();
    since = os_ticks();
    if (strstr(what, profile) != NULL)
        sim_on();
}

static void show(const char *what, u32 ms, u16 times, u32 budget)
{
    const u32 k = ms * 8 / times;

    printf("%-42s %6lu K of %5lu K %6lu bytes%s\n", what, (unsigned long)k,
           (unsigned long)budget,
           (unsigned long)((scr_bytes_out() - bytes) / times),
           k > budget ? "  MISSED" : "");
    fflush(stdout);
    bytes = scr_bytes_out();
}

static void stop(u16 times, u32 budget)
{
    if (strstr(name, profile) != NULL)
        sim_off();
    show(name, os_ticks() - since, times, budget);
}

/* A key until what it changed at once is on the screen. */
static void press(u16 key)
{
    next_key = key;
    tui_step(0);
    tui_update();
}

static void presses(const char *what, u16 key, u16 times, u32 budget)
{
    u16 i;

    start(what);
    for (i = 0; i < times; i++)
        press(key);
    stop(times, budget);
}

static int run_cmd(u16 cmd, i32 num)
{
    TuiArg a;
    int rc;

    memset(&a, 0, sizeof a);
    a.num = num;
    a.has_num = num != 0;
    rc = tui_cmd(cmd, &a);
    tui_update();
    return rc;
}

static void timed(const char *what, u16 cmd, i32 num)
{
    start(what);
    run_cmd(cmd, num);
    stop(1, L2);
}

/* All idle work there is now; remembers the slowest slice, painting what it
 * changed included. */
static void rest(void)
{
    u32 t;
    TuiWin *w;
    int busy;
    u16 n = 1;

    slowest = 0;
    if (wr_wins != NULL)
        (void)tui_settled();     /* a pause */
    do {
        t = os_ticks();
        busy = wr_idle(NULL);
        w = tui_win_active();
        if (w != NULL && tui_win_class(w)->idle != NULL)
            busy |= tui_win_class(w)->idle(w);
        tui_update();
        t = os_ticks() - t;
        slowest = GUS_MAX(slowest, t);
        if (each && t * 8 > SLICE)
            printf("slice %u: %lu K\n", (unsigned)n, (unsigned long)t * 8);
        n++;
    } while (busy);
}

static void slice(const char *what)
{
    start(what);
    rest();
    if (strstr(name, profile) != NULL)
        sim_off();
    show(what, slowest, 1, SLICE);
}

static void make_deck(const char *path)
{
    static const char *const layouts[] = {
        "slide", "slide", "slide-two", "slide", "slide-table"
    };
    static char buf[1200];
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    u16 i, k, n;

    n = gus_fmt(buf, sizeof buf, "%%gus show 1\n%%title Annual report\n");
    os_write(f, buf, n);
    for (i = 0; i < SLIDES; i++) {
        n = gus_fmt(buf, sizeof buf, "@%s Results of region %u\n",
                    i == 0 ? "slide-title" : layouts[i % 5],
                    (unsigned)i + 1);
        for (k = 0; k < 6; k++)
            if (i % 5 == 4)
                n = (u16)(n + gus_fmt(buf + n, (u16)(sizeof buf - n),
                                      "@%s Quarter %u\t%u\t%u\n",
                                      k ? "tr" : "th", k, 100U * k + i,
                                      37U * k));
            else
                n = (u16)(n + gus_fmt(buf + n, (u16)(sizeof buf - n),
                                      "@%s Orders for \\b{item %u} grew more "
                                      "than anybody had expected\n",
                                      k % 3 == 2 ? "li2" : "li",
                                      (unsigned)k));
        n = (u16)(n + gus_fmt(buf + n, (u16)(sizeof buf - n),
                              "@note Say that the figures for the last month "
                              "are not final, and thank the people in the "
                              "warehouse for their work.\n"));
        os_write(f, buf, n);
    }
    os_close(f);
}

static ShWin *win(void)
{
    return (ShWin *)(void *)wr_wins;
}

static void editing(void)
{
    static const char text[] = "abcde fgh";
    ShSlide s;
    u16 i;

    sh_slide(sh_deck(win()), 20, &s);
    ed_goto(win()->w.v, tx_para_end(win()->w.d->tx->text, s.body));
    rest();
    start("a character in the outline");
    for (i = 0; i < 54; i++)
        press((u8)text[i % 9]);
    stop(54, L1);
    slice("  slowest idle slice behind it");
    presses("cursor down", SK_DOWN, 10, L1);
    rest();
    presses("cursor down, scrolling", SK_DOWN, 20, L1);
    rest();
    press(SK_END);
    presses("Enter", SK_ENTER, 1, L1);
    slice("  slowest idle slice behind it");
    presses("Tab, a level lower", SK_TAB, 1, L1);
    press(SK_BKSP);
    rest();
}

/* A command that asks: until the dialog is there, for each key in it, and
 * for the last one until its effect can be seen. At most 5 keys. */
static void picker(const char *what, u16 cmd, const u16 *keys)
{
    u16 i;

    laps = 0;
    script = keys;
    start(what);
    run_cmd(cmd, 0);
    script = NULL;
    lap[laps] = os_ticks();
    if (strstr(name, profile) != NULL)
        sim_off();
    show(what, lap[0] - since, 1, L2);
    for (i = 1; i < laps; i++)
        show("  a key in it", lap[i] - lap[i - 1], 1, L1);
    show("  the last key, and what it does", lap[laps] - lap[laps - 1], 1, L2);
    rest();
}

static void pickers(void)
{
    static const u16 cancel[] = { SK_ESC, 0 };
    static const u16 choose[] = { SK_DOWN, SK_DOWN, SK_ENTER, 0 };
    static const u16 theme[] = { SK_TAB, SK_DOWN, SK_DOWN, SK_ENTER, SK_ENTER,
                                 0 };

    timed("to the slide view", CMD_SHOW_SLIDE, 0);
    rest();
    picker("pick a layout", CMD_SHOW_LAYOUT, choose);
    run_cmd(CMD_EDIT_UNDO, 0);
    rest();
    picker("pick a theme (deck setup)", CMD_SHOW_SETUP, theme);
    run_cmd(CMD_EDIT_UNDO, 0);
    rest();
    picker("the chart dialog", CMD_SHOW_CHART, cancel);
    picker("the print dialog", CMD_FILE_PRINT, cancel);
    picker("the export dialog", CMD_FILE_EXPORT, cancel);
    run_cmd(CMD_SHOW_OUTLINE, 0);
    rest();
}

static void commands(void)
{
    u16 i;

    timed("New Slide", CMD_SHOW_NEW, 0);
    timed("Undo", CMD_EDIT_UNDO, 0);
    rest();
    timed("Slide Up", CMD_SHOW_UP, 0);
    rest();
    timed("Undo", CMD_EDIT_UNDO, 0);
    rest();
    timed("from the outline to the slide", CMD_SHOW_SLIDE, 0);
    rest();
    presses("the next slide in the slide view", SK_DOWN, 5, L2);
    timed("to the list", CMD_SHOW_LIST, 0);
    rest();
    press(SK_HOME);
    rest();
    presses("cursor down in the list", SK_DOWN, 1, L1);
    slice("  the slide next to it, in idle time");
    press(SK_END);
    rest();
    press(SK_HOME);
    rest();
    for (i = 1; i < 23; i++)
        press(SK_DOWN);
    rest();
    presses("cursor down in the list, scrolling", SK_DOWN, 1, L1);
    rest();
    timed("back to the outline", CMD_SHOW_OUTLINE, 0);
    rest();
}

static void presenting(void)
{
    u16 i;
    u32 most = 0, t;

    timed("presenting begins", CMD_SHOW_PRESENT, 0);
    slice("  slowest idle slice (2nd terminal)");
    presses("the next slide, its title", SK_PGDN, 1, L2);
    presses("a step", ' ', 4, L2);
    start("the next slide, mean of 30");
    for (i = 0; i < 30; i++) {
        t = os_ticks();
        press(SK_PGDN);
        t = os_ticks() - t;
        most = GUS_MAX(most, t);
    }
    stop(30, L2);
    show("  the slowest of them", most, 1, L2);
    presses("back to a complete slide", SK_BKSP, 1, L2);
    timed("to slide 45", CMD_SHOW_GOTO, 45);
    timed("the end", CMD_SHOW_END, 0);
    rest();
    /* The file for the second terminal is there now. */
    timed("presenting again", CMD_SHOW_PRESENT, 0);
    slice("  slowest idle slice, the file being there");
    timed("the end again", CMD_SHOW_END, 0);
    rest();
}

/* ---- paper ---- */

static void print(const char *what, int form, const PrDriver *to)
{
    static u8 buf[2048];
    WrDoc *d = win()->w.d;
    WrOutput o;
    OsFile f = os_open("out.prn", OS_WR | OS_CREATE | OS_TRUNC);
    IoWr w;
    void *job;
    u32 t, slow = 0;
    u16 pieces = 0, over = 0;
    int rc;

    memset(&o, 0, sizeof o);
    o.form = (u8)form;
    o.copies = 1;
    io_wr_file(&w, f, buf, sizeof buf);
    start(what);
    rc = sh_printer.begin(&job, d->tx, d->sheet, "", &o, to, &w);
    if (rc != GE_OK) {
        printf("%s: error %d\n", what, rc);
        return;
    }
    do {
        t = os_ticks();
        rc = sh_printer.step(job, 1);
        t = os_ticks() - t;
        slow = GUS_MAX(slow, t);
        pieces++;
        if (t * 8 > SLICE) {
            over++;
            if (each)
                printf("piece %u: %lu K\n", (unsigned)pieces,
                       (unsigned long)t * 8);
        }
    } while (rc == GE_BUSY);
    stop(sh_printer.pages(job), PAGE);
    show("  its slowest piece", slow, 1, SLICE);
    printf("  pieces: %u, over the budget: %u\n", (unsigned)pieces,
           (unsigned)over);
    sh_printer.end(job);
    os_close(f);
}

int main(int argc, char **argv)
{
    ScrCaps caps;

    if (argc > 1)
        profile = argv[1];
    each = strcmp(profile, "pieces") == 0;
    os_init(argc, argv);
    if (mem_init(1500000UL, 100000UL, 0) != GE_OK)
        return 1;
    while (mem_warm())
        ;
    scr_tty_caps("vt100", &caps);
    caps.cols = 80;
    caps.rows = 24;
    caps.baud = 19200;
    scr_tty_redirect(sink, NULL, &caps);
    drv = scr_drv_tty;
    drv.read = read_key;
    if (tui_init(&drv) != GE_OK)
        return 1;
    app_apply_look();
    if (app_module_use(&show_module) != GE_OK)
        return 1;
    make_deck("bench.gs");
    /* Once before, so that program and file are in memory. */
    if (app_open("bench.gs") != GE_OK)
        return 1;
    tui_update();
    rest();
    run_cmd(CMD_WINDOW_CLOSE, 0);
    start("open a deck of 50 slides");
    app_open("bench.gs");
    tui_update();
    stop(1, OPEN);
    slice("  slowest idle slice behind it");
    editing();
    commands();
    presenting();
    pickers();
    print("a slide as PostScript", SF_SLIDES, &pr_drv_ps);
    print("a slide as PDF", SF_SLIDES, &pr_drv_pdf);
    print("a page of handouts with 6", SF_HAND6, &pr_drv_ps);
    print("a notes page", SF_NOTES, &pr_drv_ps);
    print("a slide for a line printer", SF_SLIDES, &pr_drv_text);
    tui_shutdown();
    return 0;
}
