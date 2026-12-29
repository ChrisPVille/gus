/* t_scr_gold.c -- a dialog over a document window as golden screens, on a
 * VT100 and on the memory driver. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "gtest.h"
#include "scr_tt.h"
#include "scr_golden.h"

#define BAR SCR_ATTR(SC_PAIR(SC_BLACK, SC_LGRAY), SCR_REVERSE)
#define HOT SCR_ATTR(SC_PAIR(SC_RED, SC_LGRAY), SCR_REVERSE | SCR_BOLD)
#define PAGE SCR_ATTR(SC_PAIR(SC_LGRAY, SC_BLUE), 0)
#define DLG SCR_ATTR(SC_PAIR(SC_BLACK, SC_CYAN), 0)
#define TITLE SCR_ATTR(SC_PAIR(SC_WHITE, SC_CYAN), SCR_BOLD)
#define FIELD SCR_ATTR(SC_PAIR(SC_WHITE, SC_BLACK), SCR_UNDER)

static const ScrCell *vt_cell(int x, int y)
{
    return vterm_cell(&tt_vt, x, y);
}

static void draw(void)
{
    int cols = scr_cols(), rows = scr_rows(), y;

    scr_fill(0, 0, cols, 1, ' ', BAR);
    scr_puts(2, 0, "File  Edit  View  Help", BAR);
    scr_put(2, 0, 'F', HOT);
    scr_fill(0, 1, cols, rows - 2, ' ', PAGE);
    scr_box(0, 1, cols, rows - 2, 1, PAGE);
    scr_puts(3, 1, " REPORT.GW ", PAGE);
    for (y = 2; y < rows - 2; y++)
        scr_puts(2, y, "All happy families are alike; each unhappy family "
                 "is unhappy in its own way.", PAGE);
    scr_vline(cols - 1, 2, rows - 4, SG_SHADE, PAGE);
    scr_put(cols - 1, 2, SG_UP, PAGE);
    scr_put(cols - 1, 5, SG_BLOCK, PAGE);
    scr_put(cols - 1, rows - 3, SG_DOWN, PAGE);
    scr_fill(0, rows - 1, cols, 1, ' ', BAR);
    scr_puts(1, rows - 1, "PF2 Help", BAR);
    scr_puts(cols - 9, rows - 1, "Ln 1 Col", BAR);
    scr_flush();

    scr_fill(20, 6, 40, 9, ' ', DLG);
    scr_box(20, 6, 40, 9, 0, DLG);
    scr_puts(23, 6, " Open ", TITLE);
    scr_puts(23, 8, "File name:", DLG);
    scr_puts(34, 8, "LETTER.GW               ", FIELD);
    scr_puts(23, 10, "[x] Read only - keep a copy", DLG);
    scr_puts(26, 12, "<  OK  >", BAR);
    scr_puts(42, 12, "< Cancel >", DLG);
    scr_cursor(43, 8, 1);
    scr_flush();
}

static void test_vt100(void)
{
    CHECK(tt_open("vt100", 80, 24));
    draw();
    CHECK(vterm_matches_screen(&tt_vt));
    golden_check("dialog_vt100", vt_cell, 80, 24, tt_vt.cx, tt_vt.cy,
                 tt_vt.cursor_on);
    tt_close();
}

static void test_mem(void)
{
    int x, y, shape;

    scr_mem_size(80, 25);
    CHECK_EQ(scr_init(&scr_drv_mem), GE_OK);
    draw();
    scr_mem_cursor(&x, &y, &shape);
    golden_check("dialog_mem", scr_mem_cell, 80, 25, x, y, shape);
    scr_shutdown();
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(100000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_vt100);
    GT_RUN(test_mem);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
