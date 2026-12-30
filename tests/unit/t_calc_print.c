/* t_calc_print.c -- pages of a sheet through a recording driver, and Calc on
 * the command line. */
#include "gus.h"
#include "gtest.h"
#include "t_cw.h"
#include "t_noted.h"

static char name[] = "calc";

/* Runs a command line without the module's name; words are separated by one
 * blank. */
static int batch(const char *line)
{
    static char buf[200];
    char *argv[16], *p = buf;
    int argc = 1;

    argv[0] = name;
    gus_strlcpy(buf, line, sizeof buf);
    while (*p) {
        argv[argc++] = p;
        while (*p && *p != ' ')
            p++;
        if (*p)
            *p++ = 0;
    }
    argv[argc] = NULL;
    return calc_module.batch(argc, argv);
}

/* ---- the recording driver ---- */

static struct {
    u16 pages, texts, rules;
    u16 titles;                 /* texts with "Title" */
    u16 page_of;                /* where the wanted text is, */
    u16 count_of;               /* and how often */
    PrLen left, right;          /* smallest and largest x */
    char want[20];
} rec;

static int r_doc(PrOut *o)
{
    (void)o;
    return GE_OK;
}

static int r_page(PrOut *o, u16 number)
{
    (void)o;
    rec.pages = number;
    return GE_OK;
}

static int r_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                  const u8 *s, u16 n)
{
    char buf[CA_VCOLS + 171];

    (void)size;
    n = GUS_MIN(n, (u16)(sizeof buf - 1));
    memcpy(buf, s, n);
    buf[n] = 0;
    rec.texts++;
    if (gus_strstr(buf, "Title", 0) != NULL)
        rec.titles++;
    if (rec.want[0] && gus_strstr(buf, rec.want, 0) != NULL) {
        rec.page_of = rec.pages;
        rec.count_of++;
    }
    CHECK(x >= o->page->left && y > 0);
    if (font == PR_COURIER)
        CHECK(x + (PrLen)n * 6000L <= o->page->width - o->page->right);
    return GE_OK;
}

static int r_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1, PrLen w)
{
    (void)y0;
    (void)y1;
    (void)w;
    rec.rules++;
    CHECK(x0 >= o->page->left && x1 <= o->page->width - o->page->right);
    return GE_OK;
}

static int r_end(PrOut *o)
{
    (void)o;
    return GE_OK;
}

static int r_end_doc(PrOut *o, u16 pages)
{
    (void)o;
    CHECK_EQ(pages, rec.pages);
    return GE_OK;
}

static const PrDriver rec_drv = {
    "rec", 0, r_doc, r_page, r_text, r_rule, r_end, r_end_doc, NULL
};

/* Prints and counts; returns the pages. */
static int pages_of(CaBook *b, const char *range, const char *want)
{
    static CaPages p;
    FmRange r;
    u16 n = 0;

    memset(&rec, 0, sizeof rec);
    gus_strlcpy(rec.want, want, sizeof rec.want);
    if (range != NULL)
        CHECK_EQ(ca_range_parse(b, range, 0, &r), GE_OK);
    CHECK_EQ(ca_pages_begin(&p, b, 0, range != NULL ? &r : NULL,
                            "2026-01-02", 0), GE_OK);
    CHECK_EQ(pr_print(&p.src, &p.page, &rec_drv, NULL, NULL,
                      ca_pages_flags(&p), &n), GE_OK);
    ca_pages_end(&p);
    CHECK_EQ(n, rec.pages);
    return n;
}

static void prop(CaWin *w, const char *key, const char *value)
{
    CaEdit e;

    ca_begin(&e, w->d->doc);
    ca_set_prop(&e, 0, key, value);
    CHECK_EQ(ca_end(&e), GE_OK);
}

static void test_pages(void)
{
    static const Step no[] = { { 'n', 0, 0 } };
    char buf[20];
    CaWin *w;
    CaEdit e;
    FmCell at;
    FmRange r;
    u16 i;
    int plain;

    cw_open_mem();
    CHECK_EQ(app_new("calc"), GE_OK);
    w = cw_win();
    CHECK_EQ(pages_of(w->d->b, NULL, ""), 1);           /* an empty sheet */
    ca_begin(&e, w->d->doc);
    at.sheet = 0;
    for (i = 0; i < 150; i++) {
        at.row = i;
        at.col = 0;
        gus_fmt(buf, sizeof buf, "%s%u", i ? "row" : "Title", (unsigned)i);
        CHECK_EQ(ca_type(&e, &at, buf, NULL), GE_OK);
        at.col = 9;                             /* on another strip */
        gus_fmt(buf, sizeof buf, "%u", 1000U + i);
        CHECK_EQ(ca_type(&e, &at, buf, NULL), GE_OK);
    }
    CHECK_EQ(ca_end(&e), GE_OK);
    prop(w, "page", "a4 margins=20mm");
    /* 257 mm hold 60 lines: three pages for each of two strips */
    plain = pages_of(w->d->b, NULL, "1149");
    CHECK_EQ(plain, 6);
    CHECK_EQ(rec.page_of, 6);
    CHECK_EQ(rec.titles, 1);
    CHECK_EQ(rec.rules, 0);
    /* without title rows none is printed twice */
    (void)pages_of(w->d->b, NULL, "1001");
    CHECK_EQ(rec.count_of, 1);
    (void)pages_of(w->d->b, NULL, "row149");
    CHECK_EQ(rec.page_of, 3);
    CHECK_EQ(rec.count_of, 1);
    /* title rows on each page of the first strip */
    prop(w, "titles", "A1:A1");
    CHECK_EQ(pages_of(w->d->b, NULL, "1000"), 6);
    CHECK_EQ(rec.titles, 3);
    CHECK_EQ(rec.count_of, 3);
    /* lines and names of rows and columns */
    prop(w, "lines", "grid heads");
    CHECK(pages_of(w->d->b, NULL, "1149") >= 6);
    CHECK_EQ(rec.page_of, rec.pages);
    CHECK_EQ(rec.count_of, 1);
    CHECK(rec.rules > 150);
    prop(w, "lines", NULL);
    /* landscape, a range, the print area */
    prop(w, "page", "a4 landscape margins=20mm");
    CHECK_EQ(pages_of(w->d->b, NULL, "1149"), 4);
    CHECK_EQ(pages_of(w->d->b, "A1:C30", "row30"), 1);
    CHECK_EQ(rec.count_of, 0);
    prop(w, "print", "A100:B150");
    (void)pages_of(w->d->b, NULL, "row99");
    CHECK_EQ(rec.count_of, 1);
    (void)pages_of(w->d->b, NULL, "row98");
    CHECK_EQ(rec.count_of, 0);
    prop(w, "header", "Left||page &p of &P");
    CHECK_EQ(pages_of(w->d->b, NULL, "of 2"), 2);
    CHECK_EQ(rec.count_of, 2);
    /* the print area by command: the selection, then all again */
    ca_range_set(&r, 0, 0, 0, 4, 1);
    ca_select(w, &r);
    CHECK_EQ(cw_cmd(CMD_CALC_PRINTAREA, NULL), GE_OK);
    CHECK_EQ(pages_of(w->d->b, NULL, "row"), 1);
    CHECK_EQ(rec.count_of, 4);
    ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    cw_close();
}

/* ---- without a screen ---- */

static const char table[] =
    "Item,Count,Price\nBolt,10,0.25\n\"Nut, small\",20,0.1\n"
    "\"=HYPER\",-5,1e3\n\"a \"\"b\"\"\",,2026-02-03\n";

static void test_batch(void)
{
    cw_write("t.csv", table);
    CHECK_EQ(batch("--import csv --export gc -o t.gc t.csv"), 0);
    CHECK(gus_strstr(cw_read("t.gc"), "%gus calc 1\n", 0) != NULL);
    CHECK(gus_strstr(cw_read("t.gc"), "\"Nut, small", 0) != NULL);
    CHECK_EQ(batch("--export csv -o u.csv t.gc"), 0);
    CHECK_STR(cw_read("u.csv"),
              "Item,Count,Price\nBolt,10,0.25\n\"Nut, small\",20,0.1\n"
              "\"=HYPER\",-5,1000\n\"a \"\"b\"\"\",,2026-02-03\n");
    CHECK_EQ(batch("-o u.tsv --range A2:B3 t.gc"), 0);
    CHECK_STR(cw_read("u.tsv"), "Bolt\t10\nNut, small\t20\n");
    CHECK_EQ(batch("--export text --date 2026-01-02 -o u.prn t.gc"), 0);
    CHECK(gus_strstr(cw_read("u.prn"), "Nut, small", 0) != NULL);
    CHECK_EQ(batch("--export pdf --date 2026-01-02 -o u.pdf t.gc"), 0);
    CHECK(memcmp(cw_read("u.pdf"), "%PDF-1.4", 8) == 0);
    CHECK_EQ(batch("--export ps --date 2026-01-02 -o u.ps t.gc"), 0);
    CHECK(memcmp(cw_read("u.ps"), "%!PS", 4) == 0);
    /* formulas are calculated on the way */
    cw_write("f.gc", "%gus calc 1\n%sheet 0 One\nA1\t4\nA2\t=A1*A1+1\n"
                     "%sheet 1 Two\nB2\t=One!A2/2\n");
    CHECK_EQ(batch("--export csv -o f.csv f.gc"), 0);
    CHECK_STR(cw_read("f.csv"), "4\n17\n");
    CHECK_EQ(batch("--export csv --sheet Two -o f.csv f.gc"), 0);
    CHECK_STR(cw_read("f.csv"), ",\n,8.5\n");
    CHECK_EQ(batch("--export csv --range Two!B2 -o f.csv f.gc"), 0);
    CHECK_STR(cw_read("f.csv"), "8.5\n");
    /* what is refused */
    CHECK_EQ(batch("--export"), 1);
    CHECK_EQ(batch("--export doc t.gc"), 1);
    CHECK_EQ(batch("--import pdf --export csv t.gc"), 1);
    CHECK_EQ(batch("--frobnicate t.gc"), 1);
    CHECK_EQ(batch("t.gc"), 1);
    CHECK_EQ(batch("--export csv t.gc f.gc"), 1);
    CHECK_EQ(batch("--export csv --sheet Three -o x.csv t.gc"), 1);
    CHECK_EQ(batch("--export csv --range ZZZ9 -o x.csv t.gc"), 1);
    CHECK_EQ(batch("--print --export csv t.gc"), 1);
    CHECK_EQ(batch("--export csv -o x.csv none.gc"), 1);
    CHECK_STR(cw_read("x.csv"), "(no file)");
    CHECK_EQ(batch("--export ps -o nodir/x.ps t.gc"), 1);
    CHECK_EQ(batch("--help"), 0);
}

/* Rows that are hidden, formats by condition, notes. */
static void test_hidden(void)
{
    void *model = NULL;
    IoRd r;
    static const char text[] = "%gus calc 1\n%sheet 0 One\n"
        "%filter A1:B5\n%hide0 3-4\n%lines notes\n"
        "%cond1 range=B2:B5 op=ge a=4 style=underline color=red\n"
        "%note1 range=B2 by=eva on=\"2026-05-01 14:30\" text=\"Why so few?\"\n"
        "%note2 range=D9 by=eva text=\"far away\"\n"
        "A1\t\"What\nB1\t\"Much\nA2\t\"aa\nB2\t1\nA3\t\"bb\nB3\t2\n"
        "A4\t\"cc\nB4\t3\nA5\t\"dd\nB5\t4\nB6\t=SUBTOTAL(9,B2:B5)\n";
    CaBook *b;

    cw_write("h.gc", text);
    CHECK_EQ(batch("--export csv -o h.csv h.gc"), 0);
    CHECK_STR(cw_read("h.csv"), "What,Much\naa,1\ndd,4\n,5\n");
    CHECK_EQ(batch("--export csv --all-rows -o h.csv h.gc"), 0);
    CHECK_STR(cw_read("h.csv"),
              "What,Much\naa,1\nbb,2\ncc,3\ndd,4\n,5\n");
    CHECK_EQ(batch("--export csv --range A1:B4 -o h.csv h.gc"), 0);
    CHECK_STR(cw_read("h.csv"), "What,Much\naa,1\n");
    CHECK_EQ(batch("--export text --date 2026-01-02 -o h.prn h.gc"), 0);
    CHECK(gus_strstr(cw_read("h.prn"), "aa", 0) != NULL);
    CHECK(gus_strstr(cw_read("h.prn"), "bb", 0) == NULL);
    CHECK(gus_strstr(cw_read("h.prn"), "B2  eva  2026-05-01 14:30: Why so",
                     0) != NULL);
    CHECK(gus_strstr(cw_read("h.prn"), "far away", 0) == NULL);
    io_rd_mem(&r, (const u8 *)text, (u16)(sizeof text - 1));
    CHECK_EQ(ca_gc_load(&model, &r), GE_OK);
    b = model;
    while (ca_calc_slice(b, 0, 0))
        ;
    CHECK_EQ(pages_of(b, NULL, "dd"), 1);
    CHECK_EQ(rec.count_of, 1);
    (void)pages_of(b, NULL, "cc");
    CHECK_EQ(rec.count_of, 0);
    (void)pages_of(b, "A3:B4", "bb");   /* all of it is hidden */
    (void)pages_of(b, NULL, "Why so few?");
    CHECK_EQ(rec.count_of, 1);
    ca_book_free(b);
    os_remove("h.gc");
    os_remove("h.csv");
    os_remove("h.prn");
}

/* Commands with files: export and print. */
static void test_export(void)
{
    TuiArg a;

    cw_open_mem();
    CHECK_EQ(ca_open("f.gc"), GE_OK);
    cw_drain();
    CHECK_EQ(cw_cmd(CMD_FILE_EXPORT, "g.csv"), GE_OK);
    CHECK_STR(cw_read("g.csv"), "4\n17\n");
    memset(&a, 0, sizeof a);
    a.str = "g.txt";
    CHECK_EQ(tui_cmd(CMD_FILE_EXPORT, &a), GE_OK);
    /* The user goes on; what is printed is what there was. */
    CHECK_EQ(app_printing(), 1);
    cw_go("A1");
    cw_type("999\n");
    CHECK(strstr(cw_read("g.txt"), "17") != NULL);
    CHECK(strstr(cw_read("g.txt"), "999") == NULL);
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(cw_cmd(CMD_FILE_EXPORT, "g.pdf"), GE_OK);
    CHECK(memcmp(cw_read("g.pdf"), "%PDF-1.4", 8) == 0);
    CHECK(noted("Saved g.csv"));
    CHECK(noted("Exported g.pdf"));
    cw_cmd(CMD_WINDOW_CLOSE, NULL);
    cw_close();
}

int main(int argc, char **argv)
{
    static const char *const made[] = {
        "t.csv", "t.gc", "u.csv", "u.tsv", "u.prn", "u.pdf", "u.ps", "f.gc",
        "f.csv", "g.csv", "g.pdf", "g.txt"
    };
    u16 i;

    cw_main(argc, argv);
    GT_RUN(test_pages);
    GT_RUN(test_batch);
    GT_RUN(test_hidden);
    GT_RUN(test_export);
    for (i = 0; i < GUS_COUNT(made); i++)
        os_remove(made[i]);
    tk_end();
    return GT_END();
}
