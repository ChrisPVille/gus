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
    u8 state;                   /* doc_state() on the status line */
    u8 old;                     /* a version of another; source: its name */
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
/* A version of a workbook, only to be looked at. An error: v is closed. */
int ca_doc_wrap(CaDoc **out, Doc *v, const char *name);
/* How much history the workbook wants to keep, in KB. */
i32 ca_doc_history(const CaDoc *d);
int ca_doc_save_version(CaDoc *d, const char *label);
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
enum { CF_NONE, CF_GC, CF_CSV, CF_TSV, CF_WK1, CF_SLK, CF_DBF, CF_SC, CF_PS,
       CF_PDF, CF_PCL, CF_TEXT };
/* What the module opens; the other formats are read where there is room for the
 * filters (docs/spec.md, Interchange: not on DOS). */
#ifdef GUS_DOS
#define CA_OPENS "gc;csv;tsv"
#define CA_IMPORTS "csv;tsv;txt"
#else
#define CA_OPENS "gc;csv;tsv;wk1;slk;dbf;sc"
#define CA_IMPORTS "csv;tsv;txt;wk1;slk;dbf;sc"
#endif
int ca_format_of(const char *path);         /* by extension; CF_GC if unknown */
int ca_format_by(const char *ext);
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
    u8 split;                   /* CP_UP, CP_LEFT: the window is split there */
    u8 pane;                    /* and in which part the cursor is */
    u16 ftop, fleft;            /* what the upper (left) part begins with */
    u16 srow, swide;            /* its lines (characters) with the divider */
    u8 up;                      /* lines above the part with `top` */
    u8 fn;                      /* columns in vcol at the left of `left` */
    u8 cond_due;                /* conditional formats may look different */
    u8 marks;                   /* values that are not allowed are marked */
    u32 seen;                   /* the cell whose note or hint was shown */
    u16 rows;                   /* rows of cells on the screen */
    u16 width;                  /* of the lines */
    u8 ncols;                   /* columns in vcol, the last maybe cut */
    u8 full;                    /* those that show whole */
    u8 vcol[CA_VCOLS];
    u8 vx[CA_VCOLS + 1];
    u16 rowno[CA_VROWS];        /* the row on a line; FM_ROWS: none, */
#define CA_DIVIDER 0xFFFFU      /* or this */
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
    u8 sum_due;                 /* the sum of what is selected, in a pause */
    char state_key;             /* of state[], see APP_STATE_KEY */
    char state[11];
    u8 fh_due;                  /* the helper does not know of a change */
    u8 fh_on;                   /* it was there: it follows what is typed */
    u16 fh_shut;                /* 1 + the word whose list Esc has closed */
    struct CaFHelp *fhelp;      /* its window (cafhelp.c), or NULL */
    u8 told;                    /* linear mode: 1 + the sheet it was told */
    u8 peers;                   /* there are colleagues: see capeer.c */
    FmRange looked;             /* selected when it last looked at them */
} CaWin;

#define CP_UP 1                 /* the upper part, or the divider below it */
#define CP_LEFT 2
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
ScrAttr ca_flags_attr(u8 f, int sel);           /* of CF_* */
void ca_paint_line(CaWin *w, int from);         /* the entry line */
/* CaBook.touched, with a CaDoc. */
void ca_touched(void *ctx, const FmRange *r, int layout);
/* Shows the fields of the last line; sum: with the sum of what is selected
 * (castat.c). */
void ca_stat_show(CaWin *w, int sum);
/* 1, or 0 after telling the user that the document can only be read. */
int ca_can_edit(CaWin *w);
/* Splits the window at the cursor, or makes one of it again; and the cursor
 * goes to the next part. */
int ca_split(CaWin *w);
int ca_pane_next(CaWin *w);
/* Marks what is not allowed where entries are checked, or not any more. */
void ca_marks(CaWin *w);
/* Commands that move the cursor. */
int ca_move_command(CaWin *w, u16 cmd);

/* ================= colleagues (capeer.c) ================= */

/* Over what was painted. */
void ca_peers_paint(CaWin *w);
/* Puts their letters at the end of the last line's field for size and sum. */
#define CA_ROOM 27              /* characters in it */
void ca_peers_stat(const CaWin *w, char *text);
int ca_peers(CaWin *w, int what);                   /* TUI_EV_PEERS */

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
u8 ca_line_tag(CaWin *w);
void ca_line_insert(CaWin *w, const char *s, u16 n);
/* Puts a text in place of the characters from .. to - 1. */
void ca_line_replace(CaWin *w, u16 from, u16 to, const char *s);
#define CA_TEXT_X 9             /* where the text begins */

/* ================= the helper (cafhelp.c) =================
 * It opens when no key has come for so many ms, or with the key of Choose from
 * List. Then it follows the typing until the formula is entered or left. Who types
 * without a pause never sees it, and on DOS its texts, 19 KB, are not loaded. */
#define CA_FHELP_MS 500
extern u16 ca_fhelp_ms;                         /* CA_FHELP_MS; tests change it */

void ca_fhelp_idle(CaWin *w);                   /* shows what the text asks for */
void ca_fhelp_close(CaWin *w);
int ca_fhelp_key(CaWin *w, u16 key);            /* 1: it was for the list */
void ca_fhelp_say(CaWin *w);                    /* linear mode: the argument */

void ca_line_abs(CaWin *w);                     /* A1, $A$1, A$1, $A1 */

/* ================= linear mode (casay.c) ================= */

void ca_ln(CaWin *w, u16 what);                 /* TUI_LN_* */

/* ================= commands (cacmd.c, casort.c, cadlg.c) ================= */

int ca_command(CaWin *w, u16 cmd, const TuiArg *arg);
u8 ca_cmd_state(CaWin *w, u16 cmd);
/* Says why a change did not go, unless it did. */
int ca_changed_rc(CaWin *w, int rc);
void ca_clip_free(void);
void ca_clip_closed(const CaDoc *d);
/* caclip.c: a row of the cells in st, which were in r, for app_clip_add();
 * and what is on the clipboard as CLIP_CELLS, put in at *to. *out: where. */
int ca_clip_give(CaBook *b, CaStore *st, const FmRange *r, int form, u16 row);
/* The filled cells of a range, which something is pasted over. */
u32 ca_clip_filled(CaBook *b, const FmRange *r);
int ca_clip_take(CaEdit *e, const FmCell *to, int values, FmRange *out);
int ca_set_width(CaWin *w, u16 width);

typedef struct CaSort {
    u16 key[3];                 /* columns */
    u8 down[3];
    u8 keys;
} CaSort;
/* GE_FORMAT: a formula would refer to cells off the sheet. */
int ca_sort(Doc *doc, const FmRange *r, const CaSort *how);

int ca_dialog(CaWin *w, u16 cmd, const TuiArg *arg);
/* To the cells of a link, in the active window. */
int ca_go_pos(const char *pos);
/* Dialogs with their page of help; make tells the user if it cannot. */
TuiDlg *ca_dlg_make(u16 res, TuiDlgProc proc, void *ctx);
int ca_dlg_run(TuiDlg *d, const char *topic);
void ca_refuse(u16 text);                       /* a message box */
/* That field n of STR_CA_KEYS holds no column of the range. */
void ca_bad_key(int n);
int ca_column_of(const char *s);        /* by its letters; -1 if it is none */
/* The selection, or the rows around the cursor that have something in them. */
void ca_block(CaWin *w, FmRange *r);
/* 1 if the first row looks like titles: texts over other things. */
int ca_has_titles(CaWin *w, const FmRange *r);
int ca_find_again(CaWin *w, int back);
void ca_find_reset(void);

/* ================= what belongs to cells (ca_rule.h) =================
 * canote.c: notes, checks of entries, protection. cafilt.c: filters,
 * subtotals, conditional formats. cavers.c: who changed what, and versions.
 * Commands that are not theirs give GE_UNSUPPORTED. */

int ca_note_command(CaWin *w, u16 cmd, const TuiArg *arg);
int ca_filt_command(CaWin *w, u16 cmd, const TuiArg *arg);
int ca_vers_command(CaWin *w, u16 cmd, const TuiArg *arg);
/* On a cell: its note, or what is to be typed there, in the status line. */
void ca_hint(CaWin *w);
/* 1 if the entry w->text may go into the cell; the user is told why not. */
int ca_entry_ok(CaWin *w);
/* The rows of a combo with conditions, CT_*. */
void ca_op_row(void *ctx, u16 row, char *buf, u16 size);
/* Appends "op=.. a=.. b=.." from three controls, and tries it. *rc is
 * GE_FORMAT (told, the field has the focus), GE_TOOBIG or GE_OK. */
int ca_op_text(CaWin *w, TuiDlg *d, int op, int id_a, const FmRange *r,
               char *buf, u16 size);
void ca_when(char *buf, u16 size, u32 time);    /* "2026-05-01 14:30" */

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
    u8 notes;                   /* and its notes */
    u16 note;                   /* the number of the next one */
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
/* All that is not calculated yet, with a progress box. GE_CANCEL. */
int ca_calculate(CaBook *b);
int ca_print_format(void);

/* Into the print queue of the session, with the cells as they are now. r: these
 * cells, or NULL. chart: only this one, or 0. path NULL: to the printer. The
 * user is told of errors. */
int ca_print(CaDoc *d, u8 sheet, const FmRange *r, u16 chart,
             const char *path, int fmt, const char *printer, int copies);
int ca_export(CaWin *w, const char *path);
int ca_write_sheet(CaBook *b, u8 sheet, const FmRange *r, const char *path,
                   int fmt, int all);   /* all: hidden rows, too */

/* ================= the module (camain.c, cabatch.c) ================= */

int ca_open(const char *path);
int ca_import(const char *path);
int ca_idle(void *ctx);
int ca_batch(int argc, char **argv);

#endif
