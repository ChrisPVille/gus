/* memswap.c -- blocks of the memory layer in expanded or extended memory (LT-2)
 * and in a file on the disk (LT-9).
 *
 * There are units of 1 KB: the first ones, up to `xunits`, are in the memory
 * beyond 640 KB, which os_xmem_open() has found, those after them in the file.
 * The file is made only if not all blocks could go to that memory, and low units
 * are taken first. `fat` says for each unit in use
 * which one follows it, so a block needs no space in one piece; mostly it has
 * it all the same, and is then written and read with one call.
 *
 * Which blocks go is decided segment by segment: the hand goes round, takes
 * the mark "used" (SEG_HOT) from the blocks that have it and writes out those
 * that lost it in the round before.
 */
#include "mem_int.h"

#ifdef MEM_SWAP
#include <string.h>

#define UNIT 1024U
#define UNITS_MAX 2048U
#define SPARE 64U               /* units more than are needed */
#define STEP 64U                /* the file grows by at least this many */
#define FREE 0U                 /* fat: not in use */
#define LAST 0xFFFFU            /* the last unit of a block */
#define NAMES 4                 /* sessions on one machine */
#define TRIES 3

#define UNITS(n) ((u16)(((n) + UNIT - 1) / UNIT))

static u16 *fat;                /* unit k is entry k - 1; holds numbers of units */
static u16 most, have, used;    /* units: allowed, there, taken */
static u16 xunits;              /* those of `have` that are memory */
static u16 next_unit;           /* where to look for a free one */
static u16 hand;                /* segment to be looked at next */
static OsFile file = -1;
static int file_no;             /* its name */
static MemSwapInfo info;

/* ================= starting and stopping ================= */

/* The name of the swap file, one of a few: another session of this machine
 * (under a multitasker) may use the first. */
static int name_of(char *buf, u16 size, int i)
{
    int r = os_tmp_name(buf, size);
    u16 at;

    if (r != GE_OK)
        return r;
    at = (u16)(os_path_base(buf) - buf);
    if (at + 13U > size)
        return GE_TOOBIG;
    gus_fmt(buf + at, (u16)(size - at), "GUSSWAP%d.TMP", i);
    return GE_OK;
}

int mem_swap_start(u16 max_kb)
{
    char path[GUS_PATH_MAX];
    int i, r;

    if (mem_segs == NULL || fat != NULL)
        return GE_BUSY;
    for (i = (int)mem_nall - 1; i > 0 && mem_segs[i].size < WINDOW_MIN; i--)
        ;
    if (i <= 0)
        return GE_NOMEM;
    /* What is there was left by a crash, unless it cannot be removed. */
    for (r = 0; r < NAMES; r++)
        if (name_of(path, sizeof path, r) == GE_OK)
            os_remove(path);
    xunits = os_xmem_open(UNITS_MAX);
    most = (u16)GUS_MIN((u32)max_kb + xunits, UNITS_MAX);
    if (most == 0)
        return GE_RANGE;
    fat = (u16 *)mem_pcalloc((u16)(most * sizeof *fat));
    if (fat == NULL) {
        os_xmem_close();
        return GE_NOMEM;
    }
    memset(&info, 0, sizeof info);
    have = xunits;
    used = next_unit = hand = 0;
    mem_keep = 0;
    mem_window = (u16)i;
    return GE_OK;
}

void mem_swap_stop(void)
{
    char path[GUS_PATH_MAX];

    /* The table goes with the segments. */
    fat = NULL;
    mem_window = NO_SEG;
    os_xmem_close();
    if (file >= 0) {
        os_close(file);
        file = -1;
        if (name_of(path, sizeof path, file_no) == GE_OK)
            os_remove(path);
    }
}

void mem_swap_info(MemSwapInfo *i)
{
    info.file_kb = (u16)(have - xunits);
    info.xmem_kb = xunits;
    *i = info;
}

/* ================= the file ================= */

static int open_file(void)
{
    char path[GUS_PATH_MAX];
    int i;

    for (i = 0; file < 0 && i < NAMES; i++)
        if (name_of(path, sizeof path, i) == GE_OK) {
            file = os_open(path, OS_RDWR | OS_CREATE | OS_EXCL);
            file_no = i;
        }
    return file < 0 ? GE_IO : GE_OK;
}

/* Makes the file large enough for `units` more than are used now. */
static int grow(u32 units)
{
    static const u8 zero = 0;
    u32 want = units + used;
    int r;

    if (want <= have)
        return GE_OK;
    want = GUS_MAX(want, (u32)have + STEP);
    want = GUS_MIN(want, (u32)most);
    if (want < units + used)
        return GE_FULL;
    r = open_file();
    if (r != GE_OK)
        return r;
    if (os_seek(file, (i32)((want - xunits) * UNIT - 1), OS_SEEK_SET) < 0)
        return GE_IO;
    r = os_write(file, &zero, 1);
    if (r != 1)
        return r < 0 ? r : GE_FULL;
    have = (u16)want;
    return GE_OK;
}

/* Sees to it that all blocks could go there: a block that comes back must find
 * room for others that go. */
static int make_room(u16 need)
{
    u32 bytes = mem_total_bytes + info.bytes + need;

    return grow(bytes / UNIT + mem_new_handle / sizeof(Slot) + SPARE - used);
}

/* Reads or writes the block at p that begins at a unit: units that follow each
 * other in one call. */
static int transfer(u8 *p, u16 unit, u16 n, int write)
{
    u16 from, k, len;
    i16 r;

    while (n > 0) {
        from = unit;
        for (k = 1; fat[unit - 1] == unit + 1U && unit != xunits; k++)
            unit++;
        unit = fat[unit - 1];
        len = (u16)GUS_MIN((u32)k * UNIT, (u32)n);
        if (from <= xunits) {
            r = (i16)os_xmem_move((u32)(from - 1) * UNIT, p, len, write);
            if (r != GE_OK)
                return r;
        } else {
            if (os_seek(file, (i32)((u32)(from - 1 - xunits) * UNIT),
                        OS_SEEK_SET) < 0)
                return GE_IO;
            r = write ? os_write(file, p, len) : os_read(file, p, len);
            if (r != (i16)len)
                return r < 0 ? r : GE_IO;
        }
        p += len;
        n = (u16)(n - len);
    }
    return GE_OK;
}

static void give_units(u16 unit)
{
    u16 next;

    next_unit = (u16)GUS_MIN(next_unit, (u16)(unit - 1));
    while (unit != LAST) {
        next = fat[unit - 1];
        fat[unit - 1] = FREE;
        used--;
        unit = next;
    }
}

/* Takes n units; there are as many. Returns the first. */
static u16 take_units(u16 n)
{
    u16 first = 0, last = 0;

    while (n > 0) {
        if (next_unit >= have)
            next_unit = 0;
        if (fat[next_unit++] != FREE)
            continue;
        if (last == 0)
            first = next_unit;
        else
            fat[last - 1] = next_unit;
        last = next_unit;
        fat[last - 1] = LAST;
        used++;
        n--;
    }
    return first;
}

/* ================= out ================= */

/* Writes out the block at off of segment s. */
static int put_out(Seg *s, u16 off)
{
    const MemH h = HDRP(s, off)->owner;
    const u16 n = mem_size(h);
    u16 unit;
    int r;

    r = grow(UNITS(n));
    if (r != GE_OK)
        return r;
    unit = take_units(UNITS(n));
    r = transfer(SLOT(h).p, unit, n, 1);
    if (r != GE_OK) {
        give_units(unit);
        return r;
    }
    mem_release(s, off);
    mem_segno[h / sizeof(Slot)] = SEG_OUT;
    SLOT(h).out.unit = unit;
    SLOT(h).out.size = n;
    info.out++;
    info.bytes += n;
    return GE_OK;
}

/* Writes blocks of a segment out until it has `want` bytes free: those not
 * used lately, or with `all` whatever can go. */
static int sweep(Seg *s, u16 want, int all)
{
    u16 off, size, n;
    const Hdr *p;
    MemH h;
    int r;

    for (off = 0; off < s->size && s->free < want; off = (u16)(off + size)) {
        p = HDRP(s, off);
        size = TOTAL(p);
        h = p->owner;
        if (h == OWN_FREE || h >= OWN_PIN || (h & LOCK_BITS) || h == mem_keep)
            continue;
        n = (u16)(size - HDR - SLACK(p));
        if (n > SWAP_MOST || (!all && n < SWAP_LEAST))
            continue;
        if (!all && (SEGNO(h) & SEG_HOT)) {
            SEGNO(h) &= (u8)~SEG_HOT;
            continue;
        }
        r = put_out(s, off);
        if (r != GE_OK)
            return r;
        /* Free neighbours are one block now, but the chain is as it was from
         * the next block on. */
    }
    return GE_OK;
}

/* Goes round twice, and for a block that comes back takes the window if that
 * did not help. */
static int clear(u16 need, int top, u16 *seg, u16 *off, int must)
{
    /* Room for the next one, too: closing the gaps costs as much as a
     * transfer. */
    const u16 want = (u16)(need <= SWAP_NEED ? need + SWAP_NEED : need);
    u16 k, i;
    Seg *s;

    for (k = 0; k <= (u16)(2 * mem_nsegs + must); k++) {
        i = hand = (u16)(hand + 1U >= mem_nsegs ? 0 : hand + 1U);
        if (k > 2 * mem_nsegs)
            i = mem_window;
        s = &mem_segs[i];
        if (!SEG_FITS(i, need, top) || s->size < need)
            continue;
        if (sweep(s, GUS_MIN(want, s->size), k > 2 * mem_nsegs) != GE_OK)
            return 0;
        if (s->free < need)
            continue;
        mem_seg_compact(s);
        *off = mem_seg_find(s, need, top);
        if (*off != NO_OFF) {
            *seg = i;
            return 1;
        }
    }
    return 0;
}

int mem_swap_room(u16 need, int top, u16 *seg, u16 *off)
{
    return make_room(need) == GE_OK && clear(need, top, seg, off, 0);
}

/* ================= in ================= */

/* A block that is lost cannot be told to who asked for it. */
static void lost(void)
{
    static const char text[] = "\r\nGUS: the swap file cannot be read or written"
                               ". Your work is in the journals.\r\n";

    os_shutdown();
    os_write(OS_STDERR, text, sizeof text - 1);
    os_exit(3);
}

void mem_swap_in(MemH h)
{
    const u16 unit = SLOT(h).out.unit, n = SLOT(h).out.size;
    u16 seg, off;
    int k;

    if (!mem_find_room(NEED(n), 0, &seg, &off) &&
        !clear(NEED(n), 0, &seg, &off, 1))
        lost();
    mem_put_in(h, seg, off, n);
    for (k = 1; transfer(SLOT(h).p, unit, n, 0) != GE_OK; k++)
        if (k == TRIES)
            lost();
    give_units(unit);
    info.in++;
    info.bytes -= n;
}

void mem_swap_drop(MemH h)
{
    info.bytes -= SLOT(h).out.size;
    give_units(SLOT(h).out.unit);
}

#else

int mem_swap_start(u16 max_kb)
{
    (void)max_kb;
    return GE_UNSUPPORTED;
}

void mem_swap_info(MemSwapInfo *i)
{
    i->out = i->in = i->bytes = 0;
    i->file_kb = i->xmem_kb = 0;
}

#endif
