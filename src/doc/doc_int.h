/* doc_int.h -- private to gusdoc (and its tests): the Doc structure, the
 * journal file layer and the lock file layer. Formats: docs/formats/gj.md. */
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

/* Starts reading entries at offset off, through doc_iobuf. */
int jr_rd_open(JrReader *jr, OsFile f, u32 off, u32 limit);
/* The same over n bytes of memory that were read from offset off. */
void jr_rd_mem(JrReader *jr, const u8 *p, u16 n, u32 off);
/* The same over the entries [off, limit) of an open journal for undo, which
 * asks for short neighbouring ranges: they come from a window kept in
 * memory, mostly without a system call. */
int jr_rd_near(JrReader *jr, const Journal *j, u32 off, u32 limit);
/* Reads the header (a reader opened at offset 0): the type name goes to
 * type[JR_NAME_MAX]. GE_FORMAT or GE_VERSION if it is not a journal. */
int jr_rd_header(JrReader *jr, char *type);
/* Next entry; body holds JR_BODY_MAX bytes. GE_EOF at the limit, GE_FORMAT
 * at a damaged or cut-off entry. */
int jr_next(JrReader *jr, u8 *body, JrEntry *e);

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
    OsFile lock_f;          /* our lock file while it is still empty, or -1 */
    u32 lock_time;          /* time field of our lock file */
    u32 rev;
    u32 author;             /* our index in the journal, 0: none yet */
    u32 clock;              /* os_time at the last tick */
    u32 tick;               /* os_ticks at the last tick */
    /* journal */
    Journal j;
    u8 later;               /* it is still to be created, for the file `file`:
                             * 1 at the first pause or operation, 2 only then,
                             * as creating it has failed */
    u8 lock_new;            /* the lock was not forced to disk yet */
    FileId file;
    const DocNames *names;  /* NULL: the type has none */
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
/* Scratch for one file transfer at a time. At an even address: copying to an
 * odd one takes the 68010 several times as long. */
extern union DocIo {
    u32 align;
    u8 b[8192];             /* the disk takes 1 KB pieces twice as long */
} doc_io;
#define doc_iobuf doc_io.b
extern u8 doc_opbuf[JR_BODY_MAX];   /* scratch entry body */

/* Forgets a document as a crash would: memory and handles are released, the
 * journal buffer is lost, no file is touched. For tests. */
void doc_abandon(Doc *d);

/* ---- locks ---- */
/* As doc_lock_query; *owner gets the open document of this process that
 * holds the lock, or NULL. */
int lk_query(const char *path, DocLockInfo *info, Doc **owner);
/* Takes the lock of path, replacing a stale one. GE_LOCKED if it is held;
 * *info describes the holder (us, on success). */
int lk_take(const char *path, DocLockInfo *info, OsFile *keep);
/* With keep != NULL lk_take only creates the file, which already keeps others
 * out, and leaves it open in *keep, for d->lock_f. This writes what is in it
 * and closes it; if that fails, lock_f stays for another try. Writing takes
 * 30 ms on the 68010. */
void lk_finish(Doc *d);
/* Forces the lock file to disk. */
void lk_sync(const char *path);
/* Removes the lock file if it is still the one we wrote at that time. */
void lk_release(const char *path, u32 time);

#endif
