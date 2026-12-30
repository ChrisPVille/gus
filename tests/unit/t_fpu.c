/* t_fpu.c -- the formula core with an arithmetic unit gives the same bits as
 * without one. The unit is the CMMC-68's FPU card if there is one; on the
 * host the compiler's doubles, which treat overflow and tiny results as a card
 * does, and then the driver for the 8087 on the chip of this PC; on DOS that
 * driver, by Open Watcom's emulator of the chip if there is none.
 *
 *     t_fpu [n]        n random pairs instead of 3,000
 *
 * $GUSTEST_FPU says which card the emulator has: none, 68881, 68882. */
#define T_VALUES_ONLY
#include "t_form.h"
#include "form_int.h"
#include "fmwhat.h"
#include "gusapp.h"
#include "app_int.h"

extern int putenv(char *);

#define ROWS 40
#define COLS 3
static FmVal grid[ROWS][COLS];  /* A1:C40 */

static const GusModule no_module = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const GusModule *const gus_modules[] = { &no_module };

static const FmArith *unit;     /* the one under test */
#ifdef GUS_DOS
#include "os_fpu_dos.c"
#elif defined(__x86_64__) || defined(__i386__)
#define X87_HERE
#include "t_x87.h"
#endif
/* The emulator always rounds to 64 bits first and then to double, and its
 * F2XM1 and FPATAN have some 55 good bits. So results may be one unit off, sums of 40 numbers some more, and
 * the functions less exact than those of a chip. */
static int emulated;
static u32 rounds = 3000;
static u32 seed = 1;

static u32 rnd32(void)
{
    seed = seed * 1664525UL + 1013904223UL;
    return ((seed >> 16) & 0xFFFFUL) |
        ((seed * 69069UL + 1) & 0xFFFF0000UL);
}

/* ---- a unit for machines without one ---- */

#ifdef GUS_HOST
static double get_d(const FmNum *a)
{
    double d;
    unsigned long v = ((unsigned long)a->hi << 32) | a->lo;

    memcpy(&d, &v, sizeof d);
    return d;
}

static void put_d(FmNum *r, double d)
{
    unsigned long v;

    memcpy(&v, &d, sizeof d);
    r->hi = (u32)(v >> 32);
    r->lo = (u32)v;
}

#define OPERATION(name, op) \
    static void name(FmNum *r, const FmNum *a, const FmNum *b) \
    { \
        volatile double x = get_d(a), y = get_d(b); \
        put_d(r, x op y); \
    }
OPERATION(soft_add, +)
OPERATION(soft_sub, -)
OPERATION(soft_mul, *)
OPERATION(soft_div, /)
#else
#define OPERATION(name, fn) \
    static void name(FmNum *r, const FmNum *a, const FmNum *b) \
    { \
        const FmArith *was = fm_unit; \
        fm_unit = NULL; \
        if (fn(r, a, b)) \
            r->hi = 0x7FF00000UL; \
        fm_unit = was; \
    }
OPERATION(soft_add, fm_add)
OPERATION(soft_sub, fm_sub)
OPERATION(soft_mul, fm_mul)
OPERATION(soft_div, fm_div)
#endif

static FmNum soft_sum;
static u16 soft_sums;

static void soft_sqrt(FmNum *r, const FmNum *a)
{
    const FmArith *was = fm_unit;

    fm_unit = NULL;
    fm_sqrt(r, a);
    fm_unit = was;
}

static void soft_set(const FmNum *a)
{
    soft_sum = *a;
}

static void soft_more(const FmNum *a)
{
    soft_add(&soft_sum, &soft_sum, a);
    soft_sums++;
}

static void soft_get(FmNum *r)
{
    *r = soft_sum;
}

static u16 soft_values;

static int soft_value(int op, FmVal *a, const FmVal *b)
{
    static void (*const f[4])(FmNum *r, const FmNum *x, const FmNum *y) = {
        soft_add, soft_sub, soft_mul, soft_div
    };
    FmNum x, y;

    fm_val_num(a, &x);
    fm_val_num(b, &y);
    f[op](&x, &x, &y);
    if ((u16)(((u16)(x.hi >> 16) & 0x7FFF) - 0x0020) >= 0x7FD0)
        return 0;
    a->type = FMV_NUM;
    a->u.n = x;
    soft_values++;
    return 1;
}

static int soft_round(FmNum *r, const FmNum *a, u32 k)
{
    static const FmNum half = { 0x3FE00000UL, 0 };
    static const FmNum low = { 0x3FDFFFC0UL, 0 };       /* less 2^-16 */
    FmNum t, u, d;
    i32 n;

    fm_from_i32(&d, (i32)k);
    soft_mul(&t, a, &d);
    u = half;
    u.hi |= t.hi & 0x80000000UL;
    soft_add(&u, &t, &u);
    fm_to_i32(&u, &n);
    fm_from_i32(&u, n);
    soft_sub(&t, &t, &u);
    t.hi &= 0x7FFFFFFFUL;
    if (fm_cmp(&t, &low) >= 0)
        return 0;
    if (n)
        soft_div(r, &u, &d);
    else
        *r = fm_zero;
    return 1;
}

static const FmArith soft = {
    soft_add, soft_sub, soft_mul, soft_div, soft_sqrt, soft_set, soft_more,
    soft_get, NULL, NULL, soft_value, soft_round, NULL
};

/* ---- finding it ---- */

static void test_probe(void)
{
    const char *has = os_getenv("GUSTEST_FPU");

    if (has)
        CHECK_EQ(os_fpu_probe(), strcmp(has, "none") != 0);
#if defined(GUS_HOST) || defined(GUS_DOS)
    CHECK_EQ(os_fpu_probe(), 0);
#endif
    CHECK_EQ(os_fpu_arith() != NULL, os_fpu_probe());
    CHECK_EQ(os_fpu_arith() != NULL, os_fpu_probe());   /* as before */
}

/* The settings, and that nothing is looked for before it is needed. */
static void test_settings(void)
{
    FmEval *e;

    CHECK_EQ(app_setting_set("fpu", "off"), GE_OK);
    app_find_fpu();
    CHECK(fm_unit == NULL);
    CHECK_EQ(app_setting_set("fpu", NULL), GE_OK);
    fm_arith_find(app_find_fpu);
    CHECK(fm_unit == NULL);
    e = fm_eval_new(&t_host);
    CHECK_EQ(fm_unit != NULL, os_fpu_probe());
    if (fm_unit)                        /* functions too, unless told not to */
        CHECK(fm_unit->func != NULL && fm_unit->power != NULL);
    fm_eval_free(e);
    fm_arith_set(NULL);
    e = fm_eval_new(&t_host);           /* only once */
    CHECK(fm_unit == NULL);
    fm_eval_free(e);
    CHECK_EQ(app_setting_set("fpu.functions", "off"), GE_OK);
    app_find_fpu();
    CHECK_EQ(fm_unit != NULL, os_fpu_probe());
    if (fm_unit)
        CHECK(fm_unit->func == NULL && fm_unit->power == NULL);
    CHECK_EQ(app_setting_set("fpu.functions", NULL), GE_OK);
    fm_arith_set(NULL);
    app_reset();
}

/* ---- single operations ---- */

static u16 shown;

static void compare(const char *what, const FmNum *a, const FmNum *b,
                    int rc, const FmNum *r, int rc2, const FmNum *r2)
{
    FmNum d;

    gt_checks++;
    if (rc == rc2 && (rc || (r->hi == r2->hi && r->lo == r2->lo)))
        return;
    if (emulated && rc2 == FME_NUM && (r->hi & 0x7FFFFFFFUL) == 0x7FEFFFFFUL)
        return;
    if (emulated && rc == rc2) {
        fm_arith_set(NULL);
        fm_sub(&d, r, r2);
        fm_arith_set(unit);
        if (d.hi == 0 || (d.hi >> 20 & 0x7FF) + (*what == 's' ? 48 : 52) <=
            (r->hi >> 20 & 0x7FF))
            return;
    }
    gt_fails++;
    if (shown++ < 20)
        printf("FAIL %s %08lx:%08lx %08lx:%08lx: %d %08lx:%08lx, "
               "unit %d %08lx:%08lx\n", what,
               (unsigned long)a->hi, (unsigned long)a->lo,
               (unsigned long)b->hi, (unsigned long)b->lo,
               rc, (unsigned long)r->hi, (unsigned long)r->lo,
               rc2, (unsigned long)r2->hi, (unsigned long)r2->lo);
}

typedef int (*Op)(FmNum *r, const FmNum *a, const FmNum *b);
static const Op ops[4] = { fm_add, fm_sub, fm_mul, fm_div };
static const char *const op_names[4] = { "add", "sub", "mul", "div" };

static void try_op(int op, const FmNum *a, const FmNum *b)
{
    FmNum r, r2;
    int rc, rc2;

    r = r2 = fm_zero;
    fm_arith_set(NULL);
    rc = ops[op](&r, a, b);
    fm_arith_set(unit);
    rc2 = ops[op](&r2, a, b);
    compare(op_names[op], a, b, rc, &r, rc2, &r2);
}

static void try_root(const FmNum *a)
{
    FmNum r, r2;
    int rc, rc2;

    r = r2 = fm_zero;
    fm_arith_set(NULL);
    rc = fm_sqrt(&r, a);
    fm_arith_set(unit);
    rc2 = fm_sqrt(&r2, a);
    compare("sqrt", a, a, rc, &r, rc2, &r2);
}

static const FmNum edges[] = {
    { 0, 0 },
    { 0x00100000UL, 0 },                    /* the smallest */
    { 0x00100000UL, 1 },
    { 0x001FFFFFUL, 0xFFFFFFFFUL },         /* half of it rounds up to it */
    { 0x00200000UL, 0 },
    { 0x00200000UL, 1 },
    { 0x03500000UL, 0 },
    { 0x3CA00000UL, 0 },                    /* 2^-53: half a place of 1 */
    { 0x3CA00000UL, 1 },
    { 0x3CB00000UL, 0 },
    { 0x3FDFFFFFUL, 0xFFFFFFFFUL },
    { 0x3FE00000UL, 0 },                    /* 0.5 */
    { 0x3FEFFFFFUL, 0xFFFFFFFFUL },         /* just below 1 */
    { 0x3FF00000UL, 0 },
    { 0x3FF00000UL, 1 },
    { 0x40000000UL, 0 },                    /* 2 */
    { 0x40080000UL, 0 },
    { 0x43300000UL, 0 },                    /* 2^52 and above: ties */
    { 0x43300000UL, 1 },
    { 0x43400000UL, 0 },
    { 0x43400000UL, 1 },
    { 0x7FE00000UL, 0 },
    { 0x7FDFFFFFUL, 0xFFFFFFFFUL },
    { 0x7FEFFFFFUL, 0xFFFFFFFFUL },         /* the largest */
    { 0x7C900000UL, 0 },                    /* half its last place */
    { 0x7C8FFFFFUL, 0xFFFFFFFFUL }
};

static void test_edges(void)
{
    u16 i, j, k;
    int op;
    FmNum a, b;

    for (i = 0; i < GUS_COUNT(edges); i++) {
        try_root(&edges[i]);
        for (j = 0; j < GUS_COUNT(edges); j++)
            for (k = 0; k < 4; k++) {
                a = edges[i];
                b = edges[j];
                if (k & 1)
                    fm_neg(&a, &a);
                if (k & 2)
                    fm_neg(&b, &b);
                for (op = 0; op < 4; op++)
                    try_op(op, &a, &b);
            }
    }
    /* what the README of libfp882 warns of: rounded twice */
    fm_arith_set(unit);
    CHECK_EQ(fm_mul(&a, &edges[3], &edges[11]), 0);
    CHECK(a.hi == 0 && a.lo == 0);
    CHECK_EQ(fm_div(&a, &edges[3], &edges[15]), 0);
    CHECK(a.hi == 0 && a.lo == 0);
    /* the result may take the place of an operand */
    a = edges[16];
    CHECK_EQ(fm_mul(&a, &a, &a), 0);
    CHECK(a.hi == 0x40220000UL && a.lo == 0);
    CHECK_EQ(fm_sqrt(&a, &a), 0);
    CHECK(a.hi == edges[16].hi && a.lo == 0);
    CHECK_EQ(fm_sub(&a, &a, &a), 0);
    CHECK(a.hi == 0 && a.lo == 0);
}

/* A number with this exponent, 1..2046; of the last digits as kind says. */
static void number(FmNum *a, i32 e, u16 kind)
{
    e = GUS_MAX(1, GUS_MIN(e, 2046));
    a->hi = rnd32() & 0x800FFFFFUL;
    a->hi |= (u32)e << 20;
    a->lo = rnd32();
    switch (kind & 7) {
    case 0: a->lo &= 0xFC000000UL; break;   /* 27 bits: products are ties */
    case 1: a->lo = 0; break;
    case 2: a->lo |= 0xFFFFFFF0UL; break;
    case 3: a->hi &= 0xFFF00000UL; a->lo = 0; break;
    }
}

static void test_random(void)
{
    u32 i;
    i32 e, f;
    u16 op;
    FmNum a, b;

    for (i = 0; i < rounds; i++) {
        op = (u16)(rnd32() & 3);
        e = 1 + (i32)(rnd32() % 2046);
        switch ((u16)(i & 7)) {
        case 0:                 /* everyday numbers */
        case 1:
            e = 1003 + (i32)(rnd32() % 40);
            f = 1003 + (i32)(rnd32() % 40);
            break;
        case 2:                 /* anything */
            f = 1 + (i32)(rnd32() % 2046);
            break;
        case 3:                 /* sums that lose nearly all of b */
            op &= 1;
            f = e - 50 - (i32)(rnd32() % 7);
            break;
        case 4:                 /* about the smallest result */
            op |= 2;
            f = (op == 2 ? 1024 - e : e + 1022) - (i32)(rnd32() % 5);
            break;
        case 5:                 /* about the largest */
            op |= 2;
            f = (op == 2 ? 3069 - e : e - 1023) - 2 + (i32)(rnd32() % 5);
            break;
        case 6:                 /* cancellation */
            op &= 1;
            f = e;
            break;
        default:                /* sums at both ends */
            op &= 1;
            e = i & 8 ? 2040 + (i32)(rnd32() % 7) : 1 + (i32)(rnd32() % 60);
            f = i & 8 ? 2040 + (i32)(rnd32() % 7) : 1 + (i32)(rnd32() % 60);
            break;
        }
        number(&a, e, (u16)(rnd32() & 15));
        number(&b, f, (u16)(rnd32() & 15));
        if ((i & 15) == 6) {
            b = a;
            b.lo ^= rnd32() & 15;
        }
        try_op(op, &a, &b);
        if ((i & 7) == 0) {
            a.hi &= 0x7FFFFFFFUL;
            try_root(&a);
        }
    }
}

/* ---- running sums ---- */

/* Sums the registers of a card can hold and a double cannot. */
static void test_sum_range(void)
{
    static const FmNum large = { 0x7FEFFFFFUL, 0xFFFFFFFFUL };
    static const FmNum small = { 0x00180000UL, 0 };     /* 1.5 the smallest */
    FmNum s, a;
    u8 held = 0;

    fm_arith_set(unit);
    s = fm_zero;
    CHECK_EQ(fm_sum_add(&s, &fm_one, &held), 0);
    CHECK_EQ(fm_sum_add(&s, &large, &held), 0);
    CHECK_EQ(fm_sum_add(&s, &large, &held), FME_NUM);
    held = 0;
    s = fm_zero;
    fm_neg(&a, &edges[1]);
    CHECK_EQ(fm_sum_add(&s, &small, &held), 0);
    CHECK_EQ(fm_sum_add(&s, &a, &held), 0);     /* half the smallest: 0 */
    CHECK_EQ(fm_sum_add(&s, &small, &held), 0);
    fm_sum_end(&s, &held);
    CHECK(s.hi == small.hi && s.lo == small.lo);
    CHECK_EQ(held, 0);
}

static void test_sums(void)
{
    FmNum s, s2, a;
    u32 i, lots = rounds / 20;
    u16 k;
    u8 held;
    int rc, rc2;

    fm_arith_set(unit);
    for (i = 0; i < lots; i++) {
        s = s2 = fm_zero;
        held = 0;
        rc = rc2 = 0;
        for (k = 0; k < 40 && !rc; k++) {
            number(&a, i % 8 == 0 ? 1 + (i32)(rnd32() % 80)
                   : i % 8 == 1 ? 1 + (i32)(rnd32() % 4)
                   : i % 8 == 2 ? 1970 + (i32)(rnd32() % 77)
                   : i % 8 == 3 ? 2040 + (i32)(rnd32() % 7)
                   : 1003 + (i32)(rnd32() % 40), (u16)(rnd32() & 15));
            if (k % 13 == 5)
                a = fm_zero;
            if (k % 13 == 7)
                fm_neg(&a, &s);                 /* back to 0 */
            rc = fm_sum_add(&s2, &a, &held);
            fm_arith_set(NULL);
            rc2 = fm_add(&s, &s, &a);
            fm_arith_set(unit);
            if (rc != rc2)
                break;
            if (k % 11 == 10)                   /* a slice ends */
                fm_sum_end(&s2, &held);
        }
        if (!rc)
            fm_sum_end(&s2, &held);
        compare("sum", &a, &a, rc2, &s, rc, &s2);
    }
}

static int grid_get(void *ctx, const FmCell *c, FmVal *v)
{
    (void)ctx;
    if (c->row < ROWS && c->col < COLS)
        *v = grid[c->row][c->col];
    return FM_CLEAN;
}

static int grid_next(void *ctx, const FmRange *r, FmCell *at, FmVal *v)
{
    (void)r;
    if (at->row >= ROWS)
        return FM_END;
    return grid_get(ctx, at, v);
}

static void type(u16 row, u8 col, const char *text)
{
    const char *fmt;

    CHECK(fm_entry(&t_host, text, &grid[row][col], &fmt) != FM_ENT_FORMULA);
}

/* Formulas in slices of any length, with single operations between. */
static void test_formulas(void)
{
    static const char *const f[] = {
        "=SUM(A1:B40)", "=AVERAGE(A1:B40,0.1,7)", "=STDEV(A1:A40)",
        "=VARP(A1:B40)", "=SUMSQ(A1:B40)", "=PRODUCT(A1:A40)",
        "=SUMIF(A1:A40,\">0\")", "=SUMIF(A1:A40,\">0\",B1:B40)",
        "=AVERAGEIF(B1:B40,\"<5\")", "=SUMPRODUCT(A1:A40,B1:B40)",
        "=SUM(A1:A40)/3-SQRT(B2)*A7", "=SUM(C1:C40)", "=AVERAGE(C1:C40)",
        "=PMT(0.05/12,360,200000)", "=ROUND(A1*B1,2)", "=2^0.5+SIN(A3)"
    };
    static u8 code[FM_CODE_MAX];
    static const FmCell at = { 0, 5, 0 };
    char text[40], want[40];
    u16 i, len, n, budget;
    int rc;

    fm_arith_set(NULL);
    for (i = 0; i < 40; i++) {
        gus_fmt(text, sizeof text, "%s%d.%d", i % 3 == 2 ? "-" : "",
                i * 7 % 100, i * 37 % 100);
        type(i, 0, text);
        gus_fmt(text, sizeof text, "0.%d", i * 91 % 1000 + 1);
        type(i, 1, i % 9 == 4 ? "4" : text);
        type(i, 2, i == 20 ? "1E308" : i == 30 ? "-1E308"
              : i > 34 ? "1E-307" : "0.1");
    }
    for (i = 0; i < GUS_COUNT(f); i++) {
        CHECK_EQ(fm_compile(&t_host, &at, f[i], code, &len, NULL), GE_OK);
        fm_arith_set(NULL);
        t_show(fm_eval_now(t_eval, &at, code, len), want);
        fm_arith_set(unit);
        for (n = 1; n < 30; n = (u16)(n * 3 + 1)) {
            CHECK_EQ(fm_eval_begin(t_eval, &at, code, len), GE_OK);
            do {
                budget = n;
                rc = fm_eval_run(t_eval, &budget);
            } while (rc == FM_MORE);
            CHECK_EQ(rc, FM_DONE);
            t_show(fm_eval_result(t_eval), text);
            if (emulated && strlen(want) > 15)
                CHECK(strncmp(text, want, 14) == 0);
            else
                CHECK_STR(text, want);
        }
    }
    if (unit == &soft)
        CHECK(soft_sums > 1000);
    fm_arith_set(NULL);
}

/* ---- functions on the card, which are close and no more ---- */

static void test_functions(void)
{
    static const char *const f[] = {
        "=SIN(0.5)", "=SIN(-1E6)", "=COS(3)", "=TAN(1.5)", "=ATAN(7)",
        "=EXP(-3.3)", "=EXP(700)", "=LN(19.99)", "=LOG10(0.02)", "=LOG(7)",
        "=1.005^360.5", "=POWER(2,0.5)", "=9^0.5", "=LOG10(1000)", "=2^-1.5",
        "=2^10", "=(-2)^3", "=SIN(1E9)", "=LN(0)", "=LN(-1)", "=EXP(710)",
        "=EXP(-800)", "=0^2.5", "=(-2)^0.5", "=10^400.5", "=10^-400.5",
        "=0^-1.5", "=SIN(0)", "=EXP(0)"
    };
    static u8 code[FM_CODE_MAX];
    static const FmCell at = { 0, 5, 0 };
    FmVal plain, card;
    FmNum a, b;
    u16 i, len;

    if (!unit->func)
        return;
    for (i = 0; i < GUS_COUNT(f); i++) {
        CHECK_EQ(fm_compile(&t_host, &at, f[i], code, &len, NULL), GE_OK);
        fm_arith_set(NULL);
        plain = *fm_eval_now(t_eval, &at, code, len);
        fm_arith_set(unit);
        card = *fm_eval_now(t_eval, &at, code, len);
        if (plain.type == FMV_ERR || card.type == FMV_ERR) {
            CHECK_EQ(card.type, plain.type);
            CHECK_EQ(card.err, plain.err);
            continue;
        }
        fm_val_num(&plain, &a);
        fm_val_num(&card, &b);
        if (fm_cmp15(&a, &b) != 0)
            CHECK_STR(f[i], "nearly the same");
    }
    /* the precision is double again after a power */
    test_edges();
    fm_arith_set(NULL);
}

/* Rounding to decimals: the same bits. */
static void test_round(void)
{
    static const i32 tens[5] = { 1, 10, 100, 1000, 10000 };
    FmNum a, d, r, r2;
    u32 i;
    i16 p;

    for (i = 0; i < rounds; i++) {
        p = (i16)(rnd32() % 5);
        if (i & 1) {                    /* near a half */
            fm_from_i32(&a, (i32)(rnd32() % 200001UL) - 100000);
            fm_from_i32(&d, 2 * tens[p]);
            fm_arith_set(NULL);
            fm_div(&a, &a, &d);
            if (i & 2)
                a.lo ^= rnd32() & 3;
        } else {
            number(&a, 1010 + (i32)(rnd32() % 34), (u16)(rnd32() & 15));
        }
        if (a.hi << 1 == 0)
            a = fm_zero;
        fm_arith_set(NULL);
        r = r2 = fm_zero;
        fm_round_dec(&r, &a, p, 0);
        fm_arith_set(unit);
        fm_round_dec(&r2, &a, p, 0);
        compare("round", &a, &a, 0, &r, 0, &r2);
    }
}

/* Two numbers of 64 bits that are at most some units of 2^-60 apart. */
static int close_to(const FmX *a, const FmX *b)
{
    FmX d;

    fm_arith_set(NULL);
    fx_sub(&d, a, b);
    return d.hi == 0 || d.e < b->e - (emulated ? 51 : 58);
}

/* The steps of 64 bits, and what is made of them. */
static void test_wide(void)
{
    static const FmNum half = { 0x3FE00000UL, 0 };
    FmNum a, b;
    FmX x, y, r, r2;
    u16 i, op;

    if (!unit->wide)
        return;
    for (i = 0; i < 400; i++) {
        number(&a, 1013 + (i32)(rnd32() % 16), 7);
        number(&b, 1013 + (i32)(rnd32() % 16), 7);
        fx_from(&x, &a);
        fx_from(&y, &b);
        for (op = 0; op < 7; op++) {
            if (op > 3 && i >= 20)
                break;
            if (op == 6)
                x.neg = 0;
#define DO(r) (op == 0 ? fx_add(&r, &x, &y) : op == 1 ? fx_sub(&r, &x, &y) \
               : op == 2 ? fx_mul(&r, &x, &y) : op == 3 ? \
               (void)fx_div(&r, &x, &y) : op == 4 ? fx_atan(&r, &x) \
               : op == 5 ? (void)fx_exp(&r, &y) : (void)fx_ln(&r, &x))
            fm_arith_set(unit);
            DO(r);
            fm_arith_set(NULL);
            DO(r2);
#undef DO
            CHECK(close_to(&r, &r2));
        }
    }
    fm_arith_set(unit);
    CHECK_EQ(fm_card_func(M_ACOS, &a, &half), 0);       /* a third of pi */
    CHECK(a.hi == 0x3FF0C152UL && a.lo - 0x382D7365UL <= 1);
    CHECK_EQ(fm_card_func(M_ASIN, &a, &half), 0);
    CHECK(a.hi == 0x3FE0C152UL && a.lo - 0x382D7365UL <= 1);
    CHECK_EQ(fm_card_func(M_ASIN, &a, &fm_one), FM_NOCARD);
    fm_arith_set(NULL);
}

static void all(void)
{
    GT_RUN(test_edges);
    GT_RUN(test_random);
    GT_RUN(test_sum_range);
    GT_RUN(test_sums);
    GT_RUN(test_formulas);
    GT_RUN(test_functions);
    GT_RUN(test_round);
    GT_RUN(test_wide);
}

int main(int argc, char **argv)
{
    static char env[] = "HOME=.";
    const char *s;

    putenv(env);
    os_init(argc, argv);
    if (argc > 1)
        for (rounds = 0, s = argv[1]; gus_isdigit((u8)*s); s++)
            rounds = rounds * 10 + (u32)(*s - '0');
    if (mem_init(100000UL, 60000UL, 0) != GE_OK) {
        printf("FAIL no memory\n");
        return 1;
    }
    t_open();
    t_host.get = grid_get;
    t_host.next = grid_next;
    fm_arith_set(NULL);
    GT_RUN(test_probe);
    GT_RUN(test_settings);
    unit = os_fpu_arith();
#ifdef GUS_DOS
    if (!unit) {
        unit = begin_x87();
        emulated = 1;
    }
#endif
    if (!unit)
        unit = &soft;
    all();
#ifdef X87_HERE
    precision(0);
    unit = &x87;
    all();
    CHECK_EQ(x87_depth() <= summing, 1);
#endif
    t_close();
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    return GT_END();
}
