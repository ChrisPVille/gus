/* gusmem.h -- ICD-2, the memory layer.
 *
 * All working memory of a session is taken at start-up (design rule 5) as
 * segments of at most 32 KB from os_seg_alloc(), and handed out as blocks
 * reached by handle (design rule 4). A block is addressed only between
 * mem_lock() and mem_unlock(); between those the layer is free to move it
 * (compaction) or, on DOS, to write it to a swap file (mem_swap_start). A
 * block moves in mem_compact(), and in every call that allocates or, with
 * swapping, locks one.
 *
 * Rules for callers:
 *  - at most MEM_MAX_LOCKS blocks are locked at any moment, and locks do
 *    not nest on one handle;
 *  - no pointer into a block survives its mem_unlock();
 *  - GE_NOMEM / handle 0 must be handled: the operation is refused and the
 *    document stays intact.
 */
#ifndef GUSMEM_H
#define GUSMEM_H

#include "gus.h"

typedef u16 MemH;               /* 0 is never a valid handle */

#define MEM_BLOCK_MAX 32752U    /* largest block */
#define MEM_MAX_LOCKS 4

/* Reserves up to `bytes` of working memory from the OS layer, in segments.
 * max_handles is rounded up to a multiple of 256 (0 = default 2048).
 * Returns GE_OK if at least min_bytes were obtained, else GE_NOMEM.
 * Calling it again after mem_shutdown() is allowed (tests do).
 * Only the first segment is put to use at once; the others are taken into
 * use when room is needed, before anything is compacted (DR-15). */
int mem_init(u32 bytes, u32 min_bytes, u16 max_handles);
void mem_shutdown(void);
/* Idle-time work after start-up: makes the next 16 KB of the program or, when
 * all of that is there, one more page (4 KB) of its variables or then of the
 * reserved memory resident, so that later calls and allocations do not wait
 * for the system.
 * Returns 1 while there is more to do, 0 when all of it is resident. About
 * 8 ms a page on the CMMC-68, 50 ms for 16 KB from the disk; nothing on DOS. */
int mem_warm(void);

/* Allocates a block of 1..MEM_BLOCK_MAX bytes. Contents are undefined.
 * Returns 0 when memory or handles are exhausted. */
MemH mem_alloc(u16 size);
/* Same, zero-filled. */
MemH mem_calloc(u16 size);
void mem_free(MemH h);          /* h == 0 is ignored */
u16 mem_size(MemH h);
/* Changes the size keeping the first min(old, new) bytes. The block must be
 * unlocked and may move. On GE_NOMEM the block is unchanged. */
int mem_resize(MemH h, u16 size);

/* Address of the block, valid until mem_unlock(h). */
void *mem_lock(MemH h);
void mem_unlock(MemH h);

/* The same without the calls, which are most of the cost on the 68010. The
 * build host keeps the functions, which check their use, and so does DOS,
 * where code space is short. h is evaluated twice. mem_slots_ is for these
 * macros only: the address of a block's contents is in its handle's slot, and
 * the lock count in the 16 bits before the contents (gusmem.c). */
#if !defined(GUS_HOST) && UINT_MAX > 0xFFFFU
extern u8 *mem_slots_;
#define MEM_AT_(h) (*(u8 **)(void *)(mem_slots_ + (i16)(h)))
#define mem_lock(h) \
    (++((u16 *)(void *)MEM_AT_(h))[-1], (void *)MEM_AT_(h))
#define mem_unlock(h) ((void)--((u16 *)(void *)MEM_AT_(h))[-1])
#endif

/* Small fixed objects (window structures, list nodes) come from the same
 * budget but are never moved: a pointer allocator on top of the segments.
 * mem_palloc returns NULL when out of memory; size <= MEM_BLOCK_MAX. */
void *mem_palloc(u16 size);
void *mem_pcalloc(u16 size);
void mem_pfree(void *p);        /* NULL is ignored */

/* Accounting, in bytes, for resource cards and for refusing documents. */
u32 mem_total(void);            /* obtained at mem_init */
u32 mem_used(void);             /* in blocks and pointer allocations now */
u32 mem_peak(void);             /* high-water mark of mem_used */
void mem_peak_reset(void);
u32 mem_avail(void);            /* free bytes in total (may be fragmented) */
u16 mem_largest(void);          /* largest block that can be allocated now */
u16 mem_locks(void);            /* blocks locked right now (for asserts) */

/* Moves unlocked handle blocks together to merge free space. Only handle
 * blocks move; pointer allocations stay. Called by the layer itself when an
 * allocation would otherwise fail, and by idle-time code. */
void mem_compact(void);

/* ---- the swap file (LT-9) ----
 * For documents larger than memory, on DOS: when memory is full, blocks of
 * 1,000 to 4,096 bytes that were not locked lately are written to a file in the
 * directory for temporary files, and read back by mem_lock(). So nearly all
 * calls stay as they are; mem_lock() may then take as long as reading some KB
 * and writing as many. Larger and smaller blocks and pointer allocations stay
 * in memory, and mem_avail() and mem_largest() count memory only: whoever sizes
 * a cache by them does not fill the disk with it.
 *
 * Call it once after mem_init(), before the first allocation; it sets aside
 * 2 bytes for each KB. max_kb: how large the file may get, at most 2,048. The
 * file is made when it is needed first, and removed by mem_shutdown(); one that
 * a crash left is removed here. It is as large as all swapped and swappable
 * blocks together, so that no block fails to find room in it later: when the
 * disk is full, allocations fail as if there were no swap file. If it cannot be
 * read (a disk taken out) the program ends with a message; the journals have
 * the work.
 * Where there is EMS or XMS memory (LT-2, os_xmem_open) blocks go there first,
 * without a file and without waiting for a disk; the file takes what finds no
 * room there. Together at most 2 MB. max_kb 0: only that memory (GE_RANGE if
 * there is none).
 * GE_UNSUPPORTED where the system does this itself (the CMMC-68), GE_NOMEM if
 * there is too little memory for it (about 64 KB). */
int mem_swap_start(u16 max_kb);
typedef struct MemSwapInfo {
    u32 out, in;                /* blocks written and read so far */
    u32 bytes;                  /* in blocks that are out now */
    u16 file_kb;                /* size of the file */
    u16 xmem_kb;                /* memory beyond 640 KB that is used */
} MemSwapInfo;
void mem_swap_info(MemSwapInfo *i);

/* Checks the allocator's internal consistency (tests, debug builds).
 * Returns GE_OK or GE_INTERNAL. */
int mem_check(void);

#endif
