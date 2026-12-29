/* caop.h -- between caop.c, caedit.c and cacalc.c. */
#ifndef CAOP_H
#define CAOP_H

#include "ca_int.h"

#define O_LOOK 0x20             /* a cell in an operation has a look */
/* Bytes that a cell with everything takes at most. */
#define O_CELL_MAX (1 + 2 + CA_LOOK_MAX + 1 + FM_TEXT_MAX + 2 + FM_SRC_MAX)

/* Write a cell or a column's settings; NULL: too many looks for this
 * operation. */
u8 *ca_op_cell(CaEdit *e, u8 *p, const CaCell *c);
u8 *ca_op_col(CaEdit *e, u8 *p, const CaCol *c);
int ca_cell_put(CaBook *b, const FmCell *at, const CaCell *c);
void ca_shift_adjust(FmAdjust *a, u8 sheet, int cols, int del, u16 at, u16 n);

/* ---- cacalc.c ---- */
/* Values in r have changed: to be calculated, to be painted. */
void ca_changed(CaBook *b, const FmRange *r, int layout);
/* A cell with CE_SOURCE is there. */
void ca_source_seen(CaBook *b, const FmCell *at);
/* What has changed is in other places after rows or columns were shifted. */
void ca_pend_shift(CaBook *b, const FmAdjust *a);
/* The formulas with this name are to be calculated. */
void ca_name_changed(CaBook *b, u16 id);

#endif
