/* t_calc_chart.c -- charts in Calc: their lines in the file, what they take
 * from the cells, ranges that move along, windows, the dialog, printing. */
#include "gus.h"
#include "gtest.h"
#include "t_cw.h"
#include "contrast.h"
#include "ca_chart.h"

static void book(void)
{
    cw_write("chart0.gc", "%gus calc 1\n%sheet 0 Sheet1\n"
             "B1\t\"North\nC1\t\"South\nA2\t\"Jan\nB2\t120\nC2\t80\n"
             "A3\t\"Feb\nB3\t135\nC3\t95\nA4\t\"Mar\nB4\t90\nC4\t110\n"
             "A5\t\"Apr\nB5\t160\nC5\t70\n");
    CHECK_EQ(app_open("chart0.gc"), GE_OK);
    cw_drain();
    cw_go("B2");
}

static void drop(void)
{
    static const Step no[] = { { 'n', 0, 0 } }, n[] = { { 0, "n", 0 } };

    if (!doc_modified(ca_docs->doc))
        cw_cmd(CMD_WINDOW_CLOSE, NULL);
    else if (tt_vt.cells != NULL)
        ASKING(n, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    else
        ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    CHECK(ca_wins == NULL && !ca_chart_windows);
    CHECK(tui_win_active() == NULL);
    (void)os_remove("chart0.gc");
}

static const char *prop(u16 no)
{
    char key[CA_CHART_KEY];
    const char *s;

    ca_chart_key(key, no);
    s = ca_prop(ca_docs->b, 0, key);
    return s != NULL ? s : "";
}

/* The window of the sheet. */
static void to_sheet(void)
{
    tui_win_activate(ca_wins->win);
    cw_drain();
}

static int screen_shows(const char *text)
{
    int y;

    for (y = 0; y < 25; y++)
        if (tk_shows(y, text))
            return 1;
    return 0;
}

static CaChart chart;

static const char *name_of(int s)
{
    static char buf[40];

    chart.data.name(chart.data.ctx, (u8)s, buf, sizeof buf);
    return buf;
}

static const char *label_of(u16 i)
{
    static char buf[40];

    chart.data.label(chart.data.ctx, i, buf, sizeof buf);
    return buf;
}

static i32 value_of(u8 s, u16 i)
{
    FmNum n;
    i32 v = -1;

    if (chart.data.value(chart.data.ctx, s, i, &n) == 1)
        CHECK_EQ(fm_to_i32(&n, &v), GE_OK);
    return v;
}

static void test_data(void)
{
    static char buf[CA_PROP_MAX];
    CaBook *b;
    FmRange r;

    cw_open_mem();
    book();
    b = ca_docs->b;
    CHECK_EQ(ca_range_parse(b, "A1:C5", 0, &r), GE_OK);
    ca_chart_guess(&chart, b, &r);
    CHECK(chart.names && chart.labels && !chart.by_rows);
    CHECK_EQ(chart.data.points, 4);
    CHECK_EQ(chart.data.series, 2);
    CHECK_STR(name_of(1), "South");
    CHECK_STR(label_of(2), "Mar");
    CHECK_EQ(value_of(1, 3), 70);
    CHECK_EQ(ca_chart_text(&chart, NULL, buf, sizeof buf), GE_OK);
    CHECK(gus_strstr(buf, "range=A1:C5 heads=both", 0) == buf);
    /* series in rows */
    CHECK_EQ(ca_chart_parse(&chart, b, 0,
                            "range=A1:C5 by=rows heads=both"), GE_OK);
    CHECK_EQ(chart.data.points, 2);
    CHECK_EQ(chart.data.series, 4);
    CHECK_STR(name_of(3), "Apr");
    CHECK_STR(label_of(1), "South");
    CHECK_EQ(value_of(3, 0), 160);
    /* names that are not there */
    CHECK_EQ(ca_chart_parse(&chart, b, 0, "range=B2:C5 heads=none"), GE_OK);
    CHECK_STR(name_of(0), "B");
    CHECK_STR(name_of(1), "C");
    CHECK_STR(label_of(0), "1");
    /* whole columns end where the cells do; texts are gaps */
    CHECK_EQ(ca_chart_parse(&chart, b, 0, "range=A1:C8192 heads=none"), GE_OK);
    CHECK_EQ(chart.data.points, 5);
    CHECK_EQ(chart.data.series, 3);
    CHECK_EQ(value_of(0, 1), -1);
    /* scatter: the first column is x, or there is none */
    CHECK_EQ(ca_chart_parse(&chart, b, 0,
                            "kind=scatter range=B1:C5 heads=names"), GE_OK);
    CHECK_EQ(chart.data.series, 1);
    CHECK_STR(name_of(0), "South");
    CHECK_EQ(value_of(CH_X, 1), 135);
    CHECK_EQ(value_of(0, 1), 95);
    CHECK_EQ(ca_chart_parse(&chart, b, 0,
                            "kind=scatter range=B2:B5 heads=none"), GE_OK);
    CHECK_EQ(chart.data.series, 1);
    CHECK_EQ(value_of(CH_X, 1), 2);
    CHECK_EQ(value_of(0, 1), 135);
    /* what is wrong, and what this version does not know */
    CHECK_EQ(ca_chart_parse(&chart, b, 0, "kind=bar"), GE_FORMAT);
    CHECK_EQ(ca_chart_parse(&chart, b, 0, "range=B2:x"), GE_FORMAT);
    CHECK_EQ(ca_chart_parse(&chart, b, 0,
                            "range=B2:C5 kind=radar glow=\"a b\""), GE_OK);
    CHECK_EQ(chart.d.kind, CH_BAR);
    CHECK_EQ(ca_chart_text(&chart, "range=B2:C5 kind=radar glow=\"a b\"",
                           buf, sizeof buf), GE_OK);
    CHECK(gus_strstr(buf, "glow=\"a b\"", 0) != NULL);
    CHECK(gus_strstr(buf, "radar", 0) == NULL);
    /* rows that are hidden have no point, or are no series */
    {
        CaEdit e;

        ca_begin(&e, ca_docs->doc);
        ca_set_prop(&e, 0, "hide0", "3-4");
        CHECK_EQ(ca_end(&e), GE_OK);
        cw_drain();
    }
    CHECK_EQ(ca_chart_parse(&chart, b, 0, "range=A1:C5 heads=both"), GE_OK);
    CHECK_EQ(chart.data.points, 2);
    CHECK_STR(label_of(1), "Apr");
    CHECK_STR(label_of(0), "Jan");
    CHECK_EQ(value_of(1, 1), 70);
    CHECK_EQ(value_of(0, 0), 120);
    CHECK_EQ(ca_chart_parse(&chart, b, 0,
                            "range=A1:C5 by=rows heads=both"), GE_OK);
    CHECK_EQ(chart.data.series, 2);
    CHECK_STR(name_of(1), "Apr");
    CHECK_EQ(value_of(1, 0), 160);
    drop();
    cw_close();
}

static void test_window(void)
{
    static const Step ok[] = { { SK_ENTER, 0, 0 } };
    static const Step esc[] = { { SK_ESC, 0, 0 } };
    u32 was, now;

    cw_open_mem();
    book();
    /* the cells around the cursor are found */
    ASKING(ok, tui_cmd(CMD_CALC_CHART_NEW, NULL));
    CHECK(gus_strstr(prop(1), "range=A1:C5 heads=both", 0) != NULL);
    CHECK_EQ(ca_chart_windows, 1);
    CHECK_STR(tui_win_class(tui_win_active())->name, "chart");
    CHECK(screen_shows("North") && screen_shows("Apr"));
    CHECK(tk_shows(24, "Esc Back to the sheet"));
    dt_gold("calc_chart");
    was = tk_hash();
    /* a change of a cell of it, and one beside it */
    to_sheet();
    CHECK(!tk_shows(24, "Back to the sheet"));
    cw_go("C5");
    cw_type("170\n");
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_LIST, NULL), GE_OK);
    CHECK_EQ(ca_chart_windows, 1);
    cw_drain();
    now = tk_hash();
    CHECK(now != was);
    CHECK(tk_consistent());
    /* another kind; undo from the chart's window */
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_LINE, NULL), GE_OK);
    CHECK(gus_strstr(prop(1), "kind=line", 0) != NULL);
    CHECK(tk_hash() != now);

    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    now = tk_hash();
    CHECK_EQ(cw_cmd(CMD_EDIT_REDO, NULL), GE_OK);
    CHECK(tk_hash() != now);
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(tk_hash() == now);
    /* deleted by undo, and back */
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(prop(1), "");
    CHECK(screen_shows("has been deleted"));
    CHECK_EQ(cw_cmd(CMD_EDIT_REDO, NULL), GE_OK);
    CHECK(screen_shows("North"));
    CHECK_EQ(cw_cmd(CMD_FILE_SAVEAS, "chart2.gc"), GE_OK);
    CHECK(screen_shows("Sheet1 - chart2.gc"));
    (void)os_remove("chart2.gc");
    /* a dialog given up changes nothing */
    ASKING(esc, tui_cmd(CMD_CALC_CHART_EDIT, NULL));
    CHECK(gus_strstr(prop(1), "kind=bar", 0) != NULL);
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_DELETE, NULL), GE_OK);
    CHECK_STR(prop(1), "");
    CHECK_EQ(ca_chart_windows, 0);
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_LIST, NULL), GE_NOTFOUND);
    /* by a macro; the windows go with the sheet's */
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, "kind=pie range=A1:B5 title=Parts"),
             GE_OK);
    CHECK(screen_shows("Parts"));
    to_sheet();
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, "kind=scatter range=B1:C5"), GE_OK);
    CHECK_EQ(ca_chart_windows, 2);
    CHECK_EQ(ca_chart_next(ca_docs->b, 0, 1), 2);
    to_sheet();
    drop();
    cw_close();
}

static void test_dialog(void)
{
    static const Step steps[] = {
        { SK_ALT | 'e', 0, 0 }, { SK_CTRL | 'A', 0, 0 }, { SK_DEL, 0, 0 },
        { 'x', 0, 0 }, { SK_ENTER, 0, 0 },      /* refused */
        { SK_ENTER, 0, 0 },                     /* the message */
        { SK_ESC, 0, 0 }
    };

    cw_open_mem();
    book();
    ASKING(steps, tui_cmd(CMD_CALC_CHART_NEW, NULL));
    CHECK_STR(prop(1), "");
    CHECK_EQ(ca_chart_windows, 0);
    drop();
    cw_close();
}

static void sees_no_number(void)
{
    CHECK(screen_shows("until this copy"));
}

/* A workbook that several people change gives out numbers from a grant; with
 * nothing left, a message says so and nothing is made. */
static void test_no_number(void)
{
    static const Step told[] = {
        { 0, 0, sees_no_number }, { SK_ENTER, 0, 0 }
    };
    CaBook *b;

    cw_open_mem();
    book();
    b = ca_docs->b;
    CHECK_EQ(ca_grant(b, "", 0, 0), GE_OK);
    ASKING(told, tui_cmd(CMD_CALC_SHEET_NEW, NULL));
    CHECK_EQ(b->nsheets, 1);
    ASKING(told, CHECK_EQ(ca_chart_new(cw_win(), "range=A1:B3"),
                          CA_RC_NO_NUMBER));
    CHECK_EQ(ca_chart_next(b, 0, 0), 0);
    CHECK_EQ(ca_grant(b, "chart", 7, 1), GE_OK);
    CHECK_EQ(ca_grant(b, CA_GRANT_SHEET, 5, 1), GE_OK);
    CHECK_EQ(ca_chart_new(cw_win(), "range=A1:B3"), GE_OK);
    cw_drain();
    CHECK_EQ(ca_chart_next(b, 0, 0), 7);
    cw_cmd(CMD_WINDOW_CLOSE, NULL);     /* that of the chart */
    drop();
    cw_close();
}

static void test_moves(void)
{
    cw_open_mem();
    book();
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, "kind=line glow=1"), GE_OK);
    to_sheet();
    cw_go("A3");
    CHECK_EQ(cw_cmd(CMD_CALC_INSERT_ROWS, NULL), GE_OK);
    CHECK(gus_strstr(prop(1), "range=A1:C6", 0) != NULL);
    CHECK(gus_strstr(prop(1), "kind=line", 0) != NULL);
    cw_go("A1");
    CHECK_EQ(cw_cmd(CMD_CALC_INSERT_COLS, NULL), GE_OK);
    CHECK(gus_strstr(prop(1), "range=B1:D6", 0) != NULL);
    /* cut and paste of all of it */
    cw_go("B1:D6");
    CHECK_EQ(cw_cmd(CMD_EDIT_CUT, NULL), GE_OK);
    cw_go("F10");
    CHECK_EQ(cw_cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK(gus_strstr(prop(1), "range=F10:H15", 0) != NULL);
    /* with its cells a chart goes; undo brings both back */
    cw_go("F9:H16");
    CHECK_EQ(cw_cmd(CMD_CALC_DELETE_ROWS, NULL), GE_OK);
    CHECK_STR(prop(1), "");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(gus_strstr(prop(1), "range=F10:H15", 0) != NULL);
    drop();
    cw_close();
}

static void test_file(void)
{
    cw_open_mem();
    /* as another version may have written it */
    cw_write("chart1.gc", "%gus calc 1\n%sheet 0 One\n"
             "%chart2 range=A1:A3 kind=pie glow=\"a b\" title=\"A \"\"B\"\"\"\n"
             "%chartx 7\nA1\t1\nA2\t2\nA3\t3\n");
    CHECK_EQ(app_open("chart1.gc"), GE_OK);
    cw_drain();
    CHECK_EQ(ca_chart_next(ca_docs->b, 0, 0), 2);
    CHECK_EQ(ca_chart_next(ca_docs->b, 0, 2), 0);
    CHECK_EQ(ca_chart_read(&chart, ca_docs->b, 0, 2), GE_OK);
    CHECK_STR(chart.d.title, "A \"B\"");
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_LIST, NULL), GE_OK);
    CHECK(screen_shows("A \"B\""));
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_BAR, NULL), GE_OK);
    CHECK_EQ(cw_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK(gus_strstr(cw_read("chart1.gc"), "%chart2 range=A1:A3", 0) != NULL);
    CHECK(gus_strstr(cw_read("chart1.gc"), "glow=\"a b\"", 0) != NULL);
    CHECK(gus_strstr(cw_read("chart1.gc"), "%chartx 7\n", 0) != NULL);
    to_sheet();
    CHECK_EQ(cw_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    CHECK_EQ(ca_chart_windows, 0);
    cw_close();
    (void)os_remove("chart1.gc");
}

/* ---- printing ---- */

static u16 texts, areas, pages;

static int p_doc(PrOut *o)
{
    (void)o;
    texts = areas = pages = 0;
    return GE_OK;
}

static int p_page(PrOut *o, u16 page)
{
    (void)o;
    (void)page;
    pages++;
    return GE_OK;
}

static int p_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                  const u8 *s, u16 n)
{
    (void)o; (void)x; (void)y; (void)font; (void)size; (void)s; (void)n;
    texts++;
    return GE_OK;
}

static int p_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1, PrLen w)
{
    (void)o; (void)x0; (void)y0; (void)x1; (void)y1; (void)w;
    return GE_OK;
}

static int p_end(PrOut *o)
{
    (void)o;
    return GE_OK;
}

static int p_end_doc(PrOut *o, u16 n)
{
    (void)o;
    (void)n;
    return GE_OK;
}

static int p_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen w)
{
    (void)o; (void)xy; (void)n; (void)grey; (void)w;
    areas++;
    return GE_OK;
}

static const PrDriver p_drv = {
    "p", 0, p_doc, p_page, p_text, p_rule, p_end, p_end_doc, p_area
};

static void put(const char *range, u16 only)
{
    static CaPages p;
    FmRange r;

    if (range != NULL)
        CHECK_EQ(ca_range_parse(ca_docs->b, range, 0, &r), GE_OK);
    CHECK_EQ(ca_pages_begin(&p, ca_docs->b, 0, range != NULL ? &r : NULL,
                            "2026-01-02", 0), GE_OK);
    if (only)
        ca_pages_chart(&p, only);
    CHECK_EQ(pr_print(&p.src, &p.page, &p_drv, NULL, NULL,
                      ca_pages_flags(&p), NULL), GE_OK);
    ca_pages_end(&p);
}

static void test_print(void)
{
    /* The type decides, whatever the name is. */
    static const Step as_bmp[] = {
        { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 }, { SK_CTRL | 'A', 0, 0 },
        { SK_DEL, 0, 0 }, { 'c', 0, 0 }, { '.', 0, 0 }, { 'd', 0, 0 },
        { 'a', 0, 0 }, { 't', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    u16 cells, one;
    CaEdit e;

    cw_open_mem();
    book();
    put(NULL, 0);
    cells = texts;
    CHECK_EQ(areas, 0);
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, ""), GE_OK);
    put(NULL, 1);                       /* alone */
    one = texts;
    CHECK(areas >= 8 && pages == 1 && one > 6);
    put(NULL, 0);                       /* behind the cells */
    CHECK_EQ(texts, cells + one - 1);   /* one footer */
    CHECK_EQ(pages, 1);
    put("A1:C5", 0);                    /* a range: without */
    CHECK_EQ(texts, cells);
    CHECK_EQ(areas, 0);
    to_sheet();
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, "kind=pie range=A1:B5"), GE_OK);
    put(NULL, 0);
    CHECK_EQ(pages, 1);
    CHECK(texts > cells + one);
    /* a chart without numbers prints nothing, and is no error */
    to_sheet();
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, "range=X1:Y5"), GE_OK);
    put(NULL, 3);
    CHECK_EQ(areas, 0);
    CHECK_EQ(pages, 1);
    ca_begin(&e, ca_docs->doc);
    ca_set_prop(&e, 0, "lines", "nocharts");
    CHECK_EQ(ca_end(&e), GE_OK);
    put(NULL, 0);
    CHECK_EQ(texts, cells);
    /* from the window of the chart */
    to_sheet();
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, ""), GE_OK);
    CHECK_EQ(cw_cmd(CMD_FILE_EXPORT, "chart.ps"), GE_OK);
    CHECK(gus_strstr(cw_read("chart.ps"), "%!PS", 0) != NULL);
    (void)os_remove("chart.ps");
    CHECK_EQ(cw_cmd(CMD_FILE_EXPORT, "chart.eps"), GE_OK);
    CHECK(gus_strstr(cw_read("chart.eps"), "EPSF-3.0", 0) != NULL);
    (void)os_remove("chart.eps");
    ASKING(as_bmp, tui_cmd(CMD_FILE_EXPORT, NULL));
    CHECK(memcmp(cw_read("c.dat"), "BM", 2) == 0);
    CHECK_EQ(cw_read("c.dat")[18] & 255, 640 & 255);
    (void)os_remove("c.dat");
    to_sheet();
    drop();
    cw_close();
}

static void test_tty(void)
{
    cw_open_tty();
    book();
    CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, "title=Sales"), GE_OK);
    dt_gold("calc_chart_vt100");
    CHECK(tk_consistent());
    to_sheet();
    drop();
    cw_close();
}

/* Cells of the terminal that are solid; *colors: a bit for each colour. */
static int solid_cells(u16 *colors)
{
    const ScrCell *c;
    int x, y, n = 0;

    *colors = 0;
    for (y = 0; y < 24; y++)
        for (x = 0; x < 80; x++) {
            c = vterm_cell(&tt_vt, x, y);
            if (scr_cell(x, y)->ch != SG_BLOCK || c->ch != ' ' ||
                !(c->mono & SCR_REVERSE))
                continue;
            *colors |= (u16)(1 << (c->color & 15));
            n++;
        }
    return n;
}

/* Bars are solid on terminals with colours, too; the second series has its
 * pattern and its colour. */
static void test_colour(void)
{
    static const char *const types[] = { "ansi", "xterm" };
    u16 i, colors;
    int x, y, solid, shade;

    for (i = 0; i < GUS_COUNT(types); i++) {
        CHECK(tk_open_tty(types[i], 80, 24, 19200));
        app_apply_look();
        app_print_init();
        CHECK_EQ(app_module_use(&calc_module), GE_OK);
        book();
        CHECK_EQ(cw_cmd(CMD_CALC_CHART_NEW, "title=Sales"), GE_OK);
        tui_update();
        CHECK(vterm_matches_screen(&tt_vt));
        solid = shade = 0;
        for (y = 4; y < 20; y++)        /* the plot, without scroll bars */
            for (x = 8; x < 76; x++) {
                solid += scr_cell(x, y)->ch == SG_BLOCK;
                shade += scr_cell(x, y)->ch == SG_SHADE;
                if (scr_cell(x, y)->ch == SG_BLOCK &&
                    scr_cell(x + 1, y)->ch == SG_SHADE)
                    CHECK(scr_cell(x, y)->color != scr_cell(x + 1, y)->color);
            }
        CHECK(solid > 50 && shade > 50);
        CHECK(co_screen(0, 0, 80, 24));
        CHECK(solid_cells(&colors) >= solid);
        CHECK(colors != 0);
        for (y = 0; y < 24; y++)
            for (x = 0; x < 80; x++)
                CHECK(vterm_cell(&tt_vt, x, y)->ch != '#');
        CHECK(tk_consistent());
        to_sheet();
        drop();
        cw_close();
    }
}

int main(int argc, char **argv)
{
    cw_main(argc, argv);
    GT_RUN(test_data);
    GT_RUN(test_window);
    GT_RUN(test_dialog);
    GT_RUN(test_no_number);
    GT_RUN(test_moves);
    GT_RUN(test_file);
    GT_RUN(test_print);
    GT_RUN(test_tty);
    GT_RUN(test_colour);
    tk_end();
    return GT_END();
}
