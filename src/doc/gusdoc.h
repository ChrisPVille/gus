/* gusdoc.h -- ICD-7, the document service (local back end).
 *
 * A module never reads or writes a document file itself. It opens the
 * document here, reads the model the service holds, and changes it only by
 * applying operations. The service keeps, beside every document file:
 *
 *   - a JOURNAL of the operations applied since the file was written, each
 *     with revision, author and time, appended at once and forced to disk
 *     when the user pauses, after 5 s at the latest (SY-2). The journal gives
 *     crash recovery (WR-10), undo and redo (SY-4) and history (SY-6);
 *   - a LOCK naming the user who has it open for writing (SY-3). On Unix it
 *     is the system's lock on the open journal and ends with the process; on
 *     DOS it is a file.
 *
 * The service is generic: a DocType supplies the model (text, grid, record
 * set) and its operation functions. The same engine is linked into the
 * workgroup server in Phase 3, and a remote back end will sit behind the
 * same calls.
 *
 * Journal and lock formats: docs/formats/gj.md.
 */
#ifndef GUSDOC_H
#define GUSDOC_H

#include "gus.h"
#include "gusio.h"

#define DOC_OP_MAX 8192     /* longest operation, as TX_OP_MAX */

/* ---- document types ---- */
typedef struct DocType {
    const char *name;       /* "write", "calc", ...: recorded in journals */
    const char *ext;        /* default extension without dot, "gw" */
    /* Creates an empty model. */
    int (*create)(void **model);
    /* Reads a model from a stream / writes it. crlf: write DOS line ends. */
    int (*load)(void **model, IoRd *r);
    int (*save)(void *model, IoWr *w, int crlf);
    void (*destroy)(void *model);
    /* Bare operation -> full (self-inverting) operation, reading the model
     * before the operation is applied. */
    int (*complete)(void *model, const u8 *op, u16 n,
                    u8 *out, u16 cap, u16 *outlen);
    /* Applies a (bare or full) operation; all or nothing. */
    int (*apply)(void *model, const u8 *op, u16 n);
    /* Inverse of a full operation. */
    int (*invert)(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen);
    /* Sets / reads the "rev" the saved file carries, so that a journal can
     * be matched to its snapshot. May be NULL: then only size and checksum of
     * the file are used. */
    void (*set_rev)(void *model, u32 rev);
    u32 (*get_rev)(void *model);
} DocType;

/* Models that have numbered names, as a text has styles: operations carry
 * the numbers, and a file may give the names others when it is read again.
 * With these functions the journal records the names, so that recovery finds
 * the right ones. Numbers start at 0 and go up without gaps; names have at
 * most 31 characters. */
typedef struct DocNames {
    /* Name number i, NULL if there are no more. */
    const char *(*get)(void *model, int i);
    /* Makes `name` number i (at most the number of names), giving the name
     * that has the number another one, and changes the content to match. */
    int (*set)(void *model, int i, const char *name);
} DocNames;
/* Sets the functions for the document type of this name, before documents of
 * the type are opened. *fns must stay. */
void doc_type_names(const char *type, const DocNames *fns);

/* Appends the full operation op2, which followed op1, to op1 (*n bytes, room
 * for cap): one operation with the effect of both, whose inverse undoes both.
 * 0, and op1 as it was, if they do not go together. History is kept in
 * less space, and longer, for types that have this. */
typedef int (*DocJoin)(u8 *op1, u16 *n, u16 cap, const u8 *op2, u16 n2);
void doc_type_join(const char *type, DocJoin join);

/* ---- locks ---- */
typedef struct DocLockInfo {
    char user[32];
    char host[32];
    u32 pid;
    u32 time;               /* when the lock was taken (os_time) */
    u8 stale;               /* same host and the process is gone (DOS) */
    u8 mine;                /* held by this process */
} DocLockInfo;

/* Who holds the lock of a document: GE_OK and *info, or GE_NOTFOUND when
 * it is not locked. */
int doc_lock_query(const char *path, DocLockInfo *info);
/* Removes a lock whoever holds it (the user chose to take over, DK-12). On
 * Unix a lock always has a living holder: GE_LOCKED if there is one. */
int doc_lock_break(const char *path);

/* ---- opening ---- */
#define DOC_READONLY 0x01   /* do not lock, never write */
#define DOC_CREATE 0x02     /* the file need not exist: start empty */
#define DOC_NOJOURNAL 0x04  /* batch conversions: no lock, no journal */
#define DOC_NORECOVER 0x08  /* ignore (and discard) a journal left behind */

typedef struct DocOpenInfo {
    u8 read_only;           /* opened read-only: asked for, the file is not
                             * writable, or someone else holds the lock */
    u8 locked_by_other;     /* lock holds the reason; holder in `lock` */
    u8 no_journal;          /* read-only because the journal beside it can not
                             * be made or written: changes could not be kept,
                             * nor others be kept out */
    u8 recovered;           /* a journal was replayed (crash recovery) */
    u8 journal_dropped;     /* a journal did not match the file and was
                             * set aside */
    u32 recovered_ops;      /* operations replayed */
    DocLockInfo lock;
} DocOpenInfo;

typedef struct Doc Doc;

/* Opens (or with DOC_CREATE and a path that does not exist, creates in
 * memory) a document. path NULL with DOC_CREATE gives an untitled document
 * that has no lock and no journal until doc_save_as(). info may be NULL.
 * Errors: GE_NOTFOUND, GE_FORMAT, GE_VERSION, GE_NOMEM (does not fit: the
 * document is refused), GE_IO, GE_PERM. A document that is locked, by
 * another session or by another Doc of this process, opens read-only
 * (locked_by_other, then lock.mine tells them apart). A read-only document
 * takes no lock and creates no file. A stale lock file (DOS) is taken over
 * silently. */
int doc_open(Doc **out, const DocType *type, const char *path, int flags,
             DocOpenInfo *info);
/* Closes without saving: removes the lock; removes the journal's pending
 * entries only if the document is unmodified (otherwise they stay for
 * recovery, as after a crash -- use doc_discard to drop them). */
void doc_close(Doc *d);
/* Drops unsaved changes on disk too (the user answered "don't save"). */
void doc_discard(Doc *d);

void *doc_model(Doc *d);
const DocType *doc_type(const Doc *d);
const char *doc_path(const Doc *d);     /* "" for an untitled document */
int doc_read_only(const Doc *d);
int doc_modified(const Doc *d);         /* differs from the saved file */
u32 doc_revision(const Doc *d);         /* operations applied, ever */

/* ---- changing ---- */
#define DOC_JOIN 0x01       /* same undo step as the previous operation */
#define DOC_NOUNDO 0x02     /* not part of undo history (housekeeping) */

/* Origin of an operation, for listeners. */
#define DOC_FROM_LOCAL 0
#define DOC_FROM_UNDO 1
#define DOC_FROM_REDO 2
#define DOC_FROM_REPLAY 3   /* journal recovery, before the document shows */
#define DOC_FROM_REMOTE 4   /* another author (Phase 3) */

/* Applies a bare (or full) operation: completes it, applies it to the
 * model, appends it to the journal buffer, records it for undo, and tells
 * the listeners. GE_PERM on a read-only document. On any error the model
 * is unchanged. */
int doc_apply(Doc *d, const u8 *op, u16 n, int flags);
/* Undo / redo one step (a run of operations joined with DOC_JOIN).
 * GE_NOTFOUND when there is nothing to undo or redo. Undo is unlimited
 * back to the last time the document was opened, bounded by memory for the
 * index (documented in gj.md). */
int doc_undo(Doc *d);
int doc_redo(Doc *d);
int doc_can_undo(const Doc *d);
int doc_can_redo(const Doc *d);
/* Ends the current undo step: the next operation starts a new one even if
 * it is applied with DOC_JOIN. */
void doc_undo_break(Doc *d);

/* Listeners are called after an operation was applied, with the FULL
 * operation, in registration order. At most 8 per document. */
typedef void (*DocListener)(void *ctx, Doc *d, const u8 *op, u16 n,
                            int origin);
int doc_listen(Doc *d, DocListener fn, void *ctx);
void doc_unlisten(Doc *d, DocListener fn, void *ctx);

/* ---- saving ---- */
/* Writes the model to its file (through a temporary file and a rename),
 * then marks the journal: the document is unmodified. */
int doc_save(Doc *d);
/* Gives the document a (new) path: takes the lock there, saves, starts a
 * fresh journal there and releases the old lock. GE_LOCKED if the target
 * is held by someone else. */
int doc_save_as(Doc *d, const char *path);
/* Writes the model to a stream without touching file, lock or journal
 * (exports, batch mode, quick view). */
int doc_write(Doc *d, IoWr *w, int crlf);

/* Call from the event loop about once a second and when idle: writes the
 * journal buffer to the file and forces it to disk if anything is pending.
 * Cheap when nothing is. now is os_ticks(). */
void doc_tick(Doc *d, u32 now);
/* Forces the journal out now (before starting a long job, on suspend). */
int doc_flush(Doc *d);

/* ---- history (SY-6) ----
 * The journal is the history: each save is a version, and going back from the
 * file on disk to a version means undoing the operations after it. Nothing
 * here is needed to open or save a document; if the journal is lost or
 * damaged only versions are.
 *
 * It is bounded: when an unmodified document is closed whose journal is
 * longer than the limit, the oldest versions go. */
#define DOC_LABEL_MAX 80            /* with NUL */

typedef struct DocVersion {
    u32 rev, time;
    u16 ops;                        /* changes since the version before */
    char author[32];
    char label[DOC_LABEL_MAX];      /* the comment it was saved with, or "" */
} DocVersion;

typedef struct DocHist DocHist;     /* a list of versions */

/* Saves the document if it is modified, and gives the version this comment
 * ("" for none). Errors as doc_save(). */
int doc_save_version(Doc *d, const char *label);
/* Bytes the journal may keep when the document is closed; 0: nothing. By
 * default 64 KB, which hold some ten thousand changes. Not saved anywhere: the module does that. */
void doc_history_limit(Doc *d, u32 bytes);

/* Lists the versions of a document, also of one opened read-only; none is no
 * error. Saves without changes since the version before are left out. The
 * list is good until the document is saved or closed. */
int doc_hist_open(DocHist **out, Doc *d);
void doc_hist_close(DocHist *h);    /* NULL is ignored */
u16 doc_hist_count(const DocHist *h);
/* Version number i, 0 being the newest: the file as it is. GE_RANGE. */
int doc_hist_get(DocHist *h, u16 i, DocVersion *v);
/* Whether a part of the journal could not be read: older versions are lost. */
int doc_hist_damaged(const DocHist *h);
/* Makes version number i a document of its own: read-only, untitled, without
 * a journal; doc_save_as() gives it a file. The document itself is not
 * touched. GE_BUSY: its file is not the one the list was made for. */
int doc_hist_load(DocHist *h, u16 i, Doc **out);

/* Changes `live` into `old` by operations, all applied with DOC_JOIN. */
typedef int (*DocMorph)(Doc *live, Doc *old);
/* Brings a document back to a version, as one step for undo. On an error
 * it is as before. */
int doc_restore(Doc *d, Doc *version, DocMorph morph);

/* ---- journal tools (AD-3, FF-8) ---- */
/* Prints a journal as text, one entry per line with the operation decoded
 * as hexadecimal (type-specific dump tools decode further). */
int doc_journal_dump(const char *journal_path, IoWr *w);
/* Checks a journal's structure and CRCs. With repair != 0 truncates it
 * after the last good entry. Returns GE_OK, GE_FORMAT (damage found and,
 * with repair, removed) or an I/O error; *entries gets the good count. */
int doc_journal_check(const char *journal_path, int repair, u32 *entries);

#endif
