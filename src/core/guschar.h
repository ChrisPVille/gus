/* guschar.h -- the characters of GUS (docs/phase2a/characters.md).
 *
 * In memory a character is one byte of code page 1252: ASCII, Latin-1 from 160
 * on, and 27 quotes, dashes, letters and signs between 128 and 159 (the codes
 * 0x81, 0x8D, 0x8F, 0x90 and 0x9D mean nothing). What is outside is UTF-8 in
 * files, and on a screen or a printer whatever set that one has. */
#ifndef GUSCHAR_H
#define GUSCHAR_H

#include "gus.h"

/* Sets; the first ones have the numbers of PR_CS_* (gusprint.h). */
#define CH_AUTO 0               /* not known yet */
#define CH_ASCII 1
#define CH_LATIN1 2
#define CH_437 3
#define CH_850 4
#define CH_UTF8 5
#define CH_858 6                /* 850 with the euro */
#define CH_DEC 7                /* DEC Multinational: VT220 */
#define CH_DEC7 8               /* the same over a line of 7 bits */
#define CH_WIN 0x40             /* Windows Latin 1 of PCL printers */

/* All of these are for characters from 128 on; those below are the same
 * everywhere. */

/* The Unicode number. A code without a meaning gives itself. */
u16 ch_unicode(u8 c);
/* The character for a Unicode number; 0 if GUS has none. */
u8 ch_from_unicode(u32 u);
/* The ASCII character that stands for it: a letter without its accent, 'E' for
 * the euro; '?' where a look-alike would say something else. */
u8 ch_like(u8 c);
/* Its code in a set, or 0 if that has none. For CH_UTF8 it is c itself, if c
 * means something. The no-break space is a space everywhere and the soft
 * hyphen '-', which are wanted on paper and on a screen. */
u8 ch_has(int set, u8 c);
/* The character that has the code k in a set; 0 if there is none. */
u8 ch_back(int set, u8 k);

/* Writes it at o as UTF-8, which takes 2 or 3 bytes; returns how many. */
int ch_put_utf8(u8 *o, u8 c);
/* Reads one from n bytes that begin with one above 127. Returns its length with
 * *u set, 0 if it is unfinished, -1 if this is no UTF-8. */
int ch_get_utf8(const u8 *s, int n, u32 *u);

/* The two signs that make it, for Compose and for names: e' for e acute. They
 * go to two[0] and two[1]. Returns 0 if it has none. */
int ch_pair(u8 c, char *two);
/* The character that two signs make, in either order; 0 if none. */
u8 ch_compose(u8 a, u8 b);

#endif
