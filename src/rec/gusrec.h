/* gusrec.h -- record files (.grf, docs/formats/grf.md), shared by Cards, Cal,
 * Plan and the simple tables of Base: the record set as a document type,
 * sorted and filtered views, a list widget, forms made from the schema, CSV,
 * printing.
 *
 * WHO DOES WHAT
 * A record file is a document of the document service: a RecSet is its model
 * (doc_model), and every change is an operation given to doc_apply(), so that
 * undo, the journal, crash recovery and locks come from gusdoc. The calls
 * here that take a Doc build such an operation and apply it. A module has a
 * DocType of its own, made of the rec_type_* functions and its schema:
 *
 *     static int create(void **m)
 *     { return rec_type_create(m, tui_str(STR_CD_SCHEMA)); }
 *     static int load(void **m, IoRd *r)
 *     { return rec_type_load(m, r, tui_str(STR_CD_SCHEMA)); }
 *     static const DocType type = { "cards", "grf", create, load,
 *                                   REC_TYPE_REST };
 *
 * and opens files with doc_open(). Windows show a RecView of the set. Views
 * follow every change by themselves, whoever makes it (a window, undo, a
 * remote author), and tell their window through one callback; no DocListener
 * is needed for them.
 *
 * SCHEMAS are text, the header lines of a file:
 *
 *     %schema cards
 *     %sort name given
 *     %field name text:18 Last name
 *     %field kind choice(work|home) Kind
 *
 * A field is `%field NAME TYPE[(ARGUMENT)][:WIDTH] LABEL`. A file has the
 * schema in it. When it is opened, fields of the module's schema that the
 * file lacks are added at the end, and fields the module does not know stay:
 * older and newer programs can use the same file (FF-3). Only ever append
 * fields to a schema. Fields are used by number; ask rec_field() for the
 * number of a name after opening, since files can differ.
 *
 * %sort names up to three fields that give the order of the file. If they
 * are the first fields of the schema, in this order, a saved file opens
 * without being sorted: put them there.
 *
 * MEMORY. The text of a file of more than 16 KB stays in the file. In memory
 * there are 10 bytes for each record, 20 for every 2 KB of the file, what was
 * changed since, and pieces of the file read last, which all sets share
 * (rectext.c). So a call that looks at a record may read the disk, some 45,000
 * cycles on the 68010; it cannot fail but by a damaged disk or a program that
 * writes into the file: then the record is empty, the set can be neither
 * changed nor saved, and the book tells the user.
 *
 * NUMBERS AND IDS. A record has an id, which never changes and is not used
 * again: keep ids in files and across changes. In memory it has a RecNo, an
 * index that views and look-ups use: valid until the record is deleted, but
 * undoing the deletion may give it another one.
 */
#ifndef GUSREC_H
#define GUSREC_H

#include "gus.h"
#include "gusdoc.h"
#include "gusio.h"
#include "gusmem.h"
#include "gusprint.h"
#include "gustui.h"

typedef struct RecSet RecSet;
typedef u16 RecNo;

#define REC_NONE 0xFFFFU        /* no record; no row; no field */
#define REC_MAX 8000U           /* records of a file */
#define REC_FIELDS 48           /* fields of a schema */
#define REC_SIZE_MAX 7800U      /* bytes of a record as stored */
#define REC_TEXT_MAX 3800U      /* bytes of one field as stored */
#define REC_NAME_MAX 16         /* bytes of a field's name with its NUL */

/* ================= fields ================= */

enum {
    REC_T_TEXT,                 /* one line */
    REC_T_MEMO,                 /* several lines, '\n' between them */
    REC_T_INT,                  /* i32 */
    REC_T_DATE,                 /* 2026-12-29; as a number days since 1970 */
    REC_T_TIME,                 /* 13:05; minutes since midnight */
    REC_T_STAMP,                /* 2026-12-29 13:05; minutes since 1970, in
                                 * local time. No time: an all-day date */
    REC_T_BOOL,                 /* "1" or empty; 1 or 0 */
    REC_T_CHOICE,               /* one of the argument's words, a|b|c; its
                                 * place in the list from 0. Sorts by it */
    REC_T_TAGS,                 /* words separated by commas */
    REC_T_REF                   /* a record of another file, "id text": the
                                 * id and what to show without that file. The
                                 * argument is the file's name in ~/gus; as a
                                 * number the id */
};

typedef struct RecField {
    const char *name, *label;   /* valid until the fields change */
    const char *args;           /* "" if none */
    u8 type;                    /* REC_T_*; an unknown one is a text */
    u8 width;                   /* cells in a list, 0 if not given */
} RecField;

/* A field whose label begins with '-' is kept, exported and searched like any
 * other, but not shown to the user: lists, details, forms and pages leave it
 * out. */
#define rec_hidden(f) ((f)->label[0] == '-')

int rec_field_count(const RecSet *s);
const RecField *rec_field_info(const RecSet *s, int field);
/* Number of a field, -1 if there is none of this name. */
int rec_field(const RecSet *s, const char *name);
/* Word i of a choice field, into buf. Returns 0 if there is none. */
int rec_choice(const RecSet *s, int field, int i, char *buf, u16 size);
/* Value of a header line `%key value` ("title"), into buf, "" if there is
 * none. Not for schema, sort, field, rev and next. */
void rec_prop(const RecSet *s, const char *key, char *buf, u16 size);

/* ================= records ================= */

/* A large file is not looked through when it is opened: its records are found in
 * idle time, by the slices of any view, or at
 * once when a call here needs them all: rec_count(), rec_next() at the end of
 * those that are known, rec_find() of an id that is not among them, every
 * change, saving. In a file of 2,000 records that takes 1.5 s on the 68010,
 * once. A file that turns out to be bad then (a record too long, too many
 * records, no memory) can be neither changed nor saved: these calls return
 * the error, and the book tells the user. */
u16 rec_count(const RecSet *s);
u32 rec_id(const RecSet *s, RecNo no);
/* A few ten thousand cycles in a file of 2,000 records, fast for the record
 * asked for last. */
RecNo rec_find(const RecSet *s, u32 id);
/* Next record after `no` in no particular order, REC_NONE to begin: for
 * walking all. REC_NONE at the end. */
RecNo rec_next(const RecSet *s, RecNo no);

/* Text of a field, cut to size-1 bytes. Returns its full length: 0 is an
 * empty field. */
u16 rec_get(const RecSet *s, RecNo no, int field, char *buf, u16 size);
/* The same as a number, see REC_T_*. Returns 0 if the field is empty or
 * holds no valid value. */
int rec_get_num(const RecSet *s, RecNo no, int field, i32 *v);
int rec_has_tag(const RecSet *s, RecNo no, int field, const char *tag);
/* The different tags in use, sorted, separated by '\n', as many as fit. Walks
 * all records. Returns their number. */
int rec_tags(const RecSet *s, int field, char *buf, u16 size);

/* Whether one of these fields contains a text of at most 31 characters,
 * without regard to capitals. Fast when asked for the same text again. */
int rec_contains(const RecSet *s, RecNo no, const u8 *fields, u16 nfields,
                 const char *text);

/* ---- for a module that keeps an index of its own ---- */
/* Looks at up to n more lines of a file that is not looked through yet.
 * GE_BUSY: there are more, GE_OK: all records are known, or the error for
 * which the file can be neither changed nor saved. The records known so far
 * have numbers below *top. */
int rec_look_on(RecSet *s, u16 n, RecNo *top);
/* The bytes of a record that exists as its line in the file has them
 * (docs/formats/grf.md), without the id: fields separated by tabs, with \t, \n
 * and \\. For reading many records fast; mem_unlock(*h) when done. Until then
 * at most one other record may be looked at, by any call: the block can be
 * needed for the next piece of the file. */
const u8 *rec_lock(const RecSet *s, RecNo no, u16 *len, MemH *h);
/* Field f of such bytes p .. end-1, where end is that of the record; *n is
 * its length. */
const u8 *rec_col(const u8 *p, const u8 *end, int f, u16 *n);
/* What an operation changed, for a DocListener that keeps an index: 'A' a
 * record added, 'D' deleted, 'S' a field of it set (*id is its id), 'P' a
 * header line, 'F' the definition of a field. */
int rec_op_kind(const u8 *op, u16 n, u32 *id);

/* ---- keys ----
 * A few bytes for each record, made by a function of the module from what the
 * record holds, for finding and looking at records without reading them. They
 * follow every change, also one by undo, before DocListeners are called, and
 * lie in the index beside the file: opening the file again reads them from
 * there. The function gets a key of zeros with 0xFFFF in its first two bytes,
 * which is also the key of a number that is not used. It must depend on nothing
 * but the record; if it changes, give the keys another name. */
typedef struct RecKeys RecKeys;
#define REC_KEY_MAX 16
#define REC_KEY_NAME 10                 /* bytes with the NUL */
typedef void (*RecKeyFn)(void *ctx, RecNo no, void *key);
/* size: bytes of a key, a multiple of 2 (of 4 if it has a u32). */
int rec_keys_new(RecKeys **out, RecSet *s, const char *name, u16 size,
                 RecKeyFn fn, void *ctx);
void rec_keys_free(RecKeys *k);         /* before the document is closed */
/* The keys of this name, NULL if there are none; and the ctx they have. */
RecKeys *rec_keys_of(const RecSet *s, const char *name);
void *rec_keys_ctx(const RecKeys *k);
/* Looks at up to n records or does as much work otherwise. 1: there is more to
 * do; the keys of a file with an index are ready after about 20 slices. */
int rec_keys_slice(RecKeys *k, u16 n);
int rec_keys_ready(const RecKeys *k);
/* Of any record; one that is not ready is made for this call. */
void rec_keys_get(const RecKeys *k, RecNo no, void *key);
/* The keys from that of `no` on, *n of them one after the other; NULL if there
 * are none that are known. mem_unlock(*h) when done. */
const void *rec_keys_lock(const RecKeys *k, RecNo no, u16 *n, MemH *h);
/* Ranges: if a key begins with two u16, first and last, finds the records with
 * first <= hi and last >= lo, by number. *at is where to begin, 0; after the
 * call where to go on, REC_NONE at the end. A call looks at up to 512 keys
 * (some 25,000 cycles) and returns how many numbers it wrote to out. */
u16 rec_keys_range(const RecKeys *k, RecNo *at, u16 lo, u16 hi, RecNo *out,
                   u16 max);

/* ---- values as text ---- */
/* Reads a value as it is stored; returns 0 if it is not valid. args is that
 * of the field (choices). */
int rec_num_parse(int type, const char *args, const char *text, i32 *v);
/* The inverse. buf needs 20 bytes, for choices more. */
void rec_num_text(int type, const char *args, i32 v, char *buf, u16 size);
/* Checks what a user typed for a field and gives it the form in which it is
 * stored: dates may be what tui_date_read() knows: "+3", "12 March 1980", 12-29
 * (this year), times 9:5 or 905, words of a choice in any case. today is in
 * days since 1970. GE_FORMAT if it makes no sense. text and out may be the
 * same buffer. */
int rec_check(const RecField *f, const char *text, i32 today, char *out,
              u16 size);

/* ================= changes =================
 * flags as for doc_apply(): DOC_JOIN puts the change into the undo step of
 * the last one. Not from within a callback of a view. */

int rec_set(Doc *d, u32 id, int field, const char *text, int flags);
int rec_set_num(Doc *d, u32 id, int field, i32 v, int flags);
int rec_delete(Doc *d, u32 id, int flags);
/* Header line `%key value`; "" removes it. key is lower case letters. */
int rec_prop_set(Doc *d, const char *key, const char *value, int flags);
/* Adds a field at the end: def is "NAME TYPE LABEL" as in the schema. */
int rec_field_add(Doc *d, const char *def, int flags);
/* Gives a field another definition (label, width, choices). The name and
 * the values stay. */
int rec_field_change(Doc *d, int field, const char *def, int flags);

/* A record being made or edited, outside the set. It takes 8 KB: free it. */
typedef struct RecDraft RecDraft;
/* no: a copy of this record; REC_NONE: an empty new one. */
int rec_draft_new(RecDraft **out, const RecSet *s, RecNo no);
/* Makes a copy a new record (duplicate). */
void rec_draft_as_new(RecDraft *r);
/* Empties a draft, for the next new record. */
void rec_draft_clear(RecDraft *r);
void rec_draft_free(RecDraft *r);
/* '\r' is dropped, and '\n' in all fields but memos a blank. */
int rec_draft_set(RecDraft *r, int field, const char *text);
u16 rec_draft_get(const RecDraft *r, int field, char *buf, u16 size);
/* Adds the new record, or changes the fields that differ, as one undo step
 * (with DOC_JOIN as part of the last one). *id, if not NULL, gets the
 * record's. GE_NOTFOUND if the record was deleted meanwhile. */
int rec_draft_commit(Doc *d, RecDraft *r, int flags, u32 *id);

/* ---- many new records at once ----
 * For importing: the records are gathered into operations of up to 8 KB, which
 * costs a fraction of what one for each takes, in the journal too. Flags as for
 * doc_apply(); all operations of a RecBulk are one undo step. Views get the
 * records at their end and are sorted again in idle time. The ids given are
 * right if nothing else adds records before the flush; the records are there
 * after it. */
typedef struct RecBulk RecBulk;
int rec_bulk_new(RecBulk **out, Doc *d);
int rec_bulk_add(RecBulk *b, const RecDraft *r, int flags, u32 *id);
/* Whether rec_bulk_add() can take it without a flush. */
int rec_bulk_fits(const RecBulk *b, const RecDraft *r);
int rec_bulk_flush(RecBulk *b);
void rec_bulk_free(RecBulk *b);         /* what is not flushed is lost */

/* ---- ids for new records while several people change the file ----
 * A file by itself gives a new record the next id. In a document that is
 * attached to a server two people would take the same one, so there new ids
 * come from ranges that the server has granted this copy
 * (docs/phase3/transform.md, 1.8), and when those are used up adding a record
 * fails with GE_NOIDS. All records that one RecBulk adds have ids from one
 * range, the largest. */
/* on: new ids come from grants only, and there are none yet. 0: as for a file by
 * itself, which is how every document begins. What was granted is forgotten. */
void rec_grant_only(RecSet *s, int on);
/* The n ids from first on are for this copy, from now on and after those it has;
 * turns rec_grant_only() on. None of them may ever have been used, not for a
 * record that is deleted now either. GE_RANGE, GE_EXISTS if it has some of them
 * already, GE_TOOBIG if it has four ranges. */
int rec_grant(RecSet *s, u32 first, u32 n);
u32 rec_grant_left(const RecSet *s);    /* ids granted and not used */
#define REC_ID_LIMIT 0xFFFF0000UL       /* ids are below */

/* ================= the document type ================= */

int rec_type_create(void **model, const char *schema);
/* GE_FORMAT also for a file with another schema. */
int rec_type_load(void **model, IoRd *r, const char *schema);
int rec_type_save(void *model, IoWr *w, int crlf);
void rec_type_destroy(void *model);
int rec_type_complete(void *model, const u8 *op, u16 n, u8 *out, u16 cap,
                      u16 *outlen);
int rec_type_apply(void *model, const u8 *op, u16 n);
int rec_type_invert(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen);
/* Two operations made on the same state: DocType.transform (gusdoc.h), by the
 * table of docs/phase3/transform.md, 1.7.2; and full -> bare. */
int rec_type_transform(const u8 *a, u16 an, u8 aflags, const u8 *b, u16 bn,
                       u8 bflags, DocXf *x);
int rec_type_bare(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen);
/* What the transform tells DocXf.note. The value is the one that was lost, as
 * it is stored: with \t, \n and \\. A key of a record is its id and the number
 * of the field, two varints. */
#define REC_LOST_FIELD 1        /* the other side set the same field later */
#define REC_LOST_RECORD 2       /* the other side deleted the record */
#define REC_LOST_PROP 3         /* a header line; its key */
/* DocType.checksum. It reads all records. 0: the file cannot be read. */
u32 rec_type_checksum(void *model);
void rec_place(const u8 *op, u16 n, DocPlace *first);   /* recplace.c: DocCo.place */
extern const DocCo rec_co;             /* what else co-editing needs */
void rec_type_set_rev(void *model, u32 rev);
u32 rec_type_get_rev(void *model);
extern const DocNames rec_type_names;
extern const DocSteps rec_type_steps;
#define REC_TYPE_REST rec_type_save, rec_type_destroy, rec_type_complete, \
    rec_type_apply, rec_type_invert, rec_type_set_rev, rec_type_get_rev, \
    &rec_type_names, NULL, &rec_type_steps, \
    rec_type_transform, rec_type_bare, rec_type_checksum, 1, \
    &rec_co

RecSet *rec_of(Doc *d);
/* Makes room for a change or a dialog, some 16 KB: what can be made again goes
 * (an index being written, blocks of the file, orders and keys that no window
 * shows). Changes and drafts call it; others may before they allocate. */
void rec_make_room(const RecSet *s);
/* doc_save() for who has no book and closes the file now. index 1: writes its
 * index too, however long that takes (after an import: the next opening is a
 * quick one); 0: only if there was one. */
int rec_doc_save(Doc *d, int index);
/* For who has no book: doc_open() and doc_read() for a record file. The text of
 * a large one then stays in the file, as in a book; with those calls it is
 * taken into memory. The file must keep its path while the document is open. */
int rec_doc_open(Doc **out, const DocType *type, const char *path, int flags,
                 DocOpenInfo *info);
int rec_doc_read(void **model, const DocType *type, const char *path);
/* The name after %schema in a file, to find the module for it. */
int rec_file_schema(const char *path, char *buf, u16 size);

/* ================= views ================= */

/* Up to three fields; the ids decide between equals. Empty values come last
 * in either direction. Text sorts without regard to capitals, by its first
 * 40 bytes. */
typedef struct RecSort {
    u8 n;
    u8 field[3];
    u8 desc;                    /* bit i: field[i] downwards */
} RecSort;

/* What a record must be to be shown; all tests must hold. */
#define REC_HAS 1               /* text contains; field REC_ANY: any field */
#define REC_IS 2                /* text is the same, without regard to
                                 * capitals */
#define REC_BEGINS 3
#define REC_TAGGED 4            /* one of the tags is text */
#define REC_RANGE 5             /* the number is in lo .. hi */
#define REC_EMPTY 6
#define REC_KEY8 7              /* the byte at `field` of a key (RecKeys) is in
                                 * lo .. hi; text is the name of the keys.
                                 * Needs no look at the record: some 200
                                 * cycles. Before the other tests, please. */
#define REC_KEY16 8             /* the same with a u16 */
#define REC_NOT 0x80            /* added: the opposite */
#define REC_ANY 0xFF
#define REC_TESTS 4

typedef struct RecTest {
    u8 op, field;
    i32 lo, hi;
    char text[32];
} RecTest;

typedef struct RecFilter {
    u8 n;                       /* 0: all records */
    RecTest test[REC_TESTS];
} RecFilter;
/* Adds a test; returns it to be filled in, NULL if there is no room. */
RecTest *rec_filter_add(RecFilter *f, int op, int field, const char *text);

typedef struct RecView RecView;

/* What a view reports. Called inside doc_apply() or rec_view_slice(): only
 * take notes and invalidate. */
#define REC_CH_ROW 1            /* the contents of `row` */
#define REC_CH_FROM 2           /* all rows from `row` on, and their count */
#define REC_CH_ALL 3            /* another order or filter */
typedef void (*RecViewFn)(void *ctx, RecView *v, int what, u16 row);

/* A view in the order of the file (sort NULL) or another one. Any number of
 * views; free them before the document is closed. */
int rec_view_new(RecView **out, RecSet *s, const RecSort *sort);
void rec_view_free(RecView *v);
void rec_view_notify(RecView *v, RecViewFn fn, void *ctx);
RecSet *rec_view_set(const RecView *v);

/* Sorting and filtering are work for idle time: these calls only begin it,
 * and rec_view_slice() does it. The old order stays until the new one is
 * ready (a new view has no rows until then); the rows a filter finds appear
 * as they are found, in their final order. On GE_NOMEM nothing changes.
 * While a file is being looked through (above) a view in its order has the
 * rows known so far, and more are added at the end; one in another order is
 * sorted after that. So whoever needs all rows of a view, new or not, calls
 * rec_view_finish() before counting them. The last two orders that views had
 * are kept up: going back to one takes no sort. */
int rec_view_sort(RecView *v, const RecSort *sort);
const RecSort *rec_view_order(const RecView *v);
/* f NULL: no filter. If only the text of a REC_HAS or REC_BEGINS test grew
 * since the last call, just the rows found then are looked at. */
int rec_view_filter(RecView *v, const RecFilter *f);
const RecFilter *rec_view_filtered(const RecView *v);
/* Works for about ms milliseconds. Returns 1 if there is more to do. */
int rec_view_slice(RecView *v, u16 ms);
int rec_view_busy(const RecView *v);
void rec_view_finish(RecView *v);
/* Works until there is a row `row`, for a key that means it and came before
 * it. Returns 0 if there is none. */
int rec_view_wait(RecView *v, u16 row);

u16 rec_view_count(const RecView *v);           /* rows now */
RecNo rec_view_at(const RecView *v, u16 row);   /* REC_NONE beyond the end */
u16 rec_view_row(const RecView *v, RecNo no);   /* REC_NONE: not shown */
/* First row whose first sort field, a text, begins with `prefix`, or if none
 * does, REC_NONE. Some 30,000 cycles whatever the size. */
u16 rec_view_seek(const RecView *v, const char *prefix);
/* For a list that begins at some value: the first row whose first sort field is
 * `value` (as it is stored: "2026-12-29") or comes after it in the order of the
 * view, rec_view_count() if none does. The next ones are rec_view_at() of the
 * rows from there on. REC_NONE if the field cannot have this value. Costs as
 * much as rec_view_seek(). An order that is in the index of the file is there
 * after opening it, without a sort. */
u16 rec_view_from(const RecView *v, const char *value);
/* Whether this row does. */
int rec_view_begins(const RecView *v, u16 row, const char *prefix);

/* ================= books =================
 * Open files shared by windows: the part of a module that is the same for
 * Cards, Cal and Plan. All calls but rec_book_find tell the user about
 * errors, locks and recovered changes. */

typedef struct RecBook RecBook;
struct RecBook {
    RecBook *next;
    Doc *doc;
    RecSet *set;
    u16 uses;                   /* windows */
    u8 drop;                    /* the user does not want the changes ... */
    u32 drop_rev;               /* ... up to this revision */
    u32 seen_rev, seen_at;      /* the last change, and when idle work saw it */
    u32 tried_at;               /* when saving by itself has failed, if */
    i8 failed;                  /* this says why: a GE_* code */
};

/* Call it from the module's init. Then journals are written in idle time,
 * every book that was changed is saved when the user pauses, and app.quit asks
 * about those that cannot be. */
int rec_books_init(void);
/* So long after the last change a book is saved. A test that looks at what is
 * changed, or undoes it, sets REC_REST_NEVER: however slow the machine is, no
 * save comes between its keys. */
#define REC_REST_MS 800
#define REC_REST_NEVER 60000U
extern u16 rec_rest_ms;
/* Opens a file, or shares the one that is open. With create a file that does
 * not exist is made. */
int rec_book_open(RecBook **out, const DocType *type, const char *path,
                  int create);
RecBook *rec_book_find(const char *path);       /* NULL: not open */
/* Saves the changes, if this is the last window, and asks only if that fails.
 * Returns 0 if the window must stay: for can_close. */
int rec_book_ask(RecBook *b);
/* A window has closed; the last one closes the file. */
void rec_book_release(RecBook *b);
/* The changes are safe when this returns (doc_save_begin); the file is written
 * in idle time, by the books. */
int rec_book_save(RecBook *b);
/* For a status line: '*' the document is changed, '+' its file is still being
 * written, '!' that or saving has failed, '~' it had no index, which is being made, or ' '. */
int rec_book_sign(const RecBook *b);
int rec_book_save_as(RecBook *b);       /* asks for the name */
/* Gives the windows of the book the name of the file and the title of the
 * book; w is one of them, or a new one. */
void rec_book_caption(const RecBook *b, TuiWin *w);
/* A change made by the user: says why it failed. */
int rec_book_did(RecBook *b, int status);
/* edit.undo and edit.redo. Returns the id of the record that came back or was
 * changed, 0 if there is none: the highlight goes there, as the next key is
 * meant for what the user sees change. */
u32 rec_book_undo(RecBook *b, int redo);
/* Opens a file that others own for a look-up, or shares it if it is open: it is
 * read only, takes no lock and tells the user nothing (CD-2). */
int rec_book_peek(RecBook **out, const DocType *type, const char *path);
/* The user's file of this name in ~/gus ("cards.grf"). */
int rec_default_path(char *buf, u16 size, const char *name);

/* ================= the list widget =================
 * A table of the rows of a view with a highlight, in a rectangle of a
 * window: a line of titles, then one row a record. The host passes on paint,
 * events, commands and idle, as for an EdView. The highlight stays with its
 * record when rows move. Letters typed go to the next record that begins with
 * them in the sort field. On a monochrome terminal the highlight covers the
 * first column only: moving it sends few bytes. */

typedef struct RecCol {
    u8 field;
    u8 width;                   /* 0: an equal share of what is left */
} RecCol;
#define REC_COLS 8

typedef struct RecList RecList;
struct RecList {
    TuiWin *win;
    RecView *view;
    void *ctx;                  /* for the two hooks */
    /* Text of a cell in place of the field's (an outline's indent), may be
     * NULL. */
    void (*cell)(void *ctx, RecNo no, int col, char *buf, u16 size);
    /* Role (TR_*) of a row that is not highlighted, NULL: TR_TEXT. */
    int (*role)(void *ctx, RecNo no);
    /* The highlight is on another record, or its contents changed; may be
     * called inside doc_apply(). NULL if not wanted. */
    void (*moved)(void *ctx);
    RecCol col[REC_COLS];
    u8 ncols;
    /* the rest is the list's own */
    i16 x, y, w, h;
    u32 cur_id;
    u16 cur, top;
    u16 shown;                  /* stale: rows changed from here on */
    u8 stale, held, turn;
    u8 from, to;                /* lines to be painted in idle time */
    u8 drawn;                   /* those after them are blank */
    char typed[16];
    u8 ntyped;
    u32 typed_at, click_at;
    /* Set after rec_list_init() for marks of colleagues; NULL: none. */
    Doc *doc;
    u8 lead;                    /* the list's own: 1 if there is a column for them
                                 * in front of x */
};

/* Fill in ctx, the hooks and the columns after it. The view's callback is
 * the list's from now on. */
void rec_list_init(RecList *l, TuiWin *w, RecView *v);
void rec_list_place(RecList *l, int x, int y, int w, int h);
/* Before a window with a list whose view is new, or has another order or
 * filter, is painted: finds the first page of rows, if that is a matter of
 * some 0.05 s, so that the first paint shows them. */
void rec_list_begin(RecList *l);
void rec_list_paint(RecList *l);
/* edit.up, down, pageup, pagedown, top, bottom. GE_UNSUPPORTED: not one. */
int rec_list_command(RecList *l, u16 cmd);
#define REC_L_USED 1
#define REC_L_OPEN 2            /* double click */
int rec_list_event(RecList *l, const TuiEvent *ev);     /* 0: not used */
int rec_list_idle(RecList *l);          /* 1: more to do */
RecNo rec_list_at(const RecList *l);    /* highlighted, REC_NONE if empty */

/* ---- colleagues in a shared document (recpeer.c) ---- */
/* TUI_EV_PEERS for a window with n lists of one document, the user being in list cur:
 * 1: it was for it and is answered. On DOC_PRES_LIST the window places its lists
 * again, on PEERS_GO it shows the record app_peers.p->at.at[0]. */
int rec_peers(RecList *l, int n, int cur, int what);
/* The mark of who is on a record, and in this field (1 + its number; 0: in any), or 0;
 * with TUI_EDGE_MORE if there are several. */
u8 rec_peer_mark(const Doc *d, u32 id, u32 field);
void rec_peer_put(TuiWin *w, int x, int y, u8 mark);
/* The same for a command on the highlighted record: if a search has found
 * nothing yet it goes on until it has. */
RecNo rec_list_wait(RecList *l);
void rec_list_go(RecList *l, i32 row);
/* Highlights a record. Returns 0 if the view does not show it. */
int rec_list_show(RecList *l, u32 id);
void rec_list_damage(RecList *l);       /* repaints everything */
void rec_list_cursor(RecList *l);       /* puts the window's cursor on it */

/* Draws the fields of a record that are not empty as lines "Label  value",
 * memos wrapped, in a rectangle of a window. no REC_NONE: blank. */
void rec_detail_paint(TuiWin *w, const RecSet *s, RecNo no, int x, int y,
                      int width, int height);
/* The same in linear mode, "label: value" (recsay.c). */
void rec_say(const RecSet *s, RecNo no);

/* ================= forms =================
 * A dialog made from the schema: fields for text, numbers and dates, boxes
 * for bool, drop-down lists for choices, a button that opens an editor for a
 * memo, a button for references. Labels to 12 cells. */

typedef struct RecForm {
    const char *title;
    const char *topic;          /* help, may be NULL */
    const u8 *fields;           /* those to show, in order; NULL: all */
    u8 nfields;
    u8 first;                   /* field that gets the focus first */
    void *ctx;
    /* Lets the user choose the record for a reference; returns 1 with "id
     * text" in buf. NULL: there is no button, the text can be typed. */
    int (*pick)(void *ctx, int field, char *buf, u16 size);
    /* The values are valid; may refuse them (0) after telling the user. May
     * be NULL. */
    int (*check)(void *ctx, RecDraft *r);
    const Doc *doc;             /* for marks of colleagues; NULL: none */
} RecForm;
/* Edits a draft. IDOK: the draft has the new values, to be committed.
 * Shows at most 32 fields; the dialog has two columns if it needs them. With
 * fields NULL those that are hidden are left out. */
int rec_form_run(const RecForm *f, RecDraft *r);
/* Edits a text of several lines in a window of its own, modally. IDOK if it
 * was changed. size at most REC_TEXT_MAX + 1. */
int rec_memo_edit(const char *title, char *text, u16 size);

/* ================= files of other programs ================= */

/* CSV (RFC 4180), the first line has the field names. All fields, the rows of
 * the view in its order. */
int rec_csv_write(RecView *v, IoWr *w, int crlf);
/* Adds the records of a CSV file as one undo step. The first line names the
 * fields, by name or label; columns without a field are ignored and counted
 * in *unknown. Values that are not valid for a field are left out. *added
 * counts the records. After an error those before it stay (undo takes them
 * back). GE_FORMAT: the first line names no field. step, if not NULL, is
 * called after each record and may stop the import with an error. */
typedef int (*RecStepFn)(void *ctx, u16 added);
int rec_csv_read(Doc *d, IoRd *r, u16 *added, u16 *unknown, RecStepFn step,
                 void *ctx);

/* ================= printing ================= */

#define REC_P_LIST 0            /* a table with rules, one row a record */
#define REC_P_CARDS 1           /* a paragraph a record: head and lines */
#define REC_P_LABELS 2          /* sheets of labels */
#define REC_P_ENVELOPES 3       /* an envelope a record (CD-7) */

typedef struct RecPrint {
    RecView *view;              /* must not change while a job runs */
    u8 kind;                    /* REC_P_* */
    const char *title;          /* heading of lists and cards, may be NULL */
    RecCol col[REC_COLS];       /* list: width is the share of the line */
    u8 ncols;
    /* Cards and labels: line i of a record into buf; returns 0 after the
     * last. NULL: the fields that are not empty. */
    int (*line)(void *ctx, RecNo no, int i, char *buf, u16 size);
    void *ctx;
    u8 across, down;            /* labels on a sheet */
    PrLen lw, lh;               /* size of a label */
    u8 envelope;                /* envelopes: rec_envelope() */
    const char *sender;         /* lines ended by '\n', may be NULL */
} RecPrint;
/* Name and size of envelope i, from 0; NULL after the last. */
const char *rec_envelope(int i, PrLen *w, PrLen *h);
/* By its name, in any case and without blanks and dots ("no10"); -1. */
int rec_envelope_named(const char *name);

typedef struct RecPrinter RecPrinter;
/* Makes a source for pr_job_begin(). The settings are copied. For labels
 * *page gets the margins that the sheet of labels needs. */
int rec_print_new(RecPrinter **out, const RecPrint *p, PrPage *page,
                  PrSource *src);
void rec_print_free(RecPrinter *r);
/* Runs a whole job: writes the pages to w. ui: with a progress box, and Esc
 * cancels. */
int rec_print_run(const RecPrint *p, const PrDriver *drv, IoWr *w, int ui,
                  u16 *pages);
/* Asks how (kinds: bits 1 << REC_P_*) and where to, and prints. */
void rec_print_dialog(RecPrint *p, int kinds);
/* Puts a job of a module with records into the print queue of the session, to a
 * file or, with path "", to a printer, "" being the usual one. The source is
 * one that app_print_copy() can take. */
struct AppPrint;
int rec_print_queue(struct AppPrint *a, const char *path, const char *printer);
/* The printed form of a file by its extension, NULL: none (ps, pdf, pcl,
 * prn). */
const PrDriver *rec_print_driver(const char *ext);

#endif
