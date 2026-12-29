/* b_scr.c -- cost of the screen engine and the serial driver on the CMMC-68
 * (8 cycles per microsecond), with the output thrown away.
 *
 *     make build/cmmc/bench/b_scr, then run it with tools/rig/simrun.py
 */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include <stdio.h>

#define DEF SCR_ATTR(0x07, 0)

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    (void)n;
}

static int step;

/* Typing along a line; the cursor follows. */
static void key_end(void)
{
    int x = step % 78;

    scr_put(x, 10, (u8)('a' + (step + step / 78) % 26), DEF);
    scr_cursor(x + 1, 10, 1);
    scr_flush();
    step++;
}

/* Typing in the middle of a full line: everything after it moves. */
static void key_middle(void)
{
    static u8 row[80];
    int i;

    for (i = 79; i > 20; i--)
        row[i] = row[i - 1];
    row[20] = (u8)('a' + step % 26);
    for (i = 0; i < 80; i++)
        if (row[i] == 0)
            row[i] = (u8)('A' + i % 26);
    scr_putn(0, 12, row, 80, DEF);
    scr_cursor(21, 12, 1);
    scr_flush();
    step++;
}

static void draw_page(void)
{
    u8 row[80];
    int x, y;

    for (y = 0; y < 24; y++) {
        for (x = 0; x < 80; x++)
            row[x] = (u8)('A' + ((x + y + step) & 31));
        scr_putn(0, y, row, 80, DEF);
    }
    step++;
}

static void page_draw_only(void)
{
    draw_page();
}

static void page(void)
{
    draw_page();
    scr_flush();
}

static void repaint(void)
{
    scr_invalidate();
    scr_flush();
}

static void scroll(void)
{
    scr_scroll(2, 21, 1, DEF);
    scr_fill(0, 21, 80, 1, (u8)('a' + step % 26), DEF);
    scr_flush();
    step++;
}

static void nothing(void)
{
    scr_flush();
}

static void measure(const char *what, void (*fn)(void), int times)
{
    u32 t, b;
    int i;

    scr_flush();
    b = scr_bytes_out();
    t = os_ticks();
    for (i = 0; i < times; i++)
        fn();
    t = os_ticks() - t;
    b = scr_bytes_out() - b;
    printf("  %-30s %8lu cycles %6lu bytes\n", what,
           (unsigned long)(t * 8000UL / (u32)times),
           (unsigned long)(b / (u32)times));
}

int main(int argc, char **argv)
{
    static const char *const types[] = { "vt100", "vt102", "xterm" };
    ScrCaps caps;
    u16 i;

    os_init(argc, argv);
    if (mem_init(120000UL, 60000UL, 0) != GE_OK)
        return 1;
    for (i = 0; i < GUS_COUNT(types); i++) {
        scr_tty_caps(types[i], &caps);
        scr_tty_redirect(sink, NULL, &caps);
        if (scr_init(&scr_drv_tty) != GE_OK)
            return 1;
        printf("%s\n", types[i]);
        measure("flush, nothing changed", nothing, 500);
        measure("key at the end of a line", key_end, 500);
        draw_page();
        measure("key in the middle of a line", key_middle, 50);
        measure("drawing 80x24 cells", page_draw_only, 10);
        measure("drawing and sending them", page, 10);
        measure("repaint after invalidate", repaint, 10);
        measure("scroll 20 rows, draw one", scroll, 50);
        scr_shutdown();
    }
    mem_shutdown();
    os_shutdown();
    return 0;
}
