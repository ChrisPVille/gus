/* ffstat.c -- functions over many cells. They read them one by one and keep
 * what they need in c->s, so they can stop at any cell. */
#include "form_int.h"
#include "fmwhat.h"

/* The next number: text and booleans in cells are skipped, given directly
 * they are converted. Returns as fm_scan. */
int fm_next_number(FmCall *c, u8 first, u8 last, FmVal *v)
{
    FmNum n;
    int rc;

    for (;;) {
        rc = fm_scan(c, first, last, v);
        if (rc || v->type == FMV_INT || v->type == FMV_NUM)
            return rc;
        if (v->type == FMV_ERR)
            return v->err;
        if (c->direct) {
            rc = fm_val_to_num(c->eval->host, v, &n);
            if (rc)
                return rc;
            fm_val_set(v, &n);
            return 0;
        }
    }
}

/* s.i[0] holds a sum of integers while c->phase is 0; when that is no longer
 * possible s.n[0] takes over and phase is 1. The result is the same as adding
 * doubles all the way. held: see fm_sum_add; the caller ends it. */
static int add_to_sum(FmCall *c, const FmVal *v, u8 *held)
{
    FmNum n;

    if (c->phase == 0) {
        if (v->type == FMV_INT) {
            u32 a = (u32)c->s.i[0], b = (u32)v->u.i, u = a + b;

            if (!((a ^ u) & (b ^ u) & 0x80000000UL)) {
                c->s.i[0] = (i32)u;
                return 0;
            }
        }
        fm_from_i32(&c->s.n[0], c->s.i[0]);
        c->phase = 1;
    }
    if (v->type == FMV_NUM)
        return fm_sum_add(&c->s.n[0], &v->u.n, held);
    fm_val_num(v, &n);
    return fm_sum_add(&c->s.n[0], &n, held);
}

static void sum_of(FmCall *c, FmNum *n)
{
    if (c->phase == 0)
        fm_from_i32(n, c->s.i[0]);
    else
        *n = c->s.n[0];
}

static int count(FmCall *c)
{
    FmVal v;
    FmNum n;
    int rc, all = c->def->what == S_COUNTA;

    while ((rc = fm_scan(c, 0, FM_ARGS_MAX, &v)) == 0)
        if (all || v.type == FMV_INT || v.type == FMV_NUM ||
            (c->direct && fm_val_to_num(c->eval->host, &v, &n) == 0))
            c->s.i[1]++;
    return rc == FM_LAST ? fm_ret_int(c, c->s.i[1]) : rc;
}

static int variance(FmCall *c)
{
    FmVal v;
    FmNum d, k;
    int rc, what = c->def->what;
    int all = what == S_VARP || what == S_STDEVP;
    u8 held = 0;

    if (c->phase < 2) {                 /* the mean */
        while ((rc = fm_next_number(c, 0, FM_ARGS_MAX, &v)) == 0) {
            c->s.i[1]++;
            rc = add_to_sum(c, &v, &held);
            if (rc)
                return rc;
        }
        fm_sum_end(&c->s.n[0], &held);
        if (rc != FM_LAST)
            return rc;
        if (c->s.i[1] < (all ? 1 : 2))
            return FME_DIV0;
        sum_of(c, &d);
        fm_from_i32(&k, c->s.i[1]);
        fm_div(&c->s.n[1], &d, &k);
        c->s.n[2] = fm_zero;
        c->phase = 2;
    }
    while ((rc = fm_next_number(c, 0, FM_ARGS_MAX, &v)) == 0) {
        fm_val_num(&v, &d);
        rc = fm_sub(&d, &d, &c->s.n[1]);
        if (!rc)
            rc = fm_mul(&d, &d, &d);
        if (!rc)
            rc = fm_sum_add(&c->s.n[2], &d, &held);
        if (rc)
            return rc;
    }
    fm_sum_end(&c->s.n[2], &held);
    if (rc != FM_LAST)
        return rc;
    fm_from_i32(&k, c->s.i[1] - (all ? 0 : 1));
    fm_div(&d, &c->s.n[2], &k);
    if (what == S_STDEV || what == S_STDEVP)
        fm_sqrt(&d, &d);
    return fm_ret_num(c, &d);
}

int ff_stat(FmCall *c)
{
    FmVal v, *best = c->ret;
    FmNum n, k;
    int rc, what = c->def->what;
    u8 held = 0;

    if (what == S_SUM || what == S_AVERAGE) {
        /* The most frequent by far: whole numbers without a detour. */
        while ((rc = fm_scan(c, 0, FM_ARGS_MAX, &v)) == 0) {
            if (v.type == FMV_INT && c->phase == 0 &&
                v.u.i < 0x20000000L && v.u.i > -0x20000000L &&
                c->s.i[0] < 0x20000000L && c->s.i[0] > -0x20000000L) {
                c->s.i[0] += v.u.i;
            } else if (v.type != FMV_INT && v.type != FMV_NUM) {
                if (v.type == FMV_ERR)
                    return v.err;
                if (!c->direct)
                    continue;
                rc = fm_val_to_num(c->eval->host, &v, &n);
                if (rc)
                    return rc;
                fm_val_set(&v, &n);
                rc = add_to_sum(c, &v, &held);
            } else {
                rc = add_to_sum(c, &v, &held);
            }
            if (rc)
                return rc;
            c->s.i[1]++;
        }
        fm_sum_end(&c->s.n[0], &held);
        if (rc != FM_LAST)
            return rc;
        if (what == S_SUM)
            return c->phase ? fm_ret_num(c, &c->s.n[0])
                : fm_ret_int(c, c->s.i[0]);
        if (c->s.i[1] == 0)
            return FME_DIV0;
        sum_of(c, &n);
        fm_from_i32(&k, c->s.i[1]);
        fm_div(&n, &n, &k);
        return fm_ret_num(c, &n);
    }
    if (what >= S_VAR)
        return variance(c);
    if (what == S_COUNT || what == S_COUNTA)
        return count(c);
    if (what == S_PRODUCT && c->s.i[1] == 0)
        c->s.n[1] = fm_one;
    while ((rc = fm_next_number(c, 0, FM_ARGS_MAX, &v)) == 0) {
        c->s.i[1]++;
        switch (what) {
        case S_MIN:
        case S_MAX:
            /* c->ret keeps the best so far */
            if (c->s.i[1] == 1) {
                *best = v;
            } else if (v.type == FMV_INT && best->type == FMV_INT) {
                if (what == S_MIN ? v.u.i < best->u.i : v.u.i > best->u.i)
                    *best = v;
            } else {
                fm_val_num(&v, &n);
                fm_val_num(best, &k);
                if (fm_cmp(&n, &k) == (what == S_MIN ? -1 : 1))
                    *best = v;
            }
            break;
        case S_PRODUCT:
            fm_val_num(&v, &n);
            rc = fm_mul(&c->s.n[1], &c->s.n[1], &n);
            break;
        default:                        /* S_SUMSQ */
            fm_val_num(&v, &n);
            rc = fm_mul(&n, &n, &n);
            fm_val_set(&v, &n);
            if (!rc)
                rc = add_to_sum(c, &v, &held);
            break;
        }
        if (rc)
            return rc;
    }
    fm_sum_end(&c->s.n[0], &held);
    if (rc != FM_LAST)
        return rc;
    switch (what) {
    case S_MIN:
    case S_MAX:
        return c->s.i[1] ? 0 : fm_ret_int(c, 0);
    case S_PRODUCT:
        return c->s.i[1] ? fm_ret_num(c, &c->s.n[1]) : fm_ret_int(c, 0);
    default:                    /* S_SUMSQ */
        if (c->phase == 0)
            return fm_ret_int(c, c->s.i[0]);
        return fm_ret_num(c, &c->s.n[0]);
    }
}

/* ---- criteria ---- */

/* Whether text matches a pattern with ? and *; ~ takes away the meaning of
 * the character after it. */
static int wild(const char *p, u16 np, const char *s, u16 ns)
{
    u16 i = 0, j = 0, star = 0, back = 0;
    int have = 0, c;

    while (j < ns) {
        c = i < np ? (u8)p[i] : 0;
        if (i < np && c == '*') {
            star = ++i;
            back = j;
            have = 1;
            continue;
        }
        if (i < np && c == '~' && i + 1U < np)
            c = (u8)p[++i];
        else if (i < np && c == '?')
            c = (u8)s[j];
        if (i < np && gus_tolower(c) == gus_tolower((u8)s[j])) {
            i++;
            j++;
        } else if (have) {
            i = star;
            j = ++back;
        } else {
            return 0;
        }
    }
    while (i < np && p[i] == '*')
        i++;
    return i == np;
}

/* A criterion taken apart: an operator and a value. */
typedef struct Crit {
    u8 op;
    FmVal v;
} Crit;

static void criterion(FmCall *c, const FmVal *a, Crit *k)
{
    const char *s, *fmt;
    u16 len;
    FmVal n;
    const FmHost *h = c->eval->host;

    k->op = OP_EQ;
    k->v = *a;
    if (a->type == FMV_EMPTY || a->type == FMV_NONE) {
        k->v.type = FMV_INT;            /* an empty cell stands for 0 */
        k->v.u.i = 0;
    }
    if (a->type != FMV_TEXT)
        return;
    s = a->u.t;
    len = a->len;
    if (len && (*s == '=' || *s == '<' || *s == '>')) {
        k->op = (u8)(*s == '=' ? OP_EQ : *s == '<' ? OP_LT : OP_GT);
        s++;
        len--;
        if (len && k->op != OP_EQ && *s == '=') {
            k->op++;                    /* OP_LE, OP_GE */
            s++;
            len--;
        } else if (len && k->op == OP_LT && *s == '>') {
            k->op = OP_NE;
            s++;
            len--;
        }
    }
    k->v.u.t = s;
    k->v.len = len;
    if (fm_text_num(s, len, h->dmy, &h->now, &n, &fmt)) {
        k->v = n;
    } else if ((len == 4 && gus_strnicmp(s, "TRUE", 4) == 0) ||
               (len == 5 && gus_strnicmp(s, "FALSE", 5) == 0)) {
        k->v.type = FMV_BOOL;
        k->v.err = (u8)(len == 4);
    }
}

static int is_number(const FmVal *v)
{
    return v->type == FMV_INT || v->type == FMV_NUM;
}

static int meets(const Crit *k, const FmVal *v)
{
    int r;

    if (k->op == OP_EQ || k->op == OP_NE) {
        if (k->v.type == FMV_TEXT) {
            if (v->type == FMV_EMPTY)
                r = k->v.len == 0;
            else
                r = v->type == FMV_TEXT &&
                    wild(k->v.u.t, k->v.len, v->u.t, v->len);
        } else {
            r = (is_number(&k->v) ? is_number(v) : v->type == k->v.type) &&
                (v->type == FMV_ERR ? v->err == k->v.err
                 : fm_val_cmp(v, &k->v) == 0);
        }
        return k->op == OP_EQ ? r : !r;
    }
    if (is_number(&k->v) ? !is_number(v) : v->type != k->v.type)
        return 0;
    r = fm_val_cmp(v, &k->v);
    switch (k->op) {
    case OP_LT: return r < 0;
    case OP_LE: return r <= 0;
    case OP_GT: return r > 0;
    default: return r >= 0;
    }
}

int fm_meets(FmCall *c, const FmVal *crit, const FmVal *v)
{
    Crit k;

    criterion(c, crit, &k);
    return meets(&k, v);
}

/* RANK(x, area, [ascending]): one more than there are better ones. */
static int rank_of(FmCall *c)
{
    FmVal v;
    FmNum x, n;
    i32 up = 0;
    int rc, r;

    rc = fm_arg_num(c, 0, &x);
    if (!rc && c->argc > 2)
        rc = fm_arg_int(c, 2, &up);
    while (!rc && (rc = fm_next_number(c, 1, 1, &v)) == 0) {
        fm_val_num(&v, &n);
        r = fm_cmp15(&n, &x);
        if (r == 0)
            c->s.i[1] = 1;
        else if ((r < 0) == (up != 0))
            c->s.i[0]++;
    }
    if (rc != FM_LAST)
        return rc;
    return c->s.i[1] ? fm_ret_int(c, c->s.i[0] + 1) : FME_NA;
}

/* COUNTIF, SUMIF, AVERAGEIF, COUNTBLANK, RANK. s.i[3] is where the test area
 * is being read when empty cells count too; s.i[2] says that c->arg is ready.
 * Phase 0: read a cell to test; 2: it met the criterion, add the one that
 * belongs to it. */
int ff_cond(FmCall *c)
{
    FmRange r;
    FmCell at;
    FmVal v;
    FmNum n, k;
    Crit crit;
    int rc, what = c->def->what;
    u16 wide;
    i32 cells;
    u8 held = 0;

    if (c->s.i[2] == 0) {               /* once */
        if (what != C_COUNTBLANK) {
            rc = fm_arg_value(c, (u8)(what == C_RANK ? 0 : 1));
            if (!rc && what == C_RANK && c->argc > 2)
                rc = fm_arg_value(c, 2);
            if (rc)
                return rc;
        }
        c->s.i[2] = 1;
    }
    if (what == C_RANK)
        return rank_of(c);
    rc = fm_arg_area(c, 0, &r);
    if (rc)
        return rc;
    wide = (u16)(r.c1 - r.c0 + 1);
    cells = (i32)(r.r1 - r.r0 + 1) * wide;
    if (what == C_COUNTBLANK) {
        while ((rc = fm_scan(c, 0, 0, &v)) == 0)
            if (v.type != FMV_TEXT || v.len)
                c->s.i[0]++;
        return rc == FM_LAST ? fm_ret_int(c, cells - c->s.i[0]) : rc;
    }
    criterion(c, &c->arg[1], &crit);
    v.type = FMV_EMPTY;
    if (what == C_COUNTIF) {            /* s.i[0]: met, s.i[1]: not empty */
        while ((rc = fm_scan(c, 0, 0, &v)) == 0) {
            c->s.i[1]++;
            c->s.i[0] += meets(&crit, &v);
        }
        if (rc != FM_LAST)
            return rc;
        v.type = FMV_EMPTY;
        if (meets(&crit, &v))
            c->s.i[0] += cells - c->s.i[1];
        return fm_ret_int(c, c->s.i[0]);
    }
    if (c->argc > 2 && c->arg[2].type != FMV_AREA)
        return FME_VALUE;
    c->s.i[1] = c->argc > 2 && meets(&crit, &v);    /* empty ones count */
    for (;;) {
        if (c->phase == 0) {
            if (c->s.i[1]) {
                if (c->s.i[3] >= cells) {
                    rc = FM_LAST;
                    break;
                }
                c->at.sheet = r.sheet;
                c->at.row = (u16)(r.r0 + c->s.i[3] / wide);
                c->at.col = (u8)(r.c0 + c->s.i[3] % wide);
                rc = fm_fetch(c, &c->at, &v);
                if (rc == 0)
                    c->s.i[3]++;
            } else {
                rc = fm_scan(c, 0, 0, &v);
            }
            if (rc)
                break;
            if (!meets(&crit, &v))
                continue;
            c->phase = 2;
        }
        if (c->argc > 2) {
            at.sheet = c->arg[2].u.r.sheet;
            rc = c->arg[2].u.r.r0 + (c->at.row - r.r0);
            at.row = (u16)rc;
            at.col = (u8)(c->arg[2].u.r.c0 + (c->at.col - r.c0));
            if (rc >= FM_ROWS || at.col < c->arg[2].u.r.c0)
                return FME_REF;
            rc = fm_fetch(c, &at, &v);
            if (rc)
                break;
        }
        if (v.type == FMV_ERR)
            return v.err;
        if (is_number(&v)) {
            fm_val_num(&v, &n);
            rc = fm_sum_add(&c->s.n[0], &n, &held);
            if (rc)
                return rc;
            c->s.i[0]++;
        }
        c->phase = 0;
    }
    fm_sum_end(&c->s.n[0], &held);
    if (rc != FM_LAST)
        return rc;
    if (what == C_AVERAGEIF) {
        if (c->s.i[0] == 0)
            return FME_DIV0;
        fm_from_i32(&k, c->s.i[0]);
        fm_div(&c->s.n[0], &c->s.n[0], &k);
    }
    return fm_ret_num(c, &c->s.n[0]);
}

/* SUMPRODUCT when not all arguments are ranges. s.i[1] is the element, s.i[0]
 * the factor that is next. */
static int product_of_arrays(FmCall *c)
{
    FmEval *e = c->eval;
    FmVal v;
    FmNum n;
    u16 rows, cols, r, q;
    u8 i;
    int rc;

    fm_shape(&c->arg[0], &rows, &cols);
    for (i = 1; i < c->argc; i++) {
        fm_shape(&c->arg[i], &r, &q);
        if (r != rows || q != cols)
            return FME_VALUE;
    }
    for (; c->s.i[1] < (i32)rows * cols; c->s.i[1]++) {
        for (; c->s.i[0] < c->argc; c->s.i[0]++) {
            if (e->left == 0)
                return FM_YIELD;
            e->left--;
            if (fm_elem(e, &c->arg[c->s.i[0]], (u16)(c->s.i[1] / cols),
                        (u16)(c->s.i[1] % cols), &v))
                return FM_YIELD;
            if (v.type == FMV_ERR)
                return v.err;
            n = fm_zero;
            if (is_number(&v))
                fm_val_num(&v, &n);
            rc = c->s.i[0] ? fm_mul(&c->s.n[1], &c->s.n[1], &n) : 0;
            if (rc)
                return rc;
            if (c->s.i[0] == 0)
                c->s.n[1] = n;
        }
        rc = fm_add(&c->s.n[0], &c->s.n[0], &c->s.n[1]);
        if (rc)
            return rc;
        c->s.i[0] = 0;
    }
    return fm_ret_num(c, &c->s.n[0]);
}

/* SUMPRODUCT(a, b, ...): cells of the first area lead; cells without a number
 * are 0. s.n[1] is the product, s.i[0] the next factor. */
int ff_product(FmCall *c)
{
    FmRange r, q;
    FmCell at;
    FmVal v;
    FmNum n;
    u8 i;
    int rc;

    for (i = 0; i < c->argc; i++)
        if (c->arg[i].type != FMV_AREA)
            return product_of_arrays(c);
    rc = fm_arg_area(c, 0, &r);
    if (rc)
        return rc;
    for (i = 1; i < c->argc; i++) {
        rc = fm_arg_area(c, i, &q);
        if (rc)
            return rc;
        if (q.r1 - q.r0 != r.r1 - r.r0 || q.c1 - q.c0 != r.c1 - r.c0)
            return FME_VALUE;
    }
    for (;;) {
        if (c->s.i[0] == 0) {
            rc = fm_next_number(c, 0, 0, &v);
            if (rc == FM_LAST)
                return fm_ret_num(c, &c->s.n[0]);
            if (rc)
                return rc;
            fm_val_num(&v, &c->s.n[1]);
            c->s.i[0] = 1;
        }
        for (; c->s.i[0] < c->argc; c->s.i[0]++) {
            q = c->arg[c->s.i[0]].u.r;
            at.sheet = q.sheet;
            at.row = (u16)(q.r0 + (c->at.row - r.r0));
            at.col = (u8)(q.c0 + (c->at.col - r.c0));
            rc = fm_fetch(c, &at, &v);
            if (rc)
                return rc;
            if (v.type == FMV_ERR)
                return v.err;
            n = fm_zero;
            if (is_number(&v))
                fm_val_num(&v, &n);
            rc = fm_mul(&c->s.n[1], &c->s.n[1], &n);
            if (rc)
                return rc;
        }
        rc = fm_add(&c->s.n[0], &c->s.n[0], &c->s.n[1]);
        if (rc)
            return rc;
        c->s.i[0] = 0;
    }
}

/* ---- order ----
 * The k-th smallest number without a copy of the numbers: each pass over the
 * cells counts those below and those equal to a pivot, and picks a pivot for
 * the next pass from either side. About 2 log2(n) passes. */
enum { Q_FIRST, Q_COUNT, Q_NEXT };
#define HAVE_LO 0x10
#define HAVE_HI 0x20
#define LO 0                    /* the wanted number is above this ... */
#define HI 1                    /* ... and below this */
#define PIVOT 2
#define UNDER 3                 /* pivots for the next pass */
#define OVER 4
#define FOUND 5

/* Whether the n-th candidate replaces the ones before it: with a chance of
 * about 1/n, but always the same way. */
static int take(i32 n, u16 row)
{
    return n == 1 || (u16)((u16)((u32)n * 25173UL + row * 13849UL) >> 4) %
        (u16)GUS_MIN(n, 4000) == 0;
}

/* One pass; s.i[0] = k, s.i[1] = count below, s.i[2] = equal, s.i[3] = above
 * the pivot. */
static int one_pass(FmCall *c)
{
    FmVal v;
    FmNum n;
    int rc, r;

    while ((rc = fm_next_number(c, 0, 0, &v)) == 0) {
        fm_val_num(&v, &n);
        if (((c->phase & HAVE_LO) && fm_cmp(&n, &c->s.n[LO]) <= 0) ||
            ((c->phase & HAVE_HI) && fm_cmp(&n, &c->s.n[HI]) >= 0))
            continue;
        r = (c->phase & 0x0F) == Q_FIRST ? 1 : fm_cmp(&n, &c->s.n[PIVOT]);
        if (r == 0) {
            c->s.i[2]++;
        } else if (r < 0) {
            if (take(++c->s.i[1], c->at.row))
                c->s.n[UNDER] = n;
        } else if (take(++c->s.i[3], c->at.row)) {
            c->s.n[OVER] = n;
        }
    }
    return rc;
}

/* PERCENTILE(a, p) and QUARTILE(a, q): the place among n numbers, from 1. The
 * fraction, what is to be taken of the number above, takes the place of p. */
static int place_of(FmCall *c, i32 n, i32 *k)
{
    FmNum p, m;
    int rc = fm_arg_num(c, 1, &p);

    if (rc)
        return rc;
    if (c->def->what == O_QUARTILE) {
        fm_from_i32(&m, 4);
        fm_floor(&p, &p);
        fm_div(&p, &p, &m);
    }
    if (p.hi >> 31 || fm_cmp(&p, &fm_one) > 0)
        return FME_NUM;
    fm_from_i32(&m, n - 1);
    fm_mul(&p, &p, &m);
    fm_to_i32(&p, k);
    fm_from_i32(&m, *k);
    fm_sub(&p, &p, &m);
    ++*k;
    c->arg[1].type = FMV_NUM;
    c->arg[1].u.n = p;
    return 0;
}

int ff_select(FmCall *c)
{
    FmVal v;
    FmNum n;
    i32 k = 0, total;
    int rc, what = c->def->what;

    if (what != O_MEDIAN && c->arg[1].type == FMV_AREA) {
        rc = fm_arg_value(c, 1);
        if (rc)
            return rc;
    }
    while ((c->phase & 0x0F) != Q_NEXT) {
        rc = one_pass(c);
        if (rc != FM_LAST)
            return rc;
        if ((c->phase & 0x0F) == Q_FIRST) {     /* now the count is known */
            total = c->s.i[3];
            if (total == 0)
                return FME_NUM;
            if (what == O_MEDIAN) {
                k = (total + 1) / 2;
            } else if (what >= O_PERCENTILE) {
                rc = place_of(c, total, &k);
                if (rc)
                    return rc;
            } else {
                rc = fm_arg_int(c, 1, &k);
                if (rc)
                    return rc;
                if (k < 1 || k > total)
                    return FME_NUM;
                if (what == O_LARGE)
                    k = total + 1 - k;
            }
            c->s.i[0] = k;
            c->s.n[PIVOT] = c->s.n[OVER];
            c->phase = (u8)(Q_COUNT |
                            ((what == O_MEDIAN && !(total & 1)) ||
                             (what >= O_PERCENTILE && c->arg[1].u.n.hi)
                             ? 0x40 : 0));
        } else if (c->s.i[0] <= c->s.i[1]) {
            c->s.n[HI] = c->s.n[PIVOT];
            c->phase |= HAVE_HI;
            c->s.n[PIVOT] = c->s.n[UNDER];
        } else if (c->s.i[0] <= c->s.i[1] + c->s.i[2]) {
            if (!(c->phase & 0x40))
                return fm_ret_num(c, &c->s.n[PIVOT]);
            if (c->s.i[0] < c->s.i[1] + c->s.i[2])  /* the next is equal */
                return fm_ret_num(c, &c->s.n[PIVOT]);
            c->phase = Q_NEXT;
            c->s.i[3] = 0;
            break;
        } else {
            c->s.i[0] -= c->s.i[1] + c->s.i[2];
            c->s.n[LO] = c->s.n[PIVOT];
            c->phase |= HAVE_LO;
            c->s.n[PIVOT] = c->s.n[OVER];
        }
        c->s.i[1] = c->s.i[2] = c->s.i[3] = 0;
    }
    /* the median of an even count: the smallest number above, too */
    while ((rc = fm_next_number(c, 0, 0, &v)) == 0) {
        fm_val_num(&v, &n);
        if (fm_cmp(&n, &c->s.n[PIVOT]) > 0 &&
            (c->s.i[3] == 0 || fm_cmp(&n, &c->s.n[FOUND]) < 0)) {
            c->s.n[FOUND] = n;
            c->s.i[3] = 1;
        }
    }
    if (rc != FM_LAST)
        return rc;
    if (what >= O_PERCENTILE) {
        rc = fm_sub(&n, &c->s.n[FOUND], &c->s.n[PIVOT]);
        if (!rc)
            rc = fm_mul(&n, &n, &c->arg[1].u.n);
        if (!rc)
            rc = fm_add(&n, &n, &c->s.n[PIVOT]);
        return rc ? rc : fm_ret_num(c, &n);
    }
    rc = fm_add(&n, &c->s.n[PIVOT], &c->s.n[FOUND]);
    if (rc)
        return rc;
    fm_from_i32(&c->s.n[FOUND], 2);
    fm_div(&n, &n, &c->s.n[FOUND]);
    return fm_ret_num(c, &n);
}
