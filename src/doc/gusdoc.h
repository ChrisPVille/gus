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

/* The members of DocType after `join` were added later; a type that does not
 * name them has none, which is no mistake worth a warning. */
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif

#define DOC_OP_MAX 8192     /* longest operation, as TX_OP_MAX */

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

/* Appends the full operation op2, which followed op1, to op1 (*n bytes, room
 * for cap): one operation with the effect of both, whose inverse undoes both.
 * 0, and op1 as it was, if they do not go together. History is kept in
 * less space, and longer, for types that have this. */
typedef int (*DocJoin)(u8 *op1, u16 *n, u16 cap, const u8 *op2, u16 n2);

/* Writing a model in steps (DR-18), so that a save and a recovery snapshot
 * take slices of the idle time. Optional; without it both are written at once
 * by DocType.save. All steps together must write exactly what save writes.
 *
 * Between two steps the user goes on working. The service undoes his changes
 * with invert and apply before a step and applies them again after it, so
 * every step meets the content that begin met. For the type this means:
 *   - Keep a position in the content (character, row, number of a record),
 *     never a pointer, a handle or a place in a block: blocks are split,
 *     joined and moved meanwhile. Hold no memory locks between steps.
 *   - invert and apply must bring back exactly what was there, which undo
 *     needs anyway, and all that windows remember without being told: ids,
 *     row numbers, calculated values. The listeners do not hear of it.
 *   - set_rev is called just before begin and the first step only: write the
 *     revision in the first step, or keep it in the state.
 *   - Take no memory in a step, and change nothing: save must be able to run,
 *     for this model or another one, between two steps. So what is worth
 *     keeping (tables made for speed, say) is made anew in each step.
 * A module adopts it so: steps in its DocType; doc_save_begin() for its Save;
 * doc_idle() for each open document in its idle function, saying "more" when
 * that returns 1; a sign in its status line while doc_saving(), and
 * doc_save_error() shown once; doc_read() where it read a file through load.
 * What to look out for:
 *   Calc     Keep sheet and row, not a place in the cell store. If save makes
 *            tables first (styles in use, widths), make them in begin's
 *            order again or put them into the first step whole. invert and
 *            apply must not start a recalculation nor leave cells marked as
 *            changed: a value calculated between two steps belongs to the
 *            changed content. If values are saved, the ones written have to
 *            be those of the formulas as of begin; if that cannot be had,
 *            leave them out and calculate on loading.
 *   Records  Keep the number of the record. Operations that were undone and
 *            applied again must give a record its old number and id, and an
 *            index must follow both ways without being built anew.
 *   Show     The text is a TxDoc: tx_gw_step() with the kind "show", as
 *            ed_doctype_write has it in eddoc.c.
 *   Notes    Uses ed_doctype_write and has the steps already; what is
 *            missing are the calls named above.
 *
 * The state is DOC_STEP_BYTES bytes at an address for longs, zeros before
 * begin; it is the service's memory and needs no freeing. */
#define DOC_STEP_BYTES 64

typedef struct DocSteps {
    void (*begin)(void *model, void *state, int crlf);
    /* Writes about `bytes` bytes, more only to end a line or a record; on the
     * 68010 2,000 formatted bytes are a slice. GE_BUSY: there is more, GE_OK:
     * that was the last, else an error. An error of w need not be looked for. */
    int (*step)(void *model, void *state, IoWr *w, u16 bytes);
    /* The end, after the last step (done = 1) or instead of further ones
     * (done = 0: given up). NULL: nothing to do. */
    void (*end)(void *model, void *state, int done);
} DocSteps;

/* ---- the transform (SY-9, docs/phase3/transform.md) ----
 * Two operations made on the same state are changed so that each can be applied
 * after the other: S, b, a' is the same state as S, a, b'. */

/* What a transform tells its caller. */
typedef struct DocXf {
    /* Receives the operations that a and b become, in their order. */
    int (*emit)(void *ctx, int side, const u8 *op, u16 n, u8 flags);
    /* Told of every change that lost against another: section 4. May be NULL. */
    void (*note)(void *ctx, int what, int loser, const u8 *key, u16 klen,
                 const u8 *value, u16 vlen);
    /* Text only: the flags (TXC_*) of comment id, or -1 if it is not known. */
    int (*kind_of)(void *ctx, u16 id);
    void *ctx;
    u8 *work;
    u16 room;               /* the bytes of work: 2 * (an + bn) + 512, but at
                             * most 2 * DOC_OP_MAX */
    u8 only_b;              /* nobody wants what a becomes: it need not be made,
                             * and may be emitted all the same */
} DocXf;

#define DOC_XF_A 0
#define DOC_XF_B 1
/* An answer, not a failure, so not negative as errors are. */
#define DOC_XF_REFUSE 1
/* a and b are bare and were made on the same state. a is the earlier.
 * aflags, bflags: DOC_JOIN, DOC_DERIVED of each.
 * GE_OK, or DOC_XF_REFUSE: the two do not go together and the later one's
 * batch has to be refused; or an error (GE_FORMAT, or GE_TOOBIG if it needs
 * more than `room` bytes of work). Then note may have been called all the same,
 * and the caller forgets what it was told. An error of emit is passed on. No
 * heap, no static data, and the stack as docs/CODING.md has it. Lists of
 * operations: docxf.h. */
typedef int (*DocTransform)(const u8 *a, u16 an, u8 aflags,
                            const u8 *b, u16 bn, u8 bflags, DocXf *x);

/* A change that lost against one of a colleague, for the user (section 4). The
 * texts are cut where they do not fit. */
typedef struct DocNote {
    u8 what;                /* DOC_LOST_* */
    char who[17];           /* the colleague; "" if that is not known */
    char where[22];         /* B7, Phone, Print range... */
    char of[20];            /* Ada Lovelace, a sheet; or "" */
    char was[20];           /* what was lost; or "" */
} DocNote;
#define DOC_LOST_VALUE 1    /* `where` has his entry now */
#define DOC_LOST_PLACE 2    /* he has deleted `where`, or the record `of` */
#define DOC_LOST_SHEET 3    /* he has deleted the sheet `of` */
#define DOC_LOST_SET 4      /* his setting `where` counts */
#define DOC_LOST_COMMENT 5  /* his text of a comment counts */

/* Where somebody is in a document: the numbers of a PRESENCE (docpres.h,
 * docs/phase3/server.md 5.5). A text: the cursor, characters selected; a workbook:
 * sheet, row and column of the first cell selected, rows, columns; a record set: id of
 * the record, 1 + the field, or 0. tx_place(), ca_place() and rec_place() move a list of
 * them with an operation in either form. */
#define DOC_PLACE 5
typedef struct DocPlace {
    struct DocPlace *next;
    u8 n;                   /* numbers that count; 0: it is not known */
    u8 back;                /* a text: the cursor is at the start of what is
                             * selected */
    u8 his;                 /* the change is his own: he is where it ends */
    u32 at[DOC_PLACE];
} DocPlace;

/* Gets one operation after the other; each calls it for all of `src`, in their
 * order, as often as it is called, and ends with the first error. */
typedef int (*DocPut)(void *ctx, const u8 *op, u16 n, u8 flags);
typedef int (*DocEach)(void *src, DocPut put, void *ctx);

/* What else co-editing asks of a type. Operations here are bare. Each function
 * may be NULL if there is nothing to do for the type. */
struct Doc;
typedef struct DocCo {
    /* From now on (on = 1) others change the model, too. New identifiers come
     * only from grants then, of which there are none yet. Called after every
     * load. */
    void (*share)(void *model, int on);
    /* Names with numbers that count in one replica only. words: calls fn for
     * each number in an operation and puts what it returns in its place; a
     * negative number ends it. word_id: that of a name, which is added. */
    int (*words)(u8 *op, u16 n, int (*fn)(void *ctx, int id), void *ctx);
    const char *(*word)(void *model, int id);
    int (*word_id)(void *model, const char *name);
    /* For DocXf.kind_of: in the model, and in an operation. */
    int (*kind)(void *model, u16 id);
    int (*op_kind)(const u8 *op, u16 n, u16 id);    /* id 0: any it has */
    /* An operation of an undo is about to be applied, or on the server any: puts
     * in full what other replicas may not know any more. */
    int (*whole)(void *model, const u8 *op, u16 n, u8 *out, u16 cap,
                 u16 *outlen);
    /* Its full form is too long: one of its two halves. GE_TOOBIG: it has
     * none. */
    int (*cut)(const u8 *op, u16 n, int second, u8 *out, u16 cap, u16 *outlen);
    /* Server: whether it goes together with the model although the transform
     * had nothing against it. GE_EXISTS, GE_NOTFOUND. */
    int (*clash)(void *model, const u8 *op, u16 n);
    /* Describes what DocXf.note told; the model is as it was before the
     * colleague's batch. 0: nothing that the user would want to know. */
    int (*lost)(void *model, int what, const u8 *key, u16 klen,
                const u8 *value, u16 vlen, DocNote *note);
    /* Server: before a document is attached for the first time, changes in it
     * what the transform cannot deal with. */
    int (*tidy)(struct Doc *d);
    /* The operations of src, which follow each other and have led to the model as
     * it is, as fewer ones with the same effect. They belong together.
     * GE_TOOBIG: it cannot be told shorter. NULL: there is no need. */
    int (*squeeze)(void *model, DocEach each, void *src, DocPut put, void *ctx);
    /* An operation of a list goes: whether one behind it has to go, too. NULL:
     * all do. */
    int (*needs)(const u8 *gone, u16 gn, u8 gflags, const u8 *op, u16 n);
    /* The part of the document that it is about, in the words of the user. */
    void (*about)(void *model, const u8 *op, u16 n, char *buf, u16 size);
    /* The identifiers that a full operation has made are in no grant any more. */
    void (*used)(void *model, const u8 *op, u16 n);
    /* Server: looks an operation through once, so that the functions above are
     * called only where they have something to do: DOC_LOOK_*, or GE_FORMAT, also
     * for one that is not bare. NULL: nothing is known. */
    int (*look)(const u8 *op, u16 n);
    /* DocType.checksum in steps of about `most` characters. *at and *sum are 0 before
     * the first; GE_BUSY: there is more, GE_OK: *sum is it. Nothing may change the
     * model between two. NULL: it is quick, or there is nothing like that. */
    int (*sum_some)(void *model, u32 *at, u32 *sum, u16 most);
} DocCo;
#define DOC_LOOK_WORDS 1    /* words() */
#define DOC_LOOK_MODEL 2    /* whole() and clash() */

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
    /* The two above; NULL: the type has nothing like that. */
    const DocNames *names;
    DocJoin join;
    const DocSteps *steps;  /* NULL: saved in one go */
    /* For documents that several people change at a time; NULL: not yet. */
    DocTransform transform;
    /* Full operation -> bare. Text: keeps the ranges of section 1.5.4. */
    int (*bare)(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen);
    /* The same number for all replicas of a document that are equal. It leaves
     * out what may differ between them (section 6.3). */
    u32 (*checksum)(void *model);
    u8 whole_steps;         /* 1: a batch never ends inside an undo step */
    const DocCo *co;        /* NULL: it cannot be attached to a server */
} DocType;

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
#define DOC_KEEP 0x10       /* untitled: a crash leaves it for doc_unsaved_list */
#define DOC_MADE 0x20       /* with that: DocType.create gives it contents that
                             * it does not give every time */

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
#define DOC_DROPPED_OLD 2   /* or another version of the program wrote it */
    u8 completed;           /* the last session ended before the file held what
                             * it had saved; it has been restored to that, and
                             * recovered_ops changes came after it */
    u32 recovered_ops;      /* operations replayed */
    DocLockInfo lock;
} DocOpenInfo;

typedef struct Doc Doc;

/* ---- progress ----
 * Called during work in the foreground that may take longer than a second:
 * `what` is one of these, and permille how far it is; then once with 1000,
 * when it is over. Nonzero: the user wants it to stop. The function may show a box
 * and read keys, but must not run commands or idle work. */
#define DOC_P_SAVE 1        /* completing the file: stopping does no harm */
#define DOC_P_REPLAY 2      /* recovering work: GE_CANCEL from doc_open */
#define DOC_P_VERSION 3     /* reading a version: GE_CANCEL */
#define DOC_P_SHRINK 4      /* making the journal smaller */
#define DOC_P_OPEN 5        /* reading the file: GE_CANCEL from doc_open */
#define DOC_P_RESYNC 6      /* taking back what a server refused: it cannot be
                             * stopped */
#define DOC_P_MERGE 7       /* looking what goes together after being away:
                             * stopping leaves all as it is */
#define DOC_P_JOIN 8        /* and doing it: it cannot be stopped */
typedef int (*DocProgress)(int what, u16 permille);
void doc_progress_set(DocProgress fn);      /* NULL: none, as in batch */

/* ---- trouble ----
 * Called when something that the service does by itself has failed, so in the
 * middle of the user's typing: the function shows a line of text, and never a
 * box that would take his keys. */
#define DOC_T_JOURNAL 1     /* the journal cannot be written: what is changed
                             * now would be lost with the power. Repeated
                             * every 10 s. Changes are taken as long as the
                             * buffer has room for them (1 KB), then doc_apply
                             * fails. GE_OK: it can be written again */
#define DOC_T_FILE 2        /* the file of a save point cannot be written:
                             * doc_save_error() */
typedef void (*DocTrouble)(Doc *d, int what, int status);
void doc_trouble_set(DocTrouble fn);        /* NULL: none, as in batch */
/* Why the journal could not be written when that was tried last, or GE_OK: if
 * doc_apply fails then, the user has been told. */
int doc_keep_error(const Doc *d);

/* Opens (or with DOC_CREATE and a path that does not exist, creates in
 * memory) a document. path NULL with DOC_CREATE gives an untitled document,
 * which doc_save_as() gives a name; with DOC_KEEP its journal is kept in the
 * settings directory until then, else there is one for undo only. info may be
 * NULL.
 * Errors: GE_NOTFOUND, GE_FORMAT, GE_VERSION, GE_NOMEM (does not fit: the
 * document is refused), GE_IO, GE_PERM. A document that is locked, by
 * another session or by another Doc of this process, opens read-only
 * (locked_by_other, then lock.mine tells them apart). A read-only document
 * takes no lock and creates no file, but is as it was saved last even if the
 * file is not complete yet (doc_save_begin). A stale lock file (DOS) is taken
 * over silently. */
int doc_open(Doc **out, const DocType *type, const char *path, int flags,
             DocOpenInfo *info);
/* Closes without saving: removes the lock; removes the journal's pending
 * entries only if the document is unmodified (otherwise they stay for
 * recovery, as after a crash -- use doc_discard to drop them). */
void doc_close(Doc *d);
/* ---- documents that were never saved ----
 * What a crash left of documents opened with DOC_KEEP. doc_open() with the path
 * of one gives it back, untitled and modified; GE_LOCKED if another session has
 * it. It is gone when it is saved under a name, discarded, or dropped here.
 * There are at most DOC_UNSAVED_MAX, those in use included: if a new document
 * finds no place the oldest that was left goes. */
#define DOC_UNSAVED_MAX 16
#define DOC_UNSAVED_NAME 16
typedef struct DocUnsaved {
    char name[DOC_UNSAVED_NAME];    /* its extension is that of the type */
    u32 time;                       /* of the last change, as OsStat.mtime */
    u32 ops;                        /* changes */
} DocUnsaved;
/* Lists at most max of them, the newest first, and returns how many; list NULL:
 * only counts them, which is quicker. Those of living sessions are left out. */
int doc_unsaved_list(DocUnsaved *list, int max);
/* The path for doc_open(). */
int doc_unsaved_path(char *buf, u16 size, const char *name);
/* Removes one for good. GE_LOCKED: a session has it. */
int doc_unsaved_drop(const char *name);

/* ---- the remote back end (docrem.h) ----
 * Is told of documents that have a link file beside them (os_path_sidecar(), 'k') and
 * are open for writing. NULL, as in every program without the link code: nobody is, and
 * nothing looks for one. */
typedef struct DocRemote {
    void (*opened)(Doc *d);     /* at the end of doc_open() */
    /* Before it closes; only of those with doc_share(). drop: doc_discard(). */
    void (*closing)(Doc *d, int drop);
} DocRemote;
void doc_remote_set(const DocRemote *r);

/* Reads a document as it was saved last, without a Doc: the model is the
 * caller's. For export and the like; DocType.load would read the file alone,
 * which may not be complete yet. */
int doc_read(void **model, const DocType *type, const char *path);
/* Drops unsaved changes on disk too (the user answered "don't save"). */
void doc_discard(Doc *d);

void *doc_model(Doc *d);
const DocType *doc_type(const Doc *d);
const char *doc_path(const Doc *d);     /* "" for an untitled document */
int doc_read_only(const Doc *d);
int doc_modified(const Doc *d);         /* differs from the saved file */
u32 doc_revision(const Doc *d);         /* operations applied, ever */
/* The link of a shared document in a word (docrem.h), or 0: it is an ordinary one. */
int doc_share(const Doc *d);
/* Another number when doc_share(), doc_saving(), doc_modified(), doc_read_only(), whether
 * it has a path or whether there is a doc_save_error() has changed: for a module, which shows
 * that, to look at in idle time and after each key. Never 255. */
u8 doc_state(const Doc *d);
#define DOC_R_SHARED 1      /* all that the user did is at the server */
#define DOC_R_SENDING 2     /* something has been under way for 2 s */
#define DOC_R_JOINING 3     /* what the others did is coming */
#define DOC_R_OFFLINE 4     /* no link: he works on his copy */
#define DOC_R_READING 5     /* he may only read */
#define DOC_R_COPY 6        /* it is not tied to the server any more */

/* ---- changing ---- */
#define DOC_JOIN 0x01       /* same undo step as the previous operation */
#define DOC_NOUNDO 0x02     /* not part of undo history (housekeeping) */
#define DOC_DERIVED 0x04    /* a fix-up that follows from another operation: it
                             * loses every tie against one that is not. Journals
                             * of attached documents have it as 0x10 */

/* Origin of an operation, for listeners. */
#define DOC_FROM_LOCAL 0
#define DOC_FROM_UNDO 1
#define DOC_FROM_REDO 2
#define DOC_FROM_REPLAY 3   /* journal recovery, before the document shows */
#define DOC_FROM_REMOTE 4   /* another author: doclink.h */

/* Applies a bare (or full) operation: completes it, applies it to the
 * model, appends it to the journal buffer, records it for undo, and tells
 * the listeners. GE_PERM on a read-only document. On any error the model
 * is unchanged. An operation of more than 4,096 bytes in full takes 8 KB of
 * memory for the time of the call: GE_NOMEM. Up to that none is needed, but
 * for what the model takes; only the inverse of a change of attributes may be
 * that much longer. Undo and redo are the same. */
int doc_apply(Doc *d, const u8 *op, u16 n, int flags);
/* Undo / redo one step (a run of operations joined with DOC_JOIN).
 * GE_NOTFOUND when there is nothing to undo or redo. Undo is unlimited
 * back to the last time the document was opened, bounded by memory for the
 * index (documented in gj.md). */
int doc_undo(Doc *d);
int doc_redo(Doc *d);
/* Takes back the last step, which the editor that made it finds to be wrong: like
 * doc_undo(), but the user cannot have it again with redo. */
int doc_cancel(Doc *d);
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

/* ---- saving ----
 * doc_save() returns when the file is written. doc_save_begin() returns when
 * the document is safe on the disk, in the old file and the journal together,
 * which takes 0.1 s; the file is rewritten by doc_idle() (DR-18). Until then
 * programs that read the file themselves see its old contents, while
 * doc_open() gives the document as saved, in every mode and session.
 *
 * To use it a module gives its DocType `steps`, calls doc_save_begin() for its
 * Save command, calls doc_idle() from its idle work as long as that returns 1,
 * shows doc_saving() in the status line and doc_save_error() when it is no
 * longer GE_OK, and calls doc_finish() before it closes a document. */

/* Writes the model to its file (through a temporary file and a rename),
 * then marks the journal: the document is unmodified. */
int doc_save(Doc *d);
/* The quick save. The document counts as saved. Where that is not possible
 * (the type has no steps, there is no journal or no file yet, no memory) it
 * is doc_save(). */
int doc_save_begin(Doc *d);
/* For who saves by itself after every change, when the user pauses. Like
 * doc_save_begin(), but he is never made to wait for a whole file: GE_BUSY
 * while that of the save before is being written, GE_NOMEM or another error if
 * there can be no save point and the file is not a small one; the changes stay
 * in the journal, and the call can be made again. GE_OK also if nothing has
 * changed. */
int doc_save_auto(Doc *d);
/* 1 while the file still has to be written for a doc_save_begin(). */
int doc_saving(const Doc *d);
/* Why it could not be written, until that is tried again; else GE_OK. The
 * document is safe all the same, but for GE_LOCKED: someone else has taken
 * the document over, and it counts as modified again. */
int doc_save_error(const Doc *d);
/* Completes the file now, with progress. GE_CANCEL: the user pressed Esc; the
 * file is completed later, at the latest when it is opened again. doc_close
 * and doc_discard do this too, but cannot tell of an error. */
int doc_finish(Doc *d);
/* The same for all documents that are open: before a command that may read
 * any file. The first error. */
int doc_finish_all(void);

/* ---- for who reads or copies files himself ----
 * The file of a document may be older than what was saved: for some seconds
 * after doc_save_begin(), and after a crash until the document is opened. */

/* The types of the modules, which are in use: the service completes documents
 * of these types without them. Each at most once; the first 8. */
void doc_type_add(const DocType *type);
/* Called when a document has a type not known so far: it calls doc_type_add for
 * those of all modules. */
void doc_types_set(void (*fn)(void));
/* Whether the file at path is what was saved last: GE_OK; GE_LOCKED: another
 * session has the document open and has not completed the file; GE_BUSY: a
 * crash left it so. One that is open here counts as complete, since it will be.
 * Mostly it reads 33 bytes of the journal, and the whole
 * document only after a crash. */
int doc_check(const char *path);
/* Sees to it that it is: completes the file if the document is open here, or
 * was left by a crash. Unsaved work of that session stays in the journal. DOS:
 * also puts a file in place that a power failure left without its name.
 * GE_LOCKED: as above. GE_BUSY: the document's type is not known here.
 * GE_PERM: the file or its directory cannot be written. Or another error. */
int doc_settle(const char *path);
/* The same in slices, for one document at a time. 1: call again when no key
 * waits; GE_BUSY: call again after some time; GE_UNSUPPORTED: its type is not
 * known; else as doc_settle. */
int doc_settle_slice(const char *path);
/* Gives up what doc_settle_slice has begun; the file is completed. */
void doc_settle_stop(void);
/* The name of a file with the contents that were saved last, for reading. 0:
 * that is path itself, which doc_settle has completed. 1: the document could not
 * be completed, and buf names a copy that the caller removes. Or an error. */
int doc_as_saved(const char *path, char *buf, u16 size);
/* DOS: path was found in a directory. If it is what a power failure left of a
 * document while that was saved, puts the document in place and returns 1. */
int doc_mend_beside(const char *path);
/* Gives the document a (new) path: takes the lock there, saves, starts a
 * fresh journal there and releases the old lock. GE_LOCKED if the target
 * is held by someone else. */
int doc_save_as(Doc *d, const char *path);
/* Writes the model to a stream without touching file, lock or journal
 * (exports, batch mode, quick view). */
int doc_write(Doc *d, IoWr *w, int crlf);

/* Call from the event loop about four times a second and when idle: writes the
 * journal buffer to the file and forces it to disk if anything is pending.
 * Cheap when nothing is. now is os_ticks(). */
void doc_tick(Doc *d, u32 now);
/* Idle work: at most one slice of writing the file, a recovery snapshot, or
 * a smaller journal. 1: there is more, call again when no key waits. 0:
 * nothing to do now. It looks by itself whether the user pauses, and costs
 * next to nothing if there is nothing to do. If a module does not call it,
 * doc_tick() does, once a tick. */
int doc_idle(Doc *d);
/* Asked before work that nobody waits for: recovery files, shrinking, and the file
 * of doc_save_auto(). While it returns 0 that work waits; the journal does not.
 * NULL: it never waits. */
extern int (*doc_rest_hook)(void);
/* Forces the journal out now (before starting a long job, on suspend). */
int doc_flush(Doc *d);
/* Who writes the journal. ASKED: doc_tick() neither writes nor forces it (saving
 * still does, and so does a full buffer); the caller does that with
 * doc_journal_write() and doc_flush(). For a server, which writes what it has done
 * before it tells anybody. */
#define DOC_JOURNAL_SELF 0
#define DOC_JOURNAL_ASKED 1
void doc_journal_mode(Doc *d, int mode);
/* Hands what is buffered to the system, without forcing it to the disk. */
int doc_journal_write(Doc *d);

/* ---- history (SY-6) ----
 * The journal is the history: each save is a version, and going back from the
 * file on disk to a version means undoing the operations after it. Nothing
 * here is needed to open or save a document; if the journal is lost or
 * damaged only versions are.
 *
 * It is bounded: a journal longer than the limit is made smaller in idle time
 * after the document was opened, and the oldest versions go; what was done
 * since then is kept until the next time. One of four times the limit is made
 * smaller when the document is closed. */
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
/* Bytes the journal may keep; 0: nothing, it goes when the document is closed.
 * By default 64 KB, which hold some ten thousand changes. Not saved anywhere:
 * the module does that, and calls this after opening. */
void doc_history_limit(Doc *d, u32 bytes);
/* The limit of documents opened from now on, and which versions stay when a
 * journal is made smaller: keep(now, kept, time) says whether one saved at
 * `time` does, if the last that stayed was saved at `kept` (0: none). Those
 * with a label and the newest stay in any case. NULL: all of them. */
#define DOC_HISTORY_POLICY 1
typedef int (*DocKeep)(u32 now, u32 kept, u32 time);
void doc_history_policy(u32 bytes, DocKeep keep);

/* Lists the versions of a document, also of one opened read-only; none is no
 * error. Saves without changes since the version before are left out. The
 * list is good until the document is saved or closed; there is no idle work
 * for the document while it is open. */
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
/* Gives fn() every operation from version number i to the document as it is
 * now, in full form and in their order, with who made it ("?" if that is not
 * known) and when; and, with op NULL, the time of each version where it was
 * saved. Ends with the first error of fn. For a document opened read-only it
 * goes to the last state its file had. */
typedef int (*DocHistFn)(void *ctx, const u8 *op, u16 n, const char *author,
                         u32 time);
int doc_hist_ops(DocHist *h, u16 i, DocHistFn fn, void *ctx);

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
