/* os_fpu_dos.c -- no driver for an 8087. */
#include "gus.h"
#include "gusos.h"

int os_fpu_probe(void)
{
    return 0;
}

const struct FmArith *os_fpu_arith(void)
{
    return NULL;
}
