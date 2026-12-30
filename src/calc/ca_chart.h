/* ca_chart.h -- charts of a workbook (cachart.c), without a screen: for the
 * windows of Calc, for printing, and for the slides of Show. */
#ifndef CA_CHART_H
#define CA_CHART_H

#include "ca_int.h"
#include "guschart.h"

#define CA_CH_KEPT 48

typedef struct CaChart {        /* 900 bytes: not on the stack */
    ChDesc d;
    CaBook *b;
    FmRange r;                  /* on the sheet that has the chart */
    u8 by_rows;                 /* a series is a row */
    u8 names;                   /* the first cell of a series is its name */
    u8 labels;                  /* the first series has the categories */
    u8 front;                   /* it is no series: labels, or x */
    ChData data;                /* ctx is this struct */
    /* Values of a small chart, as read since ca_chart_data(): the scale asks
     * for them, and then the picture. */
    u8 has[CA_CH_KEPT];         /* 1 + what value() returned; 0: not read */
    FmNum kept[CA_CH_KEPT];
    u16 last_n, last_row;       /* where row n of those that show was */
} CaChart;

#define CA_CHART_KEY 12
void ca_chart_key(char *key, u16 no);   /* "chart7" */
/* The number of the next chart of a sheet after `after`; 0: no more. */
u16 ca_chart_next(const CaBook *b, u8 sheet, u16 after);
/* Reads a chart. GE_NOTFOUND, GE_FORMAT, GE_NOMEM. The struct must stay
 * where it is while c->data is used. */
int ca_chart_read(CaChart *c, CaBook *b, u8 sheet, u16 no);
int ca_chart_parse(CaChart *c, CaBook *b, u8 sheet, const char *text);
/* Its line for the file; words of `old` (or NULL) that this version does not
 * know are kept. GE_TOOBIG. */
int ca_chart_text(const CaChart *c, const char *old, char *buf, u16 size);
/* Counts series and points; again after a change of the cells. */
void ca_chart_data(CaChart *c);
/* 1 if it shows a cell of r. */
int ca_chart_uses(const CaChart *c, const FmRange *r);
/* A new chart for a range: what is a name, what a label? */
void ca_chart_guess(CaChart *c, CaBook *b, const FmRange *r);
/* Within a change: ranges move along; charts without cells go. */
void ca_charts_adjust(CaEdit *e, const FmAdjust *a);

#endif
