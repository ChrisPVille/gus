/* lkauth.h -- who may log in at a workgroup server: BLAKE2s, the login by
 * challenge and response, and the file with the users. Functions on plain
 * buffers: the messages are made by lkmsg.c, the waiting after a wrong
 * password and the count of failures are those of the server.
 * docs/phase3/server.md, section 2, has the design and the words used here:
 * P, CK, SK, VK, Nc, Ns and T. */
#ifndef LKAUTH_H
#define LKAUTH_H

#include "gus.h"

#define LK_KEY 16               /* bytes of P, CK, SK, VK and of a proof */
#define LK_NUM 8                /* bytes of a salt, of Nc and of Ns */
#define LK_NAME_MAX 16          /* the name of a user */
#define LK_FULL_MAX 48          /* his full name */
#define LK_PASS_MAX 64          /* a password */
#define LK_STRETCH 16           /* rounds of stretching for new passwords */
#define LK_STRETCH_MAX 4096     /* more is not accepted from a server: it could keep
                                 * a client at work for hours */

/* ---- BLAKE2s (RFC 7693) ----
 * With a digest of 1 to 32 bytes and a key of 0 to 32. The working words are in the
 * block, not on the stack. It holds traces of what went through it until
 * lk_wipe(). */
typedef struct LkB2s {
    u32 h[8], v[16], m[16];
    u32 count;                  /* bytes before those in b */
    u8 b[64];
    u8 n;                       /* bytes in b */
    u8 out;                     /* bytes of the digest */
} LkB2s;

void lk_b2s_begin(LkB2s *s, u8 out, const u8 *key, u8 klen);
void lk_b2s_add(LkB2s *s, const u8 *p, u16 n);
void lk_b2s_end(LkB2s *s, u8 *digest);

/* ---- helpers ---- */
/* Overwrites a secret; the compiler does not leave it out. */
void lk_wipe(void *p, u16 n);
/* 1 if both are the same. The time it takes does not depend on them. */
int lk_same(const u8 *a, const u8 *b, u16 n);
/* 1 to 16 bytes, no space, colon, comma, slash or control character. */
int lk_name_ok(const char *name, u16 n);
/* n bytes (at most 16) that have not been there before: Nc, Ns, a salt, the secret
 * of a store. Returns 1 if nobody can guess them (from the generator of the system),
 * 0 on DOS, which has none: there they are made from clocks and
 * can be guessed. Enough for Nc and a salt, which are no secrets. Or a GE_*
 * code: then there is no login. */
int lk_fresh(LkB2s *s, u8 *out, u16 n);

/* ---- what the server stores ---- */
/* The stored form of a password. */
typedef struct LkForm {
    u8 salt[LK_NUM];
    u16 n;                      /* rounds of stretching, 1 to LK_STRETCH_MAX */
    u8 sk[LK_KEY], vk[LK_KEY];
} LkForm;

#define LK_U_MUST 0x01          /* the password must be changed (flags of AUTH 4) */
#define LK_U_ADMIN 0x02         /* administers the server (the same) */
#define LK_U_CLOSED 0x80        /* may not log in */
typedef struct LkUser {
    char name[LK_NAME_MAX + 1];
    char full[LK_FULL_MAX + 1]; /* no colon or control character */
    u8 flags;
    LkForm form;
} LkUser;

/* ---- the login ---- */
/* What both sides keep of a login as long as the link is up: for PASSWORD, and
 * for a key made from the login (2.4). CK is a secret. */
typedef struct LkKeep {
    u8 ck[LK_KEY], nc[LK_NUM], ns[LK_NUM];
} LkKeep;

/* One login, at either side. 344 bytes: in a block for as long as it takes, then
 * lk_wipe(). */
typedef struct LkLogin {
    LkB2s b;
    u8 stage;                   /* private */
    u8 known;                   /* server: there is such a user and he may log in */
    u8 flags;                   /* of AUTH 4 */
    char name[LK_NAME_MAX + 1];
    u16 left;                   /* rounds of stretching still to do */
    LkForm form;                /* salt, n; client: SK and VK once P is there */
    u8 p[LK_KEY];               /* client: P, once left is 0 */
    LkKeep keep;
} LkLogin;

/* The payloads of both HELLOs as they came and went, to the last byte: also what a
 * newer program put behind the fields that this one knows. */
typedef struct LkHellos {
    const u8 *client, *server;
    u16 nclient, nserver;
} LkHellos;

/* The client, in this order. Errors: GE_FORMAT for a field that cannot be, GE_RANGE
 * for a step out of turn. After any error the login is over. */
/* 1. AUTH 1 has the name and l->keep.nc. */
int lk_cli_begin(LkLogin *l, const char *name);
/* 2. With the fields of AUTH 2. */
int lk_cli_asked(LkLogin *l, const u8 *salt, u16 nsalt, u32 n, const u8 *ns, u16 nns);
/* 3. Either the password, and then lk_stretch() until nothing is left, or
 * the P that was kept. */
int lk_cli_password(LkLogin *l, const u8 *pass, u16 n);
int lk_cli_known(LkLogin *l, const u8 *p);
/* Does at most so many rounds (two runs of the compression function each) and returns
 * how many are left of l->form.n: so a dialog shows its progress and looks for
 * Esc. */
u16 lk_stretch(LkLogin *l, u16 rounds);
/* 4. Makes the proof for AUTH 3, LK_KEY bytes. */
int lk_cli_proof(LkLogin *l, const LkHellos *h, u8 *proof);
/* 5. With the proof in AUTH 4. GE_PERM: this is not the server that has the user.
 * After GE_OK l->p may be kept, and l->keep is good. */
int lk_cli_check(LkLogin *l, const u8 *proof, u16 n);

/* The server. 1. With the fields of AUTH 1. u: the user of that name, or NULL: he gets
 * a salt like any other, made from the secret of the store, and n. AUTH 2 has
 * l->form.salt, l->form.n and l->keep.ns. */
int lk_srv_begin(LkLogin *l, const LkUser *u, const u8 *secret, u16 n,
                 const char *name, u16 nname, const u8 *nc, u16 nnc);
/* 2. With the proof in AUTH 3. Makes the proof for AUTH 4, which has l->flags, too.
 * GE_PERM: the name or the password is not right, and nothing says which. A
 * challenge is good for one answer, right or wrong: after that lk_srv_begin()
 * again. */
int lk_srv_proof(LkLogin *l, const LkHellos *h, const u8 *proof, u16 n, u8 *answer);

/* ---- a new password ---- */
/* Begins to work out the stored form of a password with a new salt; then
 * lk_stretch() until nothing is left, and lk_new_form(). The client does it for
 * PASSWORD, gusd for its command. */
int lk_new_begin(LkLogin *l, const char *name, const u8 *pass, u16 npass, u16 n);
int lk_new_form(LkLogin *l, LkForm *f);
/* Covers SK and VK for the way, or uncovers them: the same at both sides. */
void lk_cover(LkB2s *s, const LkKeep *k, LkForm *f);

/* ---- the file with the users (lkuser.c) ----
 *     %gus users 1
 *     secret HEX                  the secret of the store
 *     name:full name:salt:n:SK:VK:flags       in the order of the names; flags: a
 *                                 administers, m must change, c closed, or -
 *     %end COUNT CRC              CRC-32 of all before this line
 * Only the server's user may read it. */
#define LK_SECRET 16
typedef struct LkUsers {
    LkUser *u;                  /* room of the caller, in the order of the names */
    u16 n, max;
    u8 secret[LK_SECRET];
    u16 line;                   /* after GE_FORMAT: the line that is damaged */
} LkUsers;

/* No users yet and a new secret: a new store. */
int lk_users_begin(LkUsers *us, LkUser *room, u16 max);
/* Reads the file in place of what is there. The whole file is checked before anything
 * is taken: after an error the users are those of before (or none, if the disk fails
 * when it is read for the second time). GE_FORMAT: damaged; GE_VERSION: of a newer
 * program; GE_TOOBIG: more than max. us->u and us->max must be set. */
int lk_users_read(LkUsers *us, const char *path);
/* Writes a new file, forces it to the disk and gives it the name. After an error the
 * old file is as it was. */
int lk_users_write(const LkUsers *us, const char *path);
LkUser *lk_users_find(const LkUsers *us, const char *name, u16 n);
/* A new user, or another state of one. GE_FORMAT: a field that the file cannot hold. */
int lk_users_put(LkUsers *us, const LkUser *u);

#endif
