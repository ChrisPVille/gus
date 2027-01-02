/* b_auth.c -- what a login costs (docs/phase3/server.md, 2.1): one run of the
 * compression function of BLAKE2s, the stretching, the whole login at the client and
 * at the server, and random bytes.
 *
 *     make build/cmmc/bench/b_auth, then run it with tools/rig/simrun.py: cycles
 *     at 8 MHz.
 *     make build/dos/bench/b_auth.exe, then emu2 with EMU2_CPU_SPEED=1000, which is
 *     1,000 instructions a millisecond: instructions, not the cycles of a PC.
 */
#include "gus.h"
#include "gusos.h"
#include "lkauth.h"
#include <stdio.h>
#include <string.h>

#ifdef GUS_DOS
#define PER_MS 1000UL
#define UNIT "instructions"
#else
#define PER_MS 8000UL
#define UNIT "cycles"
#endif
#define LOGINS 20

static LkB2s b2;
static LkLogin cli, srv;
static LkUser ann;
static u8 block[64], secret[LK_SECRET], hc[39], hs[39];
static LkHellos hello;

static void report(const char *what, u32 ms, u16 rounds)
{
    printf("  %-44s %8lu " UNIT "\n", what, (unsigned long)(ms * PER_MS / rounds));
}

static void hashing(void)
{
    u32 t;
    u16 i;

    lk_b2s_begin(&b2, 16, secret, LK_KEY);
    t = os_ticks();
    for (i = 0; i < 400; i++)
        lk_b2s_add(&b2, block, sizeof block);
    report("one block of 64 bytes", os_ticks() - t, 400);
}

/* Each part of a login on its own clock: LOGINS at a time would need as many logins
 * in memory, so the clock is read for each and the sum is right to a few per cent. */
static int logins(void)
{
    u32 t, first = 0, stretch = 0, proof = 0, check = 0, begin = 0, serve = 0;
    u8 p[LK_KEY], a[LK_KEY];
    u16 i;

    for (i = 0; i < LOGINS; i++) {
        t = os_ticks();
        if (lk_cli_begin(&cli, "ann") != GE_OK)
            return 0;
        first += os_ticks() - t;
        t = os_ticks();
        if (lk_srv_begin(&srv, &ann, secret, LK_STRETCH, "ann", 3, cli.keep.nc, LK_NUM) != GE_OK)
            return 0;
        begin += os_ticks() - t;
        t = os_ticks();
        if (lk_cli_asked(&cli, srv.form.salt, LK_NUM, srv.form.n, srv.keep.ns, LK_NUM) != GE_OK ||
            lk_cli_password(&cli, block, 12) != GE_OK || lk_stretch(&cli, LK_STRETCH) != 0)
            return 0;
        stretch += os_ticks() - t;
        t = os_ticks();
        if (lk_cli_proof(&cli, &hello, p) != GE_OK)
            return 0;
        proof += os_ticks() - t;
        t = os_ticks();
        if (lk_srv_proof(&srv, &hello, p, LK_KEY, a) != GE_OK)
            return 0;
        serve += os_ticks() - t;
        t = os_ticks();
        if (lk_cli_check(&cli, &hello, a, LK_KEY, srv.flags) != GE_OK)
            return 0;
        check += os_ticks() - t;
    }
    report("client: its number", first, LOGINS);
    report("client: the stretching, n 16", stretch, LOGINS);
    report("client: the proof", proof, LOGINS);
    report("client: all", first + stretch + proof + check, LOGINS);
    report("server: the challenge", begin, LOGINS);
    report("server: the proof", serve, LOGINS);
    report("server: all", begin + serve, LOGINS);
    return 1;
}

int main(int argc, char **argv)
{
    u32 t;
    u16 i;
    int ok;

    os_init(argc, argv);
    hello.client = hc;
    hello.server = hs;
    hello.nclient = hello.nserver = sizeof hc;
    memcpy(ann.name, "ann", 3);
    ok = lk_new_begin(&cli, "ann", block, 12, LK_STRETCH) == GE_OK &&
         lk_stretch(&cli, LK_STRETCH) == 0 && lk_new_form(&cli, &ann.form) == GE_OK;
    if (ok) {
        hashing();
        ok = logins();
    }
    t = os_ticks();
    for (i = 0; i < 20; i++)
        (void)os_random(block, 28);
    report("os_random, 28 bytes", os_ticks() - t, 20);
    printf("%s\n", ok ? "done" : "FAILED");
    return ok ? 0 : 1;
}
