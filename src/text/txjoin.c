/* txjoin.c -- one operation with the effect of two, for the history: typed
 * text is one operation a character, of about 20 bytes in the journal. */
#include "tx_int.h"
#include "guscore.h"
#include <string.h>

/* An operation that changes one place, taken apart. */
typedef struct Site {
    u32 pos;                /* where its change begins */
    u32 end;                /* after it, where its last insertion ends */
    TxComp last;            /* the last component */
    const u8 *at;           /* where that is encoded, */
    const u8 *first;        /* and the first one that is no retain */
} Site;

/* Only insertions, or one deletion: 1. */
static int take_apart(const u8 *op, u16 n, Site *s)
{
    TxScan in;
    TxComp c;
    const u8 *at = op;
    int k = 0;

    in.p = op;
    in.end = op + n;
    s->pos = s->end = 0;
    s->last.kind = 0;
    while (tx_comp_next(&in, &c) == 1) {
        if (c.kind == TXO_RETAIN && k == 0) {
            s->pos = s->end = c.n;
        } else if (c.kind == TXO_INSERT &&
                   (k == 0 || s->last.kind == TXO_INSERT)) {
            s->end += c.n;
        } else if (c.tag != TXO_DELETE_F || k != 0) {
            return 0;
        }
        if (c.kind != TXO_RETAIN) {
            if (k++ == 0)
                s->first = at;
            s->last = c;
            s->at = at;
        }
        at = in.p;
    }
    return k > 0;
}

/* Writes an insertion of the texts a, which may lie in op itself, and b at
 * offset len of op; returns its end. There must be room. */
static u16 put_insert(u8 *op, u16 len, u16 attr, const u8 *a, u16 na,
                      const u8 *b, u16 nb)
{
    u8 head[1 + 5 + 5];
    u16 k = 0;

    head[k++] = TXO_INSERT;
    k = (u16)(k + gus_vput(head + k, attr));
    k = (u16)(k + gus_vput(head + k, (u32)na + nb));
    if (a != op + len + k)              /* mostly it is there already */
        memmove(op + len + k, a, na);
    memcpy(op + len + k + na, b, nb);
    memcpy(op + len, head, k);
    return (u16)(len + k + na + nb);
}

/* The insertion of op2, taken apart in `with`, goes on where that of the
 * operation op, taken apart in s, ends. */
static int join_insert(u8 *op, u16 *n, u16 cap, const Site *s,
                       const u8 *op2, u16 n2, const Site *with)
{
    const TxComp *a = &s->last, *b = &with->last;
    const u8 *from = with->first;
    u16 more = (u16)(op2 + n2 - from);

    if (*n + (u32)more + 8 > cap)
        return 0;
    if (with->at == from && a->attr == b->attr && a->data[0] != '\n' &&
        b->data[0] != '\n' && a->size + b->size <= TX_CHUNK) {
        *n = put_insert(op, (u16)(s->at - op), a->attr, a->data, a->size,
                        b->data, b->size);
    } else {
        memcpy(op + *n, from, more);
        *n = (u16)(*n + more);
    }
    return 1;
}

/* What was typed last is taken back, k characters of it but not all. */
static int join_erase(u8 *op, u16 *n, const Site *s, u16 k)
{
    const TxComp *a = &s->last;

    *n = put_insert(op, (u16)(s->at - op), a->attr, a->data,
                    (u16)(a->size - k), a->data, 0);
    return 1;
}

/* Two deletions that meet: the characters of the one at `pos` first. */
static int join_delete(u8 *op, u16 *n, u16 cap, const Site *s,
                       const Site *with, int before)
{
    const TxComp *a = &s->last, *b = &with->last;
    const TxComp *one = before ? b : a, *two = before ? a : b;
    u8 head[16];
    u16 len = 0;

    if (a->size + (u32)b->size + sizeof head > cap)
        return 0;
    if (with->pos > 0)
        len = tx_op_add_retain(head, 0, sizeof head, with->pos);
    head[len++] = TXO_DELETE_F;
    len = (u16)(len + gus_vput(head + len, a->n + b->n));
    if (before) {
        memmove(op + len + b->size, a->data, a->size);
        memcpy(op + len, one->data, one->size);
    } else {
        memmove(op + len, a->data, a->size);
        memcpy(op + len + a->size, two->data, two->size);
    }
    memcpy(op, head, len);
    *n = (u16)(len + a->size + b->size);
    return 1;
}

int tx_op_join(u8 *op1, u16 *n, u16 cap, const u8 *op2, u16 n2)
{
    Site s, t;

    if (!take_apart(op1, *n, &s) || !take_apart(op2, n2, &t))
        return 0;
    if (s.last.kind == TXO_INSERT) {
        if (t.last.kind == TXO_INSERT)
            return t.pos == s.end &&
                   join_insert(op1, n, cap, &s, op2, n2, &t);
        return t.pos + t.last.n == s.end && t.last.n < s.last.size &&
               join_erase(op1, n, &s, (u16)t.last.n);
    }
    if (t.last.kind != TXO_DELETE)
        return 0;
    if (t.pos == s.pos)
        return join_delete(op1, n, cap, &s, &t, 0);
    return t.pos + t.last.n == s.pos && join_delete(op1, n, cap, &s, &t, 1);
}
