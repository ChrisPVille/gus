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
#define TXA_CHARMASK 0x0FFF

/* ---- paragraph attributes (on '\n' only) ---- */
#define TXP_STYLE 0x00FF    /* style id, index into the document's styles */
#define TXP_ALIGN 0x0300    /* 0 = as the style says */
#define TXP_ALIGN_LEFT 0x0100
#define TXP_ALIGN_CENTER 0x0200
#define TXP_ALIGN_RIGHT 0x0300
#define TXP_BREAK 0x0400    /* page break before this paragraph */
#define TXP_KEEP 0x0800     /* keep with next */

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
 * mark is returned alone as a run of length 1. Returns 0 at pos >= len. */
u16 tx_run(const TxStore *t, u32 pos, u8 *buf, u16 max, u16 *attr);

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
#define TXO_DELETE_F 0x13
#define TXO_ATTR_F 0x14
#define TXO_PATTR_F 0x15
#define TXO_PROP_F 0x16

#define TX_OP_MAX 8192      /* bytes of one encoded operation */
#define TX_OP_SPAN 1024     /* characters one delete/attr component covers */

struct TxDoc;

/* Builders for the common one-site operations. Each writes a bare
 * operation into buf (cap bytes) and returns its length, or 0 if it does
 * not fit. */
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
/* Where a position ends up after op. If text is inserted exactly at pos,
 * the result is after it when after != 0, before it otherwise. A position
 * inside a deleted range moves to the start of the range. */
u32 tx_op_map(const u8 *op, u16 n, u32 pos, int after);
/* The first and one-past-last position the operation changes in the text
 * after it (for repainting): returns 0 if it changes only properties. */
int tx_op_extent(const u8 *op, u16 n, u32 *from, u32 *to);
/* Net change in length (insertions minus deletions). */
i32 tx_op_delta(const u8 *op, u16 n);

/* ================= documents ================= */
typedef struct TxDoc {
    TxStore *text;
    void *impl;             /* styles and properties, owned by gustext */
} TxDoc;

int tx_doc_new(TxDoc **out);
void tx_doc_free(TxDoc *d);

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

/* ---- the native .gw format (see docs/formats/gw.md) ---- */
/* Reads a document. GE_VERSION for an unknown major version, GE_FORMAT if
 * the first line is not "%gus write <n>", GE_NOMEM if it does not fit
 * (the partly built document is freed). Unknown header lines become
 * properties; unknown tags become styles; unknown inline marks become
 * TXA_RAW runs: all are written back unchanged (FF-3). */
int tx_gw_load(TxDoc **out, IoRd *r);
/* Writes a document. crlf != 0 writes CR LF line ends (DOS). */
int tx_gw_save(const TxDoc *d, IoWr *w, int crlf);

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

#endif
