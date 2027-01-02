/* doc_int.h -- private to gusdoc (and its tests): the Doc structure, the
 * journal file layer and the locks. Formats: docs/formats/gj.md. */
#ifndef DOC_INT_H
#define DOC_INT_H

#include "gusdoc.h"
#include "gusmem.h"
#include "gusos.h"

/* ---- journal file ---- */
#define JR_AUTHOR 1
#define JR_SNAPSHOT 2
#define JR_OP 3
#define JR_NAME 4
#define JR_RECOVER 5
#define JR_WORD 6
#define JR_POINT 7
#define JR_SERVER 8         /* version 4: JRS_* and varints */

#define JRF_JOIN 0x01
#define JRF_UNDO 0x02
#define JRF_REDO 0x04
#define JRF_NOUNDO 0x08
#define JRF_DERIVED 0x10    /* these two: version 4 */
#define JRF_REMOTE 0x20

/* What a SERVER entry begins with. */
#define JRS_REV 1           /* rev: the operations up to the next SERVER entry are
                             * the server's revision rev. At the end of the journal
                             * nobody knows whether all of it is there: as if it
                             * were not, doc_open() cuts it */
#define JRS_ACK 2           /* seq rev: batch seq of ours is revision rev */
#define JRS_SENT 3          /* seq: what we did since the last 2, 3, 4 is sent as
                             * that; seq back: only what is more than `back` bytes
                             * before this entry */
#define JRS_CLEAN 4         /* rev, seq: the state here is exactly revision rev;
                             * seq: the last batch of ours that the server has.
                             * Left out: no later one than the last 3 says */
#define JRS_DETACHED 5      /* or 1: and what follows is after a new start; or 2:
                             * it is not to go on with the server */
#define JRS_BACK 6          /* rev: the operations up to the next SERVER entry
                             * take back what came after the last JRS_CLEAN, last
                             * first. Without that entry it is cut, too */
#define JRS_BATCH 7         /* client seq rev; only in the journal of a server:
                             * the batch before it is complete */
#define JRS_MERGE 8         /* from here on ours is put together with the others',
                             * up to */
#define JRS_DONE 9          /* here. Without this, all from the one before on
                             * counts as not written: doc_open() cuts it */
#define JRS_MAX 16          /* bytes of a payload */

#define JR_BUF 1024         /* write buffer of one journal */
#define JR_NAME_MAX 32      /* type name in the header, with NUL */
#define JR_HOLDER 104       /* bytes for the line that names the holder */
#define JR_HEAD_MAX (6 + JR_NAME_MAX + 2 + JR_HOLDER)
/* Largest entry body (kind .. payload) and its CRC. */
#define JR_BODY_MAX (DOC_OP_MAX + 32)

typedef struct Journal {
    OsFile f;               /* -1: there is no journal */
    u32 size;               /* good bytes in the file */
    u8 shared;              /* it is, or is to become, one of version 4 */
    u16 len;                /* bytes in buf that follow them */
    u8 unsynced;            /* written since the last os_sync */
    /* For the flush policy of doc_tick. Reading the clock costs a system
     * call, 1 ms on the 68010: entries take the time of the first tick that
     * finds them. */
    u8 fresh;               /* entries were appended since the last tick */
    u8 wr_timed, sy_timed;  /* the two times below are valid */
    u32 last;               /* when a tick last found new entries */
    u32 wr_since;           /* when it found the first one still in buf */
    u32 sy_since;           /* and the first one not forced to disk */
    u8 buf[JR_BUF];
} Journal;

typedef struct JrHead {
    char type[JR_NAME_MAX];
    u16 holder;             /* offset of the holder line; 0: a journal of
                             * version 1 or 2, which has none */
    u16 len;                /* of the whole header */
    u8 shared;              /* version 4 */
} JrHead;

typedef struct JrEntry {
    u8 kind, flags;
    u32 rev, time, author;
    const u8 *data;         /* payload, inside the caller's buffer */
    u16 n;
    u32 off, end;           /* file offsets: first byte, one past the last */
} JrEntry;

typedef struct JrReader {
    IoRd r;
    u32 base;               /* file offset where r started */
    u32 limit;              /* file offset to stop at */
} JrReader;

/* What a journal remembers of a file: with the size and the checksum
 * (GusSum) nearly every change of it shows. */
typedef struct FileId {
    u32 size, a, b;
} FileId;
#define JR_ID 12            /* bytes of it in an entry; if there are more the
                             * state lies before the entry: see JrState */
#define JR_STATE_MAX (JR_ID + 10)
#define JR_ID1 8            /* in version 1: size and CRC-32 */

/* The state that a file has which a SNAPSHOT or RECOVER entry describes. */
typedef struct JrState {
    FileId id;
    u32 at;                 /* offset in the journal; that of the entry's end
                             * if the state is the present one */
    u32 ops;                /* OP entries between it and the entry */
} JrState;

/* Takes such an entry apart. 0: it is one of version 1, or damaged. */
int jr_get_state(const JrEntry *e, JrState *s);

extern u32 jr_syncs;        /* calls of os_sync for journals, for tests */

/* Composes a header in b[JR_HEAD_MAX] and returns its length. holder NULL:
 * nobody. */
u16 jr_head_put(u8 *b, const char *type, const DocLockInfo *holder);
/* Reads the header at the start of the n bytes at b, which are the first
 * JR_HEAD_MAX of the file or all there are. GE_FORMAT or GE_VERSION if it is
 * not a journal. */
int jr_head_get(const u8 *b, u16 n, JrHead *h);

/* Creates (or empties) a journal file and buffers its header. mode: extra
 * os_open flags. */
int jr_create(Journal *j, const char *path, const char *type, int mode);
/* Appends an entry to the buffer; writes the buffer only when the entry does
 * not fit. On an error nothing was appended. */
int jr_append(Journal *j, int kind, int flags, u32 rev, u32 time, u32 author,
              const u8 *data, u16 n);
int jr_write(Journal *j);   /* buffer -> file */
int jr_sync(Journal *j);    /* buffer -> file -> disk, if anything is pending */
void jr_close(Journal *j);  /* does not write the buffer */
/* The same, and removes the file if path still names it. */
void jr_drop(Journal *j, const char *path);
/* Makes the open file an empty journal, without a moment in which it has no
 * header, let alone does not exist: its lock goes on. */
int jr_restart(Journal *j, const char *type, const DocLockInfo *holder);
/* Makes it a journal of version 4, which may have entries for shared documents:
 * nine bytes of its header change at once, on disk too. GE_VERSION: it is older
 * than version 3. */
int jr_share(Journal *j);
/* Appends a SERVER entry with n numbers. */
int jr_server(Journal *j, u32 rev, u32 time, u32 author, int what, int n, u32 a,
              u32 b, u32 c);

/* Starts reading entries at offset off, through doc_iobuf. */
int jr_rd_open(JrReader *jr, OsFile f, u32 off, u32 limit);
/* The same over n bytes of memory that were read from offset off. */
void jr_rd_mem(JrReader *jr, const u8 *p, u16 n, u32 off);
/* The same over the entries [off, limit) of an open journal for undo, which
 * asks for short neighbouring ranges: they come from a window kept in
 * memory, mostly without a system call. */
int jr_rd_near(JrReader *jr, const Journal *j, u32 off, u32 limit);
/* Reads the header (a reader opened at offset 0). GE_FORMAT or GE_VERSION if
 * it is not a journal. */
int jr_rd_header(JrReader *jr, JrHead *h);
/* Next entry, in doc_opbuf, which may move for it. GE_EOF at the limit,
 * GE_FORMAT at a damaged or cut-off entry, GE_NOMEM if it is long and there is
 * no memory for it: that says nothing about the journal. */
int jr_next(JrReader *jr, JrEntry *e);
/* The same, but an operation that is too long for doc_opbuf comes without its
 * data (n is 0): it needs no memory. */
int jr_brief(JrReader *jr, JrEntry *e);
/* As jr_brief, but takes the CRC of an OP or SERVER entry for granted, and gives
 * only its kind and place. For counting: quick. */
int jr_skim(JrReader *jr, JrEntry *e);
/* The next entry; an operation is passed over as by jr_skim(). */
int jr_pass(JrReader *jr, JrEntry *e);

/* Finds the next SNAPSHOT of the present state at or after offset *off: where
 * to go on behind damage. GE_NOTFOUND. */
int jr_resync(OsFile f, u32 *off, u32 end);

/* Copies bytes [off, end) of file src to the current position of dst. */
int jr_copy(OsFile src, u32 off, u32 end, OsFile dst);
/* Cuts an open journal to its first len bytes, on disk too; the buffer is
 * dropped. */
int jr_cut(Journal *j, u32 len);
/* What was read may have changed: the window of jr_rd_near is given up. */
void jr_forget(void);
/* Copies the first size bytes of an open journal to the aside file. */
int jr_keep_aside(const Journal *j, u32 size, const char *jpath);
/* Whether a journal of `end` bytes ends with a SNAPSHOT of the state there, as
 * every cleanly closed one does. */
int jr_tail(OsFile f, u32 end, JrEntry *e, JrState *st);
/* Name of a helper file beside a journal: 'o' the journal set aside, 's' the
 * recovery snapshot, 't' the document file being written (on DOS: see
 * doc_letters). On DOS such a name can be that of another file of the user. */
int jr_alt_path(char *buf, u16 size, const char *jpath, char which);

typedef struct LkGot LkGot;

/* ---- documents ---- */
#define DOC_LISTEN_MAX 8
#define UNDO_MIN 256        /* steps the index has room for at first */
#define UNDO_MAX 8000       /* and at most */
#define POS_NONE 0xFFFFU
#define SIDE_OPS 1000       /* unsaved operations a recovery has to replay
                             * before a recovery snapshot is worth writing */

extern u16 doc_side_ops;    /* that; tests make it less */

struct Doc {
    Doc *next;              /* list of open documents */
    const DocType *type;
    void *model;
    char path[GUS_PATH_MAX];
    char jpath[GUS_PATH_MAX];
    u8 read_only;
    u8 batch;               /* DOC_NOJOURNAL */
    u8 nofile;              /* the document's file does not exist yet */
    u8 stray;               /* it was never saved: path is one in the settings
                             * directory, which the user does not see */
    u8 made;                /* and it began with what the type's create() gave
                             * it then: only a recovery snapshot has that */
    u8 locked;              /* we hold the lock of path */
    u8 brk;                 /* the next operation starts an undo step */
    u32 lock_time;          /* when we took the lock */
    u32 rev;
    u32 author;             /* our index in the journal, 0: none yet */
    u32 clock;              /* os_time at the last tick */
    u32 tick;               /* os_ticks at the last tick */
    /* journal */
    Journal j;
    u8 later;               /* it has no entries yet; the first operation
                             * writes those that every journal begins with,
                             * for the file `file`. On DOS the journal does
                             * not even exist (j.f < 0): 1 = create it at the
                             * first pause, 2 = that has failed */
    u8 lock_new;            /* DOS: the lock file was not forced to disk */
    FileId file;
    u32 hist_max;           /* bytes a journal may have when it is closed */
    u32 names_at;           /* where the first of them lies, 0: there is none */
    int names_done;         /* so many are in the journal after the last
                             * SNAPSHOT or RECOVER */
    u32 snap_end;           /* offset of the state of the file on disk: that
                             * after its SNAPSHOT, but if */
    u8 snap_apart;          /* is set, the SNAPSHOT comes later */
    u32 ops_since;          /* OP entries after snap_end */
    u32 side_ops;           /* ops_since at the last recovery snapshot, or at
                             * the last attempt to write one */
    u8 side;                /* there is a recovery snapshot, and it is ours */
    u32 sess_start;         /* offset where this session's entries start */
    /* saving in two stages, docsave.c */
    u32 point;              /* offset after the last POINT if the file is not
                             * complete, else 0 */
    u32 point_ops;          /* ops_since there */
    u32 point_rev;
    u32 point_since;        /* when a tick first saw it, if */
    u8 point_timed;         /* is set */
    u8 again;               /* save points since the file was complete */
    u8 leisure;             /* the last save was doc_save_auto: nobody waits
                             * for the file */
    u8 stuck;               /* the point lies too far back for idle time */
    u8 paused;              /* the last tick found that the user pauses */
    u8 asked;               /* DOC_JOURNAL_ASKED */
    u8 overdue;             /* do not wait for that any more */
    u8 ticked;              /* no doc_idle since the last tick */
    u8 work;                /* there may be something for doc_idle */
    u8 lists;               /* open DocHists: idle work has to wait */
    u8 shrunk;              /* the journal was looked at for its size */
    int save_err;           /* why the file could not be written */
    u32 err_at;             /* when a tick first saw that, 0: not yet */
    int keep_err;           /* why the journal could not be written last */
    u32 told_at;            /* when a tick last told the user of that */
    char temp, back;        /* DOS: the last letter of the names of the file
                             * being written and of the old one until the new
                             * one is in place; 0: not chosen */
    u8 ticking;             /* doc_tick is called for it */
    struct DocJob *job;     /* the file being written, or NULL */
    struct DocTake *take;   /* what to undo for it, or NULL */
    struct DocShrink *shrink;   /* the smaller journal, or NULL */
    /* undo index: offsets of the first OP of each step */
    MemH undo;
    u16 undo_cap, undo_count;
    u16 undo_pos;           /* steps before it can be undone, others redone */
    u16 save_pos;           /* undo_pos at the last save; POS_NONE: that
                             * state cannot be reached by undo or redo */
    struct DocLink *link;   /* attached to a server (doclink.h), or NULL */
    u8 served;              /* by this process (docserv.c): the journal is the
                             * history of record, and nothing in it moves */
    u8 share;               /* DOC_R_*: kept by docrem.c */
    /* listeners */
    struct { DocListener fn; void *ctx; } listener[DOC_LISTEN_MAX];
    u8 listeners;
    i8 notifying;           /* index of the listener being called */
    struct DocPres *pres;   /* colleagues (docpres.h), or NULL: nobody is there */
};

extern Doc *doc_list;
extern u32 (*doc_clock)(void);  /* the time of changes and versions; for tests */
#define JR_WINDOW 512
/* An entry with an operation as long as DocTake can hold fits, and with any that
 * Write makes of a key or a piece of a selection. */
#define OP_SMALL (4096 + 32)
/* Scratch for one operation or file transfer at a time: there while a Doc is,
 * so that no save fails for want of it.
 *
 * Files and the full operation share a buffer, as they are never in use at the
 * same time:
 *   - A full operation is there from DocType.complete or .invert to the end of
 *     perform(), or while the inverse of one is applied. Neither reads or writes
 *     a file through io on the way: the journal is written from its own buffer,
 *     a job from its own, and doc_busy keeps listeners from all that does.
 *   - Whoever reads a journal through io has the entry in `op` before he needs
 *     `full`, and seeks again for the next; or applies it from `op`.
 *   - Models are loaded and saved by DocType.load and .save, which know no Doc
 *     and so apply nothing. */
typedef struct DocBufs {
    /* io first, so that it starts at a multiple of 4 as the block does:
     * the checksum and the copies take long words only from there (at
     * offset 522 a save of 224 KB took 12 M cycles longer). The others at
     * even addresses: copying to an odd one takes the 68010 several times
     * as long. */
    union {
        u8 io[8192];        /* the disk takes 1 KB pieces twice as long */
        u8 full[DOC_OP_MAX];    /* the full operation being applied */
    } u;
    u8 *op;                 /* an entry read back, or an inverse: `small`, or */
    u16 op_size;            /* a block of JR_BODY_MAX bytes while one is longer */
    u16 win_len;
    u32 win_off;            /* the part of a journal read last for undo */
    OsFile win_f;           /* -1: none */
    u8 win[JR_WINDOW];
    u8 small[OP_SMALL];
} DocBufs;
extern DocBufs *doc_bufs;
#define doc_iobuf doc_bufs->u.io
#define doc_opfull doc_bufs->u.full
#define doc_opbuf doc_bufs->op
/* For what works on a journal without a Doc. */
int doc_bufs_get(void);     /* GE_OK, GE_NOMEM, or GE_BUSY for a listener */
void doc_bufs_put(void);
/* Makes doc_opbuf JR_BODY_MAX bytes long; what was in it is lost. GE_NOMEM: it is
 * as it was. */
int doc_op_grow(void);
/* Gives that memory back. At the end of whatever may have read a long entry,
 * when nothing points into doc_opbuf any more. */
void doc_op_shrink(void);
/* Where doc_invert puts the inverse. */
#define IN_FULL 0           /* doc_opfull */
#define IN_OP 1             /* doc_opbuf, which may move for it */
/* DocType.invert into one of the buffers; *out: which. */
int doc_invert(const Doc *d, const u8 *op, u16 n, int in, u8 **out, u16 *len);

/* ---- gusdoc.c, for the other files ---- */
/* A Doc without a model, a file or a journal. */
Doc *doc_alloc(const DocType *type);
/* Reads the model from a file; describes the file unless id is NULL. */
int doc_load_model(Doc *d, const char *path, FileId *id);
/* Describes a file. */
int doc_file_id(const char *path, FileId *id);
int doc_same_file(const FileId *x, const FileId *y);
/* Gives a name the number it had when the operations were made. */
int doc_set_word(Doc *d, const JrEntry *e);
struct DocSrvFrom;
extern const struct DocSrvFrom *doc_from;   /* doc_srv_load() is at work */
/* Applies the OP entries of [off, end) of the journal f to the model, and
 * counts them in *done. expect: how many there will be, for the progress. On
 * an entry the model refuses *stop is its offset. */
int doc_replay(Doc *d, OsFile f, u32 off, u32 end, u32 expect, int what,
               u32 *done, u32 *stop);
u32 doc_journal_end(const Doc *d);
/* The saved state can no longer be reached by undo or redo. */
void doc_lose_saved(Doc *d);
int doc_undo_init(Doc *d);
/* The undo steps lie elsewhere in the journal now. */
void doc_undo_shift(Doc *d, u32 from, u32 to);
int doc_need_journal(Doc *d);
int doc_put_author(Doc *d, u32 index);
/* Appends a SNAPSHOT or RECOVER for a file with the state at offset `at`, ops
 * operations ago; 0: the present one. */
int doc_put_state(Doc *d, int kind, const FileId *id, u32 at, u32 ops);
/* Notes that the file on disk now is the current revision. */
int doc_put_snapshot(Doc *d, const FileId *id);
void doc_finish_journal(Doc *d, int drop);
void doc_set_locked(Doc *d, const LkGot *got);
void doc_unlock(Doc *d);
void doc_notify(Doc *d, const u8 *op, u16 n, int origin);
void doc_undo_clear(Doc *d);
void doc_drop_model(Doc *d);
/* Undoes the operations [from, to) of the journal j in the model of v, last
 * first (dochist.c). what: for the progress, 0: none. */
int doc_go_back(Doc *v, const Journal *j, u32 from, u32 to, int what);
/* An operation is being applied. */
extern u8 doc_busy;
typedef struct DocDone {
    u16 len;                /* of the full operation, which is in doc_opfull
                             * until something else is done; 0: nothing had to
                             * change */
    u32 off;                /* where its journal entry begins */
} DocDone;
/* doc_apply for who knows what goes into the journal: JRF_*, the author's
 * index, or 0 for ours. */
int doc_apply_as(Doc *d, const u8 *op, u16 n, int jflags, int origin,
                 u32 author, DocDone *done);
/* Takes back all operations of [from, to) in the journal, last first, whoever
 * made them, by performing their inverses with JRF_NOUNDO. what: DOC_P_* for the
 * progress, which the caller ends if it is another than DOC_P_RESYNC. */
int doc_take_back(Doc *d, u32 from, u32 to, int what);
/* Writes an AUTHOR entry for somebody. */
int doc_put_name(Doc *d, u32 index, const char *name);
#define SAY_OPS 400         /* so many take the 68010 a second */
/* Tells the user how far it is; 0: go on. doc_say_end after the last. */
int doc_say(int what, u32 done, u32 all);
void doc_say_end(void);

/* ---- saving (docsave.c) ---- */
/* The operations that were applied since the state a job writes: joined
 * where that is possible, or a slice would take too long. */
#define TAKE_BYTES 4096U
#define TAKE_OPS 8
#define STEP_BYTES 2048U    /* formatted in a slice */
typedef struct DocTake {
    u8 data[TAKE_BYTES];
    u16 used;               /* bytes of it */
    u16 at[TAKE_OPS];       /* where each begins, an even place, */
    u16 len[TAKE_OPS];      /* and how long it is */
    u8 n;
} DocTake;

#define JOB_FILE 1          /* the document's file, as of the save point */
#define JOB_SIDE 2          /* the recovery snapshot */
/* How far a job is. */
#define JS_OPEN 0
#define JS_STEP 1
#define JS_SYNC 2
#define JS_MARK 3
#define JS_RENAME 4
typedef struct DocJob {
    u8 io[8192];            /* first: at a multiple of 4, see DocBufs */
    u32 state[DOC_STEP_BYTES / 4];
    IoWr w;
    void *model;            /* what is written: that of the document, or of
                             * a copy as it was at the save point */
    FileId id;              /* of what was written */
    OsFile f;
    u32 at, ops, rev;       /* the state it writes: offset in the journal,
                             * ops_since, revision */
    u32 mark;               /* snap_end when the file has its name, */
    u32 mark_ops;           /* and ops_since there */
    u8 apart;               /* snap_apart then */
    u8 kind, step;          /* JOB_, JS_ */
    u8 begun;               /* DocSteps.begin was called */
} DocJob;

/* Before an operation of n bytes is applied: sees to it that doc_take_add has
 * room for it, or that there is no d->take any more. in: IN_*, the buffer that is
 * overwritten; the operation may lie in the other one. */
void doc_take_room(Doc *d, u16 n, int in);
void doc_take_add(Doc *d, const u8 *op, u16 n);
/* Gives up what is being written; the temporary file goes. */
void doc_job_drop(Doc *d);
/* Frees the memory for it, as a crash would: no file is touched. */
void doc_job_free(Doc *d);
/* Gives up whatever idle work is under way: it is out of date. */
void doc_stop_slices(Doc *d);
/* The next slice of whatever is to do: see doc_idle. */
int doc_slice(Doc *d);
/* Begins a recovery snapshot, or writes it if that cannot be done in steps. */
void doc_side_begin(Doc *d);
/* The model of a document being closed is what it was at the save point d->point
 * or, if that is 0, does not matter; what came later is cut from the journal,
 * and the file completed. */
void doc_settle_point(Doc *d, int drop);
/* Path of the recovery snapshot. On DOS the name may belong to a file of the
 * user, even to the document itself: GE_EXISTS, and there is none. */
int doc_side_path(const Doc *d, char *buf, u16 size);
void doc_drop_side(Doc *d);
/* The last letters that the names of the temporary file and of the old one
 * can have on DOS: the first whose name is free. */
#define DOC_TEMPS "T$01234"
#define DOC_BACKS "B~56789"
/* Finds such letters for the document at path. *back may be 0: there is none.
 * GE_EXISTS: the user has files with all of the names. */
int doc_letters(const char *path, const char *jpath, char *temp, char *back);
/* Path of the temporary file of an open document, whose letters are chosen if
 * they are not yet. */
int doc_temp_path(Doc *d, char *buf, u16 size);
/* Gives the complete file tmp the document's name. DOS cannot do that in one
 * step: the old file gets the name with the letter back (0: it is deleted),
 * the new one its own, and the old one goes. On an error the old file is in
 * place, and tmp is gone if it is. */
int doc_replace(const char *tmp, const char *path, const char *jpath,
                char back);
/* For tests: called after each of these steps but the last. */
extern void (*doc_power)(int place);
/* Tells the user of trouble; see doc_trouble_set. */
void doc_tell(Doc *d, int what, int status);

/* ---- what a crash or another session leaves (docmend.c) ---- */
/* DOS: a power failure in doc_replace leaves a document without its file.
 * Puts it in place, the new one if it is complete, else the old one; nonzero
 * if it did. strict: only if the old one is there under the name that the
 * journal gives, so that nobody can have renamed the file by hand. */
int doc_mend(const char *path, const char *jpath, const char *type,
             int strict);
/* DOS: the document is in place, its file is like id: removes the old one if
 * that is still there. */
void doc_tidy(const char *path, const char *jpath, const FileId *id);
/* The document at path is about to be opened: doc_settle_slice gives it up. */
void doc_settle_yield(const char *path);

/* ---- history (dochist.c) ---- */
#define HIST_MAX 65536UL
extern u32 doc_hist_bytes;   /* the limit of new documents */
#define HIST_OVER 4         /* times the limit: made smaller at closing */
/* Whether the journal should be made smaller now that nothing else is to do;
 * asked once a session. */
int doc_shrink_due(Doc *d);
/* One slice of it: GE_BUSY, GE_OK or an error. Begins it if there is none. to:
 * the entries from there on are copied as they are; 0: from the start of the
 * session on, whose undo steps lie there. */
int doc_shrink_slice(Doc *d, u32 to);
void doc_shrink_drop(Doc *d);
void doc_shrink_free(Doc *d);   /* its memory, as doc_job_free */
/* All of it, for a document that is being closed, unmodified, and whose
 * entries are all in the file. On an error the journal stays as it is. */
void doc_prune(Doc *d);

/* Forgets a document as a crash would: memory and handles are released, the
 * journal buffer is lost, no file is touched. For tests. */
void doc_abandon(Doc *d);

/* ---- documents that were never saved (docstray.c) ---- */
/* The size of the file in the first SNAPSHOT of a document with Doc.made. */
#define MADE_SIZE 0xFFFFFFFFUL
/* Gives a new document without a name its place in the settings directory. On an
 * error it has none. */
int doc_stray_begin(Doc *d);
/* Whether path is such a place. */
int doc_is_stray(const char *path);

/* ---- locks ----
 * doclock.c has what both systems share. On Unix (doclock_unix.c) the lock is
 * that of the system on the open journal; on DOS (doclock_dos.c) it is a file
 * of its own. */

/* Who we are, now. */
void lk_identity(DocLockInfo *me);
/* The holder line, with its line feed; returns the length. */
u16 lk_line(char *buf, u16 size, const DocLockInfo *info);
/* Reads such a line. If it is none *info says "?" and the result is 0. */
int lk_parse(const char *line, DocLockInfo *info);
/* Whether info describes this machine. */
int lk_same_host(const DocLockInfo *info);

struct LkGot {
    OsFile f;               /* the journal, open and locked; DOS: -1 */
    u32 size;               /* its size */
    u8 empty;               /* it has no entries; DOS: 0 */
    DocLockInfo info;       /* the holder: we, or who is in the way */
};

/* Takes the lock of the document at path, whose journal is jpath, and leaves
 * our name in it. like describes the document's file (NULL: there is none);
 * a new journal is as private. GE_LOCKED: someone else, or another Doc of
 * this process, holds it. GE_PERM, GE_UNSUPPORTED: there can be no journal
 * here that is ours to write. Nothing is left behind on an error. */
int lk_take(const char *path, const char *jpath, const char *type,
            const OsStat *like, LkGot *got);
/* Gives back what lk_take got, if it was not used. */
void lk_undo(const char *path, const char *jpath, LkGot *got);
/* Whether d holds the lock of the document at path (journal jpath). */
int lk_held(const Doc *d, const char *path, const char *jpath);
/* DOS: removes the lock file if it is still the one we wrote at that time.
 * Unix: nothing, closing the journal has done it. */
void lk_release(const char *path, u32 time);
/* DOS: forces the lock file to disk. */
void lk_sync(const char *path);

#endif
