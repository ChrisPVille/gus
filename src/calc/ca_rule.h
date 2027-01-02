/* ca_rule.h -- things that belong to ranges of cells (docs/formats/gc.md):
 * notes, checks of entries, conditional formats, filters, groups with a
 * subtotal; and the rows that are hidden.
 *
 *     carule.c    finding them, and moving them along with their cells
 *     catest.c    conditions: whether a cell passes one
 *     cahide.c    hidden rows, filters, subtotals
 *     cafunc.c    the functions SUBTOTAL and SPARK
 *
 * Each is a property of its sheet, "note1", "cond2", with words like those of
 * a chart: so undo, the journal and the file need nothing new. Nothing here
 * knows the screen. */
#ifndef CA_RULE_H
#define CA_RULE_H

#include "ca_int.h"

enum {
    CR_NOTE,                    /* text= by= on= */
    CR_VALID,                   /* kind= op= a= b= list= prompt= error= warn= */
    CR_COND,                    /* op= a= b= style= color= */
    CR_SIFT,                    /* a column of the filter: op= a= b= */
    CR_GROUP,                   /* rows and, the last one, their subtotal */
    CR_KINDS
};

typedef struct CaRule {
    FmRange r;
    u8 kind;
    u16 no;
    const char *text;           /* the property's: until it is changed */
    struct CaTest *test;        /* made when it is asked for */
} CaRule;

#define CA_RULES 1500           /* of a workbook, all kinds */

typedef struct CaRules {
    CaRule *rule;               /* by kind, then by number */
    u16 n, cap;
    u8 good;                    /* they are those of the properties */
    u8 wide;                    /* a format looks at other cells, too */
    u8 has;                     /* bit 1 << kind: there is one */
    FmEval *eval;
    const FmVal *as;            /* a value that is not in its cell yet, for */
    FmCell as_at;               /* formulas that look there; or NULL */
} CaRules;

/* ================= carule.c ================= */

/* All of them; NULL: there are none, or no memory. */
CaRules *ca_rules(CaBook *b);
void ca_rules_free(CaBook *b);
/* A property was set: looks whether it is one of these. */
void ca_rules_set(CaBook *b, u8 sheet, const char *key, const char *value);
/* The values of cells have changed: top ten and the like are not known. */
void ca_rules_values(CaBook *b);
/* The kind of a key, *no its number; -1: another property. */
int ca_rule_kind(const char *key, u16 *no);
/* What a property is about, for painting; 0: nothing that shows in cells. */
int ca_prop_shows(const char *key);
/* 1 for a property that hides rows; which ones it is about, in *r. */
int ca_prop_rows(const char *key, FmRange *r);
void ca_rule_key(char *key, int kind, u16 no);  /* CA_CHART_KEY bytes */
/* The next one of a kind on a sheet; NULL for the first. NULL at the end. */
CaRule *ca_rule_next(CaBook *b, int kind, u8 sheet, const CaRule *after);
/* The one with the highest number, which is the latest. */
CaRule *ca_rule_at(CaBook *b, int kind, const FmCell *at);
/* A number that is free. */
u16 ca_rule_new(CaBook *b, int kind, u8 sheet);
/* Sets or (text NULL) deletes one. */
void ca_rule_put(CaEdit *e, int kind, u8 sheet, u16 no, const char *text);
/* Its words with another range. */
void ca_rule_move(CaEdit *e, const CaRule *q, const FmRange *r);
/* The value of a word in a property's text; "" and 0 if it is not there. */
int ca_word(const char *text, const char *key, char *buf, u16 size);
/* Within a change: rows, columns or cells have moved. */
void ca_rules_adjust(CaEdit *e, const FmAdjust *a);
/* Within a change: sheet id had another name. */
void ca_rules_renamed(CaEdit *e, u8 id, const char *was);
/* Notes go with their cells, and those in the way go. */
void ca_notes_move(CaEdit *e, const FmRange *from, const FmCell *to);
/* Row r->r0 + i gets what was in r->r0 + perm[i]. */
void ca_notes_permute(CaEdit *e, const FmRange *r, const u16 *perm, u16 n);
/* A note for a cell; text "" or NULL: it goes. */
void ca_note_set(CaEdit *e, const FmCell *at, const char *text);
#define CA_NOTE_MAX 256         /* with its NUL */

/* Protection of a sheet: "protect". */
int ca_locked(CaBook *b, const FmCell *at);     /* cell and sheet are */
int ca_secret(CaBook *b, const FmCell *at);     /* its formula is hidden */
void ca_protect_text(char *buf, const char *password);  /* CA_PROT_MAX */
int ca_protect_opens(const char *prop, const char *password);
#define CA_PROT_MAX 32

/* ================= catest.c ================= */

enum {
    CT_NONE, CT_EQ, CT_NE, CT_LT, CT_LE, CT_GT, CT_GE, CT_BETWEEN,
    CT_OUTSIDE, CT_HAS, CT_HASNOT, CT_BEGINS, CT_BLANK, CT_FILLED, CT_TOP,
    CT_BOTTOM, CT_ERROR, CT_FORMULA, CT_COUNT
};
#define CA_ARG_MAX 120          /* bytes of a= and b= with the NUL */

typedef struct CaArg {
    FmVal v;                    /* FMV_TEXT: all of text */
    u8 *code;                   /* a formula, relative to the first cell */
    u16 clen;
    char text[CA_ARG_MAX];
} CaArg;

typedef struct CaTest {
    FmRange r;
    u8 op;                      /* CT_*; CT_NONE: always passed */
    u8 known;                   /* limit is right */
    u8 flags;                   /* of a CR_COND: CF_* */
    FmNum limit;                /* CT_TOP, CT_BOTTOM: the last that counts */
    CaArg a, b;
} CaTest;

const char *ca_op_word(int op);         /* in the file */
int ca_op_find(const char *word);       /* CT_NONE if unknown */
/* How many of a, b it takes. */
int ca_op_args(int op);
/* GE_OK, GE_NOMEM; GE_FORMAT: a formula is wrong. */
int ca_test_make(CaBook *b, CaTest **out, const FmRange *r, const char *text);
void ca_test_free(CaTest *t);
/* The rule's own, made if need be; NULL: it cannot be. */
CaTest *ca_rule_test(CaBook *b, CaRule *r);
/* Whether the cell *at of the sheet passes. */
int ca_test(CaBook *b, CaTest *t, const FmCell *at);
/* The same for a value that is not in the cell yet. shown: as text. */
int ca_test_value(CaBook *b, CaTest *t, const FmCell *at, const FmVal *v,
                  const char *shown);

/* How a cell looks. The flags of a character on the screen. */
#define CF_BOLD 1
#define CF_UNDER 2
#define CF_DIM 4
#define CF_REVERSE 8
#define CF_COLOR 0xF0           /* 1-7 text, 8-14 background; 0: the usual */
#define CF_COLOR_AT 4
/* "bold underline dim reverse" and a colour: "red", "on-red". */
u8 ca_flags_parse(const char *style, const char *color);
const char *ca_color_word(int i);       /* i 1..14; "" */
/* Those of the conditional formats that a cell passes. */
u8 ca_cond_flags(CaBook *b, const FmCell *at);

/* What may be typed into a cell. */
enum { CV_ANY, CV_LIST, CV_WHOLE, CV_NUMBER, CV_DATE, CV_LENGTH, CV_FORMULA,
       CV_KINDS };
const char *ca_valid_word(int kind);
int ca_valid_find(const char *word);
/* 1 if the value is allowed; an empty cell is unless blank=no. */
int ca_valid(CaBook *b, CaRule *r, const FmCell *at, const FmVal *v,
             const char *shown);
int ca_valid_cell(CaBook *b, CaRule *r, const FmCell *at);  /* as it is */
/* And if this were typed there. A formula is calculated from what is there. */
int ca_valid_text(CaBook *b, CaRule *r, const FmCell *at, const char *text);
/* Item i of its list; 0 if there are no more. */
int ca_valid_item(CaBook *b, const CaRule *r, u16 i, char *buf, u16 size);

/* ================= cahide.c ================= */

#define CA_BITS (FM_ROWS / 8)
#define CA_PER_PROP 512U        /* rows in one property */

/* s->hide has two sets of rows: those a filter hides, and those that are
 * folded away. */
#define ca_filtered(s, row) \
    ((s)->hide != NULL && ((s)->hide[(row) >> 3] & 1 << ((row) & 7)))
#define ca_folded(s, row) \
    ((s)->hide != NULL && ((s)->hide[CA_BITS + ((row) >> 3)] & \
                           1 << ((row) & 7)))
#define ca_hidden(s, row) (ca_filtered(s, row) || ca_folded(s, row))
/* A property is about to be set: if it is "hide3" or "fold0", the bits are.
 * GE_OK or GE_NOMEM. */
int ca_hide_set(CaBook *b, u8 sheet, const char *key, const char *value);
/* The first row from `row` on, or (up) at or above it, that shows. FM_ROWS:
 * none. */
u16 ca_row_shown(const CaSheet *s, u16 row, int up);
/* n rows that show further down (n < 0: up); stops at the last one. */
u16 ca_row_step(const CaSheet *s, u16 row, i16 n);
u16 ca_rows_shown(const CaSheet *s, u16 r0, u16 r1);    /* how many */
/* Makes the properties say what the bits do; fold: which set. bits has
 * CA_BITS bytes. */
void ca_hide_put(CaEdit *e, u8 sheet, int fold, const u8 *bits);
/* Within ca_shift: they move with the rows. */
void ca_hide_shift(CaEdit *e, u8 sheet, int del, u16 at, u16 n);

/* A filter: "filter range=A1:D20", the first row has titles. */
int ca_filter_get(CaBook *b, u8 sheet, FmRange *r);     /* 0: there is none */
void ca_filter_on(CaEdit *e, const FmRange *r);
/* After that, if the user has selected r himself: a filled row right below it, such
 * as the total, was left out on purpose, so the list does not grow downwards. */
void ca_filter_exact(CaEdit *e, const FmRange *r);
void ca_filter_off(CaEdit *e, u8 sheet);
/* What a column has to pass; text NULL: anything. */
void ca_filter_column(CaEdit *e, u8 sheet, u8 col, const char *text);
/* Looks at all rows again. */
void ca_filter_apply(CaEdit *e, u8 sheet);

/* A row with a subtotal below each run of rows alike in column key. func: as
 * for SUBTOTAL; sums: a bit for each column of r. The first row has titles.
 * GE_TOOBIG: too many groups. */
#define CA_GROUPS 500
typedef struct CaSubtotal {
    FmRange r;                  /* with the titles */
    u8 key;
    u8 func;                    /* 1..11 */
    u8 sums[FM_COLS / 8];       /* by column of the sheet */
    const char *total, *grand;  /* "%s Total", "Grand Total" */
} CaSubtotal;
int ca_subtotal(CaEdit *e, const CaSubtotal *how);
/* Takes out the rows with subtotals of the groups in r; returns how many. */
u16 ca_subtotal_remove(CaEdit *e, const FmRange *r);
/* Folds (1), unfolds (0) or turns (-1) the innermost group at a row.
 * GE_NOTFOUND. */
int ca_fold(CaEdit *e, u8 sheet, u16 row, int how);
/* All groups down to a level: 1 leaves only the grand total. 0: all show. */
void ca_fold_level(CaEdit *e, u8 sheet, int level);
/* '+' or '-' for the last row of a group, 0 for others. */
char ca_fold_mark(CaBook *b, u8 sheet, u16 row);

/* Called in long work with how far it is, 0..1000: not GE_OK stops it. NULL:
 * nobody wants to know. */
extern int (*ca_say)(u16 permille);

/* ================= cafunc.c ================= */

#ifdef GUS_FULL
void ca_func_add(void);         /* once, before a formula is compiled */
#endif
/* SPARK gives a text of these characters: 1 is the lowest, 8 the highest, 9
 * no number. */
#define CA_SPARK_NONE 9
/* As plain characters, in place. */
#ifdef GUS_FULL
void ca_spark_plain(char *s, u16 n);
#endif

#endif
