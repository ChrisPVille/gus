/* guslink.h -- the frames and messages of the wire protocol, ICD-10 (SY-12):
 * docs/phase3/server.md, 1. Functions on buffers; nothing here reads or writes a
 * line.
 *
 * Out: fill an LkMsg, lk_msg_frames() makes the bytes that go on the line.
 * In: give lk_read() what came, however it was cut; for each message that is
 * complete it returns 1 and an LkRaw, which lk_msg_get() takes apart.
 *
 * Whatever comes in is taken as if somebody wanted to do harm: every length is
 * checked before it is used, and nothing outside the message is read. Text comes as
 * it was sent: whoever shows it deals with control characters. */
#ifndef GUSLINK_H
#define GUSLINK_H

#include "gus.h"
#include "doclink.h"

/* ================= limits and versions (1.5) ================= */

#define LK_MAJOR 1              /* the newest version spoken here */
#define LK_MINOR 0
#define LK_OLDEST 1             /* the oldest major one */

#ifdef GUS_DOS
#define LK_FRAME_MAX 1024       /* bytes of payload: what HELLO offers */
#define LK_CHANNELS 16          /* with channel 0 */
#else
#define LK_FRAME_MAX 4096
#define LK_CHANNELS 32
#endif
#define LK_FRAME_MIN 256        /* everybody takes this; before HELLO it holds */
#define LK_MSG_MAX 28672U
#define LK_HEAD_MAX 4           /* kind, channel, length */

#define LK_USER_MAX 16          /* name of a user or a group */
#define LK_NAME_MAX 63          /* of a folder or a document */
#define LK_ROUNDS_MAX 1024      /* of stretching a password (2.1) */
#define LK_ENTRY_MAX 255        /* an entry of a folder on the line */

/* ================= kinds (1.4) ================= */

#define LK_HELLO 1
#define LK_AUTH 2
#define LK_SECURE 3
#define LK_PING 4
#define LK_PONG 5
#define LK_BYE 6
#define LK_ERROR 7
#define LK_DONE 8
#define LK_WINDOW 9
#define LK_NOTIFY 10            /* no layout yet: GE_UNSUPPORTED */
#define LK_LIST 16
#define LK_ENTRY 17
#define LK_MAKE 18
#define LK_MOVE 19
#define LK_TRASH 20
#define LK_ROLES_ASK 21
#define LK_ROLES 22
#define LK_ROLES_SET 23
#define LK_NAMES_ASK 24
#define LK_NAMES 25
#define LK_PASSWORD 26
#define LK_ADMIN 27
#define LK_TEXT 28
#define LK_OPEN 32
#define LK_OPENED 33
#define LK_CLOSE 34
#define LK_SNAP 35
#define LK_SNAP_END 36
#define LK_PUT 37
#define LK_PUT_END 38
#define LK_PROGRESS 39
#define LK_OP 48                /* 48 to 55: 47 + DOC_M_* */
#define LK_CATCHUP 49
#define LK_ACK 50
#define LK_REMOTE 51
#define LK_NAK 52
#define LK_STALE 53
#define LK_JOINED 54
#define LK_CHECK 55
#define LK_GRANT_ASK 56
#define LK_GRANT 57
#define LK_PRESENCE 58
#define LK_WHO 59
#define LK_VERSION 60
#define LK_ROLE 61
#define LK_MORE 0x80            /* in a frame: the message goes on */

/* Who sends. */
#define LK_CLIENT 0
#define LK_SERVER 1

/* ================= messages ================= */

/* Bytes that lie elsewhere: in a message that was read, in its buffer. */
typedef struct LkStr {
    const u8 *p;
    u16 n;
} LkStr;

/* A list of operations, names or notes. To be sent: a DocOps (h), or len bytes
 * at p if h is 0. Read: always p, and every record has been looked at. */
typedef struct LkList {
    const u8 *p;
    MemH h;
    u16 len, n;
} LkList;

typedef struct LkHelloC {
    u8 major, minor;            /* the newest it speaks */
    u8 oldest;
    u32 frame, message;
    u32 formula;                /* FM_CODE_VERSION */
    u8 edition;                 /* LK_ED_* */
    u32 speed;                  /* of the line, bits a second / 100, or 0 */
    LkStr protections, exchanges, logins;   /* a byte each, at most 255 */
    LkStr program, machine;
} LkHelloC;
#define LK_ED_FULL 1
#define LK_ED_MERGES 2

typedef struct LkHelloS {
    u8 major, minor;            /* what holds, as all of this */
    u32 frame, message;
    u32 formula;                /* the server's */
    u8 protection, exchange, login;
    u8 ping;                    /* s */
    u32 pace;                   /* ms */
    u8 store[8];
    u32 time;
    LkStr name;
} LkHelloS;

typedef struct LkAuth {
    u8 step;                    /* 1 to 6, and what belongs to it: */
    LkStr name;                 /* 1, 6 */
    u8 number[8];               /* 1, 2: Nc, Ns */
    u8 salt[8];                 /* 2 */
    u32 rounds;                 /* 2: n, at most LK_ROUNDS_MAX */
    u8 proof[16];               /* 3, 4 */
    u8 flags;                   /* 4, 6: LK_AUTH_* */
} LkAuth;
#define LK_AUTH_CHANGE 1        /* the password must be changed */
#define LK_AUTH_ADMIN 2
/* The logins of HELLO. */
#define LK_LOGIN_PASS 1         /* 2.1: steps 1 to 4 */
#define LK_LOGIN_ACCOUNT 2      /* 2.6: steps 5 and 6 */

typedef struct LkPassword {
    u8 salt[8];
    u32 rounds;
    u8 stored[16], server[16];  /* SK and VK, covered (2.3) */
    u8 check[16];
} LkPassword;

typedef struct LkOpen {
    u32 doc, replica, epoch, rev, seq;
    u8 flags;                   /* LK_OPEN_* */
    u32 window;
    u32 copy_rev, copy_crc, offset;     /* only with LK_OPEN_PART */
} LkOpen;
#define LK_OPEN_NEW 1
#define LK_OPEN_PART 2
#define LK_OPEN_PUT 4
#define LK_OPEN_READ 8

typedef struct LkOpened {
    u8 status;                  /* 0 or LK_CODE() */
    u8 role, slot, mark;        /* may be 0 if status is not */
    u32 replica, epoch, rev, seq;
    u8 then;                    /* LK_THEN_* */
    u32 size, copy_rev, copy_crc, offset;   /* COPY, LOST, UNKNOWN */
} LkOpened;
#define LK_THEN_CATCHUP 0
#define LK_THEN_COPY 1
#define LK_THEN_LOST 2
#define LK_THEN_PUT 3
#define LK_THEN_UNKNOWN 4

/* OP to CHECK. What a kind does not have is 0. */
typedef struct LkDoc {
    u32 rev, seq, sum;
    u8 form;                    /* CATCHUP */
    u32 most;                   /* CATCHUP: DocMsg.most */
    u8 slot;                    /* REMOTE, NAK; LK_NOBODY: there is none */
    u8 why;                     /* NAK: LK_CODE() or LK_WHY_REFUSE; STALE: 0 or
                                 * LK_CODE() */
    u8 has_first;               /* REMOTE: first is there */
    u32 first;
    LkList ops, names, notes;
} LkDoc;
#define LK_NOBODY 255
#define LK_WHY_REFUSE 255       /* DOC_XF_REFUSE */

typedef struct LkMsg {
    u8 kind, channel;
    u8 q;                       /* ERROR, DONE, and 16 to 28: 1 to 255 */
    union {
        LkHelloC hello;         /* HELLO of a client */
        LkHelloS hello_s;       /* HELLO of a server */
        LkAuth auth;
        struct { u8 step; LkStr data; } secure;
        u8 ping;                /* PING, PONG: the byte */
        struct { u8 code; LkStr text; } end;    /* BYE, ERROR; CLOSE of a
                                 * server: only the code */
        u32 number;             /* DONE, WINDOW */
        struct { u32 folder, first; } list;
        struct { u32 folder; u8 flags; LkStr type, name; } make;
        struct { u32 entry, folder; LkStr name; } move;
        struct { u32 entry; u8 what; } trash;   /* LK_TRASH_* */
        /* ROLES_ASK: entry only. ROLES_SET: LK_R_GROUP, role 0 to 4. */
        struct { u32 entry; u8 flags, role; LkStr name; } roles;
        struct { u8 what; LkStr arg; } admin;   /* LK_ADMIN_* */
        LkStr text;             /* TEXT: lines */
        LkStr items;            /* ENTRY, ROLES, NAMES: see below */
        LkPassword password;
        LkOpen open;
        LkOpened opened;
        LkStr bytes;            /* SNAP, PUT */
        struct { u32 rev, size, crc; } whole;   /* SNAP_END, PUT_END (no rev) */
        struct { u32 done, of; } progress;
        LkDoc doc;
        struct { LkStr kind; u32 first, count; } grant; /* _ASK: no first */
        /* slot: only from the server. at: count numbers, lk_num_get() */
        struct { u8 slot, state; u32 count; LkStr at; } presence;
        struct { u8 here, slot, mark, role; LkStr name, full; } who;
        /* From a client only label. */
        struct { u32 rev; u8 slot; u32 time; LkStr label; } version;
        u8 role;
    } u;
} LkMsg;
#define LK_MAKE_FOLDER 1
#define LK_ADMIN_STATUS 1       /* the answer is TEXT, then DONE */
#define LK_ADMIN_PAUSE 2
#define LK_ADMIN_GO_ON 3
#define LK_ADMIN_STOP 4
#define LK_TRASH_IN 1
#define LK_TRASH_BACK 2
#define LK_TRASH_GONE 3
#define LK_PRES_BACK 1          /* the selection runs backwards */
#define LK_PRES_IDLE 2

/* A GE_ code on the line, and back. */
#define LK_CODE(rc) ((u8)-(rc))
#define LK_RC(code) (-(int)(code))

/* A whole message as it came. */
typedef struct LkRaw {
    u8 kind, channel;
    const u8 *p;
    u16 n;
} LkRaw;

/* Takes apart a message that `from` has sent. m then points into r.
 * GE_FORMAT: it cannot be right, the link has to end.
 * GE_UNSUPPORTED: to be passed over: a kind that is not known, or not
 * from this side or on this channel.
 * GE_VERSION: a HELLO with no common major version; those it names are in m. */
int lk_msg_get(LkMsg *m, const LkRaw *r, int from);

/* The same the other way. m is not changed. All give GE_RANGE for what the other
 * side would refuse, GE_TOOBIG for no room, GE_UNSUPPORTED as above.
 * The bytes of the payload: */
int lk_msg_size(LkMsg *m, int from, u16 *n);
int lk_msg_put(LkMsg *m, int from, u8 *out, u16 cap, u16 *n);
/* The message in frames with at most `frame` bytes of payload each, one after the
 * other as they go on the line. Room for what lk_msg_size() says and LK_HEAD_MAX
 * for each frame is always enough. */
int lk_msg_frames(LkMsg *m, int from, u16 frame, u8 *out, u16 cap, u16 *len);

/* ---- what there are several of in a message ----
 * To write them: start with *len 0, _put() appends one behind *len bytes at out
 * (GE_TOOBIG: no room, *len as before); then items.p and n are that. To read: let
 * `left` be a copy of items; _get() gives 1 and the next, or 0 at the end, or
 * GE_FORMAT (never in a message from lk_msg_get()). */
typedef struct LkEntry {
    u32 no;
    u8 flags;                   /* LK_E_* */
    u8 role;                    /* of who asked */
    LkStr type, name;
    u32 kb, time;
    LkStr who;                  /* "" if not known */
} LkEntry;
#define LK_E_FOLDER 1
#define LK_E_OPEN 2
#define LK_E_TRASH 4
typedef struct LkName {         /* a line of ROLES or NAMES */
    u8 flags;                   /* LK_R_* */
    u8 role;                    /* ROLES */
    LkStr name;
    LkStr full;                 /* NAMES */
} LkName;
#define LK_R_GROUP 1
#define LK_R_ABOVE 2            /* ROLES: comes from a folder above */
int lk_entry_put(LkEntry *e, u8 *out, u16 cap, u16 *len);
int lk_entry_get(LkStr *left, LkEntry *e);
int lk_name_put(LkName *e, int kind, u8 *out, u16 cap, u16 *len);
int lk_name_get(LkStr *left, int kind, LkName *e);
int lk_num_put(u32 v, u8 *out, u16 cap, u16 *len);
int lk_num_get(LkStr *left, u32 *v);

/* Whether a name is one (1.5): for what the user has typed, since the other side
 * ends the link for a wrong one. */
int lk_user_ok(const u8 *p, u16 n);     /* user or group */
int lk_name_ok(const u8 *p, u16 n);     /* folder or document */

/* The version that a server answers a client's HELLO with, or GE_VERSION. */
int lk_version(const LkHelloC *h, u8 *major, u8 *minor);

/* ---- DocMsg ----
 * A message of a document for the line: the lists of d are only pointed to. slot:
 * that of d->who, or LK_NOBODY. form, first and has_first are 0. */
void lk_doc_put(LkMsg *m, const DocMsg *d, int channel, int slot);
/* And back: the lists are blocks of their own, to be given back with
 * lk_doc_free(). who: the name that goes with m->u.doc.slot, or "".
 * GE_NOMEM: nothing is to be given back. */
int lk_doc_get(DocMsg *d, const LkMsg *m, const char *who);
void lk_doc_free(DocMsg *d);
/* Whether a REMOTE with lists of so many bytes fits a message of at most `most`
 * bytes, whatever its numbers are (1.7): 1, or 0 if it does without the notes, or
 * GE_TOOBIG. The server asks before it applies a batch, and for each REMOTE. */
int lk_remote_fits(u16 ops, u16 names, u16 notes, u16 most);

/* ================= frames (1.2) ================= */

/* Writes the head of a frame (at most LK_HEAD_MAX bytes), for a payload that
 * is put behind it by hand; returns its length. */
int lk_frame_head(u8 *p, int kind, int channel, u16 n);

typedef struct LkReader {
    u8 *buf;                    /* for one frame: the caller's */
    u16 cap;
    u16 frame, message;         /* what holds now */
    u32 open;                   /* channels, a bit each */
    i16 rc;                     /* not GE_OK: it is over */
    u8 head[LK_HEAD_MAX];       /* as it came */
    u8 nhead;
    u8 ready;                   /* the head is complete */
    u8 locked;                  /* whole has been given out */
    u8 kind, channel;           /* of the long message that is coming */
    u16 len, have;              /* of the payload */
    MemH whole;                 /* that message, have_all bytes of it */
    u16 have_all;
} LkReader;

/* buf: cap bytes, at least LK_FRAME_MIN, and as many as the HELLO of this side
 * offers. Until lk_reader_limits() frames are at most LK_FRAME_MIN, and only
 * channel 0 is open. */
void lk_reader_init(LkReader *r, u8 *buf, u16 cap);
/* What the two HELLOs have settled; GE_RANGE if it cannot be. */
int lk_reader_limits(LkReader *r, u32 frame, u32 message);
/* Frames on a channel that is not open end the link, but for OPEN. It is open until
 * both sides have sent CLOSE (1.6): what was on its way still comes. */
void lk_reader_open(LkReader *r, int channel, int on);
/* Takes up to n bytes that came; *used says how many: give the rest again.
 * 1: a message is complete. It lies in the reader until the next call.
 * 0: all is taken, more is needed.
 * GE_FORMAT: a frame that cannot be right. GE_NOMEM: no room for a long message;
 * it is lost, so the link has to end, too. After an error it stays at that. */
int lk_read(LkReader *r, const u8 *p, u16 n, u16 *used, LkRaw *m);
/* Is done with the message that was given out: gives back the memory of a long
 * one before the next call does. */
void lk_read_done(LkReader *r);
void lk_reader_close(LkReader *r);      /* gives back all but buf */

#endif
