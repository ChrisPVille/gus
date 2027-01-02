/* ca_int.h -- private parts of Calc, the spreadsheet (docs/architecture.md).
 *
 *     castore.c   the cells of one sheet
 *     cabook.c    a workbook: sheets, looks, names, properties; what the
 *                 formula core sees of it (FmHost)
 *     caop.c      operations on a workbook, the document type
 *     caedit.c    making operations: entries, ranges, rows, sheets, names
 *     cakind.c    how the result of a formula shows without a format
 *     cacalc.c    compiling, dependencies and recalculation in idle slices
 *     cafile.c    reading the .gc format (docs/formats/gc.md)
 *     casave.c    writing it, at once or in slices
 *     cakeep.c    values as they were when a save began
 *     cacsv.c     CSV and TSV
 *     carule.c, catest.c, cahide.c, cafunc.c    what belongs to ranges:
 *                 notes, checks, formats, filters, subtotals (ca_rule.h)
 *     cahist.c    who changed a cell, and when; older versions
 *     cadoc.c     open documents: opening, saving, locks, close prompts
 *     cawin.c     the window: grid, cursor, scrolling, idle work
 *     caline.c    the entry line
 *     cacmd.c     commands on cells: clipboard, fill, sort, find, formats
 *     cadlg.c     their dialogs
 *     canote.c    notes, protection, checks of entries
 *     cafilt.c    filters, subtotals, conditional formats
 *     cavers.c    history and versions
 *     caprint.c   printing and export of pages
 *     cabatch.c   gus calc --export ...
 *     ca_more.h   has the list of others: arrays, crosstabs, other files...
 *     camain.c    the module
 *
 * The files down to cacsv.c know nothing of the screen. */
#ifndef CA_INT_H
#define CA_INT_H

#include "gus.h"
#include "guscore.h"
#include "gusio.h"
#include "gusmem.h"
#include "gusdoc.h"
#include "gusform.h"
#include "castore.h"
#include <string.h>

/* ================= the workbook (cabook.c) ================= */

#define CA_SHEETS 64            /* sheets of a workbook */
#define CA_NAMES 256            /* names for ranges */
#define CA_LOOKS 2048           /* different looks */
#define CA_WIDTH 10             /* of a column, in characters */
#define CA_WIDTH_MAX 80
#define CA_LOOK_MAX 200         /* bytes of the text of a look with its NUL */
#define CA_PROP_MAX 900         /* bytes of the value of a property, too */
#define CA_BOOK 0xFF            /* in place of a sheet: the workbook */

/* A look: a number format and a style. Without a format (the text is empty) a
 * number shows as General, but the result of a formula as what it gives
 * (cakind.c); the format "General" was chosen, and is for both. Cells and columns have the number of
 * one; 0 is the plain one. It is kept as its text in the file: the format, a
 * tab, words of the style ("bold", "left", "right", "center" and others that
 * a later version may know), and after another tab whatever a line of a file
 * had behind these. */
typedef struct CaLook {
    char *text;                 /* the format; its tab is a NUL */
    const char *style;          /* the rest */
    u8 bits;                    /* CL_* */
    u8 general;                 /* the format is General */
    u8 used;                    /* a cell or column has it, or had it since
                                 * the file was opened: it is saved */
    u8 kind;                    /* cakind.c; 0: not asked for yet */
} CaLook;

#define CL_BOLD 0x04
#define CL_ALIGN 0x03           /* FM_ALIGN_* */
#define CL_UNLOCKED 0x08        /* may be changed on a protected sheet */
#define CL_HIDDEN 0x10          /* its formula is not shown on one */

typedef struct CaCol {
    u16 look;
    u8 width;                   /* 0: CA_WIDTH */
    u8 pad;
} CaCol;

typedef struct CaSheet {
    char name[FM_NAME_MAX + 1];
    CaStore st;
    MemH cols;                  /* CaCol[FM_COLS], 0: all as they are */
    u8 *hide;                   /* rows that do not show (ca_rule.h) */
    u8 prot;                    /* it is protected */
} CaSheet;

/* A name for a range. Its number stays its own, because formulas have it:
 * one that is deleted is only not defined any more. */
typedef struct CaName {
    char name[FM_NAME_MAX + 1];
    FmRange r;
    u8 set;                     /* defined */
} CaName;

/* A property of a sheet or of the workbook: a line of the file that begins
 * with a percent sign. Known keys are listed in gc.md; others are kept. */
typedef struct CaProp {
    struct CaProp *next;
    u8 sheet;                   /* or CA_BOOK */
    char *value;
    char key[1];                /* and the value */
} CaProp;

#define CA_PENDING 16
#define CA_MOVED 16

/* The value of a formula at some time (cakeep.c). */
typedef struct CaKept {
    FmCell at;
    FmNum n;                    /* as in CaEnt; hi: the block with a text */
    u8 kind;                    /* FMV_* and CE_STATE */
    u8 err;                     /* or the length of the text */
    u16 next;                   /* with the same SLOT; set aside: which
                                 * formula of the cell it is of */
} CaKept;

/* The values of formulas that have changed since a save began, as they were
 * then. */
#define CA_KEEP_SLOTS 64
typedef struct CaKeep {
    MemH h;                     /* CaKept[cap] */
    u16 n, cap;
    u8 lost;                    /* not all are known: the file must say so */
    u8 moved;                   /* cells are in other places now */
    u16 head[CA_KEEP_SLOTS];
} CaKeep;

enum { CA_LAYOUT = 1, CA_PROPERTY };

typedef struct CaBook {
    FmHost host;                /* ctx is the book */
    CaSheet *sheet[CA_SHEETS];  /* by number; NULL: there is none */
    u8 order[CA_SHEETS];        /* numbers of the sheets in their order */
    u8 nsheets;
    u8 crlf;                    /* the file had CR LF line ends */
    CaName *name[CA_NAMES / 16];    /* blocks of 16 */
    u16 nnames;
    CaLook *look[CA_LOOKS / 64];    /* blocks of 64 */
    u16 nlooks;                 /* from 1 */
    CaProp *props;
    u32 rev;
    /* recalculation (cacalc.c) */
    FmDeps *deps;
    FmCalc *calc;
    FmRange pend[CA_PENDING];   /* changed, not told to calc yet */
    u8 npend;
    u8 all;                     /* everything is to be calculated */
    u8 known;                   /* deps has all formulas */
    u8 poor;                    /* no memory for deps: always all */
    u8 busy;                    /* calc is at work */
    u16 step;                   /* how much it does in a slice */
    u8 since;                   /* a slice began at since_at, and there was */
    u32 since_at;               /* more to do */
    u8 manual;                  /* only on command */
    u8 now;                     /* the command was given */
    u8 full;                    /* no memory: some values are not right */
    u8 clock;                   /* volatile formulas want the time */
    u8 sources;                 /* there may be cells with CE_SOURCE */
    FmCell at;                  /* how far compiling or collecting is */
    /* what formulas give (cakind.c) */
    u16 kind_look[CA_KINDS];    /* from FMK_HOST on: looks with the format */
    u8 kind_class[CA_KINDS];
    u8 nkinds;
    u8 rekind;                  /* found out again for what is calculated */
    u8 rough;                   /* some are not known: rounds to find them */
    u8 lite;                    /* values may be those of GUS-Lite, which has not
                                 * all functions: the file says so */
    /* Called when cells look different; r->sheet, all of r. layout is 0 or
     * CA_LAYOUT: rows, columns or widths have changed, or the set of sheets.
     * CA_PROPERTY: no cell, but a property of the sheet, like a chart. */
    void (*touched)(void *ctx, const FmRange *r, int layout);
    void *touched_ctx;
    /* operations (caop.c) */
    u8 listens;                 /* ca_op_heard is called for all that count */
    u8 quiet;                   /* applied and not heard of: 0, 1, 2 or more */
    u16 away;                   /* 0: they have undone each other */
    u8 nmoved;                  /* formulas that a shift has changed; above */
    FmRange moved[CA_MOVED];    /* CA_MOVED: they are everywhere */
    CaKeep *keep;               /* a save is under way; or NULL */
    struct CaOut *out;          /* its buffers (casave.c) */
    struct CaRules *rules;      /* notes, formats... (ca_rule.h), or NULL */
    struct CaGrant *grants;     /* NULL: new numbers are free to take */
} CaBook;

/* Buffers that functions work in, one for each use. They are there while
 * there is a workbook: static data would lie in the 640 KB of a PC all the
 * time. */
#define CA_ASIDES 96            /* more than an operation or two of formulas */
typedef struct CaRoom {
    CaBook *aside_of;           /* cakeep.c */
    u16 nasides;
    u8 aside_lost;
    CaKept aside[CA_ASIDES];
    char aside_text[FM_TEXT_MAX + 1];
    u8 calc_code[FM_CODE_MAX];
    char calc_src[FM_SRC_MAX + 1];
    char clip_cell[FM_TEXT_MAX + 1];
    char cmd_text[FM_TEXT_MAX + 1];
    char csv_field[FM_SRC_MAX];
    u8 csv_code[FM_CODE_MAX];
    char find_text[FM_SRC_MAX];
    char find_from[FM_SRC_MAX];
    char find_to[FM_SRC_MAX];
    u8 edit_code[FM_CODE_MAX];
    char edit_src[FM_SRC_MAX];
    u8 edit_code2[FM_CODE_MAX];
    u8 file_code[FM_CODE_MAX + 4];
    char file_text[FM_TEXT_MAX + 1];
    char file_src[FM_SRC_MAX];
    u8 op_was[FM_CODE_MAX];
    u8 op_code[FM_CODE_MAX];
    char sort_a[FM_TEXT_MAX + 1];
    char sort_b[FM_TEXT_MAX + 1];
    u8 sort_code[FM_CODE_MAX];
    char sort_text[FM_TEXT_MAX + 1];
    char rule_text[FM_TEXT_MAX + 1];
    char rule_arg[FM_TEXT_MAX + 1];
    u8 rule_code[FM_CODE_MAX];
    char win_text[FM_TEXT_MAX + 1];
    char cmd_path[GUS_PATH_MAX];
    char export_path[GUS_PATH_MAX];
    char page_spec[200];
    u8 books;
} CaRoom;
extern CaRoom *ca_room;

int ca_book_new(CaBook **out);      /* without a sheet */
void ca_book_free(CaBook *b);

/* Sheets. */
CaSheet *ca_sheet(const CaBook *b, u8 id);      /* NULL: there is none */
int ca_sheet_find(const CaBook *b, const char *name, u16 len);
int ca_sheet_place(const CaBook *b, u8 id);     /* in the order; -1 */
int ca_sheet_free_id(const CaBook *b);          /* -1: none; ca_no_number */
/* Makes a sheet with a number that is free, at a place of the order. */
int ca_sheet_make(CaBook *b, u8 id, const char *name, u8 place);
void ca_sheet_drop(CaBook *b, u8 id);
/* 1 if a sheet can have this name: 1 to 31 characters, none of []*?/\ or
 * control characters, no apostrophe at an end. */
int ca_sheet_name_ok(const char *name);

/* Columns. */
void ca_col_get(const CaSheet *s, u16 col, CaCol *c);
int ca_col_set(CaSheet *s, u16 col, const CaCol *c);
u16 ca_col_width(const CaSheet *s, u16 col);
/* The look a cell shows: its own or its column's. */
u16 ca_look_at(CaSheet *s, u16 col, u16 own);

/* Looks. */
/* The number of a look, made if there is none like it. text: format, tab,
 * style. Negative: GE_NOMEM, GE_TOOBIG. */
int ca_look(CaBook *b, const char *text, u16 len);
const CaLook *ca_look_get(const CaBook *b, u16 look);
/* The text; buf has CA_LOOK_MAX bytes. Returns the length. */
u16 ca_look_text(const CaBook *b, u16 look, char *buf);
/* A look like `look` with another format (NULL: the same) or other bits in
 * mask; what else its text holds stays. */
int ca_look_with(CaBook *b, u16 look, const char *fmt, u8 mask, u8 bits);

/* The format a cell shows a number in: its own, its column's, or what its
 * formula gives; "" is General. c is as ca_st_read has given it. */
const char *ca_format_at(CaBook *b, CaSheet *s, u16 col, const CaCell *c);

/* ---- cakind.c ---- */
/* The format of a kind. */
const char *ca_kind_text(const CaBook *b, u8 kind);
#define CA_ROUGH 8              /* so many rounds through all formulas */
/* For ca_format_at: the format that goes with c->kind. */
const char *ca_kind_format(CaBook *b, const CaSheet *s, u16 col,
                           const CaCell *c);
/* What the formula of a cell gives (FMK_*), which the cell keeps; 0: that
 * would take too long now. */
u8 ca_kind_find(CaBook *b, const FmCell *at);
/* The same for a code that is in no cell yet. */
u8 ca_kind_code(CaBook *b, const FmCell *at, const u8 *code, u16 len);
/* Forgets it and finds it out again. 1 if it is another. */
int ca_kind_again(CaBook *b, const FmCell *at);
/* For each formula in idle time: finds it out if it is not known. */
void ca_kind_idle(CaBook *b, const FmCell *at);

/* Names. */
CaName *ca_name(const CaBook *b, u16 id);       /* NULL: no such number */
int ca_name_find(const CaBook *b, const char *name, u16 len);   /* or -1 */
int ca_name_ok(const char *name);
/* Makes sure the number id is there, and all before it: with numbers from a
 * grant some may be left out. */
int ca_name_make(CaBook *b, u16 id);
/* The number for a new name, or CA_NO_NUMBER. */
u16 ca_name_free_id(const CaBook *b);

/* Properties. NULL: it is not set. The key "" is for lines of a file that are
 * not understood: there may be any number of them, setting adds one, and
 * clearing takes away the first. */
const char *ca_prop(const CaBook *b, u8 sheet, const char *key);
int ca_prop_set(CaBook *b, u8 sheet, const char *key, const char *value);

/* Values as text. */
/* What the entry line shows for a cell: the formula, the text, or the number
 * in full, a date as a date. buf has FM_SRC_MAX bytes. */
void ca_edit_text(CaBook *b, const FmCell *at, const CaCell *c, char *buf);
/* 1 for a text such as 007 or =B2, which would be read as something else when
 * typed. */
int ca_misread(CaBook *b, const char *s);
/* What the cell shows, in width characters (0: any). Returns the length. */
u16 ca_show(CaBook *b, CaSheet *s, u16 col, const CaCell *c, u16 width,
            char *buf, u16 size, u8 *align);
/* "Sheet1!$B$7:$C$9", with names quoted where they must be. */
u16 ca_range_text(const CaBook *b, const FmRange *r, int sheet, int dollar,
                  char *buf, u16 size);
/* Reads "B7", "B7:C9", "Sheet!B7", or a name. A range without a sheet is on
 * `sheet`. Returns GE_OK or GE_FORMAT. */
int ca_range_parse(const CaBook *b, const char *s, u8 sheet, FmRange *r);
void ca_range_set(FmRange *r, u8 sheet, u16 r0, u16 c0, u16 r1, u16 c1);
/* Not memcmp(): an FmRange has a byte that nobody sets. */
int ca_range_same(const FmRange *a, const FmRange *b);

/* ================= several people at a time (caxf.c) ================= */
/* New sheets, names, notes, rules, charts and tools have numbers, and no two
 * replicas of a workbook may take the same. So while it has grants they are
 * taken from these, each only once, and without one that is left the command
 * fails. docs/phase3/transform.md, 1.8. */
#define CA_NO_NUMBER 0xFFFFU
#define CA_GRANT_SHEET "sheet"
#define CA_GRANT_NAME "name"
/* what: one of these, or what the key of a property begins with, like "note"
 * or "chart" (numbers from 1). n may be 0: then there is a grant, but nothing
 * in it. Numbers must be free on all sheets. GE_RANGE, GE_NOMEM. */
int ca_grant(CaBook *b, const char *what, u16 first, u16 n);
/* Only if b->grants != NULL. CA_NO_NUMBER: nothing is left. */
u16 ca_grant_take(const CaBook *b, const char *what);
u16 ca_grant_left(const CaBook *b, const char *what);
/* This one is taken, and those before it in its grant. */
void ca_grant_used(const CaBook *b, const char *what, u16 no);
void ca_grant_end(CaBook *b);           /* as before */
/* The error when there is no number for something new. ca_changed_rc knows it. */
#define CA_RC_NO_NUMBER GE_NOIDS
#define ca_no_number(b) ((b)->grants != NULL ? CA_RC_NO_NUMBER : GE_TOOBIG)

/* DocType.transform and DocType.checksum. Notes: caxf.h. */
int ca_transform(const u8 *a, u16 an, u8 aflags, const u8 *b, u16 bn,
                 u8 bflags, DocXf *x);
u32 ca_checksum(void *model);
/* 1 if the value of a property can have addresses of cells, so that it does not go
 * together with a change of the rows or columns of its sheet. */
int ca_prop_addressed(const char *key);

/* ================= operations (caop.c) ================= */
/* The program makes them in full: they have what was before and what is after,
 * and a bit that says which way they go (gc.md). Those that come from another
 * replica of the document are bare: they have only what is after, and
 * DocType.complete adds what is before in this one (SY-9). CO_SHIFT and CO_PERM
 * tell nothing about the contents: they are the same in both forms. */
#define CO_REV 0x80             /* in the first byte: back */
#define CO_BARE 0x40            /* only what is after; never with CO_REV */
enum {
    CO_CELLS = 1,               /* contents and looks of cells */
    CO_SHIFT,                   /* rows or columns in or out */
    CO_SHEET,                   /* a sheet comes, goes, moves, is renamed */
    CO_NAME,                    /* a name */
    CO_COLS,                    /* widths and looks of columns */
    CO_PERM,                    /* rows of a range in another order */
    CO_PROP                     /* a property */
};
extern const DocType ca_doctype;
/* Applying an operation changes the cells and nothing else if b->listens: the
 * document service does it, too, to write a workbook as it was a moment ago,
 * and puts everything back. What follows from an operation that counts, such
 * as calculating and painting, is done here, which the listener of the
 * document calls. Books that nobody listens to do it at once. */
void ca_op_heard(CaBook *b, const u8 *op, u16 n);

/* ================= making changes (caedit.c) =================
 * A change is one undo step, whatever it takes:
 *
 *     ca_begin(&e, doc);
 *     ca_put(&e, &at, &cell);  ca_shift(...) ...
 *     rc = ca_end(&e);
 *
 * On a protected sheet it fails with GE_PERM, but for cells that are not
 * locked. Cells are collected into operations. Once something fails nothing more is
 * done, and ca_end takes back what was done. */
#define CA_OPLOOKS 40           /* looks in one operation */
#define CA_ARRAYS 8             /* array formulas touched (caarr.c) */

typedef struct CaEdit {
    Doc *doc;                   /* NULL: straight into the book */
    CaBook *b;
    u8 *buf;
    u16 cap, n;                 /* 0: no operation begun */
    int rc;
    u8 sheet;                   /* of the operation */
    u8 done;                    /* operations applied: join the next */
    u8 nlooks;
    u8 force;                   /* protected cells, too */
    u8 derived;                 /* what is applied now only follows from the
                                 * change (DOC_DERIVED): flush before setting */
    u16 looks[CA_OPLOOKS];
    const u8 *data;             /* where the last cell's value begins */
    u32 lost;                   /* cells with something in them that a paste
                                 * replaced: who pastes counts them */
    u8 narr;                    /* 255: more than fit: look at all */
    FmRange arr[CA_ARRAYS];
} CaEdit;

void ca_begin(CaEdit *e, Doc *d);
int ca_end(CaEdit *e);
/* Cell *at becomes what *c says; c->v.u.t and c->code may be those of
 * ca_st_read. */
void ca_put(CaEdit *e, const FmCell *at, const CaCell *c);
/* What the user typed. A formula that is wrong gives GE_FORMAT and *err; the
 * change goes on as if nothing had been asked. */
int ca_type(CaEdit *e, const FmCell *at, const char *text, FmError *err);
/* The width a column needs to show the number *c in its look, 0 for a plain
 * one: that is cut to fit. For a date it is enough for the other days, too. */
u16 ca_need_width(CaBook *b, CaSheet *s, u16 col, const CaCell *c);
/* After ca_put: a column whose width nobody has set becomes wide enough. */
void ca_widen(CaEdit *e, const FmCell *at, const CaCell *c);
void ca_flush(CaEdit *e);           /* what was put is applied */
void ca_col(CaEdit *e, u8 sheet, u16 col, const CaCol *c);
void ca_set_prop(CaEdit *e, u8 sheet, const char *key, const char *value);
/* NULL for r: not defined any more. id == nnames: a new one. Formulas that
 * have the name as an unknown one get to know it. */
void ca_set_name(CaEdit *e, u16 id, const char *name, const FmRange *r);
/* A sheet: place -1: it goes, with all that is in it. name NULL: as it is. */
void ca_set_sheet(CaEdit *e, u8 id, const char *name, int place);
/* n rows (columns) in before `at`, or out from there. GE_TOOBIG if cells
 * would fall off the sheet. */
void ca_shift(CaEdit *e, u8 sheet, int cols, int del, u16 at, u16 n);
void ca_permute(CaEdit *e, const FmRange *r, const u16 *perm, u16 n);
/* Contents, or looks, or both, of a range go. */
#define CA_CONTENT 1
#define CA_LOOKS_TOO 2
void ca_clear(CaEdit *e, const FmRange *r, int what);
/* The cells of *from move so that the first is in *to, on the same sheet or
 * another; formulas follow. */
void ca_move(CaEdit *e, const FmRange *from, const FmCell *to);
/* Puts the cell c, which was in *from, into *to: a formula with its references
 * at the same distances. */
void ca_copy(CaEdit *e, const CaCell *c, const FmCell *from,
             const FmCell *to);
/* Copies the first row (column) of the range into the others. */
void ca_fill(CaEdit *e, const FmRange *r, int right);
/* Format (NULL: as it is) and bits of the cells of a range. */
void ca_format(CaEdit *e, const FmRange *r, const char *fmt, u8 mask,
               u8 bits);

/* ================= recalculation (cacalc.c) ================= */
/* Cells of r have changed. */
void ca_pend(CaBook *b, const FmRange *r);
/* Before formulas get to other cells: what is under way stops, and who refers
 * to what is found out again. */
void ca_calc_stop(CaBook *b);
/* A formula was put into a cell, or (len 0) is there no more. */
void ca_deps_set(CaBook *b, const FmCell *at, const u8 *code, u16 len);
/* Works for up to ms milliseconds (0: until it is ready, for batch mode); now
 * is os_ticks(), which the caller has just asked. Returns 1 while there is
 * more to do. */
int ca_calc_slice(CaBook *b, u32 now, u16 ms);
/* The same for a number of steps of a few milliseconds, whatever the clock
 * says: for tests. */
int ca_calc_some(CaBook *b, u16 steps);
/* 1 while values may be wrong. */
int ca_calc_pending(const CaBook *b);
/* 1 if ca_calc_slice() has something to do. */
int ca_calc_needed(CaBook *b);
/* F9: everything again, with the time of now. */
void ca_calc_all(CaBook *b);
/* Compiles all that has not been compiled. */
void ca_compile_all(CaBook *b);
/* The time of day for NOW(). */
void ca_calc_clock(CaBook *b);

/* ================= files ================= */
int ca_gc_load(void **model, IoRd *r);          /* cafile.c */
int ca_gc_save(void *model, IoWr *w, int crlf); /* casave.c */
extern const DocSteps ca_gc_steps;

/* cakeep.c: values as of now, for a save that is written in slices. Started
 * at the save point, or by the first slice; ended by the last one. */
int ca_keep_start(CaBook *b);
void ca_keep_end(CaBook *b);
/* The buffers of a save (casave.c). */
void ca_save_end(CaBook *b);
/* A formula's value changes from *was. */
void ca_keep_put(CaBook *b, const FmCell *at, const FmVal *was);
/* 1: the cell had another value then, now in *v; text has FM_TEXT_MAX bytes
 * for it. */
int ca_keep_get(CaBook *b, const FmCell *at, FmVal *v, char *text);

/* cacsv.c. sep: the separator, or 0: found out by looking at the file. */
int ca_csv_load(CaBook *b, u8 sheet, IoRd *r, int sep);
/* The cells of r, or NULL: all of the sheet, as they show. */
#define CA_CSV_CRLF 1
#define CA_CSV_SHOWN 2          /* without the rows that are hidden */
int ca_csv_save(CaBook *b, u8 sheet, const FmRange *r, IoWr *w, int sep,
                int flags);
/* Text from the clipboard: rows of fields parted by tabs. */
int ca_tsv_paste(CaEdit *e, const FmCell *at, IoRd *r, FmRange *out);

#endif
