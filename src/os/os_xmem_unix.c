/* os_xmem_unix.c -- Unix has its own ways to more memory. */
#include "gus.h"
#include "gusos.h"

u16 os_xmem_open(u16 max_kb)
{
    (void)max_kb;
    return 0;
}

int os_xmem_move(u32 off, void *p, u16 n, int write)
{
    (void)off;
    (void)p;
    (void)n;
    (void)write;
    return GE_UNSUPPORTED;
}

void os_xmem_close(void)
{
}
