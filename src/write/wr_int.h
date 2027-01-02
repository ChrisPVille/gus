/* wr_int.h -- private to Write, its tests and Show, whose decks are texts too:
 * see WrKind.
 *
 *   wrmain.c   the module: starting, opening, idle work, leaving
 *   wrdoc.c    open documents: files, titles, closing
 *   wrwin.c    the document window: commands, styles, status line
 *   wrfind.c   find, replace, go to
 *   wrsetup.c  the page setup dialog
 *   wrpage.c   page breaks: laying out in the background, the page table
 *   wrprev.c   the preview window
 *   wrprint.c  printing and export as background work, their dialogs
 *   wrconv.c   formats: import, export, copying a document
 *   wrspell.c  spelling marks and the correction dialog
 *   wrnote.c   comments
 *   wrsug.c    suggest mode, the document with and without suggestions
 *   wrhist.c   versions
 *   wrbatch.c  use from the command line
 */
#ifndef WR_INT_H
#define WR_INT_H

#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusio.h"
#include "gusos.h"
#include "gusdoc.h"
#include "gustext.h"
#include "gusprint.h"
#include "gusstyle.h"
#include "gusedit.h"
#include "gustui.h"
#include "gusapp.h"
#include "guswrite.h"

/* ================= documents ================= */

/* A document being laid out: what a print job needs. */
typedef struct WrLayout {
    PrSource src;
    PrPage page;
    GssSource *g;
    PrJob *job;             /* NULL: none */
    const TxDoc *tx;
    struct WrDraws *draws;  /* its charts (wrchart.c), or NULL */
    struct WrLay *lay;      /* sections, references and the like (wrlay.c) */
} WrLayout;

typedef struct WrPage {     /* where a page starts */
    u32 para, off;
    u16 no;                 /* its number, as printed */
    u16 index;              /* pages before it, empty ones, too */
} WrPage;

/* What the next count of the pages can take over from one that was made before
 * the last changes (wrpage.c). */
typedef struct WrKnown {
    u32 of;                     /* `changes` up to which the rest holds */
    u32 from, to;               /* what was changed since, as the text is now:
                                 * nothing if from > to */
    u32 paras;                  /* paragraphs the text had */
    MemH part;                  /* WrPage[] of a count that was broken off ... */
    u16 parts;                  /* ... and their number; else 0 */
    u8 plain;                   /* 0: nothing can be taken over */
} WrKnown;

/* An operation: it changes the text from a to b, as it is then, and makes it
 * longer by delta. any 0: it changes no text. */
typedef struct WrSpan {
    u32 a, b;
    i32 delta;
    int any;
} WrSpan;

struct WrDoc;
struct WrWin;
struct WrOutput;

/* A module that lays out its pages itself. */
typedef struct WrPrinter {
    /* Starts a job that prints tx with this driver to w. tx and sheet stay as
     * they are until end(). path: of the document, "" if it has none. */
    int (*begin)(void **job, const TxDoc *tx, const GssSheet *sheet,
                 const char *path, const struct WrOutput *o,
                 const PrDriver *drv, IoWr *w);
    /* As pr_job_step() and pr_job_pages(); units are small pieces of work. */
    int (*step)(void *job, u16 units);
    u16 (*pages)(const void *job);
    void (*end)(void *job);
} WrPrinter;

/* ---- kinds of documents ----
 * What differs between Write's documents and those of another module that are
 * texts with the same files, versions, comments, search, spelling and print
 * jobs. That module extends WrDoc and WrWin by structures that begin with
 * them, and has a window class whose functions pass on to wr_win_*() what
 * they do not do themselves. All members from sheet on may be NULL. */
typedef struct WrKind {
    const DocType *type;
    DocType *adopts;            /* room for wr_doc_adopt() */
    u16 doc_size;               /* of the structure that extends WrDoc */
    u8 pages;                   /* wants the page table of wrpage.c */
    int (*open)(struct WrDoc *d, struct WrWin **out);   /* a window */
    void (*status)(struct WrWin *w);    /* writes the status line */
    /* Defaults of the style sheet for a text, see gss_set_defaults(). */
    const char *(*sheet)(const TxDoc *tx);
    /* Told of each operation, before the views. Runs on the keystroke path. */
    void (*changed)(struct WrDoc *d, const u8 *op, u16 n);
    void (*release)(struct WrDoc *d);   /* the document goes */
    const WrPrinter *print;
    /* The line that stands for a paragraph of style "object" in the editor, and
     * 1; 0: its text does. buf NULL: only asks. NULL: a chart of Write. */
    int (*object)(struct WrWin *w, u32 pos, int line, char *buf,
                  u16 size);
} WrKind;
extern const WrKind wr_kind;            /* Write's own */

typedef struct WrDoc {
    struct WrDoc *next;
    const WrKind *kind;
    Doc *doc;
    TxDoc *tx;
    GssSheet *sheet;
    u8 views;               /* editor windows */
    u8 number;              /* of an untitled document, else 0 */
    u8 edited;              /* changed since edit_at was set */
    u8 asked;               /* the user was asked at revision asked_rev ... */
    u8 drop;                /* ... and does not want the changes */
    u32 asked_rev;
    u32 edit_at;            /* os_ticks() of the last change, about */
    u32 tick_at;
    u32 changes;            /* operations so far, for what is derived */
    /* the page table (wrpage.c) */
    MemH pages;             /* WrPage[], 0 = there is none */
    u16 npages;             /* of paper */
    u16 entries;            /* of the table: pages with text */
    i16 first_page;         /* number of the first one */
    u32 pages_of;           /* `changes` it was made at */
    struct WrMap *map;      /* being made */
    WrKnown known;
    TuiWin *preview;        /* its window (wrprev.c), or NULL */
    u8 map_failed;          /* not to be tried until the next change */
    u8 count_field;         /* the text shows numbers of pages */
    u8 refs;                /* and refers to places in it */
    struct WrForms *forms;  /* values in its tables (wrform.c), or NULL */
    u8 suggest;             /* changes are only suggested */
    u8 saving;              /* doc_saving() when the user was last told, */
    i8 save_err;            /* and doc_save_error() */
    char source[GUS_PATH_MAX];  /* the file it was imported from, or ""; the
                                 * title of a version */
    struct WrDoc *of;       /* this is an earlier version of that one, */
    u32 of_time;            /* saved then; 0: it is a comparison */
} WrDoc;

extern WrDoc *wr_docs;

/* Formats (wrconv.c). */
#define WF_NONE 0
#define WF_GW 1
#define WF_TXT 2
#define WF_MD 3
#define WF_RTF 4            /* up to here: those that can be read */
#define WF_TEX 5
#define WF_TROFF 6
#define WF_PS 7             /* from here on: pages */
#define WF_PDF 8
#define WF_TEXT 9           /* for a line printer */
#define WF_PCL 10
#define WF_FX 11            /* Epson printers */
#define WF_LQ 12

/* ---- wrdoc.c ---- */
/* Opens a .gw file (path) or an empty document (NULL). */
int wr_doc_open(WrDoc **out, const char *path, int flags, DocOpenInfo *info);
int wr_doc_open_as(WrDoc **out, const WrKind *kind, const char *path,
                   int flags, DocOpenInfo *info);
/* Makes a text an untitled document; tx is taken over or freed. flags: 0 or
 * DOC_NOJOURNAL. */
int wr_doc_adopt(WrDoc **out, TxDoc *tx, const char *source, int flags);
int wr_doc_adopt_as(WrDoc **out, const WrKind *kind, TxDoc *tx,
                    const char *source, int flags);
/* A version as a document. doc is taken over; path: of the document it is a
 * version of. */
int wr_doc_wrap(WrDoc **out, const WrKind *kind, Doc *doc, const char *path,
                const char *title);
/* A style sheet with the defaults of the kind, and what the sheet the text
 * names says. Only GE_NOMEM is an error. */
int wr_sheet_new(GssSheet **out, const WrKind *kind, const TxDoc *tx,
                 const char *path);
/* Closes it if no window shows it any more. */
void wr_doc_release(WrDoc *d);
/* The open document with this path, or NULL. */
WrDoc *wr_doc_find(const char *path);
/* "REPORT.GW" or "Untitled 1". */
void wr_doc_name(const WrDoc *d, char *buf, u16 size);
int wr_doc_save(WrDoc *d);
int wr_doc_save_as(WrDoc *d, const char *path);     /* NULL: asks */
/* Saves it as a version with this comment. */
int wr_doc_save_version(WrDoc *d, const char *label);
/* Asks about unsaved changes. 0: the user wants to stay. */
int wr_doc_ask(WrDoc *d);
/* A path for a file made from the document: its own or its source's with
 * another extension. */
void wr_doc_path_for(const WrDoc *d, char *buf, u16 size, const char *ext);
/* "Cannot <verb> <name>: why". verb is a STR_* with %s. */
void wr_error(u16 verb, const char *name, int status);
const char *wr_reason(int status);

/* ================= windows ================= */

#define SP_LINE_MARKS 6
typedef struct WrLine {     /* what is known about the spelling of a line */
    u32 from;
    u8 len;                 /* 0: the entry is free */
    u8 next;                /* checked up to here */
    u8 n;                   /* misspelled words: */
    u8 held;                /* the word at the cursor was let pass */
    u8 at[SP_LINE_MARKS], wlen[SP_LINE_MARKS];
} WrLine;

typedef struct WrWin {
    struct WrWin *next;
    TuiWin *win;
    WrDoc *d;
    EdView *v;
    u8 typed;               /* the text changed since idle work was done */
    u8 pause;               /* wait for a pause in the typing */
    u8 due;                 /* the status line is out of date */
    u8 note_due;            /* 1: the note, too; 2: it goes, text is typed */
    /* spelling */
    WrLine *line;
    u8 lines, hint;
    u8 place;               /* entries made for the height of the window */
    u8 filled;              /* entries from here on are free */
    u32 beyond;             /* nothing is known about lines from here on */
    u8 unchecked;           /* some line may need checking */
    u8 held;                /* so may the word where the cursor was: */
    u32 held_pos;
    u32 held_cur;           /* the cursor when that was looked at last, */
    u32 held_of;            /* and `changes` */
    u32 note_at;            /* cursor when a comment was last shown */
    struct WrOutl *outl;    /* shows the outline (wroutl.c), else NULL */
} WrWin;

extern WrWin *wr_wins;

/* ---- wrwin.c ---- */
int wr_win_open(WrDoc *d, WrWin **out);
/* The same with this window class. size: of the structure that extends
 * WrWin. */
int wr_win_make(WrDoc *d, const TuiWinClass *cls, u16 size, WrWin **out);
/* The functions of Write's own class. */
void wr_win_paint(TuiWin *win);
int wr_win_event(TuiWin *win, const TuiEvent *ev);
int wr_win_command(TuiWin *win, u16 cmd, const TuiArg *arg);
u8 wr_win_state(TuiWin *win, u16 cmd);
int wr_win_can_close(TuiWin *win);
void wr_win_destroy(TuiWin *win);
int wr_win_idle(TuiWin *win);
/* Fits the editor into the window. */
int wr_win_place(WrWin *w);
/* Any window of the document, NULL if there is none. */
WrWin *wr_win_of(const WrDoc *d);
void wr_titles(const WrDoc *d);
void wr_status_due(const WrDoc *d);     /* its windows' status lines */
/* Applies an operation; *join is 0 for the first one of an undo step and
 * set to 1. */
int wr_apply(WrDoc *d, const u8 *op, u16 n, int *join);
/* 0, with a message, if the document cannot be changed. */
int wr_can_edit(WrWin *w);
/* Names of styles, for lists: the document's, then others of the sheet.
 * NULL past the end. */
const char *wr_style_name(const WrDoc *d, int i);

/* ---- wrfind.c ---- */
void wr_find_reset(void);           /* a new session */
void wr_find_dialog(WrWin *w);
void wr_replace_dialog(WrWin *w);
int wr_find_text(WrWin *w, const char *text);
int wr_find_again(WrWin *w, int back);
int wr_goto(WrWin *w, const TuiArg *arg);
/* Links to a place (gusapp.h): goes to one in the active window; copies one to
 * where the cursor is. */
int wr_go_pos(const char *pos);
int wr_copy_link(WrWin *w);

/* ---- wrsetup.c ---- */
void wr_page_setup(WrWin *w);
/* 1 if a page specification (or NULL) has this word. */
int wr_page_word(const char *spec, const char *word);

/* ---- wrpage.c ---- */
int wr_layout_begin(WrLayout *l, const TxDoc *tx, const GssSheet *sheet,
                    const char *date);
void wr_layout_end(WrLayout *l);    /* the job too */
/* How a job must run so that page counts come out right: 0 or
 * PR_JOB_TWO_PASS. known (may be NULL) is the document tx is, or is a copy
 * of: if its page table is valid, &P is replaced by the number. */
int wr_layout_flags(WrLayout *l, const TxDoc *tx, const WrDoc *known);
void wr_today(char *buf);           /* 11 bytes */
/* 1 if the page table is that of the text as it is. */
int wr_pages_valid(const WrDoc *d);
/* One slice of work at the page table: 1 while there is more. */
int wr_pages_slice(WrDoc *d);
/* Makes the page table now, showing progress. */
int wr_pages_wait(WrDoc *d);
/* Number of the page of a place as the table has it, 0 if unknown. */
u16 wr_page_at(const WrDoc *d, u32 para, u32 off);
/* First character of page no; GE_RANGE. */
int wr_page_start(const WrDoc *d, u16 no, u32 *pos);
/* Pages in front of the one with this place. */
u16 wr_page_index(const WrDoc *d, u32 para, u32 off);
/* The same for the first page with this number, -1: there is none. */
int wr_page_numbered(const WrDoc *d, u16 no);
void wr_pages_free(WrDoc *d);
/* Follows an operation, which `changes` counts already. On the path of a key. */
void wr_pages_op(WrDoc *d, const u8 *op, u16 n, const WrSpan *s);

/* ---- wrprev.c ---- */
int wr_preview(WrDoc *d);
/* Closes the preview of a document that goes. */
void wr_preview_close(const WrDoc *d);

/* ---- wrprint.c ---- */
typedef struct WrOutput {
    int fmt;                /* WF_PS and higher */
    const char *path;       /* file, or NULL for the printer: */
    const char *printer;    /* NULL: the default one */
    u16 from, to;           /* pages; to = 0: all */
    u16 copies;             /* 0 = 1; not of WF_TEXT */
    u8 form;                /* for a WrPrinter: what pages to make */
    u8 view;                /* TXV_*: suggestions marked, accepted or left
                             * out */
    u8 type;                /* 0: as the page setup says, else WR_TYPE_SET and
                             * PR_TYPE_* */
} WrOutput;
#define WR_TYPE_SET 0x80
const PrDriver *wr_driver(int fmt);
/* The format the printer of the settings wants. */
int wr_print_format(void);
void wr_print_dialog(WrWin *w);
int wr_export(WrWin *w, const char *path);  /* NULL: asks */
/* The pages of a file of Write as a file, in the background: WF_PS ... */
int wr_export_file(const char *from, const char *to, int fmt);
/* Gives the queue of the session (appprint.h) a copy. */
int wr_print_start(WrDoc *d, const WrOutput *o);

/* ---- wrconv.c ---- */
int wr_format(const char *name);            /* WF_*, WF_NONE if unknown */
const char *wr_format_ext(int fmt);
/* Format of a file by its extension: WF_GW if it has another one. */
int wr_format_of(const char *path);
int wr_format_by(const char *ext);
int wr_read(TxDoc **out, IoRd *r, int fmt, int reflow);
int wr_read_file(TxDoc **out, const char *path, int fmt, int reflow);
/* WF_GW, WF_TXT (wrapped at width, 0 = not), WF_MD; not on DOS WF_RTF, WF_TEX
 * and WF_TROFF: GE_UNSUPPORTED. */
int wr_write(const TxDoc *tx, IoWr *w, int fmt, int width);
int wr_write_file(const TxDoc *tx, const char *path, int fmt, int width);

/* ---- wrspell.c ---- */
void wr_spell_reset(void);          /* a new session */
void wr_spell_end(void);            /* the last window closed */
int wr_spell_marks_on(void);
void wr_spell_toggle(void);
int wr_spell_place(WrWin *w);       /* the window has another size */
void wr_spell_free(WrWin *w);
/* Follows an operation, before the views do. */
void wr_spell_op(WrWin *w, const u8 *op, u16 n, const WrSpan *s);
int wr_spell_marks(void *ctx, EdView *v, u32 from, u32 to, EdMark *out,
                   int max);
int wr_spell_slice(WrWin *w);       /* 1 while there is more to do */
void wr_spell_dialog(WrWin *w);

/* ---- wrnote.c ---- */
/* The hook of the editor: comments and misspelled words. */
int wr_marks(void *ctx, EdView *v, u32 from, u32 to, EdMark *out, int max);
/* Shows the comment at the cursor, when the user pauses. 0: not yet, a message
 * is in the way. */
int wr_note_show(WrWin *w);
int wr_note_command(WrWin *w, u16 cmd, const TuiArg *arg);
/* "2026-12-29 13:05" */
void wr_when(char *buf, u16 size, u32 time);

/* ---- wrsug.c ---- */
/* The user's name as his comments and suggestions have it, at most
 * TXC_AUTHOR_MAX characters; and the initials of an author. */
void wr_me(char *buf, u16 size);
void wr_initials(char *buf, u16 size, const char *author);
int wr_suggest(WrWin *w);           /* switches the mode */
/* A copy as with TXV_*; `spell` puts {++ ++} and {-- --} around what is
 * suggested. fn as in tx_doc_copy. */
int wr_viewed(TxDoc **out, const TxDoc *tx, int view, int spell,
              int (*fn)(u16 permille));
/* Opens a window with the document as TXV_ACCEPTED or TXV_ORIGINAL, to be
 * read only. */
int wr_view_as(WrWin *w, int view);
/* "Insert "text"". */
void wr_sug_words(char *buf, u16 size, TxDoc *tx, const TxComment *c);

/* ---- wrtool.c ---- */
/* Counts words and the like in the selection or the document and shows them;
 * with suggestions also for the document with and without them. */
int wr_count(WrWin *w);
/* Puts what a command makes of the selection in its place. cmd NULL: asks. Not
 * on DOS. */
int wr_filter(WrWin *w, const char *cmd);
/* A footnote behind the selection or at the cursor; text NULL: asks. */
int wr_footnote(WrWin *w, const char *text);
/* The same for a field: "page", "pages", "date" or "title". */
int wr_field(WrWin *w, const char *code);
/* Puts in a text as a footnote (TXA_NOTE) or a field (TXA_FIELD). */
int wr_put_marked(WrWin *w, const char *text, u16 bit);

/* ---- wrhist.c ---- */
/* "Save" in the window of a version, which itself cannot change: asks whether
 * to restore it or to save it as a file. */
int wr_version_keep(WrDoc *d);
int wr_save_version(WrWin *w, const char *label);   /* NULL: asks */
void wr_versions(WrWin *w);

/* ---- wrmain.c ---- */
int wr_open(const char *path);
/* Opens the first window of a new document; rc is how making it went. Tells
 * the user about errors, and with info how the file was opened. */
int wr_show(WrDoc *d, int rc, const char *name, const DocOpenInfo *info);
int wr_import(const char *path, int reflow);
int wr_idle(void *ctx);
/* The value of a header line ("%title ") of a file, "" if it has none. */
void wr_file_prop(const char *path, const char *key, char *buf, u16 size);

/* ---- wrbatch.c ---- */
int wr_batch(int argc, char **argv);

#include "wrext.h"
#include "wrstruc.h"

#endif
