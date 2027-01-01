/* tx_fmt.h -- shared by the file formats and the search: fast byte scans, a
 * builder that fills a new text front to back, a walker that reads one, and
 * a line reader. */
#ifndef TX_FMT_H
#define TX_FMT_H

#include "tx_int.h"
#include "guscore.h"

/* The machines with 32-bit registers look at words of four bytes. The tests
 * are the same for each byte, so the byte order does not matter. */
#if UINT_MAX == 0xFFFFFFFFUL
#define TX_WORDS 1
/* Words are read at addresses that are a multiple of this. The 32-bit
 * machine, the 68010, is content with even ones. */
#define TX_ALIGN (sizeof(void *) == 4 ? 2U : 4U)
#endif

/* ---- bytes ---- */
/* First of LF, CR, '\\', '{', '}' in [p, end), or end. */
const u8 *tx_scan_mark(const u8 *p, const u8 *end);
/* First c in [p, end), or end. */
const u8 *tx_scan_byte(const u8 *p, const u8 *end, u8 c);
#ifdef TX_WORDS
#define TX_HITS 128         /* blocks with marks after which an index ends */
#ifdef GUS_SUM_DIRECT
#define TX_INDEX_SUMS 1
#else
#define TX_INDEX_SUMS 0
#endif
typedef struct TxIndex {
    const u8 *mark[16 * TX_HITS + 1];  /* what tx_scan_mark would find, then */
    const u8 *to;                   /* this, the end of what was looked at */
    u8 high;                        /* there is a byte above 0x9A, as every
                                     * character in UTF-8 has one */
} TxIndex;
/* Looks through up to `blocks` (> 0) times 16 bytes at p, a multiple of
 * TX_ALIGN. If TX_INDEX_SUMS is set they are also added to sum (NULL: not),
 * which must be at the start of a word: one pass then does the work of two. */
void tx_index(TxIndex *ix, const u8 *p, u16 blocks, GusSum *sum);
#endif
/* memcpy, which on the 68010 is slow if only one of the addresses is odd. */
void tx_copy(u8 *q, const u8 *p, u16 n);

/* ---- building ----
 * Characters are appended straight into fresh chunks, which costs little
 * more than copying them. Errors stick in rc; the calls after one do
 * nothing. One chunk stays locked until tx_bld_end or tx_bld_drop. */
typedef struct TxBld {
    TxDoc *d;
    MemH h;                 /* the chunk being filled, 0 = none */
    u8 *base;
    u8 *next;               /* where its next character goes */
    u16 *run;               /* its last run: length, attribute */
    u16 marks, runs;        /* in it */
    u16 left;               /* bytes it still takes */
    u16 attr;               /* of its last run */
    u8 begun;               /* a chunk was added to the text */
    int rc;
} TxBld;

#define TX_BLD_RUN 4U       /* bytes of a run */
int tx_bld_begin(TxBld *b);
/* Appends n characters without '\n'. */
void tx_bld_text(TxBld *b, const u8 *s, u16 n, u16 attr);
/* Ends the paragraph. */
void tx_bld_mark(TxBld *b, u16 pattr);
/* Characters appended so far. */
u32 tx_bld_pos(const TxBld *b);
/* Finishes the document (which gets an empty paragraph if it has none).
 * rc is the caller's own status: if it or the builder's is an error, the
 * document is freed and that error returned. */
int tx_bld_end(TxBld *b, int rc, TxDoc **out);

/* ---- walking ----
 * p, n, attr describe the characters from pos on that lie together in memory
 * and share an attribute word; paragraph marks are among them. The chunk
 * stays locked between calls: tx_walk_drop before using the text in any
 * other way. */
typedef struct TxWalk {
    TxStore *t;
    u32 pos;
    const u8 *p;
    u16 n, attr;
    MemH h;                 /* locked chunk, 0 = none */
    const u8 *base;
    u16 off, chars, gap, room;
    const u16 *run;         /* the run at pos: length, attribute */
    u16 left;               /* characters of it from off on */
    u32 clean, mark;        /* see tx_walk_pattr */
} TxWalk;

void tx_walk_begin(TxWalk *w, const TxStore *t);
/* Makes n > 0, or returns 0 at the end of the text. */
#define tx_walk_fill(w) ((w)->n > 0 || tx_walk_next(w))
int tx_walk_next(TxWalk *w);
/* Steps over k <= n characters. */
void tx_walk_take(TxWalk *w, u16 k);
void tx_walk_drop(TxWalk *w);
/* Where the first character above 127 from pos on is, or the length. */
u32 tx_find_high(const TxStore *t, u32 pos);
/* Attribute of the paragraph at pos (< len). Looking for its mark it finds out
 * as well that no character before `clean` is one of tx_scan_mark's, and that
 * the mark is at `mark`. */
u16 tx_walk_pattr(TxWalk *w);

/* ---- lines ----
 * Reads the next piece of a line, at most cap (>= 2) bytes, without its LF
 * or CR LF. Returns 1 if it ends the line, 0 if more may follow (then an
 * end of file in the next call only ends this line), GE_EOF if there is no further
 * line, or the stream's error. */
int tx_line_read(IoRd *r, u8 *buf, u16 cap, u16 *n);

/* io_write, quicker for the usual short pieces. */
void tx_put(IoWr *w, const u8 *s, u16 n);
/* Writes LF or CR LF. */
void tx_put_eol(IoWr *w, int crlf);

#endif
