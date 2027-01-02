/* lkauth.c -- BLAKE2s and the login by challenge and response (lkauth.h,
 * docs/phase3/server.md 2.1 to 2.3). */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "lkauth.h"
#include <string.h>

/* ---- BLAKE2s ---- */

static const u32 GUS_CODE iv[8] = {
    0x6A09E667UL, 0xBB67AE85UL, 0x3C6EF372UL, 0xA54FF53AUL,
    0x510E527FUL, 0x9B05688CUL, 0x1F83D9ABUL, 0x5BE0CD19UL
};

static const u8 GUS_CODE sigma[160] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
    14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3,
    11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4,
    7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8,
    9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13,
    2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9,
    12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11,
    13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10,
    6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5,
    10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0
};

/* To the right by k, which is less than 16; and by 16. */
#if UINT_MAX == 0xFFFFU
/* In halves: Open Watcom shifts 32 bits one by one, in memory. */
#define LOW(x) ((u16)(x))
#define HIGH(x) ((u16)((x) >> 16))
#define JOIN(h, l) ((u32)(u16)(h) << 16 | (u16)(l))
#define ROR(x, k) JOIN(HIGH(x) >> (k) | LOW(x) << (16 - (k)), LOW(x) >> (k) | HIGH(x) << (16 - (k)))
#define SWAP(x) JOIN(LOW(x), HIGH(x))
#else
#define ROR(x, k) ((x) >> (k) | (x) << (32 - (k)))
#define SWAP(x) ROR(x, 16)
#endif

/* One quarter round. i is the place of its two words in sigma. */
#define MIX(ia, ib, ic, id, i) \
    do { \
        a = v[ia] + (b = v[ib]) + m[sigma[i]]; \
        d = v[id] ^ a; d = SWAP(d); \
        c = v[ic] + d; \
        b ^= c; b = ROR(b, 12); \
        v[ia] = a += b + m[sigma[(i) + 1]]; \
        d ^= a; v[id] = d = ROR(d, 8); \
        v[ic] = c += d; \
        b ^= c; v[ib] = ROR(b, 7); \
    } while (0)

/* The compression function on the block in s->b. */
static void compress(LkB2s *s, int last)
{
    u32 *v = s->v, *m = s->m;
    const u8 *p = s->b;
    u32 a, b, c, d;
    u16 i;

    for (i = 0; i < 16; i++, p += 4)
        m[i] = (u32)((u16)p[3] << 8 | p[2]) << 16 | (u16)((u16)p[1] << 8 | p[0]);
    for (i = 0; i < 8; i++) {
        v[i] = s->h[i];
        v[i + 8] = iv[i];
    }
    v[12] ^= s->count;
    if (last)
        v[14] = ~v[14];
    for (i = 0; i < 160; i += 16) {
        MIX(0, 4, 8, 12, i);
        MIX(1, 5, 9, 13, i + 2);
        MIX(2, 6, 10, 14, i + 4);
        MIX(3, 7, 11, 15, i + 6);
        MIX(0, 5, 10, 15, i + 8);
        MIX(1, 6, 11, 12, i + 10);
        MIX(2, 7, 8, 13, i + 12);
        MIX(3, 4, 9, 14, i + 14);
    }
    for (i = 0; i < 8; i++)
        s->h[i] ^= v[i] ^ v[i + 8];
}

void lk_b2s_begin(LkB2s *s, u8 out, const u8 *key, u8 klen)
{
    u16 i;

    for (i = 0; i < 8; i++)
        s->h[i] = iv[i];
    s->h[0] ^= 0x01010000UL ^ (u16)((u16)klen << 8 | out);
    s->count = 0;
    s->n = 0;
    s->out = out;
    if (klen > 0) {
        memset(s->b, 0, sizeof s->b);
        memcpy(s->b, key, klen);
        s->n = sizeof s->b;
    }
}

void lk_b2s_add(LkB2s *s, const u8 *p, u16 n)
{
    u16 k;

    while (n > 0) {
        /* The last block is only known to be that at the end. */
        if (s->n == sizeof s->b) {
            s->count += sizeof s->b;
            compress(s, 0);
            s->n = 0;
        }
        k = (u16)(sizeof s->b - s->n);
        k = GUS_MIN(k, n);
        memcpy(s->b + s->n, p, k);
        s->n = (u8)(s->n + k);
        p += k;
        n = (u16)(n - k);
    }
}

void lk_b2s_end(LkB2s *s, u8 *digest)
{
    u16 i;

    s->count += s->n;
    memset(s->b + s->n, 0, sizeof s->b - s->n);
    compress(s, 1);
    for (i = 0; i < s->out; i++)
        digest[i] = (u8)(s->h[i >> 2] >> ((i & 3) << 3));
}

/* ---- helpers ---- */

void lk_wipe(void *p, u16 n)
{
    volatile u8 *q = (volatile u8 *)p;

    while (n-- > 0)
        *q++ = 0;
}

int lk_same(const u8 *a, const u8 *b, u16 n)
{
    u8 diff = 0;

    while (n-- > 0)
        diff |= (u8)(*a++ ^ *b++);
    return diff == 0;
}

int lk_fresh(LkB2s *s, u8 *out, u16 n)
{
    static u32 count;           /* two calls within one tick of a clock */
    u8 raw[32], digest[LK_KEY];
    int rc;

    if (n > sizeof digest)
        return GE_RANGE;
    rc = os_random(raw + 4, sizeof raw - 4);
    if (rc < 0)
        return rc;
    gus_put32(raw, ++count);
    lk_b2s_begin(s, sizeof digest, NULL, 0);
    lk_b2s_add(s, raw, sizeof raw);
    lk_b2s_end(s, digest);
    memcpy(out, digest, n);
    lk_wipe(raw, sizeof raw);
    lk_wipe(digest, sizeof digest);
    return rc;
}

/* ---- the derivations ---- */

/* On DOS in the code of this file, as all of it. */
enum { W_CLIENT, W_SERVER, W_CHANGE };
static const u8 GUS_CODE words[3][10] = {
    { 'G', 'U', 'S', ' ', 'c', 'l', 'i', 'e', 'n', 't' },
    { 'G', 'U', 'S', ' ', 's', 'e', 'r', 'v', 'e', 'r' },
    { 'G', 'U', 'S', ' ', 'c', 'h', 'a', 'n', 'g', 'e' }
};

static void add_words(LkB2s *s, int which)
{
    u8 w[10];
    u16 i;

    for (i = 0; i < sizeof w; i++)
        w[i] = words[which][i];
    lk_b2s_add(s, w, sizeof w);
}

/* out = B(key; words) */
static void derive(LkB2s *s, const u8 *key, int which, u8 *out)
{
    lk_b2s_begin(s, LK_KEY, key, LK_KEY);
    add_words(s, which);
    lk_b2s_end(s, out);
}

/* sk = B(ck) */
static void stored_key(LkB2s *s, const u8 *ck, u8 *sk)
{
    lk_b2s_begin(s, LK_KEY, NULL, 0);
    lk_b2s_add(s, ck, LK_KEY);
    lk_b2s_end(s, sk);
}

static void add_counted(LkB2s *s, const u8 *p, u16 n)
{
    u8 len[5];

    lk_b2s_add(s, len, (u16)gus_vput(len, n));
    lk_b2s_add(s, p, n);
}

/* out = B(key; T), or with flags (not negative) B(key; "S" flags T). The name and each HELLO have their length in
 * front. Without it, somebody in the middle could move the border between
 * the HELLOs: what he adds to the client's would be the beginning of the server's. */
static void prove(LkLogin *l, const u8 *key, int flags, const LkHellos *h, u8 *out)
{
    u8 mark[2];

    lk_b2s_begin(&l->b, LK_KEY, key, LK_KEY);
    if (flags >= 0) {
        mark[0] = 'S';
        mark[1] = (u8)flags;
        lk_b2s_add(&l->b, mark, 2);
    }
    add_counted(&l->b, (const u8 *)l->name, (u16)strlen(l->name));
    lk_b2s_add(&l->b, l->keep.nc, LK_NUM);
    lk_b2s_add(&l->b, l->keep.ns, LK_NUM);
    add_counted(&l->b, h->client, h->nclient);
    add_counted(&l->b, h->server, h->nserver);
    lk_b2s_end(&l->b, out);
}

static void xor_key(u8 *to, const u8 *with)
{
    u16 i;

    for (i = 0; i < LK_KEY; i++)
        to[i] ^= with[i];
}

/* ---- stretching ---- */

/* p = S(0) */
static int stretch_begin(LkLogin *l, const u8 *pass, u16 n)
{
    u8 colon = ':';

    if (n > LK_PASS_MAX)
        return GE_FORMAT;
    lk_b2s_begin(&l->b, LK_KEY, l->form.salt, LK_NUM);
    lk_b2s_add(&l->b, (const u8 *)l->name, (u16)strlen(l->name));
    lk_b2s_add(&l->b, &colon, 1);
    lk_b2s_add(&l->b, pass, n);
    lk_b2s_end(&l->b, l->p);
    l->left = l->form.n;
    return GE_OK;
}

u16 lk_stretch(LkLogin *l, u16 rounds)
{
    for (; rounds > 0 && l->left > 0; rounds--, l->left--) {
        lk_b2s_begin(&l->b, LK_KEY, l->p, LK_KEY);
        lk_b2s_add(&l->b, l->form.salt, LK_NUM);
        lk_b2s_end(&l->b, l->p);
    }
    return l->left;
}

/* CK, SK and VK from P. */
static void keys(LkLogin *l)
{
    derive(&l->b, l->p, W_CLIENT, l->keep.ck);
    stored_key(&l->b, l->keep.ck, l->form.sk);
    derive(&l->b, l->p, W_SERVER, l->form.vk);
}

/* ---- the login ---- */

enum { ST_OVER, ST_NAMED, ST_ASKED, ST_KEYED, ST_PROVED, ST_IN, ST_NEW };

/* After a login the stored keys are of no more use. */
static void settle(LkLogin *l)
{
    lk_wipe(&l->b, sizeof l->b);
    lk_wipe(l->form.sk, LK_KEY);
    lk_wipe(l->form.vk, LK_KEY);
    l->stage = ST_IN;
}

/* The login has failed: nothing of it stays. */
static int over(LkLogin *l, int rc)
{
    lk_wipe(l, sizeof *l);
    return rc;
}

static int begin(LkLogin *l, const char *name, u16 n)
{
    lk_wipe(l, sizeof *l);
    if (!lk_user_ok((const u8 *)name, n))
        return GE_FORMAT;
    memcpy(l->name, name, n);
    return GE_OK;
}

int lk_cli_begin(LkLogin *l, const char *name)
{
    int rc = begin(l, name, (u16)strlen(name));

    if (rc == GE_OK)
        rc = lk_fresh(&l->b, l->keep.nc, LK_NUM);
    if (rc < 0)
        return over(l, rc);
    l->stage = ST_NAMED;
    return GE_OK;
}

int lk_cli_asked(LkLogin *l, const u8 *salt, u16 nsalt, u32 n, const u8 *ns, u16 nns)
{
    if (l->stage != ST_NAMED)
        return over(l, GE_RANGE);
    if (nsalt != LK_NUM || nns != LK_NUM || n == 0 || n > LK_ROUNDS_MAX)
        return over(l, GE_FORMAT);
    memcpy(l->form.salt, salt, LK_NUM);
    memcpy(l->keep.ns, ns, LK_NUM);
    l->form.n = (u16)n;
    l->stage = ST_ASKED;
    return GE_OK;
}

int lk_cli_password(LkLogin *l, const u8 *pass, u16 n)
{
    int rc = l->stage == ST_ASKED ? stretch_begin(l, pass, n) : GE_RANGE;

    if (rc != GE_OK)
        return over(l, rc);
    l->stage = ST_KEYED;
    return GE_OK;
}

int lk_cli_known(LkLogin *l, const LkKept *k)
{
    if (l->stage != ST_ASKED)
        return over(l, GE_RANGE);
    if (k->n != l->form.n || memcmp(k->salt, l->form.salt, LK_NUM) != 0)
        return GE_NOTFOUND;
    memcpy(l->p, k->p, LK_KEY);
    l->stage = ST_KEYED;
    return GE_OK;
}

int lk_cli_proof(LkLogin *l, const LkHellos *h, u8 *proof)
{
    if (l->stage != ST_KEYED || l->left > 0)
        return over(l, GE_RANGE);
    keys(l);
    prove(l, l->form.sk, -1, h, proof);
    xor_key(proof, l->keep.ck);
    l->stage = ST_PROVED;
    return GE_OK;
}

int lk_cli_check(LkLogin *l, const LkHellos *h, const u8 *proof, u16 n, u8 flags)
{
    if (l->stage != ST_PROVED)
        return over(l, GE_RANGE);
    if (n != LK_KEY)
        return over(l, GE_FORMAT);
    prove(l, l->form.vk, flags, h, l->form.vk);
    if (!lk_same(proof, l->form.vk, LK_KEY))
        return over(l, GE_PERM);
    l->flags = flags;
    settle(l);
    return GE_OK;
}

void lk_cli_kept(const LkLogin *l, LkKept *k)
{
    memcpy(k->salt, l->form.salt, LK_NUM);
    k->n = l->form.n;
    memcpy(k->p, l->p, LK_KEY);
}

int lk_srv_begin(LkLogin *l, const LkUser *u, const u8 *secret, u16 n,
                 const char *name, u16 nname, const u8 *nc, u16 nnc)
{
    int rc = nnc == LK_NUM ? begin(l, name, nname) : GE_FORMAT;

    if (rc == GE_OK)
        rc = lk_fresh(&l->b, l->keep.ns, LK_NUM);
    if (rc < 0)
        return over(l, rc);
    memcpy(l->keep.nc, nc, LK_NUM);
    /* Worked out for every name: the time does not tell which are known. */
    lk_b2s_begin(&l->b, LK_KEY, secret, LK_SECRET);
    lk_b2s_add(&l->b, (const u8 *)l->name, nname);
    lk_b2s_end(&l->b, l->form.sk);
    memcpy(l->form.salt, l->form.sk, LK_NUM);
    l->form.n = n;
    if (u != NULL) {
        l->form = u->form;
        l->flags = (u8)(u->flags & (LK_AUTH_CHANGE | LK_AUTH_ADMIN));
        l->known = (u->flags & LK_U_CLOSED) == 0;
    }
    l->stage = ST_ASKED;
    return GE_OK;
}

int lk_srv_proof(LkLogin *l, const LkHellos *h, const u8 *proof, u16 n, u8 *answer)
{
    u8 sk[LK_KEY];
    int right;

    if (l->stage != ST_ASKED)
        return over(l, GE_RANGE);
    if (n != LK_KEY)
        return over(l, GE_FORMAT);
    prove(l, l->form.sk, -1, h, l->keep.ck);
    xor_key(l->keep.ck, proof);
    stored_key(&l->b, l->keep.ck, sk);
    right = lk_same(sk, l->form.sk, LK_KEY) & l->known;
    lk_wipe(sk, sizeof sk);
    if (!right)
        return over(l, GE_PERM);
    prove(l, l->form.vk, l->flags, h, answer);
    settle(l);
    return GE_OK;
}

/* ---- by account ---- */

static int may_account(int local, const LkUser *u)
{
    return local && u != NULL && (u->flags & LK_U_CLOSED) == 0;
}

int lk_login_pick(const u8 *logins, u16 n, int local, const LkUser *u)
{
    int pick = 0;

    for (; n > 0; n--, logins++) {
        if (*logins == LK_LOGIN_ACCOUNT && may_account(local, u))
            return LK_LOGIN_ACCOUNT;
        if (*logins == LK_LOGIN_PASS)
            pick = LK_LOGIN_PASS;
    }
    return pick;
}

int lk_srv_account(LkLogin *l, int picked, int local, const LkUser *u)
{
    if (picked != LK_LOGIN_ACCOUNT || !may_account(local, u))
        return over(l, GE_PERM);
    /* He has typed no password that he would have to change. */
    return lk_cli_account(l, (const u8 *)u->name, (u16)strlen(u->name),
                          (u8)(u->flags & LK_AUTH_ADMIN));
}

int lk_cli_account(LkLogin *l, const u8 *name, u16 n, u8 flags)
{
    int rc = begin(l, (const char *)name, n);

    if (rc != GE_OK)
        return rc;
    l->flags = flags;
    l->stage = ST_IN;
    return GE_OK;
}

/* ---- a new password ---- */

int lk_new_begin(LkLogin *l, const char *name, const u8 *pass, u16 npass, u16 n)
{
    int rc = begin(l, name, (u16)strlen(name));

    if (rc == GE_OK && (n == 0 || n > LK_ROUNDS_MAX))
        rc = GE_RANGE;
    if (rc == GE_OK)
        rc = lk_fresh(&l->b, l->form.salt, LK_NUM);
    l->form.n = n;
    if (rc >= 0)
        rc = stretch_begin(l, pass, npass);
    if (rc != GE_OK)
        return over(l, rc);
    l->stage = ST_NEW;
    return GE_OK;
}

int lk_new_form(LkLogin *l, LkForm *f)
{
    if (l->stage != ST_NEW || l->left > 0)
        return over(l, GE_RANGE);
    keys(l);
    *f = l->form;
    return over(l, GE_OK);
}

/* Begins B(CK; "GUS change" what salt Nc Ns). */
static void change_begin(LkB2s *s, const LkKeep *k, const LkForm *f, u8 what)
{
    lk_b2s_begin(s, LK_KEY, k->ck, LK_KEY);
    add_words(s, W_CHANGE);
    lk_b2s_add(s, &what, 1);
    lk_b2s_add(s, f->salt, LK_NUM);
    lk_b2s_add(s, k->nc, LK_NUM);
    lk_b2s_add(s, k->ns, LK_NUM);
}

/* Each key has a pad of its own: covered with the same one, the two would show how
 * they differ. */
static void pads(LkB2s *s, const LkKeep *k, LkForm *f)
{
    u8 pad[LK_KEY];

    change_begin(s, k, f, 'S');
    lk_b2s_end(s, pad);
    xor_key(f->sk, pad);
    change_begin(s, k, f, 'V');
    lk_b2s_end(s, pad);
    xor_key(f->vk, pad);
    lk_wipe(pad, sizeof pad);
}

/* Of the form as it goes over the link. */
static void change_check(LkB2s *s, const LkKeep *k, const LkForm *f, u8 *check)
{
    u8 n[2];

    gus_put16(n, f->n);
    change_begin(s, k, f, 'C');
    lk_b2s_add(s, n, sizeof n);
    lk_b2s_add(s, f->sk, LK_KEY);
    lk_b2s_add(s, f->vk, LK_KEY);
    lk_b2s_end(s, check);
}

void lk_cover(LkB2s *s, const LkKeep *k, LkForm *f, u8 *check)
{
    pads(s, k, f);
    change_check(s, k, f, check);
}

int lk_uncover(LkB2s *s, const LkKeep *k, LkForm *f, const u8 *check)
{
    u8 want[LK_KEY];
    int fits;

    if (f->n == 0 || f->n > LK_ROUNDS_MAX)
        return GE_FORMAT;
    change_check(s, k, f, want);
    fits = lk_same(want, check, LK_KEY);
    lk_wipe(want, sizeof want);
    if (!fits)
        return GE_PERM;
    pads(s, k, f);
    return GE_OK;
}
