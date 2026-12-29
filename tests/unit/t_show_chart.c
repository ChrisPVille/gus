/* t_show_chart.c -- charts on slides: numbers in the deck, a range or a chart
 * of a workbook, refreshing, printing, and what cannot be drawn. */
#include "gus.h"
#include "gtest.h"
extern const struct GusModule calc_module;
#define WT_MODULES &write_module, &show_module, &calc_module
#include "t_show.h"

static void drop(void)
{
    static const Step no[] = { { 'n', 0, 0 } }, n[] = { { 0, "n", 0 } };

    if (!doc_modified(wt_win()->d->doc))
        (void)wt_cmd(CMD_WINDOW_CLOSE, NULL);
    else if (tt_vt.cells != NULL)
        ASKING(n, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    else
        ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
}

static void at_slide(u16 no)
{
    sh_go(st_win(), no);
    wt_drain();
}

static void test_static(void)
{
    st_open_mem();
    st_open("c.gs", "%gus show 1\n@slide-chart A\n"
            "@object chart kind=bar title=\"Two years\" labels=\"May;Jun\" "
            "names=\"Pumps;Valves\" v1=120;135 v2=80;95\n"
            "@slide-chart B\n@object chart kind=pie labels=\"X y;Z\" "
            "v1=3;1\n"
            "@slide-chart C\n@object chart kind=scatter x=1;2;4 "
            "v1=1;;-4\n"
            "@slide-chart D\n@object chart kind=bar v1=\n"
            "@slide-chart E\n@object chart title=\"open\n");
    sh_view(st_win(), SV_SLIDE);
    wt_drain();
    CHECK(dt_sees("Two years") && dt_sees("Pumps") && dt_sees("Jun"));
    dt_gold("show_chart");
    at_slide(1);
    CHECK(dt_sees("75%") && dt_sees("X y"));
    at_slide(2);
    CHECK(dt_sees("-4"));
    /* nothing to draw: the frame with the text */
    at_slide(3);
    CHECK(dt_sees("chart kind=bar v1="));
    at_slide(4);
    CHECK(dt_sees("chart title="));
    drop();
    wt_close();
}

#ifndef GUS_DOS
static const char book[] =
    "%gus calc 1\n%sheet 0 Other\nA1\t7\n%sheet 1 Orders\n"
    "%chart3 range=A1:C3 heads=both kind=line title=Kept\n"
    "B1\t\"Pumps\nC1\t\"Valves\nA2\t\"May\nB2\t120\nC2\t80\n"
    "A3\t\"Jun\nB3\t=B2+15\nC3\t95\n";

static void test_link(void)
{
    st_open_mem();
    wt_write("orders.gc", book);
    st_open("l.gs", "%gus show 1\n@slide-chart A\n"
            "@object chart file=orders.gc sheet=Orders range=A1:C3\n"
            "@slide-chart B\n@object chart file=orders.gc chart=3 "
            "sheet=Orders ytitle=Pieces\n"
            "@slide-chart C\n@object chart file=orders.gc chart=1\n"
            "@slide-chart D\n@object chart file=missing.gc range=A1:B2\n"
            "@slide-chart E\n@object chart file=orders.gc "
            "range=Orders!A1:B3 kind=pie\n");
    sh_view(st_win(), SV_SLIDE);
    wt_drain();
    CHECK(dt_sees("Valves") && dt_sees("Jun") && dt_sees("150"));
    at_slide(1);
    CHECK(dt_sees("Kept") && dt_sees("Pieces"));
    at_slide(2);
    CHECK(dt_sees("chart file=orders.gc chart=1"));
    at_slide(3);
    CHECK(dt_sees("chart file=missing.gc"));
    at_slide(4);
    CHECK(dt_sees("47%"));
    /* a change of the file */
    wt_write("orders.gc", "%gus calc 1\n%sheet 0 Orders\nA1\t\"Wells\n"
             "A2\t1\nA3\t2\nB1\t\"Taps\nB2\t5\nB3\t2000\n");
    at_slide(0);
    CHECK_EQ(wt_cmd(CMD_SHOW_REFRESH, NULL), GE_OK);
    CHECK(dt_sees("Taps") && !dt_sees("Valves"));
    CHECK(dt_sees("2000"));
    (void)wt_cmd(CMD_FILE_EXPORT, "l.ps");
    wt_drain();
    drop();
    sh_objects_refresh();
    wt_close();
}
#endif

static void test_tty(void)
{
    wt_open_tty();
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    st_open("t.gs", "%gus show 1\n@slide-chart Sales\n"
            "@object chart kind=bar labels=\"May;Jun\" "
            "names=\"Pumps;Valves\" v1=120;135 v2=80;95\n");
    sh_view(st_win(), SV_SLIDE);
    wt_drain();
    dt_gold("show_chart_vt100");
    CHECK(tk_consistent());
    drop();
    wt_close();
}

int main(int argc, char **argv)
{
    st_main(argc, argv);
    GT_RUN(test_static);
#ifndef GUS_DOS
    GT_RUN(test_link);
#endif
    GT_RUN(test_tty);
    tk_end();
    return GT_END();
}
