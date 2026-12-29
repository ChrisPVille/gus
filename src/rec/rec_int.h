/* rec_int.h -- private to gusrec and its tests: the record set in memory,
 * sort keys, operations.
 *
 * A record is kept as the bytes of its line in the file without "@id" and the
 * tab after it: columns separated by tabs, with \t, \n and \\ for a tab, a
 * line feed and a backslash in a value. What a record holds that this program
 * does not understand stays.
 *
 * Records lie in chunks, which are blocks of two kinds:
 *
 *   read      pieces of the file as they were read, whole lines. A record is
 *             where it is in its line. Nothing is added to such a chunk;
 *   written   4 KB (or one record that is longer), for what was changed since:
 *             u16 no, u16 len, bytes, '\n', each record at an even offset; no
 *             is REC_NONE for a hole.
 *
 * So opening a file copies nothing, and saving it copies long pieces. In both
 * a byte of 13 or less follows the last one of a record (REC_ENDS). A changed
 * record is written to a new place. When memory is short, or a good part of
 * a chunk is waste, its records are moved together.
 *
 * Slots, by record number, say where a record is; they lie in pages. In a set
 * that was just read they are made in idle time, by looking for the lines
 * (recload.c): until then the set has a `scan`, and only the records below
 * `top` are known. Whoever needs them all calls rec_all(). */
#ifndef REC_INT_H
#define REC_INT_H

#include "gusrec.h"
#include "gusmem.h"
#include "guscore.h"

/* ================= the set ================= */

typedef struct RecBuf {         /* text in one fixed block, with a NUL */
    char *p;                    /* NULL while empty */
    u16 len, cap;
} RecBuf;
#define REC_BUF_MAX 32000U
int rec_buf_add(RecBuf *b, const char *s, u16 n);
/* Replaces n bytes at `at`. On GE_NOMEM or GE_TOOBIG nothing changes. */
int rec_buf_put(RecBuf *b, u16 at, u16 n, const char *s, u16 k);
void rec_buf_free(RecBuf *b);

typedef struct RecSlot {
    u32 id;                     /* 0: free, then off is the next free one */
    MemH h;
    u16 off, len;               /* of the first byte; bytes */
} RecSlot;
#define REC_ID_NEW 0xFFFFFFFFUL /* gets an id when all are known */
#define REC_PAGE_BITS 9
#define REC_PAGE (1U << REC_PAGE_BITS)
#define REC_PAGES 16            /* enough for REC_MAX */

typedef struct RecChunk {
    MemH next;
    u16 cap;                    /* size of the block */
    u16 first;                  /* here they begin, */
    u16 used;                   /* up to here there are records and holes */
    u16 dead;                   /* bytes in holes */
    u16 lo, hi;                 /* read: records lo .. hi - 1 were in it, in
                                 * this order; written: lo is REC_NONE */
} RecChunk;
#define REC_CHUNK 4096U
#define REC_HEAD 4U
/* Whether c ends a column, if it is not one of the odd bytes below ' ' that a
 * value may have. */
#define REC_ENDS(c) ((c) <= '\r')

typedef struct RecScan RecScan;

struct RecSet {
    RecSet *self;               /* for calls that finish the scan of a const
                                 * set */
    RecBuf head;                /* header lines but for %gus, %rev, %next */
    RecBuf tail;                /* lines nobody understands */
    RecField *field;
    u8 nfields;
    u8 nlead;                   /* the first fields, so many, are the order
                                 * of the file; 0: other fields are */
    u8 lined;                   /* record numbers go up in that order */
    u8 crlf;                    /* read chunks have CR LF, */
    u8 plain;                   /* all of them, and the ids that are valid */
    u8 told;                    /* the user knows about err */
    RecSort sort;               /* the order of the file */
    u32 rev, next;              /* next: id for a new record */
    MemH page[REC_PAGES];
    u16 top;                    /* numbers below were used */
    u16 count;
    u16 guess;                  /* about so many records, during the scan */
    u16 free;                   /* first free slot, REC_NONE */
    MemH chunk;                 /* first of all: the one being filled */
    RecScan *scan;              /* lines not looked at yet, or NULL */
    int err;                    /* why the scan failed: the set must not be
                                 * changed or saved */
    RecView *views;
};

#ifdef __GNUC__
#define REC_APART __attribute__((noinline))     /* has registers of its own */
#else
#define REC_APART
#endif

/* ================= reading (recload.c) ================= */

extern u16 rec_piece;           /* bytes read at once, for tests */
extern u16 rec_lazy;            /* larger files are scanned later */
/* Looks at the next n lines. Returns 1 if there are more. */
int rec_scan(RecSet *s, u16 n);
/* Finishes the scan. GE_OK, or the error the set has. */
int rec_all(const RecSet *s);
void rec_scan_free(RecSet *s);
/* Digits of an id. */
u16 rec_digits(u32 id);

/* ================= records ================= */

void rec_slot(const RecSet *s, RecNo no, RecSlot *t);
void rec_slot_put(RecSet *s, RecNo no, const RecSlot *t);
/* A free number (its slot still says so), REC_NONE without memory. */
RecNo rec_number(RecSet *s);
/* Fills the slot of a number got so; drops a record with its slot. */
void rec_enter(RecSet *s, RecNo no, const RecSlot *t);
void rec_drop(RecSet *s, RecNo no);

/* rec_find() among the records that are known. */
RecNo rec_look(const RecSet *s, u32 id);

/* rec_lock() and rec_col() are in gusrec.h. The byte at the end given to
 * rec_col() must be one of REC_ENDS; it returns the end if there are fewer
 * columns. */
/* Stores a record of n bytes under a number; t gets its place. */
int rec_put(RecSet *s, RecNo no, const u8 *p, u16 n, RecSlot *t);
/* Replaces a column of a record. */
int rec_put_col(RecSet *s, RecNo no, int f, const u8 *p, u16 n);
/* Exchanges two columns of all records. */
int rec_swap_cols(RecSet *s, int a, int b);
/* An empty chunk in front of the others, with room for n bytes. */
int rec_chunk_new(RecSet *s, u16 n);
/* Marks the place of a record as a hole. */
void rec_hole(const RecSlot *t);
/* A chunk is read, not written. */
#define REC_IS_READ(c) ((c)->lo != REC_NONE)

/* Stored form of a text and back. rec_encode returns the length; if it is
 * more than size, only size bytes were written. */
u16 rec_encode(const char *text, int memo, u8 *out, u16 size);
u16 rec_decode(const u8 *p, u16 n, char *buf, u16 size);

/* ================= the header (rechead.c) ================= */

/* Reads the fields and the order from the header lines. */
int rec_head_parse(RecSet *s);
/* Adds the lines of a schema that the header lacks. */
int rec_head_merge(RecSet *s, const char *schema);
/* The line after `%key ` in the header or in a schema; returns its value and
 * length, NULL if there is none. */
const char *rec_head_find(const char *head, const char *key, u16 *n);
/* Changes the line of a key; n = 0 removes it. */
int rec_head_set(RecSet *s, const char *key, const char *value, u16 n);
/* Definition line i, after "%field "; NULL if there are no more. */
const char *rec_head_def(const RecSet *s, int i, u16 *n);
/* Replaces definition i, adds one at the end, removes it (n = 0). */
int rec_head_def_set(RecSet *s, int i, const char *def, u16 n);
/* 1 if a definition can be read. */
int rec_def_ok(const char *def, u16 n);

/* ================= order ================= */

/* Words w, w + 1, ... of the sort key of a record, `count` in one go. Records
 * are in the order of their words; the one after those of the fields is
 * `last`, the id if it is 0. */
void rec_key_words(const RecSet *s, const RecSort *o, RecNo no, u16 w,
                   u32 *out, u16 count, u32 last);
/* Compares two records. */
int rec_cmp(const RecSet *s, const RecSort *o, RecNo a, RecNo b);
/* Record b of a file against record a before it, by the leading fields: 1 if
 * it comes later, 0 if they are the same and the ids decide, -1 if it comes
 * earlier or that takes more than a look at the bytes. */
int rec_in_line(const RecSet *s, const u8 *a, const u8 *b);
/* Letters without regard to capitals. */
#define REC_FOLD(c) ((u8)((u8)((c) - 'A') < 26 ? (c) + 32 : (c)))
/* The text of a test as records hold it, in small letters. */
#define REC_NEEDLE (2 * sizeof(((RecTest *)0)->text))
typedef struct RecNeedle {
    u8 text[REC_NEEDLE];
    u8 n;
    u8 rare;                    /* the place of its rarest letter, */
    u8 mask;                    /* 0x20 if it has a capital, */
    u32 want, low;              /* and both four times */
} RecNeedle;
void rec_needle(const RecTest *t, RecNeedle *k);
int rec_match(const RecSet *s, const RecTest *t, const RecNeedle *k, RecNo no);
extern u16 rec_looked;          /* rec_match() adds the bytes it looked at */

/* ================= views (recview.c) ================= */

/* Before a change: makes room for one more row in all views. */
int rec_views_reserve(RecSet *s);
void rec_views_added(RecSet *s, RecNo no);
void rec_views_dropped(RecSet *s, RecNo no);
void rec_views_changed(RecSet *s, RecNo no, int f);     /* field f */
/* The fields or all records may have changed. */
void rec_views_reset(RecSet *s);
/* The scan has found more records, or all of them. */
void rec_views_grown(RecSet *s);
void rec_views_ready(RecSet *s);
/* Frees what is there only to save time. Returns 0 if there is nothing. */
int rec_views_trim(RecSet *s);
/* A view in the order of the file that is ready, or NULL. */
const RecView *rec_view_filed(const RecSet *s);
/* The number in place i of the order, filter or not. */
RecNo rec_view_all(const RecView *v, u16 i);

/* ================= operations (recop.c) =================
 * All numbers are varints. A text is its length and its bytes.
 *
 *   'A' id bytes               add a record
 *   'D' id [bytes]             delete; the full form has what it deletes
 *   's' id field new           set a column, bare
 *   'S' id field old new       the same, full
 *   'p' key new, 'P' key old new       header line %key; empty: none
 *   'f' i new,   'F' i old new         definition of field i; old empty: the
 *                                      field is added at the end, new empty:
 *                                      the last field is removed
 */
#define REC_OP_HEAD 16          /* bytes an operation needs besides texts */

/* rec_num_parse for bytes as stored. */
int rec_num_of(int type, const char *args, const u8 *p, u16 n, i32 *v);

struct RecDraft {
    const RecSet *set;
    u32 id;                     /* 0: a new record */
    u16 len;
    u8 data[REC_SIZE_MAX + 1];  /* and one of REC_ENDS */
};
int rec_draft_put(RecDraft *r, int f, const u8 *p, u16 n);

#endif
