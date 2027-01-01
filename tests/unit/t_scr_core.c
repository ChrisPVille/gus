/* t_scr_core.c -- the screen engine on the memory driver; PC translations. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "guschar.h"
#include "gtest.h"

#define A1 SCR_ATTR(SC_PAIR(SC_WHITE, SC_BLUE), SCR_BOLD)
#define A2 SCR_ATTR(SC_PAIR(SC_BLACK, SC_LGRAY), SCR_REVERSE)
#define DEF SCR_ATTR(0x07, 0)

/* 1 if the memory terminal shows exactly the virtual screen. */
static int shown(void)
{
    const ScrCell *a, *b;
    int x, y;

    for (y = 0; y < scr_rows(); y++)
        for (x = 0; x < scr_cols(); x++) {
            a = scr_cell(x, y);
            b = scr_mem_cell(x, y);
            if (a->ch != b->ch || a->mono != b->mono || a->color != b->color)
                return 0;
        }
    return 1;
}

static int is(int x, int y, u8 ch, ScrAttr a)
{
    const ScrCell *c = scr_cell(x, y);

    return c->ch == ch && c->mono == SCR_ATTR_MONO(a) &&
        c->color == SCR_ATTR_COLOR(a);
}

static void test_init(void)
{
    ScrDriver bad = { 0 };
    u32 used = mem_used();
    int x, y, shape;

    bad = scr_drv_mem;
    CHECK_EQ(scr_init(&bad), GE_OK);
    CHECK_EQ(scr_init(&scr_drv_mem), GE_BUSY);
    CHECK_EQ(scr_cols(), 80);
    CHECK_EQ(scr_rows(), 25);
    CHECK_EQ(scr_caps()->colors, 16);
    CHECK(is(0, 0, ' ', DEF));
    CHECK(is(79, 24, ' ', DEF));
    scr_cursor(500, -3, 2);
    scr_flush();
    scr_mem_cursor(&x, &y, &shape);
    CHECK(x == 79 && y == 0 && shape == 2);
    scr_shutdown();
    scr_shutdown();
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(scr_cols(), 0);
    scr_flush();
}

static void test_draw(void)
{
    u8 sixty[60];
    ScrRect r;

    CHECK_EQ(scr_puts(3, 2, "Hello", A1), 5);
    CHECK(is(2, 2, ' ', DEF) && is(3, 2, 'H', A1) && is(7, 2, 'o', A1) &&
          is(8, 2, ' ', DEF));
    CHECK_EQ(scr_puts(77, 3, "wide", A1), 4);
    CHECK(is(79, 3, 'd', A1) && is(0, 4, ' ', DEF));
    scr_puts(-2, 5, "abcd", A1);
    CHECK(is(0, 5, 'c', A1) && is(1, 5, 'd', A1) && is(2, 5, ' ', DEF));
    scr_puts(-9, 5, "zzzz", A2);
    scr_puts(80, 5, "zzzz", A2);
    scr_puts(0, -1, "zzzz", A2);
    scr_puts(0, 25, "zzzz", A2);
    scr_put(0, 6, 0, A2);
    CHECK(is(0, 6, ' ', A2));
    memset(sixty, 'x', sizeof sixty);
    scr_putn(50, 7, sixty, 60, A2);
    CHECK(is(79, 7, 'x', A2) && is(49, 7, ' ', DEF));

    scr_box(10, 10, 6, 4, 0, A1);
    CHECK(is(10, 10, SG_ULCORNER, A1) && is(11, 10, SG_HLINE, A1) &&
          is(15, 10, SG_URCORNER, A1) && is(10, 12, SG_VLINE, A1) &&
          is(15, 11, SG_VLINE, A1) && is(10, 13, SG_LLCORNER, A1) &&
          is(14, 13, SG_HLINE, A1) && is(15, 13, SG_LRCORNER, A1));
    CHECK(is(11, 11, ' ', DEF));
    scr_box(20, 10, 2, 2, 1, A1);
    CHECK(is(20, 10, SG_DULCORNER, A1) && is(21, 10, SG_DURCORNER, A1) &&
          is(20, 11, SG_DLLCORNER, A1) && is(21, 11, SG_DLRCORNER, A1));
    scr_box(30, 10, 1, 5, 0, A1);
    CHECK(is(30, 10, ' ', DEF));

    scr_recolor(3, 2, 2, 1, A2);
    CHECK(is(3, 2, 'H', A2) && is(4, 2, 'e', A2) && is(5, 2, 'l', A1));
    scr_flush();
    CHECK(shown());

    r.x0 = 40;
    r.y0 = 15;
    r.x1 = 44;
    r.y1 = 17;
    scr_clip(&r);
    scr_fill(0, 0, 80, 25, '#', A2);
    scr_recolor(0, 0, 80, 25, A1);
    scr_clip(NULL);
    CHECK(is(40, 15, '#', A1) && is(43, 16, '#', A1));
    CHECK(is(39, 15, ' ', DEF) && is(44, 15, ' ', DEF) &&
          is(40, 14, ' ', DEF) && is(40, 17, ' ', DEF));
    r.x0 = -5;
    r.y0 = 20;
    r.x1 = 200;
    r.y1 = 100;
    scr_clip(&r);
    scr_get_clip(&r);
    CHECK(r.x0 == 0 && r.y0 == 20 && r.x1 == 80 && r.y1 == 25);
    r.x1 = -1;
    scr_clip(&r);               /* empty */
    scr_fill(0, 0, 80, 25, '%', A2);
    scr_clip(NULL);
    CHECK(is(0, 20, ' ', DEF));
    scr_flush();
    CHECK(shown());
}

static void test_minimal(void)
{
    u32 cells, puts_before;

    scr_fill(0, 0, 80, 25, ' ', DEF);
    scr_flush();
    cells = scr_cells_out();
    puts_before = scr_mem_puts();
    scr_flush();
    CHECK_EQ(scr_cells_out(), cells);
    scr_put(5, 5, 'a', DEF);
    scr_put(5, 5, ' ', DEF);    /* back to what is shown */
    scr_flush();
    CHECK_EQ(scr_cells_out(), cells);
    scr_puts(5, 5, "ab", DEF);
    scr_put(70, 5, 'z', DEF);
    scr_flush();
    CHECK_EQ(scr_cells_out(), cells + 3);
    CHECK_EQ(scr_mem_puts(), puts_before + 2);
    CHECK_EQ(scr_bytes_out(), 0);
    scr_invalidate();
    scr_flush();
    CHECK(shown());
}

/* Numbers the rows in column 0. */
static void number_rows(void)
{
    int y;

    scr_fill(0, 0, 80, 25, ' ', DEF);
    for (y = 0; y < 25; y++)
        scr_put(0, y, (u8)('A' + y), DEF);
    scr_flush();
}

static void test_scroll(void)
{
    u32 cells;

    number_rows();
    cells = scr_cells_out();
    scr_scroll(5, 10, 2, DEF);
    CHECK(is(0, 4, 'E', DEF) && is(0, 5, 'H', DEF) && is(0, 8, 'K', DEF) &&
          is(0, 9, ' ', DEF) && is(0, 10, ' ', DEF) && is(0, 11, 'L', DEF));
    scr_flush();
    CHECK(shown());
    CHECK_EQ(scr_cells_out(), cells);   /* all done by the terminal */

    number_rows();
    scr_scroll(5, 10, -1, A1);
    CHECK(is(0, 5, ' ', A1) && is(79, 5, ' ', A1) && is(0, 6, 'F', DEF) &&
          is(0, 10, 'J', DEF));
    scr_flush();
    CHECK(shown());

    /* Several scrolls and edits between flushes. */
    number_rows();
    scr_put(3, 7, '!', A2);
    scr_scroll(5, 20, 1, DEF);
    scr_put(4, 7, '?', A2);
    scr_scroll(5, 20, 3, DEF);
    scr_scroll(5, 20, -2, A1);
    scr_scroll(0, 24, 1, DEF);
    scr_puts(0, 24, "new", A1);
    scr_flush();
    CHECK(shown());
    number_rows();
    scr_scroll(3, 9, 2, DEF);
    scr_scroll(3, 9, -2, DEF);
    CHECK(is(0, 3, ' ', DEF) && is(0, 5, 'F', DEF));
    scr_flush();
    CHECK(shown());
    /* The whole band and more; bounds beyond the screen. */
    number_rows();
    scr_scroll(3, 9, 5, DEF);
    scr_scroll(3, 9, 5, DEF);
    scr_flush();
    CHECK(shown());
    scr_scroll(-4, 99, -30, A2);
    CHECK(is(0, 0, ' ', A2) && is(79, 24, ' ', A2));
    scr_scroll(9, 3, 1, DEF);
    scr_flush();
    CHECK(shown());
    number_rows();
    scr_invalidate();
    scr_scroll(2, 20, 4, DEF);
    scr_flush();
    CHECK(shown());
}

static void test_events(void)
{
    ScrEvent ev, got;

    memset(&ev, 0, sizeof ev);
    ev.type = SCR_EV_KEY;
    ev.key = SK_F10;
    scr_mem_feed(&ev);
    ev.key = 'x';
    scr_mem_feed(&ev);
    ev.type = SCR_EV_RESIZE;
    ev.x = 100;
    ev.y = 30;
    scr_mem_feed(&ev);
    CHECK_EQ(scr_read(&got, 0), 1);
    CHECK_EQ(got.key, SK_F10);
    CHECK_EQ(scr_read(&got, 0xFFFF), 1);
    CHECK_EQ(got.key, 'x');
    CHECK_EQ(scr_read(&got, 10), 1);
    CHECK_EQ(got.type, SCR_EV_RESIZE);
    CHECK(scr_cols() == 100 && scr_rows() == 30 && scr_caps()->cols == 100);
    CHECK(is(99, 29, ' ', DEF));
    scr_puts(95, 29, "corner", A1);
    scr_flush();
    CHECK(shown());
    CHECK_EQ(scr_read(&got, 0), 0);
    CHECK_EQ(scr_read(&got, 0xFFFF), GE_EOF);
}

static void test_no_memory(void)
{
    void *hog[32];
    int n = 0, r;

    while (n < 32 && mem_largest() > 1000) {
        hog[n] = mem_palloc(mem_largest());
        if (hog[n] == NULL)
            break;
        n++;
    }
    r = scr_init(&scr_drv_mem);
    CHECK_EQ(r, GE_NOMEM);
    while (n > 0)
        mem_pfree(hog[--n]);
    CHECK_EQ(mem_check(), GE_OK);
}

static void test_pc_keys(void)
{
    static const struct { u16 bios; u8 shift; u16 key; } t[] = {
        { 0x1E61, 0, 'a' }, { 0x1E41, 1, 'A' }, { 0x1E01, 4, SK_CTRL | 'A' },
        { 0x1E00, 8, SK_ALT | 'a' }, { 0x3200, 8, SK_ALT | 'm' },
        { 0x7800, 8, SK_ALT | '1' }, { 0x8100, 8, SK_ALT | '0' },
        { 0x3500, 8, SK_ALT | '/' }, { 0x2B00, 8, SK_ALT | '\\' },
        { 0x3500, 9, SK_ALT | '?' }, { 0x2B00, 10, SK_ALT | '|' },
        { 0x7A00, 9, SK_ALT | '#' }, { 0x8200, 9, SK_ALT | '_' },
        { 0x8300, 9, SK_ALT | '+' }, { 0x2800, 9, SK_ALT | '"' },
        { 0x1E00, 9, SK_ALT | 'a' }, { 0x7A00, 8, SK_ALT | '3' },
        { 0x1C0D, 0, SK_ENTER }, { 0xE00D, 0, SK_ENTER },
        { 0x1C0A, 4, SK_CTRL | SK_ENTER }, { 0x240A, 4, SK_CTRL | 'J' },
        { 0x0F09, 0, SK_TAB }, { 0x0F00, 1, SK_SHIFT | SK_TAB },
        { 0x011B, 0, SK_ESC }, { 0x0E08, 0, SK_BKSP },
        { 0x0E7F, 4, SK_CTRL | SK_BKSP }, { 0x3B00, 0, SK_F1 },
        { 0x4400, 0, SK_F10 }, { 0x5400, 1, SK_SHIFT | SK_F1 },
        { 0x6700, 4, SK_CTRL | SK_F10 }, { 0x6800, 8, SK_ALT | SK_F1 },
        { 0x8500, 0, SK_F1 + 10 }, { 0x8600, 0, SK_F12 },
        { 0x4800, 0, SK_UP }, { 0x48E0, 0, SK_UP },
        { 0x48E0, 2, SK_SHIFT | SK_UP }, { 0x5000, 0, SK_DOWN },
        { 0x4B00, 0, SK_LEFT }, { 0x4D00, 0, SK_RIGHT },
        { 0x7400, 5, SK_CTRL | SK_SHIFT | SK_RIGHT },
        { 0x4700, 0, SK_HOME }, { 0x4F00, 0, SK_END },
        { 0x4900, 0, SK_PGUP }, { 0x5100, 0, SK_PGDN },
        { 0x8400, 4, SK_CTRL | SK_PGUP }, { 0x7600, 4, SK_CTRL | SK_PGDN },
        { 0x5200, 1, SK_SHIFT | SK_INS }, { 0x9200, 4, SK_CTRL | SK_INS },
        { 0x5300, 0, SK_DEL }, { 0x4737, 0, '7' }, { 0x00E0, 0, 0xD3 },
        { 0x1F13, 4, SK_CTRL | 'S' }, { 0x1011, 4, SK_CTRL | 'Q' },
        { 0x0300, 4, 0 }
    };
    u16 i;

    scr_chars_fill(CH_850);
    for (i = 0; i < GUS_COUNT(t); i++) {
        CHECK_EQ(scr_pc_key(t[i].bios, t[i].shift), t[i].key);
        if (scr_pc_key(t[i].bios, t[i].shift) != t[i].key)
            printf("  key %x\n", (unsigned)t[i].bios);
    }
}

static void test_pc_cells(void)
{
    ScrCell c;
    u8 p[2];

    c.ch = SG_ULCORNER;
    c.mono = SCR_REVERSE;
    c.color = 0x1F;
    scr_pc_cell(&c, 0, p);
    CHECK(p[0] == 0xDA && p[1] == 0x1F);
    scr_pc_cell(&c, 1, p);
    CHECK_EQ(p[1], 0x70);
    c.ch = 'x';
    c.mono = SCR_UNDER | SCR_BOLD;
    scr_pc_cell(&c, 1, p);
    CHECK(p[0] == 'x' && p[1] == 0x09);
    c.mono = 0;
    scr_pc_cell(&c, 1, p);
    CHECK_EQ(p[1], 0x07);
}

static void test_pc_mouse(void)
{
    ScrMouse last = { 5, 5, 0 }, now = { 7, 5, 0 };
    ScrEvent ev;

    CHECK_EQ(scr_pc_mouse(&last, &now, &ev), 0);
    now.buttons = 3;
    CHECK_EQ(scr_pc_mouse(&last, &now, &ev), 1);
    CHECK(ev.mouse == SM_PRESS && ev.button == 1 && ev.x == 7 && ev.y == 5);
    CHECK_EQ(scr_pc_mouse(&last, &now, &ev), 1);
    CHECK(ev.mouse == SM_PRESS && ev.button == 2);
    CHECK_EQ(scr_pc_mouse(&last, &now, &ev), 0);
    now.y = 6;
    CHECK_EQ(scr_pc_mouse(&last, &now, &ev), 1);
    CHECK(ev.mouse == SM_MOVE && ev.button == 1 && ev.y == 6);
    now.buttons = 2;
    CHECK_EQ(scr_pc_mouse(&last, &now, &ev), 1);
    CHECK(ev.mouse == SM_RELEASE && ev.button == 1);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(100000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_init);
    CHECK_EQ(scr_init(&scr_drv_mem), GE_OK);
    GT_RUN(test_draw);
    GT_RUN(test_minimal);
    GT_RUN(test_scroll);
    GT_RUN(test_events);
    scr_shutdown();
    GT_RUN(test_no_memory);
    GT_RUN(test_pc_keys);
    GT_RUN(test_pc_cells);
    GT_RUN(test_pc_mouse);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
