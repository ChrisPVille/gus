/* mem_int.h -- private to the memory layer: gusmem.c (blocks in memory) and
 * memswap.c (blocks in the swap file, LT-9). How a segment is made up is told
 * at the beginning of gusmem.c. */
#ifndef MEM_INT_H
#define MEM_INT_H

#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"

/* Swapping needs the calls of mem_lock(); where the macros of gusmem.h take
 * their place (the CMMC-68, whose system has a swap of its own) there is
 * none. */
#ifndef mem_lock
#define MEM_SWAP 1
#endif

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
    u16 low;        /* start of a block; no free block is below it */
} Seg;

typedef union Slot {
    u8 *p;          /* contents of the block */
    u16 next;       /* in an unused slot: the next unused handle */
    struct {
        u16 unit;   /* of a block in the swap file: its first unit */
        u16 size;   /* and the bytes the caller asked for */
    } out;
} Slot;

#define HDR GRAIN
#define LOW_BITS (GRAIN - 1U)
#define SIZE_MASK (0xFFFFU & ~LOW_BITS)
#define OWN_FREE 0U
#define OWN_PIN 0xFF00U             /* handles are below this */
#define LOCK_BITS 3U                /* lock count within owner */
/* Segment number of a handle's block. SEG_HOT: it is in memory and was used
 * since the search for blocks to be written out came by. */
#define SEG_NONE 0xFFU              /* an unused handle */
#ifdef MEM_SWAP
#define SEG_HOT 0x80U
#define SEG_OUT 0x7EU               /* the block is in the swap file */
#define MAX_SEGS 126U               /* 4 MB */
#else
#define SEG_HOT 0U
#define MAX_SEGS 255U               /* 8 MB */
#endif
#define SEG_MIN 256U                /* smallest segment worth having */
#define NO_OFF 0xFFFFU
#define NO_SEG 0xFFFFU

#define HDRP(s, off) ((Hdr *)(void *)((s)->base + (off)))
#define TOTAL(h) ((u16)((h)->size & SIZE_MASK))
#define SLACK(h) ((u16)((h)->size & LOW_BITS))
/* Handles are below 32768: a signed index is the cheaper one on a 68010. */
#define SLOT(h) (*(Slot *)(void *)((u8 *)mem_slots + (i16)(h)))
#define SEGNO(h) mem_segno[(h) / (u16)sizeof(Slot)]
#define SEGOF(h) ((u8)(SEGNO(h) & ~SEG_HOT))
#define BLOCK_HDR(h) ((Hdr *)(void *)SLOT(h).p - 1)
/* Total size of a block for n bytes; n <= MEM_BLOCK_MAX. */
#define NEED(n) ((u16)(((n) + HDR + LOW_BITS) & SIZE_MASK))

extern Seg *mem_segs;               /* NULL when not initialised */
extern u8 *mem_segno;               /* SEGNO of each handle */
extern u16 mem_nsegs;               /* segments in use */
extern u16 mem_nall;                /* segments reserved: >= mem_nsegs */
extern u16 mem_new_handle;          /* handles from here on were never used */
extern u32 mem_total_bytes;
#ifdef mem_lock
#define mem_slots ((Slot *)(void *)mem_slots_)
#else
extern Slot *mem_slots;
#endif

#ifdef MEM_SWAP
/* ---- swapping ----
 * Blocks of SWAP_LEAST to SWAP_MOST bytes can be written out. mem_lock() of
 * one that is out has to bring it back, and cannot fail: so there is a segment,
 * the window, in which nothing else lies. At most MEM_MAX_LOCKS - 1 others are
 * locked then, which leaves a gap that is large enough for any of them. */
#define SWAP_LEAST 1000U            /* bytes of contents */
#define SWAP_MOST 4096U
#define SWAP_NEED NEED(SWAP_MOST)
#define WINDOW_MIN (7U * (SWAP_NEED + 8U))

/* NO_SEG: there is no swapping. */
extern u16 mem_window;
extern MemH mem_keep;               /* not to be written out now */
/* Whether a block of `need` bytes in total may lie in segment i. */
#define SEG_FITS(i, need, top) \
    ((i) != mem_window || (!(top) && (need) <= SWAP_NEED && \
                           (need) >= NEED(SWAP_LEAST)))

/* gusmem.c: room without writing anything out. */
int mem_find_room(u16 need, int top, u16 *seg, u16 *off);
void mem_seg_compact(Seg *s);
u16 mem_seg_find(Seg *s, u16 need, int top);
void mem_release(Seg *s, u16 off);
void mem_put_in(MemH h, u16 seg, u16 off, u16 size);

/* memswap.c. */
void mem_swap_stop(void);
/* As mem_find_room(), but writes blocks out for it. */
int mem_swap_room(u16 need, int top, u16 *seg, u16 *off);
void mem_swap_in(MemH h);           /* does not return if it cannot be read */
void mem_swap_drop(MemH h);         /* the contents are not needed */
#else
#define SEG_FITS(i, need, top) 1
#endif

#endif
