/* t_lkser.c -- the serial layer (src/link/lkser.c) against itself over a line in
 * memory that damages, loses, adds, repeats and reorders bytes, stops, or dies, by a
 * seed (docs/phase3/server.md, 1.3 and 8.1). On the host also:
 *
 *     t_lkser measure              the figures of the document
 *     t_lkser random 1000000 7     so many random streams from seed 7 on
 *
 * What a stream carries at each place follows from its number, so that each
 * receiver knows what has to come next. A CRC of 16 bits cannot see everything:
 * the test remembers the packets that were really sent, and a stream in which the
 * layer accepted another one is counted apart (`forged`) and not as an error of
 * the layer. */
#include "gtest.h"
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "lkser.h"

#include <stdlib.h>

#ifdef GUS_HOST
#define STREAMS 100000L
#else
#define STREAMS 60L
#endif

static u32 seed = 1;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

/* ================= the line ================= */

#define PIPE 2048
#define GENUINE 128

typedef struct Way {            /* one direction */
    u8 b[PIPE];                 /* taken and not yet on the other side */
    u16 n, room;
    u32 rest;                   /* of a byte, in bits * 1000 */
    u32 count;                  /* bytes that have gone over it */
    u32 stop, resume;           /* it holds its bytes from .. to */
    u32 cut, mend;              /* it loses them from .. to */
    u16 hurt, lose, add, burst, twice, swap;    /* one in so many; 0 never */
    u32 single;                 /* one fault: at this byte (+1) */
    u8 what, value;             /* 'x' damage, 'l' loss, 'i' insertion */
    u32 genuine[GENUINE];       /* packets that were sent */
    u8 gat;
    u32 out, in;                /* hash of the packet that is going, coming */
    u16 inlen;
} Way;

typedef struct End {
    LkSer s;
    u8 q[1024];
    u16 qsize;
    u32 total, sent, got;       /* of the stream: to send, given, received */
    u16 piece;                  /* most that is given at once */
    u16 ups, downs, deads;
    u32 acked, acked_at;        /* so much is acknowledged; since when */
    u8 idle;
    u8 grain;                   /* its clock goes on by so many ms at a time */
    u8 deaf;                    /* its program does nothing */
    u8 wrong;
} End;

static End e[2];                /* 0 the client */
static Way w[2];                /* w[i]: from e[i] */
static u32 now, baud;
static u32 forged, slow;
static u8 stepms;

static u32 clock_of(const End *x)
{
    return x->grain ? now - now % x->grain : now;
}

static u8 stream(u32 tag, int dir, u32 at)
{
    u32 v = (at + tag * 7 + (u32)dir * 91) * 2654435761UL;

    return (u8)(v >> 24);
}

static u32 mix(u32 h, u8 c)
{
    return (h ^ c) * 16777619UL;
}

/* The layer does not see these outside an escape. */
static int is_flow(u8 c)
{
    return c == 0x11 || c == 0x13 || c == 0x91 || c == 0x93;
}

static int put(Way *y, const u8 *p, u16 n)
{
    u16 i;

    n = (u16)GUS_MIN(n, y->room - GUS_MIN(y->n, y->room));
    for (i = 0; i < n; i++) {
        if (p[i] == 0x7E) {
            y->genuine[y->gat++ % GENUINE] = y->out;
            y->out = 2166136261UL;
        } else {
            y->out = mix(y->out, p[i]);
        }
    }
    memcpy(y->b + y->n, p, n);
    y->n = (u16)(y->n + n);
    return n;
}

static void got_data(End *x, int from)
{
    u16 i;

    for (i = 0; i < x->s.len; i++)
        if (x->s.data[i] != stream(x->s.tag, from, x->got++))
            x->wrong = 1;
}

static void events(int i, int ev)
{
    End *x = &e[i];

    if (ev & (LKS_DOWN | LKS_DEAD)) {
        x->got = x->sent = 0;
        x->idle = 1;
    }
    x->downs = (u16)(x->downs + ((ev & LKS_DOWN) != 0));
    x->deads = (u16)(x->deads + ((ev & LKS_DEAD) != 0));
    if (ev & LKS_UP) {
        x->ups++;
        x->got = x->sent = 0;
        x->acked_at = now;
        x->idle = 1;
    }
    if (ev & LKS_DATA)
        got_data(x, !i);
}

/* Bytes come to end i. */
static void arrive(int i, const u8 *p, u16 n)
{
    Way *y = &w[!i];
    LkSer *s = &e[i].s;
    u16 at = 0, k, j, used, all;
    u32 bad;
    int known;

    while (at < n) {
        for (k = at; k < n && p[k] != 0x7E; k++)
            if (!is_flow(p[k])) {
                y->in = mix(y->in, p[k]);
                y->inlen = (u16)(y->inlen + (p[k] != 0x7D));
            }
        k = (u16)(k + (k < n));
        all = (u16)(k - at);
        bad = s->bad;
        while (all > 0) {
            events(i, lks_in(s, clock_of(&e[i]), p + at, all, &used));
            at = (u16)(at + used);
            all = (u16)(all - used);
        }
        if (p[at - 1] != 0x7E)
            continue;
        if (y->inlen >= 4 && s->bad == bad) {
            for (known = 0, j = 0; j < GENUINE && !known; j++)
                known = y->genuine[j] == y->in;
            forged += !known;
        }
        y->in = 2166136261UL;
        y->inlen = 0;
    }
}

static int one_in(u16 n)
{
    return n != 0 && rnd(n) == 0;
}

/* What the line does to n bytes: out has room for 3 times as many, and 40. */
static u16 spoil(Way *y, const u8 *p, u16 n, u8 *out)
{
    u16 i, k, m = 0;
    u8 c, t;

    for (i = 0; i < n; i++, y->count++) {
        if (now - y->cut < y->mend - y->cut)
            continue;
        c = p[i];
        if (y->single == y->count + 1) {
            if (y->what == 'l')
                continue;
            if (y->what == 'i')
                out[m++] = y->value;
            else
                c ^= y->value;
        }
        if (one_in(y->lose))
            continue;
        if (one_in(y->hurt))
            c = (u8)(c ^ (1 + rnd(255)));
        if (one_in(y->add))
            out[m++] = (u8)rnd(256);
        out[m++] = c;
    }
    if (m > 0 && one_in(y->burst)) {
        k = rnd(m);
        for (i = (u16)(1 + rnd(40)); i > 0 && k < m; i--)
            out[k++] = (u8)rnd(256);
    }
    if (m > 1 && one_in(y->swap))
        for (k = (u16)(m / 2), i = 0; i < k; i++) {
            t = out[i];
            out[i] = out[i + k];
            out[i + k] = t;
        }
    if (m > 0 && one_in(y->twice)) {
        k = (u16)(1 + rnd(GUS_MIN(m, 40)));
        memcpy(out + m, out + m - k, k);
        m = (u16)(m + k);
    }
    return m;
}

static u8 spoilt[3 * 256 + 64];

/* Time goes on by ms: the line carries what it can in that time. */
static void carry(int i, u16 ms)
{
    Way *y = &w[i];
    u32 can = y->rest + ms * baud;
    u16 n, k;

    if (now - y->stop < y->resume - y->stop)
        return;
    if (y->n == 0) {
        y->rest = 0;
        return;
    }
    n = (u16)GUS_MIN(can / 10000, y->n);
    y->rest = n == y->n ? 0 : can - n * 10000UL;
    while (n > 0) {
        k = GUS_MIN(n, 256);
        arrive(!i, spoilt, spoil(y, y->b, k, spoilt));
        y->n = (u16)(y->n - k);
        memmove(y->b, y->b + k, y->n);
        n = (u16)(n - k);
    }
}

/* One turn of the loop of end i. */
static void turn(int i)
{
    End *x = &e[i];
    const u8 *p;
    u8 t[64];
    u16 n, k, full;
    u32 acked;

    if (x->deaf)
        return;
    events(i, lks_tick(&x->s, clock_of(x)));
    while (x->sent < x->total) {
        n = (u16)GUS_MIN(x->total - x->sent, x->piece);
        n = GUS_MIN(n, 64);
        for (k = 0; k < n; k++)
            t[k] = stream(x->s.tag, i, x->sent + k);
        k = lks_send(&x->s, t, n);
        x->sent += k;
        if (k < n)
            break;
    }
    while ((n = lks_out(&x->s, clock_of(x), &p)) > 0) {
        k = (u16)put(&w[i], p, n);
        lks_took(&x->s, clock_of(x), k);
        if (k < n)
            break;
    }
    /* Dead within the time of the design: 10 times the wait and a window. */
    acked = x->sent - lks_queued(&x->s);
    if (lks_queued(&x->s) == 0 || acked != x->acked || x->idle)
        x->acked_at = now;
    x->idle = lks_queued(&x->s) == 0;
    x->acked = acked;
    full = (u16)((x->s.max + 6) * 10000UL / baud);
    if (now - x->acked_at > 10UL * (x->s.wait + 5 * full + 2 * stepms) +
            w[i].resume - w[i].stop)
        slow++;
}

static void step(void)
{
    u32 t = stepms, a, b;

    if (w[0].n == 0 && w[1].n == 0) {
        a = lks_next(&e[0].s, now);
        b = lks_next(&e[1].s, now);
        t = GUS_MIN(a, b);
        t = GUS_MIN(t, 1000);
        t = GUS_MAX(t, stepms);
    }
    now += t;
    carry(0, (u16)t);
    carry(1, (u16)t);
    turn(0);
    turn(1);
}

static u32 tags = 100;

static void start_line(u32 speed, u16 qsize, u16 room)
{
    int i;

    memset(w, 0, sizeof w);
    baud = speed;
    stepms = (u8)(speed < 2400 ? 20 : 5);
    for (i = 0; i < 2; i++) {
        End *x = &e[i];

        x->total = x->sent = x->got = 0;
        x->ups = x->downs = x->deads = 0;
        x->idle = 1;
        x->deaf = x->wrong = x->grain = 0;
        x->piece = 1024;
        x->qsize = qsize;
        x->acked_at = now;
        w[i].room = room;
        w[i].in = w[i].out = 2166136261UL;
        lks_init(&x->s, speed, i, x->q, qsize);
    }
    lks_start(&e[0].s, now, ++tags);
}

/* Both have everything, and know it. */
static int finished(void)
{
    return e[0].ups > 0 && e[1].ups > 0 && e[0].got == e[1].total &&
        e[1].got == e[0].total && e[0].sent == e[0].total &&
        e[1].sent == e[1].total && e[0].s.qused == 0 && e[1].s.qused == 0;
}

static int run(u32 ms)
{
    const u32 t0 = now;

    while (now - t0 < ms && !finished())
        step();
    return finished();
}

static void up(void)
{
    const u32 t0 = now;

    while (now - t0 < 1500 && !(e[0].ups && e[1].ups))
        step();
    CHECK(e[0].ups == 1 && e[1].ups == 1);
}

static void none_wrong(void)
{
    CHECK_EQ(e[0].wrong, 0);
    CHECK_EQ(e[1].wrong, 0);
    CHECK_EQ(slow, 0);
}

/* ================= the format ================= */

/* A second writer of packets, straight from the document. */
static u16 wrap(u8 *out, u8 ctl, u8 ack, const u8 *data, u16 n)
{
    static u8 t[2 + LKS_DATA_MAX + 2];
    u16 i, m = 0;

    t[0] = ctl;
    t[1] = ack;
    memcpy(t + 2, data, n);
    gus_put16(t + 2 + n, (u16)(gus_crc16(0xFFFF, t, (u16)(n + 2)) ^ 0xFFFF));
    out[m++] = 0x7E;
    for (i = 0; i < n + 4; i++)
        if (t[i] == 0x7E || t[i] == 0x7D || is_flow(t[i])) {
            out[m++] = 0x7D;
            out[m++] = (u8)(t[i] ^ 0x20);
        } else {
            out[m++] = t[i];
        }
    out[m++] = 0x7E;
    return m;
}

static u8 wire[700], wire2[700];
static const u8 tag7[4] = { 0, 0, 0x7E, 7 };
static LkSer one;
static u8 oneq[1024];

/* All that the layer wants to send now. */
static u16 drain(LkSer *s, u32 t, u8 *out)
{
    const u8 *p;
    u16 n, m = 0;

    while ((n = lks_out(s, t, &p)) > 0) {
        memcpy(out + m, p, n);
        m = (u16)(m + n);
        lks_took(s, t, n);
    }
    return m;
}

/* A server with an open stream, called with tag7. */
static void open_one(u32 speed)
{
    u16 n, used;

    lks_init(&one, speed, 1, oneq, sizeof oneq);
    n = wrap(wire, 0xC0, 0, tag7, 4);
    CHECK_EQ(lks_in(&one, 1000, wire, n, &used), 0);
    n = drain(&one, 1000, wire2);
    CHECK_EQ(n, wrap(wire, 0xC1, 0, tag7, 4));
    CHECK_MEM(wire, wire2, n);
    n = wrap(wire, 0x40, 0, tag7, 0);
    CHECK_EQ(lks_in(&one, 1100, wire, n, &used), LKS_UP);
}

static void test_format(void)
{
    u8 all[256];
    u16 i, n, k, used;
    int ev;

    for (i = 0; i < 256; i++)
        all[i] = (u8)i;
    open_one(19200);
    CHECK_EQ(lks_send(&one, all, 256), 256);
    n = drain(&one, 2000, wire2);
    CHECK_EQ(n, wrap(wire, 0, 0, all, 256));
    CHECK_MEM(wire, wire2, n);
    for (i = 0; i < n; i++)
        CHECK(!is_flow(wire2[i]));
    /* Each byte value comes back, and flow control that the line puts anywhere
     * between the bytes changes nothing. */
    n = wrap(wire, 0, 1, all, 256);
    for (i = k = 0; i < n; i++) {
        wire2[k++] = wire[i];
        if (i % 7 == 0)
            wire2[k++] = (u8)(i % 2 ? 0x11 : 0x13);
    }
    ev = lks_in(&one, 2300, wire2, k, &used);
    CHECK_EQ(ev, LKS_DATA);
    CHECK_EQ(one.len, 256);
    CHECK_MEM(one.data, all, 256);
    CHECK_EQ(lks_queued(&one), 0);
    /* Alone it is acknowledged after 200 ms, a second one at once. */
    CHECK_EQ(drain(&one, 2300, wire2), 0);
    CHECK_EQ(lks_next(&one, 2300), 200);
    n = drain(&one, 2500, wire2);
    CHECK_EQ(n, wrap(wire, 0x40, 1, tag7, 0));
    CHECK_MEM(wire, wire2, n);
    n = wrap(wire, 1, 1, all, 3);
    CHECK_EQ(lks_in(&one, 3000, wire, n, &used), LKS_DATA);
    n = wrap(wire, 2, 1, all, 3);
    CHECK_EQ(lks_in(&one, 3000, wire, n, &used), LKS_DATA);
    CHECK_EQ(lks_next(&one, 3000), 0);
    n = drain(&one, 3000, wire2);
    CHECK_EQ(n, wrap(wire, 0x40, 3, tag7, 0));
    CHECK_MEM(wire, wire2, n);
    /* Out of turn: REJECT once, also if more of them come. */
    n = wrap(wire, 4, 1, all, 3);
    CHECK_EQ(lks_in(&one, 4000, wire, n, &used), 0);
    n = drain(&one, 4000, wire2);
    CHECK_EQ(n, wrap(wire, 0x80, 3, tag7, 0));
    CHECK_MEM(wire, wire2, n);
    n = wrap(wire, 5, 1, all, 3);
    CHECK_EQ(lks_in(&one, 4100, wire, n, &used), 0);
    CHECK_EQ(drain(&one, 4100, wire2), 0);
    /* But once more if all came again and it was missing, or damaged, again. */
    n = wrap(wire, 3, 1, all, 3);
    wire[3] ^= 1;
    CHECK_EQ(lks_in(&one, 4150, wire, n, &used), 0);
    CHECK_EQ(drain(&one, 4150, wire2), 0);
    CHECK_EQ(one.bad, 1);
    n = wrap(wire, 4, 1, all, 3);
    CHECK_EQ(lks_in(&one, 4150, wire, n, &used), 0);
    n = drain(&one, 4150, wire2);
    CHECK_EQ(n, wrap(wire, 0x80, 3, tag7, 0));
    /* Twice: acknowledged, not delivered. */
    n = wrap(wire, 2, 1, all, 3);
    CHECK_EQ(lks_in(&one, 4200, wire, n, &used), 0);
    n = drain(&one, 4200, wire2);
    CHECK_EQ(n, wrap(wire, 0x40, 3, tag7, 0));
    /* Kinds that nobody knows yet are passed over. */
    n = wrap(wire, 0xE5, 1, all, 3);
    CHECK_EQ(lks_in(&one, 4300, wire, n, &used), 0);
    CHECK_EQ(drain(&one, 4300, wire2), 0);
    CHECK_EQ(one.bad, 1);
    /* The same call again, late: the stream goes on. */
    n = wrap(wire, 0xC0, 0, tag7, 4);
    CHECK_EQ(lks_in(&one, 4400, wire, n, &used), 0);
    n = wrap(wire, 3, 1, all, 3);
    CHECK_EQ(lks_in(&one, 4400, wire, n, &used), LKS_DATA);
    /* An acknowledgement of what was never sent, or long ago, counts nothing. */
    CHECK_EQ(lks_send(&one, all, 9), 9);
    (void)drain(&one, 4400, wire2);
    n = wrap(wire, 0x40, 3, tag7, 0);
    CHECK_EQ(lks_in(&one, 4450, wire, n, &used), 0);
    n = wrap(wire, 0x40, 0, tag7, 0);
    CHECK_EQ(lks_in(&one, 4450, wire, n, &used), 0);
    CHECK_EQ(lks_queued(&one), 9);
    n = wrap(wire, 0x40, 2, tag7, 0);
    CHECK_EQ(lks_in(&one, 4450, wire, n, &used), 0);
    CHECK_EQ(lks_queued(&one), 0);
}

/* A zero behind a packet, and a zero lost at its end, are what an unturned CRC
 * does not see. */
static void test_zero(void)
{
    u8 d[2];
    u16 i, n, used, hits = 0;

    open_one(9600);
    for (i = 0; i < 2048; i++) {
        gus_put16(d, i);
        n = wrap(wire, 0, 0, d, 2);
        wire[n - 1] = 0;
        wire[n] = 0x7E;
        CHECK_EQ(lks_in(&one, 2000, wire, (u16)(n + 1), &used), 0);
        if (wire[n - 2] == 0) {
            hits++;
            wire[n - 2] = 0x7E;
            CHECK_EQ(lks_in(&one, 2000, wire, (u16)(n - 1), &used), 0);
        }
    }
    CHECK(hits > 0);
}

/* Seven bits, or a parity bit: no packet is right, so no link comes up, and the
 * client says so after 30 s. */
static void test_seven_bits(void)
{
    u16 i, n, used;
    u32 t;

    lks_init(&one, 9600, 1, oneq, sizeof oneq);
    n = wrap(wire, 0xC0, 0, tag7, 4);
    for (i = 0; i < n; i++)
        wire[i] &= 0x7F;
    CHECK_EQ(lks_in(&one, 0, wire, n, &used), 0);
    CHECK_EQ(lks_next(&one, 0), 0xFFFFFFFFUL);
    CHECK_EQ(one.bad, 1);

    lks_init(&one, 9600, 0, oneq, sizeof oneq);
    lks_start(&one, 50, 99);
    for (n = 0, t = 50; t < 30050; t += 10) {
        CHECK_EQ(lks_tick(&one, t), 0);
        i = drain(&one, t, wire);
        n = (u16)(n + (i > 0));
        /* A line that gives back what it gets is no server. */
        if (i > 0)
            CHECK_EQ(lks_in(&one, t, wire, i, &used), 0);
    }
    CHECK_EQ(n, 30);
    CHECK_EQ(lks_tick(&one, 30050), LKS_DEAD);
    CHECK_EQ(lks_next(&one, 30050), 0xFFFFFFFFUL);
}

/* ================= a line ================= */

static void test_perfect(void)
{
    /* The clock: it wraps on the way, and has gone for 25 or 40 days. */
    static const u32 clocks[6] = { 0xFFFFF000UL, 0x7FFFF800UL, 0x80000010UL,
                                   0xCE000000UL, 0, 1000 };
    static const u32 speeds[6] = { 300, 1200, 2400, 9600, 38400, 115200 };
    int i;

    for (i = 0; i < 6; i++) {
        now = clocks[i];
        start_line(speeds[i], (u16)(i % 2 ? 1024 : 300), 128);
        up();
        e[0].total = speeds[i] < 2400 ? 500 : 3000;
        e[1].total = 700;
        CHECK(run(200000));
        CHECK_EQ(e[0].s.again + e[1].s.again, 0);
        CHECK_EQ(e[0].s.bad + e[1].s.bad, 0);
        none_wrong();
    }
}

/* Single characters, both ways at once, in queues hardly larger than they. */
static void test_small(void)
{
    start_line(9600, 24, 40);
    up();
    e[0].piece = e[1].piece = 5;
    e[0].total = e[1].total = 1500;
    CHECK(run(100000));
    CHECK_EQ(e[0].s.again + e[1].s.again, 0);
    none_wrong();
}

/* One byte in a hundred is damaged: with full packets such a line is dead after 2 KB
 * at most. */
static void test_bad_line(void)
{
    int i;

    for (i = 0; i < 2; i++) {
        seed = 5 + i;
        start_line(9600, 1024, 128);
        up();
        w[0].hurt = w[1].hurt = 100;
        e[0].total = 5000;
        CHECK(run(200000));
        CHECK_EQ(e[0].deads + e[1].deads, 0);
        none_wrong();
    }
}

/* A PC, whose clock ticks 18 times a second, and letters typed one after the
 * other. Returns how many packets were sent again for nothing. */
static u32 typed(u32 bits, int letters)
{
    int i;
    u32 t0;

    now += 55 - now % 55;
    start_line(bits, 1024, 128);
    e[0].grain = 55;
    up();
    for (i = 0; i < letters; i++) {
        e[i % 2].total += 20;
        for (t0 = now; now - t0 < 450;)
            step();
    }
    CHECK(run(5000));
    none_wrong();
    return e[0].s.again + e[1].s.again;
}

static void test_typed(void)
{
    CHECK_EQ(typed(2400, 20), 0);
    CHECK_EQ(typed(9600, 20), 0);
}

/* One byte damaged in every way, lost, or any other put before it, at each place of
 * a few packets and their acknowledgements. */
static void test_single(void)
{
    static LkSer s0[2];
    static u32 at0[2];
    const u32 forged0 = forged;
    u32 t0, len[2], runs = 0, again = 0;
    int dir, v, op;
    u32 at;
#ifdef GUS_HOST
    const int vstep = 1;
    const u32 astep = 1;
#else
    const int vstep = 85;
    const u32 astep = 7;
#endif

    start_line(9600, 200, 1024);
    up();
    t0 = now;
    for (dir = 0; dir < 2; dir++) {
        s0[dir] = e[dir].s;
        at0[dir] = w[dir].count;
        e[dir].total = dir ? 30 : 75;
        e[dir].piece = 25;
    }
    CHECK(run(3000));
    for (dir = 0; dir < 2; dir++)
        len[dir] = w[dir].count - at0[dir];
    for (dir = 0; dir < 2; dir++)
        for (at = 0; at < len[dir]; at += astep)
            for (op = 0; op < 3; op++)
                for (v = op == 0; v < 256; v += vstep) {
                    for (now = t0; op != 1 || v == 0;) {
                        int i;

                        for (i = 0; i < 2; i++) {
                            e[i].s = s0[i];
                            e[i].sent = e[i].got = 0;
                            e[i].idle = 1;
                            e[i].acked_at = now;
                            e[i].wrong = 0;
                            e[i].deads = 0;
                            w[i].n = w[i].inlen = 0;
                            w[i].rest = 0;
                            w[i].in = w[i].out = 2166136261UL;
                            w[i].count = at0[i];
                            w[i].single = 0;
                        }
                        w[dir].single = at0[dir] + at + 1;
                        w[dir].what = (u8)"xli"[op];
                        w[dir].value = (u8)v;
                        runs++;
                        if (!run(20000) || e[0].wrong || e[1].wrong) {
                            if (forged == forged0) {
                                printf("dir %d at %ld op %d value %d\n", dir,
                                       (long)at, op, v);
                                CHECK(0);
                            }
                        }
                        again += now - t0 > 1500;
                        break;
                    }
                }
    CHECK_EQ(slow, 0);
    CHECK(forged - forged0 <= runs / 20000);
    printf("single faults: %ld runs, %ld forged, %ld took over 1.5 s\n",
           (long)runs, (long)(forged - forged0), (long)again);
}

static void test_dead(void)
{
    static const u32 speeds[4] = { 300, 2400, 9600, 115200 };
    u32 t0, t;
    int i;

    for (i = 0; i < 4; i++) {
        start_line(speeds[i], 1024, 1024);
        up();
        /* A cable is pulled: nothing arrives. */
        w[0].cut = w[1].cut = now;
        w[0].mend = w[1].mend = now + 1000000UL;
        e[0].total = 20;
        t0 = now;
        turn(0);
        while (e[0].deads == 0 && now - t0 < 200000)
            step();
        t = now - t0;
        CHECK_EQ(e[0].deads, 1);
        CHECK(t >= 10UL * e[0].s.wait);
        CHECK(t <= 10 * (e[0].s.wait + 30 * 10000UL / baud) + 300);
        CHECK_EQ(e[0].s.again, 9);
        CHECK(t >= 6000);
        if (speeds[i] >= 9600)
            CHECK(t < 7000);
        /* It is mended; the client calls again, and both begin anew. */
        w[0].mend = w[1].mend = now;
        e[1].total = 50;
        lks_start(&e[0].s, now, ++tags);
        CHECK(run(30000));
        CHECK_EQ(e[1].downs, 1);
        CHECK_EQ(e[1].ups, 2);
        none_wrong();
    }
    /* A line that does not take anything is as dead. */
    start_line(9600, 1024, 1024);
    up();
    w[0].room = 0;
    e[0].total = 20;
    t0 = now;
    turn(0);
    while (e[0].deads == 0 && now - t0 < 20000)
        step();
    CHECK_EQ(e[0].deads, 1);
    CHECK(now - t0 < 7000);
}

/* It stops and goes on: what it held comes all at once, or is lost. Each time of
 * the layer is passed: 200 ms, the wait, a second, the end. */
static void test_pause(void)
{
    static const u16 pauses[6] = { 150, 250, 700, 1300, 5000, 9000 };
    int i, k, lost;

    for (lost = 0; lost < 2; lost++)
        for (i = 0; i < 6; i++)
            for (k = 0; k < 4; k++) {
                const u32 t0 = now;

                start_line(9600, 700, 1024);
                if (k > 0)
                    up();
                e[0].total = 900;
                e[1].total = 400;
                while (now - t0 < 300UL * k)
                    step();
                if (lost) {
                    w[0].cut = w[1].cut = now;
                    w[0].mend = w[1].mend = now + pauses[i];
                } else {
                    w[0].stop = w[1].stop = now;
                    w[0].resume = w[1].resume = now + pauses[i];
                }
                CHECK(run(60000) || (pauses[i] > 6000 && e[0].deads + e[1].deads));
                none_wrong();
            }
}

/* A program that is away for a while, such as a server that loads a document. */
static void test_deaf(void)
{
    u32 t0;
    int i;

    for (i = 0; i < 2; i++) {
        start_line(i ? 115200UL : 9600, 1024, 1024);
        up();
        e[0].total = 2000;
        e[1].deaf = 1;
        t0 = now;
        while (now - t0 < 5000)
            step();
        e[1].deaf = 0;
        CHECK(run(60000));
        CHECK_EQ(e[0].deads, 0);
        none_wrong();
    }
}

/* Either side is started again in the middle, with bytes of the old stream on the
 * line; the client also several times, and while it calls. */
static void test_restart(void)
{
    int i, k;
    u32 t0;

    for (i = 0; i < 24; i++) {
        start_line(i % 2 ? 9600 : 1200, 700, 1024);
        e[0].total = 800;
        e[1].total = 600;
        for (k = 0; k <= i % 3; k++) {
            t0 = now;
            while (now - t0 < 97UL * i)
                step();
            e[0].got = e[0].sent = 0;
            e[0].idle = 1;
            lks_start(&e[0].s, now, ++tags);
        }
        CHECK(run(60000));
        CHECK_EQ(e[0].deads + e[1].deads, 0);
        none_wrong();
    }
    /* The server: the client finds out, and calls. */
    start_line(9600, 700, 1024);
    up();
    e[0].total = 3000;
    e[1].total = 100;
    for (i = 0; i < 100; i++)
        step();
    lks_init(&e[1].s, 9600, 1, e[1].q, e[1].qsize);
    e[1].got = e[1].sent = 0;
    e[1].ups = 0;
    t0 = now;
    while (e[0].deads == 0 && now - t0 < 10000)
        step();
    CHECK_EQ(e[0].deads, 1);
    lks_start(&e[0].s, now, ++tags);
    CHECK(run(60000));
    CHECK_EQ(e[1].ups, 1);
    none_wrong();
}

/* The answers to a client's first calls come late, and all at once: one call is one
 * stream. */
static void test_late_answer(void)
{
    int i;

    for (i = 0; i < 2; i++) {
        start_line(9600, 700, 1024);
        w[i].stop = now;
        w[i].resume = now + 9500;
        e[0].total = e[1].total = 400;
        CHECK(run(30000));
        CHECK_EQ(e[0].ups, 1);
        CHECK_EQ(e[1].ups, 1);
        CHECK_EQ(e[0].downs + e[1].downs + e[0].deads + e[1].deads, 0);
        none_wrong();
    }
}

/* ================= random streams ================= */

static u32 n_dead, n_forged, n_bad, n_again, n_bytes;

static u16 often(u16 least)
{
    return (u16)(rnd(3) ? 0 : least + rnd(3000));
}

static void one_stream(u32 no)
{
    static const u32 speeds[8] = { 300, 1200, 2400, 9600, 9600, 19200, 38400,
                                   115200 };
    const u32 forged0 = forged, slow0 = slow;
    u32 t0;
    int i, again;

    seed = no * 2246822519UL + 77;
    start_line(speeds[rnd(8)], (u16)(20 + rnd(1000)), (u16)(20 + rnd(1000)));
    for (i = 0; i < 2; i++) {
        e[i].total = rnd(4) ? rnd(300) : rnd(3000);
        e[i].piece = (u16)(1 + rnd(rnd(2) ? 64 : 1000));
        w[i].hurt = often(60);
        w[i].lose = often(60);
        w[i].add = often(60);
        w[i].burst = often(20);
        w[i].twice = often(20);
        w[i].swap = often(20);
        if (rnd(4) == 0) {
            w[i].stop = now + rnd(4000);
            w[i].resume = w[i].stop + rnd(9000);
        }
        if (rnd(4) == 0) {
            w[i].cut = now + rnd(4000);
            w[i].mend = w[i].cut + rnd(9000);
        }
    }
    again = rnd(8) == 0;
    t0 = now;
    while (!finished() && now - t0 < 3000000UL) {
        step();
        if (e[0].deads + e[1].deads || e[0].wrong || e[1].wrong)
            break;
        if (again && rnd(200) == 0) {
            again = 0;
            e[0].got = e[0].sent = 0;
            e[0].idle = 1;
            lks_start(&e[0].s, now, ++tags);
        }
    }
    n_bad += e[0].s.bad + e[1].s.bad;
    n_again += e[0].s.again + e[1].s.again;
    n_bytes += w[0].count + w[1].count;
    if (forged != forged0) {
        n_forged++;
        slow = slow0;
        return;
    }
    if (e[0].deads + e[1].deads)
        n_dead++;
    else if (!finished())
        CHECK(0);
    if (e[0].wrong || e[1].wrong || slow != slow0) {
        printf("stream %ld: wrong %d %d, slow %ld\n", (long)no, e[0].wrong,
               e[1].wrong, (long)(slow - slow0));
        CHECK(0);
    }
    gt_checks++;
}

static void random_streams(u32 from, u32 n)
{
    u32 i;

    n_dead = n_forged = n_bad = n_again = n_bytes = 0;
    for (i = 0; i < n && gt_fails < 10; i++)
        one_stream(from + i);
    printf("random: %ld streams, %ld bytes, %ld bad packets, %ld sent again; "
           "%ld dead, %ld with a forged packet\n", (long)n, (long)n_bytes,
           (long)n_bad, (long)n_again, (long)n_dead, (long)n_forged);
}

static void test_random(void)
{
    random_streams(1, STREAMS);
    /* One in 65,536 damaged packets is expected to pass. */
    CHECK(n_forged <= 2 + n_bad / 16384);
    CHECK(n_dead < STREAMS / 4);
}

/* ================= figures ================= */

/* Bytes a second of the stream from the client, the mean of ten lines. */
static void speed(u32 bits, u16 hurt, int both, int fixed)
{
    u32 t0, c0, ms = 0, got = 0, wired = 0, again = 0;
    int k, dead = 0;

    for (k = 0; k < 10; k++) {
        seed = 1000 + k;
        start_line(bits, 1024, 128);
        up();
        stepms = 2;
        w[0].hurt = w[1].hurt = hurt;
        e[0].total = 200000UL;
        e[1].total = both ? 200000UL : 0;
        t0 = now;
        c0 = w[0].count;
        while (e[1].got < 50000UL && e[0].deads + e[1].deads == 0) {
            if (fixed)
                e[0].s.cut = e[1].s.cut = e[0].s.max;
            got -= e[1].got;
            step();
            got += e[1].got;
            if (e[1].deads)
                break;
        }
        ms += now - t0;
        wired += w[0].count - c0;
        again += e[0].s.again;
        dead += e[0].deads + e[1].deads > 0;
    }
    printf("%6ld bits/s, 1 in %5d damaged, %s%s: %ld bytes a second, %ld on "
           "the line for 1000, %ld packets again, %d of 10 lines dead, after "
           "%ld bytes\n", (long)bits, hurt, both ? "both ways" : "one way",
           fixed ? ", full packets" : "", (long)(got * 1000.0 / ms),
           (long)(wired * 1000.0 / got), (long)again, dead,
           (long)(dead ? got / dead : 0));
}

/* What one message of n bytes costs when it goes alone: itself, and its
 * acknowledgement. */
static void cost(u16 n, int text)
{
    u32 all = 0, acks = 0;
    u16 i, k, used;
    u8 t[256], c[8];

    for (k = 0; k < 6400; k++) {
        if (k % 64 == 0) {
            open_one(9600);
        }
        for (i = 0; i < n; i++)
            t[i] = (u8)(text && i > 9 ? 'a' + rnd(26) : rnd(256));
        lks_send(&one, t, n);
        all += drain(&one, 2000 + 1000UL * (k % 64), wire2);
        gus_put16(c, k);
        i = wrap(wire, (u8)(k % 64), (u8)((k + 1) % 64), c, 2);
        CHECK_EQ(lks_in(&one, 2500 + 1000UL * (k % 64), wire, i, &used), LKS_DATA);
        acks += drain(&one, 2700 + 1000UL * (k % 64), wire2);
    }
    printf("message of %3d bytes (%s): %ld.%02ld bytes more; an ACK alone "
           "%ld.%02ld\n", n, text ? "text" : "any", (long)(all / 6400 - n),
           (long)(all % 6400 / 64), (long)(acks / 6400), (long)(acks % 6400 / 64));
}

static void measure(void)
{
    static const u16 sizes[8] = { 7, 19, 20, 28, 33, 48, 60, 128 };
    int i;

    printf("LkSer: %d bytes\n", (int)sizeof(LkSer));
    for (i = 0; i < 8; i++) {
        cost(sizes[i], 1);
        cost(sizes[i], 0);
    }
    for (i = 0; i < 2; i++) {
        speed(9600, 0, i, 0);
        speed(9600, 10000, i, 0);
        speed(9600, 1000, i, 0);
        speed(9600, 100, i, 0);
        speed(9600, 1000, i, 1);
        speed(9600, 100, i, 1);
    }
    for (i = 0; i < 5; i++)
        printf("typing at %ld bits/s, one clock of 55 ms: %ld of 1000 sent "
               "again\n", (long)(7200L << i), (long)typed(7200L << i, 1000));
    speed(2400, 0, 0, 0);
    speed(38400, 0, 0, 0);
    speed(115200, 0, 0, 0);
    speed(115200, 0, 1, 0);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
#ifdef GUS_HOST
    if (argc > 1 && strcmp(argv[1], "measure") == 0) {
        measure();
        return GT_END();
    }
    if (argc > 3 && strcmp(argv[1], "random") == 0) {
        random_streams((u32)atol(argv[3]), (u32)atol(argv[2]));
        return GT_END();
    }
#endif
    (void)measure;
    GT_RUN(test_format);
    GT_RUN(test_zero);
    GT_RUN(test_seven_bits);
    GT_RUN(test_perfect);
    GT_RUN(test_small);
    GT_RUN(test_typed);
    GT_RUN(test_bad_line);
    GT_RUN(test_single);
    GT_RUN(test_dead);
    GT_RUN(test_pause);
    GT_RUN(test_deaf);
    GT_RUN(test_restart);
    GT_RUN(test_late_answer);
    GT_RUN(test_random);
    return GT_END();
}
