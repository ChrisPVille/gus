/* ovlc.c -- a section of the overlay test: see ovltest.h. */
#include "ovltest.h"

static int add(int x)
{
    return x + 2000;
}

static int add100(int x)
{
    return x + 2000 + 100;
}

static int add200(int x)
{
    return x + 2000 + 200;
}

const Class class_c = { "c", add, add100 };
static const Class local = { "c", add, add100 };

const Class *local_c(void)
{
    return &local;
}

Fn pointer_c(void)
{
    return add200;
}

int call_c(Fn f, int x)
{
    return f(x) * 2;
}

void set_c(void)
{
    keep(add, add200);
}

FILL(fill_c)
