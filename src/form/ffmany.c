/* ffmany.c -- more functions over many cells: means, frequent values,
 * several criteria at once, joined text. */
#include "form_int.h"
#include "fmwhat.h"

#define TICK(c) do { if ((c)->eval->left == 0) return FM_YIELD; \
    (c)->eval->left--; } while (0)

static int is_number(const FmVal *v)
{
    return v->type == FMV_INT || v->type == FMV_NUM;
}

static int ret_x(FmCall *c, const FmX *x)
{
    FmNum n;
    int rc = fx_to(&n, x);

    return rc ? rc : fm_ret_num(c, &n);
}

/* ---- GCD and LCM ---- */

static u32 gcd(u32 a, u32 b)
{
    u32 t;

    while (b) {
        t = a % b;
        a = b;
        b = t;
    }
    return a;
}

/* n mod m, for a whole n below 2^53 and m below 2^31. */
static u32 mod_of(const FmNum *n, u32 m)
{
    FmX x;
    u32 r = 0;
    i16 i;

    fx_from(&x, n);
    if (x.hi == 0)
        return 0;
    for (i = 0; i <= x.e; i++) {
        r = r << 1 | (i < 32 ? x.hi >> (31 - i) & 1 : x.lo >> (63 - i) & 1);
        if (r >= m)
            r -= m;
    }
    return r;
}

/* s.n[0]: the result so far. */
static int divisors(FmCall *c)
{
    FmVal v;
    FmNum n, g;
    i32 k;
    u32 d;
    int rc;

    if (c->phase == 0) {
        c->s.n[0] = c->def->what == G_LCM ? fm_one : fm_zero;
        c->phase = 1;
    }
    while ((rc = fm_next_number(c, 0, FM_ARGS_MAX, &v)) == 0) {
        fm_val_num(&v, &n);
        if (n.hi >> 31 || fm_to_i32(&n, &k) == FME_NUM)
            return FME_NUM;
        fm_charge(c->eval, 4);
        if (c->def->what == G_GCD) {
            fm_to_i32(&c->s.n[0], &c->s.i[0]);
            fm_from_i32(&c->s.n[0], (i32)gcd((u32)c->s.i[0], (u32)k));
        } else if (k == 0 || c->s.n[0].hi == 0) {
            c->s.n[0] = fm_zero;
        } else {
            d = gcd((u32)k, mod_of(&c->s.n[0], (u32)k));
            fm_from_i32(&g, (i32)((u32)k / d));
            rc = fm_mul(&c->s.n[0], &c->s.n[0], &g);
            if (rc || c->s.n[0].hi >= 0x43400000UL)     /* 2^53 */
                return FME_NUM;
        }
    }
    return rc == FM_LAST ? fm_ret_num(c, &c->s.n[0]) : rc;
}

/* ---- MODE ---- */

/* Below: by the number, then by the place among the numbers, in len. */
static int below(const FmVal *a, const FmVal *b)
{
    int r = fm_cmp(&a->u.n, &b->u.n);

    return r < 0 || (r == 0 && a->len < b->len);
}

/* Lets a[i] sink in a heap of n. */
static void sink(FmVal *a, u16 i, u16 n)
{
    FmVal v;
    u16 k;

    fm_val_copy(&v, &a[i]);
    while ((k = (u16)(2 * i + 1)) < n) {
        if (k + 1U < n && below(&a[k], &a[k + 1]))
            k++;
        if (!below(&v, &a[k]))
            break;
        fm_val_copy(&a[i], &a[k]);
        i = k;
    }
    fm_val_copy(&a[i], &v);
}

/* The number that is there most often, the first of several. The numbers are
 * copied and sorted: s.i[0] of them, s.i[1] is where the sorting is. */
static int mode(FmCall *c)
{
    FmArr *a;
    FmVal v, t;
    u16 n, i, run, best = 1, first = 0, at = 0;
    int rc;

    if (c->phase == 0) {
        a = fm_arr_new(c->eval, FM_ARRAY_MAX, 1);
        if (!a)
            return FME_NUM;
        fm_arr_val(c->ret, a);
        c->phase = 1;
    }
    a = c->ret->u.a;
    if (c->phase == 1) {
        while ((rc = fm_next_number(c, 0, FM_ARGS_MAX, &v)) == 0) {
            if (c->s.i[0] == FM_ARRAY_MAX)
                return FME_NUM;
            fm_val_num(&v, &t.u.n);
            t.type = FMV_NUM;
            t.err = 0;
            t.len = (u16)c->s.i[0];
            fm_val_copy(&a->v[c->s.i[0]], &t);
            c->s.i[0]++;
        }
        if (rc != FM_LAST)
            return rc;
        c->s.i[1] = c->s.i[0] / 2;
        c->phase = 2;
    }
    if (c->phase == 2) {                /* a heap */
        for (; c->s.i[1] > 0; c->s.i[1]--) {
            TICK(c);
            sink(a->v, (u16)(c->s.i[1] - 1), (u16)c->s.i[0]);
        }
        c->s.i[1] = c->s.i[0];
        c->phase = 3;
    }
    for (; c->s.i[1] > 1; c->s.i[1]--) {
        TICK(c);
        fm_charge(c->eval, 2);
        n = (u16)(c->s.i[1] - 1);
        fm_val_copy(&t, &a->v[0]);
        fm_val_copy(&a->v[0], &a->v[n]);
        fm_val_copy(&a->v[n], &t);
        sink(a->v, 0, n);
    }
    n = (u16)c->s.i[0];
    for (i = 0; i < n; i = (u16)(i + run)) {
        for (run = 1; i + run < n &&
             fm_cmp(&a->v[i].u.n, &a->v[i + run].u.n) == 0; run++)
            ;
        if (run > best || (run == best && run > 1 && a->v[i].len < first)) {
            best = run;
            first = a->v[i].len;
            at = i;
        }
    }
    if (best == 1)
        return FME_NA;
    return fm_ret_num(c, &a->v[at].u.n);
}

/* ---- PERCENTRANK(a, x, digits) ---- */

/* s.i: numbers, those below x, those equal; s.n: the nearest below and
 * above. */
static int percent_rank(FmCall *c)
{
    FmVal v;
    FmNum n, x, y;
    i32 digits = 3;
    int rc, r;

    if (c->phase == 0) {
        rc = fm_arg_value(c, 1);
        if (!rc && c->argc > 2)
            rc = fm_arg_value(c, 2);
        if (rc)
            return rc;
        c->phase = 1;
    }
    rc = fm_arg_num(c, 1, &x);
    if (!rc && c->argc > 2)
        rc = fm_arg_int(c, 2, &digits);
    if (rc)
        return rc;
    if (digits < 1 || digits > 15)
        return FME_NUM;
    while ((rc = fm_next_number(c, 0, 0, &v)) == 0) {
        fm_val_num(&v, &n);
        c->s.i[0]++;
        r = fm_cmp(&n, &x);
        if (r == 0) {
            c->s.i[2]++;
        } else if (r < 0) {
            if (c->s.i[1]++ == 0 || fm_cmp(&n, &c->s.n[0]) > 0)
                c->s.n[0] = n;
        } else if (c->s.i[3]++ == 0 || fm_cmp(&n, &c->s.n[1]) < 0) {
            c->s.n[1] = n;
        }
    }
    if (rc != FM_LAST)
        return rc;
    if (c->s.i[2] == 0 && (c->s.i[1] == 0 || c->s.i[3] == 0))
        return FME_NA;
    if (c->s.i[0] == 1)
        return fm_ret_int(c, 1);
    fm_from_i32(&y, c->s.i[1]);
    if (c->s.i[2] == 0) {               /* between two of them */
        fm_sub(&n, &x, &c->s.n[0]);
        fm_sub(&x, &c->s.n[1], &c->s.n[0]);
        fm_div(&n, &n, &x);
        fm_add(&y, &y, &n);
        fm_sub(&y, &y, &fm_one);
    }
    fm_from_i32(&n, c->s.i[0] - 1);
    fm_div(&y, &y, &n);
    rc = fm_round_dec(&y, &y, (i16)digits, -1);
    return rc ? rc : fm_ret_num(c, &y);
}

/* ---- means and distances from them ---- */

/* The sum is in the room of the evaluator, s.i[0] is the count. */
static int means(FmCall *c)
{
    const int what = c->def->what;
    FmAux *aux = fm_aux(c->eval);
    FmX *s, x;
    FmNum n;
    FmVal v;
    int rc;

    if (!aux)
        return FME_NUM;
    s = aux->u.x;
    if (c->phase == 0) {
        fx_int(&s[0], 0);
        fx_int(&s[1], 0);
        c->phase = 1;
    }
    if (c->phase == 1) {
        while ((rc = fm_next_number(c, 0, FM_ARGS_MAX, &v)) == 0) {
            fm_val_num(&v, &n);
            fx_from(&x, &n);
            if (what == G_GEOMEAN || what == G_HARMEAN) {
                if (n.hi == 0 || n.hi >> 31)
                    return FME_NUM;
                if (what == G_GEOMEAN) {
                    fm_charge(c->eval, (u16)(fm_wide ? 4 : 100));
                    fx_ln(&x, &x);
                } else {
                    fx_div(&x, &fx_one, &x);
                }
            }
            fx_add(&s[0], &s[0], &x);
            c->s.i[0]++;
        }
        if (rc != FM_LAST)
            return rc;
        if (c->s.i[0] == 0)
            return FME_NUM;
        fx_int(&x, c->s.i[0]);
        if (what == G_HARMEAN) {
            fx_div(&x, &x, &s[0]);
            return ret_x(c, &x);
        }
        fx_div(&s[0], &s[0], &x);
        if (what == G_GEOMEAN) {
            rc = fx_exp(&x, &s[0]);
            return rc ? rc : ret_x(c, &x);
        }
        c->phase = 2;
    }
    while ((rc = fm_next_number(c, 0, FM_ARGS_MAX, &v)) == 0) {
        fm_val_num(&v, &n);
        fx_from(&x, &n);
        fx_sub(&x, &x, &s[0]);
        if (what == G_AVEDEV)
            x.neg = 0;
        else
            fx_mul(&x, &x, &x);
        fx_add(&s[1], &s[1], &x);
    }
    if (rc != FM_LAST)
        return rc;
    if (what == G_AVEDEV) {
        fx_int(&x, c->s.i[0]);
        fx_div(&s[1], &s[1], &x);
    }
    return ret_x(c, &s[1]);
}

/* ---- several criteria ---- */

/* COUNTIFS(area, criterion, ...), SUMIFS(sum, area, criterion, ...). The first
 * area leads; if an empty cell meets its criterion all cells are looked at,
 * else only those with something in them. s.i[0]: how many were added, s.i[1]:
 * the cell among them, or -1; s.i[2]: the pair that is tested next, 0 when a
 * new cell is to be found. */
static int criteria(FmCall *c)
{
    const int what = c->def->what;
    const u8 first = (u8)(what != G_COUNTIFS);
    FmRange r, q;
    FmVal v;
    FmNum n;
    u16 cols, row, col;
    i32 cells;
    u8 i;
    int rc;

    if (c->phase == 0) {
        if ((c->argc - first) % 2)
            return FME_VALUE;
        for (i = (u8)(first + 1); i < c->argc; i = (u8)(i + 2)) {
            rc = fm_arg_value(c, i);
            if (rc)
                return rc;
        }
        rc = fm_arg_area(c, 0, &r);
        for (i = first; !rc && i < c->argc; i = (u8)(i + 2)) {
            rc = fm_arg_area(c, i, &q);
            if (!rc && (q.r1 - q.r0 != r.r1 - r.r0 ||
                        q.c1 - q.c0 != r.c1 - r.c0))
                rc = FME_VALUE;
        }
        if (rc)
            return rc;
        v.type = FMV_EMPTY;
        v.err = 0;
        v.len = 0;
        c->s.i[1] = fm_meets(c, &c->arg[first + 1], &v) ? 0 : -1;
        c->phase = 1;
    }
    r = c->arg[first].u.r;
    cols = (u16)(r.c1 - r.c0 + 1);
    cells = (i32)(r.r1 - r.r0 + 1) * cols;
    for (;;) {
        if (c->s.i[2] == 0) {
            if (c->s.i[1] >= 0) {
                TICK(c);
                rc = FM_LAST;
                if (c->s.i[1] >= cells)
                    break;
                row = (u16)(c->s.i[1] / cols);
                col = (u16)(c->s.i[1] % cols);
                c->at.sheet = r.sheet;
                c->at.row = (u16)(r.r0 + row);
                c->at.col = (u8)(r.c0 + col);
                if (fm_elem(c->eval, &c->arg[first], row, col, &v))
                    return FM_YIELD;
                c->s.i[1]++;
            } else {
                rc = fm_scan(c, first, first, &v);
                if (rc)
                    break;
            }
            if (!fm_meets(c, &c->arg[first + 1], &v))
                continue;
            c->s.i[2] = 1;
        }
        row = (u16)(c->at.row - r.r0);
        col = (u16)(c->at.col - r.c0);
        for (i = (u8)(first + 2 * c->s.i[2]); i < c->argc;
             i = (u8)(i + 2), c->s.i[2]++) {
            TICK(c);
            if (fm_elem(c->eval, &c->arg[i], row, col, &v))
                return FM_YIELD;
            if (!fm_meets(c, &c->arg[i + 1], &v))
                break;
        }
        if (i >= c->argc) {
            if (first) {
                if (fm_elem(c->eval, &c->arg[0], row, col, &v))
                    return FM_YIELD;
                if (v.type == FMV_ERR)
                    return v.err;
            }
            if (!first) {
                c->s.i[0]++;
            } else if (is_number(&v)) {
                c->s.i[0]++;
                fm_val_num(&v, &n);
                rc = fm_add(&c->s.n[0], &c->s.n[0], &n);
                if (rc)
                    return rc;
            }
        }
        c->s.i[2] = 0;
    }
    if (rc != FM_LAST)
        return rc;
    if (what == G_COUNTIFS)
        return fm_ret_int(c, c->s.i[0]);
    if (what == G_AVERAGEIFS) {
        if (c->s.i[0] == 0)
            return FME_DIV0;
        fm_from_i32(&n, c->s.i[0]);
        fm_div(&c->s.n[0], &c->s.n[0], &n);
    }
    return fm_ret_num(c, &c->s.n[0]);
}

/* ---- TEXTJOIN(between, leave out empty ones, ...) ---- */

/* The text grows in the room of the evaluator. s.i[0]: its length; s.i[1]: the
 * argument, s.i[2]: the element, s.i[3]: whether something is there. */
static int joined(FmCall *c)
{
    FmAux *aux = fm_aux(c->eval);
    char num[FM_NUMTEXT];
    const char *t, *with;
    u16 len, wlen, rows, cols;
    FmVal v;
    int rc, skip;

    if (!aux)
        return FME_VALUE;
    if (c->phase == 0) {
        rc = fm_arg_value(c, 0);
        if (!rc)
            rc = fm_arg_value(c, 1);
        if (rc)
            return rc;
        c->s.i[1] = 2;
        c->phase = 1;
    }
    rc = fm_arg_text(c, 0, &with, &wlen);
    if (!rc)
        rc = fm_arg_bool(c, 1, &skip);
    if (rc)
        return rc;
    for (; c->s.i[1] < c->argc; c->s.i[1]++, c->s.i[2] = 0) {
        fm_shape(&c->arg[c->s.i[1]], &rows, &cols);
        for (; c->s.i[2] < (i32)rows * cols; c->s.i[2]++) {
            TICK(c);
            if (fm_elem(c->eval, &c->arg[c->s.i[1]],
                        (u16)(c->s.i[2] / cols), (u16)(c->s.i[2] % cols), &v))
                return FM_YIELD;
            rc = fm_val_text(&v, num, &t, &len);
            if (rc)
                return rc;
            if (len == 0 && skip)
                continue;
            if (c->s.i[0] + len + (c->s.i[3] ? wlen : 0) > FM_TEXT_MAX)
                return FME_VALUE;
            if (c->s.i[3]) {
                memcpy(aux->u.text + (u16)c->s.i[0], with, wlen);
                c->s.i[0] += wlen;
            }
            memcpy(aux->u.text + (u16)c->s.i[0], t, len);
            c->s.i[0] += len;
            c->s.i[3] = 1;
        }
    }
    memcpy(c->text, aux->u.text, (u16)c->s.i[0]);
    return fm_ret_text(c, (u16)c->s.i[0]);
}

int ff_many(FmCall *c)
{
    switch (c->def->what) {
    case G_GCD:
    case G_LCM:
        return divisors(c);
    case G_MODE:
        return mode(c);
    case G_PERCENTRANK:
        return percent_rank(c);
    case G_COUNTIFS:
    case G_SUMIFS:
    case G_AVERAGEIFS:
        return criteria(c);
    case G_TEXTJOIN:
        return joined(c);
    default:
        return means(c);
    }
}
