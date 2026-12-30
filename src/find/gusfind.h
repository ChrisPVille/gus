/* gusfind.h -- searching files: finds documents by name, date and content
 * (DK-7, NT-9) by reading them. Without a screen; Desk shows the results.
 *
 * WHAT IS SEARCHED
 * A search walks directory trees and reads each file as a stream through a
 * fixed buffer: no document is opened, nothing is locked, written or kept,
 * and a file can have any size. Directories are taken in the order of their
 * names, each one's files before its subdirectories, so that the same tree
 * gives the same hits in the same order everywhere. Left out are hidden
 * files and directories (FQ_HIDDEN: not), the trash, binary files, and
 * directories reached by a symbolic link, which could lead in circles.
 *
 * HOW FILES ARE READ
 * The unit is the paragraph: a line of the file. A .gw file is searched as
 * the user sees it: without its header, the tags of its paragraphs, inline
 * marks and field codes. A word half of which is bold is found. So are the
 * decks of Show, .gs and .gt, which have the same format. Other files
 * are searched as they are, or as their FindType says.
 *
 * USE
 *     find_begin(&f, &query, roots, n);
 *     in idle time: rc = find_next(f, FIND_SLICE_MS, &hit);
 *         GE_OK        a hit: find_path(f) and hit
 *         GE_BUSY      the time is up: call again
 *         GE_EOF       that was all
 *     find_end(f);
 * Between two calls nothing is pending: to pause, do not call; to cancel,
 * find_end.
 */
#ifndef GUSFIND_H
#define GUSFIND_H

#include "gus.h"
#include "gusos.h"
#include "gusio.h"

/* ================= what to look for ================= */

#define FIND_TEXT 81            /* bytes of a text with its NUL */
#define FIND_ROOTS 4            /* directories searched at once */

#define FQ_CASE 0x01            /* capitals matter */
#define FQ_WORD 0x02            /* whole words only */
#define FQ_REGEX 0x04           /* text is a regular expression (gustext.h) */
#define FQ_PHRASE 0x08          /* text is one phrase, blanks and all */
#define FQ_HIDDEN 0x10

/* All zero finds every document. */
typedef struct FindQuery {
    /* Neither FQ_REGEX nor FQ_PHRASE: words, all of which must be in the
     * same paragraph, in any order; "in quotes" several are one. "": any
     * file, one hit each. */
    char text[FIND_TEXT];
    /* Part of the file's name in either case, or with * and ? all of it. */
    char name[40];
    /* Extensions, "gw;txt;md". "": gw, gs, txt, md and those of the registered
     * types; "*": all files. */
    char exts[40];
    u32 from, to;               /* changed in from .. to-1 (UTC); to 0: no
                                 * end */
    u16 flags;
    u16 per_file;               /* hits in one file at most, 0: all */
} FindQuery;

/* ================= hits ================= */

#define FIND_SNIP 100           /* bytes of a snippet with its NUL */

typedef struct FindHit {
    u32 para;                   /* number of the paragraph or line from 1,
                                 * without header lines; 0: the file as a
                                 * whole (no text was asked for) */
    u16 col, len;               /* of the match in the paragraph's text */
    u8 exact;                   /* the paragraph's text is what an editor
                                 * holds: nothing was left out of it */
    u8 at, n;                   /* the match, or its beginning, in: */
    char snip[FIND_SNIP];       /* the text around it, without control
                                 * characters */
} FindHit;

/* ================= searching ================= */

#define FIND_SLICE_MS 0         /* for find_next in idle time: does one unit
                                 * of work, 4 KB read or 2 KB searched, up to
                                 * 15 ms on the CMMC-68. With more, units are
                                 * begun until the time is up */

typedef struct Find Find;

/* Starts a search below n directories; one that lies in another of them is
 * left out. GE_FORMAT: bad regular expression, GE_TOOBIG: too long or too
 * complicated, or a root's path is, GE_NOMEM (it takes about 20 KB). */
int find_begin(Find **out, const FindQuery *q, const char *const *roots,
               int n);
int find_next(Find *f, u16 ms, FindHit *hit);
void find_end(Find *f);                 /* NULL is ignored */

/* The file of the last hit, or the one being read; valid until the next
 * call of find_next. */
const char *find_path(const Find *f);

typedef struct FindStats {
    u32 files;                  /* read or, without a text, looked at */
    u32 kb;                     /* read */
    u16 failed;                 /* files and directories not readable */
    u16 skipped;                /* directories too deep or too many */
    u32 spared;                 /* files an index has shown not to have it */
} FindStats;
void find_stats(const Find *f, FindStats *s);

/* 1 if a file name fits FindQuery.name. */
int find_name_fits(const char *name, const char *want);

/* ================= more kinds of files =================
 * The native formats have one logical unit a line (docs/spec.md, "Native
 * formats"), so a module teaches the search its files with a function that
 * turns a line into the text a user sees in it: the value of a cell, the
 * fields of a record. It registers the type in its init(); who starts a
 * search has the modules initialised first (app_module_use). */

#define FIND_LINE 2048          /* longer lines come in pieces */
#define FIND_STATE 32

typedef struct FindType {
    const char *exts;           /* "gc" or "gc;gb" */
    /* Text of a line of n bytes without its end, into out, which has room
     * for n bytes; returns its length, 0 if there is nothing to search.
     * state is all zero at the start of a file. *para, the number of the
     * line, may be changed to what the module counts by (a record). */
    u16 (*line)(void *state, const u8 *line, u16 n, u8 *out, u32 *para);
    /* Shows a hit in the file, which app_open() has just opened. NULL: with
     * the commands edit.goto "par N" and edit.find TEXT. */
    int (*show)(const char *path, const FindHit *hit);
} FindType;

/* *t must stay. GE_TOOBIG after eight. The same one again is ignored. */
int find_type_add(const FindType *t);
const FindType *find_type_of(const char *path);     /* NULL: none */

/* Text of a line of a .gw file that is not of its header, as FindType.line.
 * *exact (may be NULL) as in FindHit. */
u16 find_gw_line(const u8 *line, u16 n, u8 *out, u8 *exact);

/* FindType.line for record files (docs/formats/grf.md): the fields, *para is
 * the id of the record. */
u16 find_grf_line(void *state, const u8 *line, u16 n, u8 *out, u32 *para);

/* ================= an index (DK-17) =================
 * The files to be read come from a FindSource. The one built in walks the
 * directories. An index is another one: from the words of the query it names
 * the files that may hold them. These are read all the same, so an index may
 * name too many, and what it gives need not be up to date but for files it
 * leaves out: those changed since it was made must be among its answers. */
typedef struct FindSource {
    /* GE_UNSUPPORTED: cannot answer this query (a regular expression, no
     * words); then the directories are walked. */
    int (*begin)(void **state, const FindQuery *q, const char *const *roots,
                 int n);
    /* The next file. GE_OK, GE_BUSY after about 10 ms of work, GE_EOF. */
    int (*next)(void *state, char *path, u16 size, FindStats *stats);
    void (*end)(void *state);
} FindSource;

/* Asks *s first in all searches that begin from now on; NULL: none. */
void find_set_source(const FindSource *s);

/* The index in a file (docs/formats/gfi.md). It has the words of the files
 * below up to four directories. The search still walks the directories, looks at
 * the date and size of each file, and reads those that have the words or are
 * not in the index as they are now: it finds the same with and without. An
 * index that is damaged or missing is not used. */
extern const FindSource find_index_source;
/* The file it is in; NULL: there is none. dirs: where the directories of an
 * index made on another machine are here, in its order, separated by ';';
 * NULL: it was made here. */
void find_index_set(const char *path, const char *dirs);    /* NULL: none,
                                 * and its memory is free */
/* When the index was made, 0: there is none that can be used. files may be
 * NULL. */
u32 find_index_time(u32 *files);

typedef struct FindIndexer FindIndexer;
typedef struct FindIndexStats {
    u32 files, read;            /* in the index; read for it now */
    u32 words, bytes;           /* different ones; size of the index */
    u16 failed;
    u8 full;                    /* there are more files than it can hold */
} FindIndexStats;
/* Makes the index of these directories in the file at path, from the one there
 * if all is 0: then only files that have changed are read. Its directory
 * must exist; there it also has temporary files and a lock. GE_LOCKED: another
 * session is at it. The old index stays until the new one is complete. */
int find_index_begin(FindIndexer **out, const char *path,
                     const char *const *roots, int n, int all);
int find_index_step(FindIndexer *x);    /* GE_BUSY, GE_EOF: done, or an error */
void find_index_stats(const FindIndexer *x, FindIndexStats *s);
void find_index_end(FindIndexer *x);    /* before it is done: nothing changes */
int find_index_dump(const char *path, IoWr *w);

/* Finds the files with a link to an object (gusapp.h): that at pos ("17", ""
 * for any) in the document at path. As find_begin(); an index makes it fast. */
int find_begin_links(Find **out, const char *path, const char *pos,
                     const char *const *roots, int n);

#endif
