/* ch_int.h -- private to the chart library.
 *
 *   chdesc.c   the text of a description     chaxis.c   scales and ticks
 *   chdraw.c   steps, and what cells and print have in common
 *   chcells.c  character cells               chprint.c  vector drawing
 */
#ifndef CH_INT_H
#define CH_INT_H

#include "guschart.h"

/* Phases of a drawing. */
enum { CP_SCAN, CP_SHARES, CP_LAYOUT, CP_LONGEST, CP_LABELS, CP_PLOT,
       CP_LEGEND, CP_DONE };

/* The largest whole number not above n + 2^-20. *v is undefined if the
 * result is not 0: it does not fit. */
int ch_floor(const FmNum *n, i32 *v);
/* n rounded, halves (nearly) up. */
int ch_round(const FmNum *n, i32 *v);

/* Direction of (x, y), y downwards, in 1/65536 of a circle, clockwise from
 * the top; and back: 16384 times sine and cosine. */
u16 ch_angle(i16 x, i16 y);
i16 ch_sin(u16 angle);

/* What a phase does for one value or line. Returns 1 when the phase is
 * over, 0 if not, or an error. */
int ch_cells_phase(ChDraw *w);
int ch_print_phase(ChDraw *w);

/* i * size / n, less than 65536; n > 0. */
u16 ch_share(u32 i, u16 size, u16 n);
/* The middle of category i on the axis, w->pw units long. */
int ch_middle(const ChDraw *w, u16 i);
/* The next point. Returns 1 behind the last one. */
int ch_next_point(ChDraw *w);
void ch_series_name(const ChDraw *w, int s, char *buf, u16 size);
void ch_wedge_name(const ChDraw *w, int k, char *buf, u16 size);

#endif
