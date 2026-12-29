/* ovlb.c -- a section of the overlay test: see ovltest.h. */
#include "ovltest.h"

static int add(int x)
{
    return x + 1000;
}

static int add100(int x)
{
    return x + 1000 + 100;
}

static int add200(int x)
{
    return x + 1000 + 200;
}

const Class class_b = { "b", add, add100 };
static const Class local = { "b", add, add100 };

const Class *local_b(void)
{
    return &local;
}

Fn pointer_b(void)
{
    return add200;
}

int call_b(Fn f, int x)
{
    return f(x) * 3;
}

void set_b(void)
{
    keep(add, add200);
}

/* The hot list of the test names this one and sum. */
static int sum(int x, int y)
{
    return add200(x) + y;
}

int hot_b(int x)
{
    return sum(x, 100);
}

FILL(fill_b)
