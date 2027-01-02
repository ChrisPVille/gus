/* t_find.c -- searching files: queries, .gw markup, long lines, directory
 * trees, pausing, registered kinds of files. */
#include "gusfind.h"
#include "guscore.h"
#include "gusmem.h"
#include "gtest.h"

static char here[GUS_PATH_MAX];
static char out[900];

/* ================= files ================= */

static OsFile file;

static void begin(const char *path)
{
    file = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(file >= 0);
}

static void put(const char *s)
{
    CHECK_EQ(os_write(file, s, (u16)strlen(s)), (i16)strlen(s));
}

static void make(const char *path, const char *text)
{
    begin(path);
    put(text);
    CHECK_EQ(os_close(file), GE_OK);
}

/* n bytes of a word that nothing else contains. */
static void fill(u32 n)
{
    static const char z[] = "zzzzzzzzz zzzzzzzzz zzzzzzzzz zzzzzzzzz ";
    u16 k;

    for (; n > 0; n -= k) {
        k = (u16)GUS_MIN(n, 40);
        CHECK_EQ(os_write(file, z, k), (i16)k);
    }
}

/* ================= running a query ================= */

static u16 pauses;
static u16 slice = 1000;
static FindStats stats;
static FindHit last;

/* All hits as "path:para:col+len ...", paths in lower case and without the
 * directory. */
static const char *run(const FindQuery *q, const char *const *roots, int n)
{
    const u32 used = mem_used();
    Find *f;
    FindHit h;
    const char *p;
    char one[GUS_PATH_MAX + 40], *s;
    int rc = find_begin(&f, q, roots, n);

    out[0] = 0;
    pauses = 0;
    if (rc != GE_OK) {
        gus_fmt(out, sizeof out, "error %d", rc);
        CHECK_EQ(mem_used(), used);
        return out;
    }
    while ((rc = find_next(f, slice, &h)) != GE_EOF) {
        if (rc == GE_BUSY) {
            pauses++;
            continue;
        }
        CHECK_EQ(rc, GE_OK);
        last = h;
        p = find_path(f);
        if (strncmp(p, here, strlen(here)) == 0)
            p += strlen(here) + (here[strlen(here) - 1] != '/');
        gus_fmt(one, sizeof one, "%s%s:%lu:%u+%u", out[0] ? " " : "", p,
                (unsigned long)h.para, h.col, h.len);
        for (s = one; *s; s++)
            *s = (char)gus_tolower((u8)*s);
        gus_strlcat(out, one, sizeof out);
    }
    find_stats(f, &stats);
    find_end(f);
    CHECK_EQ(mem_used(), used);
    return out;
}

/* text in files of these kinds in the directory tr. */
static const char *look(const char *text, u16 flags, const char *exts)
{
    static FindQuery q;
    static char root[GUS_PATH_MAX];
    const char *roots[1];

    memset(&q, 0, sizeof q);
    gus_strlcpy(q.text, text, sizeof q.text);
    gus_strlcpy(q.exts, exts, sizeof q.exts);
    q.flags = flags;
    os_path_join(root, sizeof root, here, "tr");
    roots[0] = root;
    return run(&q, roots, 1);
}

/* ================= tests ================= */

static void test_words(void)
{
    make("tr/a.txt", "The quick brown fox\r\njumps over the lazy dog\r\n"
                     "\r\nThe dog sleeps; the fox does not");
    CHECK_STR(look("fox", 0, "txt"), "tr/a.txt:1:16+3 tr/a.txt:4:20+3");
    CHECK_STR(look("FOX", 0, "txt"), "tr/a.txt:1:16+3 tr/a.txt:4:20+3");
    CHECK_STR(look("FOX", FQ_CASE, "txt"), "");
    CHECK_STR(look("The", FQ_CASE, "txt"), "tr/a.txt:1:0+3 tr/a.txt:4:0+3");
    CHECK_STR(look("fox dog", 0, "txt"), "tr/a.txt:4:20+3");
    CHECK_STR(look("dog sleeps", 0, "txt"), "tr/a.txt:4:8+6");
    CHECK_STR(look("lazy dog", FQ_PHRASE, "txt"), "tr/a.txt:2:15+8");
    CHECK_STR(look("dog lazy", FQ_PHRASE, "txt"), "");
    CHECK_STR(look("jumps \"lazy dog\"", 0, "txt"), "tr/a.txt:2:15+8");
    CHECK_STR(look("sleep", FQ_WORD, "txt"), "");
    CHECK_STR(look("sleeps", FQ_WORD, "txt"), "tr/a.txt:4:8+6");
    CHECK_STR(look("not", FQ_WORD, "txt"), "tr/a.txt:4:29+3");
    CHECK_STR(look("x", 0, "txt"), "tr/a.txt:1:18+1 tr/a.txt:4:22+1");
    CHECK_STR(last.snip, "The dog sleeps; the fox does not");
    CHECK_EQ(last.at, 22);
    CHECK_EQ(last.n, 1);
    CHECK_EQ(last.exact, 1);
    CHECK_STR(look("unheard", 0, "txt"), "");
}

static void test_regex(void)
{
    CHECK_STR(look("^the", FQ_REGEX, "txt"), "tr/a.txt:1:0+3 tr/a.txt:4:0+3");
    CHECK_STR(look("^the", FQ_REGEX | FQ_CASE, "txt"), "");
    CHECK_STR(look("dog$", FQ_REGEX, "txt"), "tr/a.txt:2:20+3");
    CHECK_STR(look("[jq]u[a-z]+", FQ_REGEX, "txt"),
              "tr/a.txt:1:4+5 tr/a.txt:2:0+5");
    CHECK_STR(look("not$", FQ_REGEX, "txt"), "tr/a.txt:4:29+3");
    CHECK_STR(look("(", FQ_REGEX, "txt"), "error -6");
}

static void test_gw(void)
{
    static const u8 line[] = "@p:c2 a \\b{b\\{\\i{c}\\}}\\f{page}\\\\d}";
    u8 text[60], exact;

    CHECK_EQ(find_gw_line(line, sizeof line - 1, text, &exact), 9);
    CHECK_MEM(text, "a b{c}\\d}", 9);
    CHECK_EQ(exact, 0);
    CHECK_EQ(find_gw_line((const u8 *)"@p", 2, text, &exact), 0);
    CHECK_EQ(exact, 1);

    CHECK_EQ(find_gw_line((const u8 *)"@p a\\cs{12}b\\ce{12}c", 20, text,
                          &exact), 3);
    CHECK_MEM(text, "abc", 3);
    CHECK_EQ(exact, 1);

    make("tr/b.gw", "%gus write 1\n%title secret\n"
         "@h1 Heading\n"
         "@p half b\\b{old wo}rd\n"
         "@body plain body\n"
         "@p page \\f{page} of\n"
         "@p\n"
         "@p % not a header, secret\n");
    CHECK_STR(look("bold", 0, "gw"), "tr/b.gw:2:5+4");
    CHECK_EQ(last.exact, 1);
    CHECK_STR(last.snip, "half bold word");
    CHECK_STR(look("word", FQ_WORD, "gw"), "tr/b.gw:2:10+4");
    CHECK_STR(look("body", 0, "gw"), "tr/b.gw:3:6+4");
    CHECK_STR(look("h1", 0, "gw"), "");
    CHECK_STR(look("page", 0, "gw"), "tr/b.gw:4:0+4");
    CHECK_EQ(last.exact, 0);
    CHECK_STR(look("f{", 0, "gw"), "");
    CHECK_STR(look("secret", 0, "gw"), "tr/b.gw:6:16+6");
    CHECK_STR(look("^heading$", FQ_REGEX, "gw"), "tr/b.gw:1:0+7");
}

/* Files in UTF-8 and in code page 1252: the word is typed once, and the places
 * are counted in characters, wherever the first such character is. */
static void test_chars(void)
{
    char want[40], name[2][12];
    u16 lines, i;
    int k;

    make("tr/u.txt", "na\xC3\xAFve caf\xC3\xA9\nna\xEFve \xE2\x82\xAC caf\xE9\n");
    CHECK_STR(look("caf\xE9", 0, "txt"), "tr/u.txt:1:6+4 tr/u.txt:2:8+4");
    CHECK_STR(look("\x80", 0, "txt"), "tr/u.txt:2:6+1");
    CHECK_STR(last.snip, "na\xEFve \x80 caf\xE9");
    make("tr/u.txt", "");
    make("tr/u.gw", "%gus write 1\n%charset utf-8\n%title \xC3\xA9\n"
         "@p a\n@p \\b{\xC3\xA9}t\xC3\xA9\n");
    CHECK_STR(look("\xE9t\xE9", 0, "gw"), "tr/u.gw:2:0+3");
    /* The first one is somewhere, and at every place of a read. */
    strcpy(name[0], "caf\xE9");
    strcpy(name[1], "end");
    for (i = 0; i < 24; i++) {
        begin("tr/u.gw");
        put("%gus write 1\n");
        fill(0);
        lines = (u16)(i % 3 * 97);
        for (k = 0; k < (int)lines; k++)
            put(k % 2 ? "@p some line of the text, as many as it takes\n"
                      : "@p zz\n");
        put("@p ");
        fill((u32)(i % 8) + 3);
        for (k = 0; k < 300; k++)
            put("\xC3\xA9\xE2\x82\xAC ");
        put(" caf\xC3\xA9\n@p\n@p x caf\xE9 end\n");
        CHECK_EQ(os_close(file), GE_OK);
        gus_fmt(want, sizeof want, "tr/u.gw:%u:%u+4 tr/u.gw:%u:2+4",
                lines + 1, i % 8 + 3 + 901, lines + 3);
        CHECK_STR(look(name[0], 0, "gw"), want);
        gus_fmt(want, sizeof want, "tr/u.gw:%u:7+3", lines + 3);
        CHECK_STR(look(name[1], 0, "gw"), want);
    }
    os_remove("tr/u.gw");
    os_remove("tr/u.txt");
}

/* Lines longer than any buffer, and matches across the reads. */
static void test_long(void)
{
    make("tr/c.txt", "first\n");
    begin("tr/c.txt");
    put("first\n");
    fill(4096 - 6 - 3);
    put("needle\nsecond\n");
    fill(5000);
    put("needle");
    fill(5000);
    put("needle\nlast needle");
    os_close(file);
    CHECK_STR(look("needle", 0, "txt"),
              "tr/c.txt:2:4087+6 tr/c.txt:4:5000+6 tr/c.txt:5:5+6");
    CHECK_STR(look("needle$", FQ_REGEX, "txt"),
              "tr/c.txt:2:4087+6 tr/c.txt:4:10006+6 tr/c.txt:5:5+6");
    CHECK_STR(look("second", 0, "txt"), "tr/c.txt:3:0+6");

    /* Marks where the pieces of a line are cut. */
    begin("tr/d.gw");
    put("%gus write 1\n@p ");
    fill(2040);
    put("\\b{\\i{nee}\\u{dle}}\\\\ ");
    fill(3000);
    put("\\f{needle}\n@p needle\n");
    os_close(file);
    CHECK_STR(look("needle", 0, "gw"), "tr/d.gw:1:2040+6 tr/d.gw:2:0+6");
    CHECK_STR(look("needle\\", 0, "gw"), "tr/d.gw:1:2040+7");
    CHECK_EQ(os_remove("tr/d.gw"), GE_OK);
}

/* At every offset near the border of two reads and of a carry. */
static void test_borders(void)
{
    char want[60];
    u16 i, at;

    os_mkdir("tr/x");
    for (i = 0; i < 24; i++) {
        at = (u16)((i < 12 ? 2042 : 4084) + i % 12);
        begin("tr/x/e.gw");
        put("@p ");
        fill(at);
        put("a\\b{bc}d");
        fill(100);
        put("\n@p abcd\n");
        os_close(file);
        gus_fmt(want, sizeof want, "tr/x/e.gw:1:%u+4 tr/x/e.gw:2:0+4", at);
        CHECK_STR(look("abcd", 0, "gw"), want);
    }
    CHECK_EQ(os_remove("tr/x/e.gw"), GE_OK);
    CHECK_EQ(os_rmdir("tr/x"), GE_OK);
}

static void test_huge(void)
{
    char s[40];
    u16 i;

    begin("tr/huge.txt");
    for (i = 0; i < 3000; i++) {
        gus_fmt(s, sizeof s, "line %u of a long file, number %u\n", i, i);
        put(s);
        fill(60);
        put("\n");
    }
    os_close(file);
    slice = 0;                  /* one unit of work at a time */
    CHECK_STR(look("number 2999", FQ_PHRASE, "txt"),
              "tr/huge.txt:5999:26+11");
    CHECK(pauses > 60);
    CHECK(stats.kb > 270);
    slice = 1000;
    CHECK_EQ(os_remove("tr/huge.txt"), GE_OK);
}

/* ---- against a simple search ---- */

static u16 dice(u16 n)
{
    static u32 seed = 7;

    seed = seed * 1103515245UL + 12345;
    return (u16)(((u16)(seed >> 16) & 0x7FFF) % n);
}

#define PARAS 260

/* Bits: which words a paragraph has. */
static u8 has[PARAS];

/* A document of about 10 KB; words with marks inside among them, and in the
 * first part only few. */
static void make_mixed(void)
{
    static const char *const plain[] = { "apple", "pear", "fig", "plumtree" };
    static const char *const marked[] = {
        "ap\\b{pl}e", "\\i{pe}ar", "f\\cs{3}ig\\ce{3}", "plum\\u{t\\b{re}e}"
    };
    char line[200];
    u16 i, k, w, few = dice(3);

    begin("tr/mixed.gw");
    put("%gus write 1\n%title fig apple\n");
    for (i = 0; i < PARAS; i++) {
        has[i] = 0;
        strcpy(line, dice(4) == 0 ? "@h1 " : "@p ");
        for (k = dice(9); k > 0; k--) {
            w = dice(i < 40 * few ? 400 : 12);
            if (w < 4) {
                has[i] |= (u8)(1 << w);
                strcat(line, dice(5) == 0 ? marked[w] : plain[w]);
            } else {
                strcat(line, w == 5 ? "\\\\ap" : "nothing");
            }
            strcat(line, " ");
        }
        strcat(line, "\n");
        put(line);
    }
    os_close(file);
}

static void check_mixed(const char *text, u16 flags, u8 want)
{
    static const char *const roots[] = { "tr" };
    static FindQuery q;
    Find *f;
    FindHit h;
    u16 i = 0;
    int rc;

    memset(&q, 0, sizeof q);
    strcpy(q.text, text);
    strcpy(q.name, "mixed.gw");
    q.flags = flags;
    CHECK_EQ(find_begin(&f, &q, roots, 1), GE_OK);
    while ((rc = find_next(f, 0, &h)) != GE_EOF) {
        if (rc != GE_OK)
            continue;
        while (i < PARAS && (has[i] & want) != want)
            i++;
        CHECK_EQ(h.para, i + 1);
        i++;
    }
    while (i < PARAS && (has[i] & want) != want)
        i++;
    CHECK_EQ(i, PARAS);
    find_end(f);
}

static void test_mixed(void)
{
    u16 i;

    for (i = 0; i < 12; i++) {
        make_mixed();
        check_mixed("apple", 0, 1);
        check_mixed("FIG", 0, 4);
        check_mixed("fig pear", 0, 6);
        check_mixed("pear apple plumtree fig", FQ_WORD, 15);
        check_mixed("plum[t]ree", FQ_REGEX, 8);
    }
    os_remove("tr/mixed.gw");
}

static void test_binary(void)
{
    static const char bin[] = "fox\0fox";

    begin("tr/bin.txt");
    os_write(file, bin, sizeof bin);
    os_close(file);
    CHECK_STR(look("fox", 0, "txt"), "tr/a.txt:1:16+3 tr/a.txt:4:20+3");
    CHECK_EQ(stats.files, 3);
    CHECK_EQ(stats.failed, 0);
    CHECK_EQ(os_remove("tr/bin.txt"), GE_OK);
}

/* ================= trees ================= */

static void test_tree(void)
{
    static FindQuery q;
    static char r1[GUS_PATH_MAX], r2[GUS_PATH_MAX];
    const char *roots[3];
    char name[40];
    u16 i;

    os_mkdir("wk");
    os_mkdir("wk/bb");
    os_mkdir("wk/bb/deep");
    os_mkdir("wk/aa");
    os_mkdir("wk/cc");
    make("wk/z.gw", "@p fox\n");
    make("wk/m.md", "fox\n");
    make("wk/bb/2.gw", "@p fox\n");
    make("wk/bb/1.gw", "@p fox\n");
    make("wk/bb/deep/3.gw", "@p fox\n");
    make("wk/cc/4.txt", "fox\nfox\n");
    make("wk/prog.c", "fox\n");
    memset(&q, 0, sizeof q);
    strcpy(q.text, "fox");
    os_path_join(r1, sizeof r1, here, "wk");
    os_path_join(r2, sizeof r2, here, "wk/bb");
    roots[0] = r2;
    roots[1] = r1;
    roots[2] = r1;
    CHECK_STR(run(&q, roots, 3),
              "wk/m.md:1:0+3 wk/z.gw:1:0+3 wk/bb/1.gw:1:0+3 wk/bb/2.gw:1:0+3 "
              "wk/bb/deep/3.gw:1:0+3 wk/cc/4.txt:1:0+3 wk/cc/4.txt:2:0+3");
    CHECK_EQ(stats.files, 6);
    q.per_file = 1;
    strcpy(q.name, "?.txt");
    CHECK_STR(run(&q, roots, 3), "wk/cc/4.txt:1:0+3");
    strcpy(q.name, "ROG");
    CHECK_STR(run(&q, roots, 3), "");
    strcpy(q.exts, "*");
    CHECK_STR(run(&q, roots, 3), "wk/prog.c:1:0+3");
    /* By name only. */
    q.text[0] = 0;
    CHECK_STR(run(&q, roots, 3), "wk/prog.c:0:0+0");
    q.name[0] = 0;
    strcpy(q.exts, "c;md");
    CHECK_STR(run(&q, roots, 3), "wk/m.md:0:0+0 wk/prog.c:0:0+0");
    /* By date. */
    q.to = 1000000UL;
    CHECK_STR(run(&q, roots, 3), "");
    q.to = 0;
    q.from = 1000000UL;
    CHECK_STR(run(&q, roots, 3), "wk/m.md:0:0+0 wk/prog.c:0:0+0");
    roots[0] = "nowhere";
    CHECK_STR(run(&q, roots, 1), "");
    CHECK_EQ(stats.failed, 1);

    /* More files in a directory than are kept at a time, with a directory
     * among them. */
    for (i = 0; i < 250; i++) {
        gus_fmt(name, sizeof name, "wk/aa/f%03u.gw", (i * 7) % 250);
        make(name, i == 249 || i == 0 ? "@p fox\n" : "@p dog\n");
    }
    os_mkdir("wk/aa/f100");
    make("wk/aa/f100/x.gw", "@p fox\n");
    memset(&q, 0, sizeof q);
    strcpy(q.text, "fox");
    strcpy(q.name, "*f*");
    roots[0] = r1;
    CHECK_STR(run(&q, roots, 1), "wk/aa/f000.gw:1:0+3 wk/aa/f243.gw:1:0+3");
    CHECK_EQ(stats.files, 250);
    q.name[0] = 0;
    strcpy(q.exts, "gw");
    run(&q, roots, 1);
    CHECK(strstr(out, "wk/aa/f243.gw:1:0+3 wk/aa/f100/x.gw:1:0+3 "
                 "wk/bb/1.gw") != NULL);
    for (i = 0; i < 250; i++) {
        gus_fmt(name, sizeof name, "wk/aa/f%03u.gw", i);
        CHECK_EQ(os_remove(name), GE_OK);
    }
}

#if GUS_UNIX
static void test_links(void)
{
    static FindQuery q;
    const char *roots[1];

    roots[0] = "wk/bb";
    CHECK_EQ(os_run("ln -s ../bb wk/bb/loop; ln -s nothing wk/bb/none.gw; "
                    "mkdir wk/bb/.hid; echo fox > wk/bb/.hid/a.txt",
                    NULL, NULL), 0);
    memset(&q, 0, sizeof q);
    strcpy(q.text, "fox");
    CHECK_STR(run(&q, roots, 1), "wk/bb/1.gw:1:0+3 wk/bb/2.gw:1:0+3 "
              "wk/bb/deep/3.gw:1:0+3");
    CHECK_EQ(stats.skipped, 1);
    CHECK_EQ(stats.failed, 0);
    q.flags = FQ_HIDDEN;
    CHECK_STR(run(&q, roots, 1), "wk/bb/1.gw:1:0+3 wk/bb/2.gw:1:0+3 "
              "wk/bb/.hid/a.txt:1:0+3 wk/bb/deep/3.gw:1:0+3");
}
#endif

/* ================= extensions ================= */

/* Lines "number|text": only the text counts, and the number is what the
 * paragraphs are counted by. */
static u16 rec_line(void *state, const u8 *line, u16 n, u8 *text, u32 *para)
{
    u8 *seen = (u8 *)state;
    u16 i;

    CHECK_EQ(*seen, *para == 1 ? 0 : 1);
    *seen = 1;
    for (i = 0; i < n && line[i] != '|'; i++)
        ;
    if (i == n)
        return 0;
    *para = (u32)(line[0] - '0');
    memcpy(text, line + i + 1, (size_t)(n - i - 1));
    return (u16)(n - i - 1);
}

static const FindType rec_type = { "rc;rd", rec_line, NULL };

static int idx_begin(void **state, const FindQuery *q,
                     const char *const *roots, int n)
{
    static u8 at;

    if (q->flags & FQ_REGEX)
        return GE_UNSUPPORTED;
    at = 0;
    *state = &at;
    return GE_OK;
}

static int idx_next(void *state, char *path, u16 size, FindStats *st)
{
    u8 *at = (u8 *)state;

    if (*at == 2)
        return GE_EOF;
    gus_strlcpy(path, (*at)++ == 0 ? "wk/z.gw" : "wk/gone.gw", size);
    return GE_OK;
}

static void idx_end(void *state)
{
}

static const FindSource idx_source = { idx_begin, idx_next, idx_end };

static void test_extend(void)
{
    static FindQuery q;
    const char *roots[1];

    make("wk/r.rc", "head fox\n7|seven fox\n8|eight\n9|fox");
    roots[0] = "wk";
    memset(&q, 0, sizeof q);
    strcpy(q.text, "fox");
    strcpy(q.name, "r.rc");
    CHECK_STR(run(&q, roots, 1), "");
    CHECK_EQ(find_type_add(&rec_type), GE_OK);
    CHECK_EQ(find_type_add(&rec_type), GE_OK);
    CHECK(find_type_of("x/y.RD") == &rec_type);
    CHECK(find_type_of("x/y.gw") == NULL);
    CHECK_STR(run(&q, roots, 1), "wk/r.rc:7:6+3 wk/r.rc:9:0+3");

    find_set_source(&idx_source);
    CHECK_STR(run(&q, roots, 1), "wk/z.gw:1:0+3");
    CHECK_EQ(stats.failed, 1);
    q.flags = FQ_REGEX;
    CHECK_STR(run(&q, roots, 1), "wk/r.rc:7:6+3 wk/r.rc:9:0+3");
    find_set_source(NULL);
}

/* Ending a search at any moment frees everything. */
static void test_cancel(void)
{
    static FindQuery q;
    const u32 used = mem_used();
    const char *roots[1];
    Find *f;
    FindHit h;
    u16 i, k;

    roots[0] = "wk";
    memset(&q, 0, sizeof q);
    strcpy(q.text, "fox");
    for (i = 0; i < 30; i++) {
        CHECK_EQ(find_begin(&f, &q, roots, 1), GE_OK);
        for (k = 0; k < i; k++)
            find_next(f, 0, &h);
        find_end(f);
        CHECK_EQ(mem_used(), used);
    }
    find_end(NULL);
}

/* Directories without a file that is wanted: the walk comes back all the same,
 * as somebody may have pressed a key (OWN-22). */
static void test_empty_dirs(void)
{
#ifdef GUS_HOST
    const u16 dirs = 1500;
#else
    const u16 dirs = 40;
#endif
    const char *root = here;
    FindQuery q;
    FindHit hit;
    Find *f;
    char path[40];
    u32 t0, t;
    u16 i, busy = 0;
    int rc, tries;

    os_mkdir("empty");
    for (i = 0; i < dirs; i++) {
        gus_fmt(path, sizeof path, "empty/d%u", (unsigned)i);
        os_mkdir(path);
    }
    CHECK_EQ(os_path_abs(here, sizeof here, "empty"), GE_OK);
    memset(&q, 0, sizeof q);
    gus_strlcpy(q.exts, "gw", sizeof q.exts);
    /* Again if the machine has stopped the test in the middle of a call. */
    for (tries = 0; tries < 5; tries++) {
        CHECK_EQ(find_begin(&f, &q, &root, 1), GE_OK);
        busy = 0;
        t0 = os_ticks();
        while ((rc = find_next(f, FIND_SLICE_MS, &hit)) == GE_BUSY)
            busy++;
        t = os_ticks() - t0;
        CHECK_EQ(rc, GE_EOF);
        find_end(f);
        if (t < 200 || busy >= t / 100)
            break;
    }
    CHECK(tries < 5);
}

static void test_names(void)
{
    CHECK(find_name_fits("Report.gw", "port"));
    CHECK(find_name_fits("Report.gw", "REPORT.GW"));
    CHECK(!find_name_fits("Report.gw", "*port"));
    CHECK(find_name_fits("Report.gw", "*port*"));
    CHECK(find_name_fits("Report.gw", "r*.g?"));
    CHECK(find_name_fits("aXbXc", "a*x?"));
    CHECK(!find_name_fits("Report.gw", "r*.g"));
    CHECK(!find_name_fits("ab", "a?b"));
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(120000UL, 60000UL, 0), GE_OK);
    CHECK_EQ(os_getcwd(here, sizeof here), GE_OK);
    os_mkdir("tr");
    GT_RUN(test_words);
    GT_RUN(test_regex);
    GT_RUN(test_gw);
    GT_RUN(test_chars);
    GT_RUN(test_long);
    GT_RUN(test_borders);
    GT_RUN(test_huge);
    GT_RUN(test_mixed);
    GT_RUN(test_binary);
    GT_RUN(test_tree);
#if GUS_UNIX
    GT_RUN(test_links);
#endif
    GT_RUN(test_extend);
    GT_RUN(test_cancel);
    GT_RUN(test_names);
    GT_RUN(test_empty_dirs);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ(mem_locks(), 0);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
