/* txxf.c -- the transform of two operations on text made on the same state, and
 * the bare form that goes to others (SY-9, docs/phase3/transform.md, 1.5). */
#include "tx_int.h"
#include "gusdoc.h"
#include "guscore.h"
#include <string.h>

#define ENDLESS 0x7FFFFFFFUL    /* behind an operation everything is retained */
#define HEAD_MAX 24             /* a retain, and a component without its bytes */

/* ================= the walk ================= */

/* One operation, gone through. */
typedef struct Side {
    TxScan s;
    const u8 *data;             /* what is left of the component at hand */
    u32 left;
    u16 mask, value;            /* of an insertion, value is its attributes */
    u8 kind;
    u8 joins;                   /* TX_JOINS */
} Side;

/* What both become, step by step: n characters each time. */
typedef struct Walk {
    Side s[2];
    const u8 *data;             /* what is inserted */
    u32 n;
    u16 mask[2], value[2];
    u8 kind[2];                 /* TXO_*, or 0: nothing */
    int rc;
} Walk;

/* One of the two operations. */
typedef struct Keys {
    const u8 *op;
    u16 n;
} Keys;

/* Receives one result and cuts it where it does not fit. */
typedef struct Out {
    u8 *buf;
    u16 len, cap;
    u32 pos;                    /* in the text as all so far leaves it */
    u32 gap;                    /* of that, retained since what was written */
    u32 n;                      /* waiting to be written, as more like it may */
    u16 mask, value;            /* follow; kind 0: nothing */
    u8 kind;
    u8 side, flags;
} Out;

typedef struct Xf {
    DocXf *x;
    Out out[2];
    Keys k[2];
    int rc;                     /* the first error */
} Xf;

/* The next component of a side that is part of the walk. */
static void side_next(Walk *w, int i)
{
    Side *s = &w->s[i];
    TxComp c;
    int rc;

    for (;;) {
        rc = tx_comp_next(&s->s, &c);
        if (rc <= 0 || c.tag != c.kind)
            break;
        if (c.kind < TXO_PROP) {
            if (c.n > 0)
                break;
        } else {
            w->rc = GE_UNSUPPORTED;
        }
    }
    if (rc > 0 && c.tag == c.kind) {
        s->kind = c.kind;
        s->left = c.n;
        s->data = c.data;
        s->mask = c.mask;
        s->value = c.kind == TXO_INSERT ? c.attr : (u16)(c.value & c.mask);
        s->joins = (u8)(c.kind == TXO_INSERT && TX_JOINS(&c));
        return;
    }
    if (rc != 0)
        w->rc = GE_FORMAT;
    s->kind = TXO_RETAIN;
    s->left = ENDLESS;
}

static void walk_begin(Walk *w, const Keys *k)
{
    int i;

    w->rc = GE_OK;
    for (i = 0; i < 2; i++) {
        w->s[i].s.p = k[i].op;
        w->s[i].s.end = k[i].op + k[i].n;
        side_next(w, i);
    }
}

static int is_attr(u8 kind)
{
    return kind == TXO_ATTR || kind == TXO_PATTR;
}

/* The next step: 1, or 0 at the end or after an error. */
static int walk_next(Walk *w)
{
    Side *a = &w->s[0], *b = &w->s[1], *s;
    u32 n;
    int i;

    if (w->rc != GE_OK)
        return 0;
    if (a->kind == TXO_INSERT || b->kind == TXO_INSERT) {
        /* At one place that of the earlier stands first, unless only the other
         * joins an insertion suggested in front of it: that would not grow
         * over it any more where the earlier has come first, but
         * would where it has not. */
        i = a->kind != TXO_INSERT ||
            (b->kind == TXO_INSERT && b->joins && !a->joins);
        s = &w->s[i];
        w->kind[i] = TXO_INSERT;
        w->kind[!i] = TXO_RETAIN;
        w->n = s->left;
        w->data = s->data;
        w->value[i] = s->value;
        side_next(w, i);
        return 1;
    }
    n = GUS_MIN(a->left, b->left);
    if (n == ENDLESS)
        return 0;
    w->n = n;
    w->kind[0] = a->kind;
    w->kind[1] = b->kind;
    w->mask[0] = a->mask;
    w->mask[1] = b->mask;
    if (a->kind == TXO_DELETE || b->kind == TXO_DELETE) {
        /* What one deletes is not there for the other. */
        if (a->kind == TXO_DELETE)
            w->kind[1] = 0;
        if (b->kind == TXO_DELETE)
            w->kind[0] = 0;
    } else if (a->kind == b->kind && is_attr(a->kind)) {
        /* The later wins the bits that both set. A style is always set as a
         * whole, so it is won as one. */
        w->mask[0] &= (u16)~b->mask;
        if (w->mask[0] == 0)
            w->kind[0] = TXO_RETAIN;
    }
    for (i = 0; i < 2; i++) {
        s = &w->s[i];
        w->value[i] = (u16)(s->value & w->mask[i]);
        if (is_attr(w->kind[i]) && w->mask[i] == 0)
            w->kind[i] = TXO_RETAIN;
        if (s->left == ENDLESS)
            continue;
        s->left -= n;
        if (s->left == 0)
            side_next(w, i);
    }
    return 1;
}

/* ================= the results ================= */

static void out_piece(Xf *f, Out *o)
{
    int rc;

    if (o->len > 0 && f->rc == GE_OK) {
        rc = f->x->emit(f->x->ctx, o->side, o->buf, o->len, o->flags);
        if (rc != GE_OK)
            f->rc = rc;
    }
    o->len = 0;
    o->gap = o->pos;            /* the next one begins at the start again */
    o->flags |= DOC_JOIN;
}

static void out_num(Out *o, u32 v)
{
    o->len = (u16)(o->len + gus_vput(o->buf + o->len, v));
}

static void out_bytes(Out *o, const u8 *p, u16 n)
{
    memcpy(o->buf + o->len, p, n);
    o->len = (u16)(o->len + n);
}

/* Room for a component of n bytes behind what is retained; 0: not even in a
 * piece of its own. */
static int out_room(Xf *f, Out *o, u16 n)
{
    for (;;) {
        u32 need = (u32)n + (o->gap > 0 ? 1 + gus_vlen(o->gap) : 0);

        if (need <= (u16)(o->cap - o->len))
            break;
        if (o->len == 0)
            return 0;
        out_piece(f, o);
    }
    if (o->gap > 0) {
        o->buf[o->len++] = TXO_RETAIN;
        out_num(o, o->gap);
        o->gap = 0;
    }
    return 1;
}

/* Writes what waits. */
static void out_rest(Xf *f, Out *o)
{
    const int attr = o->kind != TXO_DELETE;

    if (o->kind == 0)
        return;
    if (!out_room(f, o, (u16)(1 + gus_vlen(o->n) +
                              (attr ? gus_vlen(o->mask) + gus_vlen(o->value)
                                    : 0)))) {
        f->rc = GE_TOOBIG;
        return;
    }
    o->buf[o->len++] = o->kind;
    out_num(o, o->n);
    if (attr) {
        out_num(o, o->mask);
        out_num(o, o->value);
        o->pos += o->n;
    }
    o->kind = 0;
}

static void out_insert(Xf *f, Out *o, u16 attr, const u8 *p, u32 n)
{
    const u16 head = (u16)(1 + gus_vlen(attr));
    u16 k = (u16)n;

    out_rest(f, o);
    while (n > 0 && f->rc == GE_OK) {
        if (!out_room(f, o, (u16)(head + gus_vlen(k) + k))) {
            /* Longer than an operation once something stands before it. */
            if (o->cap < 2 * HEAD_MAX) {
                f->rc = GE_TOOBIG;
                return;
            }
            k = (u16)GUS_MIN(n, (u32)o->cap - HEAD_MAX);
            continue;
        }
        o->buf[o->len++] = TXO_INSERT;
        out_num(o, attr);
        out_num(o, k);
        out_bytes(o, p, k);
        o->pos += k;
        p += k;
        n -= k;
        k = (u16)n;
    }
}

/* Takes what one side does in a step of the walk. */
static void out_step(Xf *f, const Walk *w, int i)
{
    Out *o = &f->out[i];
    const u8 kind = w->kind[i];

    if (kind == 0)
        return;
    if (kind == TXO_INSERT) {
        out_insert(f, o, w->value[i], w->data, w->n);
    } else if (kind == TXO_RETAIN) {
        out_rest(f, o);
        o->gap += w->n;
        o->pos += w->n;
    } else if (o->kind == kind &&
               (kind == TXO_DELETE ||
                (o->mask == w->mask[i] && o->value == w->value[i]))) {
        o->n += w->n;
    } else {
        out_rest(f, o);
        o->kind = kind;
        o->n = w->n;
        o->mask = w->mask[i];
        o->value = w->value[i];
    }
}

/* ================= two operations ================= */

static void walk(Xf *f)
{
    Walk w;

    walk_begin(&w, f->k);
    while (f->rc == GE_OK && walk_next(&w)) {
        out_step(f, &w, 0);
        out_step(f, &w, 1);
    }
    if (f->rc == GE_OK)
        f->rc = w.rc;
}

int tx_op_transform(const u8 *a, u16 an, u8 aflags, const u8 *b, u16 bn,
                    u8 bflags, DocXf *x)
{
    Xf f;
    Out *o;
    int i;

    memset(&f, 0, sizeof f);
    f.x = x;
    f.k[0].op = a;
    f.k[0].n = an;
    f.k[1].op = b;
    f.k[1].n = bn;
    for (i = 0; i < 2; i++) {
        o = &f.out[i];
        o->cap = (u16)GUS_MIN(x->room / 2, TX_OP_MAX);
        o->buf = x->work + (i == 0 ? 0 : x->room / 2);
        o->side = (u8)(i == 0 ? DOC_XF_A : DOC_XF_B);
        o->flags = i == 0 ? aflags : bflags;
    }
    walk(&f);
    for (i = 0; i < 2 && f.rc == GE_OK; i++)
        out_rest(&f, &f.out[i]);
    out_piece(&f, &f.out[0]);
    out_piece(&f, &f.out[1]);
    return f.rc;
}

/* ================= the bare form ================= */

/* The length of a tag and the three numbers behind it. */
static u16 three_numbers(const u8 *at, const u8 *end)
{
    TxScan s;
    u32 v;
    int i;

    s.p = at + 1;
    s.end = end;
    for (i = 0; i < 3; i++)
        (void)tx_scan_num(&s, &v, 0xFFFFFFFFUL);
    return (u16)(s.p - at);
}

int tx_op_bare(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    TxScan s;
    TxComp c;
    Out o;
    const u8 *at;
    u16 keep;
    int rc;

    memset(&o, 0, sizeof o);
    o.buf = out;
    s.p = op;
    s.end = op + n;
    while (at = s.p, (rc = tx_comp_next(&s, &c)) > 0) {
        /* What is recorded stands behind the rest of a component. */
        keep = (u16)(s.p - at);
        if (c.tag != c.kind) {
            if (c.kind == TXO_DELETE)
                keep = (u16)(c.data - at);
            else if (is_attr(c.kind) || c.kind == TXO_ANCHOR)
                keep = three_numbers(at, s.p);
            else
                keep = (u16)(c.data + c.size - at);
        }
        if (keep > (u16)(cap - o.len))
            return GE_TOOBIG;
        out_bytes(&o, at, keep);
        out[o.len - keep] = c.kind;
    }
    if (rc == GE_OK)
        *outlen = o.len;
    return rc;
}
