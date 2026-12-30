/* t_gsssrc.c -- a document on its way to the print core: paragraphs, lists,
 * tables and runs as the source gives them, page setup, and what reaches a
 * driver in the end. */
#include "gtest.h"
#include "gusstyle.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"

#define HEAD "%gus write 1\n"

static GssSheet *sheet;
static char dump[3000];

static TxDoc *load(const char *body)
{
    static char file[4000];
    TxDoc *d = NULL;
    IoRd r;

    CHECK(gus_fmt(file, sizeof file, "%s%s", HEAD, body) < sizeof file);
    io_rd_mem(&r, (const u8 *)file, (u16)strlen(file));
    CHECK_EQ(tx_gw_load(&d, &r), GE_OK);
    if (d == NULL)
        os_exit(1);
    return d;
}

/* ---- what the source gives ---- */

static char *show_para(char *q, const PrPara *p)
{
    static const char *const align[] = { "", " center", " right", " justify" };

    if (p->kind == PR_PARA_ROW)
        q += gus_fmt(q, 30, "%s%d", p->header_row ? "head" : "row",
                     (int)p->ncols);
    else if (p->marker[0] == '\x95')
        q += gus_fmt(q, 30, "*");
    else
        q += gus_fmt(q, 30, "%s", p->marker);
    q += gus_fmt(q, 40, "%s%s%s:", align[p->align],
                 p->keep_next ? " keep" : "", p->break_before ? " break" : "");
    return q;
}

/* Puts the whole document into dump: per paragraph a line with its kind and
 * its runs, "<hex>" before a run with flags, "~" for a tab. */
static const char *show(PrSource *src)
{
    PrPara p;
    PrRun r;
    char *q = dump, *stop = dump + sizeof dump - 600;
    u16 i;
    int rc;

    CHECK_EQ(src->rewind(src->ctx), GE_OK);
    while ((rc = src->next_para(src->ctx, &p)) == GE_OK && q < stop) {
        q = show_para(q, &p);
        while ((rc = src->next_run(src->ctx, &r)) == GE_OK && q < stop) {
            CHECK(r.len > 0 && r.len <= 512);
            q += gus_fmt(q, 10, r.flags != 0 ? "<%x>" : "<>",
                         (unsigned)r.flags);
            for (i = 0; i < r.len; i++) {
                CHECK(r.text[i] != '\n');
                *q++ = (char)(r.text[i] == '\t' ? '~' : r.text[i]);
            }
        }
        CHECK_EQ(rc, GE_EOF);
        *q++ = '\n';
    }
    CHECK_EQ(rc, GE_EOF);
    CHECK_EQ(mem_locks(), 0);
    *q = '\0';
    return dump;
}

static void check_doc(TxDoc *d, const char *want)
{
    GssSource *g;
    PrSource src;

    CHECK_EQ(gss_source_new(&g, d, sheet, &src), GE_OK);
    CHECK_STR(show(&src), want);
    CHECK_STR(show(&src), want);        /* the second pass is the same */
    gss_source_free(g);
}

static void body(const char *in, const char *want)
{
    TxDoc *d = load(in);

    check_doc(d, want);
    tx_doc_free(d);
}

/* Appends a paragraph: text with one attribute and the mark's. */
static void put(TxDoc *d, const char *text, u16 attr, u16 pattr)
{
    u32 pos = tx_len(d->text) - 1;
    u16 n = (u16)strlen(text);

    CHECK_EQ(tx_insert(d->text, pos, (const u8 *)"\n", 1, pattr), GE_OK);
    if (n > 0)
        CHECK_EQ(tx_insert(d->text, pos, (const u8 *)text, n, attr), GE_OK);
}

static void test_store(void)
{
    TxDoc *d;
    u32 last;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    check_doc(d, ":\n");                /* an empty document is one line */
    put(d, "Title", 0, TXS_TITLE);
    put(d, "Bold", TXA_BOLD, TXS_P);
    put(d, "", 0, TXS_P);
    put(d, "one", 0, TXS_OL);
    put(d, "two", TXA_NOTE | TXA_ITALIC, TXS_OL);
    put(d, "a\tb", 0, TXS_TH);
    put(d, "right", 0, TXS_P | TXP_ALIGN_RIGHT | TXP_BREAK | TXP_KEEP);
    last = tx_len(d->text) - 1;
    CHECK_EQ(tx_set_pattr(d->text, last, 1, TXP_STYLE, TXS_LI), GE_OK);
    check_doc(d, " center:<>Title\n:<1>Bold\n:\n1.:<>one\n2.:<82>two\n"
              "head2:<>a~b\n right keep break:<>right\n*:\n");
    tx_doc_free(d);
}

static void test_flags(void)
{
    body("@p a\\b{b}\\i{i}\\u{u}\\sup{s}\\sub{t}\\m{m}\\s{k}\\fn{n}\\f{page}\n",
         ":<>a<1>b<2>i<8>u<20>s<40>t<4>m<10>k<80>n<100>page\n");
    body("@p \\b{x\\i{y\\m{z}}}\\fn{no\\i{te}}\n",
         ":<1>x<3>y<7>z<80>no<82>te\n");
    /* Suggestions: deleted text is gone, new text underlined. */
    body("@p old\\del{gone}\\ins{new}\\b{\\del{gone}}\\ins{\\b{er}}!\n"
         "@p \\del{all of it}\n@p x\\del{\\fn{note}}\n",
         ":<>old<8>new<9>er<>!\n:\n:<>x\n");
    /* Unknown marks print as they are written. */
    body("@p a\\zap{b}c\n@table link=x\n", ":<>a<>\\zap{b}<>c\n:<>link=x\n");
}

static void test_paras(void)
{
    body("@h1 H\n@p:c C\n@p:r R\n@title:l T\n@p:pb B\n@p:kn K\n@quote\n"
         "@caption:pb,r X\n",
         " keep:<>H\n center:<>C\n right:<>R\n:<>T\n break:<>B\n keep:<>K\n:"
         "\n right break:<>X\n");
}

static void test_lists(void)
{
    /* Numbers go on over consecutive items; other paragraphs end them. */
    body("@ol a\n@ol b\n@p x\n@ol c\n@h1 y\n@ol d\n@ol\n",
         "1.:<>a\n2.:<>b\n:<>x\n1.:<>c\n keep:<>y\n1.:<>d\n2.:\n");
    /* Deeper levels start again, the outer one goes on. */
    body("@ol a\n@ol2 b\n@ol2 c\n@ol3 d\n@ol3 e\n@ol2 f\n@ol3 g\n@ol h\n"
         "@ol2 i\n@ol3 j\n",
         "1.:<>a\na.:<>b\nb.:<>c\n1.:<>d\n2.:<>e\nc.:<>f\n1.:<>g\n2.:<>h\n"
         "a.:<>i\n1.:<>j\n");
    /* Bullets below a number do not disturb it, beside it they do. */
    body("@ol a\n@li2 b\n@li3 c\n@ol d\n@li e\n@ol f\n@li g\n@ol2 h\n@li i\n"
         "@ol2 j\n",
         "1.:<>a\n-:<>b\n*:<>c\n2.:<>d\n*:<>e\n1.:<>f\n*:<>g\na.:<>h\n*:<>i\n"
         "a.:<>j\n");
    /* A list can start below the first level. */
    body("@ol3 a\n@ol2 b\n@ol c\n@tr d\n@ol2 e\n",
         "1.:<>a\na.:<>b\n1.:<>c\nrow1:<>d\na.:<>e\n");
}

static void test_long_lists(void)
{
    static const struct { u16 n; const char *want; } at[] = {
        { 1, "a." }, { 26, "z." }, { 27, "aa." }, { 52, "az." },
        { 53, "ba." }, { 120, "dp." }
    };
    TxDoc *d;
    GssSource *g;
    PrSource src;
    PrPara p;
    u16 i, k = 0;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    for (i = 1; i <= 120; i++)
        put(d, "x", 0, TXS_OL2);
    CHECK_EQ(gss_source_new(&g, d, sheet, &src), GE_OK);
    for (i = 1; i <= 120; i++) {
        CHECK_EQ(src.next_para(src.ctx, &p), GE_OK);
        if (k < GUS_COUNT(at) && at[k].n == i)
            CHECK_STR(p.marker, at[k++].want);
    }
    CHECK_EQ(k, GUS_COUNT(at));
    gss_source_free(g);
    tx_doc_free(d);
}

static void test_tables(void)
{
    PrSource src;
    GssSource *g;
    PrPara p;
    TxDoc *d;

    /* All rows of a table have the columns of its longest; the next table
     * is counted for itself. */
    body("@th a\tb\n@tr 1\n@tr 1\t2\t3\n@p x\ty\n@tr 1\t2\n",
         "head3:<>a~b\nrow3:<>1\nrow3:<>1~2~3\n:<>x~y\nrow2:<>1~2\n");
    /* Tabs in footnotes and in deleted text are no column. */
    body("@tr a\\fn{n\tn}\\b{\tb}\\del{\tc}\n@tr\n@tr:r e\n",
         "row2:<>a<80>n~n<1>~b\nrow2:\nrow2 right:<>e\n");
    body("@tr a\tb\tc\td\te\tf\tg\th\ti\tj\tk\tl\tm\tn\n",
         "row12:<>a~b~c~d~e~f~g~h~i~j~k~l~m~n\n");

    d = load("@th a\tb\n@tr c\td\n");
    CHECK_EQ(gss_source_new(&g, d, sheet, &src), GE_OK);
    CHECK_EQ(src.next_para(src.ctx, &p), GE_OK);
    CHECK_EQ(p.kind, PR_PARA_ROW);
    CHECK_EQ(p.header_row, 1);
    CHECK_EQ(p.rules, 7);
    CHECK_EQ(p.font, PR_TIMES + PR_F_BOLD);
    CHECK_EQ(p.col_width[0], 0);
    CHECK_EQ(p.col_width[1], 0);
    CHECK_EQ(p.marker[0], 0);
    gss_source_free(g);
    tx_doc_free(d);
}

/* Styles of the document that a sheet defines. */
static void test_sheet(void)
{
    static const char gss[] =
        "%gus style 1\n@p size=10 lead=12 align=justify\n"
        "@step base=ol font=helv\n@sub2 marker=alpha left=30\n"
        "@cell base=tr\n@h1 break\n";
    TxDoc *d = load("@step a\n@sub2 b\n@sub2 c\n@step d\n@ol e\n@sub2 f\n"
                    "@cell x\ty\n@tr z\n@other o\n@h1 h\n@p:l l\n");
    GssSource *g;
    PrSource src;
    PrPara p;
    IoRd r;
    int i;

    io_rd_mem(&r, (const u8 *)gss, sizeof gss - 1);
    CHECK_EQ(gss_load(sheet, &r, NULL), GE_OK);
    check_doc(d, "1.:<>a\na. justify:<>b\nb. justify:<>c\n2.:<>d\n3.:<>e\n"
              "a. justify:<>f\nrow2:<>x~y\nrow2:<>z\n justify:<>o\n"
              " keep break:<>h\n:<>l\n");
    CHECK_EQ(gss_source_new(&g, d, sheet, &src), GE_OK);
    CHECK_EQ(src.next_para(src.ctx, &p), GE_OK);
    CHECK_EQ(p.font, PR_HELV);
    CHECK_EQ(p.size, PR_PT(11));
    CHECK_EQ(p.leading, PR_PT(13));
    CHECK_EQ(p.indent_left, PR_PT(18));
    CHECK_EQ(p.indent_first, PR_PT(-18));
    CHECK_EQ(p.space_after, PR_PT(2));
    CHECK_EQ(p.widow_ctl, 1);
    for (i = 0; i < 8; i++)
        CHECK_EQ(src.next_para(src.ctx, &p), GE_OK);
    CHECK_EQ(p.size, PR_PT(10));        /* @other prints as p */
    CHECK_EQ(p.leading, PR_PT(12));
    gss_source_free(g);
    tx_doc_free(d);
    io_rd_mem(&r, (const u8 *)gss, 13);
    CHECK_EQ(gss_load(sheet, &r, NULL), GE_OK);
}

/* Runs longer than the buffer and across the store's chunks. */
static void load_sheet(GssSheet *s, const char *text)
{
    IoRd r;

    io_rd_mem(&r, (const u8 *)text, (u16)strlen(text));
    CHECK_EQ(gss_load(s, &r, NULL), GE_OK);
}

/* Header and footer follow the body unless the sheet has styles for them. */
static void test_heads(void)
{
    GssSheet *s;
    PrPage p;

    CHECK_EQ(gss_new(&s), GE_OK);
    CHECK_EQ(pr_page_default(&p, "a4"), GE_OK);
    gss_page_fonts(&p, s);
    CHECK_EQ(p.header_font, PR_TIMES);
    CHECK_EQ(p.footer_font, PR_TIMES);
    CHECK_EQ(p.footer_size, PR_PT(10));
    load_sheet(s, "%gus style 1\n@p font=helv-italic size=12\n");
    gss_page_fonts(&p, s);
    CHECK_EQ(p.header_font, PR_HELV);
    CHECK_EQ(p.footer_font, PR_HELV);
    CHECK_EQ(p.footer_size, PR_PT(10));
    load_sheet(s, "%gus style 1\n@p font=helv\n"
               "@footer font=courier-bold size=8\n");
    gss_page_fonts(&p, s);
    CHECK_EQ(p.header_font, PR_HELV);
    CHECK_EQ(p.header_size, PR_PT(10));
    CHECK_EQ(p.footer_font, PR_COURIER + PR_F_BOLD);
    CHECK_EQ(p.footer_size, PR_PT(8));
    gss_free(s);
}

static void test_long_runs(void)
{
    static u8 part[1000];
    TxDoc *d;
    GssSource *g;
    PrSource src;
    PrPara p;
    PrRun r;
    u32 crc = 0, got = 0, total = 0;
    u16 i, k;
    int rc;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    for (k = 0; k < 6; k++) {
        for (i = 0; i < sizeof part; i++)
            part[i] = (u8)('a' + (i + k) % 25);
        crc = gus_crc32(crc, part, sizeof part);
        CHECK_EQ(tx_insert(d->text, tx_len(d->text) - 1, part, sizeof part,
                           k == 5 ? TXA_BOLD : 0), GE_OK);
    }
    CHECK_EQ(gss_source_new(&g, d, sheet, &src), GE_OK);
    CHECK_EQ(src.next_para(src.ctx, &p), GE_OK);
    while ((rc = src.next_run(src.ctx, &r)) == GE_OK) {
        CHECK(r.len <= 512);
        CHECK_EQ(r.flags, total >= 5000 ? PR_R_BOLD : 0);
        got = gus_crc32(got, r.text, r.len);
        total += r.len;
    }
    CHECK_EQ(rc, GE_EOF);
    CHECK_EQ(src.next_run(src.ctx, &r), GE_EOF);
    CHECK_EQ(total, 6000);
    CHECK(got == crc);
    CHECK_EQ(src.next_para(src.ctx, &p), GE_EOF);
    CHECK_EQ(src.next_para(src.ctx, &p), GE_EOF);
    /* A paragraph need not be read to its end. */
    CHECK_EQ(src.rewind(src.ctx), GE_OK);
    CHECK_EQ(src.next_para(src.ctx, &p), GE_OK);
    CHECK_EQ(src.next_run(src.ctx, &r), GE_OK);
    CHECK_EQ(src.next_para(src.ctx, &p), GE_EOF);
    gss_source_free(g);
    tx_doc_free(d);
}

/* ---- page setup ---- */

static void test_page(void)
{
    PrPage page, def;
    TxDoc *d = load("");

    pr_page_default(&def, "a4");
    memset(&page, 0x55, sizeof page);
    CHECK_EQ(gss_page_setup(d, &page, NULL), GE_OK);
    CHECK_EQ(page.width, def.width);
    CHECK_EQ(page.top, def.top);
    CHECK_STR(page.footer[1], "&p");
    CHECK_STR(page.header[0], "");
    CHECK_STR(page.title, "");
    CHECK_STR(page.date, "");
    tx_doc_free(d);

    d = load("%title Third-quarter report\n"
             "%page letter landscape margins=1in top=2in what\n"
             "%header &t|| &d \n%footer  left | Page &p of &P | a|b\n");
    CHECK_EQ(gss_page_setup(d, &page, "2026-12-29"), GE_OK);
    CHECK_EQ(page.width, PR_PT(792));
    CHECK_EQ(page.height, PR_PT(612));
    CHECK_EQ(page.landscape, 1);
    CHECK_EQ(page.left, PR_INCH(1));
    CHECK_EQ(page.top, PR_INCH(2));
    CHECK_STR(page.title, "Third-quarter report");
    CHECK_STR(page.header[0], "&t");
    CHECK_STR(page.header[1], "");
    CHECK_STR(page.header[2], "&d");
    CHECK_STR(page.footer[0], "left");
    CHECK_STR(page.footer[1], "Page &p of &P");
    CHECK_STR(page.footer[2], "a|b");
    CHECK_STR(page.date, "2026-12-29");
    tx_doc_free(d);

    /* An empty footer is no footer; long texts are cut. */
    d = load("%footer\n%header 0123456789012345678901234567890123456789"
             "0123456789|c\n");
    CHECK_EQ(gss_page_setup(d, &page, "a date of twenty chars"), GE_OK);
    CHECK_STR(page.footer[1], "");
    CHECK_EQ(strlen(page.header[0]), 47);
    CHECK_STR(page.header[1], "c");
    CHECK_STR(page.date, "a date of twent");
    tx_doc_free(d);
}

/* ---- to a driver ---- */

#define MAX_EV 300

typedef struct Ev {
    PrLen x, y, size;
    u8 page, font, rule;
    char text[14];              /* the start of it */
} Ev;

static Ev ev[MAX_EV];
static u16 nev, cur_page;

static int r_doc(PrOut *o)
{
    nev = 0;
    return GE_OK;
}

static int r_page(PrOut *o, u16 number)
{
    cur_page = number;
    return GE_OK;
}

static Ev *add_ev(PrLen x, PrLen y, PrLen size)
{
    Ev *e = &ev[nev < MAX_EV - 1 ? nev++ : nev];

    memset(e, 0, sizeof *e);
    e->x = x;
    e->y = y;
    e->size = size;
    e->page = (u8)cur_page;
    return e;
}

static int r_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                  const u8 *s, u16 n)
{
    Ev *e = add_ev(x, y, size);

    e->font = (u8)font;
    memcpy(e->text, s, GUS_MIN(n, sizeof e->text - 1));
    return GE_OK;
}

static int r_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1, PrLen w)
{
    add_ev(x0, y0, x1 - x0)->rule = 1;
    return GE_OK;
}

static int r_end_page(PrOut *o)
{
    return GE_OK;
}

static int r_end(PrOut *o, u16 pages)
{
    return GE_OK;
}

static const PrDriver rec_drv = {
    "rec", 0, r_doc, r_page, r_text, r_rule, r_end_page, r_end, NULL
};

/* The first text that starts with s. */
static const Ev *find(const char *s)
{
    static const Ev none;
    u16 i;

    for (i = 0; i < nev; i++)
        if (!ev[i].rule && strncmp(ev[i].text, s, strlen(s)) == 0)
            return &ev[i];
    printf("not found: %s\n", s);
    CHECK(0);
    return &none;
}

static u16 print_doc(TxDoc *d, int flags)
{
    GssSource *g;
    PrSource src;
    PrPage page;
    u16 pages = 0;

    CHECK_EQ(gss_page_setup(d, &page, "today"), GE_OK);
    CHECK_EQ(gss_source_new(&g, d, sheet, &src), GE_OK);
    CHECK_EQ(pr_print(&src, &page, &rec_drv, NULL, NULL, flags, &pages),
             GE_OK);
    gss_source_free(g);
    return pages;
}

static void test_layout(void)
{
    TxDoc *d = load(
        "%title The title\n%page a4 left=50pt right=50pt top=60pt\n"
        "%header &t\n%footer |&p/&P|\n"
        "@title Big\n@h1 Heading\n@p Body \\b{strong} \\m{mono}\n"
        "@li bullet\n@li2 dashed\n@ol first\n@ol second\n@ol2 letter\n"
        "@th Name\tSum\n@tr Ann\t12\n"
        "@p New\\del{Old}\\fn{Remark} text\n@h2:pb Next\n@code x = 1\n");
    const Ev *e;
    PrLen mid = 595276L / 2, y;
    u16 i, rules = 0;

    CHECK_EQ(print_doc(d, PR_JOB_TWO_PASS), 2);
    e = find("The title");
    CHECK_EQ(e->x, PR_PT(50));
    find("1/2");
    find("2/2");
    e = find("Big");
    CHECK_EQ(e->font, PR_HELV + PR_F_BOLD);
    CHECK_EQ(e->size, PR_PT(24));
    CHECK(e->x < mid && e->x > mid - PR_PT(40));
    y = e->y;
    e = find("Heading");
    CHECK_EQ(e->font, PR_HELV + PR_F_BOLD);
    CHECK_EQ(e->size, PR_PT(18));
    CHECK_EQ(e->x, PR_PT(50));
    /* 18 after the title and 18 before the heading, and its leading. */
    CHECK(e->y - y > PR_PT(18 + 18 + 18) && e->y - y < PR_PT(18 + 18 + 28));
    e = find("Body");
    CHECK_EQ(e->font, PR_TIMES);
    CHECK_EQ(e->size, PR_PT(11));
    CHECK_EQ(find("strong")->font, PR_TIMES + PR_F_BOLD);
    CHECK_EQ(find("mono")->font, PR_COURIER);

    /* Markers hang before their items. */
    CHECK_EQ(find("\x95")->x, PR_PT(50 + 18 - 12));
    CHECK_EQ(find("bullet")->x, PR_PT(50 + 18));
    CHECK_EQ(find("\x95")->y, find("bullet")->y);
    CHECK_EQ(find("-")->x, PR_PT(50 + 36 - 12));
    CHECK_EQ(find("dashed")->x, PR_PT(50 + 36));
    CHECK_EQ(find("1.")->x, PR_PT(50));
    CHECK_EQ(find("2.")->x, PR_PT(50));
    CHECK_EQ(find("2.")->y, find("second")->y);
    CHECK_EQ(find("second")->x, PR_PT(50 + 18));
    CHECK_EQ(find("a.")->x, PR_PT(50 + 36 - 18));
    CHECK_EQ(find("letter")->x, PR_PT(50 + 36));

    /* Two equal columns, text 4 points inside the rules. */
    e = find("Name");
    CHECK_EQ(e->font, PR_TIMES + PR_F_BOLD);
    CHECK_EQ(e->size, PR_PT(10));
    CHECK_EQ(e->x, PR_PT(54));
    CHECK_EQ(find("Sum")->x - e->x, (595276L - PR_PT(100)) / 2);
    CHECK_EQ(find("12")->x, find("Sum")->x);
    for (i = 0; i < nev; i++)
        rules += ev[i].rule;
    /* Three across, three down in each row, and one above the footnote. */
    CHECK_EQ(rules, 3 + 6 + 1);

    find("New");
    for (i = 0; i < nev; i++)
        CHECK(strncmp(ev[i].text, "Old", 3) != 0);
    CHECK(find("Remark")->y > PR_PT(700));
    CHECK_EQ(find("Next")->page, 2);
    e = find("x = 1");
    CHECK_EQ(e->font, PR_COURIER);
    CHECK_EQ(e->x, PR_PT(62));
    CHECK_EQ(e->page, 2);
    tx_doc_free(d);
}

/* The number of pages does not depend on how the job is run. */
static void test_pages(void)
{
    static const char text[] =
        "The committee met twice and agreed on the plan for the next year. ";
    TxDoc *d;
    GssSource *g;
    PrSource src;
    PrPage page;
    PrJob *j;
    u32 end;
    u16 i, k, pages;
    int rc;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    CHECK_EQ(tx_prop_set(d, "page", "a5"), GE_OK);
    for (i = 0; i < 12; i++) {
        put(d, "Heading", 0, TXS_H2);
        for (k = 0; k < 6; k++) {
            put(d, text, 0, (u16)(k < 3 ? TXS_P : TXS_OL));
            end = tx_len(d->text) - 2;
            CHECK_EQ(tx_insert(d->text, end, (const u8 *)text,
                               sizeof text - 1, TXA_ITALIC), GE_OK);
        }
    }
    pages = print_doc(d, 0);
    CHECK(pages >= 4 && pages <= 8);
    CHECK_EQ(print_doc(d, PR_JOB_TWO_PASS), pages);
    CHECK_EQ(gss_page_setup(d, &page, NULL), GE_OK);
    CHECK_EQ(gss_source_new(&g, d, sheet, &src), GE_OK);
    CHECK_EQ(pr_job_begin(&j, &src, &page, &rec_drv, NULL, NULL, 0), GE_OK);
    while ((rc = pr_job_step(j, 3)) == GE_BUSY)
        ;
    CHECK_EQ(rc, GE_OK);
    CHECK_EQ(pr_job_pages(j), pages);
    pr_job_end(j);
    gss_source_free(g);
    tx_doc_free(d);
}

/* ---- what a module adds ---- */

static int before(void *ctx, u32 at, u16 pattr, int step, PrPara *p)
{
    static PrSection sect;

    (void)ctx;
    CHECK(at == 0 || at > 0);
    if ((pattr & TXP_STYLE) == TXS_H2 && step < 2) {
        CHECK_EQ(p->outline, 2);
        memset(p, 0, sizeof *p);
        p->kind = step == 0 ? PR_PARA_SECTION : PR_PARA_COLUMN;
        p->section = &sect;
        return GSS_PARA_BEFORE;
    }
    if ((pattr & TXP_STYLE) == TXS_H2)
        p->dest = 5;
    return GSS_PARA_DONE;
}

static u16 linked(void *ctx, u32 at, u16 attr, PrRun *r)
{
    ++*(int *)ctx;
    (void)at;
    if (attr & TXA_BOLD)
        r->link = 5;
    return 0;
}

static void test_hook(void)
{
    static const u8 kind[] = { PR_PARA_TEXT, PR_PARA_TEXT, PR_PARA_SECTION,
                               PR_PARA_COLUMN, PR_PARA_TEXT, PR_PARA_TEXT };
    TxDoc *d = load("@ol One\n@ol Two \\b{b}\n@h2 Head\nEnd\n");
    GssSource *g;
    PrSource src;
    PrPara p;
    PrRun r;
    int i, rc, runs = 0, links = 0, pass;

    CHECK_EQ(gss_source_new(&g, d, sheet, &src), GE_OK);
    gss_source_hook(g, before, linked, &runs);
    for (pass = 0; pass < 2; pass++) {
        CHECK_EQ(src.rewind(src.ctx), GE_OK);
        for (i = 0; (rc = src.next_para(src.ctx, &p)) == GE_OK; i++) {
            CHECK(i < 6 && p.kind == kind[i]);
            if (i == 1)
                CHECK_STR(p.marker, "2.");
            if (i == 4)
                CHECK(p.dest == 5 && p.outline == 2);
            r.link = 0;
            while (src.next_run(src.ctx, &r) == GE_OK) {
                CHECK(p.kind == PR_PARA_TEXT);
                links += r.link == 5;
                r.link = 0;
            }
        }
        CHECK_EQ(rc, GE_EOF);
        CHECK_EQ(i, 6);
    }
    CHECK_EQ(runs, 10);
    CHECK_EQ(links, 2);
    gss_source_free(g);
    tx_doc_free(d);
}

static void test_fit(void)
{
    static char text[3500];
    char *q = text;
    TxDoc *d;
    GssSource *g;
    PrSource src;
    PrPara p;
    int i, rc, busy = 0, rows = 0;

    q += gus_fmt(q, 60, "@th No\tName of the thing\tK\n");
    for (i = 0; i < 60; i++)
        q += gus_fmt(q, 60, "@tr %d\ta rather long text in a cell\tx\n", i);
    gus_fmt(q, 20, "End\n");
    d = load(text);
    CHECK_EQ(gss_source_new(&g, d, sheet, &src), GE_OK);
    gss_source_fit(g, PR_PT(400), 0);
    CHECK_EQ(src.rewind(src.ctx), GE_OK);
    while ((rc = src.next_para(src.ctx, &p)) == GE_OK || rc == GE_BUSY) {
        if (rc == GE_BUSY) {
            busy++;
            continue;
        }
        if (p.kind != PR_PARA_ROW)
            continue;
        rows++;
        CHECK_EQ(p.ncols, 3);
        CHECK(p.col_width[1] > 4 * p.col_width[0]);
        CHECK(p.col_width[2] <= p.col_width[0]);
        CHECK(p.col_width[0] > 0 && p.col_width[2] > 0);
        CHECK(p.col_width[0] + p.col_width[1] + p.col_width[2] <= PR_PT(400));
    }
    CHECK_EQ(rc, GE_EOF);
    CHECK_EQ(rows, 61);
    CHECK(busy > 0);
    gss_source_free(g);
    tx_doc_free(d);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(160000UL, 60000UL, 0) != GE_OK || gss_new(&sheet) != GE_OK)
        return 1;
    GT_RUN(test_store);
    GT_RUN(test_flags);
    GT_RUN(test_paras);
    GT_RUN(test_lists);
    GT_RUN(test_long_lists);
    GT_RUN(test_tables);
    GT_RUN(test_sheet);
    GT_RUN(test_heads);
    GT_RUN(test_long_runs);
    GT_RUN(test_page);
    GT_RUN(test_layout);
    GT_RUN(test_pages);
    GT_RUN(test_hook);
    GT_RUN(test_fit);
    gss_free(sheet);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
