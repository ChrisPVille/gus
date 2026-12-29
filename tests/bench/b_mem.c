/* b_mem.c -- cost of the memory layer: locking, allocating and resizing with
 * many blocks live. Prints microseconds per round and cycles at 8 MHz; the
 * cost of the loop itself is taken off.
 *
 *     make build/cmmc/bench/b_mem, then run it with tools/rig/simrun.py
 */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include <stdio.h>

#ifdef GUS_DOS
#define POOL 300000UL
#define LIVE 120
#else
#define POOL 900000UL
#define LIVE 300
#endif

static MemH live[LIVE];
static MemH one;

static void nothing(MemH h)
{
    (void)h;
}

/* Called through volatile pointers, so that the compiler keeps the calls. */
static void (*volatile call)(MemH) = nothing;

static void loop_only(u16 i)
{
    (void)i;
}

/* The least two calls with a handle can cost. */
static void two_calls(u16 i)
{
    void (*f)(MemH) = call;

    (void)i;
    f(one);
    f(one);
}

static void lock_pair(u16 i)
{
    (void)i;
    (void)mem_lock(one);
    mem_unlock(one);
}

static void lock_ten(u16 i)
{
    int k;

    (void)i;
    for (k = 0; k < 10; k++) {
        (void)mem_lock(one);
        mem_unlock(one);
    }
}

static void alloc_free(u16 i)
{
    (void)i;
    mem_free(mem_alloc(2048));
}

/* A block from the middle goes and comes back: holes all over. */
static void churn(u16 i)
{
    u16 k = (u16)(i % LIVE);

    mem_free(live[k]);
    live[k] = mem_alloc((u16)(1900 + (i & 127)));
}

static void size_only(u16 i)
{
    (void)i;
    (void)mem_size(one);
}

/* Grows and shrinks in place, as a gap buffer or an index does. */
static void resize(u16 i)
{
    (void)mem_resize(one, (u16)(i & 1 ? 1000 : 1200));
}

static u32 run_ms(void (*fn)(u16), u16 rounds)
{
    u32 t0 = os_ticks();
    u16 i;

    for (i = 0; i < rounds; i++)
        fn(i);
    return os_ticks() - t0;
}

static void report(const char *what, void (*fn)(u16), u16 rounds)
{
    u32 ms = run_ms(fn, rounds), base = run_ms(loop_only, rounds);
    u32 ns;

    ms = ms > base ? ms - base : 0;
    ns = ms * 1000UL / (rounds / 1000U);
    printf("  %-34s %6lu.%lu us %7lu cycles\n", what,
           (unsigned long)(ns / 1000), (unsigned long)(ns % 1000 / 100),
           (unsigned long)(ns / 125));
}

int main(int argc, char **argv)
{
    int i, ok;

    os_init(argc, argv);
    if (mem_init(POOL, POOL / 2, 0) != GE_OK) {
        printf("no memory\n");
        return 1;
    }
    one = mem_alloc(1000);
    for (i = 0; i < LIVE; i++)
        live[i] = mem_alloc(2000);
    ok = one != 0 && live[LIVE - 1] != 0;
    if (ok) {
        printf("%d blocks of 2000 bytes live\n", LIVE);
        report("two empty calls", two_calls, 20000);
        report("lock + unlock", lock_pair, 20000);
        report("ten times lock + unlock", lock_ten, 5000);
        report("mem_size", size_only, 20000);
        report("alloc + free of 2 KB", alloc_free, 5000);
        report("free + alloc of a block in use", churn, 5000);
        report("resize in place", resize, 5000);
    }
    ok = ok && mem_check() == GE_OK;
    printf("%s\n", ok ? "done" : "FAILED");
    mem_shutdown();
    return ok ? 0 : 1;
}
