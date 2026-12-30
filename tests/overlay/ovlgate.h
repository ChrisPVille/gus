/* ovlgate.h -- functions that sections call through gates (tools/mk/ovl.py, STUB):
 * each way of passing arguments and results. */
#ifndef OVLGATE_H
#define OVLGATE_H
#include "ovltest.h"

typedef struct Big {
    int n[7];
    long sum;
} Big;
typedef struct Small {
    char a, b;
    int c;
} Small;
typedef struct Pair {
    int a, b;
} Pair;

/* ovlg1.c */
long g_many(int a, char b, long c, int d, const int *e, int f, long g, int h);
Big g_big(int n, long sum);
Small g_small(int n);
long g_long(long a, int b);
const int *g_pointer(const int *p, int n);
int g_varargs(int n, ...);              /* the sum of n ints and a long */
Fn g_function(int which);               /* pointers to functions of this file */
int g_call(Fn f, int x);
int g_down(int n, int sum);             /* sum + n + ... + 1; every other call is of h_down */
void g_nothing(void);
int g_calls(void);                      /* how often g_nothing was called */

/* ovlg2.c */
int h_down(int n, int sum);
Pair h_pair(Pair a, Pair b);
unsigned h_flags(unsigned a, unsigned b, unsigned c, unsigned d);
int h_all(int i);                       /* calls each function of ovlg1.c; how many are wrong */

/* ovlg3.c */
int k_all(int i);                       /* the same */

#endif
