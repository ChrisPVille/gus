/* spdict.c -- lookups in a dictionary file (docs/formats/gsd.md). The index
 * and the code table are in memory; blocks go through a small cache. */
#include "sp_int.h"
#include "guscore.h"
#include "gusos.h"
#include <string.h>

#define HEADER 32
#define BLOCK 1024
#define MAX_BLOCKS 512
#define MAX_CODES 128
#define CODE_LEN 8
#define CODE_0 0x80
#define MARK_END 8          /* bytes below this end the letters of a word */
#define MARK_QUIET 4

#define NCACHE 4
#define NO_BLOCK 0xFFFFU
#define NRECENT 256         /* pairs of recent words, a power of 2 */
#define RECENT_LEN 8        /* a length byte and the word */

/* The memory block: code table, block cache, recent words, index. */
#define AT_CACHE (MAX_CODES * CODE_LEN)
#define AT_RECENT (AT_CACHE + NCACHE * BLOCK)
#define AT_INDEX (AT_RECENT + NRECENT * 2 * RECENT_LEN)

static OsFile file = -1;
static MemH mem;
static u16 nblocks;
static u32 first;           /* file offset of the first block */
static u16 tag[NCACHE];     /* block in each cache slot */
static u16 used_at[NCACHE];
static u16 now;             /* counts cache accesses */
static u16 below[27];       /* blocks whose key begins before 'a' + i */

#define GET16(p) ((u16)(((u16)(p)[0] << 8) | (p)[1]))
u32 spd_reads;

/* ---- opening ---- */

static int read_at(u32 pos, u8 *buf, u16 n)
{
    i16 got;

    if (os_seek(file, (i32)pos, OS_SEEK_SET) < 0)
        return GE_IO;
    got = os_read(file, buf, n);
    return got < 0 ? got : got == (i16)n ? GE_OK : GE_FORMAT;
}

/* Counts the index keys by their first letter. */
static void count_keys(const u8 *index)
{
    u16 i, n = 0;

    for (i = 0; i < GUS_COUNT(below); i++) {
        while (n < nblocks && index[n << 3] < 'a' + i)
            n++;
        below[i] = n;
    }
}

/* Reads the header and the tables that follow it into memory. */
static int load(u32 size)
{
    u8 h[HEADER];
    u8 *m;
    u16 ncodes, tables;
    u32 crc;
    int r = read_at(0, h, HEADER);

    if (r != GE_OK)
        return r;
    if (memcmp(h, "GSD\x1a", 4) != 0)
        return GE_FORMAT;
    if (h[4] != 1)
        return GE_VERSION;
    nblocks = gus_get16(h + 12);
    ncodes = gus_get16(h + 14);
    if (gus_get16(h + 6) != BLOCK || nblocks == 0 || nblocks > MAX_BLOCKS ||
        ncodes > MAX_CODES)
        return GE_FORMAT;
    tables = (u16)(ncodes * CODE_LEN + nblocks * SP_KEY);
    first = (u32)(HEADER + tables + BLOCK - 1) & ~(u32)(BLOCK - 1);
    if (size != first + (u32)nblocks * BLOCK)
        return GE_FORMAT;
    mem = mem_calloc((u16)(AT_INDEX + nblocks * SP_KEY));
    if (mem == 0)
        return GE_NOMEM;
    m = (u8 *)mem_lock(mem);
    crc = gus_crc32(0, h, 16);
    r = read_at(HEADER, m, (u16)(ncodes * CODE_LEN));
    if (r == GE_OK)
        r = read_at((u32)HEADER + ncodes * CODE_LEN, m + AT_INDEX,
                    (u16)(nblocks * SP_KEY));
    if (r == GE_OK) {
        crc = gus_crc32(crc, m, (u16)(ncodes * CODE_LEN));
        crc = gus_crc32(crc, m + AT_INDEX, (u16)(nblocks * SP_KEY));
        if (crc != gus_get32(h + 16))
            r = GE_FORMAT;
        count_keys(m + AT_INDEX);
    }
    mem_unlock(mem);
    return r;
}

int spd_open(const char *path)
{
    OsStat st;
    int r = os_stat(path, &st);

    if (r != GE_OK)
        return r;
    file = os_open(path, OS_RD);
    if (file < 0) {
        r = file;
        file = -1;
        return r;
    }
    spd_reads = 0;
    r = load(st.size);
    if (r == GE_OK)
        spd_forget();
    else
        spd_close();
    return r;
}

void spd_close(void)
{
    if (file >= 0)
        os_close(file);
    file = -1;
    mem_free(mem);
    mem = 0;
}

void spd_forget(void)
{
    u8 *m = (u8 *)mem_lock(mem);
    int i;

    memset(m + AT_RECENT, 0, NRECENT * 2 * RECENT_LEN);
    mem_unlock(mem);
    for (i = 0; i < NCACHE; i++) {
        tag[i] = NO_BLOCK;
        used_at[i] = 0;
    }
    now = 0;
}

/* ---- recent words ----
 * Half of any text is made of a few hundred words. Each word can be in one
 * of two places, the first being for the one used last. */

static u8 *recent_pair(u8 *m, const u8 *text, u16 n)
{
    u16 h = n;

    while (n-- > 0)
        h = (u16)((h << 2) + h + *text++);
    h ^= (u16)(h >> 7);
    return m + AT_RECENT + ((h & (NRECENT - 1)) << 4);
}

static int same(const u8 *slot, const u8 *text, u16 n)
{
    if (*slot++ != n)
        return 0;
    while (n-- > 0)
        if (*slot++ != *text++)
            return 0;
    return 1;
}

/* Puts the word into the first place of a pair. */
static void put_first(u8 *pair, const u8 *text, u16 n)
{
    memcpy(pair + RECENT_LEN, pair, RECENT_LEN);
    *pair++ = (u8)n;
    while (n-- > 0)
        *pair++ = *text++;
}

int spd_recall(const u8 *text, u16 n)
{
    u8 *pair;
    int hit;

    if (n >= RECENT_LEN)
        return 0;
    pair = recent_pair((u8 *)mem_lock(mem), text, n);
    hit = same(pair, text, n);
    if (!hit && same(pair + RECENT_LEN, text, n)) {
        put_first(pair, text, n);
        hit = 1;
    }
    mem_unlock(mem);
    return hit;
}

void spd_remember(const u8 *text, u16 n)
{
    if (n >= RECENT_LEN)
        return;
    put_first(recent_pair((u8 *)mem_lock(mem), text, n), text, n);
    mem_unlock(mem);
}

/* ---- blocks ---- */

/* The last block whose key is not above the word. The first key is empty. */
static u16 which_block(const u8 *index, const u8 *low)
{
    u16 lo = (u16)(below[low[0] - 'a'] - 1), hi = below[low[0] - 'a' + 1], mid;
    const u8 *k, *w;
    int i;

    while ((u16)(hi - lo) > 1) {
        mid = (u16)((lo + hi) >> 1);
        k = index + (mid << 3);
        w = low;
        for (i = SP_KEY; i > 0 && *k == *w; i--) {
            k++;
            w++;
        }
        if (i > 0 && *k > *w)
            hi = mid;
        else
            lo = mid;
    }
    return lo;
}

/* Checks what the search relies on: the end and the starts of the groups. */
static int block_ok(const u8 *b)
{
    u16 end = gus_get16(b), at, prev;
    u8 i, groups = b[2];

    if (groups == 0 || end > BLOCK)
        return 0;
    prev = (u16)(2 + 2 * groups);
    for (i = 0; i < groups; i++) {
        at = GET16(b + 3 + 2 * i);
        if (at <= prev || at >= end)
            return 0;
        prev = at;
    }
    return 1;
}

/* The block, from the cache or the disk; NULL with *err set on failure. */
static const u8 *get_block(u8 *cache, u16 n, int *err)
{
    int i, slot = 0;

    now++;
    for (i = 0; i < NCACHE; i++) {
        if (tag[i] == n) {
            used_at[i] = now;
            return cache + i * BLOCK;
        }
        if ((u16)(now - used_at[i]) > (u16)(now - used_at[slot]))
            slot = i;
    }
    cache += slot * BLOCK;
    tag[slot] = NO_BLOCK;
    spd_reads++;
    *err = read_at(first + (u32)n * BLOCK, cache, BLOCK);
    if (*err == GE_OK && !block_ok(cache))
        *err = GE_FORMAT;
    if (*err != GE_OK)
        return NULL;
    tag[slot] = n;
    used_at[slot] = now;
    return cache;
}

/* ---- searching a block ---- */

typedef struct Search {
    const u8 *codes;
    const u8 *low;          /* the word sought, zero-terminated */
    const u8 *mark;         /* after an equal comparison: the class byte */
    u8 m;                   /* letters of low matched so far */
} Search;

/* Compares the coded letters p[0..n) with the word from its letter s->m on,
 * moving s->m over the equal ones: negative if the entry comes before the
 * word, 0 if the letters are the same, positive if it comes after. */
static int compare(Search *s, const u8 *p, u16 n)
{
    const u8 *w = s->low + s->m, *q;
    const u8 *end = p + n;
    int d = 0;
    u8 c;

    while (p < end) {
        c = *p;
        if (c < MARK_END)
            break;
        p++;
        if (c < CODE_0) {
            if (c != *w) {
                d = c < *w ? -1 : 1;
                break;
            }
            w++;
            continue;
        }
        q = s->codes + ((u16)(c - CODE_0) << 3);
        while (*q != 0 && *q == *w) {   /* the zero after low ends it too */
            q++;
            w++;
        }
        if (*q != 0) {
            d = *q < *w ? -1 : 1;
            break;
        }
    }
    s->m = (u8)(w - s->low);
    s->mark = p;
    return d != 0 ? d : *w == 0 ? 0 : -1;
}

/* Does the dictionary's form (its class byte and what follows, up to end)
 * allow the way the word is written? */
static int allows(const u8 *mark, const u8 *end, const SpWord *w)
{
    u8 cls = mark < end ? (u8)(*mark & 3) : SP_LOWER;
    u8 i;

    if (w->cls == SP_UPPER)
        return 1;
    if (cls != SP_MIXED)
        return w->cls == cls || (w->cls == SP_CAP && cls == SP_LOWER);
    mark++;
    for (i = 0; i < w->n; i++) {
        if (w->text[i] == w->low[i])
            continue;
        if (mark == end || *mark != i)
            return 0;
        mark++;
    }
    return mark == end;
}

/* Writes the word in the dictionary's form. */
static void spell(const u8 *mark, const u8 *end, const SpWord *w, u8 *out)
{
    u8 cls = mark < end ? (u8)(*mark & 3) : SP_LOWER;
    u8 i;

    for (i = 0; i < w->n; i++)
        out[i] = cls == SP_UPPER ? (u8)gus_toupper(w->low[i]) : w->low[i];
    if (cls == SP_CAP)
        out[0] = (u8)gus_toupper(out[0]);
    if (cls == SP_MIXED)
        while (++mark < end)
            if (*mark < w->n)
                out[*mark] = (u8)gus_toupper(out[*mark]);
}

/* The last group of a block whose first word is not after the word sought.
 * These first words are written out, so they share 0 letters. */
static u8 which_group(const u8 *b, Search *s)
{
    u8 lo = 0, hi = b[2], mid;
    const u8 *p;
    u16 n;

    while ((u8)(hi - lo) > 1) {
        mid = (u8)((lo + hi) >> 1);
        p = b + 3 + mid + mid;
        p = b + GET16(p);
        n = (u16)(*p++ & 15);
        if (n == 15)
            n = (u16)(n + *p++);
        s->m = 0;
        if (compare(s, p, n) > 0)
            hi = mid;
        else
            lo = mid;
    }
    return lo;
}

/* Finds the word in a block: with out NULL a form that allows the way it is
 * written, else the first form that may be suggested. Entries that share
 * more letters with their predecessor than the word does come before the
 * word like the predecessor; one that shares fewer comes after it. */
static int search(const u8 *b, Search *s, const SpWord *w, u8 *out)
{
    u8 g = which_group(b, s), c, more;
    const u8 *p = b + 3 + g + g, *stop, *q;
    u16 prefix, n;

    stop = b + (g + 1 < b[2] ? GET16(p + 2) : GET16(b));
    p = b + GET16(p);
    s->m = 0;
    more = 0x10;                /* the least first byte that shares more */
    while (p < stop) {
        c = *p++;
        n = (u16)(c & 15);
        if (c >= more && c < 0xF0 && n != 15) {     /* the quick way over */
            p += n;
            continue;
        }
        prefix = (u16)(c >> 4);
        if (prefix == 15)
            prefix = (u16)(prefix + *p++);
        if (n == 15)
            n = (u16)(n + *p++);
        q = p;
        p += n;
        if (prefix > s->m)
            continue;
        if (prefix < s->m)
            return 0;
        if (p > stop)
            return GE_FORMAT;
        c = *q;
        if (c >= MARK_END && c < CODE_0 && c != w->low[s->m]) {
            if (c > w->low[s->m])
                return 0;
            continue;           /* a letter decided it */
        }
        switch (compare(s, q, n)) {
        case 1:
            return 0;
        case 0:
            if (out == NULL) {
                if (allows(s->mark, p, w))
                    return 1;
            } else if (s->mark == p || !(*s->mark & MARK_QUIET)) {
                spell(s->mark, p, w, out);
                return 1;
            }
            break;
        default:
            break;
        }
        more = (u8)(s->m < 14 ? (s->m + 1) << 4 : 0xF0);
    }
    return 0;
}

static int look_up(const SpWord *w, u8 *out)
{
    u8 *m = (u8 *)mem_lock(mem);
    const u8 *b;
    Search s;
    int r = GE_OK;

    s.codes = m;
    s.low = w->low;
    s.mark = NULL;
    b = get_block(m + AT_CACHE, which_block(m + AT_INDEX, w->low), &r);
    if (b != NULL)
        r = search(b, &s, w, out);
    mem_unlock(mem);
    return r;
}

int spd_find(const SpWord *w)
{
    return look_up(w, NULL);
}

int spd_form(const SpWord *w, u8 *out)
{
    return look_up(w, out);
}
