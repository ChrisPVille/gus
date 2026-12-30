/* ffmore.c -- more functions of single values, text and places. */
#include "form_int.h"
#include "fmwhat.h"

static int ret_x(FmCall *c, const FmX *x)
{
    FmNum n;
    int rc = fx_to(&n, x);

    return rc ? rc : fm_ret_num(c, &n);
}

/* ---- hyperbolic functions ---- */

/* x + x^3/a + x^5/b ...: sinh (each term by 1/(k (k + 1))) or, with
 * whole = 0, atanh (x^k / k), for |x| up to 1/2. */
static void series(FmX *r, const FmX *x, int whole)
{
    FmX sq, p = *x, t, d, sum = *x;
    int k;

    fx_mul(&sq, x, x);
    for (k = 3; k < 70 && p.hi; k += 2) {
        fx_mul(&p, &p, &sq);
        if (whole) {
            fx_int(&d, k * (k - 1));
            fx_div(&p, &p, &d);
            t = p;
        } else {
            fx_int(&d, k);
            fx_div(&t, &p, &d);
        }
        if (t.hi == 0 || t.e < sum.e - 66)
            break;
        fx_add(&sum, &sum, &t);
    }
    *r = sum;
}

static int atanh_of(FmX *r, const FmX *x)
{
    FmX a, b;
    int rc;

    if (x->hi == 0 || x->e < -1) {
        series(r, x, 0);
        return 0;
    }
    if (x->e >= 0)
        return FME_NUM;
    fx_add(&a, &fx_one, x);
    fx_sub(&b, &fx_one, x);
    fx_div(&a, &a, &b);
    rc = fx_ln(r, &a);
    if (r->hi)
        r->e--;
    return rc;
}

static int root(FmX *x)
{
    FmNum n;
    int rc = fx_to(&n, x);

    if (!rc)
        rc = fm_sqrt(&n, &n);
    fx_from(x, &n);
    return rc;
}

static int hyperbolic(FmX *x, int what)
{
    FmX a, b, s;
    int rc;
    u8 neg = x->neg;

    switch (what) {
    case N_ATANH:
        return atanh_of(x, x);
    case N_ASINH:
    case N_ACOSH:
        if (what == N_ACOSH && (neg || x->hi == 0 || x->e < 0))
            return FME_NUM;
        x->neg = 0;
        if (x->hi && x->e > 40) {       /* ln(2 x) */
            x->e++;
            rc = fx_ln(x, x);
        } else {                        /* atanh(x / r), or atanh(r / x) */
            fx_mul(&a, x, x);
            if (what == N_ASINH)
                fx_add(&a, &a, &fx_one);
            else
                fx_sub(&a, &a, &fx_one);
            rc = root(&a);
            if (rc)
                return rc;
            fx_div(&b, x, &a);
            if (what == N_ACOSH)
                fx_div(&b, &a, x);
            if (b.hi && b.e >= -1) {    /* near 1: ln(x + r) */
                fx_add(&a, &a, x);
                rc = fx_ln(x, &a);
            } else {
                rc = atanh_of(x, &b);
            }
        }
        if (x->hi)
            x->neg = (u8)(what == N_ASINH && neg);
        return rc;
    default:
        break;
    }
    /* sinh, cosh, tanh from e^x and e^-x */
    if (what == N_TANH && x->hi && x->e >= 5) {     /* |x| >= 32 */
        *x = fx_one;
        x->neg = neg;
        return 0;
    }
    rc = fx_exp(&a, x);
    if (rc)
        return rc;
    fx_div(&b, &fx_one, &a);
    if (what != N_COSH) {
        if (x->hi == 0 || x->e < -1) {
            series(&s, x, 1);
        } else {
            fx_sub(&s, &a, &b);
            if (s.hi)
                s.e--;
        }
        if (what == N_SINH) {
            *x = s;
            return 0;
        }
    }
    fx_add(&a, &a, &b);
    a.e--;
    if (what == N_COSH)
        *x = a;
    else
        fx_div(x, &s, &a);
    return 0;
}

/* ---- whole numbers ---- */

/* Ways to choose k of n, in order (PERMUT) or not. */
static int choices(FmCall *c, i32 n, i32 k, int order)
{
    FmX p = fx_one, t;
    FmNum r, h;
    i32 i;
    int rc;

    if (n < 0 || k < 0 || k > n)
        return FME_NUM;
    if (!order && k > n - k)
        k = n - k;
    for (i = 1; i <= k; i++) {
        fx_int(&t, order ? n - i + 1 : n - k + i);
        fx_mul(&p, &p, &t);
        if (!order) {
            fx_int(&t, i);
            fx_div(&p, &p, &t);
        }
        if (p.e > 1024)
            return FME_NUM;
    }
    fm_charge(c->eval, (u16)GUS_MIN(i, 1000));
    rc = fx_to(&r, &p);
    if (rc)
        return rc;
    if (p.e < 52) {
        h.hi = 0x3FE00000UL;            /* 0.5 */
        h.lo = 0;
        fm_add(&r, &r, &h);
        fm_floor(&r, &r);
    }
    return fm_ret_num(c, &r);
}

static int multiple(FmCall *c)
{
    FmNum a, m, q;
    int rc = fm_arg_num(c, 0, &a);

    if (!rc)
        rc = fm_arg_num(c, 1, &m);
    if (rc)
        return rc;
    if (a.hi == 0 || m.hi == 0)
        return fm_ret_int(c, 0);
    if ((a.hi ^ m.hi) >> 31)
        return FME_NUM;
    rc = fm_div(&q, &a, &m);
    if (!rc)
        rc = fm_round_dec(&q, &q, 0, 0);
    if (!rc)
        rc = fm_mul(&q, &q, &m);
    return rc ? rc : fm_ret_num(c, &q);
}

/* ---- chance ---- */

static u32 stir(u32 h, u32 v)
{
    h = (h ^ v) * 0x9E3779B1UL;
    h ^= h >> 15;
    h *= 0x85EBCA77UL;
    return h ^ h >> 13;
}

/* A number from 0 up to, but not including, 1. It follows from the host's
 * seed, the cell and the place in its formula: so it does not depend on the
 * order of the calculation, and both machines show the same. */
static void chance(FmCall *c, FmX *x)
{
    const FmEval *e = c->eval;
    u32 h = stir(e->host->seed + 0x6C8E9CF5UL,
                 (u32)e->at.sheet << 24 | (u32)e->at.row << 8 | e->at.col);

    h = stir(h, (u32)e->pc << 16 | (e->loop ? e->loop_at + 1U : 0));
    x->hi = h;
    x->lo = stir(h, 0xD1B54A32UL) & 0xFFFFF800UL;
    x->e = -1;
    x->neg = 0;
    if (x->hi == 0 && x->lo == 0)
        fx_int(x, 0);
    else
        fx_norm(x);
}

static int random_of(FmCall *c)
{
    FmNum lo, hi, n;
    FmX x, y;
    int rc;

    chance(c, &x);
    if (c->def->what == N_RAND)
        return ret_x(c, &x);
    rc = fm_arg_num(c, 0, &lo);
    if (!rc)
        rc = fm_arg_num(c, 1, &hi);
    if (rc)
        return rc;
    fm_neg(&lo, &lo);
    fm_floor(&lo, &lo);
    fm_neg(&lo, &lo);
    fm_floor(&hi, &hi);
    if (fm_cmp(&lo, &hi) > 0)
        return FME_NUM;
    rc = fm_sub(&hi, &hi, &lo);
    if (!rc)
        rc = fm_add(&hi, &hi, &fm_one);
    if (rc)
        return rc;
    fx_from(&y, &hi);
    fx_mul(&x, &x, &y);
    rc = fx_to(&n, &x);
    fm_floor(&n, &n);
    if (fm_cmp(&n, &hi) >= 0)           /* rounded up */
        fm_sub(&n, &hi, &fm_one);
    if (!rc)
        rc = fm_add(&n, &n, &lo);
    return rc ? rc : fm_ret_num(c, &n);
}

/* ---- places ---- */

static int offset(FmCall *c)
{
    FmRange r;
    i32 v[4], a, b;
    u8 i;
    int rc = fm_arg_area(c, 0, &r);

    for (i = 1; !rc && i < c->argc; i++)
        rc = fm_arg_value(c, i);
    if (rc)
        return rc;
    v[0] = v[1] = 0;
    v[2] = (i32)r.r1 - r.r0 + 1;
    v[3] = (i32)r.c1 - r.c0 + 1;
    for (i = 1; i < c->argc; i++)
        if (c->arg[i].type != FMV_NONE) {
            rc = fm_arg_int(c, i, &v[i - 1]);
            if (rc)
                return rc;
            if (v[i - 1] > 20000 || v[i - 1] < -20000)
                return FME_REF;
        }
    if (v[2] == 0 || v[3] == 0)
        return FME_REF;
    a = r.r0 + v[0] + (v[2] < 0 ? v[2] + 1 : 0);
    b = a + (v[2] < 0 ? -v[2] : v[2]) - 1;
    if (a < 0 || b >= FM_ROWS)
        return FME_REF;
    r.r0 = (u16)a;
    r.r1 = (u16)b;
    a = r.c0 + v[1] + (v[3] < 0 ? v[3] + 1 : 0);
    b = a + (v[3] < 0 ? -v[3] : v[3]) - 1;
    if (a < 0 || b >= FM_COLS)
        return FME_REF;
    r.c0 = (u8)a;
    r.c1 = (u8)b;
    c->ret->type = FMV_AREA;
    c->ret->u.r = r;
    return 0;
}

static int indirect(FmCall *c)
{
    FmAux *aux = fm_aux(c->eval);
    const char *t;
    u16 len;
    FmRange r;
    int a1 = 1, rc = fm_arg_text(c, 0, &t, &len);

    if (!rc && c->argc > 1)
        rc = fm_arg_bool(c, 1, &a1);
    if (rc)
        return rc;
    fm_charge(c->eval, 20);
    if (!a1 || !aux || !fm_ref_text(c->eval->host, &c->eval->at, t, len,
                                    aux->u.code, &r))
        return FME_REF;
    c->ret->type = FMV_AREA;
    c->ret->u.r = r;
    return 0;
}

/* A row or a column: its number, or in brackets if it is relative. */
static u16 rc_part(char *b, int letter, i32 v, int relative)
{
    u16 n = 1;

    b[0] = (char)letter;
    if (relative)
        b[n++] = '[';
    n = (u16)(n + gus_itoa(v, b + n));
    if (relative)
        b[n++] = ']';
    return n;
}

/* ADDRESS(row, column, kind, A1 style, sheet). kind: 1 $A$1, 2 A$1, 3 $A1,
 * 4 A1. */
static int address(FmCall *c)
{
    i32 row, col, kind = 1;
    const char *s;
    char *b = c->text;
    u16 n = 0, len, i;
    FmCell at;
    int a1 = 1, plain, rc = fm_arg_int(c, 0, &row);

    if (!rc)
        rc = fm_arg_int(c, 1, &col);
    if (!rc && c->argc > 2 && c->arg[2].type != FMV_NONE)
        rc = fm_arg_int(c, 2, &kind);
    if (!rc && c->argc > 3 && c->arg[3].type != FMV_NONE)
        rc = fm_arg_bool(c, 3, &a1);
    if (rc)
        return rc;
    if (kind < 1 || kind > 4 ||
        (a1 && (row < 1 || row > FM_ROWS || col < 1 || col > FM_COLS)))
        return FME_VALUE;
    if (c->argc > 4) {
        rc = fm_arg_text(c, 4, &s, &len);
        if (rc)
            return rc;
        if (len > FM_NAME_MAX)
            return FME_VALUE;
        plain = len && (gus_isalpha((u8)*s) || *s == '_') &&
            fm_cell_parse(s, len, &at) != (int)len;
        for (i = 0; i < len; i++)
            if (!gus_isalnum((u8)s[i]) && s[i] != '_')
                plain = 0;
        if (!plain)
            b[n++] = '\'';
        for (i = 0; i < len; i++) {
            if (s[i] == '\'')
                b[n++] = '\'';
            b[n++] = s[i];
        }
        if (!plain)
            b[n++] = '\'';
        b[n++] = '!';
    }
    if (!a1) {
        n = (u16)(n + rc_part(b + n, 'R', row, kind > 2));
        n = (u16)(n + rc_part(b + n, 'C', col, !(kind & 1)));
        return fm_ret_text(c, n);
    }
    if (kind & 1)
        b[n++] = '$';
    n = (u16)(n + fm_col_name((u16)(col - 1), b + n));
    if (kind < 3)
        b[n++] = '$';
    n = (u16)(n + fm_utext((u32)row, b + n));
    return fm_ret_text(c, n);
}

/* ---- text ---- */

static int fixed(FmCall *c)
{
    FmNum n;
    i32 places = 2;
    int bare = 0, rc = fm_arg_num(c, 0, &n);
    char code[48];
    u16 k = 0;
    FmVal v;

    if (!rc && c->argc > 1 && c->arg[1].type != FMV_NONE)
        rc = fm_arg_int(c, 1, &places);
    if (!rc && c->argc > 2)
        rc = fm_arg_bool(c, 2, &bare);
    if (rc)
        return rc;
    if (places > 30)
        return FME_VALUE;
    places = GUS_MAX(places, -400);
    rc = fm_round_dec(&n, &n, (i16)places, 0);
    if (rc)
        return rc;
    if (!bare) {
        memcpy(code, "#,##", 4);
        k = 4;
    }
    code[k++] = '0';
    if (places > 0) {
        code[k++] = '.';
        while (places-- > 0)
            code[k++] = '0';
    }
    code[k] = '\0';
    v.type = FMV_NUM;
    v.err = 0;
    v.len = 0;
    v.u.n = n;
    return fm_ret_text(c, fm_format(&v, code, 0, c->text, FM_TEXT_MAX, NULL));
}

static int clean(FmCall *c)
{
    const char *t;
    u16 len, n = 0;
    int rc = fm_arg_text(c, 0, &t, &len);

    if (rc)
        return rc;
    for (; len > 0; len--, t++)
        if ((u8)*t >= 32 && (u8)*t != 127)
            c->text[n++] = *t;
    return fm_ret_text(c, n);
}

/* Binary and hexadecimal numbers have 10 digits at most; the first bit of
 * ten makes them negative. hi has the bits above the 20th. */
static int to_digits(FmCall *c, int bits)
{
    FmNum a, q, u;
    i32 hi, lo, places = 0;
    u16 n = 0, i;
    char b[10];
    int rc = fm_arg_num(c, 0, &a), d;

    if (!rc && c->argc > 1)
        rc = fm_arg_int(c, 1, &places);
    if (rc)
        return rc;
    if (c->argc > 1 && (places < 1 || places > 10))
        return FME_NUM;
    q.hi = a.hi & 0x80000000UL;         /* cut towards zero */
    a.hi &= 0x7FFFFFFFUL;
    fm_floor(&a, &a);
    if (a.hi)
        a.hi |= q.hi;
    fm_from_i32(&u, 1048576L);
    fm_div(&q, &a, &u);
    fm_floor(&q, &q);
    fm_mul(&u, &q, &u);
    fm_sub(&u, &a, &u);
    if (fm_to_i32(&q, &hi) == FME_NUM || hi >= 524288L || hi < -524288L)
        return FME_NUM;
    fm_to_i32(&u, &lo);
    if (bits == 1) {
        if (hi != (lo >= 1048064L ? -1 : 0) || (hi == 0 && lo > 511))
            return FME_NUM;
        lo &= 1023;
    }
    d = hi < 0;
    if (bits == 1)
        hi = 0;
    else
        hi &= 0xFFFFFL;
    for (i = 0; i < 10; i++) {
        b[9 - i] = "0123456789ABCDEF"[(u16)lo & (bits == 1 ? 1 : 15)];
        if (b[9 - i] != '0')
            n = i;
        lo >>= bits;
        if (i == 4 && bits == 4)
            lo = hi;
    }
    n++;
    if (d)
        n = 10;
    else if (places && places < n)
        return FME_NUM;
    else if (places)
        n = (u16)places;
    memcpy(c->text, b + 10 - n, n);
    return fm_ret_text(c, n);
}

static int from_digits(FmCall *c, int bits)
{
    const char *t;
    u16 len, i;
    i32 hi = 0, lo = 0;
    int d, rc = fm_arg_text(c, 0, &t, &len);
    FmNum n, m;

    if (rc)
        return rc;
    if (len > 10)
        return FME_NUM;
    for (i = 0; i < len; i++) {
        d = gus_toupper((u8)t[i]);
        d = gus_isdigit(d) ? d - '0' : d >= 'A' && d <= 'F' ? d - 'A' + 10
            : 99;
        if (d >= 1 << bits)
            return FME_NUM;
        hi = (hi << bits | lo >> (20 - bits)) & 0xFFFFFL;
        lo = (lo << bits | d) & 0xFFFFFL;
    }
    if (bits == 1) {
        if (lo & 512)
            lo -= 1024;
    } else if (hi & 0x80000L) {
        hi -= 0x100000L;
    }
    fm_from_i32(&n, hi);
    fm_from_i32(&m, 1048576L);
    fm_mul(&n, &n, &m);
    fm_from_i32(&m, lo);
    fm_add(&n, &n, &m);
    return fm_ret_num(c, &n);
}

/* ---- kinds of values ---- */

static int type_of(FmCall *c)
{
    const FmVal *v = &c->arg[0];
    int rc;

    if (v->type == FMV_ARRAY ||
        (v->type == FMV_AREA && (v->u.r.r0 != v->u.r.r1 ||
                                 v->u.r.c0 != v->u.r.c1)))
        return fm_ret_int(c, 64);
    rc = fm_arg_value(c, 0);
    if (rc == FM_YIELD)
        return rc;
    return fm_ret_int(c, v->type == FMV_ERR ? 16 : v->type == FMV_TEXT ? 2
                         : v->type == FMV_BOOL ? 4 : 1);
}

static int parity(FmCall *c)
{
    FmNum n, two, h;
    int rc = fm_arg_num(c, 0, &n);

    if (rc)
        return rc;
    n.hi &= 0x7FFFFFFFUL;
    fm_floor(&n, &n);
    fm_from_i32(&two, 2);
    fm_div(&n, &n, &two);
    fm_floor(&h, &n);
    return fm_ret_bool(c, (fm_cmp(&n, &h) == 0) == (c->def->what == N_ISEVEN));
}

int ff_more(FmCall *c)
{
    const int what = c->def->what;
    i32 n, k;
    FmNum a;
    FmX x;
    int rc;

    switch (what) {
    case N_COMBIN:
    case N_PERMUT:
        rc = fm_arg_int(c, 0, &n);
        if (!rc)
            rc = fm_arg_int(c, 1, &k);
        return rc ? rc : choices(c, n, k, what == N_PERMUT);
    case N_MROUND:
        return multiple(c);
    case N_RAND:
    case N_RANDBETWEEN:
        return random_of(c);
    case N_OFFSET:
        return offset(c);
    case N_INDIRECT:
        return indirect(c);
    case N_ADDRESS:
        return address(c);
    case N_FIXED:
        return fixed(c);
    case N_CLEAN:
        return clean(c);
    case N_DEC2HEX:
        return to_digits(c, 4);
    case N_DEC2BIN:
        return to_digits(c, 1);
    case N_HEX2DEC:
        return from_digits(c, 4);
    case N_BIN2DEC:
        return from_digits(c, 1);
    case N_TYPE:
        return type_of(c);
    case N_ISEVEN:
    case N_ISODD:
        return parity(c);
    case N_ISNONTEXT:
        return fm_ret_bool(c, c->arg[0].type != FMV_TEXT);
    case N_ISREF:
        return fm_ret_bool(c, c->arg[0].type == FMV_AREA);
    default:
        rc = fm_arg_num(c, 0, &a);
        if (rc)
            return rc;
        fm_charge(c->eval, (u16)(fm_wide ? 8 : 150));
        fx_from(&x, &a);
        rc = hyperbolic(&x, what);
        return rc ? rc : ret_x(c, &x);
    }
}
