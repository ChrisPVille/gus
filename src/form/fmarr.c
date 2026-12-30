/* fmarr.c -- arrays: values with rows and columns that are in no cells.
 *
 * In an array formula, and in the arguments of a function with FMF_ARRAY, an
 * operator or a function that takes single values works on ranges element by
 * element, and what comes out is an array. Outside of those a range alone is
 * an error there; with an array beside it (a constant, a result) it is taken by
 * its elements, too.
 *
 * Each of these loops keeps its place in the evaluator (loop, loop_at), so
 * that it can stop at any element, for the time or for a cell without a value.
 * Areas are read as they are needed; they are not copied first. */
#include "form_int.h"

/* ---- memory ---- */

FmArr *fm_arr_new(FmEval *e, u32 rows, u32 cols)
{
    FmArr *a;
    u16 n;

    if (rows == 0 || cols == 0 || rows > FM_ARRAY_MAX || cols > FM_COLS ||
        rows * cols > FM_ARRAY_MAX)
        return NULL;
    n = (u16)(rows * cols);
    a = mem_pcalloc((u16)(sizeof(FmArr) + (n - 1) * sizeof(FmVal)));
    if (!a)
        return NULL;
    a->rows = (u16)rows;
    a->cols = (u16)cols;
    a->n = n;
    a->next = e->arrs;
    e->arrs = a;
    return a;
}

static void give_back(FmArr *a)
{
    FmArrText *t, *next;

    for (t = a->text; t; t = next) {
        next = t->next;
        mem_pfree(t);
    }
    mem_pfree(a);
}

void fm_arr_free(FmEval *e, FmArr *a)
{
    FmArr **p = &e->arrs;

    while (*p && *p != a)
        p = &(*p)->next;
    if (*p) {
        *p = a->next;
        give_back(a);
    }
}

void fm_arr_clear(FmArr *list)
{
    FmArr *next;

    for (; list; list = next) {
        next = list->next;
        give_back(list);
    }
}

FmAux *fm_aux(FmEval *e)
{
    if (!e->aux)
        e->aux = mem_palloc(sizeof(FmAux));
    return e->aux;
}

void fm_arr_val(FmVal *v, FmArr *a)
{
    v->type = FMV_ARRAY;
    v->err = 0;
    v->len = 0;
    v->u.a = a;
}

static void error(FmVal *v, int err)
{
    v->type = FMV_ERR;
    v->err = (u8)err;
    v->len = 0;
}

/* Room for a text that belongs to the array, or NULL. */
static char *text_room(FmArr *a, u16 n)
{
    FmArrText *t = a->text;
    u16 size;

    if (!t || t->size - t->used < n) {
        size = GUS_MAX(n, (u16)(a->n < 16 ? 64 : 512));
        t = mem_palloc((u16)(sizeof(FmArrText) + size));
        if (!t)
            return NULL;
        t->next = a->text;
        t->used = 0;
        t->size = size;
        a->text = t;
    }
    t->used = (u16)(t->used + n);
    return t->t + t->used - n;
}

void fm_arr_set(FmArr *a, u16 i, const FmVal *v)
{
    FmVal *to = &a->v[i];
    char *p;

    fm_val_copy(to, v);
    if (v->type == FMV_TEXT && v->len) {
        p = text_room(a, v->len);
        if (p) {
            memcpy(p, v->u.t, v->len);
            to->u.t = p;
        } else {
            error(to, FME_VALUE);
        }
    }
}

/* ---- shapes and elements ---- */

void fm_shape(const FmVal *v, u16 *rows, u16 *cols)
{
    *rows = *cols = 1;
    if (v->type == FMV_ARRAY) {
        *rows = v->u.a->rows;
        *cols = v->u.a->cols;
    } else if (v->type == FMV_AREA) {
        *rows = (u16)(v->u.r.r1 - v->u.r.r0 + 1);
        *cols = (u16)(v->u.r.c1 - v->u.r.c0 + 1);
    }
}

int fm_elem(FmEval *e, const FmVal *v, u16 row, u16 col, FmVal *r)
{
    FmCell at;
    u16 rows, cols;

    if (v->type != FMV_ARRAY && v->type != FMV_AREA) {
        fm_val_copy(r, v);
        return 0;
    }
    fm_shape(v, &rows, &cols);
    if (rows == 1)
        row = 0;
    if (cols == 1)
        col = 0;
    if (row >= rows || col >= cols) {
        error(r, FME_NA);
        return 0;
    }
    if (v->type == FMV_ARRAY) {
        fm_val_copy(r, &v->u.a->v[row * cols + col]);
        return 0;
    }
    at.sheet = v->u.r.sheet;
    at.row = (u16)(v->u.r.r0 + row);
    at.col = (u8)(v->u.r.c0 + col);
    r->type = FMV_EMPTY;
    r->err = 0;
    r->len = 0;
    if (!e->host->get) {
        error(r, FME_REF);
        return 0;
    }
    return fm_ev_usable(e, &at, e->host->get(e->host->ctx, &at, r), r);
}

/* The same, and the text is kept in e->text. */
static int take(FmEval *e, const FmVal *v, u16 row, u16 col, FmVal *r)
{
    int rc = fm_elem(e, v, row, col, r);

    if (rc == 0 && r->type == FMV_TEXT)
        fm_ev_text(e, r, r->u.t, r->len, e->used);
    return rc;
}

/* ---- loops ---- */

/* Begins a loop whose result has the size of the largest of the n values,
 * unless it is under way. 0: it cannot be that large. */
static int begin(FmEval *e, const FmVal *v, u8 n, u16 mask)
{
    u16 r, c, rows = 1, cols = 1;
    u8 i;

    if (e->loop)
        return 1;
    for (i = 0; i < n; i++)
        if (mask >> GUS_MIN(i, 15) & 1) {
            fm_shape(&v[i], &r, &c);
            rows = GUS_MAX(rows, r);
            cols = GUS_MAX(cols, c);
        }
    e->loop = fm_arr_new(e, rows, cols);
    e->loop_at = 0;
    e->loop_used = e->used;
    return e->loop != NULL;
}

/* The element that is next. 0: there is none; -1: no time. */
static int next(FmEval *e, u16 *row, u16 *col)
{
    if (e->loop_at >= e->loop->n)
        return 0;
    if (e->left == 0)
        return -1;
    e->left--;
    e->used = e->loop_used;
    *row = (u16)(e->loop_at / e->loop->cols);
    *col = (u16)(e->loop_at % e->loop->cols);
    return 1;
}

static void put(FmEval *e, const FmVal *v)
{
    fm_arr_set(e->loop, e->loop_at, v);
    e->loop_at++;
    e->used = e->loop_used;
}

/* The loop is done, or (ok 0) could not begin: its result takes the place of
 * the last n values. */
static void end(FmEval *e, u8 n, int ok)
{
    FmVal *v = &e->stack[e->sp - n];
    FmArr *a = e->loop;

    e->loop = NULL;
    fm_arr_done(e, v, n);
    e->sp = (u8)(e->sp - n + 1);
    e->used = e->base[e->sp - 1];
    if (ok)
        fm_arr_val(v, a);
    else
        error(v, FME_NUM);
}

int fm_arr_binary(FmEval *e, u8 op)
{
    const FmVal *a = &e->stack[e->sp - 2];
    FmVal x, y;
    u16 row, col;
    int rc, ok = begin(e, a, 2, 3);

    while (ok && (rc = next(e, &row, &col)) != 0) {
        if (rc < 0 || take(e, &a[0], row, col, &x) ||
            take(e, &a[1], row, col, &y))
            return EV_STOP;
        fm_ev_op(e, op, &x, &y);
        put(e, &x);
    }
    end(e, 2, ok);
    return 0;
}

int fm_arr_unary(FmEval *e, u8 op)
{
    const FmVal *a = &e->stack[e->sp - 1];
    FmVal x;
    u16 row, col;
    int rc, ok = begin(e, a, 1, 1);

    while (ok && (rc = next(e, &row, &col)) != 0) {
        if (rc < 0 || take(e, a, row, col, &x))
            return EV_STOP;
        fm_ev_unary(e, op, &x);
        put(e, &x);
    }
    end(e, 1, ok);
    return 0;
}

/* The test and both branches of an IF are on the stack. */
int fm_arr_if(FmEval *e)
{
    const FmVal *a = &e->stack[e->sp - 3];
    FmVal x, y;
    u16 row, col;
    int rc, truth, ok = begin(e, a, 3, 7);

    while (ok && (rc = next(e, &row, &col)) != 0) {
        if (rc < 0 || take(e, a, row, col, &x))
            return EV_STOP;
        rc = fm_ev_truth(e, &x, &truth);
        if (rc) {
            error(&y, rc);
        } else if (take(e, &a[truth ? 1 : 2], row, col, &y)) {
            return EV_STOP;
        }
        if (y.type == FMV_NONE || y.type == FMV_EMPTY) {
            y.type = FMV_INT;
            y.u.i = 0;
        }
        put(e, &y);
    }
    end(e, 3, ok);
    return 0;
}

/* ---- functions ---- */

/* The arguments of a function that are single values, as bits; all above the
 * 15th are as that one. */
static u16 singles(const FmFuncDef *d)
{
    if (!(d->flags & FMF_AREA))
        return 0xFFFFU;
    return (u16)((d->flags & FMF_ONE0 ? 1 : 0) |
                 (d->flags & FMF_ONE1 ? 2 : 0) |
                 (d->flags & FMF_ONE2 ? 4 : 0));
}

int fm_arr_lifts(const FmEval *e, const FmFuncDef *d, const FmVal *arg,
                 u8 argc)
{
    u16 mask = singles(d);
    u8 i;

    for (i = 0; i < argc; i++)
        if ((mask >> GUS_MIN(i, 15) & 1) && fm_many(e, &arg[i]))
            return 1;
    return 0;
}

/* Calls a function for each element. e->run says that it was called for the
 * one that is next, and goes on. */
int fm_arr_call(FmEval *e, const FmFuncDef *def, u8 argc)
{
    const FmFuncDef copy = *def, *d = &copy;    /* see fm_more_def */
    const FmVal *arg = &e->stack[e->sp - argc];
    FmCall *c = &e->call;
    const u16 mask = singles(d);
    u16 row, col, m = 0;
    FmVal v;
    u8 i;
    int rc, ok;

    for (i = 0; i < argc; i++)
        if (mask >> GUS_MIN(i, 15) & 1)
            m |= (u16)(1U << GUS_MIN(i, 15));
    ok = fm_aux(e) != NULL && begin(e, arg, argc, m);
    while (ok) {
        if (!e->run) {
            rc = next(e, &row, &col);
            if (rc == 0)
                break;
            if (rc < 0)
                return EV_STOP;
            rc = 0;
            for (i = 0; i < argc; i++) {
                if (!(m >> GUS_MIN(i, 15) & 1))
                    fm_val_copy(&e->aux->arg[i], &arg[i]);
                else if (take(e, &arg[i], row, col, &e->aux->arg[i]))
                    return EV_STOP;
                if (e->aux->arg[i].type == FMV_ERR && !rc &&
                    !(d->flags & FMF_ERRORS))
                    rc = e->aux->arg[i].err;
            }
            memset(c, 0, sizeof *c);
            c->arg = e->aux->arg;
            c->ret = &e->ret;
            c->text = e->out;
            c->eval = e;
            c->argc = argc;
            memset(&e->ret, 0, sizeof e->ret);
            if (rc) {
                error(&v, rc);
                put(e, &v);
                continue;
            }
            e->run = 1;
        }
        c->def = d;
        rc = d->fn(c);
        if (e->circ || rc == FM_YIELD)
            return EV_STOP;
        if (rc) {
            error(&v, rc);
        } else if (fm_elem(e, &e->ret, 0, 0, &v)) {
            return EV_STOP;
        }
        e->run = 0;
        put(e, &v);
        if (e->ret.type == FMV_ARRAY)
            fm_arr_free(e, e->ret.u.a);
    }
    end(e, argc, ok);
    return 0;
}

int fm_arg_array(FmCall *c, u8 i)
{
    FmEval *e = c->eval;
    FmVal *a = &c->arg[i], x;
    u16 row, col;
    int rc;

    if (a->type == FMV_ARRAY)
        return 0;
    if (a->type == FMV_ERR)
        return a->err;
    if (!begin(e, a, 1, 1))
        return FME_NUM;
    while ((rc = next(e, &row, &col)) != 0) {
        if (rc < 0 || fm_elem(e, a, row, col, &x))
            return FM_YIELD;
        put(e, &x);
    }
    fm_arr_val(a, e->loop);
    e->loop = NULL;
    return 0;
}

void fm_arr_done(FmEval *e, const FmVal *arg, u8 argc)
{
    u8 i;

    for (i = 0; i < argc; i++)
        if (arg[i].type == FMV_ARRAY &&
            !(e->ret.type == FMV_ARRAY && e->ret.u.a == arg[i].u.a))
            fm_arr_free(e, arg[i].u.a);
}

/* ---- constants and results ---- */

void fm_arr_list(FmEval *e, const u8 *p, FmVal *v)
{
    FmArr *a = fm_arr_new(e, p[3], p[4]);
    FmVal x;
    u16 i;

    if (!a) {
        error(v, FME_NUM);
        return;
    }
    p += 5;
    for (i = 0; i < a->n; i++, p += fm_op_len(p)) {
        memset(&x, 0, sizeof x);
        x.type = FMV_INT;
        switch (*p) {
        case OP_INT8:
            x.u.i = (i8)p[1];
            break;
        case OP_INT16:
            x.u.i = (i16)gus_get16(p + 1);
            break;
        case OP_INT32:
            x.u.i = (i32)gus_get32(p + 1);
            break;
        case OP_NUM:
            x.type = FMV_NUM;
            x.u.n.hi = gus_get32(p + 1);
            x.u.n.lo = gus_get32(p + 5);
            break;
        case OP_STR:
            x.type = FMV_TEXT;
            x.len = p[1];
            x.u.t = (const char *)p + 2;
            break;
        default:
            x.type = (u8)(*p == OP_BOOL ? FMV_BOOL : FMV_ERR);
            x.err = p[1];
            break;
        }
        fm_arr_set(a, i, &x);
    }
    fm_arr_val(v, a);
}

/* The value left on the stack is a range in an array formula: it becomes an
 * array. */
int fm_arr_finish(FmEval *e)
{
    return fm_arr_unary(e, OP_PLUS);
}

void fm_arr_result(FmEval *e, u16 row, u16 col, FmVal *v)
{
    FmNum n;

    if (e->circ)
        fm_val_copy(v, &e->ret);
    else
        (void)fm_elem(e, &e->stack[0], row, col, v);
    if (v->type == FMV_EMPTY || v->type == FMV_NONE) {
        v->type = FMV_INT;
        v->err = 0;
        v->len = 0;
        v->u.i = 0;
    } else if (v->type == FMV_NUM) {
        n = v->u.n;
        fm_val_set(v, &n);
    }
}

/* ---- the codes of the cells of an array formula ---- */

u16 fm_code_part(u8 *code, u16 down, u16 right)
{
    code[0] = OP_PART;
    gus_put16(code + 1, down);
    gus_put16(code + 3, right);
    return 5;
}

int fm_array_range(const FmCell *at, const u8 *code, u16 len, FmRange *r)
{
    u16 rows, cols;

    if (fm_code_array(code, len, &rows, &cols) != FM_ARR_ANCHOR ||
        (u32)at->row + rows > FM_ROWS || (u32)at->col + cols > FM_COLS)
        return 0;
    r->sheet = at->sheet;
    r->r0 = at->row;
    r->r1 = (u16)(at->row + rows - 1);
    r->c0 = at->col;
    r->c1 = (u8)(at->col + cols - 1);
    return 1;
}
