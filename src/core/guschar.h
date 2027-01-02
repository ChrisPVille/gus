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

/* ---- characters that GUS has not ----
 * One stands in a text as its TAG, {u+0141}: its number in Unicode, 4 digits or
 * as many as it needs, the letters small. {u+007b} is a brace, for a text that
 * is to have such a tag as it is written. Everything else in braces, {U+0141}
 * too, is text. docs/characters.md has the rules. */
#define CH_TAG 11               /* "{u+10ffff}" with the NUL */
/* If a tag begins at s, which has n characters: its length, with the number in
 * *u; else 0. */
int ch_tag(const u8 *s, u16 n, u32 *u);
/* If the place `at` lies inside a tag of s[0..n): where that begins, and in *to
 * where it ends; else both are `at`. */
u16 ch_tag_in(const u8 *s, u16 n, u16 at, u16 *to);
/* 1 if a or b, places in s[0..n), lies inside a tag: a piece of one is no text. */
int ch_tag_cut(const u8 *s, u16 n, u16 a, u16 b);
/* Writes any character at o as UTF-8: 1 to 4 bytes. */
int ch_put_code(u8 *o, u32 u);
/* A letter of Central Europe or Turkey: the letter it is made of, or 0. *mark is
 * what is on it; *printed: the fonts of PostScript and PDF have it. */
#define CH_A_STROKE 8
#define CH_A_CEDILLA 9
#define CH_A_DOTLESS 15
u8 ch_latin(u32 u, u8 *mark, u8 *printed);
/* For a name of a file made from a title: if *s stands at a tag, its letter without
 * what is on it, or 0, and *s at the end of it ('}'). Else 0. */
u8 ch_tag_letter(const char **s);
/* For an export: if *s stands at a tag, writes the character as UTF-8 at o, which
 * has 4 bytes, and returns their number, *s at the end of the tag. Else 0. */
int ch_tag_utf8(const char **s, u8 *o);
/* What the code k of a code page of DOS means, if GUS has no such character: its
 * number; else 0. And the code for a number, or 0. */
u16 ch_other(int set, u8 k);
u8 ch_other_code(int set, u32 u);

#endif
