/* gusd.h -- the workgroup server (docs/phase3/server.md, 4): between its files.
 *   gusd.c     the commands
 *   gdstore.c  the store: settings, users, the library, the log
 *   gdlink.c   links: frames in and out, HELLO, login, requests
 *   gddoc.c    documents: channels, batches, the first copy, saving
 *   gdkeep.c   what is kept beside a document: .gm and .gx
 *   gdpres.c   who is in a document, and their cursors
 *   gdloop.c   the loop
 * A program of its own, for the host and the CMMC-68. */
#ifndef GUSD_H
#define GUSD_H

#include "gus.h"
#include "gusos.h"
#include "gusdoc.h"
#include "doclink.h"
#include "guslink.h"
#include "gusio.h"
#include "lkauth.h"

#define GD_LINKS_MAX 48         /* with the others they fit os_net_wait() */
#define GD_LISTEN 4             /* addresses */
#define GD_DOCS 64              /* documents in memory */
#define GD_ENTRIES 400          /* documents in the library */
#define GD_USERS 250
#define GD_FIRST 4              /* entry numbers below have a meaning (3.4) */
#define GD_TURN 8               /* messages of one link in one turn */
#define GD_QUEUE 131072UL       /* bytes that may wait for a link; the marks of
                                 * 1.10 are step L8's */
#define GD_PIECE 4096           /* of a queue */
#define GD_WRONG_MS 2000UL      /* a wrong login waits */
#define GD_LOGIN_MS 120000UL    /* so long a link may take to log in */
#define GD_BYE_MS 2000UL        /* so long a BYE may take to go */
#define GD_QUIET_MS 2000UL      /* then a CHECK, */
#define GD_CHECK_MS 60000UL     /* at the latest after this, or */
#define GD_SLOW_MS 300000UL     /* this, if it took more than */
#define GD_SLOW_SUM 100
#define GD_SAVE_MS 30000UL      /* quiet for so long: saved */
#define GD_SAVE_REVS 200        /* or after so many batches: these a crash leaves to
                                 * be done once more */
#define GD_SAVE_MOST 1000       /* and with so many it is not put off any more */
#define GD_AGAIN_MS 10000UL     /* a save that changes overtook: begun again */
#define GD_COPY_OLD 256         /* a first copy may be so many behind */
#define GD_UNLOAD_MS 60000UL    /* so long a document stays that nobody has open */
#define GD_RESERVE 65536UL      /* memory that loading a document has to leave, */
#define GD_RESERVE_PART 8       /* or this part of all if that is less */
#define GD_TELL_MS 1000UL       /* between two PROGRESS */
#define GD_BREATH_MS 200UL      /* so long a document is loaded before the others get
                                 * a turn of the loop */
#define GD_END_MS 10000UL       /* for saving at the end, all together */
#define GD_EVERY 64             /* revisions between two places in .gx */
#define GD_STEP_MS 250UL        /* so long a save waits for a moment without other work */
#define GD_FORKS 8              /* epochs whose beginning is kept */
#define GD_MACHINE 31           /* of the name of a client's machine */

/* ================= the store (gdstore.c) ================= */

typedef struct GdEntry {
    u32 no;
    u8 here;                    /* the file is there */
    u8 type;                    /* of gd_types[] */
    char name[LK_NAME_MAX + 1];
} GdEntry;

typedef struct GdSet {          /* gusd.conf */
    char name[32];
    char listen[GD_LISTEN][GUS_PATH_MAX + 8];
    u8 nlisten;
    u16 links, pace, stretch, sync;
    u32 memory;                 /* KB */
} GdSet;

typedef struct GdStore {
    char dir[GUS_PATH_MAX];
    OsFile lock;                /* of gusd.pid, or -1 */
    u8 number[8];
    u32 next;                   /* entry number */
    GdSet set;
    LkUsers users;
    GdEntry *entry;
    u16 nentries;
} GdStore;

extern GdStore gd;
extern const DocType *const gd_types[];

/* Text files, one at a time. Written beside and renamed: gd_put_end() returns GE_OK
 * when the new one is on the disk under its name. */
int gd_put_begin(const char *path, IoWr **w);
int gd_put_end(void);
int gd_get_begin(const char *path, OsFile *f);
/* The next line that says something, its word ended; *v: what follows. Returns 1, or
 * 0 at the end, or an error. The caller closes the file. */
int gd_get_line(char *line, u16 size, char **v, u16 *no);
/* A path in the store; GE_TOOBIG. */
int gd_path(char *buf, const char *name);
/* Makes an empty store in gd.dir: GE_EXISTS if there is one. The user admin has this
 * password. */
int gd_store_make(const char *pass, u16 n);
/* Takes the lock for the whole run, or for a change of the files: GE_LOCKED. */
int gd_store_lock(void);
void gd_store_unlock(void);
/* Settings and the number of the store. text: what is wrong with them. */
int gd_store_read(char *text, u16 size);
int gd_users_read(void);        /* as lk_users_read() */
int gd_users_write(void);
/* The stored form of a password. */
int gd_form(const char *name, const char *pass, u16 n, LkForm *f);
/* Looks at lib/ and gives what is new there a number. */
int gd_library(void);
GdEntry *gd_entry(u32 no);
int gd_entry_path(const GdEntry *e, char *buf);
/* A line for the log, and for standard output in the foreground. What came over a link
 * goes in as %s: control characters are made harmless. */
void gd_log(const char *fmt, ...);
void gd_log_open(int shown);
void gd_log_close(void);
const char *gd_why(int rc);     /* a GE_ code in words */

/* ================= links (gdlink.c) ================= */

typedef struct GdOut {          /* a piece of a queue */
    struct GdOut *next;
    u32 turn;                   /* made in this turn of the loop, */
    struct GdDoc *doc;          /* by a batch of this document; or NULL */
    u16 cap, n, at;             /* n bytes in it, at of them gone */
} GdOut;                        /* and the bytes */

/* A channel. */
#define GD_C_OPEN 1             /* OPENED went out, nothing is sent to it */
#define GD_C_LIVE 2             /* since CATCHUP */
#define GD_C_SHUT 3             /* CLOSE went out: what comes is passed over */
#define GD_C_WAIT 4             /* OPENED comes when the file is new enough */
#define GD_C_LOAD 5             /* or, before that, when the document is loaded */
typedef struct GdChan {
    u8 state, slot, role;
    u8 then;                    /* LK_THEN_* */
    LkOpen open;                /* LOAD, WAIT: what he has asked for */
    struct GdDoc *doc;          /* NULL: SHUT, LOAD */
    OsFile copy;                /* the file of the first copy, or -1 */
    u32 at, size, crc, rev;     /* of it */
    u32 window;                 /* bytes that the client still takes */
} GdChan;

/* The state of a link. */
#define GD_L_HELLO 0
#define GD_L_LOGIN 1
#define GD_L_UP 2
#define GD_L_WRONG 3            /* a wrong login, until `due` */
#define GD_L_BYE 4              /* only its queue goes out */
typedef struct GdLink {
    OsNet net;
    u8 state;
    u8 local;                   /* a unix: link */
    u8 got;                     /* OS_NET_* of this turn */
    u8 broken;                  /* to be closed at the end of the turn */
    u8 login;                   /* LK_LOGIN_* */
    u8 flags;                   /* LK_AUTH_* */
    u8 dial;                    /* q of an ADMIN that is waited for */
    u32 uid;                    /* local: the account at the other end, */
    char account[LK_USER_MAX + 1];  /* "" if it is no name for a user */
    char user[LK_USER_MAX + 1];     /* once he is in */
    char machine[GD_MACHINE + 1];   /* as he says; no blanks, never "" */
    u32 due;
    u32 formula;
    u16 frame, message;
    LkReader rd;
    u8 *buf;                    /* the reader's */
    u8 *left;                   /* what came and was not looked at yet */
    u16 nleft, leftat;
    LkLogin *lg;
    u8 *hello;                  /* both payloads, until he is in */
    u16 nclient, nserver;
    GdOut *first, *last;
    u32 queued;
    GdChan *ch[LK_CHANNELS];
} GdLink;

extern GdLink *gd_links[GD_LINKS_MAX];
extern u32 gd_turn;             /* counts the turns of the loop */
extern u8 gd_stop;              /* it has to end */

/* Somebody has connected. */
void gd_link_new(OsNet net);
void gd_link_read(GdLink *l);
/* Writes what the line takes. */
void gd_link_write(GdLink *l);
/* Takes its channels out of the documents and frees it. */
void gd_link_free(GdLink *l);
/* Puts a message into the queue; doc as in GdOut. An error ends the link. */
void gd_send(GdLink *l, LkMsg *m, struct GdDoc *doc);
/* BYE, and the link ends when it is out. */
void gd_bye(GdLink *l, int rc, const char *text);
/* Forgets what this turn made for a document. */
void gd_unsend(GdLink *l, const struct GdDoc *doc);
/* Whether a message of this kind is allowed (gdrule.c). ADMIN: only over the Unix socket
 * of this machine (local), to root, to the account the server runs under (own) and to a
 * user who has logged in (in) and administers (flags), else GE_PERM. PASSWORD: never,
 * GE_UNSUPPORTED. */
int gd_may(int kind, int local, u32 uid, u32 own, int in, int flags);

/* ================= documents (gddoc.c) ================= */

typedef struct GdSlot {
    u32 replica;                /* 0: never given out */
    GdLink *link;               /* NULL: nobody is there */
    u8 channel;
    u8 mark;                    /* his letter while he is there */
    char user[LK_USER_MAX + 1], machine[GD_MACHINE + 1];
    u32 seen;                   /* os_time() when he left */
} GdSlot;

typedef struct GdFork {         /* an epoch, and the revision at which it began */
    u32 epoch, rev;
} GdFork;

typedef struct GdDoc {
    u32 no;                     /* of the entry */
    const DocType *type;
    const char *file;           /* its path, until there is d */
    Doc *d;
    DocSrv *s;
    u8 changed;                 /* in this turn: to be written */
    i16 dead;                   /* why it is not served any more, or 0 */
    u8 dirty;                   /* written, not forced */
    u8 slow;                    /* its checksum takes long */
    u8 from;                    /* the slot whose batch is being handled */
    u8 crc_ok;
    u8 saving;                  /* a save in steps is under way */
    u8 keep;                    /* .gm is to be written again, */
    u8 unkept;                  /* and before anybody is told anything */
    u8 nforks;
    u16 here;                   /* clients */
    u16 waiting;                /* of them in GD_C_WAIT */
    u32 dirty_at;               /* since then */
    u32 batch_at, check_at;
    u32 check_rev, saved_rev, try_at;
    u32 left_at;
    u32 saved_off;              /* where the journal goes on after saved_rev */
    u32 point_rev, point_off;   /* the same for the save under way, */
    u32 step_at;                /* which went on then */
    u32 told_at, keep_at;
    u32 epoch;
    GdFork fork[GD_FORKS];      /* the last ones, oldest first */
    u32 places;                 /* in .gx, */
    u8 places_new;              /* not forced to the disk */
    u32 crc, size;              /* of the saved file, as far as it was read */
    OsFile crc_f;               /* that goes on, or -1 */
    GdSlot slot[DOC_SRV_CLIENTS];
} GdDoc;

extern GdDoc *gd_docs[GD_DOCS];

void gd_doc_open(GdLink *l, int channel, const LkOpen *o);
/* Any other message on a channel that is not free. GE_*: the link has to end. */
int gd_doc_msg(GdLink *l, int channel, const LkMsg *m);
/* A piece of a first copy, if the line has nothing else: 1 if one went out. */
int gd_doc_feed(GdLink *l);
/* The client has gone. */
void gd_chan_free(GdLink *l, int channel);
/* Writes the journals of this turn. */
void gd_docs_keep(void);
/* One piece of one job. Returns the time until the next one is due, or OS_NET_EVER;
 * 0: there is more at once. */
u32 gd_docs_work(u32 now, int idle);
/* Loads one that somebody waits for, if there is one: 1. The others are served
 * meanwhile, by gd_serve_turn(). */
int gd_docs_load(void);
/* For doc_progress_set(). */
int gd_docs_breathe(int what, u16 part);
/* Saves and closes all. */
void gd_docs_end(void);

/* ================= beside a document (gdkeep.c) ================= */

typedef struct GdKept {
    u8 good;
    u8 open;                    /* it was being served: there was no end */
    u32 saved[2];               /* saved_rev and saved_off */
    u32 names;                  /* doc_srv_names() */
} GdKept;

/* Reads .gm into g (epoch, forks, slots) and slot, which has DOC_SRV_CLIENTS. Only g->type
 * and g->file have to be there. */
int gd_keep_read(GdDoc *g, DocSrvSlot *slot, GdKept *k);
/* Forces the journal and then writes .gm. */
int gd_keep_write(GdDoc *g, int open);
/* Makes .gx from the journal. */
int gd_places_make(GdDoc *g);
/* Where the last revision up to *rev begins that .gx knows, and which that is. */
int gd_places_find(const GdDoc *g, u32 *rev, u32 *off);
/* Adds to .gx what is new; with cut, looks at what is there first. */
int gd_places_keep(GdDoc *g, int cut);
void gd_places_drop(const GdDoc *g);
/* Forces it: before .gm says that the revisions up to its last place are saved. */
void gd_places_sync(GdDoc *g);

/* ================= colleagues (gdpres.c) ================= */

/* The mark of who takes this slot: the first letter of his name, or the next that
 * nobody in the document has. */
int gd_mark(const GdDoc *g, int slot, const char *user);
/* Tells the one in this slot of all the others. */
void gd_who_all(const GdDoc *g, int slot);
/* Tells all the others that he has come, or gone. */
void gd_who_tell(const GdDoc *g, int slot, int here);
/* Passes his cursor on. */
void gd_presence(const GdDoc *g, int slot, const LkMsg *m);

/* ================= the loop (gdloop.c) ================= */

/* Serves until it is told to stop. */
int gd_serve(int shown);
/* A turn of the loop while something else is being done. 1: that has to end. */
int gd_serve_turn(void);

#endif
