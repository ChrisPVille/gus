/* os_uart.h -- the UART of a PC's serial port: 8250, 16450, 16550.
 *
 * Two halves: what the interrupt needs, which in GUS.EXE is always in memory
 * (UA_INTERRUPT, in os_irq_dos.c), and the rest (UA_PROGRAM, in os_ser_dos.c).
 * tests/unit/t_uart.c has both, with a model of the chip in place of the ports:
 * UA_IN(port) and UA_OUT(port, value) are macros of who includes it, as are
 * UA_CLI() and UA_STI(). UA_LINK is "static", or empty if the halves are apart.
 *
 * What the chips do differently:
 *   8250   the PC's first one. It can forget to say that it is ready to send,
 *          so that interrupt is switched off and on again when there is
 *          something new to send. It has no scratch register.
 *   16450  the same, faster, with a scratch register.
 *   16550  its first version has queues that do not work: they stay off. From
 *          16550A on 16 bytes each way are kept, and an interrupt comes for 8
 *          of them or when the line falls silent. At 4.77 MHz that is what makes
 *          19,200 bits/s possible.
 */

#define UA_DATA 0               /* offsets of the registers */
#define UA_IER 1
#define UA_IIR 2                /* read */
#define UA_FCR 2                /* written */
#define UA_LCR 3
#define UA_MCR 4
#define UA_LSR 5
#define UA_MSR 6
#define UA_SCR 7

#define UA_XON 0x11
#define UA_XOFF 0x13

/* mcr */
#define UA_DTR 0x01
#define UA_RTS 0x02
#define UA_OUT2 0x08            /* lets interrupts through to the bus */

typedef struct Uart {
    u16 base;
    u8 ier, mcr;                /* as written last */
    u8 fifo;                    /* bytes that may be sent at once: 1 or 16 */
    u8 flow;                    /* OS_SER_* */
    u8 held;                    /* the other side said XOFF */
    u8 cts;
    u8 stopped;                 /* it was asked to wait */
    u8 urgent;                  /* XON or XOFF to be sent, 0 = none */
    u16 kind;
    u16 lost;
    /* Two rings: what comes in at rx[0..rsize), what goes out in tx. The
     * interrupt moves rin and tout, the program rout and tin. */
    u8 *rx, *tx;
    u16 rsize, rin, rout;
    u16 tsize, tin, tout;
    u16 high, low;              /* bytes waiting: stop, go on */
} Uart;

extern Uart ua;
/* Interrupts must be off: the chip is asked to report that it can send. */
UA_LINK void ua_kick(void);
/* The interrupt: goes on until the chip has nothing more to say, as only a
 * line that went quiet can interrupt again. */
UA_LINK void ua_serve(void);

#ifdef UA_INTERRUPT
Uart ua;

UA_LINK void ua_kick(void)
{
    UA_OUT(ua.base + UA_IER, ua.ier & ~2);
    ua.ier |= 2;
    UA_OUT(ua.base + UA_IER, ua.ier);
}

/* Takes what has come in. */
static void ua_receive(void)
{
    u16 in = ua.rin, next, n;
    u8 c, lsr;

    do {
        c = (u8)UA_IN(ua.base + UA_DATA);
        if ((ua.flow & 1) && (c == UA_XON || c == UA_XOFF)) {
            ua.held = (u8)(c == UA_XOFF);
            if (!ua.held)
                ua_kick();
        } else {
            next = (u16)(in + 1);
            if (next == ua.rsize)
                next = 0;
            if (next == ua.rout) {
                ua.lost++;
            } else {
                ua.rx[in] = c;
                in = next;
            }
        }
        lsr = (u8)UA_IN(ua.base + UA_LSR);
        if (lsr & 2)
            ua.lost++;
    } while (lsr & 1);
    ua.rin = in;
    if (ua.flow != 0 && !ua.stopped) {
        n = in >= ua.rout ? (u16)(in - ua.rout)
                          : (u16)(in + ua.rsize - ua.rout);
        if (n >= ua.high) {
            ua.stopped = 1;
            if (ua.flow & 2) {
                ua.mcr &= (u8)~UA_RTS;
                UA_OUT(ua.base + UA_MCR, ua.mcr);
            }
            if (ua.flow & 1) {
                ua.urgent = UA_XOFF;
                ua_kick();
            }
        }
    }
}

/* The chip can take bytes. */
static void ua_transmit(void)
{
    u8 k = ua.fifo;

    if (ua.urgent) {
        UA_OUT(ua.base + UA_DATA, ua.urgent);
        ua.urgent = 0;
        return;
    }
    if (!ua.held && (!(ua.flow & 2) || ua.cts)) {
        for (; k > 0 && ua.tout != ua.tin; k--) {
            UA_OUT(ua.base + UA_DATA, ua.tx[ua.tout]);
            if (++ua.tout == ua.tsize)
                ua.tout = 0;
        }
        if (k < ua.fifo)
            return;
    }
    ua.ier &= (u8)~2;
    UA_OUT(ua.base + UA_IER, ua.ier);
}

UA_LINK void ua_serve(void)
{
    u8 iir;

    while (((iir = (u8)UA_IN(ua.base + UA_IIR)) & 1) == 0) {
        switch (iir & 6) {
        case 4:                     /* data; 0x0C: too few for the queue */
            ua_receive();
            break;
        case 2:
            ua_transmit();
            break;
        case 6:
            if (UA_IN(ua.base + UA_LSR) & 2)
                ua.lost++;
            break;
        default:
            ua.cts = (u8)((UA_IN(ua.base + UA_MSR) & 0x10) != 0);
            if (ua.cts)
                ua_kick();
            break;
        }
    }
}

#endif /* UA_INTERRUPT */

#ifdef UA_PROGRAM

/* Finds out what is at ua.base. 0: nothing. */
static u16 ua_detect(void)
{
    u8 was = (u8)UA_IN(ua.base + UA_LCR);
    u8 iir;

    UA_OUT(ua.base + UA_LCR, 0x1B);
    if (UA_IN(ua.base + UA_LCR) != 0x1B ||
        (UA_IN(ua.base + UA_IIR) & 0x30) != 0)
        return 0;
    UA_OUT(ua.base + UA_LCR, was & 0x7F);
    UA_OUT(ua.base + UA_FCR, 1);
    iir = (u8)UA_IN(ua.base + UA_IIR);
    if ((iir & 0xC0) == 0xC0)
        return 16550;
    UA_OUT(ua.base + UA_FCR, 0);
    if (iir & 0x80)
        return 16450;               /* a 16550 that needs its queues off */
    UA_OUT(ua.base + UA_SCR, 0x5A);
    return UA_IN(ua.base + UA_SCR) == 0x5A ? 16450 : 8250;
}

static int ua_set(const OsSerSet *s)
{
    u16 div;
    u8 lcr;

    if (s->baud < 50 || s->baud > 115200UL || 115200UL % s->baud != 0 ||
        (s->bits != 7 && s->bits != 8) || (s->stop != 1 && s->stop != 2))
        return GE_RANGE;
    div = (u16)(115200UL / s->baud);
    lcr = (u8)((s->bits - 5) | (s->stop == 2 ? 4 : 0) |
               (s->parity == 'O' ? 0x08 : s->parity == 'E' ? 0x18 : 0));
    UA_CLI();
    UA_OUT(ua.base + UA_LCR, lcr | 0x80);
    UA_OUT(ua.base + UA_DATA, div & 0xFF);
    UA_OUT(ua.base + UA_IER, div >> 8);
    UA_OUT(ua.base + UA_LCR, lcr);
    ua.flow = s->flow;
    ua.held = 0;
    UA_STI();
    return GE_OK;
}

/* After ua.base was set and ua_detect() has found something. Interrupts of the
 * chip are led to ua_serve() already. */
static int ua_begin(u16 kind, const OsSerSet *s, u8 *buf, u16 size)
{
    int r;

    ua.kind = kind;
    ua.fifo = (u8)(kind == 16550 ? 16 : 1);
    ua.tsize = (u16)(size / 8);
    ua.rsize = (u16)(size - ua.tsize);
    ua.rx = buf;
    ua.tx = buf + ua.rsize;
    ua.rin = ua.rout = ua.tin = ua.tout = 0;
    ua.high = (u16)(ua.rsize - ua.rsize / 4);
    ua.low = (u16)(ua.rsize / 4);
    ua.lost = 0;
    ua.stopped = ua.urgent = 0;
    UA_OUT(ua.base + UA_IER, 0);
    r = ua_set(s);
    if (r != GE_OK)
        return r;
    UA_CLI();
    UA_OUT(ua.base + UA_FCR, kind == 16550 ? 0x87 : 0);
    /* What the chip has to say from before is of no interest. */
    (void)UA_IN(ua.base + UA_LSR);
    (void)UA_IN(ua.base + UA_DATA);
    (void)UA_IN(ua.base + UA_IIR);
    ua.cts = (u8)((UA_IN(ua.base + UA_MSR) & 0x10) != 0);
    ua.mcr = UA_DTR | UA_RTS | UA_OUT2;
    UA_OUT(ua.base + UA_MCR, ua.mcr);
    ua.ier = 0x0D;                  /* data, errors, modem lines */
    UA_OUT(ua.base + UA_IER, ua.ier);
    UA_STI();
    return GE_OK;
}

static u16 ua_read(u8 *buf, u16 n)
{
    u16 in, k, left, done = 0;

    UA_CLI();
    in = ua.rin;
    UA_STI();
    while (done < n && ua.rout != in) {
        k = (u16)((in > ua.rout ? in : ua.rsize) - ua.rout);
        k = (u16)GUS_MIN(k, (u16)(n - done));
        memcpy(buf + done, ua.rx + ua.rout, k);
        done = (u16)(done + k);
        UA_CLI();
        ua.rout = (u16)(ua.rout + k == ua.rsize ? 0 : ua.rout + k);
        UA_STI();
    }
    if (ua.kind == 8250 && ua.tin != ua.tout) {
        /* It may have forgotten to say that it is ready. */
        UA_CLI();
        ua_kick();
        UA_STI();
    }
    if (ua.stopped) {
        UA_CLI();
        left = (u16)(ua.rin >= ua.rout ? ua.rin - ua.rout
                                       : ua.rin + ua.rsize - ua.rout);
        if (left <= ua.low) {
            ua.stopped = 0;
            if (ua.flow & 2) {
                ua.mcr |= UA_RTS;
                UA_OUT(ua.base + UA_MCR, ua.mcr);
            }
            if (ua.flow & 1) {
                ua.urgent = UA_XON;
                ua_kick();
            }
        }
        UA_STI();
    }
    return done;
}

static u16 ua_waiting(void)
{
    u16 n;

    UA_CLI();
    n = (u16)(ua.tin >= ua.tout ? ua.tin - ua.tout
                                : ua.tin + ua.tsize - ua.tout);
    UA_STI();
    return n;
}

static u16 ua_write(const u8 *buf, u16 n)
{
    u16 room = (u16)(ua.tsize - 1 - ua_waiting()), k;

    n = GUS_MIN(n, room);
    for (k = 0; k < n; k++) {
        ua.tx[ua.tin] = buf[k];
        ua.tin = (u16)(ua.tin + 1 == ua.tsize ? 0 : ua.tin + 1);
    }
    if (n > 0) {
        UA_CLI();
        ua_kick();
        UA_STI();
    }
    return n;
}

static void ua_end(void)
{
    UA_CLI();
    UA_OUT(ua.base + UA_IER, 0);
    UA_OUT(ua.base + UA_FCR, 0);
    UA_STI();
}

#endif /* UA_PROGRAM */
