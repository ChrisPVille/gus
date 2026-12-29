/* gusspell.h -- spelling (WR-9): a compressed word list read from disk
 * through a small cache, a personal dictionary, and suggestions.
 *
 * The main dictionary is <lib>/english.gsd, built on the host by
 * tools/mkdict.py from a word list (format: docs/formats/gsd.md). It is
 * never loaded whole: lookups read 1 KB blocks through a cache of a few
 * blocks, so the speller costs under 16 KB of memory on any target.
 * Checking is idle-time work; a lookup may read the disk and is never made
 * on the keystroke path.
 */
#ifndef GUSSPELL_H
#define GUSSPELL_H

#include "gus.h"

#define SP_WORD_MAX 40          /* longer "words" are not checked */

/* Opens the dictionary of a language ("english") and the user's personal
 * dictionary <config>/personal.dic (one word per line, created on first
 * addition). GE_NOTFOUND when the dictionary file is missing: spelling is
 * then simply off. Safe to call again; sp_close() frees everything. */
int sp_open(const char *language);
void sp_close(void);
int sp_is_open(void);

/* 1 if the word (n bytes, letters and inner apostrophes) is spelled
 * correctly: found as written, or in lower case when capitalised or all
 * capitals, or in the personal dictionary or this session's ignore list.
 * Words with digits, single letters and words longer than SP_WORD_MAX
 * count as correct. 0 if not found. */
int sp_check(const u8 *word, u16 n);

/* Finds the next word to check in text[0..n): sets *start and *len and
 * returns 1, or 0 when there is none from offset `from`. Words are runs of
 * ASCII letters with inner apostrophes; tokens containing digits, '@',
 * or '/', or following a backslash, are skipped whole. */
int sp_next_word(const u8 *text, u16 n, u16 from, u16 *start, u16 *len);

/* Up to max suggestions for a misspelled word, best first, each written
 * NUL-terminated into out[i] (SP_WORD_MAX + 1 bytes each): words at edit
 * distance 1 (one letter changed, dropped, added, or two swapped), then
 * split into two words, capitalisation following the original. Returns
 * the number found. Costs up to a few hundred lookups: call from a
 * command, with a busy indication. */
int sp_suggest(const u8 *word, u16 n, char out[][SP_WORD_MAX + 1], int max);

/* Adds a word to the personal dictionary (and saves the file). */
int sp_add(const u8 *word, u16 n);
/* Ignores a word for the rest of the session (at most 64 words). */
int sp_ignore(const u8 *word, u16 n);

#endif
