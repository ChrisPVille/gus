/* t_wr_link.c -- tables and charts from a workbook (WR-27). */
#include "gtest.h"
#include "guscalc.h"
#define WT_MODULES &write_module, &calc_module
#include "t_wr.h"

static void make_book(const char *nut, int more)
{
    static char s[400];

    gus_fmt(s, sizeof s, "%%gus calc 1\n%%look 1 0.00\n%%name 0 parts 0 A1:B3\n"
            "%%sheet 0 Main Costs\nA1\t\"Part\nB1\t\"Price\n"
            "A2\t\"Bolt\nB2\t1.5\t1\nA3\t\"Nut\nB3\t%s\t1\n%s"
            "%%sheet 1 Other\nA1\t7\n", nut,
            more ? "A4\t\"Washer\nB4\t=B2*2\t1\n" : "");
    wt_write("my costs.gc", s);
}

static void make_doc(void)
{
    wt_write("doc.gw", "%gus write 1\n%title D\n@p Before.\n"
             "@table link=my%20costs.gc range=A1:B4 sheet=Main%20Costs\n"
             "@th Part\told\n@tr \\b{x}\ty\n@p Between.\n"
             "@object chart link=\"my costs.gc\" range=A1:B3 kind=bar "
             "title=Prices\n@p After.\n");
}

static TxDoc *load(const char *name)
{
    TxDoc *tx = NULL;

    CHECK_EQ(wr_read_file(&tx, name, WF_GW, 0), GE_OK);
    return tx;
}

static void test_words(void)
{
    char def[100], buf[40];

    strcpy(def, "widths=3,4");
    CHECK(wr_word_set(def, sizeof def, "link", "a b%c.gc"));
    CHECK_STR(def, "widths=3,4 link=a%20b%25c.gc");
    CHECK(wr_word_get(def, "link", buf, sizeof buf));
    CHECK_STR(buf, "a b%c.gc");
    CHECK(!wr_word_get(def, "sheet", buf, sizeof buf));
    CHECK(wr_chart_word("link=\"a b.gc\" kind=pie", "kind", buf, sizeof buf));
    CHECK_STR(buf, "pie");
    CHECK(!wr_chart_word("link=\"a b.gc\" kind=pie", "x", buf, sizeof buf));
}

static void test_cells(void)
{
    WrCells *c;
    char buf[40];
    u16 rows, cols;

    make_book("0.25", 1);
    CHECK_EQ(wr_cells_open(&c, "none.gc"), GE_NOTFOUND);
    CHECK_EQ(wr_cells_open(&c, "doc.gw"), GE_FORMAT);
    CHECK_EQ(wr_cells_open(&c, "my costs.gc"), GE_OK);
    CHECK_STR(wr_cells_sheet(c, 1), "Other");
    CHECK(wr_cells_sheet(c, 2) == NULL);
    CHECK_EQ(wr_cells_range(c, "Gone", "A1", &rows, &cols), GE_NOTFOUND);
    CHECK(wr_cells_range(c, "", "?", &rows, &cols) != GE_OK);
    CHECK_EQ(wr_cells_range(c, "", "parts", &rows, &cols), GE_OK);
    CHECK_EQ(rows, 3);
    CHECK_EQ(wr_cells_range(c, "", "A2:B5", &rows, &cols), GE_OK);
    CHECK_EQ(rows, 4);
    CHECK_EQ(cols, 2);
    wr_cells_text(c, 0, 1, buf, sizeof buf);
    CHECK_STR(buf, "1.50");
    wr_cells_text(c, 2, 1, buf, sizeof buf);
    CHECK_STR(buf, "3.00");             /* a formula, worked out */
    wr_cells_text(c, 3, 0, buf, sizeof buf);
    CHECK_STR(buf, "");
    wr_cells_close(c);
    CHECK_EQ(mem_used(), 0);
}

static void test_update(void)
{
    WrLinkInfo info;
    TxDoc *tx;

    make_book("0.25", 1);
    make_doc();
    tx = load("doc.gw");
    CHECK(wr_has_links(tx));
    CHECK_EQ(wr_links_update(NULL, tx, "doc.gw", &info), GE_OK);
    CHECK_EQ(info.links, 2);
    CHECK_EQ(info.changed, 2);
    CHECK_EQ(info.failed, 0);
    CHECK_EQ(wr_write_file(tx, "out.gw", WF_GW, 0), GE_OK);
    /* Rows were added; a cell keeps its look. */
    CHECK(gus_strstr(wt_read("out.gw"), "@th Part\tPrice\n@tr \\b{Bolt}\t1.50\n"
                     "@tr Nut\t0.25\n@tr Washer\t3.00\n@p Between.\n", 0)
          != NULL);
    CHECK(gus_strstr(wt_read("out.gw"), "labels=\"Bolt;Nut\"", 0) != NULL ||
          gus_strstr(wt_read("out.gw"), "labels=Bolt;Nut", 0) != NULL);
    CHECK(gus_strstr(wt_read("out.gw"), "v1=1.5;0.25", 0) != NULL);
    CHECK(gus_strstr(wt_read("out.gw"), "title=Prices", 0) != NULL);

    /* Again: nothing is different. */
    CHECK_EQ(wr_links_update(NULL, tx, "doc.gw", &info), GE_OK);
    CHECK_EQ(info.changed, 0);

    /* Without the workbook the last values stay. */
    CHECK_EQ(os_remove("my costs.gc"), GE_OK);
    CHECK_EQ(wr_links_update(NULL, tx, "doc.gw", &info), GE_OK);
    CHECK_EQ(info.failed, 2);
    CHECK_EQ(info.changed, 0);
    CHECK_EQ(info.rc, GE_NOTFOUND);
    CHECK_STR(info.bad, "my costs.gc");
    tx_doc_free(tx);

    /* Fewer rows. */
    make_book("0.5", 1);
    tx = load("out.gw");
    wt_write("small.gw", "%gus write 1\n@table link=my%20costs.gc range=A1:B2\n"
             "@th a\tb\n@tr c\td\n@tr e\tf\n@tr g\th\n");
    tx_doc_free(tx);
    tx = load("small.gw");
    CHECK_EQ(wr_links_update(NULL, tx, "small.gw", &info), GE_OK);
    CHECK_EQ(wr_write_file(tx, "out2.gw", WF_GW, 0), GE_OK);
    CHECK(gus_strstr(wt_read("out2.gw"), "@th Part\tPrice\n@tr Bolt\t1.50\n",
                     0) != NULL);
    CHECK(gus_strstr(wt_read("out2.gw"), "@tr e", 0) == NULL);
    CHECK(gus_strstr(wt_read("out2.gw"), "@tr g", 0) == NULL);
    tx_doc_free(tx);
    CHECK_EQ(mem_used(), 0);
}

static void test_batch(void)
{
    static char a0[] = "write", a1[] = "--export", a2[] = "ps", a3[] = "-o",
        a4[] = "x.ps", a5[] = "doc.gw", t2[] = "text", t4[] = "x.prn",
        t5[] = "md", t6[] = "x.md";
    char *argv[7];

    make_book("0.25", 1);
    make_doc();
    argv[0] = a0;
    argv[1] = a1;
    argv[2] = a2;
    argv[3] = a3;
    argv[4] = a4;
    argv[5] = a5;
    argv[6] = NULL;
    CHECK_EQ(wr_batch(6, argv), 0);
    CHECK(wt_exists("x.ps"));
    argv[2] = t2;
    argv[4] = t4;
    CHECK_EQ(wr_batch(6, argv), 0);
    CHECK(gus_strstr(wt_read("x.prn"), "Washer", 0) != NULL);
    CHECK(gus_strstr(wt_read("x.prn"), "Prices", 0) != NULL);
    CHECK(gus_strstr(wt_read("x.prn"), "kind=", 0) == NULL);
    CHECK(gus_strstr(wt_read("x.prn"), "range=", 0) == NULL);
    /* Formats without charts and links. */
    argv[2] = t5;
    argv[4] = t6;
    CHECK_EQ(wr_batch(6, argv), 0);
    CHECK(gus_strstr(wt_read("x.md"), "Chart: Prices", 0) != NULL);
    CHECK(gus_strstr(wt_read("x.md"), "Washer", 0) != NULL);
    CHECK(gus_strstr(wt_read("x.md"), "range=", 0) == NULL);
    CHECK_EQ(mem_used(), 0);
}

static void gold_doc(void)
{
    dt_gold("write_link_vt100");
}

static void gold_dialog(void)
{
    dt_gold("write_linkdlg_vt100");
}

static void see_missing(void)
{
    CHECK(dt_sees("could not be refreshed"));
}

static void drop_all(void)
{
    WrDoc *d;

    for (d = wr_docs; d != NULL; d = d->next) {
        d->asked = d->drop = 1;
        d->asked_rev = doc_revision(d->doc);
    }
}

static void test_ui(void)
{
    static const Step dialog[] = {
        { 0, 0, gold_dialog }, { 0, "\r", 0 }
    };
    static const Step fresh[] = {
        { 0, "my costs.gc\t\t\t", 0 }, { 0, "A2:B3\r", 0 }
    };
    static const Step missing[] = { { 0, 0, see_missing }, { 0, "\r", 0 } };
    WrDoc *d;
    u32 pos = 0;

    make_book("0.25", 1);
    make_doc();
    wt_open_tty();
    CHECK_EQ(app_open("doc.gw"), GE_OK);
    wt_pause();
    d = wt_win()->d;
    CHECK(doc_modified(d->doc));        /* it was refreshed */
    CHECK(gus_strstr(wt_text(), "Washer\t3.00", 0) != NULL);
    gold_doc();

    /* One step back, and forth with the command. */
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(gus_strstr(wt_text(), "Washer", 0) == NULL);
    CHECK(!doc_modified(d->doc));
    CHECK_EQ(wt_cmd(CMD_LINKS_REFRESH, NULL), GE_OK);
    CHECK(gus_strstr(wt_text(), "Washer\t3.00", 0) != NULL);

    /* The link at the cursor. */
    CHECK(wr_para_next(d->tx, WR_OBJECT, &pos));
    ed_goto(wt_win()->v, pos);
    ASKING(dialog, tui_cmd(CMD_INSERT_LINK, NULL));
    CHECK(gus_strstr(wt_text(), "v1=1.5;0.25", 0) != NULL);
    CHECK(gus_strstr(wt_text(), "title=Prices", 0) != NULL);

    /* A new one at the end. */
    ed_goto(wt_win()->v, tx_len(d->tx->text) - 1);
    ASKING(fresh, tui_cmd(CMD_INSERT_LINK, NULL));
    CHECK(gus_strstr(wt_text(), "After./link=my%20costs.gc range=A2:B3/"
                     "Bolt\t1.50/Nut\t0.25/", 0) != NULL);

    CHECK_EQ(os_remove("my costs.gc"), GE_OK);
    ASKING(missing, tui_cmd(CMD_LINKS_REFRESH, NULL));
    CHECK(gus_strstr(wt_text(), "Washer\t3.00", 0) != NULL);
    drop_all();
    wt_close();
    CHECK_EQ(mem_used(), 0);
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_words);
    GT_RUN(test_cells);
    GT_RUN(test_update);
    GT_RUN(test_batch);
    GT_RUN(test_ui);
    tk_end();
    return GT_END();
}
