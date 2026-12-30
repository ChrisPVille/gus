/* ffarr.c -- functions on arrays: FREQUENCY, TRANSPOSE and matrices.
 *
 * c->ret holds the result from the first call on, so it is there again when
 * the function goes on. s.i says how far it is. */
#include "form_int.h"
#include "fmwhat.h"

/* Returns from the function if the time is up. */
#define TICK(c) do { if ((c)->eval->left == 0) return FM_YIELD; \
    (c)->eval->left--; } while (0)

static int is_number(const FmVal *v)
{
    return v->type == FMV_INT || v->type == FMV_NUM;
}

/* For each limit the numbers up to it that are above the next lower one, and
 * at the end those above all. The limits need not be in order. */
static int frequency(FmCall *c)
{
    const FmArr *lim = c->arg[1].u.a;
    FmArr *a;
    FmVal v;
    u16 i, best;
    int rc;

    if (c->phase == 1) {
        a = fm_arr_new(c->eval, lim->n + 1U, 1);
        if (!a)
            return FME_NUM;
        for (i = 0; i < a->n; i++)
            a->v[i].type = FMV_INT;
        fm_arr_val(c->ret, a);
        c->phase = 2;
    }
    a = c->ret->u.a;
    while ((rc = fm_scan(c, 0, 0, &v)) == 0) {
        if (v.type == FMV_ERR)
            return v.err;
        if (!is_number(&v))
            continue;
        best = lim->n;
        for (i = 0; i < lim->n; i++)
            if (is_number(&lim->v[i]) && fm_val_cmp(&v, &lim->v[i]) <= 0 &&
                (best == lim->n || fm_val_cmp(&lim->v[i], &lim->v[best]) < 0))
                best = i;
        a->v[best].u.i++;
        fm_charge(c->eval, (u16)(lim->n / 8));
    }
    return rc == FM_LAST ? 0 : rc;
}

static int transpose(FmCall *c)
{
    const FmArr *a = c->arg[0].u.a;
    FmArr *t;
    u16 i;

    if (c->phase == 1) {
        t = fm_arr_new(c->eval, a->cols, a->rows);
        if (!t)
            return FME_NUM;
        fm_arr_val(c->ret, t);
        c->phase = 2;
    }
    t = c->ret->u.a;
    for (; c->s.i[0] < a->n; c->s.i[0]++) {
        i = (u16)c->s.i[0];
        if ((i & 7) == 0)
            TICK(c);
        fm_arr_set(t, (u16)(i % a->cols * a->rows + i / a->cols), &a->v[i]);
    }
    return 0;
}

/* Whether all elements are numbers; they become FMV_NUM. */
static int all_numbers(FmArr *a)
{
    FmNum n;
    u16 i;

    for (i = 0; i < a->n; i++) {
        if (a->v[i].type == FMV_ERR)
            return a->v[i].err;
        if (!is_number(&a->v[i]))
            return FME_VALUE;
        fm_val_num(&a->v[i], &n);
        a->v[i].type = FMV_NUM;
        a->v[i].u.n = n;
    }
    return 0;
}

static int product(FmCall *c)
{
    const FmArr *a = c->arg[0].u.a, *b = c->arg[1].u.a;
    FmArr *t;
    FmX s, x, y;
    FmNum n;
    u16 i, k;
    int rc;

    if (c->phase == 1) {
        if (a->cols != b->rows)
            return FME_VALUE;
        rc = all_numbers(c->arg[0].u.a);
        if (!rc)
            rc = all_numbers(c->arg[1].u.a);
        if (rc)
            return rc;
        t = fm_arr_new(c->eval, a->rows, b->cols);
        if (!t)
            return FME_NUM;
        fm_arr_val(c->ret, t);
        c->phase = 2;
    }
    t = c->ret->u.a;
    for (; c->s.i[0] < t->n; c->s.i[0]++) {
        TICK(c);
        fm_charge(c->eval, (u16)(a->cols * 3));
        i = (u16)c->s.i[0];
        fx_from(&s, &fm_zero);
        for (k = 0; k < a->cols; k++) {
            fx_from(&x, &a->v[i / t->cols * a->cols + k].u.n);
            fx_from(&y, &b->v[k * b->cols + i % t->cols].u.n);
            fx_mul(&x, &x, &y);
            fx_add(&s, &s, &x);
        }
        rc = fx_to(&n, &s);
        if (rc)
            return rc;
        fm_val_set(&t->v[i], &n);
    }
    return 0;
}

static void swap(FmVal *a, FmVal *b)
{
    FmNum t = a->u.n;

    a->u.n = b->u.n;
    b->u.n = t;
}

/* row -= f * by, for n numbers. */
static int subtract(FmVal *row, const FmVal *by, const FmNum *f, u16 n)
{
    FmX x, y, g;
    int rc = 0;

    fx_from(&g, f);
    for (; n > 0 && !rc; n--, row++, by++) {
        if (by->u.n.hi == 0)
            continue;
        fx_from(&y, &by->u.n);
        fx_mul(&y, &y, &g);
        fx_from(&x, &row->u.n);
        fx_sub(&x, &x, &y);
        rc = fx_to(&row->u.n, &x);
    }
    return rc;
}

/* MINVERSE and MDETERM, by elimination with the largest pivot of each column.
 * The inverse grows in the place of the matrix; which rows changed places is
 * in the room of the evaluator. s.i[0]: the column, s.i[1]: the row that is
 * next, plus 1; s.n[0]: the determinant so far. */
static int eliminate(FmCall *c)
{
    FmArr *a = c->arg[0].u.a;
    FmAux *x = fm_aux(c->eval);
    const int inverse = c->def->what == Z_MINVERSE;
    const u16 n = a->rows;
    FmVal *row;
    FmNum f, g;
    u16 i, j, k, p;
    int rc;

    if (!x)
        return FME_NUM;
    if (c->phase == 1) {
        if (a->rows != a->cols)
            return FME_VALUE;
        rc = all_numbers(a);
        if (rc)
            return rc;
        c->s.n[0] = fm_one;
        c->phase = 2;
    }
    for (; c->s.i[0] < n; c->s.i[0]++) {
        k = (u16)c->s.i[0];
        row = &a->v[k * n];
        if (c->s.i[1] == 0) {
            TICK(c);
            fm_charge(c->eval, n);
            for (p = k, i = (u16)(k + 1); i < n; i++) {
                f = a->v[i * n + k].u.n;
                g = a->v[p * n + k].u.n;
                f.hi &= 0x7FFFFFFFUL;
                g.hi &= 0x7FFFFFFFUL;
                if (fm_cmp(&f, &g) > 0)
                    p = i;
            }
            if (a->v[p * n + k].u.n.hi == 0)
                return inverse ? FME_NUM : fm_ret_int(c, 0);
            x->u.code[k] = (u8)p;
            if (p != k) {
                for (j = 0; j < n; j++)
                    swap(&row[j], &a->v[p * n + j]);
                fm_neg(&c->s.n[0], &c->s.n[0]);
            }
            f = row[k].u.n;
            rc = fm_mul(&c->s.n[0], &c->s.n[0], &f);
            if (rc && !inverse)
                return rc;
            if (inverse) {
                c->s.n[0] = fm_one;
                row[k].u.n = fm_one;
                for (j = 0; j < n; j++) {
                    rc = fm_div(&row[j].u.n, &row[j].u.n, &f);
                    if (rc)
                        return rc;
                }
            }
            c->s.i[1] = inverse ? 1 : k + 2;
        }
        for (; c->s.i[1] <= n; c->s.i[1]++) {
            i = (u16)(c->s.i[1] - 1);
            f = a->v[i * n + k].u.n;
            if (i == k || f.hi == 0)
                continue;
            TICK(c);
            fm_charge(c->eval, (u16)(n * 3));
            if (inverse) {
                a->v[i * n + k].u.n = fm_zero;
                rc = subtract(&a->v[i * n], row, &f, n);
            } else {
                rc = fm_div(&f, &f, &row[k].u.n);
                if (!rc)
                    rc = subtract(&a->v[i * n + k], row + k, &f,
                                  (u16)(n - k));
            }
            if (rc)
                return rc;
        }
        c->s.i[1] = 0;
    }
    if (!inverse)
        return fm_ret_num(c, &c->s.n[0]);
    for (k = n; k-- > 0; )
        if (x->u.code[k] != k)
            for (i = 0; i < n; i++)
                swap(&a->v[i * n + k], &a->v[i * n + x->u.code[k]]);
    for (i = 0; i < a->n; i++) {
        f = a->v[i].u.n;
        fm_val_set(&a->v[i], &f);
    }
    fm_arr_val(c->ret, a);
    return 0;
}

int ff_arr(FmCall *c)
{
    const int what = c->def->what;
    u8 i;
    int rc;

    if (c->phase == 0) {
        for (i = (u8)(what == Z_FREQUENCY); i < c->argc; i++) {
            rc = fm_arg_array(c, i);
            if (rc)
                return rc;
        }
        c->phase = 1;
    }
    switch (what) {
    case Z_FREQUENCY:
        return frequency(c);
    case Z_TRANSPOSE:
        return transpose(c);
    case Z_MMULT:
        return product(c);
    default:
        return eliminate(c);
    }
}
