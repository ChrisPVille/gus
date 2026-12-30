/* os_x87.h -- how an 8087 calculates for the formula core (LT-6): the part of
 * os_fpu_dos.c that does not depend on the compiler. The unit test includes it
 * too, with the instructions of the PC it is built on: a real chip of that
 * family, where DOS programs run on an emulator without one.
 *
 * Whoever includes it has defined the functions for the single instructions,
 * ld_d() to f_test() (os_fpu_dos.c says what each does).
 *
 * Only instructions and ranges of operands that the 8087 has: no FSIN, FPTAN
 * only up to pi/4, F2XM1 only from 0 to 1/2, no FSTSW to a register.
 *
 * ST(0) is for single operations. Under it lies the running sum while there
 * is one. The chip rounds to double, except in the functions and the
 * operations on FmX, which leave it rounding to 64 bits since they mostly
 * follow each other; `wide` notes that. */
#ifndef OS_X87_H
#define OS_X87_H

/* ================= numbers ================= */

/* A double and an 80-bit number as the chip has them in memory. */
typedef struct Dbl {
    u32 lo, hi;
} Dbl;
typedef struct Ext {
    u32 lo, hi;
    u16 e;                      /* bit 15: negative */
} Ext;

static Dbl dbl;
static Ext ext;
static i32 whole;
static u8 wide;
static u8 summing;              /* a sum lies under what is calculated */

static void precision(int to_wide)
{
    static const u16 words[2] = { 0x027F, 0x037F };

    wide = (u8)to_wide;
    ld_cw(&words[to_wide]);
}

#define DOUBLE if (wide) precision(0)
#define WIDE if (!wide) precision(1)
#define PUT(a) (dbl.lo = (a)->lo, dbl.hi = (a)->hi)

static void load(const FmNum *a)
{
    PUT(a);
    ld_d(&dbl);
}

static void store(FmNum *r)
{
    st_d(&dbl);
    r->lo = dbl.lo;
    r->hi = dbl.hi;
}

/* What FTST found: -1, 0, 1. ST0 stays. */
static int sign(void)
{
    static u16 sw;

    f_test();
    st_sw(&sw);
    return sw & 0x4000 ? 0 : sw & 0x0100 ? -1 : 1;
}

/* ================= single operations ================= */

#define DYADIC(name, op) \
static void name(FmNum *r, const FmNum *a, const FmNum *b) \
{ \
    DOUBLE; \
    load(a); \
    PUT(b); \
    op(&dbl); \
    store(r); \
}
DYADIC(u_add, add_d)
DYADIC(u_sub, sub_d)
DYADIC(u_mul, mul_d)
DYADIC(u_div, div_d)

static void u_sqrt(FmNum *r, const FmNum *a)
{
    DOUBLE;
    load(a);
    f_sqrt();
    store(r);
}

/* A sum that nobody fetched (its formula ended with an error) goes when the
 * next one begins. */
static void u_sum_set(const FmNum *a)
{
    if (summing)
        f_drop();
    summing = 1;
    load(a);
}

static void u_sum_add(const FmNum *a)
{
    DOUBLE;
    PUT(a);
    add_d(&dbl);
}

static void u_sum_get(FmNum *r)
{
    store(r);
    summing = 0;
}

static void load_val(const FmVal *v)
{
    if (v->type == FMV_INT)
        ld_i(&v->u.i);
    else
        load(&v->u.n);
}

static int u_value(int op, FmVal *a, const FmVal *b)
{
    DOUBLE;
    load_val(a);
    load_val(b);
    switch (op) {
    case 0: f_add(); break;
    case 1: f_sub(); break;
    case 2: f_mul(); break;
    default: f_div(); break;
    }
    st_d(&dbl);
    /* PLAIN() of fmnum.c: else it is 0, infinite or was rounded twice. */
    if ((u16)(((u16)(dbl.hi >> 16) & 0x7FFF) - 0x0020) >= 0x7FD0)
        return 0;
    a->type = FMV_NUM;
    a->err = 0;
    a->len = 0;
    a->u.n.hi = dbl.hi;
    a->u.n.lo = dbl.lo;
    return 1;
}

static int u_round(FmNum *r, const FmNum *a, u32 k)
{
    static i32 by;
    static u32 rest;            /* a float */

    DOUBLE;
    by = (i32)k;
    load(a);
    ld_i(&by);
    f_mul();
    f_dup();
    st_i(&whole);               /* the nearest */
    ld_i(&whole);
    f_sub();
    st_s(&rest);
    if ((rest & 0x7FFFFFFFUL) >= 0x3EFFFE00UL)  /* 0.5 - 2^-16 */
        return 0;
    if (whole == 0) {
        r->hi = r->lo = 0;
        return 1;
    }
    ld_i(&whole);
    ld_i(&by);
    f_div();
    store(r);
    return 1;
}

/* ================= functions, with 64 bits =================
 * They work on ST0 and leave the result there. What fm_card_func() lets through
 * needs no other checks here: angles below 2^27, logarithms of numbers above 0,
 * ASIN and ACOS of numbers between -1 and 1. */

static const Dbl a_half = { 0, 0x3FE00000UL };
/* 32, 32 and 64 bits of pi/2, and 48 and 64 of ln 2: a whole number times one
 * of the short parts is exact. */
static const Ext half_pi[3] = {
    { 0, 0xC90FDAA2UL, 0x3FFF },
    { 0, 0x85A308D3UL, 0x3FDD },
    { 0x1B839A25UL, 0x98CC5170UL, 0x3FBA }
};
static const Ext whole_half_pi = { 0x2168C235UL, 0xC90FDAA2UL, 0x3FFF };
static const Ext two_by_pi = { 0x4E44152AUL, 0xA2F9836EUL, 0x3FFE };
static const Ext ln_2[2] = {
    { 0xD1CF0000UL, 0xB17217F7UL, 0x3FFE },
    { 0x673007E6UL, 0xF35793C7UL, 0x3FCD }
};
static const Ext log2_e = { 0x5C17F0BCUL, 0xB8AA3B29UL, 0x3FFF };

/* ST0 less n times a number in parts, n being the whole number nearest to
 * ST0 times `by`; n is left in `whole`. */
static void reduce(const Ext *by, const Ext *part, int parts)
{
    f_dup();
    ld_t(by);
    f_mul();
    st_i(&whole);
    for (; parts > 0; parts--, part++) {
        ld_i(&whole);
        ld_t(part);
        f_mul();
        f_sub();
    }
}

static Ext tan_y, tan_x;        /* y / x = tan(|angle| / 2) */

static void product(const Ext *a, const Ext *b)
{
    ld_t(a);
    ld_t(b);
    f_mul();
}

/* The sine (quadrant 0), or the cosine (1) and so on of the angle in ST0. By
 * the tangent of half the angle, which is never near the limit of FPTAN. */
static int half_angle(void)
{
    int neg;

    reduce(&two_by_pi, half_pi, 3);
    neg = sign() < 0;
    f_abs();
    mul_d(&a_half);
    f_ptan();
    st_t(&tan_x);
    st_t(&tan_y);
    if (neg)
        tan_y.e |= 0x8000U;
    return (int)(whole & 3);
}

static void sine_part(void)     /* 2 x y */
{
    product(&tan_x, &tan_y);
    f_dup();
    f_add();
}

static void cosine_part(void)   /* x^2 - y^2 */
{
    product(&tan_x, &tan_x);
    product(&tan_y, &tan_y);
    f_sub();
}

static void circle(int quadrant)
{
    quadrant += half_angle();
    if (quadrant & 1)
        cosine_part();
    else
        sine_part();
    product(&tan_x, &tan_x);
    product(&tan_y, &tan_y);
    f_add();
    f_div();
    if (quadrant & 2)
        f_neg();
}

static void x_sin(void)
{
    circle(0);
}

static void x_cos(void)
{
    circle(1);
}

static void x_tan(void)
{
    if (half_angle() & 1) {
        cosine_part();
        sine_part();
        f_neg();
    } else {
        sine_part();
        cosine_part();
    }
    f_div();
}

/* The angle whose tangent is ST1 / ST0, neither below 0, not both 0. */
static void angle(void)
{
    int s;

    f_over();
    f_over();
    f_sub();
    s = sign();
    f_drop();
    if (s < 0) {
        f_patan();
    } else if (s == 0) {
        f_drop();
        f_drop();
        ld_t(&whole_half_pi);
        mul_d(&a_half);
    } else {
        f_swap();
        f_patan();
        ld_t(&whole_half_pi);
        f_swap();
        f_sub();
    }
}

static void x_atan(void)
{
    const int neg = sign() < 0;

    f_abs();
    f_one();
    angle();
    if (neg)
        f_neg();
}

/* 1 - ST0 and 1 + ST0 in the place of ST0. */
static void one_less(void)
{
    f_one();
    f_swap();
    f_sub();
}

static void one_more(void)
{
    f_one();
    f_add();
}

static void x_asin(void)
{
    const int neg = sign() < 0;

    f_abs();
    f_dup();
    one_less();
    f_over();
    one_more();
    f_mul();
    f_sqrt();
    angle();
    if (neg)
        f_neg();
}

static void x_acos(void)
{
    f_dup();
    one_less();
    f_sqrt();
    f_swap();
    one_more();
    f_sqrt();
    angle();
    f_dup();
    f_add();
}

/* 2 to the power of whole + ST0, where ST0 is 1/2 at most, or a trifle more by
 * rounding. */
static void power_of_2(void)
{
    int neg = sign() < 0, over;

    f_abs();
    f_dup();
    sub_d(&a_half);
    over = sign() > 0;
    f_drop();
    if (over) {
        one_less();
        whole += neg ? -1 : 1;
        neg = !neg;
    }
    f_2xm1();
    one_more();
    if (neg) {
        f_one();
        f_swap();
        f_div();
    }
    ld_i(&whole);
    f_swap();
    f_scale();
    f_swap();
    f_drop();
}

/* 1 if ST0 is 2^13 or more, up or down: 2 to that power is infinite or 0 as a
 * double, and that is put in its place. */
static int huge_power(void)
{
    f_dup();
    st_t(&ext);
    if ((ext.e & 0x7FFF) < 0x3FFF + 13)
        return 0;
    f_drop();
    whole = ext.e & 0x8000U ? -8192 : 8192;
    ld_i(&whole);
    f_one();
    f_scale();
    f_swap();
    f_drop();
    return 1;
}

static void x_exp(void)
{
    if (huge_power())
        return;
    reduce(&log2_e, ln_2, 2);
    ld_t(&log2_e);
    f_mul();
    power_of_2();
}

/* ST1 times the logarithm of ST0 to base 2. */
static void times_log2(void)
{
    static const Dbl quarter = { 0, 0x3FD00000UL };
    int off_one;

    f_dup();
    f_one();
    f_sub();
    f_dup();
    f_abs();
    sub_d(&quarter);
    off_one = sign() >= 0;
    f_drop();
    if (off_one) {
        f_drop();
        f_yl2x();
    } else {
        f_swap();
        f_drop();
        f_yl2xp1();
    }
}

static void x_ln(void)
{
    f_ln2();
    f_swap();
    times_log2();
}

static void x_log10(void)
{
    f_log2();
    f_swap();
    times_log2();
}

/* The functions of FmArith, in the order of FM_SIN ... */
#define MONADIC(name, op) \
static void name(FmNum *r, const FmNum *a) \
{ \
    WIDE; \
    load(a); \
    op(); \
    store(r); \
}
MONADIC(u_sin, x_sin)
MONADIC(u_cos, x_cos)
MONADIC(u_tan, x_tan)
MONADIC(u_atan, x_atan)
MONADIC(u_exp, x_exp)
MONADIC(u_ln, x_ln)
MONADIC(u_log10, x_log10)
MONADIC(u_asin, x_asin)
MONADIC(u_acos, x_acos)

static void u_power(FmNum *r, const FmNum *a, const FmNum *b)
{
    WIDE;
    load(b);
    load(a);
    times_log2();
    if (!huge_power()) {
        f_dup();
        st_i(&whole);
        ld_i(&whole);
        f_sub();
        power_of_2();
    }
    store(r);
}

/* ================= FmX ================= */

static void load_x(const FmX *a)
{
    ext.hi = a->hi;
    ext.lo = a->lo;
    ext.e = 0;
    if (a->hi)
        ext.e = (u16)((u16)(a->e + 0x3FFF) | (a->neg ? 0x8000U : 0));
    ld_t(&ext);
}

static void store_x(FmX *r)
{
    st_t(&ext);
    r->hi = ext.hi;
    r->lo = ext.lo;
    r->e = 0;
    r->neg = 0;
    if (ext.hi) {
        r->e = (i16)((ext.e & 0x7FFF) - 0x3FFF);
        r->neg = (u8)(ext.e >> 15);
    }
}

#define DYADIC_X(name, op) \
static void name(FmX *r, const FmX *a, const FmX *b) \
{ \
    WIDE; \
    load_x(a); \
    load_x(b); \
    op(); \
    store_x(r); \
}
#define MONADIC_X(name, op) \
static void name(FmX *r, const FmX *a) \
{ \
    WIDE; \
    load_x(a); \
    op(); \
    store_x(r); \
}
DYADIC_X(w_add, f_add)
DYADIC_X(w_sub, f_sub)
DYADIC_X(w_mul, f_mul)
DYADIC_X(w_div, f_div)
MONADIC_X(w_atan, x_atan)
MONADIC_X(w_exp, x_exp)
MONADIC_X(w_ln, x_ln)

/* ================= the unit ================= */

static const FmUnitFn funcs[FM_FUNCS] = {
    u_sin, u_cos, u_tan, u_atan, u_exp, u_ln, u_log10, u_asin, u_acos
};
static const FmWide wide_ops = {
    w_add, w_sub, w_mul, w_div, w_atan, w_exp, w_ln
};
static const FmArith x87 = {
    u_add, u_sub, u_mul, u_div, u_sqrt, u_sum_set, u_sum_add, u_sum_get,
    funcs, u_power, u_value, u_round, &wide_ops
};

#endif
