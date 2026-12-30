/* os_ser_dos.c -- a serial line on a PC: the interrupt controller and the
 * ports around the UART (os_uart.h). See gusos.h; the interrupt itself is in
 * os_irq_dos.c. */
#include "gusos.h"
#include "guscore.h"

#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <string.h>

#define UA_IN(port) inp(port)
#define UA_OUT(port, v) outp(port, v)
#define UA_CLI() _disable()
#define UA_STI() _enable()
#define UA_LINK
#define UA_PROGRAM
#include "os_uart.h"

/* os_irq_dos.c */
extern u8 os_ser_irq;
void __interrupt __far os_ser_on_line(void);
#define irq os_ser_irq

#define PIC 0x20
#define PIC_MASK 0x21
#define PIC2 0xA0
#define PIC2_MASK 0xA1

static void (__interrupt __far *old_vector)(void);
static u8 is_open;
static u8 old_mask, old_lcr, old_mcr, old_ier;
static u16 old_div;

/* A number, from *s on, that ends with the text or '/'. */
static u16 number(const char **s, u16 radix)
{
    u16 v = 0, d;
    int c;

    for (; **s && **s != '/'; (*s)++) {
        c = gus_toupper((u8)**s);
        d = (u16)(gus_isdigit(c) ? c - '0' : c - 'A' + 10);
        if (d >= radix)
            return 0;
        v = (u16)(v * radix + d);
    }
    if (**s)
        (*s)++;
    return v;
}

/* "COM2" or "COM3/3E8/5". The BIOS knows the addresses of the usual ones. */
static int find_port(const char *name)
{
    static const u16 usual[4] = { 0x3F8, 0x2F8, 0x3E8, 0x2E8 };
    u16 n, base;

    if (gus_strnicmp(name, "COM", 3) != 0)
        return GE_NOTFOUND;
    name += 3;
    n = number(&name, 10);
    if (n < 1 || n > 4)
        return GE_NOTFOUND;
    base = *(u16 __far *)MK_FP(0x40, 2 * (n - 1));
    ua.base = base != 0 ? base : usual[n - 1];
    irq = (u8)(n & 1 ? 4 : 3);
    if (*name)
        ua.base = number(&name, 16);
    if (*name)
        irq = (u8)number(&name, 10);
    return ua.base < 0x100 || irq < 2 || irq > 15 ? GE_NOTFOUND : GE_OK;
}

static int vector(void)
{
    return irq > 7 ? 0x68 + irq : 8 + irq;
}

static void restore(void)
{
    const int mask = irq > 7 ? PIC2_MASK : PIC_MASK;
    const u8 bit = (u8)(1 << (irq & 7));

    ua_end();
    _disable();
    outp(mask, (inp(mask) & ~bit) | (old_mask & bit));
    outp(ua.base + UA_LCR, 0x80);
    outp(ua.base + UA_DATA, old_div & 0xFF);
    outp(ua.base + UA_IER, old_div >> 8);
    outp(ua.base + UA_LCR, old_lcr & 0x7F);
    outp(ua.base + UA_IER, old_ier);
    /* DTR stays: a modem would hang up. */
    outp(ua.base + UA_MCR, old_mcr | (ua.mcr & UA_DTR));
    _enable();
    _dos_setvect(vector(), old_vector);
}

int os_ser_open(const char *name, const OsSerSet *set, u8 *buf, u16 size)
{
    const int first = find_port(name);
    int mask, r;
    u16 kind;

    if (is_open)
        return GE_BUSY;
    if (first != GE_OK)
        return first;
    if (buf == NULL || size < 64)
        return GE_RANGE;
    old_ier = (u8)inp(ua.base + UA_IER);
    old_mcr = (u8)inp(ua.base + UA_MCR);
    old_lcr = (u8)inp(ua.base + UA_LCR);
    kind = ua_detect();
    if (kind == 0)
        return GE_NOTFOUND;
    outp(ua.base + UA_LCR, 0x80);
    old_div = (u16)(inp(ua.base + UA_DATA) | inp(ua.base + UA_IER) << 8);
    outp(ua.base + UA_LCR, old_lcr & 0x7F);

    mask = irq > 7 ? PIC2_MASK : PIC_MASK;
    old_mask = (u8)inp(mask);
    old_vector = _dos_getvect(vector());
    outp(ua.base + UA_IER, 0);
    _dos_setvect(vector(), os_ser_on_line);
    is_open = 1;
    r = ua_begin(kind, set, buf, size);
    if (r != GE_OK) {
        os_ser_close();
        return r;
    }
    _disable();
    outp(mask, inp(mask) & ~(1 << (irq & 7)));
    if (irq > 7)
        outp(PIC_MASK, inp(PIC_MASK) & ~4);
    outp(irq > 7 ? PIC2 : PIC, 0x60 | (irq & 7));   /* one left over */
    _enable();
    return GE_OK;
}

int os_ser_run(const char *cmd, int cols, int rows)
{
    (void)cmd;
    (void)cols;
    (void)rows;
    return GE_UNSUPPORTED;
}

void os_ser_size(int cols, int rows)
{
    (void)cols;
    (void)rows;
}

void os_ser_close(void)
{
    if (!is_open)
        return;
    is_open = 0;
    restore();
}

int os_ser_set(const OsSerSet *set)
{
    return is_open ? ua_set(set) : GE_IO;
}

i16 os_ser_read(u8 *buf, u16 n)
{
    return (i16)(is_open ? ua_read(buf, (u16)GUS_MIN(n, 32767U)) : GE_EOF);
}

i16 os_ser_write(const u8 *buf, u16 n)
{
    return (i16)(is_open ? ua_write(buf, (u16)GUS_MIN(n, 32767U)) : GE_EOF);
}

void os_ser_break(void)
{
    u8 lcr;

    if (!is_open)
        return;
    lcr = (u8)inp(ua.base + UA_LCR);
    outp(ua.base + UA_LCR, lcr | 0x40);
    os_sleep(300);
    outp(ua.base + UA_LCR, lcr);
}

void os_ser_hangup(void)
{
    if (!is_open)
        return;
    _disable();
    ua.mcr &= (u8)~UA_DTR;
    outp(ua.base + UA_MCR, ua.mcr);
    _enable();
    os_sleep(1000);
    _disable();
    ua.mcr |= UA_DTR;
    outp(ua.base + UA_MCR, ua.mcr);
    _enable();
}

void os_ser_info(OsSerInfo *i)
{
    memset(i, 0, sizeof *i);
    if (!is_open)
        return;
    i->open = 1;
    i->carrier = (u8)((inp(ua.base + UA_MSR) & 0x80) != 0);
    i->cts = ua.cts;
    i->uart = ua.kind;
    i->lost = ua.lost;
    i->waiting = ua_waiting();
}

int os_ser_help(const char *cmd, const char *messages)
{
    (void)cmd;
    (void)messages;
    return GE_UNSUPPORTED;
}

int os_ser_helped(int *status, int stop)
{
    (void)status;
    (void)stop;
    return GE_UNSUPPORTED;
}
