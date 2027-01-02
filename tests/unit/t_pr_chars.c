/* t_pr_chars.c -- characters outside ASCII in the print core: widths, line
 * breaks, and the bytes that each driver sends for them. Text is Latin-1, with
 * quotes, dashes and the euro at 128 to 159 as in code page 1252. */
#include "gtest.h"
#include "t_prsrc.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "pr_int.h"

#define OUT_CAP 24000U

static u8 out[OUT_CAP + 1];
static TPara para[2];
static PrPage page;

/* ae oe ue ss, e e n c a, o AE, << >>, dashes, quotes, euro, bullet, three
 * quarters, and a code that no set has. */
#define SAMPLE "\344\366\374\337 \351\350\361\347\345 \370\306 \253\273 " \
               "\226\227 \223\224 \200 \225 \276 \201"

static u16 print(const PrDriver *drv, const char *text, void *user)
{
    PrSource src;
    TSrc ts;
    IoWr w;
    u16 pages;
    u32 used = mem_used();

    ts_para(&para[0], text, 1);
    ts_init(&src, &ts, para, 1);
    io_wr_mem(&w, out, OUT_CAP);
    CHECK_EQ(pr_print(&src, &page, drv, &w, user, 0, &pages), GE_OK);
    CHECK_EQ(mem_used(), used);
    out[w.len] = 0;
    return w.len;
}

static void plain_page(void)
{
    pr_page_default(&page, "a4");
    page.footer[1][0] = 0;
}

/* 1 if the n bytes of s are in the output of len bytes. */
static int sent(u16 len, const char *s, u16 n)
{
    u16 i;

    for (i = 0; i + n <= len; i++)
        if (memcmp(out + i, s, n) == 0)
            return 1;
    return 0;
}

#define SENT(len, s) sent(len, s, (u16)(sizeof(s) - 1))

/* ---- widths ---- */

static void test_widths(void)
{
    /* Letters that are as wide as their base in every face. */
    static const char pairs[] =
        "\300A\301A\302A\303A\304A\305A\307C\310E\311E\312E\313E\314I\315I"
        "\316I\317I\320D\321N\322O\323O\324O\325O\326O\330O\331U\332U\333U"
        "\334U\335Y\340a\341a\342a\343a\344a\345a\347c\350e\351e\352e\353e"
        "\361n\362o\363o\364o\365o\366o\371u\372u\373u\374u\375y\377y"
        "\212S\216Z\232s\236z\237Y\240 \255-";
    static const u8 none[] = { 0x81, 0x8D, 0x8F, 0x90, 0x9D };
    int f, i;

    for (f = 0; f < PR_SYMBOL; f++) {
        for (i = 0; pairs[i] != 0; i += 2)
            CHECK_EQ(pr_char_width(f, (u8)pairs[i]),
                     pr_char_width(f, (u8)pairs[i + 1]));
        for (i = 0; i < (int)GUS_COUNT(none); i++)
            CHECK_EQ(pr_char_width(f, none[i]), pr_char_width(f, '?'));
        CHECK_EQ(pr_char_width(f, 9), pr_char_width(f, ' '));
        CHECK_EQ(pr_char_width(f, 127), pr_char_width(f, ' '));
    }
    for (i = 128; i < 256; i++)
        CHECK_EQ(pr_char_width(PR_COURIER + PR_F_BOLD, (u8)i), 600);
    /* Those with widths of their own: Adobe's metrics. */
    CHECK_EQ(pr_char_width(PR_TIMES, 0x80), 500);       /* euro */
    CHECK_EQ(pr_char_width(PR_TIMES, 0x93), 444);
    CHECK_EQ(pr_char_width(PR_TIMES, 0x95), 350);
    CHECK_EQ(pr_char_width(PR_TIMES, 0x97), 1000);
    CHECK_EQ(pr_char_width(PR_TIMES, 0xC6), 889);
    CHECK_EQ(pr_char_width(PR_TIMES, 0xDF), 500);
    CHECK_EQ(pr_char_width(PR_TIMES, 0xEF), 278);
    CHECK_EQ(pr_char_width(PR_TIMES + PR_F_ITALIC, 0x97), 889);
    CHECK_EQ(pr_char_width(PR_HELV, 0x92), 222);
    CHECK_EQ(pr_char_width(PR_HELV, 0xE6), 889);
    CHECK_EQ(pr_char_width(PR_HELV, 0xEF), 278);
    CHECK_EQ(pr_char_width(PR_HELV, 0xF8), 611);
    CHECK_EQ(pr_text_width(PR_TIMES, PR_PT(10),
                           (const u8 *)"J\374rgen \200", 8), 34160);
}

/* ---- line breaks ---- */

typedef struct Breaks {
    u32 at[60];
    u16 n;
} Breaks;

static int note_line(void *ctx, u16 no, u32 p, u32 offset)
{
    Breaks *b = (Breaks *)ctx;

    if (b->n < GUS_COUNT(b->at))
        b->at[b->n++] = offset;
    return 0;
}

static void map(const char *text, u16 rep, Breaks *b)
{
    PrSource src;
    TSrc ts;
    PrJob *j;
    int rc;

    b->n = 0;
    ts_para(&para[0], text, rep)->p.align = PR_ALIGN_JUSTIFY;
    ts_init(&src, &ts, para, 1);
    CHECK_EQ(pr_map_begin(&j, &src, &page, note_line, b), GE_OK);
    while ((rc = pr_job_step(j, 20)) == GE_BUSY)
        ;
    CHECK_EQ(rc, GE_OK);
    pr_job_end(j);
}

/* Makes the lines as long as this text, and by more. */
static void narrow(const char *text, PrLen more)
{
    page.right = page.width - page.left - more -
        pr_text_width(PR_TIMES, PR_PT(10), (const u8 *)text,
                      (u16)strlen(text));
}

static void test_lines(void)
{
    static Breaks a, b;
    u16 i;

    plain_page();
    /* The lines end where those of the same words without accents do. */
    map("J\374rgen, Ren\351 et \305sa \326hman-\311tienne d\351j\340", 20, &a);
    map("Jurgen, Rene et Asa Ohman-Etienne deja", 20, &b);
    CHECK(a.n > 5);
    CHECK_EQ(a.n, b.n);
    for (i = 0; i < a.n && i < b.n; i++)
        CHECK_EQ(a.at[i], b.at[i]);

    /* English patterns do not break a word with an accent, nor the rest of
     * it behind the accent; its neighbours are broken as before. */
    page.type = PR_TYPE_HYPHEN;
    narrow("a naturalization", -PR_PT(12));
    map("a naturalization", 1, &a);
    CHECK_EQ(a.n, 2);
    CHECK(a.at[1] > 3);                 /* within the word */
    map("a \374naturalization", 1, &a);
    CHECK_EQ(a.at[1], 2);               /* before it, then where it is full */
    map("a naturalizati\363n", 1, &a);
    CHECK_EQ(a.at[1], 2);
    map("a \223naturalization\224", 1, &a);
    CHECK(a.at[1] > 4);
    /* After a hyphen that is there. */
    narrow("Fran\347ois-", PR_PT(12));
    map("Fran\347ois-\311tienne", 1, &a);
    CHECK_EQ(a.at[1], 9);
}

/* ---- drivers ---- */

static void test_ps(void)
{
    u16 n;

    plain_page();
    strcpy(page.title, "Gr\374\337e \226 \200");
    n = print(&pr_drv_ps, SAMPLE, NULL);
    CHECK(SENT(n, "(\\344\\366\\374\\337 \\351\\350\\361\\347\\345 "
                  "\\370\\306 \\253\\273 \\226\\227 \\223\\224 \\200 \\225 "
                  "\\276 ?)70.875 T\n"));
    CHECK(SENT(n, "%%Title: Gruse - E\n"));
    CHECK(SENT(n, "EN 128[/Euro/.notdef/quotesinglbase"));
    CHECK(SENT(n, "/thorn/ydieresis\n]putinterval\n"));
}

static void test_pdf(void)
{
    u16 n;

    plain_page();
    strcpy(page.title, "Gr\374\337e \226 (\200)");
    pr_compress = 0;
    n = print(&pr_drv_pdf, SAMPLE, NULL);
    CHECK(SENT(n, "(\\344\\366\\374\\337 \\351\\350\\361\\347\\345 "
                  "\\370\\306 \\253\\273 \\226\\227 \\223\\224 \\200 \\225 "
                  "\\276 ?)Tj\n"));
    CHECK(SENT(n, "/Encoding/WinAnsiEncoding"));
    /* PDFDocEncoding: endash 205, euro 240 (octal). */
    CHECK(SENT(n, "/Title(Gr\\374\\337e \\205 \\(\\240\\))"));
}

static void test_pcl(void)
{
    u16 n;

    plain_page();
    n = print(&pr_drv_pcl, SAMPLE, NULL);
    CHECK(SENT(n, "\033(19U"));
    CHECK(SENT(n, "V\344\366\374\337 \351\350\361\347\345 \370\306 "
                  "\253\273 \226\227 \223\224 E \225 \276 ?\f"));
    CHECK_EQ(pr_charset_set("latin1"), GE_OK);
    n = print(&pr_drv_pcl, SAMPLE, NULL);
    CHECK(SENT(n, "\033(0N"));
    CHECK(SENT(n, "V\344\366\374\337 \351\350\361\347\345 \370\306 "
                  "\253\273 -- \"\" E * \276 ?\f"));
    CHECK_EQ(pr_charset_set("cp437"), GE_OK);
    n = print(&pr_drv_pcl, SAMPLE, NULL);
    CHECK(SENT(n, "\033(10U"));
    CHECK(SENT(n, "V\204\224\201\341 \202\212\244\207\206 o\222 "
                  "\256\257 -- \"\" E * ? ?\f"));
    CHECK_EQ(pr_charset_set("cp850"), GE_OK);
    n = print(&pr_drv_pcl, SAMPLE, NULL);
    CHECK(SENT(n, "\033(12U"));
    CHECK(SENT(n, "V\204\224\201\341 \202\212\244\207\206 \233\222 "
                  "\256\257 -- \"\" E * \363 ?\f"));
    CHECK_EQ(pr_charset_set("wibble"), GE_NOTFOUND);
    CHECK_EQ(pr_charset, PR_CS_AUTO);
}

static void test_text(void)
{
    u16 n;

    plain_page();
    CHECK_EQ(pr_charset_set("utf8"), GE_OK);
    n = print(&pr_drv_text, SAMPLE, NULL);
    CHECK(SENT(n, "\303\244\303\266\303\274\303\237 "
                  "\303\251\303\250\303\261\303\247\303\245 "
                  "\303\270\303\206 \302\253\302\273 "
                  "\342\200\223\342\200\224 \342\200\234\342\200\235 "
                  "\342\202\254 * \302\276 ?\r\n"));
    CHECK_EQ(pr_charset_set("cp850"), GE_OK);
    n = print(&pr_drv_text, SAMPLE, NULL);
    CHECK(SENT(n, "\204\224\201\341 \202\212\244\207\206 \233\222 "
                  "\256\257 -- \"\" E * \363 ?\r\n"));
    CHECK_EQ(pr_charset_set("ascii"), GE_OK);
    n = print(&pr_drv_text, SAMPLE, NULL);
    CHECK(SENT(n, "aous eenca oA <> -- \"\" E * ? ?\r\n"));
    CHECK_EQ(pr_charset_set("latin1"), GE_OK);
    /* Struck over, in the same set and places. */
    n = print(&pr_drv_text, "x b:\374b", NULL);
    CHECK(SENT(n, "x b:\374b\r\n"));
    n = print(&pr_drv_text, "x |b:\374b", NULL);
    CHECK(SENT(n, "x \374b\r"));
    CHECK(SENT(n, " \374b\r\n"));
#ifndef GUS_DOS
    CHECK_EQ(pr_charset_set("auto"), GE_OK);
    n = print(&pr_drv_text, "caf\351", NULL);
    CHECK(SENT(n, "caf\303\251\r\n"));
#endif
    pr_charset = PR_CS_AUTO;
}

static void test_escp(void)
{
    u16 n;

    plain_page();
    /* An FX: the national sets, and back after each character. */
    n = print(&pr_drv_fx, SAMPLE, NULL);
    CHECK(SENT(n, "\033R\2{\033R\0\033R\2|\033R\0\033R\2}\033R\0\033R\2~"
                  "\033R\0 \033R\1{\033R\0\033R\1}\033R\0\033R\7|\033R\0"
                  "\033R\1\\\033R\0\033R\4}\033R\0 \033R\4|\033R\0"
                  "\033R\4[\033R\0 <> -- \"\" E * ? ?\r"));
    CHECK(!SENT(n, "\033t"));
    /* An LQ: code page 437, and a national set for the Danish o. */
    n = print(&pr_drv_lq, SAMPLE, NULL);
    CHECK(SENT(n, "\033@\033O\033t\1\0336"));
    CHECK(SENT(n, "\204\224\201\341 \202\212\244\207\206 \033R\4|\033R\0"
                  "\222 \256\257 -- \"\" E * ? ?\r"));
    CHECK_EQ(pr_charset_set("cp850"), GE_OK);
    n = print(&pr_drv_lq, SAMPLE, NULL);
    CHECK(SENT(n, "\033@\033O\033(t\3\0\1\3\0\033t\1\0336"));
    CHECK(SENT(n, "\204\224\201\341 \202\212\244\207\206 \233\222 "
                  "\256\257 -- \"\" E * \363 ?\r"));
    CHECK_EQ(pr_charset_set("cp437"), GE_OK);
    n = print(&pr_drv_fx, "\344\304\263", NULL);
    CHECK(SENT(n, "\033t\1\0336"));
    CHECK(SENT(n, "\204\216?\r"));      /* not taken for lines */
    pr_charset = PR_CS_AUTO;
}

static void test_cells(void)
{
    static u8 ch[80 * 70];
    PrCells c;

    plain_page();
    memset(&c, 0, sizeof c);
    c.want_page = 1;
    c.cols = 80;
    c.rows = 70;
    c.ch = ch;
    print(&pr_drv_cells, SAMPLE, &c);
    CHECK_MEM(ch + 6 * 80 + 9,
              "\344\366\374\337 \351\350\361\347\345 \370\306 \253\273 "
              "-- \"\" E * \276 ?", 30);
}

/* No character is a blank anywhere but the blanks. */
static void test_none_lost(void)
{
    static const u8 sets[] = {
        PR_CS_ASCII, PR_CS_LATIN1, PR_CS_437, PR_CS_850, PR_CS_WIN
    };
    u16 c, i;
    u8 k;

    for (i = 0; i < GUS_COUNT(sets); i++)
        for (c = 33; c < 256; c++) {
            if (c == 127 || c == 160)
                continue;
            k = pr_char_in(sets[i], (u8)c);
            CHECK(k > 32 && k != 127 && k != 255 * (sets[i] == PR_CS_437));
            CHECK(sets[i] != PR_CS_ASCII || k < 127);
        }
    for (c = 33; c < 256; c++)
        CHECK(c == 127 || c == 160 || pr_char_pdfdoc((u8)c) > 32);
}

/* A tag, {u+0141}, in a PDF file is the letter, if the fonts have it. */
static void test_pdf_tags(void)
{
    u16 n, i;

    plain_page();
    pr_compress = 0;
    strcpy(page.title, "{u+0141}\363d{u+017a} {u+4e2d}");
    strcpy(page.header[1], "&t");
    n = print(&pr_drv_pdf, "{u+0141}\363d{u+017a} {u+0109} {u+4e2d}{u+0141}", NULL);
    CHECK(SENT(n, "(\\001\\363d\\002 {u+0109} {u+4e2d}\\001)Tj\n"));
    CHECK(SENT(n, "(\\001\\363d\\002 {u+4e2d})Tj\n"));
    CHECK(SENT(n, "/Encoding<</BaseEncoding/WinAnsiEncoding"
                  "/Differences[ 1/Lslash 2/zacute]>>"));
    CHECK(SENT(n, "/Title<FEFF014100F30064017A00204E2D>"));
    /* The next document begins anew, and one without is as it was. */
    plain_page();
    n = print(&pr_drv_pdf, "{u+0219}{u+0111}{u+0131}{u+015f}", NULL);
    CHECK(SENT(n, "(\\001\\002\\003\\004)Tj\n"));
    CHECK(SENT(n, "[ 1/scommaaccent 2/dcroat 3/dotlessi 4/scedilla]"));
    n = print(&pr_drv_pdf, "abc", NULL);
    CHECK(SENT(n, "/Encoding/WinAnsiEncoding"));
    CHECK_EQ(pr_low[1], 0);
    /* PostScript has no such codes. */
    n = print(&pr_drv_ps, "{u+0141}", NULL);
    CHECK(SENT(n, "({u+0141})"));
    /* More letters than there are codes: the others stay as they are. */
    {
        static char many[400];
        char *s = many;

        for (i = 0x100; i < 0x12E; i++)
            s += gus_fmt(s, 10, "{u+%04lx}", (unsigned long)i);
        n = print(&pr_drv_pdf, many, NULL);
        CHECK(SENT(n, " 31/"));
        CHECK(!SENT(n, "{u+0122}"));
        CHECK(SENT(n, "{u+0123}"));
    }
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(200000UL, 60000UL, 256), GE_OK);
    GT_RUN(test_widths);
    GT_RUN(test_lines);
    GT_RUN(test_ps);
    GT_RUN(test_pdf);
    GT_RUN(test_pdf_tags);
    GT_RUN(test_pcl);
    GT_RUN(test_text);
    GT_RUN(test_escp);
    GT_RUN(test_cells);
    GT_RUN(test_none_lost);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
