/* ca_hist.h -- the past of a workbook (cahist.c), without a screen: who
 * changed a cell, what differs between two versions, and going back to one. */
#ifndef CA_HIST_H
#define CA_HIST_H

#include "ca_int.h"

#define CA_PAST_MAX 200         /* changes kept, the last ones */
#define CA_AUTHORS 32

typedef struct CaChange {
    u32 time;
    u8 author;                  /* CaPast.author, if below CA_AUTHORS */
    u8 undo;                    /* it was undone, not typed */
    char *text;                 /* before, NUL, after */
} CaChange;

typedef struct CaPast {
    u16 n;
    u8 more;                    /* there were older ones */
    u8 damaged;                 /* the journal is: what was before is lost */
    CaChange change[CA_PAST_MAX];       /* the oldest first */
    char *author[CA_AUTHORS];
} CaPast;

/* What the journal has about a cell, wherever it was before rows and columns
 * were put in and taken out, or sorted. Calls ca_say. GE_CANCEL, GE_NOMEM;
 * GE_NOTFOUND: there is no journal. */
int ca_past_open(CaPast **out, Doc *d, const FmCell *at);
void ca_past_free(CaPast *p);

/* The cells that are not the same in two versions of a workbook, sheet by
 * sheet; a sheet is known by its number. */
#define CA_DIFFS 500
typedef struct CaDiff {
    u16 n;
    u8 more;                    /* and others */
    FmCell at[CA_DIFFS];
} CaDiff;
int ca_diff(CaBook *a, CaBook *b, CaDiff *d);

/* A DocMorph: makes the workbook `live` like `old`. */
int ca_morph(Doc *live, Doc *old);

#endif
