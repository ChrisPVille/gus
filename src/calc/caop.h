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

/* ---- cabare.c ---- */
int ca_op_bare(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen);
/* A bare operation with what is before in this workbook. *outlen may become 0:
 * it does nothing. */
int ca_bare_full(CaBook *b, const u8 *op, u16 n, u8 *out, u16 cap,
                 u16 *outlen);
int ca_bare_apply(CaBook *b, const u8 *op, u16 n);
void ca_place(const u8 *op, u16 n, DocPlace *first);     /* caplace.c: DocCo.place */
extern const DocCo ca_co;       /* what else co-editing needs */
/* A CO_CELLS or CO_COLS operation as it lies there: its looks are found, but
 * nothing is looked up in a workbook. */
typedef struct CaRaw {
    const u8 *op;
    u16 at, end;                /* the next byte; behind the last */
    u16 *look;                  /* CA_OPLOOKS: where the texts are */
    u8 nlooks;
    u8 cols;                    /* it is a CO_COLS */
    u8 bad;
} CaRaw;
typedef struct CaRawPart {      /* a cell, or the settings of a column */
    u8 tag;                     /* or the width */
    u8 look;                    /* its number in the operation; 0: plain */
    u16 clen;                   /* of a cell: bytes of code */
    u16 rest;                   /* where the value is, and behind it the code */
    u16 n;                      /* bytes of both */
} CaRawPart;
void ca_raw_begin(CaRaw *r, const u8 *op, u16 n, u16 *look);
/* The place of the next one, (row << 8) + column; 0: there is none. */
int ca_raw_place(CaRaw *r, u32 *key);
/* Then what it becomes, and in a full operation once more what it was. */
void ca_raw_part(CaRaw *r, CaRawPart *c);
/* Writes one of r's; map has CA_OPLOOKS + 1 zeros at first: r's looks get the
 * numbers they have in the new operation. */
u8 *ca_raw_put(const CaRaw *r, const CaRawPart *c, u8 *p, u8 *map);
u8 *ca_raw_key(const CaRaw *r, u32 key, u8 *p);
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
