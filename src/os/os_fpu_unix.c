/* os_fpu_unix.c -- looks for the CMMC-68's FPU card. A NetBSD process has the
 * chip's registers in a page of its own (cmmc68/fpu_periph.c in the port); on
 * a machine without the card that page gives SIGBUS. */
#include "gus.h"
#include "gusos.h"
#include "gusform.h"

#if defined(__NetBSD__) && defined(__m68k__)
#include <setjmp.h>
#include <signal.h>
#include "fp882reg.h"

/* os_fpu_m68k.S */
int os_fpu_value(int op, FmVal *a, const FmVal *b);
int os_fpu_round(FmNum *r, const FmNum *a, u32 k);
void os_fpu_addx(FmX *r, const FmX *a, const FmX *b);
void os_fpu_subx(FmX *r, const FmX *a, const FmX *b);
void os_fpu_mulx(FmX *r, const FmX *a, const FmX *b);
void os_fpu_divx(FmX *r, const FmX *a, const FmX *b);
void os_fpu_atanx(FmX *r, const FmX *a);
void os_fpu_expx(FmX *r, const FmX *a);
void os_fpu_lnx(FmX *r, const FmX *a);
void os_fpu_asin(FmNum *r, const FmNum *a);
void os_fpu_acos(FmNum *r, const FmNum *a);
void os_fpu_add(FmNum *r, const FmNum *a, const FmNum *b);
void os_fpu_sub(FmNum *r, const FmNum *a, const FmNum *b);
void os_fpu_mul(FmNum *r, const FmNum *a, const FmNum *b);
void os_fpu_div(FmNum *r, const FmNum *a, const FmNum *b);
void os_fpu_power(FmNum *r, const FmNum *a, const FmNum *b);
void os_fpu_sqrt(FmNum *r, const FmNum *a);
void os_fpu_sin(FmNum *r, const FmNum *a);
void os_fpu_cos(FmNum *r, const FmNum *a);
void os_fpu_tan(FmNum *r, const FmNum *a);
void os_fpu_atan(FmNum *r, const FmNum *a);
void os_fpu_exp(FmNum *r, const FmNum *a);
void os_fpu_ln(FmNum *r, const FmNum *a);
void os_fpu_log10(FmNum *r, const FmNum *a);
void os_fpu_sum_set(const FmNum *a);
void os_fpu_sum_add(const FmNum *a);
void os_fpu_sum_get(FmNum *r);

/* In the order of FM_SIN ... */
static const FmUnitFn funcs[FM_FUNCS] = {
    os_fpu_sin, os_fpu_cos, os_fpu_tan, os_fpu_atan, os_fpu_exp, os_fpu_ln,
    os_fpu_log10, os_fpu_asin, os_fpu_acos
};
static const FmWide wide = {
    os_fpu_addx, os_fpu_subx, os_fpu_mulx, os_fpu_divx,
    os_fpu_atanx, os_fpu_expx, os_fpu_lnx
};
static const FmArith unit = {
    os_fpu_add, os_fpu_sub, os_fpu_mul, os_fpu_div, os_fpu_sqrt,
    os_fpu_sum_set, os_fpu_sum_add, os_fpu_sum_get, funcs, os_fpu_power,
    os_fpu_value, os_fpu_round, &wide
};

static sigjmp_buf no_card;

static void bus_error(int sig)
{
    (void)sig;
    siglongjmp(no_card, 1);
}

/* Whether the chip is ready and gets 2 / 3 right, which it does not if it is
 * set to another precision or rounding. */
static int works(void)
{
    static const FmNum two = { 0x40000000UL, 0 };
    static const FmNum three = { 0x40080000UL, 0 };
    volatile const u16 *response =
        (volatile const u16 *)(FP882_BASE + FP882_RESPONSE);
    FmNum r;
    u16 n = 1000;

    while (*response == FP882_RESP_BUSY)
        if (--n == 0)
            return 0;
    os_fpu_div(&r, &two, &three);
    return r.hi == 0x3FE55555UL && r.lo == 0x55555555UL;
}

static int probe(void)
{
    struct sigaction sa, old_bus, old_segv;
    volatile int ok = 0;

    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sa.sa_handler = bus_error;
    sigaction(SIGBUS, &sa, &old_bus);
    sigaction(SIGSEGV, &sa, &old_segv);
    if (sigsetjmp(no_card, 1) == 0)
        ok = works();
    sigaction(SIGSEGV, &old_segv, NULL);
    sigaction(SIGBUS, &old_bus, NULL);
    return ok;
}

int os_fpu_probe(void)
{
    static int known = -1;

    if (known < 0)
        known = probe();
    return known;
}

const FmArith *os_fpu_arith(void)
{
    return os_fpu_probe() ? &unit : NULL;
}

#else /* the build host: the library's own arithmetic, as on DOS */

int os_fpu_probe(void)
{
    return 0;
}

const FmArith *os_fpu_arith(void)
{
    return NULL;
}
#endif
