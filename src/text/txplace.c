/* txplace.c -- where people are in a text that several change (DocCo.place,
 * docs/phase3/server.md 5.5). The rule is that of the ranges of comments
 * (tx_cmt_map()): what is put in at an end stays outside. It is not called for that:
 * this runs for every key while somebody else is there, for all of them at once. */
#include "tx_int.h"
#include "gusdoc.h"
#include "guscore.h"

static u32 moved(u32 x, u32 pos, u32 n)
{
    return x <= pos ? x : x - pos >= n ? x - n : pos;
}

static void move(DocPlace *p, int del, u32 pos, u32 n)
{
    u32 from, to;

    if (p->his) {
        p->n = 2;
        p->back = 0;
        p->at[0] = del ? pos : pos + n;
        p->at[1] = 0;
        return;
    }
    if (p->n < 2)
        return;
    from = to = p->at[0];
    if (p->at[1] == 0) {
        p->at[0] = del ? moved(from, pos, n) : from > pos ? from + n : from;
        return;
    }
    if (p->back)
        to += p->at[1];
    else
        from -= GUS_MIN(from, p->at[1]);
    if (del) {
        from = moved(from, pos, n);
        to = moved(to, pos, n);
    } else {
        if (to > pos)
            to += n;
        if (from >= pos)
            from = GUS_MIN(from + n, to);
    }
    p->at[0] = p->back ? from : to;
    p->at[1] = to - from;
}

void tx_place(const u8 *op, u16 n, DocPlace *first)
{
    DocPlace *p;
    TxScan s;
    TxComp c;
    u32 pos = 0;

    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0) {
        if (c.n > 0 && (c.kind == TXO_INSERT || c.kind == TXO_DELETE))
            for (p = first; p != NULL; p = p->next)
                move(p, c.kind == TXO_DELETE, pos, c.n);
        if (c.kind != TXO_DELETE)
            pos += c.n;
    }
}
