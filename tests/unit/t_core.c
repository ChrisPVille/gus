/* t_core.c -- guscore: byte streams, checksums, text, numbers, calendar. */
#include "gus.h"
#include "guscore.h"
#include "gtest.h"

static void test_fixed(void)
{
    static const u8 want[6] = { 0x12, 0x34, 0xFE, 0xDC, 0xBA, 0x98 };
    u8 b[6];

    gus_put16(b, 0x1234);
    gus_put32(b + 2, 0xFEDCBA98UL);
    CHECK_MEM(b, want, 6);
    CHECK_EQ(gus_get16(b), 0x1234);
    CHECK(gus_get32(b + 2) == 0xFEDCBA98UL);
    CHECK(gus_get16(b + 2) == 0xFEDCU);
    /* odd address: the 68010 must not see a word access */
    CHECK(gus_get32(b + 1) == 0x34FEDCBAUL);
}

static void test_varint(void)
{
    static const struct { u32 v; u8 n; u8 b[5]; } t[] = {
        { 0, 1, { 0 } },
        { 127, 1, { 0x7F } },
        { 128, 2, { 0x80, 0x01 } },
        { 16383, 2, { 0xFF, 0x7F } },
        { 16384, 3, { 0x80, 0x80, 0x01 } },
        { 2097151UL, 3, { 0xFF, 0xFF, 0x7F } },
        { 2097152UL, 4, { 0x80, 0x80, 0x80, 0x01 } },
        { 268435455UL, 4, { 0xFF, 0xFF, 0xFF, 0x7F } },
        { 268435456UL, 5, { 0x80, 0x80, 0x80, 0x80, 0x01 } },
        { 0xFFFFFFFFUL, 5, { 0xFF, 0xFF, 0xFF, 0xFF, 0x0F } }
    };
    static const u8 toolong[6] = { 0x80, 0x80, 0x80, 0x80, 0x80, 0x01 };
    u8 b[8];
    u32 v;
    int i, k;

    for (i = 0; i < (int)GUS_COUNT(t); i++) {
        memset(b, 0xAA, sizeof b);
        CHECK_EQ(gus_vput(b, t[i].v), t[i].n);
        CHECK_MEM(b, t[i].b, t[i].n);
        CHECK_EQ(b[t[i].n], 0xAA);
        CHECK_EQ(gus_vlen(t[i].v), t[i].n);
        v = 99;
        CHECK_EQ(gus_vget(b, b + sizeof b, &v), t[i].n);
        CHECK(v == t[i].v);
        CHECK_EQ(gus_vget(b, b + t[i].n, &v), t[i].n);
        for (k = 0; k < t[i].n; k++)
            CHECK_EQ(gus_vget(b, b + k, &v), 0);
    }
    CHECK_EQ(gus_vget(toolong, toolong + 6, &v), 0);
}

static void test_crc(void)
{
    static const u8 s[] = "123456789";
    u16 c, i, k;
    u8 b;

    /* Every entry of the tables, against the polynomial. */
    for (i = 0; i < 256; i++) {
        c = (u16)(i << 8);
        for (k = 0; k < 8; k++)
            c = (u16)(c & 0x8000U ? (c << 1) ^ 0x1021 : c << 1);
        b = (u8)i;
        CHECK(gus_crc16(0, &b, 1) == c);
        CHECK(gus_crc16(0x5AA5U, &b, 1) ==
              (u16)((u16)(0xA5U << 8) ^ gus_crc16((u16)(0x5A00U ^ (i << 8)),
                                                 (const u8 *)"", 1)));
    }

    CHECK(gus_crc16(0xFFFFU, s, 9) == 0x29B1U);
    CHECK(gus_crc32(0, s, 9) == 0xCBF43926UL);
    CHECK(gus_crc16(gus_crc16(0xFFFFU, s, 4), s + 4, 5) == 0x29B1U);
    CHECK(gus_crc32(gus_crc32(0, s, 4), s + 4, 5) == 0xCBF43926UL);
    CHECK(gus_crc16(0xFFFFU, s, 0) == 0xFFFFU);
    CHECK(gus_crc32(0, s, 0) == 0);
}

/* CRC-32 with the table of 256 entries, made here from the polynomial: DOS has
 * two small tables instead, and journals and archives need the same sums. */
static void test_crc32_table(void)
{
    static u32 tab[256];
    static u8 b[2000];
    u32 seed = 20270101UL, c, want;
    u16 i, k, n, from, cut;
    int round;

    for (i = 0; i < 256; i++) {
        for (c = i, k = 0; k < 8; k++)
            c = c & 1 ? c >> 1 ^ 0xEDB88320UL : c >> 1;
        tab[i] = c;
    }
    for (i = 0; i < 256; i++) {         /* each entry by itself */
        b[0] = (u8)i;
        CHECK(gus_crc32(0xFFFFFFFFUL, b, 1) == (tab[i] ^ 0xFFFFFFFFUL));
    }
    for (round = 0; round < 200; round++) {
        for (i = 0; i < sizeof b; i++) {
            seed = (seed * 1103515245UL + 12345) & 0xFFFFFFFFUL;
            b[i] = (u8)(seed >> 16);
        }
        from = (u16)(seed >> 8 & 15);
        n = (u16)((seed >> 12) % (sizeof b - 15));
        cut = (u16)(n > 0 ? (seed >> 4) % n : 0);
        want = c = (seed & 1) ? seed : 0;
        want ^= 0xFFFFFFFFUL;
        for (i = 0; i < n; i++)
            want = tab[(want ^ b[from + i]) & 0xFF] ^ want >> 8;
        want ^= 0xFFFFFFFFUL;
        CHECK(gus_crc32(c, b + from, n) == want);
        CHECK(gus_crc32(gus_crc32(c, b + from, cut), b + from + cut,
                        (u16)(n - cut)) == want);
    }
}

/* The definition of the word sum, a byte at a time. */
static void plain_sum(const u8 *p, u16 n, u32 *a, u32 *b)
{
    u32 w;
    u16 i, k;

    *a = *b = 0;
    for (i = 0; i < n; i = (u16)(i + 4)) {
        for (w = 0, k = i; k < i + 4U; k++)
            w = w << 8 | (k < n ? p[k] : 0);
        *a += w;
        *b += *a;
    }
}

static void test_sum(void)
{
    static union {
        u32 align;
        u8 b[300];
    } d;
    GusSum s;
    u32 a, b;
    u16 i, n, cut, off;

    for (i = 0; i < sizeof d.b; i++)
        d.b[i] = (u8)(255 - i * 11);
    gus_sum_begin(&s);
    gus_sum_add(&s, (const u8 *)"\1\2\3\4\5", 5);
    gus_sum_end(&s);
    CHECK(s.a == 0x06020304UL && s.b == 0x07040608UL);
    for (n = 0; n < 280; n = (u16)(n + 23)) {
        for (off = 0; off < 4; off++) {
            plain_sum(d.b + off, n, &a, &b);
            /* In two pieces, wherever the cut is. */
            for (cut = 0; cut <= n; cut = (u16)(cut + 7)) {
                gus_sum_begin(&s);
                gus_sum_add(&s, d.b + off, cut);
                gus_sum_add(&s, d.b + off + cut, (u16)(n - cut));
                gus_sum_end(&s);
                CHECK(s.a == a && s.b == b);
            }
        }
    }
}

static void test_ctype(void)
{
    int c, alpha = 0, digit = 0, space = 0, punct = 0, xdigit = 0;

    for (c = -128; c < 256; c++) {
        alpha += gus_isalpha(c) != 0;
        digit += gus_isdigit(c) != 0;
        space += gus_isspace(c) != 0;
        punct += gus_ispunct(c) != 0;
        xdigit += gus_isxdigit(c) != 0;
        CHECK((gus_isalpha(c) != 0) == (gus_isupper(c) || gus_islower(c)));
        CHECK((gus_isalnum(c) != 0) == (gus_isalpha(c) || gus_isdigit(c)));
    }
    CHECK_EQ(alpha, 52);
    CHECK_EQ(digit, 10);
    CHECK_EQ(space, 6);
    CHECK_EQ(punct, 32);
    CHECK_EQ(xdigit, 22);
    CHECK_EQ(gus_toupper('z'), 'Z');
    CHECK_EQ(gus_toupper('Z'), 'Z');
    CHECK_EQ(gus_toupper('{'), '{');
    CHECK_EQ(gus_tolower('A'), 'a');
    CHECK_EQ(gus_tolower(0xC4), 0xC4);
}

static void test_strings(void)
{
    char b[8];
    const char *h = "The Quick brown fox";

    CHECK_EQ(gus_strlcpy(b, "abc", 8), 3);
    CHECK_STR(b, "abc");
    CHECK_EQ(gus_strlcat(b, "defg", 8), 7);
    CHECK_STR(b, "abcdefg");
    CHECK_EQ(gus_strlcat(b, "h", 8), 8);
    CHECK_STR(b, "abcdefg");
    CHECK_EQ(gus_strlcpy(b, "0123456789", 8), 10);
    CHECK_STR(b, "0123456");
    CHECK_EQ(gus_strlcpy(b, "xyz", 1), 3);
    CHECK_STR(b, "");

    CHECK_EQ(gus_stricmp("Hello", "hELLO"), 0);
    CHECK(gus_stricmp("abc", "abd") < 0);
    CHECK(gus_stricmp("abcd", "ABC") > 0);
    CHECK(gus_stricmp("a", "\xE4") < 0);
    CHECK_EQ(gus_strnicmp("REPORT.gw", "report.TXT", 7), 0);
    CHECK(gus_strnicmp("REPORT.gw", "report.TXT", 8) < 0);
    CHECK_EQ(gus_strnicmp("ab", "AB", 100), 0);

    CHECK(gus_strstr(h, "quick", 0) == NULL);
    CHECK(gus_strstr(h, "quick", 1) == h + 4);
    CHECK(gus_strstr(h, "Quick", 0) == h + 4);
    CHECK(gus_strstr(h, "", 0) == h);
    CHECK(gus_strstr(h, "foxy", 1) == NULL);
    CHECK(gus_strstr(h, "FOX", 1) == h + 16);
    CHECK(gus_strstr("aab", "ab", 0) != NULL);
}

static void test_numbers(void)
{
    static const struct { u32 v; const char *s; } t[] = {
        { 0, "0" }, { 9, "9" }, { 10, "10" }, { 65535UL, "65535" },
        { 65536UL, "65536" }, { 100000UL, "100000" },
        { 655360000UL, "655360000" }, { 1000000000UL, "1000000000" },
        { 4294967295UL, "4294967295" }
    };
    char b[12];
    i32 v;
    int i;

    for (i = 0; i < (int)GUS_COUNT(t); i++) {
        CHECK_EQ(gus_utoa(t[i].v, b), strlen(t[i].s));
        CHECK_STR(b, t[i].s);
    }
    CHECK_EQ(gus_itoa(-1, b), 2);
    CHECK_STR(b, "-1");
    CHECK_EQ(gus_itoa(-2147483647L - 1, b), 11);
    CHECK_STR(b, "-2147483648");

    CHECK_EQ(gus_atoi("123abc", &v), 3);
    CHECK_EQ(v, 123);
    CHECK_EQ(gus_atoi("-70000", &v), 6);
    CHECK_EQ(v, -70000L);
    CHECK_EQ(gus_atoi("+5", &v), 2);
    CHECK_EQ(v, 5);
    v = 42;
    CHECK_EQ(gus_atoi("", &v), 0);
    CHECK_EQ(gus_atoi("-", &v), 0);
    CHECK_EQ(gus_atoi(" 1", &v), 0);
    CHECK_EQ(v, 42);
    CHECK_EQ(gus_atoi("2147483647", &v), 10);
    CHECK_EQ(v, 2147483647L);
    CHECK_EQ(gus_atoi("2147483648", &v), 10);
    CHECK_EQ(v, 2147483647L);
    CHECK_EQ(gus_atoi("99999999999", &v), 11);
    CHECK_EQ(v, 2147483647L);
    CHECK_EQ(gus_atoi("-2147483648", &v), 11);
    CHECK(v == -2147483647L - 1);
    CHECK_EQ(gus_atoi("-99999999999", &v), 12);
    CHECK(v == -2147483647L - 1);
    CHECK_EQ(gus_atoi("-0", &v), 2);
    CHECK_EQ(v, 0);
}

/* Formats and compares text and length. */
#define FMT(want, args) \
    do { u16 fm_n = gus_fmt args; CHECK_STR(fb, want); \
        CHECK_EQ(fm_n, strlen(want)); } while (0)

static void test_fmt(void)
{
    char fb[64];

    FMT("plain", (fb, sizeof fb, "plain"));
    FMT("", (fb, sizeof fb, ""));
    FMT("a-b", (fb, sizeof fb, "%s-%c", "a", 'b'));
    FMT("-5 5", (fb, sizeof fb, "%d %u", -5, 5U));
    FMT("ff FF", (fb, sizeof fb, "%x %X", 255U, 255U));
    FMT("0", (fb, sizeof fb, "%x", 0U));
    FMT("-70000 4000000000 deadbeef",
        (fb, sizeof fb, "%ld %lu %lx", -70000L, 4000000000UL, 0xDEADBEEFUL));
    FMT("100%", (fb, sizeof fb, "%d%%", 100));
    FMT("[   7][7   ][0007]",
        (fb, sizeof fb, "[%4d][%-4d][%04d]", 7, 7, 7));
    FMT("[  -7][-7  ][-007]",
        (fb, sizeof fb, "[%4d][%-4d][%04d]", -7, -7, -7));
    FMT("[  ab][ab  ]", (fb, sizeof fb, "[%4s][%-4s]", "ab", "ab"));
    FMT("[  ab][ab  ]", (fb, sizeof fb, "[%*s][%*s]", 4, "ab", -4, "ab"));
    FMT("abcdef 12345", (fb, sizeof fb, "%2s %2d", "abcdef", 12345));
    FMT("000000ff", (fb, sizeof fb, "%08lx", 255UL));
    FMT("", (fb, sizeof fb, "%s", (const char *)NULL));
    FMT("%q", (fb, sizeof fb, "%q"));
    FMT("end%", (fb, sizeof fb, "end%"));
    /* the words that go with a number */
    FMT("1 change was made", (fb, sizeof fb, "%lu change%{|s} %{was|were} made", 1UL));
    FMT("2 changes were made", (fb, sizeof fb, "%lu change%{|s} %{was|were} made", 2UL));
    FMT("0 entries in a", (fb, sizeof fb, "%d entr%{y|ies} in %s", 0, "a"));
    FMT("11 of 1 file, 1 byte", (fb, sizeof fb, "%u of %u file%{|s}, %d byte%{|s}", 11U, 1U, 1));
    FMT("65537 days", (fb, sizeof fb, "%ld day%{|s}", 65537L));
    FMT("s", (fb, sizeof fb, "%{|s}"));
    FMT("x", (fb, sizeof fb, "x%{one"));

    CHECK_EQ(gus_fmt(fb, 5, "%s", "truncated"), 9);
    CHECK_STR(fb, "trun");
    CHECK_EQ(gus_fmt(fb, 5, "%d%d", 12, 345), 5);
    CHECK_STR(fb, "1234");
    CHECK_EQ(gus_fmt(fb, 1, "%05d", 1), 5);
    CHECK_STR(fb, "");
    CHECK_EQ(gus_fmt(NULL, 0, "%s", "abc"), 3);
}

static void test_dates(void)
{
    GusDate d;
    char b[12];
    i32 day;
    u32 t;
    int y, m, dd, prev_m = 0, prev_d = 0, prev_y = 0, i;

    gus_date_from_time(0, &d);
    CHECK_EQ(d.year, 1970);
    CHECK_EQ(d.month, 1);
    CHECK_EQ(d.day, 1);
    CHECK_EQ(d.wday, 4);
    CHECK_EQ(d.yday, 0);
    CHECK_EQ(d.hour + d.min + d.sec, 0);

    CHECK_EQ(gus_days_from_civil(1970, 1, 1), 0);
    CHECK_EQ(gus_days_from_civil(2000, 2, 29), 11016);
    CHECK_EQ(gus_days_from_civil(1969, 12, 31), -1);
    CHECK_EQ(gus_days_from_civil(1, 1, 1), -719162L);
    gus_civil_from_days(11016, &y, &m, &dd);
    CHECK(y == 2000 && m == 2 && dd == 29);
    gus_civil_from_days(-1, &y, &m, &dd);
    CHECK(y == 1969 && m == 12 && dd == 31);

    memset(&d, 0, sizeof d);
    d.year = 2026;
    d.month = 12;
    d.day = 29;
    d.hour = 13;
    d.min = 5;
    d.sec = 59;
    t = gus_date_to_time(&d);
    CHECK(t == 1798549559UL);
    memset(&d, 0, sizeof d);
    gus_date_from_time(t, &d);
    CHECK_EQ(d.year, 2026);
    CHECK_EQ(d.month, 12);
    CHECK_EQ(d.day, 29);
    CHECK_EQ(d.wday, 2);            /* Tuesday */
    CHECK_EQ(d.yday, 362);
    CHECK_EQ(d.hour, 13);
    CHECK_EQ(d.min, 5);
    CHECK_EQ(d.sec, 59);
    gus_fmt_date(b, &d);
    CHECK_STR(b, "2026-12-29");
    gus_fmt_hm(b, &d);
    CHECK_STR(b, "13:05");

    gus_date_from_time(0xFFFFFFFFUL, &d);
    CHECK(d.year == 2106 && d.month == 2 && d.day == 7);
    CHECK(d.hour == 6 && d.min == 28 && d.sec == 15);
    CHECK(gus_date_to_time(&d) == 0xFFFFFFFFUL);

    CHECK(gus_is_leap(2000));
    CHECK(gus_is_leap(2024));
    CHECK(!gus_is_leap(1900));
    CHECK(!gus_is_leap(2100));
    CHECK(!gus_is_leap(2026));
    CHECK_EQ(gus_days_in_month(2024, 2), 29);
    CHECK_EQ(gus_days_in_month(2026, 2), 28);
    CHECK_EQ(gus_days_in_month(2026, 12), 31);
    CHECK_EQ(gus_days_in_month(2026, 13), 0);

    /* Every day of five years in sequence, over a leap year. */
    for (day = 10592; day < 10592 + 5 * 366; day++) {   /* from 1999-01-01 */
        gus_civil_from_days(day, &y, &m, &dd);
        if (gus_days_from_civil(y, m, dd) != day)
            break;
        if (prev_y != 0 &&
            !(y == prev_y && m == prev_m && dd == prev_d + 1) &&
            !(y == prev_y && m == prev_m + 1 && dd == 1 &&
              prev_d == gus_days_in_month(prev_y, prev_m)) &&
            !(y == prev_y + 1 && m == 1 && dd == 1 && prev_m == 12 &&
              prev_d == 31))
            break;
        prev_y = y;
        prev_m = m;
        prev_d = dd;
    }
    CHECK_EQ(day, 10592 + 5 * 366);

    /* Samples over the whole u32 range. */
    for (t = 0, i = 0; i < 500; i++, t += 8589934UL) {
        gus_date_from_time(t, &d);
        if (gus_date_to_time(&d) != t)
            break;
    }
    CHECK_EQ(i, 500);
}

static int cmp_u16(const void *a, const void *b)
{
    u16 x = *(const u16 *)a, y = *(const u16 *)b;

    return x < y ? -1 : x > y;
}

/* 40-byte records, larger than the swap buffer, with a big-endian key. */
static int cmp_rec(const void *a, const void *b)
{
    return memcmp(a, b, 2);
}

static void test_sort(void)
{
    static u16 a[1000];
    static u8 r[50][40];
    u16 seed = 1, i;
    u32 sum = 0, sum2 = 0;
    int ok = 1;

    for (i = 0; i < 1000; i++) {
        seed = (u16)(seed * 25173U + 13849U);
        a[i] = seed;
        sum += seed;
    }
    gus_sort(a, 1000, sizeof a[0], cmp_u16);
    for (i = 0; i < 1000; i++) {
        sum2 += a[i];
        if (i > 0 && a[i - 1] > a[i])
            ok = 0;
    }
    CHECK(ok);
    CHECK(sum == sum2);
    gus_sort(a, 1000, sizeof a[0], cmp_u16);    /* already sorted */
    CHECK(a[0] <= a[1] && a[998] <= a[999]);

    for (i = 0; i < 50; i++) {
        memset(r[i], (int)(49 - i), 40);
        gus_put16(r[i], (u16)(49 - i));
    }
    gus_sort(r, 50, 40, cmp_rec);
    for (i = 0; i < 50; i++)
        if (gus_get16(r[i]) != i || r[i][2] != i || r[i][39] != i)
            ok = 0;
    CHECK(ok);

    a[0] = 2;
    a[1] = 1;
    gus_sort(a, 0, sizeof a[0], cmp_u16);
    gus_sort(a, 1, sizeof a[0], cmp_u16);
    CHECK_EQ(a[0], 2);
    gus_sort(a, 2, sizeof a[0], cmp_u16);
    CHECK(a[0] == 1 && a[1] == 2);
}

int main(void)
{
    GT_RUN(test_fixed);
    GT_RUN(test_varint);
    GT_RUN(test_crc);
    GT_RUN(test_crc32_table);
    GT_RUN(test_sum);
    GT_RUN(test_ctype);
    GT_RUN(test_strings);
    GT_RUN(test_numbers);
    GT_RUN(test_fmt);
    GT_RUN(test_dates);
    GT_RUN(test_sort);
    return GT_END();
}
