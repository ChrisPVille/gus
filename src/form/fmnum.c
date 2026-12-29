/* fmnum.c -- IEEE double arithmetic in integers.
 *
 * The numbers of the formula core are IEEE 754 doubles held as two 32-bit
 * words. Neither base machine has an FPU, and this code beats the compilers'
 * own routines on the 68010 (docs/formats/formula.md, "Numbers"); it also
 * gives the same bits everywhere, whatever the compiler does with a double.
 *
 * Departures from the standard: no infinities and no NaNs (the operation
 * fails with FME_NUM instead), no subnormals and no negative zero (the result
 * is 0). Rounding is to nearest, ties to even. */
#include "form_int.h"

/* A recalculation spends its time in this file and a few others, which are
 * compiled for speed. The options left out use more registers than there
 * are. */
#if defined(__GNUC__) && defined(__m68k__)
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc")
#endif

#define TOP 0x00100000UL            /* the hidden bit, in the high word */
#define SIGN 0x80000000UL
#define EXPO(hi) ((i16)((u16)((hi) >> 16) >> 4 & 0x7FF))
#define FRAC(hi) (((hi) & (TOP - 1)) | TOP)

/* Whether a unit's result needs no second look: it is neither 0 nor infinite,
 * and above the smallest normal numbers. Below these a unit may round twice
 * and arrive at the smallest one where the rules say 0. Sums and differences
 * are exact down there. */
#define PLAIN(hi) ((u16)(((u16)((hi) >> 16) & 0x7FFF) - 0x0020) < 0x7FD0)

#define FM_ULPS 4                    /* what 15 digits do not show */

const FmNum fm_zero = { 0, 0 };
const FmNum fm_one = { 0x3FF00000UL, 0 };

int fm_unit_result(FmNum *r)
{
    i16 e = EXPO(r->hi);

    if (e == 0x7FF)
        return FME_NUM;
    if (e == 0)
        r->hi = r->lo = 0;
    return 0;
}

/* Rounds hi:lo with the bits below them in ext, of the binary exponent e,
 * and stores it. The hidden bit is set. */
static int finish(FmNum *r, u32 sign, i16 e, u32 hi, u32 lo, u32 ext)
{
    if (ext & SIGN) {
        if ((ext << 1) != 0 || (lo & 1)) {
            if (++lo == 0 && (++hi & (TOP << 1))) {
                hi >>= 1;           /* lo is 0 */
                e++;
            }
        }
    }
    if (e <= 0) {
        r->hi = r->lo = 0;
        return 0;
    }
    if (e >= 0x7FF)
        return FME_NUM;
    r->hi = sign | ((u32)(u16)(e << 4) << 16) | (hi & (TOP - 1));
    r->lo = lo;
    return 0;
}

/* a + b, b's sign turned if flip is SIGN. */
static int add(FmNum *r, const FmNum *a, const FmNum *b, u32 flip)
{
    u32 ah = a->hi, al = a->lo, bh = b->hi ^ flip, bl = b->lo;
    u32 ext, sign, t;
    i16 e, d;

    e = EXPO(ah);
    d = EXPO(bh);
    if (d == 0) {
        *r = *a;
        return 0;
    }
    if (e == 0) {
        r->hi = bh;
        r->lo = bl;
        return 0;
    }
    d = (i16)(e - d);
    if (d < 0 || (d == 0 && ((ah & ~SIGN) < (bh & ~SIGN) ||
        (((ah ^ bh) << 1) == 0 && al < bl)))) {
        t = ah; ah = bh; bh = t;
        t = al; al = bl; bl = t;
        e = (i16)(e - d);
        d = (i16)-d;
    }
    sign = ah & SIGN;               /* now |a| >= |b| */
    flip = (ah ^ bh) & SIGN;
    ah = FRAC(ah);
    bh = FRAC(bh);
    ext = 0;
    if (d >= 32) {
        if (d > 55) {               /* b only shows that something is there */
            bh = bl = 0;
            ext = 1;
        } else {
            ext = bl;
            bl = bh;
            bh = 0;
            d = (i16)(d - 32);
            if (d) {
                t = ext << (32 - d);
                ext = (ext >> d) | (bl << (32 - d));
                if (t)
                    ext |= 1;
                bl >>= d;
            }
        }
    } else if (d >= 16) {           /* halves first: shifts cost by the bit */
        ext = bl << 16;
        bl = (bl >> 16) | (bh << 16);
        bh >>= 16;
        d = (i16)(d - 16);
        if (d) {
            t = ext << (32 - d);
            ext = (ext >> d) | (bl << (32 - d));
            if (t)
                ext |= 1;
            bl = (bl >> d) | (bh << (32 - d));
            bh >>= d;
        }
    } else if (d) {
        ext = bl << (32 - d);
        bl = (bl >> d) | (bh << (32 - d));
        bh >>= d;
    }
    if (!flip) {
        al += bl;
        ah += bh;
        if (al < bl)
            ah++;
        if (ah & (TOP << 1)) {
            ext = (ext >> 1) | (ext & 1);
            if (al & 1)
                ext |= SIGN;
            al >>= 1;
            if (ah & 1)
                al |= SIGN;
            ah >>= 1;
            e++;
        }
    } else {
        if (ext) {
            ext = 0 - ext;
            if (al-- == 0)
                ah--;
        }
        t = al;
        al -= bl;
        ah -= bh;
        if (t < bl)
            ah--;
        if (!(ah & TOP)) {
            if ((ah | al | ext) == 0) {
                r->hi = r->lo = 0;
                return 0;
            }
            while (!(ah & 0x1FF000UL)) {
                ah = (ah << 8) | (al >> 24);
                al = (al << 8) | (ext >> 24);
                ext <<= 8;
                e = (i16)(e - 8);
            }
            while (!(ah & TOP)) {
                ah <<= 1;
                if (al & SIGN)
                    ah++;
                al <<= 1;
                if (ext & SIGN)
                    al++;
                ext <<= 1;
                e--;
            }
        }
    }
    /* finish(), in line: this is the operation that sums are made of */
    if ((ext & SIGN) && ((ext << 1) != 0 || (al & 1)) && ++al == 0 &&
        (++ah & (TOP << 1))) {
        ah >>= 1;
        e++;
    }
    if (e <= 0) {
        r->hi = r->lo = 0;
        return 0;
    }
    if (e >= 0x7FF)
        return FME_NUM;
    r->hi = sign | ((u32)(u16)(e << 4) << 16) | (ah & (TOP - 1));
    r->lo = al;
    return 0;
}

int fm_add(FmNum *r, const FmNum *a, const FmNum *b)
{
    if (fm_unit) {
        fm_unit->add(r, a, b);
        return PLAIN(r->hi) ? 0 : fm_unit_result(r);
    }
    return add(r, a, b, 0);
}

int fm_sub(FmNum *r, const FmNum *a, const FmNum *b)
{
    if (b->hi == 0) {
        *r = *a;
        return 0;
    }
    if (fm_unit) {
        fm_unit->sub(r, a, b);
        return PLAIN(r->hi) ? 0 : fm_unit_result(r);
    }
    return add(r, a, b, SIGN);
}

/* Adds the product of x and y to the column sums lo and hi, which hold the
 * low and the high halves of up to 65,536 products. */
#define COLUMN(x, y) \
    (p = (u32)(x) * (y), lo += (u16)p, hi += p >> 16)
/* Takes 16 bits out of the column and goes on to the next one. */
#define SHIFT() (lo = (lo >> 16) + hi, hi = 0)

/* The hidden bit and the 15 below it, if a number has no more: whole numbers
 * up to 65,535 and their products with powers of two. */
#define IS_SHORT(a) ((a)->lo == 0 && ((u16)(a)->hi & 31) == 0)
#define SHORT(a) ((u16)((u16)((a)->hi >> 5) | 0x8000))

/* a * b for a short b: four products instead of up to 16. */
static int short_mul(FmNum *r, const FmNum *a, const FmNum *b)
{
    u16 m = SHORT(b), p0, p1;
    u32 t, hi, lo, sign = (a->hi ^ b->hi) & SIGN;
    i16 e = (i16)(EXPO(a->hi) + EXPO(b->hi) - 1023);

    if (a->lo) {
        t = (u32)(u16)a->lo * m;
        p0 = (u16)t;
        t = (t >> 16) + (u32)(u16)(a->lo >> 16) * m;
        p1 = (u16)t;
        t = (t >> 16) + (u32)(u16)a->hi * m;
    } else {
        p0 = p1 = 0;
        t = (u32)(u16)a->hi * m;
    }
    lo = (t << 16) | p1;
    hi = (t >> 16) + (u32)(u16)(((u16)(a->hi >> 16) & 15) | 16) * m;
    /* hi:lo:p0 has its top bit at 52 or 51 above p0 */
    if (hi & TOP) {
        e++;
    } else {
        hi = (hi << 1) | (lo >> 31);
        lo = (lo << 1) | (p0 >> 15);
        p0 = (u16)(p0 << 1);
    }
    return finish(r, sign, e, hi, lo, (u32)p0 << 16);
}

int fm_int_mul(FmNum *r, const FmNum *a, const FmNum *b)
{
    u16 a0, a1, a2, a3, b0, b1, b2, b3;
    u16 r2, r3, r4, r5;
    u32 p, lo, hi, sign, top, low, ext;
    u16 rest;
    i16 e;

    if (IS_SHORT(b))
        return short_mul(r, a, b);
    if (IS_SHORT(a))
        return short_mul(r, b, a);
    sign = (a->hi ^ b->hi) & SIGN;
    e = (i16)(EXPO(a->hi) + EXPO(b->hi) - 1023);
    top = FRAC(a->hi);
    a3 = (u16)(top >> 16);
    a2 = (u16)top;
    a1 = (u16)(a->lo >> 16);
    a0 = (u16)a->lo;
    top = FRAC(b->hi);
    b3 = (u16)(top >> 16);
    b2 = (u16)top;
    b1 = (u16)(b->lo >> 16);
    b0 = (u16)b->lo;
    lo = hi = 0;
    rest = 0;
    if (a->lo | b->lo) {            /* else the low columns are empty */
        if (a0 && b0) {
            COLUMN(a0, b0);
            rest = (u16)lo;
            SHIFT();
        }
        if (a0)
            COLUMN(a0, b1);
        if (b0)
            COLUMN(a1, b0);
        rest |= (u16)lo;
        SHIFT();
        if (a0)
            COLUMN(a0, b2);
        COLUMN(a1, b1);
        if (b0)
            COLUMN(a2, b0);
        r2 = (u16)lo;
        SHIFT();
        if (a0)
            COLUMN(a0, b3);
        COLUMN(a1, b2);
        COLUMN(a2, b1);
        if (b0)
            COLUMN(a3, b0);
        r3 = (u16)lo;
        SHIFT();
        COLUMN(a1, b3);
        COLUMN(a3, b1);
    } else {
        r2 = r3 = 0;
    }
    COLUMN(a2, b2);
    r4 = (u16)lo;
    SHIFT();
    COLUMN(a2, b3);
    COLUMN(a3, b2);
    r5 = (u16)lo;
    SHIFT();
    lo += (u32)a3 * b3;             /* 9 or 10 bits: 2^104 is bit 8 */
    /* The product is lo:r5:r4:r3:r2:rest; the hidden bit goes from bit 104
     * or 105 to bit 116, which is bit 20 of the high word. */
    top = (lo << 16) | r5;
    low = ((u32)r4 << 16) | r3;
    ext = ((u32)r2 << 16) | (rest ? 1 : 0);
    if (lo & 0x200) {
        e++;
        top = (top >> 5);
        lo = ((lo << 16) | r5) << 27;
        lo |= low >> 5;
        low = (low << 27) | (ext >> 5) | ((ext & 31) ? 1 : 0);
    } else {
        lo = (top << 28) | (low >> 4);
        top >>= 4;
        low = (low << 28) | (ext >> 4) | ((ext & 15) ? 1 : 0);
    }
    return finish(r, sign, e, top, lo, low);
}

int fm_mul(FmNum *r, const FmNum *a, const FmNum *b)
{
    FmNum t;

    if (a->hi == 0 || b->hi == 0) {
        r->hi = r->lo = 0;
        return 0;
    }
    if (fm_unit) {
        fm_unit->mul(&t, a, b);
        if (PLAIN(t.hi)) {
            *r = t;
            return 0;
        }
    }
    return fm_int_mul(r, a, b);
}

int fm_quot(u32 n1, u32 n0, u32 d1, u32 d0, u32 *q)
{
    u32 n2, p, t;               /* n2 holds 16 bits and a sign */
    u16 dh = (u16)(d1 >> 16), dl = (u16)d1, qd, k, inv, rest;

    if ((dl | d0) == 0) {       /* what is divided by is a small number */
        p = fm_divu(n1, dh);
        t = p << 16;
        p = fm_divu((p & 0xFFFF0000UL) | (n0 >> 16), dh);
        q[0] = t | (u16)p;
        p = fm_divu((p & 0xFFFF0000UL) | (u16)n0, dh);
        t = p << 16;
        p = fm_divu(p & 0xFFFF0000UL, dh);
        q[1] = t | (u16)p;
        return (p >> 16) != 0;
    }
    /* 2^32 / dh less 2^16: a 32-bit division is a slow library call, so there
     * is one and the digits come from multiplications (Moeller, Granlund). */
    inv = (u16)(0xFFFFFFFFUL / dh);
    q[0] = q[1] = 0;
    for (k = 0; k < 4 && (n1 | n0) != 0; k++) {
        /* n < d. The next 16 bits of n * 65536 / d. */
        if ((u16)(n1 >> 16) >= dh) {
            qd = 0xFFFF;
        } else {
            p = (u32)inv * (u16)(n1 >> 16) + n1;
            qd = (u16)((p >> 16) + 1);
            rest = (u16)((u16)n1 - (u16)((u32)qd * dh));
            if (rest > (u16)p) {
                qd--;
                rest = (u16)(rest + dh);
            }
            if (rest >= dh)
                qd++;
        }
        n2 = n1 >> 16;
        n1 = (n1 << 16) | (n0 >> 16);
        n0 <<= 16;
        /* n2:n1:n0 -= qd * d; it becomes negative when qd is too big */
        p = (u32)qd * (u16)d0;
        t = n0;
        n0 -= p;
        if (t < n0 && n1-- == 0)
            n2--;
        p = (u32)qd * (u16)(d0 >> 16);
        t = n0;
        n0 -= p << 16;
        p >>= 16;
        if (t < n0)
            p++;
        t = n1;
        n1 -= p;
        if (t < n1)
            n2--;
        p = (u32)qd * dl;
        t = n1;
        n1 -= p;
        if (t < n1)
            n2--;
        p = (u32)qd * dh;
        t = n1;
        n1 -= p << 16;
        n2 -= p >> 16;
        if (t < n1)
            n2--;
        while (n2 & SIGN) {
            qd--;
            t = n0;
            n0 += d0;
            if (n0 < t && ++n1 == 0)
                n2++;
            t = n1;
            n1 += d1;
            if (n1 < t)
                n2++;
        }
        q[k >> 1] |= k & 1 ? qd : (u32)qd << 16;
    }
    return (n1 | n0) != 0;
}

int fm_int_div(FmNum *r, const FmNum *a, const FmNum *b)
{
    u32 n1, n0, d1, d0, t, sign, q[2];
    i16 e;
    int more;

    sign = (a->hi ^ b->hi) & SIGN;
    e = (i16)(EXPO(a->hi) - EXPO(b->hi) + 1023);
    n1 = FRAC(a->hi);
    n0 = a->lo;
    d1 = FRAC(b->hi);
    d0 = b->lo;
    if (n1 < d1 || (n1 == d1 && n0 < d0)) {     /* make it 1 <= n/d < 2 */
        e--;
        n1 = (n1 << 1) | (n0 >> 31);
        n0 <<= 1;
    }
    /* The first bit of the quotient is 1. */
    t = n0;
    n0 -= d0;
    n1 -= d1;
    if (t < d0)
        n1--;
    more = fm_quot((n1 << 11) | (n0 >> 21), n0 << 11,
                   (d1 << 11) | (d0 >> 21), d0 << 11, q);
    return finish(r, sign, e, TOP | (q[0] >> 12),
                  (q[0] << 20) | (q[1] >> 12),
                  (q[1] << 20) | (((q[1] & 0xFFF) || more) ? 1 : 0));
}

int fm_round_short(FmNum *r, const FmNum *a, i16 p)
{
    static const u16 pow10[5] = { 1, 10, 100, 1000, 10000 };
    /* the same with bit 15 set, and what that bit is worth */
    static const u16 top10[5] = {
        0x8000U, 0xA000U, 0xC800U, 0xFA00U, 0x9C40U
    };
    static const u8 exp10[5] = { 0, 3, 6, 9, 13 };
    u16 k, d;
    u32 w, f, t, q0, q1, sign = a->hi & SIGN;
    i16 e = (i16)(EXPO(a->hi) - 1023);

    if (e > 15 || e < -1 || p < 0 || p > 4)
        return 0;
    /* a = w.f; f lacks what is below 2^-32 */
    k = pow10[p];
    t = SIGN | (a->hi << 11) | (a->lo >> 21);   /* bit 31 is worth 2^e */
    if (e < 0) {
        w = 0;
        f = t;
    } else {
        w = (u16)((u16)(t >> 16) >> (15 - e));
        f = (t << 1 << e) | ((a->lo << 11) >> 1 >> (30 - e));
    }
    /* times k */
    t = (u32)(u16)f * k;
    q0 = (u32)(u16)(f >> 16) * k + (t >> 16);
    f = (q0 << 16) | (u16)t;
    w = (u32)(u16)w * k + (q0 >> 16);
    if (f > 0x7FFE0000UL && f < 0x80020000UL)
        return 0;                       /* near a half the 15 digits decide */
    w += f >> 31;
    if (p == 0 || w == 0) {
        fm_from_i32(r, sign ? -(i32)w : (i32)w);
        return 1;
    }
    /* w / k: it is between the smallest and the largest number */
    d = top10[p];
    e = (i16)(1023 + 31 - exp10[p]);
    while (!(w & 0xFF000000UL)) {
        w <<= 8;
        e = (i16)(e - 8);
    }
    while (!(w & SIGN)) {
        w <<= 1;
        e--;
    }
    t = (u16)(w >> 16) >= d ? (u32)d << 16 : 0;
    w -= t;                             /* the quotient is 1.q or 0.q */
    f = fm_divu(w, d);
    q0 = f << 16;
    f = fm_divu(f & 0xFFFF0000UL, d);
    q0 |= (u16)f;
    f = fm_divu(f & 0xFFFF0000UL, d);
    q1 = f << 16;
    f = fm_divu(f & 0xFFFF0000UL, d);
    q1 |= (u16)f;
    if (t) {
        q1 = (q1 >> 1) | (q1 & 1) | (q0 << 31);
        q0 = (q0 >> 1) | SIGN;
    } else {
        e--;
    }
    if (f >> 16)
        q1 |= 1;
    /* q0:q1 has its top bit set; 53 bits stay */
    t = q1 & 0x7FF;
    q1 = (q1 >> 11) | (q0 << 21);
    q0 >>= 11;
    if ((t > 0x400 || (t == 0x400 && (q1 & 1))) && ++q1 == 0 &&
        (++q0 & (TOP << 1)))
        e++;                            /* the rest is 0 */
    r->hi = sign | ((u32)(u16)(e << 4) << 16) | (q0 & (TOP - 1));
    r->lo = q1;
    return 1;
}

int fm_div(FmNum *r, const FmNum *a, const FmNum *b)
{
    FmNum t;

    if (b->hi == 0)
        return FME_DIV0;
    if (a->hi == 0) {
        r->hi = r->lo = 0;
        return 0;
    }
    if (fm_unit) {
        fm_unit->div(&t, a, b);
        if (PLAIN(t.hi)) {
            *r = t;
            return 0;
        }
    }
    return fm_int_div(r, a, b);
}

int fm_round_to(FmNum *r, u8 neg, i16 e, u32 hi, u32 lo, int more)
{
    if (e > 1100 || e < -1100) {
        *r = fm_zero;
        return e > 0 ? FME_NUM : 0;
    }
    return finish(r, neg ? SIGN : 0, (i16)(e + 1023), hi >> 11,
                  (lo >> 11) | (hi << 21), (lo << 21) | (more ? 1 : 0));
}

int fm_cmp(const FmNum *a, const FmNum *b)
{
    int less;

    if (a->hi == b->hi) {
        if (a->lo == b->lo)
            return 0;
        less = a->lo < b->lo;
    } else {
        if ((a->hi ^ b->hi) & SIGN)
            return a->hi & SIGN ? -1 : 1;
        less = a->hi < b->hi;
    }
    if (a->hi & SIGN)
        less = !less;
    return less ? -1 : 1;
}

/* Values that differ only in what 15 digits do not show compare as equal. */
int fm_cmp15(const FmNum *a, const FmNum *b)
{
    u32 hi, lo;

    if (a->hi == b->hi && a->lo == b->lo)
        return 0;
    if (!((a->hi ^ b->hi) & SIGN)) {
        lo = a->lo - b->lo;
        hi = a->hi - b->hi - (a->lo < b->lo);
        if ((hi == 0 && lo <= FM_ULPS) ||
            (hi == 0xFFFFFFFFUL && lo >= 0 - (u32)FM_ULPS))
            return 0;
    }
    return fm_cmp(a, b);
}

void fm_from_i32(FmNum *r, i32 v)
{
    u32 u = (u32)v, sign = 0;
    i16 e = 1023 + 20;

    if (v == 0) {
        r->hi = r->lo = 0;
        return;
    }
    if (v < 0) {
        sign = SIGN;
        u = 0 - u;
    }
    r->lo = 0;
    if (u < 0x10000UL) {
        u16 w = (u16)u;

        e = 1023 + 15;
        if (w < 0x100) {
            w = (u16)(w << 8);
            e = 1023 + 7;
        }
        while (!(w & 0x8000U)) {
            w = (u16)(w << 1);
            e--;
        }
        r->hi = sign | ((u32)(u16)(e << 4) << 16) | ((u32)(w & 0x7FFF) << 5);
        return;
    }
    if (u >= TOP << 1) {
        while (u & 0xFFE00000UL) {
            r->lo = (r->lo >> 1) | (u << 31);
            u >>= 1;
            e++;
        }
    } else {
        while (!(u & 0x1FF000UL)) {
            u <<= 8;
            e = (i16)(e - 8);
        }
        while (!(u & TOP)) {
            u <<= 1;
            e--;
        }
    }
    r->hi = sign | ((u32)(u16)(e << 4) << 16) | (u & (TOP - 1));
}

int fm_to_i32(const FmNum *a, i32 *v)
{
    i16 e = (i16)(EXPO(a->hi) - 1023);
    u32 u, rest;

    if (e < 0) {
        *v = 0;
        return a->hi == 0 ? FM_EXACT : FM_CUT;
    }
    if (e > 31)
        return FME_NUM;
    u = (FRAC(a->hi) << 11) | (a->lo >> 21);    /* bit 31 is worth 2^e */
    rest = a->lo << 11;
    if (e < 31) {
        rest |= u << (e + 1);
        u >>= 31 - e;
    }
    if (a->hi & SIGN) {
        if (u > SIGN)
            return FME_NUM;
        *v = (i32)(0 - u);
    } else {
        if (u >= SIGN)
            return FME_NUM;
        *v = (i32)u;
    }
    return rest ? FM_CUT : FM_EXACT;
}
