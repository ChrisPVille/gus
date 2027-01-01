/* t_chart.c -- charts: the description, the axis, cells and vectors. The
 * pictures are compared with files on the host and by checksum everywhere:
 * every target has to draw the same. */
#include "gtest.h"
#include "ch_int.h"
#include "pr_int.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "scr_int.h"
#include <stdlib.h>

/* ================= data ================= */

#define GAP "-"
static const char *const *cells;    /* [series][point] */
static const char *const *xs;
static int npoints, nudge;          /* nudge: units in the last place */

static int t_value(void *ctx, u8 s, u16 i, FmNum *v)
{
    const char *t = s == CH_X ? xs[i] : cells[s * npoints + (int)i];
    i32 k;

    (void)ctx;
    if (*t == '-' && t[1] == 0)
        return 0;
    CHECK(fm_num_parse(t, (u16)strlen(t), v) > 0);
    if (nudge && v->hi) {
        k = (i32)((i + s) % 9) - 4;
        k = nudge > 0 ? k : -k;
        if (k < 0 && v->lo < (u32)-k)
            v->hi--;
        else if (k > 0 && v->lo + (u32)k < v->lo)
            v->hi++;
        v->lo += (u32)k;
    }
    return 1;
}

static void t_label(void *ctx, u16 i, char *buf, u16 size)
{
    static const char *const month[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct",
        "Nov", "December"
    };

    (void)ctx;
    if (i < 12)
        gus_strlcpy(buf, month[i], size);
}

static void t_name(void *ctx, u8 s, char *buf, u16 size)
{
    static const char *const name[] = { "North", "South", "Overseas", "" };

    (void)ctx;
    if (s < 4)
        gus_strlcpy(buf, name[s], size);
}

static ChData data = { NULL, 0, 0, t_value, t_label, t_name };

static const char *const months[36] = {
    "120", "95.5", "130", "145", "160", "171", "165", "150", "140", "122",
    "100", "210",
    "80", "85", "82", "90", "100", "105", "120", "118", GAP, "95", "90",
    "130",
    "20", "25", "33", "41", "38", "50", "62", "60", "44", "31", "27", "75"
};
static const char *const loss[8] = {
    "5.5", "-3.25", "1", "4", "-1.5", "-2", "0", "2.5"
};
static const char *const share[14] = {
    "45", "25", "12", "8", "-3", "5", "0", "5", "1", "1", "1", "1", "1", "1"
};
static const char *const sx[10] = {
    "0.1", "0.4", "0.5", "0.9", "1.3", "1.5", "1.75", "2", "2.6", "3.1"
};
static const char *const sy[10] = {
    "1000", "1100", "1400", "1380", "1500", "1700", GAP, "1650", "2000",
    "1990"
};

static void use(const char *const *v, int points, int series)
{
    cells = v;
    npoints = points;
    data.points = (u16)points;
    data.series = (u8)series;
}

static void desc(ChDesc *d, const char *text)
{
    char key[16], val[80];

    ch_desc_init(d);
    while (ch_next(&text, key, sizeof key, val, sizeof val) == 1)
        CHECK_EQ(ch_desc_set(d, key, val), 1);
}

/* ================= description ================= */

static void test_desc(void)
{
    static const char all[] = "kind=line title=\"Sales \"\"net\"\" 2026\" "
        "xtitle=Month ytitle=\"1000 EUR\" format=#,##0.0 min=-5 max=1.5E+300 "
        "step=0.1 legend=no";
    ChDesc d, e;
    char buf[CH_LINE], key[8], val[8];
    const char *s;

    desc(&d, all);
    CHECK_EQ(d.kind, CH_LINES);
    CHECK_STR(d.title, "Sales \"net\" 2026");
    CHECK_EQ(d.flags, CH_F_MIN | CH_F_MAX | CH_F_STEP);
    buf[0] = 0;
    CHECK_EQ(ch_desc_put(&d, buf, sizeof buf), GE_OK);
    desc(&e, buf);
    CHECK_MEM(&d, &e, sizeof d);
    CHECK_EQ(ch_desc_put(&d, buf, 40), GE_TOOBIG);
    CHECK_EQ(ch_desc_set(&d, "range", "A1:B2"), 0);
    CHECK_EQ(ch_desc_set(&d, "kind", "radar"), GE_RANGE);
    CHECK_EQ(ch_desc_set(&d, "step", "-1"), GE_RANGE);
    CHECK_EQ(ch_desc_set(&d, "min", "low"), GE_RANGE);
    CHECK_EQ(ch_desc_set(&d, "min", ""), 1);
    CHECK_EQ(d.flags & CH_F_MIN, 0);
    CHECK_EQ(ch_desc_set(&d, "format", "\"open"), GE_RANGE);
    s = "a=\"open";
    CHECK_EQ(ch_next(&s, key, sizeof key, val, sizeof val), GE_FORMAT);
    s = "word";
    CHECK_EQ(ch_next(&s, key, sizeof key, val, sizeof val), GE_FORMAT);
    s = "  a=123456789 b=\"\" ";
    CHECK_EQ(ch_next(&s, key, sizeof key, val, sizeof val), GE_TOOBIG);
    CHECK_EQ(ch_next(&s, key, sizeof key, val, sizeof val), 1);
    CHECK_STR(key, "b");
    CHECK_STR(val, "");
    CHECK_EQ(ch_next(&s, key, sizeof key, val, sizeof val), 0);
    /* The longest there is fits. */
    ch_desc_init(&d);
    memset(d.title, '"', sizeof d.title - 1);
    memset(d.xtitle, '"', sizeof d.xtitle - 1);
    memset(d.ytitle, '"', sizeof d.ytitle - 1);
    buf[0] = 0;
    CHECK_EQ(ch_desc_put(&d, buf, sizeof buf), GE_OK);
}

/* ================= axis ================= */

static void num(FmNum *n, const char *s)
{
    CHECK(fm_num_parse(s, (u16)strlen(s), n) > 0);
}

static const char *ticks(const char *lo, const char *hi, const char *scale,
                         int zero, int most)
{
    static char buf[200];
    char one[24];
    ChAxis a;
    ChDesc d;
    FmNum l, h;
    int k, rc;

    num(&l, lo);
    num(&h, hi);
    desc(&d, scale);
    rc = ch_axis(&a, &l, &h, &d, zero, most, 100);
    if (rc != GE_OK)
        return "none";
    buf[0] = 0;
    for (k = 0; k < a.count && k < 14; k++) {
        ch_tick(&a, k, "", NULL, one, sizeof one);
        if (k)
            gus_strlcat(buf, " ", sizeof buf);
        gus_strlcat(buf, one, sizeof buf);
    }
    return buf;
}

static void test_axis(void)
{
    ChAxis a;
    FmNum l, h, v;

    CHECK_STR(ticks("0", "100", "", 1, 5), "0 20 40 60 80 100");
    CHECK_STR(ticks("0", "100", "", 1, 4), "0 50 100");
    CHECK_STR(ticks("0", "100.000000000001", "", 1, 5), "0 20 40 60 80 100");
    CHECK_STR(ticks("3", "97", "", 1, 5), "0 20 40 60 80 100");
    CHECK_STR(ticks("0", "0.3", "", 1, 3), "0.0 0.1 0.2 0.3");
    CHECK_STR(ticks("-3.25", "5.5", "", 1, 5), "-4 -2 0 2 4 6");
    CHECK_STR(ticks("50", "60", "", 0, 6), "0 10 20 30 40 50 60");
    CHECK_STR(ticks("51", "60", "", 0, 5), "50 52 54 56 58 60");
    CHECK_STR(ticks("-60", "-51", "", 0, 5), "-60 -58 -56 -54 -52 -50");
    CHECK_STR(ticks("-60", "-51", "", 1, 3), "-60 -40 -20 0");
    CHECK_STR(ticks("7", "7", "", 0, 4), "0 2 4 6 8");
    CHECK_STR(ticks("-7", "-7", "", 0, 4), "-8 -6 -4 -2 0");
    CHECK_STR(ticks("0", "0", "", 0, 2), "0.0 0.5 1.0");
    CHECK_STR(ticks("1.5E+300", "2E+300", "step=1E+300", 1, 2),
              "0 1E+300 2E+300");
    CHECK_STR(ticks("1E-200", "4E-200", "min=0", 1, 2), "0 2E-200 4E-200");
    CHECK_STR(ticks("-1.7E+308", "1.7E+308", "", 1, 5), "none");
    /* numbers so large that a small step would be lost */
    CHECK(strcmp(ticks("1000000000000000", "1000000000000001", "", 0, 5),
                 "none") != 0);
    /* a scale of the user's */
    CHECK_STR(ticks("3", "97", "min=10 max=90", 1, 4), "20 40 60 80");
    CHECK_STR(ticks("3", "97", "step=25", 1, 5), "0 25 50 75 100");
    CHECK_STR(ticks("3", "97", "step=0.5", 1, 5), "0 20 40 60 80 100");
    CHECK_STR(ticks("3", "97", "min=90 max=10", 1, 5), "0 20 40 60 80 100");
    CHECK_STR(ticks("3", "7", "min=10", 1, 5), "10 12 14 16 18 20");
    CHECK_STR(ticks("3", "7", "max=2", 0, 4), "0.0 0.5 1.0 1.5 2.0");

    num(&l, "0");
    num(&h, "8");
    CHECK_EQ(ch_axis(&a, &l, &h, NULL, 1, 4, 20), GE_OK);
    num(&v, "1");               /* 2.5: up, also a hair below */
    CHECK_EQ(ch_axis_at(&a, &v), 3);
    num(&v, "0.99999999999999");
    CHECK_EQ(ch_axis_at(&a, &v), 3);
    num(&v, "-1");
    CHECK_EQ(ch_axis_at(&a, &v), 0);
    CHECK_EQ(ch_axis_in(&a, &v), 0);
    num(&v, "1E+300");
    CHECK_EQ(ch_axis_at(&a, &v), 20);
    CHECK_EQ(ch_axis_in(&a, &v), 0);
    num(&v, "8.00000000000001");
    CHECK_EQ(ch_axis_in(&a, &v), 1);
}

static void test_angle(void)
{
    i32 d;
    int a, x, y;

    CHECK_EQ(ch_angle(0, -5), 0);
    CHECK_EQ(ch_angle(5, 0), 0x4000);
    CHECK_EQ(ch_angle(0, 5), 0x8000U);
    CHECK_EQ(ch_angle(-5, 0), 0xC000U);
    CHECK_EQ(ch_angle(7, -7), 0x2000);
    CHECK_EQ(ch_sin(0x4000), 16384);
    CHECK_EQ(ch_sin(0xC000U), -16384);
    for (a = 0; a < 256; a++) {
        x = ch_sin((u16)(a * 256U)) / 16;
        y = -ch_sin((u16)(a * 256U + 0x4000U)) / 16;
        d = (i32)ch_angle((i16)x, (i16)y) - a * 256L;
        if (d > 32768L)
            d -= 65536L;
        CHECK(d < 60 && d > -60);
    }
}

/* ================= pictures ================= */

static u8 ch[80 * 25], look[80 * 25];
static ChCanvas canvas = { 80, 25, NULL, NULL };
static ChDraw draw;
static char text[80 * 25 * 2 + 200];

static u32 crc_of(const void *p, u16 n)
{
    return gus_crc32(0, p, n);
}

/* Compares text with a file of tests/screens, or writes it. */
static void golden(const char *name, const char *is, u16 n)
{
#ifdef GUS_HOST
    const char *top = getenv("GUS_TOP");
    static char file[16000];
    char path[GUS_PATH_MAX];
    FILE *f;
    size_t k;

    if (top == NULL)
        return;
    gus_fmt(path, sizeof path, "%s/tests/screens/%s", top, name);
    if (getenv("GUS_GOLDEN_UPDATE") != NULL) {
        f = fopen(path, "wb");
        CHECK(f != NULL);
        if (f != NULL) {
            fwrite(is, 1, n, f);
            fclose(f);
        }
        return;
    }
    f = fopen(path, "rb");
    k = f != NULL ? fread(file, 1, sizeof file, f) : 0;
    if (f != NULL)
        fclose(f);
    if (k != n || memcmp(file, is, n) != 0) {
        gt_checks++;
        GT_FAIL_AT();
        printf("differs from %s\n", path);
    }
#else
    (void)name;
    (void)is;
    (void)n;
#endif
}

static int cells_of(const char *d0, int cols, int rows)
{
    static ChDesc d;
    int rc;

    desc(&d, d0);
    canvas.cols = cols;
    canvas.rows = rows;
    canvas.ch = ch;
    canvas.look = look;
    ch_cells_begin(&draw, &d, &data, &canvas);
    while ((rc = ch_step(&draw, 4)) == 1)
        ;
    return rc;
}

/* The canvas as VT100 or ASCII shows it, then the looks. */
static void picture(const char *name, u32 crc)
{
    static ScrCaps vt;
    int x, y, k;
    u16 n = 0, at;
    u32 is;

    vt.line_draw = 1;
    for (k = 0; k < 2; k++)
        for (y = 0; y < canvas.rows; y++) {
            for (x = 0; x < canvas.cols; x++) {
                at = (u16)(y * canvas.cols + x);
                text[n++] = (char)(k ? (look[at] & CH_L_MASK) + '0'
                                   : ch[at] < 32 ? scr_sg_ascii[ch[at]]
                                                 : ch[at]);
                CHECK(ch[at] >= 32 || scr_tty_shows(ch[at], &vt) != '?');
            }
            text[n++] = '\n';
        }
    golden(name, text, n);
    is = crc_of(ch, (u16)(canvas.cols * canvas.rows));
    is ^= crc_of(look, (u16)(canvas.cols * canvas.rows));
    if (is != crc) {
        GT_FAIL_AT();
        printf("%s: 0x%08lXUL\n", name, (unsigned long)is);
    }
    gt_checks++;
}

typedef struct Shot {
    const char *name, *desc;
    const char *const *v;
    int points, series, cols, rows;
    u32 crc;
} Shot;

static const Shot shots[] = {
#include "t_chart.crc"
};

static void test_cells(void)
{
    u16 i;
    int k;
    u32 was;

    for (i = 0; i < GUS_COUNT(shots); i++) {
        xs = sx;
        use(shots[i].v, shots[i].points, shots[i].series);
        CHECK_EQ(cells_of(shots[i].desc, shots[i].cols, shots[i].rows),
                 GE_OK);
        picture(shots[i].name, shots[i].crc);
        /* Other last digits: the same picture. */
        was = crc_of(ch, (u16)(canvas.cols * canvas.rows));
        for (k = -1; k <= 1; k += 2) {
            nudge = k;
            CHECK_EQ(cells_of(shots[i].desc, shots[i].cols, shots[i].rows),
                     GE_OK);
            CHECK(was == crc_of(ch, (u16)(canvas.cols * canvas.rows)));
        }
        nudge = 0;
    }
}

static void test_limits(void)
{
    static const char *const none[4] = { GAP, GAP, GAP, GAP };
    static const char *const zero[2] = { "0", "-1" };
    static const char *const large[2] = { "-1.7E+308", "1.7E+308" };
    int cols, rows, kind, rc;
    char d[80];

    use(none, 4, 1);
    CHECK_EQ(cells_of("title=Nothing", 40, 12), GE_NOTFOUND);
    use(none, 0, 0);
    CHECK_EQ(cells_of("", 40, 12), GE_NOTFOUND);
    use(zero, 2, 1);
    CHECK_EQ(cells_of("kind=pie", 40, 12), GE_NOTFOUND);
    CHECK_EQ(cells_of("kind=bar", 40, 12), GE_OK);
    use(large, 2, 1);
    CHECK_EQ(cells_of("kind=bar", 40, 12), GE_RANGE);
    /* Any size and any number of points: nothing is written outside (the
     * sanitizer looks), and it ends. */
    xs = sx;
    for (kind = 0; kind < CH_KINDS; kind++)
        for (cols = 1; cols <= 80; cols += cols < 24 ? 3 : 19)
            for (rows = 1; rows <= 25; rows += rows < 9 ? 1 : 8) {
                static const char *const names[] = {
                    "bar", "line", "scatter", "pie"
                };
                gus_fmt(d, sizeof d,
                        "kind=%s title=Title xtitle=X ytitle=Y", names[kind]);
                use(kind == CH_SCATTER ? sy : months,
                    kind == CH_SCATTER ? 10 : 12, kind == CH_SCATTER ? 1 : 3);
                rc = cells_of(d, cols, rows);
                CHECK(rc == GE_OK || rc == GE_TOOBIG);
                if (cols >= 23 && rows >= 9)
                    CHECK_EQ(rc, GE_OK);
            }
}

/* More points than columns. */
static int wave(void *ctx, u8 s, u16 i, FmNum *v)
{
    (void)ctx;
    (void)s;
    fm_from_i32(v, ch_sin((u16)(i * 40U)));
    return 1;
}

static void test_many(void)
{
    ChData save = data;

    data.value = wave;
    data.points = 1000;
    data.series = 1;
    CHECK_EQ(cells_of("kind=line", 60, 15), GE_OK);
    CHECK_EQ(cells_of("kind=bar", 60, 15), GE_OK);
    data = save;
}

/* ================= print ================= */

static char out[24000];

static int page_of(const PrDriver *drv, const char *d0, u16 *len)
{
    static ChDesc d;
    static PrPage page;
    static u8 buf[512];
    PrOut o;
    IoWr w;
    OsFile f;
    int rc;
    i16 n;

    desc(&d, d0);
    pr_page_default(&page, "a4");
    f = os_open("t_chart.tmp", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    io_wr_file(&w, f, buf, sizeof buf);
    memset(&o, 0, sizeof o);
    o.drv = drv;
    o.page = &page;
    o.w = &w;
    rc = drv->begin_doc(&o);
    if (rc == GE_OK)
        rc = drv->begin_page(&o, 1);
    if (rc == GE_OK)
        rc = ch_print(&d, &data, &o, PR_CELL_W * 10, PR_CELL_H * 6,
                      PR_CELL_W * 60, PR_CELL_H * 25);
    if (rc == GE_OK)
        rc = drv->end_page(&o);
    if (rc == GE_OK)
        rc = drv->end_doc(&o, 1);
    pr_out_free(&o);
    os_close(f);
    f = os_open("t_chart.tmp", OS_RD);
    n = os_read(f, out, sizeof out);
    os_close(f);
    os_remove("t_chart.tmp");
    CHECK(n > 0 && n < (i16)sizeof out);
    *len = (u16)n;
    return rc;
}

/* The part of a file that the chart is: what every page has is not of
 * interest here, and other tests look at it. */
static const char *body(u16 *len, const char *from, const char *to)
{
    const char *a, *b;

    out[GUS_MIN(*len, sizeof out - 1)] = 0;
    a = strstr(out, from);
    CHECK(a != NULL);
    if (a == NULL)
        return "";
    b = strstr(a, to);
    CHECK(b != NULL);
    if (b == NULL)
        return "";
    *len = (u16)(b - a);
    return a;
}

typedef struct Page {
    const char *name, *desc;
    const char *const *v;
    int points, series;
    u32 crc[4];
} Page;

static const Page pages[] = {
#include "t_chart.prn"
};

static void test_pages(void)
{
    static const PrDriver *const drv[4] = {
        &pr_drv_ps, &pr_drv_pdf, &pr_drv_pcl, &pr_drv_text
    };
    static const char *const ext[4] = { "ps", "pdf", "pcl", "txt" };
    const char *p;
    char name[32];
    u16 i, n;
    int k, m;
    u32 is;

    pr_compress = 0;
    for (i = 0; i < GUS_COUNT(pages); i++)
        for (k = 0; k < 4; k++) {
            xs = sx;
            use(pages[i].v, pages[i].points, pages[i].series);
            is = 0;
            for (m = 0; m < 3; m++) {
                nudge = m == 2 ? -1 : m;
                CHECK_EQ(page_of(drv[k], pages[i].desc, &n), GE_OK);
                p = k == 0 ? body(&n, "/pgsave", "%%Trailer")
                    : k == 1 ? body(&n, "stream\n", "endstream") : out;
                if (m == 0) {
                    is = crc_of(p, n);
                    gus_fmt(name, sizeof name, "chart-%s.%s", pages[i].name,
                            ext[k]);
                    golden(name, p, n);
                    gt_checks++;
                    if (is != pages[i].crc[k]) {
                        GT_FAIL_AT();
                        printf("%s: 0x%08lXUL\n", name, (unsigned long)is);
                    }
                } else {
                    CHECK(is == crc_of(p, n));
                }
            }
            nudge = 0;
        }
}

/* As pictures: the same calls into a bitmap (pr_bits.c). */
static int draw_it(void *ctx, PrOut *o, PrLen x, PrLen y, PrLen w, PrLen h)
{
    return ch_print((const ChDesc *)ctx, &data, o, x, y, w, h);
}

static int picture_of(const Page *g, const char *type, int size,
                      const char *path)
{
    static ChDesc d;
    PrDrawing p;

    xs = sx;
    use(g->v, g->points, g->series);
    desc(&d, g->desc);
    memset(&p, 0, sizeof p);
    p.type = type;
    p.size = size;
    p.title = g->name;
    p.draw = draw_it;
    p.ctx = &d;
    return pr_pic_save(&p, path);
}

static void test_pictures(void)
{
    static const u32 crc[GUS_COUNT(pages)] = {
        0xFEFD79AAUL, 0x0FE88757UL, 0xED3784B1UL, 0x2E18B599UL
    };
    char name[32];
    OsFile f;
    u16 i, n;
    u32 is;

    for (i = 0; i < GUS_COUNT(pages); i++) {
        CHECK_EQ(picture_of(&pages[i], "pbm", 0, "t_chart.tmp"), GE_OK);
        f = os_open("t_chart.tmp", OS_RD);
        n = (u16)os_read(f, out, sizeof out);
        os_close(f);
        os_remove("t_chart.tmp");
        CHECK_EQ(n, 11 + 40 * 240);
        gus_fmt(name, sizeof name, "chart-%s.pbm", pages[i].name);
        golden(name, out, n);
        is = crc_of(out, n);
        gt_checks++;
        if (is != crc[i]) {
            GT_FAIL_AT();
            printf("%s: 0x%08lXUL\n", name, (unsigned long)is);
        }
    }
}

/* The preview: the page of the printer in cells. */
static void test_preview(void)
{
    static const u32 crc[4] = { 0x5C9A866DUL, 0xF1FBAA75UL,
        0x2990FB98UL, 0xFC23DCC7UL };
    static ChDesc d;
    static PrPage page;
    PrCells cells_;
    PrOut o;
    char name[32];
    u16 i, y, n;
    u32 is;

    for (i = 0; i < GUS_COUNT(pages); i++) {
        xs = sx;
        use(pages[i].v, pages[i].points, pages[i].series);
        desc(&d, pages[i].desc);
        pr_page_default(&page, "a4");
        memset(&o, 0, sizeof o);
        memset(&cells_, 0, sizeof cells_);
        cells_.want_page = 1;
        cells_.cols = 80;
        cells_.rows = 25;
        cells_.ch = ch;
        cells_.attr = NULL;
        o.drv = &pr_drv_cells;
        o.page = &page;
        o.user = &cells_;
        CHECK_EQ(o.drv->begin_doc(&o), GE_OK);
        CHECK_EQ(o.drv->begin_page(&o, 1), GE_OK);
        CHECK_EQ(ch_print(&d, &data, &o, PR_PT(40), PR_PT(40), PR_PT(520),
                          PR_PT(760)), GE_OK);
        CHECK_EQ(o.drv->end_page(&o), GE_OK);
        CHECK_EQ(o.drv->end_doc(&o, 1), GE_OK);
        pr_out_free(&o);
        for (y = n = 0; y < 25; y++) {
            memcpy(text + n, ch + y * 80, 80);
            n = (u16)(n + 80);
            text[n++] = '\n';
        }
        gus_fmt(name, sizeof name, "chart-%s.cells", pages[i].name);
        golden(name, text, n);
        is = crc_of(ch, 80 * 25);
        gt_checks++;
        if (is != crc[i]) {
            GT_FAIL_AT();
            printf("%s: 0x%08lXUL\n", name, (unsigned long)is);
        }
    }
}

int main(int argc, char **argv)
{
    CHECK_EQ(os_init(argc, argv), GE_OK);
    CHECK_EQ(mem_init(150000UL, 60000UL, 256), GE_OK);
    GT_RUN(test_desc);
    GT_RUN(test_axis);
    GT_RUN(test_angle);
    GT_RUN(test_cells);
    GT_RUN(test_limits);
    GT_RUN(test_many);
    GT_RUN(test_pages);
    GT_RUN(test_pictures);
    GT_RUN(test_preview);
    return GT_END();
}
