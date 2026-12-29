/* t_mem.c -- gusmem: allocation, moving, compaction, exhaustion, accounting.
 * Uses about 150 KB so that it runs in DOS memory. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gtest.h"

#define POOL (150UL * 1024)
#define OK() CHECK_EQ(mem_check(), GE_OK)

static u32 seed = 12345;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16) % n);
}

static void fill(MemH h, u8 v)
{
    memset(mem_lock(h), v, mem_size(h));
    mem_unlock(h);
}

/* 1 if the first n bytes of the block all have the value v. */
static int holds(MemH h, u16 n, u8 v)
{
    const u8 *p = (const u8 *)mem_lock(h);
    int ok = p[0] == v && (n < 2 || memcmp(p, p + 1, n - 1) == 0);

    mem_unlock(h);
    return ok;
}

/* The same at both ends only: quick enough for every step of a long run. */
static int ends_hold(MemH h, u16 n, u8 v)
{
    const u8 *p = (const u8 *)mem_lock(h);
    int ok = p[0] == v && p[n / 2] == v && p[n - 1] == v;

    mem_unlock(h);
    return ok;
}

static void test_init(void)
{
    u32 avail;

    CHECK_EQ(mem_check(), GE_OK);           /* before init: empty, valid */
    CHECK_EQ(mem_alloc(10), 0);
    CHECK(mem_palloc(10) == NULL);
    CHECK_EQ(mem_init(0, 0, 0), GE_RANGE);
    CHECK_EQ(mem_init(POOL, POOL, 0), GE_OK);
    CHECK(mem_total() >= POOL);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_peak(), 0);
    CHECK_EQ(mem_locks(), 0);
    avail = mem_avail();
    CHECK(avail > POOL - 20000 && avail < mem_total());
    CHECK_EQ(mem_largest(), MEM_BLOCK_MAX);
    CHECK_EQ(mem_init(POOL, POOL, 0), GE_BUSY);
    OK();
    mem_shutdown();
    CHECK_EQ(mem_total(), 0);
    mem_shutdown();
    CHECK_EQ(mem_init(100, 100, 256), GE_NOMEM);    /* no room for tables */
    CHECK_EQ(mem_total(), 0);
    CHECK_EQ(mem_init(8192, 8192, 100), GE_OK);     /* one small segment */
    CHECK(mem_avail() > 5000);             /* less the tables */
    OK();
    mem_shutdown();
    CHECK_EQ(mem_init(POOL, POOL, 0xFFFF), GE_OK);  /* as many as there are */
    CHECK(mem_alloc(1) != 0);
    OK();
    mem_shutdown();
    CHECK_EQ(mem_init(POOL, POOL, 0), GE_OK);
    CHECK_EQ(mem_avail(), avail);
    mem_shutdown();
}

static void test_basic(void)
{
    MemH a, b, c;
    u32 avail, used;
    u8 *p;
    u16 i;
    int zero = 1;

    CHECK_EQ(mem_init(POOL, POOL, 256), GE_OK);
    avail = mem_avail();
    a = mem_alloc(1);
    b = mem_alloc(1001);
    c = mem_calloc(MEM_BLOCK_MAX);
    CHECK(a && b && c && a != b && b != c);
    CHECK_EQ(mem_size(a), 1);
    CHECK_EQ(mem_size(b), 1001);
    CHECK_EQ(mem_size(c), MEM_BLOCK_MAX);
    OK();
    used = mem_used();
    CHECK(used >= 1002 + MEM_BLOCK_MAX && used < 1002 + MEM_BLOCK_MAX + 48);
    CHECK_EQ(used + mem_avail(), avail);
    CHECK_EQ(mem_peak(), used);

    p = (u8 *)mem_lock(c);
    CHECK_EQ(mem_locks(), 1);
    for (i = 0; i < MEM_BLOCK_MAX; i++)
        if (p[i])
            zero = 0;
    CHECK(zero);
    mem_unlock(c);
    CHECK_EQ(mem_locks(), 0);

    mem_free(c);
    mem_free(0);
    CHECK(mem_peak() == used && mem_used() < used);
    mem_peak_reset();
    CHECK_EQ(mem_peak(), mem_used());
    mem_free(a);
    mem_free(b);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_avail(), avail);
    CHECK_EQ(mem_alloc(0), 0);
    CHECK_EQ(mem_alloc((u16)(MEM_BLOCK_MAX + 1)), 0);
    CHECK_EQ(mem_alloc(0xFFFF), 0);
    CHECK(mem_palloc(0) == NULL && mem_palloc(0xFFFF) == NULL);
    OK();

    /* As many locks as are allowed, with stable addresses. */
    {
        MemH h[MEM_MAX_LOCKS];
        u8 *q[MEM_MAX_LOCKS];

        for (i = 0; i < MEM_MAX_LOCKS; i++) {
            h[i] = mem_alloc(100);
            q[i] = (u8 *)mem_lock(h[i]);
            memset(q[i], i + 1, 100);
        }
        CHECK_EQ(mem_locks(), MEM_MAX_LOCKS);
        mem_compact();
        OK();
        for (i = 0; i < MEM_MAX_LOCKS; i++) {
            CHECK(q[i][0] == i + 1 && q[i][99] == i + 1);
            mem_unlock(h[i]);
            mem_free(h[i]);
        }
    }
    CHECK_EQ(mem_locks(), 0);
    OK();
    mem_shutdown();
}

static void test_resize(void)
{
    MemH a, b, c;
    u16 n;

    /* A single segment, so that growing has to work inside it. */
    CHECK_EQ(mem_init(16384, 16384, 256), GE_OK);
    a = mem_alloc(1000);
    b = mem_alloc(4000);
    c = mem_alloc(500);
    fill(a, 1);
    fill(b, 2);
    fill(c, 3);
    CHECK_EQ(mem_resize(c, 700), GE_OK);        /* into the space behind */
    CHECK_EQ(mem_size(c), 700);
    CHECK(holds(c, 500, 3));
    OK();
    CHECK_EQ(mem_resize(b, 3001), GE_OK);
    CHECK_EQ(mem_size(b), 3001);
    CHECK(holds(b, 3001, 2));
    CHECK_EQ(mem_resize(a, 2000), GE_OK);       /* has to move */
    CHECK(holds(a, 1000, 1));
    OK();
    fill(a, 1);
    CHECK_EQ(mem_resize(a, 0), GE_RANGE);
    CHECK_EQ(mem_resize(a, (u16)(MEM_BLOCK_MAX + 1)), GE_RANGE);
    CHECK_EQ(mem_resize(a, MEM_BLOCK_MAX), GE_NOMEM);
    CHECK_EQ(mem_size(a), 2000);
    CHECK(holds(a, 2000, 1));
    OK();

    /* No second copy fits, but the free space is enough for the growth. */
    n = (u16)(mem_size(b) + mem_avail() - 8);
    CHECK(n > mem_largest());
    CHECK_EQ(mem_resize(b, n), GE_OK);
    CHECK_EQ(mem_size(b), n);
    CHECK(holds(b, 3001, 2));
    CHECK(holds(a, 2000, 1));
    CHECK(holds(c, 500, 3));
    OK();
    mem_free(a);
    mem_free(b);
    mem_free(c);
    CHECK_EQ(mem_used(), 0);
    OK();
    mem_shutdown();
}

static void test_compact(void)
{
    static MemH h[200];
    MemH big;
    void *pin;
    u32 avail;
    u16 n = 0, i, want;
    int ok = 1;

    CHECK_EQ(mem_init(POOL, POOL, 0), GE_OK);
    pin = mem_palloc(64);
    CHECK(pin != NULL);
    memset(pin, 0x77, 64);
    while (n < 200 && (h[n] = mem_alloc(1000)) != 0) {
        fill(h[n], (u8)n);
        n++;
    }
    CHECK(n > 120 && n < 200);
    OK();
    for (i = 0; i < n; i += 2) {
        mem_free(h[i]);
        h[i] = 0;
    }
    OK();
    avail = mem_avail();
    want = mem_largest();
    CHECK(want > 14000);                /* no hole is above 2100 bytes */
    big = mem_alloc(want);
    CHECK(big != 0);
    OK();
    CHECK(mem_avail() < avail);
    for (i = 1; i < n; i += 2)
        if (mem_size(h[i]) != 1000 || !holds(h[i], 1000, (u8)i))
            ok = 0;
    CHECK(ok);
    mem_free(big);
    mem_compact();
    OK();
    CHECK_EQ(mem_avail(), avail);
    CHECK_EQ(mem_largest(), want);
    CHECK_EQ(mem_alloc((u16)(want + 32)), 0);
    /* A locked block stays where it is while the others move. */
    {
        u8 *p = (u8 *)mem_lock(h[n / 2 | 1]);

        for (i = 1; i < n; i += 4) {
            if (i == (n / 2 | 1))
                continue;
            mem_free(h[i]);
            h[i] = 0;
        }
        mem_compact();
        OK();
        CHECK(p[0] == (u8)(n / 2 | 1) && p[999] == p[0]);
        mem_unlock(h[n / 2 | 1]);
        CHECK(mem_lock(h[n / 2 | 1]) == (void *)p);
        mem_unlock(h[n / 2 | 1]);
    }
    ok = 1;
    for (i = 0; i < n; i++) {
        if (h[i] != 0 && !holds(h[i], 1000, (u8)i))
            ok = 0;
        mem_free(h[i]);
    }
    for (i = 0; i < 64; i++)
        if (((u8 *)pin)[i] != 0x77)
            ok = 0;
    CHECK(ok);
    mem_pfree(pin);
    CHECK_EQ(mem_used(), 0);
    OK();
    mem_shutdown();
}

static void test_exhaust(void)
{
    static MemH h[256];
    u16 n;

    CHECK_EQ(mem_init(POOL, POOL, 256), GE_OK);
    for (n = 0; n < 256 && (h[n] = mem_alloc(30000)) != 0; n++)
        ;
    CHECK(n == 4 || n == 5);
    CHECK(mem_palloc(30000) == NULL);
    CHECK(mem_largest() < 30000);
    CHECK(mem_alloc(mem_largest()) != 0);
    OK();
    mem_shutdown();                         /* with blocks still in use */

    /* Handles run out before memory does. */
    CHECK_EQ(mem_init(POOL, POOL, 1), GE_OK);
    for (n = 0; n < 256 && (h[n] = mem_alloc(4)) != 0; n++)
        ;
    CHECK_EQ(n, 255);
    CHECK(mem_avail() > 100000UL);
    OK();
    mem_free(h[17]);
    CHECK(mem_alloc(4) != 0);
    CHECK_EQ(mem_alloc(4), 0);
    CHECK(mem_palloc(4) != NULL);
    OK();
    mem_shutdown();
}

static void test_palloc(void)
{
    static u8 *p[64];
    static MemH h[64];
    u16 i, k;
    int ok = 1;

    CHECK_EQ(mem_init(POOL, POOL, 0), GE_OK);
    for (i = 0; i < 64; i++) {
        p[i] = (u8 *)mem_pcalloc((u16)(20 + i));
        h[i] = mem_alloc((u16)(500 + i));
        CHECK(p[i] != NULL && h[i] != 0);
        for (k = 0; k < 20 + i; k++)
            if (p[i][k])
                ok = 0;
        memset(p[i], i, 20 + i);
        fill(h[i], (u8)(i + 100));
    }
    CHECK(ok);
    OK();
    for (i = 0; i < 64; i += 3) {
        mem_free(h[i]);
        h[i] = 0;
        mem_pfree(p[i]);
        p[i] = NULL;
    }
    mem_pfree(NULL);
    mem_compact();
    OK();
    /* The two kinds are kept apart: a full-size block still fits. */
    CHECK_EQ(mem_largest(), MEM_BLOCK_MAX);
    for (i = 0; i < 64; i++) {
        if (p[i] == NULL)
            continue;
        for (k = 0; k < 20 + i; k++)
            if (p[i][k] != i)
                ok = 0;
        if (!holds(h[i], (u16)(500 + i), (u8)(i + 100)))
            ok = 0;
        mem_free(h[i]);
        mem_pfree(p[i]);
    }
    CHECK(ok);
    CHECK_EQ(mem_used(), 0);
    OK();
    mem_shutdown();
}

#define SLOTS 150
#ifdef GUS_HOST
#define STEPS 20000
#else
#define STEPS 2000              /* the whole program: 20 s on the 68010 */
#endif

static void test_random(void)
{
    static MemH h[SLOTS];
    static u8 *pin[16];
    static u16 pin_n[16];
    u16 step, i, k, n, old, fails = 0;
    int ok = 1;
    u32 used0;

    memset(h, 0, sizeof h);
    memset(pin, 0, sizeof pin);
    CHECK_EQ(mem_init(POOL, POOL, 256), GE_OK);
    for (step = 0; step < STEPS && ok; step++) {
        i = rnd(SLOTS);
        n = (u16)(1 + rnd(rnd(8) == 0 ? 12000 : 1500));
        if (h[i] == 0) {
            h[i] = mem_alloc(n);
            if (h[i] != 0)
                fill(h[i], (u8)i);
            else
                fails++;
        } else if (rnd(3) == 0) {
            ok = ends_hold(h[i], mem_size(h[i]), (u8)i);
            mem_free(h[i]);
            h[i] = 0;
        } else {
            old = mem_size(h[i]);
            used0 = mem_used();
            if (mem_resize(h[i], n) == GE_OK) {
                ok = mem_size(h[i]) == n &&
                    ends_hold(h[i], GUS_MIN(old, n), (u8)i);
                fill(h[i], (u8)i);
            } else {
                fails++;
                ok = mem_size(h[i]) == old && mem_used() == used0 &&
                    ends_hold(h[i], old, (u8)i);
            }
        }
        if (step % 8 == 0) {
            k = rnd(16);
            if (pin[k] != NULL) {
                if (pin[k][0] != k || pin[k][pin_n[k] - 1] != k)
                    ok = 0;
                mem_pfree(pin[k]);
                pin[k] = NULL;
            } else {
                pin_n[k] = (u16)(1 + rnd(200));
                pin[k] = (u8 *)mem_palloc(pin_n[k]);
                if (pin[k] != NULL)
                    memset(pin[k], k, pin_n[k]);
            }
        }
        if (step % 32 == 0 && mem_check() != GE_OK)
            ok = 0;
        if (step % 500 == 499) {
            mem_compact();
            for (k = 0; k < SLOTS; k++)
                if (h[k] != 0 && !holds(h[k], mem_size(h[k]), (u8)k))
                    ok = 0;
        }
    }
    CHECK(ok);
    CHECK_EQ(step, STEPS);
    CHECK(fails > 0);                   /* the load does fill the memory */
    OK();
    for (i = 0; i < SLOTS; i++) {
        if (h[i] != 0 && !holds(h[i], mem_size(h[i]), (u8)i))
            ok = 0;
        mem_free(h[i]);
    }
    for (i = 0; i < 16; i++)
        mem_pfree(pin[i]);
    CHECK(ok);
    CHECK_EQ(mem_used(), 0);
    CHECK(mem_peak() > 100000UL);
    OK();
    mem_shutdown();
}

#ifdef GUS_HOST
/* Misuse ends the program with status 99; run this program again to see. */
static int misuse(const char *how)
{
    MemH h[MEM_MAX_LOCKS + 1];
    int i;

    mem_init(POOL, 0, 0);
    for (i = 0; i <= MEM_MAX_LOCKS; i++)
        h[i] = mem_alloc(10);
    if (strcmp(how, "double") == 0) {
        mem_lock(h[0]);
        mem_lock(h[0]);
    } else if (strcmp(how, "many") == 0) {
        for (i = 0; i <= MEM_MAX_LOCKS; i++)
            mem_lock(h[i]);
    } else if (strcmp(how, "free2") == 0) {
        mem_free(h[0]);
        mem_free(h[0]);
    } else if (strcmp(how, "unlock") == 0) {
        mem_unlock(h[0]);
    }
    mem_shutdown();
    return 0;
}

static const char *self;

static void test_misuse(void)
{
    static const char *const how[] = { "double", "many", "free2", "unlock" };
    char cmd[GUS_PATH_MAX + 40];
    int i;

    for (i = 0; i < (int)GUS_COUNT(how); i++) {
        gus_fmt(cmd, sizeof cmd, "%s %s 2>/dev/null", self, how[i]);
        CHECK_EQ(os_run(cmd, NULL, NULL), 99);
    }
    gus_fmt(cmd, sizeof cmd, "%s none", self);
    CHECK_EQ(os_run(cmd, NULL, NULL), 0);
}
#endif

/* Reserved segments come into use when room is needed, and mem_warm()
 * walks all of them without disturbing what they hold. */
static void test_lazy(void)
{
    MemH h[6];
    u8 *p;
    u32 total, avail;
    u16 i, j, steps = 0;

    CHECK_EQ(mem_init(200000UL, 100000UL, 256), GE_OK);
    total = mem_total();
    avail = mem_avail();
    CHECK(total >= 100000UL && avail > total - 12000UL);
    CHECK_EQ(mem_check(), GE_OK);
    for (i = 0; i < 6; i++) {
        h[i] = mem_alloc(20000);
        CHECK(h[i] != 0);
        if (h[i] == 0)
            continue;
        p = (u8 *)mem_lock(h[i]);
        memset(p, (int)(i + 1), 20000);
        mem_unlock(h[i]);
        CHECK(mem_warm() == 1 || i > 0);
        steps++;
    }
    CHECK_EQ(mem_check(), GE_OK);
    while (mem_warm() && steps < 1000)
        steps++;
    CHECK(steps >= total / 4096 && steps < 1000);
    CHECK_EQ(mem_warm(), 0);
    for (i = 0; i < 6; i++) {
        if (h[i] == 0)
            continue;
        p = (u8 *)mem_lock(h[i]);
        for (j = 0; j < 20000 && p[j] == i + 1; j++)
            ;
        CHECK_EQ(j, 20000);
        mem_unlock(h[i]);
        mem_free(h[i]);
    }
    CHECK_EQ(mem_avail(), avail);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    CHECK_EQ(mem_warm(), 0);
}

int main(int argc, char **argv)
{
    CHECK_EQ(os_init(argc, argv), GE_OK);
#ifdef GUS_HOST
    if (argc > 1)
        return misuse(argv[1]);
    self = argv[0];
    GT_RUN(test_misuse);
#endif
    GT_RUN(test_init);
    GT_RUN(test_basic);
    GT_RUN(test_resize);
    GT_RUN(test_compact);
    GT_RUN(test_exhaust);
    GT_RUN(test_palloc);
    GT_RUN(test_random);
    GT_RUN(test_lazy);
    return GT_END();
}
