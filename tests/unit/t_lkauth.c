/* t_lkauth.c -- BLAKE2s, the login by challenge and response, and the file with the
 * users (src/link/lkauth.c, lkuser.c; docs/phase3/server.md, section 2). */
#include "gus.h"
#include "gtest.h"
#include "guscore.h"
#include "gusos.h"
#include "lkauth.h"

static LkB2s b2;
static LkLogin cli, srv;

static const char *hex(const u8 *p, u16 n)
{
    static char text[65];
    u16 i;

    for (i = 0; i < n; i++)
        gus_fmt(text + 2 * i, 3, "%02x", (unsigned)p[i]);
    return text;
}

static int all_zero(const void *p, u16 n)
{
    const u8 *q = (const u8 *)p;

    while (n > 0 && *q == 0) {
        q++;
        n--;
    }
    return n == 0;
}

/* ---- BLAKE2s ---- */

/* Hashes p in pieces of so many bytes. */
static const char *b2s(const u8 *p, u16 n, const u8 *key, u8 klen, u8 out, u16 piece)
{
    static u8 d[32];
    u16 k;

    lk_b2s_begin(&b2, out, key, klen);
    for (; n > 0; n = (u16)(n - k), p += k) {
        k = GUS_MIN(n, piece);
        lk_b2s_add(&b2, p, k);
    }
    lk_b2s_end(&b2, d);
    return hex(d, out);
}

/* The reference's known answers: key 00 01 .. 1f, message 00 01 02 ... */
static const struct { u16 n; const char *digest; } kat[] = {
    { 0, "48a8997da407876b3d79c0d92325ad3b89cbb754d86ab71aee047ad345fd2c49" },
    { 1, "40d15fee7c328830166ac3f918650f807e7e01e177258cdc0a39b11f598066f1" },
    { 63, "c65382513f07460da39833cb666c5ed82e61b9e998f4b0c4287cee56c3cc9bcd" },
    { 64, "8975b0577fd35566d750b362b0897a26c399136df07bababbde6203ff2954ed4" },
    { 65, "21fe0ceb0052be7fb0f004187cacd7de67fa6eb0938d927677f2398c132317a8" },
    { 128, "0c311f38c35a4fb90d651c289d486856cd1413df9b0677f53ece2cd9e477c60a" },
    { 255, "3fb735061abc519dfe979e54c1ee5bfad0a9d858b3315bad34bde999efd724dd" }
};

static void test_vectors(void)
{
    u8 seq[256];
    u16 i;

    for (i = 0; i < 256; i++)
        seq[i] = (u8)i;
    CHECK_STR(b2s(seq, 0, NULL, 0, 32, 1),
              "69217a3079908094e11121d042354a7c1f55b6482ca1a51e1b250dfd1ed0eef9");
    CHECK_STR(b2s((const u8 *)"abc", 3, NULL, 0, 32, 3),
              "508c5e8c327c14e2e1a72ba34eeb452f37458b209ed63a294d999b4c86675982");
    for (i = 0; i < GUS_COUNT(kat); i++) {
        CHECK_STR(b2s(seq, kat[i].n, seq, 32, 32, 255), kat[i].digest);
        CHECK_STR(b2s(seq, kat[i].n, seq, 32, 32, 7), kat[i].digest);
        CHECK_STR(b2s(seq, kat[i].n, seq, 32, 32, 64), kat[i].digest);
    }
}

/* The sequence of the self test in RFC 7693, appendix E. */
static void rfc_seq(u8 *out, u16 n, u16 seed)
{
    u32 a = 0xDEAD4BADUL * seed, b = 1, t;

    while (n-- > 0) {
        t = a + b;
        a = b;
        b = t;
        *out++ = (u8)(t >> 24);
    }
}

/* That self test: digests of 16 to 32 bytes, with a key and without. */
static void test_rfc(void)
{
    static const u8 outs[4] = { 16, 20, 28, 32 };
    static const u16 lens[6] = { 0, 3, 64, 65, 255, 1024 };
    static u8 in[1024];
    static LkB2s all;
    u8 key[32], d[32];
    u16 i, j;

    lk_b2s_begin(&all, 32, NULL, 0);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 6; j++) {
            rfc_seq(in, lens[j], lens[j]);
            lk_b2s_begin(&b2, outs[i], NULL, 0);
            lk_b2s_add(&b2, in, lens[j]);
            lk_b2s_end(&b2, d);
            lk_b2s_add(&all, d, outs[i]);
            rfc_seq(key, outs[i], outs[i]);
            lk_b2s_begin(&b2, outs[i], key, outs[i]);
            lk_b2s_add(&b2, in, lens[j]);
            lk_b2s_end(&b2, d);
            lk_b2s_add(&all, d, outs[i]);
        }
    lk_b2s_end(&all, d);
    CHECK_STR(hex(d, 32), "6a411f08ce25adcdfb02aba641451cec53c598b24f4fc787fbdc88797f4c1dfe");
}

/* ---- helpers ---- */

static void test_helpers(void)
{
    u8 a[16], b[16];
    u16 i, j;
    static u8 seen[40][LK_NUM];

    for (i = 0; i < 16; i++)
        a[i] = b[i] = (u8)(i * 17);
    CHECK(lk_same(a, b, 16));
    for (i = 0; i < 16; i++) {
        b[i] ^= 0x80;
        CHECK(!lk_same(a, b, 16));
        b[i] ^= 0x80;
    }
    lk_wipe(a + 1, 14);
    CHECK(a[0] == 0 && a[15] == 255 && all_zero(a, 15));
    CHECK(lk_user_ok((const u8 *)"ann", 3) && lk_user_ok((const u8 *)"a234567890123456", 16));
    CHECK(!lk_user_ok((const u8 *)"", 0) && !lk_user_ok((const u8 *)"a2345678901234567", 17));
    CHECK(!lk_user_ok((const u8 *)"a b", 3) && !lk_user_ok((const u8 *)"a:b", 3) && !lk_user_ok((const u8 *)"a/b", 3) &&
          !lk_user_ok((const u8 *)"a,b", 3) && !lk_user_ok((const u8 *)"a\nb", 3) && !lk_user_ok((const u8 *)"a\177", 2) &&
          !lk_user_ok((const u8 *)"a\0b", 3));
#ifdef GUS_DOS
    CHECK_EQ(lk_fresh(&b2, a, 16), 0);
#else
    CHECK_EQ(lk_fresh(&b2, a, 16), 1);
#endif
    CHECK_EQ(lk_fresh(&b2, a, 17), GE_RANGE);
    for (i = 0; i < GUS_COUNT(seen); i++) {
        CHECK(lk_fresh(&b2, seen[i], LK_NUM) >= 0);
        for (j = 0; j < i; j++)
            CHECK(!lk_same(seen[i], seen[j], LK_NUM));
    }
}

/* ---- the login ---- */

static const u8 salt0[] = { 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17 };
static const u8 nc0[] = { 0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7 };
static const u8 ns0[] = { 0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7 };
static const u8 secret0[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
static const char hc0[] = "GUS\001\000\001 the client";
static const char hs0[] = "GUS\001\000 the server, longer";
static const char pass0[] = "Miller 1843";
static LkHellos hello;
static LkUser ann;

static void hellos(void)
{
    hello.client = (const u8 *)hc0;
    hello.nclient = sizeof hc0 - 1;
    hello.server = (const u8 *)hs0;
    hello.nserver = sizeof hs0 - 1;
}

static void new_user(LkUser *u, const char *name, const char *pass, u16 n)
{
    memset(u, 0, sizeof *u);
    gus_strlcpy(u->name, name, sizeof u->name);
    CHECK_EQ(lk_new_begin(&cli, name, (const u8 *)pass, (u16)strlen(pass), n), GE_OK);
    CHECK_EQ(lk_stretch(&cli, 4096), 0);
    CHECK_EQ(lk_new_form(&cli, &u->form), GE_OK);
    CHECK(all_zero(&cli, sizeof cli));
}

/* AUTH 1 and 2. */
static void ask(const LkUser *u, const char *name)
{
    CHECK_EQ(lk_cli_begin(&cli, name), GE_OK);
    CHECK_EQ(lk_srv_begin(&srv, u, secret0, LK_STRETCH, name, (u16)strlen(name),
                          cli.keep.nc, LK_NUM), GE_OK);
    CHECK_EQ(lk_cli_asked(&cli, srv.form.salt, LK_NUM, srv.form.n, srv.keep.ns, LK_NUM), GE_OK);
}

static void answer(const char *pass, u8 *proof)
{
    CHECK_EQ(lk_cli_password(&cli, (const u8 *)pass, (u16)strlen(pass)), GE_OK);
    CHECK_EQ(lk_stretch(&cli, 4096), 0);
    CHECK_EQ(lk_cli_proof(&cli, &hello, proof), GE_OK);
}

/* Every byte of the login as the design has it: numbers from a model in Python made
 * from the text alone. */
static void test_model(void)
{
    u8 proof[LK_KEY], back[LK_KEY];
    LkForm f;
    u16 left = 99;

    CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
    memcpy(cli.keep.nc, nc0, LK_NUM);
    CHECK_EQ(lk_cli_asked(&cli, salt0, LK_NUM, 16, ns0, LK_NUM), GE_OK);
    CHECK_EQ(lk_cli_password(&cli, (const u8 *)pass0, sizeof pass0 - 1), GE_OK);
    /* In steps, as a dialog does it. */
    CHECK_EQ(lk_stretch(&cli, 0), 16);
    CHECK_EQ(lk_stretch(&cli, 5), 11);
    while (left > 0)
        left = lk_stretch(&cli, 3);
    CHECK_STR(hex(cli.p, LK_KEY), "f5d30d9068b48c8c121b5c90038d5062");
    CHECK_EQ(lk_cli_proof(&cli, &hello, proof), GE_OK);
    CHECK_STR(hex(proof, LK_KEY), "09cfaba40639487d3c93a3a81710186b");
    CHECK_STR(hex(cli.keep.ck, LK_KEY), "58939108923df30de698f92dff0fe1af");

    memcpy(ann.form.salt, salt0, LK_NUM);
    ann.form.n = 16;
    memcpy(ann.form.sk, "\254\166\175\006\163\306\267\242\323\264\110\372\153\002\340\174", 16);
    memcpy(ann.form.vk, "\173\315\247\120\200\320\055\310\056\303\175\364\033\123\130\072", 16);
    CHECK_STR(hex(ann.form.sk, LK_KEY), "ac767d0673c6b7a2d3b448fa6b02e07c");
    CHECK_STR(hex(ann.form.vk, LK_KEY), "7bcda75080d02dc82ec37df41b53583a");
    CHECK_EQ(lk_srv_begin(&srv, &ann, secret0, 16, "ann", 3, nc0, LK_NUM), GE_OK);
    CHECK_MEM(srv.form.salt, salt0, LK_NUM);
    memcpy(srv.keep.ns, ns0, LK_NUM);
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
    CHECK_STR(hex(back, LK_KEY), "b4dcf334254960ea46b2451649f6a2f4");
    CHECK_EQ(lk_cli_check(&cli, &hello, back, LK_KEY, srv.flags), GE_OK);
    CHECK_MEM(&cli.keep, &srv.keep, sizeof cli.keep);

    f = ann.form;
    lk_cover(&b2, &cli.keep, &f, proof);
    CHECK_STR(hex(f.sk, LK_KEY), "24c99cac4c2e9f0bcdf8bfddb40f078c");
    CHECK_STR(hex(f.vk, LK_KEY), "6be97fd8021825a845c209dae5474446");
    CHECK_STR(hex(proof, LK_KEY), "a21e400c9fa363306120091118b997dd");
    CHECK_EQ(lk_uncover(&b2, &srv.keep, &f, proof), GE_OK);
    CHECK_MEM(&f, &ann.form, sizeof f);
}

static void test_login(void)
{
    u8 proof[LK_KEY], back[LK_KEY], first[LK_NUM];
    LkKept kept;
    u16 i;

    new_user(&ann, "ann", pass0, 3);
    ann.flags = LK_AUTH_CHANGE | LK_AUTH_ADMIN;
    ask(&ann, "ann");
    CHECK_EQ(srv.form.n, 3);
    memcpy(first, srv.keep.ns, LK_NUM);
    answer(pass0, proof);
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
    CHECK_EQ(srv.flags, LK_AUTH_CHANGE | LK_AUTH_ADMIN);
    CHECK_EQ(lk_cli_check(&cli, &hello, back, LK_KEY, srv.flags), GE_OK);
    /* Nothing stays in the working words, and no stored key. */
    CHECK(all_zero(&cli.b, sizeof cli.b) && all_zero(&srv.b, sizeof srv.b));
    CHECK(all_zero(cli.form.sk, LK_KEY) && all_zero(srv.form.sk, LK_KEY));
    CHECK(all_zero(cli.form.vk, LK_KEY) && all_zero(srv.form.vk, LK_KEY));
    CHECK_EQ(cli.flags, LK_AUTH_CHANGE | LK_AUTH_ADMIN);
    /* With what was kept, and with another number of the server. */
    lk_cli_kept(&cli, &kept);
    CHECK_EQ(kept.n, 3);
    ask(&ann, "ann");
    CHECK(memcmp(first, srv.keep.ns, LK_NUM) != 0);
    CHECK_EQ(lk_cli_known(&cli, &kept), GE_OK);
    CHECK_EQ(lk_cli_proof(&cli, &hello, proof), GE_OK);
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
    CHECK_EQ(lk_cli_check(&cli, &hello, back, LK_KEY, srv.flags), GE_OK);

    /* The flags changed on the way: any bit of them. */
    for (i = 0; i < 8; i++) {
        ask(&ann, "ann");
        CHECK_EQ(lk_cli_known(&cli, &kept), GE_OK);
        CHECK_EQ(lk_cli_proof(&cli, &hello, proof), GE_OK);
        CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
        CHECK_EQ(lk_cli_check(&cli, &hello, back, LK_KEY, (u8)(srv.flags ^ 1 << i)), GE_PERM);
        CHECK(all_zero(&cli, sizeof cli));
    }

    /* The password is another one since, or the same with another n: what was kept is not
     * used, and the password can be asked for in the same login. */
    new_user(&ann, "ann", "another", 3);
    ask(&ann, "ann");
    CHECK_EQ(lk_cli_known(&cli, &kept), GE_NOTFOUND);
    answer("another", proof);
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
    CHECK_EQ(lk_cli_check(&cli, &hello, back, LK_KEY, srv.flags), GE_OK);
    lk_cli_kept(&cli, &kept);
    kept.n++;
    ask(&ann, "ann");
    CHECK_EQ(lk_cli_known(&cli, &kept), GE_NOTFOUND);
}

/* The server refuses this proof, and nothing of the login stays. */
static void refused(const u8 *proof, u16 n, int why)
{
    u8 back[LK_KEY];

    memset(back, 0x55, sizeof back);
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, n, back), why);
    CHECK(back[0] == 0x55 && back[15] == 0x55);
    CHECK(all_zero(&srv, sizeof srv));
}

static void test_refused(void)
{
    static LkLogin other;
    u8 proof[LK_KEY], old[LK_KEY], back[LK_KEY], salt[LK_NUM];
    LkUser bob;
    u16 i;

    new_user(&ann, "ann", pass0, 2);
    new_user(&bob, "bob", pass0, 2);
    CHECK(memcmp(ann.form.salt, bob.form.salt, LK_NUM) != 0);

    /* A wrong password, by one letter; an empty one. */
    ask(&ann, "ann");
    answer("miller 1843", proof);
    refused(proof, LK_KEY, GE_PERM);
    ask(&ann, "ann");
    answer("", proof);
    refused(proof, LK_KEY, GE_PERM);

    /* The right one of somebody else, with his stored form and without. */
    ask(&bob, "ann");
    answer(pass0, proof);
    refused(proof, LK_KEY, GE_PERM);

    /* A name that is not known: the salt is the same each time, another for
     * another name and another store, and n is that of the store. */
    ask(NULL, "nobody");
    CHECK_EQ(srv.form.n, LK_STRETCH);
    memcpy(salt, srv.form.salt, LK_NUM);
    answer(pass0, proof);
    refused(proof, LK_KEY, GE_PERM);
    ask(NULL, "nobody");
    CHECK_MEM(salt, srv.form.salt, LK_NUM);
    ask(NULL, "nobodx");
    CHECK(memcmp(salt, srv.form.salt, LK_NUM) != 0);
    CHECK_EQ(lk_srv_begin(&srv, NULL, ann.form.sk, 16, "nobody", 6, nc0, LK_NUM),
             GE_OK);
    CHECK(memcmp(salt, srv.form.salt, LK_NUM) != 0);

    /* One that is closed, with the right password. */
    ann.flags = LK_U_CLOSED;
    ask(&ann, "ann");
    CHECK_MEM(srv.form.salt, ann.form.salt, LK_NUM);
    answer(pass0, proof);
    refused(proof, LK_KEY, GE_PERM);
    ann.flags = 0;

    /* A proof that was overheard, in the next login; and the same client number. */
    ask(&ann, "ann");
    answer(pass0, old);
    CHECK_EQ(lk_srv_proof(&srv, &hello, old, LK_KEY, back), GE_OK);
    CHECK_EQ(lk_srv_begin(&srv, &ann, secret0, 16, "ann", 3, cli.keep.nc, LK_NUM), GE_OK);
    refused(old, LK_KEY, GE_PERM);

    /* A challenge answered twice: after a right answer and after a wrong one. */
    ask(&ann, "ann");
    answer(pass0, proof);
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
    refused(proof, LK_KEY, GE_RANGE);
    ask(&ann, "ann");
    answer(pass0, proof);
    proof[3] ^= 1;
    refused(proof, LK_KEY, GE_PERM);
    proof[3] ^= 1;
    refused(proof, LK_KEY, GE_RANGE);

    /* The answer to the challenge of another server that has the same user. */
    ask(&ann, "ann");
    other = srv;
    CHECK_EQ(lk_srv_begin(&srv, &ann, secret0, 16, "ann", 3, cli.keep.nc, LK_NUM), GE_OK);
    answer(pass0, proof);
    refused(proof, LK_KEY, GE_PERM);
    srv = other;
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);

    /* Any bit of the proof. */
    ask(&ann, "ann");
    answer(pass0, proof);
    other = srv;
    for (i = 0; i < LK_KEY; i++) {
        srv = other;
        proof[i] ^= (u8)(1 << (i & 7));
        refused(proof, LK_KEY, GE_PERM);
        proof[i] ^= (u8)(1 << (i & 7));
    }

    /* A proof before there is a challenge. */
    memset(&srv, 0, sizeof srv);
    refused(proof, LK_KEY, GE_RANGE);
}

/* Fields that are too short or too long, steps out of turn. */
static void test_fields(void)
{
    u8 proof[LK_KEY + 1], back[LK_KEY], long_pass[LK_PASS_MAX + 1];
    LkKept kept;
    u16 i;

    new_user(&ann, "ann", pass0, 1);
    memset(proof, 0, sizeof proof);
    for (i = 0; i <= LK_KEY + 1; i++)
        if (i != LK_KEY) {
            ask(&ann, "ann");
            refused(proof, i, GE_FORMAT);
        }
    for (i = 0; i < 12; i++)
        if (i != LK_NUM) {
            CHECK_EQ(lk_srv_begin(&srv, &ann, secret0, 16, "ann", 3, proof, i), GE_FORMAT);
            CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
            CHECK_EQ(lk_cli_asked(&cli, salt0, i, 16, ns0, LK_NUM), GE_FORMAT);
            CHECK(all_zero(&cli, sizeof cli));
            CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
            CHECK_EQ(lk_cli_asked(&cli, salt0, LK_NUM, 16, ns0, i), GE_FORMAT);
        }
    CHECK_EQ(lk_srv_begin(&srv, NULL, secret0, 16, "", 0, nc0, LK_NUM), GE_FORMAT);
    CHECK_EQ(lk_srv_begin(&srv, NULL, secret0, 16, "a2345678901234567", 17, nc0, LK_NUM),
             GE_FORMAT);
    CHECK_EQ(lk_srv_begin(&srv, NULL, secret0, 16, "a\0b", 3, nc0, LK_NUM), GE_FORMAT);
    CHECK_EQ(lk_cli_begin(&cli, "a2345678901234567"), GE_FORMAT);
    CHECK_EQ(lk_cli_begin(&cli, ""), GE_FORMAT);

    /* A server that would have no stretching, or keep the client at work. */
    CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
    CHECK_EQ(lk_cli_asked(&cli, salt0, LK_NUM, 0, ns0, LK_NUM), GE_FORMAT);
    CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
    CHECK_EQ(lk_cli_asked(&cli, salt0, LK_NUM, 65536UL + 16, ns0, LK_NUM), GE_FORMAT);
    CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
    CHECK_EQ(lk_cli_asked(&cli, salt0, LK_NUM, 1025, ns0, LK_NUM), GE_FORMAT);
    CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
    CHECK_EQ(lk_cli_asked(&cli, salt0, LK_NUM, 1024, ns0, LK_NUM), GE_OK);
    CHECK_EQ(lk_new_begin(&cli, "ann", nc0, 8, 1025), GE_RANGE);
    CHECK_EQ(lk_new_begin(&cli, "ann", nc0, 8, 0), GE_RANGE);
    CHECK_EQ(lk_new_begin(&cli, "a:b", nc0, 8, 1), GE_FORMAT);

    memset(long_pass, 'x', sizeof long_pass);
    ask(&ann, "ann");
    CHECK_EQ(lk_cli_password(&cli, long_pass, LK_PASS_MAX + 1), GE_FORMAT);
    ask(&ann, "ann");
    CHECK_EQ(lk_cli_password(&cli, long_pass, LK_PASS_MAX), GE_OK);
    /* Not before the stretching is done. */
    CHECK_EQ(lk_cli_proof(&cli, &hello, proof), GE_RANGE);
    CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
    CHECK_EQ(lk_cli_password(&cli, long_pass, 3), GE_RANGE);
    CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
    memset(&kept, 0, sizeof kept);
    CHECK_EQ(lk_cli_known(&cli, &kept), GE_RANGE);
    CHECK_EQ(lk_cli_begin(&cli, "ann"), GE_OK);
    CHECK_EQ(lk_cli_check(&cli, &hello, proof, LK_KEY, 0), GE_RANGE);
    for (i = 0; i <= LK_KEY + 1; i++)
        if (i != LK_KEY) {
            ask(&ann, "ann");
            answer(pass0, proof);
            CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
            CHECK_EQ(lk_cli_check(&cli, &hello, back, i, srv.flags), GE_FORMAT);
        }
}

/* Logs in while the server has seen other HELLOs than the client. */
static int with_hellos(const LkHellos *server)
{
    u8 proof[LK_KEY], back[LK_KEY];

    ask(&ann, "ann");
    answer(pass0, proof);
    return lk_srv_proof(&srv, server, proof, LK_KEY, back);
}

static void test_hellos(void)
{
    u8 c[64], s[64], x[64], proof[LK_KEY], back[LK_KEY];
    LkHellos h;
    u16 i;

    new_user(&ann, "ann", pass0, 1);
    memcpy(c, hc0, hello.nclient);
    memcpy(s, hs0, hello.nserver);
    h = hello;
    h.client = c;
    h.server = s;
    CHECK_EQ(with_hellos(&h), GE_OK);
    c[4] ^= 1;
    CHECK_EQ(with_hellos(&h), GE_PERM);
    c[4] ^= 1;
    s[hello.nserver - 1] ^= 1;
    CHECK_EQ(with_hellos(&h), GE_PERM);
    s[hello.nserver - 1] ^= 1;
    h.nserver--;
    CHECK_EQ(with_hellos(&h), GE_PERM);

    /* Somebody in the middle adds a HELLO x of his own to the client's, where the
     * server passes over it, and puts it before the server's: all bytes together are
     * the same at both sides. */
    memcpy(x, "GUS, no protection", 18);
    memcpy(c + hello.nclient, x, 18);
    h = hello;
    h.client = c;
    h.nclient = (u16)(hello.nclient + 18);
    memcpy(x + 18, hs0, hello.nserver);
    hello.server = x;
    hello.nserver = (u16)(hello.nserver + 18);
    CHECK_EQ(with_hellos(&h), GE_PERM);
    hellos();

    /* A false server: it has no VK, or sends the client's proof back. */
    for (i = 0; i < 3; i++) {
        ask(&ann, "ann");
        answer(pass0, proof);
        CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
        if (i == 0)
            memset(back, 0, sizeof back);
        else if (i == 1)
            memcpy(back, proof, sizeof back);
        else
            back[15] ^= 0x80;
        CHECK_EQ(lk_cli_check(&cli, &hello, back, LK_KEY, srv.flags), GE_PERM);
        CHECK(all_zero(&cli, sizeof cli));
    }
}

/* PASSWORD: the new stored form goes covered, and serves for the next login. */
static void test_password(void)
{
    u8 proof[LK_KEY], back[LK_KEY], check[LK_KEY], *p;
    LkKeep mine, his;
    LkUser fresh;
    LkForm f, again;
    u16 i;

    new_user(&ann, "ann", pass0, 1);
    ask(&ann, "ann");
    answer(pass0, proof);
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
    CHECK_EQ(lk_cli_check(&cli, &hello, back, LK_KEY, srv.flags), GE_OK);
    mine = cli.keep;
    his = srv.keep;
    new_user(&fresh, "ann", "another", 2);
    f = fresh.form;
    lk_cover(&b2, &mine, &f, check);
    /* A listener does not learn how the two keys differ, nor how those of two
     * passwords do: here the same keys with two salts. */
    again = fresh.form;
    again.salt[0] ^= 1;
    lk_cover(&b2, &mine, &again, back);
    for (i = 0; i < LK_KEY; i++) {
        back[i] = (u8)(f.sk[i] ^ f.vk[i] ^ fresh.form.sk[i] ^ fresh.form.vk[i]);
        again.sk[i] ^= f.sk[i];
        again.vk[i] ^= f.vk[i];
    }
    CHECK(!all_zero(back, LK_KEY));
    CHECK(!all_zero(again.sk, LK_KEY) && !all_zero(again.vk, LK_KEY));

    /* Any byte of it changed: refused, and left as it came. */
    for (i = 0; i < LK_NUM + 3 * LK_KEY; i++) {
        p = i < LK_NUM ? f.salt + i : i < LK_NUM + LK_KEY ? f.sk + i - LK_NUM
            : i < LK_NUM + 2 * LK_KEY ? f.vk + i - LK_NUM - LK_KEY
            : check + i - LK_NUM - 2 * LK_KEY;
        *p ^= 0x10;
        again = f;
        CHECK_EQ(lk_uncover(&b2, &his, &f, check), GE_PERM);
        CHECK_MEM(&again, &f, sizeof f);
        *p ^= 0x10;
    }
    f.n = 3;
    CHECK_EQ(lk_uncover(&b2, &his, &f, check), GE_PERM);
    f.n = 0;
    CHECK_EQ(lk_uncover(&b2, &his, &f, check), GE_FORMAT);
    f.n = 1025;
    CHECK_EQ(lk_uncover(&b2, &his, &f, check), GE_FORMAT);
    f.n = 2;
    /* From another login: another number of either side. */
    his.ns[7] ^= 1;
    CHECK_EQ(lk_uncover(&b2, &his, &f, check), GE_PERM);
    his.ns[7] ^= 1;
    his.nc[0] ^= 1;
    CHECK_EQ(lk_uncover(&b2, &his, &f, check), GE_PERM);
    his.nc[0] ^= 1;

    CHECK_EQ(lk_uncover(&b2, &his, &f, check), GE_OK);
    CHECK_MEM(&f, &fresh.form, sizeof f);
    ann.form = f;
    ask(&ann, "ann");
    answer("another", proof);
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_OK);
    ask(&ann, "ann");
    answer(pass0, proof);
    CHECK_EQ(lk_srv_proof(&srv, &hello, proof, LK_KEY, back), GE_PERM);
}

/* The login by account (2.6). */
static void test_account(void)
{
    static const u8 both[2] = { 2, 1 }, turned[2] = { 1, 2 }, pass[1] = { 1 }, acc[1] = { 2 };
    static const u8 new_ones[2] = { 3, 9 };
    LkForm f;
    u8 check[LK_KEY];

    new_user(&ann, "ann", pass0, 1);
    ann.flags = LK_AUTH_ADMIN | LK_AUTH_CHANGE;
    CHECK_EQ(lk_login_pick(both, 2, 1, &ann), LK_LOGIN_ACCOUNT);
    CHECK_EQ(lk_login_pick(turned, 2, 1, &ann), LK_LOGIN_ACCOUNT);
    CHECK_EQ(lk_login_pick(pass, 1, 1, &ann), LK_LOGIN_PASS);
    /* Not local, or no user of the store: the password. */
    CHECK_EQ(lk_login_pick(both, 2, 0, &ann), LK_LOGIN_PASS);
    CHECK_EQ(lk_login_pick(both, 2, 1, NULL), LK_LOGIN_PASS);
    CHECK_EQ(lk_login_pick(acc, 1, 0, &ann), 0);
    CHECK_EQ(lk_login_pick(new_ones, 2, 1, &ann), 0);
    CHECK_EQ(lk_login_pick(both, 0, 1, &ann), 0);

    CHECK_EQ(lk_srv_account(&srv, LK_LOGIN_ACCOUNT, 1, &ann), GE_OK);
    CHECK_STR(srv.name, "ann");
    CHECK_EQ(srv.flags, LK_AUTH_ADMIN);
    CHECK_EQ(lk_cli_account(&cli, (const u8 *)srv.name, 3, srv.flags), GE_OK);
    CHECK_STR(cli.name, "ann");
    CHECK_EQ(cli.flags, LK_AUTH_ADMIN);
    /* A password can be set there, too. */
    CHECK(all_zero(&srv.keep, sizeof srv.keep) && all_zero(&cli.keep, sizeof cli.keep));
    f = ann.form;
    lk_cover(&b2, &cli.keep, &f, check);
    CHECK_EQ(lk_uncover(&b2, &srv.keep, &f, check), GE_OK);
    CHECK_MEM(&f, &ann.form, sizeof f);
    CHECK_EQ(lk_cli_account(&cli, (const u8 *)"a b", 3, 0), GE_FORMAT);

    /* A client that says "by account" where that was not settled. */
    CHECK_EQ(lk_srv_account(&srv, LK_LOGIN_PASS, 1, &ann), GE_PERM);
    CHECK_EQ(lk_srv_account(&srv, LK_LOGIN_ACCOUNT, 0, &ann), GE_PERM);
    CHECK_EQ(lk_srv_account(&srv, LK_LOGIN_ACCOUNT, 1, NULL), GE_PERM);
    CHECK(all_zero(&srv, sizeof srv));
    ann.flags |= LK_U_CLOSED;
    CHECK_EQ(lk_login_pick(both, 2, 1, &ann), LK_LOGIN_PASS);
    CHECK_EQ(lk_srv_account(&srv, LK_LOGIN_ACCOUNT, 1, &ann), GE_PERM);
    ann.flags = 0;
}

/* ---- the file ---- */

#define ROOM 6
static LkUser room[ROOM], room2[ROOM];
static LkUsers us, in;
static u8 file[1400];

static u16 slurp(const char *path)
{
    OsFile f = os_open(path, OS_RD);
    i16 n = f < 0 ? 0 : os_read(f, file, sizeof file);

    if (f >= 0)
        os_close(f);
    return (u16)GUS_MAX(n, 0);
}

static void spit(const char *path, const void *p, u16 n)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, p, n), n);
    CHECK_EQ(os_close(f), GE_OK);
}

/* A user without the work of a password. */
static void quick_user(LkUser *u, const char *name, const char *full, u8 flags)
{
    memset(u, 0, sizeof *u);
    gus_strlcpy(u->name, name, sizeof u->name);
    gus_strlcpy(u->full, full, sizeof u->full);
    u->flags = flags;
    u->form.n = (u16)(name[0] == 'z' ? LK_ROUNDS_MAX : 16);
    memset(u->form.salt, name[0], LK_NUM);
    memset(u->form.sk, 0xF0 | name[1], LK_KEY);
    memset(u->form.vk, 7, LK_KEY);
}

static void some_users(void)
{
    LkUser u;

    CHECK(lk_users_begin(&us, room, ROOM) == GE_OK);
    CHECK(!all_zero(us.secret, LK_SECRET));
    quick_user(&u, "piet", "Piet", LK_U_CLOSED | LK_AUTH_CHANGE | LK_AUTH_ADMIN);
    CHECK_EQ(lk_users_put(&us, &u), GE_OK);
    quick_user(&u, "ann", "Ann M\366ller, Sales / 2nd floor", 0);
    CHECK_EQ(lk_users_put(&us, &u), GE_OK);
    quick_user(&u, "z\344234567890123456", "123456789012345678901234567890123456789012345678",
               LK_AUTH_ADMIN);
    u.name[LK_USER_MAX] = '\0';
    CHECK_EQ(lk_users_put(&us, &u), GE_OK);
    quick_user(&u, "bertram", "", LK_AUTH_CHANGE);
    CHECK_EQ(lk_users_put(&us, &u), GE_OK);
}

/* in has what us has. */
static int as_written(void)
{
    u16 i;

    if (in.n != us.n || memcmp(in.secret, us.secret, LK_SECRET) != 0)
        return 0;
    for (i = 0; i < us.n; i++)
        if (strcmp(in.u[i].name, us.u[i].name) != 0 || strcmp(in.u[i].full, us.u[i].full) != 0 ||
            in.u[i].flags != us.u[i].flags ||
            memcmp(&in.u[i].form, &us.u[i].form, sizeof in.u[i].form) != 0)
            return 0;
    return 1;
}

static void test_users(void)
{
    LkUser u;
    OsStat st;

    some_users();
    CHECK_EQ(us.n, 4);
    CHECK_STR(us.u[0].name, "ann");
    CHECK_STR(us.u[1].name, "bertram");
    CHECK_STR(us.u[2].name, "piet");
    CHECK(lk_users_find(&us, "piet", 4) == &us.u[2]);
    CHECK(lk_users_find(&us, "pie", 3) == NULL && lk_users_find(&us, "piets", 5) == NULL);
    CHECK(lk_users_find(&us, "", 0) == NULL && lk_users_find(&us, "a2345678901234567", 17) == NULL);

    /* A file of before that everybody may read, and what a crash left. */
    spit("users", "old", 3);
    spit("users.new", "left behind", 11);
    CHECK_EQ(lk_users_write(&us, "users"), GE_OK);
    CHECK_EQ(os_stat("users.new", &st), GE_NOTFOUND);
    CHECK_EQ(os_stat("users", &st), GE_OK);
#ifdef GUS_UNIX
    CHECK_EQ(st.perm & 0777, 0600);
#endif
    in.u = room2;
    in.max = ROOM;
    CHECK_EQ(lk_users_read(&in, "users"), GE_OK);
    CHECK(as_written());

    /* A change of one. */
    u = us.u[1];
    u.flags = 0;
    u.form.sk[5] = 0;
    CHECK_EQ(lk_users_put(&us, &u), GE_OK);
    CHECK_EQ(us.n, 4);
    CHECK_EQ(lk_users_write(&us, "users"), GE_OK);
    CHECK(!as_written());
    CHECK_EQ(lk_users_read(&in, "users"), GE_OK);
    CHECK(as_written());

    /* Full; and the room for reading. */
    quick_user(&u, "c", "", 0);
    CHECK_EQ(lk_users_put(&us, &u), GE_OK);
    quick_user(&u, "d", "", 0);
    CHECK_EQ(lk_users_put(&us, &u), GE_OK);
    quick_user(&u, "e", "", 0);
    CHECK_EQ(lk_users_put(&us, &u), GE_TOOBIG);
    CHECK_EQ(us.n, 6);
    CHECK_EQ(lk_users_write(&us, "users"), GE_OK);
    in.max = 5;
    CHECK_EQ(lk_users_read(&in, "users"), GE_TOOBIG);
    CHECK_EQ(in.n, 4);
    in.max = ROOM;
    CHECK_EQ(lk_users_read(&in, "users"), GE_OK);
    CHECK(as_written());

    /* None at all. */
    CHECK_EQ(lk_users_begin(&us, room, ROOM), GE_OK);
    CHECK_EQ(lk_users_write(&us, "users"), GE_OK);
    CHECK_EQ(lk_users_read(&in, "users"), GE_OK);
    CHECK_EQ(in.n, 0);
}

/* What the file cannot hold is not taken and not written. */
static void test_not_written(void)
{
    LkUser u;
    u16 n;

    some_users();
    CHECK_EQ(lk_users_write(&us, "users"), GE_OK);
    n = slurp("users");
    quick_user(&u, "x", "a:b", 0);
    CHECK_EQ(lk_users_put(&us, &u), GE_FORMAT);
    quick_user(&u, "x", "a\nb", 0);
    CHECK_EQ(lk_users_put(&us, &u), GE_FORMAT);
    quick_user(&u, "x y", "", 0);
    CHECK_EQ(lk_users_put(&us, &u), GE_FORMAT);
    quick_user(&u, "x", "", 4);
    CHECK_EQ(lk_users_put(&us, &u), GE_FORMAT);
    quick_user(&u, "x", "", 0);
    memset(u.full, 'x', sizeof u.full);
    CHECK_EQ(lk_users_put(&us, &u), GE_FORMAT);
    us.u[2].form.n = 0;
    CHECK_EQ(lk_users_write(&us, "users"), GE_FORMAT);
    us.u[2].form.n = 16;
    us.u[2].name[0] = 'a';
    CHECK_EQ(lk_users_write(&us, "users"), GE_FORMAT);
    us.u[2].name[0] = 'p';
    CHECK(lk_users_write(&us, "nodir/users") < 0);
    CHECK_EQ(slurp("users"), n);
    CHECK_EQ(lk_users_read(&in, "users"), GE_OK);
    CHECK(as_written());
}

/* Puts a file with a right last line together and reads it. */
static int read_lines(const char *lines, int count)
{
    u16 n = (u16)strlen(lines);

    memcpy(file, lines, n);
    n = (u16)(n + gus_fmt((char *)file + n, 40, "%%end %d %08lx\n", count,
                          (unsigned long)gus_crc32(0, file, n)));
    spit("bad", file, n);
    return lk_users_read(&in, "bad");
}

#define HEAD "%gus users 1\nsecret 000102030405060708090a0b0c0d0e0f\n"
#define K16 "00112233445566778899aabbccddeeff"
#define REST ":0011223344556677:16:" K16 ":" K16 ":"

static void test_damaged(void)
{
    static u8 good[1000];
    u16 n, i, step = 23;

#ifdef GUS_HOST
    step = 1;
#endif
    /* The file that gets damaged has other users than those in memory. */
    some_users();
    us.u[0].form.n = 17;
    us.u[1].full[0] = 'B';
    CHECK_EQ(lk_users_write(&us, "users"), GE_OK);
    n = slurp("users");
    CHECK(n > 300 && n < sizeof good);
    memcpy(good, file, n);
    us.u[0].form.n = 16;
    us.u[1].full[0] = '\0';
    CHECK_EQ(lk_users_write(&us, "users"), GE_OK);
    CHECK_EQ(lk_users_read(&in, "users"), GE_OK);
    /* Cut off anywhere, and any byte another one: what was read before stays. */
    for (i = 0; i < n; i = (u16)(i + step)) {
        spit("bad", good, i);
        CHECK_EQ(lk_users_read(&in, "bad"), GE_FORMAT);
        CHECK(in.line > 0);
    }
    spit("bad", good, (u16)(n - 1));
    CHECK_EQ(lk_users_read(&in, "bad"), GE_FORMAT);
    CHECK(as_written());
    for (i = 0; i < n; i = (u16)(i + step)) {
        good[i] ^= 1;
        spit("bad", good, n);
        good[i] ^= 1;
        CHECK_EQ(lk_users_read(&in, "bad"), i == 11 ? GE_VERSION : GE_FORMAT);
    }
    CHECK(as_written());
    /* Something behind the end. */
    good[n] = '\n';
    spit("bad", good, (u16)(n + 1));
    CHECK_EQ(lk_users_read(&in, "bad"), GE_FORMAT);
    CHECK_EQ(lk_users_read(&in, "nofile"), GE_NOTFOUND);
    CHECK(as_written());

    /* Made by somebody who knows how the last line is worked out. */
    CHECK_EQ(read_lines(HEAD "ann:Ann" REST "-\nbob:" REST "am\n", 2), GE_OK);
    CHECK_EQ(in.n, 2);
    CHECK_EQ(in.u[1].flags, LK_AUTH_ADMIN | LK_AUTH_CHANGE);
    CHECK_EQ(read_lines(HEAD "ann:Ann" REST "-\nbob:" REST "am\n", 3), GE_FORMAT);
    CHECK_EQ(in.line, 5);
    CHECK_EQ(read_lines(HEAD "ann:Ann" REST "-\nann:" REST "-\n", 2), GE_FORMAT);
    CHECK_EQ(in.line, 4);
    CHECK_EQ(read_lines(HEAD "bob:Ann" REST "-\nann:" REST "-\n", 2), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann:Ann" REST "\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann:Ann" REST "x\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann:Ann" REST "-:\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann" REST "-\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "a n:" REST "-\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann::0011223344556677:0:" K16 ":" K16 ":-\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann::0011223344556677:1025:" K16 ":" K16 ":-\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann::0011223344556677:1x:" K16 ":" K16 ":-\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann::00112233445566:16:" K16 ":" K16 ":-\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann::0011223344556677:16:" K16 "00:" K16 ":-\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD "ann::0011223344556677:16:" K16 ":0g" K16 ":-\n", 1), GE_FORMAT);
    CHECK_EQ(read_lines(HEAD, 0), GE_OK);
    CHECK_EQ(read_lines("%gus users 1\nsecret 00\n", 0), GE_FORMAT);
    CHECK_EQ(in.line, 2);
    CHECK_EQ(read_lines("%gus users 2\nwhatever\n", 0), GE_VERSION);
    CHECK_EQ(read_lines("%gus shared 1\n", 0), GE_FORMAT);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    hellos();
    GT_RUN(test_vectors);
    GT_RUN(test_rfc);
    GT_RUN(test_helpers);
    GT_RUN(test_model);
    GT_RUN(test_login);
    GT_RUN(test_refused);
    GT_RUN(test_fields);
    GT_RUN(test_hellos);
    GT_RUN(test_password);
    GT_RUN(test_account);
    GT_RUN(test_users);
    GT_RUN(test_not_written);
    GT_RUN(test_damaged);
    return GT_END();
}
