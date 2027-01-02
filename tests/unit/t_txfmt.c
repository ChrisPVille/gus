/* t_txfmt.c -- plain text and Markdown files. */
#include "t_txfmt.h"
#include "t_hog.h"

static u8 again[F_BUF];

static int load_md(TxDoc **d, IoRd *r, int x)
{
    (void)x;
    return tx_md_load(d, r);
}

static int save_md(const TxDoc *d, IoWr *w, int x, int crlf)
{
    (void)x;
    return tx_md_save(d, w, crlf);
}

static int load_gw(TxDoc **d, IoRd *r, int x)
{
    (void)x;
    return tx_gw_load(d, r);
}

static int save_gw(const TxDoc *d, IoWr *w, int x, int crlf)
{
    (void)x;
    return tx_gw_save(d, w, crlf);
}

static TxDoc *must_load(FLoad load, const char *s, int x)
{
    TxDoc *d = NULL;

    CHECK_EQ(f_load(load, &d, s, (u16)strlen(s), x), GE_OK);
    if (d == NULL)
        (void)tx_doc_new(&d);
    CHECK(f_ok(d));
    return d;
}

/* ================= plain text ================= */

static void txt_in(const char *in, int reflow, const char *want)
{
    TxDoc *d = must_load(tx_txt_load, in, reflow);

    CHECK_STR(f_show(d), want);
    tx_doc_free(d);
}

static void txt_out(const char *in, int width, const char *want)
{
    TxDoc *d = must_load(tx_txt_load, in, 0);

    CHECK_EQ(f_save(tx_txt_save, d, width, 0), GE_OK);
    CHECK_STR((char *)f_out, want);
    CHECK_EQ(mem_locks(), 0);
    tx_doc_free(d);
}

static void test_txt_load(void)
{
    txt_in("", 0, "p:\n");
    txt_in("\n", 0, "p:\n");
    txt_in("a\nb\n\n c \\{x}\t\n", 0, "p:a\np:b\np:\np: c \\{x}~t\n");
    txt_in("a\r\nb\rc\r\n\r\nd", 0, "p:a\np:b\rc\np:\np:d\n");
    txt_in("", 1, "p:\n");
    txt_in("\n\n\n", 1, "p:\n");
    txt_in("one\ntwo \n  three\n\n \t\n\nfour\nfive", 1,
           "p:one two three\np:four five\n");
    txt_in("\r\n\r\none\r\ntwo\r\n\r\nthree\r\n", 1, "p:one two\np:three\n");
    txt_in("a  b\nc", 1, "p:a  b c\n");
}

static void test_txt_save(void)
{
    static const char file[] = "one\n\n  two\t\\{x}\n";
    TxDoc *d;

    txt_out(file, 0, file);
    txt_out("", 0, "\n");
    d = must_load(tx_txt_load, file, 0);
    CHECK_EQ(f_save(tx_txt_save, d, 0, 1), GE_OK);
    CHECK_STR((char *)f_out, "one\r\n\r\n  two\t\\{x}\r\n");
    CHECK_EQ(f_save(tx_txt_save, d, 5, 1), GE_OK);
    CHECK_STR((char *)f_out, "one\r\n\r\n  two\r\n\\{x}\r\n");
    tx_doc_free(d);
    txt_out("the quick brown fox  jumps\n\nover abcdefghijklmnop it\n", 10,
            "the quick\nbrown fox\njumps\n\nover\nabcdefghij\nklmnop it\n");
}

/* Lines longer than any buffer, with a break or a CR at every place around
 * the end of a piece. */
static void test_txt_long(void)
{
    TxDoc *d;
    u16 n, i;

    for (n = 250; n < 264; n++) {
        for (i = 0; i < n; i++)
            again[i] = (u8)('a' + i % 26);
        memcpy(again + n, "\r\n  x\ry \r\n\r\nend", 16);
        CHECK_EQ(f_load(tx_txt_load, &d, again, (u16)(n + 15), 0), GE_OK);
        CHECK_EQ(tx_para_count(d->text), 4);
        CHECK_EQ(tx_para_end(d->text, 0), n);
        CHECK_EQ(tx_len(d->text), n + 1 + 7 + 1 + 4);
        tx_doc_free(d);
        CHECK_EQ(f_load(tx_txt_load, &d, again, (u16)(n + 15), 1), GE_OK);
        CHECK_EQ(tx_para_count(d->text), 2);
        CHECK_EQ(tx_para_end(d->text, 0), n + 4);
        CHECK_EQ(tx_char(d->text, n), ' ');
        CHECK_EQ(tx_char(d->text, n + 1), 'x');
        tx_doc_free(d);
        /* A blank in a line where a piece ends is kept. */
        again[n] = ' ';
        again[n + 1] = 'z';
        CHECK_EQ(f_load(tx_txt_load, &d, again, (u16)(n + 2), 1), GE_OK);
        CHECK_EQ(tx_len(d->text), n + 3);
        CHECK_EQ(tx_char(d->text, n), ' ');
        tx_doc_free(d);
    }
    memset(again, 'q', 9000);
    CHECK_EQ(f_load(tx_txt_load, &d, again, 9000, 1), GE_OK);
    CHECK_EQ(tx_len(d->text), 9001);
    CHECK_EQ(f_save(tx_txt_save, d, 0, 0), GE_OK);
    CHECK_EQ(f_len, 9001);
    CHECK_MEM(f_out, again, 9000);
    tx_doc_free(d);
}

/* ================= Markdown ================= */

/* What the saver wrote is read and written the same way. */
static void md_stable(void)
{
    TxDoc *d;
    u16 n = f_len;

    memcpy(again, f_out, (u16)(n + 1));
    CHECK_EQ(f_load(load_md, &d, again, n, 0), GE_OK);
    CHECK_EQ(f_save(save_md, d, 0, 0), GE_OK);
    CHECK_STR((char *)f_out, (char *)again);
    tx_doc_free(d);
}

/* `in` is read as `want` and written as `out` (NULL: as `in`). */
static void md(const char *in, const char *want, const char *out)
{
    TxDoc *d = must_load(load_md, in, 0);

    CHECK_STR(f_show(d), want);
    CHECK_EQ(f_save(save_md, d, 0, 0), GE_OK);
    CHECK_STR((char *)f_out, out != NULL ? out : in);
    md_stable();
    tx_doc_free(d);
}

static void test_md_blocks(void)
{
    md("", "p:\n", NULL);
    md("\n\n\n", "p:\n", "");
    md("one\ntwo  \n   three\n\nfour\n", "p:one two three\np:four\n",
       "one two three\n\nfour\n");
    md("one\r\ntwo\r\n\r\nfour", "p:one two\np:four\n",
       "one two\n\nfour\n");
    md("# A\n\n## B\n\n### C\n\n#### D\n", "h1:A\nh2:B\nh3:C\nh4:D\n", NULL);
    md("# A\ntext\n##### E\n###### F\n####### G\n#H\n#\n",
       "h1:A\np:text\nh4:E\nh4:F\np:####### G #H\nh1:\n",
       "# A\n\ntext\n\n#### E\n\n#### F\n\n\\####### G #H\n\n#\n");
    md("> a\n> b\nc\n>\n>> d\n\n> e\n", "quote:a b c\nquote:d\nquote:e\n",
       "> a b c\n\n> d\n\n> e\n");
    md("a\n\n---\n\nb\n", "p:a\np:---\np:b\n", NULL);
}

static void test_md_lists(void)
{
    md("- a\n  - b\n    - c\n- d\n", "li:a\nli2:b\nli3:c\nli:d\n", NULL);
    md("* a\n\t+ b\n\t\t- c\n        - d\n", "li:a\nli2:b\nli3:c\nli3:d\n",
       "- a\n  - b\n    - c\n    - d\n");
    md("1. a\n2. b\n  1. c\n  2. d\n3. e\n",
       "ol:a\nol:b\nol2:c\nol2:d\nol:e\n", NULL);
    md("7) a\n    1. b\n- c\n1. d\n", "ol:a\nol2:b\nli:c\nol:d\n",
       "1. a\n  1. b\n- c\n1. d\n");
    /* A level is two, three, four blanks or a tab: as the writer likes. */
    md("- a\n    - b\n        - c\n            - d\n    - e\n- f\n",
       "li:a\nli2:b\nli3:c\nli3:d\nli2:e\nli:f\n",
       "- a\n  - b\n    - c\n    - d\n  - e\n- f\n");
    md("1. a\n   - b\n      - c\n   - d\n",
       "ol:a\nli2:b\nli3:c\nli2:d\n",
       "1. a\n  - b\n    - c\n  - d\n");
    /* Lines that continue an item; an item's second paragraph. */
    md("- a\n  b\nc\n\n    d\n\ne\n", "li:a b c\np:d\np:e\n",
       "- a b c\n\nd\n\ne\n");
    md("-\n- x\n-y\n1.z\n", "li:\nli:x -y 1.z\n", "-\n- x -y 1.z\n");
    md("text\n- a\n\n- b\n", "p:text\nli:a\nli:b\n",
       "text\n\n- a\n- b\n");
    /* The third level alone would look like code. */
    md("- a\n\nx\n\n    - b\n", "li:a\np:x\ncode:- b\n",
       "- a\n\nx\n\n```\n- b\n```\n");
}

static void test_md_code(void)
{
    md("```\na *b*\n\n  c\\*\n```\n", "code:a *b*\ncode:\ncode:  c\\*\n", NULL);
    md("a\n```c\nx\n```\nb\n", "p:a\ncode:x\np:b\n",
       "a\n\n```\nx\n```\n\nb\n");
    md("    a\n      b\n\tc\n\nd\n    e\n", "code:a\ncode:  b\ncode:c\np:d e\n",
       "```\na\n  b\nc\n```\n\nd e\n");
    md("````\n```\nx\n```\n````\n", "code:```\ncode:x\ncode:```\n", NULL);
    md("```\nnever closed\n", "code:never closed\n",
       "```\nnever closed\n```\n");
    md("```\n```\n", "p:\n", "");
    md("```not`a fence\n", "p:```not`a fence\n", "\\`\\`\\`not\\`a fence\n");
}

static void test_md_inline(void)
{
    md("**b** *i* `m` ~~s~~\n",
       "p:<1>b<0> <2>i<0> <20>m<0> <40>s\n", NULL);
    md("__b__ _i_ ***bi*** ___bi___\n",
       "p:<1>b<0> <2>i<0> <3>bi<0> <3>bi\n",
       "**b** *i* ***bi*** ***bi***\n");
    md("**a *b* c** *d **e***\n", "p:<1>a <3>b<1> c<0> <2>d <3>e\n",
       "**a *b* c** *d* ***e***\n");
    md("x**y**z *a*b_c_d\n", "p:x<1>y<0>z <2>a<0>b_c_d\n", NULL);
    md("**a**b**c** *d***e**\n", "p:<1>a<0>b<1>c<0> <2>d<1>e\n", NULL);
    /* No partner, or not next to text: just characters. */
    md("2 * 3 * 4 **open _a_b ~x~ `q\n", "p:2 * 3 * 4 **open _a_b ~x~ `q\n",
       "2 \\* 3 \\* 4 \\*\\*open \\_a_b \\~x\\~ \\`q\n");
    md("*a\n\nb*\n", "p:*a\np:b*\n", "\\*a\n\nb\\*\n");
    /* Escapes. */
    md("\\*a\\* \\_ \\\\ \\` \\# C:\\dir a\\\n",
       "p:*a* _ \\ ` # C:\\dir a\\\n",
       "\\*a\\* \\_ \\\\ \\` # C:\\dir a\\\\\n");
    /* Code spans take everything as it is. */
    md("`a*b*\\` ``x`y`` `` `z` ``\n",
       "p:<20>a*b*\\<0> <20>x`y<0> <20>`z`\n",
       "`a*b*\\` `` x`y `` `` `z` ``\n");
    md("**`a`b** `` ` ``\n", "p:<21>a<1>b<0> <20>`\n", NULL);
}

static void test_md_guards(void)
{
    md("\\# a\n\n\\> b\n\n\\- c\n\n\\+ d\n\n1\\. e\n\n23\\) f\n\n\\| g\n\n\\-\n",
       "p:# a\np:> b\np:- c\np:+ d\np:1. e\np:23) f\np:| g\np:-\n", NULL);
    md("-a\n\n1.5\n\n2026 b\n\n**1. x**\n",
       "p:-a\np:1.5\np:2026 b\np:<1>1. x\n", NULL);
    md("> \\- a\n", "quote:- a\n", NULL);
}

static void test_md_tables(void)
{
    md("| a | b |\n| --- | --- |\n| 1 | 2 |\n| 3 |  |\n",
       "th:a~tb\ntr:1~t2\ntr:3~t\n", NULL);
    md("|a|b\n|:-:|--:|\n|1 1|**2**|\ntext\n",
       "th:a~tb\ntr:1 1~t<1>2\np:text\n",
       "| a | b |\n| --- | --- |\n| 1 1 | **2** |\n\ntext\n");
    md("| x \\| y | `p\\|q` | \\\\ |\n", "tr:x | y~t<20>p|q<0>~t\\\n", NULL);
    md("| a |\n| --- |\n\n| b |\n| --- |\n| --- |\n",
       "th:a\nth:b\ntr:---\n",
       "| a |\n| --- |\n\n| b |\n| --- |\n| \\--- |\n");
    /* Marks stay inside their cell. */
    md("| *a | b* | `c | d` |\n", "tr:*a~tb*~t`c~td`\n",
       "| \\*a | b\\* | \\`c | d\\` |\n");
    md("|  |\n", "tr:\n", NULL);
}

static void test_md_title(void)
{
    TxDoc *d = must_load(load_md, "# My *title*\n\ntext\n", 0);

    CHECK_STR(tx_prop_get(d, "title"), "My title");
    tx_doc_free(d);
    d = must_load(load_md, "Title: x\n\n# y\n", 0);
    CHECK(tx_prop_get(d, "title") == NULL);
    CHECK_STR(f_show(d), "p:Title: x\nh1:y\n");
    tx_doc_free(d);
    d = must_load(load_md, "## x\n", 0);
    CHECK(tx_prop_get(d, "title") == NULL);
    tx_doc_free(d);
}

/* Documents that Markdown cannot say everything about. */
static void gw_to_md(const char *body, const char *want)
{
    static char file[1000];
    TxDoc *d;
    IoRd r;

    gus_fmt(file, sizeof file, "%%gus write 1\n%s", body);
    io_rd_mem(&r, (u8 *)file, (u16)strlen(file));
    CHECK_EQ(tx_gw_load(&d, &r), GE_OK);
    CHECK_EQ(f_save(save_md, d, 0, 0), GE_OK);
    CHECK_STR((char *)f_out, want);
    md_stable();
    tx_doc_free(d);
}

static void test_md_save(void)
{
    gw_to_md("@title T\n@caption c\n@odd o\n@p\n@p x\n",
             "# T\n\nc\n\no\n\nx\n");
    gw_to_md("@p a\\fn{one \\b{two}} b\\fn{three}.\n@code x\\fn{y}\n@p z\n",
             "a[^1] b[^2].\n\n```\nxy\n```\n\nz\n\n[^1]: one **two**\n\n"
             "[^2]: three\n");
    gw_to_md("@p Page \\f{page}, \\b{\\f{ref x}} \\foo{a} \\u{u}\\sup{v}\n",
             "Page {page}, **{ref x}** \\foo{a} uv\n");
    /* Blanks at the edge of emphasis go outside of it. */
    gw_to_md("@p a\\b{ b }c \\b{d }\\i{ e}\\b{ \\i{f}}\n",
             "a **b** c **d**  *e* ***f***\n");
    gw_to_md("@p \\b{a}\\i{b}\\b{\\i{c}}\\b{d}\\s{e}\\m{f}\n",
             "**a***b****c*d**~~e~~`f`\n");
    gw_to_md("@p   x  \n@li  y \n@tr  a \t b\n", "x\n\n- y\n\n| a | b |\n");
    gw_to_md("@li3 a\n@li3 b\n@ol3 c\n@p x\n@ol y\n",
             "  - a\n    - b\n    1. c\n\nx\n\n1. y\n");
    gw_to_md("@tr a\n@th b\n@th c\n@tr -:\n",
             "| a |\n\n| b |\n| --- |\n\n| c |\n| --- |\n| \\-: |\n");
}

static void test_md_crlf(void)
{
    TxDoc *d = must_load(load_md, "# a\r\n\r\n```\r\nx\r\n```\r\n", 0);

    CHECK_EQ(f_save(save_md, d, 0, 1), GE_OK);
    CHECK_STR((char *)f_out, "# a\r\n\r\n```\r\nx\r\n```\r\n");
    tx_doc_free(d);
}

static void test_md_long(void)
{
    static const char *const start[] = { "", "- ", "# ", "> ", "| ", "    " };
    TxDoc *d;
    u16 i, k, n;

    /* Pieces of a long line end at any place of the text. */
    for (i = 0; i < GUS_COUNT(start); i++) {
        n = (u16)strlen(start[i]);
        memcpy(again, start[i], n);
        for (k = 0; k < 6000; k++)
            again[n + k] = (u8)"ab  cd **e**  "[k % 14];
        again[n + k] = 'x';
        CHECK_EQ(f_load(load_md, &d, again, (u16)(n + k + 1), 0), GE_OK);
        CHECK(f_ok(d));
        CHECK_EQ(tx_para_count(d->text), 1);
        CHECK_EQ(tx_len(d->text), i == 5 ? 6002 : 6002 - 6000 / 14 * 4 );
        tx_doc_free(d);
    }
    memset(again, ' ', 3000);
    again[3000] = 'x';
    CHECK_EQ(f_load(load_md, &d, again, 3001, 0), GE_OK);
    CHECK(f_ok(d));
    tx_doc_free(d);
}

#ifdef GUS_HOST
#define ROUNDS 6000
#else
#define ROUNDS 40
#endif

/* Anything can be read, and what is written then does not change again. */
static void test_random(void)
{
    static const char bits[] =
        "**__``~~\\||##>>--++1.) \n\n\n    \t\tabcde[^]:{}\r";
    static u8 y[400];
    TxDoc *d;
    u32 used = mem_used();
    u16 i, k, n;

    for (k = 0; k < ROUNDS && gt_fails < 10; k++) {
        n = f_rnd(k % 10 == 0 ? sizeof y : 50);
        for (i = 0; i < n; i++)
            y[i] = (u8)(k % 8 == 7 ? f_rnd(256) :
                        (u8)bits[f_rnd(sizeof bits - 1)]);
        CHECK_EQ(f_load(tx_txt_load, &d, y, n, k & 1), GE_OK);
        CHECK(f_ok(d));
        CHECK_EQ(f_save(tx_txt_save, d, k % 30, 0), GE_OK);
        tx_doc_free(d);
        CHECK_EQ(f_load(load_md, &d, y, n, 0), GE_OK);
        CHECK(f_ok(d));
        CHECK_EQ(f_save(save_md, d, 0, 0), GE_OK);
        tx_doc_free(d);
        if (memchr(f_out, 0, f_len) == NULL)
            md_stable();
    }
    CHECK_EQ(mem_used(), used);
}

/* Less than their buffers is left. */
static void test_no_buffers(void)
{
    static const char gw[] = "%gus write 1\n@p text\n";
    TxDoc *d = must_load(load_md, "# a\n\n*b*\n", 0), *e;
    u32 used;

    hog(200);
    used = mem_used();
    CHECK_EQ(f_load(load_md, &e, "a", 1, 0), GE_NOMEM);
    CHECK_EQ(f_load(tx_txt_load, &e, "a", 1, 0), GE_NOMEM);
    CHECK_EQ(f_load(load_gw, &e, gw, sizeof gw - 1, 0), GE_NOMEM);
    CHECK_EQ(f_save(save_md, d, 0, 0), GE_NOMEM);
    /* These need none: a document can be saved when memory is full. */
    CHECK_EQ(f_save(tx_txt_save, d, 60, 0), GE_OK);
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    CHECK_EQ(mem_used(), used);
    unhog();
    CHECK_EQ(f_save(save_md, d, 0, 0), GE_OK);
    CHECK_STR((char *)f_out, "# a\n\n*b*\n");
    tx_doc_free(d);
}

static void test_no_memory(void)
{
    TxDoc *d;
    MemH held[64];
    u16 n = 0, i;
    u32 used;
    int rc = GE_OK;

    for (i = 0; i < 9000; i++)
        again[i] = (u8)"ab *c* "[i % 7];
    while (n < 64 && (held[n] = mem_alloc(8000)) != 0)
        n++;
    for (i = 0; i < 60; i++) {
        used = mem_used();
        rc = f_load(i & 1 ? load_md : tx_txt_load, &d, again, 9000, 0);
        if (rc == GE_OK)
            tx_doc_free(d);
        else
            CHECK_EQ(rc, GE_NOMEM);
        if (i == 0)
            CHECK_EQ(rc, GE_NOMEM);
        CHECK_EQ(mem_used(), used);
        CHECK_EQ(mem_locks(), 0);
        if (mem_size(held[1]) > 400)
            CHECK_EQ(mem_resize(held[1], (u16)(mem_size(held[1]) - 400)),
                     GE_OK);
        else if (held[0] != 0) {
            mem_free(held[0]);
            held[0] = 0;
        }
    }
    CHECK_EQ(rc, GE_OK);
    while (n-- > 0)
        mem_free(held[n]);
}

/* tests/data/text/sample.md read and written as .gw and as Markdown. */
static void test_files(void)
{
#ifdef GUS_HOST
    static const char *const names[] = { "sample.gw", "sample2.md" };
    const char *top = os_getenv("GUS_TOP");
    char path[GUS_PATH_MAX];
    static u8 buf[512];
    TxDoc *d;
    IoRd r;
    IoWr w;
    OsFile f;
    i16 n;
    int i;

    if (top == NULL || *top == 0) {
        printf("files of tests/data/text skipped: GUS_TOP is not set\n");
        return;
    }
    gus_fmt(path, sizeof path, "%s/tests/data/text/sample.md", top);
    f = os_open(path, OS_RD);
    CHECK(f >= 0);
    io_rd_file(&r, f, buf, sizeof buf);
    CHECK_EQ(tx_md_load(&d, &r), GE_OK);
    os_close(f);
    for (i = 0; i < 2; i++) {
        io_wr_mem(&w, f_out, F_BUF);
        CHECK_EQ(i == 0 ? tx_gw_save(d, &w, 0) : tx_md_save(d, &w, 0),
                 GE_OK);
        gus_fmt(path, sizeof path, "%s/tests/data/text/%s", top, names[i]);
        f = os_open(path, OS_RD);
        CHECK(f >= 0);
        n = os_read(f, again, sizeof again);
        os_close(f);
        CHECK_EQ(n, w.len);
        CHECK_MEM(again, f_out, w.len);
    }
    tx_doc_free(d);
#endif
}

int main(int argc, char **argv)
{
    u32 used;

    os_init(argc, argv);
    CHECK_EQ(mem_init(160000UL, 60000UL, 0), GE_OK);
    used = mem_used();
    GT_RUN(test_txt_load);
    GT_RUN(test_txt_save);
    GT_RUN(test_txt_long);
    GT_RUN(test_md_blocks);
    GT_RUN(test_md_lists);
    GT_RUN(test_md_code);
    GT_RUN(test_md_inline);
    GT_RUN(test_md_guards);
    GT_RUN(test_md_tables);
    GT_RUN(test_md_title);
    GT_RUN(test_md_save);
    GT_RUN(test_md_crlf);
    GT_RUN(test_md_long);
    GT_RUN(test_random);
    GT_RUN(test_no_buffers);
    GT_RUN(test_no_memory);
    GT_RUN(test_files);
    CHECK_EQ(mem_used(), used);
    mem_shutdown();
    return GT_END();
}
