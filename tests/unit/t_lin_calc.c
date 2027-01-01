/* t_lin_calc.c -- Calc in linear mode (TK-15): cells, formulas, selections,
 * the titles of rows and columns, a chart as its numbers. */
#include "gus.h"
#include "gtest.h"
#include "t_cw.h"
#include "t_lin.h"

static void start(void)
{
    tl_begin();
    app_apply_look();
    CHECK_EQ(app_module_use(&calc_module), GE_OK);
    cw_write("lin.csv", "Item,Price,Pieces\nApples,42,3\nPears,17.5,\n");
    CHECK_EQ(app_open("lin.csv"), GE_OK);
    cw_drain();
}

static void stop(void)
{
    static const Step no[] = { { 0, "n", 0 } };

    if (doc_modified(ca_wins->d->doc))
        ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    else
        cw_cmd(CMD_WINDOW_CLOSE, NULL);
    tl_end();
    ed_clip_clear();
    app_reset();
}

static void test_cells(void)
{
    start();
    CHECK(tl_heard("Window: Workbook 1\nSheet Sheet1\nA1: Item"));
    tl_none();
    tl_key(SK_DOWN);
    SAID("\nA2: Apples");
    tl_key(SK_RIGHT);
    SAID("\nB2: 42");
    /* Typing is heard as typed; Enter tells the next cell. */
    cw_go("D2");
    SAID("\nD2: empty");
    tl_keys("=B2");
    SAID("\n=B2");
    tl_keys("*C2");
    SAID("*C2");
    tl_key(SK_BKSP);
    SAID("< <");
    tl_keys("2");
    SAID("2");
    tl_key(SK_ENTER);
    SAID("\nD3: empty");
    tl_key(SK_UP);
    SAID("\nD2: 126, formula =B2*C2");
    /* The function around the cursor is told on a key, and no box opens. */
    tl_keys("=round(1.25,");
    tl_none();
    CHECK_EQ(cw_cmd(CMD_APP_WHERE, NULL), GE_OK);
    CHECK(tl_heard("ROUND(x, places)\nplaces: digits behind the point; below 0: "
                   "before it\n"));
    tl_key(SK_ESC);
    tl_none();
    /* A selection. */
    cw_go("A2");
    SAID("\nA2: Apples");
    tl_key(SK_SHIFT | SK_RIGHT);
    SAID("\nA2:B2 selected; B2: 42");
    tl_key(SK_SHIFT | SK_DOWN);
    SAID("\nA2:B3 selected; B3: 17.5");
    tl_key(SK_ESC);
    SAID("\nB3: 17.5");
    /* Where am I: the titles. */
    CHECK_EQ(cw_cmd(CMD_APP_WHERE, NULL), GE_OK);
    CHECK(tl_heard("Sheet Sheet1\nColumn B: Price\nRow 3: Pears\n"));
    CHECK(tl_heard("\nB3: 17.5"));
    tl_none();
    CHECK_EQ(cw_cmd(CMD_APP_READ, NULL), GE_OK);
    CHECK(tl_heard("A1: Item; B1: Price; C1: Pieces\n"
                   "A2: Apples; B2: 42; C2: 3; D2: 126\nA3: Pears; B3: 17.5\n"));
    tl_none();
    stop();
}

static void test_chart(void)
{
    start();
    cw_go("A1:B3");
    tl_none();
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, "kind=bar title=Fruit"), GE_OK);
    SAID("\nWindow: Chart 1 of Sheet1 - Workbook 1\nBar chart: Fruit\n"
         "Apples: 42\nPears: 17.5\nBar chart: Fruit");
    CHECK_EQ(cw_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    SAID("\nWindow: Workbook 1\nA1:B3 selected; A1: Item");
    stop();
}

int main(int argc, char **argv)
{
    cw_main(argc, argv);
    tl_main();
    GT_RUN(test_cells);
    GT_RUN(test_chart);
    tk_end();
    return GT_END();
}
