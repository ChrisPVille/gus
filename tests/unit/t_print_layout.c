/* t_print_layout.c -- the layout engine, seen through a driver that records
 * all calls. */
#include "gtest.h"
#include "t_prsrc.h"
#include "gusmem.h"
#include "gusos.h"

#define MAX_EV 900
#define TEXT_CAP 14000U

typedef struct Ev {
    PrLen x, y, x1, y1;         /* text: x1 is the end of the text */
    PrLen size;
    u16 at, len;                /* text */
    u8 page, font, rule;
} Ev;

static Ev ev[MAX_EV];
static u8 store[TEXT_CAP];
static u16 nev, nstore, cur_page, ended_pages;
static int docs_begun, docs_ended;

static int r_begin(PrOut *o)
{
    docs_begun++;
    nev = nstore = 0;
    return GE_OK;
}

static int r_page(PrOut *o, u16 number)
{
    cur_page = number;
    return GE_OK;
}

static int r_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                  const u8 *s, u16 n)
{
    Ev *e = &ev[nev];

    if (nev >= MAX_EV || nstore + n >= TEXT_CAP)
        return GE_TOOBIG;
    nev++;
    memset(e, 0, sizeof *e);
    e->x = x;
    e->y = y;
    e->x1 = x + pr_text_width(font, size, s, n);
    e->font = (u8)font;
    e->size = size;
    e->page = (u8)cur_page;
    e->at = nstore;
    e->len = n;
    memcpy(store + nstore, s, n);
    nstore = (u16)(nstore + n);
    store[nstore++] = 0;
    return GE_OK;
}

static int r_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1, PrLen w)
{
    Ev *e = &ev[nev];

    if (nev >= MAX_EV)
        return GE_TOOBIG;
    nev++;
    memset(e, 0, sizeof *e);
    e->rule = 1;
    e->x = x0;
    e->y = y0;
    e->x1 = x1;
    e->y1 = y1;
    e->size = w;
    e->page = (u8)cur_page;
    return GE_OK;
}

static int r_end_page(PrOut *o)
{
    ended_pages++;
    return GE_OK;
}

static int r_end(PrOut *o, u16 pages)
{
    docs_ended++;
    return GE_OK;
}

static const PrDriver rec_drv = {
    "rec", 0, r_begin, r_page, r_text, r_rule, r_end_page, r_end, NULL
};
static const PrDriver rec_fixed = {
    "recf", 1, r_begin, r_page, r_text, r_rule, r_end_page, r_end, NULL
};

static TPara para[40];
static u16 npara;
static PrPage page;
static u16 pages;
static u32 peak;

/* A page with a body of 300 x 120 points (10 lines of 12) at (50, 40). */
static void setup(void)
{
    npara = 0;
    pr_page_default(&page, "a4");
    page.width = PR_PT(400);
    page.height = PR_PT(200);
    page.top = page.bottom = PR_PT(40);
    page.left = page.right = PR_PT(50);
    page.footer[1][0] = 0;
}

static PrPara *add(const char *text, u16 rep)
{
    return &ts_para(&para[npara++], text, rep)->p;
}

static int run_with(const PrDriver *drv, int flags, u16 step)
{
    PrSource src;
    TSrc ts;
    PrJob *j;
    u32 used = mem_used();
    int err;

    docs_begun = docs_ended = 0;
    ended_pages = pages = 0;
    mem_peak_reset();
    ts_init(&src, &ts, para, npara);
    err = pr_job_begin(&j, &src, &page, drv, NULL, NULL, flags);
    if (err != GE_OK) {
        CHECK_EQ(mem_used(), used);
        return err;
    }
    while ((err = pr_job_step(j, step)) == GE_BUSY)
        CHECK_EQ(mem_locks(), 0);
    pages = pr_job_pages(j);
    pr_job_end(j);
    if (mem_peak() - used > peak)
        peak = mem_peak() - used;
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(mem_locks(), 0);
    return err;
}

static int run(void)
{
    return run_with(&rec_drv, 0, 100);
}

static const char *txt(u16 i)
{
    return i < nev && !ev[i].rule ? (const char *)store + ev[i].at : "(none)";
}

/* Event of the first text that starts with s, or MAX_EV. */
static u16 find(const char *s)
{
    u16 i;

    for (i = 0; i < nev; i++)
        if (!ev[i].rule && strncmp(txt(i), s, strlen(s)) == 0)
            return i;
    printf("not found: %s\n", s);
    CHECK(0);
    return 0;
}

static u16 page_of(const char *s)
{
    return ev[find(s)].page;
}

/* Number of different baselines with text on a page. */
static u16 lines_on(u16 pg)
{
    u16 i, n = 0;
    PrLen y = -1;

    for (i = 0; i < nev; i++) {
        if (ev[i].page != pg || ev[i].rule || ev[i].y == y)
            continue;
        y = ev[i].y;
        n++;
    }
    return n;
}

/* ---- lines ---- */

static void test_breaks(void)
{
    u16 i;

    setup();
    /* In Times 10, "aaaa " is 20.26 points wide: 14 words on a line. */
    add("aaaa", 40);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 1);
    CHECK_EQ(docs_begun, 1);
    CHECK_EQ(docs_ended, 1);
    CHECK_EQ(nev, 3);
    CHECK_EQ(ev[0].len, 14 * 5 - 1);
    CHECK_EQ(ev[1].len, 14 * 5 - 1);
    CHECK_EQ(ev[2].len, 12 * 5 - 1);
    CHECK_EQ(ev[0].x, PR_PT(50));
    CHECK_EQ(ev[1].y - ev[0].y, PR_PT(12));
    CHECK_EQ(ev[0].size, PR_PT(10));
    CHECK_EQ(ev[0].font, PR_TIMES);
    /* Baseline: ascent 6.83 and descent 2.17 centred in 12. */
    CHECK_EQ(ev[0].y, PR_PT(40) + 1500 + 6830);
    for (i = 0; i < nev; i++)
        CHECK(ev[i].x1 <= PR_PT(350));
}

static void test_long_word(void)
{
    setup();
    page.width = PR_PT(200);        /* 100 wide: 20 characters of 5.0 */
    add("aa 00000000000000000000000000000000000000000000000 bb", 1);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(nev, 4);
    CHECK_STR(txt(0), "aa");
    CHECK_EQ(ev[1].len, 20);
    CHECK_EQ(ev[2].len, 20);
    CHECK_STR(txt(3), "0000000 bb");
}

static void test_align(void)
{
    u16 i;
    PrLen w = pr_text_width(PR_TIMES, PR_PT(10), (const u8 *)"Hello there",
                            11);

    setup();
    add("Hello there", 1)->align = PR_ALIGN_CENTER;
    add("Hello there", 1)->align = PR_ALIGN_RIGHT;
    add("Hello there", 1)->align = PR_ALIGN_JUSTIFY;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(nev, 3);
    CHECK_EQ(ev[0].x, PR_PT(50) + (PR_PT(300) - w) / 2);
    CHECK_EQ(ev[1].x, PR_PT(350) - w);
    CHECK_EQ(ev[2].x, PR_PT(50));

    setup();
    add("The quick brown fox|b: jumps| over the lazy dog.", 6)->align =
        PR_ALIGN_JUSTIFY;
    CHECK_EQ(run(), GE_OK);
    /* Every line but the last ends exactly at the right margin, and gaps
     * differ by one millipoint at most (or by the two space widths). */
    for (i = 0; i < nev; i++) {
        if (i + 1 < nev && ev[i + 1].y != ev[i].y) {
            CHECK_EQ(ev[i].x1, PR_PT(350));
            CHECK_EQ(ev[i + 1].x, PR_PT(50));
        } else if (i + 1 < nev && ev[i].y != ev[nev - 1].y) {
            CHECK(ev[i + 1].x - ev[i].x1 >= 2500);
            CHECK(ev[i + 1].x - ev[i].x1 < 9000);
        }
    }
    CHECK(ev[nev - 1].x1 < PR_PT(350));
}

static void test_indents(void)
{
    PrPara *p;

    setup();
    p = add("aaaa", 30);
    p->indent_left = PR_PT(20);
    p->indent_right = PR_PT(30);
    p->indent_first = PR_PT(10);
    p = add("bbbb", 30);
    p->indent_left = PR_PT(18);
    p->indent_first = PR_PT(-18);
    strcpy(p->marker, "\x95");
    p = add("cc\tdd\t\tee", 1);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(ev[0].x, PR_PT(80));
    CHECK_EQ(ev[1].x, PR_PT(70));
    CHECK(ev[0].x1 <= PR_PT(320));
    CHECK_STR(txt(find("\x95")), "\x95");
    CHECK_EQ(ev[find("\x95")].x, PR_PT(50));
    CHECK_EQ(ev[find("bbbb")].x, PR_PT(68));
    CHECK_EQ(ev[find("bbbb")].y, ev[find("\x95")].y);
    CHECK_EQ(ev[find("bbbb") + 1].x, PR_PT(68));
    CHECK_EQ(ev[find("cc")].x, PR_PT(50));
    CHECK_EQ(ev[find("dd")].x, PR_PT(50 + 36));
    CHECK_EQ(ev[find("ee")].x, PR_PT(50 + 108));
}

static void test_styles(void)
{
    u16 i;

    setup();
    page.first_page = 7;
    strcpy(page.title, "My Title");
    add("a|b:B|i:I|m:M|h:up|l:down|u:und er|s:strike|f:page|f:title|f:what",
        1);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(ev[find("B")].font, PR_TIMES + PR_F_BOLD);
    CHECK_EQ(ev[find("I")].font, PR_TIMES + PR_F_ITALIC);
    CHECK_EQ(ev[find("M")].font, PR_COURIER);
    CHECK_EQ(ev[find("up")].size, 6600);
    CHECK_EQ(ev[find("up")].y, ev[0].y - 3333);
    CHECK_EQ(ev[find("down")].y, ev[0].y + 1666);
    CHECK_EQ(page_of("7"), 7);
    find("My Title");
    find("what");
    i = (u16)(find("und er") + 1);
    CHECK(ev[i].rule);
    CHECK_EQ(ev[i].x, ev[i - 1].x);
    CHECK_EQ(ev[i].x1, ev[i - 1].x1);
    CHECK_EQ(ev[i].y, ev[0].y + 1000);
    i = (u16)(find("strike") + 1);
    CHECK(ev[i].rule);
    CHECK_EQ(ev[i].y, ev[0].y - 2500);
}

/* ---- pages ---- */

static void test_pages(void)
{
    u16 i;
    PrPara *p;

    setup();
    for (i = 0; i < 25; i++)
        add("line", 1);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 3);
    CHECK_EQ(ended_pages, 3);
    CHECK_EQ(lines_on(1), 10);
    CHECK_EQ(lines_on(2), 10);
    CHECK_EQ(lines_on(3), 5);

    /* The same one line at a time. */
    CHECK_EQ(run_with(&rec_drv, 0, 1), GE_OK);
    CHECK_EQ(pages, 3);
    CHECK_EQ(lines_on(3), 5);

    /* Space between, but not at the top of a page. */
    setup();
    add("one", 1)->space_after = PR_PT(5);
    p = add("two", 1);
    p->space_before = PR_PT(7);
    p = add("three", 1);
    p->space_before = PR_PT(50);
    p->break_before = 1;
    add(NULL, 1)->kind = PR_PARA_BREAK;
    add(NULL, 1)->kind = PR_PARA_BREAK;
    add("four", 1)->break_before = 1;
    add(NULL, 1)->kind = PR_PARA_BREAK;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(ev[1].y - ev[0].y, PR_PT(12 + 5 + 7));
    CHECK_EQ(page_of("three"), 2);
    CHECK_EQ(ev[find("three")].y, ev[0].y);
    CHECK_EQ(page_of("four"), 4);
    CHECK_EQ(pages, 4);

    setup();
    CHECK_EQ(run(), GE_OK);     /* an empty document has a page */
    CHECK_EQ(pages, 1);
    page.left = PR_PT(200);
    page.right = PR_PT(180);
    CHECK_EQ(run(), GE_RANGE);
}

static void test_widows(void)
{
    u16 i;

    /* 9 lines, then 4: with control the first line cannot stay alone. */
    for (i = 0; i < 2; i++) {
        setup();
        add("aaaa", 14 * 9);
        add("bbbb", 13 * 4)->widow_ctl = (u8)i;
        CHECK_EQ(run(), GE_OK);
        CHECK_EQ(page_of("bbbb"), i + 1);
    }
    /* 7 lines, then 4: with control two go over instead of one. */
    for (i = 0; i < 2; i++) {
        setup();
        add("aaaa", 14 * 7);
        add("bbbb", 13 * 4)->widow_ctl = (u8)i;
        CHECK_EQ(run(), GE_OK);
        CHECK_EQ(lines_on(1), 10 - i);
        CHECK_EQ(lines_on(2), 1 + i);
    }
    /* Three lines stay together. */
    setup();
    add("aaaa", 14 * 8);
    add("bbbb", 13 * 3)->widow_ctl = 1;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(lines_on(1), 8);
    CHECK_EQ(lines_on(2), 3);
}

static void test_keep(void)
{
    u16 i;

    setup();
    add("aaaa", 14 * 8);
    add("Heading", 1)->keep_next = 1;
    add("bbbb", 13 * 5)->widow_ctl = 1;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(page_of("Heading"), 2);
    CHECK_EQ(lines_on(2), 6);

    setup();
    add("aaaa", 14 * 7);
    add("Heading", 1)->keep_next = 1;
    add("bbbb", 13 * 5)->widow_ctl = 1;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(page_of("Heading"), 1);
    CHECK_EQ(lines_on(1), 10);

    /* Kept to a page break: nothing to be kept with. */
    setup();
    add("aaaa", 14 * 9);
    add("Heading", 1)->keep_next = 1;
    add("bbbb", 1)->break_before = 1;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(page_of("Heading"), 1);
    CHECK_EQ(page_of("bbbb"), 2);

    /* More than a page of kept lines is broken all the same. */
    setup();
    add("first", 1);
    for (i = 0; i < 25; i++)
        add("kept", 1)->keep_next = 1;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 4);
    CHECK_EQ(lines_on(2), 10);
    CHECK_EQ(lines_on(4), 5);
}

static void test_queue_full(void)
{
    u16 i, pg = 1;
    PrPara *p;

    /* More than 12 KB of lines to be kept together, on tall pages. */
    setup();
    page.height = PR_PT(2000);
    add("first", 1);
    for (i = 0; i < 3; i++) {
        p = add("u:a b c d e f g h i j k l m n o p q r s t", 7);
        p->keep_next = 1;
        p->align = PR_ALIGN_JUSTIFY;
        p->widow_ctl = 1;
    }
    add("end", 1);
    CHECK_EQ(run_with(&rec_drv, 0, 3), GE_OK);
    CHECK_EQ(pages, 1);
    for (i = 1; i < nev; i++) {
        CHECK(ev[i].rule || ev[i].y >= ev[i - 1].y - 2000 ||
              ev[i].page > pg);
        pg = ev[i].page;
    }
    CHECK_EQ(ev[find("end")].at + 4, nstore);
}

static void test_headers(void)
{
    u16 i;

    setup();
    strcpy(page.header[0], "&t && &x");
    strcpy(page.header[2], "&d");
    strcpy(page.footer[1], "&p of &P");
    strcpy(page.title, "Report");
    strcpy(page.date, "2026-12-29");
    page.header_y = PR_PT(20);
    page.footer_y = PR_PT(15);
    for (i = 0; i < 12; i++)
        add("x|f:pages", 1);
    CHECK_EQ(run_with(&rec_drv, PR_JOB_TWO_PASS, 100), GE_OK);
    CHECK_EQ(docs_begun, 1);
    CHECK_EQ(ended_pages, 2);
    CHECK_EQ(pages, 2);
    CHECK_STR(txt(0), "Report & &x");
    CHECK_EQ(ev[0].x, PR_PT(50));
    CHECK_EQ(ev[0].y, PR_PT(20));
    CHECK_STR(txt(1), "2026-12-29");
    CHECK_EQ(ev[1].x1, PR_PT(350));
    CHECK_STR(txt(3), "2");             /* total in the text */
    CHECK_STR(txt(nev - 1), "2 of 2");
    CHECK_EQ(ev[nev - 1].y, PR_PT(185));
    CHECK_EQ(page_of("1 of 2"), 1);
    CHECK((ev[nev - 1].x + ev[nev - 1].x1) / 2 - PR_PT(200) < 2);
    CHECK_EQ(run(), GE_OK);
    find("1 of ?");
}

/* ---- footnotes ---- */

static void test_notes(void)
{
    static char buf[1300];
    u16 i, n;

    setup();
    add("Text|n:First note| more|n:Second note", 1);
    add("bbbb", 13 * 12);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 2);
    n = find("First note");
    i = find("Second note");
    CHECK_EQ(ev[n].page, 1);
    CHECK_EQ(ev[n].size, PR_PT(8));
    CHECK_STR(txt(1), "1");
    CHECK_EQ(ev[1].x, ev[0].x1);
    CHECK_STR(txt(3), "2");
    CHECK_STR(txt(n - 1), "1");
    CHECK_EQ(ev[n - 1].x, PR_PT(50));
    CHECK_EQ(ev[i].y - ev[n].y, 9600);
    CHECK(ev[i].y < PR_PT(160) && ev[i].y > PR_PT(160) - 9600);
    CHECK(ev[n - 2].rule);              /* 10 above the first note */
    CHECK_EQ(ev[n - 2].y, PR_PT(160) - 2 * 9600 - 5000);
    /* 120 - 29.2 leaves 7 body lines and the two notes. */
    CHECK_EQ(lines_on(2), 6);

    /* A note that does not fit takes its line to the next page. */
    setup();
    add("aaaa", 14 * 8);
    add("Called|n:Moved note", 1);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(lines_on(1), 8);
    CHECK_EQ(page_of("Called"), 2);
    CHECK_EQ(page_of("Moved note"), 2);

    /* A note longer than a page goes on on the next one. */
    setup();
    strcpy(buf, "Called");
    for (i = 0; i < 100; i++)
        strcat(buf, i % 30 == 0 ? "|n:0123456789 " : "0123456789 ");
    strcat(buf, "LAST");
    add(buf, 1);
    add("after", 1);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(page_of("Called"), 1);
    CHECK_EQ(page_of("after"), 2);
    n = 0;
    for (i = 0; i < nev; i++) {
        if (!ev[i].rule && strstr(txt(i), "LAST") != NULL)
            n = ev[i].page;
        CHECK(ev[i].y < PR_PT(160));
    }
    CHECK_EQ(n, 2);
}

/* ---- drawings ---- */

static int drawn[4];
static PrLen draw_y;

static int draw_box(void *ctx, u16 arg, PrOut *o, PrLen x, PrLen y, PrLen w,
                    PrLen h)
{
    CHECK(ctx == drawn);
    CHECK_EQ(x, page.left);
    CHECK(w <= PR_PT(300) && w > PR_PT(290));   /* whole cells */
    drawn[arg]++;
    draw_y = y;
    return arg == 3 ? GE_IO : o->drv->rule(o, x, y, x, y + h, 500);
}

static PrPara *add_draw(u16 arg, PrLen height)
{
    PrPara *p = add(NULL, 1);

    p->kind = PR_PARA_DRAW;
    p->height = height;
    p->draw = draw_box;
    p->draw_ctx = drawn;
    p->draw_arg = arg;
    return p;
}

/* A drawing is a line as high as it is, on one page, drawn once. */
static void test_draw(void)
{
    memset(drawn, 0, sizeof drawn);
    setup();
    add("before", 1);
    add_draw(0, PR_PT(60));
    add_draw(1, PR_PT(60))->keep_next = 1;
    add("caption", 1);
    add_draw(2, PR_PT(900));            /* cut to the page */
    add("after", 1);
    CHECK_EQ(run_with(&rec_drv, PR_JOB_TWO_PASS, 1), GE_OK);
    CHECK_EQ(drawn[0], 1);
    CHECK_EQ(drawn[1], 1);
    CHECK_EQ(drawn[2], 1);
    CHECK_EQ(draw_y, page.top);
    CHECK_EQ(page_of("before"), 1);
    CHECK_EQ(page_of("caption"), 2);
    CHECK_EQ(page_of("after"), 4);
    CHECK_EQ(pages, 4);
    /* On a grid it is whole rows. */
    setup();
    page.left = page.right = 7200L * 7;
    add("before", 1);
    add_draw(0, PR_PT(30));
    page.width = 7200L * 14 + PR_PT(300);
    CHECK_EQ(run_with(&rec_fixed, 0, 100), GE_OK);
    CHECK_EQ(draw_y % 12000L, 0);
    /* Its error ends the job. */
    setup();
    add_draw(3, PR_PT(30));
    CHECK_EQ(run(), GE_IO);
}

/* ---- tables ---- */

static void row(PrPara *p, u8 header)
{
    p->kind = PR_PARA_ROW;
    p->ncols = 3;
    p->col_width[0] = PR_PT(60);
    p->rules = 7;
    p->header_row = header;
}

static void test_table(void)
{
    u16 i, n;

    setup();
    row(add("H1\tH2\tH3", 1), 1);
    row(add("one\t0000 0000 0000 0000 0000 0000\ttwo|n:Cell note", 1), 0);
    CHECK_EQ(run(), GE_OK);
    /* Columns at 50, 110, 230 and 350; text 4 points inside. */
    CHECK_EQ(ev[find("H1")].x, PR_PT(54));
    CHECK_EQ(ev[find("H2")].x, PR_PT(114));
    CHECK_EQ(ev[find("H3")].x, PR_PT(234));
    CHECK_EQ(ev[find("one")].y, ev[find("two")].y);
    CHECK_EQ(ev[find("one")].y, ev[find("H1")].y + PR_PT(12));
    CHECK_STR(txt(find("0000")), "0000 0000 0000 0000 0000");
    n = 0;
    for (i = 0; i < nev; i++) {
        if (!ev[i].rule || ev[i].x1 - ev[i].x != PR_PT(300))
            continue;
        n++;
        CHECK_EQ(ev[i].x, PR_PT(50));
        CHECK(ev[i].y == PR_PT(40) || ev[i].y == PR_PT(52) ||
              ev[i].y == PR_PT(76));    /* the second row has two lines */
    }
    CHECK_EQ(n, 3);                     /* the shared rule is drawn once */
    find("Cell note");

    /* The header comes again on every page; rows are not split. */
    setup();
    add("before", 1);
    row(add("H1\tH2\tH3", 1), 1);
    for (i = 0; i < 5; i++)
        row(add("x\t0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0000\ty",
                1), 0);
    row(add("last", 1), 0);
    add("after", 1);
    CHECK_EQ(run(), GE_OK);
    n = 0;
    for (i = 0; i < nev; i++)
        if (strcmp(txt(i), "H1") == 0) {
            n++;
            CHECK_EQ(ev[i].page, n);
        }
    CHECK_EQ(n, 3);
    CHECK_EQ(lines_on(1), 8);           /* 2 + 2 rows of 3 lines */
    CHECK_EQ(lines_on(2), 10);
    CHECK_EQ(pages, 3);
    CHECK_EQ(page_of("last"), 3);
    CHECK_EQ(ev[find("after")].y - ev[find("last")].y, PR_PT(12 + 6));

    /* A header is not left alone at the foot of a page. */
    setup();
    add("aaaa", 14 * 9);
    row(add("H1\tH2\tH3", 1), 1);
    row(add("x\ty\tz", 1), 0);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(page_of("H1"), 2);
    CHECK_EQ(lines_on(2), 2);

    /* A row taller than the page has to be split. */
    setup();
    row(add("x\t0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 "
            "0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 "
            "0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 "
            "0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 "
            "0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0000\ty",
            1), 0);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 2);
    CHECK_EQ(lines_on(1), 10);
    CHECK_EQ(lines_on(2), 1);
}

/* ---- fixed pitch ---- */

static void test_fixed(void)
{
    PrPara *p;
    u16 i;

    setup();
    p = add("The quick brown fox jumps over the lazy dog.", 4);
    p->align = PR_ALIGN_JUSTIFY;
    p->indent_left = PR_PT(20);
    p->space_after = PR_PT(8);
    add("zz|h:2", 1)->align = PR_ALIGN_CENTER;
    CHECK_EQ(run_with(&rec_fixed, 0, 100), GE_OK);
    for (i = 0; i < nev; i++) {
        CHECK_EQ(ev[i].x % 7200, 0);
        CHECK_EQ(ev[i].x1 % 7200, 0);
        CHECK_EQ((ev[i].y - ev[0].y) % 12000, 0);
        CHECK_EQ(ev[i].size, PR_PT(12));
        CHECK_EQ(ev[i].font, PR_COURIER);
    }
    for (i = 0; ev[i + 1].y == ev[0].y; i++)
        ;
    CHECK_EQ(ev[i].x1, 345600L);
    /* Wide gaps are at the left of one line and at the right of the next. */
    CHECK(ev[1].x - ev[0].x1 >= ev[i].x - ev[i - 1].x1);
    CHECK(ev[i + 2].x - ev[i + 1].x1 <= ev[i].x - ev[i - 1].x1 + 7200);
    CHECK_EQ(ev[0].x, 7 * 7200L + 3 * 7200L);
    CHECK_EQ(ev[find("zz")].y, ev[find("2")].y);
}

/* ---- the page map, long paragraphs, errors ---- */

static u16 map_n, map_stop;
static u16 map_page[60];
static u32 map_para[60], map_off[60];

static int on_line(void *ctx, u16 pg, u32 pa, u32 off)
{
    CHECK(ctx == (void *)&map_n);
    if (map_n < 60) {
        map_page[map_n] = pg;
        map_para[map_n] = pa;
        map_off[map_n] = off;
    }
    map_n++;
    return map_n == map_stop;
}

static int run_map(void)
{
    PrSource src;
    TSrc ts;
    PrJob *j;
    int err;

    map_n = 0;
    ts_init(&src, &ts, para, npara);
    if (pr_map_begin(&j, &src, &page, on_line, &map_n) != GE_OK)
        return GE_NOMEM;
    while ((err = pr_job_step(j, 7)) == GE_BUSY)
        ;
    pr_job_end(j);
    return err;
}

static void test_map(void)
{
    u32 used = mem_used();

    setup();
    map_stop = 0;
    add("ab|n:note text|cd", 1);
    add("aaaa", 14 * 11);
    add(NULL, 1)->kind = PR_PARA_BREAK;
    add("", 1);
    CHECK_EQ(run_map(), GE_OK);
    CHECK_EQ(map_n, 13);
    CHECK_EQ(map_para[0], 0);
    CHECK_EQ(map_off[0], 0);
    CHECK_EQ(map_para[1], 1);
    CHECK_EQ(map_off[1], 0);
    CHECK_EQ(map_off[2], 70);
    CHECK_EQ(map_off[11], 700);
    CHECK_EQ(map_page[7], 1);
    CHECK_EQ(map_page[11], 2);
    CHECK_EQ(map_para[12], 3);
    CHECK_EQ(map_page[12], 3);
    map_stop = 4;
    CHECK_EQ(run_map(), GE_CANCEL);
    CHECK_EQ(map_n, 4);
    CHECK_EQ(mem_used(), used);
}

static void test_long(void)
{
    /* 20,000 bytes: the second part starts a new buffer. */
    setup();
    page.height = PR_PT(4000);
    map_stop = 0;
    add("0123456 0123456 0123456 0123456 0123456 0123456 0123456 0123456",
        20000 / 64);
    CHECK_EQ(run_map(), GE_OK);
    /* 8 words of 40 (37.5 with the space) per line, but the parts. */
    CHECK_EQ(map_off[1], 64);
    CHECK(map_n >= 312 && map_n <= 315);
}

static void test_errors(void)
{
    PrSource src;
    TSrc ts;
    PrJob *j;
    u32 used = mem_used();
    int i, err;

    setup();
    add("a|b|c|d|e", 5);
    for (i = 1; i < 6; i++) {
        ts_init(&src, &ts, para, npara);
        ts.fail_after = i;
        CHECK_EQ(pr_job_begin(&j, &src, &page, &rec_drv, NULL, NULL, 0),
                 GE_OK);
        while ((err = pr_job_step(j, 1)) == GE_BUSY)
            ;
        CHECK_EQ(err, GE_IO);
        CHECK_EQ(pr_job_step(j, 1), GE_IO);
        pr_job_end(j);
    }
    /* Cancelled in the middle. */
    ts_init(&src, &ts, para, npara);
    CHECK_EQ(pr_job_begin(&j, &src, &page, &rec_drv, NULL, NULL, 0), GE_OK);
    CHECK_EQ(pr_job_step(j, 2), GE_BUSY);
    pr_job_end(j);
    CHECK_EQ(mem_used(), used);
}

/* ---- random documents ---- */

static u32 seed = 12345;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

/* Every paragraph has a word of its own. */
static char words[24][60];

static void random_para(u16 i)
{
    static const char *const more[] = {
        "|b:bold text| x", "|n:a footnote with some words in it", "\ttab",
        "|u:under| |s:strike", "|f:page| of |f:pages", " iiiiii mmmmmm"
    };
    PrPara *p;
    char *w = words[i];

    sprintf(w, "<%d>%s", (int)i, more[rnd(6)]);
    p = add(w, (u16)(1 + (rnd(3) == 0 ? rnd(40) : rnd(4))));
    p->align = (u8)rnd(4);
    p->widow_ctl = (u8)rnd(2);
    p->keep_next = rnd(4) == 0;
    p->break_before = rnd(12) == 0;
    p->size = PR_PT(6) + rnd(20) * 500L;
    p->leading = p->size + rnd(5) * 1000L;
    p->space_before = rnd(3) * 4000L;
    p->indent_left = rnd(4) * 9000L;
    p->indent_first = (PrLen)rnd(3) * 9000L - 9000;
    if (rnd(4) == 0)
        strcpy(p->marker, "10.");
    if (rnd(3) == 0) {
        p->kind = PR_PARA_ROW;
        p->ncols = (u8)(1 + rnd(4));
        p->rules = (u8)rnd(8);
        p->header_row = rnd(3) == 0;
    }
}

static void test_random(void)
{
#ifdef GUS_HOST
    int rounds = 3000;
#else
    int rounds = 8;
#endif
    char want[8];
    u16 i, k, n, count;
    int r, before = (int)gt_fails;

    for (r = 0; r < rounds && gt_fails == before; r++) {
        setup();
        page.height = PR_PT(130 + rnd(200));
        count = (u16)(1 + rnd(12));
        for (i = 0; i < count; i++)
            random_para(i);
        n = (u16)run_with(rnd(3) == 0 ? &rec_fixed : &rec_drv,
                          rnd(2) ? PR_JOB_TWO_PASS : 0, (u16)(1 + rnd(9)));
        if ((i16)n == GE_TOOBIG && nev >= MAX_EV - 1)
            continue;           /* more than the recorder holds */
        if ((i16)n == GE_TOOBIG && nstore > TEXT_CAP - 600)
            continue;
        CHECK_EQ((i16)n, GE_OK);
        CHECK_EQ(ended_pages, pages);
        /* Nothing in the bottom margin, pages in order, no text lost. */
        for (i = 0; i < nev; i++) {
            CHECK(ev[i].y <= page.height - page.bottom);
            CHECK(i == 0 || ev[i].page >= ev[i - 1].page);
        }
        for (k = 0; k < count; k++) {
            sprintf(want, "<%d>", (int)k);
            for (i = 0; i < nev; i++)
                if (!ev[i].rule && strstr(txt(i), want) != NULL)
                    break;
            CHECK(i < nev);
        }
        if (gt_fails != before)
            printf("round %d\n", r);
    }
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(120000UL, 60000UL, 256), GE_OK);
    GT_RUN(test_breaks);
    GT_RUN(test_long_word);
    GT_RUN(test_align);
    GT_RUN(test_indents);
    GT_RUN(test_styles);
    GT_RUN(test_pages);
    GT_RUN(test_widows);
    GT_RUN(test_keep);
    GT_RUN(test_queue_full);
    GT_RUN(test_headers);
    GT_RUN(test_notes);
    GT_RUN(test_draw);
    GT_RUN(test_table);
    GT_RUN(test_fixed);
    GT_RUN(test_map);
    GT_RUN(test_long);
    GT_RUN(test_errors);
    GT_RUN(test_random);
    printf("peak memory of a job: %lu\n", (unsigned long)peak);
    CHECK(peak < 48000UL);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
