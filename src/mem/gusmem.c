/* gusmem.c -- the plain back end of the memory layer. See gusmem.h.
 *
 * Every segment is one chain of blocks without gaps. A block starts with a
 * header of GRAIN bytes and its total size is a multiple of GRAIN, which is
 * 4 on both targets and 8 on a 64-bit build host, where structures with
 * pointers need it:
 *
 *   size    total size including the header; the low bits hold how many
 *           bytes at the end the caller did not ask for (0..GRAIN-1)
 *   owner   OWN_FREE, the handle, or OWN_PIN + segment number for a pointer
 *           allocation
 *
 * There are no free lists. A search walks the chain of a segment, merging
 * free neighbours as it goes; `hint`, an upper bound of the largest free
 * block, lets it skip segments that cannot fit the request. Handle blocks
 * are taken first-fit from the bottom of a free block, starting with the
 * last segment; pointer allocations from the top of the highest free block,
 * starting with the first segment. So the two kinds stay apart until memory
 * is nearly full.
 *
 * The segment and handle tables live at the top of the first segments,
 * outside the chains. Positions are u16 offsets within one segment: on DOS
 * pointers into different segments cannot be compared or subtracted.
 */
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include <string.h>

#if ULONG_MAX > 0xFFFFFFFFUL
#define GRAIN 8U
#else
#define GRAIN 4U
#endif

typedef struct Hdr {
    u16 size;
    u16 owner;
#if ULONG_MAX > 0xFFFFFFFFUL
    u32 pad;
#endif
} Hdr;

typedef struct Seg {
    u8 *base;
    u16 size;       /* bytes in the block chain (the tables are cut off) */
    u16 free;       /* bytes in free blocks, headers included */
    u16 hint;       /* no free block is larger than this */
} Seg;

typedef struct Ent {
    u16 off;        /* of the header; in an unused entry, the next unused */
    u8 seg;
    u8 locks;       /* lock count, or ENT_FREE */
} Ent;

#define HDR GRAIN
#define LOW_BITS (GRAIN - 1U)
#define SIZE_MASK (0xFFFFU & ~LOW_BITS)
#define OWN_FREE 0U
#define OWN_PIN 0xFF00U             /* handles are below this */
#define ENT_FREE 0xFFU
#define MAX_SEGS 256U               /* 8 MB */
#define SEG_MIN 256U                /* smallest segment worth having */
#define CHUNK 256U                  /* handles per table chunk */
#define MAX_CHUNKS 254U
#define NO_OFF 0xFFFFU

#define HDRP(s, off) ((Hdr *)(void *)((s)->base + (off)))
#define TOTAL(h) ((u16)((h)->size & SIZE_MASK))
#define SLACK(h) ((u16)((h)->size & LOW_BITS))
#define ENT(h) (&chunks[(h) >> 8][(h) & 0xFFU])
/* Total size of a block for n bytes; n <= MEM_BLOCK_MAX. */
#define NEED(n) ((u16)(((n) + HDR + LOW_BITS) & SIZE_MASK))

static Seg *segs;                   /* NULL when not initialised */
static Ent **chunks;
static u16 nsegs, nchunks;
static u16 free_ent;                /* first unused handle, 0 = none */
static u16 nlocks;
static u32 total_bytes, used_bytes, peak_bytes, free_bytes;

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
    return h != 0 && (h >> 8) < nchunks && ENT(h)->locks != ENT_FREE;
}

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
    Hdr *h;

    if (s->hint < need)
        return NO_OFF;
    for (off = 0; off < s->size; off = (u16)(off + size)) {
        h = HDRP(s, off);
        if (h->owner != OWN_FREE) {
            size = TOTAL(h);
            continue;
        }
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
    return h->owner < OWN_PIN && ENT(h->owner)->locks == 0;
}

/* Slides the unlocked handle blocks of a segment down. */
static void seg_compact(Seg *s)
{
    u16 off, size, dst = 0, best = 0, gap;
    Hdr *h;

    for (off = 0; off < s->size; off = (u16)(off + size)) {
        h = HDRP(s, off);
        size = TOTAL(h);
        if (h->owner == OWN_FREE)
            continue;
        if (movable(h)) {
            if (dst != off) {
                ENT(h->owner)->off = dst;
                memmove(s->base + dst, h, size);
            }
            dst = (u16)(dst + size);
        } else {
            gap = (u16)(off - dst);
            if (gap > 0)
                set_hdr(s, dst, gap, OWN_FREE);
            if (gap > best)
                best = gap;
            dst = (u16)(off + size);
        }
    }
    gap = (u16)(s->size - dst);
    if (gap > 0)
        set_hdr(s, dst, gap, OWN_FREE);
    s->hint = GUS_MAX(gap, best);
}

/* Finds room for a block of need bytes in total, compacting one segment
 * after another if there is no other way. Returns 0 if there is none. */
static int find_room(u16 need, int top, u16 *seg, u16 *off)
{
    u16 i, k;
    int pass;

    if (need > free_bytes)
        return 0;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < nsegs; i++) {
            k = top ? i : (u16)(nsegs - 1 - i);
            if (segs[k].free < need)
                continue;
            if (pass > 0)
                seg_compact(&segs[k]);
            *off = seg_find(&segs[k], need, top);
            if (*off != NO_OFF) {
                *seg = k;
                return 1;
            }
        }
    }
    return 0;
}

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
    s->free = (u16)(s->free + n);
    s->hint = s->free;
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
    account_take(s, need);
}

static void release(Seg *s, u16 off)
{
    Hdr *h = HDRP(s, off);
    u16 size = TOTAL(h);

    POISON(h + 1, size - HDR);
    set_hdr(s, off, size, OWN_FREE);
    account_give(s, size);
    merge(s, off);
}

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
    u16 i, k, h, table, size;
    u8 *p;

    if (segs != NULL)
        return GE_BUSY;
    if (bytes == 0)
        return GE_RANGE;
    if (max_handles == 0)
        max_handles = 2048;
    k = (u16)(((u32)max_handles + CHUNK - 1) / CHUNK);
    k = (u16)GUS_MIN(k, MAX_CHUNKS);
    total_bytes = used_bytes = peak_bytes = free_bytes = 0;
    nsegs = nchunks = nlocks = free_ent = 0;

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
    if (total_bytes < min_bytes)
        goto fail;

    chunks = (Ent **)cut_table((u16)(k * sizeof(Ent *)));
    if (chunks == NULL)
        goto fail;
    while (nchunks < k) {
        chunks[nchunks] = (Ent *)cut_table((u16)(CHUNK * sizeof(Ent)));
        if (chunks[nchunks] == NULL)
            goto fail;
        nchunks++;
    }
    /* Handle 0 is never given out. */
    h = (u16)(nchunks * CHUNK);
    while (h-- > 0) {
        ENT(h)->locks = ENT_FREE;
        ENT(h)->seg = 0;
        ENT(h)->off = free_ent;
        if (h > 0)
            free_ent = h;
    }
    for (i = 0; i < nsegs; i++) {
        segs[i].free = segs[i].hint = segs[i].size;
        free_bytes += segs[i].size;
        set_hdr(&segs[i], 0, segs[i].size, OWN_FREE);
    }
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
    base0 = segs[0].base;           /* holds the table: goes last */
    while (nsegs > 1)
        os_seg_free(segs[--nsegs].base);
    os_seg_free(base0);
    segs = NULL;
    chunks = NULL;
    nsegs = nchunks = nlocks = free_ent = 0;
    total_bytes = used_bytes = peak_bytes = free_bytes = 0;
}

/* ---- handle blocks ---- */

MemH mem_alloc(u16 size)
{
    MemH h = free_ent;
    u16 seg, off, need;
    Ent *e;

    if (size == 0 || size > MEM_BLOCK_MAX || h == 0)
        return 0;
    need = NEED(size);
    if (!find_room(need, 0, &seg, &off))
        return 0;
    e = ENT(h);
    free_ent = e->off;
    e->seg = (u8)seg;
    e->off = off;
    e->locks = 0;
    take_low(&segs[seg], off, need, size, h);
    return h;
}

MemH mem_calloc(u16 size)
{
    MemH h = mem_alloc(size);

    if (h != 0)
        memset(segs[ENT(h)->seg].base + ENT(h)->off + HDR, 0, size);
    return h;
}

void mem_free(MemH h)
{
    Ent *e;

    if (h == 0)
        return;
    if (!valid(h)) {
        MISUSE("free of a bad handle", h);
        return;
    }
    e = ENT(h);
    if (e->locks > 0) {
        MISUSE("free of a locked block", h);
        nlocks--;
    }
    release(&segs[e->seg], e->off);
    e->locks = ENT_FREE;
    e->off = free_ent;
    free_ent = h;
}

u16 mem_size(MemH h)
{
    Hdr *p;

    if (!valid(h)) {
        MISUSE("size of a bad handle", h);
        return 0;
    }
    p = HDRP(&segs[ENT(h)->seg], ENT(h)->off);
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
    account_take(s, (u16)(need - old));
    return 1;
}

/* Compacts the segment of handle h and moves the blocks between h and the
 * next free block up by `by` bytes, so that the free space follows h.
 * Returns 0 if there is not enough. */
static int open_gap(MemH h, u16 by)
{
    Seg *s = &segs[ENT(h)->seg];
    Hdr *p;
    u16 start, off, end;

    if (s->free < by)
        return 0;
    seg_compact(s);
    p = HDRP(s, ENT(h)->off);
    start = (u16)(ENT(h)->off + TOTAL(p));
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
        ENT(p->owner)->off = (u16)(off + by);
    }
    memmove(s->base + start + by, s->base + start, (u16)(end - start));
    set_hdr(s, start, by, OWN_FREE);
    return 1;
}

int mem_resize(MemH h, u16 size)
{
    Ent *e;
    Seg *s;
    u16 need, old, off, seg, keep;

    if (!valid(h)) {
        MISUSE("resize of a bad handle", h);
        return GE_INTERNAL;
    }
    e = ENT(h);
    if (e->locks > 0) {
        MISUSE("resize of a locked block", h);
        return GE_BUSY;
    }
    if (size == 0 || size > MEM_BLOCK_MAX)
        return GE_RANGE;
    s = &segs[e->seg];
    off = e->off;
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
    if (grow_here(s, off, old, need, size, h))
        return GE_OK;
    keep = mem_size(h);
    if (find_room(need, 0, &seg, &off)) {
        /* The search may have moved the block: e->off is current. */
        take_low(&segs[seg], off, need, size, h);
        memcpy(segs[seg].base + off + HDR, s->base + e->off + HDR, keep);
        release(s, e->off);
        e->seg = (u8)seg;
        e->off = off;
        return GE_OK;
    }
    if (open_gap(h, (u16)(need - old)) &&
        grow_here(s, e->off, old, need, size, h))
        return GE_OK;
    return GE_NOMEM;
}

void *mem_lock(MemH h)
{
    Ent *e;

    if (!valid(h)) {
        MISUSE("lock of a bad handle", h);
        return NULL;
    }
    e = ENT(h);
    if (e->locks == 0) {
        if (nlocks >= MEM_MAX_LOCKS)
            MISUSE("too many locks", h);
        nlocks++;
    } else {
        MISUSE("double lock", h);
    }
    e->locks++;
    return segs[e->seg].base + e->off + HDR;
}

void mem_unlock(MemH h)
{
    if (!valid(h) || ENT(h)->locks == 0) {
        MISUSE("unlock of an unlocked block", h);
        return;
    }
    if (--ENT(h)->locks == 0)
        nlocks--;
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
    return free_bytes;
}

/* What an allocation can get, given that it compacts when it has to: the
 * most free bytes in a stretch without locked blocks and pointer
 * allocations. */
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
            if (run > best)
                best = run;
        }
    }
    if (best <= HDR)
        return 0;
    best = (u16)(best - HDR);
    return (u16)GUS_MIN(best, MEM_BLOCK_MAX);
}

u16 mem_locks(void)
{
    return nlocks;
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
    u16 i, off, size, seg_free, run, blocks = 0, locked = 0, unused = 0, h;
    Seg *s;
    Hdr *p;
    Ent *e;

    for (i = 0; i < nsegs; i++) {
        s = &segs[i];
        seg_free = run = 0;
        for (off = 0; off < s->size; off = (u16)(off + size)) {
            p = HDRP(s, off);
            size = TOTAL(p);
            if (size < HDR || size > s->size - off)
                return GE_INTERNAL;
            if (p->owner == OWN_FREE) {
                if (SLACK(p) != 0)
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
            if (!valid(p->owner))
                return GE_INTERNAL;
            e = ENT(p->owner);
            if (e->seg != i || e->off != off)
                return GE_INTERNAL;
            blocks++;
            if (e->locks > 0)
                locked++;
        }
        if (seg_free != s->free || s->hint > s->size)
            return GE_INTERNAL;
        avail += seg_free;
    }
    if (used != used_bytes || avail != free_bytes || locked != nlocks ||
        used > peak_bytes)
        return GE_INTERNAL;
    /* Every handle is either in use or on the list of unused ones. */
    for (h = free_ent; h != 0; h = ENT(h)->off) {
        if ((h >> 8) >= nchunks || ENT(h)->locks != ENT_FREE ||
            ++unused >= nchunks * CHUNK)
            return GE_INTERNAL;
    }
    if (nchunks > 0 && (u32)blocks + unused != (u32)nchunks * CHUNK - 1)
        return GE_INTERNAL;
    return GE_OK;
}
