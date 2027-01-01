/* txstore.c -- the text store: chunks of characters and attribute runs.
 *
 * CHUNK BLOCK (a multiple of 4 bytes, at most TX_CHUNK)
 *
 *   u16 gap       characters before the gap
 *   u16 runs      number of attribute runs
 *   characters before the gap
 *   free space
 *   characters after the gap
 *   TxRun[runs]   up to the end of the block
 *
 * The gap stays where the last insertion or deletion was, so typing moves no
 * text. Runs are never empty, their lengths add up to the characters of the
 * chunk, and neighbouring runs differ in attribute. Paragraph marks take
 * part in runs like any character. The number of characters is in the
 * directory (tx_int.h).
 */
#include "tx_fmt.h"
#include "guscore.h"
#include <string.h>

typedef struct TxRun {
    u16 len;
    u16 attr;
} TxRun;

#define HEAD 4U                             /* gap and runs */
#define RUN 4U                              /* bytes of one TxRun */
#define ROUND(n) ((u16)(((n) + 3U) & ~3U))
#define SLACK 128U          /* free bytes a grown or trimmed block gets */
#define LOOSE 512U          /* free bytes that make a block worth trimming */
#define SMALL 512U          /* a chunk using less looks for a neighbour */
#define JOINED 1536U        /* the most a joined chunk may use */
#define BIG 256U            /* bytes that make a change a big one */

/* An open (locked) chunk. Character i is a[i] before the gap, b[i] after. */
typedef struct View {
    u16 *head;
    u8 *a, *b;
    TxRun *r;
    u16 gap, runs, chars;
    u16 room;               /* free bytes */
} View;

/* ================= inside one chunk ================= */

static void view_open(View *v, MemH h, u16 chars, u16 size)
{
    u8 *base = (u8 *)mem_lock(h);

    v->head = (u16 *)(void *)base;
    v->gap = v->head[0];
    v->runs = v->head[1];
    v->chars = chars;
    v->a = base + HEAD;
    v->r = (TxRun *)(void *)(base + size) - v->runs;
    v->room = (u16)(size - HEAD - (u16)(v->runs * RUN) - chars);
    v->b = v->a + v->room;
}

/* Opens the cursor's chunk. */
static void view_cur(TxStore *t, View *v)
{
    if (t->c.size == 0)
        t->c.size = mem_size(t->c.h);
    view_open(v, t->c.h, t->c.chars, t->c.size);
}

static void view_close(const View *v, MemH h)
{
    v->head[0] = v->gap;
    v->head[1] = v->runs;
    mem_unlock(h);
}

/* Bytes in use, header included. */
static u16 view_used(const View *v)
{
    return (u16)(HEAD + v->chars + v->runs * RUN);
}

static void gap_to(View *v, u16 off)
{
    if (off < v->gap)
        memmove(v->b + off, v->a + off, (u16)(v->gap - off));
    else if (off > v->gap)
        memmove(v->a + v->gap, v->b + v->gap, (u16)(off - v->gap));
    v->gap = off;
}

/* Contiguous characters from off, at most up to `to`: address and count. */
static const u8 *piece(const View *v, u16 off, u16 to, u16 *n)
{
    if (off < v->gap) {
        *n = (u16)(GUS_MIN(to, v->gap) - off);
        return v->a + off;
    }
    *n = (u16)(to - off);
    return v->b + off;
}

static void copy_out(const View *v, u16 off, u8 *dst, u16 n)
{
    const u8 *p;
    u16 k, to = (u16)(off + n);

    while (off < to) {
        p = piece(v, off, to, &k);
        tx_copy(dst, p, k);
        dst += k;
        off = (u16)(off + k);
    }
}

/* Offset of the first mark in [off, to), or `to`. */
static u16 mark_after(const View *v, u16 off, u16 to)
{
    const u8 *p, *q;
    u16 k;

    while (off < to) {
        p = piece(v, off, to, &k);
        q = tx_scan_byte(p, p + k, '\n');
        if (q != p + k)
            return (u16)(off + (u16)(q - p));
        off = (u16)(off + k);
    }
    return to;
}

/* 1 + offset of the last mark before off, or 0. */
static u16 mark_before(const View *v, u16 off)
{
    const u8 *p;

    for (p = v->b + off; off > v->gap; off--)
        if (*--p == '\n')
            return off;
    for (p = v->a + off; off > 0; off--)
        if (*--p == '\n')
            return off;
    return 0;
}

static u16 count_marks(const View *v, u16 off, u16 to)
{
    const u8 *p;
    u16 k, n = 0;

    while (off < to) {
        p = piece(v, off, to, &k);
        off = (u16)(off + k);
        for (; k > 0; k--)
            if (*p++ == '\n')
                n++;
    }
    return n;
}

/* Marks before off in the cursor's chunk, counted from the place asked for
 * last time. */
static u16 marks_to(TxStore *t, const View *v, u16 off)
{
    TxCur *c = &t->c;

    if (off < c->moff / 2)
        c->moff = c->mcnt = 0;
    if (off >= c->moff)
        c->mcnt = (u16)(c->mcnt + count_marks(v, c->moff, off));
    else
        c->mcnt = (u16)(c->mcnt - count_marks(v, off, c->moff));
    c->moff = off;
    return c->mcnt;
}

/* ---- runs ---- */

/* Index of the run that holds the character at off (< chars); *at is the
 * offset where the run starts. */
static u16 run_at(const View *v, u16 off, u16 *at)
{
    const TxRun *r = v->r;
    u16 left = off;

    while (left >= r->len) {
        left = (u16)(left - r->len);
        r++;
    }
    *at = (u16)(off - left);
    return (u16)(r - v->r);
}

/* Makes room for k runs before run i. */
static void runs_open(View *v, u16 i, u16 k)
{
    u16 bytes = (u16)(k * RUN);
    u8 *tail = v->b + v->gap;

    memmove(tail - bytes, tail, (u16)(v->chars - v->gap));
    memmove(v->r - k, v->r, (u16)(i * RUN));
    v->r -= k;
    v->b -= bytes;
    v->room = (u16)(v->room - bytes);
    v->runs = (u16)(v->runs + k);
}

/* Removes k runs from run i on. */
static void runs_close(View *v, u16 i, u16 k)
{
    u16 bytes = (u16)(k * RUN);
    u8 *tail = v->b + v->gap;

    if (k == 0)
        return;
    memmove(v->r + k, v->r, (u16)(i * RUN));
    memmove(tail + bytes, tail, (u16)(v->chars - v->gap));
    v->r += k;
    v->b += bytes;
    v->room = (u16)(v->room + bytes);
    v->runs = (u16)(v->runs - k);
}

/* Accounts for n characters with attribute attr put in at off. */
static void runs_insert(View *v, u16 off, u16 n, u16 attr)
{
    TxRun *r = v->r;
    u16 i = 0, k = off, rest;

    /* The run that holds off or ends there; k is the place in it. */
    while (k > 0 && k > r[i].len) {
        k = (u16)(k - r[i].len);
        i++;
    }
    if (i < v->runs && r[i].attr == attr) {
        r[i].len = (u16)(r[i].len + n);
        return;
    }
    if (k > 0 && k < r[i].len) {
        rest = (u16)(r[i].len - k);
        r[i].len = k;
        runs_open(v, (u16)(i + 1), 2);
        r = v->r + i;
        r[2].len = rest;
        r[2].attr = r[0].attr;
        i++;
    } else {
        if (k > 0) {
            i++;
            if (i < v->runs && r[i].attr == attr) {
                r[i].len = (u16)(r[i].len + n);
                return;
            }
        }
        runs_open(v, i, 1);
    }
    v->r[i].len = n;
    v->r[i].attr = attr;
}

/* Accounts for n characters taken out at off. */
static void runs_delete(View *v, u16 off, u16 n)
{
    TxRun *r = v->r;
    u16 at, i = run_at(v, off, &at), k = (u16)(off - at), first;

    if (k > 0) {
        k = (u16)GUS_MIN(r[i].len - k, n);
        r[i].len = (u16)(r[i].len - k);
        n = (u16)(n - k);
        i++;
    }
    for (first = i; n > 0 && r[i].len <= n; i++)
        n = (u16)(n - r[i].len);
    if (n > 0)
        r[i].len = (u16)(r[i].len - n);
    runs_close(v, first, (u16)(i - first));
    r = v->r + first;
    if (first > 0 && first < v->runs && r[-1].attr == r[0].attr) {
        r[-1].len = (u16)(r[-1].len + r[0].len);
        runs_close(v, first, 1);
    }
}

/* The runs of a chunk as an attribute change would leave them. */
#define NEW_MAX (TX_CHUNK / RUN)
static TxRun new_run[NEW_MAX];
static u16 new_count;       /* may exceed NEW_MAX: then the rest is lost */
static u16 new_attr;        /* of the last run */

static void new_emit(u16 len, u16 attr)
{
    if (new_count == 0 || attr != new_attr) {
        if (new_count < NEW_MAX) {
            new_run[new_count].len = 0;
            new_run[new_count].attr = attr;
        }
        new_count++;
        new_attr = attr;
    }
    if (new_count <= NEW_MAX)
        new_run[new_count - 1].len = (u16)(new_run[new_count - 1].len + len);
}

/* Computes the runs after (attr & ~mask) | value on the paragraph marks, or
 * on the other characters, of [from, to). */
static void new_runs(const View *v, u16 from, u16 to, u16 mask, u16 value,
                     int on_marks)
{
    u16 i, p, q, end, stop, attr, changed;

    new_count = 0;
    end = 0;
    for (i = 0; i < v->runs; i++) {
        p = end;
        end = (u16)(end + v->r[i].len);
        attr = v->r[i].attr;
        changed = (u16)((attr & ~mask) | value);
        if (end > from && p < to && changed != attr) {
            if (p < from) {
                new_emit((u16)(from - p), attr);
                p = from;
            }
            stop = GUS_MIN(end, to);
            while (p < stop) {
                q = mark_after(v, p, stop);
                if (q > p)
                    new_emit((u16)(q - p), on_marks ? attr : changed);
                if (q < stop) {
                    new_emit(1, on_marks ? changed : attr);
                    q++;
                }
                p = q;
            }
        }
        if (p < end)
            new_emit((u16)(end - p), attr);
    }
}

/* ================= blocks ================= */

/* Changes the size of a chunk's block. Making it smaller (never below what
 * is in use) does not fail. */
static int set_size(TxStore *t, MemH h, u16 chars, u16 size)
{
    u16 old = mem_size(h), tail;
    u16 *head;
    u8 *base;

    if (size > old && mem_resize(h, size) != GE_OK)
        return GE_NOMEM;
    if (size != old) {
        head = (u16 *)mem_lock(h);
        base = (u8 *)head;
        tail = (u16)(chars - head[0] + head[1] * RUN);
        memmove(base + size - tail, base + old - tail, tail);
        mem_unlock(h);
    }
    if (size < old)
        (void)mem_resize(h, size);
    if (h == t->c.h)
        t->c.size = 0;
    return GE_OK;
}

static void new_chunk(MemH h)
{
    u16 *head = (u16 *)mem_lock(h);

    head[0] = head[1] = 0;
    mem_unlock(h);
}

/* Cuts the cursor's chunk in two at off (0 < off < chars). The cursor stays
 * on the first part. */
static int split(TxStore *t, u16 off)
{
    View v, w;
    MemH h;
    u16 n = (u16)(t->c.chars - off), i, at, runs, before, marks;

    if (tx_dir_room(t) != GE_OK)
        return GE_NOMEM;
    h = tx_pool_take(&t->pool, TX_CHUNK);
    if (h == 0)
        return GE_NOMEM;
    new_chunk(h);
    view_cur(t, &v);
    before = marks_to(t, &v, off);
    marks = (u16)(t->c.marks - before);
    i = run_at(&v, off, &at);
    runs = (u16)(v.runs - i);
    view_open(&w, h, 0, mem_size(h));
    runs_open(&w, 0, runs);
    memcpy(w.r, v.r + i, (u16)(runs * RUN));
    w.r[0].len = (u16)(w.r[0].len - (off - at));
    copy_out(&v, off, w.b - n, n);
    view_close(&w, h);

    gap_to(&v, off);
    v.chars = off;
    v.b += n;
    runs_delete(&v, off, n);
    view_close(&v, t->c.h);
    tx_cur_set(t, off, before);
    tx_dir_add(t, 1, h, n, marks);
    tx_seek(t, t->c.start - 1);
    return GE_OK;
}

/* The offset that halves the bytes of the cursor's chunk. */
static u16 middle(TxStore *t)
{
    View v;
    u16 i, left, off = 0;

    view_cur(t, &v);
    left = (u16)((v.chars + v.runs * RUN) / 2);
    for (i = 0; left > v.r[i].len + RUN; i++) {
        left = (u16)(left - v.r[i].len - RUN);
        off = (u16)(off + v.r[i].len);
    }
    if (left > RUN)
        off = (u16)(off + left - RUN);
    view_close(&v, t->c.h);
    if (off == 0)
        off = 1;
    return (u16)GUS_MIN(off, t->c.chars - 1);
}

/* Joins the cursor's chunk with the one after it if there is one and both
 * fit well into one block. */
static int join_next(TxStore *t)
{
    View v, w;
    u32 start = t->c.start;
    MemH h = t->c.h, h2;
    u16 chars = t->c.chars, marks = t->c.marks, n, m, k, used, size;

    if (start + chars >= t->len)
        return 0;
    view_cur(t, &v);
    used = view_used(&v);
    view_close(&v, h);
    tx_seek(t, start + chars);
    n = t->c.chars;
    m = t->c.marks;
    view_cur(t, &w);
    used = (u16)(used + view_used(&w));
    view_close(&w, t->c.h);
    size = ROUND(used + SLACK);
    if (used > JOINED ||
        (mem_size(h) < used && set_size(t, h, chars, size) != GE_OK)) {
        tx_seek(t, start);
        return 0;
    }

    h2 = tx_dir_remove(t);
    view_open(&v, h, chars, mem_size(h));
    view_open(&w, h2, n, mem_size(h2));
    gap_to(&v, chars);
    k = v.runs;
    runs_open(&v, k, w.runs);
    memcpy(v.r + k, w.r, (u16)(w.runs * RUN));
    copy_out(&w, 0, v.b + chars - n, n);
    v.chars = (u16)(chars + n);
    v.b -= n;
    v.room = (u16)(v.room - n);
    if (v.r[k - 1].attr == v.r[k].attr) {
        v.r[k - 1].len = (u16)(v.r[k - 1].len + v.r[k].len);
        runs_close(&v, k, 1);
    }
    view_close(&w, h2);
    view_close(&v, h);
    mem_free(h2);
    tx_seek(t, start);
    tx_cur_set(t, (u16)(chars + n), (u16)(marks + m));
    return 1;
}

void tx_tidy(TxStore *t, u32 pos, u32 n)
{
    View v;
    u32 end = pos + n;
    u16 used, room;

    do {
        tx_seek(t, GUS_MIN(pos, t->len - 1));
        view_cur(t, &v);
        used = view_used(&v);
        view_close(&v, t->c.h);
        if (used < SMALL && !join_next(t) && t->c.start > 0) {
            pos = t->c.start;
            tx_seek(t, pos - 1);
            if (!join_next(t))
                tx_seek(t, pos);
        }
        view_cur(t, &v);
        used = view_used(&v);
        room = v.room;
        view_close(&v, t->c.h);
        if (room > LOOSE)
            (void)set_size(t, t->c.h, t->c.chars, ROUND(used + SLACK));
        pos = t->c.start + t->c.chars;
    } while (pos <= end && pos < t->len);
}

void tx_settle(TxStore *t)
{
    tx_pool_free(&t->pool);
    tx_pool_free(&t->pgpool);
    t->untidy = 0;
}

/* ================= reserving ================= */

void tx_res_begin(TxRes *r)
{
    memset(r, 0, sizeof *r);
}

/* Counts the directory pages the chunks added so far may need. */
static void res_page(TxRes *r)
{
    if (r->pn + r->pgnew > TX_PAGE_ENTS)
        r->pages = (u16)(r->pages + 1 + r->pgnew / (TX_PAGE_ENTS / 2));
    r->pgnew = 0;
}

/* Finishes the sum for one chunk: makes its block large enough, or counts
 * the blocks it takes to split it. The bounds hold because a chunk that was
 * halved uses at most about 1040 bytes and has room for 1000 more before it
 * must be cut again, and because big changes cut at their own position. */
static void res_chunk(TxStore *t, TxRes *r)
{
    View v;
    u32 total;
    u16 size, k;

    if (r->h == 0 || r->rc != GE_OK)
        return;
    view_open(&v, r->h, r->chars, mem_size(r->h));
    total = view_used(&v) + r->need;
    size = (u16)(view_used(&v) + v.room);
    view_close(&v, r->h);
    if (total <= size)
        return;
    if (total <= TX_CHUNK) {
        k = ROUND((u16)total);
        if (set_size(t, r->h, r->chars,
                     (u16)GUS_MIN(k + SLACK, TX_CHUNK)) != GE_OK)
            r->rc = set_size(t, r->h, r->chars, k);
        return;
    }
    if (size < TX_CHUNK) {
        r->rc = set_size(t, r->h, r->chars, TX_CHUNK);
        if (r->rc != GE_OK)
            return;
    }
    k = (u16)(4 + r->dsmall / 512);
    k = (u16)(GUS_MIN(r->small, k) + r->big);
    r->blocks = (u16)(r->blocks + k);
    r->pgnew = (u16)(r->pgnew + k);
}

/* Adds a change that takes `bytes` in the cursor's chunk. */
static void res_add(TxStore *t, TxRes *r, u16 bytes)
{
    const TxCur *c = &t->c;

    if (c->h != r->h) {
        res_chunk(t, r);
        if (r->h == 0 || c->pg != r->pg) {
            res_page(r);
            r->pg = c->pg;
            r->pn = c->pn;
        }
        r->h = c->h;
        r->chars = c->chars;
        r->need = 0;
        r->small = r->big = r->dsmall = 0;
    }
    r->need += bytes;
    if (bytes >= BIG) {
        r->big = (u16)(r->big + 2 + bytes / 768);
    } else {
        r->small++;
        r->dsmall = (u16)(r->dsmall + bytes);
    }
}

void tx_res_insert(TxStore *t, TxRes *r, u32 pos, u16 n)
{
    tx_seek(t, pos);
    res_add(t, r, (u16)(n + 2 * RUN));
}

void tx_res_attr(TxStore *t, TxRes *r, u32 pos, u32 n, u16 mask, u16 value,
                 int on_marks)
{
    View v;
    u16 off, k, more;

    while (n > 0 && r->rc == GE_OK) {
        tx_seek(t, pos);
        off = (u16)(pos - t->c.start);
        k = (u16)GUS_MIN(n, (u32)(t->c.chars - off));
        view_cur(t, &v);
        new_runs(&v, off, (u16)(off + k), mask, value, on_marks);
        more = (u16)(new_count > v.runs ? new_count - v.runs : 0);
        view_close(&v, t->c.h);
        /* Two more, in case a neighbouring change alters the edges. */
        res_add(t, r, (u16)((more + 2) * RUN));
        pos += k;
        n -= k;
    }
}

int tx_res_end(TxStore *t, TxRes *r)
{
    u16 i;

    res_chunk(t, r);
    res_page(r);
    if (r->blocks == 0 || r->rc != GE_OK)
        return r->rc;
    if (r->pages > 0)
        r->rc = tx_top_room(t, r->pages);
    for (i = 0; i < r->pages && r->rc == GE_OK; i++)
        r->rc = tx_pool_fill(&t->pgpool,
                             (u16)(TX_PAGE_ENTS * sizeof(TxEnt)));
    for (i = 0; i < r->blocks && r->rc == GE_OK; i++)
        r->rc = tx_pool_fill(&t->pool, TX_CHUNK);
    if (r->rc != GE_OK)
        tx_settle(t);
    else
        t->untidy = 1;
    return r->rc;
}

/* ================= changing ================= */

/* Inserts into the cursor's open chunk, which has the room. */
static void put_text(TxStore *t, View *v, u16 off, const u8 *text, u16 n,
                     u16 attr)
{
    TxCur *c = &t->c;
    u16 marks = (u16)(text[0] == '\n');     /* a mark comes alone */
    const u8 *p;

    for (p = text + n; p != text; )
        if (*--p & 0x80) {
            t->high = 1;
            t->high_at = c->start + off;
            break;
        }
    gap_to(v, off);
    memcpy(v->a + off, text, n);
    v->gap = (u16)(v->gap + n);
    v->chars = (u16)(v->chars + n);
    v->b -= n;
    v->room = (u16)(v->room - n);
    runs_insert(v, off, n, attr);
    view_close(v, c->h);
    if (off < c->moff) {
        c->moff = (u16)(c->moff + n);
        c->mcnt = (u16)(c->mcnt + marks);
    }
    tx_cur_set(t, v->chars, (u16)(c->marks + marks));
}

int tx_raw_insert(TxStore *t, u32 pos, const u8 *text, u16 n, u16 attr)
{
    View v;
    MemH h;
    u16 off, k;
    int rc = GE_OK;

    while (n > 0 && rc == GE_OK) {
        tx_seek(t, pos);
        off = (u16)(pos - t->c.start);
        view_cur(t, &v);
        if (v.room >= n + 2 * RUN) {
            put_text(t, &v, off, text, n, attr);
            break;
        }
        view_close(&v, t->c.h);
        if (n < BIG && off + 1U < t->c.chars) {
            rc = split(t, middle(t));
        } else if (off > 0) {
            rc = split(t, off);
        } else {
            /* A chunk of its own, in front. */
            if (tx_dir_room(t) != GE_OK)
                return GE_NOMEM;
            h = tx_pool_take(&t->pool, TX_CHUNK);
            if (h == 0)
                return GE_NOMEM;
            new_chunk(h);
            tx_dir_add(t, 0, h, 0, 0);
            k = (u16)GUS_MIN(n, TX_CHUNK - HEAD - RUN);
            view_cur(t, &v);
            put_text(t, &v, 0, text, k, attr);
            pos += k;
            text += k;
            n = (u16)(n - k);
        }
    }
    return rc;
}

void tx_raw_delete(TxStore *t, u32 pos, u32 n)
{
    View v;
    TxCur *c = &t->c;
    u16 off, k, marks;

    while (n > 0) {
        tx_seek(t, pos);
        off = (u16)(pos - c->start);
        k = (u16)GUS_MIN(n, (u32)(c->chars - off));
        n -= k;
        if (k == c->chars) {
            mem_free(tx_dir_remove(t));
            t->untidy = 1;
            continue;
        }
        view_cur(t, &v);
        marks = count_marks(&v, off, (u16)(off + k));
        if (v.gap < off)
            gap_to(&v, off);
        else if (v.gap > off + k)
            gap_to(&v, (u16)(off + k));
        v.gap = off;
        v.chars = (u16)(v.chars - k);
        v.b += k;
        v.room = (u16)(v.room + k);
        runs_delete(&v, off, k);
        if (v.room > LOOSE ||
            (view_used(&v) < SMALL && t->len != c->chars))
            t->untidy = 1;
        view_close(&v, c->h);
        if (off + k <= c->moff) {
            c->moff = (u16)(c->moff - k);
            c->mcnt = (u16)(c->mcnt - marks);
        } else if (off < c->moff) {
            c->moff = c->mcnt = 0;
        }
        tx_cur_set(t, v.chars, (u16)(c->marks - marks));
    }
}

int tx_raw_attr(TxStore *t, u32 pos, u32 n, u16 mask, u16 value,
                int on_marks)
{
    View v;
    u16 off, k;
    int rc;

    while (n > 0) {
        tx_seek(t, pos);
        off = (u16)(pos - t->c.start);
        k = (u16)GUS_MIN(n, (u32)(t->c.chars - off));
        view_cur(t, &v);
        new_runs(&v, off, (u16)(off + k), mask, value, on_marks);
        if (new_count > v.runs + v.room / RUN) {
            view_close(&v, t->c.h);
            rc = split(t, middle(t));
            if (rc != GE_OK)
                return rc;
            continue;
        }
        if (new_count > v.runs)
            runs_open(&v, 0, (u16)(new_count - v.runs));
        else
            runs_close(&v, 0, (u16)(v.runs - new_count));
        memcpy(v.r, new_run, (u16)(new_count * RUN));
        view_close(&v, t->c.h);
        pos += k;
        n -= k;
    }
    return GE_OK;
}

/* ================= public: changes ================= */

/* The keystroke path: inserts if the chunk at pos has the room as it is. */
static int quick_insert(TxStore *t, u32 pos, const u8 *text, u16 n, u16 attr)
{
    View v;

    tx_seek(t, pos);
    view_cur(t, &v);
    if (v.room < n + 2 * RUN) {
        view_close(&v, t->c.h);
        return 0;
    }
    put_text(t, &v, (u16)(pos - t->c.start), text, n, attr);
    return 1;
}

int tx_new(TxStore **out)
{
    TxStore *t = (TxStore *)mem_pcalloc(sizeof(TxStore));
    MemH h = mem_alloc(SLACK);
    View v;

    *out = NULL;
    if (t == NULL || h == 0)
        goto fail;
    new_chunk(h);
    if (tx_dir_new(t, h) != GE_OK)
        goto fail;
    t->self = t;
    view_open(&v, h, 0, mem_size(h));
    v.a[0] = '\n';
    v.gap = v.chars = 1;
    v.b--;
    runs_insert(&v, 0, 1, 0);
    view_close(&v, h);
    *out = t;
    return GE_OK;

fail:
    mem_free(h);
    mem_pfree(t);
    return GE_NOMEM;
}

void tx_free(TxStore *t)
{
    if (t == NULL)
        return;
    tx_dir_free(t);
    mem_pfree(t);
}

u32 tx_len(const TxStore *t)
{
    return t->len;
}

int tx_insert(TxStore *t, u32 pos, const u8 *text, u16 n, u16 attr)
{
    TxRes r;
    int rc;

    if (pos >= t->len || n > TX_CHUNK ||
        (n > 1 && memchr(text, '\n', n) != NULL))
        return GE_RANGE;
    if (n > TX_MAX_LEN - t->len)
        return GE_TOOBIG;
    if (n == 0 || quick_insert(t, pos, text, n, attr))
        return GE_OK;
    tx_res_begin(&r);
    tx_res_insert(t, &r, pos, n);
    rc = tx_res_end(t, &r);
    if (rc != GE_OK)
        return rc;
    rc = tx_raw_insert(t, pos, text, n, attr);
    if (t->untidy) {
        tx_settle(t);
        tx_tidy(t, pos, n);
    }
    return rc;
}

int tx_delete(TxStore *t, u32 pos, u32 n)
{
    if (pos >= t->len || n > t->len - 1 - pos)
        return GE_RANGE;
    if (n == 0)
        return GE_OK;
    tx_raw_delete(t, pos, n);
    if (t->untidy) {
        t->untidy = 0;
        tx_tidy(t, pos, 0);
    }
    return GE_OK;
}

static int change_attr(TxStore *t, u32 pos, u32 n, u16 mask, u16 value,
                       int on_marks)
{
    TxRes r;
    int rc;

    if (pos > t->len || n > t->len - pos)
        return GE_RANGE;
    value &= mask;
    tx_res_begin(&r);
    tx_res_attr(t, &r, pos, n, mask, value, on_marks);
    rc = tx_res_end(t, &r);
    if (rc != GE_OK)
        return rc;
    rc = tx_raw_attr(t, pos, n, mask, value, on_marks);
    if (t->untidy) {
        tx_settle(t);
        tx_tidy(t, pos, n);
    }
    return rc;
}

int tx_set_attr(TxStore *t, u32 pos, u32 n, u16 mask, u16 value)
{
    return change_attr(t, pos, n, mask, value, 0);
}

int tx_set_pattr(TxStore *t, u32 pos, u32 n, u16 mask, u16 value)
{
    return change_attr(t, pos, n, mask, value, 1);
}

/* ================= public: reading ================= */

u16 tx_read(const TxStore *ct, u32 pos, u8 *buf, u16 n)
{
    TxStore *t = ct->self;
    View v;
    u16 off, k, done = 0;

    if (pos >= t->len)
        return 0;
    if (n > t->len - pos)
        n = (u16)(t->len - pos);
    while (done < n) {
        tx_seek(t, pos);
        off = (u16)(pos - t->c.start);
        k = (u16)GUS_MIN(n - done, t->c.chars - off);
        view_cur(t, &v);
        copy_out(&v, off, buf + done, k);
        view_close(&v, t->c.h);
        done = (u16)(done + k);
        pos += k;
    }
    return n;
}

u8 tx_char(const TxStore *ct, u32 pos)
{
    TxStore *t = ct->self;
    View v;
    u16 off;
    u8 ch;

    if (pos >= t->len)
        return 0;
    tx_seek(t, pos);
    off = (u16)(pos - t->c.start);
    view_cur(t, &v);
    ch = off < v.gap ? v.a[off] : v.b[off];
    view_close(&v, t->c.h);
    return ch;
}

u16 tx_attr(const TxStore *ct, u32 pos)
{
    TxStore *t = ct->self;
    View v;
    u16 at, attr;

    if (pos >= t->len)
        return 0;
    tx_seek(t, pos);
    view_cur(t, &v);
    attr = v.r[run_at(&v, (u16)(pos - t->c.start), &at)].attr;
    view_close(&v, t->c.h);
    return attr;
}

u16 tx_run(const TxStore *ct, u32 pos, u8 *buf, u16 max, u16 *attr)
{
    TxStore *t = ct->self;
    View v;
    u16 off, end, at, i, done = 0;

    while (pos < t->len && done < max) {
        tx_seek(t, pos);
        off = (u16)(pos - t->c.start);
        view_cur(t, &v);
        i = run_at(&v, off, &at);
        if (done == 0)
            *attr = v.r[i].attr;
        end = off;
        if (v.r[i].attr == *attr) {
            end = (u16)(at + v.r[i].len);
            if (*attr & TXA_FIRST)      /* a mark is alone, too */
                max = GUS_MIN(max, 1);
            if (end - off > max - done)
                end = (u16)(off + (max - done));
            end = mark_after(&v, off, end);
            if (end == off && done == 0) {      /* a mark, alone */
                end++;
                max = 1;
            }
            if (buf != NULL)
                copy_out(&v, off, buf + done, (u16)(end - off));
        }
        view_close(&v, t->c.h);
        done = (u16)(done + (end - off));
        pos += (u16)(end - off);
        if (end < t->c.chars)
            break;
    }
    return done;
}

u32 tx_part_end(const TxStore *t, u32 pos, u16 bit)
{
    const u16 first = bit == TXA_NOTE ? TXA_NOTE_1 : TXA_FIELD_1;
    u16 n, attr;

    pos++;
    while (tx_char(t, pos) != '\n' &&
           (n = tx_run(t, pos, NULL, 0x4000, &attr)) > 0 && (attr & bit) &&
           !(attr & first))
        pos += n;
    return pos;
}

u32 tx_part_start(const TxStore *t, u32 pos, u16 bit)
{
    const u16 first = bit == TXA_NOTE ? TXA_NOTE_1 : TXA_FIELD_1;

    while (pos > 0 && !(tx_attr(t, pos) & first) &&
           tx_char(t, pos - 1) != '\n' && (tx_attr(t, pos - 1) & bit))
        pos--;
    return pos;
}

/* ---- paragraphs ---- */

u32 tx_para_count(const TxStore *t)
{
    return t->marks;
}

/* Position after mark number k. */
static u32 after_mark(TxStore *t, u32 k)
{
    View v;
    u16 left, off = 0;

    tx_seek_mark(t, k);
    left = (u16)(k - t->c.para);
    view_cur(t, &v);
    if (left + 1U == t->c.marks) {
        off = mark_before(&v, t->c.chars);
    } else {
        if (left >= t->c.mcnt) {
            left = (u16)(left - t->c.mcnt);
            off = t->c.moff;
        }
        for (;; left--) {
            off = (u16)(mark_after(&v, off, t->c.chars) + 1);
            if (left == 0)
                break;
        }
        t->c.moff = off;
        t->c.mcnt = (u16)(k - t->c.para + 1);
    }
    view_close(&v, t->c.h);
    return t->c.start + off;
}

u32 tx_para_start(const TxStore *ct, u32 pos)
{
    TxStore *t = ct->self;
    View v;
    u16 off;

    tx_seek(t, GUS_MIN(pos, t->len - 1));
    view_cur(t, &v);
    off = mark_before(&v, (u16)(GUS_MIN(pos, t->len - 1) - t->c.start));
    view_close(&v, t->c.h);
    if (off > 0)
        return t->c.start + off;
    return t->c.para == 0 ? 0 : after_mark(t, t->c.para - 1);
}

u32 tx_para_end(const TxStore *ct, u32 pos)
{
    TxStore *t = ct->self;
    View v;
    u16 off;

    tx_seek(t, GUS_MIN(pos, t->len - 1));
    view_cur(t, &v);
    off = mark_after(&v, (u16)(GUS_MIN(pos, t->len - 1) - t->c.start),
                     v.chars);
    view_close(&v, t->c.h);
    if (off < t->c.chars)
        return t->c.start + off;
    return after_mark(t, t->c.para + t->c.marks) - 1;
}

u32 tx_para_index(const TxStore *ct, u32 pos)
{
    TxStore *t = ct->self;
    View v;
    u16 n;

    pos = GUS_MIN(pos, t->len - 1);
    tx_seek(t, pos);
    view_cur(t, &v);
    n = marks_to(t, &v, (u16)(pos - t->c.start));
    view_close(&v, t->c.h);
    return t->c.para + n;
}

u32 tx_para_pos(const TxStore *ct, u32 index)
{
    TxStore *t = ct->self;

    index = GUS_MIN(index, t->marks - 1);
    return index == 0 ? 0 : after_mark(t, index - 1);
}

u16 tx_para_attr(const TxStore *t, u32 pos)
{
    return tx_attr(t, tx_para_end(t, pos));
}

/* ---- checking ---- */

u32 tx_checksum(const TxStore *ct)
{
    static u8 buf[192];
    TxStore *t = ct->self;
    View v;
    u32 pos, crc = 0;
    u16 i, off, left, n = 0;

    for (pos = 0; pos < t->len; pos += t->c.chars) {
        tx_seek(t, pos);
        view_cur(t, &v);
        off = 0;
        for (i = 0; i < v.runs; i++) {
            for (left = v.r[i].len; left > 0; left--, off++) {
                buf[n] = off < v.gap ? v.a[off] : v.b[off];
                gus_put16(buf + n + 1, v.r[i].attr);
                n = (u16)(n + 3);
                if (n == sizeof buf) {
                    crc = gus_crc32(crc, buf, n);
                    n = 0;
                }
            }
        }
        view_close(&v, t->c.h);
    }
    return gus_crc32(crc, buf, n);
}

/* Checks one chunk against its directory entry. */
static int check_chunk(const TxEnt *e)
{
    View v;
    u32 sum = 0;
    u16 i, size = mem_size(e->h);
    int ok;

    if (e->chars == 0 || size > TX_CHUNK || (size & 3) != 0)
        return 0;
    view_open(&v, e->h, e->chars, mem_size(e->h));
    ok = v.gap <= v.chars && v.runs > 0 &&
         HEAD + (u32)v.chars + (u32)v.runs * RUN <= size;
    for (i = 0; ok && i < v.runs; i++) {
        sum += v.r[i].len;
        if (v.r[i].len == 0 || (i > 0 && v.r[i].attr == v.r[i - 1].attr))
            ok = 0;
    }
    ok = ok && sum == v.chars &&
         count_marks(&v, 0, v.chars) == e->marks;
    view_close(&v, e->h);
    return ok;
}

int tx_check(const TxStore *ct)
{
    const TxStore *t = ct;
    const TxCur *c = &t->c;
    TxPage page;
    TxEnt e;
    View v;
    u32 len = 0, marks = 0, plen, pmarks;
    u16 i, k;
    int seen = 0;

    tx_cur_flush(ct->self);
    if (t->self != t || t->pool != 0 || t->pgpool != 0 || t->untidy ||
        t->npages == 0 || t->npages > t->cap)
        return GE_INTERNAL;
    for (i = 0; i < t->npages; i++) {
        page = ((const TxPage *)mem_lock(t->top))[i];
        mem_unlock(t->top);
        if (page.n == 0 || page.n > TX_PAGE_ENTS)
            return GE_INTERNAL;
        plen = pmarks = 0;
        for (k = 0; k < page.n; k++) {
            e = ((const TxEnt *)mem_lock(page.h))[k];
            mem_unlock(page.h);
            if (!check_chunk(&e))
                return GE_INTERNAL;
            if (i == c->pg && k == c->ix) {
                seen = c->ph == page.h && c->pn == page.n && c->h == e.h &&
                       c->chars == e.chars && c->marks == e.marks &&
                       c->pstart == len && c->ppara == marks &&
                       c->start == len + plen && c->para == marks + pmarks;
                view_open(&v, e.h, e.chars, mem_size(e.h));
                if (c->moff > e.chars || count_marks(&v, 0, c->moff) != c->mcnt)
                    seen = 0;
                view_close(&v, e.h);
            }
            plen += e.chars;
            pmarks += e.marks;
        }
        if (plen != page.chars || pmarks != page.marks)
            return GE_INTERNAL;
        len += plen;
        marks += pmarks;
    }
    if (!seen || len != t->len || marks != t->marks ||
        tx_char(t, t->len - 1) != '\n')
        return GE_INTERNAL;
    return GE_OK;
}
