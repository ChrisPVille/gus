/* gussort.c -- in-place Shell sort. See guscore.h. */
#include "guscore.h"
#include <string.h>

static void swap_elem(u8 *a, u8 *b, u16 size)
{
    u8 t[32];
    u16 k;

    while (size > 0) {
        k = size < sizeof t ? size : (u16)sizeof t;
        memcpy(t, a, k);
        memcpy(a, b, k);
        memcpy(b, t, k);
        a += k;
        b += k;
        size = (u16)(size - k);
    }
}

void gus_sort(void *base, u16 n, u16 size,
              int (*cmp)(const void *a, const void *b))
{
    u8 *a = (u8 *)base;
    u16 gap = 1, i, end, step, j;

    if (n < 2 || size == 0)
        return;
    while (gap < n / 3)
        gap = (u16)(3 * gap + 1);
    end = (u16)(n * size);          /* <= 32768; all offsets are in bytes */
    for (; gap > 0; gap /= 3) {
        step = (u16)(gap * size);
        for (i = step; i < end; i = (u16)(i + size)) {
            for (j = i; j >= step; j = (u16)(j - step)) {
                if (cmp(a + (j - step), a + j) <= 0)
                    break;
                swap_elem(a + (j - step), a + j, size);
            }
        }
    }
}
