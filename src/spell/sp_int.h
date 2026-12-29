/* sp_int.h -- private to gusspell: words, the dictionary file, word lists. */
#ifndef SP_INT_H
#define SP_INT_H

#include "gusspell.h"
#include "gusmem.h"

/* How a word is capitalised. */
#define SP_LOWER 0
#define SP_CAP 1            /* the first letter only */
#define SP_UPPER 2          /* two or more letters, all capitals */
#define SP_MIXED 3

#define SP_KEY 8            /* bytes of an index key */

/* A word prepared for looking up. */
typedef struct SpWord {
    const u8 *text;         /* as written */
    u8 n;
    u8 cls;                 /* SP_LOWER ... SP_MIXED */
    u8 low[SP_WORD_MAX + 1 + SP_KEY];   /* lower case, then zeros (>= 8) */
} SpWord;

/* Prepares a word of 1..SP_WORD_MAX bytes. Returns 0 if it is anything but
 * ASCII letters with inner apostrophes. */
int sp_prepare(SpWord *w, const u8 *text, u16 n);

/* ---- the dictionary file (spdict.c) ---- */
int spd_open(const char *path);
void spd_close(void);
/* 1 if the word stands in the dictionary in a form that allows the way it is
 * written, 0 if not, or a GE_* code. */
int spd_find(const SpWord *w);
/* Looks for the letters of w in any form fit to be suggested, and writes the
 * dictionary's spelling (w->n bytes) to out. Returns as spd_find. */
int spd_form(const SpWord *w, u8 *out);
/* A small table of words, as written, that were found lately. */
int spd_recall(const u8 *text, u16 n);
void spd_remember(const u8 *text, u16 n);
/* Forgets the cached blocks and words, and blocks read since the start
 * (tests and benchmarks). */
void spd_forget(void);
extern u32 spd_reads;

/* ---- sorted word lists in memory (splist.c) ---- */
typedef struct SpList {
    MemH h;                 /* max offsets, then length-prefixed words */
    u16 count, max;         /* words */
    u16 used, limit;        /* bytes of the block, and its largest size */
} SpList;

void spl_init(SpList *l, u16 max, u16 limit);
void spl_free(SpList *l);
/* GE_OK also if the word is there; GE_TOOBIG when the list is full. */
int spl_add(SpList *l, const SpWord *w);
int spl_find(const SpList *l, const SpWord *w);         /* as spd_find */
int spl_form(const SpList *l, const SpWord *w, u8 *out);

/* ---- the open speller (gusspell.c) ---- */
extern SpList sp_personal;

#endif
