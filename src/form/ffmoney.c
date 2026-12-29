/* ffmoney.c -- loans, investments and depreciation. Computed with 64 bits of
 * precision and rounded at the end, so that (1 + r)^n - 1 keeps its digits.
 *
 * Money received is positive, money paid negative. All of PMT, PV, FV, NPER
 * and RATE solve, with g = (1 + r)^n,
 *     pv g + pmt (1 + r type) (g - 1) / r + fv = 0. */
#include "form_int.h"
#include "fmwhat.h"

static int ret_x(FmCall *c, const FmX *x)
{
    FmNum n;
    int rc = fx_to(&n, x);

    return rc ? rc : fm_ret_num(c, &n);
}

static int arg_x(FmCall *c, u8 i, FmX *x)
{
    FmNum n;
    int rc;

    if (i >= c->argc) {
        fx_from(x, &fm_zero);
        return 0;
    }
    rc = fm_arg_num(c, i, &n);
    fx_from(x, &n);
    return rc;
}

static void negate(FmX *x)
{
    if (x->hi)
        x->neg ^= 1;
}

/* g = (1 + r)^n, and a = (1 + r type)(g - 1) / r, what payments of 1 grow
 * to; n for r = 0. */
static int growth(const FmX *r, const FmX *n, int type, FmX *g, FmX *a)
{
    FmX t, s, k, d;
    int rc, i;

    if (r->hi == 0) {
        *g = fx_one;
        *a = *n;
        return 0;
    }
    fx_add(&t, &fx_one, r);
    fx_mul(&s, r, n);
    if (s.hi == 0 || (s.e < -10 && r->e < -10)) {
        /* g is nearly 1, and g - 1 would lose its digits:
         * a = n + n (n - 1) r / 2! + n (n - 1) (n - 2) r^2 / 3! ... */
        s = *a = k = *n;
        for (i = 2; i < 9; i++) {
            fx_sub(&k, &k, &fx_one);
            fx_mul(&s, &s, &k);
            fx_mul(&s, &s, r);
            fx_int(&d, i);
            fx_div(&s, &s, &d);
            fx_add(a, a, &s);
        }
        fx_mul(g, a, r);
        fx_add(g, g, &fx_one);
    } else {
        rc = fx_pow(g, &t, n);
        if (rc)
            return rc;
        fx_sub(a, g, &fx_one);
        fx_div(a, a, r);
    }
    if (type)
        fx_mul(a, a, &t);
    return 0;
}

/* pv g + pmt a. */
static void balance(FmX *r, const FmX *pv, const FmX *g, const FmX *pmt,
                    const FmX *a)
{
    FmX t;

    fx_mul(&t, pmt, a);
    fx_mul(r, pv, g);
    fx_add(r, r, &t);
}

static int payment(FmX *r, const FmX *rate, const FmX *n, const FmX *pv,
                   const FmX *fv, int type)
{
    FmX g, a, t;
    int rc = growth(rate, n, type, &g, &a);

    if (rc)
        return rc;
    fx_mul(&t, pv, &g);
    fx_add(&t, &t, fv);
    negate(&t);
    return fx_div(r, &t, &a) ? FME_NUM : 0;
}

static int periods(FmX *r, const FmX *rate, const FmX *pmt, const FmX *pv,
                   const FmX *fv, int type)
{
    FmX p = *pmt, t, u, b;

    if (rate->hi == 0) {
        fx_add(&t, pv, fv);
        negate(&t);
        return fx_div(r, &t, pmt) ? FME_NUM : 0;
    }
    fx_add(&b, &fx_one, rate);
    if (type)
        fx_mul(&p, &p, &b);
    fx_mul(&t, fv, rate);
    fx_sub(&t, &p, &t);                 /* p - fv r */
    fx_mul(&u, pv, rate);
    fx_add(&u, &p, &u);                 /* p + pv r */
    if (fx_div(&t, &t, &u) || fx_ln(&t, &t) || fx_ln(&b, &b))
        return FME_NUM;
    return fx_div(r, &t, &b) ? FME_NUM : 0;
}

/* IPMT and PPMT(rate, period, n, pv, [fv], [type]). */
static int share(FmCall *c, const FmX *x, int type)
{
    FmX pmt, one, g, a, k;
    int rc;

    fx_sub(&one, &x[1], &fx_one);       /* periods before this one */
    fx_sub(&k, &x[2], &x[1]);
    if ((one.hi && one.neg) || (k.hi && k.neg))
        return FME_NUM;
    rc = payment(&pmt, &x[0], &x[2], &x[3], &x[4], type);
    if (!rc)
        rc = growth(&x[0], &one, type, &g, &a);
    if (rc)
        return rc;
    balance(&k, &x[3], &g, &pmt, &a);
    fx_mul(&k, &k, &x[0]);              /* the interest is -(balance r) */
    negate(&k);
    if (type) {
        if (one.hi == 0) {
            fx_from(&k, &fm_zero);
        } else {
            fx_add(&g, &fx_one, &x[0]);
            fx_div(&k, &k, &g);
        }
    }
    if (c->def->what == Y_PPMT)
        fx_sub(&k, &pmt, &k);
    return ret_x(c, &k);
}

/* The balance at rate r, for RATE; x is as in ff_money. */
static int at_rate(FmX *f, const FmX *r, const FmX *x, int type)
{
    FmX g, a;
    int rc = growth(r, &x[0], type, &g, &a);

    if (rc)
        return rc;
    balance(f, &x[2], &g, &x[1], &a);
    fx_add(f, f, &x[3]);
    return 0;
}

/* Whether a step is so small that x stands still: |d| < 2^-44. */
static int settled(const FmX *d)
{
    return d->hi == 0 || d->e < -44;
}

/* RATE(n, pmt, pv, [fv], [type], [guess]) by secants; one a slice. s.n[0] and
 * s.n[1] are the last two rates, s.n[2] the balance at the first. */
static int rate_of(FmCall *c, const FmX *x, int type)
{
    FmX r0, r1, f0, f1, d;
    int rc;

    if (c->phase == 0) {
        r0 = x[5];
        if (c->argc < 6) {
            fx_int(&r0, 10);
            fx_div(&r0, &fx_one, &r0);
        }
        fx_to(&c->s.n[0], &r0);
        rc = at_rate(&f0, &r0, x, type);
        if (rc)
            return FME_NUM;
        d = fx_one;
        d.e = -10;
        fx_add(&r1, &r0, &d);
        fx_to(&c->s.n[1], &r1);
        fx_to(&c->s.n[2], &f0);
    }
    if (++c->phase > 60)
        return FME_NUM;
    fx_from(&r0, &c->s.n[0]);
    fx_from(&r1, &c->s.n[1]);
    fx_from(&f0, &c->s.n[2]);
    if (at_rate(&f1, &r1, x, type))
        return FME_NUM;
    if (f1.hi == 0)
        return ret_x(c, &r1);
    fx_sub(&d, &r1, &r0);
    fx_sub(&r0, &f1, &f0);
    if (fx_div(&d, &d, &r0))
        return FME_NUM;
    fx_mul(&d, &d, &f1);
    c->s.n[0] = c->s.n[1];
    fx_to(&c->s.n[2], &f1);
    fx_sub(&r1, &r1, &d);
    fx_add(&r0, &r1, &fx_one);
    if (r0.neg || r0.hi == 0) {         /* stay above -100 % */
        fx_from(&r1, &c->s.n[0]);
        fx_sub(&r1, &r1, &fx_one);
        r1.e--;
    }
    if (fx_to(&c->s.n[1], &r1))
        return FME_NUM;
    return settled(&d) ? fm_ret_num(c, &c->s.n[1]) : FM_YIELD;
}

/* ---- series of payments ---- */

/* The next number of the cells; text and booleans are skipped. */
static int next_payment(FmCall *c, u8 first, u8 last, FmNum *n)
{
    FmVal v;
    int rc;

    for (;;) {
        rc = fm_scan(c, first, last, &v);
        if (rc)
            return rc;
        if (v.type == FMV_ERR)
            return v.err;
        if (v.type == FMV_INT || v.type == FMV_NUM) {
            fm_val_num(&v, n);
            return 0;
        }
        if (c->direct)
            return fm_val_to_num(c->eval->host, &v, n);
    }
}

/* NPV(rate, payments...): the first one is a period away. s.n[0] is the sum,
 * s.n[1] what 1 is worth in the period, s.n[2] = 1 / (1 + rate). */
static int npv(FmCall *c)
{
    FmNum v;
    int rc;

    if (c->phase == 0) {
        rc = fm_arg_value(c, 0);
        if (!rc)
            rc = fm_arg_num(c, 0, &v);
        if (!rc)
            rc = fm_add(&v, &v, &fm_one);
        if (!rc)
            rc = fm_div(&c->s.n[2], &fm_one, &v);
        if (rc)
            return rc;
        c->s.n[1] = c->s.n[2];
        c->phase = 1;
    }
    while ((rc = next_payment(c, 1, FM_ARGS_MAX, &v)) == 0) {
        rc = fm_mul(&v, &v, &c->s.n[1]);
        if (!rc)
            rc = fm_add(&c->s.n[0], &c->s.n[0], &v);
        if (!rc)
            rc = fm_mul(&c->s.n[1], &c->s.n[1], &c->s.n[2]);
        if (rc)
            return rc;
    }
    return rc == FM_LAST ? fm_ret_num(c, &c->s.n[0]) : rc;
}

/* IRR(payments, [guess]) by Newton's method. f = sum of v d^i for i = 0..,
 * d = 1 / (1 + rate); g = sum of i v d^i, so f' = -g d. s.n: rate, f, g,
 * d^i, d; s.i[0] = i, s.i[1]: signs seen. */
static int irr(FmCall *c)
{
    FmNum v, t;
    int rc;

    if (c->phase == 0) {
        fm_from_i32(&v, 10);
        fm_div(&c->s.n[0], &fm_one, &v);
        if (c->argc > 1) {
            rc = fm_arg_value(c, 1);
            if (!rc)
                rc = fm_arg_num(c, 1, &c->s.n[0]);
            if (rc)
                return rc;
        }
    }
    for (;;) {
        if (c->s.i[0] == 0) {           /* begin a round */
            fm_add(&v, &c->s.n[0], &fm_one);
            if (++c->phase > 50 || v.hi >> 31)
                return FME_NUM;
            rc = fm_div(&c->s.n[4], &fm_one, &v);
            if (rc)
                return FME_NUM;
            c->s.n[1] = c->s.n[2] = fm_zero;
            c->s.n[3] = fm_one;
            c->s.i[0] = 1;
        }
        while ((rc = next_payment(c, 0, 0, &v)) == 0) {
            if (v.hi)
                c->s.i[1] |= v.hi >> 31 ? 1 : 2;
            rc = fm_mul(&v, &v, &c->s.n[3]);
            if (!rc)
                rc = fm_add(&c->s.n[1], &c->s.n[1], &v);
            fm_from_i32(&t, c->s.i[0] - 1);
            if (!rc)
                rc = fm_mul(&v, &v, &t);
            if (!rc)
                rc = fm_add(&c->s.n[2], &c->s.n[2], &v);
            if (!rc)
                rc = fm_mul(&c->s.n[3], &c->s.n[3], &c->s.n[4]);
            if (rc)
                return rc;
            c->s.i[0]++;
        }
        if (rc != FM_LAST)
            return rc;
        if (c->s.i[1] != 3)
            return FME_NUM;             /* only income, or only expenses */
        /* rate += f / (g d) */
        rc = fm_mul(&t, &c->s.n[2], &c->s.n[4]);
        if (!rc)
            rc = fm_div(&v, &c->s.n[1], &t);
        if (rc)
            return FME_NUM;
        fm_add(&t, &c->s.n[0], &v);
        c->s.i[0] = 0;
        {
            FmX d, r;

            fx_from(&d, &v);
            if (settled(&d))
                return fm_ret_num(c, &t);
            fx_from(&r, &t);
            fx_add(&r, &r, &fx_one);
            if (r.neg || r.hi == 0) {   /* half way to -100 % */
                fm_sub(&t, &c->s.n[0], &fm_one);
                if (t.hi)
                    t.hi -= 0x00100000UL;
            }
        }
        c->s.n[0] = t;
    }
}

/* ---- depreciation: (cost, salvage, life, [period], [factor]) ---- */

static int depreciation(FmCall *c, const FmX *x)
{
    FmX a, b, left;
    int what = c->def->what, rc;

    if (x[2].hi == 0)
        return FME_DIV0;
    fx_sub(&a, &x[0], &x[1]);
    if (what == Y_SLN) {
        fx_div(&a, &a, &x[2]);
        return ret_x(c, &a);
    }
    fx_sub(&left, &x[2], &x[3]);        /* periods after this one */
    if (x[2].neg || x[3].neg || x[3].hi == 0 || (left.hi && left.neg))
        return FME_NUM;
    if (what == Y_SYD) {                /* (c - s)(l - p + 1) 2/(l (l + 1)) */
        fx_add(&left, &left, &fx_one);
        fx_mul(&a, &a, &left);
        fx_add(&b, &x[2], &fx_one);
        fx_mul(&b, &b, &x[2]);
        fx_div(&a, &a, &b);
        if (a.hi)
            a.e++;
        return ret_x(c, &a);
    }
    if ((x[0].hi && x[0].neg) || (x[1].hi && x[1].neg))
        return FME_NUM;
    b = x[4];
    if (c->argc < 5) {
        b = fx_one;
        b.e = 1;
    }
    if (b.hi == 0 || b.neg)
        return FME_NUM;
    fx_div(&b, &b, &x[2]);              /* the part taken each time */
    fx_sub(&a, &b, &fx_one);
    if (!a.neg)
        b = fx_one;
    fx_sub(&a, &fx_one, &b);
    fx_sub(&left, &x[3], &fx_one);
    if (left.hi && left.neg)
        return FME_NUM;
    if (left.hi == 0) {
        left = x[0];
    } else {
        rc = fx_pow(&left, &a, &left);
        if (rc)
            return rc;
        fx_mul(&left, &left, &x[0]);    /* the value before the period */
    }
    fx_mul(&b, &b, &left);
    fx_sub(&a, &left, &x[1]);           /* never below the salvage value */
    if (a.hi == 0 || a.neg)
        return fm_ret_int(c, 0);
    fx_sub(&left, &a, &b);
    return ret_x(c, left.hi && left.neg ? &a : &b);
}

int ff_money(FmCall *c)
{
    FmX x[6], r, g, a;
    u8 i;
    int rc, type, what = c->def->what;

    if (what == Y_NPV)
        return npv(c);
    if (what == Y_IRR)
        return irr(c);
    for (i = 0; i < 6; i++) {
        rc = arg_x(c, i, &x[i]);
        if (rc)
            return rc;
    }
    fm_charge(c->eval, (u16)(fm_wide ? 20 : 150));
    if (what == Y_SLN || what == Y_SYD || what == Y_DDB)
        return depreciation(c, x);
    type = x[what == Y_IPMT || what == Y_PPMT ? 5 : 4].hi != 0;
    switch (what) {
    case Y_IPMT:
    case Y_PPMT:
        return share(c, x, type);
    case Y_RATE:
        return rate_of(c, x, type);
    case Y_PMT:                 /* rate, n, pv, fv, type */
        rc = payment(&r, &x[0], &x[1], &x[2], &x[3], type);
        break;
    case Y_NPER:                /* rate, pmt, pv, fv, type */
        rc = periods(&r, &x[0], &x[1], &x[2], &x[3], type);
        break;
    default:                    /* rate, n, pmt, pv or fv, type */
        rc = growth(&x[0], &x[1], type, &g, &a);
        if (rc)
            return rc;
        if (what == Y_FV) {
            balance(&r, &x[3], &g, &x[2], &a);
        } else {
            fx_mul(&r, &x[2], &a);
            fx_add(&r, &r, &x[3]);
            rc = fx_div(&r, &r, &g);
        }
        negate(&r);
        break;
    }
    return rc ? rc : ret_x(c, &r);
}
