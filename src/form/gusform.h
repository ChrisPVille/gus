/* gusform.h -- ICD-6, the formula core: numbers, formulas, functions, number
 * formats, dependencies and recalculation, for Calc, Base and fields in
 * Write. The language is specified in docs/formats/formula.md.
 *
 * The library knows nothing about how its host stores cells. It reads and
 * writes them through the callbacks of FmHost. It never calls the OS, uses
 * no floating-point type of the compiler, and keeps no pointer of the host
 * beyond the call that got it, except the FmHost itself.
 *
 * A formula is compiled once (fm_compile) to a relocatable byte code which
 * the host stores with the cell. In it a relative reference is a distance,
 * so copies of one formula have equal code. The host keeps the code; the
 * code is private to this version of the library. A file holds the text
 * (fm_source), which counts; it may hold the code beside it to save compiling
 * when it is read, together with fm_code_version: code of another version is
 * not used.
 *
 *     typing           fm_entry, fm_compile
 *     showing          fm_source, fm_format
 *     copy, insert...  fm_code_copy, fm_code_adjust
 *     one value        fm_eval_new, fm_eval_begin, fm_eval_run
 *     a sheet          fm_deps_*, fm_calc_*
 *
 * Status codes are GE_* (gus.h). Error VALUES of formulas (FME_*) are
 * positive and are values, not failures. */
#ifndef GUSFORM_H
#define GUSFORM_H

#include "gus.h"

/* ---- limits ---- */
#define FM_ROWS 8192            /* rows of a sheet: 0..8191 */
#define FM_COLS 256             /* columns: 0..255, A..IV */
#define FM_SHEETS 255           /* sheet numbers 0..254 */
#define FM_SRC_MAX 512          /* text of a formula, with its NUL */
#define FM_CODE_MAX 512         /* its code */
#define FM_TEXT_MAX 255         /* a text value, without a NUL */
#define FM_STACK_MAX 32         /* values waiting inside one formula */
#define FM_NEST_MAX 24          /* parentheses and functions inside another */
#define FM_ARGS_MAX 30          /* arguments of a function */
#define FM_FMT_MAX 48           /* a number format, with its NUL */
#define FM_NAME_MAX 31          /* a name or a function name */
#define FM_ARRAY_MAX 2040       /* elements of an array */

/* ---- numbers ----
 * An IEEE 754 double as two 32-bit words; hi holds the sign, the exponent
 * and the upper 20 bits. There are no infinities, NaNs, subnormals or
 * negative zeros. The four operations round to nearest even and give the
 * same bits on every machine. To store one in a file use fm_num_text. */
typedef struct FmNum {
    u32 hi, lo;
} FmNum;

extern const FmNum fm_zero, fm_one;

/* These return 0, or FME_NUM (overflow) or FME_DIV0, and then *r is
 * undefined. r may be a or b. */
int fm_add(FmNum *r, const FmNum *a, const FmNum *b);
int fm_sub(FmNum *r, const FmNum *a, const FmNum *b);
int fm_mul(FmNum *r, const FmNum *a, const FmNum *b);
int fm_div(FmNum *r, const FmNum *a, const FmNum *b);
/* -1, 0, 1. fm_cmp15 takes numbers that differ by at most 4 units in the
 * last place (they show the same 15 digits, nearly always) as equal: it is
 * what =, <, MATCH and the other comparisons of formulas use. */
int fm_cmp(const FmNum *a, const FmNum *b);
int fm_cmp15(const FmNum *a, const FmNum *b);
void fm_from_i32(FmNum *r, i32 v);
/* The integer part, towards zero. Returns FM_EXACT, FM_CUT if there was a
 * fraction, or FME_NUM if it does not fit. */
#define FM_EXACT 0
#define FM_CUT (-1)
int fm_to_i32(const FmNum *a, i32 *v);
#define fm_neg(r, a) ((r)->lo = (a)->lo, \
    (r)->hi = (a)->hi ? (a)->hi ^ 0x80000000UL : 0)

/* Text to number: digits with an optional sign, point and exponent, nothing
 * else. Correctly rounded; digits after the 19th count as zeros. Returns the
 * characters used, 0 if this is no number, or -1 if it is too large. Too
 * small a number is 0. */
int fm_num_parse(const char *s, u16 len, FmNum *r);
/* The shortest text that fm_num_parse turns into the same number again (up
 * to 17 digits): for files. buf has at least FM_NUMTEXT bytes. Returns the
 * length. */
#define FM_NUMTEXT 26
int fm_num_text(const FmNum *a, char *buf);

/* An arithmetic unit (MC68881/2 card, 8087) that the host has found. r may be
 * a or b.
 *
 * add, sub, mul, div, sqrt: round to double precision, to nearest even. The
 * result must be an infinity if it is too large; if it is below the normal
 * range of a double it may be rounded twice. The library makes FME_NUM and 0
 * of these, does the doubtful case (exactly the smallest normal number) again
 * itself, and asks for no root of a negative number, so results are the same
 * bits with any unit and with none.
 *
 * sum_set, sum_add, sum_get: a sum that stays in the unit, rounded to double
 * after each addition. Between them the library calls other functions of the
 * unit, which must leave the sum alone; and FmHost.next and get, which must
 * not evaluate formulas.
 *
 * func (FM_FUNCS functions) and power (a^b, a > 0) may be NULL. Their results
 * differ from the library's in the last bits: they make values depend on the
 * machine, and a host sets them only if the user wants that.
 *
 * The rest may be NULL. value: a = a op b (0..3 for + - * /) for values that
 * are FMV_INT or FMV_NUM; b is not 0 for a division. It gives an FMV_NUM and
 * returns 1, or returns 0 and leaves a alone if the result is 0, infinite or
 * below 2^-1020. round: the whole number nearest to a k, divided by k, both
 * rounded as above, for |a k| < 2^30; it returns 0 if a k is within 2^-16 of
 * the middle between two whole numbers. Both save the way to the unit and back
 * for each step and give the same bits. wide: arithmetic with 64 bits, used
 * only if func is set, too, because the library cuts its own results off. */
struct FmVal;
typedef struct FmX {            /* hi:lo / 2^63 * 2^e; bit 31 of hi is set */
    u32 hi, lo;                 /* hi == 0 is zero, with e and neg 0 */
    i16 e;
    u8 neg;
} FmX;
typedef struct FmWide {
    void (*add)(FmX *r, const FmX *a, const FmX *b);
    void (*sub)(FmX *r, const FmX *a, const FmX *b);
    void (*mul)(FmX *r, const FmX *a, const FmX *b);
    void (*div)(FmX *r, const FmX *a, const FmX *b);
    void (*atan)(FmX *r, const FmX *a);
    void (*exp)(FmX *r, const FmX *a);
    void (*ln)(FmX *r, const FmX *a);
} FmWide;
enum { FM_SIN, FM_COS, FM_TAN, FM_ATAN, FM_EXP, FM_LN, FM_LOG10, FM_ASIN,
       FM_ACOS, FM_FUNCS };
typedef void (*FmUnitFn)(FmNum *r, const FmNum *a);
typedef void (*FmUnitOp)(FmNum *r, const FmNum *a, const FmNum *b);
typedef struct FmArith {
    FmUnitOp add, sub, mul, div;
    FmUnitFn sqrt;
    void (*sum_set)(const FmNum *a);
    void (*sum_add)(const FmNum *a);
    void (*sum_get)(FmNum *r);
    const FmUnitFn *func;
    FmUnitOp power;
    int (*value)(int op, struct FmVal *a, const struct FmVal *b);
    int (*round)(FmNum *r, const FmNum *a, u32 k);
    const FmWide *wide;
} FmArith;
/* NULL: the library's own code, as at the start. The struct must stay. Not
 * while a formula is being evaluated. */
void fm_arith_set(const FmArith *a);
/* find is called once, when the first evaluator is made: to look for a unit
 * only in sessions that calculate. */
void fm_arith_find(void (*find)(void));

/* ---- places ---- */
typedef struct FmCell {
    u8 sheet, col;
    u16 row;
} FmCell;

typedef struct FmRange {        /* c0 <= c1, r0 <= r1, all included */
    u8 sheet, c0, c1;
    u16 r0, r1;
} FmRange;

/* "IV8192": writes the letters of a column, 1 or 2, and a NUL. */
int fm_col_name(u16 col, char *buf);
/* gus_utoa in half the time, by the 16-bit division of the processor. */
int fm_utext(u32 v, char *buf);

/* A number in the format General, in at most width characters (0: any).
 * buf[FM_NUMTEXT]. Returns the length, 0 if there is no room. */
u16 fm_general(const FmNum *a, u16 width, char *buf);
/* Reads A1, $A$1 (dollars are skipped), for "go to" and range fields.
 * Returns the characters used, 0 if this is no cell. */
int fm_cell_parse(const char *s, u16 len, FmCell *c);

/* ---- values ---- */
enum {
    FMV_EMPTY,          /* a cell with nothing in it: 0 or "" as needed */
    FMV_INT,            /* a number that is an integer of 32 bits: u.i */
    FMV_NUM,            /* any other number: u.n */
    FMV_BOOL,           /* err is 0 or 1 */
    FMV_TEXT,           /* len bytes at u.t, no NUL */
    FMV_ERR             /* err is FME_* */
};

enum {
    FME_DIV0 = 1,       /* #DIV/0! */
    FME_VALUE,          /* #VALUE!  wrong type, or text too long */
    FME_REF,            /* #REF!    the cell referred to is gone */
    FME_NAME,           /* #NAME?   unknown name or function */
    FME_NUM,            /* #NUM!    out of range, or no result found */
    FME_NA,             /* #N/A */
    FME_CIRC,           /* #CIRC!   the formula depends on itself */
    FME_LITE,           /* #LITE!   a function that this edition has not */
    FME_COUNT_
};

/* 12 bytes (16 on the host). FMV_INT and FMV_NUM are one type to formulas:
 * the integer is the fast path. Results hold integers that fit as FMV_INT. */
typedef struct FmVal {
    u8 type;            /* FMV_* */
    u8 err;
    u16 len;
    union {
        i32 i;
        FmNum n;
        const char *t;
        FmRange r;      /* FMV_AREA, inside functions only */
        struct FmArr *a;        /* FMV_ARRAY, the same */
    } u;
} FmVal;

/* *d = *s, faster: gcc calls memcpy for a struct of this size. */
#define fm_val_copy(d, s) ((d)->type = (s)->type, (d)->err = (s)->err, \
    (d)->len = (s)->len, (d)->u.n = (s)->u.n)

/* "#DIV/0!" and so on; "" for other numbers. */
const char *fm_err_text(int err);
/* The number of an FMV_INT, FMV_NUM, FMV_EMPTY or FMV_BOOL value. */
void fm_val_num(const FmVal *v, FmNum *n);
/* Makes v a number: FMV_INT if n is an integer that fits. */
void fm_val_set(FmVal *v, const FmNum *n);

/* ---- what the host provides ----
 * Unused callbacks may be NULL: a formula field in Base or Write needs only
 * name_find, name_text and name_get, and no cells. The struct must stay
 * where it is while an FmEval or FmCalc uses it. */

/* The state of a cell with a formula; other cells are always FM_CLEAN. */
enum {
    FM_CLEAN,           /* the value is right */
    FM_STALE,           /* to be calculated; the host shows the old value */
    FM_BUSY             /* its calculation has begun */
};
#define FM_END (-1)     /* from next(): no more cells */
#define FM_HID_FILTER 1
#define FM_HID_USER 2

/* What a name stands for. */
#define FM_NAME_VALUE 0         /* a value (a field of a record) */
#define FM_NAME_RANGE 1         /* a cell or range, always absolute */

typedef struct FmHost {
    void *ctx;                  /* first argument of every callback */

    /* Value and state of a cell. The text of a text value must stay valid
     * until the next callback. For a cell that is not FM_CLEAN the value is
     * not looked at. This is the hottest call of a recalculation. */
    int (*get)(void *ctx, const FmCell *c, FmVal *v);
    /* The first cell at or after *at, in row order (row by row, from left to
     * right), that is inside r and not empty. Sets *at and *v and returns
     * its state, or FM_END. */
    int (*next)(void *ctx, const FmRange *r, FmCell *at, FmVal *v);

    /* The number of a sheet, or -1. Case does not count. */
    int (*sheet_find)(void *ctx, const char *name, u16 len);
    /* The name of a sheet, NUL-terminated in buf of FM_NAME_MAX + 1 bytes. */
    void (*sheet_name)(void *ctx, u8 sheet, char *buf);

    /* Names. The numbers are the host's; they stay with the name as long as
     * a formula uses it. name_find returns -1 for an unknown name. name_get
     * sets *v or *r and returns FM_NAME_*. After a change of what a name
     * stands for, the formulas with fm_code_uses_name go to fm_deps_set
     * again. */
    i32 (*name_find)(void *ctx, const char *name, u16 len);
    void (*name_text)(void *ctx, u16 id, char *buf);
    int (*name_get)(void *ctx, u16 id, FmVal *v, FmRange *r);

    /* For FmCalc only. */
    /* Copies the code of a cell into buf (FM_CODE_MAX bytes); returns its
     * length, 0 if the cell has no formula now. */
    u16 (*code)(void *ctx, const FmCell *c, u8 *buf);
    /* A new result: copy it, and make the cell FM_CLEAN. A text that finds
     * no memory may be stored as an error value. */
    void (*store)(void *ctx, const FmCell *c, const FmVal *v);
    /* Makes a cell with a formula FM_STALE or FM_BUSY. */
    void (*state)(void *ctx, const FmCell *c, int state);
    /* Makes all FM_CLEAN cells with a formula in r FM_STALE. Returns how
     * many there were. r has at most FM_COLS cells. */
    u16 (*mark)(void *ctx, const FmRange *r);
    /* May be NULL. Looks for the first FM_STALE cell at or after *at inside
     * r: returns FM_STALE and sets *at; FM_END: there is none; or FM_CLEAN
     * after looking at some hundred cells, *at being the cell where to go
     * on. Without it next() is asked for every cell. */
    int (*stale)(void *ctx, const FmRange *r, FmCell *at);
    /* May be NULL: all rows show. Whether a row is hidden, for SUBTOTAL: 0, or
     * FM_HID_FILTER if a filter hides it (no SUBTOTAL counts it), or
     * FM_HID_USER if the user does (SUBTOTAL(101..111) leaves it out). The host
     * says fm_calc_changed for the filtered area after its filter changed. */
    int (*hidden)(void *ctx, u8 sheet, u16 row);

    /* Settings, not callbacks. */
    u32 seed;                   /* RAND() gives the same numbers for the same
                                 * seed; change it before fm_calc_volatile */
    FmNum now;                  /* TODAY() and NOW(): a serial, local time */
    u8 dmy;                     /* 3/4/2026 is 3 April (0: March 4) */
    u8 *lacked;                 /* NULL, or set to 1 when a formula has called a
                                 * function that this edition has not: then
                                 * values are not what they are in Full */
} FmHost;

/* ---- formulas ---- */

/* Why a formula was refused, for the message to the user. */
enum {
    FMP_OK,
    FMP_SYNTAX,         /* something else was expected here */
    FMP_PAREN,          /* a parenthesis is not closed, or not opened */
    FMP_ARGS,           /* too many or too few arguments for this function */
    FMP_REF,            /* no such cell */
    FMP_SHEET,          /* no such sheet */
    FMP_STRING,         /* the closing quote is missing, or too long */
    FMP_NUMBER,         /* a malformed or too large number */
    FMP_LONG,           /* too long, or nested too deeply */
    FMP_EMPTY
};

typedef struct FmError {
    u8 why;             /* FMP_* */
    u16 pos;            /* offset in the text */
} FmError;

/* Compiles the text of a formula in cell `at`, with or without its leading
 * '='. Unknown names and functions are accepted: they keep their text and
 * give #NAME?. code has FM_CODE_MAX bytes; *len is what is used. Returns
 * GE_OK or GE_FORMAT, with *err set (err may be NULL). */
int fm_compile(const FmHost *h, const FmCell *at, const char *src, u8 *code,
               u16 *len, FmError *err);
/* The text again, in the normal form (upper case, no spaces, numbers in their
 * shortest form), with a leading '=' and a NUL. buf has FM_SRC_MAX bytes;
 * a formula that has become longer than that (long names) gives
 * GE_TOOBIG. */
int fm_source(const FmHost *h, const FmCell *at, const u8 *code, u16 len,
              char *buf);

/* Changes code, in place and without changing its length, for a formula that
 * is copied from one cell to another. References keep their distance, so
 * there is mostly nothing to do; one that leaves the sheet becomes #REF!.
 * Returns the number of references lost. */
int fm_code_copy(u8 *code, u16 len, const FmCell *from, const FmCell *to);

typedef enum FmAdjKind {
    FM_ADJ_INSROWS,     /* n rows inserted before row r0 of the sheet */
    FM_ADJ_DELROWS,     /* n rows deleted from row r0 */
    FM_ADJ_INSCOLS,     /* n columns, before or from column c0 */
    FM_ADJ_DELCOLS,
    FM_ADJ_MOVE,        /* the cells of `area` moved by drow, dcol */
    FM_ADJ_DELSHEET     /* the sheet is gone */
} FmAdjKind;

typedef struct FmAdjust {
    FmAdjKind kind;
    FmRange area;       /* sheet; r0 or c0; all of it for FM_ADJ_MOVE */
    u16 n;
    i16 drow, dcol;     /* FM_ADJ_MOVE, which stays on its sheet */
} FmAdjust;

/* Changes the code of the formula that was in cell *at before the operation,
 * and *at to the cell it is in afterwards. Call it for EVERY formula of the
 * workbook. Ranges grow and shrink with rows and columns inserted or deleted
 * inside them; references to deleted cells become #REF!. When cells are
 * moved, references follow a cell or a range that moved as a whole, and a
 * formula that moved keeps pointing at the same cells; formulas that lay in
 * the target area are the host's to delete first (references to them stay).
 * Returns FM_ADJ_SAME, FM_ADJ_CHANGED, or FM_ADJ_GONE when the formula itself
 * was in a deleted row, column or sheet. */
#define FM_ADJ_SAME 0
#define FM_ADJ_CHANGED 1
#define FM_ADJ_GONE 2
int fm_code_adjust(u8 *code, u16 len, FmCell *at, const FmAdjust *a);

/* The cells and ranges a formula refers to, one by one, as places on the
 * sheets: for tracing and for drawing them while a formula is edited. *pos
 * starts at 0. Returns 1 and sets *r, or 0 at the end. Names of ranges count;
 * references that are #REF! do not. */
int fm_code_refs(const FmHost *h, const FmCell *at, const u8 *code, u16 len,
                 u16 *pos, FmRange *r);
/* Where a range on the sheets is after an operation: for a named range, a
 * print area. Returns FM_ADJ_SAME, FM_ADJ_CHANGED or FM_ADJ_GONE. */
int fm_range_adjust(FmRange *r, const FmAdjust *a);
int fm_code_uses_name(const u8 *code, u16 len, u16 id);
/* What code depends on besides the values of the cells it refers to: a sum of
 * these. */
#define FM_USES_PLACE 0x01      /* the place of a cell or the size of a range:
                                 * ROW, COLUMNS and the like */
#define FM_USES_NAMES 0x02      /* names of the host */
#define FM_USES_SHEETS 0x04     /* sheets given by number */
#define FM_USES_UNKNOWN 0x08    /* unknown names, which may become known */
int fm_code_uses(const u8 *code, u16 len);
/* A number that differs between versions of the library whose codes do. It is the
 * same in both editions. */
u16 fm_code_version(void);
/* The same as a constant, for who must not call the library: on DOS it is in a file
 * that may not be installed. It is also right before ca_func_add(). t_calc_ops and
 * t_calc_lite compare the two. */
#define FM_CODE_VERSION 50825U
/* Whether it holds NOW, TODAY or another function that changes by itself. */
int fm_code_volatile(const u8 *code, u16 len);

/* ---- what a formula gives ----
 * The kind of its result, as its code says it: a date plus a number is a date,
 * one date less another a number. The host numbers its formats from FMK_HOST
 * on, 254 at most, and says of each whether it shows dates, times, both, or
 * anything else (FMK_PLAIN). */
enum {
    FMK_UNKNOWN,        /* not known yet: a cell it needs has to come first */
    FMK_PLAIN,          /* a number */
    FMK_DATE, FMK_TIME,
    FMK_STAMP,          /* a date and a time */
    FMK_SPAN,           /* a sum of times; its class is FMK_TIME */
    FMK_HOST
};
typedef struct FmKinds {
    void *ctx;
    const u8 *cls;              /* of each kind: FMK_PLAIN to FMK_STAMP */
    /* The kind that all numbers of a range have, FMK_PLAIN if they differ,
     * FMK_UNKNOWN, or -1 if there are no numbers. */
    int (*cells)(void *ctx, const FmRange *r);
} FmKinds;
int fm_code_kind(const FmHost *h, const FmKinds *k, const FmCell *at,
                 const u8 *code, u16 len);

/* ---- array formulas ----
 * One formula whose result fills a rectangle of cells. The first cell, the
 * anchor, has the code of the formula with the size of the rectangle before it;
 * every other one has a short code that says how far from the anchor it is.
 * In a file they are =ARRAY(rows,columns,formula) and =ARRAYPART(down,right),
 * which fm_compile and fm_source know. The host puts all of them in with one
 * change, takes all of them out with one, and moves them together only:
 * fm_code_array tells what a cell belongs to. FmCalc calculates the formula
 * once and stores every cell of the rectangle. */
#define FM_ARR_NONE 0
#define FM_ARR_ANCHOR 1         /* *rows, *cols are the size */
#define FM_ARR_PART 2           /* the distance from the anchor */
int fm_code_array(const u8 *code, u16 len, u16 *rows, u16 *cols);
/* The code of the cell (down, right) from the anchor; 8 bytes at most. Returns
 * its length. */
u16 fm_code_part(u8 *code, u16 down, u16 right);
/* The rectangle of the array that the formula in *at belongs to; 0: none. */
int fm_array_range(const FmCell *at, const u8 *code, u16 len, FmRange *r);

/* ---- evaluation ---- */
typedef struct FmEval FmEval;

/* About 3 KB from gusmem (pointer allocation). NULL: out of memory. */
FmEval *fm_eval_new(const FmHost *h);
void fm_eval_free(FmEval *e);       /* NULL is ignored */
/* Starts the formula of cell *at (used for relative references, ROW() and
 * COLUMN()). The code is copied. */
int fm_eval_begin(FmEval *e, const FmCell *at, const u8 *code, u16 len);

#define FM_DONE 0
#define FM_MORE 1
#define FM_BLOCKED 2
/* Goes on for about *budget operations and takes them off *budget; one
 * operation is a step of the formula or one cell of a range, 500 to 10,000
 * cycles on the 68010. FM_DONE: fm_eval_result is there. FM_MORE: call
 * again; the result does not depend on how the work was cut. FM_BLOCKED: a
 * cell it needs is FM_STALE, see fm_eval_need; after that cell has a value
 * call again. */
int fm_eval_run(FmEval *e, u16 *budget);
const FmVal *fm_eval_result(const FmEval *e);   /* until the next call */
void fm_eval_need(const FmEval *e, FmCell *c);
/* All at once, for fields: compiled code to value. A stale cell counts as
 * circular. */
const FmVal *fm_eval_now(FmEval *e, const FmCell *at, const u8 *code, u16 len);

/* ---- dependencies ----
 * Which formulas refer to which cells. Formulas that lie together and refer
 * to cells at the same distances (a column or a row filled with copies)
 * share one entry, whatever their number. An entry takes 16 bytes, and 16
 * more for each different reference; ranges are not taken apart. */
typedef struct FmDeps FmDeps;

FmDeps *fm_deps_new(const FmHost *h);           /* NULL: out of memory */
void fm_deps_free(FmDeps *d);
/* The cell has this formula now, whatever it had before. GE_NOMEM: the
 * formula is not known to d; the workbook is too large for this machine. */
int fm_deps_set(FmDeps *d, const FmCell *at, const u8 *code, u16 len);
/* The cell has no formula any more. */
void fm_deps_clear(FmDeps *d, const FmCell *at);
/* Forgets everything. After rows or columns were inserted or deleted, or
 * cells moved, set all formulas again. In row order they share best, and it
 * is several times faster. */
void fm_deps_reset(FmDeps *d);
/* May be called when all are set in row order: some of the work left over, a
 * few milliseconds. Returns 1 while there is more; the first question does
 * the rest. Formulas set after that are entered one by one. */
int fm_deps_settle(FmDeps *d);
u32 fm_deps_bytes(const FmDeps *d);     /* memory in use */
/* Calls fn for the areas of formulas that refer directly to a cell in r. An
 * area may come twice, and may hold cells that do not (or not any more). */
void fm_deps_each(FmDeps *d, const FmRange *r,
                  void (*fn)(void *arg, const FmRange *area), void *arg);

/* ---- recalculation ----
 * Works on what has changed and all that depends on it, in the order the
 * formulas ask for each other's values (natural order). A formula that reads
 * itself, directly or through others, gets #CIRC!, and so does every formula
 * that reads such a cell; no function hides it. IF only reads the branch it
 * takes. The result does not depend on the order of the work. */
typedef struct FmCalc FmCalc;

FmCalc *fm_calc_new(const FmHost *h, FmDeps *d);    /* NULL: no memory */
void fm_calc_free(FmCalc *c);
/* Values or formulas in r have changed (fm_deps_set was called before). May
 * be called at any time, also in the middle of a recalculation. Cheap: the
 * work is done by fm_calc_step. EVERY change of a cell must be reported
 * here before the next step. On GE_NOMEM call fm_calc_all. */
int fm_calc_changed(FmCalc *c, const FmRange *r);
/* Everything on the sheets 0..sheets-1. Never fails, and needs no FmDeps
 * (which may be NULL): the fallback, and F9. */
void fm_calc_all(FmCalc *c, u8 sheets);
/* The formulas with NOW, TODAY and the like, after host->now has changed. */
int fm_calc_volatile(FmCalc *c);
/* Works for about `ops` operations (as in fm_eval_run); 10 are 5 to 10 ms on
 * the CMMC-68. Returns 1 while there is more to do, 0 when all cells are
 * clean, or GE_NOMEM when formulas depend on each other in a chain too long
 * for the memory left (6 bytes a formula): then the cells stay stale, and
 * the next call tries again. */
int fm_calc_step(FmCalc *c, u16 ops);
/* Formulas calculated and found so far since the last time all was clean. */
void fm_calc_progress(const FmCalc *c, u32 *done, u32 *found);

/* ---- number formats and typing ---- */
enum { FM_ALIGN_AUTO, FM_ALIGN_LEFT, FM_ALIGN_RIGHT, FM_ALIGN_CENTER };

/* Shows a value by a format code ("" or "General", "#,##0.00", "yyyy-mm-dd";
 * formula.md has the language). width is the room in characters: General
 * rounds to fit, and a number that does not fit in it is shown as '#'s;
 * 0 means as long as it needs. Text is never cut to the width. Writes at most
 * size - 1 bytes (size >= 2) and a NUL; returns the length. *align (may be
 * NULL) is where it goes: numbers right, text left, booleans and errors
 * centred, if the format does not say. */
u16 fm_format(const FmVal *v, const char *code, u16 width, char *buf,
              u16 size, u8 *align);
/* Whether a format code is well formed (for the dialog). */
int fm_format_ok(const char *code);

enum {
    FM_ENT_EMPTY,       /* nothing but spaces */
    FM_ENT_VALUE,       /* *v: number, date, time or boolean */
    FM_ENT_TEXT,        /* *v: text, pointing into src */
    FM_ENT_FORMULA      /* give src to fm_compile */
};
/* What the user typed into a cell. For dates, times, percentages, money and
 * grouped digits *fmt is the format code that goes with it (static), else
 * NULL. */
int fm_entry(const FmHost *h, const char *src, FmVal *v, const char **fmt);

/* ---- dates ----
 * A date is the number of days since 1899-12-30, a time the fraction of a
 * day. 1 is 1899-12-31, 61 is 1900-03-01: from there on the numbers are those
 * of 1-2-3 and Excel. There is no 1900-02-29. Range 0 .. 2958465
 * (9999-12-31). */
#define FM_DAY_1970 25569L
#define FM_DAY_MAX 2958465L
/* The serial of a time (seconds since 1970, local): for FmHost.now. */
void fm_from_time(u32 t, FmNum *n);

/* ---- functions ----
 * The built-in functions, and those that modules add, are tables. A function
 * reads its arguments from c->arg and leaves its result in *c->ret. It
 * returns
 *   0           done;
 *   FME_*       the result is this error;
 *   FM_YIELD    (from fm_scan) work goes on in the next slice: return it at
 *               once. The function is called again from the start, with
 *               c->phase and c->s as it left them (zero at the first call). */
#define FM_YIELD (-1)
#define FM_LAST (-2)            /* from fm_scan: no more values */

typedef struct FmFuncDef FmFuncDef;

typedef struct FmCall {
    const FmFuncDef *def;
    FmVal *arg;                 /* FMV_*, or FMV_AREA, or FMV_NONE */
    FmVal *ret;                 /* empty at the first call */
    char *text;                 /* FM_TEXT_MAX bytes for a text result; lost
                                 * at FM_YIELD */
    FmEval *eval;
    u8 argc;
    u8 phase;
    struct {                    /* the function's own */
        FmNum n[6];
        i32 i[4];
    } s;
    /* The rest belongs to fm_scan. */
    u8 at_arg, at_on, direct;
    u8 skip;                    /* 1, 2: SUBTOTAL is at work (ffsub.c) */
    FmCell at, next;
} FmCall;

/* Types of arguments besides the values. */
#define FMV_AREA 8              /* a cell or range: fm_arg_area */
#define FMV_NONE 9              /* left out, as in F(1,,2) */
#define FMV_ARRAY 10            /* values without cells, or a result with more
                                 * than one: fm_scan reads them as a range; the
                                 * rest is private to the library */

struct FmFuncDef {
    const char *name;           /* upper case letters and digits */
    u8 min, max;                /* arguments */
    u8 flags;                   /* FMF_* */
    u8 what;                    /* c->def->what: one fn may serve several */
    int (*fn)(FmCall *c);       /* NULL: this edition (GUS-Lite) knows only the
                                 * name; the result is FME_LITE */
};

#define FMF_AREA 0x01           /* wants ranges as they are; else each
                                 * argument is a value when fn is called */
#define FMF_ERRORS 0x02         /* wants to see error values; else fn is not
                                 * called and the first error is the result */
#define FMF_VOLATILE 0x04
#define FMF_DYNAMIC 0x08        /* reads cells that are not in its arguments,
                                 * and is calculated after every change */
#define FMF_ARRAY 0x10          /* its arguments are calculated as in an array
                                 * formula */
#define FMF_ONE0 0x20           /* with FMF_AREA: argument 0, 1 or 2 is one */
#define FMF_ONE1 0x40           /* value, and an array there gives an array of */
#define FMF_ONE2 0x80           /* results */

/* Adds a table of n functions; it must stay where it is. In all at most 64
 * functions can be added. GE_EXISTS: a name is taken. */
int fm_func_add(const FmFuncDef *defs, u8 n);
/* The functions in alphabetical order, built-in ones first: for a list in
 * the user interface. NULL after the last. */
const FmFuncDef *fm_func_at(u16 i);
int fm_func_find(const char *name, u16 len);    /* its id, or -1; not for IF */
/* Whether a function is known by name only: GUS-Lite has not all. */
int fm_func_lacks(const char *name, u16 len);
/* The name of the first such function in a code, or NULL. Good until other
 * functions are asked for. */
const char *fm_code_lacks(const u8 *code, u16 len);

/* Arguments by type, by the rules of formula.md. They return 0 or an FME_*
 * that the function returns at once. */
int fm_arg_num(FmCall *c, u8 i, FmNum *n);
int fm_arg_int(FmCall *c, u8 i, i32 *v);            /* cut towards zero */
int fm_arg_bool(FmCall *c, u8 i, int *b);
/* Text of any value. *t may point into a static buffer that holds the text
 * of two numbers: the third call overwrites the first. */
int fm_arg_text(FmCall *c, u8 i, const char **t, u16 *len);
int fm_arg_area(FmCall *c, u8 i, FmRange *r);       /* FME_VALUE if none */
/* For functions with FMF_AREA: puts the value of an argument that is a single
 * cell in the argument's place. Returns 0, FME_* or FM_YIELD. */
int fm_arg_value(FmCall *c, u8 i);
/* The next value of the arguments first..last, ranges cell by cell without
 * the empty ones. Returns 0 and *v, FM_LAST, FM_YIELD, or FME_*. c->direct is 1
 * for a value that is not from a range, c->at the cell otherwise. After
 * FM_LAST the next call starts again from the first. */
int fm_scan(FmCall *c, u8 first, u8 last, FmVal *v);
/* The value of one cell. May return FM_YIELD. */
int fm_fetch(FmCall *c, const FmCell *at, FmVal *v);
/* Results. The text must be in c->text. */
int fm_ret_num(FmCall *c, const FmNum *n);
int fm_ret_int(FmCall *c, i32 v);
int fm_ret_bool(FmCall *c, int b);
int fm_ret_text(FmCall *c, u16 len);

#endif
