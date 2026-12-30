/* txdir.c -- the chunk directory of a text and the block pools.
 * See tx_int.h for the layout. */
#include "tx_int.h"
#include <string.h>

#define PAGE_BYTES ((u16)(TX_PAGE_ENTS * sizeof(TxEnt)))
#define TOP_STEP 8U         /* records top grows by */

/* ---- pools ---- */

int tx_pool_fill(MemH *pool, u16 size)
{
    MemH h = mem_alloc(size);

    if (h == 0)
        return GE_NOMEM;
    *(MemH *)mem_lock(h) = *pool;
    mem_unlock(h);
    *pool = h;
    return GE_OK;
}

MemH tx_pool_take(MemH *pool, u16 size)
{
    MemH h = *pool;

    if (h == 0) {
        /* The reservation was too low. The tests must notice; elsewhere
         * there is most likely memory left. */
#ifdef GUS_HOST
        return 0;
#else
        return mem_alloc(size);
#endif
    }
    *pool = *(MemH *)mem_lock(h);
    mem_unlock(h);
    return h;
}

void tx_pool_free(MemH *pool)
{
    while (*pool != 0)
        mem_free(tx_pool_take(pool, 0));
}

/* ---- creation ---- */

/* Loads the cursor from entry c.ix of page c.ph; start and para are set. */
static void load_entry(TxCur *c)
{
    const TxEnt *e = (const TxEnt *)mem_lock(c->ph) + c->ix;

    c->h = e->h;
    c->chars = e->chars;
    c->marks = e->marks;
    c->size = c->moff = c->mcnt = 0;
    mem_unlock(c->ph);
}

int tx_dir_new(TxStore *t, MemH first)
{
    TxPage *p;
    TxEnt *e;
    MemH ph = mem_alloc(PAGE_BYTES);

    t->top = mem_alloc((u16)(TOP_STEP * sizeof(TxPage)));
    if (ph == 0 || t->top == 0) {
        mem_free(ph);
        mem_free(t->top);
        return GE_NOMEM;
    }
    t->cap = TOP_STEP;
    t->npages = 1;
    t->len = t->marks = 1;
    e = (TxEnt *)mem_lock(ph);
    e->h = first;
    e->chars = e->marks = 1;
    mem_unlock(ph);
    p = (TxPage *)mem_lock(t->top);
    p->h = ph;
    p->n = 1;
    p->chars = p->marks = 1;
    mem_unlock(t->top);
    memset(&t->c, 0, sizeof t->c);
    t->c.ph = ph;
    t->c.pn = 1;
    load_entry(&t->c);
    return GE_OK;
}

void tx_dir_free(TxStore *t)
{
    TxPage page;
    const TxEnt *e;
    u16 i, k;

    for (i = 0; i < t->npages; i++) {
        page = ((const TxPage *)mem_lock(t->top))[i];
        mem_unlock(t->top);
        e = (const TxEnt *)mem_lock(page.h);
        for (k = 0; k < page.n; k++)
            mem_free(e[k].h);
        mem_unlock(page.h);
        mem_free(page.h);
    }
    mem_free(t->top);
}

/* ---- copying ---- */

/* A copy of a block; 0: no memory. */
static MemH copy_block(MemH h)
{
    const u16 n = mem_size(h);
    const MemH to = mem_alloc(n);

    if (to != 0) {
        memcpy(mem_lock(to), mem_lock(h), n);
        mem_unlock(h);
        mem_unlock(to);
    }
    return to;
}

/* Copies the next page of the directory and its chunks. t counts only what is
 * there, so that it can be freed at any time. */
static int copy_page(TxStore *t, int (*fn)(u16 permille))
{
    TxPage *p = (TxPage *)mem_lock(t->top) + t->npages;
    const MemH from = p->h, to = copy_block(from);
    const u16 n = p->n;
    TxEnt *e;
    MemH h;
    u16 i;
    int rc = to == 0 ? GE_NOMEM : GE_OK;

    if (to != 0) {
        p->h = to;
        p->n = 0;
        t->npages++;
    }
    mem_unlock(t->top);
    for (i = 0; rc == GE_OK && i < n; i++) {
        h = ((const TxEnt *)mem_lock(to))[i].h;
        mem_unlock(to);
        h = copy_block(h);
        if (h == 0)
            return GE_NOMEM;
        e = (TxEnt *)mem_lock(to) + i;
        e->h = h;
        t->c.start += e->chars;             /* only for fn */
        mem_unlock(to);
        ((TxPage *)mem_lock(t->top))[t->npages - 1].n = (u16)(i + 1);
        mem_unlock(t->top);
        if (fn != NULL && (i & 7) == 7)
            rc = fn((u16)(t->c.start / (t->len / 1000 + 1)));
    }
    return rc;
}

int tx_store_copy(TxStore **out, const TxStore *from,
                  int (*fn)(u16 permille))
{
    TxStore *t = (TxStore *)mem_palloc(sizeof *t);
    const TxPage *p;
    int rc = GE_OK;

    *out = NULL;
    if (t == NULL)
        return GE_NOMEM;
    tx_cur_flush(from->self);
    *t = *from;
    t->self = t;
    t->pool = t->pgpool = 0;
    t->npages = 0;
    memset(&t->c, 0, sizeof t->c);
    t->top = copy_block(from->top);
    if (t->top == 0) {
        mem_pfree(t);
        return GE_NOMEM;
    }
    while (t->npages < from->npages && rc == GE_OK)
        rc = copy_page(t, fn);
    if (rc != GE_OK) {
        tx_free(t);
        return rc;
    }
    t->c.start = 0;
    p = (const TxPage *)mem_lock(t->top);
    t->c.ph = p->h;
    t->c.pn = p->n;
    mem_unlock(t->top);
    load_entry(&t->c);
    *out = t;
    return GE_OK;
}

/* ---- counts ---- */

/* Adds to the totals of the cursor's page (modulo 2^32, so a "negative"
 * number subtracts) and stores its number of entries. */
static void add_totals(TxStore *t, u32 chars, u32 marks)
{
    TxPage *p = (TxPage *)mem_lock(t->top) + t->c.pg;

    p->n = t->c.pn;
    p->chars += chars;
    p->marks += marks;
    mem_unlock(t->top);
}

void tx_cur_set(TxStore *t, u16 chars, u16 marks)
{
    TxCur *c = &t->c;

    t->len = t->len - c->chars + chars;
    t->marks = t->marks - c->marks + marks;
    c->chars = chars;
    c->marks = marks;
    c->dirty = 1;
}

void tx_cur_flush(TxStore *t)
{
    TxCur *c = &t->c;
    TxEnt *e;
    u32 dc, dm;

    if (!c->dirty)
        return;
    e = (TxEnt *)mem_lock(c->ph) + c->ix;
    dc = (u32)c->chars - e->chars;
    dm = (u32)c->marks - e->marks;
    e->chars = c->chars;
    e->marks = c->marks;
    mem_unlock(c->ph);
    add_totals(t, dc, dm);
    c->dirty = 0;
}

/* ---- finding ---- */

/* Makes entry 0 of the cursor's page the cursor's entry (not loaded). */
static void page_front(TxCur *c)
{
    c->ix = 0;
    c->start = c->pstart;
    c->para = c->ppara;
}

/* Moves the cursor forward from where it is to the chunk that holds
 * position pos. */
static void walk_pos(TxStore *t, u32 pos)
{
    TxCur *c = &t->c;
    const TxPage *p = (const TxPage *)mem_lock(t->top) + c->pg;
    const TxEnt *e;
    u32 left = pos - c->pstart;

    if (left >= p->chars) {
        do {
            left -= p->chars;
            c->pstart += p->chars;
            c->ppara += p->marks;
            c->pg++;
            p++;
        } while (left >= p->chars);
        page_front(c);
    }
    c->ph = p->h;
    c->pn = p->n;
    mem_unlock(t->top);

    e = (const TxEnt *)mem_lock(c->ph) + c->ix;
    left = pos - c->start;
    while (left >= e->chars) {
        left -= e->chars;
        c->start += e->chars;
        c->para += e->marks;
        c->ix++;
        e++;
    }
    mem_unlock(c->ph);
    load_entry(c);
}

/* The same for mark number k. */
static void walk_mark(TxStore *t, u32 k)
{
    TxCur *c = &t->c;
    const TxPage *p = (const TxPage *)mem_lock(t->top) + c->pg;
    const TxEnt *e;
    u32 left = k - c->ppara;

    if (left >= p->marks) {
        do {
            left -= p->marks;
            c->pstart += p->chars;
            c->ppara += p->marks;
            c->pg++;
            p++;
        } while (left >= p->marks);
        page_front(c);
    }
    c->ph = p->h;
    c->pn = p->n;
    mem_unlock(t->top);

    e = (const TxEnt *)mem_lock(c->ph) + c->ix;
    left = k - c->para;
    while (left >= e->marks) {
        left -= e->marks;
        c->start += e->chars;
        c->para += e->marks;
        c->ix++;
        e++;
    }
    mem_unlock(c->ph);
    load_entry(c);
}

/* Moves the cursor back to the front of its page or of the text. */
static void go_back(TxCur *c, int to_text)
{
    if (to_text) {
        c->pg = 0;
        c->pstart = c->ppara = 0;
    }
    page_front(c);
}

void tx_seek(TxStore *t, u32 pos)
{
    TxCur *c = &t->c;

    if (pos >= c->start) {
        if (pos - c->start < c->chars)
            return;
        tx_cur_flush(t);
    } else {
        tx_cur_flush(t);
        go_back(c, pos < c->pstart);
    }
    walk_pos(t, pos);
}

void tx_seek_mark(TxStore *t, u32 k)
{
    TxCur *c = &t->c;

    if (k >= c->para) {
        if (k - c->para < c->marks)
            return;
        tx_cur_flush(t);
    } else {
        tx_cur_flush(t);
        go_back(c, k < c->ppara);
    }
    walk_mark(t, k);
}

/* ---- adding and removing chunks ---- */

int tx_top_room(TxStore *t, u16 more)
{
    u32 want = (u32)t->npages + more;

    if (want <= t->cap)
        return GE_OK;
    want += TOP_STEP;
    if (want > MEM_BLOCK_MAX / sizeof(TxPage))
        return GE_NOMEM;
    if (mem_resize(t->top, (u16)((u16)want * (u16)sizeof(TxPage))) != GE_OK)
        return GE_NOMEM;
    t->cap = (u16)want;
    return GE_OK;
}

int tx_dir_room(TxStore *t)
{
    TxCur *c = &t->c;
    TxEnt *from, *to;
    TxPage *p;
    MemH h;
    u32 chars = 0, marks = 0;
    u16 i;
    const u16 half = TX_PAGE_ENTS / 2;

    if (c->pn < TX_PAGE_ENTS)
        return GE_OK;
    if (tx_top_room(t, 1) != GE_OK)
        return GE_NOMEM;
    tx_cur_flush(t);
    h = tx_pool_take(&t->pgpool, PAGE_BYTES);
    if (h == 0)
        return GE_NOMEM;
    from = (TxEnt *)mem_lock(c->ph) + half;
    to = (TxEnt *)mem_lock(h);
    for (i = 0; i < half; i++) {
        to[i] = from[i];
        chars += from[i].chars;
        marks += from[i].marks;
    }
    mem_unlock(h);
    mem_unlock(c->ph);

    p = (TxPage *)mem_lock(t->top) + c->pg;
    memmove(p + 2, p + 1,
            (u16)((u16)(t->npages - c->pg - 1) * (u16)sizeof(TxPage)));
    p[0].n = half;
    p[0].chars -= chars;
    p[0].marks -= marks;
    p[1].h = h;
    p[1].n = half;
    p[1].chars = chars;
    p[1].marks = marks;
    c->pn = half;
    if (c->ix >= half) {
        c->pstart += p[0].chars;
        c->ppara += p[0].marks;
        c->pg++;
        c->ix = (u16)(c->ix - half);
        c->ph = h;
    }
    mem_unlock(t->top);
    t->npages++;
    return GE_OK;
}

void tx_dir_add(TxStore *t, int after, MemH h, u16 chars, u16 marks)
{
    TxCur *c = &t->c;
    TxEnt *e;

    tx_cur_flush(t);
    if (after) {
        c->start += c->chars;
        c->para += c->marks;
        c->ix++;
    }
    e = (TxEnt *)mem_lock(c->ph) + c->ix;
    memmove(e + 1, e, (u16)((u16)(c->pn - c->ix) * (u16)sizeof(TxEnt)));
    e->h = h;
    e->chars = chars;
    e->marks = marks;
    mem_unlock(c->ph);
    c->h = h;
    c->chars = chars;
    c->marks = marks;
    c->size = c->moff = c->mcnt = 0;
    c->pn++;
    add_totals(t, chars, marks);
    t->len += chars;
    t->marks += marks;
}

MemH tx_dir_remove(TxStore *t)
{
    TxCur *c = &t->c;
    TxEnt *e;
    TxPage *p;
    MemH h = c->h;

    tx_cur_flush(t);
    e = (TxEnt *)mem_lock(c->ph) + c->ix;
    c->pn--;
    memmove(e, e + 1, (u16)((u16)(c->pn - c->ix) * (u16)sizeof(TxEnt)));
    mem_unlock(c->ph);
    add_totals(t, (u32)0 - c->chars, (u32)0 - c->marks);
    t->len -= c->chars;
    t->marks -= c->marks;
    if (c->pn == 0) {
        mem_free(c->ph);
        t->npages--;
        p = (TxPage *)mem_lock(t->top) + c->pg;
        memmove(p, p + 1,
                (u16)((u16)(t->npages - c->pg) * (u16)sizeof(TxPage)));
        mem_unlock(t->top);
    }
    if (c->ix < c->pn) {
        load_entry(c);              /* the chunk that followed */
    } else {
        go_back(c, 1);
        walk_pos(t, 0);
    }
    return h;
}
