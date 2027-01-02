/* docpres.h -- who else is in a shared document, and where
 * (docs/phase3/server.md, 5.5).
 *
 * docrem.c gives what WHO and PRESENCE say and sends what is to be sent. The places are
 * kept as places in this model: every operation that is applied moves them. Nothing is
 * computed from them but marks on the screen.
 *
 * A place is there twice. `at` is the truth; `shown` is what the windows have painted
 * and will paint. Both move with the text, so that whatever is painted again for other
 * reasons looks as before; only doc_pres_idle() makes them equal, and has both the old
 * place (`was`) and the new one painted, a row at a time. So a window paints `shown` and
 * never looks at `at`.
 *
 * A key moves no places: what the user does is noted, and done to them as soon as no key
 * waits. Cells that are painted before that have no marks (doc_peers_now()); they get
 * them when he rests. */
#ifndef DOCPRES_H
#define DOCPRES_H

#include "doclink.h"
#include "guslink.h"
#include "lkauth.h"

#define DOC_PRES_MS 500         /* between two paintings, or two PRESENCEs, and after
                                 * the last batch */
#define DOC_PRES_QUIET 1000     /* the others' changes have stopped for so long */
#define DOC_PRES_AWAY 300000UL  /* without a key: LK_PRES_IDLE */

#define DOC_PRES_LATE 400       /* some 40 typed characters without a moment between */

typedef struct DocPeer {
    struct DocPeer *next;       /* by their marks */
    u8 slot, mark, role;
    u8 idle;                    /* he has not touched a key for 5 minutes */
    u8 torn;                    /* something was painted without him */
    u8 row;                     /* 1 + the row from which the windows have `was` and
                                 * `shown` to paint; 0: it is done */
    u32 drawn_at;
    DocPlace at, shown, was;
    char user[LK_USER_MAX + 1];
    char full[LK_FULL_MAX + 1];
} DocPeer;

#define DOC_PT_PAINT 1          /* a colleague has moved, or was left out */
#define DOC_PT_REST 2           /* DOC_PRES_REST */
#define DOC_PT_OWN 4            /* his own place may have to be sent */

typedef struct DocPres {
    DocPeer *first;
    u8 count;
    u8 own_slot;
    u8 from;                    /* the slot whose changes are being applied */
    u8 on;                      /* it listens to the document */
    u8 due;                     /* his own place has to go out again: somebody has
                                 * come, or */
    u8 crossed;                 /* changes of others may have crossed the last one */
    u8 idle;                    /* as he was last told of */
    u32 sent_at, heard_at;      /* the last PRESENCE; the last change of others */
    DocPlace own;               /* where the others take him to be */
    u8 todo;                    /* DOC_PT_* */
    u8 skipped;                 /* doc_peers_now() said no */
    u32 stamp;                  /* of the last input that was looked at */
    const u8 *op;               /* DOC_PRES_MOVE: an operation */
    u16 opn;
    u16 nlate;                  /* operations that the places have not followed: */
    u8 late[DOC_PRES_LATE];     /* slot, length (u16), operation */
} DocPres;

/* What the windows are told (doc_pres_host). */
#define DOC_PRES_HIDE 1         /* p->shown is about to change, or p to go: what it
                                 * shows has to be painted */
#define DOC_PRES_SHOW 2         /* p has moved: one row, from number p->row - 1 on, in
                                 * which p->was and p->shown are not the same, is to
                                 * be painted. Returns 2 + that row, 0: there is none */
#define DOC_PRES_LIST 3         /* somebody has come or gone; p is NULL */
#define DOC_PRES_REST 4         /* the user rests: for what can have moved on the
                                 * screen without them. 1: not yet, ask again */
/* What the windows are asked. */
#define DOC_PRES_ASK 5          /* 1: *own is where he is; 0: he is in another
                                 * document, or the window does not know */
#define DOC_PRES_STILL 6        /* own->at[0]: ms since the last key; at[1]: another
                                 * number after each input */

/* What its type knows. */
#define DOC_PRES_MOVE 10        /* own and what follows it move with d->pres->op */

/* NULL: nobody shows anything, and nothing is sent. */
typedef int (*DocPresHost)(Doc *d, int what, const DocPeer *p, DocPlace *own);
extern DocPresHost doc_pres_host;

/* The first of the colleagues, NULL: nobody, or it is not shared. Every painting asks:
 * where no document has any, that is one look at doc_pres_any. */
#define doc_peers(d) (doc_pres_any ? doc_peers_of(d) : (DocPeer *)NULL)
extern u8 doc_pres_any;         /* documents with colleagues */
DocPeer *doc_peers_of(const Doc *d);
/* The same for who paints them in a text or a workbook: NULL, too, while their places
 * are late. They are painted later then. */
DocPeer *doc_peers_now(const Doc *d);
/* Before `at` is used for anything. */
void doc_pres_settle(Doc *d);

/* Their marks as the last line has them: four, or three and how many more there are.
 * "" for nobody. */
#define DOC_PRES_MARKS 7
void doc_pres_marks(const Doc *d, char *buf);

/* ---- for docrem.c ---- */
/* *at is the DocPres of a channel, and d its document or NULL as long as there is none.
 * It is made by the first WHO. */
int doc_pres_who(DocPres **at, Doc *d, u8 own_slot, const LkMsg *m);
void doc_pres_came(DocPres *s, Doc *d, const LkMsg *m);     /* PRESENCE */
void doc_pres_join(DocPres *s, Doc *d);     /* the document is there and attached */
void doc_pres_end(DocPres **at, Doc *d);    /* the link is gone: so are they */
const char *doc_pres_name(const DocPres *s, int slot);      /* "" */
/* One slice: paints a row of what has moved, or looks at the user's own place. 1: m, with
 * the numbers in buf, is to be sent. m NULL: nothing can be sent now. Nothing has changed:
 * next to nothing is done. */
#define DOC_PRES_BUF (5 * DOC_PLACE)
int doc_pres_idle(DocPres *s, Doc *d, u32 now, u16 *due, LkMsg *m, u8 *buf);

#endif
