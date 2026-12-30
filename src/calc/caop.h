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
/* Puts a compiled formula, or what is there instead, into a cell. */
int ca_cell_put(CaBook *b, const FmCell *at, const CaCell *c);
/* Calls fn for the cells of a CO_CELLS operation, c[0] after and c[1] before
 * it (the reverse with CO_REV), without their looks, until it does not return
 * GE_OK. GE_VERSION: the formulas are of another version of GUS. */
int ca_op_each(const u8 *op, u16 n,
               int (*fn)(void *ctx, const FmCell *at, CaCell *c), void *ctx);
void ca_shift_adjust(FmAdjust *a, u8 sheet, int cols, int del, u16 at, u16 n);

/* ---- cakeep.c ---- */
/* The value of a formula that an operation takes away; and back: 1 if there
 * is one for this cell, which *c gets, with its state. */
void ca_aside_put(CaBook *b, const FmCell *at, const CaCell *c);
int ca_aside_get(CaBook *b, const FmCell *at, CaCell *c);
void ca_aside_clear(void);
/* The operation just applied counts: what it took away was there when the
 * save began. */
void ca_keep_heard(CaBook *b, int moves);

/* ---- cacalc.c ---- */
/* Values in r have changed: to be calculated, to be painted. */
void ca_changed(CaBook *b, const FmRange *r, int layout);
/* Puts r to the *n areas, which grow together if little else is between them.
 * 0: more than max would be needed. */
int ca_area_add(FmRange *a, u8 *n, u8 max, const FmRange *r);
/* A cell with CE_SOURCE is there. */
void ca_source_seen(CaBook *b, const FmCell *at);
/* What has changed is in other places after rows or columns were shifted. */
void ca_pend_shift(CaBook *b, const FmAdjust *a);
/* The formulas with this name are to be calculated. */
void ca_name_changed(CaBook *b, u16 id);

#endif
