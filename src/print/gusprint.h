/* gusprint.h -- ICD-9, the print core: page layout with font metrics and
 * drivers for PostScript, PDF, PCL, plain printer text and a character-cell
 * preview (PR-1 .. PR-9).
 *
 * A module describes its document as a stream of PARAGRAPHS made of RUNS,
 * with every style already resolved to numbers (PrSource). The print core
 * breaks lines with the font width tables, fills pages and calls a DRIVER
 * for each piece of text and each rule. A job runs in slices so that the
 * session stays responsive (design rule 8).
 *
 * All measures are in MILLIPOINTS (1/1000 pt; 72,000 per inch) in i32, with
 * the origin at the top left corner of the page, y growing downwards. No
 * floating point anywhere (design rule 13).
 */
#ifndef GUSPRINT_H
#define GUSPRINT_H

#include "gus.h"
#include "gusio.h"

typedef i32 PrLen;              /* millipoints */
#define PR_PT(n) ((PrLen)(n) * 1000L)
#define PR_MM(n) ((PrLen)(n) * 2835L)       /* 1 mm = 2.835 pt */
#define PR_INCH(n) ((PrLen)(n) * 72000L)

/* ---- fonts (PR-3): the PostScript base fonts, widths built in ---- */
#define PR_TIMES 0
#define PR_HELV 4
#define PR_COURIER 8
#define PR_SYMBOL 12
#define PR_F_BOLD 1             /* add to the family: PR_TIMES + PR_F_BOLD */
#define PR_F_ITALIC 2
#define PR_NFONTS 13

/* PostScript name of a font, e.g. "Times-BoldItalic". */
const char *pr_font_name(int font);
/* Advance width of a character in 1/1000 of the font size. Codes 32..126
 * are ASCII with 39 = straight quote (quotesingle) and 96 = grave; other
 * codes have the width of a space. */
u16 pr_char_width(int font, u8 ch);
/* Width of n characters at a size, in millipoints. */
PrLen pr_text_width(int font, PrLen size, const u8 *s, u16 n);
/* Ascender and descender of the family in 1/1000 of the size (positive). */
u16 pr_font_ascent(int font);
u16 pr_font_descent(int font);

/* ---- page setup (PR-2, WR-5) ---- */
typedef struct PrPage {
    PrLen width, height;        /* paper */
    PrLen top, bottom, left, right;     /* margins */
    PrLen header_y, footer_y;   /* baseline distance of header from the top
                                 * edge and of footer from the bottom edge */
    /* Header and footer: three parts each, left | centre | right, with
     * fields &p page number, &P page count, &d date, &t title, && for &.
     * Empty strings print nothing. */
    char header[3][48];
    char footer[3][48];
    i16 first_page;             /* number of the first page */
    u8 landscape;               /* width/height already swapped; drivers
                                 * rotate the medium */
    u8 header_font, footer_font;
    PrLen header_size, footer_size;
    char title[64];
    char date[16];              /* text for &d, set by the caller */
    u16 copies;                 /* the printer makes, 0 = 1; for the PostScript
                                 * and PCL drivers; not in the page spec */
} PrPage;

/* Fills *p with defaults: A4 (or "letter", "legal", "a5") portrait, 25 mm
 * margins, no header, centred page number footer in Times 10. Returns
 * GE_NOTFOUND for an unknown paper name (A4 is used). */
int pr_page_default(PrPage *p, const char *paper);
/* Parses a "%page" property value such as
 *   "a4 margins=25mm" "letter landscape top=1in bottom=20mm left=30mm"
 * over the defaults. Units: mm, in, pt. Unknown words are ignored and
 * counted in the result (>= 0), so newer files still print. */
int pr_page_parse(PrPage *p, const char *spec);
/* The inverse: writes a canonical spec into buf. */
void pr_page_format(const PrPage *p, char *buf, u16 size);

/* ---- layout input ---- */
#define PR_ALIGN_LEFT 0
#define PR_ALIGN_CENTER 1
#define PR_ALIGN_RIGHT 2
#define PR_ALIGN_JUSTIFY 3

#define PR_PARA_TEXT 0
#define PR_PARA_ROW 1           /* table row: cells separated by '\t' */
#define PR_PARA_BREAK 2         /* explicit page break, no text */
#define PR_PARA_DRAW 3          /* a drawing on one page: see draw */

#define PR_MAX_COLS 12

struct PrOut;

typedef struct PrPara {
    u8 kind;                    /* PR_PARA_* */
    u8 font;                    /* family + style of plain text in it */
    u8 align;
    u8 keep_next;               /* stay on the page of the next paragraph */
    u8 break_before;            /* start a new page */
    u8 widow_ctl;               /* never leave one line alone on a page */
    u8 header_row;              /* PR_PARA_ROW: repeat at each page top */
    u8 ncols;                   /* PR_PARA_ROW: number of columns */
    PrLen size;                 /* font size */
    PrLen leading;              /* baseline to baseline */
    PrLen space_before, space_after;
    PrLen indent_left, indent_right;
    PrLen indent_first;         /* added to indent_left on the first line;
                                 * negative for a hanging indent */
    PrLen col_width[PR_MAX_COLS];   /* PR_PARA_ROW: 0 = share what is left
                                     * equally */
    u8 rules;                   /* PR_PARA_ROW: bit 0 rule above, 1 below,
                                 * 2 between columns and at the sides */
    char marker[8];             /* list marker set in the hanging indent:
                                 * "\x95" bullet (drivers draw a bullet),
                                 * "1." ... ; empty for none */
    /* PR_PARA_DRAW: a chart, say. It has no runs (next_run is not called)
     * and takes the height given, at most that of a page's body. draw is
     * called when its place is known, which is after next_para has gone on to
     * other paragraphs, with draw_arg to tell which one it is. It uses the
     * functions of o->drv within the rectangle; a fixed-pitch driver wants
     * what is on a page from the top to the bottom, on the grid. */
    PrLen height;
    int (*draw)(void *draw_ctx, u16 draw_arg, struct PrOut *o, PrLen x,
                PrLen y, PrLen w, PrLen h);
    void *draw_ctx;
    u16 draw_arg;
} PrPara;

/* Run flags. */
#define PR_R_BOLD 0x01
#define PR_R_ITALIC 0x02
#define PR_R_MONO 0x04          /* Courier, same size */
#define PR_R_UNDER 0x08
#define PR_R_STRIKE 0x10
#define PR_R_SUPER 0x20
#define PR_R_SUB 0x40
#define PR_R_NOTE 0x80          /* the run is the text of a footnote: a
                                 * number is set here and the text at the
                                 * page foot (PR-8) */
#define PR_R_FIELD 0x100        /* the run is a field code: "page", "pages",
                                 * "date", "title"; others print as text */
#define PR_R_BAR 0x200          /* lines with some of the run get a change bar
                                 * in the left margin */

typedef struct PrRun {
    const u8 *text;             /* valid until the next call to the source */
    u16 len;
    u16 flags;
} PrRun;

/* The document as the print core pulls it. All functions return GE_OK,
 * GE_EOF at the end (of the document for next_para, of the paragraph for
 * next_run), or an error that aborts the job. */
typedef struct PrSource {
    void *ctx;
    /* Back to the first paragraph (jobs that need the page count run the
     * layout twice). */
    int (*rewind)(void *ctx);
    int (*next_para)(void *ctx, PrPara *p);
    /* Runs of the current paragraph in order; a run is at most 512 bytes
     * and never contains '\n'. */
    int (*next_run)(void *ctx, PrRun *r);
} PrSource;

/* ---- drivers ---- */
typedef struct PrOut PrOut;     /* a driver's view of the job */

typedef struct PrDriver {
    const char *name;           /* "ps", "pdf", "pcl", "text", "cells" */
    u8 fixed_pitch;             /* 1: the layout uses Courier 12 on a 10 cpi
                                 * by 6 lpi grid for everything */
    int (*begin_doc)(PrOut *o);
    int (*begin_page)(PrOut *o, u16 number);
    /* Text with its baseline starting at (x, y). */
    int (*text)(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                const u8 *s, u16 n);
    /* A straight line of the given thickness. */
    int (*rule)(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1, PrLen w);
    int (*end_page)(PrOut *o);
    int (*end_doc)(PrOut *o, u16 pages);
    /* A polygon with n corners (3 or more; x and y in turn), filled with a
     * grey of 0 (white) to 100 per cent (black) over what was there, and
     * with a line of thickness w around it (0: none). pr_drv_text leaves it
     * out, pr_drv_cells shows no line, and PCL no white. May be NULL. */
    int (*area)(PrOut *o, const PrLen *xy, int n, int grey, PrLen w);
} PrDriver;

extern const PrDriver pr_drv_ps;        /* PostScript Level 1 (PR-4) */
extern const PrDriver pr_drv_pdf;       /* PDF 1.4, base fonts (PR-5) */
extern const PrDriver pr_drv_pcl;       /* PCL 5, printer fonts (PR-9) */
extern const PrDriver pr_drv_text;      /* line printer (PR-6): form feeds,
                                         * bold and underline by overstrike */
extern const PrDriver pr_drv_cells;     /* preview (PR-7), see below */

struct PrOut {
    const PrDriver *drv;
    const PrPage *page;
    IoWr *w;                    /* output stream (NULL for pr_drv_cells) */
    void *state;                /* driver's own state, from mem_palloc */
    void *user;                 /* pr_drv_cells: a PrCells */
};

/* Target of the preview driver: one page as character cells. The driver
 * scales the page to cols x rows cells and draws the text of page number
 * want_page into it (rules become '-' and '|'); other pages are only
 * counted. attr[] gets PR_R_BOLD/ITALIC/UNDER/STRIKE per cell when
 * not NULL. */
typedef struct PrCells {
    u16 want_page;
    u8 cols, rows;
    u8 *ch;                     /* cols * rows, row-major */
    u8 *attr;
} PrCells;

/* ---- jobs ---- */
typedef struct PrJob PrJob;

#define PR_JOB_TWO_PASS 0x01    /* resolve "&P" / "pages" (PR-11): lay out
                                 * once to count, then again to print */

/* Starts a job. src, page, drv and w must stay valid until pr_job_end. */
int pr_job_begin(PrJob **out, const PrSource *src, const PrPage *page,
                 const PrDriver *drv, IoWr *w, void *user, int flags);
/* Lays out and outputs up to max_lines lines. Returns GE_BUSY while there
 * is more, GE_OK when the document is complete (the driver's end_doc has
 * run), or an error. One line costs a few thousand cycles; callers use
 * small counts on the event loop and large ones in batch mode. */
int pr_job_step(PrJob *j, u16 max_lines);
/* Pages finished so far (during the first pass of a two-pass job this
 * counts that pass; pr_job_pass() tells which pass is running: 1 or 2). */
u16 pr_job_pages(const PrJob *j);
int pr_job_pass(const PrJob *j);
/* Frees the job (also after an error or to cancel). */
void pr_job_end(PrJob *j);

/* Convenience for batch mode: runs a whole job. */
int pr_print(const PrSource *src, const PrPage *page, const PrDriver *drv,
             IoWr *w, void *user, int flags, u16 *pages);

/* ---- for modules that lay out pages themselves (Show) ----
 * They call the functions of a driver in the order in which a job does: once
 * begin_doc, for each page begin_page, text, rule and area, end_page, and end_doc.
 * The PrOut is theirs, with state NULL at first; pr_drv_text wants what is on
 * a page from the top to the bottom. */
/* Prints the header (foot 0) or the footer of page number no; pages is the
 * number of all, 0 if it is not known. */
int pr_draw_parts(PrOut *o, int foot, u16 no, u16 pages);
/* Frees what the driver keeps, also after an error. */
void pr_out_free(PrOut *o);

/* ---- page map for editors (WR-6, PR-7) ----
 * Runs the layout without output and reports where each printed line
 * starts, so that an editor can show the true line and page breaks.
 * The callback gets, for every line: the page number, the index of the
 * paragraph in the source (from 0), and the byte offset of the line's first
 * character within the paragraph's text (the concatenation of its runs).
 * Return non-zero from the callback to stop. */
typedef int (*PrLineFn)(void *ctx, u16 page, u32 para, u32 offset);
int pr_map_begin(PrJob **out, const PrSource *src, const PrPage *page,
                 PrLineFn fn, void *ctx);
/* Then drive it with pr_job_step and finish with pr_job_end. */

#endif
