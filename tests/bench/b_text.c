/* b_text.c -- cost of the text core on the keystroke path: building,
 * completing and applying a one-character insertion in the middle of a
 * document. Prints microseconds per insertion and cycles at 8 MHz. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "gustext.h"
#include <stdio.h>
#include <string.h>

#define REPEAT 200

static u8 op[600], full[900];
static u8 line[400];

static void report(const char *what, u32 ms)
{
    u32 us = ms * (1000 / REPEAT);

    printf("  %-34s %6lu us %8lu cycles\n", what, (unsigned long)us,
           (unsigned long)(us * 8));
}

/* Paragraphs of 400 characters with a bold word in each. */
static int build(TxDoc *d, u32 size)
{
    u16 i;
    u32 pos;

    for (i = 0; i < sizeof line; i++)
        line[i] = (u8)(i % 7 == 6 ? ' ' : 'a' + i % 26);
    while ((pos = tx_len(d->text) - 1) + sizeof line < size) {
        if (tx_insert(d->text, pos, line, 399, 0) != GE_OK ||
            tx_insert(d->text, pos + 399, (const u8 *)"\n", 1, 0) != GE_OK ||
            tx_set_attr(d->text, pos + 49, 6, TXA_BOLD, TXA_BOLD) != GE_OK)
            return 0;
    }
    return 1;
}

static int key(TxDoc *d, u32 pos)
{
    u16 n = tx_op_insert(op, sizeof op, pos, (const u8 *)"x", 1, 0);

    return n != 0 &&
           tx_op_complete(d, op, n, full, sizeof full, &n) == GE_OK &&
           tx_op_apply(d, full, n) == GE_OK;
}

static int run(u32 size)
{
    TxDoc *d;
    u32 t0, mid, pos;
    u16 i, n, cells;
    int ok;

    if (tx_doc_new(&d) != GE_OK || !build(d, size))
        return 0;
    mid = tx_len(d->text) / 2;
    printf("%lu characters\n", (unsigned long)tx_len(d->text));

    t0 = os_ticks();
    for (ok = 1, i = 0; ok && i < REPEAT; i++)
        ok = key(d, mid + i);
    report("typing in the middle", os_ticks() - t0);
    t0 = os_ticks();
    for (i = 0; ok && i < REPEAT; i++)
        ok = key(d, mid);
    report("always at the same place", os_ticks() - t0);
    t0 = os_ticks();
    for (i = 0; ok && i < REPEAT; i++)
        ok = key(d, (i & 1) ? mid / 2 : mid + mid / 2);
    report("alternating between two places", os_ticks() - t0);

    t0 = os_ticks();
    for (i = 0; ok && i < REPEAT; i++) {
        n = tx_op_delete(op, sizeof op, mid, 1);
        ok = tx_op_complete(d, op, n, full, sizeof full, &n) == GE_OK &&
             tx_op_apply(d, full, n) == GE_OK;
    }
    report("deleting one character", os_ticks() - t0);
    t0 = os_ticks();
    pos = tx_para_start(d->text, mid);
    for (i = 0; ok && i < REPEAT; i++)
        (void)tx_wrap_line(d->text, pos, 65, 65, &cells);
    report("breaking one line of 65", os_ticks() - t0);
    t0 = os_ticks();
    for (i = 0; ok && i < REPEAT; i++)
        (void)tx_para_index(d->text, mid + i);
    report("paragraph number", os_ticks() - t0);
    t0 = os_ticks();
    for (i = 0; ok && i < REPEAT; i++)
        (void)tx_char(d->text, mid + i);
    report("reading one character", os_ticks() - t0);

    ok = ok && tx_check(d->text) == GE_OK;
    tx_doc_free(d);
    return ok;
}

int main(int argc, char **argv)
{
    int ok;

    os_init(argc, argv);
    ok = mem_init(330000UL, 300000UL, 512) == GE_OK &&
         run(10000) && run(250000UL);
    printf("%s\n", ok ? "done" : "FAILED");
    mem_shutdown();
    return ok ? 0 : 1;
}
