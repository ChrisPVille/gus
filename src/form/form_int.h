/* form_int.h -- private parts of the formula core. */
#ifndef FORM_INT_H
#define FORM_INT_H

#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusform.h"
#include <string.h>

/* n / d with 16 bits, which it must fit in: the remainder in the upper half,
 * the quotient in the lower one. Both compilers would call a function for 32
 * bits. */
#if defined(__GNUC__) && defined(__m68k__)
static __inline__ u32 fm_divu(u32 n, u16 d)
{
    __asm__("divu.w %1,%0" : "+d" (n) : "dm" (d) : "cc");
    return n;
}
#elif defined(__WATCOMC__)
u32 fm_divu(u32 n, u16 d);
#pragma aux fm_divu = "div bx" parm [dx ax] [bx] value [dx ax] modify exact [ax dx];
#else
#define fm_divu(n, d) (((u32)((n) % (d)) << 16) | (u16)((n) / (d)))
#endif

/* ---- numbers with 64 bits of precision (fmx.c) ----
 * FmX is in gusform.h. Functions work in these and round once at the end. */

/* ---- an arithmetic unit (fmunit.c, fmcard.c) ---- */
extern const FmArith *fm_unit;          /* NULL: none */
extern const FmWide *fm_wide;           /* its 64 bits, if they may be used */
void fm_unit_wanted(void);              /* the first evaluator is being made */
/* What a unit returned, by the rules for FmNum: 0 or FME_NUM. */
int fm_unit_result(FmNum *r);
/* fm_mul and fm_div without a unit, for operands that are not 0. In functions
 * of their own, so that the way to a unit does not save their registers. */
int fm_int_mul(FmNum *r, const FmNum *a, const FmNum *b);
int fm_int_div(FmNum *r, const FmNum *a, const FmNum *b);
/* s += a, as fm_add. *held, 0 at first, says that the unit has the sum; before
 * anyone else looks at s, fm_sum_end brings it back. */
int fm_sum_add(FmNum *s, const FmNum *a, u8 *held);
void fm_sum_end(FmNum *s, u8 *held);
/* Functions on the card, if the host wants them: 0, FME_NUM, or FM_NOCARD if
 * the integer code has to do it. what is an M_* of fmwhat.h. */
#define FM_NOCARD (-1)
int fm_card_func(int what, FmNum *r, const FmNum *a);
int fm_card_power(FmNum *r, const FmNum *x, const FmNum *y);

/* n / d as a 64-bit fraction .q[0]q[1], for n < d; the top bit of d is set.
 * Returns whether there is a remainder. */
int fm_quot(u32 n1, u32 n0, u32 d1, u32 d0, u32 *q);
/* hi:lo * 2^(e - 63) with something below it if more is set, rounded. */
int fm_round_to(FmNum *r, u8 neg, i16 e, u32 hi, u32 lo, int more);

void fx_from(FmX *r, const FmNum *a);
int fx_to(FmNum *r, const FmX *a);              /* 0 or FME_NUM */
void fx_int(FmX *r, i32 v);
void fx_add(FmX *r, const FmX *a, const FmX *b);
void fx_sub(FmX *r, const FmX *a, const FmX *b);
void fx_mul(FmX *r, const FmX *a, const FmX *b);
int fx_div(FmX *r, const FmX *a, const FmX *b); /* 0 or FME_DIV0 */
void fx_mul32(u32 a, u32 b, u32 *hi, u32 *lo);
int fx_norm(FmX *r);                            /* shifts the top bit up */

/* Functions. 0 or FME_NUM. fx_pow: x^y for any signs; fx_powi for a whole
 * exponent. */
int fx_exp(FmX *r, const FmX *x);
int fx_ln(FmX *r, const FmX *x);
int fx_pow(FmX *r, const FmX *x, const FmX *y);
int fx_powi(FmX *r, const FmX *x, i32 n);
/* The largest whole exponent that is done by multiplications. */
#define FM_POWI (fm_wide ? 8 : 256)
int fx_sincos(FmX *s, FmX *c, const FmX *x);
void fx_atan(FmX *r, const FmX *x);
extern const FmX fx_one, fx_pi, fx_half_pi, fx_ln10;

int fm_sqrt(FmNum *r, const FmNum *x);
/* The largest whole number not above a. */
void fm_floor(FmNum *r, const FmNum *a);

/* ---- decimal digits (fmdec.c) ---- */
#define FM_DIGITS 15
typedef struct FmDec {
    char d[24];         /* n digits '0'..'9', no NUL; d[0] is not '0' */
    u8 n;               /* 1..17; the number 0 has the one digit '0' */
    u8 neg;
    i16 e;              /* the value is d[0].d[1]d[2]... * 10^e */
} FmDec;

/* n digits, correctly rounded, half away from zero. */
void fm_to_dec(const FmNum *a, u8 n, FmDec *d);
/* Drops trailing zeros. */
void fm_dec_trim(FmDec *d);
/* Rounds to `places` digits after the point (may be negative), half away
 * from zero. */
void fm_dec_round(FmDec *d, i16 places);
/* hi:lo * 10^e, correctly rounded. Returns 0 or FME_NUM. */
int fm_from_dec(FmNum *r, u8 neg, u32 hi, u32 lo, i16 e);
int fm_dec_num(FmNum *r, const FmDec *d);
/* A quick way for numbers with few decimals. |a| * 10^p for p = 0..9 as a
 * whole number and the 64 bits after the point; 0 if it is 2^30 or more. */
int fm_scaled(const FmNum *a, i16 p, u32 *whole, u32 *fhi, u32 *flo);
/* |a| * 10^p rounded half away from zero, or 0 if this cannot tell. */
int fm_round_quick(const FmNum *a, i16 p, u32 *whole);
/* a rounded to p places, half away from zero, in 32 bits (fmnum.c); 0 if this
 * cannot do it: it can for most numbers below 65,536 and p = 0..4. */
int fm_round_short(FmNum *r, const FmNum *a, i16 p);
/* The digits of v / 10^p. */
void fm_dec_set(FmDec *d, u8 neg, u32 v, i16 p);
/* ROUND(): of the 15 digits a number shows. mode: 0 half away from zero,
 * 1 up (away from zero), -1 down. */
int fm_round_dec(FmNum *r, const FmNum *a, i16 places, int mode);
/* General: up to 15 digits, at most width characters if it is not 0. buf has
 * FM_NUMTEXT bytes. */
u16 fm_general(const FmNum *a, u16 width, char *buf);

/* ---- dates (fmdate.c) ---- */
int fm_date_serial(i32 y, i32 m, i32 d, i32 *serial);   /* 0 or FME_NUM */
/* Splits a serial into day and second of the day (rounded). FME_NUM. */
int fm_date_split(const FmNum *n, i32 *day, i32 *sec);
void fm_date_civil(i32 day, int *y, int *m, int *d);
void fm_time_serial(FmNum *r, i32 day, i32 sec);
/* Reads a date, a time or both. Returns the characters used or 0. */
u16 fm_date_parse(const char *s, u16 len, int dmy, const FmNum *now,
                  FmNum *n, const char **fmt);
/* The upper case names; `i` counts from 0. */
const char *fm_month_name(int i);
const char *fm_day_name(int i);         /* 0 = Sunday */

/* What VALUE() and the cell editor take for a number: digits with grouping,
 * currency sign, percent or parentheses, or a date. 0 if it is none. */
int fm_text_num(const char *s, u16 len, int dmy, const FmNum *now, FmVal *v,
                const char **fmt);

/* ---- the code (fmcode.c) ----
 * Postfix. An operand pushes one value. References of the cell's own sheet
 * have no sheet byte. A row takes two bytes, a column one; without the
 * ABS bit they are distances from the formula's cell, modulo the size of the
 * sheet, and always lead to a cell inside it. */
enum {
    OP_INT8 = 1,        /* i8 */
    OP_INT16,           /* i16, high byte first, as everywhere */
    OP_INT32,
    OP_NUM,             /* hi, lo */
    OP_STR,             /* length, bytes */
    OP_BOOL,            /* 0 or 1 */
    OP_ERR,             /* FME_* */
    OP_NONE,            /* an argument left out */
    OP_NAME,            /* id, 2 bytes */
    OP_BADNAME,         /* length, bytes: an unknown name */
    OP_FUNC,            /* number, arguments */
    OP_BADFUNC,         /* arguments, length, bytes */
    OP_JF,              /* distance, 2 bytes: IF, when the test is false */
    OP_JMP,             /* distance: after the first branch of IF */
    OP_PAREN,           /* only for the text */
    OP_NEG, OP_PLUS, OP_PCT,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_POW, OP_CAT,     /* binary: in the */
    OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE,           /* order of fmtext.c */
    OP_REF = 0x40,      /* [sheet], row, column; bits below */
    OP_AREA = 0x60      /* [sheet], row, column, row, column */
};
#define REF_ROW 0x01            /* the row is absolute */
#define REF_COL 0x02
#define REF_VALUE 0x04          /* of a REF: an operator takes the value, */
                                /* so it is fetched at once */
#define REF_ROW2 0x04           /* of an AREA: of its second corner */
#define REF_COL2 0x08
#define REF_SHEET 0x10          /* has a sheet byte */
#define REF_DEAD_ROW 0xFFFFU    /* in the (first) row: #REF! */
#define IS_REF(op) (((op) & 0x60) == OP_REF)
#define IS_AREA(op) (((op) & 0x60) == OP_AREA)
#define IS_BINARY(op) ((op) >= OP_ADD && (op) <= OP_GE)

/* Bytes of the operation at p, with its operands. */
u16 fm_op_len(const u8 *p);
/* A reference as places. For a REF both corners are the same; for an area
 * they are in the order of the text. Returns 0 if it is dead. */
typedef struct RefAt {
    u8 sheet, c[2];
    u16 r[2];
} RefAt;
int fm_ref_get(const u8 *p, const FmCell *at, RefAt *r);
void fm_ref_put(u8 *p, const FmCell *at, const RefAt *r);
void fm_ref_range(const RefAt *r, FmRange *g);  /* corners put in order */

/* ---- functions (fmfunc.c) ---- */
#define FN_IF 0xFF              /* IF is not in the tables: it has jumps */
int fm_func_find(const char *name, u16 len);    /* its number, or -1 */
const FmFuncDef *fm_func_def(u8 id);
extern const FmFuncDef fm_if_def;

int ff_math(FmCall *c);
int ff_round(FmCall *c);
int ff_stat(FmCall *c);
int ff_select(FmCall *c);
int ff_cond(FmCall *c);
int ff_product(FmCall *c);
int ff_logic(FmCall *c);
int ff_info(FmCall *c);
int ff_text(FmCall *c);
int ff_edit(FmCall *c);
int ff_date(FmCall *c);
int ff_look(FmCall *c);
int ff_place(FmCall *c);
int ff_money(FmCall *c);
int ff_flow(FmCall *c);

/* ---- evaluation (fmeval.c) ---- */
#define EV_TEXT 1024            /* text of the waiting values */

struct FmEval {
    const FmHost *host;
    FmCell at;
    u16 pc, len;
    u8 sp;                      /* values on the stack */
    u8 run;                     /* a function has begun */
    u8 blocked;                 /* need is a stale cell */
    u8 circ;                    /* read a circular value: that is the result */
    u16 used;                   /* of text */
    u16 left;                   /* of the budget */
    u16 cost;                   /* operations since the formula began */
    FmCell need;
    FmCall call;
    FmVal ret;
    FmVal stack[FM_STACK_MAX];
    u16 base[FM_STACK_MAX];     /* `used` before the value came */
    char text[EV_TEXT];
    char out[FM_TEXT_MAX + 1];  /* text results of functions */
    u8 code[FM_CODE_MAX];
};

/* Takes n more operations off the budget: work as long as that was done. */
void fm_charge(FmEval *e, u16 n);
/* Puts a formula that is FM_BLOCKED or FM_MORE away, into a block of
 * gusmem, and takes it back (the code is fetched again by the caller). */
MemH fm_eval_park(const FmEval *e);
void fm_eval_unpark(FmEval *e, MemH h, const u8 *code, u16 len);

/* ---- dependencies (fmdep.c) ---- */
/* The formulas with volatile functions, as fm_deps_each. */
void fm_deps_volatile(FmDeps *d, void (*fn)(void *arg, const FmRange *area),
                      void *arg);
/* Its consistency, for tests: GE_OK or GE_INTERNAL. *runs and *refs are how
 * many entries there are. */
int fm_deps_check(FmDeps *d, u16 *runs, u16 *refs);

/* Text of a value for &: the rules of formula.md. buf has FM_NUMTEXT bytes. */
int fm_val_text(const FmVal *v, char *buf, const char **t, u16 *len);
/* The number in a value; text is read as VALUE does. */
int fm_val_to_num(const FmHost *h, const FmVal *v, FmNum *n);
/* Order of two values: <0, 0, >0. */
int fm_val_cmp(const FmVal *a, const FmVal *b);

#endif
