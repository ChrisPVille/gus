/* splist.c -- short word lists in memory: the personal dictionary and the
 * words ignored in this session. One block holds the offsets of the words,
 * in alphabetical order without regard to case, and then the words as given,
 * each after a length byte, in the order they came. */
#include "sp_int.h"
#include "guscore.h"
#include <string.h>

#define GROW 512

void spl_init(SpList *l, u16 max, u16 limit)
{
    l->h = 0;
    l->count = 0;
    l->max = max;
    l->used = (u16)(max * 2);
    l->limit = limit;
}

void spl_free(SpList *l)
{
    mem_free(l->h);
    l->h = 0;
    l->count = 0;
    l->used = (u16)(l->max * 2);
}

/* Compares a listed word with w, both in lower case. */
static int compare(const u8 *e, const SpWord *w)
{
    u8 i, n = *e++;
    int d;

    for (i = 0; i < n && i < w->n; i++) {
        d = gus_tolower(e[i]) - w->low[i];
        if (d != 0)
            return d;
    }
    return (int)n - (int)w->n;
}

/* Position of the first listed word that is not before w. */
static u16 position(const SpList *l, const u8 *b, const SpWord *w)
{
    const u16 *off = (const u16 *)(const void *)b;
    u16 lo = 0, hi = l->count, mid;

    while (lo < hi) {
        mid = (u16)((lo + hi) >> 1);
        if (compare(b + off[mid], w) < 0)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    return lo;
}

static int is_lower(const u8 *p, u8 n)
{
    while (n-- > 0)
        if (gus_isupper(*p++))
            return 0;
    return 1;
}

/* Does the listed form e allow the way w is written? */
static int allows(const u8 *e, const SpWord *w)
{
    return w->cls == SP_UPPER || memcmp(e + 1, w->text, w->n) == 0 ||
           (w->cls == SP_CAP && is_lower(e + 1, *e));
}

/* As look_up in spdict.c. */
static int look_up(const SpList *l, const SpWord *w, u8 *out)
{
    const u8 *b, *e;
    const u16 *off;
    u16 i;
    int found = 0;

    if (l->count == 0)
        return 0;
    b = (const u8 *)mem_lock(l->h);
    off = (const u16 *)(const void *)b;
    for (i = position(l, b, w); i < l->count && !found; i++) {
        e = b + off[i];
        if (compare(e, w) != 0)
            break;
        if (out != NULL)
            memcpy(out, e + 1, w->n);
        found = out != NULL || allows(e, w);
    }
    mem_unlock(l->h);
    return found;
}

int spl_find(const SpList *l, const SpWord *w)
{
    return look_up(l, w, NULL);
}

int spl_form(const SpList *l, const SpWord *w, u8 *out)
{
    return look_up(l, w, out);
}

/* Makes the block big enough for `size` bytes. */
static int reserve(SpList *l, u16 size)
{
    u16 want;

    if (size > l->limit)
        return GE_TOOBIG;
    if (l->h != 0 && size <= mem_size(l->h))
        return GE_OK;
    want = GUS_MIN((u16)(size + GROW), l->limit);
    if (l->h != 0)
        return mem_resize(l->h, want);
    l->h = mem_alloc(want);
    return l->h != 0 ? GE_OK : GE_NOMEM;
}

int spl_add(SpList *l, const SpWord *w)
{
    u8 *b;
    u16 *off;
    u16 at;
    int r;

    if (spl_find(l, w))
        return GE_OK;
    if (l->count == l->max)
        return GE_TOOBIG;
    r = reserve(l, (u16)(l->used + 1 + w->n));
    if (r != GE_OK)
        return r;
    b = (u8 *)mem_lock(l->h);
    off = (u16 *)(void *)b;
    at = position(l, b, w);
    memmove(off + at + 1, off + at, (u16)(l->count - at) * sizeof *off);
    off[at] = l->used;
    b[l->used] = w->n;
    memcpy(b + l->used + 1, w->text, w->n);
    l->used = (u16)(l->used + 1 + w->n);
    l->count++;
    mem_unlock(l->h);
    return GE_OK;
}
