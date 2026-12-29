/* ffmath.c -- arithmetic, rounding, logarithms and angles. */
#include "form_int.h"
#include "fmwhat.h"

static int ret_x(FmCall *c, const FmX *x)
{
    FmNum n;
    int rc = fx_to(&n, x);

    return rc ? rc : fm_ret_num(c, &n);
}

/* asin(x) = atan(x / sqrt((1 - x)(1 + x))); acos(x) = pi/2 - asin(x). */
static int arc(FmX *r, const FmX *x)
{
    FmX a, b;
    FmNum n;

    if (x->hi && x->e >= 0) {
        if (x->e > 0 || x->hi != 0x80000000UL || x->lo)
            return FME_NUM;
        a = fx_half_pi;
        a.neg = x->neg;                 /* r may be x */
        *r = a;
        return 0;
    }
    fx_sub(&a, &fx_one, x);
    fx_add(&b, &fx_one, x);
    fx_mul(&a, &a, &b);
    fx_to(&n, &a);
    fm_sqrt(&n, &n);
    fx_from(&a, &n);
    fx_div(&a, x, &a);
    fx_atan(r, &a);
    return 0;
}

static int atan2_of(FmX *r, const FmX *x, const FmX *y)
{
    FmX a;
    u8 left = x->neg;                   /* r may be x */

    if (x->hi == 0) {
        if (y->hi == 0)
            return FME_DIV0;
        *r = fx_half_pi;
        r->neg = y->neg;
        return 0;
    }
    fx_div(&a, y, x);
    fx_atan(r, &a);
    if (left) {
        a = fx_pi;
        a.neg = y->neg;
        fx_add(r, r, &a);
    }
    return 0;
}

static int factorial(FmCall *c, i32 n)
{
    FmX p = fx_one, k;

    if (n < 0 || n > 170)
        return FME_NUM;
    for (; n > 1; n--) {
        fx_int(&k, n);
        fx_mul(&p, &p, &k);
    }
    return ret_x(c, &p);
}

int ff_math(FmCall *c)
{
    FmX x, y, s, co;
    FmNum a, b;
    i32 i;
    int rc = 0, what = c->def->what;

    if (what == M_PI)
        return ret_x(c, &fx_pi);
    rc = fm_arg_num(c, 0, &a);
    if (!rc && c->argc > 1)
        rc = fm_arg_num(c, 1, &b);
    if (rc)
        return rc;
    rc = what == M_POWER ? fm_card_power(&a, &a, &b)
        : fm_card_func(what == M_LOG && c->argc == 1 ? M_LOG10 : what, &a, &a);
    if (rc != FM_NOCARD)
        return rc ? rc : fm_ret_num(c, &a);
    rc = 0;
    fx_from(&x, &a);
    if (c->argc > 1)
        fx_from(&y, &b);
    if (what >= M_EXP && what <= M_ATAN2)
        fm_charge(c->eval, (u16)(fm_wide ? 4 : 100));
    else if (what == M_SQRT && !fm_unit)
        fm_charge(c->eval, 40);
    switch (what) {
    case M_ABS:
        a.hi &= 0x7FFFFFFFUL;
        return fm_ret_num(c, &a);
    case M_SIGN:
        return fm_ret_int(c, a.hi == 0 ? 0 : a.hi >> 31 ? -1 : 1);
    case M_SQRT:
        rc = fm_sqrt(&a, &a);
        return rc ? rc : fm_ret_num(c, &a);
    case M_EXP:
        rc = fx_exp(&x, &x);
        break;
    case M_LN:
        rc = fx_ln(&x, &x);
        break;
    case M_LOG10:
        rc = fx_ln(&x, &x);
        fx_div(&x, &x, &fx_ln10);
        break;
    case M_LOG:
        if (c->argc > 1)
            rc = fx_ln(&y, &y);
        else
            y = fx_ln10;
        if (!rc)
            rc = fx_ln(&x, &x);
        if (!rc)
            rc = fx_div(&x, &x, &y);
        break;
    case M_POWER:
        rc = fx_pow(&x, &x, &y);
        break;
    case M_SIN:
        rc = fx_sincos(&x, &co, &x);
        break;
    case M_COS:
        rc = fx_sincos(&s, &x, &x);
        break;
    case M_TAN:
        rc = fx_sincos(&s, &co, &x);
        if (!rc)
            rc = fx_div(&x, &s, &co);
        break;
    case M_ASIN:
        rc = arc(&x, &x);
        break;
    case M_ACOS:
        rc = arc(&x, &x);
        fx_sub(&x, &fx_half_pi, &x);
        break;
    case M_ATAN:
        fx_atan(&x, &x);
        break;
    case M_ATAN2:
        rc = atan2_of(&x, &x, &y);
        break;
    case M_DEGREES:
    case M_RADIANS:
        fx_int(&y, 180);
        if (what == M_DEGREES) {
            fx_mul(&x, &x, &y);
            fx_div(&x, &x, &fx_pi);
        } else {
            fx_mul(&x, &x, &fx_pi);
            fx_div(&x, &x, &y);
        }
        break;
    default:
        if (fm_to_i32(&a, &i) == FME_NUM)
            return FME_NUM;
        return factorial(c, i);
    }
    return rc ? rc : ret_x(c, &x);
}

/* ---- rounding ---- */

/* The whole number of units s in a, down or up. The quotient is taken as its
 * 15 digits show it: 0.3 holds 3 units of 0.1. */
static int in_units(FmNum *r, const FmNum *a, const FmNum *s, int up)
{
    FmNum q;
    FmDec d;
    int rc = fm_div(&q, a, s);

    if (rc)
        return rc;
    fm_to_dec(&q, FM_DIGITS, &d);
    fm_dec_trim(&d);
    fm_dec_num(&q, &d);
    if (up)
        fm_neg(&q, &q);
    fm_floor(&q, &q);
    if (up)
        fm_neg(&q, &q);
    return fm_mul(r, &q, s);
}

/* a - b * floor(a / b): the sign of b. */
static int modulo(FmCall *c, FmNum *a, const FmNum *b)
{
    FmNum q;
    i32 x, y;
    int rc;

    if (b->hi == 0)
        return FME_DIV0;
    if (fm_to_i32(a, &x) == FM_EXACT && fm_to_i32(b, &y) == FM_EXACT) {
        x = y == -1 ? 0 : x % y;
        if (x != 0 && (x < 0) != (y < 0))
            x += y;
        return fm_ret_int(c, x);
    }
    rc = fm_div(&q, a, b);
    if (rc)
        return rc;
    fm_floor(&q, &q);
    rc = fm_mul(&q, &q, b);
    if (!rc)
        rc = fm_sub(&q, a, &q);
    return rc ? rc : fm_ret_num(c, &q);
}

/* The next even or odd whole number away from zero. */
static int parity(FmCall *c, FmNum *a, int odd)
{
    FmNum two, one = fm_one, m;
    u32 sign = a->hi & 0x80000000UL;

    a->hi &= 0x7FFFFFFFUL;
    fm_from_i32(&two, 2);
    /* the smallest 2k (+1) that is not below a */
    if (odd)
        fm_sub(a, a, &one);
    fm_div(a, a, &two);
    fm_neg(a, a);
    fm_floor(a, a);
    fm_neg(a, a);
    fm_mul(&m, a, &two);
    if (odd)
        fm_add(&m, &m, &one);
    if (m.hi)
        m.hi |= sign;
    return fm_ret_num(c, &m);
}

int ff_round(FmCall *c)
{
    FmNum a, b;
    i32 places = 0;
    int rc, what = c->def->what;

    rc = fm_arg_num(c, 0, &a);
    if (rc)
        return rc;
    if (c->argc > 1) {
        rc = fm_arg_num(c, 1, &b);
        if (rc)
            return rc;
    }
    switch (what) {
    case R_INT:
        fm_floor(&a, &a);
        return fm_ret_num(c, &a);
    case R_ROUND:
    case R_ROUNDUP:
    case R_ROUNDDOWN:
    case R_TRUNC:
        if (c->argc > 1 && fm_to_i32(&b, &places) == FME_NUM)
            return FME_NUM;
        if (c->arg[0].type == FMV_INT && places >= 0)
            return fm_ret_int(c, c->arg[0].u.i);
        places = GUS_MAX(GUS_MIN(places, 400), -400);
        rc = fm_round_dec(&a, &a, (i16)places,
                          what == R_ROUND ? 0 : what == R_ROUNDUP ? 1 : -1);
        return rc ? rc : fm_ret_num(c, &a);
    case R_MOD:
        return modulo(c, &a, &b);
    case R_QUOTIENT:
        rc = fm_div(&a, &a, &b);
        if (rc)
            return rc;
        b.hi = a.hi;
        a.hi &= 0x7FFFFFFFUL;
        fm_floor(&a, &a);
        if (a.hi)
            a.hi |= b.hi & 0x80000000UL;
        return fm_ret_num(c, &a);
    case R_CEILING:
    case R_FLOOR:
        if (b.hi == 0)
            return a.hi == 0 || what == R_CEILING ? fm_ret_int(c, 0)
                                                  : FME_DIV0;
        if (!(a.hi >> 31) && (b.hi >> 31) && a.hi)
            return FME_NUM;
        rc = in_units(&a, &a, &b, (what == R_CEILING));
        return rc ? rc : fm_ret_num(c, &a);
    default:
        return parity(c, &a, what == R_ODD);
    }
}
