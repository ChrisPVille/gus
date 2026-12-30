/* teemu.h -- the terminal that Term is to the other side: a VT102 with ANSI
 * colours, as a screen in memory. It knows nothing of windows or lines.
 *
 * Why it is not the VTerm of gusscr.h, which the tests of the screen engine use:
 * that one counts what a sender should not have sent and lacks what GUS never
 * sends (tabs, saving the cursor, answers); and it moves the whole screen for
 * each line feed, 46,000 cycles on the 68010, where here only numbers of rows
 * go round. t_term.c feeds both the same and compares. */
#ifndef TEEMU_H
#define TEEMU_H

#include "gus.h"
#include "gusscr.h"

#define TE_ROWS 60              /* most */
#define TE_COLS 132
#define TE_PARAMS 12

typedef struct TeEmu {
    /* Set by the owner after te_emu_init(); each may be NULL. */
    void *ctx;
    /* The top row is about to scroll off the screen. */
    void (*off)(void *ctx, const ScrCell *row, u16 cols);
    /* An answer for the other side. */
    void (*reply)(void *ctx, const u8 *s, u16 n);
    /* Text for the printer (ESC [ 5 i to ESC [ 4 i); n = 0: that was all. */
    void (*print)(void *ctx, const u8 *s, u16 n);

    u8 cols, rows;
    ScrCell *cells;             /* owned (mem_palloc) */
    u8 map[TE_ROWS];            /* where row y lies in cells */
    /* What changed since te_emu_clean(): columns lo[y] to hi[y]-1 of row y, none
     * if lo >= hi. Rows up_top to up_bot moved up by `up` before that. */
    u8 lo[TE_ROWS], hi[TE_ROWS];
    u8 up_top, up_bot;
    u16 up;
    u8 rang;                    /* the bell */

    u8 cx, cy, wrap_next;
    u8 top, bot;                /* margins */
    u8 mono, color;             /* rendition */
    u8 g[2], shifted;           /* 1: line drawing */
    u8 insert, autowrap, origin, newline;
    u8 cursor_on, app_keys;     /* DECTCEM, DECCKM */
    u8 inverse;                 /* DECSCNM */
    struct { u8 cx, cy, mono, color, g[2], shifted, origin, wrap_next; } save;
    u8 tabs[(TE_COLS + 7) / 8];
    u8 state, nparam, priv, mid;
    u16 param[TE_PARAMS];
    u8 last;                    /* the last character, for REP */
    u8 printing, pmatch;        /* letters of ESC [ 4 i seen */
} TeEmu;

/* GE_RANGE, GE_NOMEM. */
int te_emu_init(TeEmu *e, int cols, int rows);
void te_emu_free(TeEmu *e);
/* As after switching it on; the size stays. */
void te_emu_reset(TeEmu *e);
/* Another size: the text stays as far as it fits, the end of it rather than
 * the beginning. */
int te_emu_size(TeEmu *e, int cols, int rows);
void te_emu_feed(TeEmu *e, const u8 *s, u16 n);
const ScrCell *te_emu_row(const TeEmu *e, int y);
/* The owner has shown all changes. */
void te_emu_clean(TeEmu *e);
/* What a key (SK_* or a character) sends, into out (8 bytes). Returns the
 * number of bytes, 0 for a key that a VT102 does not have. bksp: what the
 * backspace key sends, 8 or 127. */
int te_emu_key(const TeEmu *e, u16 key, u8 bksp, u8 *out);

#endif
