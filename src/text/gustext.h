/* gustext.h -- ICD-5, the text model and its operations.
 *
 * MODEL
 * A rich text is a sequence of characters at positions 0 .. len-1. Each
 * character is one byte and carries a 16-bit attribute word. The byte '\n'
 * is a PARAGRAPH MARK: it ends a paragraph, and its attribute word holds
 * that paragraph's properties (style and flags) instead of character
 * attributes. The last character of every text is a paragraph mark that can
 * never be deleted, so an empty text has length 1. A document (TxDoc) is one
 * such text plus a table of style names and an ordered list of string
 * properties (the header lines of a .gw file).
 *
 * Tables are paragraphs of style TXS_TR / TXS_TH whose cells are separated
 * by '\t'. Footnotes, fields and unknown marks are runs of characters with
 * TXA_NOTE, TXA_FIELD or TXA_RAW set. Everything is therefore linear, and
 * one kind of operation (below) describes every edit, for undo, for the
 * journal and later for co-editing.
 *
 * STORAGE
 * Text lives in gusmem blocks of at most TX_CHUNK bytes with a directory
 * over them, so no object exceeds 32 KB and an edit touches one or two
 * chunks. Costs: insert/delete/read are O(TX_CHUNK) plus a scan of the
 * directory (len / TX_CHUNK entries, with a one-entry cache for locality).
 * Nothing copies the document. All functions keep at most 2 blocks locked
 * and leave none locked on return.
 */
#ifndef GUSTEXT_H
#define GUSTEXT_H

#include "gus.h"
#include "gusio.h"

/* ---- character attributes (not on '\n') ---- */
#define TXA_BOLD 0x0001
#define TXA_ITALIC 0x0002
#define TXA_UNDER 0x0004
#define TXA_SUPER 0x0008
#define TXA_SUB 0x0010
#define TXA_MONO 0x0020
#define TXA_STRIKE 0x0040
#define TXA_SUG_INS 0x0080  /* suggested insertion (WR-14) */
#define TXA_SUG_DEL 0x0100  /* suggested deletion */
#define TXA_NOTE 0x0200     /* footnote text, anchored where it stands */
#define TXA_FIELD 0x0400    /* a field code such as "page", "date" */
#define TXA_RAW 0x0800      /* unknown inline mark kept verbatim (FF-3) */
#define TXA_SUG (TXA_SUG_INS | TXA_SUG_DEL)
/* The first character of a footnote or of a field has one of these as well,
 * so that two side by side stay two whatever goes between them. A run
 * (tx_run) that has one is a single character. Where there is none, one begins
 * behind a character that is not of its kind. */
#define TXA_NOTE_1 0x1000
#define TXA_FIELD_1 0x2000
#define TXA_FIRST (TXA_NOTE_1 | TXA_FIELD_1)
#define TXA_CHARMASK 0x3FFF

/* ---- paragraph attributes (on '\n' only) ---- */
#define TXP_STYLE 0x00FF    /* style id, index into the document's styles */
#define TXP_ALIGN 0x0300    /* 0 = as the style says */
#define TXP_ALIGN_LEFT 0x0100
#define TXP_ALIGN_CENTER 0x0200
#define TXP_ALIGN_RIGHT 0x0300
#define TXP_BREAK 0x0400    /* page break before this paragraph */
#define TXP_KEEP 0x0800     /* keep with next */
#define TXP_SUG_INS 0x1000  /* the mark itself is a suggested insertion, */
#define TXP_SUG_DEL 0x2000  /* or deletion (WR-14) */
#define TXP_SUG (TXP_SUG_INS | TXP_SUG_DEL)
#define TXP_MASK 0x0FFF     /* all but these two */

/* Built-in style ids. Further styles get ids from TXS_USER upward in the
 * order they are first met; their names are in the document's style table. */
#define TXS_P 0
#define TXS_H1 1
#define TXS_H2 2
#define TXS_H3 3
#define TXS_H4 4
#define TXS_LI 5
#define TXS_LI2 6
#define TXS_LI3 7
#define TXS_OL 8
#define TXS_OL2 9
#define TXS_OL3 10
#define TXS_QUOTE 11
#define TXS_CODE 12
#define TXS_CAPTION 13
#define TXS_TITLE 14
#define TXS_TR 15           /* table row, cells separated by '\t' */
#define TXS_TH 16           /* table header row */
#define TXS_USER 17
#define TXS_MAX 96          /* at most this many styles in one document */
#define TXS_NAME_MAX 16     /* style name length including NUL */

#define TX_CHUNK 2048       /* text bytes per storage block */
#define TX_MAX_LEN 0x00FFFFFFUL  /* hard limit on a text's length */

/* ================= the store ================= */
typedef struct TxStore TxStore;

/* Creates a text holding one paragraph mark with attribute 0. */
int tx_new(TxStore **out);
void tx_free(TxStore *t);
u32 tx_len(const TxStore *t);

/* Inserts n bytes (n <= TX_CHUNK) before position pos (0 <= pos < len), all
 * with the attribute attr. For a paragraph mark, attr is its paragraph
 * attribute. A run to insert is either free of '\n' or exactly one '\n':
 * GE_RANGE otherwise. GE_NOMEM leaves the text unchanged. */
int tx_insert(TxStore *t, u32 pos, const u8 *text, u16 n, u16 attr);
/* Deletes n characters from pos. pos + n <= len - 1 (the final mark stays).
 * Deleting a mark joins two paragraphs; the joined paragraph keeps the
 * properties of the later mark, as the model implies. */
int tx_delete(TxStore *t, u32 pos, u32 n);
/* attr = (attr & ~mask) | (value & mask) on every character of the range
 * that is not a paragraph mark. pos + n <= len. */
int tx_set_attr(TxStore *t, u32 pos, u32 n, u16 mask, u16 value);
/* The same on the paragraph marks of the range only. */
int tx_set_pattr(TxStore *t, u32 pos, u32 n, u16 mask, u16 value);

/* Copies up to n characters from pos into buf; returns the count. */
u16 tx_read(const TxStore *t, u32 pos, u8 *buf, u16 n);
/* Character at pos, or 0 if pos >= len. */
u8 tx_char(const TxStore *t, u32 pos);
/* Attribute word at pos, or 0 if pos >= len. */
u16 tx_attr(const TxStore *t, u32 pos);
/* The run starting at pos: copies up to max characters that share one
 * attribute word and contain no paragraph mark into buf (buf may be NULL to
 * only measure), stores the attribute and returns the count. A paragraph
 * mark is returned alone as a run of length 1, and so is a character with a
 * bit of TXA_FIRST. Returns 0 at pos >= len. */
u16 tx_run(const TxStore *t, u32 pos, u8 *buf, u16 max, u16 *attr);
/* The end and the start of the footnote or field (bit: TXA_NOTE, TXA_FIELD)
 * that the character at pos is part of. */
u32 tx_part_end(const TxStore *t, u32 pos, u16 bit);
u32 tx_part_start(const TxStore *t, u32 pos, u16 bit);

/* Paragraphs. All positions are character positions in the text. */
u32 tx_para_count(const TxStore *t);
/* First character of the paragraph containing pos (pos may be its mark). */
u32 tx_para_start(const TxStore *t, u32 pos);
/* Position of the mark that ends the paragraph containing pos. */
u32 tx_para_end(const TxStore *t, u32 pos);
/* Number (from 0) of the paragraph containing pos. */
u32 tx_para_index(const TxStore *t, u32 pos);
/* First character of paragraph number index (clamped to the last). */
u32 tx_para_pos(const TxStore *t, u32 index);
/* Paragraph attribute of the paragraph containing pos. */
u16 tx_para_attr(const TxStore *t, u32 pos);

/* ---- tables (WR-15): txtable.c ----
 * Paragraphs of the styles tr and th that follow each other are the rows of a
 * table; '\t' separates their cells. A paragraph of the style "table" in front
 * of them holds words "key=value" about the table: what this reader does not
 * know stays there. */
#define TX_COLS 12              /* columns that can have settings, and print */
#define TXR_ALL 0               /* rules: all, between rows only, around the */
#define TXR_ROWS 1              /* table only, none */
#define TXR_BOX 2
#define TXR_NONE 3
typedef struct TxTable {
    u32 def;                    /* its "table" paragraph, or as from */
    u32 from, to;               /* the first row; behind the last one */
    u16 rows, head;             /* head: header rows (th) at its beginning */
    u8 cols;                    /* cells of its longest row */
    u8 rules;                   /* TXR_* */
    u16 width[TX_COLS];         /* in 1/10 mm, 0: */
    u8 part[TX_COLS];           /* share of what is left; 0: by its contents */
    u8 align[TX_COLS];          /* 0 as the row, 1 left, 2 centred, 3 right */
} TxTable;
struct TxDoc;
int tx_is_row(u16 pattr);
int tx_is_table_def(const struct TxDoc *d, u16 pattr);
/* The table that the paragraph at pos is a row or the definition of; 0: none.
 * Walks the table. */
int tx_table_at(const struct TxDoc *d, u32 pos, TxTable *t);
/* What the words of a definition say; and the words for t->cols columns, put in
 * place of those in def. */
/* A length "12mm", "1.5in", "9pt" in tenths of a millimetre; -1: none. */
i32 tx_length(const char *s);
void tx_table_parse(const char *def, TxTable *t);
void tx_table_format(const TxTable *t, char *def, u16 size);
/* Cells of the row at pos; end of the cell that pos is in; its start and
 * number; cell col of the row at `row` (0: the row is shorter, and it is the
 * last one). */
u16 tx_row_cells(const TxStore *t, u32 pos);
u32 tx_cell_end(const TxStore *t, u32 pos);
u32 tx_cell_at(const TxStore *t, u32 pos, u16 *col);
int tx_cell_pos(const TxStore *t, u32 row, u16 col, u32 *from, u32 *to);
/* The text of the paragraph at pos, cut to size - 1 bytes. */
u16 tx_def_text(const struct TxDoc *d, u32 pos, char *buf, u16 size);
/* Words "key=value" with blanks between them. Setting puts it at the end; value
 * NULL takes it out; 0: no room. */
int tx_word_get(const char *s, const char *key, char *buf, u16 size);
int tx_word_set(char *s, u16 size, const char *key, const char *value);

/* CRC-32 over every character and attribute word (attributes big-endian,
 * after each character), for divergence checks and tests. Walks the whole
 * text: not for the keystroke path. */
u32 tx_checksum(const TxStore *t);
/* Internal consistency of the store (tests): GE_OK or GE_INTERNAL. */
int tx_check(const TxStore *t);

/* ================= operations =================
 * An operation is a byte string of components that walk the text from
 * position 0. Integers are varints (guscore.h).
 *
 *   TXO_RETAIN n                    skip n characters
 *   TXO_INSERT attr n bytes[n]      insert a run (no '\n', or exactly "\n")
 *   TXO_DELETE n                    delete n characters
 *   TXO_ATTR n mask value           set character attributes over n
 *   TXO_PATTR n mask value          set paragraph attributes over n
 *   TXO_PROP klen key vlen value    set a document property (empty value
 *                                   removes it); position does not move
 *   TXO_CMT id vlen value           set comment `id` (empty value removes
 *                                   it); position does not move
 *   TXO_ANCHOR id from to           set the range of comment `id`
 *
 * Text changes move the ranges of comments; then TXO_CMT and TXO_ANCHOR
 * apply, whose positions are those after the operation. The value is
 *   from to parent flags time alen author tlen text
 *
 * Characters after the last component are retained. An operation in this
 * BARE form says what to do. Its FULL form also records what it destroys,
 * so that it can be inverted without the text:
 *
 *   TXO_DELETE_F n  then runs (attr len bytes[len])* totalling n
 *   TXO_ATTR_F n mask value nruns (len old)*   old = previous attr & mask
 *   TXO_PATTR_F n mask value nruns (len old)*  old = previous attr & mask,
 *                                   len counts all characters, old applies
 *                                   to the marks among them
 *   TXO_PROP_F klen key vlen value olen old
 *   TXO_CMT_F id vlen value olen old
 *   TXO_ANCHOR_F id from to ofrom oto      old positions: before the operation
 *
 * A full deletion that touches an end of a comment's range is followed by a
 * TXO_ANCHOR_F for it: undoing the deletion then restores the range too.
 *
 * tx_op_complete() turns bare into full by reading the text BEFORE the
 * operation is applied. The journal stores full operations. An operation
 * (either form) is at most TX_OP_MAX bytes; an edit that would not fit is
 * made as several operations (the editor splits deletions and attribute
 * changes into pieces of at most TX_OP_SPAN characters).
 */
#define TXO_RETAIN 1
#define TXO_INSERT 2
#define TXO_DELETE 3
#define TXO_ATTR 4
#define TXO_PATTR 5
#define TXO_PROP 6
#define TXO_CMT 7
#define TXO_ANCHOR 8
#define TXO_DELETE_F 0x13
#define TXO_ATTR_F 0x14
#define TXO_PATTR_F 0x15
#define TXO_PROP_F 0x16
#define TXO_CMT_F 0x17
#define TXO_ANCHOR_F 0x18

#define TX_OP_MAX 8192      /* bytes of one encoded operation */
#define TX_OP_SPAN 1024     /* characters one delete/attr component covers */

struct TxDoc;

/* Builders for the common one-site operations. Each writes a bare
 * operation into buf (cap bytes) and returns its length, or 0 if it does
 * not fit. Of text to insert with a bit of TXA_FIRST only the first character
 * gets that. */
u16 tx_op_insert(u8 *buf, u16 cap, u32 pos, const u8 *text, u16 n, u16 attr);
u16 tx_op_delete(u8 *buf, u16 cap, u32 pos, u32 n);
u16 tx_op_attr(u8 *buf, u16 cap, u32 pos, u32 n, u16 mask, u16 value);
u16 tx_op_pattr(u8 *buf, u16 cap, u32 pos, u32 n, u16 mask, u16 value);
u16 tx_op_prop(u8 *buf, u16 cap, const char *key, const char *value);
/* Appends a component to an operation being built in buf (len bytes used so
 * far); returns the new length or 0 if it does not fit. For multi-site
 * operations: retain, then insert/delete, then retain ... */
u16 tx_op_add_retain(u8 *buf, u16 len, u16 cap, u32 n);
u16 tx_op_add_insert(u8 *buf, u16 len, u16 cap, const u8 *text, u16 n, u16 attr);
u16 tx_op_add_delete(u8 *buf, u16 len, u16 cap, u32 n);
u16 tx_op_add_attr(u8 *buf, u16 len, u16 cap, u32 n, u16 mask, u16 value);
u16 tx_op_add_pattr(u8 *buf, u16 len, u16 cap, u32 n, u16 mask, u16 value);

/* Checks that op is well formed and fits a text of length len (when len is
 * not 0): GE_OK, GE_FORMAT or GE_RANGE. */
int tx_op_validate(const u8 *op, u16 n, u32 len);
/* Bare -> full, reading doc as it is before the operation. Components that
 * are already full are copied. GE_TOOBIG if the result exceeds cap. */
int tx_op_complete(const struct TxDoc *doc, const u8 *op, u16 n,
                   u8 *out, u16 cap, u16 *outlen);
/* Applies an operation (bare or full) to the document. The operation is
 * validated first; an invalid one changes nothing. On GE_NOMEM part-way the
 * function undoes what it did (the text is as before). */
int tx_op_apply(struct TxDoc *doc, const u8 *op, u16 n);
/* Inverse of a FULL operation, itself full: applying op and then its
 * inverse restores text, attributes and properties exactly. */
int tx_op_invert(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen);
/* ---- for several who change one text (SY-9): txxf.c ----
 * The bare form of a full operation, for others: what is recorded goes, but the
 * ranges of comments that its deletions touch stay, as TXO_ANCHOR, since where an
 * end goes depends on what was there first. Only in a shared document
 * (tx_doc_share) do full operations have all of them. Not longer than op. */
int tx_op_bare(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen);
/* DocTransform of gusdoc.h for bare operations. kind_of is asked about
 * comments that neither of them describes. In lists this can be one that an
 * operation earlier in a list makes: it has to know those, too
 * (tx_op_cmt_flags). What does not fit an operation, or half of the work
 * that there is, goes on in further ones, with DOC_JOIN. */
struct DocXf;
int tx_op_transform(const u8 *a, u16 an, u8 aflags, const u8 *b, u16 bn,
                    u8 bflags, struct DocXf *x);
/* The flags (TXC_*) that an operation gives to comment id; -1: none. */
int tx_op_cmt_flags(const u8 *op, u16 n, u16 id);
/* For DocXf.note: the key and value of a property; the id of a comment
 * (gus_get16) and the text it had from the loser. An operation that only
 * resolves a comment holds its text, too, so that can be one he did not change. */
#define TX_LOST_PROP 1
#define TX_LOST_CMT 2

/* All that else belongs to co-editing (DocCo of gusdoc.h). */
extern const struct DocCo tx_co;
struct DocPlace;
void tx_place(const u8 *op, u16 n, struct DocPlace *first);     /* txplace.c */

/* Where a position ends up after op. If text is inserted exactly at pos,
 * the result is after it when after != 0, before it otherwise. A position
 * inside a deleted range moves to the start of the range. */
u32 tx_op_map(const u8 *op, u16 n, u32 pos, int after);
/* The first and one-past-last position the operation changes in the text
 * after it (for repainting): returns 0 if it changes only properties. */
int tx_op_extent(const u8 *op, u16 n, u32 *from, u32 *to);
/* That and tx_op_delta in one. */
int tx_op_span(const u8 *op, u16 n, u32 *from, u32 *to, i32 *delta);
/* Which kinds of components it has: the sum of 1 << TXO_* without the
 * full-form bit, retains left out. */
u16 tx_op_kinds(const u8 *op, u16 n);
/* Goes through the ranges of comments and suggestions that a full operation
 * sets or that those it changes had, as positions after it. *i is 0 for the
 * first call; 0: no more. */
int tx_op_ranges(const u8 *op, u16 n, u16 *i, u32 *from, u32 *to);
/* Net change in length (insertions minus deletions). */
i32 tx_op_delta(const u8 *op, u16 n);
/* Makes op1 (*n bytes, room for cap) one operation with the effect of the full
 * operations op1 and then op2: text typed on, text deleted on. 0, and op1 as
 * it was, if they are not of that kind. */
int tx_op_join(u8 *op1, u16 *n, u16 cap, const u8 *op2, u16 n2);

/* ================= documents ================= */
typedef struct TxDoc {
    TxStore *text;
    void *impl;             /* styles and properties, owned by gustext */
} TxDoc;

int tx_doc_new(TxDoc **out);
void tx_doc_free(TxDoc *d);
/* A copy with text, styles, properties and suggestions, but no comments. fn
 * may be NULL; else it is told now and then how far this is, and what it
 * returns if not GE_OK ends it. */
int tx_doc_copy(TxDoc **out, const TxDoc *from, int (*fn)(u16 permille));

/* Whether others change the document, too. Then a full operation records every
 * range that one of its deletions touches, also those that would find their
 * end again without: text typed as a suggestion and taken back at once. */
void tx_doc_share(TxDoc *d, int on);
/* DocType.checksum of a TxDoc: the same number for all who share the document
 * and have it alike: text, comments and properties. It leaves out what may differ
 * or what a file does not keep: the numbers of styles (their names count), the
 * order of properties, the property rev, suggestions that are void, and the range
 * of a reply, which has none of its own. Walks the whole text. */
u32 tx_doc_checksum(void *model);
/* DocCo.sum_some: the same in steps. */
int tx_doc_sum_some(void *model, u32 *at, u32 *part, u16 most);
/* Numbers of styles mean something in one replica only. Calls fn for each of a
 * style not built in that a bare operation gives to paragraphs, and puts the
 * number it returns in its place; the length stays. To send an operation: fn
 * notes the name and returns the number as it is. To receive one: it returns
 * tx_style_id(d, name, 1) for the name that came with it. GE_FORMAT, or the first
 * negative number of fn; the operation is not to be used then. */
int tx_op_styles(u8 *op, u16 n, int (*fn)(void *ctx, int id), void *ctx);

/* Style table. The built-in styles are always present with these names:
 * p h1 h2 h3 h4 li li2 li3 ol ol2 ol3 quote code caption title tr th. */
const char *tx_style_name(const TxDoc *d, int id);    /* NULL if no such id */
/* Id of a style, adding it to the table when add != 0. Returns the id, or
 * GE_NOTFOUND / GE_TOOBIG. Names are case-sensitive, [a-z0-9_-]+. */
int tx_style_id(TxDoc *d, const char *name, int add);
int tx_style_count(const TxDoc *d);
/* Gives an added style the number `id` (TXS_USER .. tx_style_count()),
 * adding it if it is new. The style that had the number gets another one, and
 * the paragraphs of both follow. For journal recovery: operations hold the
 * numbers of the session that made them. */
int tx_style_renumber(TxDoc *d, int id, const char *name);

/* Properties: the "%key value" header lines, in file order. Keys are
 * [a-z0-9_-]+ up to 15 characters; values up to 255 bytes. Known keys:
 * title, author, style (style sheet name), page (page setup), lang.
 * Setting a property directly is for loading; edits go through TXO_PROP. */
const char *tx_prop_get(const TxDoc *d, const char *key);   /* NULL if unset */
int tx_prop_set(TxDoc *d, const char *key, const char *value);
int tx_prop_count(const TxDoc *d);
/* Key and value number i in file order; NULL past the end. The pointers are
 * valid until the next property change. */
const char *tx_prop_key(const TxDoc *d, int i);
const char *tx_prop_value(const TxDoc *d, int i);

/* ---- comments (WR-13) ----
 * Notes on a range of the text, numbered 1 to 65535. A reply names the
 * comment it answers as its parent and has no range of its own. The range
 * moves with the text: what is typed inside belongs to it, what is typed at
 * its ends does not. If all of its text is deleted it stays, empty, at that
 * place. Comments are changed by operations (tx_op_cmt) only. */
#define TXC_DONE 0x01           /* flag: resolved */
#define TXC_AUTHOR_MAX 31
#define TXC_TEXT_MAX 1000       /* bytes; may hold '\n' */
#define TXC_MAX 1000            /* comments in one document */

typedef struct TxComment {
    u16 id;
    u16 parent;                 /* 0: not a reply */
    u8 flags;                   /* TXC_*; suggestions are in this table, too */
    u32 time;                   /* os_time() */
    u32 from, to;               /* characters from .. to-1; of a reply those
                                 * of its parent */
    const char *author, *text;  /* valid until the next operation */
} TxComment;

int tx_cmt_count(const TxDoc *d);
/* Comment number i in the order of their ids; GE_NOTFOUND. */
int tx_cmt_get(const TxDoc *d, int i, TxComment *out);
/* Range of comment number i, quickly: 0 if it is a reply or resolved, or no
 * comment but a suggestion. */
int tx_cmt_range(const TxDoc *d, int i, u32 *from, u32 *to);
/* The same for those only that touch [from, to), quickly if it is asked for
 * places near each other: *i is 0 for the first call; returns the comment or
 * -1 after the last. */
int tx_cmt_near(const TxDoc *d, u32 from, u32 to, int *i, u32 *a, u32 *b);
/* Finds where the nearest open comment or suggestion begins behind pos, or
 * before it. A replacement is one. Returns 0 if there is none. */
int tx_cmt_next(const TxDoc *d, u32 pos, int back, u32 *at);
/* Index of comment id, or -1. */
int tx_cmt_find(const TxDoc *d, u16 id);
/* A number no comment has; 0: all that were granted are used up (GE_NOIDS). */
u16 tx_cmt_new_id(const TxDoc *d);
/* While several people change a document nobody may take a number that another
 * one takes, so new ones come from grants only, each once (docs/phase3/
 * transform.md, 1.8). on: from now on, and there are none yet; 0: as a document
 * by itself, which is how each begins. */
void tx_cmt_grant_only(TxDoc *d, int on);
/* The n numbers from first on, which were never used, after those it has; turns
 * tx_cmt_grant_only() on. GE_RANGE, GE_TOOBIG: it has four ranges. */
int tx_cmt_grant(TxDoc *d, u16 first, u16 n);
u16 tx_cmt_grant_left(const TxDoc *d);
/* This one is taken, and those before it in its range. */
void tx_cmt_grant_used(TxDoc *d, u16 id);
/* Operation that adds comment c->id or puts c in its place; with
 * c->text NULL, that removes it (its replies are not touched). */
u16 tx_op_cmt(u8 *buf, u16 cap, const TxComment *c);
/* The same as a further component of an operation, behind its changes of the
 * text, and one that only sets the range of comment id. */
u16 tx_op_add_cmt(u8 *buf, u16 len, u16 cap, const TxComment *c);
u16 tx_op_add_anchor(u8 *buf, u16 len, u16 cap, u16 id, u32 from, u32 to);

/* ---- suggestions (WR-14) ----
 * A suggestion is a record in the same table as the comments, told from them
 * by its flag TXC_INS, TXC_DEL or TXC_FMT; it has a number, author, time and
 * range like them, and comments can answer it (their parent is its number).
 * The characters it is about have TXA_SUG_INS or TXA_SUG_DEL (paragraph marks
 * TXP_SUG_*): text whose deletion is suggested stays in the document. A
 * character with such an attribute belongs to the shortest range around it of
 * a suggestion of that kind; one without it, in the range, to none: it was put
 * in there directly.
 *   parent   the suggestion this one goes with, 0: none. A replacement is a
 *            deletion and an insertion that names it.
 *   text     of TXC_FMT, what takes the change back: for characters the
 *            attributes to clear and set, "-b+i", named as in a .gw file; for
 *            paragraph marks "@", their style if it changed, and after a colon
 *            flags as in a .gw file, "-" in front of one to clear and "n" for
 *            no alignment: "@h1:c,-pb". Else "".
 * Text inserted with TXA_SUG_INS at the end of a TXC_INS range joins it (all
 * that end there); other text does not. A suggestion whose range has become
 * empty is void: it counts for nothing, is not written to a file, and undo can
 * bring it back.
 * The functions are in txsug.c. Those that change something do so through
 * `emit`, as bare operations, like tx_morph. */
#define TXC_INS 0x10
#define TXC_DEL 0x20
#define TXC_FMT 0x40
#define TXC_SUG (TXC_INS | TXC_DEL | TXC_FMT)
#define TXC_JOIN_SECS 900UL     /* what one author adds next to a suggestion
                                 * of his joins it within this time */

/* Suggestions in the table, void ones included: 0 is certain. Quick. */
int tx_sug_count(const TxDoc *d);
/* As tx_cmt_near, which leaves them out, for suggestions not void. */
int tx_sug_near(const TxDoc *d, u32 from, u32 to, int *i, u32 *a, u32 *b);
/* Index of the suggestion of this kind (TXC_*) the character at pos belongs
 * to if it has the attribute for it, or whose range is the shortest around
 * it; -1: none. */
int tx_sug_at(const TxDoc *d, u32 pos, u8 kind);

/* Whoever suggests, and where the operations go. */
typedef struct TxSug {
    TxDoc *d;
    int (*emit)(void *ctx, const u8 *op, u16 n);
    void *ctx;
    const char *author;
    u32 time;
    u16 link;                   /* parent of what is made next, 0: none */
    u16 made;                   /* number of the last one made or extended */
} TxSug;

/* Completes an operation of len bytes in buf that inserts, at pos alone, n
 * characters with TXA_SUG_INS (marks: TXP_SUG_INS), so that they become a
 * suggestion of s->author: a new one, or part of one of his. Needs 100 bytes
 * of room. Returns the new length, or 0: no room, or TXC_MAX is reached. */
u16 tx_sug_claim(TxSug *s, u8 *buf, u16 len, u16 cap, u32 pos, u32 n);
/* Suggests to delete from .. to-1; what the author himself has only suggested
 * to insert goes at once. *end: where the characters that stay end. */
int tx_sug_delete(TxSug *s, u32 from, u32 to, u32 *end);
/* Suggests what tx_set_attr or, on_marks, tx_set_pattr would do. */
int tx_sug_format(TxSug *s, u32 from, u32 to, u16 mask, u16 value,
                  int on_marks);
/* Accepts or rejects suggestion id (s->author and time are not used), and what
 * goes with it if `linked`; comments that answer it go. */
int tx_sug_settle(TxSug *s, u16 id, int accept, int linked);
/* Which suggestions are meant: those of an author (NULL: of everyone) that
 * from .. to-1 touches. */
typedef struct TxSugSel {
    const char *author;
    u32 from, to;
} TxSugSel;
/* The same, much faster, for the next few of them at or behind *pos, which
 * moves on. *count: how many, a replacement being one. GE_NOTFOUND: there are
 * no more. It leaves out what is long or tangled, and formats to reject:
 * tx_sug_settle has to do those afterwards. */
int tx_sug_settle_some(TxSug *s, const TxSugSel *sel, int accept, u32 *pos,
                       u16 *count);
/* Makes suggestions of characters that have such an attribute and belong to
 * none. For a model that is not yet a document. */
int tx_sug_adopt(TxDoc *d, const char *author, u32 time);
/* The same with authors: who() says who made the change at pos, and returns how
 * many of the n characters from there on are his. pos goes from the front to
 * the end; the names must stay until this returns. */
typedef struct TxWho {
    const char *author;
    u32 time;
} TxWho;
typedef u16 (*TxWhoFn)(void *ctx, u32 pos, u16 n, const TxWho **who);
int tx_sug_adopt_by(TxDoc *d, TxWhoFn who, void *ctx);

/* A document as it looks: with the suggestions, as if all of them were
 * accepted, or as if there were none. */
#define TXV_SHOWN 0
#define TXV_ACCEPTED 1
#define TXV_ORIGINAL 2
/* Turns d, a copy of the text of `from` that is not open, into that. */
int tx_sug_view(TxDoc *d, const TxDoc *from, int view);
/* Spells them out in such a copy, for formats that have no place for them:
 * the texts go in front of and behind each inserted and each deleted run. */
int tx_sug_spell(TxDoc *d, const char *const mark[4]);
/* Text and paragraph attributes of a TXC_FMT suggestion's text: 1, *marks set
 * if it is about paragraph marks; 0 if it says nothing. d may get a style. */
int tx_sug_format_of(TxDoc *d, const char *text, u16 *mask, u16 *value,
                     int *marks);

/* ---- the native .gw format (see docs/formats/gw.md) ---- */
/* Reads a document. GE_VERSION for an unknown major version, GE_FORMAT if
 * the first line is not "%gus write <n>", GE_NOMEM if it does not fit
 * (the partly built document is freed). Unknown header lines become
 * properties; unknown tags become styles; unknown inline marks become
 * TXA_RAW runs: all are written back unchanged (FF-3). */
int tx_gw_load(TxDoc **out, IoRd *r);
/* Writes a document. crlf != 0 writes CR LF line ends (DOS). */
int tx_gw_save(const TxDoc *d, IoWr *w, int crlf);
/* The same format under the name of another kind of document: its first line
 * is "%gus <kind> 1" (Show: "show"). */
int tx_gw_load_as(TxDoc **out, IoRd *r, const char *kind);
int tx_gw_save_as(const TxDoc *d, IoWr *w, int crlf, const char *kind);
/* The same in steps of about `bytes` bytes (whole paragraphs), with other work
 * between them, as DocSteps has it: d must have the same content at each.
 * GE_BUSY: there is more. The caller flushes the stream. */
typedef struct TxGwStep {
    u32 pos;            /* zeros but for crlf at first: this comes next, */
    i16 cmt;            /* or this comment, from 1; 0: the text */
    u8 started, crlf;
} TxGwStep;
int tx_gw_step(const TxDoc *d, TxGwStep *s, IoWr *w, u16 bytes,
               const char *kind);

/* ---- plain text and Markdown (WR-8) ---- */
/* Plain text: each line is a paragraph; with reflow != 0 consecutive
 * non-empty lines join into one paragraph and blank lines separate. */
int tx_txt_load(TxDoc **out, IoRd *r, int reflow);
/* width 0 writes one line per paragraph; otherwise wraps at width. */
int tx_txt_save(const TxDoc *d, IoWr *w, int width, int crlf);
/* Markdown subset: # headings, - * + and 1. lists with two-space nesting,
 * > quotes, ``` fences and indented code, **bold**, *italic*, `code`,
 * | tables |, blank-line paragraphs, [^n] footnotes inline as written. */
int tx_md_load(TxDoc **out, IoRd *r);
int tx_md_save(const TxDoc *d, IoWr *w, int crlf);

/* ================= search (WR-4) ================= */
#define TXF_NOCASE 0x01
#define TXF_WORD 0x02       /* whole words only */
#define TXF_REGEX 0x04
#define TXF_BACK 0x08       /* search backwards from `from` */
#define TXF_NODEL 0x10      /* a match has no text suggested to be deleted */

typedef struct TxFind {
    /* set by tx_find_init */
    u8 prog[256];           /* compiled pattern */
    u16 flags;
    /* filter: when attr_mask != 0 a match must have
     * (attr & attr_mask) == attr_value on its first character; when
     * style >= 0 it must lie in a paragraph of that style */
    u16 attr_mask, attr_value;
    int style;
    /* result of the last successful tx_find_next */
    u32 pos, len;
    /* continuation state */
    u32 next;
} TxFind;

/* Compiles a pattern. Plain text unless TXF_REGEX; the regular expressions
 * are: . [set] [^set] \d \w \s * + ? ^ $ | ( ) and \ to quote. GE_FORMAT
 * for a bad expression, GE_TOOBIG if it does not fit prog. A match never
 * crosses a paragraph mark. */
int tx_find_init(TxFind *f, const char *pattern, u16 flags);
/* Starts or restarts scanning at position from. */
void tx_find_start(TxFind *f, u32 from);
/* Scans at most `budget` characters (so that a long search can run in
 * slices): GE_OK with f->pos/f->len set, GE_NOTFOUND when the end (or the
 * start, searching backwards) was reached, GE_BUSY when the budget ran out
 * (call again to continue). */
int tx_find_next(TxFind *f, const TxStore *t, u32 budget);

/* A regular expression for any bytes in memory, not only a TxStore. flags:
 * TXF_NOCASE and TXF_WORD. The result is that of tx_find_init. */
typedef struct TxRegex {
    u8 code[250];
    u8 any;                 /* a match can start with any byte */
    u8 flags;
    u8 first[256];          /* else: 1 for those it can start with */
    u32 work[608];          /* for the matching */
} TxRegex;
int tx_regex_init(TxRegex *r, const char *pattern, u16 flags);
/* The first match of at least one byte in p[0..n), or NULL. p[n] must be
 * writable: a paragraph mark stands there meanwhile. */
const u8 *tx_regex_find(TxRegex *r, u8 *p, u16 n, u16 *len);

/* ================= comparing (SY-6) =================
 * A difference: the characters [a, a + an) of one text stand where the other
 * has [b, b + bn). What lies between two differences is the same in both,
 * attributes aside. */
typedef struct TxHunk {
    u32 a, an, b, bn;
} TxHunk;
#define TX_HUNKS_MAX 1600

/* Compares two texts by paragraphs and then by words. *out (mem_pfree) has *n
 * differences in ascending order, never one that holds a final paragraph
 * mark. They are few, not always the fewest: a text in which very much has
 * changed gives longer ones. */
int tx_diff(const TxStore *a, const TxStore *b, TxHunk **out, u16 *n);
/* What the comparison calls while it goes on, also that in the functions
 * below, before they change anything; NULL: nothing. Nonzero: GE_CANCEL. */
void tx_diff_progress(int (*fn)(u16 permille));
/* Puts what `b` has and `d` does not into d as suggested insertions, and marks
 * what only d has as suggested deletions. *n: how many differences there
 * are. For a model that is only looked at. */
int tx_diff_mark(TxDoc *d, const TxDoc *b, u16 *n);
/* The same; *out has the differences (mem_pfree), NULL after an error. */
int tx_diff_mark_all(TxDoc *d, const TxDoc *b, TxHunk **out, u16 *n);

/* ================= who wrote what (txblame.c) =================
 * For a comparison of an earlier version with the text as it is: make one for
 * the length of the old text, give it all operations since then, each with the
 * number of who made it, and it makes suggestions with their authors of what
 * tx_diff_mark_all() has marked. GE_TOOBIG: too many pieces. */
typedef struct TxBlame TxBlame;
int tx_blame_new(TxBlame **out, u32 len);   /* free *out after an error, too */
void tx_blame_free(TxBlame *b);
int tx_blame_op(TxBlame *b, const u8 *op, u16 n, u16 who);
/* Characters of the text as it is now: another number than it has says that
 * operations are missing. */
u32 tx_blame_len(const TxBlame *b);
/* who[0 .. whos-1]; `other` for changes of which nothing is known. */
int tx_blame_adopt(TxBlame *b, TxDoc *marked, const TxHunk *h, u16 n,
                   const TxWho *who, u16 whos, const TxWho *other);

/* Applies a bare operation to the document being changed. */
typedef int (*TxEmit)(void *ctx, const u8 *op, u16 n);

/* ================= a map of changes (txmap.c) =================
 * For detached work (SY-16, docs/phase3/transform.md, 8.2): is given all
 * operations since a base, one by one, and then writes one with the effect of
 * them all on that base; several if it is long. It notes only what has changed;
 * text, attributes and values come from the document as it is then. The document
 * was shared (tx_doc_share) all the time, so that each operation names the
 * ranges its deletions touch. Under 1 KB for few changes, 30 KB at the most, and
 * 36 KB for the moment in which the largest block takes the place of the one
 * before it. */
typedef struct TxMap TxMap;
/* len: of the text that the first operation is made on. Free *out after an
 * error, too. */
int tx_map_new(TxMap **out, u32 len);
void tx_map_free(TxMap *m);
/* Takes an operation, bare or full. GE_FORMAT, GE_RANGE: not one for this text;
 * the map is as before. GE_TOOBIG: more than TX_PIECES pieces, 64 properties or
 * TXC_MAX comments have changed; GE_NOMEM. After these two it has lost its place:
 * it returns the same for all further calls and can only be freed. */
int tx_map_op(TxMap *m, const u8 *op, u16 n);
/* Writes what was done, d being the document as it is now: a list of bare
 * operations, each for what the one before it has left, none if nothing was
 * done. All but the first are to get DOC_JOIN. They belong together: what the
 * first ones do to ranges of comments the last ones put right.
 * Each is also short enough to be completed: what it can have to record is
 * counted at its worst. buf: where they are made, cap bytes, best TX_OP_MAX; less
 * gives more of them. GE_TOOBIG: a comment does not fit. GE_RANGE: d is another
 * text, operations are missing. Or what emit returned. The map stays as it is
 * and can take more. */
int tx_map_write(TxMap *m, const TxDoc *d, u8 *buf, u16 cap, TxEmit emit,
                 void *ctx);
/* Changes `d` through emit into a document like `old`: text, attributes,
 * comments and properties, except for the properties rev and history. */
int tx_morph(TxDoc *d, const TxDoc *old, TxEmit emit, void *ctx);

/* ================= layout into character cells =================
 * Breaks one paragraph into screen lines of at most `width` cells, breaking
 * after spaces, or inside a word longer than a line. Tabs advance to the
 * next multiple of 8 cells from the line start. from is a line start inside
 * the paragraph (its first character to begin with); first_width applies to
 * a line that starts the paragraph, width to the others. Returns the
 * position where the next line starts, or the position of the paragraph
 * mark + 1 when the paragraph ends on this line. *cells receives the cells
 * the line occupies (without trailing spaces). */
u32 tx_wrap_line(const TxStore *t, u32 from, u16 first_width, u16 width,
                 u16 *cells);
/* Word boundaries for cursor movement and selection: the start of the word
 * at or before pos, and the start of the next word after pos. */
u32 tx_word_start(const TxStore *t, u32 pos);
u32 tx_word_next(const TxStore *t, u32 pos);
/* If pos is inside the tag of a character that GUS has not, {u+0141}: its end,
 * or its beginning if !right; else pos. */
u32 tx_tag_edge(const TxStore *t, u32 pos, int right);

#endif
