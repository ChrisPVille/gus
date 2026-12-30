/* ovlg3.c -- a section of the test of gates: see ovlgate.h. */
#include "ovlgate.h"

int others(int i);

#define ALL calls_g1
#include "ovlgall.h"

int k_all(int i)
{
    return calls_g1(i) + others(i);
}

/* What is in ovlg2.c. */
int others(int i)
{
    Pair a, b, c;

    a.a = i;
    a.b = 9;
    b.a = 100;
    b.b = i;
    c = h_pair(a, h_pair(b, a));
    return (c.a != i + 100 + i) + (c.b != 9 - (i - 9)) + (h_flags(1, 2, 3, 4) != 0x1234) +
           (h_down(9, i) != 45 + i);
}

FILL(fill_g3)
