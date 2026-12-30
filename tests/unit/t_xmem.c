/* t_xmem.c -- memory beyond 640 KB on DOS (src/os/os_xmem_dos.c). emu2 has none,
 * so the test puts managers of its own behind INT 67h and INT 2Fh, which check
 * how they are called and keep the bytes in conventional memory. What this
 * cannot show: the managers of others, and real boards. */
#include "gus.h"
#include "gusos.h"
#include "gusmem.h"
#include "guscore.h"
#include "gtest.h"

#ifdef GUS_DOS
#include <dos.h>
#include <i86.h>

#define PAGES 13U               /* EMS: 208 KB */
#define XKB 120U                /* XMS */
#define HANDLE 0x5A17U

typedef void (__interrupt __far *Vector)(void);

static struct {
    u16 frame;                  /* segments */
    u16 page[PAGES];
    int in_frame;               /* page that is there, -1: none */
    int taken, saved, freed, maps, bad;
} e;
static struct {
    u16 store[4];               /* 32 KB each */
    int taken, freed, moves, bad;
} x;
static u16 stub;                /* a segment with the managers' entries */
static Vector old_2f;

static u16 segment(u16 paras)
{
    unsigned s = 0;

    CHECK(_dos_allocmem(paras, &s) == 0);
    return (u16)s;
}

#pragma off(check_stack)
static void swap_frame(int page)
{
    if (e.in_frame >= 0)
        _fmemcpy(MK_FP(e.page[e.in_frame], 0), MK_FP(e.frame, 0), 0x4000);
    if (page >= 0)
        _fmemcpy(MK_FP(e.frame, 0), MK_FP(e.page[page], 0), 0x4000);
    e.in_frame = page;
}

static void __interrupt __far int67(union INTPACK r)
{
    switch (r.w.ax >> 8) {
    case 0x40: break;
    case 0x41: r.w.bx = e.frame; break;
    case 0x42: r.w.bx = e.taken ? 0 : PAGES; r.w.dx = PAGES; break;
    case 0x43:
        if (e.taken || r.w.bx != PAGES)
            e.bad++;
        e.taken = 1;
        r.w.dx = HANDLE;
        break;
    case 0x44:
        if (r.h.al != 0 || r.w.dx != HANDLE || r.w.bx >= PAGES || !e.saved) {
            e.bad++;
            r.w.ax = 0x8A00;
            return;
        }
        e.maps++;
        swap_frame((int)r.w.bx);
        break;
    case 0x45: e.freed += r.w.dx == HANDLE; e.taken = 0; break;
    case 0x47: e.saved += r.w.dx == HANDLE; break;
    case 0x48: e.saved -= r.w.dx == HANDLE; break;
    default: e.bad++; r.w.ax = 0x8400; return;
    }
    r.h.ah = 0;
}

static void __interrupt __far int2f(union INTPACK r)
{
    if (r.w.ax == 0x4300)
        r.h.al = 0x80;
    else if (r.w.ax == 0x4310) {
        r.w.es = stub;
        r.w.bx = 0x40;
    } else {
        _chain_intr(old_2f);
    }
}

/* One end of a move: handle 0 is an address. */
static u8 __far *place(u16 h, u32 off)
{
    if (h == 0)
        return (u8 __far *)off;
    if (h != HANDLE || off >= XKB * 1024UL) {
        x.bad++;
        off = 0;
    }
    return (u8 __far *)MK_FP(x.store[(u16)(off >> 15)], (u16)off & 0x7FFF);
}

/* The entry of the XMS manager, reached by a stub that makes a far call an
 * interrupt. */
static void __interrupt __far xms_entry(union INTPACK r)
{
    const u16 __far *m = (const u16 __far *)MK_FP(r.w.ds, r.w.si);
    u32 n, from, to;

    switch (r.h.ah) {
    case 0x08: r.w.ax = r.w.dx = x.taken ? 0 : XKB; return;
    case 0x09:
        x.bad += r.w.dx != XKB;
        x.taken = 1;
        r.w.ax = 1;
        r.w.dx = HANDLE;
        return;
    case 0x0A: x.freed += r.w.dx == HANDLE; x.taken = 0; r.w.ax = 1; return;
    case 0x0B:
        n = m[0] | (u32)m[1] << 16;
        from = m[3] | (u32)m[4] << 16;
        to = m[6] | (u32)m[7] << 16;
        x.bad += (n & 1) != 0 || n == 0 || n > 32768UL;
        x.moves++;
        for (; n > 0; n--)              /* a store may end in between */
            *place(m[5], to++) = *place(m[2], from++);
        r.w.ax = 1;
        return;
    }
    x.bad++;
    r.w.ax = 0;
}
#pragma on(check_stack)

/* jmp far vector, or pushf; call far vector; retf */
static void entry(u16 at, Vector v, int far_call)
{
    u8 __far *p = (u8 __far *)MK_FP(stub, at);

    if (far_call)
        *p++ = 0x9C;
    *p++ = (u8)(far_call ? 0x9A : 0xEA);
    *(u16 __far *)p = FP_OFF(v);
    *(u16 __far *)(p + 2) = FP_SEG(v);
    p[4] = 0xCB;
}

static void none(void)
{
    CHECK_EQ(os_xmem_open(1000), 0);
    CHECK_EQ(os_xmem_move(0, &e, 2, 1), GE_UNSUPPORTED);
    os_xmem_close();
}

/* Bytes of all lengths, across pages and segments, odd ones too. */
static void moves(u16 kb)
{
    static const u32 at[] = { 0, 1024, 15360, 16000, 32700, 65000, 80000, 100000 };
    static u8 a[5000], b[5000];
    u16 i, k, n;
    int ok = 1;

    for (k = 0; k < 2; k++)
        for (i = 0; i < GUS_COUNT(at); i++) {
            n = (u16)(i % 3 == 0 ? 1001 : i % 3 == 1 ? 640 : 4096);
            CHECK(at[i] + n <= kb * 1024UL);
            gus_fmt((char *)a, 20, "%u block", (unsigned)i);
            a[n - 1] = (u8)(200 + i);
            if (k == 0) {
                CHECK_EQ(os_xmem_move(at[i], a, n, 1), GE_OK);
                continue;
            }
            memset(b, 0x77, sizeof b);
            CHECK_EQ(os_xmem_move(at[i], b, n, 0), GE_OK);
            ok &= b[0] == a[0] && b[3] == 'l' && b[n - 1] == a[n - 1] &&
                b[n] == 0x77;
        }
    CHECK(ok);
}

/* What it is for; file_kb: a swap file may take the rest. */
static void blocks(u16 kb, u16 file_kb)
{
    static MemH h[90];
    MemSwapInfo s;
    u16 i, k;
    u8 *p;
    int ok = 1;

    CHECK_EQ(mem_init(90000UL, 90000UL, 256), GE_OK);
    CHECK_EQ(mem_swap_start(file_kb), GE_OK);
    for (k = 0; k < 36 && (h[k] = mem_alloc((u16)(3500 + 3 * k))) != 0; k++) {
        p = (u8 *)mem_lock(h[k]);
        memset(p, k, mem_size(h[k]));
        mem_unlock(h[k]);
    }
    mem_swap_info(&s);
    CHECK_EQ(s.xmem_kb, kb);
    CHECK((s.file_kb > 0) == (file_kb > 0));
    CHECK(s.out > 5);
    CHECK(k > 28);
    for (i = 0; i < k; i++) {
        p = (u8 *)mem_lock(h[i]);
        ok &= p[0] == (u8)i && p[mem_size(h[i]) - 1] == (u8)i;
        mem_unlock(h[i]);
    }
    CHECK(ok);
    CHECK_EQ(mem_check(), GE_OK);
    mem_swap_info(&s);
    CHECK(s.in > 5);
    mem_shutdown();
}

static void test_ems(void)
{
    u16 i, seg = segment(PAGES * 0x400);

    e.frame = segment(0x400);
    for (i = 0; i < PAGES; i++)
        e.page[i] = (u16)(seg + i * 0x400);
    e.in_frame = -1;
    _dos_setvect(0x67, (Vector)MK_FP(stub, 0x20));
    CHECK_EQ(os_xmem_open(2048), PAGES * 16);
    CHECK_EQ(os_xmem_open(2048), 0);            /* is open */
    moves(PAGES * 16);
    CHECK(e.maps > 8 && e.maps < 60);
    os_xmem_close();
    CHECK(e.freed == 1 && e.saved == 0);
    blocks(PAGES * 16, 0);
    CHECK(e.freed == 2 && e.saved == 0 && !e.taken);
    CHECK_EQ(e.bad, 0);
    _dos_setvect(0x67, 0);
    _dos_freemem(seg);
    _dos_freemem(e.frame);
}

static void test_xms(void)
{
    u16 i;

    for (i = 0; i < 4; i++)
        x.store[i] = segment(i < 3 ? 0x800 : 0x600);
    old_2f = _dos_getvect(0x2F);
    _dos_setvect(0x2F, (Vector)int2f);
    CHECK_EQ(os_xmem_open(2048), XKB);
    moves(XKB);
    os_xmem_close();
    CHECK(x.freed == 1 && x.moves > 16);
    blocks(XKB, 1024);
    CHECK(x.freed == 2 && !x.taken);
    CHECK_EQ(x.bad, 0);
    _dos_setvect(0x2F, old_2f);
    for (i = 0; i < 4; i++)
        _dos_freemem(x.store[i]);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    GT_RUN(none);
    stub = segment(16);
    _fmemcpy(MK_FP(stub, 10), "EMMXXXX0", 8);
    entry(0x20, (Vector)int67, 0);
    entry(0x40, (Vector)xms_entry, 1);
    GT_RUN(test_ems);
    GT_RUN(test_xms);
    GT_RUN(none);
    return GT_END();
}

#else

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(os_xmem_open(1000), 0);
    os_xmem_close();
    return GT_END();
}
#endif
