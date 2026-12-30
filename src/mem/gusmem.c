/* gusmem.c -- the plain back end of the memory layer. See gusmem.h.
 *
 * Every segment is one chain of blocks without gaps. A block starts with a
 * header of GRAIN bytes and its total size is a multiple of GRAIN, which is
 * 4 on both targets and 8 on a 64-bit build host, where structures with
 * pointers need it:
 *
 *   size    total size including the header; the low bits hold how many
 *           bytes at the end the caller did not ask for (0..GRAIN-1)
 *   owner   OWN_FREE, the handle plus its lock count, or OWN_PIN + segment
 *           number for a pointer allocation
 *
 * A handle is the byte offset of its slot in the slot table, and the slot
 * holds the address of the block's contents: mem_lock and mem_unlock are on
 * every path of the text core and must be a few instructions. A handle is a
 * multiple of the slot size, so the low bits of `owner` are free for the lock
 * count. Only the build host checks handles, double locks and the lock limit.
 *
 * There are no free lists. A search walks the chain of a segment, merging
 * free neighbours as it goes; `hint`, an upper bound of the largest free
 * block, lets it skip segments that cannot fit the request, and `low` lets it
 * skip the blocks in use at the start of a segment. Handle blocks
 * are taken first-fit from the bottom of a free block, starting with the
 * last segment; pointer allocations from the top of the highest free block,
 * starting with the first segment. So the two kinds stay apart until memory
 * is nearly full.
 *
 * Where blocks can be swapped (mem_int.h, memswap.c) the segment number of a
 * handle has a bit that says "in memory and used lately". mem_lock() tests only
 * that. It is taken away by the search for blocks to be written out.
 *
 * The segment, slot and segment-number tables live at the top of the first
 * segments, outside the chains. Positions are u16 offsets within one segment:
 * on DOS pointers into different segments cannot be compared or subtracted.
 */
#include "mem_int.h"
#include <string.h>

#define CHUNK 256U                  /* max_handles is a multiple of this */
/* The slot table is one object of less than 32 KB. */
#define MAX_CHUNKS (30720U / (CHUNK * (u16)sizeof(Slot)))

#define segs mem_segs
#define slots mem_slots
#define segno mem_segno
#define nsegs mem_nsegs
#define nall mem_nall
#define new_handle mem_new_handle
#define total_bytes mem_total_bytes

Seg *mem_segs;                      /* NULL when not initialised */
#ifdef mem_lock
u8 *mem_slots_;                     /* the slot table, for the macros */
#define SET_SLOTS(p) (mem_slots_ = (u8 *)(p))
#else
Slot *mem_slots;
#define SET_SLOTS(p) (mem_slots = (Slot *)(p))
#endif
u8 *mem_segno;                      /* segment of each handle's block */
u16 mem_nsegs;                      /* segments in use */
u16 mem_nall;                       /* segments reserved: >= nsegs */
static u32 spare_bytes;            /* in segments not yet in use */
static u16 warm_seg, warm_off;     /* mem_warm() has come this far */
static u16 end_handle;              /* all handles are below this */
u16 mem_new_handle;                 /* those from here on were never used, */
static u16 free_slot;               /* first other unused one, 0 = none */
static u16 rover;                   /* segment of the last handle block made */
u32 mem_total_bytes;
static u32 used_bytes, peak_bytes, free_bytes;
#ifdef MEM_SWAP
u16 mem_window = NO_SEG;            /* segment that blocks come back to */
MemH mem_keep;                      /* not to be written out now */
#endif
#ifdef GUS_HOST
static u16 nlocks;
#endif

/* ---- misuse ---- */

#ifdef GUS_HOST
static void panic(const char *what, u16 h)
{
    char msg[80];

    gus_fmt(msg, sizeof msg, "gusmem: %s (handle %u)\n", what, (unsigned)h);
    os_write(OS_STDERR, msg, (u16)strlen(msg));
    os_exit(99);
}
#define MISUSE(what, h) panic(what, h)
#define POISON(p, n) memset(p, 0xDD, n)
#else
#define MISUSE(what, h) ((void)0)
#define POISON(p, n) ((void)0)
#endif

static int valid(MemH h)
{
    return h != 0 && h < new_handle && h % sizeof(Slot) == 0 &&
           SEGNO(h) != SEG_NONE;
}

/* Offset of the header of a handle's block within its segment. */
static u16 block_off(const Seg *s, MemH h)
{
    return (u16)((u8 *)BLOCK_HDR(h) - s->base);
}

static void set_block(MemH h, u16 seg, u16 off)
{
    SEGNO(h) = (u8)(seg | SEG_HOT);
    SLOT(h).p = segs[seg].base + off + HDR;
}

#ifdef MEM_SWAP
#define IS_OUT(h) (SEGNO(h) == SEG_OUT)
#else
#define IS_OUT(h) 0
#endif

/* ---- blocks within a segment ---- */

static void set_hdr(Seg *s, u16 off, u16 size, u16 owner)
{
    Hdr *h = HDRP(s, off);

    h->size = size;
    h->owner = owner;
}

/* Merges the free blocks that follow the free block at off into it and
 * returns its total size. */
static u16 merge(Seg *s, u16 off)
{
    Hdr *h = HDRP(s, off);
    Hdr *n;
    u16 size = h->size;

    while ((u16)(off + size) < s->size) {
        n = HDRP(s, off + size);
        if (n->owner != OWN_FREE)
            break;
        size = (u16)(size + n->size);
    }
    h->size = size;
    return size;
}

/* Offset of a free block of at least need bytes, or NO_OFF: the lowest one,
 * or the highest if top is set. */
static u16 seg_find(Seg *s, u16 need, int top)
{
    u16 off, size, best = 0, found = NO_OFF;
    int first = 1;
    Hdr *h;

    if (s->hint < need)
        return NO_OFF;
    for (off = s->low; off < s->size; off = (u16)(off + size)) {
        h = HDRP(s, off);
        if (h->owner != OWN_FREE) {
            size = TOTAL(h);
            continue;
        }
        if (first)
            s->low = off;
        first = 0;
        size = merge(s, off);
        if (size > best)
            best = size;
        if (size >= need) {
            found = off;
            if (!top)
                return found;
        }
    }
    s->hint = best;
    return found;
}

static int movable(const Hdr *h)
{
    return h->owner < OWN_PIN && (h->owner & LOCK_BITS) == 0;
}

/* Slides the unlocked handle blocks of a segment down. */
static void seg_compact(Seg *s)
{
    u16 off, size, dst = 0, best = 0, gap, low = NO_OFF;
    Hdr *h;

    for (off = 0; off < s->size; off = (u16)(off + size)) {
        h = HDRP(s, off);
        size = TOTAL(h);
        if (h->owner == OWN_FREE)
            continue;
        if (movable(h)) {
            if (dst != off) {
                SLOT(h->owner).p = s->base + dst + HDR;
                memmove(s->base + dst, h, size);
            }
            dst = (u16)(dst + size);
        } else {
            gap = (u16)(off - dst);
            if (gap > 0) {
                set_hdr(s, dst, gap, OWN_FREE);
                low = GUS_MIN(low, dst);
            }
            if (gap > best)
                best = gap;
            dst = (u16)(off + size);
        }
    }
    gap = (u16)(s->size - dst);
    if (gap > 0)
        set_hdr(s, dst, gap, OWN_FREE);
    s->hint = GUS_MAX(gap, best);
    s->low = GUS_MIN(low, dst);
}

/* Takes the next reserved segment into use. */
static void seg_live(void)
{
    Seg *s = &segs[nsegs];

    s->free = s->hint = s->size;
    s->low = 0;
    spare_bytes -= s->size;
    free_bytes += s->size;
    set_hdr(s, 0, s->size, OWN_FREE);
    nsegs++;
}

/* Finds room for a block of need bytes in total, compacting one segment
 * after another if there is no other way. Returns 0 if there is none. */
int mem_find_room(u16 need, int top, u16 *seg, u16 *off)
{
    u16 i;
    Seg *s;
    int pass;

    if (need > free_bytes + spare_bytes)
        return 0;
    for (pass = 0; pass < 2; pass++) {
        /* A fresh segment is cheaper than compacting. */
        while (pass > 0 && nsegs < nall) {
            seg_live();
            s = &segs[nsegs - 1];
            if (s->free < need || !SEG_FITS(nsegs - 1U, need, top))
                continue;
            *off = seg_find(s, need, top);
            if (*off != NO_OFF) {
                *seg = (u16)(nsegs - 1);
                return 1;
            }
        }
        s = top ? segs : segs + (nsegs - 1);
        for (i = 0; i < nsegs; i++, s += top ? 1 : -1) {
            if (s->free < need || (pass == 0 && s->hint < need) ||
                !SEG_FITS((u16)(s - segs), need, top))
                continue;
            if (pass > 0)
                seg_compact(s);
            *off = seg_find(s, need, top);
            if (*off != NO_OFF) {
                *seg = top ? i : (u16)(nsegs - 1 - i);
                return 1;
            }
        }
    }
    return 0;
}

#ifdef MEM_SWAP
static int find_room(u16 need, int top, u16 *seg, u16 *off)
{
    return mem_find_room(need, top, seg, off) ||
           (mem_window != NO_SEG && mem_swap_room(need, top, seg, off));
}
#else
#define find_room mem_find_room
#endif

static void account_take(Seg *s, u16 n)
{
    s->free = (u16)(s->free - n);
    free_bytes -= n;
    used_bytes += n;
    if (used_bytes > peak_bytes)
        peak_bytes = used_bytes;
}

static void account_give(Seg *s, u16 n)
{
    /* The new free block may join one on either side. */
    u32 most = ((u32)s->hint << 1) + n;

    s->free = (u16)(s->free + n);
    s->hint = (u16)GUS_MIN(most, s->free);
    free_bytes += n;
    used_bytes -= n;
}

/* Turns need bytes of the free block at off into a block for n bytes of
 * the owner. */
static void take_low(Seg *s, u16 off, u16 need, u16 n, u16 owner)
{
    u16 size = HDRP(s, off)->size;

    if (size > need)
        set_hdr(s, (u16)(off + need), (u16)(size - need), OWN_FREE);
    set_hdr(s, off, (u16)(need | (need - HDR - n)), owner);
    if (off == s->low)
        s->low = (u16)(off + need);
    account_take(s, need);
}

static void release(Seg *s, u16 off)
{
    Hdr *h = HDRP(s, off);
    u16 size = TOTAL(h);

    POISON(h + 1, size - HDR);
    set_hdr(s, off, size, OWN_FREE);
    if (off < s->low)
        s->low = off;
    account_give(s, size);
    merge(s, off);
}

#ifdef MEM_SWAP
void mem_seg_compact(Seg *s)
{
    seg_compact(s);
}

u16 mem_seg_find(Seg *s, u16 need, int top)
{
    return seg_find(s, need, top);
}

void mem_release(Seg *s, u16 off)
{
    release(s, off);
}

/* Makes the free place at off the block of h, for `size` bytes. */
void mem_put_in(MemH h, u16 seg, u16 off, u16 size)
{
    set_block(h, seg, off);
    take_low(&segs[seg], off, NEED(size), size, h);
}

/* mem_lock() of a block that is not marked as used. */
static void look_up(MemH h)
{
    if (IS_OUT(h))
        mem_swap_in(h);
    else
        SEGNO(h) |= SEG_HOT;
}
#define NEEDED(h) ((void)(SEGNO(h) & SEG_HOT ? 0 : (look_up(h), 0)))
#else
#define NEEDED(h) ((void)0)
#endif

/* ---- start-up ---- */

/* Cuts n bytes for a table off the top of the first segment with room.
 * They are aligned for pointers. */
static void *cut_table(u16 n)
{
    u16 i;

    for (i = 0; i < nsegs; i++) {
        if (segs[i].size >= n + SEG_MIN) {
            segs[i].size = (u16)((segs[i].size - n) & 0xFFF0U);
            return segs[i].base + segs[i].size;
        }
    }
    return NULL;
}

/* A segment of about want bytes, or of half, a quarter ... of it. */
static u8 *get_seg(u16 want, u16 *got)
{
    u8 *p;

    for (; want >= SEG_MIN; want = (u16)((want >> 1) & 0xFFF0U)) {
        p = (u8 *)os_seg_alloc(want);
        if (p != NULL) {
            *got = want;
            return p;
        }
    }
    return NULL;
}

static u16 seg_want(u32 left)
{
    if (left >= GUS_BLOCK_MAX)
        return (u16)GUS_BLOCK_MAX;
    return (u16)GUS_MAX((left + 15) & 0xFFF0U, SEG_MIN);
}

int mem_init(u32 bytes, u32 min_bytes, u16 max_handles)
{
    Seg first;
    u16 i, k, table, size;
    u8 *p;

    if (segs != NULL)
        return GE_BUSY;
    if (bytes == 0)
        return GE_RANGE;
    if (max_handles == 0)
        max_handles = 2048;
    k = (u16)(((u32)max_handles + CHUNK - 1) / CHUNK);
    k = (u16)GUS_MIN(k, MAX_CHUNKS);
    total_bytes = used_bytes = peak_bytes = free_bytes = spare_bytes = 0;
    nsegs = nall = end_handle = new_handle = free_slot = 0;
    warm_seg = warm_off = 0;
#ifdef GUS_HOST
    nlocks = 0;
#endif

    /* The segment table sits in the first segment. */
    first.base = get_seg(seg_want(bytes), &size);
    if (first.base == NULL)
        return GE_NOMEM;
    i = (u16)GUS_MIN(bytes / GUS_BLOCK_MAX + 8, (u32)MAX_SEGS);
    table = (u16)(i * sizeof(Seg));
    if (size < table + SEG_MIN) {
        os_seg_free(first.base);
        return GE_NOMEM;
    }
    first.size = (u16)((size - table) & 0xFFF0U);
    segs = (Seg *)(void *)(first.base + first.size);
    segs[0] = first;
    nsegs = 1;
    total_bytes = size;
    while (nsegs < i && total_bytes < bytes) {
        p = get_seg(seg_want(bytes - total_bytes), &size);
        if (p == NULL)
            break;
        segs[nsegs].base = p;
        segs[nsegs].size = size;
        nsegs++;
        total_bytes += size;
    }
    nall = nsegs;
    if (total_bytes < min_bytes)
        goto fail;

    k = (u16)(k * CHUNK);
    SET_SLOTS(cut_table((u16)(k * sizeof(Slot))));
    segno = (u8 *)cut_table(k);
    if (slots == NULL || segno == NULL)
        goto fail;
    end_handle = (u16)(k * sizeof(Slot));
    /* Handle 0 is never given out. The others are taken in order, so that
     * only the pages of those in use are touched. */
    SLOT(0).p = NULL;
    segno[0] = SEG_NONE;
    new_handle = sizeof(Slot);
    /* The tables are cut; now only the first segment is in use. */
    for (i = 0; i < nall; i++)
        spare_bytes += segs[i].size;
    nsegs = 0;
    seg_live();
    rover = 0;
    return GE_OK;

fail:
    mem_shutdown();
    return GE_NOMEM;
}

void mem_shutdown(void)
{
    u8 *base0;

    if (segs == NULL)
        return;
#ifdef MEM_SWAP
    if (mem_window != NO_SEG)
        mem_swap_stop();
#endif
    base0 = segs[0].base;           /* holds the table: goes last */
    while (nall > 1)
        os_seg_free(segs[--nall].base);
    os_seg_free(base0);
    segs = NULL;
    SET_SLOTS(NULL);
    segno = NULL;
    nsegs = nall = end_handle = new_handle = free_slot = 0;
    warm_seg = warm_off = 0;
#ifdef GUS_HOST
    nlocks = 0;
#endif
    total_bytes = used_bytes = peak_bytes = free_bytes = spare_bytes = 0;
}

/* Segments made resident before they are needed. A page costs 50 K cycles, and
 * most sessions use a small part of what is reserved. */
#define WARM_AHEAD 4

int mem_warm(void)
{
    Seg *s;
    u16 n;

    if (segs == NULL)
        return 0;
    if (os_prog_touch())
        return 1;
    if (warm_seg >= GUS_MIN(nall, nsegs + WARM_AHEAD))
        return 0;
    s = &segs[warm_seg];
    n = (u16)GUS_MIN((u16)(s->size - warm_off), 4096U);
    os_seg_touch(s->base + warm_off, n);
    warm_off = (u16)(warm_off + n);
    if (warm_off >= s->size) {
        warm_seg++;
        warm_off = 0;
    }
    return warm_seg < GUS_MIN(nall, nsegs + WARM_AHEAD);
}

/* ---- handle blocks ---- */

MemH mem_alloc(u16 size)
{
    MemH h = free_slot != 0 ? free_slot : new_handle;
    u16 seg, off, need;

    if (size == 0 || size > MEM_BLOCK_MAX || h >= end_handle)
        return 0;
    need = NEED(size);
    /* A growing document fills one segment after the other. */
    seg = rover;
    off = segs[seg].free >= need && SEG_FITS(seg, need, 0)
              ? seg_find(&segs[seg], need, 0) : NO_OFF;
    if (off == NO_OFF && !find_room(need, 0, &seg, &off))
        return 0;
    rover = seg;
    if (h == new_handle)
        new_handle = (u16)(h + sizeof(Slot));
    else
        free_slot = SLOT(h).next;
    set_block(h, seg, off);
    take_low(&segs[seg], off, need, size, h);
    return h;
}

MemH mem_calloc(u16 size)
{
    MemH h = mem_alloc(size);

    if (h != 0)
        memset(SLOT(h).p, 0, size);
    return h;
}

void mem_free(MemH h)
{
    Seg *s;

    if (h == 0)
        return;
    if (!valid(h)) {
        MISUSE("free of a bad handle", h);
        return;
    }
#ifdef MEM_SWAP
    if (IS_OUT(h)) {
        mem_swap_drop(h);
    } else
#endif
    {
        if (BLOCK_HDR(h)->owner & LOCK_BITS)
            MISUSE("free of a locked block", h);
        s = &segs[SEGOF(h)];
        release(s, block_off(s, h));
    }
    SEGNO(h) = SEG_NONE;
    SLOT(h).next = free_slot;
    free_slot = h;
}

u16 mem_size(MemH h)
{
    const Hdr *p;

#ifdef GUS_HOST
    if (!valid(h))
        MISUSE("size of a bad handle", h);
#endif
#ifdef MEM_SWAP
    if (IS_OUT(h))
        return SLOT(h).out.size;
#endif
    p = BLOCK_HDR(h);
    return (u16)(TOTAL(p) - HDR - SLACK(p));
}

/* Makes the block at off, of old bytes in total, need bytes long if free
 * space follows it. */
static int grow_here(Seg *s, u16 off, u16 old, u16 need, u16 n, u16 owner)
{
    u16 next = (u16)(off + old), size;

    if (next >= s->size || HDRP(s, next)->owner != OWN_FREE)
        return 0;
    size = merge(s, next);
    if (size < need - old)
        return 0;
    if (size > need - old)
        set_hdr(s, (u16)(off + need), (u16)(size - (need - old)), OWN_FREE);
    set_hdr(s, off, (u16)(need | (need - HDR - n)), owner);
    if (s->low == next)
        s->low = (u16)(off + need);
    account_take(s, (u16)(need - old));
    return 1;
}

/* Compacts the segment of handle h and moves the blocks between h and the
 * next free block up by `by` bytes, so that the free space follows h.
 * Returns 0 if there is not enough. */
static int open_gap(MemH h, u16 by)
{
    Seg *s = &segs[SEGOF(h)];
    Hdr *p;
    u16 start, off, end;

    if (s->free < by)
        return 0;
    seg_compact(s);
    p = BLOCK_HDR(h);
    start = (u16)(block_off(s, h) + TOTAL(p));
    for (end = start; end < s->size; end = (u16)(end + TOTAL(p))) {
        p = HDRP(s, end);
        if (p->owner == OWN_FREE)
            break;
        if (!movable(p))
            return 0;
    }
    if (end >= s->size || p->size < by)
        return 0;
    if (p->size > by)
        set_hdr(s, (u16)(end + by), (u16)(p->size - by), OWN_FREE);
    for (off = start; off < end; off = (u16)(off + TOTAL(p))) {
        p = HDRP(s, off);
        SLOT(p->owner).p += by;
    }
    memmove(s->base + start + by, s->base + start, (u16)(end - start));
    set_hdr(s, start, by, OWN_FREE);
    s->low = GUS_MIN(s->low, start);
    return 1;
}

int mem_resize(MemH h, u16 size)
{
    Seg *s;
    u16 need, old, off, seg, keep;
    int here, found;

    if (!valid(h)) {
        MISUSE("resize of a bad handle", h);
        return GE_INTERNAL;
    }
    NEEDED(h);
    if (BLOCK_HDR(h)->owner & LOCK_BITS) {
        MISUSE("resize of a locked block", h);
        return GE_BUSY;
    }
    if (size == 0 || size > MEM_BLOCK_MAX)
        return GE_RANGE;
    s = &segs[SEGOF(h)];
    off = block_off(s, h);
    old = TOTAL(HDRP(s, off));
    need = NEED(size);
    if (need <= old) {
        set_hdr(s, off, (u16)(need | (need - HDR - size)), h);
        if (need < old) {
            set_hdr(s, (u16)(off + need), (u16)(old - need), OWN_FREE);
            release(s, (u16)(off + need));
        }
        return GE_OK;
    }
    here = SEG_FITS(SEGOF(h), need, 0);
    if (here && grow_here(s, off, old, need, size, h))
        return GE_OK;
    keep = mem_size(h);
#ifdef MEM_SWAP
    mem_keep = h;
#endif
    found = find_room(need, 0, &seg, &off);
#ifdef MEM_SWAP
    mem_keep = 0;
#endif
    if (found) {
        /* The search may have moved the block: its slot is current. */
        take_low(&segs[seg], off, need, size, h);
        memcpy(segs[seg].base + off + HDR, SLOT(h).p, keep);
        release(s, block_off(s, h));
        set_block(h, seg, off);
        return GE_OK;
    }
    if (here && open_gap(h, (u16)(need - old)) &&
        grow_here(s, block_off(s, h), old, need, size, h))
        return GE_OK;
    return GE_NOMEM;
}

#ifdef GUS_HOST
static void check_lock(MemH h)
{
    if (!valid(h))
        MISUSE("lock of a bad handle", h);
    NEEDED(h);
    if (BLOCK_HDR(h)->owner & LOCK_BITS)
        MISUSE("double lock", h);
    if (nlocks >= MEM_MAX_LOCKS)
        MISUSE("too many locks", h);
    nlocks++;
}

static void check_unlock(MemH h)
{
    if (!valid(h) || IS_OUT(h) || (BLOCK_HDR(h)->owner & LOCK_BITS) == 0)
        MISUSE("unlock of an unlocked block", h);
    nlocks--;
}
#else
#define check_lock(h) ((void)0)
#define check_unlock(h) ((void)0)
#endif

void *(mem_lock)(MemH h)
{
    u8 *p;

    check_lock(h);
    NEEDED(h);
    p = SLOT(h).p;
    ((Hdr *)(void *)p - 1)->owner++;
    return p;
}

void (mem_unlock)(MemH h)
{
    check_unlock(h);
    BLOCK_HDR(h)->owner--;
}

/* ---- pointer allocations ---- */

void *mem_palloc(u16 size)
{
    u16 seg, off, need, have;
    Seg *s;

    if (size == 0 || size > MEM_BLOCK_MAX)
        return NULL;
    need = NEED(size);
    if (!find_room(need, 1, &seg, &off))
        return NULL;
    s = &segs[seg];
    have = HDRP(s, off)->size;
    if (have > need) {
        set_hdr(s, off, (u16)(have - need), OWN_FREE);
        off = (u16)(off + have - need);
    }
    set_hdr(s, off, (u16)(need | (need - HDR - size)), (u16)(OWN_PIN | seg));
    account_take(s, need);
    return s->base + off + HDR;
}

void *mem_pcalloc(u16 size)
{
    void *p = mem_palloc(size);

    if (p != NULL)
        memset(p, 0, size);
    return p;
}

void mem_pfree(void *p)
{
    Hdr *h;
    Seg *s;

    if (p == NULL)
        return;
    h = (Hdr *)p - 1;
    if (h->owner < OWN_PIN || (h->owner & 0xFFU) >= nsegs) {
        MISUSE("pfree of a bad pointer", h->owner);
        return;
    }
    s = &segs[h->owner & 0xFFU];
    release(s, (u16)((u8 *)h - s->base));
}

/* ---- accounting ----
 * Used and free bytes include the block headers; the tables are part of
 * mem_total() only. */

u32 mem_total(void)
{
    return total_bytes;
}

u32 mem_used(void)
{
    return used_bytes;
}

u32 mem_peak(void)
{
    return peak_bytes;
}

void mem_peak_reset(void)
{
    peak_bytes = used_bytes;
}

u32 mem_avail(void)
{
    return free_bytes + spare_bytes;
}

/* What an allocation can get, given that it compacts when it has to: the
 * most free bytes in a stretch without locked blocks and pointer
 * allocations. Without the window, and what swapping could make free. */
u16 mem_largest(void)
{
    u16 i, off, size, run, best = 0;
    Seg *s;
    Hdr *h;

    for (i = 0; i < nsegs; i++) {
        s = &segs[i];
        if (s->free <= best)
            continue;
        run = 0;
        for (off = 0; off < s->size; off = (u16)(off + size)) {
            h = HDRP(s, off);
            size = TOTAL(h);
            if (h->owner == OWN_FREE)
                run = (u16)(run + size);
            else if (!movable(h))
                run = 0;
            if (run > best && SEG_FITS(i, 0xFFFFU, 0))
                best = run;
        }
    }
    if (nsegs < nall && segs[nsegs].size > best)
        best = segs[nsegs].size;
    if (best <= HDR)
        return 0;
    best = (u16)(best - HDR);
    return (u16)GUS_MIN(best, MEM_BLOCK_MAX);
}

/* Counts them, so that locking need not keep a counter: for tests. */
u16 mem_locks(void)
{
    u16 n = 0;
    MemH h;

    for (h = (u16)sizeof(Slot); h < new_handle; h = (u16)(h + sizeof(Slot)))
        if (SEGNO(h) != SEG_NONE && !IS_OUT(h) && (BLOCK_HDR(h)->owner & LOCK_BITS))
            n++;
    return n;
}

void mem_compact(void)
{
    u16 i;

    for (i = 0; i < nsegs; i++)
        if (segs[i].free > 0 && segs[i].free < segs[i].size)
            seg_compact(&segs[i]);
}

/* ---- consistency ---- */

int mem_check(void)
{
    u32 used = 0, avail = 0;
    u16 i, off, size, seg_free, run, blocks = 0, unused = 0, h;
    int low;
    Seg *s;
    Hdr *p;

    for (i = 0; i < nsegs; i++) {
        s = &segs[i];
        seg_free = run = 0;
        low = s->low == s->size;
        for (off = 0; off < s->size; off = (u16)(off + size)) {
            p = HDRP(s, off);
            size = TOTAL(p);
            if (off == s->low)
                low = 1;
            if (size < HDR || size > s->size - off)
                return GE_INTERNAL;
            if (p->owner == OWN_FREE) {
                if (SLACK(p) != 0 || !low)
                    return GE_INTERNAL;
                seg_free = (u16)(seg_free + size);
                run = (u16)(run + size);
                if (run > s->hint)
                    return GE_INTERNAL;
                continue;
            }
            run = 0;
            used += size;
            if (size < HDR + 1 + SLACK(p))
                return GE_INTERNAL;
            if (p->owner >= OWN_PIN) {
                if ((p->owner & 0xFFU) != i)
                    return GE_INTERNAL;
                continue;
            }
            h = (u16)(p->owner & ~LOCK_BITS);
            if (!valid(h) || SEGOF(h) != i || block_off(s, h) != off)
                return GE_INTERNAL;
            blocks++;
        }
        if (!low || seg_free != s->free || s->hint > s->size)
            return GE_INTERNAL;
        avail += seg_free;
    }
    if (used != used_bytes || avail != free_bytes || used > peak_bytes)
        return GE_INTERNAL;
#ifdef GUS_HOST
    if (mem_locks() != nlocks)
        return GE_INTERNAL;
#endif
    for (h = (u16)sizeof(Slot); h < new_handle; h = (u16)(h + sizeof(Slot)))
        if (IS_OUT(h))
            blocks++;
    /* Every handle is either in use or on the list of unused ones. */
    for (h = free_slot; h != 0; h = SLOT(h).next) {
        if (h >= new_handle || SEGNO(h) != SEG_NONE ||
            ++unused >= new_handle / sizeof(Slot))
            return GE_INTERNAL;
    }
    if (end_handle > 0 && blocks + unused + 1U != new_handle / sizeof(Slot))
        return GE_INTERNAL;
    return GE_OK;
}
