/* ovlg2.c -- a section of the test of gates: see ovlgate.h. */
#include "ovlgate.h"

#define ALL h_all
#include "ovlgall.h"

int h_down(int n, int sum)
{
    int here = n * 5, below = n == 0 ? sum : g_down(n - 1, sum + n);

    return here == n * 5 ? below : -1;
}

Pair h_pair(Pair a, Pair b)
{
    Pair p;

    p.a = a.a + b.a;
    p.b = a.b - b.b;
    return p;
}

unsigned h_flags(unsigned a, unsigned b, unsigned c, unsigned d)
{
    return (a << 12) + (b << 8) + (c << 4) + d;
}

FILL(fill_g2)
