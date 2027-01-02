/* t_xffuzz.c -- random sessions of several people in one document, for each type
 * of it (docs/phase3/transform.md, 6). Without arguments the sessions of the unit
 * test. On the host also:
 *
 *     t_xffuzz write 8812 3 60         one session: seed, clients, steps
 *     t_xffuzz write 8812 3 60 -v      with everything that happens in it
 *     t_xffuzz fuzz write 100000 5     so many from seed 5 on, of 2 to 5
 *                                      clients and 40 to 400 steps
 *     t_xffuzz fuzz write 30m 5        the same for 30 minutes
 *
 * With "away" in front of the other words, people are also away for long, and their
 * machines and the server stop and start again.
 */
#include "t_xftype.h"
#include <stdlib.h>

#ifdef GUS_HOST
#define HEAP 3000000UL
#else
#define HEAP 330000UL
#endif

/* ================= the runs ================= */

/* The sum over the sessions of the unit test on the targets: the same on all
 * three. */
static const u32 sums[3] = {
    0x573E0A58UL, 0xBEE95930UL, 0xE6B1A39AUL
};

#ifdef GUS_HOST
#define SESSIONS 2000
#else
#define SESSIONS 40
#endif

static void sessions(int t)
{
    u32 seed, crc = 0;

    for (seed = 1; seed <= 40 && !xf_bad; seed++)
        crc = crc_num(crc, xf_run(types[t], seed, 3, 30));
    if (crc != sums[t])
        printf("%s: %08lx\n", types[t]->name, (unsigned long)crc);
    CHECK_EQ(crc, sums[t]);
#if SESSIONS > 40
    for (seed = 1; seed <= SESSIONS && !xf_bad; seed++)
        (void)xf_run(types[t], seed, 3, 60);
    xf_report(types[t]->name);
#endif
}

static void t_text(void) { sessions(0); }
static void t_records(void) { sessions(1); }
static void t_cells(void) { sessions(2); }

static const XfType *type_of(const char *name)
{
    int i;

    for (i = 0; i < 3; i++)
        if (strcmp(types[i]->name, name) == 0)
            return types[i];
    printf("no type %s\n", name);
    exit(2);
}

int main(int argc, char **argv)
{
    long i, n, from;
    u32 end = 0;

    xf_type_unused();
    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(HEAP, HEAP / 2, 0), GE_OK);
    if (argc >= 2 && strcmp(argv[1], "away") == 0) {
        xf_away = 1;
        argc--;
        argv++;
    }
    if (argc >= 5 && strcmp(argv[1], "fuzz") == 0) {
        n = atol(argv[3]);
        from = atol(argv[4]);
        if (argv[3][strlen(argv[3]) - 1] == 'm') {
            end = os_time() + 60 * (u32)n;
            n = 2000000000L;
        }
        printf("%s: from seed %ld on\n", argv[2], from);
        for (i = 0; i < n && gt_fails == 0 && (end == 0 || os_time() < end);
             i++) {
            xf_state = (u32)(from + i) * 7919 + 1;
            (void)xf_next();
            (void)xf_run(type_of(argv[2]), (u32)(from + i), 2 + xf_rnd(4),
                         40 + xf_rnd(361));
            if (i % 10000 == 9999) {
                printf("%ld done\n", i + 1);
                fflush(stdout);
            }
        }
        xf_report(argv[2]);
    } else if (argc >= 5) {
        xf = type_of(argv[1]);
        xf_loud = argc > 5;
        printf("checksum %08lx\n",
               (unsigned long)xf_session((u32)atol(argv[2]), atoi(argv[3]),
                                         atoi(argv[4])));
    } else {
        GT_RUN(t_text);
        GT_RUN(t_records);
        GT_RUN(t_cells);
    }
    mem_shutdown();
    return GT_END();
}
