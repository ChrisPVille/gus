/* cd_int.h -- private to Cards and its tests. */
#ifndef CD_INT_H
#define CD_INT_H

#include "gusrec.h"
#include "rec_int.h"
#include "guscards.h"
#include "app_int.h"
#include "gusos.h"

/* The fields Cards knows, in the order of STR_CD_SCHEMA. A file may have
 * them in another order, and more. */
enum {
    CF_NAME, CF_GIVEN, CF_ORG, CF_TITLE, CF_PHONE, CF_HOME, CF_MOBILE, CF_FAX,
    CF_EMAIL, CF_WEB, CF_STREET, CF_CITY, CF_REGION, CF_POSTCODE, CF_COUNTRY,
    CF_BDAY, CF_CAT, CF_NOTE, CF_ANNIV,
    CF_KIND, CF_MEMBERS,        /* hidden: "group", and the ids in it */
    CF_COUNT
};
typedef struct CdMap {
    u8 f[CF_COUNT];             /* their numbers in a file */
} CdMap;
void cd_map(CdMap *m, const RecSet *s);

extern const DocType cd_type;

/* A window. */
typedef struct CdWin CdWin;
struct CdWin {
    CdWin *next;
    TuiWin *win;
    RecBook *book;
    RecView *view;
    RecList list;
    CdMap map;
    char find[32];              /* text looked for */
    char tag[32];               /* category shown, "" for all */
    u8 finding;                 /* letters go to `find` */
    u8 due;                     /* the details are of another record */
    char sign;                  /* rec_book_sign() on the status line */
};
extern CdWin *cd_wins;

int cd_open(const char *path);

/* ---- names and addresses (cdtext.c) ---- */
/* "Lovelace, Ada" for lists, "Ada Lovelace" for people. */
void cd_sort_name(const RecSet *s, const CdMap *m, RecNo no, char *buf,
                  u16 size);
void cd_name(const RecSet *s, const CdMap *m, RecNo no, char *buf, u16 size);
/* Line i of a postal address, 0 after the last. */
int cd_address(const RecSet *s, const CdMap *m, RecNo no, int i, char *buf,
               u16 size);
/* Line i of the printed card. */
int cd_card_line(const RecSet *s, const CdMap *m, RecNo no, int i, char *buf,
                 u16 size);
/* Before a draft is kept: a company without a person sorts by its name.
 * Returns 0 if the draft has neither. */
int cd_complete(RecDraft *r, const CdMap *m);
/* Sets a print up for the rows of a view. ctx is a CdPrint that must stay. */
typedef struct CdPrint {
    const RecSet *set;
    CdMap map;
    const RecPrint *print;      /* its kind may be changed by the dialog */
    char title[40];
    char sender[200];
} CdPrint;
void cd_print_setup(RecPrint *p, CdPrint *c, RecView *v, int kind);

/* ---- vCard (cdvcard.c) ---- */
/* Adds the cards of a file of version 2.1, 3.0 or 4.0 as one undo step. What
 * has no field goes to the notes; pictures and the like are left out. */
int cd_vcard_read(Doc *d, IoRd *r, u16 *added, RecStepFn step, void *ctx);
/* Writes the rows of the view as version 3.0. */
int cd_vcard_write(RecView *v, IoWr *w);
/* One contact, for the clipboard. */
int cd_vcard_one(const RecSet *s, RecNo no, IoWr *w);

/* ---- formats by name (cdconv.c) ---- */
#define CD_NONE 0
#define CD_CSV 1
#define CD_VCF 2
#define CD_PAGES 3              /* what rec_print_driver() knows */
int cd_format(const char *name);
/* Reads a file into the book, or writes the rows of a view. ui: with a
 * progress box. */
int cd_import(Doc *d, OsFile f, int fmt, int ui, u16 *added, u16 *unknown);
/* kind: REC_P_*, for envelopes with rec_envelope() number << 4. */
int cd_export(RecView *v, OsFile f, const char *fmt, int kind, int ui);

int cd_batch(int argc, char **argv);

/* ---- groups (cdgroup.c; CD-5) ----
 * A group is a record with kind "group"; members holds the ids of contacts and
 * of other groups, separated by commas. */
#define CD_MEMBERS 600          /* ids in a group, and people it means */
int cd_is_group(const RecSet *s, const CdMap *m, RecNo no);
/* The ids a text of the field members has. */
u16 cd_ids(const char *text, u32 *id, u16 max);
void cd_ids_text(const u32 *id, u16 n, char *buf, u16 size);
/* The people a group means, those of its groups too, everybody once. A contact
 * means himself. id has room for CD_MEMBERS. */
u16 cd_people(const RecSet *s, const CdMap *m, u32 of, u32 *id);
/* Line i of the names in a group; 0 after the last. */
int cd_member_line(const RecSet *s, const CdMap *m, RecNo no, int i, char *buf,
                   u16 size);
/* The form for a group; no REC_NONE: a new one. Returns its id, 0: none. */
u32 cd_group_edit(CdWin *w, RecNo no);
void cd_group_add(CdWin *w, RecNo no);  /* puts a contact into one */
void cd_group_paint(CdWin *w, RecNo no, int x, int y, int width, int height);
/* Linear mode (cdsay.c): TUI_LN_*. */
void cd_ln(CdWin *w, u16 what);

/* ---- fields of the user's own (cdfield.c; CD-8) ----
 * A field of the file that is not in STR_CD_SCHEMA. */
#define CD_CUSTOM 12
/* Number of the i-th one that is shown, -1 after the last. */
int cd_custom(const RecSet *s, const CdMap *m, int i);
void cd_fields_dialog(CdWin *w);
/* A test for what the user looks for: "word", or "label:word" for one field. */
void cd_find_test(RecFilter *f, const RecSet *s, const char *text);

/* ---- choosing a contact (cdpick.c) ---- */
/* One of this book only. 0: none was chosen. */
u32 cd_pick_in(RecBook *b);
#define CD_BOOKS 4              /* books of others (CD-2) */
/* The path of one of them from the settings; "" if there is none. */
void cd_shared(int i, char *path, u16 size);
void cd_books_dialog(void);

/* ---- two cards for one person (cddup.c; CD-6) ---- */
typedef struct CdPair {
    u32 a, b;                   /* ids, a < b */
} CdPair;
#define CD_PAIRS 500
/* Finds pairs that may be the same: name, e-mail or a telephone number are, but
 * for capitals, signs and the like. Those the user called different are left
 * out. step is told how far it is, 0 to 1000, and may stop it. */
int cd_dup_find(const RecSet *s, CdPair *out, u16 max, u16 *n,
                int (*step)(u16 permille));
/* How a field of the pair is taken over. */
enum { CD_TAKE_A, CD_TAKE_B, CD_TAKE_BOTH };
u8 cd_dup_proposal(const RecSet *s, RecNo a, RecNo b, int field);
/* Makes one of two, as one undo step: a stays, with how[field] of each; the
 * second value of CD_TAKE_BOTH goes to the notes if the field holds only one.
 * Groups that had b have a. */
int cd_dup_merge(Doc *d, u32 a, u32 b, const u8 *how);
int cd_dup_differ(Doc *d, u32 a, u32 b);
void cd_dup_dialog(CdWin *w);

/* ---- history with a contact (cdhist.c; CD-11) ---- */
void cd_history(CdWin *w, RecNo no);

#endif
