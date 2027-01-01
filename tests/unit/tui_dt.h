/* tui_dt.h -- for tests of dialogs: running them with a script, golden
 * screens in the middle of one, counting bytes. Include after gtest.h. */
#ifndef TUI_DT_H
#define TUI_DT_H

#include "tui_tt.h"
#include "scr_golden.h"

/* Sets the script for the modal loop that the next call runs. */
#define SCRIPT(steps) \
    (tk_step = (steps), tk_left = (int)GUS_COUNT(steps))

static const ScrCell *dt_vt_cell(int x, int y)
{
    return vterm_cell(&tt_vt, x, y);
}

/* Compares what the terminal shows with a stored screen. */
static void dt_gold(const char *name)
{
    int x, y, shape;

    tui_update();
    if (tt_vt.cells != NULL) {
        CHECK(vterm_matches_screen(&tt_vt));
        /* A VT100 cannot hide the cursor: it stays where the last slice of
         * idle work painted, which is no part of the screen. */
        golden_check(name, dt_vt_cell, 80, 24, tt_vt.cx, tt_vt.cy,
                     tt_vt.cursor_on && scr_shape != 0);
        return;
    }
    scr_mem_cursor(&x, &y, &shape);
    golden_check(name, scr_mem_cell, 80, 25, x, y, shape);
}

/* The same for a file dialog, which shows dir, as the real place depends on
 * where the test runs. All is painted again: a VT100 leaves blanks bold or not
 * as far as the longer of two lines went. */
static void dt_gold_in(const char *name, const char *dir)
{
    tui_dlg_set_text((TuiDlg *)tui_win_data(tui_win_active()), ID_FILE_DIR,
                     dir);
    scr_invalidate();
    dt_gold(name);
}

/* Row on which a text can be seen, -1 if none. */
static int dt_find(const char *text)
{
    int y;

    for (y = 0; y < scr_rows(); y++)
        if (tk_shows(y, text))
            return y;
    return -1;
}

static int dt_sees(const char *text)
{
    return dt_find(text) >= 0;
}

/* Presses the left button on the first place where a text can be seen, and
 * lets it go. */
static void dt_click(const char *text)
{
    const int y = dt_find(text);
    const char *at = y < 0 ? NULL : strstr(tk_row(y), text);

    CHECK(at != NULL);
    if (at == NULL)
        return;
    tk_mouse(SM_PRESS, 1, (int)(at - tk_row(y)) + 1, y);
    tk_mouse(SM_RELEASE, 1, (int)(at - tk_row(y)) + 1, y);
    tk_drain();
}

/* A page of prose behind the dialogs, as in an editor. */
static void dt_prose_paint(TuiWin *w)
{
    static const char text[] =
        "It is a truth universally acknowledged, that a single man in "
        "possession of a good fortune, must be in want of a wife. ";
    int y, y1, k, width = tui_win_width(w);

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        k = y * 7 % 40;
        tw_putn(w, 0, y, (const u8 *)text + k, GUS_MIN(width, 78),
                tui_attr(TR_TEXT));
        tw_fill(w, 78, y, width - 78, 1, ' ', tui_attr(TR_TEXT));
    }
}

static const TuiWinClass dt_prose_class = {
    "prose", KC_EDIT, MENU_DEMO, dt_prose_paint, NULL, NULL, NULL, NULL,
    NULL, NULL
};

static void dt_prose(void)
{
    CHECK(tui_win_open(&dt_prose_class, "LETTER.GW", 0, 1, 80,
                       scr_rows() - 2, TW_DOC, NULL) != NULL);
    tui_update();
}

/* ---- bytes on the serial line ---- */

static u32 dt_mark;

static void dt_start(void)
{
    dt_mark = tt_vt.bytes;
}

static void dt_bytes(const char *what, u32 max)
{
    u32 n = tt_vt.bytes - dt_mark;

    printf("  %s: %lu bytes\n", what, (unsigned long)n);
    CHECK(n < max);
    dt_mark = tt_vt.bytes;
}

/* Not every test uses all of this file. */
static void dt_main(int argc, char **argv)
{
    tk_main(argc, argv);
    (void)dt_gold;
    (void)dt_gold_in;
    (void)dt_sees;
    (void)dt_click;
    (void)dt_prose;
    (void)dt_start;
    (void)dt_bytes;
}

#endif
