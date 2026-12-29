/* b_desk.c -- time to the first screen and the work of Desk on the CMMC-68
 * (8 cycles per microsecond), on a VT100 with the output thrown away.
 *
 *     make build/cmmc/bench/b_desk, then run it with tools/rig/simrun.py in
 *     a directory that can be written. HOME should be a new one there.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "app_int.h"
#include "desk_int.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &view_module, &last_module
};

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    (void)n;
}

static u32 since;

static void start(void)
{
    since = os_ticks();
}

static void stop(const char *what, int times)
{
    u32 t = os_ticks() - since;

    printf("  %-38s %8lu cycles %6lu ms\n", what,
           (unsigned long)(t * 8000UL / (u32)times),
           (unsigned long)(t / (u32)times));
}

static void command(u16 cmd, const char *arg)
{
    TuiArg a;

    memset(&a, 0, sizeof a);
    a.str = arg;
    tui_cmd(cmd, arg != NULL ? &a : NULL);
    tui_update();
}

/* Lets the file manager finish what it does while idle: until then the last
 * row of a pane says "Reading...". */
static void idle(void)
{
    int x, busy;

    do {
        tui_step(0);
        busy = 0;
        for (x = 0; x < 80; x++)
            busy |= scr_cell(x, 22)->ch == 'R';
    } while (busy);
}

/* The rest of the idle work: sizes and dates, and warming the memory, which
 * is done long before anyone has read a screen. */
static void settle(void)
{
    while (dk_files_busy())
        tui_step(0);
    tui_update();
}

static void make_files(void)
{
    static char block[1024];
    char name[24];
    OsFile f;
    int i;

    os_mkdir("hundred");
    for (i = 0; i < 100; i++) {
        gus_fmt(name, sizeof name, "hundred/file%02d.x%d", i * 37 % 100, i % 7);
        f = os_open(name, OS_WR | OS_CREATE | OS_TRUNC);
        os_close(f);
    }
    for (i = 0; i < 1024; i++)
        block[i] = (char)(i % 64 == 63 ? '\n' : 'a' + i % 26);
    f = os_open("big.txt", OS_WR | OS_CREATE | OS_TRUNC);
    for (i = 0; i < 100; i++)
        os_write(f, block, sizeof block);
    os_close(f);
}

int main(int argc, char **argv)
{
    ScrCaps caps;
    u32 begin;
    int i;

    os_init(argc, argv);
    begin = since = os_ticks();
    if (mem_init(os_mem_budget(), 60000UL, 0) != GE_OK)
        return 1;
    stop("mem_init of the whole budget", 1);
    scr_tty_caps("vt100", &caps);
    caps.baud = 38400UL;
    scr_tty_redirect(sink, NULL, &caps);
    start();
    if (app_start(&scr_drv_tty) != GE_OK)
        return 1;
    stop("app_start: settings, kit, home window", 1);
    since = begin;
    stop("both", 1);
    printf("  %lu bytes for the first screen\n",
           (unsigned long)scr_bytes_out());
    make_files();
    while (mem_warm())
        ;

    start();
    command(CMD_DESK_FILES, NULL);
    stop("open the file manager", 1);
    settle();
    start();
    command(CMD_FILES_GOTO, "hundred");
    stop("enter a directory of 100 files", 1);
    idle();
    tui_update();
    stop("the same until all names are shown", 1);
    settle();
    stop("the same until all is read", 1);
    start();
    for (i = 0; i < 10; i++)
        command(CMD_EDIT_DOWN, NULL);
    stop("move the highlight", 10);
    start();
    for (i = 0; i < 10; i++)
        command(CMD_FILES_OTHER, NULL);
    stop("switch panes", 10);
    start();
    command(CMD_FILES_SORT_EXT, NULL);
    stop("sort 100 files", 1);
    start();
    desk_view("big.txt");
    tui_update();
    stop("view a text of 100 KB", 1);
    start();
    for (i = 0; i < 10; i++)
        command(CMD_EDIT_PAGEDOWN, NULL);
    stop("next page", 10);
    start();
    for (i = 0; i < 10; i++)
        command(CMD_EDIT_DOWN, NULL);
    stop("next line", 10);
    start();
    command(CMD_EDIT_BOTTOM, NULL);
    stop("end of the text", 1);
    start();
    for (i = 0; i < 6; i++)
        command(CMD_WINDOW_NEXT, NULL);
    stop("switch windows", 6);
    tui_shutdown();
    app_reset();
    mem_shutdown();
    os_shutdown();
    return 0;
}
