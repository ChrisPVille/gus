/* docrem.h -- the remote back end: shared documents at a client
 * (docs/phase3/server.md, 5.1).
 *
 * A shared document is an ordinary file, the local copy, on the shelf: shared/SERVER/ in
 * the data directory (DOS: SHARED\SERVER\), named by its number in the library. What
 * makes it one is the link file beside it (os_path_sidecar(), 'k'). Modules open, change,
 * save and close it as any other and know nothing of this. doc_open() tells of it here
 * (doc_remote_set()), and from then on doc_rem_idle() sees to its link with the server:
 * it connects, attaches, passes on what comes, and tries again when the link is gone.
 *
 * Nothing here waits, but for doc_rem_wait(), for who shows a box meanwhile. */
#ifndef DOCREM_H
#define DOCREM_H

#include "doclink.h"

#define DOC_REM_NAME 32         /* of a server, with NUL */
#define DOC_REM_ADDR 120        /* an address */

/* What the user is told. */
typedef struct DocRemTold {
    u8 what;                    /* DOC_RT_* */
    int rc;
    u32 a, b;
    const char *server;
    const char *name;           /* of the document; or "" */
    const char *text;           /* the server's own words, or "" */
} DocRemTold;
#define DOC_RT_DOWN 1           /* the link is gone, or there is none: once */
#define DOC_RT_BACK 2           /* it is there again: a changes sent, b came */
#define DOC_RT_JOINING 3        /* a of b changes of the others have come */
#define DOC_RT_SHUT 4           /* the server does not serve it (any more): rc */
#define DOC_RT_REFUSED 5        /* it does not let him in: rc. No more tries */
#define DOC_RT_ALONE 6          /* it cannot be attached: rc */

typedef struct DocRemHost {
    void (*tell)(void *ctx, Doc *d, const DocTold *t);  /* DocHost.tell */
    void (*told)(const DocRemTold *t);
} DocRemHost;

void doc_rem_begin(const DocRemHost *h);
void doc_rem_end(void);         /* every link ends */

/* Not 0: there is something for the two functions below. */
extern u8 doc_rem_on;
/* One slice: at most DOC_REM_TURN messages. 1: there is more to do at once. *due: call
 * again after so many ms, 0: when something comes (Unix: os_wake_add()). */
#define DOC_REM_TURN 8
int doc_rem_idle(u16 *due);
#ifndef GUS_DOS
/* The wait for a key ended because something has come, but it is not the turn of idle
 * work yet: the wait is not to end again for that. */
void doc_rem_woken(void);
#endif
/* Waits until something comes, at most so long. */
void doc_rem_wait(u16 ms);

/* File, Work Offline. */
void doc_rem_offline(int on);
int doc_rem_is_offline(void);

/* A document that has just been opened is catching up: 1, and a of b changes. */
int doc_rem_joining(const char **name, u32 *a, u32 *b);

/* ---- getting a document from a server ---- */
typedef struct DocRemGet {
    const char *server;         /* or "" while it is not known */
    const char *name;
    u32 done, size;             /* bytes; 0: nothing is known yet */
    char path[GUS_PATH_MAX];    /* when it is there: to be opened */
} DocRemGet;
/* Document `no` with the extension ext of the server at that address. GE_BUSY: one is
 * being fetched. Until doc_rem_got() gives something else than GE_BUSY call
 * doc_rem_idle() and doc_rem_wait(). GE_OK: g->path is there; if the shelf had it that
 * is at once, and without a server. After an error, or to give up (the part that is
 * there is kept), and also when it has been opened: doc_rem_get_end(). */
int doc_rem_get(const char *addr, u32 no, const char *ext);
int doc_rem_got(DocRemGet *g);
void doc_rem_get_end(void);

/* ---- a copy that cannot go on ----
 * NULL, or a document that is to be put aside and fetched anew: the server has nothing
 * to join it to, or the two have become different. */
Doc *doc_rem_lost(void);
/* 1: nothing in it is only here. It can be closed as any other, without a word, and is
 * there again after doc_rem_fetch(). 0: doc_rem_aside(). */
int doc_rem_renew(Doc *d);
int doc_rem_has(const char *path);      /* a document that is open has this path */
/* Takes it off the server: it is an ordinary document from now on, and has to be saved
 * elsewhere. After that doc_rem_fetch() removes what lies on the shelf and begins to
 * get it as doc_rem_get() does. */
void doc_rem_aside(Doc *d);
int doc_rem_fetch(void);

#endif
