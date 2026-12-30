/* cawk1.h -- WK1, the file of 1-2-3 Release 2: for caimpwk.c and caexpwk.c.
 *
 * Records of a type (u16), a length (u16) and so many bytes, all numbers with
 * the low byte first. A formula is in reverse Polish form. */
#ifndef CAWK1_H
#define CAWK1_H

enum {
    WK_BOF = 0x00, WK_EOF = 0x01, WK_RANGE = 0x06, WK_WINDOW = 0x07,
    WK_WIDTH = 0x08, WK_NAME = 0x0B, WK_BLANK = 0x0C, WK_INT = 0x0D,
    WK_NUM = 0x0E, WK_LABEL = 0x0F, WK_FORMULA = 0x10, WK_STRING = 0x33
};
#define WK1_VERSION 0x0406

/* The format of a cell: a kind and digits after the point. */
#define WF_FIXED 0x00
#define WF_SCI 0x10
#define WF_CURRENCY 0x20
#define WF_PERCENT 0x30
#define WF_COMMA 0x40
#define WF_SPECIAL 0x70
#define WF_GENERAL 0x71
#define WF_DEFAULT 0x7F
#define WF_LOCKED 0x80

/* In a formula. */
enum {
    WO_CONST = 0x00, WO_CELL = 0x01, WO_RANGE = 0x02, WO_END = 0x03,
    WO_PAREN = 0x04, WO_INT = 0x05, WO_TEXT = 0x06, WO_NEG = 0x08,
    WO_ADD = 0x09, WO_SUB, WO_MUL, WO_DIV, WO_POW, WO_EQ, WO_NE, WO_LE,
    WO_GE, WO_LT, WO_GT, WO_AND, WO_OR, WO_NOT, WO_PLUS, WO_CAT,
    WO_FN = 0x1F, WO_FN_END = 0x7A
};

/* The functions. Ours and those of 1-2-3 differ in the order of arguments, in
 * counting from 0 or 1, and in signs. */
typedef struct Wk1Fn {
    u8 op;
    signed char args;           /* -1: a byte with their number follows */
    const char *name;           /* ours; "" has a case of its own */
    const char *order;          /* our argument i is theirs order[i]; "" */
    u8 plus;                    /* bit i: our argument i is theirs + 1 */
    i16 add;                    /* our result + this is theirs */
    u8 neg;                     /* ours is the negative of theirs */
} Wk1Fn;
extern const Wk1Fn ca_wk1_fn[];
extern const u8 ca_wk1_fns;

#endif
