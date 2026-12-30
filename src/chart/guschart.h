/* guschart.h -- charts: bars, lines, scatter and pie, drawn as character
 * cells or with the vector drawing of a print driver (CA-13, PR-10).
 *
 * The library knows neither Calc nor Show. A chart is a DESCRIPTION (ChDesc:
 * kind, titles, scale, formats) and DATA, which it asks for one value at a
 * time (ChData), so nothing of a long series is copied.
 *
 * Drawing runs in steps, for the event loop. All arithmetic is that of the
 * formula core and integers. Places are rounded to cells or to 1/10 pt with
 * a small bias, so that values which differ in their last digits,
 * as those of a formula may with and without an arithmetic unit, give the
 * same picture. */
#ifndef GUSCHART_H
#define GUSCHART_H

#include "gus.h"
#include "gusform.h"
#include "gusprint.h"

#define CH_SERIES 6             /* series drawn; others are left out */
#define CH_WEDGES 12            /* of a pie; the last one is the rest */
#define CH_TEXT 200             /* bytes for one value in a description */
#define CH_LINE 640             /* bytes that hold the text of any ChDesc */

enum { CH_BAR, CH_LINES, CH_SCATTER, CH_PIE, CH_KINDS };

/* ---- description ---- */
#define CH_F_LEGEND 1
#define CH_F_MIN 2              /* min, max and step are given: the others */
#define CH_F_MAX 4              /* are chosen by the data */
#define CH_F_STEP 8

typedef struct ChDesc {
    u8 kind;                    /* CH_BAR ... */
    u8 flags;
    char title[64];
    char xtitle[40], ytitle[40];
    char fmt[FM_FMT_MAX];       /* of the numbers at the axis; "": digits as
                                 * the step needs them */
    char xfmt[FM_FMT_MAX];      /* the same for x of a scatter chart */
    FmNum min, max, step;       /* of the value axis */
} ChDesc;

void ch_desc_init(ChDesc *d);   /* bars with a legend */

/* The text of a description is a line of words key=value; a value with
 * blanks is in double quotes, and "" inside them is one of them:
 *   kind=bar|line|scatter|pie  title=  xtitle=  ytitle=  legend=yes|no
 *   min=  max=  step=  format=  xformat=
 * An owner has keys of its own in the same line (range=, file=).
 *
 * Reads the next word at *s and moves *s behind it. Returns 1, 0 at the end
 * of the line, or GE_FORMAT; GE_TOOBIG for what does not fit. */
int ch_next(const char **s, char *key, u16 ksize, char *val, u16 vsize);
/* Takes one word. Returns 1 if the key belongs to ChDesc, 0 if not, or
 * GE_RANGE for a value that is not possible (d is as it was). */
int ch_desc_set(ChDesc *d, const char *key, const char *val);
/* Appends " key=value" to buf, quoted if need be. GE_TOOBIG if it does not
 * fit. For the first word there is no blank. */
int ch_put(char *buf, u16 size, const char *key, const char *val);
/* Appends all that differs from ch_desc_init(), and the kind. */
int ch_desc_put(const ChDesc *d, char *buf, u16 size);

/* ---- data ---- */
#define CH_X 0xFF               /* the "series" with x of a scatter chart */

typedef struct ChData {
    void *ctx;
    u16 points;
    u8 series;                  /* without CH_X; a pie shows the first */
    /* Value i of series s: returns 1, 0 if there is none (a gap), or an
     * error, which ends the drawing. */
    int (*value)(void *ctx, u8 s, u16 i, FmNum *v);
    /* The name of category i, and of series s ("" is a number then). */
    void (*label)(void *ctx, u16 i, char *buf, u16 size);
    void (*name)(void *ctx, u8 s, char *buf, u16 size);
} ChData;

/* ---- axis ---- */
typedef struct ChAxis {
    FmNum min, max, step, per;  /* per: units of `size` for 1 */
    i32 first;                  /* the ticks: first * step ... */
    i16 count;
    i16 places;                 /* decimal places of the step; -1: unknown */
    i32 size;
} ChAxis;

/* Chooses an axis for values lo..hi with at most `most` steps, `size` units
 * long. d has the scale the user gave (NULL: none). zero: CH_ZERO_IN makes 0
 * a part of it, CH_ZERO_NEAR only if the values are not far from it. Returns
 * GE_RANGE for numbers it cannot do (their distance is no number). */
#define CH_ZERO_NEAR 0
#define CH_ZERO_IN 1
int ch_axis(ChAxis *a, const FmNum *lo, const FmNum *hi, const ChDesc *d,
            int zero, int most, i32 size);
/* Place of a value, 0..size; what lies outside is moved to the end. */
i32 ch_axis_at(const ChAxis *a, const FmNum *v);
/* Whether it is inside. */
int ch_axis_in(const ChAxis *a, const FmNum *v);
/* Place and text of tick n (0..count-1). Returns the length. */
u16 ch_tick(const ChAxis *a, int n, const char *fmt, i32 *at, char *buf,
            u16 size);

/* ---- drawing ---- */
/* Looks of cells. */
#define CH_L_TEXT 0
#define CH_L_TITLE 1
#define CH_L_AXIS 2
#define CH_L_SERIES 8           /* + number of the series or wedge (0..11) */
#define CH_L_MASK 0x1F
#define CH_L_MARK 0x40          /* a point of a line */

typedef struct ChCanvas {
    int cols, rows;             /* at most 255 */
    u8 *ch, *look;              /* cols * rows; characters: ASCII and SG_* */
} ChCanvas;

/* Private; the caller only has the room for it (900 bytes, not on the stack).
 * Every step needs the description, the data and the target. */
typedef struct ChDraw {
    const ChDesc *d;
    const ChData *data;
    ChCanvas c;
    PrOut *o;                   /* NULL: cells */
    PrLen left, top, width, height;     /* of the chart; print: in 1/10 pt */
    ChAxis y, x;
    FmNum lo, hi, xlo, xhi, sum;
    u8 phase, s, any, nwedge;
    u16 i, every, longest;
    u8 series;
    int px, py, pw, ph;         /* the plot; its last row or lowest line */
    int zero;                   /* place of the axis line above it */
    int lastx, lasty, lastr;    /* point before; lastx < 0: none */
    int font, line;             /* print: size and distance of lines */
    int legend, lcols;
    u16 wedge[CH_WEDGES];       /* their points, 0xFFFF: the rest */
    u16 edge[CH_WEDGES];        /* where they end, in 1/65536 of the circle */
    u8 pct[CH_WEDGES];
    PrLen xy[2 * 68];           /* corners of a wedge */
} ChDraw;

/* Begins a chart on a canvas, which is cleared, or in a rectangle of a page.
 * Not for a fixed-pitch driver: ch_print. */
void ch_cells_begin(ChDraw *w, const ChDesc *d, const ChData *data,
                    const ChCanvas *c);
void ch_print_begin(ChDraw *w, const ChDesc *d, const ChData *data, PrOut *o,
                    PrLen x, PrLen y, PrLen width, PrLen height);
/* Looks at about `work` values, or draws a third as many; 12 stay below
 * 160,000 cycles on the CMMC-68 if the values are at hand. Returns 1 while
 * there is more, 0 at the end, or an error: GE_TOOBIG if there is no room for
 * a chart, GE_RANGE for numbers without an axis, GE_NOTFOUND if there is
 * nothing to show, or what value() said. The canvas has the title then. */
int ch_step(ChDraw *w, u16 work);

/* A whole chart on a page, by any driver: a fixed-pitch one gets lines of
 * characters. */
int ch_print(const ChDesc *d, const ChData *data, PrOut *o, PrLen x, PrLen y,
             PrLen width, PrLen height);

/* ---- without a picture ---- */
/* The chart as text for linear mode, chsay.c: "Bar chart: Sales", and lines
 * "Jan: North 12, South 8" for at most `most` points. words is the string
 * STR_LN_CHART: the kinds and what is said of points left out. size is at
 * least 400. Returns GE_OK, or what value() said. */
int ch_text(const ChDesc *d, const ChData *data, const char *words, u16 most,
            char *buf, u16 size);

#endif
