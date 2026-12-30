/* wrmove.c -- copying, moving and deleting whole paragraphs with all that is
 * in them, for the outline view of Write and the slides of Show. */
#include "wr_int.h"
#include <string.h>

#define PIECE 128U              /* characters copied at a time */
/* The operation that moves something: the document service adds what it
 * deletes, which is as much again. */
#define MOVE_MAX (TX_OP_MAX / 2 - 64)

#define OP_SMALL 40             /* of one that has no text */
#define COPY_OP 1024            /* bytes of an operation that copies */

/* Copies the characters from .. to-1 to `at`, which is not behind them. */
int wr_copy_paras(WrDoc *d, u32 at, u32 from, u32 to, int *join)
{
    u8 buf[PIECE];
    const TxStore *t = d->tx->text;
    u32 done = 0;
    u16 n, k, attr, len;
    u8 *op = (u8 *)mem_palloc(COPY_OP);
    int rc = op != NULL ? GE_OK : GE_NOMEM;

    while (from + done < to && rc == GE_OK) {
        len = tx_op_add_retain(op, 0, COPY_OP, at + done);
        for (k = 0; ; k = (u16)(k + n)) {
            /* The original has moved by what was inserted. */
            n = (u16)GUS_MIN(to - from - done - k, (u32)PIECE);
            if (n == 0)
                break;
            n = tx_run(t, from + 2 * done + k, buf, n, &attr);
            if (len + n + 12 > COPY_OP)
                break;
            len = tx_op_add_insert(op, len, COPY_OP, buf, n, attr);
        }
        rc = wr_apply(d, op, len, join);
        done += k;
    }
    mem_pfree(op);
    return rc;
}

/* Deletes whole paragraphs from .. to-1. The final mark of the text cannot
 * go: at the end the mark in front of them goes, and the final one takes
 * its place. */
int wr_remove_paras(WrDoc *d, u32 from, u32 to, u16 rest, int *join)
{
    const TxStore *t = d->tx->text;
    u8 op[OP_SMALL];
    u16 attr = 0, n;
    int last = to == tx_len(t), rc = GE_OK;

    if (last) {
        to--;
        if (from > 0)
            attr = tx_attr(t, --from);
        else
            attr = rest;
    }
    while (to > from && rc == GE_OK) {
        n = (u16)GUS_MIN(to - from, TX_OP_SPAN);
        to -= n;
        rc = wr_apply(d, op, tx_op_delete(op, sizeof op, to, n), join);
    }
    if (rc == GE_OK && last)
        rc = wr_apply(d, op, tx_op_pattr(op, sizeof op, tx_len(t) - 1, 1,
                                         0xFFFF, attr), join);
    return rc;
}

/* Adds the text from .. to-1 to an operation as an insertion. 0 if it does not
 * fit. */
static u16 add_copy(const TxDoc *tx, u8 *buf, u16 len, u32 from, u32 to)
{
    u8 text[PIECE];
    u16 n, attr;

    for (; from < to; from += n) {
        n = tx_run(tx->text, from, text, (u16)GUS_MIN(to - from, PIECE),
                   &attr);
        if (n > 0)
            len = tx_op_add_insert(buf, len, MOVE_MAX, text, n, attr);
        if (n == 0 || len == 0)
            return 0;
    }
    return len;
}

/* The comments on the text from .. to-1 go with it: it is `by` characters
 * further on. */
static u16 add_comments(const TxDoc *tx, u8 *buf, u16 len, u32 from, u32 to,
                        i32 by)
{
    TxComment c;
    int i;

    for (i = tx_cmt_count(tx) - 1; i >= 0 && len > 0; i--)
        if (tx_cmt_get(tx, i, &c) == GE_OK && c.parent == 0 &&
            c.from >= from && c.to <= to && c.from < to)
            len = tx_op_add_anchor(buf, len, MOVE_MAX, c.id,
                                   (u32)((i32)c.from + by),
                                   (u32)((i32)c.to + by));
    return len;
}

/* Makes the operation by which the neighbours a .. b-1 and b .. end-1 change
 * places: the shorter one is put in on the other side and taken out where it
 * was. The final mark of the text stays: it ends another paragraph then.
 * Returns its length, 0 if it is too long. */
static u16 move_op(const TxDoc *tx, u8 *buf, u32 a, u32 b, u32 end)
{
    const u32 la = b - a, lb = end - b;
    const u16 last = tx_attr(tx->text, b - 1);
    const u16 mark = tx_attr(tx->text, end - 1);
    const u16 at_end = (u16)(end == tx_len(tx->text));
    u16 len = 0;

    if (a > 0)
        len = tx_op_add_retain(buf, 0, MOVE_MAX, a);
    if (lb <= la) {
        len = add_copy(tx, buf, len, b, end);
        if (len > 0 && la > at_end)
            len = tx_op_add_retain(buf, len, MOVE_MAX, la - at_end);
        if (len > 0)
            len = tx_op_add_delete(buf, len, MOVE_MAX, lb);
    } else {
        len = tx_op_add_delete(buf, len, MOVE_MAX, la);
        if (len > 0 && lb > at_end)
            len = tx_op_add_retain(buf, len, MOVE_MAX, lb - at_end);
        if (len > 0 && at_end)
            len = tx_op_add_insert(buf, len, MOVE_MAX, (const u8 *)"\n", 1,
                                   mark);
        if (len > 0 && la > at_end)
            len = add_copy(tx, buf, len, a, b - at_end);
    }
    if (len > 0 && at_end && last != mark)
        len = tx_op_add_pattr(buf, len, MOVE_MAX, 1, 0xFFFF, last);
    if (len > 0)
        len = lb <= la ? add_comments(tx, buf, len, b, end, -(i32)la)
                       : add_comments(tx, buf, len, a, b, (i32)lb);
    return len;
}

/* Changes places as one operation; GE_TOOBIG if that is not possible. */
static int swap(WrDoc *d, u32 a, u32 b, u32 end, int *join)
{
    u8 *buf;
    u16 len = 0;
    int rc = GE_TOOBIG;

    if (GUS_MIN(b - a, end - b) >= MOVE_MAX)
        return GE_TOOBIG;
    buf = (u8 *)mem_palloc(MOVE_MAX);
    if (buf == NULL)
        return GE_TOOBIG;       /* pieces need less */
    len = move_op(d->tx, buf, a, b, end);
    if (len > 0)
        rc = wr_apply(d, buf, len, join);
    mem_pfree(buf);
    return rc;
}

int wr_take_comments(WrDoc *d, u32 from, u32 to, i32 by, int *join)
{
    const TxDoc *tx = d->tx;
    TxComment c;
    u8 op[OP_SMALL];
    int i, rc = GE_OK;

    for (i = tx_cmt_count(tx) - 1; i >= 0 && rc == GE_OK; i--)
        if (tx_cmt_get(tx, i, &c) == GE_OK && c.parent == 0 &&
            c.from >= from && c.to <= to && c.from < to)
            rc = wr_apply(d, op, tx_op_add_anchor(op, 0, sizeof op, c.id,
                                                  (u32)((i32)c.from + by),
                                                  (u32)((i32)c.to + by)),
                          join);
    return rc;
}

int wr_swap_paras(WrDoc *d, u32 a, u32 b, u32 end, int *join)
{
    int rc = swap(d, a, b, end, join);

    if (rc != GE_TOOBIG)
        return rc;
    /* Too long: the later one is copied in front of the other in pieces and
     * then deleted where it was. */
    rc = wr_copy_paras(d, a, b, end, join);
    if (rc == GE_OK)
        rc = wr_take_comments(d, end, end + (end - b), -(i32)(end - a), join);
    if (rc == GE_OK)
        rc = wr_remove_paras(d, b + (end - b), end + (end - b), TXS_P, join);
    return rc;
}
