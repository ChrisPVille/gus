/* t_chars.c -- the characters of GUS in Unicode, in the sets of screens and
 * printers, and as two signs. */
#include "gus.h"
#include "gusos.h"
#include "guschar.h"
#include "gtest.h"

/* Codes of code page 1252 without a meaning. */
static int nothing(int c)
{
    return c == 0x81 || c == 0x8D || c == 0x8F || c == 0x90 || c == 0x9D;
}

static void test_unicode(void)
{
    u8 b[4];
    u32 u;
    int c, n, i, count = 95;

    for (c = 128; c < 256; c++) {
        n = ch_put_utf8(b, (u8)c);
        CHECK(n == 2 || n == 3);
        u = 0;
        CHECK_EQ(ch_get_utf8(b, n, &u), n);
        CHECK_EQ(u, ch_unicode((u8)c));
        CHECK_EQ(ch_from_unicode(u), c);
        for (i = 1; i < n; i++)
            CHECK_EQ(ch_get_utf8(b, i, &u), 0);
        CHECK_EQ(ch_has(CH_UTF8, (u8)c) != 0, !nothing(c));
        count += !nothing(c);
        if (c >= 160)
            CHECK_EQ(ch_unicode((u8)c), c);
    }
    CHECK_EQ(count, 218);
    CHECK_EQ(ch_unicode(0x80), 0x20AC);
    CHECK_EQ(ch_unicode(0x93), 0x201C);
    CHECK_EQ(ch_unicode(0x9F), 0x178);
    CHECK_EQ(ch_from_unicode(0x80), 0);
    CHECK_EQ(ch_from_unicode(0x159), 0);
    CHECK_EQ(ch_from_unicode(0x120ACUL), 0);
}

static void test_broken(void)
{
    static const char *const bad[] = {
        "\200a", "\277a", "\300\200", "\301\277", "\340\237\277", "\355\240\200",
        "\360\217\277\277", "\364\220\200\200", "\365\200\200\200", "\377a",
        "\302a", "\342\202a", "\342a"
    };
    u32 u;
    u16 i;

    for (i = 0; i < GUS_COUNT(bad); i++)
        CHECK_EQ(ch_get_utf8((const u8 *)bad[i], (int)strlen(bad[i]), &u), -1);
    CHECK_EQ(ch_get_utf8((const u8 *)"\364\217\277\277", 4, &u), 4);
    CHECK_EQ(u, 0x10FFFFUL);
}

/* What a set has comes back as it was; what it lacks has a stand-in that a
 * strict ASCII terminal shows. */
static void test_sets(void)
{
    static const u8 sets[] = { CH_LATIN1, CH_437, CH_850, CH_858 };
    int c, k;
    u16 i;

    for (i = 0; i < GUS_COUNT(sets); i++)
        for (c = 128; c < 256; c++) {
            k = ch_has(sets[i], (u8)c);
            CHECK(k == 0 || k >= 128 || c == 0xA0 || c == 0xAD);
            if (k >= 128)
                CHECK_EQ(ch_back(sets[i], (u8)k), c);
        }
    for (c = 128; c < 256; c++) {
        k = ch_like((u8)c);
        CHECK(k >= ' ' && k < 127);
        CHECK_EQ(ch_has(CH_ASCII, (u8)c) >= 128, 0);
    }
    CHECK_EQ(ch_back(CH_LATIN1, 0xA0), 0xA0);
    CHECK_EQ(ch_back(CH_LATIN1, 0x85), 0);
    CHECK_EQ(ch_back(CH_ASCII, 0xE9), 0);
    CHECK_EQ(ch_has(CH_437, 0xE9), 0x82);
    CHECK_EQ(ch_has(CH_437, 0xC8), 0);
    CHECK_EQ(ch_has(CH_850, 0xC8), 0xD4);
    CHECK_EQ(ch_has(CH_850, 0x80), 0);
    CHECK_EQ(ch_has(CH_858, 0x80), 0xD5);
}

/* Every character has its two signs, and no two have the same. */
static void test_pairs(void)
{
    char two[2];
    int c;

    for (c = 128; c < 256; c++) {
        CHECK_EQ(ch_pair((u8)c, two), !nothing(c));
        if (nothing(c))
            continue;
        CHECK_EQ(ch_compose((u8)two[0], (u8)two[1]), c);
        CHECK_EQ(ch_compose((u8)two[1], (u8)two[0]), c);
    }
    CHECK_EQ(ch_compose('\'', 'e'), 0xE9);
    CHECK_EQ(ch_compose('e', '='), 0x80);
    CHECK_EQ(ch_compose('1', '2'), 0xBD);
    CHECK_EQ(ch_compose('q', 'q'), 0);
    CHECK_EQ(ch_compose(0, 0), 0);
}

/* DEC Multinational: where it differs from Latin-1, and the 16 places that it
 * leaves empty. From the table of the set in the VAX/VMS User's Manual (order
 * number AI-Y517A-TE, April 1986), as in the character map DEC-MCS of the GNU C
 * library; the VT220 Programmer Reference Manual has the same table. */
static void test_dec(void)
{
    static const struct { u8 code; u16 uni; } differ[] = {
        { 0xA8, 0x00A4 }, { 0xD7, 0x0152 }, { 0xDD, 0x0178 }, { 0xF7, 0x0153 },
        { 0xFD, 0x00FF }
    };
    static const u8 empty[] = {
        0xA0, 0xA4, 0xA6, 0xAC, 0xAD, 0xAE, 0xAF, 0xB4, 0xB8, 0xBE, 0xD0, 0xDE,
        0xF0, 0xFE, 0xFF
    };
    u16 want[256];
    u16 k, i;

    for (k = 0; k < 256; k++)
        want[k] = (u16)(k < 161 ? 0 : k);
    for (i = 0; i < sizeof empty; i++)
        want[empty[i]] = 0;
    for (i = 0; i < GUS_COUNT(differ); i++)
        want[differ[i].code] = differ[i].uni;
    for (k = 128; k < 256; k++) {
        const u8 c = ch_back(CH_DEC, (u8)k);

        CHECK_EQ(c ? ch_unicode(c) : 0, want[k]);
        if (c != 0)
            CHECK_EQ(ch_has(CH_DEC7, c), k);
    }
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    GT_RUN(test_unicode);
    GT_RUN(test_broken);
    GT_RUN(test_sets);
    GT_RUN(test_pairs);
    os_shutdown();
    GT_RUN(test_dec);
    return GT_END();
}
