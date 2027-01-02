/* tx_int.h -- shared inside gustext: the text store's directory, the parser
 * and writer of operation components, and small helpers for the file formats.
 *
 * STORE LAYOUT
 * The text is cut into chunks of 1 or more characters, each in one handle
 * block of at most TX_CHUNK bytes (see txstore.c). The directory has two
 * levels: `top`, one block of TxPage records, and one block of TxEnt records
 * per page. Both levels carry character and mark counts, so a position or a
 * paragraph is found by adding up a few dozen numbers. The cursor `c`
 * remembers the chunk used last; it is always valid.
 *
 * MEMORY
 * Changes happen in two steps. Reserving (tx_res_*) may fail but leaves the
 * content alone: it enlarges blocks and puts spare ones into the pools. The
 * change itself (tx_raw_*) then takes memory only from there and does not
 * fail. That is how every operation is all-or-nothing without an undo.
 */
#ifndef TX_INT_H
#define TX_INT_H

#include "gustext.h"
#include "gusmem.h"

/* ---- directory (txdir.c) ---- */
#define TX_PAGE_ENTS 64     /* chunks per directory page */

typedef struct TxEnt {      /* one chunk */
    MemH h;
    u16 chars;
    u16 marks;              /* paragraph marks among them */
} TxEnt;

typedef struct TxPage {     /* one directory page and its totals */
    u32 chars;
    u32 marks;
    MemH h;
    u16 n;                  /* entries in use */
} TxPage;

typedef struct TxCur {
    u16 pg, ix;             /* page number, entry in it */
    MemH ph;                /* block and entry count of the page */
    u16 pn;
    u32 pstart, ppara;      /* characters and marks before the page */
    u32 start, para;        /* characters and marks before the chunk */
    MemH h;                 /* the chunk's entry */
    u16 chars, marks;       /* may be newer than the directory, */
    u8 dirty;               /* which is then brought up to date later */
    u16 size;               /* bytes of the block, 0 = not looked up yet */
    u16 moff, mcnt;         /* mcnt marks lie before offset moff */
} TxCur;

struct TxStore {
    struct TxStore *self;   /* reading moves the cursor of a const text */
    u32 len;
    u32 marks;
    MemH top;
    u16 npages, cap;        /* pages in use, records top has room for */
    MemH pool, pgpool;      /* reserved blocks, linked by their first word */
    u8 untidy;              /* blocks may be too small or too large */
    u8 high;                /* there may be characters above 127, */
    u32 high_at;            /* and the last one seen was about here */
    TxCur c;
};

int tx_dir_new(TxStore *t, MemH first);     /* first: chunk of one mark */
void tx_dir_free(TxStore *t);
/* A copy, block by block. fn as for tx_doc_copy. */
int tx_store_copy(TxStore **out, const TxStore *from,
                  int (*fn)(u16 permille));
/* Puts the cursor on the chunk holding position pos (< len). */
void tx_seek(TxStore *t, u32 pos);
/* Puts the cursor on the chunk holding mark number k (< marks). */
void tx_seek_mark(TxStore *t, u32 k);
/* Changes the counts of the cursor's chunk and of the text. The directory
 * follows when the cursor moves, or at tx_cur_flush. */
void tx_cur_set(TxStore *t, u16 chars, u16 marks);
void tx_cur_flush(TxStore *t);
/* Makes sure tx_dir_add can add one entry next to the cursor. */
int tx_dir_room(TxStore *t);
/* Adds a chunk before or after the cursor and moves the cursor to it. */
void tx_dir_add(TxStore *t, int after, MemH h, u16 chars, u16 marks);
/* Takes the cursor's chunk out and returns its block. */
MemH tx_dir_remove(TxStore *t);
/* Adds a block to a pool; takes one (or a fresh one if the pool is empty,
 * 0 if there is no memory); frees a pool. */
int tx_pool_fill(MemH *pool, u16 size);
MemH tx_pool_take(MemH *pool, u16 size);
void tx_pool_free(MemH *pool);
/* Gives top room for `more` further pages. */
int tx_top_room(TxStore *t, u16 more);

/* ---- two-step changes (txstore.c) ---- */
typedef struct TxRes {
    MemH h;                 /* chunk being added up, 0 = none */
    u16 chars;
    u32 need;               /* bytes it must take in */
    u16 small, big;         /* blocks its small and big changes may cost */
    u16 dsmall;             /* bytes of its small changes */
    u16 pg, pn, pgnew;      /* its page, entries there, entries to come */
    u16 blocks, pages;      /* totals to put into the pools */
    int rc;
} TxRes;

/* Announce the changes in ascending order of position, as positions of the
 * text before any of them; then tx_res_end allocates. When it fails nothing
 * is held and the text is as before. */
void tx_res_begin(TxRes *r);
void tx_res_insert(TxStore *t, TxRes *r, u32 pos, u16 n);
void tx_res_attr(TxStore *t, TxRes *r, u32 pos, u32 n, u16 mask, u16 value,
                 int on_marks);
int tx_res_end(TxStore *t, TxRes *r);
/* The changes. Arguments must be valid. An error means a wrong reservation. */
int tx_raw_insert(TxStore *t, u32 pos, const u8 *text, u16 n, u16 attr);
void tx_raw_delete(TxStore *t, u32 pos, u32 n);     /* may set untidy */
int tx_raw_attr(TxStore *t, u32 pos, u32 n, u16 mask, u16 value,
                int on_marks);
/* Joins small chunks and trims blocks in the range; frees the pools. */
void tx_tidy(TxStore *t, u32 pos, u32 n);
void tx_settle(TxStore *t);

/* ---- operation components (txop.c) ---- */
typedef struct TxScan {
    const u8 *p, *end;
} TxScan;

typedef struct TxComp {
    u8 tag;                 /* as encoded, TXO_* */
    u8 kind;                /* the same without the full-form bit */
    u32 n;                  /* characters inserted or walked over */
    u16 attr;               /* insert */
    u16 mask, value;        /* attr, pattr */
    const u8 *data;         /* inserted text, recorded runs, property value */
    u16 size;               /* bytes at data */
    const u8 *key, *old;    /* prop; cmt: old, and the id in attr */
    u16 klen, olen;
    u32 at[4];              /* anchor: from, to, old from, old to */
} TxComp;

/* Reads the next component: 1, 0 at the end, or a GE_* code. */
int tx_comp_next(TxScan *s, TxComp *c);
/* Reads one varint of at most `max`: 1 or 0. */
int tx_scan_num(TxScan *s, u32 *v, u32 max);

/* ---- names and properties (txdoc.c) ---- */
#define TX_KEY_MAX 15       /* characters of a property key or style name */
#define TX_VALUE_MAX 255
#define TX_PROPS_MAX 64

/* Nonzero if the n bytes at s are a style name or property key:
 * [a-z0-9_-]{1,15}. */
int tx_name_ok(const u8 *s, u16 n);

typedef struct TxProp {
    struct TxProp *next;    /* while prepared, not yet in the document */
    u8 gone;                /* removed; keeps its place for an undo */
    char key[TX_KEY_MAX + 1];
    char value[1];          /* as long as needed */
} TxProp;

/* ---- comments (txcmt.c) ---- */
typedef struct TxBody {
    struct TxBody *next;    /* while prepared */
    u16 refs;               /* comments that have it */
    char s[2];              /* author, NUL, text, NUL */
} TxBody;

typedef struct TxCmt {
    u32 from, to, time;
    TxBody *body;
    u16 id, parent;
    u8 flags;
    u8 mark;                /* for record_anchors */
} TxCmt;

/* Whether a record has no range of its own. */
#define TX_REPLY(x) ((x)->parent != 0 && !((x)->flags & TXC_SUG))

#define TX_NEAR 64
#define TX_FAR 0x7FFFFFFFUL /* behind every text */

/* Typing must not cost more for every comment there is. So the positions of
 * the anchors behind `lo` are not brought up to date while the changes stay in
 * the gap between two anchors: `add` is still to be added to them. And those
 * that touch the part of the text from w0 to w1 are listed. */
typedef struct TxCmts {     /* sorted by id */
    u16 n, cap;
    u16 nsug;               /* suggestions among them */
    u16 at;                 /* loading: the one to be described next */
    u32 lo, hi;             /* the gap; TX_FAR, 0: none. hi without add */
    u32 add;
    u32 w0, w1;             /* w1 0: no list */
    u16 hit[TX_NEAR];
    u8 nhit;
    u8 starts;              /* only starts of ranges are at hi, */
    u8 grows;               /* or ends of nothing but insertions suggested */
    TxCmt c[1];             /* cap of them, and behind them 2 * cap u16, */
} TxCmts;                   /* for tx_cmts_order */

#define TX_GRANTS 4
typedef struct TxImpl {
    char *user[TXS_MAX - TXS_USER];     /* names of the added styles */
    TxProp *prop[TX_PROPS_MAX];         /* in file order, removed ones too */
    u16 nuser, nprop;
    TxCmts *cmts;                       /* NULL: there never was one */
    u8 shared;                          /* tx_doc_share() */
    u8 granted;                         /* tx_cmt_grant_only() */
    u8 ngrants;
    struct { u16 at, n; } grant[TX_GRANTS]; /* numbers for new comments */
} TxImpl;
#define TX_IMPL(d) ((TxImpl *)(d)->impl)

/* Nonzero if the n bytes at p are a comment's value or empty. */
int tx_cmt_ok(const u8 *p, u16 n);
/* Takes such a value apart, except id and body: 1, or 0 if it is not good. */
int tx_cmt_decode(const u8 *p, u16 n, TxCmt *c, const u8 **author, u16 *na,
                  const u8 **text, u16 *nt);
/* Whether what a component inserts joins an insertion suggested before it. */
#define TX_JOINS(c) ((c)->attr & ((c)->data[0] == '\n' ? TXP_SUG_INS \
                                                        : TXA_SUG_INS))
/* Where the range of comment x ends up after the text changes of an
 * operation. */
void tx_cmt_map(const u8 *op, u16 n, const TxCmt *x, u32 *from, u32 *to);
/* What that does for one component: an end of a range when n characters at pos
 * go, and a range of something with these flags when n are put in there; joins:
 * TX_JOINS. */
u32 tx_cmt_moved(u32 x, u32 pos, u32 n);
void tx_cmt_widen(u8 flags, u32 *from, u32 *to, u32 pos, u32 n, int joins);
/* For applying a valid operation: gets the memory; then, after the text
 * changes, moves the ranges and, if changes != 0, sets comments. */
int tx_cmts_prepare(TxDoc *d, const u8 *op, u16 n, TxBody **list);
/* Brings all anchors up to date; needed before they are used directly. */
void tx_cmts_settle(TxCmts *t);
/* Sets `mark` in those of which a deletion in the operation, not yet applied,
 * takes an end that cannot be found again afterwards; in a shared document all
 * that a deletion touches. 0: there are none. The anchors are up to date if
 * there are. */
int tx_cmts_mark(const TxDoc *d, const u8 *op, u16 n);
/* Whether no anchor touches the n characters at pos; 0 also if not known. */
int tx_cmts_apart(const TxCmts *t, u32 pos, u32 n);
void tx_cmts_commit(TxDoc *d, const u8 *op, u16 n, int changes,
                    TxBody *list);
void tx_cmts_drop(TxBody *list);
void tx_cmts_free(TxDoc *d);
int tx_has_high(const char *s);     /* a character above 127 */
/* Gives d, which has no comments, the suggestions of `from`. */
int tx_cmts_copy(TxDoc *d, const TxDoc *from);
/* For loading: one end of a range, a comment (GE_EXISTS: there is one with
 * this id), and then the end. */
int tx_cmts_load_anchor(TxDoc *d, u16 id, int start, u32 pos);
int tx_cmts_load(TxDoc *d, const TxComment *c);
/* The same for the suggestion next in the table if it has the author and text
 * of one a few before it. `rest`: its line from the author on: SAME_CAP bytes
 * from the start of that line can be read. Returns what follows
 * the line, or NULL if it is not like that. */
#define SAME_CAP (TXC_AUTHOR_MAX + TXC_TEXT_MAX + 40)
const u8 *tx_cmts_load_same(TxDoc *d, u16 id, u16 parent, u32 time,
                            const u8 *rest);
/* The same for a suggestion of this kind; kind 0: the end of its range, of
 * whatever kind. Returns the kind, 0 if there is no such range or it is a
 * second one, or an error. */
int tx_cmts_load_sug(TxDoc *d, u16 id, int kind, u32 pos);
void tx_cmts_loaded(TxDoc *d);
/* The ends of all ranges in the order of the text, ends before starts: each
 * is twice the index of its comment, + 1 for an end. An empty range has only
 * a start, a void suggestion or a reply nothing. *n: how many. */
const u16 *tx_cmts_order(TxCmts *t, u16 *n, int void_too);

/* Begins the text of a suggestion in a file that has no text left, which is there
 * only for who takes a deletion back: in a shared document. */
#define TX_VOID '!'

/* ---- pieces of a text (txblame.c) ----
 * A text as it is now, told as pieces of an earlier one and what is new: for
 * tx_blame_op and tx_map_op. */
#define TX_PIECES 2048          /* at most so many: one block of 24 KB */
#define TX_NEW 0xFFFFFFFFUL
typedef struct TxPiece {
    u32 n;                      /* characters */
    u32 from;                   /* place in the earlier text, or TX_NEW */
    u16 tag;                    /* who made it; the map: attributes set since */
    u16 marks;                  /* the map: paragraph attributes set since */
} TxPiece;

typedef struct TxPieces {       /* zeros at first */
    TxPiece *p;                 /* mem_pfree */
    u16 n, cap;
    u16 i;                      /* one of them, or n, */
    u32 at;                     /* and where it starts */
} TxPieces;

/* Errors: GE_NOMEM; GE_TOOBIG, more than TX_PIECES; GE_RANGE, no such place. */
int tx_pieces_begin(TxPieces *l, u32 len);  /* one piece: all is as it was */
/* l->i is then the piece that pos is in, or the end. */
void tx_pieces_seek(TxPieces *l, u32 pos);
/* Makes a piece begin at pos, and l->i that piece, or the end. */
int tx_pieces_split(TxPieces *l, u32 pos);
/* Adds to a new piece with this tag that ends at pos, or makes one. */
int tx_pieces_insert(TxPieces *l, u32 pos, u32 n, u16 tag);
/* The n characters from pos on become k whole pieces, from l->i on. */
int tx_pieces_range(TxPieces *l, u32 pos, u32 n, u16 *k);
void tx_pieces_take(TxPieces *l, u16 i, u16 k);     /* takes out k from i on */
u32 tx_pieces_len(const TxPieces *l);

/* Builds the property changes of a valid operation, changing nothing; then
 * either puts them into the document or drops them. */
int tx_props_prepare(const TxDoc *d, const u8 *op, u16 n, TxProp **list);
void tx_props_commit(TxDoc *d, TxProp *list);
void tx_props_drop(TxProp *list);

#endif
