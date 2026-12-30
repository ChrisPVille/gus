/* os_prn_unix.c -- the spooler takes all at once: nothing to wait for. */
#include "gus.h"
#include "gusos.h"

int os_spool_idle(OsFile f)
{
    (void)f;
    return GE_UNSUPPORTED;
}

void os_spool_buffer(OsFile f, u8 *buf, u16 size)
{
    (void)f;
    (void)buf;
    (void)size;
}
