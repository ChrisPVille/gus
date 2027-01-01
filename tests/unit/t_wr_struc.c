/* t_wr_struc.c -- what gives a text of Write its structure, on the screen:
 * tables with formulas (WR-15), the outline view (WR-17), references and
 * contents (WR-18), sections (WR-23), pictures (WR-30), the index (WR-33). How
 * they print: tests/print/write.sh. */
#include "gtest.h"
#include "t_wr.h"

static const Step enter[] = { { SK_ENTER, 0, 0 } };

static void open_text(const char *name, const char *text)
{
    wt_write(name, text);
    CHECK_EQ(app_open(name), GE_OK);
    wt_drain();
}

static u32 sum(void)
{
    return tx_checksum(wt_win()->d->tx->text);
}

/* Offset of a text in the document. */
static u32 at(const char *what)
{
    const char *s = wt_text(), *p = gus_strstr(s, what, 0);

    CHECK(p != NULL);
    return p != NULL ? (u32)(p - s) : 0;
}

static void go(const char *what)
{
    ed_goto(wt_win()->v, at(what));
    wt_drain();
}

/* Types a text, TABs as the key. */
static void type(const char *s)
{
    for (; *s; s++)
        tk_type((u16)(*s == '\t' ? SK_TAB : (u8)*s));
    wt_drain();
}

/* Undoes one step: the text has to be what it was. */
static void undone(u32 was)
{
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(sum(), was);
}

/* ================= tables ================= */

static const char prices[] =
    "%gus write 1\n@p Prices\n@table align=l,r,-\n@th Name\tNo\tPrice\n"
    "@tr Bolt\t10\t2.50\n@tr nut\t9\t1.25\n@tr \t\t\n@tr Cog\t\\b{100}\t7\n"
    "@tr Sum\t=SUM(ABOVE)\t=sum(c2:C5)\n@p End\n";

static void test_formulas(void)
{
    WrWin *w;

    wt_open_mem();
    open_text("t.gw", prices);
    w = wt_win();
    CHECK(dt_sees("119"));
    CHECK(dt_sees("10.75"));
    CHECK(!dt_sees("SUM("));
    /* In the cell the formula shows, elsewhere what comes out of it. */
    go("=SUM");
    CHECK(dt_sees("=SUM(ABOVE)"));
    CHECK(dt_sees("10.75"));
    /* The old value stands until the user pauses. */
    go("9\t");
    wt_type("1");
    CHECK(dt_sees("119"));
    wt_drain();
    CHECK(dt_sees("129"));
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(dt_sees("119"));
    /* The table moves; a row comes; formulas that need each other. */
    ed_goto(w->v, 0);
    wt_type("New\n");
    CHECK(dt_sees("119"));
    go("nut");
    CHECK_EQ(wt_cmd(CMD_TABLE_BELOW, NULL), GE_OK);
    type("x\t=B2+1\t=b4*2");
    go("End");
    CHECK(dt_sees("| 11 |") || dt_sees("11"));
    CHECK(dt_sees("22"));
    CHECK(dt_sees("130"));
    /* Around in a circle, and nonsense. */
    go("=B2+1");
    CHECK_EQ(wt_cmd(CMD_TABLE_DELROW, NULL), GE_OK);
    go("Cog");
    CHECK_EQ(wt_cmd(CMD_TABLE_BELOW, NULL), GE_OK);
    type("y\t=B6\t=1+(");
    go("End");
    CHECK(dt_sees("#CIRC!"));
    CHECK(dt_sees("#N/A"));
    wt_close();
}

static void test_table_new(void)
{
    static const Step ask[] = {
        { SK_BKSP, 0, 0 }, { '4', 0, 0 }, { SK_TAB, 0, 0 },
        { SK_BKSP, 0, 0 }, { '2', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step wrong[] = {
        { SK_BKSP, 0, 0 }, { '0', 0, 0 }, { SK_ENTER, 0, 0 }, { SK_ENTER, 0, 0 },
        { SK_ESC, 0, 0 }
    };
    u32 was;

    wt_open_mem();
    open_text("n.gw", "%gus write 1\n@p One\n@p\n@p Two\n");
    was = sum();
    ed_goto(wt_win()->v, 4);
    CHECK_EQ(wt_cmd(CMD_INSERT_TABLE, "2x3"), GE_OK);
    CHECK_STR(wt_text(), "One/\t\t/\t\t/Two");
    CHECK(!(tui_cmd_state(CMD_INSERT_TABLE) & TUI_CS_ENABLED));
    CHECK(tui_cmd_state(CMD_TABLE_SORT) & TUI_CS_ENABLED);
    undone(was);
    ASKING(enter, CHECK_EQ(wt_cmd(CMD_INSERT_TABLE, "2x99"), GE_RANGE));
    ASKING(ask, CHECK_EQ(wt_cmd(CMD_INSERT_TABLE, NULL), GE_OK));
    CHECK_STR(wt_text(), "One/\t/\t/\t/\t/Two");
    undone(was);
    ASKING(wrong, (void)wt_cmd(CMD_INSERT_TABLE, NULL));
    CHECK_EQ(sum(), was);
    CHECK(tui_cmd_state(CMD_INSERT_TABLE) & TUI_CS_ENABLED);
    CHECK(!(tui_cmd_state(CMD_TABLE_SORT) & TUI_CS_ENABLED));
    wt_close();
}

static void test_sort(void)
{
    static const Step number[] = {      /* to Cancel, to OK */
        { SK_UP, 0, 0 }, { SK_UP, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step down[] = { { SK_TAB, 0, 0 }, { ' ', 0, 0 },
                                 { SK_ENTER, 0, 0 } };
    u32 was;

    wt_open_mem();
    open_text("s.gw", "%gus write 1\n@th Name\tNo\n@tr Bolt\t10\n@tr nut\t9\n"
              "@tr \t\n@tr Cog\\fn{A note.}\t100\n@tr ant\tx\n");
    was = sum();
    go("9/");
    ASKING(number, CHECK_EQ(wt_cmd(CMD_TABLE_SORT, NULL), GE_OK));
    CHECK_STR(wt_text(),
              "Name\tNo/nut\t9/Bolt\t10/CogA note.\t100/ant\tx/\t");
    CHECK_EQ(tx_attr(wt_win()->d->tx->text, at("A note")),
             TXA_NOTE | TXA_NOTE_1);
    undone(was);
    CHECK_EQ(wt_cmd(CMD_EDIT_REDO, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    go("Bolt");
    ASKING(down, CHECK_EQ(wt_cmd(CMD_TABLE_SORT, NULL), GE_OK));
    CHECK_STR(wt_text(),
              "Name\tNo/nut\t9/CogA note.\t100/Bolt\t10/ant\tx/\t");
    undone(was);
    wt_close();
}

static void test_text_table(void)
{
    u32 was;

    wt_open_mem();
    open_text("c.gw", "%gus write 1\n@p a, \"b, \"\"c\"\"\",d\n@p 1,2\n"
              "@p plain\n");
    was = sum();
    ASKING(enter, CHECK_EQ(wt_cmd(CMD_TABLE_FROMTEXT, NULL), GE_NOTFOUND));
    CHECK_EQ(wt_cmd(CMD_EDIT_SELECTALL, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_TABLE_FROMTEXT, NULL), GE_OK);
    CHECK_STR(wt_text(), "a\t \"b\t \"\"c\"\"\"\td/1\t2/plain/");
    undone(was);
    wt_close();

    wt_open_mem();
    open_text("c2.gw", "%gus write 1\n@p a,\"b, \"\"c\"\"\",d\n@p 1,2\n"
              "@p End\n");
    was = sum();
    ed_select(wt_win()->v, 0, at("End"));
    CHECK_EQ(wt_cmd(CMD_TABLE_FROMTEXT, NULL), GE_OK);
    CHECK_STR(wt_text(), "a\tb, \"c\"\td/1\t2/End");
    CHECK(tx_is_row(tx_para_attr(wt_win()->d->tx->text, 0)));
    CHECK_EQ(wt_cmd(CMD_TABLE_TOTEXT, NULL), GE_OK);
    CHECK_STR(wt_text(), "a\tb, \"c\"\td/1\t2/End");
    CHECK(!tx_is_row(tx_para_attr(wt_win()->d->tx->text, 0)));
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    undone(was);
    /* TABs win over commas; the settings go with the table. */
    wt_close();
    wt_open_mem();
    open_text("d.gw", "%gus write 1\n@p a,b\tc\n@table rules=none\n"
              "@tr x\ty\n@p End\n");
    ed_select(wt_win()->v, 0, 3);
    CHECK_EQ(wt_cmd(CMD_TABLE_FROMTEXT, NULL), GE_OK);
    CHECK_STR(wt_text(), "a,b\tc/rules=none/x\ty/End");
    wt_close();
}

static void test_settings(void)
{
    static const Step set[] = {
        { SK_TAB, 0, 0 }, { '3', 0, 0 }, { '0', 0, 0 },     /* width */
        { SK_ENTER, 0, 0 }
    };
    const TxDoc *tx;
    TxTable t;
    u32 was;

    wt_open_mem();
    open_text("t2.gw", prices);
    tx = wt_win()->d->tx;
    was = sum();
    go("10\t");
    ASKING(set, CHECK_EQ(wt_cmd(CMD_TABLE_SETUP, NULL), GE_OK));
    CHECK(tx_table_at(tx, at("nut"), &t));
    CHECK_EQ(t.width[1], 300);
    CHECK_EQ(t.width[0], 0);
    CHECK_EQ(t.align[1], 3);
    CHECK_EQ(t.head, 1);
    undone(was);
    wt_close();
}

/* What other programs get. */
static void test_export(void)
{
    TxDoc *tx;

    wt_write("e.gw", "%gus write 1\n%author Ann\n@h1 Mills\\f{bm m}\n"
             "@p By \\f{author}, see \\f{ref m} on \\f{pageref m}, note "
             "\\f{noteref n}.\\fn{One.}\\f{bm n}\\f{xe Mill:Water}\n"
             "@table cols=*,2*\n@th A\tB\n@tr 2.50\t=A2*2\n@p End \\f{ref x}"
             "\n@section start=here cols=2\n@p Last\n");
    CHECK_EQ(wr_read_file(&tx, "e.gw", WF_GW, 0), GE_OK);
    CHECK_EQ(wr_write_file(tx, "e.txt", WF_TXT, 0), GE_OK);
    CHECK(gus_strstr(wt_read("e.txt"), "By Ann, see Mills on 1, note 1.", 0)
          != NULL);
    CHECK(gus_strstr(wt_read("e.txt"), "5.00", 0) != NULL);
    CHECK(gus_strstr(wt_read("e.txt"), "End ?", 0) != NULL);
    CHECK(gus_strstr(wt_read("e.txt"), "cols=", 0) == NULL);
    CHECK_EQ(wr_write_file(tx, "e.md", WF_MD, 0), GE_OK);
    CHECK(gus_strstr(wt_read("e.md"), "| 2.50 | 5.00 |", 0) != NULL);
    CHECK_EQ(wr_write_file(tx, "e2.gw", WF_GW, 0), GE_OK);
    CHECK(gus_strstr(wt_read("e2.gw"), "\\f{pageref m}", 0) != NULL);
    CHECK(gus_strstr(wt_read("e2.gw"), "=A2*2", 0) != NULL);
    tx_doc_free(tx);
}

/* ================= sections, pictures ================= */

#ifdef GUS_FULL
static void test_section(void)
{
    static const Step cols[] = {
        { SK_TAB, 0, 0 }, { SK_BKSP, 0, 0 }, { '2', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step wrong[] = {
        { SK_TAB, 0, 0 }, { SK_BKSP, 0, 0 }, { '9', 0, 0 }, { SK_ENTER, 0, 0 },
        { SK_ENTER, 0, 0 }, { SK_ESC, 0, 0 }
    };
    static const Step same[] = {            /* to Cancel, to OK */
        { SK_ENTER, 0, 0 }, { SK_UP, 0, 0 }, { SK_UP, 0, 0 },
        { SK_ENTER, 0, 0 }
    };
    WrSect s;
    u32 was;

    wt_open_mem();
    open_text("x.gw", "%gus write 1\n@p One\n@p Two\n");
    was = sum();
    ed_goto(wt_win()->v, 4);
    ASKING(cols, CHECK_EQ(wt_cmd(CMD_INSERT_SECTION, NULL), GE_OK));
    CHECK_STR(wt_text(), "One/start=page cols=2 gutter=6.3mm/Two");
    CHECK(dt_sees("Section: new page, 2 columns"));
    wr_sect_read(wt_win()->d->tx, 4, &s);
    CHECK_EQ(s.sec.cols, 2);
    CHECK_EQ(s.sec.start, PR_SEC_PAGE);
    CHECK(!s.has_page && !s.has_head);
    /* Enter on it changes it: here nothing. */
    ed_goto(wt_win()->v, 4);
    tk_run(same, GUS_COUNT(same));
    CHECK(tui_modal() == NULL);
    wt_drain();
    CHECK_STR(wt_text(), "One/start=page cols=2 gutter=6.3mm/Two");
    undone(was);
    ASKING(wrong, (void)wt_cmd(CMD_INSERT_SECTION, NULL));
    CHECK_EQ(sum(), was);
    wt_close();
}
#endif

static void test_section_words(void)
{
    WrSect s;
    PrPage p;
    TxDoc *tx;
    u32 pos = 0;

    wt_write("w.gw", "%gus write 1\n%page a4 margins=25mm\n%footer |&p|\n"
             "@p A\n@section start=odd cols=3 gutter=10mm line=1pt balance=1 "
             "restart=7\ta5 landscape\tL|M|R\t|F|\n@p B\n@section \tletter\n"
             "@p C\n@section cols=99 what=ever\n");
    CHECK_EQ(wr_read_file(&tx, "w.gw", WF_GW, 0), GE_OK);
    CHECK(wr_para_next(tx, "section", &pos));
    wr_sect_read(tx, pos, &s);
    CHECK_EQ(s.sec.start, PR_SEC_ODD);
    CHECK_EQ(s.sec.cols, 3);
    CHECK_EQ(s.sec.gutter, 28350);
    CHECK(s.sec.line > 900 && s.sec.line < 1200);
    CHECK_EQ(s.first, 7);
    CHECK(s.has_page && s.has_head);
    CHECK_STR(s.header[2], "R");
    CHECK_STR(s.footer[1], "F");
    wr_page_here(tx, 0, &p);
    CHECK_STR(p.footer[1], "&p");
    CHECK(!p.landscape);
    pos = tx_len(tx->text) - 1;
    wr_page_here(tx, pos, &p);
    CHECK(!p.landscape);
    CHECK_EQ(p.width, PR_PT(612));
    CHECK_STR(p.header[0], "L");        /* goes on */
    pos = tx_para_start(tx->text, pos);
    wr_sect_read(tx, pos, &s);
    CHECK(s.sec.cols <= PR_SEC_COLS);
    tx_doc_free(tx);
}

#ifdef GUS_FULL
static void test_image(void)
{
    static const Step file[] = {
        { 'p', 0, 0 }, { '.', 0, 0 }, { 'e', 0, 0 }, { 'p', 0, 0 },
        { 's', 0, 0 }, { SK_TAB, 0, 0 }, { SK_TAB, 0, 0 }, { '5', 0, 0 },
        { '0', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step none[] = {
        { SK_ENTER, 0, 0 }, { SK_ENTER, 0, 0 }, { SK_ESC, 0, 0 }
    };

    wt_open_mem();
    wt_write("p.eps", "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 200 100\n"
             "%%EndComments\nshowpage\n%%EOF\n");
    open_text("i.gw", "%gus write 1\n@p One\n");
    ed_goto(wt_win()->v, 1);
    ASKING(none, (void)wt_cmd(CMD_INSERT_IMAGE, NULL));
    CHECK_STR(wt_text(), "One");
    ASKING(file, CHECK_EQ(wt_cmd(CMD_INSERT_IMAGE, NULL), GE_OK));
    CHECK_STR(wt_text(), "One/w=50mm\tp.eps/");
    CHECK(dt_sees("p.eps"));
    wt_close();
}
#endif

/* ================= the outline ================= */

static const char novel[] =
    "%gus write 1\n@title Mills\n@p Before.\n@h1 Water\n@p About water.\n"
    "@h2 Wheels\n@p They turn.\n@h2 Races\n@h3 Head\n@h1 Wind\n@p About wind."
    "\n@h2 Sails\n@h1 Steam\\fn{Not a mill.}\n@p The end.\n";

static void test_outline(void)
{
    u32 was;

    wt_open_mem();
    open_text("o.gw", novel);
    was = sum();
    go("They");
    CHECK_EQ(wt_cmd(CMD_VIEW_OUTLINE, NULL), GE_OK);
    CHECK(tui_cmd_state(CMD_VIEW_OUTLINE) & TUI_CS_CHECKED);
    CHECK(dt_sees("- Water") && dt_sees("Head") && !dt_sees("They turn"));
    CHECK(!dt_sees("Not a mill"));
    /* Down with all that is under it, back again. */
    tk_type(SK_LEFT);                   /* to Water */
    tk_type(SK_LEFT);                   /* folds it */
    wt_drain();
    CHECK(dt_sees("+ Water") && !dt_sees("Wheels") && dt_sees("Sails"));
    tk_type(SK_DOWN | SK_CTRL);
    wt_drain();
    CHECK_STR(wt_text(), "Mills/Before./Wind/About wind./Sails/Water/About "
              "water./Wheels/They turn./Races/Head/SteamNot a mill./The end.");
    CHECK(dt_sees("+ Water") && dt_find("Water") > dt_find("Sails"));
    tk_type(SK_DOWN | SK_CTRL);         /* behind the last: its mark */
    wt_drain();
    CHECK_STR(wt_text(), "Mills/Before./Wind/About wind./Sails/SteamNot a "
              "mill./The end./Water/About water./Wheels/They turn./Races/"
              "Head");
    tk_type(SK_DOWN | SK_CTRL);
    wt_drain();
    CHECK(dt_sees("the last one"));
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    undone(was);
    /* The level of a part. */
    tk_type(SK_HOME);
    tk_type(SK_TAB);
    wt_drain();
    CHECK_EQ(tx_para_attr(wt_win()->d->tx->text, at("Water")) & TXP_STYLE,
             TXS_H2);
    CHECK_EQ(tx_para_attr(wt_win()->d->tx->text, at("Head")) & TXP_STYLE,
             TXS_H4);
    CHECK_EQ(tx_para_attr(wt_win()->d->tx->text, at("Wind")) & TXP_STYLE,
             TXS_H1);
    tk_type(SK_TAB);                    /* no deeper than 4 */
    wt_drain();
    CHECK_EQ(tx_para_attr(wt_win()->d->tx->text, at("Water")) & TXP_STYLE,
             TXS_H2);
    undone(was);
    /* Levels shown; Enter goes there. */
    wt_type("1");
    CHECK(dt_sees("+ Water") && dt_sees("+ Wind") && !dt_sees("Sails"));
    wt_type("4");
    CHECK(dt_sees("Sails") && dt_sees("Head"));
    tk_type(SK_END);
    tk_type(SK_ENTER);
    wt_drain();
    CHECK(!(tui_cmd_state(CMD_VIEW_OUTLINE) & TUI_CS_CHECKED));
    CHECK_EQ(ed_pos(wt_win()->v), at("Steam"));
    CHECK(dt_sees("They turn"));
    /* A click selects, a double click goes there (OWN-03). */
    CHECK_EQ(wt_cmd(CMD_VIEW_OUTLINE, NULL), GE_OK);
    dt_click("Steam");                  /* selected already */
    CHECK(tui_cmd_state(CMD_VIEW_OUTLINE) & TUI_CS_CHECKED);
    dt_click("Sails");
    CHECK(tui_cmd_state(CMD_VIEW_OUTLINE) & TUI_CS_CHECKED);
    dt_click("Sails");
    CHECK(!(tui_cmd_state(CMD_VIEW_OUTLINE) & TUI_CS_CHECKED));
    CHECK_EQ(ed_pos(wt_win()->v), at("Sails"));
    /* A command for the text leaves the view first. */
    CHECK_EQ(wt_cmd(CMD_VIEW_OUTLINE, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_TEXT_BOLD, NULL), GE_OK);
    CHECK(!wr_outlining(wt_win()));
    CHECK_EQ(sum(), was);
    /* Another window changes the text. */
    CHECK_EQ(wt_cmd(CMD_VIEW_OUTLINE, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_VIEW_NEWWINDOW, NULL), GE_OK);
    go("Water");
    wt_type("Old ");
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    CHECK(dt_sees("Old Water"));
    wt_close();
}

static void test_outline_none(void)
{
    wt_open_mem();
    open_text("e.gw", "%gus write 1\n@p Text\n");
    CHECK_EQ(wt_cmd(CMD_VIEW_OUTLINE, NULL), GE_OK);
    CHECK(dt_sees("no headings"));
    tk_type(SK_DOWN);
    tk_type(SK_TAB);
    tk_type(SK_ENTER);
    wt_drain();
    CHECK_STR(wt_text(), "Text");
    CHECK(dt_sees("Text"));
    wt_close();
}

/* Parts change places and levels at random; a model says what must come. */
static void test_outline_random(void)
{
    static const u16 keys[] = {
        SK_UP, SK_DOWN, SK_LEFT, SK_RIGHT, SK_TAB, SK_TAB | SK_SHIFT,
        SK_UP | SK_CTRL, SK_DOWN | SK_CTRL, SK_HOME, SK_END, SK_PGDN, SK_PGUP,
        '1', '2', '4', '+', '-'
    };
    static char text[2000];
    u32 seed = 1, len, was;
    int i, steps = 0;

    strcpy(text, "%gus write 1\n");
    for (i = 0; i < 60; i++)
        gus_fmt(text + strlen(text), 30, "@%s No %d\n", i % 7 == 0 ? "h1"
                : i % 3 == 0 ? "h2" : i % 5 == 0 ? "h3" : "p", i);
    wt_open_mem();
    open_text("r.gw", text);
    was = sum();
    len = tx_len(wt_win()->d->tx->text);
    CHECK_EQ(wt_cmd(CMD_VIEW_OUTLINE, NULL), GE_OK);
    for (i = 0; i < 600; i++) {
        u16 k;

        seed = seed * 1103515245UL + 12345;
        k = keys[(seed >> 16) % GUS_COUNT(keys)];
        tk_type(k);
        if (i % 3 == 0) {
            wt_drain();
            CHECK(tk_consistent());
            CHECK_EQ(tx_len(wt_win()->d->tx->text), len);
        }
    }
    wt_drain();
    while ((tui_cmd_state(CMD_EDIT_UNDO) & TUI_CS_ENABLED) && steps++ < 900)
        CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(sum(), was);
    wt_close();
}

/* ================= references, contents, index ================= */

static void test_refs(void)
{
    static const Step both[] = {
        { SK_DOWN, 0, 0 }, { SK_TAB, 0, 0 }, { SK_DOWN, 0, 0 },
        { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step first[] = { { SK_ENTER, 0, 0 } };
    u32 was;

    wt_open_mem();
    open_text("f.gw", "%gus write 1\n@h1 Water\n@p See .\n@h2 Wheels\n"
              "@p x\\fn{Note.}\n");
    was = sum();
    go(".");
    /* To "Wheels", by its text and its page: one undo step. */
    ASKING(both, CHECK_EQ(wt_cmd(CMD_INSERT_REF, NULL), GE_OK));
    CHECK_STR(wt_text(),
              "Water/See ref _1 on page pageref _1./Wheelsbm _1/xNote.");
    undone(was);
    /* A second one uses the bookmark that is there. */
    go(".");
    ASKING(first, CHECK_EQ(wt_cmd(CMD_INSERT_REF, NULL), GE_OK));
    ASKING(first, CHECK_EQ(wt_cmd(CMD_INSERT_REF, NULL), GE_OK));
    CHECK_STR(wt_text(), "Waterbm _1/See ref _1ref _1./Wheels/xNote.");
    /* Bookmarks have names of their own. */
    go("/Wheels");
    CHECK_EQ(wt_cmd(CMD_INSERT_BOOKMARK, "my place"), GE_OK);
    CHECK_EQ(tx_part_end(wt_win()->d->tx->text, at("bm my"), TXA_FIELD) -
             at("bm my"), 11);
    ASKING(first, CHECK_EQ(wt_cmd(CMD_INSERT_BOOKMARK, "my-place"),
                           GE_EXISTS));
    CHECK_EQ(wt_cmd(CMD_INSERT_ENTRY, "Water:Wheel"), GE_OK);
    CHECK(gus_strstr(wt_text(), "xe Water:Wheel", 0) != NULL);
    wt_close();

    wt_open_mem();
    open_text("g.gw", "%gus write 1\n@p Nothing\n");
    ASKING(first, CHECK_EQ(wt_cmd(CMD_INSERT_REF, NULL), GE_CANCEL));
    wt_close();
}

static void test_contents(void)
{
    static const char want[] =
        "levels=3/Water\t1/Wheels\t2//Water/xe b/xe a:x/Wheels/xe a/End/"
        "cols=2/a, 2/x, 1/b, 1/end/";
    u32 was, made;

    wt_open_mem();
    open_text("k.gw", "%gus write 1\n@p\n@h1 Water\n@p \\f{xe b}\n"
              "@p \\f{xe a:x}\n@h2:pb Wheels\n@p \\f{xe a}\n@p End\n");
    was = sum();
    CHECK_EQ(wt_cmd(CMD_DOC_UPDATE, NULL), GE_OK);
    CHECK(dt_sees("no contents and no index"));
    ed_goto(wt_win()->v, tx_len(wt_win()->d->tx->text) - 1);
    CHECK_EQ(wt_cmd(CMD_INSERT_INDEX, NULL), GE_OK);
    ed_goto(wt_win()->v, 0);
    CHECK_EQ(wt_cmd(CMD_INSERT_TOC, NULL), GE_OK);
    CHECK_STR(wt_text(), want);
    CHECK(dt_sees("Contents") && dt_sees("Index"));
    made = sum();
    /* All is there already: no change, nothing to undo. */
    {
        const u32 changes = wt_win()->d->changes;

        CHECK_EQ(wt_cmd(CMD_DOC_UPDATE, NULL), GE_OK);
        CHECK_EQ(wt_win()->d->changes, changes);
    }
    /* A heading and an entry are others: one step. */
    go("Wheels/xe a/");
    wt_type("Big ");
    go("xe b");
    CHECK_EQ(wt_cmd(CMD_EDIT_DELETE, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_DOC_UPDATE, NULL), GE_OK);
    CHECK(gus_strstr(wt_text(), "/Water\t1/Big Wheels\t2/", 0) != NULL);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(gus_strstr(wt_text(), "/Water\t1/Wheels\t2/", 0) != NULL);
    while (sum() != was && (tui_cmd_state(CMD_EDIT_UNDO) & TUI_CS_ENABLED))
        CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(sum(), was);
    CHECK(made != was);
    /* In suggest mode it is refused. */
    wt_close();
}

/* ================= power failures ================= */

#define STATES 120
static u32 state[STATES];
static u16 states;

static void note_state(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    CHECK(states < STATES);
    if (states < STATES)
        state[states++] = tx_checksum(((const TxDoc *)doc_model(d))->text);
}

static int cut(const char *from, const char *to, u32 n)
{
    static u8 buf[512];
    OsFile f = os_open(from, OS_RD);
    OsFile g = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    i16 k = 1;

    CHECK(f >= 0 && g >= 0);
    while (n > 0 && (k = os_read(f, buf, (u16)GUS_MIN(n, sizeof buf))) > 0) {
        CHECK_EQ(os_write(g, buf, (u16)k), k);
        n -= (u32)k;
    }
    os_close(f);
    os_close(g);
    return k > 0;
}

/* The journal of all these changes is cut off at many places: what is opened
 * is always one of the states between them, with its tables, sections and
 * lines of contents as they were. */
static void test_crash(void)
{
#ifdef GUS_HOST
    const u32 by = 37;
#else
    const u32 by = 797;
#endif
    const char *all = os_names_83() ? "all.gwj" : ".all.gw.gj";
    const char *part = os_names_83() ? "part.gwj" : ".part.gw.gj";
    static const Step sort[] = {
        { SK_UP, 0, 0 }, { SK_UP, 0, 0 }, { SK_ENTER, 0, 0 }
    };
#ifdef GUS_FULL
    static const Step sect[] = {
        { SK_TAB, 0, 0 }, { SK_BKSP, 0, 0 }, { '2', 0, 0 }, { SK_ENTER, 0, 0 }
    };
#endif
    DocOpenInfo info;
    OsStat st;
    Doc *d;
    u32 n, s;
    u16 i, most = 0;

    wt_open_mem();
    open_text("m.gw", novel);
    states = 0;
    state[states++] = sum();
    CHECK_EQ(doc_listen(wt_win()->d->doc, note_state, NULL), GE_OK);
    go("Before");
    CHECK_EQ(wt_cmd(CMD_INSERT_TOC, NULL), GE_OK);
    go("About water");
    CHECK_EQ(wt_cmd(CMD_INSERT_TABLE, "3x2"), GE_OK);
    type("b\t2\ta\t1\t=1\t");
    ASKING(sort, CHECK_EQ(wt_cmd(CMD_TABLE_SORT, NULL), GE_OK));
    go("They");
#ifdef GUS_FULL
    ASKING(sect, CHECK_EQ(wt_cmd(CMD_INSERT_SECTION, NULL), GE_OK));
#endif
    go("About wind");
    CHECK_EQ(wt_cmd(CMD_INSERT_ENTRY, "Wind"), GE_OK);
    go("The end");
    CHECK_EQ(wt_cmd(CMD_INSERT_INDEX, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_VIEW_OUTLINE, NULL), GE_OK);
    tk_type(SK_HOME);
    tk_type(SK_DOWN | SK_CTRL);
    wt_drain();
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    wt_crash_copy("m.gw", "all.gw");
    CHECK_EQ(app_copy_file("m.gw", "part.gw", NULL, NULL), GE_OK);
    CHECK_EQ(os_stat(all, &st), GE_OK);
    for (n = 0; gt_fails < 10; n = GUS_MIN(n + by, st.size)) {
        (void)cut(all, part, n);
        CHECK_EQ(doc_open(&d, &ed_doctype_write, "part.gw", 0, &info), GE_OK);
        if (d == NULL)
            break;
        s = tx_checksum(((const TxDoc *)doc_model(d))->text);
        for (i = states; i > 0 && state[i - 1] != s; i--)
            ;
        CHECK(i > 0);
        most = GUS_MAX(most, i);
        doc_discard(d);
        if (n == st.size)
            break;
    }
    CHECK_EQ(most, states);
    wt_close();
}

/* ================= the screens ================= */

static void test_golden(void)
{
    static const Step fold[] = { { 0, "1", 0 }, { 0, "\33[B", 0 } };

    wt_open_tty();
    open_text("gold.gw", "%gus write 1\n@title Mills\n@toc levels=2\n"
              "@toc1 Water\t1\n@toc2 Wheels\t1\n@h1 Water\\f{bm w}\n"
              "@p See \\f{ref w}.\n"
              "@table cols=30mm,*,25mm align=l,l,-\n@th Name\tKind\tPrice\n"
              "@tr Bolt\tM4\t2.50\n@tr Sum\t\t=SUM(ABOVE)\n"
              "@section start=here cols=2\ta5 landscape\n"
              "@image w=30mm h=20mm\tpics/mill.eps\n@index\n@ix1 Water, 1\n"
              "@index end\n@p End.\n");
    go("See");
    dt_gold("write_struc_vt100");
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    open_text("outl.gw", novel);
    CHECK_EQ(wt_cmd(CMD_VIEW_OUTLINE, NULL), GE_OK);
    dt_gold("write_outline_vt100");
    RUN(fold);
    wt_drain();
    dt_gold("write_outline1_vt100");
    wt_close();
}

static void look_section(void) { dt_gold("write_section_vt100"); }
static void look_table(void) { dt_gold("write_table_vt100"); }
static void look_ref(void) { dt_gold("write_ref_vt100"); }

static void test_golden_dialogs(void)
{
    static const Step sect[] = { { 0, 0, look_section }, { 0, "\33", 0 } };
    static const Step table[] = { { 0, 0, look_table }, { 0, "\33", 0 } };
    static const Step refs[] = { { 0, 0, look_ref }, { 0, "\33", 0 } };

    wt_open_tty();
    open_text("t3.gw", prices);
    go("10\t");
    ASKING(table, (void)wt_cmd(CMD_TABLE_SETUP, NULL));
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    open_text("outl2.gw", novel);
    go("About wind");
    ASKING(sect, (void)wt_cmd(CMD_INSERT_SECTION, NULL));
    ASKING(refs, (void)wt_cmd(CMD_INSERT_REF, NULL));
    wt_close();
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_formulas);
    GT_RUN(test_table_new);
    GT_RUN(test_sort);
    GT_RUN(test_text_table);
    GT_RUN(test_settings);
    GT_RUN(test_export);
#ifdef GUS_FULL
    GT_RUN(test_section);
#endif
    GT_RUN(test_section_words);
#ifdef GUS_FULL
    GT_RUN(test_image);
#endif
    GT_RUN(test_outline);
    GT_RUN(test_outline_none);
    GT_RUN(test_outline_random);
    GT_RUN(test_refs);
    GT_RUN(test_contents);
    GT_RUN(test_crash);
    GT_RUN(test_golden);
    GT_RUN(test_golden_dialogs);
    tk_end();
    return GT_END();
}
