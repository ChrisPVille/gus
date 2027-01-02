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
    struct Xf *keys;            /* to be told of the keyed components */
    int rc;
} Walk;

/* The ids of one side's comments, to be quick about those the other has not. */
#define ID_MAP 16
typedef struct Keys {
    const u8 *op;
    u16 n;
    u16 first;                  /* offset of the first keyed component, or n */
    u16 last;                   /* the id met last */
    u8 order;                   /* 1 ids go up, 2 down, 3 neither */
    u8 props;
    u8 map[ID_MAP];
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

static void key_seen(Xf *f, int side, const u8 *at, const TxComp *c)
{
    Keys *k = &f->k[side];
    u8 order;

    if (k->first == k->n)
        k->first = (u16)(at - k->op);
    if (c->kind == TXO_PROP) {
        k->props = 1;
        return;
    }
    order = (u8)(k->last == 0 ? 0 : c->attr > k->last ? 1
                 : c->attr < k->last ? 2 : 3);
    k->order |= order;
    k->last = c->attr;
    k->map[(c->attr >> 3) % ID_MAP] |= (u8)(1 << (c->attr & 7));
}

/* The next component of a side that is part of the walk. */
static void side_next(Walk *w, int i)
{
    Side *s = &w->s[i];
    TxComp c;
    const u8 *at;
    int rc;

    for (;;) {
        at = s->s.p;
        rc = tx_comp_next(&s->s, &c);
        if (rc <= 0 || c.tag != c.kind)
            break;
        if (c.kind < TXO_PROP) {
            if (c.n > 0)
                break;
        } else if (w->keys != NULL) {
            key_seen(w->keys, i, at, &c);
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

static void walk_begin(Walk *w, const Keys *k, Xf *keys)
{
    int i;

    w->rc = GE_OK;
    w->keys = keys;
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

/* ================= the keyed components =================
 * They stand behind the walk, in the last piece: their positions are those
 * after all of it. */

/* What an operation does to one comment. */
typedef struct Cmt {
    const u8 *val;              /* its value; NULL: the range alone */
    const u8 *at;               /* the last component about it */
    u16 size;
    u16 id;
    u8 has;                     /* something */
    u8 gone;                    /* it takes it out */
    u8 flags;                   /* TXC_*, if there is a value */
    u8 reply;
    u32 from, to;
} Cmt;

static void cmt_add(Xf *f, Cmt *m, const TxComp *c, const u8 *at)
{
    TxCmt v;
    const u8 *a, *t;
    u16 na, nt;

    m->at = at;
    m->id = c->attr;
    m->has = 1;
    if (c->kind == TXO_ANCHOR) {
        m->from = c->at[0];
        m->to = c->at[1];
        if (m->from > m->to)
            f->rc = GE_FORMAT;
        return;
    }
    m->val = c->data;
    m->size = c->size;
    m->gone = (u8)(c->size == 0);
    if (m->gone)
        return;
    if (!tx_cmt_decode(c->data, c->size, &v, &a, &na, &t, &nt)) {
        f->rc = GE_FORMAT;
        return;
    }
    m->from = v.from;
    m->to = v.to;
    m->flags = v.flags;
    m->reply = (u8)TX_REPLY(&v);
}

/* All that an operation does to comment id. */
static void cmt_find(Xf *f, const Keys *k, u16 id, Cmt *m)
{
    TxScan s;
    TxComp c;
    const u8 *at;

    memset(m, 0, sizeof *m);
    if (!(k->map[(id >> 3) % ID_MAP] & 1 << (id & 7)))
        return;
    s.p = k->op + k->first;
    s.end = k->op + k->n;
    while (at = s.p, tx_comp_next(&s, &c) > 0)
        if (c.kind > TXO_PROP && c.attr == id)
            cmt_add(f, m, &c, at);
}

/* Moves a range that the other side has set over what side i becomes.
 * Nonzero: a deletion of it touches the range. */
static int range_over(Xf *f, int i, u8 flags, u32 *from, u32 *to)
{
    const u32 a = *from, b = *to;
    Walk w;
    u32 pos = 0, was = 0;       /* in the text after and before it */
    int touched = 0;

    walk_begin(&w, f->k, NULL);
    while (walk_next(&w)) {
        switch (w.kind[i]) {
        case 0:
            break;
        case TXO_INSERT:
            tx_cmt_widen(flags, from, to, pos, w.n,
                         w.value[i] & (w.data[0] == '\n' ? TXP_SUG_INS
                                                         : TXA_SUG_INS));
            pos += w.n;
            break;
        case TXO_DELETE:
            if ((was <= a && a <= was + w.n) || (was <= b && b <= was + w.n))
                touched = 1;
            *from = tx_cmt_moved(*from, pos, w.n);
            *to = tx_cmt_moved(*to, pos, w.n);
            was += w.n;
            break;
        default:
            pos += w.n;
            was += w.n;
        }
    }
    return touched;
}

static void put_range(Xf *f, int i, u16 id, u32 from, u32 to)
{
    Out *o = &f->out[i];

    if (!out_room(f, o, (u16)(1 + gus_vlen(id) + gus_vlen(from) +
                              gus_vlen(to)))) {
        f->rc = GE_TOOBIG;
        return;
    }
    o->buf[o->len++] = TXO_ANCHOR;
    out_num(o, id);
    out_num(o, from);
    out_num(o, to);
}

/* Writes m with another range. */
static void put_cmt(Xf *f, int i, const Cmt *m, u32 from, u32 to)
{
    Out *o = &f->out[i];
    TxScan s;
    u32 v;
    u16 size = 0;

    if (m->val == NULL) {
        put_range(f, i, m->id, from, to);
        return;
    }
    s.p = m->val;
    s.end = m->val + m->size;
    if (!m->gone) {
        (void)tx_scan_num(&s, &v, TX_MAX_LEN);
        (void)tx_scan_num(&s, &v, TX_MAX_LEN);
        size = (u16)(s.end - s.p + gus_vlen(from) + gus_vlen(to));
    }
    if (!out_room(f, o, (u16)(1 + gus_vlen(m->id) + gus_vlen(size) + size))) {
        f->rc = GE_TOOBIG;
        return;
    }
    o->buf[o->len++] = TXO_CMT;
    out_num(o, m->id);
    out_num(o, size);
    if (size > 0) {
        out_num(o, from);
        out_num(o, to);
        out_bytes(o, s.p, (u16)(s.end - s.p));
    }
}

/* What the comment is, if neither side says so itself. */
static u8 cmt_kind(Xf *f, u16 id)
{
    int k = f->x->kind_of != NULL ? f->x->kind_of(f->x->ctx, id) : -1;

    return (u8)(k < 0 ? 0 : k);
}

/* What side i does to a comment of which the other says nothing. */
static void cmt_alone(Xf *f, int i, const Cmt *m)
{
    u32 from = m->from, to = m->to;
    int touched = 0;

    if (!m->gone)
        touched = range_over(f, !i, m->val != NULL ? m->flags
                             : cmt_kind(f, m->id), &from, &to);
    put_cmt(f, i, m, from, to);
    /* A deletion names every range that it touches. */
    if (touched && !m->reply)
        put_range(f, !i, m->id, from, to);
}

/* Tells of the text of a comment that the earlier has written and the later
 * replaces. What a suggestion has there nobody has written. */
static void cmt_lost(Xf *f, const Cmt *a, const Cmt *b)
{
    TxCmt v;
    const u8 *who, *t, *u;
    u8 key[2];
    u16 n, nt, nu;

    if (f->x->note == NULL || (a->flags & TXC_SUG) ||
        !tx_cmt_decode(a->val, a->size, &v, &who, &n, &t, &nt) ||
        !tx_cmt_decode(b->val, b->size, &v, &who, &n, &u, &nu) ||
        (nt == nu && memcmp(t, u, nt) == 0))
        return;
    gus_put16(key, a->id);
    f->x->note(f->x->ctx, TX_LOST_CMT, DOC_XF_A, key, sizeof key, t, nt);
}

/* Both say something: the later wins, and both set the same range. */
static void cmt_both(Xf *f, const Cmt *a, const Cmt *b)
{
    u32 from = b->from, to = b->to;

    if (b->gone) {
        put_cmt(f, DOC_XF_B, b, 0, 0);
        return;
    }
    if (a->gone && b->val == NULL) {    /* no comment, no range */
        put_cmt(f, DOC_XF_A, a, 0, 0);
        return;
    }
    (void)range_over(f, DOC_XF_A, b->val != NULL ? b->flags
                     : a->val != NULL ? a->flags : cmt_kind(f, b->id),
                     &from, &to);
    put_cmt(f, DOC_XF_B, b, from, to);
    if (a->val != NULL && !a->gone && b->val != NULL)
        cmt_lost(f, a, b);
    if (b->val == NULL)
        put_cmt(f, DOC_XF_A, a, from, to);
    else
        put_range(f, DOC_XF_A, b->id, from, to);
}

/* The last change of a property in what s has still to come: 1 or 0. */
static int prop_find(TxScan s, const TxComp *key, TxComp *c)
{
    TxComp x;
    int found = 0;

    while (tx_comp_next(&s, &x) > 0)
        if (x.kind == TXO_PROP && x.klen == key->klen &&
            memcmp(x.key, key->key, x.klen) == 0) {
            *c = x;
            found = 1;
        }
    return found;
}

/* Property c of side i; s: what follows it. */
static void prop(Xf *f, int i, const TxComp *c, const TxScan *s)
{
    const Keys *k = &f->k[!i];
    Out *o = &f->out[i];
    TxScan other;
    TxComp x;

    if (prop_find(*s, c, &x))
        return;
    other.p = k->op + k->first;
    other.end = k->op + k->n;
    if (i == DOC_XF_A && k->props && prop_find(other, c, &x)) {
        if (f->x->note != NULL && (x.size != c->size ||
                                   memcmp(x.data, c->data, x.size) != 0))
            f->x->note(f->x->ctx, TX_LOST_PROP, DOC_XF_A, c->key, c->klen,
                       c->data, c->size);
        return;
    }
    if (!out_room(f, o, (u16)(1 + gus_vlen(c->klen) + c->klen +
                              gus_vlen(c->size) + c->size))) {
        f->rc = GE_TOOBIG;
        return;
    }
    o->buf[o->len++] = TXO_PROP;
    out_num(o, c->klen);
    out_bytes(o, c->key, c->klen);
    out_num(o, c->size);
    out_bytes(o, c->data, c->size);
}

static void keyed(Xf *f, int i)
{
    const Keys *k = &f->k[i];
    TxScan s;
    TxComp c;
    Cmt m, other;
    const u8 *at;

    s.p = k->op + k->first;
    s.end = k->op + k->n;
    while (at = s.p, f->rc == GE_OK && tx_comp_next(&s, &c) > 0) {
        if (c.kind == TXO_PROP) {
            prop(f, i, &c, &s);
            continue;
        }
        if (c.kind < TXO_PROP)
            continue;
        if (k->order == 3) {            /* there may be two about one */
            cmt_find(f, k, c.attr, &m);
            if (m.at != at)
                continue;
        } else {
            memset(&m, 0, sizeof m);
            cmt_add(f, &m, &c, at);
        }
        cmt_find(f, &f->k[!i], c.attr, &other);
        if (f->rc != GE_OK)
            break;
        if (!other.has)
            cmt_alone(f, i, &m);
        else if (i == DOC_XF_A)
            cmt_both(f, &m, &other);
    }
}

int tx_op_cmt_flags(const u8 *op, u16 n, u16 id)
{
    TxScan s;
    TxComp c;
    TxCmt v;
    const u8 *a, *t;
    u16 na, nt;
    int flags = -1;

    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0)
        if (c.kind == TXO_CMT && (id == 0 || c.attr == id) && c.size > 0 &&
            tx_cmt_decode(c.data, c.size, &v, &a, &na, &t, &nt))
            flags = v.flags;
    return flags;
}

/* ================= two operations ================= */

static void walk(Xf *f)
{
    Walk w;

    walk_begin(&w, f->k, f);
    while (f->rc == GE_OK && walk_next(&w)) {
        if (!f->x->only_b)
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
    f.k[0].n = f.k[0].first = an;
    f.k[1].op = b;
    f.k[1].n = f.k[1].first = bn;
    for (i = 0; i < 2; i++) {
        o = &f.out[i];
        o->cap = (u16)GUS_MIN(x->room / 2, TX_OP_MAX);
        o->buf = x->work + (i == 0 ? 0 : x->room / 2);
        o->side = (u8)(i == 0 ? DOC_XF_A : DOC_XF_B);
        o->flags = i == 0 ? aflags : bflags;
    }
    walk(&f);
    for (i = 0; i < 2 && f.rc == GE_OK; i++) {
        out_rest(&f, &f.out[i]);
        f.out[i].gap = 0;
    }
    for (i = 0; i < 2 && f.rc == GE_OK; i++)
        keyed(&f, i);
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

/* ================= for co-editing ================= */

static void co_share(void *model, int on)
{
    tx_doc_share((TxDoc *)model, on);
    tx_cmt_grant_only((TxDoc *)model, on);
}

static const char *co_word(void *model, int id)
{
    return tx_style_name((const TxDoc *)model, id);
}

static int co_word_id(void *model, const char *name)
{
    return tx_style_id((TxDoc *)model, name, 1);
}

static int co_kind(void *model, u16 id)
{
    TxComment c;
    const int i = tx_cmt_find((const TxDoc *)model, id);

    return i >= 0 && tx_cmt_get((const TxDoc *)model, i, &c) == GE_OK ? c.flags
                                                                      : -1;
}

/* A file does not keep a suggestion whose text is all gone, so a colleague who
 * has loaded the document does not know it any more. An undo that brings the text
 * back sends it whole in place of the new range. */
static int co_whole(void *model, const u8 *op, u16 n, u8 *out, u16 cap,
                    u16 *outlen)
{
    const TxDoc *d = (const TxDoc *)model;
    TxScan s;
    TxComp c;
    TxComment x;
    const u8 *at;
    u16 len = 0;
    int i, rc, some = 0;

    *outlen = 0;
    if (!(tx_op_kinds(op, n) & (1 << TXO_ANCHOR)))
        return GE_OK;
    s.p = op;
    s.end = op + n;
    while (at = s.p, (rc = tx_comp_next(&s, &c)) > 0) {
        if (c.kind == TXO_ANCHOR && c.at[0] < c.at[1] &&
            (i = tx_cmt_find(d, c.attr)) >= 0 && tx_cmt_get(d, i, &x) == GE_OK &&
            (x.flags & TXC_SUG) && x.from == x.to) {
            x.from = c.at[0];
            x.to = c.at[1];
            len = tx_op_add_cmt(out, len, cap, &x);
            if (len == 0)
                return GE_TOOBIG;
            some = 1;
            continue;
        }
        if ((u16)(s.p - at) > (u16)(cap - len))
            return GE_TOOBIG;
        memcpy(out + len, at, (u16)(s.p - at));
        len = (u16)(len + (s.p - at));
    }
    if (rc == GE_OK && some)
        *outlen = len;
    return rc;
}

/* A range for a suggestion that is not here: it was void when the server read its
 * file, and whoever sends this still has it. The others cannot be told what it
 * is. */
static int co_clash(void *model, const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    int rc;

    if (!(tx_op_kinds(op, n) & (1 << TXO_ANCHOR)))
        return GE_OK;
    s.p = op;
    s.end = op + n;
    while ((rc = tx_comp_next(&s, &c)) > 0)
        if (c.kind == TXO_ANCHOR && c.at[0] < c.at[1] &&
            tx_cmt_find((const TxDoc *)model, c.attr) < 0 &&
            tx_op_cmt_flags(op, n, c.attr) < 0)
            return GE_NOTFOUND;
    return rc;
}

static int co_lost(void *model, int what, const u8 *key, u16 klen,
                   const u8 *value, u16 vlen, DocNote *note)
{
    (void)model;
    if (what == TX_LOST_PROP) {
        note->what = DOC_LOST_SET;
        klen = (u16)GUS_MIN(klen, sizeof note->where - 1);
        memcpy(note->where, key, klen);
    } else {
        note->what = DOC_LOST_COMMENT;
    }
    memcpy(note->was, value, GUS_MIN(vlen, sizeof note->was - 1));
    return 1;
}

/* ---- many operations as few ---- */

typedef struct Squeeze {
    TxMap *map;
    i32 delta;
    DocPut put;
    void *ctx;
    u8 flags;
} Squeeze;

static int add_delta(void *ctx, const u8 *op, u16 n, u8 flags)
{
    ((Squeeze *)ctx)->delta += tx_op_delta(op, n);
    return GE_OK;
}

static int to_map(void *ctx, const u8 *op, u16 n, u8 flags)
{
    return tx_map_op(((Squeeze *)ctx)->map, op, n);
}

static int from_map(void *ctx, const u8 *op, u16 n)
{
    Squeeze *q = (Squeeze *)ctx;
    const u8 flags = q->flags;

    q->flags = DOC_JOIN;
    return q->put(q->ctx, op, n, flags);
}

static int co_squeeze(void *model, DocEach each, void *src, DocPut put,
                      void *ctx)
{
    const TxDoc *t = (const TxDoc *)model;
    u8 *out;
    Squeeze q;
    int rc;

    memset(&q, 0, sizeof q);
    q.put = put;
    q.ctx = ctx;
    rc = each(src, add_delta, &q);
    if (rc == GE_OK)
        rc = tx_map_new(&q.map, tx_len(t->text) - (u32)q.delta);
    if (rc == GE_OK)
        rc = each(src, to_map, &q);
    out = rc == GE_OK ? (u8 *)mem_palloc(TX_OP_MAX) : NULL;
    if (rc == GE_OK)
        rc = out == NULL ? GE_NOMEM
                         : tx_map_write(q.map, t, out, TX_OP_MAX, from_map, &q);
    mem_pfree(out);
    tx_map_free(q.map);
    return rc;
}

/* The numbers of comments that an operation has made. They are handed out in
 * ascending order. */
static void co_used(void *model, const u8 *op, u16 n)
{
    TxDoc *d = (TxDoc *)model;
    TxScan s;
    TxComp c;

    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0)
        if (c.kind == TXO_CMT && c.size > 0)
            tx_cmt_grant_used(d, c.attr);
}

static int co_look(const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    int rc, look = 0;

    s.p = op;
    s.end = op + n;
    while ((rc = tx_comp_next(&s, &c)) > 0) {
        if (c.tag != c.kind)
            return GE_FORMAT;
        /* As in tx_op_styles(), co_whole() and co_clash(). */
        if ((c.kind == TXO_INSERT && (c.attr & TXP_STYLE) >= TXS_USER &&
             c.n > 0 && c.data[0] == '\n') ||
            (c.kind == TXO_PATTR && (c.mask & TXP_STYLE) != 0))
            look |= DOC_LOOK_WORDS;
        else if (c.kind == TXO_ANCHOR)
            look |= DOC_LOOK_MODEL;
    }
    return rc == 0 ? look : rc;
}

const DocCo tx_co = {
    co_share, tx_op_styles, co_word, co_word_id, co_kind, tx_op_cmt_flags,
    co_whole, NULL, co_clash, co_lost, NULL, co_squeeze, NULL, NULL, co_used,
    co_look, tx_doc_sum_some
};
