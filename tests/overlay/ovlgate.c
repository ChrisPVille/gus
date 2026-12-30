/* ovlgate.c -- do calls between sections arrive that go through gates? See
 * ovlgate.h and docs/phase0/dosfit.md. The resident part. */
#include "ovlgate.h"
#include <stdio.h>

int main(void)
{
    int i, failed = 0;

    for (i = 0; i < 40; i++)
        failed += h_all(i) + k_all(i);
    printf("%s gates (%d failed)\n", failed ? "FAIL" : "PASS", failed);
    return failed != 0;
}
