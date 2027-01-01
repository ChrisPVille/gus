/* t_pr_file.c -- the files that the drivers write for what has come with
 * PR-15 to PR-20: compressed PDF streams, links and outline, kerning, sections
 * with their own paper, PostScript pictures, dot-matrix printers. The CRCs are
 * the same on all targets. */
#include "gtest.h"
#include "t_prsrc.h"
#include "pr_int.h"
#include "guscore.h"
#include "gusos.h"

#define OUT_CAP 30000U
#define PIC "t_pic.eps"

static u8 *out;
static TPara para[40];
static u16 npara, outlen;
static PrPage page;
static u16 pages;

static PrPara *add(const char *text, u16 rep)
{
    return &ts_para(&para[npara++], text, rep)->p;
}

/* The checksum of the output but for the version of GUS, and the place of the
 * table in a PDF file, which depends on it: a new version is no change here. */
static u16 sum(void)
{
    static const char maker[] = "GUS " GUS_VERSION_STR, xref[] = "startxref\n";
    const u16 m = sizeof maker - 1, k = sizeof xref - 1;
    u16 crc = 0xFFFF, i, from = 0;

    for (i = 0; i < outlen; i++) {
        if (i + m <= outlen && memcmp(out + i, maker, m) == 0) {
            crc = gus_crc16(crc, out + from, (u16)(i - from));
            from = (u16)(i + m);
            i = (u16)(from - 1);
        } else if (i + k <= outlen && memcmp(out + i, xref, k) == 0) {
            crc = gus_crc16(crc, out + from, (u16)(i + k - from));
            for (i = (u16)(i + k); out[i] >= '0' && out[i] <= '9'; i++)
                ;
            from = i--;
        }
    }
    return gus_crc16(crc, out + from, (u16)(outlen - from));
}

static void print(const PrDriver *drv, u16 crc)
{
    PrSource src;
    TSrc ts;
    IoWr w;
    PrJob *j;
    u32 used = mem_used();
    u16 got;
    int err;

    ts_init(&src, &ts, para, npara);
    io_wr_mem(&w, out, OUT_CAP);
    CHECK_EQ(pr_job_begin(&j, &src, &page, drv, &w, NULL, PR_JOB_TWO_PASS),
             GE_OK);
    while ((err = pr_job_step(j, 3)) == GE_BUSY)
        ;
    CHECK_EQ(err, GE_OK);
    pages = pr_job_pages(j);
    pr_job_end(j);
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(mem_locks(), 0);
    outlen = w.len;
    out[outlen] = 0;
    got = sum();
    if (got != crc) {
        printf("  %s: %u bytes, CRC 0x%04x\n", drv->name, (unsigned)outlen,
               (unsigned)got);
        CHECK_EQ(got, crc);
    }
}

/* The next place of s in the output from p on, which has zeros in it. */
static const u8 *find(const u8 *p, const char *s)
{
    const u16 n = (u16)strlen(s);

    for (; p + n <= out + outlen; p++)
        if (*p == (u8)s[0] && memcmp(p, s, n) == 0)
            return p;
    return NULL;
}

static int has(const char *s)
{
    return find(out, s) != NULL;
}

/* ---- inflate, for fixed codes only ---- */

static const u8 *zp;
static u16 zbit;

static u16 bits(int n)
{
    u16 v = 0;
    int i;

    for (i = 0; i < n; i++) {
        v |= (u16)(((*zp >> zbit) & 1) << i);
        if (++zbit == 8) {
            zbit = 0;
            zp++;
        }
    }
    return v;
}

static u16 code(int n)
{
    u16 v = 0;

    while (n-- > 0)
        v = (u16)((v << 1) | bits(1));
    return v;
}

static u8 plain[9000];

/* Returns the length, or 0 if something is wrong. */
static u16 inflate(const u8 *p, const u8 *end)
{
    static const u16 lbase[] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51,
        59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const u16 dbase[] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385,
        513, 769, 1025, 1537, 2049, 3073, 4097
    };
    u16 n = 0, c, len, dist;
    u32 a = 1, b = 0;

    if (((u16)(p[0] << 8) | p[1]) % 31 != 0 || p[0] != 0x48)
        return 0;
    zp = p + 2;
    zbit = 0;
    if (bits(3) != 3)
        return 0;
    for (;;) {
        c = code(7);
        if (c < 24) {
            c = (u16)(c + 256);
        } else {
            c = (u16)((c << 1) | bits(1));
            if (c < 192)
                c = (u16)(c - 48);
            else if (c < 200)
                c = (u16)(c + 88);
            else
                c = (u16)(((c << 1) | bits(1)) - 256);
        }
        if (c == 256)
            break;
        if (c < 256) {
            plain[n++] = (u8)c;
        } else {
            c = (u16)(c - 257);
            if (c > 28)
                return 0;
            len = lbase[c];
            if (c >= 8 && c < 28)
                len = (u16)(len + bits(c / 4 - 1));
            c = code(5);
            if (c > 23)
                return 0;
            dist = dbase[c];
            if (c >= 4)
                dist = (u16)(dist + bits(c / 2 - 1));
            if (dist > n)
                return 0;
            for (; len > 0; len--, n++)
                plain[n] = plain[n - dist];
        }
        if (n > sizeof plain - 300)
            return 0;
    }
    if (zbit != 0)
        zp++;
    if (zp + 4 != end)
        return 0;
    for (c = 0; c < n; c++) {
        a = (a + plain[c]) % 65521UL;
        b = (b + a) % 65521UL;
    }
    return ((u32)zp[0] << 8 | zp[1]) == b && ((u32)zp[2] << 8 | zp[3]) == a
        ? n : 0;
}

static u32 seed = 99;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

static void test_zip(void)
{
#ifdef GUS_HOST
    const int rounds = 300;
#else
    const int rounds = 6;
#endif
    static u8 data[8000];
    IoWr w;
    PrZip *z;
    u16 n, i, k, got;
    int r;

    for (r = 0; r < rounds; r++) {
        n = r == 0 ? 0 : rnd(sizeof data);
        for (i = 0; i < n; ) {
            if (i > 100 && rnd(3) == 0) {   /* something from before */
                k = (u16)(1 + rnd(i));
                for (got = rnd(r % 7 == 0 ? 600 : 40); got > 0 && i < n;
                     got--, i++)
                    data[i] = data[i - k];
            } else {
                data[i++] = (u8)(r % 5 == 0 ? rnd(256) : 32 + rnd(64));
            }
        }
        io_wr_mem(&w, out, OUT_CAP);
        z = pr_zip_new(&w);
        CHECK(z != NULL);
        if (z == NULL)
            return;
        pr_zip_begin(z);
        for (i = 0; i < n; i = (u16)(i + k)) {
            k = (u16)(1 + rnd(r % 3 == 0 ? PR_ZIP_ROOM : 60));
            k = GUS_MIN(k, (u16)(n - i));
            io_write(&z->in, data + i, k);
            CHECK_EQ(pr_zip_feed(z), GE_OK);
        }
        CHECK_EQ(pr_zip_end(z), GE_OK);
        mem_pfree(z);
        got = inflate(out, out + w.len);
        CHECK_EQ(got, n);
        CHECK_MEM(plain, data, n);
        if (got != n)
            break;
    }
}

/* ---- a document with everything ---- */

static PrSection sect[3];
static PrPage wide;

static void make_picture(void)
{
    static const char eps[] =
        "%!PS-Adobe-3.0 EPSF-3.0\r\n%%BoundingBox: (atend)\r\n"
        "%%EndComments\r\n10 20 moveto 110 70 lineto stroke\r\nshowpage\r\n"
        "%%Trailer\r\n%%BoundingBox: 10 20 110 70\r\n%%EOF\r\n\004";
    OsFile f = os_open(PIC, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, eps, sizeof eps - 1), sizeof eps - 1);
    os_close(f);
}

static void document(void)
{
    PrPara *p;
    u16 i;

    npara = 0;
    pr_page_parse(&page, "a5 margins=15mm kern hyphen");
    strcpy(page.title, "All of it");
    strcpy(page.date, "2026-12-29");
    strcpy(page.header[2], "&t");
    memset(sect, 0, sizeof sect);

    p = add("AVATAR To Work", 1);
    p->size = PR_PT(16);
    p->leading = PR_PT(20);
    p->outline = 1;
    p->dest = 1;
    p->font = PR_HELV + PR_F_BOLD;
    add("The table is on page |f:page:3|.", 1);
    para[npara - 1].link = 3;

    p = add(NULL, 0);
    p->kind = PR_PARA_SECTION;
    p->section = &sect[0];
    sect[0].cols = 2;
    sect[0].start = PR_SEC_HERE;
    sect[0].balance = 1;
    sect[0].line = 400;
    p = add("Extraordinary considerations regarding typographical "
            "characteristics|n:To be read with care: Yes.| necessitate "
            "comprehensive investigations. |b:Wolves| and |i:Tory Voters",
            6);
    p->align = PR_ALIGN_JUSTIFY;
    p->widow_ctl = PR_WIDOW_ALL;

    p = add(NULL, 0);
    p->kind = PR_PARA_SECTION;
    p->section = &sect[1];
    wide = page;
    wide.landscape = 1;
    wide.width = page.height;
    wide.height = page.width;
    sect[1].page = &wide;
    p = add("The Table", 1);
    p->outline = 3;             /* counts as 2 */
    p->dest = 3;
    p->keep_next = 1;
    for (i = 0; i < 4; i++) {
        p = add(i == 0 ? "|b:Item|\t|b:Amount" : "|u:Paper| and |s:ink\t12.50",
                1);
        p->kind = PR_PARA_ROW;
        p->ncols = 2;
        p->rules = 7;
        p->header_row = i == 0;
        p->col_width[1] = PR_PT(80);
        p->cell_align[1] = 1 + PR_ALIGN_RIGHT;
    }
    p = add(NULL, 0);
    p->kind = PR_PARA_EPS;
    p->eps = PIC;
    p->align = PR_ALIGN_CENTER;
    p->width = PR_PT(200);
    p->space_before = p->space_after = PR_PT(12);
    p = add("Large (\\) \225", 1);
    p->size = p->leading = PR_PT(20);
    p->outline = 1;
}

static void test_pdf(void)
{
    const u8 *p, *q;
    u16 n, whole;

    document();
    pr_compress = 0;
    print(&pr_drv_pdf, 0x0fce);
    CHECK_EQ(pages, 2);
    whole = outlen;
    CHECK(has("/PageMode/UseOutlines"));
    CHECK(has("<</Title(AVATAR To Work)/Parent"));
    CHECK(has("<</Title(Large \\(\\\\\\) \\200)/Parent"));
    CHECK(has("/Type/Outlines"));
    CHECK(has("/Subtype/Link/Border[0 0 0]/Rect["));
    CHECK(has("/Dest/d3>>"));
    CHECK(has("/d1[18 0 R/XYZ null "));
    CHECK(has("/d3[21 0 R/XYZ null "));
    CHECK(has("/MediaBox[0 0 595.276 419.528 ]"));
    CHECK(has("[(A)80(V)80(A)"));    /* two pairs of Helvetica-Bold */
    CHECK(has("(t_pic.eps)"));  /* a frame in its place */
    CHECK(!has("/FlateDecode"));

    pr_compress = 1;
    print(&pr_drv_pdf, 0x9aa8);
    CHECK(outlen < whole);
    CHECK(has("/Filter/FlateDecode"));
    p = find(out, "stream\n");
    q = p != NULL ? find(p, "\nendstream") : NULL;
    CHECK(q != NULL);
    if (q == NULL)
        return;
    n = inflate(p + 7, q);
    CHECK(n > 1000);
    plain[n] = 0;
    CHECK(gus_strstr((const char *)plain, "/F5 16 Tf\n", 0) != NULL);
}

static void test_ps(void)
{
    document();
    print(&pr_drv_ps, 0x8e0f);
    CHECK_EQ(pages, 2);
    CHECK(has("BE\n"));
    CHECK(has("%%BeginDocument: t_pic.eps\n%!PS-Adobe-3.0 EPSF-3.0\r\n"));
    CHECK(has("%%EOF\r\n%%EndDocument\nEE\n"));
    CHECK(!has("\004"));
    CHECK(has("50 div scale -10 -20 translate\n"));
    CHECK(has("[(A)-1.28(V)-1.28(A)"));
    CHECK(has(" K\n"));
    CHECK(has("%%PageOrientation: Landscape\n%%BeginPageSetup\n419 595 P\n") ||
          has("420 595 P\n"));
}

static void test_others(void)
{
    document();
    print(&pr_drv_pcl, 0x6236);
    CHECK_EQ(pages, 2);
    CHECK(has("\033&a-"));      /* kerning */
    CHECK(has("\033&l1o0e0L") || has("o0e0L"));
    page.type = 0;
    page.cpi = 12;
    print(&pr_drv_text, 0x529d);
    CHECK(has("t_pic.eps"));
    print(&pr_drv_fx, 0x4953);
    CHECK(memcmp(out, "\033@\033O", 4) == 0);
    CHECK(has("\033M"));
    CHECK(has("\0333\044\033C"));
    CHECK(has("\033W\001"));
    CHECK(has("\033-\001Paper"));
    CHECK(memcmp(out + outlen - 3, "\f\033@", 3) == 0);
    page.cpi = 15;
    print(&pr_drv_lq, 0x70f5);
    CHECK(has("\033g"));
    CHECK(has("\332\304\304"));
}

/* ---- pictures ---- */

static int info(const char *text, u16 n)
{
    PrEps e;
    OsFile f = os_open(PIC, OS_WR | OS_CREATE | OS_TRUNC);
    int err;

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, n), n);
    os_close(f);
    err = pr_eps_info(PIC, &e);
    if (err == GE_OK) {
        CHECK_EQ(e.x0, -5500);
        CHECK_EQ(e.y1, PR_PT(70));
    }
    return err;
}

static void test_eps(void)
{
    PrEps e;
    static const char good[] =
        "%!PS-Adobe-2.0 EPSF-1.2\r%%BoundingBox: -5.5 20 110 70\r"
        "%%EndComments\rshowpage\r";
    static char dos[30 + sizeof good];

    CHECK_EQ(info(good, sizeof good - 1), GE_OK);
    CHECK_EQ(info("%!\nshowpage\n", 12), GE_FORMAT);
    CHECK_EQ(info("%!\n%%BoundingBox: 1 2 1 2\n", 26), GE_FORMAT);
    CHECK_EQ(info("%PDF-1.4\n", 9), GE_FORMAT);
    CHECK_EQ(info("%!\n%%BoundingBox: 1 2 x\n", 24), GE_FORMAT);
    CHECK_EQ(pr_eps_info("none.eps", &e), GE_NOTFOUND);
    memcpy(dos, "\305\320\323\306\036\0\0\0", 8);
    dos[8] = (char)(sizeof good - 1);
    memcpy(dos + 30, good, sizeof good - 1);
    CHECK_EQ(info(dos, 30 + sizeof good - 1), GE_OK);
    dos[9] = 1;                 /* more than there is */
    CHECK_EQ(info(dos, 30 + sizeof good - 1), GE_FORMAT);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(170000UL, 100000UL, 256), GE_OK);
    out = (u8 *)mem_palloc(OUT_CAP + 1);
    CHECK(out != NULL);
    if (out == NULL)
        return GT_END();
    make_picture();
    GT_RUN(test_zip);
    GT_RUN(test_pdf);
    GT_RUN(test_ps);
    GT_RUN(test_others);
    GT_RUN(test_eps);
    os_remove(PIC);
    mem_pfree(out);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
