/* fmx.c -- arithmetic with 64 bits of precision and the elementary functions.
 *
 * Everything is integer work, so results are the same on all machines. The
 * series run in 64-bit fractions; their error is a few units of 2^-63, which
 * after rounding to a double leaves less than one unit in the last place
 * (measured: see formula.md, "Accuracy"). */
#include "form_int.h"

#define TOPBIT 0x80000000UL

const FmX fx_one = { TOPBIT, 0, 0, 0 };
const FmX fx_pi = { 0xC90FDAA2UL, 0x2168C235UL, 1, 0 };
const FmX fx_half_pi = { 0xC90FDAA2UL, 0x2168C235UL, 0, 0 };
const FmX fx_ln10 = { 0x935D8DDDUL, 0xAAA8AC17UL, 1, 0 };
static const FmX ln2 = { 0xB17217F7UL, 0xD1CF79ACUL, -1, 0 };

/* a * b in 64 bits. */
void fx_mul32(u32 a, u32 b, u32 *hi, u32 *lo)
{
    u16 a1 = (u16)(a >> 16), a0 = (u16)a, b1 = (u16)(b >> 16), b0 = (u16)b;
    u32 l = (u32)a0 * b0, h = (u32)a1 * b1, m = (u32)a1 * b0;
    u32 n = (u32)a0 * b1;

    m += n;
    if (m < n)
        h += 0x10000UL;
    n = m << 16;
    l += n;
    if (l < n)
        h++;
    *hi = h + (m >> 16);
    *lo = l;
}

/* The upper 64 bits of a 128-bit product, at most 2 too small. */
static void mulhi(u32 a1, u32 a0, u32 b1, u32 b0, u32 *hi, u32 *lo)
{
    u32 h, l, x, y, m = 0;

    fx_mul32(a1, b1, &h, &l);
    if (b0) {
        fx_mul32(a1, b0, &x, &m);
        l += x;
        if (l < x)
            h++;
    }
    if (a0) {
        fx_mul32(a0, b1, &x, &y);
        l += x;
        if (l < x)
            h++;
        m += y;
        if (m < y && ++l == 0)
            h++;
    }
    *hi = h;
    *lo = l;
}

int fx_norm(FmX *r)
{
    if (r->hi == 0) {
        if (r->lo == 0) {
            r->e = 0;
            r->neg = 0;
            return 0;
        }
        r->hi = r->lo;
        r->lo = 0;
        r->e = (i16)(r->e - 32);
    }
    while (!(r->hi & 0xFF000000UL)) {
        r->hi = (r->hi << 8) | (r->lo >> 24);
        r->lo <<= 8;
        r->e = (i16)(r->e - 8);
    }
    while (!(r->hi & TOPBIT)) {
        r->hi = (r->hi << 1) | (r->lo >> 31);
        r->lo <<= 1;
        r->e--;
    }
    return 1;
}

void fx_from(FmX *r, const FmNum *a)
{
    if (a->hi == 0) {
        r->hi = r->lo = 0;
        r->e = 0;
        r->neg = 0;
        return;
    }
    r->neg = (u8)(a->hi >> 31);
    r->e = (i16)(((u16)(a->hi >> 20) & 0x7FF) - 1023);
    r->hi = TOPBIT | (a->hi << 11) | (a->lo >> 21);
    r->lo = a->lo << 11;
}

int fx_to(FmNum *r, const FmX *a)
{
    if (a->hi == 0) {
        *r = fm_zero;
        return 0;
    }
    return fm_round_to(r, a->neg, a->e, a->hi, a->lo, 0);
}

void fx_int(FmX *r, i32 v)
{
    r->neg = (u8)(v < 0);
    r->hi = v < 0 ? 0 - (u32)v : (u32)v;
    r->lo = 0;
    r->e = 31;
    fx_norm(r);
}

/* hi:lo >>= n for n < 64. */
static void shift_right(u32 *hi, u32 *lo, u16 n)
{
    if (n >= 32) {
        *lo = *hi;
        *hi = 0;
        n = (u16)(n - 32);
    }
    if (n) {
        *lo = (*lo >> n) | (*hi << (32 - n));
        *hi >>= n;
    }
}

void fx_add(FmX *r, const FmX *a, const FmX *b)
{
    FmX x;
    u32 hi, lo, t;
    u16 d;

    if (fm_wide) {
        fm_wide->add(r, a, b);
        return;
    }
    if (a->hi == 0 || b->hi == 0) {
        *r = a->hi == 0 ? *b : *a;
        return;
    }
    if (a->e < b->e || (a->e == b->e &&
        (a->hi < b->hi || (a->hi == b->hi && a->lo < b->lo)))) {
        const FmX *s = a;

        a = b;
        b = s;
    }
    d = (u16)(a->e - b->e);
    x = *a;
    if (d < 64) {
        hi = b->hi;
        lo = b->lo;
        shift_right(&hi, &lo, d);
        if (a->neg == b->neg) {
            x.lo += lo;
            t = x.lo < lo;
            x.hi += hi;
            d = (u16)(x.hi < hi);
            x.hi += t;
            if (d || (t && x.hi == 0)) {
                x.lo = (x.lo >> 1) | (x.hi << 31);
                x.hi = (x.hi >> 1) | TOPBIT;
                x.e++;
            }
        } else {
            t = x.lo;
            x.lo -= lo;
            x.hi -= hi;
            if (t < lo)
                x.hi--;
            fx_norm(&x);
        }
    }
    *r = x;
}

void fx_sub(FmX *r, const FmX *a, const FmX *b)
{
    FmX x;

    if (fm_wide) {
        fm_wide->sub(r, a, b);
        return;
    }
    x = *b;
    x.neg ^= 1;
    fx_add(r, a, &x);
}

void fx_mul(FmX *r, const FmX *a, const FmX *b)
{
    u8 neg = (u8)(a->neg ^ b->neg);
    i16 e = (i16)(a->e + b->e + 1);
    u32 hi, lo;

    if (a->hi == 0 || b->hi == 0) {
        *r = a->hi == 0 ? *a : *b;
        return;
    }
    if (fm_wide) {
        fm_wide->mul(r, a, b);
        return;
    }
    mulhi(a->hi, a->lo, b->hi, b->lo, &hi, &lo);
    if (!(hi & TOPBIT)) {
        hi = (hi << 1) | (lo >> 31);
        lo <<= 1;
        e--;
    }
    r->hi = hi;
    r->lo = lo;
    r->e = e;
    r->neg = neg;
}

int fx_div(FmX *r, const FmX *a, const FmX *b)
{
    u32 q[2], n1 = a->hi, n0 = a->lo;
    i16 e = (i16)(a->e - b->e);
    u8 neg = (u8)(a->neg ^ b->neg);

    if (b->hi == 0)
        return FME_DIV0;
    if (n1 == 0) {
        *r = *a;
        return 0;
    }
    if (fm_wide) {
        fm_wide->div(r, a, b);
        return 0;
    }
    if (n1 < b->hi || (n1 == b->hi && n0 < b->lo)) {
        fm_quot(n1, n0, b->hi, b->lo, q);   /* its top bit is set */
        r->hi = q[0];
        r->lo = q[1];
        e--;
    } else {                                /* 1 and a fraction */
        n1 -= b->hi + (n0 < b->lo);
        n0 -= b->lo;
        fm_quot(n1, n0, b->hi, b->lo, q);
        r->hi = TOPBIT | (q[0] >> 1);
        r->lo = (q[0] << 31) | (q[1] >> 1);
    }
    r->e = e;
    r->neg = neg;
    return 0;
}

/* a as a fraction of 1: hi:lo / 2^64. a < 1. */
static void fraction(const FmX *a, u32 *hi, u32 *lo)
{
    *hi = a->hi;
    *lo = a->lo;
    if (a->e < -64)
        *hi = *lo = 0;
    else if (a->e < -1)
        shift_right(hi, lo, (u16)(-1 - a->e));
}

/* The nearest whole number; |a| < 2^30. */
static i32 nearest(const FmX *a)
{
    u32 u;

    if (a->hi == 0 || a->e < -1)
        return 0;
    if (a->e == -1)
        u = 1;
    else
        u = ((a->hi >> (30 - a->e)) + 1) >> 1;
    return a->neg ? -(i32)u : (i32)u;
}

/* 1/n! for n = 2..21, of 2^64. */
static const u32 inv_fact[20][2] = {
    { 0x80000000UL, 0x00000000UL },
    { 0x2AAAAAAAUL, 0xAAAAAAABUL },
    { 0x0AAAAAAAUL, 0xAAAAAAABUL },
    { 0x02222222UL, 0x22222222UL },
    { 0x005B05B0UL, 0x5B05B05BUL },
    { 0x000D00D0UL, 0x0D00D00DUL },
    { 0x0001A01AUL, 0x01A01A02UL },
    { 0x00002E3BUL, 0xC74AAD8EUL },
    { 0x0000049FUL, 0x93EDDE28UL },
    { 0x0000006BUL, 0x99159FD5UL },
    { 0x00000008UL, 0xF76C77FCUL },
    { 0x00000000UL, 0xB092309DUL },
    { 0x00000000UL, 0x0C9CBA54UL },
    { 0x00000000UL, 0x00D73F9FUL },
    { 0x00000000UL, 0x000D73FAUL },
    { 0x00000000UL, 0x0000CA96UL },
    { 0x00000000UL, 0x00000B41UL },
    { 0x00000000UL, 0x00000098UL },
    { 0x00000000UL, 0x00000008UL },
    { 0x00000000UL, 0x00000000UL }
};

/* 1/(2n+1) for n = 1..17, of 2^64. */
static const u32 inv_odd[17][2] = {
    { 0x55555555UL, 0x55555555UL },
    { 0x33333333UL, 0x33333333UL },
    { 0x24924924UL, 0x92492492UL },
    { 0x1C71C71CUL, 0x71C71C72UL },
    { 0x1745D174UL, 0x5D1745D1UL },
    { 0x13B13B13UL, 0xB13B13B1UL },
    { 0x11111111UL, 0x11111111UL },
    { 0x0F0F0F0FUL, 0x0F0F0F0FUL },
    { 0x0D79435EUL, 0x50D79436UL },
    { 0x0C30C30CUL, 0x30C30C31UL },
    { 0x0B21642CUL, 0x8590B216UL },
    { 0x0A3D70A3UL, 0xD70A3D71UL },
    { 0x097B425EUL, 0xD097B426UL },
    { 0x08D3DCB0UL, 0x8D3DCB09UL },
    { 0x08421084UL, 0x21084211UL },
    { 0x07C1F07CUL, 0x1F07C1F0UL },
    { 0x07507507UL, 0x50750750UL }
};

/* e^x = 2^k * e^r with 0 <= r < ln 2. */
int fx_exp(FmX *r, const FmX *x)
{
    /* ln 2 in two parts; the first has 32 bits, so that k times it is exact */
    static const FmX part1 = { 0xB17217F7UL, 0, -1, 0 };
    static const FmX part2 = { 0xD1CF79ABUL, 0xC9E3B398UL, -33, 0 };
    static const FmX inv_ln2 = { 0xB8AA3B29UL, 0x5C17F0BCUL, 0, 0 };
    FmX t, k;
    u32 zh, zl, ph, pl;
    i32 n;
    i16 i;

    if (x->hi == 0 || x->e < -66) {
        *r = fx_one;
        return 0;
    }
    if (x->e > 10) {
        if (!x->neg)
            return FME_NUM;
        r->hi = r->lo = 0;
        r->e = 0;
        r->neg = 0;
        return 0;
    }
    if (fm_wide) {
        fm_wide->exp(r, x);
        return 0;
    }
    fx_mul(&t, x, &inv_ln2);
    n = nearest(&t);
    fx_int(&k, n);
    fx_mul(&t, &k, &part1);
    fx_sub(&t, x, &t);
    fx_mul(&k, &k, &part2);
    fx_sub(&t, &t, &k);
    if (t.neg) {
        fx_add(&t, &t, &ln2);
        n--;
    }
    fraction(&t, &zh, &zl);
    /* 1 + z(1 + z(1/2! + z(1/3! + ...))) */
    ph = inv_fact[19][0];
    pl = inv_fact[19][1];
    for (i = 18; i >= 0; i--) {
        mulhi(ph, pl, zh, zl, &ph, &pl);
        pl += inv_fact[i][1];
        ph += inv_fact[i][0] + (pl < inv_fact[i][1]);
    }
    /* p = (e^z - 1 - z) / z^2, below 1; twice more */
    mulhi(ph, pl, zh, zl, &ph, &pl);
    mulhi(ph, pl, zh, zl, &ph, &pl);
    pl += zl;
    zh += pl < zl;              /* z < ln 2: no overflow */
    ph += zh;
    r->hi = TOPBIT | (ph >> 1);
    r->lo = (ph << 31) | (pl >> 1);
    r->e = (i16)n;
    r->neg = 0;
    return 0;
}

/* The sum t(1 +- z/3 + z^2/5 +- ...), z = t^2: atanh for sign 0, atan for 1.
 * t is below 0.27. */
static void odd_series(FmX *r, const FmX *t, int alternate)
{
    FmX z, s;
    u32 zh, zl, l;
    i16 i = 16;

    fx_mul(&z, t, t);
    if (z.hi == 0 || z.e < -66) {
        *r = *t;
        return;
    }
    fraction(&z, &zh, &zl);
    while (i > 1 && z.e * i < -72)      /* small t: fewer terms */
        i--;
    s.hi = inv_odd[i][0];
    s.lo = inv_odd[i][1];
    while (--i >= 0) {
        mulhi(s.hi, s.lo, zh, zl, &s.hi, &s.lo);
        l = inv_odd[i][1];
        if (alternate) {
            s.hi = inv_odd[i][0] - s.hi - (l < s.lo);
            s.lo = l - s.lo;
        } else {
            s.lo += l;
            s.hi += inv_odd[i][0] + (s.lo < l);
        }
    }
    s.e = -1;                   /* a fraction; now t + t z s */
    s.neg = (u8)alternate;
    fx_norm(&s);
    fx_mul(&s, &s, &z);
    fx_mul(&s, &s, t);
    fx_add(r, t, &s);
}

/* ln(m * 2^e) = e ln 2 + 2 atanh((m-1)/(m+1)), sqrt(1/2) < m < sqrt(2). */
int fx_ln(FmX *r, const FmX *x)
{
    FmX m = *x, a, b;
    i16 e = x->e;

    if (x->hi == 0 || x->neg)
        return FME_NUM;
    if (fm_wide) {
        fm_wide->ln(r, x);
        return 0;
    }
    m.e = 0;
    if (m.hi > 0xB504F333UL) {
        m.e = -1;
        e++;
    }
    fx_sub(&a, &m, &fx_one);
    if (a.hi == 0) {
        *r = a;
    } else {
        fx_add(&b, &m, &fx_one);
        fx_div(&a, &a, &b);
        odd_series(r, &a, 0);
        r->e++;
    }
    if (e) {
        fx_int(&b, e);
        fx_mul(&b, &b, &ln2);
        fx_add(r, r, &b);
    }
    return 0;
}

/* The error grows with n: about n units of 2^-63. */
int fx_powi(FmX *r, const FmX *x, i32 n)
{
    FmX b = *x, p = fx_one;
    u32 k = n < 0 ? 0 - (u32)n : (u32)n;

    if (b.hi == 0) {
        if (n <= 0)
            return n < 0 ? FME_DIV0 : FME_NUM;
        *r = b;
        return 0;
    }
    if (b.hi == TOPBIT && b.lo == 0 && k < 65536UL) {   /* a power of two */
        i32 e = (i32)b.e * n;

        if (e > 1100)
            return FME_NUM;
        p.e = (i16)(e < -1100 ? -1100 : e);
        p.neg = (u8)(b.neg & k);
        *r = p;
        return 0;
    }
    for (;;) {
        if (k & 1)
            fx_mul(&p, &p, &b);
        k >>= 1;
        if (k == 0)
            break;
        fx_mul(&b, &b, &b);
        if (b.e > 2100 || b.e < -2100) {    /* all that follows is larger */
            if ((b.e > 0) == (n > 0))
                return FME_NUM;
            r->hi = r->lo = 0;
            r->e = 0;
            r->neg = 0;
            return 0;
        }
    }
    if (n < 0)
        fx_div(&p, &fx_one, &p);
    *r = p;
    return 0;
}

int fx_pow(FmX *r, const FmX *x, const FmX *y)
{
    FmX t, base = *x;
    FmNum n;
    i32 v;
    int rc;

    rc = fx_to(&n, y);
    if (rc)
        return rc;
    rc = fm_to_i32(&n, &v);
    if (rc == FM_EXACT && v < 65536L && v > -65536L &&
        ((v <= FM_POWI && v >= -FM_POWI) || (x->hi == TOPBIT && x->lo == 0)))
        return fx_powi(r, x, v);
    if (x->hi == 0) {
        if (y->neg)
            return FME_DIV0;
        *r = *x;
        return 0;
    }
    if (x->neg) {               /* only a whole exponent makes sense */
        FmNum w;

        fm_floor(&w, &n);
        if (fm_cmp(&w, &n) != 0)
            return FME_NUM;
        base.neg = 0;
    }
    fx_ln(&t, &base);
    fx_mul(&t, &t, y);
    rc = fx_exp(r, &t);
    if (rc == 0 && x->neg && r->hi != 0) {
        /* odd exponents have their last whole bit set */
        i16 e = (i16)(y->e);

        if (e < 32)
            r->neg = (u8)(y->hi >> (31 - e) & 1);
        else if (e < 64)
            r->neg = (u8)(y->lo >> (63 - e) & 1);
    }
    return rc;
}

/* The series of sine and cosine of a fraction below 0.79; z = its square. */
static void circle_series(u32 zh, u32 zl, int first, u32 *hi, u32 *lo)
{
    u32 ph = 0, pl = 0, l;
    i16 i;

    /* 1/first! - z/(first+2)! + ... */
    for (i = (i16)(first + 16); i >= first; i = (i16)(i - 2)) {
        mulhi(ph, pl, zh, zl, &ph, &pl);
        l = inv_fact[i - 2][1];
        ph = inv_fact[i - 2][0] - ph - (l < pl);
        pl = l - pl;
    }
    *hi = ph;
    *lo = pl;
}

int fx_sincos(FmX *s, FmX *c, const FmX *x)
{
    /* pi/2 in three parts of 32, 32 and 64 bits */
    static const FmX part1 = { 0xC90FDAA2UL, 0, 0, 0 };
    static const FmX part2 = { 0x85A308D3UL, 0, -34, 0 };
    static const FmX part3 = { 0x98CC5170UL, 0x1B839A25UL, -69, 0 };
    static const FmX two_by_pi = { 0xA2F9836EUL, 0x4E44152AUL, -1, 0 };
    FmX t, k, z, sine, cosine;
    u32 zh, zl;
    i32 n = 0;

    if (x->hi != 0 && x->e >= 27)
        return FME_NUM;
    t = *x;
    if (x->hi != 0 && x->e >= -1) {
        fx_mul(&k, x, &two_by_pi);
        n = nearest(&k);
        if (n) {
            fx_int(&k, n);
            fx_mul(&z, &k, &part1);
            fx_sub(&t, &t, &z);
            fx_mul(&z, &k, &part2);
            fx_sub(&t, &t, &z);
            fx_mul(&z, &k, &part3);
            fx_sub(&t, &t, &z);
        }
    }
    if (t.hi == 0 || t.e < -33) {
        sine = t;
        cosine = fx_one;
    } else {
        FmX q;

        fx_mul(&q, &t, &t);
        fraction(&q, &zh, &zl);
        circle_series(zh, zl, 3, &z.hi, &z.lo);     /* sin t = t - t q z */
        z.e = -1;
        z.neg = 1;
        fx_norm(&z);
        fx_mul(&z, &z, &q);
        fx_mul(&z, &z, &t);
        fx_add(&sine, &t, &z);
        circle_series(zh, zl, 2, &z.hi, &z.lo);     /* cos t = 1 - q z */
        z.e = -1;
        z.neg = 1;
        fx_norm(&z);
        fx_mul(&z, &z, &q);
        fx_add(&cosine, &fx_one, &z);
    }
    n &= 3;
    *s = n & 1 ? cosine : sine;
    *c = n & 1 ? sine : cosine;
    if (s->hi && (n & 2))
        s->neg ^= 1;
    if (c->hi && (n == 1 || n == 2))
        c->neg ^= 1;
    return 0;
}

void fx_atan(FmX *r, const FmX *x)
{
    static const FmX sixth = { 0x860A91C1UL, 0x6B9B2C23UL, -1, 0 };
    static const FmX root3 = { 0xDDB3D742UL, 0xC265539EUL, 0, 0 };
    FmX t = *x, a, b;
    int invert = 0, shift = 0;

    if (t.hi == 0) {
        *r = t;
        return;
    }
    if (fm_wide) {
        fm_wide->atan(r, x);
        return;
    }
    t.neg = 0;
    if (t.e >= 0) {             /* above 1: pi/2 - atan(1/x) */
        fx_div(&t, &fx_one, &t);
        invert = 1;
    }
    if (t.e >= -1 || (t.e == -2 && t.hi > 0x8930A2F4UL)) {  /* > tan 15deg */
        fx_mul(&a, &t, &root3);
        fx_sub(&a, &a, &fx_one);
        fx_add(&b, &t, &root3);
        fx_div(&t, &a, &b);
        shift = 1;
    }
    odd_series(&a, &t, 1);
    if (shift)
        fx_add(&a, &a, &sixth);
    if (invert)
        fx_sub(&a, &fx_half_pi, &a);
    a.neg = x->neg;
    *r = a;
}

/* Correctly rounded: 55 bits of the root one by one, and the remainder. */
int fm_sqrt(FmNum *r, const FmNum *x)
{
    FmX a;
    u32 rh = 0, rl = 0, qh = 0, ql = 0, th, tl;
    u8 i;
    i16 e;

    fx_from(&a, x);
    if (a.hi == 0) {
        *r = fm_zero;
        return 0;
    }
    if (a.neg)
        return FME_NUM;
    if (fm_unit) {
        fm_unit->sqrt(r, x);
        return 0;
    }
    e = a.e;
    if (e & 1)
        e--;                    /* a.hi:a.lo is worth [2, 4) */
    else
        shift_right(&a.hi, &a.lo, 1);
    for (i = 0; i < 55; i++) {
        /* two bits of a come to the remainder */
        rh = (rh << 2) | (rl >> 30);
        rl = (rl << 2) | (a.hi >> 30);
        a.hi = (a.hi << 2) | (a.lo >> 30);
        a.lo <<= 2;
        th = (qh << 2) | (ql >> 30);
        tl = (ql << 2) | 1;
        qh = (qh << 1) | (ql >> 31);
        ql <<= 1;
        if (rh > th || (rh == th && rl >= tl)) {
            rh -= th + (rl < tl);
            rl -= tl;
            ql |= 1;
        }
    }
    /* 55 bits: 1.xxx with bit 54 on top */
    qh = (qh << 9) | (ql >> 23);
    ql <<= 9;
    return fm_round_to(r, 0, (i16)(e / 2), qh, ql, (rh | rl) != 0);
}

void fm_floor(FmNum *r, const FmNum *a)
{
    i16 e = (i16)(((u16)(a->hi >> 20) & 0x7FF) - 1023);
    u32 cut;
    FmNum t = *a;

    if (a->hi == 0 || e >= 52) {
        *r = *a;
        return;
    }
    if (e < 0) {
        fm_from_i32(r, a->hi & TOPBIT ? -1 : 0);
        return;
    }
    if (e < 20) {
        t.hi &= ~((1UL << (20 - e)) - 1);
        t.lo = 0;
    } else {
        cut = e == 20 ? 0xFFFFFFFFUL : (1UL << (52 - e)) - 1;
        t.lo &= ~cut;
    }
    if ((a->hi & TOPBIT) && fm_cmp(&t, a) != 0) {
        FmNum minus;

        fm_from_i32(&minus, -1);
        fm_add(&t, &t, &minus);
    }
    *r = t;
}
