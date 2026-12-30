/* ovlg1.c -- a section of the test of gates: see ovlgate.h. */
#include "ovlgate.h"
#include <stdarg.h>

static int calls;

long g_many(int a, char b, long c, int d, const int *e, int f, long g, int h)
{
    return a + b * 2L + c * 3 + d * 4L + *e * 5L + f * 6L + g * 7 + h * 8L;
}

Big g_big(int n, long sum)
{
    Big b;
    int i;

    for (i = 0; i < 7; i++)
        b.n[i] = n + i;
    b.sum = sum;
    return b;
}

Small g_small(int n)
{
    Small s;

    s.a = (char)(n & 15);
    s.b = 'b';
    s.c = n * 3;
    return s;
}

long g_long(long a, int b)
{
    return a * 1000 + b;
}

const int *g_pointer(const int *p, int n)
{
    return p + n;
}

int g_varargs(int n, ...)
{
    va_list ap;
    int sum = 0;

    va_start(ap, n);
    while (n-- > 0)
        sum += va_arg(ap, int);
    sum += (int)(va_arg(ap, long) - 100000L);
    va_end(ap);
    return sum;
}

static int one(int x)
{
    return x + 1;
}

static int two(int x)
{
    return h_down(x, 2) - 2;
}

Fn g_function(int which)
{
    return which ? two : one;
}

int g_call(Fn f, int x)
{
    return f(x);
}

int g_down(int n, int sum)
{
    int here = n * 7, below = n == 0 ? sum : h_down(n - 1, sum + n);

    return here == n * 7 ? below : -1;
}

void g_nothing(void)
{
    calls++;
}

int g_calls(void)
{
    return calls;
}

FILL(fill_g1)
