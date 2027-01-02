/* recplace.c -- where people are in a record set that several change (DocCo.place,
 * docs/phase3/server.md 5.5): the id of a record, which nothing moves, and 1 + the
 * field, or 0. */
#include "rec_int.h"

void rec_place(const u8 *op, u16 n, DocPlace *first)
{
    DocPlace *p;
    RecOp o;

    if (rec_op_read(&o, op, n) != GE_OK)
        return;
    if (o.kind != 'A' && o.kind != 's' && o.kind != 'S')
        return;
    for (p = first; p != NULL; p = p->next)
        if (p->his) {
            p->n = 2;
            p->at[0] = o.id;
            p->at[1] = o.kind == 'A' ? 0 : o.field + 1;
        }
}
