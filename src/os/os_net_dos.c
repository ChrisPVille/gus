/* os_net_dos.c -- connections to other machines: not on DOS yet (docs/phase3/server.md,
 * 6.2). It lies in the overlay section of the serial line. */
#include "gus.h"
#include "gusos.h"

OsNet os_net_listen(const char *addr)
{
    (void)addr;
    return GE_UNSUPPORTED;
}

OsNet os_net_accept(OsNet at)
{
    (void)at;
    return GE_UNSUPPORTED;
}

OsNet os_net_connect(const char *addr)
{
    (void)addr;
    return GE_UNSUPPORTED;
}

int os_net_peer(OsNet net, u32 *uid, char *name, u16 size)
{
    (void)net;
    (void)uid;
    (void)name;
    (void)size;
    return GE_UNSUPPORTED;
}

i16 os_net_read(OsNet net, u8 *buf, u16 n)
{
    (void)net;
    (void)buf;
    (void)n;
    return GE_UNSUPPORTED;
}

i16 os_net_write(OsNet net, const u8 *buf, u16 n)
{
    (void)net;
    (void)buf;
    (void)n;
    return GE_UNSUPPORTED;
}

void os_net_close(OsNet net)
{
    (void)net;
}

int os_net_wait(OsNetWait *w, u16 n, u32 timeout_ms)
{
    (void)w;
    (void)n;
    (void)timeout_ms;
    return GE_UNSUPPORTED;
}
