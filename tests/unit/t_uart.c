/* t_uart.c -- the driver of the PC's serial port (src/os/os_uart.h) against a
 * model of the chip, since no emulator at hand has one. The model has the
 * registers, the queues of the 16550A, overruns, the interrupt line that the PC
 * notices only when it rises, and what the 8250 is known to forget.
 *
 * What this cannot show: real time, real cables, real chips. */
#include "gus.h"
#include "gusos.h"
#include "guscore.h"
#include "gtest.h"

static u8 m_in(u16 port);
static void m_out(u16 port, u8 v);
static void m_look(void);
static int m_cli;

#define UA_IN(port) m_in((u16)(port))
#define UA_OUT(port, v) m_out((u16)(port), (u8)(v))
#define UA_CLI() (m_cli++)
#define UA_STI() (m_cli--, m_look())
#define UA_LINK static
#define ua model_of_ua          /* not the one of the library */
#define UA_INTERRUPT
#define UA_PROGRAM
#include "os_uart.h"

/* ================= the chip ================= */

#define BASE 0x3F8

static struct {
    int type;                   /* 0 none, 8250, 16450, 16550 (the first,
                                 * broken one), 16551 (the A) */
    u8 ier, lcr, mcr, lsr, msr, scr, fcr, div[2];
    u8 rx[16];
    int nrx;
    u8 tx[16];                  /* waiting; the shift register is not counted */
    int ntx;
    int shifting;
    u8 shift;
    int thre;                   /* says so at IIR */
    int quiet;                  /* byte times without anything */
    int timeout;
    int line;                   /* the interrupt line, as last seen */
    int serving;
    int forgetful;              /* loses every n-th THRE */
    int n_thre;
    int cts;
    u16 calls;
} m;

static u8 sent[4000];
static u16 nsent;

static int fifo_on(void)
{
    return m.type == 16551 && (m.fcr & 1);
}

static int trigger(void)
{
    static const int t[4] = { 1, 4, 8, 14 };

    return fifo_on() ? t[m.fcr >> 6] : 1;
}

/* What the IIR says, 1 for nothing. */
static u8 cause(void)
{
    if ((m.ier & 4) && (m.lsr & 0x1E))
        return 6;
    if ((m.ier & 1) && m.nrx >= trigger())
        return 4;
    if ((m.ier & 1) && m.timeout && m.nrx > 0)
        return 0x0C;
    if ((m.ier & 2) && m.thre)
        return 2;
    if ((m.ier & 8) && (m.msr & 0x0F))
        return 0;
    return 1;
}

static void m_look(void)
{
    int now;

    while (m_cli == 0 && !m.serving) {
        now = cause() != 1 && (m.mcr & 8);
        if (!now || m.line) {
            m.line = now;
            return;
        }
        m.line = 1;             /* it rose */
        m.serving = 1;
        m.calls++;
        ua_serve();
        m.serving = 0;
        m.line = cause() != 1 && (m.mcr & 8);
    }
}

static void set_thre(void)
{
    m.lsr |= 0x20;
    if (m.forgetful && ++m.n_thre % m.forgetful == 0)
        return;
    m.thre = 1;
}

static u8 m_in(u16 port)
{
    u8 v;

    if (m.type == 0)
        return 0xFF;
    switch (port - BASE) {
    case 0:
        if (m.lcr & 0x80)
            return m.div[0];
        v = m.rx[0];
        if (m.nrx > 0) {
            m.nrx--;
            memmove(m.rx, m.rx + 1, 15);
        }
        m.timeout = m.quiet = 0;
        return v;
    case 1:
        return m.lcr & 0x80 ? m.div[1] : m.ier;
    case 2:
        v = cause();
        if (v == 2)
            m.thre = 0;
        if (m.fcr & 1)
            v |= m.type == 16551 ? 0xC0 : m.type == 16550 ? 0x80 : 0;
        return v;
    case 3:
        return m.lcr;
    case 4:
        return m.mcr;
    case 5:
        v = (u8)(m.lsr | (m.nrx > 0 ? 1 : 0));
        m.lsr &= 0x60;
        return v;
    case 6:
        v = (u8)((m.msr & 0x0F) | (m.cts ? 0x10 : 0));
        m.msr = 0;
        return v;
    case 7:
        return m.type == 8250 ? 0xFF : m.scr;
    }
    CHECK(0);
    return 0xFF;
}

static void load_shift(void)
{
    if (m.shifting || m.ntx == 0)
        return;
    m.shift = m.tx[0];
    m.shifting = 1;
    if (--m.ntx > 0)
        memmove(m.tx, m.tx + 1, 15);
    else
        set_thre();
}

static void m_out(u16 port, u8 v)
{
    if (m.type == 0)
        return;
    switch (port - BASE) {
    case 0:
        if (m.lcr & 0x80) {
            m.div[0] = v;
            break;
        }
        CHECK(m.ntx < (fifo_on() ? 16 : 1));    /* else a byte is lost */
        m.tx[m.ntx++] = v;
        m.lsr &= (u8)~0x20;
        m.thre = 0;
        load_shift();
        break;
    case 1:
        if (m.lcr & 0x80) {
            m.div[1] = v;
            break;
        }
        /* Switching it on reports an empty register at once. */
        if ((v & 2) && !(m.ier & 2) && (m.lsr & 0x20))
            m.thre = 1;
        m.ier = v;
        break;
    case 2:
        if (m.type >= 16550) {
            m.fcr = v;
            if (v & 2)
                m.nrx = 0;
        }
        break;
    case 3:
        m.lcr = v;
        break;
    case 4:
        m.mcr = v;
        break;
    case 7:
        m.scr = v;
        break;
    }
    m_look();
}

/* One byte time: what was sent is out, and c (if >= 0) has come in. */
static void byte_time(int c)
{
    if (m.shifting) {
        CHECK(nsent < sizeof sent);
        sent[nsent++] = m.shift;
        m.shifting = 0;
        load_shift();
    }
    if (c >= 0) {
        if (m.nrx < (fifo_on() ? 16 : 1))
            m.rx[m.nrx++] = (u8)c;
        else
            m.lsr |= 2;
        m.quiet = m.timeout = 0;
    } else if (++m.quiet > 4 && fifo_on() && m.nrx > 0) {
        m.timeout = 1;
    }
    m_look();
}

static void set_cts(int on)
{
    m.cts = on;
    m.msr |= 1;
    m_look();
}

static void chip(int type)
{
    memset(&m, 0, sizeof m);
    m.type = type;
    m.lsr = 0x60;
    m.lcr = 3;
    m.cts = 1;
    m_cli = 0;
    nsent = 0;
    memset(&ua, 0, sizeof ua);
    ua.base = BASE;
}

/* ================= the tests ================= */

static u8 room[1024];

static OsSerSet with(u8 flow)
{
    OsSerSet s;

    s.baud = 9600;
    s.bits = 8;
    s.parity = 'N';
    s.stop = 1;
    s.flow = flow;
    return s;
}

static void start(int type, u8 flow)
{
    const OsSerSet s = with(flow);

    chip(type);
    CHECK_EQ(ua_begin(ua_detect(), &s, room, sizeof room), GE_OK);
    CHECK_EQ(m_cli, 0);
}

static void test_detect(void)
{
    OsSerSet s = with(0);

    chip(0);
    CHECK_EQ(ua_detect(), 0);
    chip(8250);
    CHECK_EQ(ua_detect(), 8250);
    chip(16450);
    CHECK_EQ(ua_detect(), 16450);
    chip(16550);
    CHECK_EQ(ua_detect(), 16450);       /* used without its queues */
    chip(16551);
    CHECK_EQ(ua_detect(), 16550);

    start(16450, 0);
    CHECK_EQ(m.div[0], 12);
    CHECK_EQ(m.lcr, 0x03);
    s.baud = 300;
    s.bits = 7;
    s.parity = 'E';
    s.stop = 2;
    CHECK_EQ(ua_set(&s), GE_OK);
    CHECK_EQ(m.div[0] | m.div[1] << 8, 384);
    CHECK_EQ(m.lcr, 0x1E);
    CHECK_EQ(m.ier, 0x0D);
    s.baud = 14000;
    CHECK_EQ(ua_set(&s), GE_RANGE);
    s.baud = 9600;
    s.bits = 6;
    CHECK_EQ(ua_set(&s), GE_RANGE);
}

/* n bytes in, and as many out at the same time; nothing may get lost. */
static void both_ways(int type, u8 flow, int forgetful)
{
    static u8 got[4000];
    u8 b[64];
    u16 i, k, n = 0, given = 0;
    int ok = 1;

    start(type, flow);
    m.forgetful = forgetful;
    for (i = 0; i < 3000; i++) {
        byte_time((i * 7) % 200 + 0x20);
        if (i % 13 == 0) {
            n = (u16)(n + ua_read(got + n, 200));
            for (k = 0; k < sizeof b; k++)
                b[k] = (u8)((given + k) * 5 % 200 + 0x20);
            given = (u16)(given + ua_write(b, (u16)GUS_MIN(sizeof b,
                                                        2900U - given)));
        }
    }
    for (i = 0; i < 400; i++)
        byte_time(-1);
    n = (u16)(n + ua_read(got + n, 1000));
    CHECK_EQ(n, 3000);
    for (i = 0; i < n; i++)
        ok &= got[i] == (i * 7) % 200 + 0x20;
    CHECK(ok);
    CHECK_EQ(ua.lost, 0);
    CHECK(given > 2500);
    for (i = 0; i < 200; i++) {
        byte_time(-1);
        ua_read(b, 1);          /* whoever waits for an answer */
    }
    CHECK_EQ(nsent, given);
    for (i = 0; i < nsent; i++)
        ok &= sent[i] == (u8)(i * 5 % 200 + 0x20);
    CHECK(ok);
    CHECK_EQ(ua_waiting(), 0);
    CHECK_EQ(m.ier, 0x0D);      /* nothing to send: not asked any more */
}

static void test_transfer(void)
{
    both_ways(8250, 0, 0);
    both_ways(16450, 0, 0);
    both_ways(16550, 0, 0);
    both_ways(16551, 0, 0);
    both_ways(16551, 3, 0);
    CHECK(m.calls < 3000);
    both_ways(8250, 0, 37);
}

static void test_flow(void)
{
    u8 b[1024];
    u16 i, n;

    /* RTS goes when three quarters are full and comes back at one. */
    start(16450, OS_SER_RTS);
    CHECK(m.mcr & 2);
    for (i = 0; m.mcr & 2; i++)
        byte_time('a');
    CHECK_EQ(i, ua.high);
    for (i = 0; i < 100; i++)
        byte_time('b');                 /* it need not stop at once */
    CHECK_EQ(ua.lost, 0);
    n = ua_read(b, 400);
    CHECK_EQ(n, 400);
    CHECK(!(m.mcr & 2));
    n = (u16)(n + ua_read(b, sizeof b));
    CHECK_EQ(n, ua.high + 100);
    CHECK(m.mcr & 2);

    /* The same with XOFF and XON, on a line that is busy sending. */
    start(16551, OS_SER_XON);
    memset(b, 'x', sizeof b);
    CHECK_EQ(ua_write(b, 100), 100);
    for (i = 0; i < ua.high + 8; i++)
        byte_time('a');
    for (i = 0; i < 100; i++)
        byte_time(-1);
    CHECK(memchr(sent, UA_XOFF, nsent) != NULL);
    CHECK_EQ(nsent, 101);
    CHECK_EQ(ua_read(b, sizeof b), ua.high + 8);
    for (i = 0; i < 20; i++)
        byte_time(-1);
    CHECK_EQ(sent[nsent - 1], UA_XON);

    /* Being asked to wait: XOFF, then CTS. */
    start(16450, OS_SER_XON | OS_SER_RTS);
    CHECK_EQ(ua_write(b, 50), 50);
    for (i = 0; i < 10; i++)
        byte_time(-1);
    byte_time(UA_XOFF);
    n = nsent;
    for (i = 0; i < 20; i++)
        byte_time(-1);
    CHECK(nsent <= n + 2);              /* what was on its way */
    n = nsent;
    byte_time(UA_XON);
    for (i = 0; i < 10; i++)
        byte_time(-1);
    CHECK(nsent >= n + 9);
    set_cts(0);
    byte_time(-1);
    byte_time(-1);
    n = nsent;
    for (i = 0; i < 20; i++)
        byte_time(-1);
    CHECK_EQ(nsent, n);
    set_cts(1);
    for (i = 0; i < 100; i++)
        byte_time(-1);
    CHECK_EQ(nsent, 50);
    CHECK_EQ(ua_read(b, 10), 0);        /* XON and XOFF are not data */
}

/* More than there is room for, without flow control: counted, and what was
 * there before stays. */
static void test_lost(void)
{
    u8 b[1024];
    u16 i, n;
    int ok = 1;

    start(16450, 0);
    for (i = 0; i < 1000; i++)
        byte_time(i & 0x7F);
    n = ua_read(b, sizeof b);
    CHECK_EQ(n, ua.rsize - 1);
    CHECK_EQ(ua.lost, 1000 - n);
    for (i = 0; i < n; i++)
        ok &= b[i] == (i & 0x7F);
    CHECK(ok);
    /* The processor came too late: the chip says so. */
    n = ua.lost;
    UA_CLI();
    byte_time('a');
    byte_time('b');
    UA_STI();
    CHECK_EQ(ua.lost, n + 1);
    CHECK_EQ(ua_read(b, 10), 1);
    ua_end();
    CHECK_EQ(m.ier, 0);
}

int main(int argc, char **argv)
{
    CHECK_EQ(os_init(argc, argv), GE_OK);
    GT_RUN(test_detect);
    GT_RUN(test_transfer);
    GT_RUN(test_flow);
    GT_RUN(test_lost);
    return GT_END();
}
