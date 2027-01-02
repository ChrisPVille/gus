/* t_tui_dlg.c -- dialogs and their controls: accessors, focus, keys,
 * fields, lists, mouse, golden screens, bytes on a serial line. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "tui_dlg.h"
#include "contrast.h"

#define CX 11                   /* client corner of DLG_TEST_ALL, 80x25 */
#define CY 4

static TuiDlg *dlg;
static int last_msg, last_id;
static u16 changes, buttons, activated, ticks;
static int keep;                /* what the proc returns for buttons */
static int act;                 /* and for TUI_DM_ACTIVATE */

static const char *const fruit[] = {
    "Apple", "Banana", "Blackberry", "Cherry", "Damson", "Elderberry",
    "Fig", "Grape", "Hazelnut", "Lemon"
};

static void fruit_row(void *ctx, u16 row, char *buf, u16 size)
{
    CHECK(ctx == &changes && row < 10);
    gus_strlcpy(buf, fruit[row], size);
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    CHECK(ctx == &last_msg && (dlg == NULL || d == dlg));
    last_msg = msg;
    last_id = id;
    if (msg == TUI_DM_CHANGE)
        changes++;
    if (msg == TUI_DM_TICK)
        ticks++;
    if (msg == TUI_DM_BUTTON) {
        buttons++;
        return keep;
    }
    if (msg == TUI_DM_ACTIVATE) {
        activated++;
        return act;
    }
    return 0;
}

static void make(void)
{
    last_msg = last_id = keep = act = 0;
    changes = buttons = activated = ticks = 0;
    dlg = NULL;
    dlg = tui_dlg_create(DLG_TEST_ALL, proc, &last_msg);
    CHECK(dlg != NULL);
    tui_dlg_list(dlg, ID_TEST_LIST, 10, fruit_row, &changes);
    tui_dlg_list(dlg, ID_TEST_STYLE, 4, fruit_row, &changes);
    tui_dlg_list(dlg, ID_TEST_FONT, 10, fruit_row, &changes);
}

static int focus_is(int id)
{
    return dlg->focus >= 0 && dlg->ctl[dlg->focus].id == (u16)id;
}

static const char *text_of(int id)
{
    static char buf[80];

    tui_dlg_get_text(dlg, id, buf, sizeof buf);
    return buf;
}

/* Runs a script on a new dialog and frees it. */
#define TRY(steps, result) \
    do { SCRIPT(steps); CHECK_EQ(tui_dlg_run(dlg), (result)); } while (0)

/* ---- access ---- */

static void test_access(void)
{
    i32 v = 0;
    char small[4];

    CHECK(tk_open_mem(80, 25));
    CHECK(tui_dlg_create(9999, NULL, NULL) == NULL);
    CHECK_EQ(tui_dlg_run(NULL), IDCANCEL);
    tui_dlg_free(NULL);
    make();
    tui_dlg_set_text(dlg, ID_TEST_TEXT, "hello");
    CHECK_STR(text_of(ID_TEST_TEXT), "hello");
    tui_dlg_get_text(dlg, ID_TEST_TEXT, small, sizeof small);
    CHECK_STR(small, "hel");
    tui_dlg_set_text(dlg, ID_TEST_PASS, "a long password indeed");
    CHECK_EQ(strlen(text_of(ID_TEST_PASS)), 12);
    CHECK_EQ(tui_dlg_get_num(dlg, ID_TEST_NUM, &v), 0);
    tui_dlg_set_num(dlg, ID_TEST_NUM, 12345);
    CHECK(tui_dlg_get_num(dlg, ID_TEST_NUM, &v) && v == 12345);
    tui_dlg_set_text(dlg, ID_TEST_TEXT, "12x");
    CHECK_EQ(tui_dlg_get_num(dlg, ID_TEST_TEXT, &v), 0);
    CHECK_EQ(tui_dlg_get_check(dlg, ID_TEST_CASE), 0);
    tui_dlg_set_check(dlg, ID_TEST_CASE, 1);
    CHECK_EQ(tui_dlg_get_check(dlg, ID_TEST_CASE), 1);
    tui_dlg_set_check(dlg, ID_TEST_CASE, 0);
    CHECK_EQ(tui_dlg_get_check(dlg, ID_TEST_CASE), 0);
    CHECK_EQ(tui_dlg_get_radio(dlg, ID_TEST_UP), 0);
    tui_dlg_set_radio(dlg, ID_TEST_DOWN);
    CHECK_EQ(tui_dlg_get_radio(dlg, ID_TEST_UP), ID_TEST_DOWN);
    tui_dlg_set_radio(dlg, ID_TEST_ALL);
    CHECK_EQ(tui_dlg_get_radio(dlg, ID_TEST_DOWN), ID_TEST_ALL);
    CHECK_EQ(tui_dlg_get_radio(dlg, ID_TEST_CASE), 0);
    CHECK_EQ(tui_dlg_get_sel(dlg, ID_TEST_LIST), 0);
    tui_dlg_set_sel(dlg, ID_TEST_LIST, 7);
    CHECK_EQ(tui_dlg_get_sel(dlg, ID_TEST_LIST), 7);
    CHECK_STR(text_of(ID_TEST_LIST), "Grape");
    tui_dlg_set_sel(dlg, ID_TEST_LIST, 99);         /* no such row */
    CHECK_EQ(tui_dlg_get_sel(dlg, ID_TEST_LIST), 7);
    tui_dlg_list(dlg, ID_TEST_LIST, 3, fruit_row, &changes);
    CHECK_EQ(tui_dlg_get_sel(dlg, ID_TEST_LIST), 2);
    tui_dlg_set_sel(dlg, ID_TEST_STYLE, 1);
    CHECK_STR(text_of(ID_TEST_STYLE), "Banana");
    CHECK_STR(text_of(ID_TEST_FONT), "");
    tui_dlg_set_sel(dlg, ID_TEST_FONT, 6);
    CHECK_STR(text_of(ID_TEST_FONT), "Fig");
    tui_dlg_set_text(dlg, ID_TEST_FONT, "Quince");
    CHECK_STR(text_of(ID_TEST_FONT), "Quince");
    CHECK_STR(text_of(ID_TEST_APPLY), "&Apply");
    tui_dlg_set_text(dlg, ID_TEST_APPLY, "&Go");
    CHECK_STR(text_of(ID_TEST_APPLY), "&Go");
    tui_dlg_set_progress(dlg, ID_TEST_BAR, 5000);   /* at most 1000 */
    /* Unknown ids do no harm. */
    tui_dlg_set_text(dlg, 999, "x");
    tui_dlg_set_check(dlg, 999, 1);
    tui_dlg_set_radio(dlg, 999);
    tui_dlg_enable(dlg, 999, 0);
    tui_dlg_focus(dlg, 999);
    tui_dlg_set_progress(dlg, 999, 1);
    tui_dlg_refresh(dlg, 999);
    CHECK_STR(text_of(999), "");
    CHECK_EQ(changes, 0);                           /* none by the user */
    tui_dlg_free(dlg);
    tk_close();
}

/* ---- focus ---- */

#define SEE(id) static void see_##id(void) { CHECK(focus_is(id)); }
SEE(ID_TEST_TEXT)
SEE(ID_TEST_NUM)
SEE(ID_TEST_CASE)
SEE(ID_TEST_WHOLE)
SEE(ID_TEST_UP)
SEE(ID_TEST_DOWN)
SEE(ID_TEST_LIST)
SEE(ID_TEST_STYLE)
SEE(ID_TEST_FONT)
SEE(IDOK)
SEE(IDCANCEL)
SEE(IDHELP)

static void off_num(void)
{
    tui_dlg_enable(dlg, ID_TEST_NUM, 0);
    tui_dlg_enable(dlg, ID_TEST_PASS, 0);
}

static void test_focus(void)
{
    static const Step order[] = {
        { 0, 0, see_ID_TEST_TEXT }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_NUM }, { SK_TAB, 0, 0 }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_CASE }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_WHOLE }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_UP }, { SK_TAB, 0, 0 },     /* not the others */
        { 0, 0, see_ID_TEST_LIST }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_STYLE }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_FONT }, { SK_TAB, 0, 0 },
        { 0, 0, see_IDOK }, { SK_RIGHT, 0, 0 },
        { 0, 0, see_IDCANCEL }, { SK_LEFT, 0, 0 }, { 0, 0, see_IDOK },
        { SK_TAB, 0, 0 }, { SK_TAB, 0, 0 }, { SK_TAB, 0, 0 },
        { 0, 0, see_IDHELP }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_TEXT }, { SK_SHIFT | SK_TAB, 0, 0 },
        { 0, 0, see_IDHELP }, { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 },
        { 0, 0, see_ID_TEST_NUM }, { SK_UP, 0, 0 },
        { 0, 0, see_ID_TEST_TEXT }, { 0, 0, off_num }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_CASE }, { SK_ESC, 0, 0 }
    };
    static const Step hot[] = {
        { SK_ALT | 'p', 0, 0 }, { 0, 0, see_ID_TEST_NUM },
        { SK_ALT | 'n', 0, 0 }, { 0, 0, see_ID_TEST_TEXT },
        { 'c', 0, 0 }, { 0, 0, see_ID_TEST_TEXT },      /* typed */
        { SK_ALT | 'C', 0, 0 }, { 0, 0, see_ID_TEST_CASE },
        { 'd', 0, 0 }, { 0, 0, see_ID_TEST_WHOLE },     /* no prefix */
        { 'O', 0, 0 }, { 0, 0, see_ID_TEST_DOWN },
        { 's', 0, 0 }, { 0, 0, see_ID_TEST_STYLE },
        { SK_ALT | 'z', 0, 0 }, { 0, 0, see_ID_TEST_STYLE },
        { SK_ALT | 'a', 0, 0 }, { SK_ESC, 0, 0 }
    };

    CHECK(tk_open_mem(80, 25));
    make();
    TRY(order, IDCANCEL);
    CHECK_EQ(buttons, 1);
    CHECK_EQ(last_id, IDCANCEL);
    tui_dlg_free(dlg);
    make();
    TRY(hot, IDCANCEL);
    CHECK_STR(text_of(ID_TEST_TEXT), "c");
    CHECK(tui_dlg_get_check(dlg, ID_TEST_CASE));
    CHECK(tui_dlg_get_check(dlg, ID_TEST_WHOLE));
    CHECK_EQ(tui_dlg_get_radio(dlg, ID_TEST_UP), ID_TEST_DOWN);
    CHECK_EQ(buttons, 2);                           /* Apply and Cancel */
    tui_dlg_free(dlg);
    CHECK(tk_consistent());
    tk_close();
}

/* On a VT100: Esc with a letter at once is Alt; Esc alone cancels. */
static void test_vt_keys(void)
{
    static const Step s[] = {
        { 0, "\033p", 0 }, { 0, 0, see_ID_TEST_NUM }, { 0, "7", 0 },
        { 0, "\t\t", 0 }, { 0, 0, see_ID_TEST_CASE }, { 0, " ", 0 },
        { 0, "w", 0 }, { 0, "\033", 0 }
    };

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    make();
    TRY(s, IDCANCEL);
    CHECK_STR(text_of(ID_TEST_NUM), "7");
    CHECK(tui_dlg_get_check(dlg, ID_TEST_CASE));
    tui_dlg_free(dlg);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- marked letters ---- */

static void at_day(void) { CHECK(focus_is(ID_TEST_DAY)); }
static void at_hour(void) { CHECK(focus_is(ID_TEST_HOUR)); }
static void at_pick(void) { CHECK(focus_is(ID_TEST_PICK)); }
static void at_place(void) { CHECK(focus_is(ID_TEST_PLACE)); }

static void make_rows(void)
{
    last_msg = last_id = keep = act = 0;
    buttons = 0;
    dlg = NULL;
    dlg = tui_dlg_create(DLG_TEST_ROWS, proc, &last_msg);
    CHECK(dlg != NULL);
    tui_dlg_mark(dlg, ID_TEST_MARK, "People come");    /* P, e, o are taken */
}

static void test_letters(void)
{
    static const Step rows[] = {
        { SK_ALT | 'p', 0, 0 }, { SK_ALT | 'e', 0, 0 }, { 0, 0, at_day },
        { SK_ALT | 'e', 0, 0 }, { 0, 0, at_hour },
        { SK_ALT | 'e', 0, 0 }, { 0, 0, at_pick },
        { SK_ALT | 'p', 0, 0 }, { 0, 0, at_place },
        { SK_ALT | 'l', 0, 0 }, { SK_ALT | 'o', 0, 0 }
    };
    /* Without Alt: F10, then the letter, also in a field. */
    static const Step menu[] = {
        { SK_F10, 0, 0 }, { 'P', 0, 0 }, { 0, 0, at_place }, { 'p', 0, 0 },
        { SK_F10, 0, 0 }, { SK_TAB, 0, 0 },     /* back: to the button */
        { SK_F10, 0, 0 }, { SK_TAB, 0, 0 }, { 0, 0, at_hour },
        { SK_F10, 0, 0 }, { SK_ESC, 0, 0 },     /* taken back */
        { '9', 0, 0 }, { SK_F10, 0, 0 }, { 'c', 0, 0 }
    };
    static const Step vt[] = {
        { 0, "\033OP", 0 }, { 0, "p", 0 }, { 0, 0, at_place }, { 0, "x", 0 },
        { 0, "\033OP", 0 }, { 0, "o", 0 }
    };
    /* C and O belong to a control that has them. */
    static const Step own[] = {
        { SK_ALT | 'c', 0, 0 }, { SK_ALT | 'o', 0, 0 }, { SK_ESC, 0, 0 }
    };

    CHECK(tk_open_mem(80, 25));
    make_rows();
    TRY(rows, IDOK);
    CHECK(tui_dlg_get_check(dlg, ID_TEST_MARK));
    tui_dlg_free(dlg);
    make_rows();
    TRY(menu, IDCANCEL);
    CHECK_STR(text_of(ID_TEST_PLACE), "p");
    CHECK_STR(text_of(ID_TEST_HOUR), "9");
    tui_dlg_free(dlg);
    make();
    TRY(own, IDCANCEL);
    CHECK(tui_dlg_get_check(dlg, ID_TEST_CASE));
    CHECK(tui_dlg_get_check(dlg, ID_TEST_DOWN));
    tui_dlg_free(dlg);
    CHECK(tk_consistent());
    tk_close();

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    make_rows();
    TRY(vt, IDOK);
    CHECK_STR(text_of(ID_TEST_PLACE), "x");
    tui_dlg_free(dlg);
    tk_close();
}

/* ---- fields ---- */

static void all_selected(void)
{
    CHECK(dlg->ctl[dlg->focus].st & CS_SELALL);
}

static void refocus(void)
{
    CHECK_EQ(tui_dlg_focused(dlg), ID_TEST_TEXT);
    CHECK(!(dlg->ctl[dlg->focus].st & CS_SELALL));
    tui_dlg_focus(dlg, ID_TEST_TEXT);   /* as after a message about it */
    all_selected();
}

static void see_scrolled(void)
{
    CHECK(tk_shows(CY + 1, "stuvwxyz"));
    CHECK(!tk_shows(CY + 1, "abc"));
}

static void see_start(void)
{
    CHECK(tk_shows(CY + 1, "abcdefghijklmnopqrst"));
}

static void see_stars(void)
{
    CHECK(tk_shows(CY + 3, "*** "));
    CHECK(!tk_shows(CY + 3, "xyz"));
}

static void test_edit(void)
{
    static const Step edit[] = {
        { 0, 0, all_selected }, { 'a', 0, 0 }, { 'c', 0, 0 },
        { SK_LEFT, 0, 0 }, { 'b', 0, 0 }, { SK_END, 0, 0 }, { 'd', 0, 0 },
        { SK_HOME, 0, 0 }, { SK_DEL, 0, 0 }, { SK_BKSP, 0, 0 },
        { SK_RIGHT, 0, 0 }, { SK_BKSP, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step keep_text[] = {
        { SK_RIGHT, 0, 0 }, { ' ', 0, 0 }, { 'x', 0, 0 },
        { SK_CTRL | SK_LEFT, 0, 0 }, { '-', 0, 0 }, { SK_TAB, 0, 0 },
        { SK_UP, 0, 0 }, { 0, 0, all_selected }, { SK_LEFT, 0, 0 },
        { SK_BKSP, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step wipe[] = {
        { SK_BKSP, 0, 0 }, { SK_BKSP, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step again[] = {
        { 'a', 0, 0 }, { 'b', 0, 0 }, { 0, 0, refocus }, { 'c', 0, 0 },
        { 'd', 0, 0 }, { 0, 0, refocus }, { SK_END, 0, 0 }, { 'e', 0, 0 },
        { SK_ENTER, 0, 0 }
    };
    static const Step num[] = {
        { SK_TAB, 0, 0 }, { '1', 0, 0 }, { 'x', 0, 0 }, { '-', 0, 0 },
        { '2', 0, 0 }, { '3', 0, 0 }, { '4', 0, 0 }, { '5', 0, 0 },
        { '6', 0, 0 }, { SK_TAB, 0, 0 }, { 'x', 0, 0 }, { 'y', 0, 0 },
        { 'z', 0, 0 }, { 0, 0, see_stars }, { SK_ENTER, 0, 0 }
    };
    static Step longer[56];
    int i;

    CHECK(tk_open_mem(80, 25));
    make();
    tui_dlg_set_text(dlg, ID_TEST_TEXT, "old");
    TRY(edit, IDOK);
    CHECK_STR(text_of(ID_TEST_TEXT), "cd");
    CHECK_EQ(changes, 6);           /* Bksp at the start changes nothing */
    TRY(keep_text, IDOK);           /* the same dialog once more */
    CHECK_STR(text_of(ID_TEST_TEXT), "cd x");
    tui_dlg_focus(dlg, ID_TEST_TEXT);
    TRY(wipe, IDOK);
    CHECK_STR(text_of(ID_TEST_TEXT), "");
    TRY(again, IDOK);
    CHECK_STR(text_of(ID_TEST_TEXT), "cde");
    tui_dlg_set_text(dlg, ID_TEST_TEXT, "");
    TRY(num, IDOK);
    CHECK_STR(text_of(ID_TEST_NUM), "12345");
    CHECK_STR(text_of(ID_TEST_PASS), "xyz");
    /* 45 characters into a field of 20 cells that takes 40. */
    memset(longer, 0, sizeof longer);
    for (i = 0; i < 26; i++)
        longer[i].key = (u16)('a' + i);
    longer[26].fn = see_scrolled;
    longer[27].key = SK_HOME;
    longer[28].fn = see_start;
    longer[29].key = SK_END;
    longer[30].fn = see_scrolled;
    for (i = 31; i < 50; i++)
        longer[i].key = '.';
    longer[50].key = SK_ENTER;
    tui_dlg_focus(dlg, ID_TEST_TEXT);
    tk_step = longer;
    tk_left = 51;
    CHECK_EQ(tui_dlg_run(dlg), IDOK);
    CHECK_STR(text_of(ID_TEST_TEXT),
              "abcdefghijklmnopqrstuvwxyz..............");
    tui_dlg_free(dlg);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- check boxes, radio buttons, lists, combos ---- */

static void set_down(void)
{
    tui_dlg_set_radio(dlg, ID_TEST_DOWN);
}

static void test_marks(void)
{
    static const Step s[] = {
        { SK_ALT | 'c', 0, 0 }, { ' ', 0, 0 }, { SK_TAB, 0, 0 },
        { ' ', 0, 0 }, { SK_TAB, 0, 0 }, { 0, 0, see_ID_TEST_UP },
        { SK_UP, 0, 0 }, { SK_DOWN, 0, 0 }, { SK_RIGHT, 0, 0 },
        { 0, 0, see_ID_TEST_DOWN }, { SK_TAB, 0, 0 },
        { SK_SHIFT | SK_TAB, 0, 0 }, { 0, 0, see_ID_TEST_DOWN },
        { SK_LEFT, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step first[] = {
        { SK_ALT | 'd', 0, 0 }, { 0, 0, set_down }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_DOWN }, { SK_ENTER, 0, 0 }
    };

    CHECK(tk_open_mem(80, 25));
    make();
    TRY(s, IDOK);
    CHECK(!tui_dlg_get_check(dlg, ID_TEST_CASE));   /* twice */
    CHECK(tui_dlg_get_check(dlg, ID_TEST_WHOLE));
    CHECK_EQ(tui_dlg_get_radio(dlg, ID_TEST_ALL), ID_TEST_UP);
    CHECK_EQ(changes, 3 + 4);
    TRY(first, IDOK);
    tui_dlg_free(dlg);
    CHECK(tk_consistent());
    tk_close();
}

static u16 want_sel;

static void sel_is(void)
{
    static const u16 want[] = { 4, 8, 9, 0, 1, 2, 1, 5 };

    CHECK_EQ(tui_dlg_get_sel(dlg, ID_TEST_LIST), want[want_sel]);
    want_sel++;
}

static void see_open(void)
{
    CHECK(dlg->drop != NULL);
    CHECK(tk_shows(CY + 9, "+----"));
    CHECK(tk_shows(CY + 13, "Cherry"));
}

static void see_shut(void)
{
    CHECK(dlg->drop == NULL);
}

static void test_lists(void)
{
    static const Step list[] = {
        { SK_ALT | 'd', 0, 0 }, { SK_TAB, 0, 0 }, { SK_TAB, 0, 0 },
        { 0, 0, see_ID_TEST_LIST }, { SK_PGDN, 0, 0 }, { 0, 0, sel_is },
        { SK_RIGHT, 0, 0 }, { 0, 0, sel_is }, { SK_END, 0, 0 },
        { SK_DOWN, 0, 0 }, { 0, 0, sel_is }, { SK_HOME, 0, 0 },
        { SK_UP, 0, 0 }, { 0, 0, sel_is }, { 'b', 0, 0 }, { 0, 0, sel_is },
        { 'B', 0, 0 }, { 0, 0, sel_is }, { 'b', 0, 0 }, { 0, 0, sel_is },
        { 'e', 0, 0 }, { 0, 0, sel_is }, { 'q', 0, 0 }, { SK_ENTER, 0, 0 },
        { 0, 0, see_ID_TEST_LIST }, { SK_ESC, 0, 0 }
    };
    static const Step deflt[] = { { SK_ENTER, 0, 0 } };
    static const Step combo[] = {
        { SK_ALT | 's', 0, 0 },
        { SK_UP, 0, 0 }, { 0, 0, see_ID_TEST_LIST },    /* no arrow opens it */
        { SK_TAB, 0, 0 }, { 0, 0, see_ID_TEST_STYLE },
        { SK_DOWN, 0, 0 }, { 0, 0, see_shut }, { 0, 0, see_ID_TEST_FONT },
        { SK_UP, 0, 0 }, { 0, 0, see_ID_TEST_STYLE },
        { SK_ALT | SK_DOWN, 0, 0 }, { 0, 0, see_open },
        { SK_DOWN, 0, 0 }, { SK_ESC, 0, 0 }, { 0, 0, see_shut },
        { ' ', 0, 0 }, { 0, 0, see_open }, { SK_END, 0, 0 },
        { SK_UP, 0, 0 }, { SK_ENTER, 0, 0 }, { 0, 0, see_shut },
        { SK_TAB, 0, 0 }, { 0, 0, see_ID_TEST_FONT }, { 'x', 0, 0 },
        { 'y', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    /* On a closed one Enter is OK, as everywhere (the owner's rule). */
    static const Step shut[] = {
        { SK_ALT | 's', 0, 0 }, { 0, 0, see_ID_TEST_STYLE }, { SK_ENTER, 0, 0 }
    };
    /* What goes to an end or a page of an open one does nothing there (UX2-008). */
    static const Step keys[] = {
        { SK_ALT | 's', 0, 0 }, { SK_END, 0, 0 }, { SK_PGDN, 0, 0 },
        { SK_HOME, 0, 0 }, { SK_PGUP, 0, 0 }, { 0, 0, see_shut },
        { 0, 0, see_ID_TEST_STYLE }, { SK_ENTER, 0, 0 }
    };
    static const Step end[] = {
        { SK_ALT | 's', 0, 0 }, { SK_END, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step pick[] = {
        { SK_ALT | 'f', 0, 0 }, { SK_ALT | SK_DOWN, 0, 0 }, { SK_PGDN, 0, 0 },
        { SK_TAB, 0, 0 }, { 0, 0, see_IDOK },
        { SK_ALT | 's', 0, 0 }, { 'b', 0, 0 }, { SK_ENTER, 0, 0 }
    };

    CHECK(tk_open_mem(80, 25));
    make();
    act = 1;
    want_sel = 0;
    TRY(list, IDCANCEL);
    CHECK_EQ(want_sel, 8);
    CHECK_EQ(activated, 1);
    act = 0;                    /* now Enter presses OK */
    TRY(deflt, IDOK);
    CHECK_EQ(activated, 2);
    changes = 0;
    TRY(combo, IDOK);
    CHECK_EQ(tui_dlg_get_sel(dlg, ID_TEST_STYLE), 2);
    CHECK_STR(text_of(ID_TEST_STYLE), "Blackberry");
    CHECK_STR(text_of(ID_TEST_FONT), "xy");
    CHECK_EQ(changes, 3);
    TRY(shut, IDOK);
    changes = 0;
    TRY(keys, IDOK);
    TRY(end, IDOK);
    CHECK_EQ(changes, 0);
    CHECK_STR(text_of(ID_TEST_STYLE), "Blackberry");
    TRY(pick, IDOK);
    CHECK_STR(text_of(ID_TEST_FONT), "Grape");      /* 7 rows below */
    CHECK_STR(text_of(ID_TEST_STYLE), "Banana");
    tui_dlg_free(dlg);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- buttons ---- */

static void no_keep(void)
{
    CHECK_EQ(buttons, 1);
    CHECK_EQ(last_id, IDOK);
    keep = 0;
}

static void end_77(void)
{
    CHECK_EQ(last_id, ID_TEST_APPLY);
    tui_dlg_end(dlg, 77);
}

static void ok_off(void)
{
    tui_dlg_enable(dlg, IDOK, 0);
}

static void ok_on(void)
{
    CHECK_EQ(buttons, 0);
    tui_dlg_enable(dlg, IDOK, 1);
}

static int ends_at_once(TuiDlg *d, int msg, int id, void *ctx)
{
    CHECK(id == 0 && ctx == NULL);
    if (msg == TUI_DM_INIT)
        tui_dlg_end(d, IDYES);
    return 0;
}

static void test_buttons(void)
{
    static const Step kept[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, no_keep }, { SK_ENTER, 0, 0 }
    };
    static const Step apply[] = {
        { SK_ALT | 'a', 0, 0 }, { 0, 0, end_77 }
    };
    static const Step focus[] = {
        { SK_SHIFT | SK_TAB, 0, 0 }, { SK_LEFT, 0, 0 }, { SK_LEFT, 0, 0 },
        { 0, 0, see_IDCANCEL }, { SK_ENTER, 0, 0 }
    };
    static const Step space[] = {
        { SK_SHIFT | SK_TAB, 0, 0 }, { SK_LEFT, 0, 0 }, { SK_LEFT, 0, 0 },
        { SK_LEFT, 0, 0 }, { ' ', 0, 0 }
    };
    static const Step off[] = {
        { 0, 0, ok_off }, { SK_ENTER, 0, 0 }, { 0, 0, ok_on },
        { SK_KP_ENTER, 0, 0 }
    };
    TuiDlg *d;

    CHECK(tk_open_mem(80, 25));
    make();
    keep = 1;
    TRY(kept, IDOK);
    CHECK_EQ(buttons, 2);
    TRY(apply, 77);
    tui_dlg_focus(dlg, ID_TEST_TEXT);
    TRY(focus, IDCANCEL);
    tui_dlg_focus(dlg, ID_TEST_TEXT);
    TRY(space, IDOK);
    tui_dlg_focus(dlg, ID_TEST_TEXT);
    buttons = 0;
    TRY(off, IDOK);
    tui_dlg_free(dlg);
    d = tui_dlg_create(DLG_TEST_ALL, ends_at_once, NULL);
    CHECK_EQ(tui_dlg_run(d), IDYES);
    tui_dlg_free(d);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- the mouse ---- */

static void m_press(int x, int y)
{
    tk_mouse(SM_PRESS, 1, CX + x, CY + y);
}

static void m_click(int x, int y)
{
    m_press(x, y);
    tk_mouse(SM_RELEASE, 1, CX + x, CY + y);
}

static void m_check(void)
{
    m_click(4, 5);
}

static void m_radio(void)
{
    m_click(41, 3);
}

static void m_field(void)
{
    m_click(16, 1);
}

static void m_row(void)
{
    m_click(5, 10);
}

static void m_row_twice(void)
{
    CHECK_EQ(tui_dlg_get_sel(dlg, ID_TEST_LIST), 2);
    m_click(5, 10);
}

static void m_bar(void)
{
    CHECK_EQ(activated, 1);
    m_click(25, 12);                        /* the arrow down */
}

static void m_wheel(void)
{
    CHECK_EQ(tui_dlg_get_sel(dlg, ID_TEST_LIST), 3);
    tk_mouse(SM_WHEEL_UP, 0, CX + 5, CY + 10);
}

static void m_combo(void)
{
    CHECK_EQ(tui_dlg_get_sel(dlg, ID_TEST_LIST), 2);
    m_click(53, 8);
}

static void m_drop(void)
{
    see_open();
    m_click(40, 12);                        /* the third of the list */
}

static void m_miss(void)
{
    see_shut();
    m_press(7, 14);                         /* slides off the button */
    tk_mouse(SM_RELEASE, 1, 0, 0);
    tk_mouse(SM_PRESS, 1, 0, 0);            /* outside */
}

static void m_move(void)
{
    CHECK_EQ(buttons, 0);
    tk_mouse(SM_PRESS, 1, CX + 1, CY - 1);
    tk_mouse(SM_MOVE, 1, CX - 1, CY - 1);
    tk_mouse(SM_RELEASE, 1, CX - 1, CY - 1);
}

static void m_ok(void)
{
    CHECK_EQ(dlg->win->x, CX - 3);
    m_click(5, 14);
}

static void test_mouse(void)
{
    static const Step s[] = {
        { 0, 0, m_check }, { 0, 0, m_radio }, { 0, 0, see_ID_TEST_DOWN },
        { 0, 0, m_field }, { 'x', 0, 0 }, { 0, 0, m_row },
        { 0, 0, m_row_twice }, { 0, 0, m_bar }, { 0, 0, m_wheel },
        { 0, 0, m_combo }, { 0, 0, m_drop }, { 0, 0, m_miss },
        { 0, 0, m_move }, { 0, 0, m_ok }
    };

    CHECK(tk_open_mem(80, 25));
    dt_prose();
    make();
    act = 1;
    tui_dlg_set_text(dlg, ID_TEST_TEXT, "abcd");
    TRY(s, IDOK);
    CHECK(tui_dlg_get_check(dlg, ID_TEST_CASE));
    CHECK_STR(text_of(ID_TEST_TEXT), "abxcd");
    CHECK_STR(text_of(ID_TEST_STYLE), "Blackberry");
    tui_dlg_free(dlg);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- ticks, resizing, no memory ---- */

static void see_tick(void)
{
    CHECK_EQ(ticks, 1);
}

static void send_tick(void)
{
    tui_win_send(dlg->win, TUI_EV_TICK, 0);
}

static void size_small(void)
{
    tk_resize(70, 20);
}

static void see_small(void)
{
    CHECK(dlg->win->x + dlg->win->w <= 70);
    CHECK(tk_shows(dlg->win->y, "Every control"));
}

static void test_events(void)
{
    static const Step s[] = {
        { 0, 0, send_tick }, { 0, 0, see_tick }, { SK_ALT | 's', 0, 0 },
        { ' ', 0, 0 }, { 0, 0, size_small }, { 0, 0, see_small },
        { 0, 0, see_shut }, { SK_ESC, 0, 0 }
    };
    void *hog[64];
    int n = 0;

    CHECK(tk_open_mem(80, 25));
    make();
    ticks = 0;
    TRY(s, IDCANCEL);
    tui_dlg_free(dlg);
    while (n < 64 && (hog[n] = mem_palloc(mem_largest() > 8000 ? 8000 :
                                          1000)) != NULL)
        n++;
    CHECK(tui_dlg_create(DLG_TEST_ALL, NULL, NULL) == NULL);
    while (n > 0)
        mem_pfree(hog[--n]);
    tk_close();
}

/* ---- golden screens ---- */

static void gold_vt(void)
{
    dt_gold("tuidlg_vt100");
}

static void gold_mem(void)
{
    dt_gold("tuidlg_mem");
}

static void gold_drop(void)
{
    dt_gold("tuidrop_mem");
}

static void fill(void)
{
    tui_dlg_set_text(dlg, ID_TEST_TEXT, "whale");
    tui_dlg_set_num(dlg, ID_TEST_NUM, 42);
    tui_dlg_set_text(dlg, ID_TEST_PASS, "secret");
    tui_dlg_set_check(dlg, ID_TEST_WHOLE, 1);
    tui_dlg_set_radio(dlg, ID_TEST_DOWN);
    tui_dlg_set_sel(dlg, ID_TEST_LIST, 3);
    tui_dlg_set_sel(dlg, ID_TEST_STYLE, 1);
    tui_dlg_set_text(dlg, ID_TEST_FONT, "Courier");
    tui_dlg_set_text(dlg, ID_TEST_NOTE,
                     "A note that is too long for one line.");
    tui_dlg_set_progress(dlg, ID_TEST_BAR, 420);
    tui_dlg_enable(dlg, ID_TEST_APPLY, 0);
    tui_dlg_enable(dlg, ID_TEST_CASE, 0);
}

static void test_golden(void)
{
    static const Step vt[] = { { 0, 0, gold_vt }, { 0, "\033", 0 } };
    static const Step mem[] = {
        { 0, 0, gold_mem }, { SK_ALT | 's', 0, 0 }, { ' ', 0, 0 },
        { 0, 0, gold_drop }, { SK_ESC, 0, 0 }, { SK_ESC, 0, 0 }
    };

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    dt_prose();
    make();
    fill();
    TRY(vt, IDCANCEL);
    tui_dlg_free(dlg);
    tk_close();
    CHECK(tk_open_mem(80, 25));
    dt_prose();
    make();
    fill();
    TRY(mem, IDCANCEL);
    tui_dlg_free(dlg);
    tk_close();
}

/* ---- bytes ---- */

static void b_open(void)
{
    dt_bytes("open a 50x12 dialog", 980);
}

static void b_first(void)
{
    dt_start();                 /* the first character replaced the text */
}

static void b_char(void)
{
    dt_bytes("type a character at the end of a field", 30);
}

static void b_button(void)
{
    dt_bytes("move between two buttons", 60);
}

static void test_bytes(void)
{
    static const Step s[] = {
        { 0, 0, b_open }, { 0, "a", 0 }, { 0, 0, b_first }, { 0, "b", 0 },
        { 0, 0, b_char }, { 0, "c", 0 }, { 0, 0, b_char },
        { 0, "\t\t\t\t", 0 }, { 0, 0, b_first }, { 0, "\t", 0 },
        { 0, 0, b_button }, { 0, "\033", 0 }
    };

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    dt_prose();
    dlg = tui_dlg_create(DLG_TEST_EIGHT, NULL, NULL);
    printf("  its memory: %u bytes\n",
           (unsigned)(sizeof(TuiDlg) + 8 * sizeof(Ctl)));
    dt_start();
    TRY(s, IDCANCEL);
    tui_update();
    dt_bytes("close it and go back to the text", 900);
    tui_dlg_free(dlg);
    CHECK(tk_consistent());
    tk_close();
}

/* All that the dialog shows can be read in every theme, also what is off and
 * an error, and the button of Enter has a mark of its own (OWN-12). */
static void look_colors(void)
{
    static const char *const names[] = { "blue", "dark", "mono" };
    u16 t;
    int y, marked = 0;

    tui_dlg_enable(dlg, ID_TEST_APPLY, 0);
    tui_dlg_enable(dlg, ID_TEST_CASE, 0);
    for (t = 0; t < GUS_COUNT(names); t++) {
        tui_theme_set(names[t]);
        tui_update();
        CHECK(co_screen(0, 0, 80, 25));
    }
    for (y = 0; y < 25; y++)
        marked += tk_shows(y, "<<  OK  >>  < Cancel >");
    CHECK_EQ(marked, 1);
}

static void test_contrast(void)
{
    static const Step look[] = { { 0, 0, look_colors }, { SK_ESC, 0, 0 } };

    CHECK(tk_open_mem(80, 25));
    make();
    TRY(look, IDCANCEL);
    tui_dlg_free(dlg);
    tk_close();
}

/* ---- a character that GUS has not ---- */

static void type_tag(void) { tui_no_char(0x141); }
static void see_secret(void) { CHECK_EQ(tui_tag_did, TUI_TAG_SECRET); }
static void see_not(void) { CHECK_EQ(tui_tag_did, TUI_TAG_NOT); }
static void see_file(void) { CHECK_EQ(tui_tag_did, TUI_TAG_FILE); }
static void see_full(void) { CHECK_EQ(tui_tag_did, TUI_TAG_FULL); }
static void see_in(void) { CHECK_EQ(tui_tag_did, TUI_TAG_IN); }

static void test_tags(void)
{
    static const Step in[] = {
        { 0, 0, type_tag }, { 0, 0, see_in }, { 'x', 0, 0 }, { SK_LEFT, 0, 0 },
        { SK_LEFT, 0, 0 }, { 'a', 0, 0 }, { SK_RIGHT, 0, 0 }, { 'b', 0, 0 },
        { 0, 0, type_tag }, { 0, 0, type_tag }, { SK_BKSP, 0, 0 },
        { SK_HOME, 0, 0 }, { SK_RIGHT, 0, 0 }, { SK_DEL, 0, 0 },
        { SK_TAB, 0, 0 }, { 0, 0, type_tag }, { 0, 0, see_not },
        { SK_TAB, 0, 0 }, { 0, 0, type_tag }, { 0, 0, see_secret },
        { SK_ENTER, 0, 0 }
    };
    static const Step full[] = {        /* 40 characters go in */
        { SK_END, 0, 0 }, { 0, 0, type_tag }, { 0, 0, see_full },
        { SK_BKSP, 0, 0 }, { 0, 0, type_tag }, { 0, 0, see_in },
        { SK_ENTER, 0, 0 }
    };
    static const Step file[] = {
        { 0, 0, type_tag }, { 0, 0, see_file }, { 'x', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    char buf[20] = "";

    CHECK(tk_open_mem(80, 25));
    make();
    tui_dlg_focus(dlg, ID_TEST_TEXT);
    TRY(in, IDOK);
    CHECK_STR(text_of(ID_TEST_TEXT), "ab{u+0141}x");
    CHECK_STR(text_of(ID_TEST_NUM), "");
    CHECK_STR(text_of(ID_TEST_PASS), "");
    tui_dlg_set_text(dlg, ID_TEST_TEXT, "123456789012345678901234567890123");
    tui_dlg_focus(dlg, ID_TEST_TEXT);
    TRY(full, IDOK);
    CHECK_STR(text_of(ID_TEST_TEXT), "12345678901234567890123456789012{u+0141}");
    tui_dlg_free(dlg);
    SCRIPT(file);
    CHECK_EQ(tui_prompt_file("Name", "Name:", buf, sizeof buf), IDOK);
    CHECK_STR(buf, "x");
    CHECK(tk_consistent());
    tk_close();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_access);
    GT_RUN(test_focus);
    GT_RUN(test_vt_keys);
    GT_RUN(test_letters);
    GT_RUN(test_edit);
    GT_RUN(test_tags);
    GT_RUN(test_marks);
    GT_RUN(test_lists);
    GT_RUN(test_buttons);
    GT_RUN(test_mouse);
    GT_RUN(test_events);
    GT_RUN(test_golden);
    GT_RUN(test_bytes);
    GT_RUN(test_contrast);
    tk_end();
    return GT_END();
}
