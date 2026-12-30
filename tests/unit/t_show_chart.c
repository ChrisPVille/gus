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

/* The chart paragraph of the first slide. */
static int chart_is(const char *want)
{
    const TxStore *t = wt_win()->d->tx->text;
    static char buf[SH_OBJ_TEXT];
    const u32 from = tx_para_start(t, tx_para_end(t, 0) + 1);

    buf[tx_read(t, from, (u8 *)buf, (u16)(tx_para_end(t, from) - from))] = 0;
    if (strcmp(buf, want) == 0)
        return 1;
    printf("  is: %s\n", buf);
    return 0;
}

static void gold_dialog(void)
{
    dt_gold("show_chart_dlg_vt100");
}

static void test_dialog(void)
{
    /* A letter among the numbers is refused; the cursor is in the field then.
     * Alt with the letter of a field goes to it. */
    static const Step make[] = {
        { 0, "\033l", 0 }, { 0, "\0331", 0 }, { 0, "1;b;3", 0 },
        { 0, "\r", 0 }, { 0, "\r", 0 }, { 0, "\010\010\010;3", 0 },
        { 0, "\033g", 0 }, { 0, "May;Jun;Jul", 0 },
        { 0, "\033t", 0 }, { 0, "Two \"big\" ones", 0 }, { 0, "\r", 0 }
    };
    static const Step nothing[] = {
        { 0, "\r", 0 }, { 0, "\r", 0 }, { 0, "\033", 0 }
    };
    static const Step title[] = {
        { 0, "\033t", 0 }, { 0, "New", 0 }, { 0, "\r", 0 }
    };
    static const Step scale[] = {
        { 0, "\033r", 0 }, { 0, "9", 0 }, { 0, "\033o", 0 }, { 0, "2", 0 },
        { 0, "\r", 0 }, { 0, "\r", 0 }, { 0, "\033o", 0 }, { 0, "20", 0 },
        { 0, "\r", 0 }
    };
    static const Step look[] = {
        { 0, NULL, gold_dialog }, { 0, "\033", 0 }
    };
    static const Step bad[] = { { 0, "\r", 0 } };
    static char deck[600], want[600], list[260];
    int i;

    wt_open_tty();
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    /* a new one, in one undo step */
    st_open("n.gs", "%gus show 1\n@slide-chart Sales\n@slide Next\n");
    ASKING(make, CHECK_EQ(wt_cmd(CMD_SHOW_CHART, NULL), GE_OK));
    CHECK(chart_is("chart kind=line title=\"Two \"\"big\"\" ones\" "
                   "labels=May;Jun;Jul v1=1;;3"));
    CHECK_STR(st_styles(), "slide-chart object slide ");
    CHECK_EQ(sh_current(st_win()), 0);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), "Sales/Next");
    ASKING(nothing, CHECK_EQ(wt_cmd(CMD_SHOW_CHART, NULL), GE_CANCEL));
    CHECK_STR(wt_text(), "Sales/Next");
    drop();

    /* What the dialog does not know stays, and what is too long for a field;
     * a chart of a workbook keeps its kind. */
    list[0] = 0;
    for (i = 0; i < 120; i++)
        gus_strlcat(list, i ? ";7" : "7", sizeof list);
    gus_strlcpy(deck, "%gus show 1\n@slide-chart Sales\n@object chart "
                "colour=blue file=a.gc chart=2 v2=", sizeof deck);
    gus_strlcat(deck, list, sizeof deck);
    gus_strlcat(deck, " format=0.0\n", sizeof deck);
    st_open("k.gs", deck);
    ASKING(title, CHECK_EQ(wt_cmd(CMD_SHOW_CHART, NULL), GE_OK));
    gus_strlcpy(want, "chart file=a.gc title=New v2=", sizeof want);
    gus_strlcat(want, list, sizeof want);
    gus_strlcat(want, " colour=blue chart=2 format=0.0", sizeof want);
    CHECK(chart_is(want));
    ASKING(scale, CHECK_EQ(wt_cmd(CMD_SHOW_CHART, NULL), GE_OK));
    CHECK(gus_strstr(wt_text(), " min=9 max=20", 0) != NULL);
    ASKING(look, CHECK_EQ(wt_cmd(CMD_SHOW_CHART, NULL), GE_CANCEL));
    drop();

    /* Words that cannot be read are not touched. */
    st_open("b.gs", "%gus show 1\n@slide-chart E\n"
            "@object chart title=\"open\n");
    ASKING(bad, CHECK_EQ(wt_cmd(CMD_SHOW_CHART, NULL), GE_FORMAT));
    CHECK(chart_is("chart title=\"open"));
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
    GT_RUN(test_dialog);
    tk_end();
    return GT_END();
}
