/* ca_more.h -- array formulas, other file formats, crosstabs, goal seek and
 * what-if tables, links to other workbooks, the menu of 1-2-3.
 *
 *     caarr.c     array formulas in cells: entering, and keeping them whole
 *     caimp*.c    reading WK1, SYLK, dBase and sc files; caexp*.c writing
 *     catool.c    definitions of tools: properties whose ranges move along
 *     caxtab.c    crosstabs                  caxtabui.c  their dialog
 *     cagoal.c    formulas with other inputs (CaTry), goal seek, what-if
 *     cagoalui.c  their dialogs, and the work in idle time
 *     calink.c    cells of other workbooks, results of queries
 *     ca123.c     the menu of 1-2-3
 *     camore.c    their commands
 */
#ifndef CA_MORE_H
#define CA_MORE_H

#include "ca_int.h"

struct CaWin;
struct CaDoc;
#include "gustui.h"

/* ================= caarr.c ================= */

/* What a cell belongs to: 0, or 1 and *r is all of the array formula. */
int ca_array_at(CaBook *b, const FmCell *at, FmRange *r);
/* Puts one formula into all cells of r; text is "=...", or "{=...}" as it is
 * shown. r NULL: the array the cell *at is in, or that cell. As ca_type. */
int ca_array_type(CaEdit *e, const FmCell *at, const FmRange *r,
                  const char *text, FmError *err);
/* For ca_put: a cell of an array comes or goes. Each array has to be whole
 * again at ca_end, or the change is taken back with GE_UNSUPPORTED. */
void ca_array_note(CaEdit *e, const FmCell *at, const CaCell *c);
void ca_array_check(CaEdit *e);
/* 1 if an array crosses the border in front of row (column) at. */
int ca_array_cut(CaBook *b, u8 sheet, int cols, u16 at);
/* 1 if a cell of r is in an array of more than one cell. */
int ca_array_in(CaBook *b, const FmRange *r);
/* Tells the user about GE_UNSUPPORTED; 0 if status is something else. */
int ca_array_told(int status);
/* buf has the formula as fm_source gives it: that of an array becomes {=...},
 * in all of its cells. */
void ca_array_show(CaBook *b, const FmCell *at, char *buf);
/* What was typed into the window's entry line. */
int ca_type_in(struct CaWin *w, CaEdit *e, const FmCell *at, const char *text,
               FmError *err);

/* ================= files of other programs =================
 * Not on DOS (docs/spec.md, Interchange: those filters are the CMMC-68's). */
#ifndef GUS_DOS

typedef struct CaImp {          /* what happened */
    u32 lost;                   /* cells that do not fit */
    u32 valued;                 /* formulas that came as their last value */
    char first[12];             /* the first of them: "B7" */
} CaImp;

/* A reader fills an empty workbook with one sheet. GE_OK, GE_TOOBIG (what
 * fits is there), GE_FORMAT (nothing of use), GE_NOMEM, GE_IO. */
int ca_wk1_load(CaBook *b, u8 sheet, IoRd *r, CaImp *im);
int ca_slk_load(CaBook *b, u8 sheet, IoRd *r, CaImp *im);
int ca_dbf_load(CaBook *b, u8 sheet, IoRd *r, CaImp *im);
int ca_sc_load(CaBook *b, u8 sheet, IoRd *r, CaImp *im);
/* By CF_*. */
int ca_other_load(CaBook *b, u8 sheet, IoRd *r, int fmt, CaImp *im);
/* A new workbook with one sheet; as ca_import_book. */
int ca_other_book(CaBook **out, IoRd *r, int fmt, CaImp *im);
int ca_other_save(CaBook *b, u8 sheet, const FmRange *r, IoWr *w, int fmt);
int ca_wk1_save(CaBook *b, u8 sheet, const FmRange *r, IoWr *w);
int ca_slk_save(CaBook *b, u8 sheet, const FmRange *r, IoWr *w);
int ca_dbf_save(CaBook *b, u8 sheet, const FmRange *r, IoWr *w);

/* For the readers (caimp.c). Row and column may be too large: counted. */
int ca_imp_cell(CaBook *b, u8 sheet, CaImp *im, u32 row, u32 col,
                const CaCell *c);
/* A formula as text; if the core does not take it the value of *c is used,
 * and counted. */
int ca_imp_formula(CaBook *b, u8 sheet, CaImp *im, u32 row, u32 col,
                   const char *text, CaCell *c);
void ca_imp_width(CaBook *b, u8 sheet, u32 col, u32 width);
/* The look of a format and an alignment (FM_ALIGN_*). */
u16 ca_imp_look(CaBook *b, const char *fmt, int align);
/* The cell has this text, cut to what fits. */
void ca_imp_text(CaCell *c, const char *s, u16 n);
/* Eight bytes of an IEEE number, low one first. 0: it is none. */
int ca_imp_double(const u8 *p, FmNum *n);
void ca_exp_double(u8 *p, const FmNum *n);
/* Characters of code pages 437 and 850 and Latin-1. */
#define CA_CP_437 0
#define CA_CP_850 1
u8 ca_cp_in(int cp, u8 c);
u8 ca_cp_out(int cp, u8 c);
#endif

/* ================= catool.c =================
 * A tool with cells is a property of the sheet its results are on: "cross1",
 * "whatif1", "query1". Its words are key=value; those that are ranges are
 * known here and move with their cells. */
#define CA_TOOL_MAX 400
u16 ca_tool_next(const CaBook *b, u8 sheet, const char *kind, u16 after);
u16 ca_tool_new(const CaBook *b, u8 sheet, const char *kind);
void ca_tool_key(char *key, const char *kind, u16 no);
/* Adds " key=value" to buf, in quotation marks if it must be. */
void ca_tool_word(char *buf, u16 size, const char *key, const char *value);
void ca_tool_range(const CaBook *b, char *buf, u16 size, const char *key,
                   const FmRange *r);
/* The range behind a key. GE_OK, GE_NOTFOUND, GE_FORMAT. */
int ca_tool_get(const CaBook *b, u8 sheet, const char *text, const char *key,
                FmRange *r);
/* Within a change: cells have moved, or sheet id had another name. */
void ca_tools_adjust(CaEdit *e, const FmAdjust *a);
void ca_tools_renamed(CaEdit *e, u8 id, const char *was);

/* ================= caxtab.c ================= */

enum { XF_SUM, XF_COUNT, XF_AVERAGE, XF_MIN, XF_MAX, XF_COUNT_OF };

typedef struct CaCross {
    FmRange list;               /* with a row of titles */
    u8 row, col, val;           /* columns of the sheet */
    u8 no_col;                  /* only rows and one column of results */
    u8 fn;                      /* XF_* */
    FmCell to;                  /* the first cell of the result */
    FmRange was;                /* what it filled last; was.sheet == 255: */
} CaCross;                      /* nothing yet */

/* Calculates one and writes it as values. tick(permille) may be NULL; it
 * returns GE_CANCEL to give up. GE_RANGE: no data; GE_TOOBIG: too many
 * different names, or no room on the sheet; GE_EXISTS: other cells are in the
 * way. */
int ca_cross_run(CaEdit *e, CaCross *x, int (*tick)(u16 permille));
void ca_cross_text(const CaBook *b, const CaCross *x, char *buf, u16 size);
int ca_cross_parse(const CaBook *b, u8 sheet, const char *text, CaCross *x);

/* ================= cagoal.c =================
 * A CaTry calculates formulas for other inputs, beside the workbook, which
 * stays as it is. It keeps the cells that depend on the inputs. */
typedef struct CaTry CaTry;
#define CA_TRY_INPUTS 2
/* The workbook must be calculated. NULL: no memory. */
CaTry *ca_try_new(CaBook *b);
void ca_try_free(CaTry *t);
/* Input i (0, 1) is this cell, with this value from now on. */
int ca_try_set(CaTry *t, int i, const FmCell *at, const FmVal *v);
/* Works; 1: there is more. Negative: GE_NOMEM. */
int ca_try_step(CaTry *t, u16 ops);
/* The value of a cell; a text is valid until the next call. */
void ca_try_get(CaTry *t, const FmCell *at, FmVal *v);

/* Goal seek: finds x for the cell `input` so that `target` becomes goal. */
typedef struct CaGoal {
    FmCell target, input;
    FmNum goal;
    FmNum x, y;                 /* the best so far, and its result */
    u16 tries;
} CaGoal;
#define CA_GOAL_TRIES 200
/* GE_OK: found. GE_NOTFOUND: x and y are the nearest. GE_FORMAT: target has
 * no number, or no formula. GE_CANCEL, GE_NOMEM. */
int ca_goal_run(CaBook *b, CaGoal *g, int (*tick)(u16 permille));

/* What-if tables. r is the table: with one input its first row has the
 * formulas (from the second column on) and its first column the inputs; or the
 * other way round if `across`. With two, the formula is in the corner, the
 * first column has values for in[0], the first row for in[1]. */
typedef struct CaWhat {
    FmRange r;
    FmCell in[2];
    u8 two;
    u8 across;
} CaWhat;
void ca_what_text(const CaBook *b, const CaWhat *t, char *buf, u16 size);
int ca_what_parse(const CaBook *b, u8 sheet, const char *text, CaWhat *t);
/* Work on one, in steps. The results are put in with ca_whatjob_put. */
typedef struct CaWhatJob CaWhatJob;
CaWhatJob *ca_whatjob_new(CaBook *b, const CaWhat *t);
void ca_whatjob_free(CaWhatJob *j);
int ca_whatjob_step(CaWhatJob *j, u16 ops);     /* 1: there is more */
u16 ca_whatjob_done(const CaWhatJob *j);        /* permille */
void ca_whatjob_put(CaWhatJob *j, CaEdit *e);

/* ================= calink.c =================
 * A formula reads another workbook as [file.gc]Sheet!B7. The cells it needs
 * are kept in a sheet of this workbook with the name "[file.gc]Sheet", which
 * is protected and has the property "link": path= the file, read= when. */
int ca_link_is(const char *sheet_name);
/* Makes the sheets for the links in a formula that is typed. *made: how
 * many. */
int ca_link_sheets(CaEdit *e, const char *text, u16 *made);
/* Reads all files, or those of one sheet; home is the path of this workbook.
 * *missing: files that could not be read: their cells stay as they were read
 * last, or get #REF! if they never were. */
int ca_link_refresh(CaEdit *e, const char *home, u16 *read, u16 *missing);
/* 1 if a file has changed since it was read. */
int ca_link_old(CaBook *b, const char *home);

/* Results of queries in a range. Whoever has data (Base) says so with
 * ca_query_add(); a "query" property names the source and what it is asked. */
typedef struct CaQuerySrc {
    const char *name;           /* "base" */
    /* *state is the caller's from open to close. columns: how many. */
    int (*open)(void **state, const char *text, u16 *columns);
    /* The next row: 1, 0 at the end, or GE_*. */
    int (*next)(void *state);
    /* A column of it; row 0 of the range has the titles. */
    void (*title)(void *state, u16 col, char *buf, u16 size);
    void (*value)(void *state, u16 col, FmVal *v, char *text);  /* 255 */
    void (*close)(void *state);
} CaQuerySrc;
int ca_query_add(const CaQuerySrc *s);
/* Asks, writes the rows from *to on, and remembers it as property. */
int ca_query_put(CaEdit *e, const FmCell *to, const char *source,
                 const char *text);
int ca_query_refresh(CaEdit *e, u16 *done);

/* ================= with the screen ================= */
int ca_more_command(struct CaWin *w, u16 cmd, const TuiArg *arg);
int ca_more_state(struct CaWin *w, u16 cmd);    /* TUI_CS_*, or -1 */
int ca_more_edits(u16 cmd);                     /* it changes the workbook */
#ifdef GUS_FULL
int ca_more_idle(void);                         /* a slice; 1: there is more */
void ca_more_opened(struct CaDoc *d);           /* its links may be old */
void ca_more_closed(const struct CaDoc *d);
#else
#define ca_more_idle() 0
#define ca_more_opened(d) ((void)0)
#define ca_more_closed(d) ((void)0)
#endif
int ca_cross_dialog(struct CaWin *w);
int ca_cross_again(struct CaWin *w);
int ca_goal_dialog(struct CaWin *w, const char *arg);
int ca_what_dialog(struct CaWin *w, const char *arg);
int ca_what_again(struct CaWin *w);
int ca_what_idle(void);
void ca_what_closed(const struct CaDoc *d);
int ca_slash(struct CaWin *w, const char *arg);

#endif
