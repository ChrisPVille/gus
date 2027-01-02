/* gusstyle.h -- style sheets (.gss, docs/formats/gss.md) and the bridge
 * from a text document to the print core. Shared by Write, Notes and Show.
 */
#ifndef GUSSTYLE_H
#define GUSSTYLE_H

#include "gus.h"
#include "gusio.h"
#include "gustext.h"
#include "gusprint.h"

/* How the editor shows a paragraph style (the `screen=` settings). */
#define GSS_S_BOLD 0x01
#define GSS_S_UNDER 0x02
#define GSS_S_DIM 0x04
#define GSS_S_UPPER 0x08        /* shown in capitals */
#define GSS_S_CENTER 0x10
#define GSS_S_NUMBER 0x20       /* prefix is the running number "1. " */
#define GSS_S_ALPHA 0x40        /* prefix is "a. " */
#define GSS_S_ROW 0x80          /* table row: cells in a grid */

typedef struct GssScreen {
    u8 flags;                   /* GSS_S_* */
    u8 indent;                  /* cells */
    char prefix[10];            /* drawn before the first line, in the
                                 * indent or before the text */
} GssScreen;

#define GSS_M_NONE 0
#define GSS_M_BULLET 1
#define GSS_M_DASH 2
#define GSS_M_NUMBER 3
#define GSS_M_ALPHA 4

/* How the print core sets it. */
typedef struct GssPrint {
    u8 font;                    /* PR_TIMES + PR_F_BOLD ... */
    u8 align;                   /* PR_ALIGN_* */
    u8 keep_next, break_before, widow_ctl;
    u8 marker;                  /* GSS_M_* */
    u8 row, header_row;         /* table row styles */
    PrLen size, leading, space_before, space_after;
    PrLen indent_left, indent_right, indent_first;
} GssPrint;

typedef struct GssSheet GssSheet;

/* A sheet holding the built-in defaults for the styles of doc (built-in
 * and document-defined names). */
int gss_new(GssSheet **out);
void gss_free(GssSheet *s);
/* Reads a .gss stream over the defaults. Unknown keys are ignored and
 * counted in *unknown (may be NULL). GE_VERSION, GE_FORMAT as for .gw. */
int gss_load(GssSheet *s, IoRd *r, u16 *unknown);
/* Other defaults for this sheet than those of gss.md, as a module needs that
 * has styles or sizes of its own (Show): `text` is a whole .gss file, at most
 * 32 KB, and is copied. The sheet then holds them, and gss_load and
 * gss_load_for read over them. */
int gss_set_defaults(GssSheet *s, const char *text);
/* The same for a text that only has styles which are not built in, as the lines
 * of a table of contents. It is read when somebody first asks for a style that
 * is not built in: most documents have none, and reading costs 70 ms on the
 * CMMC-68. */
int gss_set_more(GssSheet *s, const char *text);
/* Finds and loads the sheet a document names in its "style" property:
 * beside the document (doc_path may be NULL or ""), then
 * <config>/styles/, then <lib>/styles/. GE_NOTFOUND leaves the defaults
 * (that is not an error for callers: a missing sheet prints with
 * defaults). */
int gss_load_for(GssSheet *s, const TxDoc *doc, const char *doc_path);
/* Settings of a style by NAME (as tx_style_name gives it); styles the
 * sheet does not define get the "unknown" defaults of gss.md. The pointers
 * stay valid until the sheet is changed or freed. */
const GssScreen *gss_screen(const GssSheet *s, const char *style);
const GssPrint *gss_print(const GssSheet *s, const char *style);

/* The names of the styles that the sheet defines besides the built-in ones:
 * number i, from 0, or NULL after the last. */
const char *gss_style_name(const GssSheet *s, u16 i);

/* ---- printing a text document ---- */
/* A PrSource over a document and a sheet: paragraphs with resolved
 * settings, list numbering (ol styles count up while the run of list
 * paragraphs lasts; nested levels restart), alignment and break flags from
 * the paragraph attributes, runs with PR_R_* flags from the character
 * attributes (suggested deletions are left out, suggested insertions
 * printed underlined). The document must not change while a job uses the
 * source. */
typedef struct GssSource GssSource;
int gss_source_new(GssSource **out, const TxDoc *doc, const GssSheet *sheet,
                   PrSource *src);
/* Lets it deliver suggestions marked: deletions, too, struck through, and
 * PR_R_BAR on every run with a change, formats included if the document has
 * the records of these (see gustext.h). */
void gss_source_marked(GssSource *g);
/* Table columns as wide as their contents want, at most `most` (0: any), where
 * the text is avail wide: pr_table_widths(). Without it all columns are
 * equal. The source then goes over a table before its first row, in slices:
 * next_para returns GE_BUSY meanwhile, which a print job knows and other
 * callers must repeat. A fixed-pitch driver is best left without it. */
void gss_source_fit(GssSource *g, PrLen avail, PrLen most);

/* What a module knows of a paragraph and the sheet does not: sections, column
 * widths, destinations. p is complete; at is where the paragraph starts and
 * pattr its attributes. step is 0 at first. GSS_PARA_DONE: p, changed or not,
 * is printed with the runs of the paragraph. GSS_PARA_BEFORE: p is printed in
 * front of it, without runs (a PR_PARA_SECTION, say; memset it first), and the
 * function is called again for the same paragraph with step + 1. Below 0: an
 * error, which ends the job. The outline level of h1 to h4 is already set. */
#define GSS_PARA_DONE 0
#define GSS_PARA_BEFORE 1
#define GSS_PARA_SKIP 2         /* the paragraph is not printed at all */
typedef int (*GssParaFn)(void *ctx, u32 at, u16 pattr, int step, PrPara *p);
/* The same for a run, for links and field codes: r may get other flags, a link,
 * other text that stays valid until the next call; a run of length 0 is left
 * out. attr are its TXA_*. Returns 0, or how many of its characters this was
 * about: the rest makes another run. */
typedef u16 (*GssRunFn)(void *ctx, u32 at, u16 attr, PrRun *r);
/* Each may be NULL. */
void gss_source_hook(GssSource *g, GssParaFn para, GssRunFn run, void *ctx);
/* Lets it begin at the paragraph that starts at pos, as if that were the first
 * one; for a job that is made after this. Lists are counted from there. */
void gss_source_from(GssSource *g, u32 pos);
void gss_source_free(GssSource *g);
/* Sets header and footer in the family of the body text, `p`, as large as they
 * are, or as the styles "header" and "footer" of the sheet say. */
void gss_page_fonts(PrPage *page, const GssSheet *sheet);
/* Splits a header "left|centre|right" into its parts, without the blanks
 * around them. A further '|' belongs to the right part. */
void gss_head_parts(char part[3][48], const char *s);
/* Page setup from the document's properties ("page", "title", "header",
 * "footer": "left|centre|right" with the & fields of gusprint.h). date is
 * the text for &d. */
int gss_page_setup(const TxDoc *doc, PrPage *page, const char *date);

#endif
