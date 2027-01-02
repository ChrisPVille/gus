/* t_tui_menu.c -- the menu bar, pull-downs and context menus; golden
 * screens of windows and menus; what they cost on a serial line. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "scr_golden.h"
#include "t_hog.h"

static u32 before;                          /* checksum without a menu */

/* 1 if this cell belongs to the highlighted item of a pull-down. */
static int lit(int x, int y)
{
    return scr_cell(x, y)->color == SCR_ATTR_COLOR(tui_attr(TR_MENU_SEL)) &&
        scr_cell(x, y)->mono == SCR_REVERSE;
}

static void open_two(void)
{
    tk_pane(0, 0, 1, 60, 15, TW_DOC);
    tk_pane(1, 16, 7, 60, 15, TW_DOC);
    tui_win_vscroll(tui_wins, 30, 100);
    tui_status_info("Ln 1 Col 1");
    tui_update();
    before = tk_hash();
}

/* ---- keyboard ---- */

static void see_file(void)
{
    CHECK(tk_shows(1, "+--"));
    CHECK(tk_shows(2, "New"));
    CHECK(tk_shows(2, "Ctrl+N |"));
    CHECK(tk_shows(11, "Ctrl+Q |"));
    /* Nobody does file.*: the first item that works is Redraw Screen. */
    CHECK(lit(4, 10) && !lit(4, 2));
    CHECK(tk_shows(24, "Repaint the whole screen"));
    CHECK_EQ(scr_cell(4, 2)->color, SCR_ATTR_COLOR(tui_attr(TR_MENU_OFF)));
}

static void see_quit_item(void)
{
    CHECK(lit(4, 11) && !lit(4, 10));
    CHECK(tk_shows(24, "Leave GUS"));
}

static void see_edit(void)
{
    CHECK(tk_shows(2, "Undo"));
    CHECK(lit(9, 2));
    CHECK(!tk_shows(11, "Exit"));
}

static void see_select(void)
{
    CHECK(tk_shows(7, "Select"));
    CHECK(tk_shows(8, "All"));
    CHECK_EQ(scr_cell(24, 8)->color, SCR_ATTR_COLOR(tui_attr(TR_MENU_OFF)));
}

static void see_closed(void)
{
    CHECK(tui_modal() == NULL);
    CHECK_EQ(tk_hash(), before);
}

static void edit_off(void)
{
    panes[1].state = 0;
}

static void edit_on(void)
{
    panes[1].state = TUI_CS_ENABLED | TUI_CS_CHECKED;
}

/* The tick has a column of its own, and the lines without one leave it free. */
static void see_check(void)
{
    CHECK_EQ(scr_cell(7, 2)->ch, SG_DIAMOND);
    CHECK_EQ(scr_cell(8, 2)->ch, ' ');
    CHECK_EQ(scr_cell(9, 2)->ch, 'U');
    CHECK_EQ(scr_cell(7, 7)->ch, ' ');
    CHECK_EQ(scr_cell(9, 7)->ch, 'S');
}

static void see_no_sub(void)
{
    CHECK(tui_modal() != NULL);
    CHECK(tk_shows(7, "Select"));
    CHECK(!tk_shows(8, "All"));
}

static void test_keys(void)
{
    static const Step walk[] = {
        { SK_F10, 0, 0 },
        { 0, 0, see_file }, { SK_DOWN, 0, 0 }, { 0, 0, see_quit_item },
        { SK_DOWN, 0, 0 }, { SK_UP, 0, 0 }, { 0, 0, see_quit_item },
        { SK_HOME, 0, 0 }, { 0, 0, see_file }, { SK_RIGHT, 0, 0 },
        { 0, 0, see_edit }, { SK_LEFT, 0, 0 }, { 0, 0, see_file },
        { SK_ESC, 0, 0 }, { 0, 0, see_closed }, { SK_F10, 0, 0 },
        { SK_F10, 0, 0 }, { 0, 0, see_closed }
    };
    static const Step pick[] = {
        { SK_ALT | 'e', 0, 0 }, { 0, 0, see_edit }, { SK_DOWN, 0, 0 },
        { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 }, { 0, 0, see_closed }
    };
    static const Step greyed[] = {
        { 0, 0, edit_off }, { SK_ALT | 'e', 0, 0 }, { 't', 0, 0 },
        { SK_HOME, 0, 0 }, { SK_ENTER, 0, 0 }, { 0, 0, see_select },
        { SK_ENTER, 0, 0 }, { SK_LEFT, 0, 0 }, { 0, 0, see_no_sub },
        { SK_RIGHT, 0, 0 }, { 0, 0, see_select }, { SK_ESC, 0, 0 },
        { 0, 0, see_closed }
    };
    static const Step check[] = {
        { 0, 0, edit_on }, { SK_F10, 0, 0 }, { SK_ALT | 'e', 0, 0 },
        { 0, 0, see_check }, { 'P', 0, 0 }
    };
    static const Step across[] = {
        { SK_ALT | 'f', 0, 0 }, { SK_ALT | 'e', 0, 0 }, { 0, 0, see_edit },
        { SK_LEFT, 0, 0 }, { SK_LEFT, 0, 0 }, { 'l', 0, 0 },
        { SK_ESC, 0, 0 }
    };
    static const Step cancel[] = {
        { SK_ALT | 'e', 0, 0 }, { SK_CTRL | 'L', 0, 0 },
        { SK_F1 + 4, 0, 0 }, { SK_ESC, 0, 0 }
    };

    CHECK(tk_open_mem(80, 25));
    open_two();
    RUN(walk);
    CHECK(tui_modal() == NULL && panes[1].chars == 0);
    CHECK(panes[1].blur == 0 && panes[1].focus == 1);
    RUN(pick);
    CHECK_EQ(panes[1].cmd, CMD_EDIT_COPY);
    CHECK_EQ(tk_hash(), before);
    panes[1].cmd = 0;
    RUN(greyed);
    CHECK_EQ(panes[1].cmd, 0);
    RUN(check);
    CHECK_EQ(panes[1].cmd, CMD_EDIT_PASTE);
    RUN(across);
    CHECK(tui_modal() == NULL);
    RUN(cancel);
    CHECK(tui_modal() == NULL);
    CHECK(tk_consistent());
    CHECK_EQ(tk_hash(), before);
    tk_close();
}

/* The keys of a VT100, and its cursor, which cannot be hidden. */
static void see_vt_file(void)
{
    CHECK(tk_shows(2, "New"));
    CHECK(tk_shows(11, "Esc X |"));
    CHECK_EQ(tt_vt.cy, 10);
    CHECK_EQ(tt_vt.cx, 2);
    CHECK(vterm_matches_screen(&tt_vt));
}

static void see_select_open(void)
{
    CHECK(tk_shows(8, "All"));
}

static void see_typed(void)
{
    CHECK(tui_modal() == NULL);
    CHECK(panes[1].chars == 1 && panes[1].last == 'e');
}

/* Without memory for the keys of the items each is looked up when it is needed. */
static void test_no_memory(void)
{
    static const Step walk[] = {
        { SK_F10, 0, 0 }, { 0, 0, see_file }, { SK_DOWN, 0, 0 },
        { 0, 0, see_quit_item }, { SK_ESC, 0, 0 }, { 0, 0, see_closed }
    };
    void *gap[6], *between[6];
    int i;

    CHECK(tk_open_mem(80, 25));
    open_two();
    RUN(walk);
    for (i = 0; i < 6; i++) {           /* room for the window, but not for the keys */
        gap[i] = mem_palloc(700);
        between[i] = mem_palloc(700);
    }
    hog(8);
    for (i = 0; i < 6; i++)
        mem_pfree(gap[i]);
    CHECK(mem_largest() < 800);
    RUN(walk);
    unhog();
    for (i = 0; i < 6; i++)
        mem_pfree(between[i]);
    tk_close();
}

static void test_vt_keys(void)
{
    static const Step s[] = {
        { 0, "\033OP", 0 }, { 0, 0, see_vt_file },
        { 0, "\033OP", 0 }, { 0, 0, see_closed },
        { 0, "\033e", 0 }, { 0, "c", 0 }
    };
    /* A lone Esc is the prefix for Alt here, but not in a menu: it closes all
     * of it, and what is typed then is text. */
    static const Step esc[] = {
        { 0, "\033e", 0 }, { 0, "\033[A", 0 }, { 0, "\033[C", 0 },
        { 0, 0, see_select_open }, { 0, "\033", 0 }, { 0, 0, see_closed },
        { 0, "e", 0 }, { 0, 0, see_typed }
    };

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    open_two();
    RUN(s);
    CHECK_EQ(panes[1].cmd, CMD_EDIT_COPY);
    RUN(esc);
    tk_close();
}

/* ---- which menu, no menu ---- */

static const TuiWinClass bare_class = {
    "bare", 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL
};

static void test_bar(void)
{
    TuiWin *w;

    CHECK(tk_open_mem(80, 25));
    tui_update();
    CHECK_STR(tk_row(0), "");
    tk_type(SK_F10);                        /* no menu, no loop */
    tk_type(SK_ALT | 'f');
    CHECK(tui_modal() == NULL);
    tk_pane(0, 0, 1, 60, 15, TW_DOC);
    tui_update();
    CHECK_STR(tk_row(0), "  File  Edit  Window");
    w = tui_win_open(&bare_class, "Bare", 0, 0, 0, 0, TW_DOC, NULL);
    tui_update();
    CHECK_STR(tk_row(0), "");
    tui_win_close(w);
    w = tui_win_open(&bare_class, "Box", 5, 5, 20, 5, TW_POPUP | TW_FRAME,
                     NULL);
    tui_update();                           /* a dialog leaves it alone */
    CHECK_STR(tk_row(0), "  File  Edit  Window");
    tui_win_close_all();
    tui_set_menu(MENU_DEMO);
    tui_update();
    CHECK_STR(tk_row(0), "  File  Edit  Window");
    CHECK(tk_consistent());
    tk_close();
}

/* ---- context menu, window list ---- */

static u16 popped;

static void see_corner(void)
{
    CHECK(tui_wins->x + tui_wins->w == 80);
    CHECK(tui_wins->y + tui_wins->h == 24);
}

static void test_popup(void)
{
    static const Step s[] = {
        { 0, 0, see_corner }, { SK_LEFT, 0, 0 }, { SK_RIGHT, 0, 0 },
        { 'r', 0, 0 }
    };
    static const Step esc[] = { { SK_ESC, 0, 0 } };

    CHECK(tk_open_mem(80, 25));
    open_two();
    tk_step = s;
    tk_left = 4;
    popped = tui_menu_popup(MENU_DEMO, 79, 24);
    CHECK_EQ(popped, CMD_APP_REDRAW);
    tk_step = esc;
    tk_left = 1;
    CHECK_EQ(tui_menu_popup(MENU_DEMO, 0, 5), 0);
    CHECK_EQ(tui_menu_popup(0, 0, 5), 0);
    CHECK(tk_consistent());
    CHECK_EQ(tk_hash(), before);
    tk_close();
}

static void see_list(void)
{
    CHECK(tk_shows(4, "1 PANE1"));
    CHECK(tk_shows(5, "2 PANE0"));
}

static void see_long(void)
{
    CHECK(tk_shows(4, "1 A letter to the people of the town who h>:2 "
                   "(read only)"));
    CHECK(tui_wins->w == 60 && tui_wins->x == 0);
}

static void test_list(void)
{
    static const Step s[] = {
        { SK_ALT | '0', 0, 0 }, { 0, 0, see_list }, { SK_DOWN, 0, 0 },
        { SK_ENTER, 0, 0 }
    };
    static const Step list[] = {
        { SK_ALT | '0', 0, 0 }, { 0, 0, see_long }, { SK_ESC, 0, 0 }
    };
    static const Step digit[] = { { SK_ALT | '0', 0, 0 }, { '2', 0, 0 } };
    static const Step end[] = {
        { SK_ALT | '0', 0, 0 }, { SK_END, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    int i;

    CHECK(tk_open_mem(80, 14));
    open_two();
    RUN(s);
    CHECK_STR(tui_win_title(tui_win_active()), "PANE0");
    RUN(digit);
    CHECK_STR(tui_win_title(tui_win_active()), "PANE1");
    /* More than fit on the screen: the list scrolls. */
    for (i = 0; i < 18; i++)
        tk_pane(2 + i % 10, 0, 0, 0, 0, TW_DOC);
    RUN(end);
    CHECK_STR(tui_win_title(tui_win_active()), "PANE0");
    CHECK(tk_consistent());
    tk_close();

    /* A title that is wider than the screen keeps its marks here as well. */
    CHECK(tk_open_mem(60, 14));
    open_two();
    for (i = 0; i < 2; i++)
        tui_win_caption(i ? tui_win_active() : tui_win_next(tui_win_active()),
                        &popped, "A letter to the people of the town who have "
                        "no bridge yet", 1, "");
    RUN(list);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- mouse, resize ---- */

static void m_press_edit(void)
{
    tk_mouse(SM_PRESS, 1, 8, 0);
}

static void m_drag_copy(void)
{
    see_edit();
    tk_mouse(SM_MOVE, 1, 10, 3);            /* the separator */
    tk_mouse(SM_MOVE, 1, 10, 5);
}

static void m_release(void)
{
    CHECK(lit(10, 5));
    tk_mouse(SM_RELEASE, 1, 10, 5);
}

static void m_outside(void)
{
    tk_mouse(SM_PRESS, 1, 70, 20);
}

static void m_resize(void)
{
    tk_resize(60, 20);
}

static void test_mouse(void)
{
    static const Step s[] = {
        { 0, 0, m_press_edit }, { 0, 0, m_drag_copy }, { 0, 0, m_release },
        { 0, 0, see_closed }, { 0, 0, m_press_edit }, { 0, 0, m_outside },
        { 0, 0, see_closed }
    };
    static const Step size[] = {
        { 0, 0, m_press_edit }, { 0, 0, m_resize }
    };

    CHECK(tk_open_mem(80, 25));
    open_two();
    RUN(s);
    CHECK_EQ(panes[1].cmd, CMD_EDIT_COPY);
    CHECK_EQ(panes[1].mice, 0);
    RUN(size);
    CHECK(tui_modal() == NULL);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- the reports of an xterm ---- */

#define AT(b, x, y, c) "\033[<" #b ";" #x ";" #y #c       /* from 1 */
#define CLICK(x, y) { 0, AT(0, x, y, M), 0 }, { 0, AT(0, x, y, m), 0 }

static u16 gen;

static void sub_open(void)
{
    CHECK(tk_shows(8, "All"));
    gen = tui_win_gen;
}

/* Neither closed nor closed and opened again. */
static void sub_same(void)
{
    CHECK(tk_shows(8, "All"));
    CHECK_EQ(tui_win_gen, gen);
}

static void test_xterm(void)
{
    /* Another click on the name of the open menu closes it. */
    static const Step twice[] = {
        CLICK(9, 1), { 0, 0, see_edit }, CLICK(9, 1), { 0, 0, see_closed },
        CLICK(9, 1), { 0, 0, see_edit }, CLICK(3, 1), { 0, 0, see_file },
        CLICK(3, 1), { 0, 0, see_closed }
    };
    /* A nested menu stays while the pointer and the clicks are on its line,
     * and on the way to it. */
    static const Step nested[] = {
        CLICK(9, 1), CLICK(12, 8), { 0, 0, sub_open },
        { 0, AT(0, 12, 8, M), sub_same }, { 0, AT(32, 13, 8, M), sub_same },
        { 0, AT(32, 13, 7, M), sub_same }, { 0, AT(0, 12, 8, m), sub_same },
        CLICK(12, 8), { 0, 0, sub_same }, CLICK(12, 8), { 0, 0, sub_same },
        CLICK(12, 6), { 0, 0, see_closed }          /* Copy */
    };
    static const Step away[] = {
        CLICK(9, 1), CLICK(12, 8), { 0, 0, sub_open }, CLICK(70, 20),
        { 0, 0, see_closed }
    };
    static const Step pull[] = {                    /* with the button held */
        { 0, AT(0, 9, 1, M), 0 }, { 0, AT(32, 9, 4, M), 0 },
        { 0, AT(32, 12, 8, M), 0 }, { 0, AT(0, 12, 8, m), 0 },
        { 0, 0, sub_open }, { 0, "\033", 0 }
    };

    CHECK(tk_open_tty("xterm", 80, 25, 0));
    CHECK(scr_caps()->mouse);
    open_two();
    RUN(twice);
    RUN(nested);
    CHECK_EQ(panes[1].cmd, CMD_EDIT_COPY);
    RUN(away);
    RUN(pull);
    CHECK(tui_modal() == NULL);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- golden screens ---- */

static const ScrCell *vt_cell(int x, int y)
{
    return vterm_cell(&tt_vt, x, y);
}

static void gold(const char *name)
{
    int x, y, shape;

    if (tt_vt.cells != NULL) {
        golden_check(name, vt_cell, 80, 24, tt_vt.cx, tt_vt.cy,
                     tt_vt.cursor_on);
        return;
    }
    scr_mem_cursor(&x, &y, &shape);
    golden_check(name, scr_mem_cell, 80, 25, x, y, shape);
}

static void gold_vt_menu(void)
{
    gold("tuimenu_vt100");
}

static void gold_vt_ticks(void)
{
    gold("tuiticks_vt100");
}

static void gold_mem_menu(void)
{
    gold("tuimenu_mem");
}

static void test_golden(void)
{
    static const Step vt[] = {
        { 0, "\033e", 0 }, { 0, "\033[B", 0 }, { 0, 0, gold_vt_menu },
        { 0, "\033OP", 0 }
    };
    static const Step mem[] = {
        { SK_ALT | 'e', 0, 0 }, { SK_UP, 0, 0 }, { SK_RIGHT, 0, 0 },
        { 0, 0, gold_mem_menu }, { SK_F10, 0, 0 }
    };

    static const Step ticks[] = {
        { 0, "\033e", 0 }, { 0, 0, gold_vt_ticks }, { 0, "\033", 0 }
    };

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    open_two();
    gold("tuiwin_vt100");
    RUN(vt);
    edit_on();
    RUN(ticks);
    tk_close();
    CHECK(tk_open_mem(80, 25));
    open_two();
    gold("tuiwin_mem");
    RUN(mem);
    tk_close();
}

/* ---- bytes on a serial line ---- */

static u32 mark;

static void start(void)
{
    mark = tt_vt.bytes;
}

static void opened(void)
{
    u32 n = tt_vt.bytes - mark;

    printf("  open a pull-down of 10 lines: %lu bytes\n", (unsigned long)n);
    CHECK(n <= 600);
}

static void closed(void)
{
    u32 n = tt_vt.bytes - mark;

    printf("  close it: %lu bytes\n", (unsigned long)n);
    CHECK(n <= 600);
    CHECK_EQ(tk_hash(), before);
    CHECK(vterm_matches_screen(&tt_vt));
}

/* A page of prose, as a document window would show. */
static void prose_paint(TuiWin *w)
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

static const TuiWinClass prose_class = {
    "prose", KC_EDIT, MENU_DEMO, prose_paint, NULL, NULL, NULL, NULL, NULL,
    NULL
};

static void test_bytes(void)
{
    static const Step s[] = {
        { 0, 0, start }, { 0, "\033f", 0 }, { 0, 0, opened },
        { 0, 0, start }, { 0, "\033OP", 0 }, { 0, 0, closed }
    };
    TuiWin *w;

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    w = tui_win_open(&prose_class, "LETTER.GW", 0, 1, 80, 22, TW_DOC, NULL);
    CHECK(w != NULL);
    tui_update();
    before = tk_hash();
    RUN(s);

    tui_win_place(w, 0, 1, 60, 15);
    w = tui_win_open(&prose_class, "REPORT.GW", 16, 7, 60, 15, TW_DOC, NULL);
    CHECK(w != NULL);
    tui_update();
    start();
    tui_cmd(CMD_WINDOW_NEXT, NULL);
    tui_update();
    printf("  switch between two 60x15 windows: %lu bytes\n",
           (unsigned long)(tt_vt.bytes - mark));
    CHECK(tk_consistent());
    tk_close();
}

/* All state of the kit with eight windows. */
static void test_memory(void)
{
    u32 used;
    int i;

    CHECK(tk_open_mem(80, 25));
    used = mem_used();
    for (i = 0; i < 8; i++)
        tk_pane(i, 0, 0, 0, 0, TW_DOC);
    used = mem_used() - used;
    printf("  eight windows: %lu bytes\n", (unsigned long)used);
    CHECK(used < 2000);
    tk_close();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    GT_RUN(test_keys);
    GT_RUN(test_no_memory);
    GT_RUN(test_vt_keys);
    GT_RUN(test_bar);
    GT_RUN(test_popup);
    GT_RUN(test_list);
    GT_RUN(test_mouse);
    GT_RUN(test_xterm);
    GT_RUN(test_golden);
    GT_RUN(test_bytes);
    GT_RUN(test_memory);
    tk_end();
    return GT_END();
}
