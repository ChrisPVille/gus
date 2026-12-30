/* fmdec.c -- numbers to decimal digits and back, both correctly rounded.
 *
 * Between about 1e-12 and 1e40 all is exact in 128 bits; beyond that a slow
 * path with long integers takes over. */
#include "form_int.h"

#define POW_MAX 26                  /* 5^26 is the largest used, 61 bits */

/* 5^p as 64 bits, p <= POW_MAX. */
static void pow5(i16 p, u32 *hi, u32 *lo)
{
    static const u32 t[14] = {
        1UL, 5UL, 25UL, 125UL, 625UL, 3125UL, 15625UL, 78125UL, 390625UL,
        1953125UL, 9765625UL, 48828125UL, 244140625UL, 1220703125UL
    };

    if (p > 13) {
        fx_mul32(t[13], t[p - 13], hi, lo);
    } else {
        *hi = 0;
        *lo = t[p];
    }
}

/* Shifts hi:lo up until the top bit is set; returns by how much. */
static i16 normalise(u32 *hi, u32 *lo)
{
    FmX x;

    x.hi = *hi;
    x.lo = *lo;
    x.e = 0;
    x.neg = 0;
    fx_norm(&x);
    *hi = x.hi;
    *lo = x.lo;
    return (i16)-x.e;
}

/* ---- long integers ----
 * Little-endian halves, for the slow paths. At most 53 + 1127 bits. */
#define BIG 80
typedef struct Big {
    u16 n;                          /* halves in use, no zeros on top */
    u16 w[BIG];
} Big;

static Big num, den;

static void big_set(Big *b, u32 hi, u32 lo)
{
    b->w[0] = (u16)lo;
    b->w[1] = (u16)(lo >> 16);
    b->w[2] = (u16)hi;
    b->w[3] = (u16)(hi >> 16);
    b->n = 4;
    while (b->n && b->w[b->n - 1] == 0)
        b->n--;
}

static void big_mul(Big *b, u16 m)
{
    u32 c = 0;
    u16 i;

    for (i = 0; i < b->n; i++) {
        c += (u32)b->w[i] * m;
        b->w[i] = (u16)c;
        c >>= 16;
    }
    if (c && b->n < BIG)
        b->w[b->n++] = (u16)c;
}

static void big_pow10(Big *b, i16 p)
{
    for (; p >= 4; p = (i16)(p - 4))
        big_mul(b, 10000);
    while (p-- > 0)
        big_mul(b, 10);
}

static void big_shift(Big *b, i16 bits)
{
    i16 words = (i16)(bits >> 4);

    if (words && b->n + words < BIG) {
        memmove(b->w + words, b->w, b->n * sizeof(u16));
        memset(b->w, 0, (u16)words * sizeof(u16));
        b->n = (u16)(b->n + words);
    }
    big_mul(b, (u16)(1 << (bits & 15)));
}

static int big_cmp(const Big *a, const Big *b)
{
    u16 i;

    if (a->n != b->n)
        return a->n < b->n ? -1 : 1;
    for (i = a->n; i-- > 0; )
        if (a->w[i] != b->w[i])
            return a->w[i] < b->w[i] ? -1 : 1;
    return 0;
}

/* a -= b, a >= b. */
static void big_sub(Big *a, const Big *b)
{
    u32 c = 0;
    u16 i;

    for (i = 0; i < a->n; i++) {
        c = (u32)a->w[i] - (i < b->n ? b->w[i] : 0) - c;
        a->w[i] = (u16)c;
        c = c >> 16 & 1;
    }
    while (a->n && a->w[a->n - 1] == 0)
        a->n--;
}

/* ---- the quick way ----
 * Money and most other numbers have few decimals: times 10^p they fit into
 * 32 bits. */

/* 10^p; the low words are 0. */
static const u32 tens[10] = {
    0x3FF00000UL, 0x40240000UL, 0x40590000UL, 0x408F4000UL, 0x40C38800UL,
    0x40F86A00UL, 0x412E8480UL, 0x416312D0UL, 0x4197D784UL, 0x41CDCD65UL
};

int fm_scaled(const FmNum *a, i16 p, u32 *whole, u32 *fhi, u32 *flo)
{
    FmNum t, k;
    u32 m, l;
    i16 e;

    t.hi = a->hi & 0x7FFFFFFFUL;
    t.lo = a->lo;
    if (t.hi >= 0x41D00000UL)           /* 2^30 */
        return 0;
    if (p) {
        k.hi = tens[p];
        k.lo = 0;
        fm_mul(&t, &t, &k);
        if (t.hi >= 0x41D00000UL)
            return 0;
    }
    e = (i16)((i16)(t.hi >> 20) - 1023);
    m = 0x80000000UL | (t.hi << 11) | (t.lo >> 21);
    l = t.lo << 11;
    if (e < -1) {
        *whole = 0;
        *flo = 0;
        *fhi = e < -32 ? 0 : m >> (-1 - e);     /* enough to tell */
        return 1;
    }
    *whole = e < 0 ? 0 : m >> (31 - e);
    e++;
    *fhi = e ? (m << e) | (l >> (32 - e)) : m;
    *flo = l << e;
    return 1;
}

int fm_round_quick(const FmNum *a, i16 p, u32 *whole)
{
    u32 f, g;

    if (p < 0 || p > 9 || !fm_scaled(a, p, whole, &f, &g))
        return 0;
    /* Too near to a half, only the 15 digits tell. They change a number
     * below 2^30 by less than 2^-16. */
    if (f > 0x7FFF0000UL && f < 0x80010000UL)
        return 0;
    *whole += f >> 31;
    return 1;
}

void fm_dec_set(FmDec *d, u8 neg, u32 v, i16 p)
{
    d->n = (u8)fm_utext(v, d->d);
    d->neg = (u8)(v ? neg : 0);
    d->e = (i16)(v ? d->n - 1 - p : 0);
}

/* a * 10^p exactly, p <= 4, for 2^-9 <= a < 2^23: the whole part, below 2^30,
 * and 64 bits behind the point. */
static u32 exact_scaled(const FmNum *a, i16 p, u32 *fhi, u32 *flo)
{
    static const u16 pow[5] = { 1, 10, 100, 1000, 10000 };
    const u16 k = pow[p];
    const u32 hi = a->hi & 0x7FFFFFFFUL;
    const i16 e = (i16)((i16)(hi >> 20) - 1023);
    u32 h = 0x80000000UL | (hi << 11) | (a->lo >> 21), l = a->lo << 11;
    u32 t, x, y;
    i16 r;

    t = (u32)(u16)l * k;                /* h:l * k is h:x:y / 2^16 */
    y = t << 16;
    t = (u32)(u16)(l >> 16) * k + (t >> 16);
    x = (u16)t;
    t = (u32)(u16)h * k + (t >> 16);
    x |= t << 16;
    h = (u32)(u16)(h >> 16) * k + (t >> 16);
    r = (i16)(15 - e);                  /* so far is the point in it */
    if (r > 0) {
        *flo = (x << (32 - r)) | (y >> r);
        *fhi = (h << (32 - r)) | (x >> r);
        return h >> r;
    }
    if (r < 0) {
        r = (i16)-r;
        h = (h << r) | (x >> (32 - r));
        x = (x << r) | (y >> (32 - r));
        y <<= r;
    }
    *fhi = x;
    *flo = y;
    return h;
}

/* The 15 digits of a without zeros at the end, if a is a number with up to
 * 4 decimals (2 from 65,536 on). *v is a * 10^*p then. */
static int few_digits(const FmNum *a, FmDec *d, u32 *v, i16 *p)
{
    u32 hi = a->hi & 0x7FFFFFFFUL, f, g, one;
    u16 w;
    i16 e;

    if (hi < 0x3F600000UL || hi >= 0x41600000UL)    /* 2^-9, 2^23 */
        return 0;
    *p = (i16)(hi < 0x40F00000UL ? 4 : 2);
    *v = exact_scaled(a, *p, &f, &g);
    if (*v == 0)
        return 0;
    /* It must be whole but for one unit in the last place, which is less than
     * half a unit of the 15th digit. */
    e = -1;                         /* e: the place of the highest bit */
    w = (u16)*v;
    if (*v >> 16) {
        w = (u16)(*v >> 16);
        e = 15;
    }
    if (w >> 8) {
        w >>= 8;
        e = (i16)(e + 8);
    }
    for (; w; w >>= 1)
        e++;
    if (e >= 20) {
        one = 1UL << (e - 20);
        f += one;
        if (f < one)
            ++*v;
        if (f > 2 * one || (f == 2 * one && g))
            return 0;
    } else {
        one = 1UL << (e + 12);
        g += one;
        if (g < one && ++f == 0)
            ++*v;
        if (f || g > 2 * one)
            return 0;
    }
    fm_dec_set(d, (u8)(a->hi >> 31), *v, *p);
    fm_dec_trim(d);
    return 1;
}

/* ---- to digits ---- */

/* Adds one to the last digit. */
static void bump(FmDec *d)
{
    u8 i = d->n;

    while (i > 0 && d->d[i - 1] == '9')
        d->d[--i] = '0';
    if (i > 0) {
        d->d[i - 1]++;
    } else {
        d->d[0] = '1';              /* 999 is now 100(0) */
        d->e++;
    }
}

/* The digits one by one: num / den = d.ddd * 10^e. */
static void slow_digits(u32 hi, u32 lo, i16 e2, i16 k, u8 n, FmDec *d)
{
    u8 i;

    big_set(&num, hi, lo);
    big_set(&den, 0, 1);
    big_shift(e2 >= 0 ? &num : &den, (i16)(e2 >= 0 ? e2 : -e2));
    big_pow10(k >= 0 ? &den : &num, (i16)(k >= 0 ? k : -k));
    big_mul(&den, 10);
    if (big_cmp(&num, &den) >= 0)
        k++;                        /* den stays ten times as large */
    else
        big_mul(&num, 10);
    d->e = k;
    d->n = n;
    for (i = 0; i < n; i++) {
        d->d[i] = '0';
        while (big_cmp(&num, &den) >= 0) {
            big_sub(&num, &den);
            d->d[i]++;
        }
        big_mul(&num, 10);
    }
    big_mul(&den, 5);
    if (big_cmp(&num, &den) >= 0)
        bump(d);
}

/* w >> s, rounded half up, for a result of at most 64 bits. */
static void shift_round(const u32 *w, i16 s, u32 *hi, u32 *lo)
{
    u32 a, b, c, below;

    if (s <= 0) {                   /* a whole number already */
        s = (i16)-s;
        a = w[1];
        b = w[0];
        if (s >= 32) {
            a = b;
            b = 0;
            s = (i16)(s - 32);
        }
        if (s) {
            a = (a << s) | (b >> (32 - s));
            b <<= s;
        }
        *hi = a;
        *lo = b;
        return;
    }
    below = 0;
    while (s >= 32) {
        below = *w++;
        s = (i16)(s - 32);
        if (s < 32)
            break;
    }
    a = w[2];
    b = w[1];
    c = w[0];
    if (s) {
        below = c << (32 - s);
        c = (c >> s) | (b << (32 - s));
        b = (b >> s) | (a << (32 - s));
    }
    if (below & 0x80000000UL)
        if (++c == 0)
            b++;
    *hi = b;
    *lo = c;
}

/* The n digits of hi:lo, less than 10^n. */
static void put_digits(char *p, u8 n, u32 hi, u32 lo)
{
    u16 w[4], part, t;
    u32 r;
    i16 i, top = 0, k;

    w[0] = (u16)(hi >> 16);
    w[1] = (u16)hi;
    w[2] = (u16)(lo >> 16);
    w[3] = (u16)lo;
    p += n;
    while (n > 0) {
        r = 0;
        while (top < 3 && w[top] == 0)
            top++;
        for (i = top; i < 4; i++) { /* four digits go */
            r = (r << 16) | w[i];
            if (r < 10000) {
                w[i] = 0;
            } else {
                w[i] = (u16)(r / 10000);
                r -= (u32)w[i] * 10000;
            }
        }
        part = (u16)r;
        for (k = 0; k < 4 && n > 0; k++, n--) {
            t = (u16)(part / 10);
            *--p = (char)('0' + (part - t * 10));
            part = t;
        }
    }
}

void fm_to_dec(const FmNum *a, u8 n, FmDec *d)
{
    u32 hi, lo, ph, pl, w[6], x, y, lh, ll;
    i16 e2, k, p, s;

    d->neg = (u8)(a->hi >> 31);
    if (a->hi == 0) {
        d->n = 1;
        d->e = 0;
        d->d[0] = '0';
        return;
    }
    e2 = (i16)((u16)(a->hi >> 20) & 0x7FF);
    k = (i16)((((i32)e2 - 1023) * 19728L) >> 16);   /* log10, or one less */
    e2 = (i16)(e2 - 1075);
    hi = (a->hi & 0xFFFFFUL) | 0x100000UL;
    lo = a->lo;
    pow5(n, &lh, &ll);                              /* the limit, 10^n */
    lh = (lh << n) | (ll >> (32 - n));
    ll <<= n;
    for (;;) {
        p = (i16)(n - 1 - k);
        if (p > POW_MAX || p < -POW_MAX) {
            slow_digits(hi, lo, e2, k, n, d);
            return;
        }
        w[4] = w[5] = 0;
        if (p >= 0) {               /* times 10^p */
            pow5(p, &ph, &pl);
            fx_mul32(lo, pl, &w[1], &w[0]);
            fx_mul32(hi, ph, &w[3], &w[2]);
            fx_mul32(hi, pl, &x, &y);
            w[1] += y;
            x += w[1] < y;          /* no overflow: hi has 21 bits */
            w[2] += x;
            if (w[2] < x)
                w[3]++;
            fx_mul32(lo, ph, &x, &y);
            w[1] += y;
            x += w[1] < y;          /* ph has 29 bits */
            w[2] += x;
            if (w[2] < x)
                w[3]++;
            s = (i16)(-e2 - p);
        } else {                    /* by 10^-p */
            pow5((i16)-p, &ph, &pl);
            s = normalise(&ph, &pl);
            x = (hi << 11) | (lo >> 21);
            y = lo << 11;
            w[2] = 0;
            w[3] = 0;
            if (x > ph || (x == ph && y >= pl)) {
                w[2] = 1;
                x -= ph + (y < pl);
                y -= pl;
            }
            fm_quot(x, y, ph, pl, &w[4]);
            w[1] = w[4];
            w[0] = w[5];
            w[4] = 0;
            s = (i16)(75 - e2 - p - s);
        }
        shift_round(w, s, &x, &y);
        if (x < lh || (x == lh && y < ll))
            break;
        k++;
    }
    put_digits(d->d, n, x, y);
    d->n = n;
    d->e = k;
}

void fm_dec_trim(FmDec *d)
{
    while (d->n > 1 && d->d[d->n - 1] == '0')
        d->n--;
}

static void dec_zero(FmDec *d)
{
    d->n = 1;
    d->d[0] = '0';
    d->e = 0;
    d->neg = 0;
}

static void round_mode(FmDec *d, i16 places, int mode)
{
    i32 keep = (i32)d->e + 1 + places;
    int up;
    u16 i;

    if (keep >= d->n || (d->n == 1 && d->d[0] == '0'))
        return;
    if (mode == 0) {
        up = keep >= 0 && d->d[keep] >= '5';
    } else {
        up = 0;
        for (i = (u16)(keep < 0 ? 0 : keep); mode > 0 && i < d->n; i++)
            if (d->d[i] != '0')
                up = 1;
    }
    if (keep > 0) {
        d->n = (u8)keep;
        if (up)
            bump(d);
    } else if (up) {
        d->n = 1;
        d->d[0] = '1';
        d->e = (i16)-places;
    } else {
        dec_zero(d);
    }
}

void fm_dec_round(FmDec *d, i16 places)
{
    round_mode(d, places, 0);
}

/* ---- from digits ---- */

/* hi:lo * 10^e with long integers: 64 bits of the quotient. */
static int slow_number(FmNum *r, u8 neg, u32 hi, u32 lo, i16 e)
{
    u32 q[2];
    i16 s, i;

    big_set(&num, hi, lo);
    big_set(&den, 0, 1);
    big_pow10(e >= 0 ? &num : &den, (i16)(e >= 0 ? e : -e));
    s = (i16)((num.n - den.n) * 16);
    big_shift(s >= 0 ? &den : &num, (i16)(s >= 0 ? s : -s));
    while (big_cmp(&num, &den) >= 0) {
        big_mul(&den, 2);
        s++;
    }
    while (big_cmp(&num, &den) < 0) {
        big_mul(&num, 2);
        s--;
    }
    q[0] = q[1] = 0;                /* now 1 <= num / den < 2, times 2^s */
    for (i = 0; i < 64; i++) {
        q[i >> 5] <<= 1;
        if (big_cmp(&num, &den) >= 0) {
            big_sub(&num, &den);
            q[i >> 5] |= 1;
        }
        big_mul(&num, 2);
    }
    return fm_round_to(r, neg, s, q[0], q[1], num.n != 0);
}

int fm_from_dec(FmNum *r, u8 neg, u32 hi, u32 lo, i16 e)
{
    u32 ph, pl, w[4], x, y, q[2];
    i16 s, z;

    if ((hi | lo) == 0 || e < -350) {
        *r = fm_zero;
        return 0;
    }
    if (e > 310)
        return FME_NUM;
    if (hi == 0 && e == 0 && lo < 0x80000000UL) {
        fm_from_i32(r, neg ? -(i32)lo : (i32)lo);
        return 0;
    }
    if (e > POW_MAX || e < -POW_MAX)
        return slow_number(r, neg, hi, lo, e);
    s = normalise(&hi, &lo);
    pow5((i16)(e < 0 ? -e : e), &ph, &pl);
    z = normalise(&ph, &pl);
    if (e < 0) {
        s = (i16)(z - s + e);       /* exponent of the first quotient bit */
        if (hi > ph || (hi == ph && lo >= pl)) {
            hi -= ph + (lo < pl);
            lo -= pl;
            z = (i16)fm_quot(hi, lo, ph, pl, q);
            return fm_round_to(r, neg, s, 0x80000000UL | (q[0] >> 1),
                               (q[0] << 31) | (q[1] >> 1),
                               z || (q[1] & 1));
        }
        z = (i16)fm_quot(hi, lo, ph, pl, q);
        return fm_round_to(r, neg, (i16)(s - 1), q[0], q[1], z);
    }
    fx_mul32(lo, pl, &w[1], &w[0]);
    fx_mul32(hi, ph, &w[3], &w[2]);
    fx_mul32(hi, pl, &x, &y);
    w[1] += y;
    if (w[1] < y && ++w[2] == 0)
        w[3]++;
    w[2] += x;
    if (w[2] < x)
        w[3]++;
    fx_mul32(lo, ph, &x, &y);
    w[1] += y;
    if (w[1] < y && ++w[2] == 0)
        w[3]++;
    w[2] += x;
    if (w[2] < x)
        w[3]++;
    s = (i16)(127 - s - z + e);
    if (!(w[3] & 0x80000000UL)) {
        w[3] = (w[3] << 1) | (w[2] >> 31);
        w[2] = (w[2] << 1) | (w[1] >> 31);
        w[1] <<= 1;
        s--;
    }
    return fm_round_to(r, neg, s, w[3], w[2], (w[1] | w[0]) != 0);
}

/* hi:lo = hi:lo * 10 + c. */
static void times10(u32 *hi, u32 *lo, u16 c)
{
    u32 h = *hi, l = *lo, l2 = l << 1, t;

    h = (h << 3) + (h << 1) + (l >> 29) + (l >> 31);
    l <<= 3;
    t = l + l2;
    if (t < l)
        h++;
    l = t + c;
    if (l < t)
        h++;
    *hi = h;
    *lo = l;
}

int fm_dec_num(FmNum *r, const FmDec *d)
{
    u32 hi = 0, lo = 0;
    u8 i;

    for (i = 0; i < d->n; i++)
        times10(&hi, &lo, (u16)(d->d[i] - '0'));
    return fm_from_dec(r, d->neg, hi, lo, (i16)(d->e + 1 - d->n));
}

int fm_num_parse(const char *s, u16 len, FmNum *r)
{
    u32 hi = 0, lo = 0;
    u16 i = 0, start, digits = 0, used = 0;
    i16 e = 0, x = 0;
    int point = 0, neg = 0;

    if (i < len && (s[i] == '-' || s[i] == '+'))
        neg = s[i++] == '-';
    for (; i < len; i++) {
        if (s[i] == '.' && !point) {
            point = 1;
        } else if (gus_isdigit((u8)s[i])) {
            digits = 1;
            if (used == 0 && s[i] == '0') {
                if (point && e > -1000)
                    e--;
            } else if (used < 19) {
                used++;
                if (hi == 0 && lo < 400000000UL)
                    lo = (lo << 3) + (lo << 1) + (u16)(s[i] - '0');
                else
                    times10(&hi, &lo, (u16)(s[i] - '0'));
                if (point)
                    e--;
            } else if (!point && e < 1000) {
                e++;
            }
        } else {
            break;
        }
    }
    if (!digits)
        return 0;
    if (i + 1 < len && (s[i] == 'E' || s[i] == 'e')) {
        start = (u16)(i + 1);
        point = 0;
        if (s[start] == '-' || s[start] == '+')
            point = s[start++] == '-';
        if (start < len && gus_isdigit((u8)s[start])) {
            for (i = start; i < len && gus_isdigit((u8)s[i]); i++)
                if (x < 2000)
                    x = (i16)(x * 10 + (s[i] - '0'));
            e = (i16)(point ? e - x : e + x);
        }
    }
    if (fm_from_dec(r, (u8)neg, hi, lo, e))
        return -1;
    return (int)i;
}

/* ---- text ---- */

/* d.ddE+xx */
static u16 put_exp(const FmDec *d, char *buf)
{
    char *p = buf;
    i16 e = d->e;

    if (d->neg)
        *p++ = '-';
    *p++ = d->d[0];
    if (d->n > 1) {
        *p++ = '.';
        memcpy(p, d->d + 1, d->n - 1U);
        p += d->n - 1;
    }
    *p++ = 'E';
    *p++ = (char)(e < 0 ? '-' : '+');
    if (e < 0)
        e = (i16)-e;
    if (e < 10)
        *p++ = '0';
    p += gus_utoa((u32)e, p);
    *p = '\0';
    return (u16)(p - buf);
}

/* All digits, with zeros before or after them as needed. */
static u16 put_fixed(const FmDec *d, char *buf)
{
    char *p = buf;
    const char *s;
    i16 i, n, e = d->e;

    if (d->neg)
        *p++ = '-';
    if (e < 0) {
        *p++ = '0';
        *p++ = '.';
        for (i = -1; i > e; i--)
            *p++ = '0';
        memcpy(p, d->d, d->n);
        p += d->n;
    } else {
        s = d->d;
        i = (i16)GUS_MIN(e + 1, d->n);
        e = (i16)(e + 1 - i);           /* zeros behind the digits */
        n = (i16)(d->n - i);            /* decimals */
        for (; i > 0; i--)
            *p++ = *s++;
        for (; e > 0; e--)
            *p++ = '0';
        if (n > 0) {
            *p++ = '.';
            for (; n > 0; n--)
                *p++ = *s++;
        }
    }
    *p = '\0';
    return (u16)(p - buf);
}

int fm_num_text(const FmNum *a, char *buf)
{
    FmDec d;
    FmNum t, k;
    u32 v;
    i16 p;
    u8 n;

    if (few_digits(a, &d, &v, &p)) {
        fm_from_i32(&t, (i32)v);
        k.hi = tens[p];
        k.lo = 0;
        fm_div(&t, &t, &k);
        if (t.hi == (a->hi & 0x7FFFFFFFUL) && t.lo == a->lo)
            return (int)put_fixed(&d, buf);
    }
    for (n = 15; ; n++) {
        fm_to_dec(a, n, &d);
        fm_dec_trim(&d);
        if (n == 17 || (fm_dec_num(&t, &d) == 0 && fm_cmp(&t, a) == 0))
            break;
    }
    return (int)(d.e >= -5 && d.e < 17 ? put_fixed(&d, buf)
                                       : put_exp(&d, buf));
}

u16 fm_general(const FmNum *a, u16 width, char *buf)
{
    FmDec d, t;
    i16 whole, n;
    u32 v;

    if (width > FM_NUMTEXT - 2 || width == 0)
        width = FM_NUMTEXT - 2;
    if (!few_digits(a, &d, &v, &n)) {
        fm_to_dec(a, FM_DIGITS, &d);
        fm_dec_trim(&d);
    }
    whole = (i16)(d.neg + (d.e < 0 ? 1 : d.e + 1));
    n = (i16)(d.n - 1 - d.e);       /* decimals; most numbers have room */
    if (d.e >= -4 && d.e < FM_DIGITS &&
        whole + (n > 0 ? n + 1 : 0) <= (i16)width)
        return put_fixed(&d, buf);
    if (d.e >= -4 && d.e < FM_DIGITS && whole <= (i16)width) {
        t = d;
        n = (i16)(width - whole);
        fm_dec_round(&t, (i16)(n > 0 ? n - 1 : 0));
        fm_dec_trim(&t);
        /* a small number may not lose nearly all it has */
        if (d.d[0] == '0' || (t.d[0] != '0' &&
            (d.e >= -1 || t.n >= d.n || t.n >= 3))) {
            n = (i16)put_fixed(&t, buf);
            if (n <= (i16)width)
                return (u16)n;
        }
    }
    n = (i16)(width - d.neg - (d.e > 99 || d.e < -99 ? 6 : 5));
    if (n < 0)
        return 0;
    fm_dec_round(&d, (i16)((n > 1 ? n - 1 : 0) - d.e));
    fm_dec_trim(&d);
    n = (i16)put_exp(&d, buf);
    return (u16)(n <= (i16)width ? n : 0);
}

/* 2^30 / 10^p, the high words, and 10^p. */
static const u32 card_max[10] = {
    0x41D00000UL, 0x41999999UL, 0x41647AE1UL, 0x4130624DUL, 0x40FA36E2UL,
    0x40C4F8B5UL, 0x4090C6F7UL, 0x405AD7F2UL, 0x4025798EUL, 0x3FF12E0BUL
};
static const u32 powers[10] = {
    1UL, 10UL, 100UL, 1000UL, 10000UL, 100000UL, 1000000UL, 10000000UL,
    100000000UL, 1000000000UL
};

int fm_round_dec(FmNum *r, const FmNum *a, i16 places, int mode)
{
    FmDec d;
    FmNum k;
    u32 v;

    if (mode == 0 && fm_unit && fm_unit->round && places >= 0 &&
        places <= 9 && (a->hi & 0x7FFFFFFFUL) < card_max[places] &&
        fm_unit->round(r, a, powers[places]))
        return 0;
    if (mode == 0 && fm_round_short(r, a, places))
        return 0;
    if (mode == 0 && fm_round_quick(a, places, &v)) {
        k.hi = a->hi & 0x80000000UL;
        fm_from_i32(r, k.hi ? -(i32)v : (i32)v);
        if (places) {
            k.hi = tens[places];
            k.lo = 0;
            fm_div(r, r, &k);
        }
        return 0;
    }
    fm_to_dec(a, FM_DIGITS, &d);
    if ((i32)d.e + 1 + places >= FM_DIGITS) {
        *r = *a;
        return 0;
    }
    round_mode(&d, places, mode);
    fm_dec_trim(&d);
    return fm_dec_num(r, &d);
}
