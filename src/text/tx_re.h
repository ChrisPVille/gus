/* tx_re.h -- regular expressions of the search (txregex.c, txfind.c). */
#ifndef TX_RE_H
#define TX_RE_H

#include "gustext.h"

#define TX_RE_CODE 5        /* where the code starts in TxFind.prog */

/* Translates a pattern into at most cap bytes of code: GE_OK, GE_FORMAT or
 * GE_TOOBIG. */
int tx_re_compile(u8 *code, u16 cap, const char *pattern, int nocase);
#define TX_RE_WORK sizeof ((TxRegex *)0)->work
/* Matches at pos, up to limit at the farthest; the first alternative that
 * succeeds wins and repetition is greedy. The work is bounded: a match that
 * takes more is not found. *steps receives the work done. work: TX_RE_WORK
 * bytes of any contents. */
int tx_re_match(const u8 *code, u16 flags, u32 pos, u32 limit, u32 *len,
                u16 *steps, u32 *work);
/* Marks in set[256] the bytes a match can start with. Returns 0 if there
 * can be matches that start with none (such as empty ones). */
int tx_re_first(const u8 *code, u16 flags, u8 *set);

/* The search's window: a piece of the text in a buffer. */
#define TX_WIN 1024U
#define TX_WIN_PAD 256U
#define TX_WIN_ALL (TX_WIN_PAD + TX_WIN + TX_WIN_PAD)
typedef struct TxWin {
    const TxStore *t;
    u32 base;               /* position of its first character */
    u16 n;                  /* number of characters */
    u8 *p;                  /* the characters: in buf */
    u8 *buf;                /* TX_WIN_ALL bytes: scanning passes the ends
                             * by up to the length of a string */
} TxWin;
extern TxWin tx_win;

/* Character at pos (< length of the text); moves the window if need be. */
#define TX_WIN_AT(pos) \
    ((pos) - tx_win.base < tx_win.n ? tx_win.p[(pos) - tx_win.base] : \
     tx_win_at(pos))
u8 tx_win_at(u32 pos);
/* Nonzero if that is a letter, a digit, '_' or above 127. */
int tx_win_word(u32 pos);
/* Position of the first paragraph mark in [pos, limit), or limit. */
u32 tx_win_line(u32 pos, u32 limit);

#endif
