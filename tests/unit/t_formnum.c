/* t_formnum.c -- numbers of the formula core: arithmetic, text and back,
 * number formats, what typed text means. The functions (SIN, LN, ...) are
 * checked against 60-digit references by the vectors of t_form.c. */
#define T_VALUES_ONLY
#include "t_form.h"
#include "form_int.h"

static char buf[300];
static u32 seed = 1;

static u32 rnd32(void)
{
    seed = seed * 1664525UL + 1013904223UL;
    return ((seed >> 16) & 0xFFFFUL) |
        ((seed * 69069UL + 1) & 0xFFFF0000UL);
}

static FmNum num(const char *s)
{
    FmNum n;

    CHECK_EQ(fm_num_parse(s, (u16)strlen(s), &n), (int)strlen(s));
    return n;
}

#ifdef GUS_HOST
static double to_double(const FmNum *n)
{
    double d, m = (double)((n->hi & 0xFFFFFUL) | 0x100000UL) * 4294967296.0 +
        (double)n->lo;
    int e = (int)(n->hi >> 20 & 0x7FF) - 1075;

    if (n->hi == 0)
        return 0;
    d = m;
    for (; e > 0; e--)
        d *= 2;
    for (; e < 0; e++)
        d /= 2;
    return n->hi >> 31 ? -d : d;
}
#endif

/* Pseudo-random numbers through the four operations. The checksum of all bits
 * was made on the host, where every result is compared with the double of the
 * compiler; the other machines must get the same. */
#define ARITH_CRC 632816543UL

static void test_arithmetic(void)
{
    FmNum a, b, r;
    u32 crc = 0;
    u16 i, op, bad = 0;
    int rc, c;
    i32 v;
    u8 bytes[12];

    seed = 4711;
    for (i = 0; i < 2400; i++) {
        a.hi = rnd32() & 0x800FFFFFUL;  /* one call in each statement */
        a.hi |= (1003 + rnd32() % 40) << 20;
        a.lo = i % 5 == 0 ? 0 : i % 7 == 0 ? 0xFFFFFFFFUL : rnd32();
        b.hi = rnd32() & 0x800FFFFFUL;
        b.hi |= (1003 + rnd32() % 40) << 20;
        b.lo = i % 3 == 0 ? 0 : rnd32();
        if (i % 11 == 0) {              /* nearly the same: cancellation */
            b = a;
            b.lo ^= rnd32() & 3;
        }
        op = (u16)(i & 3);
        rc = op == 0 ? fm_add(&r, &a, &b) : op == 1 ? fm_sub(&r, &a, &b)
            : op == 2 ? fm_mul(&r, &a, &b) : fm_div(&r, &a, &b);
        CHECK_EQ(rc, 0);
        c = fm_cmp(&a, &b);
        rc = fm_to_i32(&a, &v);
#ifdef GUS_HOST
        {
            volatile double x = to_double(&a), y = to_double(&b), z;

            z = op == 0 ? x + y : op == 1 ? x - y : op == 2 ? x * y : x / y;
            if (z != to_double(&r) || c != (x < y ? -1 : x > y) ||
                (rc != FME_NUM && (double)v != (double)(long)x))
                bad++;
        }
#endif
        gus_put32(bytes, r.hi);
        gus_put32(bytes + 4, r.lo);
        gus_put32(bytes + 8, rc == FME_NUM ? (u32)c : (u32)v);
        crc = gus_crc32(crc, bytes, 12);
    }
    CHECK_EQ(bad, 0);
    CHECK_EQ(crc, ARITH_CRC);
}

static void test_limits(void)
{
    FmNum big = num("1.7976931348623157E+308"), tiny = num("2.3E-308"), r;
    FmNum two = num("2"), a, b;
    i32 v;

    CHECK_EQ(fm_mul(&r, &big, &two), FME_NUM);
    CHECK_EQ(fm_add(&r, &big, &big), FME_NUM);
    CHECK_EQ(fm_div(&r, &big, &fm_zero), FME_DIV0);
    CHECK_EQ(fm_div(&r, &tiny, &two), 0);       /* no subnormals */
    CHECK(r.hi == 0 && r.lo == 0);
    CHECK_EQ(fm_sub(&r, &two, &two), 0);
    CHECK(r.hi == 0 && r.lo == 0);
    fm_neg(&r, &fm_zero);
    CHECK(r.hi == 0);
    fm_from_i32(&a, -2147483647L - 1);
    CHECK_EQ(fm_to_i32(&a, &v), FM_EXACT);
    CHECK_EQ(v, -2147483647L - 1);
    a = num("2147483648");
    CHECK_EQ(fm_to_i32(&a, &v), FME_NUM);
    a = num("-7.9");
    CHECK_EQ(fm_to_i32(&a, &v), FM_CUT);
    CHECK_EQ(v, -7);
    /* equal in 15 digits */
    a = num("0.1");
    b = num("0.2");
    fm_add(&r, &a, &b);
    b = num("0.3");
    CHECK_EQ(fm_cmp(&r, &b), 1);
    CHECK_EQ(fm_cmp15(&r, &b), 0);
    b = num("0.30000000000001");
    CHECK_EQ(fm_cmp15(&r, &b), -1);
    CHECK_EQ(fm_num_parse("1e309", 5, &r), -1);
    CHECK_EQ(fm_num_parse("x", 1, &r), 0);
    CHECK_EQ(fm_num_parse("1.5e", 4, &r), 3);
    CHECK_EQ(fm_num_parse("12.", 3, &r), 3);
}

/* Number to text and back gives the same bits. */
static void test_text(void)
{
    static const char *const same[] = {
        "0", "1", "-1", "0.1", "0.3", "0.30000000000000004", "123456789012345",
        "1E+300", "1.7976931348623157E+308", "2.2250738585072014E-308",
        "-1.5E-10"
    };
    FmNum a, b;
    u16 i, bad = 0;
    int n;
#ifdef GUS_HOST
    const u16 rounds = 60000U;
#else
    const u16 rounds = 400;
#endif

    for (i = 0; i < GUS_COUNT(same); i++) {
        a = num(same[i]);
        fm_num_text(&a, buf);
        CHECK_STR(buf, same[i]);
    }
    seed = 99;
    for (i = 0; i < rounds; i++) {
        a.hi = rnd32() & 0x800FFFFFUL;
        a.hi |= (i & 1 ? 990 + rnd32() % 70 : 1 + rnd32() % 2046) << 20;
        a.lo = rnd32();
        n = fm_num_text(&a, buf);
        if (n != (int)strlen(buf) || n >= FM_NUMTEXT ||
            fm_num_parse(buf, (u16)n, &b) != n || a.hi != b.hi ||
            a.lo != b.lo)
            bad++;
    }
    CHECK_EQ(bad, 0);
}

/* The quick ways for numbers with few decimals give what the 15 digits give:
 * checked on numbers near all kinds of ends and halves. */
static void test_quick(void)
{
    FmNum a, k, r, s;
    FmDec d;
    u32 v, w;
    i16 p, q;
    u16 i, bad = 0, quick = 0;
    char text[FM_NUMTEXT];
#ifdef GUS_HOST
    const u32 rounds = 300000UL;
#else
    const u32 rounds = 300;
#endif
    u32 n;

    seed = 5;
    for (n = 0; n < rounds; n++) {
        v = rnd32() >> (2 + rnd32() % 28);
        fm_from_i32(&a, (i32)v);
        p = (i16)(rnd32() % 8);
        for (v = 1, i = 0; i < (u16)p; i++)
            v *= 10;
        fm_from_i32(&k, (i32)v);
        fm_div(&a, &a, &k);
        i = (u16)(rnd32() % 4);                 /* a little beside it */
        if (i == 1 && a.lo > 9)
            a.lo -= rnd32() % 9;
        else if (i == 2 && a.lo < 0xFFFFFFF0UL)
            a.lo += rnd32() % 9;
        else if (i == 3)
            a.lo ^= rnd32() >> rnd32() % 32;
        if (a.hi == 0)
            a.lo = 0;
        else if (rnd32() & 1)
            a.hi |= 0x80000000UL;
        /* ROUND */
        q = (i16)(rnd32() % 8);
        CHECK_EQ(fm_round_dec(&r, &a, q, 0), 0);
        fm_to_dec(&a, FM_DIGITS, &d);
        if (d.e + 1 + q >= FM_DIGITS) {
            s = a;                              /* nothing to round */
        } else {
            fm_dec_round(&d, q);
            CHECK_EQ(fm_dec_num(&s, &d), 0);
        }
        if (fm_cmp(&r, &s) != 0)
            bad++;
        quick = (u16)(quick + (fm_round_quick(&a, q, &w) != 0));
        /* General: the digits of the slow way */
        fm_general(&a, 0, text);
        fm_num_parse(text, (u16)strlen(text), &r);
        fm_to_dec(&a, FM_DIGITS, &d);
        fm_dec_num(&s, &d);
        if (fm_cmp(&r, &s) != 0)
            bad++;
    }
    CHECK_EQ(bad, 0);
    CHECK(quick > 100);
}

/* A typed number, shown by a format. */
static void shows(const char *typed, const char *code, u16 width,
                  const char *want, int align)
{
    FmVal v;
    const char *fmt;
    u8 al = 9;
    u16 n;

    CHECK(fm_format_ok(code));
    CHECK(fm_entry(&t_host, typed, &v, &fmt) != FM_ENT_FORMULA);
    n = fm_format(&v, code, width, buf, sizeof buf, &al);
    if (strcmp(buf, want) != 0) {
        GT_FAIL_AT();
        printf("%s by %s in %u: %s, not %s\n", typed, code, width, buf, want);
    }
    CHECK_EQ(n, strlen(buf));
    CHECK_EQ(al, align);
}

#define L FM_ALIGN_LEFT
#define R FM_ALIGN_RIGHT
#define C FM_ALIGN_CENTER

static void test_formats(void)
{
    shows("5", "", 0, "5", R);
    shows("text", "", 2, "text", L);
    shows("TRUE", "", 0, "TRUE", C);
    /* General fits itself into the width */
    shows("1234.5678", "General", 0, "1234.5678", R);
    shows("1234.5678", "General", 7, "1234.57", R);
    shows("1234.5678", "General", 5, "1235", R);
    shows("1234.5678", "General", 3, "###", R);
    shows("123456789", "General", 9, "123456789", R);
    shows("123456789", "General", 7, "1.2E+08", R);
    shows("0.000123456", "General", 8, "0.000123", R);
    shows("0.00001", "General", 0, "1E-05", R);
    shows("0.0001", "General", 0, "0.0001", R);
    shows("999999999999999", "General", 0, "999999999999999", R);
    shows("1000000000000000", "General", 0, "1E+15", R);
    shows("99999.99", "General", 5, "1E+05", R);
    shows("-0.5", "General", 0, "-0.5", R);
    shows("-1234", "0.00", 7, "#######", R);
    shows("-1234", "0.00", 8, "-1234.00", R);
    /* rounding: half away from zero, of the 15 digits */
    shows("0.5", "0", 0, "1", R);
    shows("1.5", "0", 0, "2", R);
    shows("2.5", "0", 0, "3", R);
    shows("-2.5", "0", 0, "-3", R);
    shows("2.675", "0.00", 0, "2.68", R);
    shows("1.115", "0.00", 0, "1.12", R);
    shows("0.49999999999999", "0", 0, "0", R);
    shows("99.9999", "0.00", 0, "100.00", R);
    shows("1e300", "0.00E+00", 0, "1.00E+300", R);
    shows("1e-300", "0.00", 0, "0.00", R);
    shows("9.999", "0.0E+0", 0, "1.0E+1", R);
    /* sections, colours of other programs, alignment */
    shows("-5", "0;[Red]-0", 0, "-5", R);
    shows("5", "<0.0", 0, "5.0", L);
    shows("5", "^0", 0, "5", C);
    shows("x", ">@", 0, "x", R);
    shows("x", "0;-0;0;\"[\"@\"]\"", 0, "[x]", L);
    shows("0", "0;-0;", 0, "", R);
    /* dates */
    shows("2026-12-29", "yyyy-mm-dd", 10, "2026-12-29", R);
    shows("2026-12-29", "yyyy-mm-dd", 9, "#########", R);
    shows("-5", "yyyy-mm-dd", 0, "#####", R);
    shows("1", "yyyy-mm-dd", 0, "1899-12-31", R);
    shows("60", "yyyy-mm-dd", 0, "1900-02-28", R);
    shows("61", "yyyy-mm-dd", 0, "1900-03-01", R);
    shows("13:05:09", "h:mm:ss", 0, "13:05:09", R);
    shows("13:05", "h\"h\"mm", 0, "13h05", R);
    shows("0.999999999", "yyyy-mm-dd hh:mm:ss", 0, "1899-12-31 00:00:00", R);
    CHECK(!fm_format_ok("0.0x"));
    CHECK(!fm_format_ok("\"abc"));
    CHECK(!fm_format_ok("0;0;0;@;0"));
    CHECK(!fm_format_ok("[h:mm"));
    CHECK(fm_format_ok("$#,##0.00_);($#,##0.00)"));
    CHECK(!fm_format_ok("000000000000000000000000000000000000000000000000"));
}

/* No more than size bytes are written, whatever is asked. */
static void test_format_bounds(void)
{
    FmVal v;
    const char *fmt;
    u16 size, i;

    for (size = 2; size < 24; size++) {
        memset(buf, '~', sizeof buf);
        fm_entry(&t_host, "-1234567.891", &v, &fmt);
        fm_format(&v, "#,##0.0000\"abcdef\"", 0, buf, size, NULL);
        CHECK(strlen(buf) < size);
        for (i = size; i < 40; i++)
            CHECK(buf[i] == '~');
    }
}

/* Format codes of random characters: never a crash, never too long. */
static void test_format_noise(void)
{
    static const char chars[] = "0#?.,%E+-;\"\\_[]hmsdy@<^A/P *";
    static const char *const vals[] = {
        "0", "-1.5", "1234567.891", "1e200", "46385.75", "word", "1e-9"
    };
    FmVal v;
    const char *fmt;
    char code[16];
    u16 i, k, n;
#ifdef GUS_HOST
    const u16 rounds = 60000U;
#else
    const u16 rounds = 500;
#endif

    for (i = 0; i < rounds; i++) {
        n = (u16)(rnd32() % 12);
        for (k = 0; k < n; k++)
            code[k] = chars[(rnd32() >> 8) % (sizeof chars - 1)];
        code[n] = '\0';
        fm_format_ok(code);
        fm_entry(&t_host, vals[i % GUS_COUNT(vals)], &v, &fmt);
        k = fm_format(&v, code, (u16)(i % 3 ? 0 : 9), buf, 100, NULL);
        CHECK(k < 100 && strlen(buf) == k);
    }
}

/* ---- typing ---- */

static void means(const char *typed, int kind, const char *want,
                  const char *format)
{
    FmVal v;
    const char *fmt;
    int k = fm_entry(&t_host, typed, &v, &fmt);

    t_show(&v, buf);
    if (k != kind || (kind < FM_ENT_FORMULA && kind != FM_ENT_EMPTY &&
                      strcmp(buf, want) != 0)) {
        GT_FAIL_AT();
        printf("%s is %d %s, not %d %s\n", typed, k, buf, kind, want);
    }
    if ((fmt == NULL) != (format == NULL)) {
        GT_FAIL_AT();
        printf("%s has the format %s\n", typed, fmt ? fmt : "(none)");
    }
    if (fmt && format)
        CHECK_STR(fmt, format);
}

static void test_entry(void)
{
    means("", FM_ENT_EMPTY, "", NULL);
    means("   ", FM_ENT_EMPTY, "", NULL);
    means("12", FM_ENT_VALUE, "12", NULL);
    means(" -1.50 ", FM_ENT_VALUE, "-1.5", NULL);
    means("+7", FM_ENT_VALUE, "7", NULL);
    means("1e3", FM_ENT_VALUE, "1000", NULL);
    means("1,234,567", FM_ENT_VALUE, "1234567", "#,##0");
    means("1,234.5", FM_ENT_VALUE, "1234.5", "#,##0.00");
    means("12,34", FM_ENT_TEXT, "\"12,34\"", NULL);
    means("$5", FM_ENT_VALUE, "5", "$#,##0");
    means("-$5.25", FM_ENT_VALUE, "-5.25", "$#,##0.00");
    means("12%", FM_ENT_VALUE, "0.12", "0%");
    means("12.5%", FM_ENT_VALUE, "0.125", "0.00%");
    means("(100)", FM_ENT_VALUE, "-100", NULL);
    means("true", FM_ENT_VALUE, "TRUE", NULL);
    means("hello", FM_ENT_TEXT, "\"hello\"", NULL);
    means("'=1+2", FM_ENT_TEXT, "\"=1+2\"", NULL);
    means("'12", FM_ENT_TEXT, "\"12\"", NULL);
    means("=1+2", FM_ENT_FORMULA, "", NULL);
    means("+A1*2", FM_ENT_FORMULA, "", NULL);
    means("-(A1)", FM_ENT_FORMULA, "", NULL);
    means("@SUM(A1..A5)", FM_ENT_FORMULA, "", NULL);
    means("-", FM_ENT_TEXT, "\"-\"", NULL);
    means("- done", FM_ENT_TEXT, "\"- done\"", NULL);
    means("555-1234", FM_ENT_TEXT, "\"555-1234\"", NULL);
    means("1.2.3", FM_ENT_TEXT, "\"1.2.3\"", NULL);
    means("3 apples", FM_ENT_TEXT, "\"3 apples\"", NULL);
    means("March", FM_ENT_TEXT, "\"March\"", NULL);
    means("2026-12-29", FM_ENT_VALUE, "46385", "yyyy-mm-dd");
    means("12/29/2026", FM_ENT_VALUE, "46385", "m/d/yyyy");
    means("13:30", FM_ENT_VALUE, "0.5625", "h:mm");
    means("1:30 pm", FM_ENT_VALUE, "0.5625", "h:mm AM/PM");
    means("13/1/2026", FM_ENT_TEXT, "\"13/1/2026\"", NULL);
    t_host.dmy = 1;
    means("13/1/2026", FM_ENT_VALUE, "46035", "d/m/yyyy");
    means("2026-12-29", FM_ENT_VALUE, "46385", "yyyy-mm-dd");
    t_host.dmy = 0;
}

/* ---- an arithmetic unit ---- */

static int used;

static void unit_add(FmNum *r, const FmNum *a, const FmNum *b)
{
    FmNum x = *a, y = *b;

    fm_arith_set(NULL);
    fm_add(r, &x, &y);
    used++;
}

static void unit_sub(FmNum *r, const FmNum *a, const FmNum *b)
{
    FmNum x = *a, y = *b;

    fm_arith_set(NULL);
    fm_sub(r, &x, &y);
    used++;
}

static void unit_mul(FmNum *r, const FmNum *a, const FmNum *b)
{
    FmNum x = *a, y = *b;

    fm_arith_set(NULL);
    fm_mul(r, &x, &y);
    used++;
}

static void unit_div(FmNum *r, const FmNum *a, const FmNum *b)
{
    FmNum x = *a, y = *b;

    fm_arith_set(NULL);
    fm_div(r, &x, &y);
    used++;
}

static void test_unit(void)
{
    static const FmArith unit = {
        unit_add, unit_sub, unit_mul, unit_div, NULL, NULL, NULL, NULL, NULL,
        NULL, NULL, NULL, NULL
    };
    FmNum a = num("1.5"), b = num("0.25"), r;

    fm_arith_set(&unit);
    CHECK_EQ(fm_add(&r, &a, &b), 0);
    fm_num_text(&r, buf);
    CHECK_STR(buf, "1.75");
    fm_arith_set(&unit);
    CHECK_EQ(fm_sub(&r, &a, &b), 0);
    fm_num_text(&r, buf);
    CHECK_STR(buf, "1.25");
    fm_arith_set(&unit);
    CHECK_EQ(fm_mul(&r, &a, &b), 0);
    fm_num_text(&r, buf);
    CHECK_STR(buf, "0.375");
    fm_arith_set(&unit);
    CHECK_EQ(fm_div(&r, &a, &b), 0);
    fm_num_text(&r, buf);
    CHECK_STR(buf, "6");
    CHECK_EQ(used, 4);
    fm_arith_set(NULL);
}

/* fm_utext is gus_utoa. */
static void test_utext(void)
{
    char a[16], b[16];
    u32 v = 1, x, bad = 0;
    u32 i;

    for (i = 0; i < 20000; i++) {
        v = v * 1664525UL + 1013904223UL;
        x = i < 4000 ? i : v >> (i % 32);
        if (i == 5000)
            x = 0xFFFFFFFFUL;
        if (i >= 6000 && i < 6010)
            x = 65531UL + i - 6000;
        if (gus_utoa(x, a) != fm_utext(x, b) || strcmp(a, b) != 0)
            bad++;
    }
    CHECK_EQ(bad, 0);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(60000UL, 30000UL, 0) != GE_OK) {
        printf("FAIL no memory\n");
        return 1;
    }
    t_open();
    GT_RUN(test_arithmetic);
    GT_RUN(test_limits);
    GT_RUN(test_text);
    GT_RUN(test_utext);
    GT_RUN(test_quick);
    GT_RUN(test_formats);
    GT_RUN(test_format_bounds);
    GT_RUN(test_format_noise);
    GT_RUN(test_entry);
    GT_RUN(test_unit);
    t_close();
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    return GT_END();
}
