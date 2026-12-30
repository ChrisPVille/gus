/* gussync.h -- changes for another machine by packet file (LT-10, SY-8),
 * docs/formats/gsp.md. Record files are merged record by record; of all other
 * documents the newer version is taken, or both are kept. */
#ifndef GUSSYNC_H
#define GUSSYNC_H

#include "gusapp.h"
#include "gusio.h"

extern const GusModule sync_module;     /* opens .gsp: merges */

typedef struct SyncIn {                 /* what a packet is */
    char from[32], to[32];
    u32 time;
    u16 docs;
} SyncIn;

/* Writes what has changed in these documents, compared with what the machine
 * `peer` is known to have, into the file. all: everything, for a machine that
 * lost it. Lines on what was done go to sum. Nothing is written into the file's
 * place before the packet is complete. */
int sync_export(const char *file, const char *peer, const char *const *doc,
                int n, int all, IoWr *sum);
/* Checks a whole packet: GE_FORMAT, GE_VERSION, GE_CORRUPT ... */
int sync_look(const char *file, SyncIn *in);
/* Merges it. Documents that are new here are put into dir. A document that is
 * open somewhere, or whose own changes were not saved, is left out and said
 * so; the same packet can be merged again for it. Returns the first error; the
 * other documents are merged all the same. */
int sync_import(const char *file, const char *dir, IoWr *sum);
/* Asks for the machine and the packet's name, which goes into dir, and writes
 * one for these documents. Returns 1 if there may be a new file. */
int sync_export_ask(const char *dir, const char *const *doc, int n);
/* Prints a packet (gus dump). */
int sync_dump(const char *path, IoWr *w);

#endif
