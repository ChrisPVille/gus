/* ovlgall.h -- the function ALL, once in ovlg2.c and once in ovlg3.c. */
int ALL(int i)
{
    static const int table[5] = { 10, 20, 30, 40, 50 };
    const int *p = table + i % 3;
    int a = i + 1, b = i * 2, wrong = 0, before = g_calls();
    Big big = g_big(i, 70000L + i);
    Small small;

    wrong += g_many(a, 'x', 100000L + i, *p, p + 1, b, -5L, p[2]) !=
             a + 'x' * 2L + (100000L + i) * 3 + *p * 4L + p[1] * 5L + b * 6L - 35 + p[2] * 8L;
    wrong += big.n[0] != i || big.n[6] != i + 6 || big.sum != 70000L + i;
    small = g_small(i);
    wrong += small.a != (i & 15) || small.b != 'b' || small.c != i * 3;
    wrong += g_long(g_long(i, 5), *p) != (i * 1000L + 5) * 1000 + *p;
    wrong += *g_pointer(p, 2) != p[2] || g_pointer(p, 1) != p + 1;
    wrong += g_varargs(4, a, b, *p, p[1], 100007L) != a + b + *p + p[1] + 7;
    wrong += g_varargs(0, 100000L) != 0;
    wrong += g_function(0)(i) != i + 1 || g_call(g_function(1), 4) != 10;
    wrong += g_down(20, i) != 210 + i;
    g_nothing();
    g_nothing();
    wrong += g_calls() != before + 2 || a != i + 1 || b != i * 2;
    return wrong;
}
