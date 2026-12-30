/* t_wr_book.c -- books of chapter files (WR-31). */
#include "gtest.h"
#include "t_wr.h"

static int batch(const char *args)
{
    static char line[200], first[] = "write";
    char *argv[14], *p = line;
    int n = 1;

    argv[0] = first;
    gus_strlcpy(line, args, sizeof line);
    while (*p) {
        argv[n++] = p;
        while (*p && *p != ' ')
            p++;
        if (*p)
            *p++ = 0;
    }
    argv[n] = NULL;
    return wr_batch(n, argv);
}

static void make_files(void)
{
    (void)os_mkdir("parts");
    wt_write("book.gw", "%gus write 1\n%title The Book\n"
             "%footer |Page &p of &P|\n@title The Book\n"
             "@chapter one.gw\n@chapter parts/two.gw\n@p The end.\n");
    wt_write("one.gw", "%gus write 1\n%title First\n@h1 One\n"
             "@special Its own style.\n@p Text\\fn{A note.} of one.\n");
    wt_write("parts/two.gw", "%gus write 1\n%title Second\n%rev 7\n"
             "@h1 Two\n@chapter never.gw\n@p Text of two.\n");
}

static void test_batch(void)
{
    static const char whole[] =
        "@title The Book\n@h1:pb One\n@special Its own style.\n"
        "@p Text\\fn{A note.} of one.\n@h1:pb Two\n@p Text of two.\n"
        "@p The end.\n";
    TxDoc *tx, *all;
    char bad[40];

    make_files();
    CHECK_EQ(wr_read_file(&tx, "book.gw", WF_GW, 0), GE_OK);
    CHECK(wr_is_book(tx));
    CHECK_EQ(wr_book_build(&all, tx, "book.gw", TXV_SHOWN, bad, sizeof bad),
             GE_OK);
    CHECK(!wr_is_book(all));
    CHECK_EQ(wr_write_file(all, "whole.gw", WF_GW, 0), GE_OK);
    CHECK(gus_strstr(wt_read("whole.gw"), whole, 0) != NULL);
    CHECK(gus_strstr(wt_read("whole.gw"), "%title The Book\n", 0) != NULL);
    tx_doc_free(all);

    /* A chapter that is not there. */
    CHECK_EQ(os_remove("one.gw"), GE_OK);
    CHECK_EQ(wr_book_build(&all, tx, "book.gw", TXV_SHOWN, bad, sizeof bad),
             GE_NOTFOUND);
    CHECK_STR(bad, "one.gw");
    CHECK_EQ(batch("-o x.txt book.gw"), 1);
    CHECK(!wt_exists("x.txt"));
    tx_doc_free(tx);

    make_files();
    CHECK_EQ(batch("-o book.txt book.gw"), 0);
    CHECK(gus_strstr(wt_read("book.txt"), "Text of two.", 0) != NULL);
    CHECK(gus_strstr(wt_read("book.txt"), "two.gw", 0) == NULL);
    /* Page numbers go on: a line printer's pages end with a form feed. */
    CHECK_EQ(batch("--export text -o book.prn book.gw"), 0);
    CHECK(gus_strstr(wt_read("book.prn"), "Page 1 of 3", 0) != NULL);
    CHECK(gus_strstr(wt_read("book.prn"), "Page 2 of 3", 0) != NULL);
    /* As .gw it stays a book. */
    CHECK_EQ(batch("--export gw -o same.gw book.gw"), 0);
    CHECK(gus_strstr(wt_read("same.gw"), "@chapter one.gw\n", 0) != NULL);
    CHECK_EQ(mem_used(), 0);
}

/* Contents and index in the book are those of all chapters. */
static void test_contents(void)
{
    TxDoc *tx, *all;
    char bad[40];
    const char *s;

    wt_write("whole.gw", "%gus write 1\n%title B\n@toc levels=1\n"
             "@chapter c1.gw\n@chapter c2.gw\n@index\n@index end\n@p End.\n");
    wt_write("c1.gw", "%gus write 1\n@h1 Alpha\n@p A \\f{xe Mill}text.\n");
    wt_write("c2.gw", "%gus write 1\n@h1 Beta\n@p B \\f{xe River}text.\n");
    CHECK_EQ(wr_read_file(&tx, "whole.gw", WF_GW, 0), GE_OK);
    CHECK_EQ(wr_book_build(&all, tx, "whole.gw", TXV_SHOWN, bad, sizeof bad),
             GE_OK);
    CHECK_EQ(wr_write_file(all, "all.gw", WF_GW, 0), GE_OK);
    s = wt_read("all.gw");
    CHECK(gus_strstr(s, "@toc1 Alpha\t2\n@toc1 Beta\t3\n", 0) != NULL);
    CHECK(gus_strstr(s, "Mill", 0) != NULL && gus_strstr(s, "River", 0));
    tx_doc_free(all);
    tx_doc_free(tx);
    CHECK_EQ(mem_used(), 0);
}

static void gold_book(void)
{
    dt_gold("write_book_vt100");
}

static void see_swapped(void)
{
    CHECK(dt_sees("1  parts/two.gw") && dt_sees("2  one.gw"));
}

static void see_one(void)
{
    CHECK(dt_sees("1  one.gw") && dt_sees("2  parts/two.gw"));
}

static void test_ui(void)
{
    static const Step list[] = {
        { 0, 0, gold_book }, { 0, "\033d", 0 }, { 0, 0, see_swapped },
        { 0, "\033u", 0 }, { 0, "\033r", 0 }, { 0, "\033", 0 }
    };
    static const Step open[] = {
        { 0, 0, see_one }, { 0, "\r", 0 }
    };
    static const Step add[] = {
        { 0, "\033a", 0 }, { 0, "parts/two.gw\r", 0 },
        { 0, "\033", 0 }
    };
    static const Step gone[] = { { 0, "\r", 0 } };
    WrDoc *d;

    make_files();
    wt_open_tty();
    CHECK_EQ(app_open("book.gw"), GE_OK);
    wt_pause();
    d = wt_win()->d;
    ASKING(list, tui_cmd(CMD_DOC_BOOK, NULL));
    /* Up gave back the order; Remove took out the chapter with the bar. */
    CHECK_STR(wt_text(), "The Book/parts/two.gw/The end.");
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), "The Book/one.gw/parts/two.gw/The end.");
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), "The Book/parts/two.gw/one.gw/The end.");
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), "The Book/one.gw/parts/two.gw/The end.");
    CHECK(!doc_modified(d->doc));
    ASKING(add, tui_cmd(CMD_DOC_BOOK, NULL));
    CHECK_STR(wt_text(),
              "The Book/one.gw/parts/two.gw/parts/two.gw/The end.");
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);

    /* The whole, with a chapter as it is in its window. */
    ASKING(open, tui_cmd(CMD_DOC_BOOK, NULL));
    CHECK_STR(os_path_base(doc_path(wt_win()->d->doc)), "one.gw");
    CHECK_EQ(ed_replace_selection(wt_win()->v, (const u8 *)"New ", 4,
                                  ED_ATTR_KEEP), GE_OK);
    CHECK_EQ(app_open("book.gw"), GE_OK);
    CHECK_EQ(wt_cmd(CMD_DOC_WHOLEBOOK, NULL), GE_OK);
    CHECK_STR(wt_text(), "The Book/New One/Its own style./TextA note. of "
              "one./Two/Text of two./The end.");
    CHECK(wt_win()->d != d && wt_win()->d->number > 0);

    /* Printing says which chapter is missing. */
    CHECK_EQ(os_remove("parts/two.gw"), GE_OK);
    CHECK_EQ(app_open("book.gw"), GE_OK);
    ASKING(gone, CHECK_EQ(wr_export(wt_win(), "x.ps"), GE_CANCEL));
    CHECK(!wt_exists("x.ps"));
    for (d = wr_docs; d != NULL; d = d->next) {
        d->asked = d->drop = 1;
        d->asked_rev = doc_revision(d->doc);
    }
    wt_close();
    CHECK_EQ(mem_used(), 0);
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_batch);
    GT_RUN(test_contents);
    GT_RUN(test_ui);
    tk_end();
    return GT_END();
}
