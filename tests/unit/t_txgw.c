/* t_txgw.c -- the native format: every rule of docs/formats/gw.md, byte
 * exact round trips, damaged input, random documents. */
#include "t_txfmt.h"

#define HEAD "%gus write 1\n"

static u8 again[F_BUF];

#ifdef GUS_HOST
#define ROUNDS 4000
#else
#define ROUNDS 40
#endif

static int load_gw(TxDoc **d, IoRd *r, int x)
{
    (void)x;
    return tx_gw_load(d, r);
}

static int save_gw(const TxDoc *d, IoWr *w, int x, int crlf)
{
    static u8 out[F_BUF];
    static u16 bytes;
    TxGwStep st;
    IoWr v;
    int rc, n;

    (void)x;
    rc = tx_gw_save(d, w, crlf);
    if (rc != GE_OK)
        return rc;
    /* In steps it is the same. */
    bytes = (u16)(bytes * 7 % 1009 + 1);
    memset(&st, 0, sizeof st);
    st.crlf = (u8)crlf;
    io_wr_mem(&v, out, sizeof out);
    for (n = 0; n < 30000; n++)
        if ((rc = tx_gw_step(d, &st, &v, bytes, "write")) != GE_BUSY)
            break;
    CHECK_EQ(rc, GE_OK);
    CHECK_EQ(v.len, w->len);
    CHECK_MEM(out, w->buf, v.len);
    return rc;
}

static TxDoc *must_load(const char *s)
{
    TxDoc *d = NULL;

    CHECK_EQ(f_load(load_gw, &d, s, (u16)strlen(s), 0), GE_OK);
    if (d == NULL) {
        printf("  cannot load \"%s\"\n", s);
        (void)tx_doc_new(&d);
    }
    CHECK(f_ok(d));
    return d;
}

/* The body `in` is read as `want` (see f_show) and written as `out`; that is
 * read as the same and written the same way. NULL: `out` is `in`. */
static void body(const char *in, const char *want, const char *out)
{
    static char file[2000];
    TxDoc *d;
    int pass;

    if (out == NULL)
        out = in;
    gus_fmt(file, sizeof file, "%s%s", HEAD, in);
    for (pass = 0; pass < 2; pass++) {
        d = must_load(file);
        CHECK_STR(f_show(d), want);
        CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
        CHECK_STR((char *)f_out + sizeof HEAD - 1, out);
        tx_doc_free(d);
        gus_fmt(file, sizeof file, "%s%s", HEAD, out);
    }
}

static int load_rc(const char *s)
{
    TxDoc *d = NULL;
    int rc = f_load(load_gw, &d, s, (u16)strlen(s), 0);

    if (rc == GE_OK)
        tx_doc_free(d);
    else
        CHECK(d == NULL);
    return rc;
}

static void test_version(void)
{
    CHECK_EQ(load_rc("%gus write 1\n"), GE_OK);
    CHECK_EQ(load_rc("%gus write 1"), GE_OK);
    CHECK_EQ(load_rc("%gus write 1\r\n"), GE_OK);
    CHECK_EQ(load_rc("%gus write 2\n@p x\n"), GE_VERSION);
    CHECK_EQ(load_rc("%gus write 10\n"), GE_VERSION);
    CHECK_EQ(load_rc("%gus write \n"), GE_FORMAT);
    CHECK_EQ(load_rc("%gus write 1a\n"), GE_FORMAT);
    CHECK_EQ(load_rc("%gus write 1 \n"), GE_FORMAT);
    CHECK_EQ(load_rc("%gus calc 1\n"), GE_FORMAT);
    CHECK_EQ(load_rc("\xEF\xBB\xBF%gus write 1\n"), GE_FORMAT);
    CHECK_EQ(load_rc("@p x\n"), GE_FORMAT);
    CHECK_EQ(load_rc("\n%gus write 1\n"), GE_FORMAT);
    CHECK_EQ(load_rc(""), GE_FORMAT);
}

/* The same format for other kinds of documents. */
static void test_kinds(void)
{
    static const char file[] = "%gus show 1\n%title A\n@slide B\n@note c\n";
    static u8 out[80];
    TxDoc *d;
    IoRd r;
    IoWr w;

    CHECK_EQ(load_rc(file), GE_FORMAT);
    io_rd_mem(&r, (const u8 *)file, sizeof file - 1);
    CHECK_EQ(tx_gw_load_as(&d, &r, "sho"), GE_FORMAT);
    io_rd_mem(&r, (const u8 *)"%gus show 2\n", 12);
    CHECK_EQ(tx_gw_load_as(&d, &r, "show"), GE_VERSION);
    io_rd_mem(&r, (const u8 *)file, sizeof file - 1);
    CHECK_EQ(tx_gw_load_as(&d, &r, "show"), GE_OK);
    io_wr_mem(&w, out, sizeof out);
    CHECK_EQ(tx_gw_save_as(d, &w, 0, "show"), GE_OK);
    CHECK_EQ(w.len, sizeof file - 1);
    CHECK_MEM(out, file, sizeof file - 1);
    tx_doc_free(d);
}

static void test_header(void)
{
    static const char file[] = HEAD
        "%title Third-quarter report\n"
        "%x-new_1 kept  as is \n"
        "%Bad key\n"
        "%\n"
        "%lang\n"
        "%toolongkeytoolong x\n"
        "%_raw1 odd\n"
        "%page a4 margins=25mm\n"
        "@p x\n";
    TxDoc *d = must_load(file);

    CHECK_EQ(tx_prop_count(d), 8);
    CHECK_STR(tx_prop_get(d, "title"), "Third-quarter report");
    CHECK_STR(tx_prop_get(d, "x-new_1"), "kept  as is ");
    CHECK_STR(tx_prop_get(d, "_raw1"), "%Bad key");
    CHECK_STR(tx_prop_get(d, "_raw2"), "%");
    CHECK_STR(tx_prop_get(d, "lang"), "");
    CHECK_STR(tx_prop_get(d, "_raw3"), "%toolongkeytoolong x");
    CHECK_STR(tx_prop_get(d, "_raw4"), "%_raw1 odd");
    CHECK_STR(tx_prop_key(d, 7), "page");
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    CHECK_STR((char *)f_out, file);
    /* Values that would break the file. */
    CHECK_EQ(tx_prop_set(d, "title", "two\nlines\r"), GE_OK);
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    CHECK(strncmp((char *)f_out + sizeof HEAD - 1, "%title two lines\n",
                  17) == 0);
    tx_doc_free(d);

    /* A repeated key replaces the value; '%' later on is text. */
    d = must_load(HEAD "%a 1\n%b 2\n%a 3\n@p x\n%c 4\n");
    CHECK_EQ(tx_prop_count(d), 2);
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    CHECK_STR((char *)f_out, HEAD "%a 3\n%b 2\n@p x\n@p %c 4\n");
    tx_doc_free(d);
}

static void test_header_limits(void)
{
    static char file[1200];
    TxDoc *d;
    int i;

    gus_strlcpy(file, HEAD "%title ", sizeof file);
    i = (int)strlen(file);
    memset(file + i, 'v', 255);
    gus_strlcpy(file + i + 255, "\n@p x\n", 10);
    d = must_load(file);
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    CHECK_STR((char *)f_out, file);
    tx_doc_free(d);
    /* What cannot be kept is refused, not lost. */
    gus_strlcpy(file + i + 255, "v\n@p x\n", 10);
    file[i + 255] = 'v';
    CHECK_EQ(load_rc(file), GE_TOOBIG);
    memset(file + i, 'v', 600);
    file[i + 600] = '\0';
    CHECK_EQ(load_rc(file), GE_TOOBIG);
    gus_strlcpy(file, HEAD, sizeof file);
    for (i = 0; i < 65; i++)
        gus_fmt(file + strlen(file), 20, "%%k%d x\n", i);
    CHECK_EQ(load_rc(file), GE_TOOBIG);
    CHECK_EQ(mem_locks(), 0);
}

static void test_paragraphs(void)
{
    body("@p\n", "p:\n", NULL);
    body("", "p:\n", "@p\n");
    body("@h1 Results\n@p One\n@li Two\n@li2 Three\n@tr a\tb\n@th c\t\n",
         "h1:Results\np:One\nli:Two\nli2:Three\ntr:a~tb\nth:c~t\n", NULL);
    body("@p:l a\n@p:c b\n@p:r c\n@p:pb d\n@h2:kn e\n@p:c,pb,kn f\n",
         "p/100:a\np/200:b\np/300:c\np/400:d\nh2/800:e\np/e00:f\n", NULL);
    body("@p:kn,c a\n@p:c,r b\n@p:zz,pb,,c c\n@p: d\n@p:c\n",
         "p/a00:a\np/300:b\np/600:c\np:d\np/200:\n",
         "@p:c,kn a\n@p:r b\n@p:c,pb c\n@p d\n@p:c\n");
    /* No tag: the line is text. */
    body("plain\n\n more\n@P x\n@ x\n@\n@p\tx\n@toolongtoolong16 x\n@a,b\n",
         "p:plain\np:\np: more\np:@P x\np:@ x\np:@\np:@p~tx\n"
         "p:@toolongtoolong16 x\np:@a,b\n",
         "@p plain\n@p\n@p  more\n@p @P x\n@p @ x\n@p @\n@p @p\tx\n"
         "@p @toolongtoolong16 x\n@p @a,b\n");
    /* Blanks belong to the text, but for the one that separates. */
    body("@p  two \n@p \n", "p: two \np:\n", "@p  two \n@p\n");
    body("@p last", "p:last\n", "@p last\n");
    body("@p caf\xC3\xA9 \xFF\x80\n", "p:caf\xC3\xA9 \xFF\x80\n", NULL);
}

static void test_styles(void)
{
    static char file[1200];
    TxDoc *d;
    int i;

    body("@table link=gus:/finance/q3.gc#Summary!B2:F9\n@my_st-1:c x\n"
         "@table y\n",
         "table:link=gus:/finance/q3.gc#Summary!B2:F9\nmy_st-1/200:x\n"
         "table:y\n", NULL);
    d = must_load(HEAD "@zeta a\n@alpha b\n@zeta c\n@quote d\n@code e\n"
                  "@caption f\n@title g\n@ol h\n@ol2 i\n@ol3 j\n@li3 k\n"
                  "@h3 l\n@h4 m\n");
    CHECK_EQ(tx_style_id(d, "zeta", 0), TXS_USER);
    CHECK_EQ(tx_style_id(d, "alpha", 0), TXS_USER + 1);
    CHECK_EQ(tx_style_count(d), TXS_USER + 2);
    CHECK_EQ(tx_para_attr(d->text, tx_para_pos(d->text, 11)), TXS_H3);
    tx_doc_free(d);
    gus_strlcpy(file, HEAD, sizeof file);
    for (i = 0; i < TXS_MAX - TXS_USER; i++)
        gus_fmt(file + strlen(file), 20, "@s%d x\n", i);
    CHECK_EQ(load_rc(file), GE_OK);
    gus_strlcat(file, "@more x\n", sizeof file);
    CHECK_EQ(load_rc(file), GE_TOOBIG);
}

static void test_marks(void)
{
    body("@p \\b{1}\\i{2}\\u{3}\\sup{4}\\sub{5}\\m{6}\\s{7}\\ins{8}"
         "\\del{9}\\fn{a}\\f{page}\n",
         "p:<1>1<2>2<4>3<8>4<10>5<20>6<40>7<80>8<100>9<200>a<400>page\n",
         NULL);
    body("@p a \\b{bold \\i{both} b} c\n",
         "p:a <1>bold <3>both<1> b<0> c\n", NULL);
    /* The order of nesting is fixed. */
    body("@p \\i{\\b{x}y}\n", "p:<3>x<2>y\n", "@p \\b{\\i{x}}\\i{y}\n");
    body("@p \\f{\\fn{\\del{\\ins{\\s{\\m{\\sub{\\sup{\\u{\\i{\\b{x}}}}}}"
         "}}}}}\n", "p:<7ff>x\n",
         "@p \\b{\\i{\\u{\\sup{\\sub{\\m{\\s{\\ins{\\del{\\fn{\\f{x}}}}}}"
         "}}}}}\n");
    body("@p \\b{a}\\b{b}\\b{}\\b{\\b{c}d}\n", "p:<1>abcd\n",
         "@p \\b{abcd}\n");
    /* Notes and fields side by side stay two. */
    body("@p x\\fn{a}\\fn{b}\\f{page}\\f{date}\n",
         "p:x<200>a!b<400>page!date\n",
         "@p x\\fn{a}\\b{}\\fn{b}\\f{page}\\b{}\\f{date}\n");
    body("@p x\\fn{a}\\b{}\\fn{b}\n", "p:x<200>a!b\n", NULL);
    /* One whose look changes, as version 0.1 wrote it, stays one. */
    body("@p \\fn{a}\\b{\\fn{b}}\\fn{c}\n",
         "p:<200>a<201>b<200>c\n", NULL);
    /* Escapes, and braces that are only text. */
    body("@p a\\\\b\\{c\\}d\n", "p:a\\b{c}d\n", NULL);
    body("@p {x} \\b{a{b}c}d}\n", "p:{x} <1>a{b}c<0>d}\n",
         "@p \\{x\\} \\b{a\\{b\\}c}d\\}\n");
    body("@p \\b{open \\i{more\n@p next\n", "p:<1>open <3>more\np:next\n",
         "@p \\b{open \\i{more}}\n@p next\n");
    body("@p end\\\n@p \\b{end\\\n", "p:end\\\np:<1>end\\\n",
         "@p end\\\\\n@p \\b{end\\\\}\n");
}

static void test_unknown_marks(void)
{
    body("@p a \\new{x \\b{y} \\{ \\} {z}} b\n",
         "p:a <800>\\new{x \\b{y} \\{ \\} {z}}<0> b\n", NULL);
    body("@p \\foo \\foobarbaz \\foobarbaz{q}\\n\\b \\1\\ \\\xC3\xA9\n",
         "p:<800>\\foo<0> <800>\\foobarbaz<0> <800>\\foobarbaz{q}\\n\\b<0> "
         "<800>\\1\\ \\\xC3<0>\xA9\n", NULL);
    body("@p \\b{x\\new{y}z}\n", "p:<1>x<801>\\new{y}<1>z\n", NULL);
    body("@p \\bold{x} \\supp{y} \\B{z}\n",
         "p:<800>\\bold{x}<0> <800>\\supp{y}<0> <800>\\B{z}\n", NULL);
    /* Not closed: completed, so that it cannot swallow what follows. */
    body("@p \\b{\\new{a{b\n", "p:<801>\\new{a{b}}\n",
         "@p \\b{\\new{a{b}}}\n");
    body("@p \\new{a\\\n", "p:<800>\\new{a\\\\}\n", "@p \\new{a\\\\}\n");
    /* An empty mark keeps a name and the text after it apart. */
    body("@p \\foo\\b{}bar\n", "p:<800>\\foo<0>bar\n", NULL);
    body("@p \\foo\\i{}bar\\foo\\b{} x\n",
         "p:<800>\\foo<0>bar<800>\\foo<0> x\n",
         "@p \\foo\\b{}bar\\foo x\n");
}

/* Raw text that is no longer a mark must not damage the file. */
static void test_edited_raw(void)
{
    static const char *const bad[] = {
        "}", "x", "\\", "\\b{x}", "\\foo{", "\\foo}", "\\foo x", "\\{",
        "\\foo{x\\}", "\\foo{x}y"
    };
    static const char *const good[] = {
        "\\foo", "\\b", "\\foo{x}", "\\a\\b\\foo{{}}", "\\1", "\\foo{\\}}"
    };
    TxDoc *d, *e;
    u16 i, n;

    for (i = 0; i < GUS_COUNT(bad) + GUS_COUNT(good); i++) {
        const char *s = i < GUS_COUNT(bad) ? bad[i] :
                        good[i - GUS_COUNT(bad)];

        n = (u16)strlen(s);
        d = must_load(HEAD "@p ab\n");
        CHECK_EQ(tx_insert(d->text, 1, (const u8 *)s, n, TXA_RAW | TXA_BOLD),
                 GE_OK);
        CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
        CHECK_EQ(mem_locks(), 0);
        CHECK_EQ(f_load(load_gw, &e, f_out, f_len, 0), GE_OK);
        CHECK_EQ(tx_len(e->text), n + 3);
        CHECK_EQ(tx_attr(e->text, 1), i < GUS_COUNT(bad) ? TXA_BOLD :
                                      TXA_BOLD | TXA_RAW);
        CHECK_EQ(tx_attr(e->text, n + 1), 0);
        tx_doc_free(d);
        tx_doc_free(e);
    }
}

static void test_deep(void)
{
    static char file[1000];
    TxDoc *d;
    u16 i, n;

    /* More nesting than a reader keeps track of loses no character. */
    gus_strlcpy(file, HEAD "@p ", sizeof file);
    for (i = 0; i < 60; i++)
        gus_strlcat(file, i % 3 == 2 ? "{" : i % 3 ? "\\i{" : "\\b{",
                    sizeof file);
    gus_strlcat(file, "x", sizeof file);
    for (i = 0; i < 60; i++)
        gus_strlcat(file, "}", sizeof file);
    gus_strlcat(file, "y\n", sizeof file);
    d = must_load(file);
    CHECK_EQ(tx_attr(d->text, tx_len(d->text) - 2), 0);
    CHECK_EQ(tx_char(d->text, tx_len(d->text) - 2), 'y');
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    tx_doc_free(d);
    n = f_len;
    memcpy(again, f_out, n);
    CHECK_EQ(f_load(load_gw, &d, again, n, 0), GE_OK);
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    CHECK_EQ(f_len, n);
    CHECK_MEM(f_out, again, n);
    tx_doc_free(d);
}

static void test_crlf(void)
{
    static const char lf[] = HEAD "%title T\n%Raw\n@h1:c A\n@p\n@p \\b{x}\n";
    static const char crlf[] = "%gus write 1\r\n%title T\r\n%Raw\r\n"
                               "@h1:c A\r\n@p\r\n@p \\b{x}\r\n";
    TxDoc *d = must_load(crlf);

    CHECK_STR(tx_prop_get(d, "title"), "T");
    CHECK_STR(f_show(d), "h1/200:A\np:\np:<1>x\n");
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    CHECK_STR((char *)f_out, lf);
    CHECK_EQ(f_save(save_gw, d, 0, 1), GE_OK);
    CHECK_STR((char *)f_out, crlf);
    tx_doc_free(d);
    /* Other CRs are data and survive. */
    body("@p a\rb\n@p c\r\r\n@p\rx\n@p \\foo\r\n",
         "p:a\rb\np:c\r\np:@p\rx\np:<800>\\foo\n",
         "@p a\rb\n@p c\r\\b{}\n@p @p\rx\n@p \\foo\n");
}

/* Streams that hand out few bytes at a time find every place where a token
 * can be cut in two. */
static void test_small_reads(void)
{
    static const char file[] =
        "%gus write 1\r\n%title T\r\n@h1:c,kn A\r\n"
        "@p x\\b{y\\sup{z}}\\new{a\\}b}\\\\ \r!\r\n@p\r\nq\\{\r\n";
    static u8 buf[40];
    TxDoc *d;
    IoRd r;
    OsFile f;
    u32 sum;
    u16 cap;

    d = must_load(file);
    sum = tx_checksum(d->text);
    tx_doc_free(d);
    f = os_open("small.gw", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    CHECK_EQ(os_write(f, file, sizeof file - 1), sizeof file - 1);
    os_close(f);
    for (cap = 16; cap < sizeof buf; cap++) {
        f = os_open("small.gw", OS_RD);
        io_rd_file(&r, f, buf, cap);
        CHECK_EQ(tx_gw_load(&d, &r), GE_OK);
        CHECK_EQ(tx_checksum(d->text), sum);
        CHECK_STR(tx_prop_get(d, "title"), "T");
        tx_doc_free(d);
        os_close(f);
    }
    os_remove("small.gw");
}

static void test_long_lines(void)
{
    static u8 file[17000];
    TxDoc *d;
    u16 n = sizeof HEAD - 1, i;

    memcpy(file, HEAD, n);
    memcpy(file + n, "@p ", 3);
    n = (u16)(n + 3);
    for (i = 0; i < 12000; i++)
        file[n++] = (u8)(i % 9 == 8 ? ' ' : 'a' + i % 23);
    memcpy(file + n, "\\b{", 3);
    n = (u16)(n + 3);
    for (i = 0; i < 2500; i++)
        file[n++] = (u8)('A' + i % 23);
    memcpy(file + n, "}\n@h1 x\n", 8);
    n = (u16)(n + 8);
    CHECK_EQ(f_load(load_gw, &d, file, n, 0), GE_OK);
    CHECK(f_ok(d));
    CHECK_EQ(tx_len(d->text), 14503L);
    CHECK_EQ(tx_para_count(d->text), 2);
    CHECK_EQ(tx_attr(d->text, 11999), 0);
    CHECK_EQ(tx_attr(d->text, 12000), TXA_BOLD);
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    CHECK_EQ(f_len, n);
    CHECK_MEM(f_out, file, n);
    tx_doc_free(d);
}

static void test_errors(void)
{
    TxDoc *d;
    IoWr w;
    MemH hog[64];
    u16 i, k, n = 0;
    u32 used;
    int rc;

    d = must_load(HEAD "@p some text \\b{bold} \\foo{x}\n@p more\n");
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    k = f_len;
    for (i = 0; i <= k; i++) {
        io_wr_mem(&w, f_out, i);
        CHECK_EQ(tx_gw_save(d, &w, 0), i < k ? GE_TOOBIG : GE_OK);
        CHECK_EQ(mem_locks(), 0);
    }
    tx_doc_free(d);

    /* Out of memory at every stage. */
    memcpy(again, HEAD "%a b\n@new ", 24);
    memset(again + 23, 'x', 9000);
    while (n < 64 && (hog[n] = mem_alloc(8000)) != 0)
        n++;
    CHECK(n > 1 && n < 64);
    for (i = 0; i < 40; i++) {
        used = mem_used();
        rc = f_load(load_gw, &d, again, 9000, 0);
        if (rc == GE_OK)
            tx_doc_free(d);
        else
            CHECK_EQ(rc, GE_NOMEM);
        CHECK_EQ(mem_used(), used);
        CHECK_EQ(mem_locks(), 0);
        if (i == 0)
            CHECK_EQ(rc, GE_NOMEM);
        if (mem_size(hog[1]) > 400)
            CHECK_EQ(mem_resize(hog[1], (u16)(mem_size(hog[1]) - 400)),
                     GE_OK);
        else if (hog[0] != 0) {
            mem_free(hog[0]);
            hog[0] = 0;
        }
    }
    CHECK_EQ(rc, GE_OK);
    while (n-- > 0)
        mem_free(hog[n]);
}

/* Loading what was saved from any document y gives a file that no longer
 * changes. Returns 0 if y cannot be read. */
/* Loads small.gw with a buffer of cap bytes at buf. */
static u32 load_with(u8 *buf, u16 cap, u32 *len, GusSum *sum)
{
    TxDoc *d = NULL;
    IoRd r;
    OsFile f = os_open("small.gw", OS_RD);
    u32 text;

    io_rd_file(&r, f, buf, cap);
    io_rd_sum(&r, 1);
    CHECK_EQ(tx_gw_load(&d, &r), GE_OK);
    io_rd_sum(&r, 0);
    *sum = r.sum;
    os_close(f);
    if (d == NULL)
        return 0;
    CHECK(f_ok(d));
    text = tx_checksum(d->text);
    *len = tx_len(d->text);
    tx_doc_free(d);
    return text;
}

/* Usual lines are read a buffer at a time, anything else token by token, and
 * with a tiny buffer everything is: the two must agree, about the checksum
 * of the file as well, wherever the buffer lies and ends. */
static void test_two_ways(void)
{
    static const char *const bits[] = {
        "The quick brown fox jumps over it. ", "a", "", "\\b{bold}", "\\i{x",
        "}", "\\\\", "\\{", "{", "\xE9\xA4", "\xFF}", "}\xFF", "\\b{\n@p ", "\r", "\t", "\\new{a}", "\n@p ",
        "\n@p\n", "\r\n", "\n@h1 ", "\n@li:c ", "\n@p ", "\n@p ", "\n@quote x",
        "long words without any mark in them, as most of a document is, and "
        "then some more of them to fill the line ", "\n", "@", "\n@h1\n"
    };
    static u8 y[9000], small[16], big[2100];
    static const u16 caps[] = { 47, 64, 333, 1024, 2047, 2096 };
    u32 text, len, t, n2, used = mem_used();
    GusSum want, got;
    const char *b;
    OsFile f;
    u16 k, i, n, m;

    for (k = 0; k < (ROUNDS > 100 ? 300 : 6); k++) {
        n = sizeof HEAD - 1;
        memcpy(y, HEAD "@p ", (size_t)n + 3);
        n += 3;
        for (i = (u16)(k % 3 == 0 ? 40 : 600); i > 0; i--) {
            /* Two thirds plain prose, so that the fast way gets far. */
            b = bits[f_rnd(3) ? (f_rnd(5) ? 0 : 13) : f_rnd(GUS_COUNT(bits))];
            m = (u16)strlen(b);
            if (n + m > sizeof y)
                break;
            memcpy(y + n, b, m);
            n = (u16)(n + m);
        }
        f = os_open("small.gw", OS_WR | OS_CREATE | OS_TRUNC);
        CHECK_EQ(os_write(f, y, n), n);
        os_close(f);
        gus_sum_begin(&want);
        gus_sum_add(&want, y, n);
        gus_sum_end(&want);
        text = load_with(small, sizeof small, &len, &got);
        CHECK(got.a == want.a && got.b == want.b);
        for (i = 0; i < GUS_COUNT(caps); i++) {
            t = load_with(big + f_rnd(4), caps[i], &n2, &got);
            CHECK(t == text && n2 == len);
            CHECK(got.a == want.a && got.b == want.b);
        }
        if (gt_fails > 20)
            break;
    }
    os_remove("small.gw");
    CHECK_EQ(mem_used(), used);
}

/* Every pair of a mark and any other byte, everywhere in a word. */
static void test_index(void)
{
#ifdef TX_WORDS
    static const char marks[] = "\n\r\\{}";
    static u32 room[8];
    static TxIndex ix;
    u8 *y = (u8 *)room;
    const u8 *q;
    u16 c, i, k, n, bad = 0;

    for (c = 0; c < 256; c++) {
        for (i = 0; i < 5 * 15; i++) {
            for (k = 0; k < 2; k++) {
                memset(y, 'x', 32);
                y[i / 5 + k] = (u8)marks[i % 5];
                y[i / 5 + 1 - k] = (u8)c;
                tx_index(&ix, y, 2, NULL);
                if (ix.to != y + 32)
                    bad++;
                for (n = 0, q = y; q < y + 32; q++)
                    if (memchr(marks, *q, 5) != NULL && ix.mark[n++] != q)
                        bad++;
                if (ix.mark[n] != ix.to || tx_scan_mark(y, ix.to) != ix.mark[0])
                    bad++;
            }
        }
    }
    CHECK_EQ(bad, 0);
#endif
}

static int settles(const u8 *y, u16 n)
{
    TxDoc *d;
    u16 m;
    u32 sum;

    if (f_load(load_gw, &d, y, n, 0) != GE_OK)
        return 0;
    CHECK(f_ok(d));
    sum = tx_checksum(d->text);
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    tx_doc_free(d);
    m = f_len;
    memcpy(again, f_out, m);
    CHECK_EQ(f_load(load_gw, &d, again, m, 0), GE_OK);
    CHECK_EQ(tx_checksum(d->text), sum);
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    CHECK_EQ(f_len, m);
    CHECK_MEM(f_out, again, m);
    tx_doc_free(d);
    return 1;
}

static const char sample[] = HEAD
    "%title Third-quarter report\n%style report.gss\n%page a4 margins=25mm\n"
    "@h1 Results\n@p Sales rose \\b{12 per cent} over the second quarter."
    "\\fn{Unaudited figures.}\n@li Hardware grew in every region\n"
    "@li2 Fastest in the north\n@table link=gus:/finance/q3.gc#Summary!B2:F9"
    "\n";

static void test_garbage(void)
{
    static const char bits[] =
        "\\\\\\\\{{{{}}}}\n\n@@%  bifnsupdelx:c,\r\r\t\x80\xFF";
    static u8 y[900];
    u16 i, k, n, m;
    u32 used = mem_used();

    /* The example of the specification, cut off anywhere. */
    CHECK(settles((const u8 *)sample, sizeof sample - 1));
    CHECK_EQ(f_len, sizeof sample - 1);
    CHECK_MEM(f_out, sample, f_len);
    for (n = 0; n < sizeof sample - 1; n += (ROUNDS > 100 ? 1 : 9))
        (void)settles((const u8 *)sample, n);
    m = sizeof HEAD - 1;
    for (k = 0; k < ROUNDS; k++) {
        memcpy(y, HEAD, m);
        n = (u16)(m + f_rnd(k % 10 == 0 ? 880 : 60));
        for (i = m; i < n; i++)
            y[i] = (u8)(k % 4 == 3 ? f_rnd(256) :
                        (u8)bits[f_rnd(sizeof bits - 1)]);
        (void)settles(y, n);
    }
    /* Damage in a good file. */
    for (k = 0; k < ROUNDS; k++) {
        memcpy(y, sample, sizeof sample);
        for (i = 0; i < 4; i++)
            y[m + f_rnd(sizeof sample - 1 - sizeof HEAD)] =
                (u8)bits[f_rnd(sizeof bits - 1)];
        (void)settles(y, sizeof sample - 1);
    }
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(mem_check(), GE_OK);
}

/* Adds text at the end; notes and fields begin as the editor lets them, and
 * sometimes directly behind another. */
static void put_end(TxDoc *d, const u8 *s, u16 n, u16 attr)
{
    const u32 at = tx_len(d->text) - 1;
    const u8 c = at > 0 ? tx_char(d->text, at - 1) : (u8)'\n';
    const u16 was = (u16)(c == '\n' ? 0 : tx_attr(d->text, at - 1));
    u16 first = (u16)((attr & ~was & (TXA_NOTE | TXA_FIELD)) << 3);

    if (f_rnd(4) == 0)
        first = (u16)((attr & (TXA_NOTE | TXA_FIELD)) << 3);
    CHECK_EQ(tx_insert(d->text, at, s, 1, (u16)(attr | first)), GE_OK);
    if (n > 1)
        CHECK_EQ(tx_insert(d->text, at + 1, s + 1, (u16)(n - 1), attr),
                 GE_OK);
}

/* Random documents made through the store come back the same. Neighbouring
 * raw runs are left out: they are checked above. */
static void test_random(void)
{
    static const char *const keys[] = { "title", "x", "lang", "zz-1" };
    static const char chars[] = "abc defg \\{}@%:\r\t\xE9";
    TxDoc *d, *e;
    u8 text[80];
    u16 k, i, n, j, attr, style;
    u32 used = mem_used();
    int id;

    for (k = 0; k < ROUNDS / 4; k++) {
        CHECK_EQ(tx_doc_new(&d), GE_OK);
        for (i = 0; i < f_rnd(4); i++) {
            for (j = 0; j < 20; j++)
                text[j] = (u8)('!' + f_rnd(90));
            text[f_rnd(20)] = 0;
            CHECK_EQ(tx_prop_set(d, keys[f_rnd(4)], (char *)text), GE_OK);
        }
        for (i = f_rnd(k % 8 == 0 ? 120 : 12); i > 0; i--) {
            n = (u16)f_rnd(sizeof text);
            for (j = 0; j < n; j++)
                text[j] = (u8)chars[f_rnd(sizeof chars - 1)];
            attr = (u16)(f_rnd(2) ? 0 : f_rnd(2) ? 1U << f_rnd(11) :
                         f_rnd(0x800));
            put_end(d, text, n, attr);
            if (f_rnd(6) == 0)
                put_end(d, (const u8 *)"\\new{\\b}", 8, (u16)(attr | TXA_RAW));
            if (f_rnd(3) != 0)
                continue;
            style = f_rnd(TXS_USER + 3);
            if (style >= TXS_USER) {
                text[0] = 's';
                text[1] = (u8)('0' + style - TXS_USER);
                text[2] = 0;
                id = tx_style_id(d, (char *)text, 1);
                CHECK(id >= TXS_USER);
                style = (u16)id;
            }
            attr = (u16)(style | (f_rnd(16) << 8));
            CHECK_EQ(tx_insert(d->text, tx_len(d->text) - 1,
                               (const u8 *)"\n", 1, attr), GE_OK);
        }
        CHECK_EQ(f_save(save_gw, d, 0, k & 1), GE_OK);
        CHECK_EQ(f_load(load_gw, &e, f_out, f_len, 0), GE_OK);
        CHECK(f_ok(e));
        CHECK_EQ(tx_len(e->text), tx_len(d->text));
        CHECK_EQ(tx_prop_count(e), tx_prop_count(d));
        for (i = 0; i < tx_prop_count(d); i++) {
            CHECK_STR(tx_prop_key(e, i), tx_prop_key(d, i));
            CHECK_STR(tx_prop_value(e, i), tx_prop_value(d, i));
        }
        /* The added styles may get other numbers: compare by name. */
        if (tx_style_count(d) == TXS_USER ||
            (tx_style_count(e) == tx_style_count(d) &&
             strcmp(tx_style_name(e, TXS_USER),
                    tx_style_name(d, TXS_USER)) == 0))
            CHECK_EQ(tx_checksum(e->text), tx_checksum(d->text));
        for (i = 0; i < tx_para_count(d->text); i++) {
            attr = tx_para_attr(d->text, tx_para_pos(d->text, i));
            n = tx_para_attr(e->text, tx_para_pos(e->text, i));
            CHECK_EQ(n & ~TXP_STYLE, attr & ~TXP_STYLE);
            CHECK_STR(tx_style_name(e, n & TXP_STYLE),
                      tx_style_name(d, attr & TXP_STYLE));
        }
        tx_doc_free(d);
        tx_doc_free(e);
        if (gt_fails > 20)
            break;
    }
    CHECK_EQ(mem_used(), used);
}

/* A loaded document is an ordinary one: it can be edited everywhere. */
static void test_edit_after(void)
{
    TxDoc *d;
    u16 i, n = sizeof HEAD - 1;

    memcpy(again, HEAD, n);
    for (i = 0; i < 300; i++) {
        gus_fmt((char *)again + n, 60, "@p Line %d with \\b{bold} text\n", i);
        n = (u16)(n + strlen((char *)again + n));
    }
    CHECK_EQ(f_load(load_gw, &d, again, n, 0), GE_OK);
    CHECK_EQ(tx_para_count(d->text), 300);
    CHECK_EQ(tx_para_index(d->text, tx_para_pos(d->text, 217)), 217);
    for (i = 0; i < 200; i++) {
        CHECK_EQ(tx_insert(d->text, f_rnd((u16)tx_len(d->text)),
                           (const u8 *)"new words", 9, TXA_ITALIC), GE_OK);
        CHECK_EQ(tx_delete(d->text, f_rnd((u16)(tx_len(d->text) - 30)), 20),
                 GE_OK);
    }
    CHECK(f_ok(d));
    CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
    tx_doc_free(d);
}

/* Files of tests/data/text (host only): written back unchanged. */
static void test_files(void)
{
#ifdef GUS_HOST
    static const char *const names[] = { "report.gw", "marks.gw" };
    const char *top = os_getenv("GUS_TOP");
    char path[GUS_PATH_MAX];
    TxDoc *d;
    OsFile f;
    i16 n;
    u16 i;

    if (top == NULL || *top == 0) {
        printf("files of tests/data/text skipped: GUS_TOP is not set\n");
        return;
    }
    for (i = 0; i < GUS_COUNT(names); i++) {
        gus_fmt(path, sizeof path, "%s/tests/data/text/%s", top, names[i]);
        f = os_open(path, OS_RD);
        CHECK(f >= 0);
        n = os_read(f, again, sizeof again);
        os_close(f);
        CHECK(n > 0);
        CHECK_EQ(f_load(load_gw, &d, again, (u16)n, 0), GE_OK);
        CHECK_EQ(f_save(save_gw, d, 0, 0), GE_OK);
        CHECK_EQ(f_len, n);
        CHECK_MEM(f_out, again, (u16)n);
        tx_doc_free(d);
    }
#endif
}

int main(int argc, char **argv)
{
    u32 used;

    os_init(argc, argv);
    CHECK_EQ(mem_init(160000UL, 60000UL, 0), GE_OK);
    used = mem_used();
    GT_RUN(test_version);
    GT_RUN(test_kinds);
    GT_RUN(test_header);
    GT_RUN(test_header_limits);
    GT_RUN(test_paragraphs);
    GT_RUN(test_styles);
    GT_RUN(test_marks);
    GT_RUN(test_unknown_marks);
    GT_RUN(test_edited_raw);
    GT_RUN(test_deep);
    GT_RUN(test_crlf);
    GT_RUN(test_small_reads);
    GT_RUN(test_index);
    GT_RUN(test_two_ways);
    GT_RUN(test_long_lines);
    GT_RUN(test_errors);
    GT_RUN(test_garbage);
    GT_RUN(test_random);
    GT_RUN(test_edit_after);
    GT_RUN(test_files);
    CHECK_EQ(mem_used(), used);
    mem_shutdown();
    return GT_END();
}
