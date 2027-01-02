/* t_ioch.c -- text files in UTF-8 and other sets: the streams (gusioch.c), and
 * documents of GUS with %charset (txgw.c). */
#include "gus.h"
#include "guschar.h"
#include "gusio.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gustext.h"
#include "gtest.h"
#include <string.h>

#define FILE_NAME "t_ioch.tmp"
#define BIG 9000U

static u8 text[BIG + 300], back[BIG + 300], io[4096];

static void file_of(const void *s, u16 n)
{
    OsFile f = os_open(FILE_NAME, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, s, n), (long)n);
    os_close(f);
}

static u16 bytes_of(u8 *buf, u16 size)
{
    OsFile f = os_open(FILE_NAME, OS_RD);
    i16 n = os_read(f, buf, size);

    os_close(f);
    return (u16)GUS_MAX(n, 0);
}

/* Reads the file as characters through a buffer of cap bytes. */
static u16 read_back(u16 cap, int kind, int other, int whole, int sum)
{
    OsFile f = os_open(FILE_NAME, OS_RD);
    GusSum want;
    OsStat st;
    IoRd r;
    u16 n = 0, k;
    int c;

    io_rd_file(&r, f, io, cap);
    r.whole = (u8)whole;
    io_rd_sum(&r, sum);
    io_rd_chars(&r, kind, other);
    while ((c = io_getc(&r)) >= 0 && n < sizeof back)
        back[n++] = (u8)c;
    CHECK_EQ(io_rd_err(&r), GE_OK);
    CHECK_EQ(os_stat(FILE_NAME, &st), GE_OK);
    CHECK_EQ((long)io_rd_tell(&r), (long)st.size);
    os_close(f);
    if (sum) {
        io_rd_sum(&r, 0);
        k = bytes_of(io, sizeof io);
        gus_sum_begin(&want);
        gus_sum_add(&want, io, k);
        gus_sum_end(&want);
        CHECK(want.a == r.sum.a && want.b == r.sum.b);
    }
    return n;
}

/* All 218 characters, and the codes that mean nothing. */
static u16 all_chars(u8 *p)
{
    u16 n = 0, c;

    for (c = 32; c < 256; c++) {
        p[n++] = (u8)c;
        if ((c & 31) == 7)
            p[n++] = 'x';
    }
    return n;
}

static void test_utf8(void)
{
    u16 n = all_chars(text), cap, m;
    OsFile f = os_open(FILE_NAME, OS_WR | OS_CREATE | OS_TRUNC);
    IoWr w;

    io_wr_file(&w, f, io, 100);
    io_wr_chars(&w, CH_UTF8);
    io_write(&w, text, n);
    for (m = 0; m < n; m++)
        io_putc(&w, text[m]);
    CHECK_EQ(io_flush(&w), GE_OK);
    os_close(f);
    CHECK_EQ((long)io_wr_tell(&w), (long)bytes_of(back, sizeof back));
    memcpy(text + n, text, n);
    /* Characters are cut by the ends of buffers in every way. */
    for (cap = 16; cap < 70; cap++) {
        m = read_back(cap, IO_CH_KEEP, 0, cap & 1, 1);
        CHECK_EQ(m, 2 * n);
        CHECK(memcmp(back, text, m) == 0);
    }
}

static void reads_as(const char *s, int kind, int other, const char *want)
{
    u16 n;

    file_of(s, (u16)strlen(s));
    n = read_back(sizeof io, kind, other, 0, 0);
    back[n] = 0;
    CHECK_STR((const char *)back, want);
    n = read_back(16, kind, other, 1, 1);
    back[n] = 0;
    CHECK_STR((const char *)back, want);
}

static void test_mixed(void)
{
    /* No UTF-8, or the beginning of it at the end: each byte by itself. */
    reads_as("caf\xe9 \x93" "a\x94 \xc3", IO_CH_KEEP, 0,
             "caf\xe9 \x93" "a\x94 \xc3");
    reads_as("caf\xc3\xa9 \xe9\xc3\xa9\xe2\x82", IO_CH_KEEP, 0,
             "caf\xe9 \xe9\xe9\xe2\x82");
    reads_as("caf\x82 \xc3\xa9 \xb3\xe0", IO_CH_IMPORT, CH_850,
             "caf\xe9 \xe9 |\xd3");
    /* What GUS has not. */
    reads_as("a\xc5\x99z", IO_CH_KEEP, 0, "a\xc5\x99z");
    reads_as("\xc5\x99z\xc5\x99\xe4\xb8\xad", IO_CH_GW, 0,
             "\\c{u+0159}z\\c{u+0159}\\c{u+4e2d}");
    reads_as("\xef\xbb\xbf" "a\xc5\x99z\xf0\x9f\x98\x80", IO_CH_IMPORT, 0,
             "a{u+0159}z{u+1f600}");
}

static void test_tags(void)
{
    u16 i;
    OsFile f;
    IoRd r;

    for (i = 0; i < 3000; i += 2)
        memcpy(text + i, i % 20 == 0 ? "\xc5\x99" : "ab", 2);
    file_of(text, 3000);
    f = os_open(FILE_NAME, OS_RD);
    io_rd_file(&r, f, io, sizeof io);
    io_rd_import(&r);
    CHECK(io_peek(&r) == '{');
    /* Most of it is at hand at once: CSV looks for its separator there. */
    CHECK(r.len > 300);
    for (i = 0; io_getc(&r) >= 0; i++)
        ;
    os_close(f);
    CHECK_EQ(i, 3000 + 150 * 6);
    CHECK_EQ(io_tags, 150);
}

static void writes(int no, const char *want)
{
    OsFile f = os_open(FILE_NAME, OS_WR | OS_CREATE | OS_TRUNC);
    IoWr w;

    io_wr_file(&w, f, io, 64);
    io_text_no = (u8)no;
    io_wr_export(&w);
    io_puts(&w, "\xe9\x80\x81-\x93");
    io_putc(&w, 0xfc);
    io_flush(&w);
    os_close(f);
    back[bytes_of(back, 100)] = 0;
    CHECK_STR((const char *)back, want);
    io_text_no = IO_TEXT_UTF8;
}

static void test_export(void)
{
    writes(0, "{e'}{e=}{u+0081}-{\"<}{u\"}");
    writes(1, "\xe9\x80\x81-\x93\xfc");
    writes(2, "\x82{e=}{u+0081}-{\"<}\x81");
    writes(3, "\x82{e=}{u+0081}-{\"<}\x81");
    writes(4, "\xc3\xa9\xe2\x82\xac\xc2\x81-\xe2\x80\x9c\xc3\xbc");
    io_text_set("850");
    CHECK_EQ(io_text_no, 3);
    io_text_set("nonsense");
    CHECK_EQ(io_text_no, IO_TEXT_UTF8);
}

static void test_text_import(void)
{
    char s[24];

    strcpy(s, "\xc3\xa9\xe9 \xc5\x99!");
    io_tags = 0;
    CHECK_EQ(io_text_import(s, sizeof s), 12);
    CHECK_STR(s, "\xe9\xe9 {u+0159}!");
    CHECK_EQ(io_tags, 1);
    strcpy(s, "abcdefghijklmnop\xc5\x99!");
    CHECK_EQ(io_text_import(s, sizeof s), 18);     /* no room */
    CHECK_STR(s, "abcdefghijklmnop?!");
}

/* ================= documents ================= */

static TxDoc *load(void)
{
    OsFile f = os_open(FILE_NAME, OS_RD);
    TxDoc *d = NULL;
    IoRd r;

    io_rd_file(&r, f, io, 512);
    CHECK_EQ(tx_gw_load(&d, &r), GE_OK);
    os_close(f);
    return d;
}

/* Saves with the step function, which must write the same. */
static u16 save(const TxDoc *d, int steps)
{
    OsFile f = os_open(FILE_NAME, OS_WR | OS_CREATE | OS_TRUNC);
    TxGwStep s;
    IoWr w;
    int rc;

    io_wr_file(&w, f, io, 512);
    memset(&s, 0, sizeof s);
    if (!steps)
        rc = tx_gw_save(d, &w, 0);
    else
        while ((rc = tx_gw_step(d, &s, &w, 50, "write")) == GE_BUSY)
            ;
    CHECK_EQ(rc, GE_OK);
    CHECK_EQ(io_flush(&w), GE_OK);
    os_close(f);
    return bytes_of(back, sizeof back - 1);
}

static void saves_as(const char *in, const char *want)
{
    TxDoc *d;
    int k;

    for (k = 0; k < 2; k++) {
        file_of(in, (u16)strlen(in));
        d = load();
        back[save(d, k)] = 0;
        CHECK_STR((const char *)back, want);
        tx_doc_free(d);
    }
}

#define G "%gus write 1\n"
#define U G "%charset utf-8\n"

static void test_documents(void)
{
    /* ASCII stays as it is, byte for byte. */
    saves_as(G "%title A\n@p abc\n", G "%title A\n@p abc\n");
    /* A file of 0.2.0-alpha1: 1252, or typed on a terminal with UTF-8. */
    saves_as(G "@p caf\xe9 \x93q\x94\n",
             U "@p caf\xc3\xa9 \xe2\x80\x9cq\xe2\x80\x9d\n");
    saves_as(G "@p caf\xc3\xa9\n", U "@p caf\xc3\xa9\n");
    /* One that says it is UTF-8, which alpha1 has edited. */
    saves_as(U "%title Caf\xc3\xa9\n@p a\xe9\n",
             U "%title Caf\xc3\xa9\n@p a\xc3\xa9\n");
    /* The line goes with the last such character, and comes with a title. */
    saves_as(U "@p abc\n", G "@p abc\n");
    saves_as(G "%title \xe9\n@p abc\n", U "%title \xc3\xa9\n@p abc\n");
    /* Not of GUS: a mark that is kept. */
    saves_as(U "@p \xc5\x99\n", G "@p \\c{u+0159}\n");
    /* Nor is it lost where the line is missing (UX2-159): the file is from
     * another editor. */
    saves_as(G "@p \xc5\x81\xc3\xb3""d\xc5\xba \xf0\x9f\x98\x80\n",
             U "@p \\c{u+0141}\xc3\xb3""d\\c{u+017a} \\c{u+1f600}\n");
    saves_as(G "@p \xe9 \xc4\x94\n", U "@p \xc3\xa9 \xc3\x84\xe2\x80\x9d\n");
    /* Only UTF-8 is known. */
    saves_as(G "%charset koi8\n@p abc\n", G "%charset koi8\n@p abc\n");
}

static void test_all_218(void)
{
    u8 first[1000];
    TxDoc *d;
    u16 n, i, m;
    u8 c;

    memcpy(text, U "@p ", 31);
    n = (u16)strlen(U "@p ");
    for (i = 160; i < 256 + 32; i++) {
        c = (u8)(i < 256 ? i : i - 256 + 128);
        if (ch_has(CH_UTF8, c))
            n = (u16)(n + ch_put_utf8(text + n, c));
    }
    text[n++] = '\n';
    file_of(text, n);
    d = load();
    CHECK_EQ((long)tx_len(d->text), 96 + 27 + 1);
    for (i = 0; i < 96; i++)
        CHECK_EQ(tx_char(d->text, i), 160 + i);
    m = save(d, 0);
    CHECK_EQ(m, n);
    CHECK(memcmp(back, text, n) == 0);
    memcpy(first, back, n);
    CHECK_EQ(save(d, 1), n);
    CHECK(memcmp(back, first, n) == 0);
    tx_doc_free(d);
    /* The same in 1252, without the line. */
    for (i = 160, m = 0; i < 256 + 32; i++) {
        c = (u8)(i < 256 ? i : i - 256 + 128);
        if (ch_has(CH_UTF8, c))
            text[16 + m++] = c;
    }
    memcpy(text, G "@p ", 16);
    text[16 + m] = '\n';
    file_of(text, (u16)(17 + m));
    d = load();
    CHECK_EQ(save(d, 0), n);
    CHECK(memcmp(back, first, n) == 0);
    tx_doc_free(d);
}

/* The same document as 0.2.0-alpha1 has written it, from a text in code page
 * 1252 and from one in UTF-8. Only the host sees tests/data. */
static void test_alpha1(void)
{
    static u8 first[2000];
    static const char *const names[] = { "win1252.gw", "typed8.gw" };
    const char *top = os_getenv("GUS_TOP");
    char path[GUS_PATH_MAX];
    const u8 *p;
    TxDoc *d;
    OsFile f;
    u16 n, size[2];
    int i;

    if (top == NULL)
        return;
    for (i = 0; i < 2; i++) {
        gus_fmt(path, sizeof path, "%s/tests/data/old/%s", top, names[i]);
        f = os_open(path, OS_RD);
        if (f < 0)
            return;
        size[i] = (u16)os_read(f, text, sizeof text);
        os_close(f);
        file_of(text, size[i]);
        d = load();
        n = save(d, 0);
        tx_doc_free(d);
        CHECK(strncmp((char *)back, U, strlen(U)) == 0);
        if (i == 0) {
            memcpy(first, back, n);
            size[0] = n;
        }
    }
    /* The second only lacks the label. */
    CHECK_EQ(size[0], n);
    CHECK_EQ(size[1] + sizeof U - sizeof G, n);
    CHECK(memcmp(back, first, n) == 0);
    for (p = back, i = 0; p < back + n; p++)
        i += *p >= 0xC0;
    CHECK(i > 122);
}

/* The first such character at any place of a file that is read in pieces, with
 * many marks or few, and the checksum with it. */
static void test_places(void)
{
    static const char *const high[] = { "\xc3\xa9", "\xe9", "\x93",
                                        "\xe2\x82\xac" };
    static const char *const low[] = { "\xe9", "\xe9", "\x93", "\x80" };
    static const u16 caps[] = { 512, 1000, 4096 };
    GusSum want;
    TxDoc *d;
    OsFile f;
    IoRd r;
    u16 i, n, at, len;
    u8 buf[2];

    for (i = 0; i < 400; i++) {
        strcpy((char *)text, i & 8 ? U : G);
        n = (u16)strlen((char *)text);
        at = (u16)(n + 3 + i * 7);
        len = 0;
        while (n < 4500) {
            strcpy((char *)text + n, n % 3 != 0 && (i & 16) ? "@p \\b{a}b\n"
                   : "@p The quick brown fox jumps over the lazy dog.\n");
            n = (u16)(n + strlen((char *)text + n));
        }
        while (text[at] < 'a' || text[at - 1] == '@' || text[at - 1] == '\\')
            at++;
        len = (u16)strlen(high[i & 3]);
        memmove(text + at + len, text + at, (u16)(n - at));
        memcpy(text + at, high[i & 3], len);
        n = (u16)(n + len);
        file_of(text, n);
        f = os_open(FILE_NAME, OS_RD);
        io_rd_file(&r, f, io, caps[i % 3]);
        io_rd_sum(&r, i & 4);
        CHECK_EQ(tx_gw_load(&d, &r), GE_OK);
        os_close(f);
        if (i & 4) {
            io_rd_sum(&r, 0);
            gus_sum_begin(&want);
            gus_sum_add(&want, text, n);
            gus_sum_end(&want);
            CHECK(want.a == r.sum.a && want.b == r.sum.b);
        }
        buf[0] = 0;
        for (at = 0; at < tx_len(d->text) && !(buf[0] & 0x80); at++)
            buf[0] = (u8)tx_char(d->text, at);
        CHECK_EQ(buf[0], (u8)low[i & 3][0]);
        len = save(d, 0);
        CHECK(strncmp((char *)back, U, strlen(U)) == 0);
        if ((i & 8) && (i & 3) != 1 && (i & 3) != 2) {
            CHECK_EQ(len, n);
            CHECK(memcmp(back, text, n) == 0);
        }
        tx_doc_free(d);
    }
}

/* Typing the first such character, and taking the last one out. */
static void test_edits(void)
{
    TxDoc *d;
    u16 i;

    strcpy((char *)text, G);
    for (i = 0; i < 100; i++)
        strcat((char *)text, "@p The quick brown fox jumps over the dog.\n");
    file_of(text, (u16)strlen((char *)text));
    d = load();
    CHECK_EQ(tx_insert(d->text, 2000, (const u8 *)"\xe9", 1, 0), GE_OK);
    back[save(d, 0)] = 0;
    CHECK(strncmp((char *)back, U, strlen(U)) == 0);
    CHECK_EQ(tx_insert(d->text, 100, (const u8 *)"abc", 3, 0), GE_OK);
    CHECK_EQ(tx_delete(d->text, 2003, 1), GE_OK);
    CHECK_EQ(tx_insert(d->text, 10, (const u8 *)"\xe8", 1, 0), GE_OK);
    back[save(d, 1)] = 0;
    CHECK(strncmp((char *)back, U, strlen(U)) == 0);
    CHECK_EQ(tx_delete(d->text, 10, 1), GE_OK);
    CHECK_EQ(tx_delete(d->text, 100, 3), GE_OK);
    back[save(d, 1)] = 0;
    CHECK_STR((char *)back, (char *)text);
    tx_doc_free(d);
}

/* Damaged at every byte it is read, and never longer than it can be. */
static void test_damage(void)
{
    static const char good[] = U "%title \xc3\xa9\n@p a\xe2\x82\xac"
        "b\\b{\xc3\xbc}\xc5\x99 \xf0\x9f\x98\x80.\n@li \xc2\xa9\n";
    const u16 n = sizeof good - 1;
    TxDoc *d;
    u16 i;
    int k;

    for (i = (u16)(sizeof G - 1); i < n; i++)
        for (k = 0; k < 3; k++) {
            memcpy(text, good, n);
            text[i] = (u8)(k == 0 ? 0xFF : k == 1 ? 0xE2 : 'x');
            file_of(text, n);
            d = load();
            (void)save(d, 0);
            tx_doc_free(d);
            file_of(good, i);
            d = load();
            tx_doc_free(d);
        }
}

/* ================= tags go out as what they stand for ================= */

static void out_as(const char *set, const char *s, const char *want)
{
    OsFile f;
    IoWr w;
    u16 cap, n = (u16)strlen(s), i;
    int k;

    io_text_set(set);
    /* Whatever ends a full buffer: no tag is cut, and none of it is lost. */
    for (cap = 1; cap < 40; cap++)
        for (k = 0; k < 2; k++) {
            f = os_open(FILE_NAME, OS_WR | OS_CREATE | OS_TRUNC);
            io_wr_file(&w, f, io, cap);
            io_wr_export(&w);
            if (k)
                io_write(&w, s, n);
            else
                for (i = 0; i < n; i++)
                    io_putc(&w, s[i]);
            CHECK_EQ(io_flush(&w), GE_OK);
            os_close(f);
            back[bytes_of(back, sizeof back - 1)] = 0;
            if (cap >= 16)
                CHECK_STR((const char *)back, want);
            CHECK_EQ(io_wr_tell(&w), strlen((const char *)back));
        }
    io_text_set("utf8");
}

static void test_tags_out(void)
{
    OsFile f;
    IoWr w;

    out_as("utf8", "{u+0141}\363d{u+017a} {u+1f600}{x} {u+41} {",
           "\xc5\x81\xc3\xb3""d\xc5\xba \xf0\x9f\x98\x80{x} {u+41} {");
    out_as("utf8", "a\\c{u+0141}b", "a\xc5\x81""b");    /* a mark of a document */
    out_as("utf8", "{u+007b}u+0141}", "{u+0141}");      /* meant as it stands */
    /* A brace far back in a full buffer, with text before it: what is held
     * back with it is at most the tag and the "\\c" (found by the link test). */
    out_as("utf8", "abcdefgh{0123456789 abcdefgh{012345678 ijklmnop{01234567890",
           "abcdefgh{0123456789 abcdefgh{012345678 ijklmnop{01234567890");
    out_as("437", "{u+03a9}{u+0141}", "\xea{u+0141}");
    out_as("850", "{u+0131}{u+2502}{u+03a9}", "\xd5\xb3{u+03a9}");
    out_as("ascii", "{u+0141}", "{u+0141}");
    out_as("1252", "{u+0141}", "{u+0141}");
    /* Not in the files of GUS itself: another version reads them, too. */
    f = os_open(FILE_NAME, OS_WR | OS_CREATE | OS_TRUNC);
    io_wr_file(&w, f, io, 64);
    io_wr_chars(&w, CH_UTF8);
    io_write(&w, "{u+0141}", 8);
    CHECK_EQ(io_flush(&w), GE_OK);
    os_close(f);
    back[bytes_of(back, sizeof back - 1)] = 0;
    CHECK_STR((const char *)back, "{u+0141}");
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(300000UL, 0, 0), GE_OK);
    GT_RUN(test_utf8);
    GT_RUN(test_mixed);
    GT_RUN(test_tags);
    GT_RUN(test_export);
    GT_RUN(test_text_import);
    GT_RUN(test_tags_out);
    GT_RUN(test_documents);
    GT_RUN(test_all_218);
    GT_RUN(test_alpha1);
    GT_RUN(test_places);
    GT_RUN(test_edits);
    GT_RUN(test_damage);
    os_remove(FILE_NAME);
    mem_shutdown();
    return GT_END();
}
