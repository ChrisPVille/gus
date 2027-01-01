/* t_print.c -- font metrics, page setup and the drivers of the print core. */
#include "gtest.h"
#include "t_prsrc.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "pr_int.h"

#define OUT_CAP 16000U

static u8 out[OUT_CAP + 1];
static TPara para[8];
static u16 npara;
static PrPage page;
static u16 pages;

static void test_metrics(void)
{
    int f, c;

    CHECK_EQ(pr_char_width(PR_TIMES, 'A'), 722);
    CHECK_EQ(pr_char_width(PR_TIMES, ' '), 250);
    CHECK_EQ(pr_char_width(PR_TIMES, 39), 180);
    CHECK_EQ(pr_char_width(PR_TIMES, 96), 333);
    CHECK_EQ(pr_char_width(PR_TIMES, '~'), 541);
    CHECK_EQ(pr_char_width(PR_TIMES, 200), 611);
    CHECK_EQ(pr_char_width(PR_TIMES, 9), 250);
    CHECK_EQ(pr_char_width(PR_HELV, 'A'), 667);
    CHECK_EQ(pr_char_width(PR_HELV, 39), 191);
    CHECK_EQ(pr_char_width(PR_HELV + PR_F_BOLD, 'A'), 722);
    CHECK_EQ(pr_char_width(PR_SYMBOL, 'a'), 631);
    for (f = PR_COURIER; f < PR_COURIER + 4; f++)
        for (c = 32; c < 127; c++)
            CHECK_EQ(pr_char_width(f, (u8)c), 600);
    CHECK_STR(pr_font_name(PR_TIMES), "Times-Roman");
    CHECK_STR(pr_font_name(PR_TIMES + PR_F_BOLD + PR_F_ITALIC),
              "Times-BoldItalic");
    CHECK_STR(pr_font_name(PR_HELV + PR_F_ITALIC), "Helvetica-Oblique");
    CHECK_STR(pr_font_name(PR_SYMBOL), "Symbol");
    CHECK_EQ(pr_text_width(PR_TIMES, PR_PT(10), (const u8 *)"A A", 3),
             16940);
    CHECK_EQ(pr_text_width(PR_TIMES, 10500, (const u8 *)"A", 1), 7581);
    memset(out, 'W', 5000);     /* sums beyond 65,535 */
    CHECK_EQ(pr_text_width(PR_TIMES, PR_PT(12), out, 5000), 56640000L);
    CHECK(pr_font_ascent(PR_TIMES) > 600 && pr_font_ascent(PR_TIMES) < 750);
    CHECK(pr_font_descent(PR_HELV) > 180 && pr_font_descent(PR_HELV) < 250);
}

/* ---- page setup ---- */

static void round_trip(const char *spec, const char *canon, int unknown)
{
    char buf[160];
    PrPage q;

    CHECK_EQ(pr_page_parse(&page, spec), unknown);
    pr_page_format(&page, buf, sizeof buf);
    CHECK_STR(buf, canon);
    CHECK_EQ(pr_page_parse(&q, buf), 0);
    CHECK_MEM(&q, &page, sizeof q);
}

static void test_page(void)
{
    char buf[8];

    CHECK_EQ(pr_page_default(&page, "letter"), GE_OK);
    CHECK_EQ(page.width, 612000L);
    CHECK_EQ(page.height, 792000L);
    CHECK_EQ(pr_page_default(&page, "foolscap"), GE_NOTFOUND);
    CHECK_EQ(page.width, 595276L);
    CHECK_EQ(page.top, 70875L);
    CHECK_STR(page.footer[1], "&p");
    CHECK_EQ(page.footer_size, 10000);

    round_trip("", "a4 margins=25mm", 0);
    round_trip("  A5   margins=12.5mm ", "a5 margins=12.5mm", 0);
    round_trip("letter landscape top=1in bottom=20mm left=30mm",
               "letter landscape top=1in bottom=20mm left=30mm right=25mm",
               0);
    CHECK_EQ(page.width, 792000L);
    CHECK_EQ(page.height, 612000L);
    CHECK_EQ(page.landscape, 1);
    CHECK_EQ(page.top, 72000L);
    round_trip("landscape legal wibble x=3 top=9 right=1.5in left=10.125pt "
               "margins= averyveryveryveryveryverylongword=1",
               "legal landscape top=25mm bottom=25mm left=10.125pt "
               "right=1.5in", 5);
    round_trip("width=300pt height=400pt header=10mm footer=0.5in first=3",
               "a4 width=300pt height=400pt margins=25mm header=10mm "
               "footer=0.5in first=3", 0);
    CHECK_EQ(page.first_page, 3);
    CHECK_EQ(pr_page_parse(&page, "top=99999999999mm top=-3mm first=x "
                                  "first= width=1mm"), 5);
    CHECK_EQ(page.top, 70875L);
    pr_page_format(&page, buf, sizeof buf);     /* cut, but terminated */
    CHECK_STR(buf, "a4 marg");
}

static void check_fix(PrLen v, const char *want)
{
    char buf[20];

    buf[pr_fix(buf, v)] = 0;
    CHECK_STR(buf, want);
}

static void test_fix(void)
{
    check_fix(0, "0");
    check_fix(5, "0.005");
    check_fix(50, "0.05");
    check_fix(999, "0.999");
    check_fix(-1500, "-1.5");
    check_fix(10000, "10");
    check_fix(65536L, "65.536");
    check_fix(100020L, "100.02");
    check_fix(1190550L, "1190.55");
    check_fix(14400000L, "14400");
    check_fix(-2000001L, "-2000.001");
}

/* ---- drivers ---- */

static PrPara *add(const char *text, u16 rep)
{
    return &ts_para(&para[npara++], text, rep)->p;
}

/* Prints the paragraphs into out[]; returns the number of bytes. */
static u16 print(const PrDriver *drv, int flags)
{
    PrSource src;
    TSrc ts;
    IoWr w;
    u32 used = mem_used();

    ts_init(&src, &ts, para, npara);
    io_wr_mem(&w, out, OUT_CAP);
    CHECK_EQ(pr_print(&src, &page, drv, &w, NULL, flags, &pages), GE_OK);
    CHECK_EQ(mem_used(), used);
    out[w.len] = 0;
    return w.len;
}

static int has(const char *s)
{
    return gus_strstr((const char *)out, s, 0) != NULL;
}

static u16 count(const char *s)
{
    const char *p = (const char *)out;
    u16 n = 0;

    while ((p = gus_strstr(p, s, 0)) != NULL) {
        n++;
        p++;
    }
    return n;
}

static void sample(void)
{
    u16 i;

    npara = 0;
    pr_page_default(&page, "a4");
    strcpy(page.title, "Tests (all)");
    add("Head(ing) \\ 'x' `y`", 1)->font = PR_HELV + PR_F_BOLD;
    add("item|n:A note", 1)->indent_left = PR_PT(18);
    para[1].p.indent_first = PR_PT(-18);
    strcpy(para[1].p.marker, "\x95");
    add("u:under", 1)->leading = PR_PT(30);
    for (i = 0; i < 2; i++)
        add("second page", 1)->break_before = 1;
}

static void test_ps(void)
{
    u16 n;

    sample();
    n = print(&pr_drv_ps, 0);
    CHECK_EQ(pages, 3);
    CHECK(strncmp((const char *)out, "%!PS-Adobe-3.0\n", 15) == 0);
    CHECK(strcmp((const char *)out + n - 6, "%%EOF\n") == 0);
    CHECK(has("%%Title: Tests (all)\n"));
    CHECK(has("%%BoundingBox: 0 0 595 842\n"));
    CHECK(has("%%Orientation: Portrait\n"));
    CHECK(has("%%Trailer\n%%Pages: 3\n"));
    CHECK(has("%%Page: 3 3\n"));
    CHECK_EQ(count("showpage\n"), 3);
    CHECK(has("%%DocumentNeededResources: font Times-Roman\n"
              "%%+ font Helvetica-Bold\n%%EOF"));
    CHECK(has("10 5 F\n"));
    CHECK(has("(Head\\(ing\\) \\\\ 'x' `y`)70.875 T\n"));
    CHECK(has("(\\225)70.875 T\n"));
    CHECK(has(" 0.5 R\n"));             /* rule and underline */
    /* First baseline: 841.89 - 70.875 - (12 - 9.47) / 2 - 7.29. */
    CHECK(has("\n762.46 Y\n"));

    page.landscape = 1;
    page.width = 841890L;
    page.height = 595276L;
    print(&pr_drv_ps, 0);
    CHECK(has("%%BoundingBox: 0 0 595 842\n"));
    CHECK(has("%%Orientation: Landscape\n"));
    CHECK(has("90 rotate 0 -595.276 translate\n"));
}

/* Number at p, after n bytes. */
static u32 num_at(const char *p)
{
    i32 v = 0;

    gus_atoi(p, &v);
    return (u32)v;
}

static void test_pdf(void)
{
    const char *s = (const char *)out, *p, *q;
    char want[16];
    u16 n, i, size;
    u32 off, len;

    sample();
    pr_compress = 0;            /* t_pr_file.c has it with 1 */
    n = print(&pr_drv_pdf, 0);
    CHECK_EQ(pages, 3);
    CHECK(strncmp(s, "%PDF-1.4\n", 9) == 0);
    CHECK(strcmp(s + n - 6, "%%EOF\n") == 0);
    CHECK(has("/Type/Pages/Count 3/"));
    CHECK(has("/MediaBox[0 0 595.276 841.89 ]"));
    CHECK(has("/Kids[18 0 R 21 0 R 24 0 R ]"));
    CHECK(has("<</Title(Tests \\(all\\))/Creator(GUS " GUS_VERSION_STR
              ")/Producer(GUS " GUS_VERSION_STR ")>>"));
    CHECK(has("/BaseFont/Helvetica-Bold/Encoding/WinAnsiEncoding"));
    CHECK(!has("/BaseFont/Courier/"));
    CHECK(has("(\\225)Tj"));

    p = gus_strstr(s, "startxref\n", 0);
    CHECK(p != NULL);
    if (p == NULL)
        return;
    off = num_at(p + 10);
    CHECK(off < n);
    p = s + (u16)off;
    CHECK(strncmp(p, "xref\n0 27\n0000000000 65535 f \n", 30) == 0);
    q = gus_strstr(s, "/Size ", 0);
    size = q != NULL ? (u16)num_at(q + 6) : 0;
    CHECK_EQ(size, 27);
    p += 10;
    for (i = 1; i < size; i++) {
        q = p + 20 * i;
        CHECK(q[18] == ' ' && q[19] == '\n');
        if (q[17] == 'f')
            continue;
        off = num_at(q);
        CHECK(off > 0 && off < n);
        gus_fmt(want, sizeof want, "%u 0 obj\n", (unsigned)i);
        CHECK(strncmp(s + (u16)off, want, strlen(want)) == 0);
    }
    /* The length object of the first page. */
    p = gus_strstr(s, "stream\n", 0) + 7;
    q = gus_strstr(p, "endstream", 0);
    len = num_at(gus_strstr(s, "20 0 obj\n", 0) + 9);
    CHECK_EQ(q - p, len);
}

/* Walks over PCL output: 1 if every escape sequence is complete, a font and
 * a place come before any text and text does not run backwards on its
 * baseline. Counts pages. */
static int pcl_ok(const u8 *p, const u8 *end, u16 *forms)
{
    i32 x = -1, y = -1, last = -1, v;
    int font = 0, set = 0;
    u8 group;

    *forms = 0;
    while (p < end) {
        if (*p == '\f') {
            ++*forms;
            x = y = last = -1;
            p++;
        } else if (*p >= 32) {
            if (!font || !set || x < 0 || y < 0 || x < last)
                return 0;
            last = x;
            while (p < end && *p >= 32)
                p++;
        } else if (*p++ != 27) {
            return 0;
        } else if (*p == 'E') {
            p++;
        } else if (*p == '(' && gus_isdigit(p[1])) {
            for (p++; gus_isdigit(*p); p++)
                ;
            set = *p++ == 'U';
        } else {
            if (*p != '&' && *p != '(' && *p != '*')
                return 0;
            group = p[1];
            if (!gus_islower(group))
                return 0;
            p += 2;
            do {
                if (!gus_isdigit(*p))
                    return 0;
                for (v = 0; gus_isdigit(*p); p++)
                    v = v * 10 + (*p - '0');
                if (*p == '.')
                    for (p++; gus_isdigit(*p); p++)
                        ;
                if (!gus_isalpha(*p))
                    return 0;
                if (group == 'a' && gus_tolower(*p) == 'h')
                    x = v;
                if (group == 'a' && *p == 'V') {
                    if (v != y)
                        last = -1;
                    y = v;
                }
                if (group == 's' && *p == 'T')
                    font = 1;
            } while (gus_islower(*p++));
        }
    }
    return 1;
}

static void test_pcl(void)
{
    u16 n, forms, crc;

    sample();
    n = print(&pr_drv_pcl, 0);
    CHECK_EQ(pages, 3);
    CHECK(strncmp((const char *)out, "\033E\033&l26a0o0e0L", 14) == 0);
    CHECK(strcmp((const char *)out + n - 3, "\f\033E") == 0);
    CHECK(pcl_ok(out, out + n, &forms));
    CHECK_EQ(forms, 3);
    CHECK(has("\033(19U\033(s1p10v0s3b16602T"));      /* Arial bold */
    CHECK(has("\033(s1p10v0s0b16901T"));              /* Times New Roman */
    /* The first place: 70.875 pt less the 17.04 pt of the logical page, and
     * 79.43 pt from the top. */
    CHECK(has("\033&a538h794VHead(ing) \\ 'x' `y`"));
    CHECK(has("V\225\033&a"));
    CHECK(has("h5v0P"));                /* rule and underline */
    crc = gus_crc16(0xFFFF, out, n);
    printf("  PCL: %u bytes, CRC %04x\n", (unsigned)n, (unsigned)crc);
    CHECK_EQ(crc, 0x7e1f);              /* the same on all targets */

    para[2].p.font = PR_COURIER + PR_F_ITALIC;
    para[2].p.size = PR_PT(12);
    para[3].p.font = PR_SYMBOL;
    page.landscape = 1;
    page.width = 792000L;
    page.height = 612000L;
    page.copies = 12;
    n = print(&pr_drv_pcl, 0);
    CHECK(strncmp((const char *)out, "\033E\033&l12x2a1o0e0L", 16) == 0);
    CHECK(has("\033(s0p10h1s0b4099T"));
    CHECK(has("\033(19M\033(s1p10v0s0b16686T"));
    page.width = PR_INCH(9);            /* no known paper: the tray's */
    page.copies = 0;
    n = print(&pr_drv_pcl, 0);
    CHECK(strncmp((const char *)out, "\033E\033&l1o0e0L", 11) == 0);
    page.copies = 2;
    print(&pr_drv_ps, 0);
    CHECK(has("/#copies 2 def\n%%EndSetup\n"));
}

static void test_text(void)
{
    PrPara *p;
    char *second;
    u8 i;

    npara = 0;
    pr_page_default(&page, "a4");
    page.width = 40 * 7200L;
    page.height = 14 * 12000L;
    page.left = 2 * 7200L;
    page.right = 3 * 7200L;
    page.top = 24000;
    page.bottom = 24000;
    page.header_y = 12000 - 1;
    page.footer_y = 1000;
    strcpy(page.header[0], "Head");
    add("Plain |b:bold| and |u:under line|.", 1);
    p = add("Item text that is wrapped here.", 1);
    p->indent_left = PR_PT(20);
    p->indent_first = PR_PT(-20);
    p->space_before = PR_PT(8);
    strcpy(p->marker, "\x95");
    for (i = 0; i < 2; i++) {
        p = add(i == 0 ? "A\tB" : "one two three four\tx", 1);
        p->kind = PR_PARA_ROW;
        p->ncols = 2;
        p->rules = 7;
        p->col_width[1] = 10 * 7200L;
    }
    add("s:gone| note|n:The note.", 1)->break_before = 1;
    print(&pr_drv_text, 0);
    CHECK_EQ(pages, 2);
    second = strchr((char *)out, '\f');
    CHECK(second != NULL);
    if (second == NULL)
        return;
    *second++ = 0;
    CHECK_STR((const char *)out,
        "  Head\r\n"
        "\r\n"
        "  Plain bold and under line.\r"
        "        bold\r"
        "                 __________\r\n"
        "\r\n"
        "  *  Item text that is wrapped here.\r\n"
        "  -----------------------------------\r\n"
        "  |A                       |B        |\r\n"
        "  -----------------------------------\r\n"
        "  |one two three four      |x        |\r\n"
        "  -----------------------------------\r\n"
        "\r\n\r\n\r\n"
        "                   1\r\n");
    CHECK_STR(second,
        "  Head\r\n"
        "\r\n"
        "  gone note[1]\r"
        "  ----\r\n"
        "\r\n\r\n\r\n\r\n\r\n\r\n\r\n"
        "  --------------------\r\n"
        "  [1] The note.\r\n"
        "\r\n"
        "                   2\r\n");
}

static void test_cells(void)
{
    static u8 ch[80 * 70], attr[80 * 70];
    PrCells c;
    PrSource src;
    TSrc ts;
    PrPara *p;
    u16 i, row;

    npara = 0;
    pr_page_default(&page, "a4");
    add("first page", 1);
    add("b:Bold| and |u:more", 1)->break_before = 1;
    add("mmmmmmmm iiiiiiiiiiii iiiiiiiii", 5)->align = PR_ALIGN_JUSTIFY;
    p = add("a\tb", 1);
    p->kind = PR_PARA_ROW;
    p->ncols = 2;
    p->rules = 7;
    memset(&c, 0, sizeof c);
    c.want_page = 2;
    c.cols = 80;
    c.rows = 70;
    c.ch = ch;
    c.attr = attr;
    ts_init(&src, &ts, para, npara);
    CHECK_EQ(pr_print(&src, &page, &pr_drv_cells, NULL, &c, 0, &pages),
             GE_OK);
    CHECK_EQ(pages, 2);
    /* Baseline at 70.9 + 8.5 of 842 points, x = 70.9 of 595. */
    row = 6;
    CHECK_MEM(ch + row * 80, "         Bold and more                ", 38);
    CHECK_EQ(attr[row * 80 + 9], PR_R_BOLD);
    CHECK_EQ(attr[row * 80 + 14], 0);
    CHECK_EQ(attr[row * 80 + 18], PR_R_UNDER);
    CHECK_EQ(attr[row * 80 + 22], 0);
    /* Words stay apart although they are wider than on paper. */
    row++;
    CHECK_MEM(ch + row * 80 + 9, "mmmmmmmm iiiiiiiiiiii iiiiiiiii mmm", 35);
    for (i = 0; i < sizeof ch; i++)
        CHECK(ch[i] >= 32 && ch[i] < 127);
    CHECK(memchr(ch, '|', sizeof ch) != NULL);
}

/* A change bar stands beside the text of its line and nowhere else, wherever
 * on the page the line is. */
static void test_cell_bars(void)
{
    static u8 ch[80 * 80];
    PrCells c;
    PrSource src;
    TSrc ts;
    u16 row, bars;
    int i, k;

    for (i = 0; i < 24; i++) {
        npara = 0;
        pr_page_default(&page, "a4");
        page.top += PR_PT(i);
        page.footer[1][0] = 0;
        for (k = 0; k < 8; k++)
            add(k % 3 ? "c:XXXX" : "XXXX", 1);
        memset(&c, 0, sizeof c);
        c.want_page = 1;
        c.cols = 80;
        c.rows = 80;
        c.ch = ch;
        ts_init(&src, &ts, para, npara);
        CHECK_EQ(pr_print(&src, &page, &pr_drv_cells, NULL, &c, 0, &pages),
                 GE_OK);
        for (row = bars = 0; row < c.rows; row++)
            if (memchr(ch + row * 80, '|', 80) != NULL) {
                bars++;
                CHECK(memchr(ch + row * 80, 'X', 80) != NULL);
            }
        CHECK_EQ(bars, 5);
    }
}

/* A module that calls the driver itself. */
static void test_direct(void)
{
    static const PrDriver *const drvs[] = { &pr_drv_pdf, &pr_drv_text };
    PrOut o;
    IoWr w;
    u32 used = mem_used();
    u16 i;

    pr_compress = 0;
    pr_page_default(&page, "a4");
    strcpy(page.title, "Deck");
    strcpy(page.header[0], "&t");
    strcpy(page.footer[1], "");
    strcpy(page.footer[2], "&p of &P");
    for (i = 0; i < GUS_COUNT(drvs); i++) {
        memset(&o, 0, sizeof o);
        io_wr_mem(&w, out, OUT_CAP);
        o.drv = drvs[i];
        o.page = &page;
        o.w = &w;
        CHECK_EQ(o.drv->begin_doc(&o), GE_OK);
        CHECK_EQ(o.drv->begin_page(&o, 1), GE_OK);
        CHECK_EQ(pr_draw_parts(&o, 0, 1, 3), GE_OK);
        CHECK_EQ(pr_draw_parts(&o, 1, 1, 3), GE_OK);
        CHECK_EQ(o.drv->end_page(&o), GE_OK);
        CHECK_EQ(o.drv->end_doc(&o, 1), GE_OK);
        pr_out_free(&o);
        out[w.len] = 0;
        CHECK_EQ(mem_used(), used);
        CHECK(has("Deck") && has("1 of 3"));
    }
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(100000UL, 60000UL, 256), GE_OK);
    GT_RUN(test_metrics);
    GT_RUN(test_page);
    GT_RUN(test_fix);
    GT_RUN(test_ps);
    GT_RUN(test_pdf);
    GT_RUN(test_pcl);
    GT_RUN(test_text);
    GT_RUN(test_cells);
    GT_RUN(test_cell_bars);
    GT_RUN(test_direct);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
