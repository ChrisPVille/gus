/* fmeval.c -- runs the code of a formula.
 *
 * No recursion: the values wait on a stack inside FmEval, and a function
 * that reads many cells keeps its place in FmCall. So the work can stop
 * after any operation, also when a cell is needed that has no value yet:
 * then the operation is done again from its start later.
 *
 * Text values lie in e->text in the order of the stack; base[i] is where the
 * text of value i and of all above it begins. */
#include "form_int.h"

#if defined(__GNUC__) && defined(__m68k__)
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc")          /* see fmnum.c */
#endif

#define SIGN 0x80000000UL

#define IS_NUMERIC(v) ((u8)((v)->type - FMV_INT) <= FMV_NUM - FMV_INT)

void fm_val_num(const FmVal *v, FmNum *n)
{
    if (v->type == FMV_NUM)
        *n = v->u.n;
    else if (v->type == FMV_INT)
        fm_from_i32(n, v->u.i);
    else
        *n = v->type == FMV_BOOL && v->err ? fm_one : fm_zero;
}

void fm_val_set(FmVal *v, const FmNum *n)
{
    i32 i;

    v->err = 0;
    v->len = 0;
    /* Below 2^20 all of lo is behind the point: most fractions end here. */
    if ((n->lo == 0 || (n->hi & 0x7FFFFFFFUL) >= 0x41300000UL) &&
        fm_to_i32(n, &i) == FM_EXACT) {
        v->type = FMV_INT;
        v->u.i = i;
    } else {
        v->type = FMV_NUM;
        v->u.n = *n;
    }
}

int fm_val_to_num(const FmHost *h, const FmVal *v, FmNum *n)
{
    FmVal t;
    const char *fmt;

    if (v->type == FMV_ERR)
        return v->err;
    if (v->type == FMV_AREA || v->type == FMV_ARRAY)
        return FME_VALUE;
    if (v->type == FMV_TEXT) {
        if (!fm_text_num(v->u.t, v->len, h->dmy, &h->now, &t, &fmt))
            return FME_VALUE;
        fm_val_num(&t, n);
        return 0;
    }
    fm_val_num(v, n);
    return 0;
}

int fm_val_text(const FmVal *v, char *buf, const char **t, u16 *len)
{
    *t = buf;
    switch (v->type) {
    case FMV_INT:
        *len = (u16)gus_itoa(v->u.i, buf);
        return 0;
    case FMV_NUM:
        *len = fm_general(&v->u.n, 0, buf);
        return 0;
    case FMV_BOOL:
        *t = v->err ? "TRUE" : "FALSE";
        *len = (u16)(v->err ? 4 : 5);
        return 0;
    case FMV_TEXT:
        *t = v->u.t;
        *len = v->len;
        return 0;
    case FMV_ERR:
        return v->err;
    case FMV_AREA:
    case FMV_ARRAY:
        return FME_VALUE;
    default:
        *len = 0;
        return 0;
    }
}

/* Numbers come before text, text before booleans. */
static int order_of(const FmVal *v)
{
    return v->type == FMV_TEXT ? 1 : v->type == FMV_BOOL ? 2 : 0;
}

int fm_val_cmp(const FmVal *a, const FmVal *b)
{
    FmNum x, y;
    int oa, ob, r;

    if (a->type == FMV_INT && b->type == FMV_INT)
        return a->u.i < b->u.i ? -1 : a->u.i > b->u.i;
    oa = order_of(a);
    ob = order_of(b);
    if (a->type == FMV_EMPTY || a->type == FMV_NONE)
        oa = ob;
    if (b->type == FMV_EMPTY || b->type == FMV_NONE)
        ob = oa;
    if (oa != ob)
        return oa < ob ? -1 : 1;
    if (oa == 1) {                      /* empty: length 0 */
        u16 la = (u16)(a->type == FMV_TEXT ? a->len : 0);
        u16 lb = (u16)(b->type == FMV_TEXT ? b->len : 0);
        u16 n = GUS_MIN(la, lb);

        r = n ? gus_strnicmp(a->u.t, b->u.t, n) : 0;
        if (r)
            return r < 0 ? -1 : 1;
        return la < lb ? -1 : la > lb;
    }
    if (oa == 2)
        return (a->type == FMV_BOOL && a->err) -
            (b->type == FMV_BOOL && b->err);
    fm_val_num(a, &x);
    fm_val_num(b, &y);
    return fm_cmp15(&x, &y);
}

/* ---- the context ---- */

FmEval *fm_eval_new(const FmHost *h)
{
    FmEval *e = mem_palloc(sizeof(FmEval));

    fm_unit_wanted();
    if (e) {
        memset(e, 0, offsetof(FmEval, stack));
        e->host = h;
    }
    return e;
}

void fm_eval_free(FmEval *e)
{
    if (!e)
        return;
    fm_arr_clear(e->arrs);
    mem_pfree(e->aux);
    mem_pfree(e);
}

int fm_eval_begin(FmEval *e, const FmCell *at, const u8 *code, u16 len)
{
    if (len > FM_CODE_MAX)
        return GE_TOOBIG;
    if (code != e->code)
        memcpy(e->code, code, len);
    e->len = len;
    e->at = *at;
    e->pc = 0;
    e->sp = 0;
    e->run = e->blocked = e->circ = 0;
    e->used = e->cost = 0;
    e->arr = e->ifs = 0;
    if (e->arrs) {
        fm_arr_clear(e->arrs);
        e->arrs = e->loop = NULL;
    }
    return GE_OK;
}

const FmVal *fm_eval_result(const FmEval *e)
{
    return &e->ret;
}

void fm_eval_need(const FmEval *e, FmCell *c)
{
    *c = e->need;
}

/* The three parts that say how far a formula is. Its arrays go with them. */
MemH fm_eval_park(FmEval *e)
{
    u16 head = (u16)offsetof(FmEval, stack);
    u16 vals = (u16)(e->sp * sizeof(FmVal)), bases = (u16)(e->sp * 2);
    MemH h = mem_alloc((u16)(head + vals + bases + e->used));
    u8 *p;

    if (!h)
        return 0;
    p = mem_lock(h);
    memcpy(p, e, head);
    memcpy(p + head, e->stack, vals);
    memcpy(p + head + vals, e->base, bases);
    memcpy(p + head + vals + bases, e->text, e->used);
    mem_unlock(h);
    e->arrs = e->loop = NULL;
    e->aux = NULL;
    return h;
}

void fm_eval_drop(MemH h)
{
    FmArr *arrs;
    FmAux *aux;
    const u8 *p;

    if (!h)
        return;
    p = mem_lock(h);
    memcpy(&arrs, p + offsetof(FmEval, arrs), sizeof arrs);
    memcpy(&aux, p + offsetof(FmEval, aux), sizeof aux);
    mem_unlock(h);
    mem_free(h);
    fm_arr_clear(arrs);
    mem_pfree(aux);
}

void fm_eval_unpark(FmEval *e, MemH h, const u8 *code, u16 len)
{
    u16 head = (u16)offsetof(FmEval, stack), vals, bases;
    const u8 *p = mem_lock(h);

    fm_arr_clear(e->arrs);
    mem_pfree(e->aux);
    memcpy(e, p, head);
    vals = (u16)(e->sp * sizeof(FmVal));
    bases = (u16)(e->sp * 2);
    memcpy(e->stack, p + head, vals);
    memcpy(e->base, p + head + vals, bases);
    memcpy(e->text, p + head + vals + bases, e->used);
    mem_unlock(h);
    mem_free(h);
    if (code != e->code)
        memcpy(e->code, code, len);
    e->len = len;
}

void fm_charge(FmEval *e, u16 n)
{
    e->left = (u16)(e->left > n ? e->left - n : 0);
}

/* ---- the stack ---- */

static void set_err(FmVal *v, int err)
{
    v->type = FMV_ERR;
    v->err = (u8)err;
    v->len = 0;
}

static FmVal *push(FmEval *e, u8 type)
{
    FmVal *v = &e->stack[e->sp];

    e->base[e->sp++] = e->used;
    v->type = type;
    v->err = 0;
    v->len = 0;
    return v;
}

/* Gives value v of the stack this text, which may lie anywhere. It goes to
 * offset `to` of e->text, and all text after it is dropped. */
void fm_ev_text(FmEval *e, FmVal *v, const char *t, u16 len, u16 to)
{
    if (len > FM_TEXT_MAX || to + len > EV_TEXT) {
        set_err(v, FME_VALUE);
        e->used = to;
        return;
    }
    memmove(e->text + to, t, len);
    v->type = FMV_TEXT;
    v->len = len;
    v->u.t = e->text + to;
    e->used = (u16)(to + len);
}

/* What came back from the host for a cell: 0 if the value can be used. */
int fm_ev_usable(FmEval *e, const FmCell *c, int state, const FmVal *v)
{
    if (state == FM_CLEAN) {
        if (v->type != FMV_ERR || v->err != FME_CIRC)
            return 0;
    } else if (state == FM_STALE) {
        e->need = *c;
        e->blocked = 1;
        return EV_STOP;
    }
    e->circ = 1;
    return EV_STOP;
}

/* Puts the value of a reference in the place of the reference. */
static int deref(FmEval *e, FmVal *v)
{
    FmCell c;
    int rc;

    if (v->u.r.r0 != v->u.r.r1 || v->u.r.c0 != v->u.r.c1) {
        set_err(v, FME_VALUE);
        return 0;
    }
    c.sheet = v->u.r.sheet;
    c.row = v->u.r.r0;
    c.col = v->u.r.c0;
    if (!e->host->get) {
        set_err(v, FME_REF);
        return 0;
    }
    e->ret.type = FMV_EMPTY;
    rc = fm_ev_usable(e, &c, e->host->get(e->host->ctx, &c, &e->ret), &e->ret);
    if (rc)
        return rc;
    if (e->ret.type == FMV_TEXT) {
        fm_ev_text(e, v, e->ret.u.t, e->ret.len, e->used);
    } else {
        fm_val_copy(v, &e->ret);
        v->len = 0;
    }
    return 0;
}

/* ---- operators ---- */

/* + - * / of two integers when the result is one; returns 0 if not. */
static int int_op(u8 op, i32 a, i32 b, i32 *r)
{
    u32 u;
    i32 q;

    switch (op) {
    case OP_ADD:
        u = (u32)a + (u32)b;
        if (((u32)a ^ u) & ((u32)b ^ u) & SIGN)
            return 0;
        *r = (i32)u;
        return 1;
    case OP_SUB:
        u = (u32)a - (u32)b;
        if (((u32)a ^ (u32)b) & ((u32)a ^ u) & SIGN)
            return 0;
        *r = (i32)u;
        return 1;
    case OP_MUL:
        if ((i16)a != a || (i16)b != b)
            return 0;
        *r = (i32)(i16)a * (i16)b;
        return 1;
    default:
        if (b == 0 || b == -1)
            return 0;
        q = a / b;
        if (q * b != a)
            return 0;
        *r = q;                 /* r may be the place of a */
        return 1;
    }
}

static int power(FmNum *r, const FmNum *a, const FmNum *b)
{
    FmX x, y;
    int rc = fm_card_power(r, a, b);

    if (rc != FM_NOCARD)
        return rc;
    fx_from(&x, a);
    fx_from(&y, b);
    rc = fx_pow(&x, &x, &y);
    return rc ? rc : fx_to(r, &x);
}

static void arithmetic(FmEval *e, u8 op, FmVal *a, const FmVal *b)
{
    FmNum x, y;
    int rc;

    if (a->type == FMV_INT && b->type == FMV_INT && op != OP_POW &&
        int_op(op, a->u.i, b->u.i, &a->u.i))
        return;
    if (fm_unit && fm_unit->value && op < OP_POW && IS_NUMERIC(a) &&
        IS_NUMERIC(b) && b->u.n.hi != 0 &&      /* or u.i, in its place */
        fm_unit->value(op - OP_ADD, a, b))
        return;
    if (a->type == FMV_NUM && b->type == FMV_NUM && op != OP_POW) {
        rc = op == OP_MUL ? fm_mul(&a->u.n, &a->u.n, &b->u.n)
            : op == OP_ADD ? fm_add(&a->u.n, &a->u.n, &b->u.n)
            : op == OP_SUB ? fm_sub(&a->u.n, &a->u.n, &b->u.n)
            : fm_div(&a->u.n, &a->u.n, &b->u.n);
        if (rc)
            set_err(a, rc);
        return;
    }
    rc = 0;
    if (a->type == FMV_INT)
        fm_from_i32(&x, a->u.i);
    else
        rc = fm_val_to_num(e->host, a, &x);
    if (rc)
        ;
    else if (b->type == FMV_INT)
        fm_from_i32(&y, b->u.i);
    else
        rc = fm_val_to_num(e->host, b, &y);
    if (!rc) {
        switch (op) {
        case OP_ADD: rc = fm_add(&x, &x, &y); break;
        case OP_SUB: rc = fm_sub(&x, &x, &y); break;
        case OP_MUL: rc = fm_mul(&x, &x, &y); break;
        case OP_DIV: rc = fm_div(&x, &x, &y); break;
        default:
            fm_charge(e, (u16)(fm_wide ? 2 : b->type == FMV_INT ? 10 : 100));
            rc = power(&x, &x, &y);
            break;
        }
    }
    if (rc) {
        set_err(a, rc);
        return;
    }
    a->type = FMV_NUM;
    a->err = 0;
    a->u.n = x;
}

/* The order of two values that are numbers. */
static int numbers_cmp(const FmVal *a, const FmVal *b)
{
    FmNum x;

    if (a->type == FMV_INT) {
        if (b->type == FMV_INT)
            return a->u.i < b->u.i ? -1 : a->u.i > b->u.i;
        fm_from_i32(&x, a->u.i);
        return fm_cmp15(&x, &b->u.n);
    }
    if (b->type == FMV_NUM)
        return fm_cmp15(&a->u.n, &b->u.n);
    fm_from_i32(&x, b->u.i);
    return fm_cmp15(&a->u.n, &x);
}

static void compare(u8 op, FmVal *a, const FmVal *b)
{
    int c, r;

    if (a->type == FMV_ERR)
        return;
    if (b->type == FMV_ERR) {
        fm_val_copy(a, b);
        return;
    }
    c = fm_val_cmp(a, b);
    switch (op) {
    case OP_EQ: r = c == 0; break;
    case OP_NE: r = c != 0; break;
    case OP_LT: r = c < 0; break;
    case OP_LE: r = c <= 0; break;
    case OP_GT: r = c > 0; break;
    default: r = c >= 0; break;
    }
    a->type = FMV_BOOL;
    a->err = (u8)r;
}

static void concat(FmEval *e, FmVal *a, const FmVal *b)
{
    char ba[FM_NUMTEXT], bb[FM_NUMTEXT];
    const char *ta, *tb;
    u16 la, lb;
    int rc = fm_val_text(a, ba, &ta, &la);

    if (!rc)
        rc = fm_val_text(b, bb, &tb, &lb);
    if (!rc && la + lb > FM_TEXT_MAX)
        rc = FME_VALUE;
    if (rc) {
        set_err(a, rc);
        return;
    }
    memcpy(e->out, ta, la);
    memcpy(e->out + la, tb, lb);
    fm_ev_text(e, a, e->out, (u16)(la + lb),
               e->loop ? e->loop_used : e->base[e->sp - 2]);
}

void fm_ev_op(FmEval *e, u8 op, FmVal *a, const FmVal *b)
{
    if (op <= OP_POW)
        arithmetic(e, op, a, b);
    else if (op == OP_CAT)
        concat(e, a, b);
    else
        compare(op, a, b);
}

static int binary(FmEval *e, u8 op)
{
    FmVal *a = &e->stack[e->sp - 2], *b = a + 1;

    if (fm_many(e, a) || fm_many(e, b))
        return fm_arr_binary(e, op);
    if ((a->type == FMV_AREA && deref(e, a)) ||
        (b->type == FMV_AREA && deref(e, b)))
        return EV_STOP;
    fm_ev_op(e, op, a, b);
    e->sp--;
    if (a->type != FMV_TEXT)
        e->used = e->base[e->sp - 1];
    return 0;
}

void fm_ev_unary(FmEval *e, u8 op, FmVal *a)
{
    FmNum x, y;
    int rc;

    if (op == OP_PLUS || op == OP_PAREN)
        return;
    if (a->type == FMV_INT && op == OP_NEG && (u32)a->u.i != SIGN) {
        a->u.i = -a->u.i;
        return;
    }
    rc = fm_val_to_num(e->host, a, &x);
    if (!rc) {
        if (op == OP_NEG) {
            fm_neg(&x, &x);
        } else {
            fm_from_i32(&y, 100);
            rc = fm_div(&x, &x, &y);
        }
    }
    if (rc) {
        set_err(a, rc);
    } else {
        a->type = FMV_NUM;
        a->err = 0;
        a->u.n = x;
    }
}

static int unary(FmEval *e, u8 op)
{
    FmVal *a = &e->stack[e->sp - 1];

    if (op == OP_PAREN)
        return 0;
    if (fm_many(e, a))
        return fm_arr_unary(e, op);
    if (a->type == FMV_AREA && deref(e, a))
        return EV_STOP;
    fm_ev_unary(e, op, a);
    if (a->type != FMV_TEXT)
        e->used = e->base[e->sp - 1];
    return 0;
}

int fm_ev_truth(FmEval *e, const FmVal *a, int *truth)
{
    FmNum x;
    int rc;

    if (a->type == FMV_TEXT) {
        *truth = a->len == 4 && gus_strnicmp(a->u.t, "TRUE", 4) == 0;
        return *truth || (a->len == 5 &&
                          gus_strnicmp(a->u.t, "FALSE", 5) == 0)
            ? 0 : FME_VALUE;
    }
    rc = fm_val_to_num(e->host, a, &x);
    *truth = rc == 0 && x.hi != 0;
    return rc;
}

/* An IF whose test is an array calculates both branches, one after the other,
 * with the test below them on the stack: it is marked with err, and len is the
 * place of the JMP between the branches. */
static int waiting_test(const FmEval *e, u8 below, u16 jmp)
{
    const FmVal *a = &e->stack[e->sp - below];

    return e->ifs && e->sp >= below &&
        (a->type == FMV_ARRAY || a->type == FMV_AREA) && a->err &&
        a->len == jmp;
}

/* The end of an IF: the same with all three on the stack. */
static int if_ends(FmEval *e)
{
    u16 jmp;

    if (!e->ifs || e->sp < 3)
        return 0;
    jmp = e->stack[e->sp - 3].len;
    if (!waiting_test(e, 3, jmp) ||
        (u16)(jmp + 3 + gus_get16(e->code + jmp + 1)) != e->pc)
        return 0;
    if (fm_arr_if(e))
        return EV_STOP;
    e->ifs--;
    return 0;
}

/* The test of IF: goes to the second branch if it is false. An error skips
 * both and is the value. */
static int branch(FmEval *e, u16 distance)
{
    FmVal *a = &e->stack[e->sp - 1];
    int rc, truth;
    u16 to = (u16)(e->pc + 3 + distance);

    if (fm_many(e, a) && e->ifs < EV_IFS) {
        a->err = 1;
        a->len = (u16)(to - 3);
        e->ifs++;
        e->pc = (u16)(e->pc + 3);
        return 0;
    }
    if (a->type == FMV_AREA && deref(e, a))
        return EV_STOP;
    rc = fm_ev_truth(e, a, &truth);
    if (rc) {
        /* the JMP before the second branch knows where IF ends */
        set_err(a, rc);
        e->used = e->base[e->sp - 1];
        e->pc = (u16)(to + gus_get16(e->code + to - 2));
        return 0;
    }
    e->sp--;
    e->used = e->base[e->sp];
    e->pc = truth ? (u16)(e->pc + 3) : to;
    return 0;
}

/* ---- functions ---- */

/* The values of the arguments, as far as the function wants them. Returns
 * EV_STOP, 0, or an FME_* as a negative number. */
static int arguments(FmEval *e, const FmFuncDef *d, FmVal *arg, u8 argc)
{
    u8 i;

    for (i = 0; i < argc; i++) {
        if (arg[i].type == FMV_AREA && !(d->flags & FMF_AREA) &&
            deref(e, &arg[i]))
            return EV_STOP;
    }
    if (!(d->flags & FMF_ERRORS))
        for (i = 0; i < argc; i++)
            if (arg[i].type == FMV_ERR)
                return -(int)arg[i].err;
    return 0;
}

/* Begins or goes on with a function. */
static int call(FmEval *e, u8 id, u8 argc)
{
    const FmFuncDef *d = fm_func_def(id);
    const u8 flags = d->flags;          /* d may be gone after the call */
    FmCall *c = &e->call;
    FmVal *arg = &e->stack[e->sp - argc];
    int rc = 0;

    if (d->fn == NULL) {                /* whatever its arguments are */
        memset(&e->ret, 0, sizeof e->ret);
        if (e->host->lacked != NULL)
            *e->host->lacked = 1;
        rc = -FME_LITE;
    } else if ((e->arr || e->arrs) && fm_arr_lifts(e, d, arg, argc)) {
        return fm_arr_call(e, d, argc);
    } else if (!e->run) {
        rc = arguments(e, d, arg, argc);
        if (rc == EV_STOP)
            return EV_STOP;
        memset(c, 0, sizeof *c);
        c->def = d;
        c->arg = arg;
        c->ret = &e->ret;
        c->text = e->out;
        c->eval = e;
        c->argc = argc;
        memset(&e->ret, 0, sizeof e->ret);
        e->run = 1;
    }
    c->def = d;                 /* may have moved: see fm_more_def */
    if (rc == 0) {
        rc = d->fn(c);
        if (e->circ || rc == FM_YIELD)
            return EV_STOP;
    } else {
        rc = -rc;
    }
    e->run = 0;
    if (flags & FMF_ARRAY)
        e->arr--;
    if (e->arrs)
        fm_arr_done(e, arg, argc);
    if (argc == 0)
        push(e, FMV_EMPTY);
    else
        e->sp = (u8)(e->sp - argc + 1);
    if (rc)
        set_err(arg, rc);
    else if (e->ret.type == FMV_TEXT)
        fm_ev_text(e, arg, e->ret.u.t, e->ret.len, e->base[e->sp - 1]);
    else
        fm_val_copy(arg, &e->ret);
    if (arg->type != FMV_TEXT)
        e->used = e->base[e->sp - 1];
    return 0;
}

/* ---- operands ---- */

static void constant(FmEval *e, const u8 *p)
{
    FmVal *v;

    switch (*p) {
    case OP_INT8:
        push(e, FMV_INT)->u.i = (i8)p[1];
        break;
    case OP_INT16:
        push(e, FMV_INT)->u.i = (i16)gus_get16(p + 1);
        break;
    case OP_INT32:
        push(e, FMV_INT)->u.i = (i32)gus_get32(p + 1);
        break;
    case OP_NUM:
        v = push(e, FMV_NUM);
        v->u.n.hi = gus_get32(p + 1);
        v->u.n.lo = gus_get32(p + 5);
        break;
    case OP_BOOL:
        push(e, FMV_BOOL)->err = p[1];
        break;
    case OP_ERR:
        push(e, FMV_ERR)->err = p[1];
        break;
    case OP_BADNAME:
        push(e, FMV_ERR)->err = FME_NAME;
        break;
    case OP_STR:                /* it lies in e->code, which stays */
        v = push(e, FMV_TEXT);
        v->u.t = (const char *)p + 2;
        v->len = p[1];
        break;
    default:
        push(e, FMV_NONE);
        break;
    }
}

static void name_value(FmEval *e, u16 id)
{
    FmVal *v = push(e, FMV_EMPTY);
    FmVal t;
    FmRange r;

    t.type = FMV_EMPTY;
    if (!e->host->name_get)
        set_err(v, FME_NAME);
    else if (e->host->name_get(e->host->ctx, id, &t, &r) == FM_NAME_RANGE) {
        v->type = FMV_AREA;
        v->u.r = r;
    } else if (t.type == FMV_TEXT) {
        fm_ev_text(e, v, t.u.t, t.len, e->used);
    } else {
        fm_val_copy(v, &t);
    }
}

/* Whether a function is ROUND. */
static int is_round(u8 id)
{
    static u8 known;                /* its number */

    if (known == 0) {
        known = (u8)fm_func_find("ROUND", 5);
    }
    return id == known;
}

/* ---- the loop ---- */

/* A cell whose value an operator takes: most operands are such. */
static int cell_value(FmEval *e, const u8 *p)
{
    FmVal *v = &e->stack[e->sp];
    u8 op = *p;
    u16 row, used = e->used;
    FmCell c;
    int state;

    c.sheet = e->at.sheet;
    if (op & REF_SHEET)
        c.sheet = *++p;
    row = (u16)((u16)(p[1] << 8) | p[2]);
    c.col = p[3];
    if (row == REF_DEAD_ROW || !e->host->get) {
        push(e, FMV_ERR)->err = FME_REF;
    } else {
        if (!(op & REF_ROW))
            row = (u16)((row + e->at.row) & (FM_ROWS - 1));
        if (!(op & REF_COL))
            c.col = (u8)(c.col + e->at.col);
        c.row = row;
        v->type = FMV_EMPTY;
        state = e->host->get(e->host->ctx, &c, v);
        if ((state != FM_CLEAN || v->type == FMV_ERR) &&
            fm_ev_usable(e, &c, state, v))
            return EV_STOP;
        if (v->type == FMV_TEXT)
            fm_ev_text(e, v, v->u.t, v->len, used);
        e->base[e->sp++] = used;
    }
    e->pc = (u16)(e->pc + (op & REF_SHEET ? 5 : 4));
    return 0;
}

/* The value that is left is the result. */
static int finish(FmEval *e)
{
    FmVal *v = &e->stack[0];

    if (e->sp == 0)
        push(e, FMV_EMPTY);
    if (fm_many(e, v)) {
        if (v->type == FMV_AREA && fm_arr_finish(e))
            return EV_STOP;
        if (v->type == FMV_ARRAY) {     /* its first element, for all others */
            FmArr *a = v->u.a;          /* see fm_arr_result */

            fm_val_copy(&e->ret, &a->v[0]);
            if (*e->code == OP_MATRIX)
                return 0;
            fm_val_copy(v, &e->ret);
        }
    }
    if (v->type == FMV_AREA && deref(e, v))
        return EV_STOP;
    if (v->type == FMV_NUM) {
        if (v->u.n.lo == 0 || (v->u.n.hi & 0x7FFFFFFFUL) >= 0x41300000UL) {
            FmNum n = v->u.n;

            fm_val_set(v, &n);
        }
    } else if (v->type == FMV_EMPTY || v->type == FMV_NONE) {
        v->type = FMV_INT;          /* =A1 with nothing in A1 */
        v->u.i = 0;
    }
    fm_val_copy(&e->ret, v);
    return 0;
}

/* One operation. The program counter moves on only when it is complete. */
static int step(FmEval *e)
{
    const u8 *p = e->code + e->pc;
    u8 op = *p;
    FmVal *v;
    RefAt r;
    int rc = 0;

    if (IS_BINARY(op)) {
        rc = binary(e, op);
        if (rc == 0)
            e->pc++;
        return rc;
    }
    if (IS_REF(op) && (op & REF_VALUE))
        return cell_value(e, p);
    if (IS_REF(op) || IS_AREA(op)) {
        if (fm_ref_get(p, &e->at, &r)) {
            v = push(e, FMV_AREA);
            if (IS_AREA(op)) {
                fm_ref_range(&r, &v->u.r);
            } else {
                v->u.r.sheet = r.sheet;
                v->u.r.r0 = v->u.r.r1 = r.r[0];
                v->u.r.c0 = v->u.r.c1 = r.c[0];
            }
        } else {
            push(e, FMV_ERR)->err = FME_REF;
        }
    } else {
        switch (op) {
        case OP_NEG:
        case OP_PLUS:
        case OP_PCT:
        case OP_PAREN:
            rc = unary(e, op);
            break;
        case OP_FUNC:
            rc = p[1] == FN_IF ? if_ends(e) : call(e, p[1], p[2]);
            break;
        case OP_BADFUNC:
            e->sp = (u8)(e->sp - p[1]);
            if (p[1])
                e->used = e->base[e->sp];
            push(e, FMV_ERR)->err = FME_NAME;
            break;
        case OP_JF:
            return branch(e, gus_get16(p + 1));
        case OP_JMP:
            e->pc = (u16)(e->pc + 3 +
                          (waiting_test(e, 2, e->pc) ? 0 : gus_get16(p + 1)));
            return 0;
        case OP_MATRIX:
        case OP_ARRAY:
            e->arr++;
            break;
        case OP_LIST:
            fm_arr_list(e, p, push(e, FMV_EMPTY));
            break;
        case OP_PART:           /* the host asked for the wrong cell */
            push(e, FMV_ERR)->err = FME_REF;
            break;
        case OP_NAME:
            name_value(e, gus_get16(p + 1));
            break;
        default:
            constant(e, p);
            break;
        }
    }
    if (rc == 0)
        e->pc = (u16)(e->pc + fm_op_len(p));
    return rc;
}

/* The operations that most formulas consist of, on numbers. Works until it
 * meets anything else, the end or the end of the budget; returns 1 if step()
 * has to go on, 0 at the end of the code or the budget, else EV_STOP. All it
 * does is the same as in step(), which does the rest. */
#define EV_OTHER 2

static int quick(FmEval *e)
{
    const u8 *p = e->code + e->pc, *end = e->code + e->len;
    FmVal *top = &e->stack[e->sp];      /* the first free one */
    u16 *base = &e->base[e->sp];
    u16 left = e->left, used = e->used, row;
    int (*get)(void *ctx, const FmCell *c, FmVal *v) = e->host->get;
    int rc = 0, c, state;
    FmNum x;
    FmCell at;
    u8 op;

    at.sheet = e->at.sheet;
    while (p < end && left) {
        op = *p;
        if (op & OP_REF) {
            if ((op & (0x60 | REF_VALUE | REF_SHEET)) != (OP_REF | REF_VALUE))
                goto other;
            row = (u16)((u16)(p[1] << 8) | p[2]);
            if (row == REF_DEAD_ROW || !get)
                goto other;
            if (!(op & REF_ROW))
                row = (u16)((row + e->at.row) & (FM_ROWS - 1));
            at.row = row;
            at.col = (u8)(op & REF_COL ? p[3] : p[3] + e->at.col);
            top->type = FMV_EMPTY;
            state = get(e->host->ctx, &at, top);
            left--;
            if (state != FM_CLEAN || top->type >= FMV_TEXT) {
                if ((state != FM_CLEAN || top->type == FMV_ERR) &&
                    fm_ev_usable(e, &at, state, top)) {
                    rc = EV_STOP;
                    break;
                }
                if (top->type == FMV_TEXT) {
                    fm_ev_text(e, top, top->u.t, top->len, used);
                    *base = used;
                    used = e->used;
                    base++;
                    top++;
                    p += 4;
                    continue;
                }
            }
            *base++ = used;
            top++;
            p += 4;
            continue;
        }
        switch (op) {
        case OP_INT8:
            top->type = FMV_INT;
            top->err = 0;
            top->len = 0;
            top->u.i = (i8)p[1];
            p += 2;
            break;
        case OP_INT16:
            top->type = FMV_INT;
            top->err = 0;
            top->len = 0;
            top->u.i = (i16)gus_get16(p + 1);
            p += 3;
            break;
        case OP_NUM:
            top->type = FMV_NUM;
            top->err = 0;
            top->len = 0;
            top->u.n.hi = gus_get32(p + 1);
            top->u.n.lo = gus_get32(p + 5);
            p += 9;
            break;
        case OP_ADD:
        case OP_SUB:
        case OP_MUL:
        case OP_DIV:
            if (!IS_NUMERIC(top - 2) || !IS_NUMERIC(top - 1))
                goto other;
            top--;
            base--;
            p++;
            left--;
            arithmetic(e, op, top - 1, top);
            continue;
        case OP_EQ:
        case OP_NE:
        case OP_LT:
        case OP_LE:
        case OP_GT:
        case OP_GE:
            if (!IS_NUMERIC(top - 2) || !IS_NUMERIC(top - 1))
                goto other;
            top--;
            base--;
            p++;
            left--;
            c = numbers_cmp(top - 1, top);
            c = op == OP_GT ? c > 0 : op == OP_LT ? c < 0
                : op == OP_EQ ? c == 0 : op == OP_GE ? c >= 0
                : op == OP_LE ? c <= 0 : c != 0;
            if (left && *p == OP_JF) {      /* a test of IF, as mostly */
                left--;
                top--;
                base--;
                p += 3 + (c ? 0 : gus_get16(p + 1));
                continue;
            }
            top[-1].type = FMV_BOOL;
            top[-1].err = (u8)c;
            continue;
        case OP_JMP:
            if (e->ifs)
                goto other;
            p += 3 + gus_get16(p + 1);
            left--;
            continue;
        case OP_FUNC:
            if (p[1] == FN_IF && !e->ifs) { /* only there for the text */
                p += 3;
                left--;
                continue;
            }
            if (p[2] != 2 || top[-1].type != FMV_INT ||
                top[-2].type != FMV_NUM || !is_round(p[1]))
                goto other;
            c = (int)GUS_MAX(GUS_MIN(top[-1].u.i, 400), -400);
            if (fm_round_dec(&x, &top[-2].u.n, (i16)c, 0))
                goto other;
            top--;
            base--;
            top[-1].u.n = x;
            top[-1].err = 0;
            top[-1].len = 0;
            p += 3;
            left--;
            continue;
        default:
            goto other;
        }
        *base++ = used;                     /* a constant */
        top++;
        left--;
    }
    goto out;
other:
    rc = EV_OTHER;
out:
    e->pc = (u16)(p - e->code);
    e->sp = (u8)(base - e->base);
    e->left = left;
    if (rc != EV_STOP)
        e->used = used;
    return rc;
}

int fm_eval_run(FmEval *e, u16 *budget)
{
    int rc = 0;

    e->left = *budget;
    e->blocked = 0;
    while (!rc) {
        if (e->pc >= e->len) {
            rc = finish(e);
            if (rc)
                break;
            *budget = e->left;
            return FM_DONE;
        }
        if (e->left == 0)
            break;
        if (!e->run && !e->loop) {  /* what goes on counts its own */
            rc = quick(e);
            if (rc != EV_OTHER)
                continue;
            e->left--;
        }
        rc = step(e);
    }
    if (e->cost < 1000)
        e->cost = (u16)(e->cost + *budget - e->left);
    *budget = e->left;
    if (e->circ) {
        set_err(&e->ret, FME_CIRC);
        return FM_DONE;
    }
    return e->blocked ? FM_BLOCKED : FM_MORE;
}

const FmVal *fm_eval_now(FmEval *e, const FmCell *at, const u8 *code, u16 len)
{
    u16 budget;
    int rc;

    if (fm_eval_begin(e, at, code, len)) {
        set_err(&e->ret, FME_VALUE);
        return &e->ret;
    }
    do {
        budget = 30000;
        rc = fm_eval_run(e, &budget);
    } while (rc == FM_MORE);
    if (rc == FM_BLOCKED)
        set_err(&e->ret, FME_CIRC);
    return &e->ret;
}

/* ---- for functions ---- */

int fm_fetch(FmCall *c, const FmCell *at, FmVal *v)
{
    FmEval *e = c->eval;

    if (e->left == 0)
        return FM_YIELD;
    e->left--;
    v->type = FMV_EMPTY;
    if (!e->host->get)
        return FME_REF;
    return fm_ev_usable(e, at, e->host->get(e->host->ctx, at, v), v) ? FM_YIELD : 0;
}

/* at_on: 0 not begun, 1 before argument at_arg, 2 inside its area. */
int fm_scan(FmCall *c, u8 first, u8 last, FmVal *v)
{
    FmEval *e = c->eval;
    const FmHost *h = e->host;
    const FmVal *a;
    int state, skip;

    for (;;) {
        a = &c->arg[c->at_arg];
        if (c->at_on == 2 && a->type == FMV_ARRAY) {
            if (e->left == 0)
                return FM_YIELD;
            e->left--;
            if (c->next.row < a->u.a->rows) {
                c->at = c->next;
                fm_val_copy(v, &a->u.a->v[c->at.row * a->u.a->cols +
                                          c->at.col]);
                if (c->next.col + 1U < a->u.a->cols) {
                    c->next.col++;
                } else {
                    c->next.col = 0;
                    c->next.row++;
                }
                if (v->type == FMV_EMPTY || v->type == FMV_NONE)
                    continue;
                return 0;
            }
            c->at_on = 1;
            c->at_arg++;
            continue;
        }
        if (c->at_on == 2) {
            if (e->left == 0)
                return FM_YIELD;
            e->left--;
            if (c->next.row <= a->u.r.r1 && h->next &&
                (state = h->next(h->ctx, &a->u.r, &c->next, v)) != FM_END) {
                if (c->skip && (skip = fm_sub_skips(c, &c->next)) != 0) {
                    if (skip == FM_SKIP_CELL && c->next.col < a->u.r.c1) {
                        c->next.col++;
                    } else {
                        c->next.col = a->u.r.c0;
                        c->next.row++;
                    }
                    continue;
                }
                if ((state != FM_CLEAN || v->type == FMV_ERR) &&
                    fm_ev_usable(e, &c->next, state, v))
                    return FM_YIELD;
                c->at = c->next;
                if (c->next.col < a->u.r.c1) {
                    c->next.col++;
                } else {
                    c->next.col = a->u.r.c0;
                    c->next.row++;
                }
                return 0;
            }
            c->at_on = 1;
            c->at_arg++;
            continue;
        }
        if (c->at_on == 0) {
            c->at_arg = first;
            c->at_on = 1;
            a = &c->arg[first];
        }
        if (c->at_arg > last || c->at_arg >= c->argc) {
            c->at_on = 0;
            return FM_LAST;
        }
        c->next.sheet = c->next.col = 0;
        c->next.row = 0;
        if (a->type == FMV_AREA) {
            c->next.sheet = a->u.r.sheet;
            c->next.row = a->u.r.r0;
            c->next.col = a->u.r.c0;
        } else if (a->type != FMV_ARRAY) {
            c->at_arg++;
            c->direct = 1;
            fm_val_copy(v, a);
            if (v->type == FMV_NONE) {
                v->type = FMV_INT;
                v->u.i = 0;
            }
            return 0;
        }
        c->at_on = 2;
        c->direct = 0;
    }
}

int fm_arg_value(FmCall *c, u8 i)
{
    FmEval *e = c->eval;
    FmVal *a = &c->arg[i], v;
    FmCell at;
    int rc;

    if (a->type == FMV_ARRAY && a->u.a->n == 1)
        fm_val_copy(a, &a->u.a->v[0]);
    if (a->type == FMV_ARRAY)
        return FME_VALUE;
    if (a->type != FMV_AREA)
        return a->type == FMV_ERR ? a->err : 0;
    if (a->u.r.r0 != a->u.r.r1 || a->u.r.c0 != a->u.r.c1)
        return FME_VALUE;
    at.sheet = a->u.r.sheet;
    at.row = a->u.r.r0;
    at.col = a->u.r.c0;
    rc = fm_fetch(c, &at, &v);
    if (rc)
        return rc;
    if (v.type == FMV_TEXT)             /* the host's copy may move */
        fm_ev_text(e, a, v.u.t, v.len, e->used);
    else
        fm_val_copy(a, &v);
    return a->type == FMV_ERR ? a->err : 0;
}

int fm_arg_num(FmCall *c, u8 i, FmNum *n)
{
    return fm_val_to_num(c->eval->host, &c->arg[i], n);
}

int fm_arg_int(FmCall *c, u8 i, i32 *v)
{
    FmNum n;
    int rc;

    if (c->arg[i].type == FMV_INT) {
        *v = c->arg[i].u.i;
        return 0;
    }
    rc = fm_arg_num(c, i, &n);
    if (rc)
        return rc;
    return fm_to_i32(&n, v) == FME_NUM ? FME_NUM : 0;
}

int fm_arg_bool(FmCall *c, u8 i, int *b)
{
    const FmVal *v = &c->arg[i];
    FmNum n;
    int rc;

    if (v->type == FMV_TEXT) {
        *b = v->len == 4 && gus_strnicmp(v->u.t, "TRUE", 4) == 0;
        return *b || (v->len == 5 && gus_strnicmp(v->u.t, "FALSE", 5) == 0)
            ? 0 : FME_VALUE;
    }
    rc = fm_arg_num(c, i, &n);
    *b = n.hi != 0;
    return rc;
}

int fm_arg_text(FmCall *c, u8 i, const char **t, u16 *len)
{
    static char buf[2][FM_NUMTEXT];
    static u8 which;

    which ^= 1;
    return fm_val_text(&c->arg[i], buf[which], t, len);
}

int fm_arg_area(FmCall *c, u8 i, FmRange *r)
{
    if (c->arg[i].type == FMV_ERR)
        return c->arg[i].err;
    if (c->arg[i].type != FMV_AREA)
        return FME_VALUE;
    *r = c->arg[i].u.r;
    return 0;
}

int fm_ret_num(FmCall *c, const FmNum *n)
{
    c->ret->type = FMV_NUM;
    c->ret->u.n = *n;
    return 0;
}

int fm_ret_int(FmCall *c, i32 v)
{
    c->ret->type = FMV_INT;
    c->ret->u.i = v;
    return 0;
}

int fm_ret_bool(FmCall *c, int b)
{
    c->ret->type = FMV_BOOL;
    c->ret->err = (u8)(b != 0);
    return 0;
}

int fm_ret_text(FmCall *c, u16 len)
{
    c->ret->type = FMV_TEXT;
    c->ret->u.t = c->text;
    c->ret->len = len;
    return 0;
}
