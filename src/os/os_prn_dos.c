/* os_prn_dos.c -- the ports a printer is connected to, on a PC (os_prn.h). See
 * os_spool_open() in gusos.h. */
#include "gusos.h"
#include "guscore.h"
#include "os_prn_dos.h"

#include <conio.h>
#include <dos.h>
#include <i86.h>

#define BIOS_PORTS(i) (*(volatile u16 __far *)MK_FP(0x40, 2 * (i)))

static int bios(int fn, int n, int c)
{
    union REGS r;

    r.h.ah = (u8)fn;
    r.h.al = (u8)c;
    r.w.dx = (u16)n;
    int86(0x17, &r, &r);
    return r.h.ah;
}

static void pause_a_moment(void)
{
    union REGS r;

    int86(0x28, &r, &r);
}

/* Leaves the key where it is: the progress box looks for it, too. */
static int esc_waits(void)
{
    const u16 at = *(volatile u16 __far *)MK_FP(0x40, 0x1A);

    return at != *(volatile u16 __far *)MK_FP(0x40, 0x1C) &&
        *(volatile u8 __far *)MK_FP(0x40, at) == 27;
}

#define PN_STATUS(n) bios(2, n, 0)
#define PN_SEND(n, c) bios(0, n, c)
#define PN_IN(port) inp(port)
#define PN_OUT(port, v) outp(port, v)
#define PN_NOW() os_ticks()
#define PN_PAUSE() pause_a_moment()
#define PN_ESC() (pn.buf == NULL && esc_waits())
#include "os_prn.h"

/* Whether DOS sends what goes to this device to another machine. */
static int is_remote(const char *name)
{
    union REGS r;
    unsigned e;
    int fd;

    e = _dos_open(name != NULL && *name ? name : "PRN", 1, &fd);
    if (e != 0)
        return 0;
    r.w.ax = 0x440A;
    r.w.bx = (u16)fd;
    r.w.dx = 0;
    intdos(&r, &r);
    e = !r.w.cflag && (r.w.dx & 0x8000U) != 0;
    _dos_close(fd);
    return (int)e;
}

int os_prn_open(const char *name)
{
    u16 div, base;
    u8 lcr;
    OsSerInfo ser;
    int r;

    if (pn.kind != PN_NONE)
        return GE_BUSY;
    r = pn_name(name, &div, &lcr);
    if (r != GE_OK) {
        pn.kind = PN_NONE;
        return r;
    }
    base = BIOS_PORTS(pn.kind == PN_LPT ? 4 + pn.n : pn.n);
    if (pn.kind == PN_LPT) {
        if (base == 0 || is_remote(name)) {
            pn.kind = PN_NONE;
            return GE_NOTFOUND;         /* DOS may know more */
        }
    } else {
        os_ser_info(&ser);
        if (base != 0)
            pn.base = base;
        /* A port that is not there reads as FF. */
        if (ser.open || inp(pn.base + 5) == 0xFF) {
            pn.kind = PN_NONE;
            return ser.open ? GE_LOCKED : GE_NOTREADY;
        }
        if (div != 0) {
            outp(pn.base + 3, 0x80);
            outp(pn.base, div & 0xFF);
            outp(pn.base + 1, div >> 8);
            outp(pn.base + 3, lcr);
        }
        outp(pn.base + 1, 0);           /* no interrupts */
        outp(pn.base + 4, 3);           /* DTR, RTS */
    }
    pn.last = os_ticks();
    return OS_PRN;
}

i16 os_prn_write(const void *buf, u16 n)
{
    const int r = pn.kind == PN_NONE ? GE_RANGE : pn_write(buf, n);

    return (i16)(r == GE_OK ? (i16)n : r);
}

int os_prn_close(void)
{
    return pn.kind == PN_NONE ? GE_RANGE : pn_close();
}

int os_spool_idle(OsFile f)
{
    return f == OS_PRN && pn.kind != PN_NONE ? pn_idle() : GE_UNSUPPORTED;
}

void os_spool_buffer(OsFile f, u8 *buf, u16 size)
{
    if (f == OS_PRN && pn.kind != PN_NONE)
        pn_buffer(buf, size);
}
