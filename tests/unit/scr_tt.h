/* scr_tt.h -- for tests: the serial terminal driver writing to a virtual
 * terminal. Include after gtest.h. */
#ifndef SCR_TT_H
#define SCR_TT_H

#include "gusscr.h"
#include "scr_int.h"
#include "guschar.h"

static VTerm tt_vt;
static u8 tt_set;               /* CH_* of both sides; 0: what the type has */

static void tt_sink(const u8 *bytes, u16 n)
{
    vterm_feed(&tt_vt, bytes, n);
}

/* Starts the engine on a virtual terminal of the named type. */
static int tt_open(const char *type, int cols, int rows)
{
    ScrCaps caps;

    scr_tty_caps(type, &caps);
    caps.cols = (u8)cols;
    caps.rows = (u8)rows;
    caps.baud = 9600;           /* what only a slow line is worth */
    if (vterm_init(&tt_vt, cols, rows) != GE_OK)
        return 0;
    vterm_type(&tt_vt, type);
    if (tt_set != CH_AUTO)
        tt_vt.set = caps.charset = tt_set;
    scr_tty_redirect(tt_sink, NULL, &caps);
    if (scr_init(&scr_drv_tty) == GE_OK)
        return 1;
    vterm_free(&tt_vt);
    return 0;
}

static void tt_close(void)
{
    scr_shutdown();
    scr_tty_redirect(NULL, NULL, NULL);
    vterm_free(&tt_vt);
}

#endif
