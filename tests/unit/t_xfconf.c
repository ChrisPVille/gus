/* t_xfconf.c -- the conformance suite (docs/phase3/transform.md, 7): plays all
 * recorded sessions of several people in one document, tests/data/xf/NAME.gxs, which
 * tools/xfsess.py has made into the tables of xfsess.h. Everybody ends with the
 * recorded document, and each step has the recorded result, on all three targets.
 * After a failure: `xfsess.py show` and `xfsess.py play` say what the session does. */
#include "t_xfses.h"
#include "xfsess.h"

#ifdef GUS_HOST
#define HEAP 3000000UL
#else
#define HEAP 250000UL
#endif

static void t_sessions(void)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(xs_all); i++)
        if (!ses_play(xs_all[i].name, xs_all[i].bytes, xs_all[i].len))
            printf("  in %s: %s\n", xs_all[i].name, xs_all[i].what);
    CHECK(i > 0);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(HEAP, HEAP / 2, 0), GE_OK);
    GT_RUN(t_sessions);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
