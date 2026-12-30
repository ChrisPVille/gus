/* ffpair.c -- functions on pairs of numbers, one from each of two ranges.
 * Pairs that are not two numbers are left out.
 *
 * Two passes: the sums, then the products of the distances from the means. */
#include "form_int.h"
#include "fmwhat.h"

/* What is in the room of the evaluator. */
enum { SUM_A, SUM_B, SAA, SBB, SAB };

static int is_number(const FmVal *v)
{
    return v->type == FMV_INT || v->type == FMV_NUM;
}

/* The next pair as 64-bit numbers. s.i[0] is its place, s.i[1] the pairs so
 * far. Returns as fm_scan. */
static int next_pair(FmCall *c, u8 first, FmX *a, FmX *b)
{
    FmEval *e = c->eval;
    u16 rows, cols, row, col;
    FmVal v;
    FmNum x, y;

    fm_shape(&c->arg[first], &rows, &cols);
    for (;;) {
        if (c->s.i[0] >= (i32)rows * cols) {
            c->s.i[0] = 0;
            return FM_LAST;
        }
        if (e->left == 0)
            return FM_YIELD;
        e->left--;
        row = (u16)(c->s.i[0] / cols);
        col = (u16)(c->s.i[0] % cols);
        if (fm_elem(e, &c->arg[first], row, col, &v))
            return FM_YIELD;
        if (v.type == FMV_ERR)
            return v.err;
        if (is_number(&v)) {
            fm_val_num(&v, &x);
            if (fm_elem(e, &c->arg[first + 1], row, col, &v))
                return FM_YIELD;
            if (v.type == FMV_ERR)
                return v.err;
        }
        c->s.i[0]++;
        if (is_number(&v)) {
            fm_val_num(&v, &y);
            fx_from(a, &x);
            fx_from(b, &y);
            c->s.i[1]++;
            return 0;
        }
    }
}

static int ret_x(FmCall *c, const FmX *x)
{
    FmNum n;
    int rc = fx_to(&n, x);

    return rc ? rc : fm_ret_num(c, &n);
}

/* FORECAST(x, ys, xs); the others (ys, xs), where a is y and b is x. */
int ff_pair(FmCall *c)
{
    const int what = c->def->what;
    const u8 first = (u8)(what == J_FORECAST);
    FmAux *aux = fm_aux(c->eval);
    FmX *s, a, b, t;
    FmNum n;
    u16 rows, cols, r, q;
    int rc;

    if (!aux)
        return FME_NUM;
    s = aux->u.x;
    if (c->phase == 0) {
        if (first) {
            rc = fm_arg_value(c, 0);
            if (rc)
                return rc;
        }
        fm_shape(&c->arg[first], &rows, &cols);
        fm_shape(&c->arg[first + 1], &r, &q);
        if (r != rows || q != cols)
            return FME_NA;
        for (r = 0; r <= SAB; r++)
            fx_int(&s[r], 0);
        c->phase = 1;
    }
    if (c->phase == 1) {
        while ((rc = next_pair(c, first, &a, &b)) == 0) {
            fx_add(&s[SUM_A], &s[SUM_A], &a);
            fx_add(&s[SUM_B], &s[SUM_B], &b);
        }
        if (rc != FM_LAST)
            return rc;
        if (c->s.i[1] == 0)
            return FME_DIV0;
        fx_int(&t, c->s.i[1]);
        fx_div(&s[SUM_A], &s[SUM_A], &t);
        fx_div(&s[SUM_B], &s[SUM_B], &t);
        c->phase = 2;
    }
    while ((rc = next_pair(c, first, &a, &b)) == 0) {
        fx_sub(&a, &a, &s[SUM_A]);
        fx_sub(&b, &b, &s[SUM_B]);
        fx_mul(&t, &a, &b);
        fx_add(&s[SAB], &s[SAB], &t);
        fx_mul(&t, &a, &a);
        fx_add(&s[SAA], &s[SAA], &t);
        fx_mul(&t, &b, &b);
        fx_add(&s[SBB], &s[SBB], &t);
    }
    if (rc != FM_LAST)
        return rc;
    switch (what) {
    case J_COVAR:
        fx_int(&t, c->s.i[1] / 2);      /* both passes counted */
        fx_div(&t, &s[SAB], &t);
        return ret_x(c, &t);
    case J_CORREL:
    case J_RSQ:
        fx_mul(&t, &s[SAA], &s[SBB]);
        if (what == J_RSQ) {
            fx_mul(&a, &s[SAB], &s[SAB]);
            rc = fx_div(&t, &a, &t);
            return rc ? rc : ret_x(c, &t);
        }
        rc = fx_to(&n, &t);
        if (!rc)
            rc = fm_sqrt(&n, &n);
        if (rc)
            return rc;
        fx_from(&t, &n);
        rc = fx_div(&t, &s[SAB], &t);
        return rc ? rc : ret_x(c, &t);
    default:
        rc = fx_div(&t, &s[SAB], &s[SBB]);
        if (rc)
            return rc;
        if (what == J_SLOPE)
            return ret_x(c, &t);
        /* y at x: the mean of y + slope (x - the mean of x) */
        fx_int(&a, 0);
        if (first) {
            rc = fm_arg_num(c, 0, &n);
            if (rc)
                return rc;
            fx_from(&a, &n);
        }
        fx_sub(&a, &a, &s[SUM_B]);
        fx_mul(&t, &t, &a);
        fx_add(&t, &t, &s[SUM_A]);
        return ret_x(c, &t);
    }
}
