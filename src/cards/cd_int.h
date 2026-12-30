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
    CF_BDAY, CF_CAT, CF_NOTE, CF_ANNIV, CF_COUNT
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
    u32 due_at;                 /* start of the pause before they change */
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
    u8 labels;
} CdPrint;
void cd_print_setup(RecPrint *p, CdPrint *c, RecView *v, int kind);

/* ---- vCard (cdvcard.c) ---- */
/* Adds the cards of a file of version 2.1, 3.0 or 4.0 as one undo step. What
 * has no field goes to the notes; pictures and the like are left out. */
int cd_vcard_read(Doc *d, IoRd *r, u16 *added, RecStepFn step, void *ctx);
/* Writes the rows of the view as version 3.0. */
int cd_vcard_write(RecView *v, IoWr *w);

/* ---- formats by name (cdconv.c) ---- */
#define CD_NONE 0
#define CD_CSV 1
#define CD_VCF 2
#define CD_PAGES 3              /* what rec_print_driver() knows */
int cd_format(const char *name);
/* Reads a file into the book, or writes the rows of a view. ui: with a
 * progress box. */
int cd_import(Doc *d, OsFile f, int fmt, int ui, u16 *added, u16 *unknown);
int cd_export(RecView *v, OsFile f, const char *fmt, int kind, int ui);

int cd_batch(int argc, char **argv);

#endif
