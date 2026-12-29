/* ovlmain.c -- do pointers to functions survive that the overlay manager
 * throws out and moves the sections of these functions? See
 * docs/phase0/dosfit.md. The resident part. */
#include "ovltest.h"
#include <stdio.h>

static Fn kept[2];
static int failed;

void keep(Fn f, Fn g)
{
    kept[0] = f;
    kept[1] = g;
}

static int resident(int x)
{
    return x - 1;
}

static void check(const char *what, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: %d, not %d\n", what, got, want);
        failed++;
    }
}

int main(void)
{
    Fn b = pointer_b(), c = pointer_c();
    int i;

    for (i = 0; i < 20; i++) {
        check("table of b", class_b.first(i), i + 1000);
        check("table of c", class_c.first(i), i + 2000);
        check("static table of b", local_b()->second(i), i + 1100);
        check("static table of c", local_c()->second(i), i + 2100);
        check("b called by c", call_c(b, i), 2 * (i + 1200));
        check("c called by b", call_b(c, i), 3 * (i + 2200));
        check("b called by d", call_d(b, i), 5 * (i + 1200));
        check("resident called by d", call_d(resident, i), 5 * (i - 1));
        check("returns to d", deep_d(b, i, 6), i + 1200 + 6);
        set_b();
        check("c between", class_c.second(i), i + 2100);
        check("first of two of b", kept[0](i), i + 1000);
        check("second of two of b", kept[1](i), i + 1200);
        set_c();
        check("b between", hot_b(i), i + 1300);
        check("first of two of c", kept[0](i), i + 2000);
        check("second of two of c", kept[1](i), i + 2200);
    }
    check("name of b", class_b.name[0], 'b');
    check("name of c", local_c()->name[0], 'c');
    printf("%s overlay (%d failed)\n", failed ? "FAIL" : "PASS", failed);
    return failed != 0;
}
