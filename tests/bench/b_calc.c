/* b_calc.c -- cost of Calc on the CMMC-68 (8 cycles per microsecond): the
 * whole program below the terminal line, whose bytes are counted and thrown
 * away.
 *
 *     make build/cmmc/bench/b_calc, then run it with tools/rig/simrun.py in
 *     a directory that can be written, with GUSLIB and a HOME of its own.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "app_int.h"
#include "ca_ui.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &calc_module, &last_module };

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

/* ---- measuring ---- */

static u32 since, bytes;

static void start(void)
{
    bytes = scr_bytes_out();
    since = os_ticks();
}

static void show(const char *what, u32 ms, int times)
{
    printf("  %-44s %9lu cycles %5lu bytes\n", what,
           (unsigned long)(ms * 8000UL / (u32)times),
           (unsigned long)((scr_bytes_out() - bytes) / (u32)times));
    fflush(stdout);
}

static void stop(const char *what, int times)
{
    show(what, os_ticks() - since, times);
}

static CaWin *win;

static int cmd(u16 c, const char *arg)
{
    TuiArg a;
    int rc;

    memset(&a, 0, sizeof a);
    a.str = arg;
    rc = tui_cmd(c, &a);
    tui_update();
    return rc;
}

/* A key until what it changed at once is on the screen. */
static void press(u16 key)
{
    next_key = key;
    tui_step(0);
    tui_update();
}

/* The idle work that shows the rest: entry line, status line, results.
 * Returns the longest slice in ms. */
static u32 settle(void)
{
    u32 t = os_ticks(), now, most = 0;
    int more;

    do {                        /* one look at the clock, as in tui_run */
        more = ca_idle(NULL);
        if (win != NULL)
            more |= tui_win_class(win->win)->idle(win->win);
        tui_update();
        now = os_ticks();
        most = GUS_MAX(most, now - t);
        t = now;
    } while (more);
    return most;
}

/* A key many times: alone, and with the idle work behind each. */
static void keys(const char *what, u16 key, int times)
{
    u32 idle = 0, t, t0;
    int i;

    settle();
    start();
    for (i = 0; i < times; i++) {
        press(key);
        t = os_ticks();
        settle();
        idle += os_ticks() - t;
    }
    t0 = os_ticks() - since;
    show(what, t0 - idle, times);
    printf("  %-44s %9lu cycles\n", "    entry and status line behind it",
           (unsigned long)(idle * 8000UL / (u32)times));
}

/* ---- the sheets ---- */

static void put(CaEdit *e, u16 row, u16 col, const char *text)
{
    FmCell at;

    at.sheet = 0;
    at.row = row;
    at.col = (u8)col;
    if (ca_type(e, &at, text, NULL) != GE_OK)
        printf("  bad entry %s\n", text);
}

/* 20 columns by 100 rows: numbers and 1,000 formulas, chained down and to
 * the left. */
static void fill(Doc *doc)
{
    char s[40], a[4], p[4];
    CaEdit e;
    u16 r, c;

    ca_begin(&e, doc);
    for (r = 0; r < 100; r++)
        for (c = 0; c < 20; c++) {
            if (c % 2 == 0) {
                sprintf(s, (c & 2) ? "%d" : "%d.%02d", r * 7 + c,
                        (r * 13 + c) % 100);
            } else {
                fm_col_name((u16)(c - 1), a);
                fm_col_name((u16)(c > 1 ? c - 2 : 1), p);
                if (r == 0)
                    sprintf(s, "=%s1*2", a);
                else
                    sprintf(s, "=%s%d+%s%d", a, r + 1, p, r + (c > 1));
            }
            put(&e, r, c, s);
        }
    if (ca_end(&e) != GE_OK)
        printf("  no memory\n");
}

static void close_all(void)
{
    CaDoc *d;

    for (d = ca_docs; d != NULL; d = d->next) {                      /* nobody is there to be asked */
        d->asked = d->drop = 1;
        d->asked_rev = doc_revision(d->doc);
    }
    while (ca_wins != NULL)
        tui_win_close(ca_wins->win);
    win = NULL;
}

/* The file is in the system's cache and written out; its path is absolute as
 * from Desk. Time until the cells are on the screen and the lock is held. */
static void open_file(const char *path)
{
    static char abs[GUS_PATH_MAX];
    OsFile f = os_open(path, OS_RDWR);
    u32 most;
    int rc;

    if (f >= 0) {
        os_sync(f);
        os_close(f);
    }
    if (os_path_abs(abs, sizeof abs, path) != GE_OK)
        return;
    os_sleep(3000);
    tui_update();
    start();
    rc = app_open(abs);
    tui_update();
    stop("open 20x100 with 1,000 formulas, on the screen", 1);
    if (rc != GE_OK)
        printf("  %d\n", rc);
    win = ca_wins;
    start();
    press(SK_DOWN);
    stop("the first key after opening", 1);
    start();
    most = settle();
    stop("idle work after opening", 1);
    printf("  %-44s %9lu cycles\n", "    its longest slice",
           (unsigned long)(most * 8000UL));
}

/* The same without a look at the clock around each slice, which would cost
 * more than what surrounds the slice in the program. */
static void finish(void)
{
    int k = 0;

    /* the last of them do nothing */
    while (k < 8) {
        (void)tui_step(0);
        k = ca_calc_pending(win->d->b) ? 0 : k + 1;
    }
}

static void recalc(const char *what)
{
    u32 most;

    ca_calc_all(win->d->b);
    start();
    finish();
    stop(what, 1);
    ca_calc_all(win->d->b);
    most = settle();
    printf("  %-44s %9lu cycles\n", "    its longest slice",
           (unsigned long)(most * 8000UL));
}

/* Save: until it is said that the workbook is saved, and the file, which is
 * written in idle time once the user pauses. */
static void saving(void)
{
    u32 most = 0, n;

    ca_goto(win, 0, 0, 0);
    press('9');
    press(SK_ENTER);
    settle();
    start();
    if (cmd(CMD_FILE_SAVE, NULL) != GE_OK)
        printf("  not saved\n");
    stop("Save, until it says so", 1);
    os_sleep(1000);
    settle();
    start();
    while (doc_saving(win->d->doc)) {
        n = settle();
        most = GUS_MAX(most, n);
    }
    stop("the file, in idle time", 1);
    printf("  %-44s %9lu cycles\n", "    its longest slice",
           (unsigned long)(most * 8000UL));
}

/* A formula typed on, each key with the idle work behind it. */
static void formula(void)
{
    static const char text[] = "=MAX(B2,B3)";
    u32 key = 0, idle = 0, t;
    int i, k, n = 0;

    if (app_new("calc") != GE_OK)
        return;
    win = ca_wins;
    settle();
    for (i = 0; i < 10; i++) {
        ca_goto(win, 0, 0, 0);
        settle();
        for (k = 0; text[k]; k++) {
            t = os_ticks();
            press((u8)text[k]);
            key += os_ticks() - t;
            t = os_ticks();
            settle();
            if (k > 0) {
                idle += os_ticks() - t;
                n++;
            }
        }
        ca_line_cancel(win);
        settle();
    }
    printf("  %-44s %9lu cycles\n", "a key of =MAX(B2,B3)",
           (unsigned long)(key * 800UL / (u32)strlen(text)));
    printf("  %-44s %9lu cycles\n", "    what is shown behind it",
           (unsigned long)(idle * 8000UL / (u32)n));
    close_all();
}

/* A number that ten formulas read, and a total of these. */
static void entry(void)
{
    char s[20];
    CaEdit e;
    u32 key = 0, all = 0, kb = 0, ab = 0, b0;
    int i, k;

    if (app_new("calc") != GE_OK)
        return;
    win = ca_wins;
    ca_begin(&e, win->d->doc);
    put(&e, 0, 0, "5");
    for (i = 0; i < 10; i++) {
        sprintf(s, "=A1*%d", i + 1);
        put(&e, (u16)i, 1, s);
    }
    put(&e, 10, 1, "=SUM(B1:B10)");
    ca_end(&e);
    settle();
    press(SK_DOWN);                 /* takes the last message away */
    key = 0;
    for (i = 0; i < 20; i++) {
        ca_line_cancel(win);
        ca_goto(win, 0, 0, 0);
        settle();
        b0 = scr_bytes_out();
        since = os_ticks();
        press('1');
        key += os_ticks() - since;
        kb += scr_bytes_out() - b0;
    }
    printf("  %-44s %9lu cycles %5lu bytes\n", "first key of an entry",
           (unsigned long)(key * 400UL), (unsigned long)(kb / 20));
    key = kb = 0;
    start();
    for (i = 0; i < 20; i++)
        press((u16)('0' + i % 10));
    stop("the next keys", 20);
    ca_line_cancel(win);
    settle();
    for (i = 0; i < 10; i++) {
        ca_goto(win, 0, 0, 0);
        settle();
        for (k = 0; k < 3; k++)
            press((u16)('1' + (i + k) % 9));
        b0 = scr_bytes_out();
        since = os_ticks();
        press(SK_ENTER);
        key += os_ticks() - since;
        kb += scr_bytes_out() - b0;
        settle();
        all += os_ticks() - since;
        ab += scr_bytes_out() - b0;
    }
    bytes = scr_bytes_out() - kb;
    show("Enter: a number with 10 dependents and total", key, 10);
    bytes = scr_bytes_out() - ab;
    show("    until all of them are shown again", all, 10);
    close_all();
}

static void sorting(void)
{
    static CaSort how;
    char s[20];
    CaEdit e;
    FmRange r;
    u16 i, c;

    if (app_new("calc") != GE_OK)
        return;
    win = ca_wins;
    ca_begin(&e, win->d->doc);
    for (i = 0; i < 500; i++)
        for (c = 0; c < 6; c++) {
            if (c == 1)
                sprintf(s, "name %u", (unsigned)(i * 7919U % 500));
            else if (c == 5)
                sprintf(s, "=A%u*C%u", i + 1U, i + 1U);
            else
                sprintf(s, "%u", (unsigned)((i * 31U + c * 17U) % 977));
            put(&e, i, c, s);
        }
    ca_end(&e);
    settle();
    ca_range_set(&r, 0, 0, 0, 499, 5);
    how.keys = 1;
    how.key[0] = 0;
    start();
    tui_progress_begin("Sort", "Sorting ...");     /* as the command does */
    if (ca_sort(win->d->doc, &r, &how) != GE_OK)
        printf("  sort failed\n");
    tui_progress_end();
    tui_update();
    stop("sort 500 rows of 6 by a number", 1);
    how.key[0] = 1;
    start();
    tui_progress_begin("Sort", "Sorting ...");     /* as the command does */
    ca_sort(win->d->doc, &r, &how);
    tui_progress_end();
    tui_update();
    stop("sort them by a text", 1);
    settle();
    start();
    cmd(CMD_EDIT_UNDO, NULL);
    stop("undo it", 1);
    settle();
    close_all();
}

/* A large column of numbers, its sum, and memory. */
static void large(void)
{
    char s[20];
    CaEdit e;
    u32 t0;
    u16 i, c;

    if (app_new("calc") != GE_OK)
        return;
    win = ca_wins;
    t0 = mem_used();
    ca_begin(&e, win->d->doc);
    for (i = 0; i < 2000; i++)
        for (c = 0; c < 10; c++) {
            sprintf(s, c % 2 ? "%u" : "%u.5", (unsigned)(i + c));
            put(&e, i, c, s);
            if (e.rc != GE_OK) {
                printf("  full at row %u\n", (unsigned)i);
                break;
            }
            ca_flush(&e);
        }
    ca_end(&e);
    printf("  20,000 cells: %lu bytes in the sheet, heap grew by %lu\n",
           (unsigned long)ca_st_bytes(&ca_sheet(win->d->b, 0)->st),
           (unsigned long)(mem_used() - t0));
    settle();
    cmd(CMD_EDIT_GOTO, "L1");
    settle();
    ca_begin(&e, win->d->doc);
    put(&e, 0, 11, "=SUM(A1:A2000)");
    ca_end(&e);
    start();
    finish();
    stop("SUM over a column of 2,000 in 20,000 cells", 1);
    close_all();
}

int main(int argc, char **argv)
{
    ScrCaps caps;
    int i;

    os_init(argc, argv);
    if (mem_init(2500000UL, 1000000UL, 0) != GE_OK)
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
    if (app_module_use(&calc_module) != GE_OK || app_new("calc") != GE_OK)
        return 1;
    win = ca_wins;
    start();
    fill(win->d->doc);
    stop("enter 2,000 cells, each", 2000);
    printf("  %lu cells, %lu bytes\n",
           (unsigned long)ca_sheet(win->d->b, 0)->st.cells,
           (unsigned long)ca_st_bytes(&ca_sheet(win->d->b, 0)->st));
    settle();
    start();
    i = cmd(CMD_FILE_SAVEAS, "b.gc");
    stop("save 20x100 with 1,000 formulas", 1);
    if (i != GE_OK)
        printf("  %d\n", i);
    close_all();
    open_file("b.gc");
    recalc("calculate it all (F9), shown");
    keys("cursor down, within the window", SK_DOWN, 10);
    keys("cursor right", SK_RIGHT, 5);
    keys("cursor left", SK_LEFT, 5);
    ca_goto(win, 17, 0, 0);
    keys("scroll a row", SK_DOWN, 20);
    keys("page down", SK_PGDN, 3);
    keys("page up", SK_PGUP, 3);
    ca_goto(win, 17, 6, 0);
    keys("scroll a column", SK_RIGHT, 8);
    saving();
    close_all();
    entry();
    formula();
    sorting();
    large();
    tui_shutdown();
    return 0;
}
