/* scr_lin.c -- the driver of linear mode (TK-15): output that is only ever
 * added to, for screen readers and braille displays.
 *
 * What the engine wants shown is dropped: the kit paints into the virtual
 * screen as always, and tui_lin.c tells in words what matters of it, through
 * scr_lin_text() and its companions. Nothing but text, CR, LF, BS and BEL is
 * sent. Input is that of the terminal, or on DOS of the PC's keyboard; output
 * there goes through DOS, which every screen reader listens to.
 */
#include "gus.h"
#include "gusscr.h"
#include "gusos.h"
#include "guschar.h"
#include "scr_int.h"
#include <string.h>

static u8 on_pc;

static void raw(const char *s, u16 n)
{
    if (on_pc)
        os_write(OS_STDOUT, s, n);
    else
        scr_tty_raw((const u8 *)s, n);
}

void scr_lin_text(const char *s, int n)
{
    u8 c;

    for (; n > 0; n--, s++) {
        c = (u8)*s;
        if (c < 32)
            c = (u8)scr_sg_ascii[c];
        if (c < 128)
            raw((char *)&c, 1);
        else if (on_pc) {
            /* A picture for a control code would act as the code. */
            c = scr_out[c - 128] < 32 ? ch_like(c) : scr_out[c - 128];
            raw((char *)&c, 1);
        } else {
            scr_tty_char(c);
        }
    }
}

void scr_lin_back(int n)
{
    while (n-- > 0)
        raw("\b", 1);
}

void scr_lin_newline(void)
{
    raw("\r\n", 2);
}

/* ---- the driver ---- */

static int l_open(ScrCaps *caps)
{
    int r;

    scr_tty_mute = 1;
    r = scr_drv_tty.open(caps);
    on_pc = (u8)(r == GE_UNSUPPORTED);
    if (on_pc) {
        memset(caps, 0, sizeof *caps);
        caps->cols = 80;
        caps->rows = 25;
        caps->pc_keys = 1;
        caps->keys = SCR_K_LONG;
        scr_chars_pc();
    } else if (r != GE_OK) {
        scr_tty_mute = 0;
        return r;
    }
    caps->mouse = 0;
    caps->baud = 0;             /* the engine must not save bytes */
    return GE_OK;
}

static void l_flush(void)
{
    if (!on_pc)
        scr_drv_tty.flush();
}

static void l_close(void)
{
    scr_lin_newline();
    l_flush();
    if (!on_pc)
        scr_drv_tty.close();
    scr_tty_mute = 0;
}

static void l_put(int x, int y, const ScrCell *cells, int n)
{
    (void)x;
    (void)y;
    (void)cells;
    (void)n;
}

static void l_clear(ScrAttr fill)
{
    (void)fill;
}

static void l_cursor(int x, int y, int shape)
{
    (void)x;
    (void)y;
    (void)shape;
}

static void l_bell(void)
{
    raw("\a", 1);
}

static int l_read(ScrEvent *ev, u16 timeout_ms)
{
    return (on_pc ? scr_drv_pc.read : scr_drv_tty.read)(ev, timeout_ms);
}

const ScrDriver scr_drv_lin = {
    "linear", l_open, l_close, l_put, NULL, l_clear, l_cursor, l_flush,
    l_bell, l_read
};
