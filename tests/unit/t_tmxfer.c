/* t_tmxfer.c -- XMODEM and YMODEM: two of them talk to each other over a line
 * that spoils, loses and invents bytes, in simulated time. That others are
 * understood, too, is tried with recorded packets. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "tmxfer.h"
#include "gtest.h"

#define LINE 3000

typedef struct Wire {
    u8 b[LINE];
    u16 in, out;
} Wire;

typedef struct Side {
    Xm x;
    Wire *from, *to;
    int file;                   /* sending: the next one */
    int nfiles;
} Side;

static Wire a_to_b, b_to_a;
static Side snd, rcv;
static u32 now;
static u16 bad;                 /* one of this many bytes is spoilt */
static u16 spoilt;
static u32 seed = 99;
static u16 whole, broken;
static u32 got_time;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16) % n);
}

static u8 content(int file, u32 i)
{
    return (u8)(i * 7 + (i >> 8) * 13 + (u32)file * 31);
}

static u32 length(int file)
{
    static const u16 n[4] = { 5000, 0, 1024, 129 };

    return n[file & 3];
}

static i16 take(void *ctx, u8 *buf, u16 n)
{
    Wire *w = ((Side *)ctx)->from;
    u16 k = 0;

    while (k < n && w->out != w->in) {
        buf[k++] = w->b[w->out];
        w->out = (u16)((w->out + 1) % LINE);
    }
    return (i16)k;
}

static i16 give(void *ctx, const u8 *buf, u16 n)
{
    Wire *w = ((Side *)ctx)->to;
    u16 k, next, r;
    u8 c;

    n = GUS_MIN(n, 200);                /* only so much at once */
    for (k = 0; k < n; k++) {
        c = buf[k];
        if (bad && rnd(bad) == 0) {
            spoilt++;
            r = rnd(3);
            if (r == 0)
                continue;               /* lost */
            c = (u8)(c ^ (1 << rnd(8)));
        }
        next = (u16)((w->in + 1) % LINE);
        if (next == w->out)
            break;
        w->b[w->in] = c;
        w->in = next;
    }
    return (i16)k;
}

static u32 clock_of(void *ctx)
{
    (void)ctx;
    return now;
}

static OsFile next_file(void *ctx, char *name, u16 size, u32 *len, u32 *mtime)
{
    Side *s = (Side *)ctx;
    char path[20];

    if (s->file == s->nfiles)
        return GE_EOF;
    gus_fmt(path, sizeof path, "s%d.dat", s->file);
    gus_strlcpy(name, path, size);
    *len = length(s->file++);
    *mtime = 1700000000UL + (u32)s->file;
    return os_open(path, OS_RD);
}

static OsFile create(void *ctx, const char *name, u32 len)
{
    char path[70];

    (void)ctx;
    (void)len;
    gus_fmt(path, sizeof path, "r%s", *name ? name + 1 : "x.dat");
    return os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
}

static int done(void *ctx, OsFile f, int ok, u32 mtime)
{
    if (ctx == &rcv) {
        whole = (u16)(whole + (ok != 0));
        broken = (u16)(broken + (ok == 0));
        got_time = mtime;
    }
    return os_close(f);
}

static void make_files(void)
{
    char path[20];
    OsFile f;
    u32 i;
    int k;
    u8 c;

    for (k = 0; k < 4; k++) {
        gus_fmt(path, sizeof path, "s%d.dat", k);
        f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
        CHECK(f >= 0);
        for (i = 0; i < length(k); i++) {
            c = content(k, i);
            os_write(f, &c, 1);
        }
        os_close(f);
    }
}

/* 1 if the file that came is right; pad: XMODEM fills the last block up. */
static int arrived(const char *path, int k, u16 pad)
{
    OsFile f = os_open(path, OS_RD);
    u32 i, n = length(k);
    int ok = f >= 0;
    u8 c;

    for (i = 0; ok && i < n; i++)
        ok = os_read(f, &c, 1) == 1 && c == content(k, i);
    for (; ok && pad && i % pad; i++)
        ok = os_read(f, &c, 1) == 1 && c == 26;
    ok = ok && os_read(f, &c, 1) == 0;
    if (f >= 0)
        os_close(f);
    return ok;
}

/* Both sides until both have ended. *r1: the sender. */
static void talk(int sflags, int rflags, int nfiles, int *r1, int *r2)
{
    static const XmIo io = { NULL, take, give, clock_of, next_file, create,
                             done };
    XmIo mine = io;
    u32 t0 = now;

    a_to_b.in = a_to_b.out = b_to_a.in = b_to_a.out = 0;
    whole = broken = spoilt = 0;
    snd.from = rcv.to = &b_to_a;
    snd.to = rcv.from = &a_to_b;
    snd.file = 0;
    snd.nfiles = nfiles;
    mine.ctx = &snd;
    xm_start(&snd.x, sflags | XM_SEND, &mine);
    mine.ctx = &rcv;
    xm_start(&rcv.x, rflags, &mine);
    do {
        *r1 = xm_step(&snd.x);
        *r2 = xm_step(&rcv.x);
        now += 20;
    } while ((*r1 == GE_BUSY || *r2 == GE_BUSY) && now - t0 < 3600000UL);
}

static void test_clean(void)
{
    int a, b;

    bad = 0;
    talk(XM_YMODEM, XM_YMODEM, 4, &a, &b);
    CHECK_EQ(a, GE_OK);
    CHECK_EQ(b, GE_OK);
    CHECK_EQ(whole, 4);
    CHECK(arrived("r0.dat", 0, 0));
    CHECK(arrived("r1.dat", 1, 0));
    CHECK(arrived("r2.dat", 2, 0));
    CHECK(arrived("r3.dat", 3, 0));
    CHECK_EQ(got_time, 1700000004UL);
    CHECK_EQ(snd.x.errors, 0);
    talk(0, 0, 1, &a, &b);
    CHECK_EQ(a, GE_OK);
    CHECK_EQ(b, GE_OK);
    CHECK(arrived("rx.dat", 0, 128));
    talk(XM_1K, 0, 1, &a, &b);
    CHECK_EQ(a, GE_OK);
    CHECK_EQ(b, GE_OK);
    CHECK(arrived("rx.dat", 0, 128));
}

static void test_noise(void)
{
    int a, b, i, good = 0;

    bad = 2500;
    for (i = 0; i < 12; i++) {
        talk(i & 1 ? XM_YMODEM : 0, i & 1 ? XM_YMODEM : 0, i & 1 ? 4 : 1, &a,
             &b);
        CHECK(a != GE_BUSY && b != GE_BUSY);
        /* What says that it is whole must be. */
        if (b == GE_OK) {
            good++;
            CHECK(arrived(i & 1 ? "r0.dat" : "rx.dat", 0,
                          (u16)(i & 1 ? 0 : 128)));
            if (i & 1)
                CHECK(arrived("r3.dat", 3, 0));
        }
    }
    CHECK(good >= 10);
    bad = 0;
}

static void test_ends(void)
{
    int a, b;

    /* Nobody there: it gives up by itself. */
    snd.from = &b_to_a;
    a_to_b.in = a_to_b.out = b_to_a.in = b_to_a.out = 0;
    talk(XM_YMODEM, XM_YMODEM, 1, &a, &b);
    CHECK_EQ(whole, 1);

    /* The user cancels in the middle: the other side hears of it, and what
     * came is not taken for a file. */
    talk(XM_YMODEM, XM_YMODEM, 0, &a, &b);
    CHECK_EQ(a, GE_OK);
    CHECK_EQ(whole, 0);
    snd.file = 0;
    snd.nfiles = 1;
    {
        XmIo io = snd.x.io;
        int k;

        xm_start(&snd.x, XM_YMODEM | XM_SEND, &io);
        io.ctx = &rcv;
        xm_start(&rcv.x, XM_YMODEM, &io);
        for (k = 0; k < 40 && rcv.x.at < 2000; k++) {
            xm_step(&snd.x);
            xm_step(&rcv.x);
            now += 20;
        }
        CHECK(rcv.x.at >= 1000);
        xm_cancel(&rcv.x);
        CHECK_EQ(broken, 1);
        CHECK_EQ(xm_step(&rcv.x), GE_CANCEL);
        for (k = 0; k < 40 && (a = xm_step(&snd.x)) == GE_BUSY; k++)
            now += 20;
        CHECK_EQ(a, GE_CANCEL);

        /* Nobody answers. */
        a_to_b.in = a_to_b.out = b_to_a.in = b_to_a.out = 0;
        xm_start(&rcv.x, 0, &io);
        for (k = 0; k < 100 && (b = xm_step(&rcv.x)) == GE_BUSY; k++)
            now += 1000;
        CHECK_EQ(b, GE_IO);
        CHECK(k > 50);
    }
}

/* A sender of long ago: sums of 8 bits. And a name with a path. */
static void test_others(void)
{
    static const u8 head[] = "/etc/pass.x\0" "5 14524770400 100644";
    XmIo io = snd.x.io;
    u8 p[140], c;
    u16 i, crc;
    int k, r = GE_BUSY;

    a_to_b.in = a_to_b.out = b_to_a.in = b_to_a.out = 0;
    whole = 0;
    io.ctx = &rcv;
    xm_start(&rcv.x, 0, &io);
    for (k = 0; k < 40 && !rcv.x.sums; k++) {
        CHECK_EQ(xm_step(&rcv.x), GE_BUSY);
        now += 1000;
    }
    CHECK_EQ(xm_step(&rcv.x), GE_BUSY);
    p[0] = 1;
    p[1] = 1;
    p[2] = 0xFE;
    memset(p + 3, 'a', 128);
    p[131] = (u8)(128 * 'a');
    give(&snd, p, 132);
    CHECK_EQ(xm_step(&rcv.x), GE_BUSY);
    p[0] = 4;
    give(&snd, p, 1);
    CHECK_EQ(xm_step(&rcv.x), GE_BUSY);
    give(&snd, p, 1);
    CHECK_EQ(xm_step(&rcv.x), GE_OK);
    CHECK_EQ(whole, 1);

    a_to_b.in = a_to_b.out = b_to_a.in = b_to_a.out = 0;
    xm_start(&rcv.x, XM_YMODEM, &io);
    r = xm_step(&rcv.x);
    CHECK_EQ(take(&snd, &c, 1), 1);
    CHECK_EQ(c, 'C');
    memset(p, 0, sizeof p);
    p[0] = 1;
    p[2] = 0xFF;
    for (i = 0; i < sizeof head; i++)
        p[3 + i] = head[i];
    crc = gus_crc16(0, p + 3, 128);
    gus_put16(p + 131, crc);
    give(&snd, p, 133);
    r = xm_step(&rcv.x);
    CHECK_EQ(r, GE_BUSY);
    CHECK_STR(rcv.x.name, "pass.x");
    CHECK_EQ(rcv.x.size, 5);
    CHECK_EQ(rcv.x.mtime, 014524770400UL);
    xm_cancel(&rcv.x);
}

int main(int argc, char **argv)
{
    CHECK_EQ(os_init(argc, argv), GE_OK);
    make_files();
    GT_RUN(test_clean);
    GT_RUN(test_noise);
    GT_RUN(test_ends);
    GT_RUN(test_others);
    os_shutdown();
    return GT_END();
}
