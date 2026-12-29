/* fmunit.c -- the arithmetic unit in use, if the host has one. A file of its
 * own, so that naming a unit does not link the arithmetic. */
#include "form_int.h"

const FmArith *fm_unit;
static void (*finder)(void);

void fm_arith_set(const FmArith *a)
{
    fm_unit = a;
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
