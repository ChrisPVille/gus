/* gusmaint.h -- looking after files from the command line: what a binary file
 * holds (FF-8), journals (AD-3), files of older versions (AD-2). */
#ifndef GUSMAINT_H
#define GUSMAINT_H

#include "gusapp.h"
#include "gusio.h"

extern const GusModule dump_module, journal_module, migrate_module;

/* ---- dump ----
 * A binary format has one line in the table in mtdump.c: the bytes it begins
 * with and a function that prints the file. It must cope with any contents, and
 * never writes: GE_FORMAT after what could be read. */
typedef struct MtDumper {
    const char *name;           /* "journal" */
    const char *magic;          /* n bytes at the start of the file */
    u16 n;
    int (*dump)(const char *path, IoWr *w);
} MtDumper;
/* The format of a file, by its contents, or NULL. */
const MtDumper *mt_dumper(const char *path);
/* Prints a file: as its format says, else as bytes. */
int mt_dump(const char *path, IoWr *w);

/* ---- files of a tree ----
 * Calls fn for path, or for each file below it if it is a directory; symbolic
 * links in it are left out. Ends early, with that, when fn returns
 * an error. */
typedef int (*MtFile)(void *ctx, const char *path);
int mt_walk(const char *path, MtFile fn, void *ctx);

/* ---- journals ---- */
enum {
    MT_J_NONE,                  /* there is no journal */
    MT_J_GOOD,
    MT_J_WORK,                  /* good, and has work that the file lacks: a
                                 * session ended without saving it. Opening the
                                 * document brings it back */
    MT_J_BUSY,                  /* somebody has the document open */
    MT_J_TAIL,                  /* damaged behind the last good entry */
    MT_J_HEAD,                  /* not readable from the start */
    MT_J_FIXED                  /* was MT_J_TAIL; cut off, `kept` is a copy */
};
typedef struct MtJournal {
    int state;
    u32 entries;                /* good ones */
    char kept[GUS_PATH_MAX];
} MtJournal;
/* Looks at a journal, or at that of a document. With repair a damaged end is cut
 * off after the whole journal was copied beside it: what is lost is what no
 * reader could read. Nothing else is ever changed, and nothing at all while
 * the document is open somewhere. */
int mt_journal(const char *path, int repair, MtJournal *j);
/* Nonzero if path is a journal, by its name and contents. */
int mt_is_journal(const char *path);
/* The document that a journal belongs to; not GE_OK if there is none. */
int mt_doc_of(char *buf, u16 size, const char *jpath);

/* ---- versions ---- */
enum {
    MT_V_OTHER,                 /* no file of GUS */
    MT_V_NOW,                   /* of this version */
    MT_V_OLD,                   /* can be brought to it */
    MT_V_NEWER                  /* made by a later version, which is refused */
};
/* The state of a file, and the name of its format in *kind ("calc"). */
int mt_version(const char *path, const char **kind, int *major);
/* Brings an MT_V_OLD file to this version. The old one stays beside it with a
 * digit as the last letter of its extension (BUDGET.GC1); kept gets its name. */
int mt_migrate(const char *path, char *kept, u16 size);

#endif
