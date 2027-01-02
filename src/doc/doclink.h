/* doclink.h -- a document that several people change at a time (SY-9, SY-10,
 * SY-15): the client's side of it, struct DocLink, and the server's, struct
 * DocSrv. docs/phase3/transform.md, 2 and 3.
 *
 * Neither knows how messages travel. Whoever has the line (ICD-10) gives what came
 * to doc_link_msg() or doc_srv_msg(), and gets what is to be sent through a
 * function; on one line messages keep their order. A model is changed by its
 * editor as always, with doc_apply(), doc_undo() and doc_redo(). */
#ifndef DOCLINK_H
#define DOCLINK_H

#include "gusdoc.h"
#include "docxf.h"

/* ================= messages ================= */

/* client to server */
#define DOC_M_OP 1          /* rev: what it is based on, seq, ops, names */
#define DOC_M_CATCHUP 2     /* rev: what he has. The answer is a REMOTE for each
                             * later revision and JOINED, or STALE */
/* server to client */
#define DOC_M_ACK 3         /* his batch seq has become revision rev */
#define DOC_M_REMOTE 4      /* revision rev: who, ops, names, notes. seq is that
                             * of his own batch, if it is one, else 0 */
#define DOC_M_NAK 5         /* his batch seq is refused: why, who */
#define DOC_M_STALE 6       /* rev is now. In answer to OP (seq): based on
                             * something too old; to CATCHUP (seq 0): he needs
                             * the document anew */
#define DOC_M_JOINED 7      /* rev is now, seq his last batch that was taken */
#define DOC_M_CHECK 8       /* the checksum sum of revision rev */

/* The lists belong to the sender: whoever gets a message copies what he wants to
 * keep. */
typedef struct DocMsg {
    u8 kind;
    u32 rev, seq, sum;
    int why;                /* NAK: a GE_ code, or DOC_XF_REFUSE */
    const char *who;        /* never NULL */
    DocOps ops;
    /* One record each for the numbers of names in ops: number (1 byte), name. */
    DocOps names;
    /* One each for what this batch has taken from the receiver: `what` of
     * DocXf.note, length of the key (1 byte), key, value, perhaps cut. */
    DocOps notes;
} DocMsg;
#define DOC_NOTE_MAX 120    /* bytes of the value, */
#define DOC_NOTE_KEY 100    /* and of the key */

/* ================= the client ================= */

/* What the user is to be told. */
#define DOC_L_NOTE 1        /* a change of his lost: note */
#define DOC_L_BACK 2        /* his last `steps` changes were taken back: who, why */
#define DOC_L_GONE 3        /* undo: nothing of this change is left */
#define DOC_L_KEPT 4        /* undo: this can no longer be taken back */
/* And these end it: the link is dead, DocLink.lost says why, and the document has
 * to be fetched anew from the server. Work that the server does not have is in the
 * journal. */
#define DOC_L_BROKEN 5      /* no memory or a full disk at the wrong moment */
#define DOC_L_DIVERGED 6    /* the checksum is another */
#define DOC_L_STALE 7       /* away for too long */
#define DOC_L_FULL 8        /* more unsent work than there is room for */

typedef struct DocTold {
    u8 what;                /* DOC_L_* */
    u8 why;                 /* BACK: 0 two changes do not go together, else a
                             * positive GE_ code: the server's reason */
    u16 steps;
    const char *who;        /* or "" */
    const DocNote *note;
} DocTold;

/* What a link needs of those around it. */
typedef struct DocHost {
    /* Not GE_OK: the line is dead; doc_link_down() will follow. */
    int (*send)(void *ctx, Doc *d, const DocMsg *m);
    void (*tell)(void *ctx, Doc *d, const DocTold *t);
} DocHost;

/* States. */
#define DOC_S_SYNCED 0      /* nothing is under way */
#define DOC_S_WAITING 1     /* a batch is */
#define DOC_S_DETACHED 2    /* there is no line: work goes on */
#define DOC_S_RESYNC 3      /* waiting for the others' batches */
#define DOC_S_LOST 4        /* see DocLink.lost */

#ifdef GUS_DOS
#define DOC_OWN_MAX 4096U   /* bytes of own operations that the server has not
                             * acknowledged, but always room for one */
#define DOC_UNDO_MAX 8192U  /* of the lists for undo and redo together */
#else
#define DOC_OWN_MAX 16384U
#define DOC_UNDO_MAX 32000U
#endif
#define DOC_OWN_OPS 64
#define DOC_LAST_MAX 512    /* a longer operation is not joined to */
#define DOC_SEND_MS 100     /* between two batches */
#define DOC_NOTES 32        /* conflicts that are kept */
#define DOC_WHO 4           /* authors whose index is remembered */

typedef struct DocWho {
    u32 index[DOC_WHO];
    char name[DOC_WHO][32];
    u8 n, next;
} DocWho;

/* In the lists for undo: an operation of somebody else. */
#define DOC_OTHERS 0x80

typedef struct DocLink {
    const DocHost *host;
    void *ctx;
    u8 state, lost;
    u8 flying;              /* seq is under way; all its operations can have
                             * come to nothing since */
    u32 srv_rev;            /* the server's revision that is in the model */
    u32 seq;                /* of the last batch sent */
    DocOps fly, buf;        /* own operations: sent, and not yet */
    DocOps undo, redo;      /* 2.2. Empty, or begins with the first operation of
                             * a step */
    u32 clean_off;          /* where in the journal the model was exactly this */
    u32 clean_rev;          /* revision; 0: the journal does not have it */
    u32 sent_at;
    u32 step_off;           /* the last step, while it is all in buf: where it
                             * begins in the journal; 0: it is not */
    u16 step_at, step_n;    /* and there; operations before it */
    u16 last_n;             /* the last operation of buf in full, in last; 0:
                             * it is not to be joined to */
    u16 last_at;            /* where it is in buf */
    u8 last_undo;           /* the last of undo is its inverse */
    u8 stepping;            /* an undo or redo is under way */
    MemH notes;             /* DocNote[DOC_NOTES], a ring */
    u16 nnotes;             /* ever */
    u16 back_steps;         /* the user is to be told of after the catch-up */
    u8 back_why;
    char back_who[32];
    DocWho who;
    u8 last[DOC_LAST_MAX];
} DocLink;

/* Attaches an open document that is the server's revision rev, and nothing
 * else. Grants are given to the model afterwards. Its undo steps are forgotten.
 * seq: the last batch that the server had from this client. GE_UNSUPPORTED: its
 * type cannot; GE_PERM: read-only, or no journal; GE_VERSION: an old journal. */
int doc_link_open(Doc *d, const DocHost *host, void *ctx, u32 rev, u32 seq);
/* Ends it: the document goes on alone. Nothing if it is not attached. */
void doc_link_close(Doc *d);
DocLink *doc_link(Doc *d);              /* NULL: not attached */
/* A message came. An error is the line's: the message was no good, and the line
 * is to be closed. */
int doc_link_msg(Doc *d, const DocMsg *m);
/* The line is gone; it is there again. */
void doc_link_down(Doc *d);
void doc_link_up(Doc *d);
/* Sends what there is now, if nothing is under way; doc_tick() does that every
 * DOC_SEND_MS. */
void doc_link_send(Doc *d);
/* Conflicts, the newest first; GE_NOTFOUND. */
int doc_link_note(Doc *d, u16 i, DocNote *note);

/* ================= the server ================= */

#define DOC_SRV_BACK 256    /* batches that a client may be behind */
#define DOC_SRV_CLIENTS 32
#ifdef GUS_DOS
#define DOC_SRV_MEM 4096U   /* of the last ones in memory: tests only */
#else
#define DOC_SRV_MEM 16384U
#endif

typedef struct DocSrv DocSrv;
typedef struct DocSrvHost {
    /* To client c. */
    void (*send)(void *ctx, int c, const DocMsg *m);
    /* Whether the role of client c allows an operation (SY-13): GE_OK, GE_PERM.
     * NULL: it does. */
    int (*may)(void *ctx, int c, const u8 *op, u16 n);
    /* Whether a REMOTE with lists of so many bytes fits the messages of everybody:
     * 1, 0 if it does without the notes, GE_TOOBIG (lk_remote_fits()). A batch that
     * does not is refused. NULL: everything does. */
    int (*fits)(void *ctx, u16 ops, u16 names, u16 notes);
} DocSrvHost;

/* Serves an open document as revision rev. It is not to be changed by others
 * after that. */
int doc_srv_open(DocSrv **out, Doc *d, const DocSrvHost *host, void *ctx,
                 u32 rev);
/* What is known of a client from before, by his number. */
typedef struct DocSrvSlot {
    const char *name;           /* NULL: nobody has this number */
    u32 seq, rev;               /* his last batch that was taken, as far as it was
                                 * noted: the journal can have later ones */
    u32 since;                  /* the revision at which he got the number: batches up
                                 * to there are of somebody who had it before */
} DocSrvSlot;
/* The same for a document that was served before: what is known comes back from its
 * journal, from offset from_off on, where revision from_rev begins, or the numbering
 * with from_rev: a place that doc_srv_places() or doc_srv_off() has told, and not later than
 * the state that slot has. A batch that is not complete there is taken back; else nothing is
 * written. GE_FORMAT: that is no such place, or there are changes that no client has
 * made; nothing was changed. */
int doc_srv_resume(DocSrv **out, Doc *d, const DocSrvHost *host, void *ctx,
                   u32 from_rev, u32 from_off, const DocSrvSlot *slot, int nslots);
/* Reads the journal once and tells where the numbering begins (rev 0) and where each
 * revision does that is a multiple of `every`. After another rev 0 only what follows
 * counts. */
int doc_srv_places(Doc *d, u16 every, int (*tell)(void *ctx, u32 rev, u32 off),
                   void *ctx);
/* Less than DOC_SRV_BACK and DOC_SRV_MEM: how many batches a client may be behind
 * (1 to DOC_SRV_BACK), and how many bytes of them are kept in memory; the others
 * are read from the journal. Before anybody joins. */
void doc_srv_limit(DocSrv *s, u16 back, u16 mem);
void doc_srv_close(DocSrv *s);          /* not the document */
/* A client comes, or comes back (c is the number he had, else -1); he gets
 * REMOTEs from now on. Returns the number, or GE_TOOBIG. */
int doc_srv_join(DocSrv *s, int c, const char *name);
void doc_srv_leave(DocSrv *s, int c);   /* his line is gone */
/* His number is free for somebody else. */
void doc_srv_forget(DocSrv *s, int c);
/* OP or CATCHUP from him. Everything is answered with messages; an error means
 * that the document is not to be served any more. */
int doc_srv_msg(DocSrv *s, int c, const DocMsg *m);
/* Sends all a CHECK. */
void doc_srv_check(DocSrv *s);
u32 doc_srv_rev(const DocSrv *s);
u32 doc_srv_seq(const DocSrv *s, int c);    /* his last batch that was taken */
/* The other numbers of DocSrvSlot. */
void doc_srv_slot(const DocSrv *s, int c, DocSrvSlot *slot);
/* Who has an older revision than this cannot catch up. */
u32 doc_srv_oldest(const DocSrv *s);
/* Where revision rev begins in the journal, or the numbering if it is the one that was
 * there then; 0: that is not known (any more). */
u32 doc_srv_off(const DocSrv *s, u32 rev);
/* Where the next one will begin. */
u32 doc_srv_end(const DocSrv *s);
/* The revision that the saved file is. GE_NOTFOUND: older than doc_srv_oldest(). */
int doc_srv_filed(const DocSrv *s, u32 *rev);
/* How far a file is that is being written in steps, in bytes; of: about. */
void doc_srv_saving(const DocSrv *s, u32 *done, u32 *of);

/* ================= for the files of gusdoc ================= */

/* doc_apply() has done it: the full operation is in doc_opfull, and in the journal
 * at off. */
void doc_link_did(Doc *d, u16 n, u32 off, int jflags, int origin);
int doc_link_cancel(Doc *d);            /* doc_cancel */
int doc_link_step(Doc *d, int redo);    /* doc_undo, doc_redo */
void doc_link_tick(Doc *d, u32 now);
/* The link is of no use any more: DOC_L_*. */
void doc_link_fail(Doc *d, int why);
void doc_link_free(Doc *d);             /* its memory */
/* docsync.c: takes everything back to the clean point and asks for what came
 * after it. */
void doc_resync(Doc *d, int why, const char *who);
int doc_link_ask(Doc *d);               /* CATCHUP */
/* Applies a list one by one, for client and server; x is not changed. done is
 * that of the server: gets each that was applied in its bare form, after it was
 * asked DocCo.clash; else NULL. */
int doc_apply_list(Doc *d, const DocOps *x, int jflags, u32 author,
                   DocOps *done);
/* An operation in a block of its own, about to be applied by an undo or by the
 * server: in its place one that has in full what other replicas may not know any
 * more (DocCo.whole). */
int doc_in_full(Doc *d, u8 **buf, u16 *n);
/* Gives the operations of l the numbers that this model has for `names`. */
int doc_names_in(Doc *d, DocOps *l, const DocOps *names);
/* Collects the names for the numbers in l. */
int doc_names_out(Doc *d, const DocOps *l, DocOps *names);
/* The index of an author in the journal; writes an entry for a new one. */
int doc_who(Doc *d, DocWho *w, const char *name, u32 *index);
/* For DocXf.kind_of. */
typedef struct DocKinds {
    Doc *d;
    const DocOps *list[4];
} DocKinds;
int doc_kind_of(const DocKinds *k, u16 id);
/* Adds what DocXf.note was told to a list as DocMsg.notes has it. */
void doc_note_put(DocOps *l, int what, const u8 *key, u16 klen, const u8 *value,
                  u16 vlen, u8 flags);

#endif
