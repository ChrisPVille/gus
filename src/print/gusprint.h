/* gusprint.h -- ICD-9, the print core: page layout with font metrics and
 * drivers for PostScript, PDF, PCL, plain printer text, dot-matrix printers
 * and a character-cell preview (PR-1 .. PR-20).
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
 * are ASCII with 39 = straight quote (quotesingle) and 96 = grave, 160..255
 * Latin-1, and 128..159 the quotes, dashes, letters, bullet and euro of Windows
 * code page 1252 (five codes without a character print as '?'). Control
 * characters have the width of a space. Symbol has 32..126 only. */
u16 pr_char_width(int font, u8 ch);
/* Width of n characters at a size, in millipoints, without kerning. */
PrLen pr_text_width(int font, PrLen size, const u8 *s, u16 n);
/* Ascender and descender of the family in 1/1000 of the size (positive). */
u16 pr_font_ascent(int font);
u16 pr_font_descent(int font);

/* ---- page setup (PR-2, WR-5) ---- */
#define PR_TYPE_KERN 0x01       /* kerning pairs of Times and Helvetica
                                 * (PR-16) */
#define PR_TYPE_HYPHEN 0x02     /* English hyphenation (PR-15), see hyphen in
                                 * PrPara */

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
    u8 type;                    /* PR_TYPE_*. Part of the page, so that the
                                 * page map and the preview break lines as the
                                 * printed pages do */
    u8 cpi;                     /* fixed-pitch drivers: characters per inch,
                                 * 10 12 15 17, 0 = 10 */
    u8 lpi;                     /* and lines per inch, 6 or 8, 0 = 6 */
} PrPage;

/* Fills *p with defaults: A4 (or "letter", "legal", "a5") portrait, 25 mm
 * margins, no header, centred page number footer in Times 10. Returns
 * GE_NOTFOUND for an unknown paper name (A4 is used). */
int pr_page_default(PrPage *p, const char *paper);
/* Parses a "%page" property value such as
 *   "a4 margins=25mm" "letter landscape top=1in bottom=20mm left=30mm"
 * over the defaults. Units: mm, in, pt. "kern" and "hyphen" set the type
 * flags, "cpi=12" and "lpi=8" the grid of fixed-pitch drivers. Unknown words
 * are ignored and counted in the result (>= 0), so newer files still print. */
int pr_page_parse(PrPage *p, const char *spec);
/* The inverse: writes a canonical spec into buf. */
void pr_page_format(const PrPage *p, char *buf, u16 size);
/* The grid of fixed-pitch drivers on this page. A drawing for one of them
 * places its text in these cells. */
PrLen pr_cell_w(const PrPage *p);
PrLen pr_cell_h(const PrPage *p);
/* As pr_text_width, with the kerning that the drivers apply on this page. */
PrLen pr_page_text_width(const PrPage *p, int font, PrLen size, const u8 *s,
                         u16 n);

/* The face that a run with these PR_R_* flags has in a paragraph of this font:
 * for a source that measures its text. */
int pr_run_font(int font, u16 flags);

/* ---- layout input ---- */
#define PR_ALIGN_LEFT 0
#define PR_ALIGN_CENTER 1
#define PR_ALIGN_RIGHT 2
#define PR_ALIGN_JUSTIFY 3

#define PR_PARA_TEXT 0
#define PR_PARA_ROW 1           /* table row: cells separated by '\t' */
#define PR_PARA_BREAK 2         /* explicit page break, no text */
#define PR_PARA_DRAW 3          /* a drawing on one page: see draw */
#define PR_PARA_SECTION 4       /* a new section begins: see section */
#define PR_PARA_COLUMN 5        /* explicit column break, no text; where there
                                 * is one column, a page break */
#define PR_PARA_EPS 6           /* a PostScript picture: see eps */

#define PR_MAX_COLS 12          /* of a table */

#define PR_BREAK_PAGE 1         /* PrPara.break_before */
#define PR_BREAK_COLUMN 2

/* PrPara.widow_ctl: the least on either side of a page or column break is
 * two lines (ALL), or only at the top or only at the foot. */
#define PR_WIDOW_ALL 1
#define PR_WIDOW_TOP 2          /* never the last line alone at a top */
#define PR_WIDOW_FOOT 4         /* never the first line alone at a foot */

#define PR_HYPHEN_AUTO 0        /* PrPara.hyphen: justified paragraphs only */
#define PR_HYPHEN_ON 1
#define PR_HYPHEN_OFF 2

struct PrOut;

/* ---- sections (PR-13) ----
 * A paragraph of kind PR_PARA_SECTION ends the section before it and starts
 * another one. Before the first one the document has the page setup of the
 * job and one column, so documents without sections need none; one that is the
 * first paragraph of all just takes the place of the job's page.
 *
 * Footnotes are set at the foot of the column that calls them, in its width.
 * Tables, drawings and pictures take the width of a column; header rows are
 * repeated at the top of a column as at the top of a page. */
#define PR_SEC_PAGE 0           /* begins on a new page */
#define PR_SEC_HERE 1           /* goes on below, on the same page. Header,
                                 * footer, top and bottom of its page hold from
                                 * the next page on; margins at the sides and
                                 * columns at once. If the paper differs it
                                 * begins on a new page all the same */
#define PR_SEC_ODD 2            /* on a page with an odd number, after an */
#define PR_SEC_EVEN 3           /* empty page where needed */

#define PR_SEC_COLS 6           /* most columns of a section */

typedef struct PrSection {
    const PrPage *page;         /* its own page setup; NULL: that of the
                                 * section before. An empty title or date is
                                 * filled with the job's; copies are the
                                 * job's */
    u8 start;                   /* PR_SEC_* */
    u8 restart;                 /* page numbers begin again with first_page of
                                 * the page setup */
    u8 cols;                    /* 0 and 1: one column. Fewer are set if they
                                 * would be narrower than 36 points */
    u8 balance;                 /* the columns of its last page end at the same
                                 * height, as nearly as the lines allow */
    PrLen gutter;               /* between columns, 0: 18 points */
    PrLen line;                 /* thickness of a line between them, 0: none */
} PrSection;

typedef struct PrPara {
    u8 kind;                    /* PR_PARA_* */
    u8 font;                    /* family + style of plain text in it */
    u8 align;
    u8 keep_next;               /* stay on the page of the next paragraph */
    u8 break_before;            /* start a new page (PR_BREAK_PAGE) or a new
                                 * column (PR_BREAK_COLUMN) */
    u8 widow_ctl;               /* PR_WIDOW_*: no line alone on a page */
    u8 header_row;              /* PR_PARA_ROW: repeat at each page top */
    u8 ncols;                   /* PR_PARA_ROW: number of columns */
    PrLen size;                 /* font size */
    PrLen leading;              /* baseline to baseline */
    PrLen space_before, space_after;
    PrLen indent_left, indent_right;
    PrLen indent_first;         /* added to indent_left on the first line;
                                 * negative for a hanging indent */
    PrLen col_width[PR_MAX_COLS];   /* PR_PARA_ROW: 0 = share what is left,
                                     * equally or by col_part. Widths from the
                                     * contents: pr_table_widths() */
    u8 rules;                   /* PR_PARA_ROW: bit 0 rule above, 1 below,
                                 * 2 between columns and at the sides, 3 at
                                 * the two sides only */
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

    /* What follows is 0 in a paragraph that has nothing of it. */
    u8 keep_lines;              /* all lines on one page and column, if they
                                 * fit on one */
    u8 hyphen;                  /* PR_HYPHEN_*, where the page has
                                 * PR_TYPE_HYPHEN */
    u8 row_split;               /* PR_PARA_ROW: a page break may come between
                                 * its lines; not for header rows */
    u8 outline;                 /* a heading of level 1 to 9: an entry of the
                                 * PDF outline with the paragraph's text */
    u16 dest;                   /* the paragraph is the destination of this
                                 * number (1 .. PR_DEST_MAX, 0: none), which
                                 * links and page references name */
    u8 cell_align[PR_MAX_COLS]; /* PR_PARA_ROW: 0 as align, or
                                 * 1 + PR_ALIGN_* for this column */
    u8 col_part[PR_MAX_COLS];   /* PR_PARA_ROW: share of a column without a
                                 * width in what is left; 0 counts as 1 */
    PrLen rule_w;               /* PR_PARA_ROW: thickness of the rules, 0:
                                 * half a point */
    const PrSection *section;   /* PR_PARA_SECTION; it and its page are copied
                                 * before the next call of the source */
    /* PR_PARA_EPS: path of the file, copied likewise. Size: width and height;
     * one of them 0: in proportion; both: its own size. It is made smaller if
     * the column or the page is, and placed by align. A caption is a paragraph
     * of its own (keep_next here keeps it with the picture). See PR-17 below
     * for what the drivers do. */
    const char *eps;
    PrLen width;
} PrPara;

#define PR_DEST_MAX 8000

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
                                 * "date", "title"; "page:N" the number of the
                                 * page with destination N ("?" if there is
                                 * none; needs PR_JOB_TWO_PASS); others print
                                 * as text */
#define PR_R_BAR 0x200          /* lines with some of the run get a change bar
                                 * in the left margin */

typedef struct PrRun {
    const u8 *text;             /* valid until the next call to the source */
    u16 len;
    u16 flags;
    u16 link;                   /* the run leads to the destination of this
                                 * number, 0: none. Set to 0 before the source
                                 * is called */
} PrRun;

/* The document as the print core pulls it. All functions return GE_OK,
 * GE_EOF at the end (of the document for next_para, of the paragraph for
 * next_run), or an error that aborts the job. next_para may also return
 * GE_BUSY: it has work to do that is too long for one slice (measuring a
 * table, say) and is called again in the next step. The PrPara it gets is
 * filled with 0. */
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
    const char *name;           /* "ps", "pdf", "pcl", "text", "fx", "lq",
                                 * "cells" */
    u8 fixed_pitch;             /* 1: the layout uses Courier on a grid, 10
                                 * cpi by 6 lpi unless the page says otherwise,
                                 * for everything. 2: the same, but text of 14
                                 * points or more is set in double width */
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
/* Dot-matrix printers with their own fonts (PR-20), on the grid of cpi and lpi:
 * bold, italic, underline and double width by the printer's commands. */
extern const PrDriver pr_drv_fx;        /* Epson FX, ESC/P with 9 pins: 10, 12
                                         * and 17 cpi, rules of - and | */
extern const PrDriver pr_drv_lq;        /* Epson LQ, ESC/P with 24 pins: also
                                         * 15 cpi, rules of line characters */
extern const PrDriver pr_drv_cells;     /* preview (PR-7), see below */

/* The driver with this name, NULL if there is none (or it is "cells"): for the
 * setting print.driver. */
const PrDriver *pr_driver(const char *name);

/* 0: PDF pages are not compressed (PR-18). 1 at first; the session sets it
 * from its setting print.compress. */
extern u8 pr_compress;

/* The character set of the plain text driver, and of dot-matrix and PCL
 * printers that are set to one: from the setting print.charset. PostScript and
 * PDF need none. What a set lacks is printed as a letter without its accent, a
 * sign that looks alike, or '?'.
 *         text                     fx, lq                       pcl
 * auto    UTF-8; on DOS the        fx: ASCII and the national   Windows Latin 1
 *         active code page         sets, lq: code page 437
 * others  that set                 437 and 850 select that      Latin 1, 437 and
 *                                  table, others are as auto    850 as auto */
#define PR_CS_AUTO 0
#define PR_CS_ASCII 1
#define PR_CS_LATIN1 2
#define PR_CS_437 3
#define PR_CS_850 4
#define PR_CS_UTF8 5
extern u8 pr_charset;
/* By name: auto, ascii, latin1, cp437, cp850, utf8. GE_NOTFOUND for others:
 * then it is auto. */
int pr_charset_set(const char *name);

struct PrDriverX;

struct PrOut {
    const PrDriver *drv;
    const PrPage *page;
    IoWr *w;                    /* output stream (NULL for pr_drv_cells) */
    void *state;                /* driver's own state, from mem_palloc */
    void *user;                 /* pr_drv_cells: a PrCells */
    const struct PrDriverX *x;  /* set by begin_doc of the driver */
    u8 sliced;                  /* the caller calls end_page and end_doc again
                                 * while they return GE_BUSY; 0: they do all at
                                 * once */
    u8 eps;                     /* pr_drv_ps: an EPS file, the one page being a
                                 * picture with the size of the paper */
    u8 plain;                   /* PR_JOB_PLAIN */
    /* Width of n characters where the driver has letters of its own, set by its
     * begin_doc; NULL: pr_text_width(). */
    PrLen (*width)(const struct PrOut *o, int font, PrLen size, u16 n);
};

/* Target of the preview driver: one page as character cells. The driver
 * scales the page to cols x rows cells and draws the text of page number
 * want_page into it (rules become '-' and '|'); other pages are only
 * counted. attr[] gets PR_R_BOLD/ITALIC/UNDER/STRIKE per cell when
 * not NULL. The width of the page may be less than cols: what does not fit into
 * a line of it then goes on to the right. */
typedef struct PrCells {
    u16 want_page;
    u8 cols, rows;
    u8 *ch;                     /* cols * rows, row-major */
    u8 *attr;
    u8 page;                    /* cells of the page's width, 0: cols */
} PrCells;

/* Target of pr_bits_begin(): some rows of a picture in black and white (pr_bits.c). It
 * draws what lies in the band and leaves out the rest, so that a picture is made
 * band by band by drawing it again. Greys become patterns, one for each grey of a
 * chart; letters are of 5 x 7 dots, ASCII only. */
typedef struct PrBits {
    u16 width, height;          /* of the picture, in dots: at most 2048 */
    u16 y0, rows;               /* the band */
    u16 stride;                 /* bytes in a row */
    u16 dot;                    /* size of a dot in millipoints: 1000 or 500 */
    u8 *bits;                   /* rows * stride; the highest bit is the left
                                 * one, 1 is black. The caller clears it */
} PrBits;
/* Sets driver, user and width. Of the driver only text, rule and area are there. */
void pr_bits_begin(PrOut *o, PrBits *b);

/* ---- a drawing as a picture (pr_pic.c) ----
 * The same calls of a driver as for a page, into a file of one picture. */
typedef struct PrDrawing {
    const char *type;           /* pdf, eps, bmp, pbm; not on DOS: pcx, xbm */
    int size;                   /* of a bitmap: 0 .. PR_PIC_SIZES - 1 */
    const char *title;          /* in a PDF and an EPS file */
    /* Called once, or for each band of a bitmap. */
    int (*draw)(void *ctx, PrOut *o, PrLen x, PrLen y, PrLen w, PrLen h);
    void *ctx;
    int (*progress)(u16 permille);      /* not GE_OK: stop; or NULL */
} PrDrawing;

#define PR_PIC_SIZES 3          /* 320 x 240, 640 x 480, 1024 x 768 */
/* GE_UNSUPPORTED for a type that is not known, or PDF without MORE.OVL. */
int pr_pic_write(const PrDrawing *p, IoWr *w);
/* The same to a file, which is removed if that fails. */
int pr_pic_save(const PrDrawing *p, const char *path);

/* ---- jobs ---- */
typedef struct PrJob PrJob;

#define PR_JOB_TWO_PASS 0x01    /* resolve "&P" / "pages" (PR-11): lay out
                                 * once to count, then again to print */
#define PR_JOB_PLAIN 0x02       /* pr_drv_text: bold and underlined text once,
                                 * not printed over: a file that is read */

/* Starts a job. src, page, drv and w must stay valid until pr_job_end. */
int pr_job_begin(PrJob **out, const PrSource *src, const PrPage *page,
                 const PrDriver *drv, IoWr *w, void *user, int flags);
/* Lays out and outputs up to max_lines lines. Returns GE_BUSY while there
 * is more, GE_OK when the document is complete (the driver's end_doc has
 * run), or an error. max_lines 1 is for the event loop: a step then does the
 * least there is, a part of a line where it has many words. Larger counts save
 * calls in batch mode. */
int pr_job_step(PrJob *j, u16 max_lines);
/* Pages finished so far (during the first pass of a two-pass job this
 * counts that pass; pr_job_pass() tells which pass is running: 1 or 2). */
u16 pr_job_pages(const PrJob *j);
int pr_job_pass(const PrJob *j);
/* The column being filled, from 0: for a PrLineFn. */
int pr_job_column(const PrJob *j);
/* Frees the job (also after an error or to cancel). */
void pr_job_end(PrJob *j);

/* Convenience for batch mode: runs a whole job. */
int pr_print(const PrSource *src, const PrPage *page, const PrDriver *drv,
             IoWr *w, void *user, int flags, u16 *pages);

/* ---- for modules that lay out pages themselves (Show) ----
 * They call the functions of a driver in the order in which a job does: once
 * begin_doc, for each page begin_page, text, rule and area, end_page, and end_doc.
 * The PrOut is theirs, all 0 at first. What is on a page may come in any
 * order. */
/* Prints the header (foot 0) or the footer of page number no; pages is the
 * number of all, 0 if it is not known. */
int pr_draw_parts(PrOut *o, int foot, u16 no, u16 pages);
/* Frees what the driver keeps, also after an error. */
void pr_out_free(PrOut *o);

/* Destinations, links and outline entries (PR-19) on the page that is open.
 * Drivers other than PDF, and pages that are not printed, ignore them. The
 * destination of a link may come later, or never: then the link does nothing.
 * Text is cut to 100 bytes; levels are 1 to 9, and one that skips a level
 * counts as the next one down. */
int pr_mark_dest(PrOut *o, u16 dest, PrLen x, PrLen y);
int pr_mark_link(PrOut *o, u16 dest, PrLen x0, PrLen y0, PrLen x1, PrLen y1);
int pr_mark_head(PrOut *o, int level, PrLen y, const u8 *text, u16 n);

/* ---- pictures (PR-17) ----
 * PostScript output takes in the file, moved, scaled and clipped to its
 * bounding box. Every other driver draws a frame with the name of the file in
 * it, and so does this one if the file cannot be read or is no EPS file (at
 * least "%!" and a %%BoundingBox in its head or at its end; the DOS form with
 * a preview is known). */
typedef struct PrEps {
    PrLen x0, y0, x1, y1;       /* its bounding box, y upwards */
} PrEps;
int pr_eps_info(const char *path, PrEps *e);
/* Draws a picture into the rectangle, all at once: for modules that lay out
 * their pages themselves, and for draw functions. A job copies the file of a
 * PR_PARA_EPS in small steps. */
int pr_put_eps(PrOut *o, const char *path, PrLen x, PrLen y, PrLen w,
               PrLen h);

/* ---- table columns from the contents (PR-13) ----
 * A source goes over the cells of a table once, in slices if it is long (see
 * GE_BUSY), and gives the widths with every row in col_width. */
typedef struct PrTable {
    u8 ncols, col;
    PrLen least[PR_MAX_COLS];   /* longest word */
    PrLen want[PR_MAX_COLS];    /* longest cell */
    PrLen line, word;           /* of the cell at hand */
} PrTable;
void pr_table_begin(PrTable *t, int ncols);
/* The next texts are in this column, in a new cell. */
void pr_table_cell(PrTable *t, int col);
void pr_table_text(PrTable *t, int font, PrLen size, const u8 *s, u16 n);
/* Columns as wide as their longest cell, but at most `most` (0: any). Where
 * they do not fit into avail, each gets what its longest word needs and a part
 * of the rest in proportion to what it lacks. Room for the rules is added.
 * width has PR_MAX_COLS entries, like col_width. */
void pr_table_widths(PrTable *t, PrLen avail, PrLen most, PrLen *width);

/* ---- hyphenation (PR-15) ----
 * Liang's algorithm with the patterns of TeX for American English. The table
 * takes 19,105 bytes of gusmem on DOS while it is open, nothing elsewhere.
 * Opening is counted. */
int pr_hyph_open(void);
/* Not 0 if MORE.OVL is not installed (DOS, src/app/appparts.h): no word is
 * hyphenated, and pr_job_begin() with pr_drv_pdf gives GE_UNSUPPORTED. */
extern u8 pr_without_more;
void pr_hyph_close(void);
/* Places where a word of n letters (A-Z, a-z only; a word with an accented
 * letter is not broken) may be broken: at[i] letters
 * stand before the hyphen. At least 2 stay before and 3 after it; words of
 * fewer than 5 letters or more than PR_HYPH_WORD have none. at has room for
 * PR_HYPH_WORD entries. Returns their number; 0 also if it is not open. */
#define PR_HYPH_WORD 40
int pr_hyph_word(const u8 *word, u16 n, u8 *at);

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
