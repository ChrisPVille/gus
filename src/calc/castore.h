/* castore.h -- the cells of one sheet (castore.c).
 *
 * A sheet is sparse: only cells that hold something, or look different from
 * their column, take memory. They lie in blocks of CA_BLOCK bytes, ordered
 * by row and then by column. A directory has the first cell of every block
 * and the set of columns in it (their numbers modulo 32), so that a cell is
 * found by two binary searches, and going down a column passes over blocks
 * that hold nothing of it.
 *
 * A cell takes 16 bytes and 2 in the directory; one with a text or a formula
 * takes 3 more, the text and the byte code. */
#ifndef CASTORE_H
#define CASTORE_H

#include "gus.h"
#include "gusmem.h"
#include "gusform.h"

#define CA_BLOCK 2040           /* bytes of a block of cells */

/* What a cell is, beside its value. */
#define CE_FORMULA 0x08         /* has the byte code of a formula */
#define CE_SOURCE 0x10          /* has the text of one, not compiled yet */
#define CE_CODE (CE_FORMULA | CE_SOURCE)
#define CE_STATE 0x60           /* FM_CLEAN, FM_STALE, FM_BUSY */
#define CE_STATE_AT 5
#define CE_STALE (FM_STALE << CE_STATE_AT)

typedef struct CaCell {
    FmVal v;                    /* FMV_EMPTY: no value, only a look, or a
                                 * formula not calculated yet */
    u8 flags;                   /* CE_* */
    u16 look;                   /* number of its look (cabook.c), 0: as the
                                 * column has it */
    u16 clen;                   /* bytes at code: a formula's */
    const u8 *code;
    u8 kind;                    /* of a formula's result, which says how it
                                 * shows if nobody has said it (cakind.c) */
    u16 row;                    /* where it was read */
} CaCell;

typedef struct CaStore {
    MemH dir;                   /* CaDir[cap] */
    u16 n, cap;                 /* blocks */
    u16 last;                   /* the block of the last look-up */
    u16 hit;                    /* and the entry in it: a guess, any number */
    u16 step;                   /* from the one before: going down a column */
    MemH h;                     /* block `last`, for the keys lo..hi-1; */
    u32 lo, hi;                 /* hi == 0: not known */
    u32 cells;                  /* in all */
    u32 formulas;               /* cells with CE_CODE */
} CaStore;

void ca_st_init(CaStore *s);
void ca_st_free(CaStore *s);    /* and it is empty again */

/* A cell with copies of its text and code, valid until the next ca_st_read.
 * Returns 0, and *c all empty, if there is none. */
int ca_st_read(CaStore *s, u16 row, u16 col, CaCell *c);
/* The same without the code (clen is right, code is NULL). */
int ca_st_value(CaStore *s, u16 row, u16 col, CaCell *c);
/* FmHost.get: the value alone, and the state is returned. FmHost.code: copies
 * the byte code into buf and returns its length, or 0. */
int ca_st_get(CaStore *s, u16 row, u16 col, FmVal *v);
u16 ca_st_formula(CaStore *s, u16 row, u16 col, u8 *buf);
/* Makes the cell what *c says; one that has neither value, formula nor look
 * is taken away, which always succeeds. GE_NOMEM: nothing has changed. The
 * text and the code may be those of ca_st_read. */
int ca_st_write(CaStore *s, u16 row, u16 col, const CaCell *c);
/* Filling a sheet in order, as from a file: ca_st_write without looking for
 * the place each time. Cells out of order are taken, too. Between begin and
 * end nothing else is done with the sheet. */
typedef struct CaEnt CaEnt;     /* below: for castore.c and cafile.c only */
typedef struct CaBlk CaBlk;
typedef struct CaAdd {
    CaStore *s;
    MemH h;                     /* the last block, locked; 0: none */
    CaBlk *b;
    CaEnt *e;                   /* its next entry */
    u32 last;                   /* the key of the one before */
    u32 cols;                   /* columns that have come since begin */
    u16 room;                   /* bytes free */
} CaAdd;
void ca_add_begin(CaAdd *a, CaStore *s);
int ca_add(CaAdd *a, u16 row, u16 col, const CaCell *c);
void ca_add_end(CaAdd *a);

/* All cells in order, as for writing a file: the text and the code are where
 * they lie, valid until the next step. Nothing is changed in between. */
typedef struct CaWalk {
    CaStore *s;
    MemH h;                     /* the block, locked; 0: none */
    const CaBlk *b;
    const CaEnt *e;             /* the next entry */
    u16 left;                   /* entries left in it */
    u16 di;                     /* the next block */
} CaWalk;
void ca_walk_begin(CaWalk *w, CaStore *s);
/* The same from the first cell at or after a place. */
void ca_walk_at(CaWalk *w, CaStore *s, u16 row, u16 col);
int ca_walk(CaWalk *w, u16 *row, u16 *col, CaCell *c);  /* 0: no more */
void ca_walk_end(CaWalk *w);    /* may be left early */

/* A new value for a cell that has a formula, which is FM_CLEAN then. CA_SAME
 * if it is the one it had. */
#define CA_SAME 1
int ca_st_result(CaStore *s, u16 row, u16 col, const FmVal *v);
/* Changes the state, or the look; nothing if there is no such cell. */
void ca_st_state(CaStore *s, u16 row, u16 col, int state);
void ca_st_look(CaStore *s, u16 row, u16 col, u16 look);
/* What kind of result the formula of a cell gives; 0: not known yet, or there
 * is none. */
u8 ca_st_kind(CaStore *s, u16 row, u16 col);
void ca_st_kind_set(CaStore *s, u16 row, u16 col, u8 kind);
/* The first cell at or after *at in r with a number or a formula that has
 * another look or kind than these, which are set. With look CA_NO_LOOK it is
 * the first of all. 0: there is none. *work is how many cells may be looked
 * at; then that was all. */
#define CA_NO_LOOK 0xFFFFU
int ca_st_other(CaStore *s, const FmRange *r, FmCell *at, u16 *look, u8 *kind,
                u16 *work);
/* Puts code of the same length in place of a formula's code. */
void ca_st_code(CaStore *s, u16 row, u16 col, const u8 *code);

/* The first cell at or after *at in row order that lies in r and has one of
 * the properties `what`. Sets *at and *flags (type and CE_*); returns 0 if
 * there is none. */
#define CA_ANY 0                /* any cell, also one with only a look */
#define CA_FILLED 1             /* with a value or a formula */
#define CA_FORMULAS 2           /* with CE_CODE */
#define CA_STALE 3              /* with CE_CODE, and FM_STALE */
int ca_st_next(CaStore *s, const FmRange *r, FmCell *at, int what, u8 *flags);
/* The same for filled cells, with the value: FmHost.next. */
int ca_st_fetch(CaStore *s, const FmRange *r, FmCell *at, FmVal *v);
/* FmHost.mark. */
u16 ca_st_mark(CaStore *s, const FmRange *r);

/* The area of all cells; 0 if there are none. what as in ca_st_next. */
int ca_st_used(CaStore *s, int what, FmRange *r);
/* The last row with a cell of any kind, 0 if there is none. */
u16 ca_st_last_row(CaStore *s);

/* Moves all cells from row (column) `at` on by n, or back by -n; there are
 * none in the rows (columns) that this deletes or drops off the sheet: the
 * caller has made sure. */
void ca_st_shift(CaStore *s, int cols, u16 at, i16 n);
/* Reorders the rows r0.. of the columns c0..c1: row r0 + i gets what was in
 * row r0 + perm[i], i < n. GE_NOMEM: nothing has changed. */
int ca_st_permute(CaStore *s, const FmRange *r, const u16 *perm, u16 n);

/* ---- what is in a block ----
 * key: row, column, flags with the type of the value. The number of an
 * FMV_NUM is in n; an integer, a boolean or an error in n.hi. var is the
 * offset in the block of
 *     length of the code (2 bytes; the upper 6 bits are the kind of the
 *     formula's result), length of the text (1), code, text
 * or 0. */
struct CaEnt {
    u32 key;
    u16 look;
    u16 var;
    FmNum n;
};

/* The entries grow from the front, the variable parts from the end. */
struct CaBlk {
    u16 n;
    u16 low;                    /* where the variable parts begin */
    u16 waste;                  /* unused bytes among them */
    u16 pad;
    CaEnt e[1];
};

#define CA_VAR 3                /* bytes before the code */
#define CA_KINDS 64
#define CA_CLEN(var) ((u16)(gus_get16(var) & 0x3FF))
#define CA_KIND(var) ((u8)(*(var) >> 2))
#define CA_KEY(row, col) (((u32)(row) << 16) | ((u32)(col) << 8))

u32 ca_st_bytes(const CaStore *s);
/* For tests: GE_OK or GE_INTERNAL. */
int ca_st_check(CaStore *s);

#endif
