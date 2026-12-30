/* b_scr.c -- cost of the screen engine and the serial driver on the CMMC-68
 * (8 cycles per microsecond), with the output thrown away.
 *
 *     make build/cmmc/bench/b_scr, then run it with tools/rig/simrun.py
 */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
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

/* The same between borders, with a scroll bar that stays. */
static void window(void)
{
    ScrRect r;

    r.x0 = 1;
    r.y0 = 2;
    r.x1 = 79;
    r.y1 = 22;
    scr_move(&r, 0, 1, DEF);
    scr_fill(1, 21, 78, 1, (u8)('a' + step % 26), DEF);
    scr_flush();
    step++;
}

/* Half the screen: only what differs can be sent. */
static void half(void)
{
    ScrRect r;

    r.x0 = 0;
    r.y0 = 2;
    r.x1 = 40;
    r.y1 = 22;
    scr_move(&r, 0, 1, DEF);
    scr_fill(0, 21, 40, 1, (u8)('a' + step % 26), DEF);
    scr_flush();
    step++;
}

/* A sheet moves by a column of 9. */
static void columns(void)
{
    ScrRect r;
    int y;

    r.x0 = 6;
    r.y0 = 2;
    r.x1 = 79;
    r.y1 = 22;
    scr_move(&r, 9, 0, DEF);
    for (y = 2; y < 22; y++)
        scr_fill(72, y, 7, 1, (u8)('a' + (step + y) % 26), DEF);
    scr_flush();
    step++;
}

/* The cell cursor of a grid with cells 9 wide goes down or to the right. */
#define SEL SCR_ATTR(SC_PAIR(SC_BLACK, SC_CYAN), SCR_REVERSE)

static void cell_to(int x, int y)
{
    static int cx = 6, cy = 3;

    scr_recolor(cx, cy, 9, 1, DEF);
    scr_recolor(x, y, 9, 1, SEL);
    cx = x;
    cy = y;
    scr_cursor(x, y, 1);
    scr_flush();
}

static void cell_down(void)
{
    cell_to(33, 3 + step++ % 18);
}

static void cell_right(void)
{
    cell_to(6 + 9 * (step++ % 8), 12);
}

/* Numbers in every column of a sheet. */
static void draw_sheet(void)
{
    char s[12];
    int x, y;

    scr_fill(0, 0, 80, 24, ' ', DEF);
    for (y = 2; y < 22; y++)
        for (x = 6; x < 78; x += 9) {
            gus_fmt(s, sizeof s, "%8d", (x + 3) * (y + 7) * 13);
            scr_puts(x, y, s, DEF);
        }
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
    static const char *const types[] = { "vt100", "vt102", "vt220", "ansi",
        "xterm", "linear"
    };
    ScrCaps caps;
    u16 i;

    os_init(argc, argv);
    if (mem_init(120000UL, 60000UL, 0) != GE_OK)
        return 1;
    for (i = 0; i < GUS_COUNT(types); i++) {
        scr_tty_caps(types[i], &caps);
        caps.baud = 9600;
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
        scr_vline(0, 2, 20, SG_VLINE, DEF);
        scr_vline(79, 2, 20, SG_SHADE, DEF);
        measure("the same in a window", window, 50);
        measure("in half of the columns", half, 20);
        draw_sheet();
        measure("cell cursor down", cell_down, 90);
        measure("cell cursor to the right", cell_right, 80);
        measure("a sheet by a column", columns, 7);
        scr_shutdown();
    }
    mem_shutdown();
    os_shutdown();
    return 0;
}
