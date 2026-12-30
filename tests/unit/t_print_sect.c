/* t_print_sect.c -- sections, columns, destinations and links in the layout
 * engine (PR-13, PR-19). The body of a page is 300 by 120 points, 10 lines, at
 * (50, 40). */
#include "t_prrec.h"
#include "pr_int.h"
#include "guscore.h"
#include "gusos.h"

static PrSection sect[8];
static PrPage spage[8];
static u16 nsect;
static char label[60][8];

static void begin(void)
{
    setup();
    nsect = 0;
    peak = 0;
}

static PrSection *section(int cols, int start)
{
    PrPara *p = add(NULL, 0);
    PrSection *s = &sect[nsect];

    memset(s, 0, sizeof *s);
    s->cols = (u8)cols;
    s->start = (u8)start;
    s->gutter = PR_PT(20);
    p->kind = PR_PARA_SECTION;
    p->section = s;
    spage[nsect++] = page;
    return s;
}

/* Paragraphs of one line: L10, L11 ... */
static void lines(int from, int n)
{
    for (; n > 0; n--, from++) {
        gus_fmt(label[from], sizeof label[0], "L%d.", from);
        add(label[from], 1);
    }
}

static PrLen y_of(const char *s)
{
    return ev[find(s)].y;
}

static PrLen x_of(const char *s)
{
    return ev[find(s)].x;
}

static void test_columns(void)
{
    begin();
    section(2, PR_SEC_PAGE);
    lines(10, 24);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 2);
    CHECK_EQ(x_of("L10."), PR_PT(50));
    CHECK_EQ(x_of("L19."), PR_PT(50));
    CHECK_EQ(x_of("L20."), PR_PT(210));
    CHECK_EQ(y_of("L20."), y_of("L10."));
    CHECK_EQ(y_of("L29."), y_of("L10.") + PR_PT(108));
    CHECK_EQ(page_of("L29."), 1);
    CHECK_EQ(page_of("L30."), 2);
    CHECK_EQ(x_of("L30."), PR_PT(50));

    /* Text is broken at the width of a column. */
    begin();
    section(3, PR_SEC_PAGE)->gutter = PR_PT(15);
    add("word", 200)->align = PR_ALIGN_RIGHT;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(ev[0].x1, PR_PT(140));
    CHECK_EQ(ev[10].x1, PR_PT(245));
    CHECK_EQ(ev[20].x1, PR_PT(350));

    /* Fewer where they would be too narrow. */
    begin();
    section(6, PR_SEC_PAGE)->gutter = PR_PT(30);
    lines(10, 24);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(x_of("L20."), PR_PT(50) + (PR_PT(300) - PR_PT(120)) / 5 +
             PR_PT(30));
}

static void test_breaks(void)
{
    PrPara *p;

    begin();
    section(2, PR_SEC_PAGE);
    lines(10, 3);
    add(NULL, 0)->kind = PR_PARA_COLUMN;
    lines(20, 2);
    p = add("over", 1);
    p->break_before = PR_BREAK_COLUMN;
    lines(30, 2);
    add("page", 1)->break_before = PR_BREAK_PAGE;
    lines(40, 2);
    add(NULL, 0)->kind = PR_PARA_BREAK;
    lines(50, 1);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 4);
    CHECK_EQ(y_of("L20."), y_of("L10."));
    CHECK_EQ(x_of("L20."), PR_PT(210));
    CHECK_EQ(page_of("over"), 2);       /* there is no third column */
    CHECK_EQ(x_of("over"), PR_PT(50));
    CHECK_EQ(page_of("page"), 3);
    CHECK_EQ(page_of("L50."), 4);

    /* One column: a page break. */
    begin();
    lines(10, 2);
    add(NULL, 0)->kind = PR_PARA_COLUMN;
    lines(20, 2);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(page_of("L20."), 2);
}

static void test_here(void)
{
    PrPara *p;

    /* A title over two columns, then one column again. */
    begin();
    add("Title", 1)->space_after = PR_PT(6);
    section(2, PR_SEC_HERE)->balance = 1;
    lines(10, 7);
    section(1, PR_SEC_HERE);
    p = add("below", 1);
    p->space_before = PR_PT(5);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 1);
    CHECK_EQ(y_of("L10."), y_of("Title") + PR_PT(18));
    CHECK_EQ(y_of("L13."), y_of("L10.") + PR_PT(36));   /* 4 and 3 */
    CHECK_EQ(y_of("L14."), y_of("L10."));
    CHECK_EQ(x_of("L14."), PR_PT(210));
    CHECK_EQ(y_of("below"), y_of("L10.") + PR_PT(48 + 5));
    CHECK_EQ(x_of("below"), PR_PT(50));

    /* Not balanced: the first column takes all. The rest of the page is used
     * by the next section as long as there is room. */
    begin();
    section(2, PR_SEC_PAGE);
    lines(10, 8);
    section(1, PR_SEC_HERE);
    lines(30, 3);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(x_of("L17."), PR_PT(50));
    CHECK_EQ(page_of("L30."), 2);       /* 24 points are too few */

    /* It goes over the page, and is balanced on the second one only. */
    begin();
    lines(10, 5);
    section(3, PR_SEC_HERE)->balance = 1;
    lines(20, 20);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 2);
    CHECK_EQ(y_of("L24."), y_of("L14.") + PR_PT(60));
    CHECK_EQ(y_of("L25."), y_of("L20."));
    CHECK_EQ(page_of("L34."), 1);
    CHECK_EQ(page_of("L35."), 2);
    CHECK_EQ(y_of("L35."), y_of("L10."));
    CHECK_EQ(y_of("L37."), y_of("L10."));
    CHECK_EQ(y_of("L39."), y_of("L10."));
}

static void test_pages(void)
{
    PrSection *s;

    begin();
    strcpy(page.title, "Whole");
    strcpy(page.header[0], "&t &p");
    page.header_y = PR_PT(20);
    lines(10, 2);
    s = section(1, PR_SEC_ODD);         /* 3, after an empty page */
    s->page = &spage[0];
    spage[0].width = PR_PT(200);
    spage[0].height = PR_PT(400);
    lines(20, 2);
    s = section(1, PR_SEC_PAGE);        /* 7 */
    s->restart = 1;
    s->page = &spage[1];
    spage[1].first_page = 7;
    strcpy(spage[1].title, "Part");
    lines(30, 2);
    s = section(2, PR_SEC_HERE);        /* its header comes later */
    s->page = &spage[2];
    s->restart = 1;
    spage[2].first_page = 20;
    strcpy(spage[2].title, "Last");
    lines(40, 20);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 5);
    CHECK_EQ(page_of("Whole 1"), 1);
    CHECK_EQ(page_of("Whole 3"), 3);
    CHECK_EQ(page_of("L20."), 3);
    CHECK_EQ(page_of("L30."), 7);
    CHECK_EQ(page_of("Part 7"), 7);
    CHECK_EQ(page_of("L40."), 7);
    CHECK_EQ(page_of("Last 20"), 20);
    CHECK_EQ(page_of("L59."), 20);
    CHECK_EQ(ended_pages, 5);

    /* Another paper cannot go on on the same page. As the first paragraph a
     * section takes the place of the page of the job, with its number. */
    begin();
    s = section(1, PR_SEC_HERE);
    s->page = &spage[0];
    spage[0].first_page = 4;
    lines(10, 1);
    s = section(1, PR_SEC_HERE);
    s->page = &spage[1];
    spage[1].width = PR_PT(300);
    spage[1].left = PR_PT(30);
    lines(20, 1);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(page_of("L10."), 4);
    CHECK_EQ(page_of("L20."), 5);
    CHECK_EQ(x_of("L20."), PR_PT(30));

    /* A page that cannot be. */
    begin();
    s = section(1, PR_SEC_PAGE);
    s->page = &spage[0];
    spage[0].left = PR_PT(390);
    CHECK_EQ(run(), GE_RANGE);
}

static void test_notes(void)
{
    begin();
    section(2, PR_SEC_PAGE);
    lines(10, 2);
    add("caller|n:notea", 1);
    lines(20, 8);
    add("other|n:noteb", 1);
    lines(30, 4);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(pages, 1);
    CHECK_EQ(x_of("caller"), PR_PT(50));
    CHECK(x_of("notea") > PR_PT(50) && x_of("notea") < PR_PT(70));
    CHECK(x_of("noteb") > PR_PT(210) && x_of("noteb") < PR_PT(230));
    CHECK_EQ(y_of("notea"), y_of("noteb"));
    CHECK(y_of("notea") > PR_PT(150));
    /* Two lines less in the column. */
    CHECK_EQ(x_of("L24."), PR_PT(50));
    CHECK_EQ(x_of("L25."), PR_PT(210));

    /* The next section stays above them. */
    begin();
    section(2, PR_SEC_PAGE)->balance = 1;
    lines(10, 1);
    add("caller|n:notea", 1);
    section(1, PR_SEC_HERE);
    lines(20, 9);
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(page_of("L26."), 1);
    CHECK_EQ(page_of("L27."), 2);
}

static void test_rows(void)
{
    PrPara *p;
    u16 i, n;

    /* Header rows come again in each column. */
    begin();
    section(2, PR_SEC_PAGE);
    for (i = 0; i < 15; i++) {
        p = add(i == 0 ? "head" : "cell", 1);
        p->kind = PR_PARA_ROW;
        p->ncols = 1;
        p->header_row = i == 0;
    }
    CHECK_EQ(run(), GE_OK);
    for (i = n = 0; i < nev; i++)
        if (strcmp(txt(i), "head") == 0) {
            CHECK_EQ(ev[i].x, n == 0 ? PR_PT(50) : PR_PT(210));
            n++;
        }
    CHECK_EQ(n, 2);
    CHECK_EQ(pages, 1);

    /* Parts, alignment of columns, rules at the sides only and their
     * thickness. */
    begin();
    p = add("a\tb\tc", 1);
    p->kind = PR_PARA_ROW;
    p->ncols = 3;
    p->rules = 8;
    p->rule_w = 1500;
    p->col_part[1] = 2;
    p->cell_align[2] = 1 + PR_ALIGN_RIGHT;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(ev[0].x, PR_PT(54));
    CHECK_EQ(ev[1].x, PR_PT(129));
    CHECK_EQ(ev[2].x1, PR_PT(346));
    CHECK_EQ(nev, 5);
    CHECK_EQ(ev[3].x, PR_PT(50));
    CHECK_EQ(ev[4].x, PR_PT(350));
    CHECK_EQ(ev[4].size, 1500);

    /* A row that may be split. */
    for (i = 0; i < 2; i++) {
        begin();
        lines(10, 6);
        p = add("mmmmmmmmmmmmmmmmmmmm", 9);
        p->kind = PR_PARA_ROW;
        p->ncols = 1;
        p->row_split = (u8)i;
        CHECK_EQ(run(), GE_OK);
        CHECK_EQ(page_of("mmm"), 2 - i);
    }
}

static void test_kept(void)
{
    static const u8 ctl[] = { 0, PR_WIDOW_TOP, PR_WIDOW_FOOT, PR_WIDOW_ALL };
    static const u8 want[] = { 9, 8, 9, 8 };
    PrPara *p;
    u16 i, k, n;

    /* 10 words of a line each; 9 lines are left, then one. */
    for (k = 0; k < 4; k++) {
        begin();
        lines(10, 1);
        p = add("wwwwwwwwwwwwwwwwwwwwwwwwwwww", 10);
        p->widow_ctl = ctl[k];
        CHECK_EQ(run(), GE_OK);
        for (i = n = 0; i < nev; i++)
            n = (u16)(n + (ev[i].page == 1 && txt(i)[0] == 'w'));
        CHECK_EQ(n, want[k]);
    }
    for (k = 0; k < 4; k++) {   /* one line is left */
        begin();
        lines(10, 9);
        p = add("wwwwwwwwwwwwwwwwwwwwwwwwwwww", 5);
        p->widow_ctl = ctl[k];
        CHECK_EQ(run(), GE_OK);
        CHECK_EQ(page_of("ww"), (ctl[k] & (PR_WIDOW_FOOT | PR_WIDOW_ALL))
                 ? 2 : 1);
    }
    begin();
    lines(10, 6);
    p = add("wwwwwwwwwwwwwwwwwwwwwwwwwwww", 5);
    p->keep_lines = 1;
    CHECK_EQ(run(), GE_OK);
    CHECK_EQ(page_of("ww"), 2);
}

static void test_lines_between(void)
{
    u16 i;

    begin();
    section(2, PR_SEC_PAGE)->line = 700;
    sect[0].balance = 1;
    lines(10, 5);
    CHECK_EQ(run(), GE_OK);
    i = (u16)(nev - 1);
    CHECK_EQ(ev[i].rule, 1);
    CHECK_EQ(ev[i].x, PR_PT(200));
    CHECK_EQ(ev[i].y, PR_PT(40));
    CHECK_EQ(ev[i].y1, PR_PT(76));
    CHECK_EQ(ev[i].size, 700);
}

/* ---- destinations, links, headings ---- */

static PrMark marks[40];
static char mark_text[40][32];
static u16 nmarks, mark_page[40];

static int r_mark(PrOut *o, const PrMark *m)
{
    if (nmarks < 40) {
        marks[nmarks] = *m;
        mark_page[nmarks] = cur_page;
        mark_text[nmarks][0] = 0;
        if (m->text != NULL)
            gus_strlcpy(mark_text[nmarks], (const char *)m->text,
                        (u16)GUS_MIN(m->len + 1, 32));
        nmarks++;
    }
    return GE_OK;
}

static const PrDriverX rec_x = { NULL, r_mark, NULL, NULL };

static int x_begin(PrOut *o)
{
    o->x = &rec_x;
    nmarks = 0;
    return r_begin(o);
}

static const PrDriver rec_marks = {
    "recm", 0, x_begin, r_page, r_text, r_rule, r_end_page, r_end, NULL
};

static void test_marks(void)
{
    PrPara *p;

    begin();
    add("See page |f:page:7| and |f:page:9|.", 1);
    para[0].link = 7;
    section(2, PR_SEC_PAGE);
    lines(10, 12);
    p = add("The  |b:head|n:note|\ting", 1);
    p->outline = 2;
    p->dest = 7;
    CHECK_EQ(run_with(&rec_marks, PR_JOB_TWO_PASS, 3), GE_OK);
    CHECK_EQ(nmarks, 3);
    CHECK_EQ(marks[0].kind, PR_M_LINK);
    CHECK_EQ(marks[0].id, 7);
    CHECK_EQ(marks[0].x0, PR_PT(50));
    CHECK_EQ(marks[0].x1, ev[find(".")].x1);
    CHECK(marks[0].y0 >= PR_PT(40) && marks[0].y1 <= PR_PT(52));
    CHECK_EQ(marks[1].kind, PR_M_DEST);
    CHECK_EQ(mark_page[1], 2);
    CHECK_EQ(marks[1].x0, PR_PT(210));
    CHECK_EQ(marks[1].y0, PR_PT(40 + 24));
    CHECK_EQ(marks[2].kind, PR_M_HEAD);
    CHECK_EQ(marks[2].id, 2);
    CHECK_STR(mark_text[2], "The head ing");
    find("2");                  /* the page, and none for the other one */
    find("?");
}

/* ---- anything ---- */

static u32 seed = 4711;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

static u16 map_n;
static u8 map_page[60];

static int on_line(void *ctx, u16 pg, u32 pa, u32 off)
{
    CHECK(pr_job_column(*(PrJob **)ctx) < PR_SEC_COLS);
    if (map_n < 60 && pa < 60 && map_page[pa] == 0) {
        map_page[pa] = (u8)pg;
        map_n++;
    }
    return 0;
}

static int run_map(void)
{
    PrSource src;
    TSrc ts;
    PrJob *j;
    int err;

    map_n = 0;
    memset(map_page, 0, sizeof map_page);
    ts_init(&src, &ts, para, npara);
    err = pr_map_begin(&j, &src, &page, on_line, &j);
    if (err != GE_OK)
        return err;
    while ((err = pr_job_step(j, 5)) == GE_BUSY)
        ;
    pr_job_end(j);
    return err;
}

/* What each paragraph has in it, and nothing else. */
static const char names[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!#$%&*+/=@";

static void random_doc(int big)
{
    static const char *const more[] = {
        "|b:bold text| x", "|n:a footnote with words", "\ttab", "", "",
        " iiiiii mmmmmm"
    };
    static char words[40][60];
    u16 i, n = (u16)(3 + rnd(30));
    PrSection *s;
    PrPara *p;

    begin();
    page.height = PR_PT(130 + rnd(250));
    for (i = 0; i < n && npara < 34; i++) {
        if (rnd(6) == 0 && nsect < 7) {
            s = section(rnd(4), rnd(4));
            s->balance = (u8)rnd(2);
            s->line = rnd(2) * 500L;
            s->gutter = rnd(2) * PR_PT(12);
            if (rnd(4) == 0) {
                s->page = &spage[nsect - 1];
                spage[nsect - 1].left += rnd(20) * 1000L;
                spage[nsect - 1].height += rnd(2) * 40000L;
            }
            continue;
        }
        gus_fmt(words[i], 60, "%c%s", names[npara], more[rnd(6)]);
        p = add(words[i], (u16)(1 + (rnd(3) == 0 ? rnd(big ? 30 : 9) : rnd(4))));
        p->align = (u8)rnd(4);
        p->widow_ctl = (u8)rnd(5);
        p->keep_next = rnd(5) == 0;
        p->keep_lines = rnd(5) == 0;
        p->break_before = (u8)(rnd(14) == 0 ? 1 + rnd(2) : 0);
        p->size = PR_PT(6) + rnd(12) * 500L;
        p->leading = p->size + rnd(3) * 1000L;
        p->space_before = rnd(3) * 4000L;
        if (rnd(4) == 0) {
            p->kind = PR_PARA_ROW;
            p->ncols = (u8)(1 + rnd(3));
            p->rules = (u8)rnd(16);
            p->header_row = rnd(3) == 0;
            p->row_split = (u8)rnd(2);
        }
    }
}

/* The event of the first text of paragraph k. */
static u16 first_of(u16 k)
{
    u16 i;

    for (i = 0; i < nev; i++)
        if (!ev[i].rule && strchr(txt(i), names[k]) != NULL)
            break;
    return i;
}

static void test_random(void)
{
#ifdef GUS_HOST
    int rounds = 6000;
#else
    int rounds = 12;
#endif
    long before = gt_fails;
    u16 i, k, last;
    int r, err, big;

    for (r = 0; r < rounds && gt_fails == before; r++) {
        big = rnd(4) > 0;
        random_doc(big);
        err = run_with(rnd(4) == 0 ? &rec_fixed : &rec_drv,
                       rnd(2) ? PR_JOB_TWO_PASS : 0, (u16)(1 + rnd(9)));
        if (err == GE_TOOBIG && (nev >= MAX_EV - 1 ||
                                 nstore > TEXT_CAP - 600))
            continue;           /* more than the recorder holds */
        CHECK_EQ(err, GE_OK);
        CHECK_EQ(ended_pages, pages);
        for (i = 0; i < nev; i++) {
            CHECK(ev[i].y >= PR_PT(36));
            CHECK(ev[i].rule || ev[i].x < PR_PT(360));
            CHECK(ev[i].y <= page.height + PR_PT(40) - page.bottom);
        }
        /* Every paragraph begins once and after the one before it. */
        last = 0;
        for (k = 0; k < npara; k++) {
            if (para[k].p.kind == PR_PARA_SECTION)
                continue;
            i = first_of(k);
            CHECK(i < nev && i >= last);
            last = i;
        }
        if (!big && gt_fails == before) {
            /* The page map has the same pages, unless the queue was full of
             * lines that belong together. */
            CHECK_EQ(run_with(&rec_drv, 0, 7), GE_OK);
            CHECK_EQ(run_map(), GE_OK);
            for (k = 0; k < npara; k++)
                if (para[k].p.kind != PR_PARA_SECTION)
                    CHECK_EQ(map_page[k], (u8)ev[first_of(k)].page);
        }
        if (gt_fails != before)
            printf("round %d\n", r);
    }
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(140000UL, 60000UL, 256), GE_OK);
    GT_RUN(test_columns);
    GT_RUN(test_breaks);
    GT_RUN(test_here);
    GT_RUN(test_pages);
    GT_RUN(test_notes);
    GT_RUN(test_rows);
    GT_RUN(test_kept);
    GT_RUN(test_lines_between);
    GT_RUN(test_marks);
    GT_RUN(test_random);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
