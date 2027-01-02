/* t_wr_rtf.c -- RTF in and out, LaTeX and troff out (WR-32), with a loop of
 * damaged files. On DOS there is only the refusal. */
#include "gus.h"
#include "gtest.h"
#include "t_wr.h"

static char name[] = "write", o_opt[] = "-o";

/* gus write -o OUT IN */
static int convert(const char *in, const char *out)
{
    static char a[GUS_PATH_MAX], b[GUS_PATH_MAX];
    char *argv[5];

    gus_strlcpy(a, in, sizeof a);
    gus_strlcpy(b, out, sizeof b);
    argv[0] = name;
    argv[1] = o_opt;
    argv[2] = b;
    argv[3] = a;
    argv[4] = NULL;
    return write_module.batch(4, argv);
}

/* In two parts: C89 has no longer strings. */
static const char sample[] =
    "%gus write 1\n%title The Mill & Co\n%author Ann Lee\n"
    "%page letter top=30mm bottom=1in left=1in right=1in\n"
    "%header left|&t|&d\n%footer |Page &p of &P|R&&D\n"
    "@title The Mill\n"
    "@h1 Its \\i{History}\\fn{With a \\b{note} here.}\n"
    "@p Built in \\b{1742}, \\i{in use} -- \"so\" 'it' \\u{turns slowly}, "
    "\\s{out} x\\sup{2} H\\sub{2}O 100% $5 #1 a_b ~ ^ \\\\ \\{x\\} "
    "\\m{mono-space}.\\fn{First.}\\b{}\\fn{Second.}\n"
    "@li Wheat\n@li2 mostly in autumn\n@li Barley\n";
static const char sample2[] =
    "@ol Clean\n@ol2 twice\n@ol Grind\n"
    "@quote A mill needs water.\n"
    "@code run  --fast 'x' `z`\n@code   .indent\n"
    "@p:c On \\f{page} of \\f{pages}, \\f{date} \\f{title} "
    "\\f{merge First Name}\n"
    "@p:r,kn .Right dot\n@title:l,pb New page\n@p\n"
    "@th Name\tPrice\tNote\n@tr North\t1,200\t[a] text\n@tr South\t\t\n"
    "@caption A table\n@zitat My own\n@h4 Deep\n@p Last \xe9 \xfc \x95.\n";

static void write_sample(void)
{
    static char all[1000];

    strcpy(all, sample);
    strcat(all, sample2);
    wt_write("a.gw", all);
}

#ifdef GUS_DOS

static void test_refused(void)
{
    write_sample();
    CHECK_EQ(convert("a.gw", "a.rtf"), 1);
    CHECK(!wt_exists("a.rtf"));
}

#else

static char buf[8000];

/* The document that an RTF text is, as .gw without its header lines. */
static const char *read_rtf(const char *rtf)
{
    static char out[2000];
    TxDoc *tx;
    IoRd r;
    IoWr w;
    const char *s;

    io_rd_mem(&r, (const u8 *)rtf, (u16)strlen(rtf));
    if (wr_rtf_load(&tx, &r) != GE_OK)
        return "(refused)";
    CHECK_EQ(tx_check(tx->text), GE_OK);
    io_wr_mem(&w, (u8 *)out, sizeof out - 1);
    CHECK_EQ(tx_gw_save(tx, &w, 0), GE_OK);
    out[w.len] = 0;
    tx_doc_free(tx);
    s = gus_strstr(out, "\n@", 0);
    return s != NULL ? s + 1 : out;
}

static const char *whole(const char *path)
{
    OsFile f = os_open(path, OS_RD);
    i16 n = f >= 0 ? os_read(f, buf, sizeof buf - 1) : 0;

    if (f >= 0)
        os_close(f);
    buf[n] = 0;
    return buf;
}

/* Out and in again is the same document. */
static void test_round(void)
{
    write_sample();
    CHECK_EQ(convert("a.gw", "a.rtf"), 0);
    CHECK_EQ(convert("a.rtf", "b.gw"), 0);
    CHECK_EQ(convert("a.gw", "c.gw"), 0);   /* the canonical form */
    CHECK(wt_same("b.gw", "c.gw"));
    CHECK_EQ(mem_used(), 0);
}

/* What other programs write. */
static void test_foreign(void)
{
    CHECK_STR(read_rtf("{\\rtf1\\ansi{\\fonttbl{\\f0\\froman Tms;}"
                       "{\\f3\\fmodern Courier;}}{\\colortbl;\\red0;}"
                       "{\\stylesheet{\\s0 Normal;}{\\s3\\b\\fs32 heading 1;}"
                       "{\\*\\cs10 Default Font;}{\\s9 My Style;}}"
                       "{\\*\\generator Any 1.0;}\\paperw11906\\paperh16838"
                       "\\pard\\plain\\s3\\b\\fs32 Head\\par\n"
                       "\\pard\\plain\\ql One {\\b two\\b0  three} "
                       "{\\f3 four}\\tab five\\line six\\par\r\n"
                       "\\pard\\s9 seven\\par}"),
              "@h1 Head\n@p One \\b{two} three \\m{four}\tfive\n@p six\n"
              "@my-style seven\n");
    /* Characters: code pages, Unicode with what stands for it, names. */
    CHECK_STR(read_rtf("{\\rtf1\\ansi\\ansicpg1252 \\'e9\\'93a\\'94\\'85 "
                       "\\u8212\\'97\\u-3913 ?{\\uc2\\u233 ab}\\~x\\_y"
                       "\\emdash\\lquote s\\rquote\\par}"),
              "@p \xe9\x93" "a\x94\x85 \x97\x95\xe9 x-y\x97\x91s\x92\n");
    CHECK_STR(read_rtf("{\\rtf1\\pc \\'82\\'81\\'c4\\par}"),
              "@p \xe9\xfc-\n");
    /* What GUS has not. */
    CHECK_STR(read_rtf("{\\rtf1 \\u937 ?\\par}"), "@p \\{u+03a9\\}\n");
    CHECK_EQ(io_tags, 1);
    CHECK_STR(read_rtf("{\\rtf1\\pca \\'d0\\par}"), "@p \xf0\n");
    CHECK_STR(read_rtf("{\\rtf1\\mac \\'8e\\par}"), "@p \xe9\n");
    /* Lists as Word 6 and Word 97 write them. */
    CHECK_STR(read_rtf("{\\rtf1 {\\pntext\\'95\\tab}{\\*\\pn\\pnlvlblt}a\\par"
                       "{\\pntext 1.\\tab}{\\*\\pn\\pnlvlbody\\pndec}b\\par"
                       "\\pard{\\listtext\\f1 o\\tab}\\ls1\\ilvl1 c\\par"
                       "\\pard{\\listtext 2)\\tab}\\ls2\\ilvl0 d\\par}"),
              "@li a\n@ol b\n@li2 c\n@ol d\n");
    /* A table, an empty cell, a paragraph in a cell; notes; fields. */
    CHECK_STR(read_rtf("{\\rtf1\\trowd\\trhdr\\cellx1\\cellx2\\pard\\intbl"
                       "{\\b A}\\cell B\\cell\\row\\trowd\\cellx1\\cellx2 "
                       "x\\par y\\cell\\cell\\row\\pard after\\par}"),
              "@th A\tB\n@tr x y\t\n@p after\n");
    CHECK_STR(read_rtf("{\\rtf1 a{\\super\\chftn}{\\footnote\\pard\\plain "
                       "\\s2{\\super\\chftn} one\\par two}{\\footnote b} c"
                       "\\par}"),
              "@p a\\fn{one two}\\b{}\\fn{b} c\n");
    CHECK_STR(read_rtf("{\\rtf1 {\\field{\\*\\fldinst PAGE \\\\* MERGEFORMAT}"
                       "{\\fldrslt 7}}{\\field{\\*\\fldinst {\\b HYPERLINK "
                       "\"x\"}}{\\fldrslt {\\ul here}}}{\\field{\\*\\fldinst "
                       " MERGEFIELD \"Last Name\"}{\\fldrslt z}}\\par}"),
              "@p \\f{page}\\u{here}\\f{merge Last Name}\n");
    /* Hidden and deleted text, pictures, binary data, page breaks. */
    CHECK_STR(read_rtf("{\\rtf1 a{\\v no}{\\deleted no}{\\pict 00ff}b"
                       "{\\*\\unknown {x}y}\\bin3 }{\\c\\page d\\par"
                       "\\pard\\qc e\\par}"),
              "@p abc\n@p:pb d\n@p:c e\n");
}

/* Nothing in it can do harm: an answer, and no more. */
static void test_damaged(void)
{
    u16 i;

    CHECK_STR(read_rtf(""), "(refused)");
    CHECK_STR(read_rtf("{\\rt"), "(refused)");
    CHECK_STR(read_rtf("@p text"), "(refused)");
    CHECK_STR(read_rtf("{\\rtf"), "@p\n");
    CHECK_STR(read_rtf("{\\rtf1 a}}}}b"), "@p a\n");
    CHECK_STR(read_rtf("{\\rtf1 a\\'"), "@p a\n");
    CHECK_STR(read_rtf("{\\rtf1 a\\u99999999999999 ?\\bin999999999 xyz"),
              "@p a?\n");
    /* Deeper than anybody nests. */
    strcpy(buf, "{\\rtf1 a");
    for (i = 8; i < 3008; i++)
        buf[i] = '{';
    strcpy(buf + i, "b\\cell\\row\\par");
    CHECK_STR(read_rtf(buf), "@p a\n");
    wt_write("no.rtf", "nothing\n");
    CHECK_EQ(convert("no.rtf", "no.gw"), 1);
    CHECK(!wt_exists("no.gw"));
    CHECK_EQ(mem_used(), 0);
}

static u32 seed;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

/* Files cut short, with bytes and words changed, moved and doubled. The seeds
 * are fixed; a run under the sanitizers takes a second. */
static void test_fuzz(void)
{
    static const char *const word[] = {
        "{", "}", "\\", "{\\*", "\\cell", "\\row", "\\trowd", "\\intbl",
        "\\par", "\\'", "\\u-1 ", "\\uc9 ", "{\\footnote ", "{\\field",
        "{\\*\\fldinst ", "{\\fldrslt ", "{\\stylesheet", "\\s7 ",
        "{\\header ", "{\\info{\\title ", "\\bin5 ", "\\page", "\\sect",
        "\\ls1\\ilvl9 ", "{\\pntext ", "\\pnlvl9 ", "\\paperw0 ",
        "\\margl-5 ", "\\f300 ", "\\pard", "\\plain", ";", "\t", "\\tab "
    };
    static char base[8000], text[8000];
    const u16 len = (u16)strlen(strcpy(base, whole("a.rtf")));
    TxDoc *tx;
    IoRd r;
    u16 round, k, n, at;
    int rc;

    CHECK(len > 1000);
    for (round = 0; round < 1500; round++) {
        seed = 7919UL * round + 1;
        memcpy(text, base, len);
        n = round % 3 == 0 ? (u16)(6 + rnd((u16)(len - 6))) : len;
        for (k = rnd(24); k > 0; k--) {
            const char *w = word[rnd(GUS_COUNT(word))];
            const u16 wn = (u16)strlen(w);

            at = (u16)(6 + rnd((u16)(n - 5)));
            switch (rnd(4)) {
            case 0:
                if (at < n)
                    text[at] = (char)rnd(256);
                break;
            case 1:
                if (at + wn <= n)
                    memcpy(text + at, w, wn);
                break;
            case 2:             /* a piece comes twice, or is lost */
                if (at + 40 < n)
                    memmove(text + at, text + rnd(at), 40);
                break;
            default:
                if (n + wn < sizeof text) {
                    memmove(text + at + wn, text + at, (u16)(n - at));
                    memcpy(text + at, w, wn);
                    n = (u16)(n + wn);
                }
            }
        }
        io_rd_mem(&r, (const u8 *)text, n);
        rc = wr_rtf_load(&tx, &r);
        CHECK(rc == GE_OK || rc == GE_FORMAT || rc == GE_RANGE);
        if (rc == GE_OK) {
            CHECK_EQ(tx_check(tx->text), GE_OK);
            tx_doc_free(tx);
        }
        if (mem_used() != 0) {
            CHECK_EQ(round, 0xFFFF);
            break;
        }
    }
}

static int has(const char *s)
{
    return gus_strstr(buf, s, 0) != NULL;
}

static void test_tex(void)
{
    CHECK_EQ(convert("a.gw", "a.tex"), 0);
    (void)whole("a.tex");
    CHECK(has("\\documentclass[1"));
    CHECK(has("\\section[{Its \\textit{History}}]{Its \\textit{History}"
              "\\footnote{With a "));
    CHECK(has("100\\% \\$5 \\#1 a\\_b \\textasciitilde{}"));
    CHECK(has("\\begin{itemize}\n\\item{} Wheat\n\n\\begin{itemize}\n"
              "\\item{} mostly"));
    CHECK(has("\\begin{longtable}{|p{"));
    CHECK(has("{}\\raggedright North & \\raggedright 1,200 & "));
    CHECK(has("\\pageref{guslast}"));
    CHECK(has("\\newpage"));
    CHECK(has("\\end{document}\n"));
}

/* Quotes, dashes and the euro as the two have them. */
static void test_signs(void)
{
    OsFile f = os_open("c.gw", OS_WR | OS_CREATE | OS_TRUNC);
    static const char text[] = "%gus write 1\n%charset utf-8\n@p "
        "\xE2\x80\x9Cq\xE2\x80\x9D\xE2\x80\x94 \xE2\x82\xAC \xC2\xB1 \xC3\xA9\n";

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, sizeof text - 1), (long)sizeof text - 1);
    os_close(f);
    CHECK_EQ(convert("c.gw", "c.tex"), 0);
    (void)whole("c.tex");
    CHECK(has("\\usepackage[cp1252]{inputenc}"));
    CHECK(has("\x93q\x94\x97 \x80 \\textpm{} \xE9"));
    CHECK_EQ(convert("c.gw", "c.tr"), 0);
    (void)whole("c.tr");
    CHECK(has("\\(lqq\\(rq\\(em \\(Eu \xB1 \xE9"));
}

/* A character that GUS has not, {u+0141}, as each of them writes it. */
static void test_tags(void)
{
    OsFile f = os_open("t.gw", OS_WR | OS_CREATE | OS_TRUNC);
    static const char text[] = "%gus write 1\n%charset utf-8\n@p "
        "\\{u+0141\\}\xC3\xB3""d\\{u+017a\\} \\{u+4e2d\\}"
        "\\{u+1f600\\} \xC5\x99 \\u{\\{u+0131\\}}\n";
    int i;

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, sizeof text - 1), (long)sizeof text - 1);
    for (i = 0; i < 120; i++)           /* a tag at the end of a piece */
        CHECK_EQ(os_write(f, "x", 1), 1);
    CHECK_EQ(os_write(f, "\\{u+0141\\}\\{u+007b\\}\n", 21), 21);
    os_close(f);
    CHECK_EQ(convert("t.gw", "t.rtf"), 0);
    (void)whole("t.rtf");
    CHECK(has("\\u321?\\'f3d\\u378? \\u20013?\\u-10179?\\u-8704? "));
    CHECK(has("\\u345?"));
    CHECK(has("xx\\u321?") && has("\\u123?"));
    CHECK_EQ(convert("t.rtf", "t2.gw"), 0);
    (void)whole("t2.gw");
    CHECK(has("{u+0141\\}\xC3\xB3""d"));
    CHECK(has("{u+1f600\\}"));
    CHECK_EQ(convert("t.gw", "t.tex"), 0);
    (void)whole("t.tex");
    CHECK(has("\\L{}\363d\\'{z} \\{u+4e2d\\}"));
    CHECK(has("\\v{r}"));
    CHECK(has("xx\\L{}\\{"));
    CHECK_EQ(convert("t.gw", "t.tr"), 0);
    (void)whole("t.tr");
    CHECK(has("\\[u0141]\363d\\[u007A_0301] \\[u4E2D]\\[u1F600]"));
    CHECK(has("\\[u0072_030C]"));
    CHECK(has("xx\\[u0141]") && has("\\[u007B]"));
    CHECK_EQ(mem_used(), 0);
}

static void test_troff(void)
{
    CHECK_EQ(convert("a.gw", "a.tr"), 0);
    (void)whole("a.tr");
    CHECK(strncmp(buf, "'\\\" t\n", 6) == 0);
    CHECK(has(".TS\nallbox tab(\t);\nlw("));
    CHECK(has("\\*(Nm\\c\n.fn\n"));
    CHECK(has("\\&.Right\\ dot") || has("\\fR.Right dot"));
    CHECK(has(".ds F2 \"Page\\ \\\\n%\\ of\\ \\\\*(NP\n"));
    CHECK_EQ(mem_used(), 0);
}

#endif

static void gold_export(void)
{
    dt_gold_in("write_export_vt100", "In /home/smith");
}

/* From the menus: an RTF file becomes a document, and one is written. */
static void test_ui(void)
{
    static const Step list[] = {
        { 0, 0, gold_export }, { 0, "\025ui.rtf\r", 0 }
    };

    wt_write("in.rtf", "{\\rtf1\\ansi {\\b Bold} text\\par Second\\par}");
    wt_open_tty();
    CHECK_EQ(app_open("in.rtf"), GE_OK);
    CHECK_STR(wt_text(), "Bold text/Second");
    CHECK(wt_win()->d->number > 0);     /* not the RTF file itself */
    CHECK_EQ(wt_cmd(CMD_FILE_EXPORT, "ui.tex"), GE_OK);
    CHECK(gus_strstr(wt_read("ui.tex"), "\\documentclass", 0) != NULL);
    ASKING(list, tui_cmd(CMD_FILE_EXPORT, NULL));
    CHECK(gus_strstr(wt_read("ui.rtf"), "{\\rtf1", 0) != NULL);
    wt_win()->d->asked = wt_win()->d->drop = 1;
    wt_win()->d->asked_rev = doc_revision(wt_win()->d->doc);
    wt_close();
    CHECK_EQ(mem_used(), 0);
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
#ifdef GUS_DOS
    GT_RUN(test_refused);
#else
    GT_RUN(test_round);
    GT_RUN(test_foreign);
    GT_RUN(test_damaged);
    GT_RUN(test_fuzz);
    GT_RUN(test_tex);
    GT_RUN(test_troff);
    GT_RUN(test_tags);
    GT_RUN(test_signs);
    GT_RUN(test_ui);
#endif
    tk_end();
    return GT_END();
}
