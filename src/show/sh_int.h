/* sh_int.h -- private to Show and its tests.
 *
 *   shmain.c   the module: starting, opening, new decks
 *   shdeck.c   a text as a deck: document type, paragraph kinds, the slides
 *   shcell.c   a slide in character cells
 *   shbig.c    block letters
 *   shtheme.c  themes
 *   shwin.c    the window: outline, slide view, list of slides
 *   shedit.c   commands that change slides
 *   shchart.c  the dialog for a chart, and what objects share
 *   shtable.c  tables linked from a workbook (not on DOS)
 *   shpres.c   presenting
 *   shnotes.c  the presenter's view on a second terminal (not on DOS)
 *   shpage.c   a slide on paper
 *   shprint.c  print jobs: slides, handouts, notes; the dialogs
 *   shconv.c   import and export
 *   shbatch.c  use from the command line
 *
 * Decks are WrDocs and their windows WrWins (wr_int.h): files, locks,
 * versions, comments, searching, spelling and print jobs are those of Write.
 */
#ifndef SH_INT_H
#define SH_INT_H

#include "wr_int.h"
#include "gusshow.h"

/* ================= decks (shdeck.c) ================= */

/* What a paragraph is, from the name of its style. */
#define SK_P 0
#define SK_LI 1
#define SK_OL 2
#define SK_QUOTE 3
#define SK_CODE 4
#define SK_TR 5
#define SK_TH 6
#define SK_CAPTION 7
#define SK_NOTE 8               /* speaker notes: never on the slide */
#define SK_OBJECT 9
#define SK_WHAT 0x0F
#define SK_LEVEL(k) (((k) >> 4) & 3)    /* of SK_LI and SK_OL, from 0 */
#define SK_SLIDE 0x80           /* the title of a slide; its layout: */
#define SK_LAYOUT(k) ((k) & 0x0F)
#define SL_BULLETS 0
#define SL_TITLE 1
#define SL_TWO 2
#define SL_TABLE 3
#define SL_CHART 4
#define SL_QUOTE 5
#define SL_CODE 6
#define SL_COUNT 7

#define SH_MAX_SLIDES 4000U
#define SH_NEVER 0xFFFFFFFFUL

/* A text with the list of its slides. The list is brought up to date when it
 * is asked for, or in idle slices. */
typedef struct ShDeck {
    const TxDoc *tx;
    u8 kind[TXS_MAX];           /* of each style, */
    u8 nkinds;                  /* as far as they have been looked at */
    u8 done;                    /* the list is complete */
    MemH list;                  /* ShEntry[] */
    u16 n, cap;
    u32 next;                   /* paragraph where the search goes on */
    u32 paras;                  /* paragraphs of the text when the list was
                                 * completed; 0: it is not all there */
    u32 stale;                  /* from this position on the list is old ... */
    u32 tail;                   /* ... but not for so many characters at the
                                 * end */
} ShDeck;

typedef struct ShSlide {
    u16 no;                     /* from 0 */
    u8 layout;                  /* SL_* */
    u8 titled;                  /* 0: text before the first title */
    u32 para;                   /* number of its first paragraph */
    u32 from, body, to;         /* its title, what follows, the next slide */
} ShSlide;

typedef struct ShPara {
    u32 from, end;              /* end: its mark */
    u16 attr;
    u8 kind;
} ShPara;

extern const DocType sh_doctype;

void sh_deck_init(ShDeck *k, const TxDoc *tx);
void sh_deck_free(ShDeck *k);
/* Follows an operation; cheap. */
void sh_deck_op(ShDeck *k, const u8 *op, u16 n);
/* Looks at up to `paras` paragraphs: 1 while there is more to do. */
int sh_deck_slice(ShDeck *k, u16 paras);
/* 1 if there is something to do for it. */
#define SH_DECK_OLD(k) (!(k)->done || (k)->stale != SH_NEVER)
/* The number of slides, at least 1. Finishes the list. */
u16 sh_count(ShDeck *k);
void sh_slide(ShDeck *k, u16 no, ShSlide *s);   /* the last if there are fewer */
/* Number of the slide a position is on. */
u16 sh_slide_at(ShDeck *k, u32 pos);
u8 sh_kind(ShDeck *k, u16 pattr);
/* The paragraph at *pos (0 if that is `to` or behind); moves *pos on. */
int sh_para(ShDeck *k, u32 *pos, u32 to, ShPara *p);
/* Title of a slide as plain text, "" if it has none. */
u16 sh_title(ShDeck *k, const ShSlide *s, char *buf, u16 size);
/* The same for slide no, quicker than finding all of the slide. */
u16 sh_title_no(ShDeck *k, u16 no, char *buf, u16 size);
/* Name of the style of a layout, and its number, SL_BULLETS if there is
 * none of that name. */
const char *sh_layout_style(int layout);
/* Whether the next unit is shown together with this paragraph. */
#define SH_TOGETHER(attr) ((attr) & TXP_KEEP)
/* Whether slides appear step by step, as the property `reveal` says. */
int sh_stepwise(ShDeck *k, const ShSlide *s);
/* The object of a paragraph: its type, or NULL, and *ob from the text in
 * buf. */
/* The characters of an object's paragraph, and the end. */
#define SH_OBJ_TEXT 1000
void sh_objects_refresh(void);
const ShObjType *sh_object(const TxDoc *tx, const ShPara *p, char *buf,
                           u16 size, ShObject *ob);

/* ================= themes (shtheme.c) ================= */

typedef struct ShTheme {
    char name[10];
    u8 big;                     /* titles in block letters where they fit */
    u8 rule;                    /* a line below the title */
    u8 frame;                   /* around the slide */
    u8 serif;                   /* prints in Times */
    u8 text, title, mark, dim;  /* colours, SC_PAIR */
} ShTheme;

const ShTheme *sh_theme(const TxDoc *tx);       /* of the property `theme` */
const ShTheme *sh_theme_no(u16 i);              /* NULL past the end */
const char *sh_theme_sheet(const TxDoc *tx);
ScrAttr sh_attr(const ShTheme *t, u8 look);

/* ================= a slide in cells (shcell.c) ================= */

#define SH_ALL 0xFFFFU

int sh_canvas_new(ShCanvas *c, int cols, int rows);     /* blank */
void sh_canvas_free(ShCanvas *c);
void sh_canvas_clear(ShCanvas *c);
/* Has up to `rows` rows of the window painted (SH_ALL_ROWS: as many as there
 * are) that are not as on the canvas. 1 while there are more: they stay on the
 * screen as they were until this is called again. */
#define SH_ALL_ROWS 999
int sh_canvas_show(TuiWin *w, ShCanvas *c, int x0, int rows);
/* Before the canvas is drawn on again a step at a time: what it has stays on
 * the screen until sh_canvas_show() brings the new one. */
void sh_canvas_keep(ShCanvas *c);
/* The rows on the screen have been moved: all are to be shown again. 0 if
 * there is no memory to know that. */
int sh_canvas_moved(ShCanvas *c);
/* Paints the rows of a window that need it, with the canvas from cell x0
 * on. */
void sh_canvas_paint(TuiWin *w, const ShCanvas *c, const ShTheme *t,
                     int x0);

#define SH_TITLE_MAX 160
#define SH_BIG_LINES 3          /* block letters: lines at most */
#define SH_CELL_COLS 12         /* of a table */

/* Paragraphs being set into a rectangle, or only counted. */
typedef struct ShFlow {
    ShCanvas *c;                /* NULL: counts only */
    ShDeck *k;
    const char *deck;
    int x, y, w, h;             /* the rectangle */
    int line;                   /* lines used */
    int skip;                   /* so many of them are above it */
    int gaps;                   /* lines that room between units would take */
    u16 unit, units;            /* begun, and how many to show */
    u32 pos, to;                /* the next paragraph, end of the text */
    u16 num[3];                 /* of the last list items */
    u8 gap;                     /* leave room between units */
    u8 obj;                     /* lines for an object */
    u8 objects;                 /* met */
    u8 joined;                  /* the next paragraph belongs to the unit */
    u8 last;                    /* kind of the paragraph before */
    u8 layout;
    u8 lost;                    /* a cell or a line of code was cut off */
    u8 ncols, col[SH_CELL_COLS];        /* of the table */
} ShFlow;

/* A slide being drawn, a step at a time. */
typedef struct ShDraw {
    ShFlow f;
    ShCanvas *c;
    const ShTheme *theme;
    ShSlide s;
    int x, y, w, h;             /* the rectangle, then that of the text */
    int lines, gaps;            /* of the first column */
    u32 split;                  /* where the second one starts */
    u16 units;                  /* to be shown */
    u16 has;                    /* units there are; 0 for a title slide */
    u16 tlen, at[SH_BIG_LINES + 1];     /* starts of the title's lines */
    u8 big;                     /* so many in block letters */
    u8 phase, col;
    u8 cut;                     /* the text needs more room */
    char title[SH_TITLE_MAX];
} ShDraw;

/* Whether a paragraph begins a unit; the text of the next number of a list. */
int sh_begins(const ShFlow *f, const ShPara *p);
u16 sh_number(ShFlow *f, int level, char *buf);

/* Arguments as for sh_draw(). A step is a paragraph; 1 while there are
 * more. The deck must not change until the last one. */
void sh_draw_begin(ShDraw *d, ShCanvas *c, int x, int y, int w, int h,
                   ShDeck *k, const ShSlide *s, const char *deck, u16 units);
int sh_draw_step(ShDraw *d);

/* Draws the first `units` units of a slide into a rectangle. deck: path of
 * the file. Returns the number of units it has; *cut (may be NULL) is set if
 * the text needs more room: then the last units shown are visible. */
u16 sh_draw(ShCanvas *c, int x, int y, int w, int h, ShDeck *k,
            const ShSlide *s, const char *deck, u16 units, int *cut);

/* Where the second column of a slide starts, s->to if there is none. */
u32 sh_split(ShDeck *k, const ShSlide *s);

/* ---- shbig.c ---- */
#define SH_BIG_ROWS 5
/* Cells n characters take in block letters, with the space behind. */
int sh_big_width(const u8 *s, u16 n);
void sh_big_draw(ShCanvas *c, int x, int y, const u8 *s, u16 n, u8 look);

/* ================= windows ================= */

typedef struct ShDoc {
    WrDoc w;                    /* first */
    ShDeck k;                   /* use sh_deck() */
    u8 props;                   /* properties changed: the sheet is old */
} ShDoc;

#define SV_OUTLINE 0
#define SV_SLIDE 1
#define SV_LIST 2

typedef struct ShWin {
    WrWin w;                    /* first */
    u8 view;                    /* SV_* */
    u8 stale;                   /* the canvas is out of date (shwin.c) */
    u16 sel;                    /* the slide chosen, but in the outline */
    u16 top;                    /* first one in the list */
    ShCanvas c;                 /* of the slide view */
    u16 row;                    /* titles being painted again */
    ShDraw draw;                /* the slide, in idle time */
    u16 told;                   /* linear mode: 1 + the slide it was told */
    u8 blank;                   /* the last line says how to begin */
    u8 source;                  /* the outline has the words of objects */
} ShWin;

#define SH_DOC(win) ((ShDoc *)(void *)(win)->w.d)

extern const WrKind sh_kind_deck;
#define sh_deck(win) (&SH_DOC(win)->k)

/* ---- shwin.c ---- */
int sh_win_open(WrDoc *d, WrWin **out);
void sh_view(ShWin *w, u8 view);
/* The slide the user is at, and going to one. */
u16 sh_current(ShWin *w);
void sh_go(ShWin *w, u16 no);
/* To the slide of a link (gusapp.h), in the active window. */
int sh_go_pos(const char *pos);
/* After a change of the deck by a command: shows slide no. */
void sh_changed(ShWin *w, u16 no);

/* ---- shsay.c: linear mode, TUI_LN_* ---- */
void sh_ln(ShWin *w, u16 what);
typedef struct ShTold {
    u16 no, shown;              /* 1 + the slide, and its units told */
} ShTold;
/* Of a slide that is presented: what has appeared since the last time. */
void sh_ln_shown(ShDeck *k, const ShSlide *s, const char *deck, u16 shown,
                 u16 units, ShTold *t, u16 what);

/* ---- shedit.c ---- */
/* Enter and Tab in the outline: GE_UNSUPPORTED if the editor should do what
 * it always does. */
int sh_newline(ShWin *w);
int sh_tab(ShWin *w, int in);
int sh_level(ShWin *w, int in);
int sh_new_slide(ShWin *w);
int sh_layout(ShWin *w, const char *name);      /* NULL: asks */
int sh_delete_slide(ShWin *w);
int sh_duplicate(ShWin *w);
int sh_move_slide(ShWin *w, int down);
int sh_notes(ShWin *w);                 /* to the notes of the slide */
void sh_setup(ShWin *w);
/* Makes an empty paragraph of a style at the end of a slide; *at is its
 * place. */
int sh_append(WrDoc *d, const ShSlide *s, const char *style, u32 *at,
              int *join);
/* The end of a command: rc is how it went. */
int sh_done(ShWin *w, int rc);

/* ---- shobj.c ---- */
/* The line that stands for an object in the outline (WrKind). */
int sh_obj_line(WrWin *w, u32 pos, int line, char *buf,
                u16 size);
int sh_obj_edit(ShWin *w);              /* asks what it is to be */
int sh_source(ShWin *w, int on);        /* the words instead of such lines */

/* ---- shchart.c ---- */
int sh_chart(ShWin *w);                 /* asks for a chart of the slide */
/* The object of a type that the user means: the paragraph with the cursor, or
 * the first one of the slide. 1: its words are in old[SH_OBJ_TEXT]. */
int sh_obj_find(ShWin *w, const ShSlide *s, const char *type, ShPara *p,
                char *old);
/* Gives the paragraph that text, or makes a new one if it is not there: the
 * end of a command. */
int sh_obj_put(ShWin *w, const ShSlide *s, int there, ShPara *p,
               const char *now);

/* ---- shtable.c (not on DOS) ---- */
extern const ShObjType sh_table_type;   /* cells of a workbook */
int sh_table(ShWin *w);                 /* asks for one */

/* ---- shpic.c ---- */
int sh_picture(ShWin *w, const char *path);     /* NULL: asks */

/* ---- shpres.c ---- */
int sh_present(ShWin *w, u16 first);
int sh_presenting(void);
/* Ends it if it shows this deck, which goes. */
void sh_present_close(const WrDoc *d);

/* ---- shnotes.c ---- */
/* Tells a presenter's view where the presentation is; quick, the file is
 * written by sh_tell_slice(). */
void sh_tell(ShDeck *k, const ShSlide *s, u16 shown, u16 units, u32 start);
int sh_tell_slice(void);        /* 1 while there is more to do */
void sh_tell_end(void);
int sh_follow(void);            /* opens the view */
#ifdef GUS_DOS                  /* there is no second terminal */
#define sh_tell(k, s, shown, units, start) ((void)0)
#define sh_tell_slice() 0
#define sh_tell_end() ((void)0)
#endif

/* ================= paper (shpage.c, shprint.c) ================= */

#define SF_SLIDES 0
#define SF_HAND2 1
#define SF_HAND4 2
#define SF_HAND6 3
#define SF_NOTES 4
#define SF_COUNT 5

/* A slide being set into a rectangle, a piece at a time. */
typedef struct ShPaper {
    ShDeck *k;
    const GssSheet *sheet;
    const ShTheme *theme;
    const char *deck;
    PrOut *o;
    ShSlide s;
    PrLen x, y, w, h;           /* the rectangle */
    PrLen bx, by, bw, bh;       /* the text below the title */
    u32 pos;                    /* the next paragraph */
    u32 split;                  /* where the second column starts */
    PrLen at;                   /* how far down it is */
    PrLen used;                 /* height measured */
    u16 scale;                  /* 1/1000 of the sizes of the sheet */
    u16 base;                   /* the same before the text was fitted */
    u8 phase, col;
    u8 wide;                    /* a line of code does not fit */
    u8 objects;
    u8 first;                   /* a row would start a table */
    u16 num[3];                 /* list items */
    PrLen left;                 /* height for each object */
    PrLen colw[PR_MAX_COLS];
    u8 ncols;
    u8 table;                   /* the widths of a table are being found, */
    u32 rows;                   /* its next row */
    u8 busy;                    /* a paragraph is being set: */
    u8 align;
    u8 lost;                    /* some text did not fit and is left out */
    u16 lscale;
    ShPara a;
    const GssPrint *g;          /* its style */
    u32 line;                   /* its next line */
    PrLen lx, ly, lw;           /* where that goes, and its room */
    PrOut *to;                  /* NULL: it is only measured */
    u8 row[256];                /* the text of a row of a table */
} ShPaper;

void sh_paper_begin(ShPaper *p, ShDeck *k, const GssSheet *sheet,
                    const char *deck, PrOut *o, const ShSlide *s, PrLen x,
                    PrLen y, PrLen w, PrLen h, PrLen design_w);
/* Sets a line or a row of a table. GE_BUSY while there is more. */
int sh_paper_step(ShPaper *p);
/* Sets one line of a paragraph from `from` in the width, or only measures it
 * with o NULL. Returns where the next one starts, end + 1 behind the last. */
u32 sh_paper_line(const TxDoc *tx, PrOut *o, u32 from, u32 end,
                  const GssPrint *g, PrLen size, PrLen x, PrLen y,
                  PrLen width, int align);

/* Line number `row` of a string resource. */
void sh_row(u16 id, u16 row, char *buf, u16 size);
extern const WrPrinter sh_printer;
/* How many slides of the last job lost text because there was no room for it,
 * and the number of the first one. Asked again it says 0. */
u16 sh_print_lost(u16 *first);
extern u16 sh_lost;             /* the number, without asking */
/* Number of the form with this name ("slides", "handout2", "notes" ...), or
 * -1. */
int sh_form(const char *name);
void sh_print_dialog(ShWin *w);
int sh_export(ShWin *w, const char *path);      /* NULL: asks */

/* ================= formats (shconv.c) ================= */

/* Makes a deck of a text (one of Write, or Markdown), which stays. */
int sh_from_text(TxDoc **out, const TxDoc *tx);
/* Makes a text of a deck, to be written as Markdown or plain text. */
int sh_to_text(TxDoc **out, const TxDoc *deck);
#define WF_DECK 100             /* a format besides those of Write */
/* Format of a file by its extension: WF_DECK, WF_MD, or WF_GW for others. */
int sh_format_of(const char *path);
/* Reads a stream of such a format as a deck. */
int sh_read(TxDoc **out, IoRd *r, int fmt);
int sh_read_file(TxDoc **out, const char *path, int fmt);
int sh_read_deck(TxDoc **out, IoRd *r);
/* Makes sure that the styles of decks have numbers in the text. */
int sh_add_styles(TxDoc *tx);
/* A new deck: a title slide without text. */
int sh_new_deck(TxDoc **out);

/* ================= the module ================= */
int sh_open(const char *path);
int sh_import(const char *path);
int sh_template(const char *path);
int sh_batch(int argc, char **argv);

#endif
