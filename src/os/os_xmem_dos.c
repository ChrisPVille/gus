/* os_xmem_dos.c -- expanded memory (LIM EMS 3.2 and later, INT 67h) and
 * extended memory (XMS 2.0 and later, HIMEM.SYS) for the blocks of gusmem that
 * find no room (LT-2). See os_xmem_open() in gusos.h.
 *
 * EMS comes first: a PC or XT can only have that, and on a 386, where a manager
 * makes both from the same memory, mapping a page is quicker than a copy
 * through protected mode. */
#include "gus.h"
#include "gusos.h"
#include "guscore.h"

#include <dos.h>
#include <i86.h>
#include <string.h>

enum { NONE, EMS, XMS };

#define PAGE 0x4000U            /* of EMS */

static u8 kind;
static u16 handle;
static u16 frame;               /* EMS: segment of the page frame */
static u16 mapped;              /* EMS: page in the frame, + 1; 0: unknown */
static void (__far *xms_entry)(void);

/* ================= EMS ================= */

/* INT 67h: 1 if it went well. bx goes in and out. */
static int ems(u16 ax, u16 *bx, u16 *dx)
{
    union REGS r;

    r.w.ax = ax;
    r.w.bx = *bx;
    r.w.dx = *dx;
    int86(0x67, &r, &r);
    *bx = r.w.bx;
    *dx = r.w.dx;
    return r.h.ah == 0;
}

/* The manager's name stands in the segment its interrupt points to. */
static int ems_there(void)
{
    const u16 seg = *(u16 __far *)MK_FP(0, 0x67 * 4 + 2);

    return seg != 0 && _fmemcmp(MK_FP(seg, 10), "EMMXXXX0", 8) == 0;
}

static u16 ems_open(u16 max_kb)
{
    u16 pages, got, dx = 0;

    if (!ems_there() || !ems(0x4000, &dx, &dx) || !ems(0x4100, &frame, &dx) ||
        frame < 0x1000 || !ems(0x4200, &pages, &dx))
        return 0;
    got = pages = GUS_MIN(pages, (u16)(max_kb / 16));
    if (pages == 0 || !ems(0x4300, &got, &handle))
        return 0;
    /* What another program has in the frame comes back at the end. */
    if (!ems(0x4700, &got, &handle)) {
        (void)ems(0x4500, &got, &handle);
        return 0;
    }
    mapped = 0;
    kind = EMS;
    return (u16)(pages * 16);
}

static int ems_move(u32 off, u8 *p, u16 n, int write)
{
    u16 page, at, k;
    void __far *there;

    while (n > 0) {
        page = (u16)(off >> 14);
        at = (u16)off & (PAGE - 1);
        k = GUS_MIN(n, (u16)(PAGE - at));
        if (mapped != page + 1U) {
            mapped = 0;
            if (!ems(0x4400, &page, &handle))
                return GE_IO;
            mapped = (u16)(page + 1);
        }
        there = MK_FP(frame, at);
        if (write)
            _fmemcpy(there, p, k);
        else
            _fmemcpy(p, there, k);
        off += k;
        p += k;
        n = (u16)(n - k);
    }
    return GE_OK;
}

static void ems_close(void)
{
    u16 bx = 0;

    (void)ems(0x4800, &bx, &handle);
    (void)ems(0x4500, &bx, &handle);
}

/* ================= XMS ================= */

/* The manager's entry: function in ah, ds:si a structure. ax and dx come
 * back. */
extern u32 xms_call(u16 ax, u16 dx, const void __far *s, const void __far *entry);
#pragma aux xms_call = \
    "push ds" \
    "mov ds, cx" \
    "call dword ptr es:[di]" \
    "pop ds" \
    parm [ax] [dx] [cx si] [es di] value [dx ax] \
    modify exact [ax bx cx dx];

static u32 xms(u8 fn, u16 dx, const void __far *s)
{
    return xms_call((u16)((u16)fn << 8), dx, s, &xms_entry);
}

static u16 xms_open(u16 max_kb)
{
    union REGS r;
    struct SREGS sr;
    u32 got;
    u16 kb;

    /* Without anything there the interrupt may lead nowhere. */
    if (*(u32 __far *)MK_FP(0, 0x2F * 4) == 0)
        return 0;
    r.w.ax = 0x4300;
    int86(0x2F, &r, &r);
    if (r.h.al != 0x80)
        return 0;
    segread(&sr);
    r.w.ax = 0x4310;
    int86x(0x2F, &r, &r, &sr);
    xms_entry = (void (__far *)(void))MK_FP(sr.es, r.w.bx);
    kb = (u16)xms(0x08, 0, NULL);               /* the largest free block */
    kb = GUS_MIN(kb, max_kb);
    if (kb == 0)
        return 0;
    got = xms(0x09, kb, NULL);
    if ((u16)got != 1)
        return 0;
    handle = (u16)(got >> 16);
    kind = XMS;
    return kb;
}

/* Extended memory moves an even number of bytes. */
#pragma pack(__push, 1)
typedef struct Move {
    u32 n;
    u16 from;
    u32 from_off;
    u16 to;
    u32 to_off;
} Move;
#pragma pack(__pop)

static int xms_copy(u32 off, void __far *p, u16 n, int write)
{
    static Move m;

    m.n = n;
    m.from = write ? 0 : handle;
    m.from_off = write ? (u32)p : off;
    m.to = write ? handle : 0;
    m.to_off = write ? off : (u32)p;
    return (u16)xms(0x0B, 0, &m) == 1 ? GE_OK : GE_IO;
}

static int xms_move(u32 off, u8 *p, u16 n, int write)
{
    static u8 pair[2];
    const u16 even = n & 0xFFFEU;
    int r = even ? xms_copy(off, p, even, write) : GE_OK;

    if (r != GE_OK || even == n)
        return r;
    pair[0] = p[even];
    r = xms_copy(off + even, pair, 2, write);
    if (r == GE_OK && !write)
        p[even] = pair[0];
    return r;
}

/* ================= both ================= */

u16 os_xmem_open(u16 max_kb)
{
    const char *s = os_getenv("GUSXMEM");
    u16 kb = 0;

    if (kind != NONE || max_kb == 0 ||
        (s != NULL && gus_stricmp(s, "off") == 0))
        return 0;
    if (s == NULL || gus_stricmp(s, "xms") != 0)
        kb = ems_open(max_kb);
    if (kb == 0 && (s == NULL || gus_stricmp(s, "ems") != 0))
        kb = xms_open(max_kb);
    return kb;
}

int os_xmem_move(u32 off, void *p, u16 n, int write)
{
    return kind == EMS ? ems_move(off, (u8 *)p, n, write)
         : kind == XMS ? xms_move(off, (u8 *)p, n, write) : GE_UNSUPPORTED;
}

void os_xmem_close(void)
{
    if (kind == EMS)
        ems_close();
    else if (kind == XMS)
        (void)xms(0x0A, handle, NULL);
    kind = NONE;
}
