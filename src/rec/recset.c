/* recset.c -- the records of a set in memory. See rec_int.h. */
#include "rec_int.h"
#include <string.h>

/* ================= texts in a block ================= */

int rec_buf_put(RecBuf *b, u16 at, u16 n, const char *s, u16 k)
{
    u32 len = (u32)b->len - n + k;
    u16 cap;
    char *p;

    if (len >= REC_BUF_MAX)
        return GE_TOOBIG;
    if (len + 1 > b->cap) {
        cap = (u16)GUS_MIN(len + len / 4 + 64, REC_BUF_MAX);
        p = (char *)mem_palloc(cap);
        if (p == NULL)
            return GE_NOMEM;
        if (b->p != NULL)
            memcpy(p, b->p, (u16)(b->len + 1));
        else
            p[0] = 0;
        mem_pfree(b->p);
        b->p = p;
        b->cap = cap;
    }
    if (b->p == NULL)
        return GE_OK;
    memmove(b->p + at + k, b->p + at + n, (u16)(b->len - at - n + 1));
    memcpy(b->p + at, s, k);
    b->len = (u16)len;
    return GE_OK;
}

int rec_buf_add(RecBuf *b, const char *s, u16 n)
{
    return rec_buf_put(b, b->len, 0, s, n);
}

void rec_buf_free(RecBuf *b)
{
    mem_pfree(b->p);
    memset(b, 0, sizeof *b);
}

/* ================= slots ================= */

#define PAGE(s, no) ((s)->page[(no) >> REC_PAGE_BITS])
#define PLACE(no) ((no) & (REC_PAGE - 1))

void rec_slot(const RecSet *s, RecNo no, RecSlot *t)
{
    const MemH h = PAGE(s, no);

    *t = ((const RecSlot *)mem_lock(h))[PLACE(no)];
    mem_unlock(h);
}

void rec_slot_put(RecSet *s, RecNo no, const RecSlot *t)
{
    const MemH h = PAGE(s, no);

    ((RecSlot *)mem_lock(h))[PLACE(no)] = *t;
    mem_unlock(h);
}

RecNo rec_number(RecSet *s)
{
    MemH *h;

    if (s->free != REC_NONE)
        return s->free;
    if (s->top >= REC_MAX)
        return REC_NONE;
    h = &s->page[s->top >> REC_PAGE_BITS];
    if (*h == 0)
        *h = mem_alloc((u16)(REC_PAGE * sizeof(RecSlot)));
    return *h != 0 ? s->top : (RecNo)REC_NONE;
}

/* Found or added last, in any set: a new record is looked for next. */
static RecNo last_no;

void rec_enter(RecSet *s, RecNo no, const RecSlot *t)
{
    RecSlot old;

    if (no == s->free) {
        rec_slot(s, no, &old);
        s->free = old.off;
    } else {
        s->top++;
    }
    rec_slot_put(s, no, t);
    s->count++;
    last_no = no;
    if (t->id >= s->next)
        s->next = t->id + 1;
}

void rec_drop(RecSet *s, RecNo no)
{
    RecSlot t;

    rec_slot(s, no, &t);
    rec_hole(&t);
    t.id = 0;
    t.off = s->free;
    rec_slot_put(s, no, &t);
    s->free = no;
    s->count--;
}

u16 rec_count(const RecSet *s)
{
    if (s->scan != NULL)
        (void)rec_all(s);
    return s->count;
}

u32 rec_id(const RecSet *s, RecNo no)
{
    MemH h;
    u32 id;

    if (no >= s->top)
        return 0;
    h = PAGE(s, no);
    id = ((const RecSlot *)mem_lock(h))[PLACE(no)].id;
    mem_unlock(h);
    if (id != REC_ID_NEW)
        return id;
    /* It gets one at the end of the scan. If that fails it has none. */
    return rec_all(s) == GE_OK ? rec_id(s, no) : 0;
}

/* The record with an id among those from `from` on. */
static RecNo look_from(const RecSet *s, RecNo from, u32 id)
{
    const RecSlot *t;
    u16 n, k;

    for (; from < s->top; from = (u16)(from + n)) {
        n = (u16)GUS_MIN(REC_PAGE - PLACE(from), (u16)(s->top - from));
        t = (const RecSlot *)mem_lock(PAGE(s, from)) + PLACE(from);
        for (k = n; k > 0 && t->id != id; k--)
            t++;
        mem_unlock(PAGE(s, from));
        if (k > 0)
            return (RecNo)(from + n - k);
    }
    return REC_NONE;
}

RecNo rec_look(const RecSet *s, u32 id)
{
    return look_from(s, 0, id);
}

RecNo rec_find(const RecSet *s, u32 id)
{
    RecNo no;
    u16 known = s->top;

    if (id == 0)
        return REC_NONE;
    if (last_no < known && rec_id(s, last_no) == id)
        return last_no;
    if (last_no + 1U < known && rec_id(s, (RecNo)(last_no + 1)) == id)
        return ++last_no;               /* one after the other */
    if (id >= s->next && s->scan == NULL)
        return REC_NONE;                /* a new one, about to be added */
    /* The newest ones are asked for most, and lie at the end. */
    no = known > 2 * REC_PAGE && id >= s->next - REC_PAGE
        ? look_from(s, (RecNo)(known - REC_PAGE), id) : (RecNo)REC_NONE;
    if (no == REC_NONE)
        no = look_from(s, 0, id);
    if (no == REC_NONE && s->scan != NULL) {
        (void)rec_all(s);
        no = look_from(s, 0, id);
    }
    if (no != REC_NONE)
        last_no = no;
    return no;
}

RecNo rec_next(const RecSet *s, RecNo no)
{
    for (no++; ; no++) {                /* REC_NONE + 1 is 0 */
        if (no >= s->top && s->scan != NULL)
            (void)rec_all(s);
        if (no >= s->top)
            return REC_NONE;
        if (rec_id(s, no) != 0)
            return no;
    }
}

/* ================= chunks ================= */

#define WORTH (2 * REC_CHUNK)   /* waste that is worth moving records for */

/* Bytes a record of n bytes takes, with one behind it. */
static u16 room_for(u16 n)
{
    return (u16)((REC_HEAD + n + 2) & ~1U);
}

int rec_chunk_new(RecSet *s, u16 n)
{
    const u16 least = (u16)(sizeof(RecChunk) + room_for(n));
    u16 size = (u16)GUS_MAX(REC_CHUNK, least);
    MemH h = mem_alloc(size);
    RecChunk *c;

    /* On DOS the last 20 KB are in pieces: smaller chunks still fit. */
    while (h == 0 && size > REC_CHUNK / 4 && size > least) {
        size = (u16)GUS_MAX(size / 2, least);
        h = mem_alloc(size);
    }
    if (h == 0)
        return GE_NOMEM;
    c = (RecChunk *)mem_lock(h);
    c->next = s->chunk;
    c->cap = size;
    c->first = c->used = sizeof(RecChunk);
    c->dead = 0;
    c->lo = c->hi = REC_NONE;
    mem_unlock(h);
    s->chunk = h;
    return GE_OK;
}

/* Bytes of the record or hole at p of a written chunk. */
static u16 size_at(const u8 *p)
{
    return room_for(((const u16 *)(const void *)p)[1]);
}

void rec_hole(const RecSlot *t)
{
    RecChunk *c = (RecChunk *)mem_lock(t->h);
    u8 *p = (u8 *)c + t->off - REC_HEAD;

    if (REC_IS_READ(c)) {
        c->dead = (u16)(c->dead + t->len + rec_digits(t->id) + 2);
    } else {
        *(u16 *)(void *)p = REC_NONE;
        c->dead = (u16)(c->dead + size_at(p));
    }
    mem_unlock(t->h);
}

/* Moves the records of a written chunk together. */
static void squeeze(RecSet *s, MemH h)
{
    RecChunk *c = (RecChunk *)mem_lock(h);
    u16 from = c->first, to = from, n, no;
    u8 *base = (u8 *)c;
    RecSlot t;

    for (; from < c->used; from = (u16)(from + n)) {
        n = size_at(base + from);
        no = *(u16 *)(void *)(base + from);
        if (no == REC_NONE)
            continue;
        if (from != to) {
            memmove(base + to, base + from, n);
            rec_slot(s, no, &t);
            t.off = (u16)(to + REC_HEAD);
            rec_slot_put(s, no, &t);
        }
        to = (u16)(to + n);
    }
    c->used = to;
    c->dead = 0;
    mem_unlock(h);
}

/* The same for a read chunk: whole lines, and it gets smaller. */
static void squeeze_read(RecSet *s, MemH h)
{
    RecChunk *c = (RecChunk *)mem_lock(h);
    u16 to = c->first, from, end;
    u8 *base = (u8 *)c;
    RecSlot t;
    RecNo no;

    for (no = c->lo; no < c->hi; no++) {
        rec_slot(s, no, &t);
        if (t.id == 0 || t.h != h)
            continue;
        for (from = t.off; base[from - 1] != '@'; from--)
            ;
        from--;
        for (end = (u16)(t.off + t.len); base[end] != '\n'; end++)
            ;
        end++;
        if (from != to) {
            memmove(base + to, base + from, (u16)(end - from));
            t.off = (u16)(t.off - (from - to));
            rec_slot_put(s, no, &t);
        }
        to = (u16)(to + (end - from));
    }
    c->used = to;
    c->cap = (u16)(to + 1);
    c->dead = 0;
    mem_unlock(h);
    (void)mem_resize(h, (u16)(to + 1));
}

/* Takes the waste out of the read chunk that has the most, if it is at least
 * `least` bytes. Returns 0 if there is none. */
static int squeeze_most(RecSet *s, u16 least)
{
    RecChunk *c;
    MemH h, next, best = 0;

    for (h = s->chunk; h != 0; h = next) {
        c = (RecChunk *)mem_lock(h);
        next = c->next;
        if (REC_IS_READ(c) && c->dead >= least) {
            least = c->dead;
            best = h;
        }
        mem_unlock(h);
    }
    if (best != 0)
        squeeze_read(s, best);
    return best != 0;
}

/* Makes the first chunk a written one with room for `need` bytes: the one with
 * the most room if it is worth it, or a new one. n is the length of the
 * record. */
static int make_room(RecSet *s, u16 need, u16 n)
{
    MemH h, prev = 0, best = 0, before = 0;
    u16 most = (u16)GUS_MAX(need, REC_CHUNK / 4) - 1, k;
    RecChunk *c;

    for (h = s->chunk; h != 0; ) {
        c = (RecChunk *)mem_lock(h);
        k = (u16)(REC_IS_READ(c) ? 0 : c->cap - c->used + c->dead);
        if (k > most) {
            most = k;
            best = h;
            before = prev;
        }
        prev = h;
        h = c->next;
        mem_unlock(prev);
    }
    if (best == 0) {
        (void)squeeze_most(s, WORTH);
        while (rec_chunk_new(s, n) != GE_OK)
            if (!rec_views_trim(s) && !squeeze_most(s, 64) &&
                !rec_keys_trim(s))
                return GE_NOMEM;
        return GE_OK;
    }
    if (before != 0) {
        c = (RecChunk *)mem_lock(best);
        h = c->next;
        c->next = s->chunk;
        mem_unlock(best);
        c = (RecChunk *)mem_lock(before);
        c->next = h;
        mem_unlock(before);
        s->chunk = best;
    }
    squeeze(s, best);
    return GE_OK;
}

/* A place for n bytes in the first chunk. Returns its address; the chunk is
 * locked. NULL without memory. */
static u8 *place(RecSet *s, RecNo no, u16 n, RecSlot *t)
{
    u16 need = room_for(n);
    RecChunk *c = NULL;
    u16 *p;

    if (s->chunk != 0) {
        c = (RecChunk *)mem_lock(s->chunk);
        if (REC_IS_READ(c) || (u16)(c->cap - c->used) < need) {
            mem_unlock(s->chunk);
            c = NULL;
        }
    }
    if (c == NULL) {
        if (make_room(s, need, n) != GE_OK)
            return NULL;
        c = (RecChunk *)mem_lock(s->chunk);
    }
    t->h = s->chunk;
    t->off = (u16)(c->used + REC_HEAD);
    t->len = n;
    p = (u16 *)(void *)((u8 *)c + c->used);
    p[0] = no;
    p[1] = n;
    c->used = (u16)(c->used + need);
    ((u8 *)(p + 2))[n] = '\n';
    return (u8 *)(p + 2);
}

/* ================= bytes of records ================= */

const u8 *rec_lock(const RecSet *s, RecNo no, u16 *len, MemH *h)
{
    const MemH page = PAGE(s, no);
    const RecSlot *t = (const RecSlot *)mem_lock(page) + PLACE(no);
    const u16 off = t->off;

    *h = t->h;
    *len = t->len;
    mem_unlock(page);
    return (const u8 *)mem_lock(*h) + off;
}

const u8 *rec_col(const u8 *p, const u8 *end, int f, u16 *n)
{
    const u8 *q = p;

    /* The byte at the end stops these loops, a tab counts, and any other
     * byte that stops them is a part of a value. */
    while (f > 0) {
        while (!REC_ENDS(*q))
            q++;
        if (q >= end) {
            *n = 0;
            return end;
        }
        f -= *q++ == '\t';
    }
    for (p = q; ; q++) {
        while (!REC_ENDS(*q))
            q++;
        if (q >= end || *q == '\t')
            break;
    }
    *n = (u16)(q - p);
    return p;
}

int rec_put(RecSet *s, RecNo no, const u8 *p, u16 n, RecSlot *t)
{
    u8 *q;

    if (n > REC_SIZE_MAX)
        return GE_TOOBIG;
    q = place(s, no, n, t);
    if (q == NULL)
        return GE_NOMEM;
    memcpy(q, p, n);
    mem_unlock(t->h);
    return GE_OK;
}

/* Bytes in front of column f, those after it, and the tabs that are missing
 * when a value of n bytes takes its place. No tabs stay at the end. */
static void around(const u8 *p, u16 len, int f, u16 n, u16 *a, u16 *tabs,
                   u16 *b)
{
    const u8 *end = p + len, *q;
    u16 k = 0, have;

    for (q = p; f > 0 && q < end; q++)
        if (*q == '\t')
            f--;
    *tabs = (u16)f;                     /* q is the start of the column */
    *a = (u16)(q - p);
    (void)rec_col(q, end, 0, &have);
    *b = (u16)(*a + have);
    for (q = p + *b; q < end && *q == '\t'; q++)
        ;
    if (q == end)
        *b = len;                       /* nothing but tabs follows */
    if (n == 0 && *b == len) {
        *tabs = 0;
        for (k = *a; k > 0 && p[k - 1] == '\t'; k--)
            ;
        *a = k;
    }
}

int rec_put_col(RecSet *s, RecNo no, int f, const u8 *p, u16 n)
{
    u16 len, a, b, tabs, i;
    u32 want;
    MemH h;
    const u8 *old = rec_lock(s, no, &len, &h);
    RecSlot was, t;
    u8 *q;

    around(old, len, f, n, &a, &tabs, &b);
    mem_unlock(h);
    want = (u32)a + tabs + n + (len - b);
    if (want > REC_SIZE_MAX)
        return GE_TOOBIG;
    t.id = rec_id(s, no);
    q = place(s, no, (u16)want, &t);
    if (q == NULL)
        return GE_NOMEM;
    /* Making room may have moved the old place. It can be in the chunk that
     * is locked. */
    rec_slot(s, no, &was);
    old = was.h == t.h ? q - t.off : (u8 *)mem_lock(was.h);
    old += was.off;
    memcpy(q, old, a);
    q += a;
    for (i = tabs; i > 0; i--)
        *q++ = '\t';
    memcpy(q, p, n);
    memcpy(q + n, old + b, (u16)(len - b));
    if (was.h != t.h)
        mem_unlock(was.h);
    mem_unlock(t.h);
    rec_hole(&was);
    rec_slot_put(s, no, &t);
    return GE_OK;
}

int rec_swap_cols(RecSet *s, int a, int b)
{
    const u8 *p, *q;
    u16 len, na, nb;
    u8 *val = (u8 *)mem_palloc(2 * REC_TEXT_MAX);
    MemH h;
    RecNo no;
    int rc = val != NULL ? GE_OK : GE_NOMEM;

    for (no = REC_NONE; rc == GE_OK &&
         (no = rec_next(s, no)) != REC_NONE; ) {
        p = rec_lock(s, no, &len, &h);
        q = rec_col(p, p + len, a, &na);
        na = (u16)GUS_MIN(na, REC_TEXT_MAX);
        memcpy(val, q, na);
        q = rec_col(p, p + len, b, &nb);
        nb = (u16)GUS_MIN(nb, REC_TEXT_MAX);
        memcpy(val + na, q, nb);
        mem_unlock(h);
        if (na + nb == 0)
            continue;
        rc = rec_put_col(s, no, a, val + na, nb);
        if (rc == GE_OK)
            rc = rec_put_col(s, no, b, val, na);
    }
    mem_pfree(val);
    return rc;
}

/* ================= stored text ================= */

u16 rec_encode(const char *text, int memo, u8 *out, u16 size)
{
    u16 n = 0;
    u8 c, e;

    for (; (c = (u8)*text) != 0; text++) {
        e = 0;
        if (c == '\r')
            continue;
        if (c == '\n' && !memo)
            c = ' ';
        if (c == '\n')
            e = 'n';
        else if (c == '\t')
            e = 't';
        else if (c == '\\')
            e = '\\';
        if (e) {
            if (n < size)
                out[n] = '\\';
            n++;
            c = e;
        }
        if (n < size)
            out[n] = c;
        if (++n > REC_SIZE_MAX)         /* too long whatever follows */
            break;
    }
    return n;
}

u16 rec_decode(const u8 *p, u16 n, char *buf, u16 size)
{
    const u8 *end = p + n;
    u16 k = 0;
    u8 c;

    while (p < end) {
        c = *p++;
        if (c == '\\' && p < end) {
            if (*p == 'n')
                c = '\n';
            else if (*p == 't')
                c = '\t';
            if (c != '\\' || *p == '\\')
                p++;                    /* another one stays as it is */
        }
        if (k + 1U < size)
            buf[k] = (char)c;
        k++;
    }
    if (size > 0)
        buf[k < size ? k : size - 1] = 0;
    return k;
}

u16 rec_get(const RecSet *s, RecNo no, int field, char *buf, u16 size)
{
    const u8 *p;
    u16 len, n;
    MemH h;

    if (size > 0)
        buf[0] = 0;
    if (no >= s->top || field < 0 || rec_id(s, no) == 0)
        return 0;
    p = rec_lock(s, no, &len, &h);
    p = rec_col(p, p + len, field, &n);
    n = rec_decode(p, n, buf, size);
    mem_unlock(h);
    return n;
}

int rec_get_num(const RecSet *s, RecNo no, int field, i32 *v)
{
    const u8 *p;
    u16 len, n;
    MemH h;
    int r;

    *v = 0;
    if (no >= s->top || field < 0 || field >= s->nfields ||
        rec_id(s, no) == 0)
        return 0;
    p = rec_lock(s, no, &len, &h);
    p = rec_col(p, p + len, field, &n);
    r = rec_num_of(s->field[field].type, s->field[field].args, p, n, v);
    mem_unlock(h);
    return r;
}
