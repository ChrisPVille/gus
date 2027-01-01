/* t_prpic.c -- pictures (OWN-17): what the rasteriser draws, dot by dot, that it does
 * not matter in how many bands, and the files. */
#include "gtest.h"
#include "pr_int.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"

#define W 48
#define H 12
#define ALL 9700U               /* 320 x 240, and the head */

static u8 bits[H * (W / 8)];
static PrBits b;
static PrOut o;
static char seen[H * (W + 1) + 1];

static void blank(u16 dot)
{
    memset(bits, 0, sizeof bits);
    memset(&b, 0, sizeof b);
    b.width = W;
    b.height = b.rows = H;
    b.stride = W / 8;
    b.dot = dot;
    b.bits = bits;
    memset(&o, 0, sizeof o);
    pr_bits_begin(&o, &b);
}

/* The first rows and columns as text. */
static const char *look(int w, int h)
{
    char *p = seen;
    int x, y;

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++)
            *p++ = (char)(bits[y * (W / 8) + x / 8] & (128 >> (x & 7))
                          ? '#' : '.');
        *p++ = '\n';
    }
    *p = 0;
    return seen;
}

static void rule(int x0, int y0, int x1, int y1, PrLen w)
{
    CHECK_EQ(o.drv->rule(&o, PR_PT(x0), PR_PT(y0), PR_PT(x1), PR_PT(y1), w),
             GE_OK);
}

static void test_line(void)
{
    blank(1000);
    rule(0, 0, 7, 3, 500);
    CHECK_STR(look(8, 4), "##......\n..##....\n....##..\n......##\n");
    blank(1000);
    rule(7, 3, 0, 0, 500);      /* and back */
    CHECK_STR(look(8, 4), "##......\n..##....\n....##..\n......##\n");
    blank(1000);
    rule(3, 0, 0, 3, 1000);
    CHECK_STR(look(4, 4), "...#\n..#.\n.#..\n#...\n");
    blank(1000);
    rule(1, 1, 6, 1, 2000);     /* thick */
    rule(1, 1, 1, 4, 2000);
    CHECK_STR(look(8, 6), "........\n.######.\n.######.\n.##.....\n"
              ".##.....\n........\n");
    blank(1000);
    rule(0, 0, 8, 0, 250);      /* a grid */
    CHECK_STR(look(9, 1), "#...#...#\n");
    blank(1000);                /* beyond the edges */
    rule(-5, 2, 400, 2, 1000);
    rule(2, -9, 2, 300, 1000);
    CHECK_STR(look(4, 4), "..#.\n..#.\n####\n..#.\n");
}

static void test_area(void)
{
    static const PrLen box[] = {
        1000, 1000, 9000, 1000, 9000, 5000, 1000, 5000
    };
    static const PrLen wedge[] = { 0, 0, 6000, 0, 0, 6000 };
    static const int greys[] = {
        100, 80, 45, 15, 65, 30, 92, 55, 8, 73, 38, 22, 60
    };
    u8 first[GUS_COUNT(greys)][8];
    int i, k;

    blank(1000);
    CHECK_EQ(o.drv->area(&o, box, 4, 100, 0), GE_OK);
    CHECK_STR(look(11, 7), "...........\n.########..\n.########..\n"
              ".########..\n.########..\n...........\n...........\n");
    blank(1000);
    CHECK_EQ(o.drv->area(&o, box, 4, 55, 500), GE_OK);
    CHECK_STR(look(11, 7), "...........\n.#########.\n.##.#.#.##.\n"
              ".#.#.#.#.#.\n.##.#.#.##.\n.#########.\n...........\n");
    blank(1000);
    CHECK_EQ(o.drv->area(&o, wedge, 3, 100, 0), GE_OK);
    CHECK_STR(look(8, 7), "######..\n#####...\n####....\n###.....\n"
              "##......\n#.......\n........\n");
    /* White covers what was there. */
    CHECK_EQ(o.drv->area(&o, wedge, 3, 0, 0), GE_OK);
    CHECK_STR(look(4, 2), "....\n....\n");
    /* Each grey of a chart has a pattern of its own. */
    for (i = 0; i < (int)GUS_COUNT(greys); i++) {
        PrLen all[8];

        memset(all, 0, sizeof all);
        all[2] = all[4] = PR_PT(W);
        all[5] = all[7] = PR_PT(H);
        blank(1000);
        CHECK_EQ(o.drv->area(&o, all, 4, greys[i], 0), GE_OK);
        for (k = 0; k < 8; k++)
            first[i][k] = bits[k * (W / 8)];
        for (k = 0; k < i; k++)
            CHECK(memcmp(first[i], first[k], 8) != 0);
    }
}

static void text(const char *s, int font, PrLen size)
{
    CHECK_EQ(o.drv->text(&o, 0, PR_PT(8), font, size, (const u8 *)s,
                         (u16)strlen(s)), GE_OK);
}

static void test_text(void)
{
    blank(1000);
    text("Ag1", PR_HELV, PR_PT(10));
    CHECK_STR(look(17, 11),
              ".................\n"
              ".###..........#..\n"
              "#...#........##..\n"
              "#...#..####...#..\n"
              "#####.#...#...#..\n"
              "#...#.#...#...#..\n"
              "#...#.#...#...#..\n"
              "#...#..####..###.\n"
              "..........#......\n"
              ".......###.......\n"
              ".................\n");
    CHECK_EQ(o.width(&o, PR_HELV, PR_PT(10), 3), PR_PT(17));
    CHECK_EQ(o.width(&o, PR_HELV, PR_PT(10), 0), 0);
    /* Bold is a dot wider; a letter that is not ASCII is its nearest. */
    blank(1000);
    text("l\351", PR_HELV + PR_F_BOLD, PR_PT(8));
    CHECK_STR(look(14, 8),
              "..............\n"
              ".###..........\n"
              "..##..........\n"
              "..##....####..\n"
              "..##...##..##.\n"
              "..##...######.\n"
              "..##...##.....\n"
              ".####...####..\n");
    /* Twice as large with fine dots. */
    blank(500);
    CHECK_EQ(o.width(&o, PR_HELV, PR_PT(10), 1), PR_PT(5));
    CHECK_EQ(o.drv->text(&o, 0, 4500, PR_HELV, PR_PT(10), (const u8 *)"-",
                         1), GE_OK);
    CHECK_STR(look(11, 4), "...........\n##########.\n##########.\n"
              "...........\n");
}

/* ================= files ================= */

static u8 file[ALL];
static u16 len;
static int calls, stop;

static int draw(void *ctx, PrOut *p, PrLen x, PrLen y, PrLen w, PrLen h)
{
    PrLen xy[6];

    calls++;
    CHECK(ctx == (void *)&calls);
    xy[0] = x;
    xy[1] = y;
    xy[2] = x + w;
    xy[3] = y + h / 2;
    xy[4] = x;
    xy[5] = y + h;
    (void)p->drv->area(p, xy, 3, 45, 1000);
    (void)p->drv->rule(p, x, y, x + w, y + h, 250);
    return p->drv->text(p, x + w / 2, y + PR_PT(20), PR_HELV, PR_PT(10),
                        (const u8 *)"Sales", 5);
}

static int progress(u16 permille)
{
    CHECK(permille <= 1000);
    return stop ? GE_CANCEL : GE_OK;
}

static int save(const char *type, int size)
{
    PrDrawing d;
    OsFile f;
    int rc;

    memset(&d, 0, sizeof d);
    d.type = type;
    d.size = size;
    d.title = "A picture";
    d.draw = draw;
    d.ctx = &calls;
    d.progress = progress;
    calls = 0;
    len = 0;
    rc = pr_pic_save(&d, "t_prpic.tmp");
    if (rc != GE_OK)
        return rc;
    f = os_open("t_prpic.tmp", OS_RD);
    CHECK(f >= 0);
    memset(file, 0, sizeof file);
    len = (u16)os_read(f, file, sizeof file);
    os_close(f);
    CHECK_EQ(os_remove("t_prpic.tmp"), GE_OK);
    return rc;
}

static u32 word(u16 at)
{
    return file[at] | (u32)file[at + 1] << 8 | (u32)file[at + 2] << 16 |
        (u32)file[at + 3] << 24;
}

static void test_files(void)
{
    static u8 pbm[ALL];
    u16 y, i, bad;

    CHECK_EQ(save("gif", 0), GE_UNSUPPORTED);
    CHECK_EQ(save("pb", 0), GE_UNSUPPORTED);
    CHECK_EQ(save("PBM", 0), GE_OK);
    CHECK_EQ(calls, 2);         /* 240 rows of 40 bytes: two bands of 8 KB */
    CHECK(memcmp(file, "P4\n320 240\n", 11) == 0);
    CHECK_EQ(len, 11 + 40 * 240);
    memcpy(pbm, file, sizeof pbm);

    /* The same from below, black and white the other way round. */
    CHECK_EQ(save("bmp", 0), GE_OK);
    CHECK_EQ(len, 62 + 40 * 240);
    CHECK(file[0] == 'B' && file[1] == 'M');
    CHECK_EQ(word(2), len);
    CHECK_EQ(word(10), 62);
    CHECK_EQ(word(14), 40);
    CHECK_EQ(word(18), 320);
    CHECK_EQ(word(22), 240);
    CHECK_EQ(word(26), 0x10001UL);
    CHECK_EQ(word(34), 40 * 240);
    CHECK_EQ(word(54), 0);
    CHECK_EQ(word(58), 0xFFFFFFUL);
    for (bad = y = 0; y < 240; y++)
        for (i = 0; i < 40; i++)
            bad = (u16)(bad + ((u8)~file[62 + (239 - y) * 40 + i] !=
                               pbm[11 + y * 40 + i]));
    CHECK_EQ(bad, 0);
#ifdef GUS_FULL
    CHECK_EQ(save("pcx", 0), GE_OK);
    CHECK(file[0] == 10 && file[1] == 5 && file[2] == 1 && file[3] == 1);
    CHECK_EQ(word(8), 319 | 239UL << 16);
    CHECK_EQ(file[65], 1);
    CHECK_EQ(file[66] | file[67] << 8, 40);
    for (bad = i = 0, y = 128; y < len; i++) {  /* i: byte of the picture */
        u16 n = 1;
        if (file[y] >= 0xC0)
            n = (u16)(file[y++] & 63);
        for (; n > 0; n--, i++)
            bad = (u16)(bad + ((u8)~file[y] != pbm[11 + i]));
        i--;
        y++;
    }
    CHECK_EQ(bad, 0);
    CHECK_EQ(i, 40 * 240);
    CHECK_EQ(save("xbm", 0), GE_OK);
    CHECK(memcmp(file, "#define chart_width 320\n#define chart_height 240\n"
                 "static unsigned char chart_bits[] = {\n0x", 89) == 0);
#endif
    CHECK_EQ(save("pbm", 2), GE_OK);    /* larger than any object */
    CHECK_EQ(calls, 12);
    CHECK(memcmp(file, "P4\n1024 768\n", 12) == 0);

    stop = 1;
    CHECK_EQ(save("bmp", 1), GE_CANCEL);
    stop = 0;
    CHECK_EQ(os_open("t_prpic.tmp", OS_RD), GE_NOTFOUND);
}

static int has(const char *s)
{
    return gus_strstr((const char *)file, s, 0) != NULL;
}

static void test_eps(void)
{
    CHECK_EQ(save("eps", 0), GE_OK);
    CHECK_EQ(calls, 1);
    CHECK(memcmp(file, "%!PS-Adobe-3.0 EPSF-3.0\n", 24) == 0);
    CHECK(has("\n%%BoundingBox: 0 0 480 360\n"));
    CHECK(has("\n%%Creator: GUS " GUS_VERSION_STR "\n"));
    CHECK(has("\n%%Title: A picture\n"));
    CHECK(!has("]put setpagedevice"));  /* it would end the page around */
    CHECK(has("(Sales)"));
    CHECK(has("\nend\n%%EOF\n"));
    pr_compress = 0;
    CHECK_EQ(save("pdf", 0), GE_OK);
    CHECK(memcmp(file, "%PDF-1.4\n", 9) == 0);
    CHECK(has("/MediaBox[0 0 480 360 ]"));
    CHECK(has("/Producer(GUS " GUS_VERSION_STR ")"));
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(100000UL, 60000UL, 256), GE_OK);
    GT_RUN(test_line);
    GT_RUN(test_area);
    GT_RUN(test_text);
    GT_RUN(test_files);
    GT_RUN(test_eps);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
