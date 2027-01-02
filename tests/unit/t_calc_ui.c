/* t_calc_ui.c -- Calc's window: moving, selecting, typing, the clipboard,
 * sheets, sorting, finding, undo, saving and recovery through the kit. */
#include "gus.h"
#include "gtest.h"
#include "t_cw.h"
#include "contrast.h"
#include "ca_rule.h"
#include "t_lockhelp.h"
#include "t_hog.h"

static void new_book(void)
{
    CHECK_EQ(app_new("calc"), GE_OK);
    cw_drain();
}

/* Closes the window without saving. */
static void drop_book(void)
{
    static const Step no[] = { { 'n', 0, 0 } }, n[] = { { 0, "n", 0 } };

    if (doc_modified(cw_win()->d->doc) && tt_vt.cells != NULL)
        ASKING(n, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    else if (doc_modified(cw_win()->d->doc))
        ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    else
        cw_cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK(ca_wins == NULL);
}

/* Every line kept is what making it again gives. */
static void lines_right(void)
{
    static u8 was[CA_VCOLS * 4];
    CaWin *w = cw_win();
    u16 i;

    cw_drain();
    for (i = 0; i < w->rows; i++) {
        CHECK(!w->line[i]->bad && w->line[i]->d0 > w->line[i]->d1);
        memcpy(was, w->line[i]->text, 2U * w->width);
        w->line[i]->bad = 1;
        tui_win_invalidate(w->win, 0, CA_HEAD + i, 80, 1);
        tui_update();
        CHECK(memcmp(was, w->line[i]->text, 2U * w->width) == 0);
    }
    CHECK(tk_consistent());
}

/* Keys typed under the box of a save go into the cell, the first one too. */
static void test_type_ahead(void)
{
    static const char keys[] = "4711\n";
    u32 t;
    int i;

    cw_open_mem();
    new_book();
    cw_go("J21");
    tui_progress_begin("Saving", "BUDGET.GC");
    for (t = os_ticks(); os_ticks() - t < 400; )
        ;
    for (i = 0; keys[i]; i++) {
        tk_key((u16)(keys[i] == '\n' ? SK_ENTER : keys[i]));
        CHECK_EQ(tui_progress_update((u16)(i * 100)), GE_OK);
    }
    tui_progress_end();
    cw_drain();
    CHECK_STR(cw_text("J21"), "4711");
    drop_book();
    cw_close();
}

static void test_typing(void)
{
    CaWin *w;

    cw_open_mem();
    new_book();
    w = cw_win();
    cw_type("Rent\t1200\n");
    CHECK_STR(cw_sel(), "B2");
    cw_go("A2");
    cw_type("Food\t450.5\n");
    cw_go("B3");
    cw_type("=B1+B2\n");
    CHECK_STR(cw_show("B3"), "1650.5");
    CHECK(tk_shows(6, "1650.5"));
    /* a change calculates again */
    cw_go("B1");
    cw_type("1300\n");
    CHECK_STR(cw_show("B3"), "1750.5");
    CHECK(tk_shows(6, "1750.5"));
    lines_right();
    /* Esc takes an entry back, also from pointing */
    cw_go("A5");
    cw_type("abc");
    CHECK_EQ(w->mode, CM_ENTER);
    tk_type(SK_ESC);
    CHECK_EQ(w->mode, CM_READY);
    CHECK_STR(cw_text("A5"), "");
    /* pointing: B4 =SUM(B1:B3) */
    cw_go("B4");
    cw_type("=SUM(");
    tk_type(SK_UP);
    CHECK_EQ(w->mode, CM_POINT);
    CHECK_STR(w->text, "=SUM(B3");
    tk_type(SK_UP);
    tk_type(SK_UP);
    CHECK_STR(w->text, "=SUM(B1");
    tk_type(SK_DOWN | SK_SHIFT);
    tk_type(SK_DOWN | SK_SHIFT);
    CHECK_STR(w->text, "=SUM(B1:B3");
    cw_type(")+");
    tk_type(SK_LEFT);
    CHECK_STR(w->text, "=SUM(B1:B3)+A4");
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);
    cw_type("\n");
    CHECK_STR(cw_text("B4"), "=SUM(B1:B3)");
    CHECK_STR(cw_show("B4"), "3501");
    lines_right();
    /* an arrow ends an entry */
    cw_go("D1");
    cw_type("7");
    tk_type(SK_RIGHT);
    cw_drain();
    CHECK_STR(cw_sel(), "E1");
    CHECK_STR(cw_show("D1"), "7");
    /* editing */
    cw_go("D1");
    tk_type(SK_F1 + 1);
    CHECK_EQ(w->mode, CM_EDIT);
    tk_type(SK_LEFT);
    cw_type("1\n");
    CHECK_STR(cw_show("D1"), "17");
    /* $ */
    cw_go("D2");
    cw_type("=d1");
    tk_type(SK_F1 + 3);
    CHECK_STR(w->text, "=$d$1");
    tk_type(SK_F1 + 3);
    CHECK_STR(w->text, "=d$1");
    tk_type(SK_F1 + 3);
    CHECK_STR(w->text, "=$d1");
    tk_type(SK_F1 + 3);
    CHECK_STR(w->text, "=d1");
    tk_type(SK_F1 + 3);
    cw_type("\n");
    CHECK_STR(cw_text("D2"), "=$D$1");
    /* a mistake keeps the entry, with the cursor at it */
    cw_go("D3");
    cw_type("=SUM(1;;\n");
    CHECK(w->mode == CM_EDIT);
    CHECK_STR(cw_text("D3"), "");
    tk_type(SK_ESC);
    /* clearing, undo, redo */
    cw_go("B1");
    tk_type(SK_DEL);
    cw_drain();
    CHECK_STR(cw_show("B3"), "450.5");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(cw_show("B3"), "1750.5");
    CHECK_EQ(cw_cmd(CMD_EDIT_REDO, NULL), GE_OK);
    CHECK_STR(cw_show("B3"), "450.5");
    /* the sum of the numbers above */
    cw_cmd(CMD_EDIT_UNDO, NULL);
    cw_go("D3");
    cw_cmd(CMD_CALC_SUM, NULL);
    CHECK_STR(w->text, "=SUM(D1:D2)");
    cw_type("\n");
    CHECK_STR(cw_show("D3"), "34");
    lines_right();
    drop_book();
    cw_close();
}

static void test_overflow(void)
{
    cw_open_mem();
    new_book();
    cw_type("A text that is longer than a column\n");
    CHECK(tk_shows(4, "A text that is longer than a column"));
    /* A cell at its right cuts it, and lets it go again. */
    cw_go("C1");
    cw_type("5\n");
    CHECK(tk_shows(4, "A text that is longe"));
    CHECK(!tk_shows(4, "longer"));
    lines_right();
    cw_go("C1");
    tk_type(SK_DEL);
    cw_drain();
    CHECK(tk_shows(4, "longer than a column"));
    lines_right();
    /* in several steps before painting */
    cw_go("A2");
    cw_type("Another text that is long\n");
    cw_go("A2");
    tk_type(SK_DEL);
    cw_drain();
    CHECK(!tk_shows(5, "long"));
    lines_right();
    drop_book();
    cw_close();
}

static void test_moving(void)
{
    CaWin *w;
    int i;

    cw_open_mem();
    new_book();
    w = cw_win();
    for (i = 0; i < 30; i++)
        tk_type(SK_DOWN);
    CHECK_STR(cw_sel(), "A31");
    lines_right();
    tk_type(SK_PGDN);
    lines_right();
    tk_type(SK_PGUP);
    CHECK_STR(cw_sel(), "A31");
    for (i = 0; i < 12; i++)
        tk_type(SK_RIGHT);
    CHECK_STR(cw_sel(), "M31");
    CHECK(w->left > 0);
    lines_right();
    tk_type(SK_HOME);
    CHECK_STR(cw_sel(), "A31");
    tk_type(SK_UP | SK_SHIFT);
    tk_type(SK_RIGHT | SK_SHIFT);
    CHECK_STR(cw_sel(), "A30:B31");
    tk_type(SK_ESC);
    CHECK_STR(cw_sel(), "B30");
    /* extend mode */
    cw_cmd(CMD_EDIT_EXTEND, NULL);
    tk_type(SK_DOWN);
    tk_type(SK_DOWN);
    CHECK_STR(cw_sel(), "B30:B32");
    tk_type(SK_ESC);
    tk_type(SK_UP);
    CHECK_STR(cw_sel(), "B31");
    /* ends of blocks */
    cw_go("B2");
    cw_type("1\n2\n3\n");
    cw_go("B9");
    cw_type("9\n");
    cw_go("B2");
    tk_type(SK_DOWN | SK_CTRL);
    CHECK_STR(cw_sel(), "B4");
    tk_type(SK_DOWN | SK_CTRL);
    CHECK_STR(cw_sel(), "B9");
    tk_type(SK_DOWN | SK_CTRL);
    CHECK_STR(cw_sel(), "B8192");
    tk_type(SK_UP | SK_CTRL);
    CHECK_STR(cw_sel(), "B9");
    tk_type(SK_UP | SK_CTRL);
    CHECK_STR(cw_sel(), "B4");
    tk_type(SK_UP | SK_CTRL);
    CHECK_STR(cw_sel(), "B2");
    tk_type(SK_END | SK_CTRL);
    CHECK_STR(cw_sel(), "B9");
    tk_type(SK_HOME | SK_CTRL);
    CHECK_STR(cw_sel(), "A1");
    CHECK_EQ(cw_cmd(CMD_EDIT_GOTO, "iv8192"), GE_OK);
    CHECK_STR(cw_sel(), "IV8192");
    tk_type(SK_RIGHT);
    tk_type(SK_DOWN);
    tk_type(SK_PGDN);
    CHECK_STR(cw_sel(), "IV8192");
    lines_right();
    CHECK_EQ(cw_cmd(CMD_EDIT_GOTO, "iw1"), GE_NOTFOUND);
    /* frozen titles stay */
    cw_go("B2");
    cw_type("");
    CHECK_EQ(cw_cmd(CMD_CALC_FREEZE, NULL), GE_OK);
    CHECK(w->frow == 1 && w->fcol == 1);
    cw_go("A1");
    cw_type("Title\n");
    cw_go("H200");
    CHECK(tk_shows(4, "Title"));
    CHECK(tk_shows(4, "    1 Title"));
    lines_right();
    tk_type(SK_PGUP);
    tk_type(SK_UP);
    lines_right();
    cw_cmd(CMD_CALC_FREEZE, NULL);
    CHECK(w->frow == 0 && w->fcol == 0);
    lines_right();
    drop_book();
    cw_close();
}

#ifdef GUS_HOST
#define PART 700
#else
#define PART 40
#endif

/* The screen after a movement is the one that painting all again gives. */
static void screen_right(u32 step)
{
    static ScrCell was[80 * 25];
    CaWin *w = cw_win();
    int x, y, bad = 0;

    cw_drain();
    for (y = 0; y < 25; y++)
        for (x = 0; x < 80; x++)
            was[y * 80 + x] = *scr_cell(x, y);
    for (y = 0; y < (int)w->rows; y++)
        w->line[y]->bad = 1;
    tui_win_invalidate(w->win, 0, 0, 0, 0);
    tui_update();
    for (y = 0; y < 25; y++)
        for (x = 0; x < 80; x++)
            if (memcmp(&was[y * 80 + x], scr_cell(x, y), sizeof was[0])) {
                if (bad++ == 0)
                    printf("step %lu: %d,%d\n", (unsigned long)step, x, y);
            }
    CHECK_EQ(bad, 0);
    CHECK(tk_consistent());
}

static u16 draw(u16 n)
{
    static u32 seed = 7;

    seed = seed * 1103515245UL + 12345UL;
    return (u16)((seed >> 16) % n);
}

/* Moving over columns of different widths, long texts, bold cells and a
 * selection, with and without frozen columns, and typing between. */
static void test_scrolling(void)
{
    static const u16 cmds[] = {
        CMD_EDIT_RIGHT, CMD_EDIT_RIGHT, CMD_EDIT_RIGHT, CMD_EDIT_RIGHT,
        CMD_EDIT_LEFT, CMD_EDIT_LEFT, CMD_EDIT_LEFT, CMD_EDIT_DOWN,
        CMD_EDIT_DOWN, CMD_EDIT_UP, CMD_EDIT_PAGEDOWN, CMD_EDIT_PAGEUP,
        CMD_EDIT_WORDRIGHT, CMD_EDIT_WORDLEFT, CMD_EDIT_HOME, CMD_EDIT_END,
        CMD_EDIT_SELECT_RIGHT, CMD_EDIT_SELECT_LEFT, CMD_EDIT_SELECT_DOWN
    };
    CaWin *w;
    CaCol wide;
    CaEdit e;
    u32 step;
    u16 i, k, n;
    char text[60];

    cw_open_mem();
    new_book();
    w = cw_win();
    ca_begin(&e, w->d->doc);
    for (i = 0; i < 40; i += 3) {
        ca_col_get(ca_sheet(w->d->b, w->sheet), i, &wide);
        wide.width = (u8)(1 + draw(24));
        ca_col(&e, w->sheet, i, &wide);
    }
    CHECK_EQ(ca_end(&e), GE_OK);
    for (step = 0; step < 3 * PART; step++) {
        if (step == PART || step == 2 * PART) {
            cw_go(step == PART ? "C3" : "A1");
            cw_cmd(CMD_CALC_FREEZE, NULL);
            if (step == 2 * PART) {
                cw_go("B1");
                cw_cmd(CMD_CALC_FREEZE, NULL);
            }
        }
        k = draw(GUS_COUNT(cmds) + 5);
        if (k < GUS_COUNT(cmds)) {
            for (n = draw(4); n + 1 > 0 && n < 4; n--)
                cw_cmd(cmds[k], NULL);
        } else if (k == GUS_COUNT(cmds)) {
            cw_cmd(CMD_TEXT_BOLD, NULL);
        } else {
            n = draw(k & 1 ? 9 : 50);
            for (i = 0; i < n; i++)
                text[i] = (char)('a' + draw(26));
            text[n] = 0;
            cw_type(text);
            cw_type("\n");
        }
        screen_right(step);
    }
    drop_book();
    cw_close();
}

/* The fields of the last line, and a message that says why not. */
static void test_last_line(void)
{
    int i;

    cw_open_mem();
    new_book();
    cw_type("1\n2\n3.5\nno number\n");
    cw_go("A2");
    cw_drain();
    CHECK(tk_shows(24, "A2 "));
    CHECK(tk_shows(24, "READY"));
    CHECK(!tk_shows(24, "Sum"));
    CHECK(tk_shows(24, "Changed"));
    cw_go("A1:B4");
    cw_drain();
    CHECK(tk_shows(24, "A1:B4 "));
    CHECK(tk_shows(24, "4x2"));
    CHECK(tk_shows(24, "Sum 6.50"));
    CHECK(tk_shows(24, "SELECT"));
    /* text only has no sum */
    cw_go("A4:B4");
    cw_drain();
    CHECK(tk_shows(24, "1x2"));
    CHECK(!tk_shows(24, "Sum"));
    tk_type(SK_ESC);
    cw_drain();
    CHECK(tk_shows(24, "READY"));
    /* "No filter here" stays until a key, which then does what it does */
    (void)cw_cmd(CMD_CALC_FILTER_AGAIN, NULL);
    for (i = 0; i < 20; i++)
        tui_status_tick();
    CHECK(tk_shows(24, "No filter here"));
    CHECK(!tk_shows(24, "READY"));
    cw_go("A4");
    tk_type(SK_UP);
    cw_drain();
    CHECK_STR(cw_sel(), "A3");
    CHECK(!tk_shows(24, "No filter here"));
    CHECK(tk_shows(24, "READY"));
    drop_book();
    cw_close();
}

/* Cells that had something in them are not pasted over without a word. */
static void test_paste_over(void)
{
    static const char text[] = "x\ty\nz\n";

    cw_open_mem();
    new_book();
    cw_type("1\n2\n3\n");
    ed_clip_set_text((const u8 *)text, sizeof text - 1);
    cw_go("C1");
    CHECK_EQ(cw_cmd(CMD_CALC_PASTEVALUES, NULL), GE_OK);
    CHECK(dt_sees("Pasted: 2x2 cells   Ctrl+Z Undo"));
    CHECK(!dt_sees("Replaced"));
    cw_go("A1");
    CHECK_EQ(cw_cmd(CMD_CALC_PASTEVALUES, NULL), GE_OK);
    CHECK(dt_sees("Pasted: 2x2 cells. Replaced: 2   Ctrl+Z Undo"));
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(cw_text("A1"), "1");
    CHECK_STR(cw_text("A2"), "2");
    /* Calc's own cells, copied and cut; those that only move are not lost. */
    cw_go("A1:A2");
    cw_cmd(CMD_EDIT_COPY, NULL);
    cw_go("A3");
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK(dt_sees("Pasted: 2x1 cells. Replaced: 1   Ctrl+Z Undo"));
    cw_go("A1:A3");
    cw_cmd(CMD_EDIT_CUT, NULL);
    cw_go("A2");
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK(dt_sees("Pasted: 3x1 cells. Replaced: 1   Ctrl+Z Undo"));
    CHECK_STR(cw_text("A4"), "1");
    /* Those of another session. */
    cw_go("A2:A4");
    cw_cmd(CMD_EDIT_COPY, NULL);
    ca_clip_free();
    cw_go("A1");
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK(dt_sees("Pasted: 3x1 cells. Replaced: 2   Ctrl+Z Undo"));
    /* One cell, over nothing. */
    cw_go("A1");
    cw_cmd(CMD_EDIT_COPY, NULL);
    cw_go("F9");
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK(dt_sees("Pasted: 1 cell   Ctrl+Z Undo"));
    drop_book();
    cw_close();
}

static void test_clipboard(void)
{
    static const Step ok[] = { { SK_ENTER, 0, 0 } };
    static const Step no[] = { { 'n', 0, 0 } };
    static u8 buf[100];
    u16 n;

    cw_open_mem();
    new_book();
    cw_type("1\n2\n3\n");
    cw_go("B1");
    cw_type("=A1*10\n");
    cw_go("B1:B3");
    CHECK_EQ(cw_cmd(CMD_CALC_FILL_DOWN, NULL), GE_OK);
    CHECK_STR(cw_text("B3"), "=A3*10");
    CHECK_STR(cw_show("B3"), "30");
    /* copy: references keep their distance */
    CHECK_EQ(cw_cmd(CMD_EDIT_COPY, NULL), GE_OK);
    CHECK_STR(tui_stat_msg, "Copied");
    cw_go("C5");
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK_STR(cw_text("C5"), "=B5*10");
    CHECK_STR(cw_sel(), "C5:C7");
    /* values only, and again */
    cw_go("D1");
    CHECK_EQ(cw_cmd(CMD_CALC_PASTEVALUES, NULL), GE_OK);
    CHECK_STR(cw_text("D3"), "30");
    /* cut: they stay with their cells, and others follow */
    cw_go("A1:A3");
    CHECK_EQ(cw_cmd(CMD_EDIT_CUT, NULL), GE_OK);
    cw_go("F2");
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK_STR(cw_text("B1"), "=F2*10");
    CHECK_STR(cw_show("B3"), "30");
    CHECK_STR(cw_text("A1"), "");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(cw_text("B1"), "=A1*10");
    CHECK_STR(cw_text("A3"), "3");
    /* one cell into many */
    cw_go("A1");
    cw_cmd(CMD_EDIT_COPY, NULL);
    cw_go("G1:H4");
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK_STR(cw_show("H4"), "1");
    /* another program's text */
    ed_clip_set_text((const u8 *)"x\t12\n\"a \"\"b\"\"\"\t=A2\n", 19);
    cw_go("A10");
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK_STR(cw_text("A11"), "a \"b\"");
    CHECK_STR(cw_show("B10"), "12");
    CHECK_STR(cw_show("B11"), "2");
    /* and text for another program, made when the window is left */
    cw_go("A1:B3");
    cw_cmd(CMD_EDIT_COPY, NULL);
    CHECK_EQ(app_new("calc"), GE_OK);
    n = ed_clip_text(0, buf, sizeof buf - 1);
    buf[n] = 0;
    CHECK_STR((char *)buf, "1\t10\n2\t20\n3\t30\n");
    /* into another workbook */
    cw_drain();
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK_STR(cw_text("B3"), "=A3*10");
    CHECK_STR(cw_show("B3"), "30");
    /* a range with more than it can hold */
    cw_go("IV1");
    ASKING(ok, CHECK_EQ(tui_cmd(CMD_EDIT_PASTE, NULL), GE_TOOBIG));
    ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    drop_book();
    cw_close();
}

static void test_sheets(void)
{
    static const Step yes[] = { { 'y', 0, 0 } };
    CaWin *w;

    cw_open_mem();
    new_book();
    w = cw_win();
    cw_type("5\n");
    CHECK_EQ(cw_cmd(CMD_CALC_SHEET_NEW, NULL), GE_OK);
    CHECK_STR(ca_sheet(w->d->b, w->sheet)->name, "Sheet2");
    cw_type("=Sheet1!A1*2\n");
    CHECK_STR(cw_show("A1"), "10");
    CHECK_EQ(cw_cmd(CMD_CALC_SHEET_PREV, NULL), GE_OK);
    CHECK_EQ(cw_cmd(CMD_CALC_SHEET_RENAME, "Costs"), GE_OK);
    CHECK_EQ(cw_cmd(CMD_CALC_SHEET_NEXT, NULL), GE_OK);
    CHECK_STR(cw_text("A1"), "=Costs!A1*2");
    CHECK_EQ(cw_cmd(CMD_CALC_SHEET_LEFT, NULL), GE_OK);
    CHECK_EQ(ca_sheet_place(w->d->b, w->sheet), 0);
    cw_cmd(CMD_CALC_SHEET_NEXT, NULL);
    ASKING(yes, CHECK_EQ(tui_cmd(CMD_CALC_SHEET_DELETE, NULL), GE_OK));
    CHECK_EQ(w->d->b->nsheets, 1);
    CHECK_STR(cw_show("A1"), "#REF!");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(w->d->b->nsheets, 2);
    CHECK_STR(cw_text("Sheet2!A1"), "=Costs!A1*2");
    lines_right();
    drop_book();
    cw_close();
}

static void test_rows(void)
{
    cw_open_mem();
    new_book();
    cw_type("1\n2\n3\n=SUM(A1:A3)\n");
    cw_go("A2");
    CHECK_EQ(cw_cmd(CMD_CALC_INSERT, NULL), GE_OK);
    CHECK_STR(cw_text("A5"), "=SUM(A1:A4)");
    cw_type("10\n");
    CHECK_STR(cw_show("A5"), "16");
    lines_right();
    cw_go("A1");
    CHECK_EQ(cw_cmd(CMD_CALC_DELETE, NULL), GE_OK);
    CHECK_STR(cw_show("A4"), "15");
    cw_cmd(CMD_CALC_SELECT_COL, NULL);
    CHECK_EQ(cw_cmd(CMD_CALC_INSERT, NULL), GE_OK);
    CHECK_STR(cw_text("B4"), "=SUM(B1:B3)");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(cw_text("A4"), "=SUM(A1:A3)");
    /* formats, widths */
    cw_go("A4");
    CHECK_EQ(cw_cmd(CMD_CALC_USEFORMAT, "0.00"), GE_OK);
    CHECK_STR(cw_show("A4"), "15.00");
    CHECK_EQ(cw_cmd(CMD_CALC_WIDTH, "3"), GE_OK);
    lines_right();
    CHECK_EQ(cw_cmd(CMD_CALC_BESTWIDTH, NULL), GE_OK);
    CHECK(ca_col_width(ca_sheet(cw_win()->d->b, cw_win()->sheet), 0) >= 5);
    CHECK_EQ(cw_cmd(CMD_TEXT_BOLD, NULL), GE_OK);
    lines_right();
    drop_book();
    cw_close();
}

static void test_find_no_memory(void)
{
    cw_open_mem();
    new_book();
    cw_type("pear\nfig\n");
    cw_go("A1");
    hog(150);
    CHECK_EQ(cw_cmd(CMD_EDIT_FIND, "fig"), GE_NOMEM);
    unhog();
    CHECK_STR(cw_sel(), "A1");
    CHECK_EQ(cw_cmd(CMD_EDIT_FIND, "fig"), GE_OK);
    CHECK_STR(cw_sel(), "A2");
    cw_close();
}

static void test_sort_find(void)
{
    static const Step go[] = { { SK_ENTER, 0, 0 } };
    CaWin *w;

    cw_open_mem();
    new_book();
    w = cw_win();
    cw_type("Name\npear\nApple\nfig\n");
    cw_go("B1");
    cw_type("Count\n3\n12\n7\n");
    cw_go("C2");
    cw_type("=B2*2\n=B3*2\n=B4*2\n");
    cw_go("A2");
    ASKING(go, CHECK_EQ(tui_cmd(CMD_CALC_SORT, NULL), GE_OK));
    CHECK_STR(cw_text("A1"), "Name");
    CHECK_STR(cw_text("A2"), "Apple");
    CHECK_STR(cw_text("A4"), "pear");
    CHECK_STR(cw_text("C2"), "=B2*2");
    CHECK_STR(cw_show("C2"), "24");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(cw_text("A2"), "pear");
    /* find: texts, results, sources */
    cw_go("A1");
    CHECK_EQ(cw_cmd(CMD_EDIT_FIND, "FIG"), GE_OK);
    CHECK_STR(cw_sel(), "A4");
    CHECK_EQ(cw_cmd(CMD_EDIT_FIND, "14"), GE_OK);
    CHECK_STR(cw_sel(), "C4");
    CHECK_EQ(cw_cmd(CMD_EDIT_FIND, "*2"), GE_OK);
    CHECK_STR(cw_sel(), "C2");          /* begins again */
    CHECK_EQ(cw_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK);
    CHECK_STR(cw_sel(), "C3");
    CHECK_EQ(cw_cmd(CMD_EDIT_FINDPREV, NULL), GE_OK);
    CHECK_STR(cw_sel(), "C2");
    CHECK_EQ(cw_cmd(CMD_EDIT_FINDPREV, NULL), GE_OK);
    CHECK_STR(cw_sel(), "C4");
    CHECK_EQ(cw_cmd(CMD_EDIT_FIND, "none"), GE_NOTFOUND);
    /* replace all through the dialog */
    {
        static const Step all[] = {
            { '*', 0, 0 }, { '2', 0, 0 }, { SK_TAB, 0, 0 }, { '*', 0, 0 },
            { '3', 0, 0 }, { SK_ALT | 'a', 0, 0 }
        };

        ca_find_reset();
        ASKING(all, CHECK_EQ(tui_cmd(CMD_EDIT_REPLACE, NULL), GE_OK));
    }
    CHECK_STR(cw_text("C4"), "=B4*3");
    CHECK_STR(cw_show("C4"), "21");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    {
        /* The dialog has the last texts: what is typed takes their place. */
        static const Step again[] = {
            { '2', 0, 0 }, { SK_TAB, 0, 0 }, { '5', 0, 0 },
            { SK_ALT | 'a', 0, 0 }
        };

        ASKING(again, CHECK_EQ(tui_cmd(CMD_EDIT_REPLACE, NULL), GE_OK));
    }
    CHECK_STR(cw_text("C4"), "=B4*5");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(cw_text("C2"), "=B2*2");
    CHECK_STR(cw_text("C4"), "=B4*2");
    CHECK(w->mode == CM_READY);
    drop_book();
    cw_close();
}

static void test_files(void)
{
    static const Step ok[] = { { SK_ENTER, 0, 0 } };
    static const Step no[] = { { 'n', 0, 0 } };

    os_remove("ui.gc");
    cw_open_mem();
    new_book();
    cw_type("4\n=A1*3\n");
    CHECK_EQ(cw_cmd(CMD_FILE_SAVEAS, "ui.gc"), GE_OK);
    CHECK(!doc_modified(cw_win()->d->doc));
    {
        /* Save As shows the name; another one takes its place. */
        static const Step other[] = {
            { 'n', 0, 0 }, { 'e', 0, 0 }, { 'w', 0, 0 }, { '.', 0, 0 },
            { 'g', 0, 0 }, { 'c', 0, 0 }, { SK_ENTER, 0, 0 }
        };

        os_remove("new.gc");
        ASKING(other, CHECK_EQ(tui_cmd(CMD_FILE_SAVEAS, NULL), GE_OK));
        CHECK_STR(os_path_base(doc_path(cw_win()->d->doc)), "new.gc");
        CHECK_EQ(cw_cmd(CMD_FILE_SAVEAS, "ui.gc"), GE_OK);
        os_remove("new.gc");
    }
    cw_go("A1");
    cw_type("6\n");
    CHECK_STR(cw_show("A2"), "18");
    /* the machine stops */
    cw_crash("ui.gc", "ui2.gc");
    CHECK_EQ(cw_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    cw_cmd(CMD_WINDOW_CLOSE, NULL);
    ASKING(ok, CHECK_EQ(ca_open("ui2.gc"), GE_OK));     /* recovered */
    CHECK_STR(cw_show("A2"), "18");
    CHECK(doc_modified(cw_win()->d->doc));
    CHECK_EQ(cw_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    cw_cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK_EQ(ca_open("ui.gc"), GE_OK);
    cw_drain();
    CHECK_STR(cw_show("A2"), "18");
    /* a second window follows */
    CHECK_EQ(cw_cmd(CMD_VIEW_NEWWINDOW, NULL), GE_OK);
    CHECK(strstr(tui_stat_msg, "New view of ") == tui_stat_msg);
    cw_go("A1");
    cw_type("7\n");
    cw_cmd(CMD_WINDOW_NEXT, NULL);
    CHECK_STR(cw_show("A2"), "21");
    lines_right();
    cw_cmd(CMD_WINDOW_CLOSE, NULL);
    ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    CHECK(ca_docs == NULL);
    /* a table of another program */
    cw_write("ui.csv", "Item;Price\nBolt;1.5\n\"Nut\";2\n");
    CHECK_EQ(ca_open("ui.csv"), GE_OK);
    cw_drain();
    CHECK_STR(cw_show("B2"), "1.5");
    CHECK_STR(cw_show("A3"), "Nut");
    drop_book();
    cw_close();
    os_remove("ui.csv");
    os_remove("ui.gc");
    os_remove("ui2.gc");
}

/* What goes over the line to a VT100. */
static void send(const char *bytes)
{
    Step s;

    s.key = 0;
    s.bytes = bytes;
    s.fn = NULL;
    tk_run(&s, 1);
    cw_drain();
}

static void test_bytes(void)
{
    int i;

    cw_open_tty();
    new_book();
    for (i = 0; i < 18; i++)
        send("1\r");
    cw_go("B1");
    send("=SUM(A1:A18)\r");
    CHECK_STR(cw_show("B1"), "18");
    cw_go("C5");
    dt_gold("calc_sheet_vt100");
    dt_start();
    send("\033[B");
    /* 13 are the one digit of the last line that changes, where the cell is, and
     * the way there. The other fields are not sent. */
    dt_bytes("move down a cell", 75);
    dt_start();
    send("\033[C");
    dt_bytes("move right a cell", 75);
    dt_start();
    send("7");
    dt_bytes("first key of an entry", 60);
    dt_start();
    send("5");
    dt_bytes("second key", 16);
    dt_start();
    send("\r");
    dt_bytes("Enter", 180);
    cw_go("A19");
    cw_go("A21");
    dt_start();
    send("\033[B");
    dt_bytes("scroll a row", 200);
    lines_right();
    drop_book();
    cw_close();
}

#ifdef GUS_DOS                  /* without the map for a VT100: F8 */
#define EXTEND "\033[19~"
#else
#define EXTEND "\033OR"         /* PF3 */
#endif

/* What a VT100 can send reaches the commands. */
static void test_keys(void)
{
    CaWin *w;

    cw_open_tty();
    new_book();
    w = cw_win();
    send("5\r");
    send("=a1\0334\r");                 /* Esc 4: $A$1 */
    CHECK_STR(cw_text("A2"), "=$A$1");
    cw_go("A1");
    send("\0332");                      /* Esc 2: edit */
    CHECK_EQ(w->mode, CM_EDIT);
    send("0\r");
    CHECK_STR(cw_show("A2"), "50");
    cw_go("A1");
    send(EXTEND);                       /* extend, then move */
    CHECK(w->extend);
    send("\033[B");
    CHECK_STR(cw_sel(), "A1:A2");
    send("\003");                       /* Ctrl+C, V */
    cw_go("C1");
    send("\026");
    CHECK_STR(cw_text("C2"), "=$A$1");
    send("\033i");                      /* Esc I: insert rows */
    CHECK_STR(cw_text("C1"), "");
    CHECK_STR(cw_text("C4"), "=$A$3");
    send("\033k");
    CHECK_STR(cw_text("C2"), "=$A$1");
    send("\032");                       /* Ctrl+Z */
    CHECK_STR(cw_text("C4"), "=$A$3");
    send("\033>");
    CHECK_STR(cw_sel(), "C4");
    send("\033<");
    CHECK_STR(cw_sel(), "A1");
    send("\033o");                      /* whole row */
    CHECK_EQ(w->whole, CW_ROWS);
    send("\004");                       /* Ctrl+D with one row: nothing */
    cw_go("A5");
    drop_book();
    cw_close();
}

static void gold_format(void) { dt_gold("calc_format_vt100"); }
static void gold_sort(void) { dt_gold("calc_sort_vt100"); }
static void gold_page(void) { dt_gold("calc_page_vt100"); }
static void gold_names(void) { dt_gold("calc_names_vt100"); }
static void gold_print(void) { dt_gold("calc_print_vt100"); }
static void gold_menu(void) { dt_gold("calc_menu_vt100"); }

static void see_sorting(void)
{
    CHECK_STR(tui_win_title(tui_win_active()), "Help: Sorting");
}

static void see_finding(void)
{
    CHECK_STR(tui_win_title(tui_win_active()), "Help: Find and Replace");
    CHECK(dt_sees("row by row"));       /* of Calc, not that of Write */
}

/* F1 on a line of a menu and in a dialog leads to its page (UX-049). */
static void test_help(void)
{
    static const Step menu[] = {
        { 0, "\033d", 0 }, { 0, "\033OQ", 0 }, { 0, 0, see_sorting },
        { 0, "l", 0 }, { 0, "\033", 0 }, { 0, "\033", 0 }
    };
    static const Step sort[] = {
        { 0, "\033OQ", 0 }, { 0, 0, see_sorting }, { 0, "l", 0 },
        { 0, "\033", 0 }
    };
    static const Step find[] = {
        { 0, "\033OQ", 0 }, { 0, 0, see_finding }, { 0, "l", 0 },
        { 0, "\033", 0 }
    };

    if (os_names_83())
        return;                 /* the file is where the program lies */
    cw_open_tty();
    new_book();
    send("3\r");
    send("1\r");
    cw_go("A1:A2");
    RUN(menu);
    ASKING(sort, tui_cmd(CMD_CALC_SORT, NULL));
    ASKING(find, tui_cmd(CMD_EDIT_FIND, NULL));
    drop_book();
    cw_close();
}

/* A "then by" that holds a blank is none, and what is refused has a name
 * (UX2-071). */
static void sees_second(void)
{
    CHECK(dt_sees("In \"then by (second)\" enter the letter"));
}

static void test_sort_fields(void)
{
    static const Step blank[] = {
        { 0, "\t\010a", 0 }, { 0, "\t\t ", 0 }, { 0, "\r", 0 }
    };
    static const Step wrong[] = {
        { 0, "\t\t\tz", 0 }, { 0, "\r", 0 }, { 0, 0, sees_second },
        { 0, "\r", 0 }, { 0, "\010", 0 }, { 0, "\r", 0 }
    };

    cw_open_tty();
    new_book();
    send("3\r");
    send("1\r");
    send("2\r");
    cw_go("A1:A3");
    ASKING(blank, CHECK_EQ(tui_cmd(CMD_CALC_SORT, NULL), GE_OK));
    CHECK_STR(cw_show("A1"), "1");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    cw_go("A1:A3");
    ASKING(wrong, CHECK_EQ(tui_cmd(CMD_CALC_SORT, NULL), GE_OK));
    CHECK_STR(cw_show("A3"), "3");
    drop_book();
    cw_close();
}

static u32 one_moment(void)
{
    return 100000;
}

/* The wheel and the bar move the view and not the cursor; a double click edits
 * the cell (UX2-142). */
static void test_mouse(void)
{
    CaWin *w;
    int i, y;

    cw_open_mem();
    new_book();
    w = cw_win();
    cw_type("one\ntwo\n");
    cw_go("A1");
    for (i = 0; i < 2; i++)
        tk_mouse(SM_WHEEL_DOWN, 0, 20, 10);
    cw_drain();
    CHECK_EQ(w->top, 6);
    CHECK_STR(cw_sel(), "A1");
    lines_right();
    tk_mouse(SM_PRESS, 1, 79, w->win->client.y1 - 1);
    tk_mouse(SM_RELEASE, 1, 79, w->win->client.y1 - 1);
    cw_drain();
    CHECK_EQ(w->top, 7);
    tk_mouse(SM_PRESS, 1, 79, w->win->client.y1 - 3);
    tk_mouse(SM_RELEASE, 1, 79, w->win->client.y1 - 3);
    cw_drain();
    CHECK(w->top > 20);
    lines_right();
    for (i = 0; i < 20; i++)
        tk_mouse(SM_WHEEL_UP, 0, 20, 10);
    cw_drain();
    CHECK_EQ(w->top, 0);
    /* A key finds the cursor again. */
    for (i = 0; i < 20; i++)
        tk_mouse(SM_WHEEL_DOWN, 0, 20, 10);
    tk_type(SK_DOWN);
    cw_drain();
    CHECK_STR(cw_sel(), "A2");
    CHECK(w->top <= 1);
    lines_right();
    /* And so does typing. */
    for (i = 0; i < 20; i++)
        tk_mouse(SM_WHEEL_DOWN, 0, 20, 10);
    cw_drain();
    tk_type('5');
    cw_drain();
    CHECK(w->top <= 1);
    tk_type(SK_ESC);
    cw_drain();
    CHECK_STR(cw_text("A2"), "two");
    /* Not beyond the last row, nor before what is frozen. */
    cw_go("A3");
    CHECK_EQ(cw_cmd(CMD_CALC_FREEZE, NULL), GE_OK);
    for (i = 0; i < 4; i++)
        tk_mouse(SM_WHEEL_UP, 0, 20, 10);
    cw_drain();
    CHECK_EQ(w->top, 2);
    lines_right();
    tui_press_clock = one_moment;
    for (i = 0; i < 2; i++) {
        CHECK_EQ(w->mode, CM_READY);
        y = w->win->client.y0 + CA_HEAD + 1;    /* the cell, not the entry line */
        tk_mouse(SM_PRESS, 1, w->win->client.x0 + w->vx[0] + 1, y);
        tk_mouse(SM_RELEASE, 1, w->win->client.x0 + w->vx[0] + 1, y);
        cw_drain();
        CHECK_STR(cw_sel(), "A2");
    }
    tui_press_clock = os_ticks;
    CHECK_EQ(w->mode, CM_EDIT);
    CHECK_STR(w->text, "two");
    tk_type('s');
    tk_type(SK_ENTER);
    cw_drain();
    CHECK_STR(cw_text("A2"), "twos");
    drop_book();
    cw_close();
}

/* The dialogs on a VT100. */
static void test_dialogs(void)
{
    static const Step format[] = {
        { 0, 0, gold_format }, { 0, "\033[B\033[B", 0 }, { 0, "\r", 0 }
    };
    static const Step sort[] = { { 0, 0, gold_sort }, { 0, "\r", 0 } };
    static const Step page[] = {
        { 0, 0, gold_page }, { 0, "\033g", 0 }, { 0, "\r", 0 }
    };
    static const Step names[] = {
        { 0, "\033n", 0 }, { 0, "nums", 0 }, { 0, "\033d", 0 },
        { 0, 0, gold_names }, { 0, "\033", 0 }
    };
    static const Step print[] = { { 0, 0, gold_print }, { 0, "\033", 0 } };
    static const Step menu[] = {
        { 0, "\033d", 0 }, { 0, 0, gold_menu }, { 0, "\033", 0 },
        { 0, "\033", 0 }
    };
    CaWin *w;

    cw_open_tty();
    new_book();
    w = cw_win();
    send("3\r");
    send("1\r");
    send("2\r");
    cw_go("A1:A3");
    ASKING(format, CHECK_EQ(tui_cmd(CMD_CALC_FORMAT, NULL), GE_OK));
    CHECK_STR(cw_show("A1"), "3.00");
    ASKING(sort, CHECK_EQ(tui_cmd(CMD_CALC_SORT, NULL), GE_OK));
    CHECK_STR(cw_show("A1"), "1.00");
    ASKING(page, CHECK_EQ(tui_cmd(CMD_FILE_PAGESETUP, NULL), GE_OK));
    CHECK(ca_prop(w->d->b, w->sheet, "lines") != NULL);
    ASKING(names, CHECK_EQ(tui_cmd(CMD_CALC_NAMES, NULL), GE_OK));
    cw_go("C1");
    send("=sum(nums)\r");
    CHECK_STR(cw_show("C1"), "6.00");           /* as all that it adds */
    ASKING(print, CHECK_EQ(tui_cmd(CMD_FILE_PRINT, NULL), GE_CANCEL));
    RUN(menu);
    cw_drain();
    drop_book();
    cw_close();
}

static void sees_no_number(void)
{
    CHECK(dt_sees("until this copy"));
}

/* A name that is new needs a number, one that is there keeps its own. */
static void test_names_no_number(void)
{
    static const Step add[] = {
        { 0, "\033n", 0 }, { 0, "nums", 0 }, { 0, "\033d", 0 },
        { 0, 0, sees_no_number }, { 0, "\r", 0 }, { 0, "\033", 0 }
    };
    static const Step again[] = {
        { 0, "\033n", 0 }, { 0, "nums", 0 }, { 0, "\033d", 0 },
        { 0, "\033", 0 }
    };
    CaBook *b;
    FmRange r;

    cw_open_tty();
    new_book();
    b = cw_win()->d->b;
    CHECK_EQ(ca_grant(b, "", 0, 0), GE_OK);
    cw_go("A1:A3");
    ASKING(add, CHECK_EQ(tui_cmd(CMD_CALC_NAMES, NULL), GE_OK));
    CHECK_EQ(ca_name_find(b, "nums", 4), -1);
    CHECK_EQ(ca_grant(b, CA_GRANT_NAME, 7, 1), GE_OK);
    ASKING(again, CHECK_EQ(tui_cmd(CMD_CALC_NAMES, NULL), GE_OK));
    CHECK_EQ(ca_name_find(b, "nums", 4), 7);
    cw_go("B1:B2");
    ASKING(again, CHECK_EQ(tui_cmd(CMD_CALC_NAMES, NULL), GE_OK));
    CHECK_EQ(ca_name_find(b, "nums", 4), 7);
    r = ca_name(b, 7)->r;
    CHECK_EQ(r.c0, 1);
    CHECK_EQ(r.r1, 1);
    drop_book();
    cw_close();
}

/* The length and a checksum of a file. */
static u32 file_sum(const char *path, u32 *crc)
{
    static u8 b[512];
    OsFile f = os_open(path, OS_RD);
    u32 size = 0;
    i16 n;

    *crc = 0;
    if (f < 0)
        return 0;
    while ((n = os_read(f, b, sizeof b)) > 0) {
        *crc = gus_crc32(*crc, b, (u16)n);
        size += (u32)n;
    }
    os_close(f);
    return size;
}

/* Esc while a workbook is saved: the old file stays, the changes too, and the
 * window can be painted meanwhile. */
static void test_save_cancelled(void)
{
    char s[20];
    CaWin *w;
    CaEdit e;
    FmCell at;
    u32 crc, crc2, size, t0;
    u16 i;

    os_remove("ui.gc");
    cw_open_mem();
    new_book();
    w = cw_win();
    memset(&at, 0, sizeof at);
    ca_begin(&e, w->d->doc);
    for (i = 0; i < 300; i++) {
        at.sheet = w->sheet;
        at.row = i;
        gus_fmt(s, sizeof s, i % 3 ? "%u" : "=A2+%u", (unsigned)i);
        CHECK_EQ(ca_type(&e, &at, s, NULL), GE_OK);
    }
    CHECK_EQ(ca_end(&e), GE_OK);
    cw_drain();
    CHECK_EQ(cw_cmd(CMD_FILE_SAVEAS, "ui.gc"), GE_OK);
    size = file_sum("ui.gc", &crc);
    CHECK(size > 1000);
    cw_go("A1");
    cw_type("77\n");
    tui_progress_begin("Test", "Test");     /* long enough for the box */
    for (t0 = os_ticks(); os_ticks() - t0 < 400; )
        ;
    tui_win_invalidate(w->win, 0, 0, 80, 20);
    tk_key(SK_ESC);
    CHECK_EQ(ca_doc_save_as(w->d, "ui.gc"), GE_CANCEL);
    tui_progress_end();
    cw_drain();
    CHECK(doc_modified(w->d->doc));
    CHECK_EQ(file_sum("ui.gc", &crc2), size);
    CHECK(crc2 == crc);
    CHECK_STR(cw_show("A1"), "77");
    CHECK_EQ(ca_doc_save(w->d), GE_OK);     /* and now all of it */
    CHECK(!doc_modified(w->d->doc));
    CHECK(doc_saving(w->d->doc));           /* but not in the file yet */
    CHECK_EQ(file_sum("ui.gc", &crc2), size);
    CHECK(crc2 == crc);
    cw_go("B1");                            /* what comes later does not */
    cw_type("88\n");
    for (t0 = os_ticks(); doc_saving(w->d->doc) && os_ticks() - t0 < 20000; )
        cw_drain();                         /* it waits for a pause */
    CHECK(!doc_saving(w->d->doc));
    CHECK(doc_modified(w->d->doc));
    CHECK_STR(cw_show("B1"), "88");
    (void)file_sum("ui.gc", &crc2);
    CHECK(crc2 != crc);
    drop_book();
    CHECK_EQ(ca_open("ui.gc"), GE_OK);
    cw_drain();
    CHECK_STR(cw_show("A1"), "77");
    CHECK_STR(cw_show("A300"), "299");
    CHECK_STR(cw_show("B1"), "");
    cw_cmd(CMD_WINDOW_CLOSE, NULL);
    cw_close();
    os_remove("ui.gc");
}

static void test_goldens(void)
{
    cw_open_mem();
    new_book();
    cw_type("Budget\nRent\nFood\nTotal\n");
    cw_go("B2");
    cw_type("1200\n450.5\n=SUM(B2:B3)\n");
    cw_go("B2:B4");
    cw_cmd(CMD_CALC_USEFORMAT, "#,##0.00");
    dt_gold("calc_sheet");
    cw_go("C4");
    cw_type("=B4*");
    tk_type(SK_LEFT);
    cw_drain();
    dt_gold("calc_point");
    tk_type(SK_ESC);
    drop_book();
    cw_close();
}

static void sees_holder(void)
{
    CHECK(dt_sees("Cannot save lock.gc:"));
    CHECK(dt_sees("someone on elsewhere has it open"));
}

/* Saving what another session has open tells who that is. */
static void test_locked(void)
{
    static const Step enter[] = { { SK_ENTER, 0, 0 } };
    static const Step holder[] = { { 0, 0, sees_holder }, { SK_ENTER, 0, 0 } };

    cw_open_mem();
    new_book();
    cw_type("12\n");
    CHECK_EQ(cw_cmd(CMD_FILE_SAVEAS, "lock.gc"), GE_OK);
    drop_book();
    CHECK(!held("lock.gc"));
    other_lock("lock.gc");
    ASKING(enter, CHECK_EQ(app_open("lock.gc"), GE_OK));
    CHECK(doc_read_only(cw_win()->d->doc));
    ASKING(holder, CHECK_EQ(cw_cmd(CMD_FILE_SAVE, NULL), GE_PERM));
    drop_book();
    other_unlock("lock.gc");
    cw_close();
}

/* Colours that a condition or a mark gives a cell can be read (OWN-12). */
static void test_contrast(void)
{
    static const char *const names[] = { "blue", "dark", "mono" };
    u16 t, f;
    int sel;

    cw_open_mem();
    for (t = 0; t < GUS_COUNT(names); t++) {
        CHECK_EQ(tui_theme_set(names[t]), GE_OK);
        for (f = 0; f < 15 << CF_COLOR_AT; f++)
            for (sel = 0; sel < 2; sel++)
                CHECK(co_check("cell", (int)f,
                               SCR_ATTR_COLOR(ca_flags_attr((u8)f, sel))));
    }
    cw_close();
}

/* A character that GUS has not, {u+0141}, in the entry line, and found. */
static void test_tag(void)
{
    static const Step all[] = {
        { '1', 0, 0 }, { SK_TAB, 0, 0 }, { '2', 0, 0 }, { SK_ALT | 'a', 0, 0 }
    };
    CaWin *w;

    cw_open_mem();
    new_book();
    w = cw_win();
    tui_no_char(0x141);
    CHECK_EQ(w->mode, CM_ENTER);
    tui_no_char(0x17A);
    tk_type(SK_BKSP);
    cw_type("1\n");
    CHECK_STR(cw_text("A1"), "{u+0141}1");
    cw_go("A1");
    tk_type(SK_F1 + 1);
    tk_type(SK_LEFT);
    tk_type(SK_LEFT);
    CHECK_EQ(w->cur, 0);
    tk_type(SK_RIGHT);
    CHECK_EQ(w->cur, 8);
    tk_type(SK_HOME);
    tk_type(SK_DEL);
    tui_no_char(0x141);
    tk_type(SK_ENTER);
    CHECK_STR(cw_text("A1"), "{u+0141}1");
    /* Only the 1 that one sees is replaced. */
    ca_find_reset();
    cw_go("B1");
    ASKING(all, CHECK_EQ(tui_cmd(CMD_EDIT_REPLACE, NULL), GE_OK));
    CHECK_STR(cw_text("A1"), "{u+0141}2");
    drop_book();
    cw_close();
}

int main(int argc, char **argv)
{
    cw_main(argc, argv);
    GT_RUN(test_type_ahead);
    GT_RUN(test_typing);
    GT_RUN(test_tag);
    GT_RUN(test_overflow);
    GT_RUN(test_moving);
    GT_RUN(test_scrolling);
    GT_RUN(test_last_line);
    GT_RUN(test_paste_over);
    GT_RUN(test_clipboard);
    GT_RUN(test_sheets);
    GT_RUN(test_rows);
    GT_RUN(test_find_no_memory);
    GT_RUN(test_sort_find);
    GT_RUN(test_sort_fields);
    GT_RUN(test_mouse);
    GT_RUN(test_files);
    GT_RUN(test_bytes);
    GT_RUN(test_keys);
    GT_RUN(test_dialogs);
    GT_RUN(test_names_no_number);
    GT_RUN(test_help);
    GT_RUN(test_save_cancelled);
    GT_RUN(test_locked);
    GT_RUN(test_goldens);
    GT_RUN(test_contrast);
    tk_end();
    return GT_END();
}
