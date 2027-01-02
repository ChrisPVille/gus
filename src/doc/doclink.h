/* doclink.h -- a document that several people change at a time (SY-9, SY-10,
 * SY-15): the client's side of it, struct DocLink, and the server's, struct
 * DocSrv. docs/phase3/transform.md, 2 and 3.
 * What a client does after it was away for long, or starts again, is in docmerge.c
 * (8.1 to 8.4).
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
                             * later revision and JOINED, or STALE. most: if
                             * more than that many have to come he wants STALE
                             * instead (0: he takes all) */
/* server to client */
#define DOC_M_ACK 3         /* his batch seq has become revision rev */
#define DOC_M_REMOTE 4      /* revision rev: who, ops, names, notes. seq is that
                             * of his own batch, if it is one, else 0 */
#define DOC_M_NAK 5         /* his batch seq is refused: why, who */
#define DOC_M_STALE 6       /* rev is now. In answer to OP (seq): based on
                             * something too old; to CATCHUP (seq 0): more than
                             * `most` have to come, or with why GE_NOTFOUND: they
                             * are not there any more, and he needs the document
                             * anew */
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
    u32 most;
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
#define DOC_L_BROKEN 5      /* no memory or a full disk at the wrong moment,
                             * or a batch that cannot be applied */
#define DOC_L_DIVERGED 6    /* the checksum is another */
#define DOC_L_STALE 7       /* the server does not have any more what has come
                             * since he was there; name: where his version is, or
                             * NULL, if that could not be written */
/* After he was away, or had more to send than goes into memory. */
#define DOC_L_MERGED 8      /* his work and the others' are one: steps of his,
                             * theirs, and both: so many places both have changed.
                             * lost: steps of his that could not be had; name:
                             * the file that has them, or NULL */
#define DOC_L_LATER 9       /* not done, why: no memory, a full disk, his Esc.
                             * Everything is as before; doc_link_up() tries
                             * again */

typedef struct DocTold {
    u8 what;                /* DOC_L_* */
    u8 why;                 /* BACK: 0 two changes do not go together, else a
                             * positive GE_ code: the server's reason */
    u16 steps;
    const char *who;        /* or "" */
    const DocNote *note;
    u16 theirs, both, lost;
    const char *name;
} DocTold;

/* Some of his work does not go together with what the others did meanwhile. */
typedef struct DocAsk {
    u16 steps;              /* so many changes of his */
    char of[20];            /* all on this sheet; or "" */
    const char *name;       /* the file that would have his version */
} DocAsk;
#define DOC_ASK_KEEP 0      /* write that file, and merge the rest */
#define DOC_ASK_DROP 1      /* merge the rest */
#define DOC_ASK_LATER 2     /* leave all as it is, without the server */

/* What a link needs of those around it. */
typedef struct DocHost {
    /* Not GE_OK: the line is dead; doc_link_down() will follow. */
    int (*send)(void *ctx, Doc *d, const DocMsg *m);
    void (*tell)(void *ctx, Doc *d, const DocTold *t);
    /* DOC_ASK_*. May show a dialog: messages that come meanwhile can be given to
     * doc_link_msg() as always. NULL: DOC_ASK_KEEP. */
    int (*ask)(void *ctx, Doc *d, const DocAsk *a);
} DocHost;

/* States. */
#define DOC_S_SYNCED 0      /* nothing is under way */
#define DOC_S_WAITING 1     /* a batch is */
#define DOC_S_DETACHED 2    /* there is no line: work goes on */
#define DOC_S_RESYNC 3      /* waiting for the others' batches */
#define DOC_S_LOST 4        /* see DocLink.lost */
#define DOC_S_MERGE 5       /* as RESYNC, but what comes is put aside until all is
                             * there, and work goes on as if DETACHED */

#ifdef GUS_DOS
#define DOC_OWN_MAX 4096U   /* bytes of own operations that the server has not
                             * acknowledged, but always room for one; of more the
                             * journal alone has the rest */
#define DOC_LOAD_MAX 8192U  /* so many are read from there in one go */
#define DOC_UNDO_MAX 8192U  /* of the lists for undo and redo together */
#else
#define DOC_OWN_MAX 16384U
#define DOC_LOAD_MAX 20000U
#define DOC_UNDO_MAX 32000U
#endif
#define DOC_OWN_OPS 64
#define DOC_LINK_WORK 1024  /* enough for what is typed; multiple of 4 */
#define DOC_LOAD_OPS 500
#define DOC_NEAR 256        /* the others' batches that are taken one by one when
                             * the line is there again, for fewer than four */
#define DOC_NEAR_PAIRS 1024 /* operations of ours; else so many pairs */
#define DOC_ASK_STEPS 4     /* after being away: so many steps that are refused go
                             * without a question, */
#define DOC_ASK_BYTES 1000  /* if they are not longer */
#define DOC_LAST_MAX 512    /* a longer operation is not joined to */
#define DOC_SEND_MS 100     /* between two batches */
#define DOC_NOTES 32        /* conflicts that are kept */
#define DOC_WHO 32          /* authors whose index is remembered, at most */

/* Grows by four with the people there are: a link asks the journal once for each.
 * All zeros is an empty one. */
typedef struct DocWhoOne {
    u32 index;
    char name[32];
} DocWhoOne;

typedef struct DocWho {
    DocWhoOne *one;
    u8 n, room, next;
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
    u8 *work;               /* DOC_LINK_WORK bytes for doc_xf_lists(), or NULL */
    u16 back_steps;         /* the user is to be told of after the catch-up */
    u8 back_why;
    char back_who[32];
    DocWho who;
    u32 rest_off;           /* own operations from here on in the journal are
                             * in no list; 0: all are */
    u16 most, most_ops;     /* instead of DOC_OWN_MAX and DOC_OWN_OPS after some
                             * were read from there; 0 */
    u32 bad_rev;            /* this batch could not be applied, once; 0 */
    u8 away;                /* ours was made without a line, in part at least */
    const char *copy;       /* while the user is told: DocTold.name */
    struct DocMerge *merge; /* docmerge.c: while the state is DOC_S_MERGE */
    u8 last[DOC_LAST_MAX];
} DocLink;

/* Attaches an open document that is the server's revision rev, and nothing
 * else. Grants are given to the model afterwards. Its undo steps are forgotten.
 * seq: the last batch that the server had from this client. GE_UNSUPPORTED: its
 * type cannot; GE_PERM: read-only, or no journal; GE_VERSION: an old journal. */
int doc_link_open(Doc *d, const DocHost *host, void *ctx, u32 rev, u32 seq);
/* The same after a crash, or after the document was closed while attached: finds in
 * its journal what the server does not have yet. The state is DOC_S_DETACHED;
 * doc_link_up() then does the rest. At once after doc_open(), before anything is
 * changed. GE_NOTFOUND: it was not attached, or its journal does not say so any
 * more. */
int doc_link_resume(Doc *d, const DocHost *host, void *ctx);
/* After that, when the model has its grants again, the same as last time: takes out
 * what was used of them, by what was deleted since, too. */
int doc_link_granted(Doc *d);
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
    /* A place that doc_srv_places() would tell, of a revision up to *rev: GE_OK. NULL, or
     * an error: the journal is read from its beginning for that. */
    int (*place)(void *ctx, u32 *rev, u32 *off);
} DocSrvHost;

/* Serves an open document as revision rev. It is not to be changed by others
 * after that. Nothing is known of what came before: see doc_srv_resume(). */
int doc_srv_open(DocSrv **out, Doc *d, const DocSrvHost *host, void *ctx,
                 u32 rev);
/* What is known of the journal of a document that was served before. Both are offsets,
 * 0: not known. */
typedef struct DocSrvFrom {
    u32 off;                    /* an entry begins here, and the file was written there or
                                 * later */
    u32 names;                  /* doc_srv_names() of then */
} DocSrvFrom;
/* doc_open() for that: the journal is read from there on and not from its beginning,
 * unless that is no such place. The function of doc_progress_set() is called often
 * enough to do something else meanwhile (doc_apart()). */
int doc_srv_load(Doc **out, const DocType *type, const char *path,
                 const DocSrvFrom *from, DocOpenInfo *info);
/* From there on the journal has all names that its operations can use, with the numbers
 * that hold everywhere in it. */
u32 doc_srv_names(const Doc *d);
/* From within that function: 1: other documents can be used, but none can be opened;
 * 0: back to what is being loaded, without fail. GE_NOMEM: it cannot be. */
int doc_apart(int on);
void doc_apart_end(void);               /* gives its memory back */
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
 * with from_rev: a place that doc_srv_places() or doc_srv_off() has told; or where
 * doc_srv_end() was when from_rev was the last one. Not later than the state that slot has.
 * doc_srv_oldest() is from_rev then: the journal has the others. A batch that is not complete at its end was cut off by doc_open().
 * Nothing is written. GE_FORMAT: that is no such place, or there are changes that no client has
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
/* 1: in a step of a save memory was missing to put back what came after the save point:
 * the journal has it, the document in memory not. It has to be closed and opened anew. */
int doc_srv_lost(const DocSrv *s);
/* Sends all a CHECK. */
void doc_srv_check(DocSrv *s);
/* The same in steps, if the type has that: GE_BUSY: there is more, GE_OK: it was sent.
 * Begins anew when there was a batch between two. */
int doc_srv_check_some(DocSrv *s);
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
/* The same of the one that is being written in steps. */
int doc_srv_pointed(const DocSrv *s, u32 *rev);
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
/* docmerge.c. Begins to put together what we have in the journal since the clean
 * point and what the others did since then. */
void doc_merge_begin(Doc *d, u32 refused);
/* What comes while the state is DOC_S_MERGE. */
int doc_merge_msg(Doc *d, const DocMsg *m);
void doc_merge_free(Doc *d);
/* Reads the next own operations from rest_off on into the buffer. */
int doc_link_more(Doc *d);
/* Notes in the journal, on the disk, that the buffer is batch seq, and not what
 * comes from rest_off on. */
int doc_link_part(Doc *d, u32 seq);
/* Writes a copy of the document as it is beside it; its name: NAME-1. */
int doc_beside(char *buf, u16 size, const char *path);
/* Where the journal was the server's document last, and what came since. */
typedef struct DocSince {
    u32 at, rev;            /* there, and its revision; 0: nowhere */
    u32 srv, seq;           /* at the end: the server's, and the last batch */
    u8 ops;                 /* there are operations of ours after it */
    u8 lost;                /* the link had ended for good */
} DocSince;
int doc_since(Doc *d, DocSince *s);
/* The journal is needed since it has work that the server does not. */
int doc_unsettled(Doc *d);
/* doc_link_open() without its entry in the journal. */
int doc_link_make(Doc *d, const DocHost *host, void *ctx, u32 rev, u32 seq);
/* docsync.c: takes everything back to the clean point and asks for what came
 * after it. */
void doc_resync(Doc *d, int why, const char *who);
int doc_link_ask(Doc *d);               /* CATCHUP */
/* A copy of the operation at off in a block of its own, or NULL; the offset of the
 * next one, or 0. */
u8 *doc_ops_copy(const DocOps *l, u16 off, u16 *n, u8 *flags, u16 *next);
u16 doc_ops_steps(const DocOps *l);     /* undo steps, more or less */
void doc_link_note_put(Doc *d, const DocNote *note);    /* and tells it */
/* Tells him of what was taken back, if he does not know it yet: after the
 * catch-up, which can also be a merge or the end of the link. */
void doc_link_undone(Doc *d);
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
/* The index of an author in the journal, all of which is read for it; writes an
 * entry for a new one. */
int doc_author_of(Doc *d, const char *name, u32 *index);
/* The same, and remembers it. */
int doc_who(Doc *d, DocWho *w, const char *name, u32 *index);
void doc_who_free(DocWho *w);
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
