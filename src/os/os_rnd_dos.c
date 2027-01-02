/* os_rnd_dos.c -- DOS has no source of random bytes: samples of what differs. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include <conio.h>
#include <dos.h>
#include <i86.h>

/* Counter 0 of the timer: 1,193,180 steps a second, round in 55 ms. */
static u16 timer(void)
{
    u16 v;

    _disable();
    outp(0x43, 0);              /* hold its value */
    v = (u16)inp(0x40);
    v |= (u16)((u16)inp(0x40) << 8);
    _enable();
    return v;
}

int os_random(u8 *buf, u16 n)
{
    const u8 __far *bios = (const u8 __far *)MK_FP(0x40, 0);
    u8 clock[8];
    u16 i, t = 0;

    gus_put32(clock, os_time());
    gus_put32(clock + 4, os_ticks());
    for (i = 0; i < n; i++) {
        /* How long a turn takes differs a little by what the machine does. */
        t = (u16)((t << 3 | t >> 13) ^ timer());
        buf[i] = (u8)(t ^ t >> 8);
        if (i < sizeof clock)
            buf[i] ^= clock[i];
        else if (i < sizeof clock + 32)
            buf[i] ^= bios[0x1E + i - sizeof clock];    /* the last 16 keys */
    }
    return 0;
}
