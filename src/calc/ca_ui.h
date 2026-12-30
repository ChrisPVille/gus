/* ca_ui.h -- private parts of Calc that know the screen: documents, windows,
 * the entry line, commands, printing. See ca_int.h for the list of files. */
#ifndef CA_UI_H
#define CA_UI_H

#include "ca_int.h"
#include "gustui.h"
#include "gusapp.h"
#include "gusprint.h"
#include "guscalc.h"

/* ================= documents (cadoc.c) ================= */

typedef struct CaDoc {
    struct CaDoc *next;
    Doc *doc;
    CaBook *b;
    u32 tick_at;                /* the last look at the journal */
    u32 asked_rev;
    u8 number;                  /* of an untitled one, 0: it has a file */
    u8 views;                   /* windows */
    u8 asked, drop;             /* the user said: do not save */
    u8 busy;                    /* the status line says that it calculates */
    u8 busy_shown;              /* and the status line says so */
    u32 busy_at;                /* since then */
    u8 stale_shown;             /* the status line says CALC */
    u8 told;                    /* that it could not calculate all */
    u8 saving;                  /* the status line says so */
    i8 save_err;                /* the user knows of it */
    FmRange last;               /* what changed last, to show an undo */
    char source[GUS_PATH_MAX];  /* the file it was imported from */
} CaDoc;

extern CaDoc *ca_docs;

const char *ca_reason(int status);
/* "Cannot <verb with name>: <why>" */
void ca_error(u16 verb, const char *name, int status);
/* path NULL: a new workbook with one sheet. info may be NULL. */
int ca_doc_open(CaDoc **out, const char *path, int flags, DocOpenInfo *info);
/* An untitled document for a workbook, which is freed on an error. */
int ca_doc_adopt(CaDoc **out, CaBook *b, const char *source, int flags);
void ca_doc_release(CaDoc *d);      /* if no window shows it */
CaDoc *ca_doc_find(const char *path);
void ca_doc_name(const CaDoc *d, char *buf, u16 size);
/* Where a file dialog begins: the file with another extension. */
void ca_doc_path_for(const CaDoc *d, char *buf, u16 size, const char *ext);
int ca_doc_save(CaDoc *d);
int ca_doc_save_as(CaDoc *d, const char *path);
/* Before closing: 0 if the user wants to stay. */
int ca_doc_ask(CaDoc *d);
/* A new workbook with the contents of a CSV or TSV file. */
int ca_import_book(CaBook **out, IoRd *r, int sep);

/* Formats of files. */
enum { CF_NONE, CF_GC, CF_CSV, CF_TSV, CF_PS, CF_PDF, CF_PCL, CF_TEXT };
int ca_format_of(const char *path);         /* by extension; CF_GC if unknown */
int ca_format_name(const char *word);       /* "csv"; CF_NONE */
const char *ca_format_ext(int fmt);

/* ================= windows (cawin.c) ================= */

#define CA_LABEL 6              /* columns of the row numbers */
#define CA_HEAD 2               /* rows above the cells */
#define CA_VCOLS 80             /* columns shown at most */
#define CA_VROWS 128

/* What is on a row of the screen, kept so that showing a cell again (the
 * cursor moves over it) does not format it again. */
typedef struct CaLine {
    u8 d0, d1;                  /* columns to be made again: d0 <= d1 */
    u8 bad;                     /* all of them */
    u8 marked;                  /* some characters have flags */
    u8 info[CA_VCOLS];          /* CI_* */
    u8 *text;                   /* characters, then their flags */
} CaLine;

#define CI_FILLED 1             /* there is a value */
#define CI_WANTS 2              /* a text that is, or would be, longer */
#define CI_COVER 4              /* under the end of a longer text */

enum { CM_READY, CM_ENTER, CM_EDIT, CM_POINT };

typedef struct CaWin {
    struct CaWin *next;
    TuiWin *win;
    CaDoc *d;
    u8 no;
    u8 sheet;
    /* the cursor and the selection */
    u16 row, col;
    u16 arow, acol;             /* the other corner */
    u8 sel;                     /* more than one cell */
    u8 whole;                   /* CW_ROWS, CW_COLS */
    u8 extend;                  /* arrows select */
    /* the part shown */
    u16 top, left;
    u16 frow, fcol;             /* rows and columns that stay */
    u16 rows;                   /* rows of cells on the screen */
    u16 width;                  /* of the lines */
    u8 ncols;                   /* columns in vcol, the last maybe cut */
    u8 full;                    /* those that show whole */
    u8 vcol[CA_VCOLS];
    u8 vx[CA_VCOLS + 1];
    CaLine *line[CA_VROWS];
    /* the entry line */
    u8 mode;                    /* CM_* */
    u8 same;                    /* nothing was typed yet */
    u16 len, cur, off;          /* of text; the first character shown */
    u16 pfrom;                  /* CM_POINT: where the reference begins */
    u16 prow, pcol, parow, pacol;
    char text[FM_SRC_MAX + 1];
    u8 line_due;                /* text is not that of the cell */
    u8 due;                     /* the status line, too */
} CaWin;

#define CW_ROWS 1               /* whole rows are selected */
#define CW_COLS 2

extern CaWin *ca_wins;

int ca_win_open(CaDoc *d, CaWin **out);
CaWin *ca_win_of(const CaDoc *d);
void ca_titles(const CaDoc *d);
void ca_status_due(const CaDoc *d);
/* The selection, or the cell of the cursor. */
void ca_sel(const CaWin *w, FmRange *r);
void ca_cell_at(const CaWin *w, FmCell *at);
/* Moves the cursor, with the selection if extend; shows it. */
void ca_goto(CaWin *w, u16 row, u16 col, int extend);
void ca_select(CaWin *w, const FmRange *r);     /* the cursor at its start */
void ca_cursor(CaWin *w);                       /* puts the terminal's */
/* Shows a cell without moving the cursor. */
void ca_show_cell(CaWin *w, u16 row, u16 col);
void ca_sheet_to(CaWin *w, u8 sheet);
/* Asks for painting. */
void ca_paint_cells(CaWin *w, const FmRange *r);
void ca_paint_line(CaWin *w, int from);         /* the entry line */
/* CaBook.touched, with a CaDoc. */
void ca_touched(void *ctx, const FmRange *r, int layout);
/* 1, or 0 after telling the user that the document can only be read. */
int ca_can_edit(CaWin *w);
/* Commands that move the cursor. */
int ca_move_command(CaWin *w, u16 cmd);

/* ================= the entry line (caline.c) ================= */

void ca_line_fill(CaWin *w);                    /* with the cell's text */
void ca_line_paint(CaWin *w);
void ca_line_cursor(CaWin *w);
void ca_line_begin(CaWin *w, int mode, u16 ch); /* ch 0: with what is there */
void ca_line_cancel(CaWin *w);
/* Puts the entry into the cell. 0 if it cannot be: then the user is told and
 * goes on typing. */
int ca_line_accept(CaWin *w);
int ca_line_key(CaWin *w, u16 key);             /* 1: it was for the line */
void ca_line_char(CaWin *w, u16 ch);
void ca_line_insert(CaWin *w, const char *s, u16 n);
void ca_line_abs(CaWin *w);                     /* A1, $A$1, A$1, $A1 */

/* ================= commands (cacmd.c, casort.c, cadlg.c) ================= */

int ca_command(CaWin *w, u16 cmd, const TuiArg *arg);
u8 ca_cmd_state(CaWin *w, u16 cmd);
/* Says why a change did not go, unless it did. */
int ca_changed_rc(CaWin *w, int rc);
void ca_clip_free(void);
void ca_clip_closed(const CaDoc *d);
void ca_clip_text(void);            /* for others: when the window is left */
int ca_set_width(CaWin *w, u16 width);

typedef struct CaSort {
    u16 key[3];                 /* columns */
    u8 down[3];
    u8 keys;
} CaSort;
/* GE_FORMAT: a formula would refer to cells off the sheet. */
int ca_sort(Doc *doc, const FmRange *r, const CaSort *how);

int ca_dialog(CaWin *w, u16 cmd, const TuiArg *arg);
int ca_find_again(CaWin *w, int back);
void ca_find_reset(void);

/* ================= charts (cachwin.c) ================= */

/* A new one for the selection. arg: words of a description, or NULL: the
 * user is asked. */
int ca_chart_new(CaWin *w, const char *arg);
int ca_chart_list(CaWin *w);        /* shows one, or lets the user choose */
int ca_chart_open(CaDoc *d, u8 sheet, u16 no);
void ca_charts_close(const CaDoc *d);
void ca_chart_titles(const CaDoc *d);   /* after another name */
/* Called for ca_touched if there are windows with charts. */
extern u8 ca_chart_windows;
void ca_chart_touched(const CaDoc *d, const FmRange *r, int layout);

/* Charts on slides (cashow.c). */
struct ShObjType;
extern const struct ShObjType ca_show_type;

/* ================= pages (caprint.c) ================= */

typedef struct CaPages {
    CaBook *b;
    u8 sheet;
    FmRange r;                  /* what is printed */
    u16 t0, t1;                 /* rows on top of each page; t1 < t0: none */
    u8 grid, heads;
    u8 charts;                  /* those of the sheet follow the cells */
    u8 alone;                   /* only the one with the number `chart` */
    u16 chart;                  /* the next one; 0: no more */
    PrPage page;
    PrSource src;
    /* where the source is */
    u16 c0, c1;                 /* columns of this strip of pages */
    u16 row;
    u16 cols;                   /* characters on a line */
    u8 part;                    /* CP_* */
    u8 given;                   /* the paragraph there was given out */
    u8 fixed;                   /* for a line printer */
    char *text;                 /* a line, its flags, and room for a cell */
} CaPages;

/* What a sheet prints as; NULL for r: its print area, or all of it. */
int ca_pages_begin(CaPages *p, CaBook *b, u8 sheet, const FmRange *r,
                   const char *date, int fixed);
/* Then only this chart is printed. */
void ca_pages_chart(CaPages *p, u16 no);
void ca_page_setup(const CaBook *b, u8 sheet, PrPage *page);
void ca_pages_end(CaPages *p);
int ca_pages_flags(const CaPages *p);
const PrDriver *ca_driver(int fmt);
int ca_print_format(void);

/* Printing in idle time is not possible while the user changes cells: a job
 * runs at once, with a progress box. r: these cells, or NULL. chart: only
 * this one, or 0. path NULL: to the printer. */
int ca_print(CaDoc *d, u8 sheet, const FmRange *r, u16 chart,
             const char *path, int fmt, const char *printer, int copies);
int ca_export(CaWin *w, const char *path);
int ca_write_sheet(CaBook *b, u8 sheet, const FmRange *r, const char *path,
                   int fmt);

/* ================= the module (camain.c, cabatch.c) ================= */

int ca_open(const char *path);
int ca_import(const char *path);
int ca_idle(void *ctx);
int ca_batch(int argc, char **argv);

#endif
