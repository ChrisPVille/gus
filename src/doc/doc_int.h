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

#define JRF_JOIN 0x01
#define JRF_UNDO 0x02
#define JRF_REDO 0x04
#define JRF_NOUNDO 0x08

#define JR_BUF 1024         /* write buffer of one journal */
#define JR_NAME_MAX 32      /* type name in the header, with NUL */
#define JR_HOLDER 104       /* bytes for the line that names the holder */
#define JR_HEAD_MAX (6 + JR_NAME_MAX + 2 + JR_HOLDER)
/* Largest entry body (kind .. payload) and its CRC. */
#define JR_BODY_MAX (DOC_OP_MAX + 32)

typedef struct Journal {
    OsFile f;               /* -1: there is no journal */
    u32 size;               /* good bytes in the file */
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
#define JR_ID 12            /* bytes of it in an entry */
#define JR_ID1 8            /* in version 1: size and CRC-32 */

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
/* Next entry; body holds JR_BODY_MAX bytes. GE_EOF at the limit, GE_FORMAT
 * at a damaged or cut-off entry. */
int jr_next(JrReader *jr, u8 *body, JrEntry *e);
/* The same, but takes the CRC of an OP for granted, and gives only its kind
 * and place. For counting: quick. */
int jr_skim(JrReader *jr, u8 *body, JrEntry *e);

/* Copies bytes [off, end) of file src to the current position of dst. */
int jr_copy(OsFile src, u32 off, u32 end, OsFile dst);
/* Cuts an open journal to its first len bytes, on disk too; the buffer is
 * dropped. */
int jr_cut(Journal *j, u32 len);
/* Copies the first size bytes of an open journal to the aside file. */
int jr_keep_aside(const Journal *j, u32 size, const char *jpath);
/* Name of a helper file beside a journal: 'o' the journal set aside, 's' the
 * recovery snapshot, 't' the document file being written. On DOS such a name
 * can be that of another file of the user. */
int jr_alt_path(char *buf, u16 size, const char *jpath, char which);

/* ---- documents ---- */
#define DOC_LISTEN_MAX 8
#define UNDO_MIN 256        /* steps the index has room for at first */
#define UNDO_MAX 8000       /* and at most */
#define POS_NONE 0xFFFFU
#define SIDE_OPS 1000       /* unsaved operations a recovery has to replay
                             * before a recovery snapshot is worth writing */

struct Doc {
    Doc *next;              /* list of open documents */
    const DocType *type;
    void *model;
    char path[GUS_PATH_MAX];
    char jpath[GUS_PATH_MAX];
    u8 read_only;
    u8 batch;               /* DOC_NOJOURNAL */
    u8 nofile;              /* the document's file does not exist yet */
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
    int names_done;         /* so many are in the journal after the last
                             * SNAPSHOT or RECOVER */
    u32 snap_end;           /* offset after the SNAPSHOT of the file on disk */
    u32 ops_since;          /* OP entries after it */
    u32 side_ops;           /* ops_since at the last recovery snapshot, or at
                             * the last attempt to write one */
    u8 side;                /* there is a recovery snapshot, and it is ours */
    u32 sess_start;         /* offset where this session's entries start */
    /* undo index: offsets of the first OP of each step */
    MemH undo;
    u16 undo_cap, undo_count;
    u16 undo_pos;           /* steps before it can be undone, others redone */
    u16 save_pos;           /* undo_pos at the last save; POS_NONE: that
                             * state cannot be reached by undo or redo */
    /* listeners */
    struct { DocListener fn; void *ctx; } listener[DOC_LISTEN_MAX];
    u8 listeners;
    i8 notifying;           /* index of the listener being called */
};

extern Doc *doc_list;
#define JR_WINDOW 512
/* Scratch for one operation or file transfer at a time: there while a Doc is,
 * so that no save fails for want of it. */
typedef struct DocBufs {
    /* io first, so that it starts at a multiple of 4 as the block does:
     * the checksum and the copies take long words only from there (at
     * offset 522 a save of 224 KB took 12 M cycles longer). The others at
     * even addresses: copying to an odd one takes the 68010 several times
     * as long. */
    u8 io[8192];            /* the disk takes 1 KB pieces twice as long */
    u32 win_off;            /* the part of a journal read last for undo */
    OsFile win_f;           /* -1: none */
    u16 win_len;
    u8 win[JR_WINDOW];
    u8 op[JR_BODY_MAX];     /* an entry read back, or an inverse */
    u8 full[DOC_OP_MAX];    /* the full operation being applied */
} DocBufs;
extern DocBufs *doc_bufs;
#define doc_iobuf doc_bufs->io
#define doc_opbuf doc_bufs->op
#define doc_opfull doc_bufs->full
/* For what works on a journal without a Doc. */
int doc_bufs_get(void);     /* GE_OK or GE_NOMEM */
void doc_bufs_put(void);

/* A Doc without a model, a file or a journal. */
Doc *doc_alloc(const DocType *type);
/* Reads the model from a file; describes the file unless id is NULL. */
int doc_load_model(Doc *d, const char *path, FileId *id);
int doc_same_file(const FileId *x, const FileId *y);
void doc_get_id(const JrEntry *e, FileId *id);
/* Gives a name the number it had when the operations were made. */
int doc_set_word(Doc *d, const JrEntry *e);

/* ---- history (dochist.c) ---- */
#define HIST_MAX 65536UL
/* Makes the journal of a document that is being closed, unmodified, and
 * whose entries are all in the file, smaller than its limit. Afterwards the
 * journal at jpath is another file, or gone, and d->j may be closed only. On an
 * error it stays as it is. */
void doc_prune(Doc *d);

/* Forgets a document as a crash would: memory and handles are released, the
 * journal buffer is lost, no file is touched. For tests. */
void doc_abandon(Doc *d);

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

typedef struct LkGot {
    OsFile f;               /* the journal, open and locked; DOS: -1 */
    u32 size;               /* its size */
    u8 empty;               /* it has no entries; DOS: 0 */
    DocLockInfo info;       /* the holder: we, or who is in the way */
} LkGot;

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
