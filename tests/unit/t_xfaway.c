/* t_xfaway.c -- random sessions of a shared document whose clients end and start again,
 * or are away for long (docs/phase3/transform.md, 3.5 and 8): with the same result on
 * all machines. What is looked at in them by name is in t_docsync.c; with that in one
 * program a merge has too little memory on DOS. */
#include "t_xftype.h"

#ifdef GUS_HOST
#define HEAP 3000000UL
#else
#define HEAP 330000UL
#endif

/* ================= the same on all machines ================= */

static const u32 sums[3] = {
    0xE3FA763FUL, 0x5048DFADUL, 0xE57DF5E2UL
};

static void t_sums(void)
{
    u32 seed, crc;
    int t;

    xf_away = 1;
    for (t = 0; t < 3; t++) {
        for (crc = 0, seed = 1; seed <= 8 && !xf_bad; seed++)
            crc = crc_num(crc, xf_run(types[t], seed, 3, 60));
        if (crc != sums[t])
            printf("%s: %08lx\n", types[t]->name, (unsigned long)crc);
        CHECK_EQ(crc, sums[t]);
        xf_report(types[t]->name);
    }
    xf_away = 0;
}

int main(void)
{
    xf_type_unused();
    CHECK_EQ(mem_init(HEAP, HEAP / 2, 0), GE_OK);
    GT_RUN(t_sums);
    mem_shutdown();
    return GT_END();
}
