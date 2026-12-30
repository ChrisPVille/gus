/* ovlmany.c -- calls through 3,200 vectors, the far ones too: see ovlmany.h
 * and docs/phase0/dosfit.md. The resident part. */
#include "ovlmany.h"
#include <stdio.h>

typedef int (*Fn)(int);
#define DECLARE(n) int f##n(int x);
#define NAME(n) f##n,
SECTION(1, DECLARE)
SECTION(2, DECLARE)
SECTION(3, DECLARE)
SECTION(4, DECLARE)
static const Fn part1[] = { SECTION(1, NAME) 0 };
static const Fn part2[] = { SECTION(2, NAME) 0 };
static const Fn part3[] = { SECTION(3, NAME) 0 };
static const Fn part4[] = { SECTION(4, NAME) 0 };
static const Fn *const parts[] = { part1, part2, part3, part4 };

int main(void)
{
    int i, k, failed = 0;

    for (k = 0; k < 4; k++)
        for (i = 0; i < 800; i++)
            failed += parts[k][i](k) != (k + 1) * 1000 + i + k;
    /* The first and the last, each time with a load of its section. */
    for (i = 0; i < 20; i++)
        failed += f4799(i) != 4799 + i || f1000(i) != 1000 + i || f3799(i) != 3799 + i ||
                  f2000(i) != 2000 + i;
    printf("%s many vectors (%d failed)\n", failed ? "FAIL" : "PASS", failed);
    return failed != 0;
}
