/* gusthes.h -- the thesaurus (WR-28): words and what else could be said,
 * read from <lib>/english.gth, which tools/mkthes.py builds (format:
 * docs/formats/gth.md). Nothing of it stays in memory but a few numbers. */
#ifndef GUSTHES_H
#define GUSTHES_H

#include "gus.h"

#define TH_WORD_MAX 40          /* a "word" can be several: "in spite of" */
#define TH_SENSES 16            /* of one word that are read */

/* Kinds of words, and of what a sense lists. */
#define TH_NONE 0
#define TH_NOUN 1
#define TH_VERB 2
#define TH_ADJ 3
#define TH_ADV 4
#define TH_SAME 0               /* means about the same */
#define TH_OPPOSITE 1
#define TH_WIDER 2              /* "tree" of "oak" */
#define TH_RELATED 3

typedef struct ThSense {
    u8 pos;                     /* TH_NOUN .. */
    u8 n;                       /* words in it */
    u32 at;                     /* where they are, for th_item() */
} ThSense;

/* path NULL: the file of a language ("english"). GE_NOTFOUND: there is none;
 * GE_FORMAT, GE_VERSION. Safe to call again. */
int th_open(const char *language, const char *path);
void th_close(void);
/* Looks a word up, without regard to capitals: as it is, then without an
 * ending of English ("walked", "cities"). found (TH_WORD_MAX + 1 bytes) is
 * what it was found as. Returns the number of senses, 0 if it is not there, or a
 * GE_* code. */
int th_find(const char *word, char *found, ThSense *s, int max);
/* Item i of a sense, with TH_SAME .. in *kind. 0: none. */
int th_item(const ThSense *s, u16 i, char *buf, u8 *kind);

#endif
