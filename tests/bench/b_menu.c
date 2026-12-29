/* b_menu.c -- cost of opening the File menu of Write on the CMMC-68, with
 * Write alone and with every module of the program in use: it must not grow
 * with the modules and commands there are.
 *
 *     make build/cmmc/bench/b_menu, then run it with tools/rig/simrun.py in
 *     a directory that can be written, with GUSLIB and a HOME of its own.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "app_int.h"
#include "guscal.h"
#include "guscalc.h"
#include "guscards.h"
#include "gusdesk.h"
#include "gusnotes.h"
#include "gusplan.h"
#include "gusshow.h"
#include "guswrite.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

#define TIMES 8

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &write_module, &calc_module, &notes_module, &cards_module,
    &cal_module, &show_module, &plan_module, &view_module, &last_module
};

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    (void)n;
}

static ScrDriver drv;
static int menu_open;           /* 2: being measured, 1: one more Esc */
static u32 since, spent;

/* For a profiling emulator, which counts between their addresses. */
void sim_on(void);
void sim_off(void);
static volatile int marks;

void sim_on(void)
{
    marks++;
}

void sim_off(void)
{
    marks--;
}

static int read_key(ScrEvent *ev, u16 timeout_ms)
{
    (void)timeout_ms;
    if (menu_open == 0)
        return 0;
    if (menu_open == 2) {
        sim_off();
        spent += os_ticks() - since;
    }
    menu_open--;
    memset(ev, 0, sizeof *ev);
    ev->type = SCR_EV_KEY;
    ev->key = SK_ESC;
    return 1;
}

static void menu(const char *what)
{
    u32 bytes = 0, b;
    int i;

    spent = 0;
    for (i = 0; i <= TIMES; i++) {
        if (i == 1)             /* the first one loads what the others have */
            spent = 0;
        b = scr_bytes_out();
        menu_open = 2;
        since = os_ticks();
        sim_on();
        tui_menu_bar('f');
        bytes = scr_bytes_out() - b;
    }
    printf("  %-42s %9lu cycles %5lu bytes\n", what,
           (unsigned long)(spent * 8000UL / TIMES), (unsigned long)bytes);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    ScrCaps caps;
    int i;

    if (os_init(argc, argv) != GE_OK ||
        mem_init(2500000UL, 1000000UL, 0) != GE_OK)
        return 1;
    scr_tty_caps("vt100", &caps);
    caps.baud = 19200;
    scr_tty_redirect(sink, NULL, &caps);
    drv = scr_drv_tty;
    drv.read = read_key;
    if (tui_init(&drv) != GE_OK)
        return 1;
    app_apply_look();
    while (mem_warm())
        ;
    if (app_new("write") != GE_OK)
        return 1;
    tui_update();
    menu("the File menu, Write alone");
    for (i = 0; gus_modules[i]->name != NULL; i++)
        if (app_module_use(gus_modules[i]) != GE_OK)
            return 1;
    menu("with every module in use");
    tui_shutdown();
    mem_shutdown();
    return 0;
}
