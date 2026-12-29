/* fmunit.c -- the arithmetic unit in use, if the host has one. A file of its
 * own, so that naming a unit does not link the arithmetic. */
#include "form_int.h"

const FmArith *fm_unit;
const FmWide *fm_wide;
static void (*finder)(void);

void fm_arith_set(const FmArith *a)
{
    fm_unit = a;
    fm_wide = a && a->func ? a->wide : NULL;
}

void fm_arith_find(void (*find)(void))
{
    finder = find;
}

void fm_unit_wanted(void)
{
    void (*find)(void) = finder;

    finder = NULL;
    if (find)
        find();
}
