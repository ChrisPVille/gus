/* caplace.c -- where people are in a workbook that several change (DocCo.place,
 * docs/phase3/server.md 5.5): sheet, row, column, rows and columns selected. */
#include "ca_int.h"
#include "caop.h"

/* Rows or columns come or go in front of or among n from *at. What is left of a place
 * that goes is the next one. */
static void shift(u32 *at, u32 *n, int del, u32 from, u32 by, u32 most)
{
    u32 a = *at, b = a + *n;

    if (del) {
        a = a <= from ? a : a - from >= by ? a - by : from;
        b = b <= from ? b : b - from >= by ? b - by : from;
    } else {
        a += a >= from ? by : 0;
        b += b > from ? by : 0;
    }
    *at = GUS_MIN(a, most - 1);
    *n = GUS_MAX(GUS_MIN(b, most), *at + 1) - *at;
}

void ca_place(const u8 *op, u16 n, DocPlace *first)
{
    const int kind = op[0] & ~(CO_REV | CO_BARE);
    DocPlace *p;
    int cols, del;

    if (kind == CO_CELLS && n >= 7) {
        for (p = first; p != NULL; p = p->next)
            if (p->his) {
                p->n = 5;
                p->at[0] = op[1];
                p->at[1] = gus_get16(op + 4);       /* the first one written */
                p->at[2] = op[6];
                p->at[3] = p->at[4] = 1;
            }
    } else if (kind == CO_SHIFT && n >= 8) {
        cols = op[2] != 0;
        del = (op[3] != 0) != ((op[0] & CO_REV) != 0);
        for (p = first; p != NULL; p = p->next)
            if (p->n == 5 && p->at[0] == op[1])
                shift(&p->at[1 + cols], &p->at[3 + cols], del, gus_get16(op + 4),
                      gus_get16(op + 6), cols ? FM_COLS : FM_ROWS);
    }
}
