/* fmkind.c -- what a formula gives: a date, a time, an amount in the format
 * of a cell it refers to, or just a number. It goes through the code once and
 * calculates nothing. See fm_code_kind() in gusform.h. */
#include "form_int.h"
#include "fmwhat.h"

#define NOTHING 0xFF            /* a text, an empty range: it does not count */

typedef struct Walk {
    const FmKinds *k;
    const FmHost *h;
    u8 sp;
    u8 st[FM_STACK_MAX + 2];
} Walk;

static u8 class_of(const Walk *w, u8 kind)
{
    return kind == NOTHING ? FMK_PLAIN : w->k->cls[kind];
}

/* One kind for two values of which either may be the result. */
static u8 either(const Walk *w, u8 a, u8 b)
{
    u8 c = class_of(w, a);

    if (a == b || b == NOTHING)
        return a;
    if (a == NOTHING)
        return b;
    return c == class_of(w, b) ? c : FMK_PLAIN;
}

/* Of the last n values. */
static u8 all_of(const Walk *w, u8 n)
{
    u8 i, k = NOTHING;

    for (i = (u8)(w->sp - n); i < w->sp; i++)
        k = either(w, k, w->st[i]);
    return k;
}

static u8 binary(const Walk *w, u8 op, u8 a, u8 b)
{
    const u8 ca = class_of(w, a), cb = class_of(w, b);

    if (op == OP_CAT)
        return NOTHING;
    if (op != OP_ADD && op != OP_SUB)
        return FMK_PLAIN;
    if (ca == FMK_PLAIN && cb == FMK_PLAIN)
        return a == b && a != NOTHING ? a : FMK_PLAIN;
    if (ca == FMK_TIME && cb == FMK_TIME)
        return a == b ? a : FMK_TIME;
    if (cb == FMK_PLAIN)                /* a date and some days */
        return a;
    if (ca == FMK_PLAIN)
        return op == OP_ADD ? b : FMK_PLAIN;
    if (cb == FMK_TIME)                 /* a day and a time of day */
        return ca == FMK_DATE ? FMK_STAMP : a;
    if (ca == FMK_TIME && op == OP_ADD)
        return cb == FMK_DATE ? FMK_STAMP : b;
    return FMK_PLAIN;                   /* from one date to another: days */
}

#define AS_FIRST 0x80           /* a date in the format of its argument */
#define AS_ALL 0x81
#define AS_SUM 0x82             /* dates do not add up; times do */
#define AS_MEAN 0x83

/* What a function gives, or how to find out. By its number and not by its
 * name: a table of names would stay in the memory of DOS. */
static u8 rule(const FmFuncDef *d)
{
    if (d->fn == ff_date) {
        switch (d->what) {
        case D_DATE:
        case D_DATEVALUE:
        case D_TODAY:
            return FMK_DATE;
        case D_NOW:
            return FMK_STAMP;
        case D_TIME:
        case D_TIMEVALUE:
            return FMK_TIME;
        case D_EDATE:
        case D_EOMONTH:
            return AS_FIRST;
        }
    } else if (d->fn == ff_stat) {
        switch (d->what) {
        case S_SUM:
            return AS_SUM;
        case S_AVERAGE:
            return AS_MEAN;
        case S_MIN:
        case S_MAX:
            return AS_ALL;
        }
    } else if (d->fn == ff_flow) {
        if (d->what == F_IFERROR || d->what == F_IFNA)
            return AS_ALL;
    } else if (strcmp(d->name, "WORKDAY") == 0) {
        return AS_FIRST;
    }
    return FMK_PLAIN;
}

static u8 function(const Walk *w, const u8 *p)
{
    const FmFuncDef *d = fm_func_def(p[1]);
    u8 k, c, n = p[2];

    k = d != NULL ? rule(d) : (u8)FMK_PLAIN;
    if (k < AS_FIRST)
        return k;
    if (k == AS_FIRST) {
        k = n > 0 ? w->st[w->sp - n] : (u8)NOTHING;
        return class_of(w, k) == FMK_DATE ? k : FMK_DATE;
    }
    c = k;
    k = all_of(w, n);
    if (c != AS_ALL && (class_of(w, k) == FMK_DATE ||
                        class_of(w, k) == FMK_STAMP))
        return FMK_PLAIN;
    return c == AS_SUM && class_of(w, k) == FMK_TIME ? FMK_SPAN : k;
}

/* The kind of the cells of a range; FMK_UNKNOWN: the host says later. */
static u8 cells(const Walk *w, const FmRange *r)
{
    const int k = w->k->cells(w->k->ctx, r);

    return k < 0 ? (u8)NOTHING : (u8)k;
}

static u8 name(const Walk *w, u16 id)
{
    FmRange r;
    FmVal v;

    if (w->h->name_get == NULL ||
        w->h->name_get(w->h->ctx, id, &v, &r) != FM_NAME_RANGE)
        return FMK_PLAIN;
    return cells(w, &r);
}

int fm_code_kind(const FmHost *h, const FmKinds *k, const FmCell *at,
                 const u8 *code, u16 len)
{
    const u8 *p, *end = code + len;
    FmRange g;
    RefAt r;
    Walk w;
    u8 op, n, v;

    w.k = k;
    w.h = h;
    w.sp = 0;
    for (p = code; p < end; p += fm_op_len(p)) {
        op = *p;
        n = 0;                          /* values that it takes */
        if (IS_REF(op) || IS_AREA(op)) {
            v = NOTHING;
            if (fm_ref_get(p, at, &r)) {
                fm_ref_range(&r, &g);
                v = cells(&w, &g);
            }
        } else if (IS_BINARY(op)) {
            n = 2;
            v = w.sp < 2 ? (u8)FMK_PLAIN
                : binary(&w, op, w.st[w.sp - 2], w.st[w.sp - 1]);
        } else {
            v = FMK_PLAIN;
            switch (op) {
            case OP_STR:
            case OP_BOOL:
            case OP_ERR:
                v = NOTHING;
                break;
            case OP_NAME:
                v = name(&w, gus_get16(p + 1));
                break;
            case OP_FUNC:
                n = p[2];
                if (p[1] == FN_IF)      /* the test is gone: two branches */
                    n = 2;
                if (n > w.sp)
                    return FMK_PLAIN;
                v = p[1] == FN_IF ? all_of(&w, 2) : function(&w, p);
                break;
            case OP_BADFUNC:
                n = p[1];
                break;
            case OP_JF:
                if (w.sp > 0)
                    w.sp--;
                continue;
            case OP_JMP:
            case OP_PAREN:
            case OP_PLUS:
            case OP_MATRIX:
            case OP_ARRAY:
                continue;
            case OP_NEG:
                n = 1;
                if (w.sp > 0 && class_of(&w, w.st[w.sp - 1]) == FMK_PLAIN)
                    v = w.st[w.sp - 1];
                break;
            case OP_PCT:
                n = 1;
                break;
            case OP_PART:               /* as the first cell of the array */
                g.sheet = at->sheet;
                g.r0 = g.r1 = (u16)(at->row - gus_get16(p + 1));
                g.c0 = g.c1 = (u8)(at->col - gus_get16(p + 3));
                v = cells(&w, &g);
                break;
            }
        }
        if (v == FMK_UNKNOWN)
            return FMK_UNKNOWN;
        if (n > w.sp || w.sp - n > FM_STACK_MAX)
            return FMK_PLAIN;
        w.sp = (u8)(w.sp - n);
        w.st[w.sp++] = v;
    }
    return w.sp == 1 && w.st[0] != NOTHING ? w.st[0] : FMK_PLAIN;
}
