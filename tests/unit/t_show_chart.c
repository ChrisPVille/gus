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

/* Checksum of a file: the picture is the same on every target, also where font and
 * patterns lie in an overlay. */
static u32 sum_of(const char *path)
{
    static u8 buf[512];
    OsFile f = os_open(path, OS_RD);
    u32 crc = 0;
    i16 n;

    CHECK(f >= 0);
    while (f >= 0 && (n = (i16)os_read(f, buf, sizeof buf)) > 0)
        crc = gus_crc32(crc, buf, (u16)n);
    os_close(f);
    return crc;
}

/* The chart of a slide as a picture. */
static void test_picture(void)
{
    static const Step none[] = { { SK_ENTER, 0, 0 } };
    static const Step eps[] = {
        { SK_DOWN, 0, 0 }, { SK_CTRL | 'A', 0, 0 }, { SK_DEL, 0, 0 },
        { 'p', 0, 0 }, { SK_ENTER, 0, 0 }
    };

    st_open_mem();
    st_open("p.gs", "%gus show 1\n@slide-chart A\n"
            "@object chart labels=Jan;Feb v1=3;4\n"
            "@slide-title B\n");
    CHECK_EQ(wt_cmd(CMD_SHOW_PICTURE, "p.pbm"), GE_OK);
    CHECK(memcmp(wt_read("p.pbm"), "P4\n640 480\n", 11) == 0);
    CHECK_EQ(sum_of("p.pbm"), 3984212838UL);
    ASKING(none, CHECK_EQ(wt_cmd(CMD_SHOW_PICTURE, "p.gif"),
                          GE_UNSUPPORTED));
    ASKING(eps, CHECK_EQ(tui_cmd(CMD_SHOW_PICTURE, NULL), GE_OK));
    CHECK(gus_strstr(wt_read("p.eps"), "EPSF-3.0", 0) != NULL);
    sh_view(st_win(), SV_SLIDE);
    at_slide(1);
    ASKING(none, CHECK_EQ(wt_cmd(CMD_SHOW_PICTURE, "q.pbm"), GE_NOTFOUND));
    drop();
    wt_close();
}

#ifdef GUS_FULL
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

/* The object of slide `no` as Show has it drawn, h lines high. */
static int draws(u16 no, int h, int paper)
{
    ShCanvas c;
    PrOut o;
    PrPage page;
    ShObject ob;
    ShSlide s;
    ShPara p;
    u32 pos;
    char buf[SH_OBJ_TEXT];
    const ShObjType *t;
    int rc = GE_NOTFOUND;

    sh_slide(sh_deck(st_win()), no, &s);
    ob.deck = doc_path(wt_win()->d->doc);
    for (pos = s.body; sh_para(sh_deck(st_win()), &pos, s.to, &p); )
        if (p.kind == SK_OBJECT &&
            (t = sh_object(wt_win()->d->tx, &p, buf, sizeof buf, &ob)) !=
            NULL) {
            if (paper) {
                memset(&o, 0, sizeof o);
                (void)pr_page_default(&page, "a4");
                o.page = &page;
                o.drv = &pr_drv_ps;
                return t->print(&ob, &o, 0, 0, PR_PT(40), PR_PT(h));
            }
            CHECK_EQ(sh_canvas_new(&c, 40, 20), GE_OK);
            rc = t->cells(&ob, &c, 0, 0, 40, h);
            CHECK_EQ(c.ch[h * 40], ' ');        /* nothing below its room */
            sh_canvas_free(&c);
        }
    return rc;
}

/* Tables from a workbook (SH-9). */
static void test_table(void)
{
    char out[400];
    ShObject ob;

    st_open_mem();
    wt_write("orders.gc", book);
    st_open("t.gs", "%gus show 1\n@slide A\n"
            "@object table file=orders.gc sheet=Orders range=A1:C3\n"
            "@slide B\n@object table file=orders.gc range=A1:A1 heads=no\n"
            "@slide C\n@object table file=orders.gc range=Nowhere\n"
            "@slide D\n@object table file=missing.gc range=A1:B2\n"
            "@slide E\n@object table file=orders.gc range=A1:C61\n"
            "@slide F\n@object table range=\"A1\n");
    sh_view(st_win(), SV_SLIDE);
    wt_drain();
    CHECK(dt_sees("Pumps  Valves") && dt_sees("May") && dt_sees("135"));
    dt_gold("show_table");
    at_slide(1);
    CHECK(dt_sees("7") && !dt_sees("table"));
    at_slide(2);
    CHECK(dt_sees("table file=orders.gc range=Nowhere"));
    at_slide(3);
    CHECK(dt_sees("table file=missing.gc"));
    at_slide(4);
    CHECK(dt_sees("table file=orders.gc range=A1:C61"));
    at_slide(5);
    CHECK(dt_sees("table range="));
    /* less room than rows */
    CHECK_EQ(draws(0, 3, 0), GE_OK);
    CHECK_EQ(draws(0, 1, 0), GE_OK);
    CHECK_EQ(draws(0, 5, 1), GE_TOOBIG);
    /* linear mode */
    ob.args = "file=orders.gc sheet=Orders range=A1:C3";
    ob.deck = doc_path(wt_win()->d->doc);
    CHECK_EQ(sh_table_type.text(&ob, out, sizeof out), GE_OK);
    CHECK_STR(out, "; Pumps; Valves\nMay; 120; 80\nJun; 135; 95");
    /* a change of the file */
    wt_write("orders.gc", "%gus calc 1\n%sheet 0 Orders\nA1\t\"Wells\n"
             "A2\t1\nA3\t2\nB1\t\"Taps\nB2\t5\nB3\t2000\n");
    at_slide(0);
    CHECK_EQ(wt_cmd(CMD_SHOW_REFRESH, NULL), GE_OK);
    CHECK(dt_sees("Taps") && dt_sees("2000") && !dt_sees("Valves"));
    /* on paper */
    (void)wt_cmd(CMD_FILE_EXPORT, "t.prn");
    wt_drain();
    tk_drain();
    CHECK(gus_strstr(wt_read("t.prn"), "Taps", 0) != NULL);
    drop();
    sh_objects_refresh();
    wt_close();
}

static int chart_is(const char *want);
static void gold_table(void) { dt_gold("show_table_dlg_vt100"); }

static void test_table_dialog(void)
{
    /* No file, one that is not there, no such cells: each is refused. */
    static const Step make[] = {
        { 0, "\r", 0 }, { 0, "\r", 0 }, { 0, "no.gc\r", 0 }, { 0, "\r", 0 },
        { 0, "\010\010\010\010\010orders.gc", 0 }, { 0, "\033c", 0 }, { 0, "A0\r", 0 },
        { 0, "\r", 0 }, { 0, "\033c", 0 }, { 0, "A1:C61\r", 0 },
        { 0, "\r", 0 }, { 0, "\033sOrders", 0 }, { 0, "\033c", 0 },
        { 0, "A1:C3", 0 }, { 0, NULL, gold_table }, { 0, "\r", 0 }
    };
    static const Step change[] = {
        { 0, "\033c", 0 }, { 0, "A1:B3", 0 }, { 0, "\033f", 0 }, { 0, "\r", 0 }
    };

    wt_open_tty();
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    wt_write("orders.gc", book);
    st_open("m.gs", "%gus show 1\n@slide Sales\n@slide Next\n");
    ASKING(make, CHECK_EQ(wt_cmd(CMD_SHOW_TABLE, NULL), GE_OK));
    CHECK(chart_is("table file=orders.gc sheet=Orders range=A1:C3"));
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), "Sales/Next");
    drop();
    st_open("q.gs", "%gus show 1\n@slide Sales\n"
            "@object table colour=blue file=orders.gc range=A1:C3\n");
    ASKING(change, CHECK_EQ(wt_cmd(CMD_SHOW_TABLE, NULL), GE_OK));
    CHECK(chart_is("table file=orders.gc range=A1:B3 heads=no colour=blue"));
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

/* In the outline an object is a line that can be read; the words are there with
 * Object Source, and the file keeps them. */
static void test_lines(void)
{
    static const char deck[] = "%gus show 1\n@slide-chart Harvest\n"
        "@object chart kind=bar labels=\"Jun;Jul;Aug;Sep\" "
        "names=\"Kilograms\" v1=35;80;110;78\n"
        "@slide Figures\n@object table file=budget.gc range=A3:F10\n"
        "@object chart file=b.gc range=A1:B3 title=\"In short\"\n"
        "@object clock size=3\n@slide-chart New\n@object\n";
#ifdef GUS_FULL
    static const Step look[] = { { SK_ESC, 0, 0 } };
#endif

    wt_open_tty();
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    st_open("o.gs", deck);
    dt_gold("show_objects_vt100");
    drop();
    wt_close();

    st_open_mem();
    st_open("o.gs", deck);
    CHECK(dt_sees("[Chart: bar, Kilograms, 4 values]"));
    CHECK(dt_sees("[Table: budget.gc A3:F10]"));
    CHECK(dt_sees("[Chart: In short, b.gc A1:B3]"));
    CHECK(dt_sees("[Object: clock size=3]"));
    CHECK(!dt_sees("v1=") && !dt_sees("labels"));
    CHECK_EQ(wt_cmd(CMD_SHOW_SOURCE, NULL), GE_OK);
    CHECK(tui_cmd_state(CMD_SHOW_SOURCE) & TUI_CS_CHECKED);
    CHECK(dt_sees("v1=35;80;110;78") && !dt_sees("[Chart"));
    CHECK_EQ(wt_cmd(CMD_SHOW_SOURCE, NULL), GE_OK);
    CHECK(!dt_sees("v1=") && dt_sees("[Chart: bar"));
    /* Typing does not change one that is there; Enter asks, and shows the words
     * of what it does not know. */
    st_at("chart kind");
    wt_type("x");
    CHECK(gus_strstr(wt_text(), "xchart", 0) == NULL);
#ifdef GUS_FULL
    ASKING(look, CHECK_EQ(wt_cmd(CMD_EDIT_NEWLINE, NULL), GE_CANCEL));
    CHECK(dt_sees("[Chart: bar"));
#endif
    st_at("clock");
    CHECK_EQ(wt_cmd(CMD_EDIT_NEWLINE, NULL), GE_OK);
    CHECK(dt_sees("clock size=3") && !dt_sees("[Object"));
    wt_type("o");
    CHECK(gus_strstr(wt_text(), "oclock", 0) != NULL);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_SHOW_SOURCE, NULL), GE_OK);
    /* An empty one takes words at once. */
    ed_goto(wt_win()->v, tx_len(wt_win()->d->tx->text) - 1);
    wt_type("chart v1=1;2;3");
    CHECK(dt_sees("chart v1=1;2;3"));
    CHECK_EQ(wt_cmd(CMD_SHOW_SOURCE, NULL), GE_OK);
    CHECK(dt_sees("[Chart: bar, 3 values]"));
    CHECK(tk_consistent());
    drop();
    wt_close();
}

#ifdef GUS_FULL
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
#endif

int main(int argc, char **argv)
{
    st_main(argc, argv);
    GT_RUN(test_static);
    GT_RUN(test_picture);
#ifdef GUS_FULL
    GT_RUN(test_link);
    GT_RUN(test_table);
    GT_RUN(test_table_dialog);
#endif
    GT_RUN(test_tty);
    GT_RUN(test_lines);
#ifdef GUS_FULL
    GT_RUN(test_dialog);
#endif
    tk_end();
    return GT_END();
}
