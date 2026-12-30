/* fflook.c -- looking things up in tables. */
#include "form_int.h"
#include "fmwhat.h"

/* Values that a sorted search compares with each other. */
static int kind_of(const FmVal *v)
{
    switch (v->type) {
    case FMV_TEXT:
        return 1;
    case FMV_BOOL:
        return 2;
    case FMV_INT:
    case FMV_NUM:
        return 0;
    default:
        return -1;
    }
}

/* Searches argument i, a single row or column, for c->arg[0]. mode 0: equal;
 * 1: the last one not above the key, in ascending order; -1: the last one not
 * below it, in descending order. Returns 0 with the place (from 0) in
 * s.i[0], or what the function returns. */
static int search(FmCall *c, u8 i, i32 mode)
{
    const FmVal *key = &c->arg[0];
    const FmVal *a = &c->arg[i];
    FmVal v;
    i32 at;
    int rc, k, kind;

    if (key->type == FMV_EMPTY || key->type == FMV_NONE)
        return FME_NA;
    kind = kind_of(key);
    for (;;) {
        rc = fm_scan(c, i, i, &v);
        if (rc == FM_LAST)
            break;
        if (rc)
            return rc;
        if (kind_of(&v) != kind)
            continue;
        at = (i32)c->at.row + c->at.col + 1;
        if (a->type != FMV_ARRAY)
            at -= (i32)a->u.r.r0 + a->u.r.c0;
        else if (c->def->what == K_VLOOKUP ? c->at.col != 0
                 : c->def->what == K_HLOOKUP && c->at.row != 0)
            continue;
        k = fm_val_cmp(&v, key);
        if (mode == 0) {
            if (k == 0) {
                c->s.i[0] = at;
                break;
            }
        } else {
            if (mode > 0 ? k > 0 : k < 0)
                break;
            c->s.i[0] = at;
        }
    }
    c->at_on = 0;                   /* the scan may have been cut short */
    if (c->s.i[0] == 0)
        return FME_NA;
    c->s.i[0]--;
    return 0;
}

/* An argument that is a range, or an array: then as if it lay in A1. */
static int table_of(FmCall *c, u8 i, FmRange *r)
{
    u16 rows, cols;

    if (c->arg[i].type != FMV_ARRAY)
        return fm_arg_area(c, i, r);
    fm_shape(&c->arg[i], &rows, &cols);
    r->sheet = r->c0 = 0;
    r->r0 = 0;
    r->r1 = (u16)(rows - 1);
    r->c1 = (u8)(cols - 1);
    return 0;
}

/* The value of a cell in table i as the result. */
static int result(FmCall *c, u8 i, const FmCell *at)
{
    FmVal v;
    int rc = 0;

    if (c->arg[i].type == FMV_ARRAY)
        fm_elem(c->eval, &c->arg[i], at->row, at->col, &v);
    else
        rc = fm_fetch(c, at, &v);
    if (rc)
        return rc;
    if (v.type == FMV_ERR)
        return v.err;
    if (v.type == FMV_TEXT) {
        memcpy(c->text, v.u.t, v.len);
        return fm_ret_text(c, v.len);
    }
    *c->ret = v;
    return 0;
}

/* A row or a column of an array, or all of it. */
static int part_of(FmCall *c, const FmRange *r, i32 row, i32 col)
{
    FmEval *e = c->eval;
    const FmArr *from = c->arg[0].u.a;
    FmArr *a = fm_arr_new(e, row ? 1 : from->rows, col ? 1 : from->cols);
    u16 i, j, n = 0;

    if (!a)
        return FME_NUM;
    for (i = 0; i < a->rows; i++)
        for (j = 0; j < a->cols; j++)
            fm_arr_set(a, n++, &from->v[(row ? row - 1 : i) * (r->c1 + 1) +
                                        (col ? col - 1 : j)]);
    fm_charge(e, (u16)(n / 8));
    fm_arr_val(c->ret, a);
    return 0;
}

static int index_of(FmCall *c, i32 row, i32 col)
{
    FmRange r;
    FmCell at;

    table_of(c, 0, &r);
    if (c->argc == 2 && r.r0 == r.r1) {     /* one row: the column */
        col = row;
        row = 1;
    }
    if (row < 0 || col < 0)
        return FME_VALUE;
    if (row > (i32)r.r1 - r.r0 + 1 || col > (i32)r.c1 - r.c0 + 1)
        return FME_REF;
    if (row == 0 || col == 0) {             /* all of a column or a row */
        if (c->arg[0].type == FMV_ARRAY)
            return part_of(c, &r, row, col);
        c->ret->type = FMV_AREA;
        c->ret->u.r = r;
        if (row)
            c->ret->u.r.r0 = c->ret->u.r.r1 = (u16)(r.r0 + row - 1);
        if (col)
            c->ret->u.r.c0 = c->ret->u.r.c1 = (u8)(r.c0 + col - 1);
        return 0;
    }
    at.sheet = r.sheet;
    at.row = (u16)(r.r0 + row - 1);
    at.col = (u8)(r.c0 + col - 1);
    return result(c, 0, &at);
}

/* The number of argument i, `none` if it is left out. */
static int number_at(FmCall *c, u8 i, i32 none, i32 *v)
{
    *v = none;
    if (i >= c->argc)
        return 0;
    if (c->arg[i].type == FMV_NONE) {
        *v = 0;
        return 0;
    }
    return fm_arg_int(c, i, v);
}

/* Phases: 0 arguments that are cells get their values; 1 search; 2 result. */
int ff_look(FmCall *c)
{
    FmRange r;
    FmCell at;
    i32 k, n;
    u8 i, table;
    int rc, what = c->def->what;

    table = (u8)(what == K_INDEX ? 0 : 1);
    if (c->phase == 0) {
        for (i = 0; i < c->argc; i++) {
            if (i == table || (what == K_LOOKUP && i == 2))
                continue;
            rc = fm_arg_value(c, i);
            if (rc)
                return rc;
        }
        for (i = table; i < c->argc; i++) {
            if (i != table && !(what == K_LOOKUP && i == 2))
                continue;
            rc = table_of(c, i, &r);
            if (rc)
                return rc;
            if ((what == K_MATCH || what == K_LOOKUP) &&
                r.r0 != r.r1 && r.c0 != r.c1)
                return FME_NA;
        }
        if (what == K_VLOOKUP || what == K_HLOOKUP) {
            /* search the first column; the rest is found by its number */
            rc = fm_arg_int(c, 2, &n);
            if (rc)
                return rc;
            if (n < 1)
                return FME_VALUE;
            if (n > (what == K_VLOOKUP ? (i32)r.c1 - r.c0
                                       : (i32)r.r1 - r.r0) + 1)
                return FME_REF;
            c->s.i[1] = n - 1;
            if (c->arg[1].type == FMV_ARRAY)
                ;                       /* search() looks only there */
            else if (what == K_VLOOKUP)
                c->arg[1].u.r.c1 = r.c0;
            else
                c->arg[1].u.r.r1 = r.r0;
        }
        c->phase = 1;
    }
    if (what == K_INDEX) {
        rc = number_at(c, 1, 1, &k);
        if (!rc)
            rc = number_at(c, 2, 1, &n);
        return rc ? rc : index_of(c, k, n);
    }
    if (c->phase == 1) {
        k = 1;
        rc = 0;
        if (what == K_MATCH) {
            rc = number_at(c, 2, 1, &k);
        } else if (what != K_LOOKUP && c->argc > 3) {
            int approx;

            rc = fm_arg_bool(c, 3, &approx);
            k = approx;
        }
        if (!rc)
            rc = search(c, 1, k > 0 ? 1 : k < 0 ? -1 : 0);
        if (rc)
            return rc;
        if (what == K_MATCH)
            return fm_ret_int(c, c->s.i[0] + 1);
        c->phase = 2;
    }
    k = c->s.i[0];
    table = (u8)(what == K_LOOKUP && c->argc > 2 ? 2 : 1);
    table_of(c, table, &r);
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    if (what == K_VLOOKUP) {
        at.row = (u16)(at.row + k);
        at.col = (u8)(at.col + c->s.i[1]);
    } else if (what == K_HLOOKUP) {
        at.col = (u8)(at.col + k);
        at.row = (u16)(at.row + c->s.i[1]);
    } else if (r.r0 != r.r1) {
        if (k > (i32)r.r1 - r.r0)
            return FME_NA;
        at.row = (u16)(at.row + k);
    } else {
        if (k > (i32)r.c1 - r.c0)
            return FME_NA;
        at.col = (u8)(at.col + k);
    }
    return result(c, table, &at);
}
