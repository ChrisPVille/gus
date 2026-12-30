/* os_prn.h -- printing to a parallel or serial port of a PC (LT-5): waiting for
 * the printer, sending, the buffer.
 *
 * DOS's own way to PRN waits as long as the printer is busy, some twenty seconds
 * for one that is switched off, and nothing else goes on meanwhile. Here a byte
 * is only given away when the printer can take it: a parallel one by INT 17h of
 * the BIOS, which others (spoolers, MODE LPT1:=COM1) may have taken over; a
 * serial one through the UART itself, without interrupts, as Term may need
 * them.
 *
 * tests/unit/t_prn.c includes this too, with a model of the ports. Who includes
 * it defines
 *   PN_STATUS(n), PN_SEND(n, c)    INT 17h AH = 2 and 0: AH, the status
 *   PN_IN(port), PN_OUT(port, v)
 *   PN_NOW()                       milliseconds
 *   PN_PAUSE()                     lets others run for a moment
 *   PN_ESC()                       whether the user has pressed Esc */
#include <string.h>

#define PN_BUSY_MS 60000UL      /* a page can take a printer that long */
#define PN_FAULT_MS 10000UL     /* switched off, no paper */
#define PN_SLICE 25U            /* ms in one go of pn_idle() */

enum { PN_NONE, PN_LPT, PN_COM };

static struct {
    u8 kind;                    /* PN_* */
    u8 n;                       /* LPT: 0 to 2 */
    u16 base;                   /* COM: its address */
    u8 lines;                   /* COM: DSR and CTS count */
    u8 held;                    /* COM: XOFF came */
    int error;                  /* what has gone wrong; stays */
    u32 last;                   /* when a byte was taken, or waiting began */
    u8 *buf;                    /* NULL: bytes go out at once */
    u16 size, in, out, waiting;
} pn;

/* Reads a name: "LPT2", "PRN:", "COM1" (as MODE has set it), "COM2:9600,N,8,1".
 * A serial printer says by DSR and CTS, or by XOFF, that it is busy; with ",X" at
 * the end the cable has no such lines. *div and *lcr are for the UART, *div is 0
 * if the port stays as it is. GE_NOTFOUND: this is the name of a file. */
static int pn_name(const char *name, u16 *div, u8 *lcr)
{
    static const u16 usual[4] = { 0x3F8, 0x2F8, 0x3E8, 0x2E8 };
    i32 v;
    int k;

    memset(&pn, 0, sizeof pn);
    *div = 0;
    *lcr = 3;
    if (name == NULL || *name == 0)
        name = "PRN";
    if (gus_strnicmp(name, "PRN", 3) == 0) {
        name += 3;
        pn.kind = PN_LPT;
    } else if (gus_strnicmp(name, "LPT", 3) == 0 && name[3] >= '1' &&
               name[3] <= '3') {
        pn.n = (u8)(name[3] - '1');
        name += 4;
        pn.kind = PN_LPT;
    } else if (gus_strnicmp(name, "COM", 3) == 0 && name[3] >= '1' &&
               name[3] <= '4') {
        pn.n = (u8)(name[3] - '1');
        name += 4;
        pn.kind = PN_COM;
        pn.base = usual[pn.n];
        pn.lines = 1;
    } else {
        return GE_NOTFOUND;
    }
    if (*name == ':')
        name++;
    if (*name == 0)
        return GE_OK;
    if (pn.kind == PN_LPT)
        return GE_NOTFOUND;             /* a file such as PRN.TXT */
    k = gus_atoi(name, &v);
    if (k <= 0 || v < 110 || v > 115200L)
        return GE_RANGE;
    *div = (u16)(115200UL / (u32)v);
    for (name += k; *name; name++)
        switch (gus_toupper((u8)*name)) {
        case ',': case '1': case 'N': case '8': case 'R': break;
        case '7': *lcr = (u8)(*lcr & ~1); break;
        case '2': *lcr |= 4; break;
        case 'O': *lcr |= 8; break;
        case 'E': *lcr |= 0x18; break;
        case 'X': pn.lines = 0; break;
        default: return GE_RANGE;
        }
    return GE_OK;
}

/* 1: it takes a byte now; 0: it is busy; -1: something is wrong with it. */
static int pn_ready(void)
{
    int s;

    if (pn.kind == PN_LPT) {
        /* not busy; no paper, error, time-out. "Selected" is not looked at:
         * some printers and cables never say it. */
        s = PN_STATUS(pn.n);
        return s & 0x29 ? -1 : (s & 0x80) != 0;
    }
    if (PN_IN(pn.base + 5) & 1) {
        s = PN_IN(pn.base) & 0x7F;
        if (s == 0x13)
            pn.held = 1;
        else if (s == 0x11)
            pn.held = 0;
    }
    if (pn.lines && (PN_IN(pn.base + 6) & 0x30) != 0x30)
        return -1;
    return !pn.held && (PN_IN(pn.base + 5) & 0x20) != 0;
}

/* Sends a byte if that is possible without waiting. 1: done; 0: later; GE_*. */
static int pn_try(u8 c)
{
    const int r = pn_ready();
    const u32 now = PN_NOW();

    if (r > 0) {
        if (pn.kind == PN_COM)
            PN_OUT(pn.base, c);
        else if (PN_SEND(pn.n, c) & 1)
            return 0;                   /* it was busy after all */
        pn.last = now;
        return 1;
    }
    if (now - pn.last > (r < 0 ? PN_FAULT_MS : PN_BUSY_MS))
        pn.error = GE_NOTREADY;
    return pn.error;
}

static int pn_put(u8 c)
{
    int r;

    while ((r = pn_try(c)) == 0) {
        if (PN_ESC())
            return pn.error = GE_CANCEL;
        PN_PAUSE();
    }
    return r < 0 ? r : GE_OK;
}

/* Sends from the buffer for a moment. 1: there is more; 0: it is empty. */
static int pn_idle(void)
{
    const u32 t0 = PN_NOW();
    int r;

    if (pn.waiting == 0) {
        pn.last = t0;                   /* nothing to complain of */
        return pn.error;
    }
    do {
        r = pn.error != GE_OK ? pn.error : pn_try(pn.buf[pn.out]);
        if (r <= 0)
            return r < 0 ? r : 1;
        pn.out = (u16)(pn.out + 1U == pn.size ? 0 : pn.out + 1);
    } while (--pn.waiting > 0 && PN_NOW() - t0 < PN_SLICE);
    return pn.waiting > 0;
}

/* The first byte of the buffer goes out, however long that takes. */
static int pn_drain_one(void)
{
    const int r = pn_put(pn.buf[pn.out]);

    if (r == GE_OK) {
        pn.out = (u16)(pn.out + 1U == pn.size ? 0 : pn.out + 1);
        pn.waiting--;
    }
    return r;
}

static int pn_write(const u8 *p, u16 n)
{
    int r = pn.error;

    if (pn.waiting == 0)
        pn.last = PN_NOW();
    for (; n > 0 && r == GE_OK; n--, p++) {
        if (pn.buf == NULL) {
            r = pn_put(*p);
            continue;
        }
        if (pn.waiting == pn.size)
            r = pn_drain_one();
        if (r != GE_OK)
            break;
        pn.buf[pn.in] = *p;
        pn.in = (u16)(pn.in + 1U == pn.size ? 0 : pn.in + 1);
        pn.waiting++;
    }
    return r;
}

/* From now on bytes wait in buf; NULL: those that do are forgotten. */
static void pn_buffer(u8 *buf, u16 size)
{
    pn.buf = size > 0 ? buf : NULL;
    pn.size = size;
    pn.in = pn.out = pn.waiting = 0;
}

static int pn_close(void)
{
    int r = pn.error;

    while (r == GE_OK && pn.waiting > 0)
        r = pn_drain_one();
    pn.kind = PN_NONE;
    return r;
}
