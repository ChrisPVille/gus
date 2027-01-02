/* t_tui_wid.c -- widgets beyond the plain dialog: tabs, tree and grid (TK-2),
 * the one-line menu and the context menu, with keys and with the mouse. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "tui_dlg.h"

#define CX 13                   /* client corner of DLG_TEST_TABS, 80x25 */
#define CY 5

static TuiDlg *dlg;
static u16 changes, opens, activated;
static int last_id;

/* ---- cells and nodes ---- */

#define ROWS 30
#define COLS 6

static char cells[ROWS][COLS][12];
static int refuse;

static void cell(void *ctx, u16 row, u16 col, char *buf, u16 size)
{
    CHECK(ctx == cells && col < COLS);
    if (row == TUI_GRID_HEAD) {
        gus_fmt(buf, size, "Col %u", col + 1);
        return;
    }
    CHECK(row < ROWS);
    gus_strlcpy(buf, cells[row][col], size);
}

static u8 width(void *ctx, u16 col)
{
    static const u8 w[COLS] = {
        10, 6 | TUI_GRID_RIGHT, 12, 6, 20, 8 | TUI_GRID_RIGHT
    };

    (void)ctx;
    return w[col];
}

static int change(void *ctx, u16 row, u16 col, const char *text)
{
    CHECK(ctx == cells);
    if (refuse)
        return GE_RANGE;
    gus_strlcpy(cells[row][col], text, sizeof cells[row][col]);
    return GE_OK;
}

static const TuiGridHost host = { cell, width, change };
static const TuiGridHost look_only = { cell, width, NULL };

static void fill_cells(void)
{
    int r, c;

    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            gus_fmt(cells[r][c], sizeof cells[r][c], "r%dc%d", r, c);
}

/* "a" with "a1" and "a2", which has "a2x"; "b" alone; "c" with "c1". */
static const struct {
    const char *name;
    u8 depth, up;               /* the node it is under, 255: none */
} nodes[] = {
    { "a", 0, 255 }, { "a1", 1, 0 }, { "a2", 1, 0 }, { "a2x", 2, 2 },
    { "b", 0, 255 }, { "c", 0, 255 }, { "c1", 1, 5 }
};
static u8 is_open[GUS_COUNT(nodes)];

/* The node in a row. */
static int node_at(u16 row)
{
    int i, up;

    for (i = 0; i < (int)GUS_COUNT(nodes); i++) {
        for (up = nodes[i].up; up != 255 && is_open[up]; up = nodes[up].up)
            ;
        if (up == 255 && row-- == 0)
            return i;
    }
    return -1;
}

static u16 count_nodes(void)
{
    u16 n = 0;

    while (node_at(n) >= 0)
        n++;
    return n;
}

static void node_name(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, nodes[node_at(row)].name, size);
}

static u8 node(void *ctx, u16 row)
{
    int i = node_at(row);

    (void)ctx;
    return (u8)(nodes[i].depth |
                (i == 0 || i == 2 || i == 5 ? TUI_TREE_KIDS : 0) |
                (is_open[i] ? TUI_TREE_OPEN : 0));
}

/* ---- the dialog ---- */

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)ctx;
    last_id = id;
    if (msg == TUI_DM_CHANGE)
        changes++;
    if (msg == TUI_DM_ACTIVATE)
        activated++;
    if (msg == TUI_DM_OPEN || msg == TUI_DM_CLOSE) {
        opens++;
        is_open[node_at(tui_dlg_get_sel(d, id))] = msg == TUI_DM_OPEN;
        tui_dlg_tree(d, id, count_nodes(), node_name, node, NULL);
    }
    return msg == TUI_DM_ACTIVATE;
}

static TuiGrid *grid;

static void make(const TuiGridHost *h)
{
    changes = opens = activated = 0;
    refuse = 0;
    memset(is_open, 0, sizeof is_open);
    fill_cells();
    dlg = tui_dlg_create(DLG_TEST_TABS, proc, NULL);
    CHECK(dlg != NULL);
    grid = tui_dlg_grid(dlg, ID_TEST_GRID, h, cells, ROWS, COLS);
    CHECK(grid != NULL);
    tui_dlg_tree(dlg, ID_TEST_TREE, count_nodes(), node_name, node, NULL);
}

static int focus_id(void)
{
    return dlg->focus >= 0 ? (int)dlg->ctl[dlg->focus].id : 0;
}

static u16 page(void)
{
    return tui_dlg_get_sel(dlg, ID_TEST_TABS);
}

/* ---- tabs ---- */

static void on_first(void)
{
    CHECK_EQ(page(), 0);
    CHECK(dt_sees("Name:") && !dt_sees("Col 1"));
    CHECK_EQ(focus_id(), ID_TEST_TABS);
}

static void on_grid(void)
{
    CHECK_EQ(page(), 1);
    CHECK(!dt_sees("Name:") && dt_sees("Col 1"));
}

static void on_name(void)
{
    CHECK_EQ(focus_id(), ID_TEST_NAME);
}

static void on_tree(void)
{
    CHECK_EQ(page(), 2);
    CHECK_EQ(focus_id(), ID_TEST_TABS);
    CHECK(dt_sees("+ a") && !dt_sees("Col 1"));
}

static void on_ok(void)
{
    CHECK_EQ(focus_id(), IDOK);
}

static void click_rows(void)
{
    tk_mouse(SM_PRESS, 1, CX + 1 + 12, CY + 1);
    tk_mouse(SM_RELEASE, 1, CX + 1 + 12, CY + 1);
}

static void test_tabs(void)
{
    static const Step s[] = {
        { 0, NULL, on_first }, { SK_RIGHT, NULL, NULL }, { 0, NULL, on_grid },
        { SK_LEFT, NULL, NULL }, { 0, NULL, on_first },
        { SK_TAB, NULL, NULL }, { 0, NULL, on_name },
        { SK_ALT | 't', NULL, NULL }, { 0, NULL, on_tree },
        { 'g', NULL, NULL }, { 0, NULL, on_first },
        { SK_TAB, NULL, NULL }, { 'x', NULL, NULL },
        { SK_CTRL | SK_PGUP, NULL, NULL }, { 0, NULL, on_tree },
        { SK_CTRL | SK_PGDN, NULL, NULL }, { 0, NULL, on_first },
        { 0, NULL, click_rows }, { 0, NULL, on_grid },
        { SK_SHIFT | SK_TAB, NULL, NULL },
        { SK_SHIFT | SK_TAB, NULL, NULL }, { 0, NULL, on_ok },
        { SK_ENTER, NULL, NULL }
    };
    char buf[32];

    CHECK(tk_open_mem(80, 25));
    make(&host);
    SCRIPT(s);
    CHECK_EQ(tui_dlg_run(dlg), IDOK);
    tui_dlg_get_text(dlg, ID_TEST_NAME, buf, sizeof buf);
    CHECK_STR(buf, "x");
    CHECK_EQ(changes, 8);       /* pages, and the letter */
    tui_dlg_set_sel(dlg, ID_TEST_TABS, 2);
    CHECK_EQ(page(), 2);
    CHECK_EQ(changes, 8);
    tui_dlg_free(dlg);
    tk_close();
}

/* ---- the tree ---- */

static const char *selected(void)
{
    static char buf[16];

    tui_dlg_get_text(dlg, ID_TEST_TREE, buf, sizeof buf);
    return buf;
}

static void closed(void)
{
    CHECK_EQ(count_nodes(), 3);
    CHECK_STR(selected(), "a");
}

static void a_open(void)
{
    CHECK_EQ(count_nodes(), 5);
    CHECK(dt_sees("- a") && dt_sees("  + a2"));
}

static void deep(void)
{
    CHECK_STR(selected(), "a2x");
    CHECK_EQ(count_nodes(), 6);
}

static void at_a2(void)
{
    CHECK_STR(selected(), "a2");
}

static void at_b(void)
{
    CHECK_STR(selected(), "b");
}

static void click_c(void)
{
    int y = dt_find("+ c");

    CHECK(y > 0);
    tk_mouse(SM_PRESS, 1, CX + 2 + 1, y);
    tk_mouse(SM_RELEASE, 1, CX + 2 + 1, y);
}

static void c_open(void)
{
    CHECK_STR(selected(), "c");
    CHECK(dt_sees("- c") && dt_sees("c1"));
    CHECK_EQ(activated, 0);
}

static void test_tree(void)
{
    static const Step s[] = {
        { SK_ALT | 't', NULL, NULL }, { SK_TAB, NULL, NULL },
        { 0, NULL, closed }, { SK_RIGHT, NULL, NULL }, { 0, NULL, a_open },
        { SK_RIGHT, NULL, NULL }, { SK_DOWN, NULL, NULL },
        { '+', NULL, NULL }, { SK_RIGHT, NULL, NULL }, { 0, NULL, deep },
        { SK_LEFT, NULL, NULL }, { 0, NULL, at_a2 },
        { '-', NULL, NULL }, { '-', NULL, NULL }, { 0, NULL, a_open },
        { SK_LEFT, NULL, NULL }, { SK_LEFT, NULL, NULL },
        { 0, NULL, closed }, { 'b', NULL, NULL }, { 0, NULL, at_b },
        { SK_RIGHT, NULL, NULL }, { ' ', NULL, NULL }, { 0, NULL, at_b },
        { 0, NULL, click_c }, { 0, NULL, c_open },
        { SK_ENTER, NULL, NULL }, { SK_ESC, NULL, NULL }
    };

    CHECK(tk_open_mem(80, 25));
    make(&host);
    SCRIPT(s);
    CHECK_EQ(tui_dlg_run(dlg), IDCANCEL);
    CHECK_EQ(opens, 5);
    CHECK_EQ(activated, 1);
    tui_dlg_free(dlg);
    tk_close();
}

/* ---- the grid ---- */

static void cur_is(int row, int col)
{
    CHECK_EQ(grid->row, row);
    CHECK_EQ(grid->col, col);
    CHECK(tk_consistent());
}

static void at_0_1(void)
{
    cur_is(0, 1);
    CHECK_EQ(focus_id(), ID_TEST_GRID);
}

static void at_end(void)
{
    cur_is(ROWS - 1, COLS - 1);
    CHECK(dt_sees("r29c5") && dt_sees("Col 6") && !dt_sees("Col 1"));
}

static void at_1_2(void)
{
    cur_is(1, 2);
    CHECK_STR(cells[0][2], "new");
    CHECK(dt_sees("new"));
}

static void typing(void)
{
    CHECK(grid->edit != NULL);
    CHECK_STR(grid->edit, "r1cX2");
}

static void not_taken(void)
{
    CHECK(grid->edit != NULL);  /* refused: goes on */
    refuse = 0;
}

static void cleared(void)
{
    cur_is(2, 2);
    CHECK_STR(cells[1][2], "r1cX2");
    CHECK_STR(cells[2][2], "");
}

static void refuse_it(void)
{
    refuse = 1;
}

static void click_cell(void)
{
    /* Row 3 of the cells, the second column. */
    tk_mouse(SM_PRESS, 1, CX + 2 + 11 + 2, CY + 3 + 1 + 3);
    tk_mouse(SM_RELEASE, 1, CX + 2 + 11 + 2, CY + 3 + 1 + 3);
}

static void at_3_1(void)
{
    cur_is(3, 1);
    CHECK(grid->edit == NULL);
}

static void wheel(void)
{
    tk_mouse(SM_WHEEL_DOWN, 0, CX + 10, CY + 6);
}

static void at_6_1(void)
{
    cur_is(6, 1);
}

static void bar_page(void)
{
    tk_mouse(SM_PRESS, 1, CX + 2 + 39, CY + 3 + 1 + 5);
    tk_mouse(SM_RELEASE, 1, CX + 2 + 39, CY + 3 + 1 + 5);
}

static void at_13_1(void)
{
    cur_is(13, 1);
}

static void type_tag(void) { tui_no_char(0x141); }

/* A character that GUS has not begins an entry and is one place in it. */
static void test_grid_tag(void)
{
    static const Step s[] = {
        { SK_ALT | 'r', NULL, NULL }, { SK_TAB, NULL, NULL },
        { 0, NULL, type_tag }, { 'x', NULL, NULL }, { SK_LEFT, NULL, NULL },
        { SK_LEFT, NULL, NULL }, { 'a', NULL, NULL }, { SK_RIGHT, NULL, NULL },
        { 0, NULL, type_tag }, { SK_BKSP, NULL, NULL }, { 'b', NULL, NULL },
        { SK_ENTER, NULL, NULL }, { SK_ESC, NULL, NULL }
    };

    CHECK(tk_open_mem(80, 25));
    fill_cells();
    make(&host);
    SCRIPT(s);
    (void)tui_dlg_run(dlg);
    CHECK_STR(cells[0][0], "a{u+0141}bx");
    tui_dlg_free(dlg);
    tk_close();
}

static void test_grid(void)
{
    static const Step s[] = {
        { SK_ALT | 'r', NULL, NULL }, { SK_TAB, NULL, NULL },
        { SK_RIGHT, NULL, NULL }, { 0, NULL, at_0_1 },
        { SK_CTRL | SK_END, NULL, NULL }, { 0, NULL, at_end },
        { SK_CTRL | SK_HOME, NULL, NULL }, { SK_END, NULL, NULL },
        { SK_HOME, NULL, NULL }, { SK_PGDN, NULL, NULL },
        { SK_PGDN, NULL, NULL }, { SK_PGUP, NULL, NULL },
        { SK_PGUP, NULL, NULL }, { SK_RIGHT, NULL, NULL },
        { 0, NULL, at_0_1 },
        /* A character replaces the text, Down takes it. */
        { SK_RIGHT, NULL, NULL }, { 'n', NULL, NULL }, { 'e', NULL, NULL },
        { 'w', NULL, NULL }, { SK_DOWN, NULL, NULL }, { 0, NULL, at_1_2 },
        /* F2 changes it; what the host refuses stays open. */
        { SK_F1 + 1, NULL, NULL }, { SK_LEFT, NULL, NULL },
        { 'X', NULL, NULL }, { 0, NULL, typing }, { 0, NULL, refuse_it },
        { SK_ENTER, NULL, NULL }, { 0, NULL, not_taken },
        { SK_ENTER, NULL, NULL }, { SK_DOWN, NULL, NULL },
        { SK_DEL, NULL, NULL }, { 0, NULL, cleared },
        /* Esc gives up the text, not the dialog. */
        { 'z', NULL, NULL }, { SK_ESC, NULL, NULL }, { 0, NULL, cleared },
        { 0, NULL, click_cell }, { 0, NULL, at_3_1 },
        { 0, NULL, wheel }, { 0, NULL, at_6_1 },
        { 0, NULL, bar_page }, { 0, NULL, at_13_1 },
        /* What is typed when OK is pressed counts. */
        { SK_CTRL | SK_HOME, NULL, NULL }, { 'q', NULL, NULL },
        { SK_ALT | 'r', NULL, NULL }, { SK_TAB, NULL, NULL },
        { SK_TAB, NULL, NULL }, { SK_ENTER, NULL, NULL }
    };

    CHECK(tk_open_mem(80, 25));
    make(&host);
    SCRIPT(s);
    CHECK_EQ(tui_dlg_run(dlg), IDOK);
    CHECK_STR(cells[0][0], "q");
    tui_dlg_free(dlg);
    tk_close();
}

/* One that is only looked at: Enter and a second click choose. */
static void click_twice(void)
{
    click_cell();
    click_cell();
}

static void test_grid_look(void)
{
    static const Step s[] = {
        { SK_ALT | 'r', NULL, NULL }, { SK_TAB, NULL, NULL },
        { 'x', NULL, NULL }, { SK_ENTER, NULL, NULL },
        { 0, NULL, click_twice }, { SK_ESC, NULL, NULL }
    };

    CHECK(tk_open_mem(80, 25));
    make(&look_only);
    SCRIPT(s);
    CHECK_EQ(tui_dlg_run(dlg), IDCANCEL);
    CHECK_EQ(activated, 2);
    CHECK_STR(cells[0][0], "r0c0");
    tui_grid_count(grid, 0, 0);         /* an empty one */
    CHECK_EQ(tui_grid_key(grid, SK_DOWN), 1);
    CHECK_EQ(grid->row, 0);
    tui_dlg_free(dlg);
    tk_close();
}

/* ---- the grid in a window, moved about at random on a terminal ---- */

static TuiGrid own;

static void own_paint(TuiWin *w)
{
    (void)w;
    tui_grid_paint(&own);
}

static int own_event(TuiWin *w, const TuiEvent *ev)
{
    if (ev->type == TUI_EV_KEY || ev->type == TUI_EV_CHAR)
        return tui_grid_key(&own, ev->key);
    if (ev->type == TUI_EV_RESIZE)
        tui_grid_place(&own, w, 0, 0, tui_win_width(w), tui_win_height(w));
    if (ev->type == TUI_EV_FOCUS || ev->type == TUI_EV_BLUR)
        tui_grid_focus(&own, ev->type == TUI_EV_FOCUS);
    return 0;
}

static const TuiWinClass own_class = {
    "grid", KC_GRID, MENU_DEMO, own_paint, own_event, NULL, NULL, NULL, NULL,
    NULL
};

static void test_grid_window(void)
{
    static const u16 keys[] = {
        SK_UP, SK_DOWN, SK_LEFT, SK_RIGHT, SK_PGUP, SK_PGDN, SK_HOME, SK_END,
        SK_CTRL | SK_HOME, SK_CTRL | SK_END, SK_TAB, SK_SHIFT | SK_TAB,
        SK_RIGHT, SK_DOWN, 'x', SK_ENTER, SK_ESC, SK_DEL, SK_BKSP
    };
    static const int size[3][2] = { { 80, 22 }, { 47, 9 }, { 30, 4 } };
    TuiWin *w;
    u32 seed = 4711;
    int i, k;

    for (k = 0; k < 3; k++) {
        CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
        fill_cells();
        refuse = 0;
        tui_grid_init(&own, &host, cells, ROWS, COLS);
        w = tui_win_open(&own_class, "GRID", 0, 1, size[k][0], size[k][1],
                         TW_DOC, NULL);
        CHECK(w != NULL);
        tui_grid_place(&own, w, 0, 0, tui_win_width(w), tui_win_height(w));
        tui_grid_focus(&own, 1);
        for (i = 0; i < 600; i++) {
            seed = seed * 1103515245UL + 12345;
            tui_key(keys[(seed >> 16) % GUS_COUNT(keys)]);
            if (!tk_consistent()) {
                printf("  after %d keys, size %d\n", i, k);
                CHECK(0);
                break;
            }
        }
        (void)tui_grid_done(&own, 0);
        if (k == 0) {
            tui_grid_go(&own, 4, 2);
            dt_start();
            tui_key(SK_RIGHT);
            tui_update();
            dt_bytes("a cell to the right", 60);
        }
        tk_close();
    }
}

/* ---- golden screens ---- */

static void gold_grid(void)
{
    dt_gold("tui_grid_vt100");
}

static void gold_tree(void)
{
    dt_gold("tui_tree_vt100");
}

static void test_golden(void)
{
    static const Step s[] = {
        { 0, "\033[C", NULL }, { 0, "\t", NULL },
        { 0, "\033[B", NULL }, { 0, "\033[C", NULL },
        { 0, NULL, gold_grid },
        { 0, "\t", NULL }, { 0, "\t", NULL }, { 0, "\t", NULL }, { 0, "\033[C", NULL },
        { 0, "\t", NULL }, { 0, "\033[C", NULL },
        { 0, NULL, gold_tree }, { 0, "\033", NULL }
    };

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    dt_prose();
    make(&host);
    SCRIPT(s);
    tui_dlg_run(dlg);
    tui_dlg_free(dlg);
    tk_close();
}

/* ---- the menu in one line ---- */

static const char *const tree123[] = {
    "Worksheet", "Range", "Copy", "Move", "File", "Print", "Graph", "Data",
    "System", "Quit"
};

static int hmenu_ctx;

static int item(void *ctx, int i, char *name, u16 nsize, char *help,
                u16 hsize)
{
    CHECK(ctx == &hmenu_ctx);
    if (i >= 10)
        return 0;
    gus_strlcpy(name, tree123[i], nsize);
    gus_fmt(help, hsize, "What %s does", tree123[i]);
    return 1;
}

static void help_range(void)
{
    CHECK(tk_shows(1, " Worksheet  Range  Copy"));
    CHECK(tk_shows(2, "What Range does"));
    CHECK(tk_shows(24, "Arrows Choose"));
}

static void help_quit(void)
{
    CHECK(tk_shows(2, "What Quit does"));
}

static void gold_hmenu(void)
{
    dt_gold("tui_hmenu_vt100");
}

static void click_file(void)
{
    const char *row = tk_row(1);
    const char *at = gus_strstr(row, "File", 0);

    CHECK(at != NULL);
    tk_mouse(SM_PRESS, 1, at != NULL ? (int)(at - row) : 0, 1);
}

static void click_away(void)
{
    tk_mouse(SM_PRESS, 1, 5, 12);
}

static int hmenu(const Step *s, int n)
{
    tk_step = s;
    tk_left = n;
    return tui_hmenu(1, item, &hmenu_ctx, 0);
}
#define HMENU(s) hmenu(s, (int)GUS_COUNT(s))

static void test_hmenu(void)
{
    static const Step pick[] = {
        { SK_RIGHT, NULL, NULL }, { 0, NULL, help_range },
        { SK_ENTER, NULL, NULL }
    };
    static const Step back[] = {
        { SK_LEFT, NULL, NULL }, { 0, NULL, help_quit },
        { SK_ESC, NULL, NULL }
    };
    static const Step by_letter[] = { { 'g', NULL, NULL } };
    static const Step wrong[] = {
        { 'x', NULL, NULL }, { SK_F10, NULL, NULL }
    };
    static const Step mouse[] = { { 0, NULL, click_file } };
    static const Step away[] = { { 0, NULL, click_away } };
    static const Step gold[] = {
        { 0, "\033[C", NULL }, { 0, NULL, gold_hmenu },
        { 0, "\033", NULL }
    };

    CHECK(tk_open_mem(80, 25));
    dt_prose();
    CHECK_EQ(HMENU(pick), 1);
    CHECK_EQ(HMENU(back), TUI_HM_BACK);
    CHECK_EQ(HMENU(by_letter), 6);
    CHECK_EQ(HMENU(wrong), TUI_HM_LEAVE);
    CHECK_EQ(HMENU(mouse), 4);
    CHECK_EQ(HMENU(away), TUI_HM_LEAVE);
    CHECK(tk_consistent());
    tk_close();
    /* Narrow: the line moves along. */
    CHECK(tk_open_mem(40, 25));
    CHECK_EQ(HMENU(back), TUI_HM_BACK);
    tk_close();
    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    dt_prose();
    CHECK_EQ(HMENU(gold), TUI_HM_BACK);
    tk_close();
}

/* ---- the context menu ---- */

static void menu_there(void)
{
    CHECK(tk_shows(10, "Undo"));
    CHECK(tui_modal() != NULL);
}

static void right_click(void)
{
    tk_mouse(SM_PRESS, 2, 20, 9);
    tk_mouse(SM_RELEASE, 2, 20, 9);
}

static void test_context(void)
{
    static const Step mouse[] = {
        { 0, NULL, right_click }, { 0, NULL, menu_there },
        { 'c', NULL, NULL }
    };
    static const Step keys[] = {
        { SK_SHIFT | SK_F10, NULL, NULL }, { SK_DOWN, NULL, NULL },
        { SK_ENTER, NULL, NULL }
    };

    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 60, 20, TW_DOC);
    RUN(mouse);
    CHECK_EQ(panes[0].cmd, CMD_EDIT_COPY);
    panes[0].cmd = 0;
    RUN(keys);
    CHECK_EQ(panes[0].cmd, CMD_EDIT_CUT);
    /* A window that uses the button itself gets no menu. */
    panes[0].eat = TUI_EV_MOUSE;
    panes[0].cmd = 0;
    right_click();
    tk_drain();
    CHECK_EQ(panes[0].cmd, 0);
    CHECK(panes[0].mice >= 2);
    tk_close();
}

/* ---- the mouse as an xterm reports it (1002 and 1006) ---- */

static void in_menu(void)
{
    CHECK(tk_shows(2, "Undo"));
}

static void test_xterm(void)
{
    /* Buttons and places are in decimal, both from 1; M: down, m: up. */
    static const Step click[] = {
        { 0, "\033[<0;12;8M", NULL }, { 0, "\033[<0;12;8m", NULL },
        { 0, "\033[<65;12;8M", NULL }
    };
    static const Step drag[] = {
        { 0, "\033[<0;20;3M", NULL }, { 0, "\033[<32;25;5M", NULL },
        { 0, "\033[<32;30;7M", NULL }, { 0, "\033[<0;30;7m", NULL }
    };
    static const Step menu[] = {
        { 0, "\033[<0;9;1M", NULL }, { 0, NULL, in_menu },
        { 0, "\033[<32;11;6M", NULL }, { 0, "\033[<0;11;6m", NULL }
    };
    static const Step context[] = {
        { 0, "\033[<2;15;12M", NULL }, { 0, "\033[<2;15;12m", NULL },
        { 0, "u", NULL }
    };
    TuiWin *w;

    CHECK(tk_open_tty("xterm", 80, 24, 0));
    w = tk_pane(0, 3, 2, 40, 12, TW_DOC);
    RUN(click);
    CHECK_EQ(panes[0].mice, 3);
    CHECK_EQ(panes[0].mx, 7);
    CHECK_EQ(panes[0].my, 4);
    CHECK_EQ(panes[0].last, SK_DOWN);   /* the wheel, not taken */
    RUN(drag);
    CHECK_EQ(w->x, 13);
    CHECK_EQ(w->y, 6);
    RUN(menu);
    CHECK_EQ(panes[0].cmd, CMD_EDIT_COPY);
    RUN(context);
    CHECK_EQ(panes[0].cmd, CMD_EDIT_UNDO);
    CHECK(tk_consistent());
    tk_close();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_tabs);
    GT_RUN(test_tree);
    GT_RUN(test_grid);
    GT_RUN(test_grid_tag);
    GT_RUN(test_grid_look);
    GT_RUN(test_grid_window);
    GT_RUN(test_golden);
    GT_RUN(test_hmenu);
    GT_RUN(test_context);
    GT_RUN(test_xterm);
    tk_end();
    return GT_END();
}
