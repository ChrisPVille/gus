/* ovld.c -- a section of the overlay test: see ovltest.h. */
#include "ovltest.h"

int call_d(Fn f, int x)
{
    int i, sum = 0;

    for (i = 0; i < 5; i++)
        sum += f(x);
    return sum;
}

int deep_d(Fn f, int x, int n)
{
    return n == 0 ? f(x) : deep_d(f, x, n - 1) + 1;
}

FILL(fill_d)
