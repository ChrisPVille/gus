/* find_int.h -- private to the search and its tests.
 *
 *   fnfind.c   queries, the files one after the other
 *   fnwalk.c   the source that walks directories
 *   fnscan.c   searching a file
 */
#ifndef FIND_INT_H
#define FIND_INT_H

#include "gusfind.h"
#include "gustext.h"
#include "guscore.h"
#include "gusmem.h"

#define FIND_TYPES 8
#define FN_TERMS 6              /* words of a query */

/* ================= the text looked for ================= */

typedef struct FnTerm {
    u8 at, len;                 /* in FnText.str */
} FnTerm;

/* A compiled query. The longest term is searched for; the others must then
 * be in the same paragraph. */
typedef struct FnText {
    u8 flags;                   /* FQ_* */
    u8 nterm;                   /* 0: there is no text */
    u16 unit;                   /* bytes searched in one step */
    FnTerm term[FN_TERMS];      /* the longest first */
    u8 str[FIND_TEXT];          /* lower case unless FQ_CASE */
    u8 again[FN_TERMS];         /* how far after a look in vain */
    TxRegex re;                 /* the regular expression. Plain text: only
                                 * first[] is used, how far to go on from a
                                 * byte at the last place of term 0, 0: it
                                 * may be here */
    u8 step[FN_TERMS - 1][256]; /* the same for the other terms */
} FnText;

int fn_text_init(FnText *t, const FindQuery *q);
/* First match in the text p[0..n), whose bytes p[-1] and p[n] can be read
 * and written; NULL if there is none. */
const u8 *fn_text_find(const FnText *t, u8 *p, u16 n, u16 *len);

/* ================= scanning a file ================= */

#define FN_READ 4096U           /* read at once */
#define FN_CARRY 2048U          /* a longer line is searched in pieces */
#define FN_OVER 256U            /* text of a piece seen again in the next */

enum { FN_TEXT, FN_GW, FN_TYPE };

/* Where the decoding of a .gw line is. */
typedef struct FnMarks {
    u8 depth;                   /* open braces of marks */
    u8 field;                   /* depth inside a field, 0: in none */
    u8 exact;
} FnMarks;

typedef struct FnScan {
    const FnText *text;
    const FindType *type;
    OsFile f;                   /* -1: none */
    u8 kind;                    /* FN_* */
    u8 fresh;                   /* nothing was read yet */
    u8 eof;
    u8 head;                    /* in the header of a .gw file */
    u8 cut;                     /* in a line searched in pieces */
    u8 found;                   /* and there was a hit in it */
    u8 count;                   /* lines are counted: not (0), being done
                                 * (1), yes (2) */
    u8 counting;                /* that has begun */
    u32 para;                   /* lines before `counted` */
    u32 done;                    /* bytes read: where `end` is in the file */
    u32 goal;                   /* count the lines up to here */
    u32 cut_at;                 /* where the cut line begins */
    u8 *pos, *end;              /* in raw: not searched yet */
    u8 *counted;
    u8 *body;                   /* the first line, while it is in raw */
    u8 *mark, *seen;            /* see next_mark() */
    FnMarks marks;              /* of the cut line */
    u16 nplain;                 /* text of it in plain */
    u32 base;                   /* column of its first byte */
    union {
        u32 align;
        u8 b[FIND_STATE];
    } state;                    /* of the type */
    /* The bytes read are always at raw + 4 + FN_CARRY, an even address; what
     * was left over lies before them. */
    union {
        u32 align;
        u8 b[4 + FN_CARRY + FN_READ + 4];
    } raw;
    union {
        u32 align;
        u8 b[4 + FN_OVER + FN_CARRY + 4];
    } plain;
} FnScan;

void fn_scan_init(FnScan *s, const FnText *t);
int fn_scan_open(FnScan *s, const char *path);
/* One unit of work: GE_OK with a hit, GE_BUSY, GE_EOF at the end of the file
 * (or if it is binary), GE_IO. */
int fn_scan_step(FnScan *s, FindHit *hit);
void fn_scan_close(FnScan *s);

/* ================= walking ================= */

extern const FindSource fn_walk_source;
/* 1 if ext is one of a list "gw;txt". */
int fn_in_list(const char *list, const char *ext);
/* 1 if a file with this name is to be read. */
int fn_wanted(const FindQuery *q, const char *name);

#endif
