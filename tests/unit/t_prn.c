/* t_prn.c -- the printer ports of a PC (src/os/os_prn.h) with a model of the
 * printer; on DOS also the driver itself, INT 17h being taken over by a printer
 * of the test. What this cannot show: real ports, cables and printers. */
#include "gus.h"
#include "gusos.h"
#include "guscore.h"
#include "gtest.h"

/* ---- the printer ---- */

static struct {
    int off;                    /* switched off after so many bytes, -1: never */
    u16 takes;                  /* bytes it takes before it is busy */
    u16 pause;                  /* and for how many ms */
    u16 left;
    u32 free_at;
    u8 lsr, msr, in;            /* the serial port */
    int esc;
} m;
static u8 got[6000];
static u16 ngot;
static u32 clock_ms;

static void fresh(void)
{
    memset(&m, 0, sizeof m);
    m.off = -1;
    m.takes = 1000;
    m.left = 1000;
    m.lsr = 0x60;
    m.msr = 0x30;
    ngot = 0;
}

static int m_status(int n)
{
    (void)n;
    if (m.off >= 0 && ngot >= (u16)m.off)
        return 0x08 | 0x20;
    if (m.left == 0 && clock_ms >= m.free_at)
        m.left = m.takes;
    return m.left == 0 ? 0x10 : 0x90;
}

static void m_take(int c)
{
    if (ngot < sizeof got)
        got[ngot++] = (u8)c;
    if (--m.left == 0)
        m.free_at = clock_ms + m.pause;
}

static int m_send(int n, int c)
{
    if (m_status(n) != 0x90)
        return 1;
    m_take(c);
    return 0x90;
}

static int m_in(u16 port)
{
    u8 c;

    if (port == 0x2F8 + 5)
        return m.lsr;
    if (port == 0x2F8 + 6)
        return m.msr;
    c = m.in;
    m.lsr &= (u8)~1;
    return c;
}

static void m_out(u16 port, int v)
{
    CHECK_EQ(port, 0x2F8);
    m_take(v);
}

static void m_pause(void)
{
    clock_ms += 7;
}

#define PN_STATUS(n) m_status(n)
#define PN_SEND(n, c) m_send(n, c)
#define PN_IN(port) m_in((u16)(port))
#define PN_OUT(port, v) m_out((u16)(port), v)
#define PN_NOW() (clock_ms)
#define PN_PAUSE() m_pause()
#define PN_ESC() (m.esc && clock_ms > 5000)
#include "os_prn.h"

static u8 text[5000];

static void test_names(void)
{
    u16 div;
    u8 lcr;

    CHECK_EQ(pn_name(NULL, &div, &lcr), GE_OK);
    CHECK(pn.kind == PN_LPT && pn.n == 0);
    CHECK_EQ(pn_name("lpt3:", &div, &lcr), GE_OK);
    CHECK(pn.kind == PN_LPT && pn.n == 2);
    CHECK_EQ(pn_name("COM1", &div, &lcr), GE_OK);
    CHECK(pn.kind == PN_COM && pn.base == 0x3F8 && div == 0 && pn.lines);
    CHECK_EQ(pn_name("COM2:9600,N,8,1", &div, &lcr), GE_OK);
    CHECK(pn.base == 0x2F8 && div == 12 && lcr == 3 && pn.lines);
    CHECK_EQ(pn_name("com2:1200,e,7,2,x", &div, &lcr), GE_OK);
    CHECK(div == 96 && lcr == (2 | 4 | 0x18) && !pn.lines);
    CHECK_EQ(pn_name("COM2:9600,Q", &div, &lcr), GE_RANGE);
    CHECK_EQ(pn_name("COM2:9", &div, &lcr), GE_RANGE);
    CHECK_EQ(pn_name("LPT4", &div, &lcr), GE_NOTFOUND);
    CHECK_EQ(pn_name("PRN.TXT", &div, &lcr), GE_NOTFOUND);
    CHECK_EQ(pn_name("C:/OUT.PS", &div, &lcr), GE_NOTFOUND);
}

static void open_port(const char *name)
{
    u16 div;
    u8 lcr;

    CHECK_EQ(pn_name(name, &div, &lcr), GE_OK);
    pn.last = clock_ms;
}

static int arrived(u16 n)
{
    return ngot == n && memcmp(got, text, n) == 0;
}

/* Without a buffer: each write waits for the printer. */
static void test_straight(void)
{
    u32 t0;

    fresh();
    m.takes = m.left = 100;
    m.pause = 900;
    open_port("LPT1");
    CHECK_EQ(pn_write(text, 3000), GE_OK);
    CHECK_EQ(pn_close(), GE_OK);
    CHECK(arrived(3000));
    /* off from the beginning */
    fresh();
    m.off = 0;
    open_port("LPT1");
    t0 = clock_ms;
    CHECK_EQ(pn_write(text, 10), GE_NOTREADY);
    CHECK(clock_ms - t0 >= 10000 && clock_ms - t0 < 10100);
    CHECK_EQ(pn_write(text, 10), GE_NOTREADY);      /* and at once */
    CHECK_EQ(pn_close(), GE_NOTREADY);
    CHECK(clock_ms - t0 < 10100);
    /* no paper after a page */
    fresh();
    m.off = 1500;
    open_port("LPT1");
    CHECK_EQ(pn_write(text, 2000), GE_NOTREADY);
    CHECK(arrived(1500));
    pn_close();
    /* works on a page for ever; Esc */
    fresh();
    m.takes = m.left = 5;
    m.pause = 65000U;
    open_port("LPT1");
    CHECK_EQ(pn_write(text, 10), GE_NOTREADY);
    pn_close();
    clock_ms = 0;
    fresh();
    m.takes = m.left = 5;
    m.pause = 30000U;
    m.esc = 1;
    open_port("LPT1");
    CHECK_EQ(pn_write(text, 10), GE_CANCEL);
    CHECK(clock_ms < 5100);
    pn_close();
}

static void test_buffer(void)
{
    static u8 ring[1000];
    u16 k = 0, n;
    int r;

    fresh();
    m.takes = m.left = 300;
    m.pause = 400;
    open_port("LPT2");
    pn_buffer(ring, sizeof ring);
    while (k < 4000) {
        n = (u16)(k % 700 + 1);
        n = GUS_MIN(n, (u16)(4000 - k));
        CHECK_EQ(pn_write(text + k, n), GE_OK);
        k = (u16)(k + n);
        while ((r = pn_idle()) == 1)
            clock_ms += 50;
        CHECK_EQ(r, 0);
        CHECK(arrived(k));
    }
    /* nothing waits: no complaint, however long that takes */
    clock_ms += 100000UL;
    CHECK_EQ(pn_write(text, 10), GE_OK);
    CHECK_EQ(pn_close(), GE_OK);
    CHECK_EQ(ngot, 4010);
    /* more than it holds: waits */
    fresh();
    open_port("LPT2");
    pn_buffer(ring, sizeof ring);
    CHECK_EQ(pn_write(text, 2500), GE_OK);
    CHECK_EQ(ngot, 1500);
    /* given up: the rest never comes, and closing does not wait */
    pn_buffer(NULL, 0);
    CHECK_EQ(pn_close(), GE_OK);
    CHECK(arrived(1500));
    /* switched off meanwhile */
    fresh();
    m.off = 200;
    open_port("LPT2");
    pn_buffer(ring, sizeof ring);
    CHECK_EQ(pn_write(text, 900), GE_OK);
    for (k = 0; (r = pn_idle()) == 1 && k < 1000; k++)
        clock_ms += 50;
    CHECK_EQ(r, GE_NOTREADY);
    CHECK(k >= 195 && k < 210);
    CHECK_EQ(pn_close(), GE_NOTREADY);
    CHECK(arrived(200));
}

static void test_serial(void)
{
    static u8 ring[1000];

    fresh();
    open_port("COM2");
    CHECK_EQ(pn_write(text, 500), GE_OK);
    CHECK(arrived(500));
    pn_buffer(ring, sizeof ring);
    CHECK_EQ(pn_write(text + 500, 100), GE_OK);
    m.lsr |= 1;
    m.in = 0x13;                        /* XOFF */
    CHECK_EQ(pn_idle(), 1);
    CHECK_EQ(pn_idle(), 1);
    CHECK_EQ(ngot, 500);
    m.lsr |= 1;
    m.in = 0x11;
    CHECK_EQ(pn_idle(), 0);
    CHECK(arrived(600));
    m.msr = 0x20;                       /* no CTS: off */
    CHECK_EQ(pn_write(text, 1), GE_OK);
    CHECK_EQ(pn_idle(), 1);
    clock_ms += 11000;
    CHECK_EQ(pn_idle(), GE_NOTREADY);
    pn_close();
    fresh();
    m.msr = 0;
    open_port("COM2:9600,N,8,1,X");     /* three wires */
    CHECK_EQ(pn_write(text, 500), GE_OK);
    CHECK_EQ(pn_close(), GE_OK);
    CHECK(arrived(500));
}

#ifdef GUS_DOS
#include <dos.h>
#include <i86.h>

/* The BIOS call for printers, as the model has it. The clock is the real one
 * here. */
#pragma off(check_stack)
static void __interrupt __far int17(union INTPACK r)
{
    if (r.h.ah == 2)
        r.h.ah = (u8)(m.off >= 0 && ngot >= (u16)m.off ? 0x28 : 0x90);
    else if (r.h.ah == 0) {
        if (ngot < sizeof got)
            got[ngot++] = r.h.al;
        r.h.ah = 0x90;
    }
}
#pragma on(check_stack)

static void test_dos(void)
{
    void (__interrupt __far *old)(void) = _dos_getvect(0x17);
    u16 __far *lpt1 = (u16 __far *)MK_FP(0x40, 8);
    const u16 had = *lpt1;
    static u8 ring[2000];
    OsFile f;
    int r;

    CHECK_EQ(os_spool_open("COM3"), GE_NOTREADY);   /* no such port */
    _dos_setvect(0x17, (void (__interrupt __far *)(void))int17);
    *lpt1 = 0x378;
    fresh();
    f = os_spool_open("LPT1");
    CHECK(f >= 0);
    CHECK_EQ(os_spool_open("LPT1"), GE_BUSY);
    CHECK_EQ(os_write(f, text, 1500), 1500);
    CHECK_EQ(os_spool_close(f), GE_OK);
    CHECK(arrived(1500));
    fresh();
    f = os_spool_open(NULL);
    os_spool_buffer(f, ring, sizeof ring);
    CHECK_EQ(os_write(f, text, 1800), 1800);
    CHECK_EQ(ngot, 0);
    while ((r = os_spool_idle(f)) == 1)
        ;
    CHECK_EQ(r, 0);
    CHECK(arrived(1800));
    m.off = 0;
    os_spool_buffer(f, NULL, 0);
    CHECK_EQ(os_write(f, text, 3), GE_NOTREADY);    /* takes 10 s */
    CHECK_EQ(os_spool_close(f), GE_NOTREADY);
    CHECK_EQ(os_spool_close(f), GE_RANGE);
    *lpt1 = had;
    _dos_setvect(0x17, old);
}
#endif

int main(int argc, char **argv)
{
    u16 i;

    os_init(argc, argv);
    for (i = 0; i < sizeof text; i++)
        text[i] = (u8)(i * 7 + (i >> 8));
    GT_RUN(test_names);
    GT_RUN(test_straight);
    GT_RUN(test_buffer);
    GT_RUN(test_serial);
#ifdef GUS_DOS
    GT_RUN(test_dos);
#else
    CHECK_EQ(os_spool_idle(1), GE_UNSUPPORTED);
#endif
    return GT_END();
}
