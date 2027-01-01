/* txbuild.c -- building and walking texts in file order, for the formats.
 * This file knows the layout of a chunk block (see txstore.c): gap and run
 * count, characters, free space, characters after the gap, runs up to the
 * end of the block. */
#include "tx_fmt.h"
#include <string.h>

#define HEAD 4U             /* bytes of the two counts */
#define RUN TX_BLD_RUN
#define SPARE 64U           /* left free in a full chunk, for typing */

/* Left alone, gcc turns *p++ in the loops here into indexed addresses, which
 * take the 68010 half as long again. */
#ifdef __GNUC__
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc", "no-tree-coalesce-vars")
#define APART __attribute__((noinline))     /* has registers of its own */
#else
#define APART
#endif

/* ================= bytes ================= */

static const u8 is_mark[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0
};

#ifdef TX_WORDS
/* Constants of the word tests, one byte repeated. They are variables so that
 * the compiler keeps them in registers. */
u32 tx_word_const[6] = {
    0x22222222UL, 0xDFDFDFDFUL, 0x3D3D3D3DUL, 0xA0A0A0A0UL,
    0x01010101UL, 0x80808080UL
};

/* Passes over up to k (> 0) pairs of words without a byte of `all`, which
 * becomes 0 and then 0xFF; returns how many are left. */
static APART u16 skip_other(const u32 *w, u16 k, u32 all)
{
    const u32 one = tx_word_const[4], sign = tx_word_const[5];
    u32 x, odd;

    do {
        x = *w++;
        x ^= all;
        x -= one;
        odd = x;
        x = *w++;
        x ^= all;
        x -= one;
        odd |= x;
        odd &= sign;
    } while (odd == 0 && --k != 0);
    return k;
}

/* What becomes of a word whose bytes are all tested at once: one of the bits
 * 0xA0 gets set in each byte that is_mark names, in none of the printable
 * ASCII characters but '[', ']', '^', '_', '|', '~' and '`', and in some
 * others. A byte that carries into its neighbour has one of them set itself.
 * (Found by trying all triples of operations and constants.) */
#define FOLD(x) ((x) += add, (x) &= fold, (x) -= sub)

/* Passes over up to k (> 0) times 16 bytes; returns the address of the first
 * word with an odd byte, or where it ended. */
static APART const u8 *skip_plain(const u32 *w, u16 k)
{
    const u32 add = tx_word_const[0], fold = tx_word_const[1];
    const u32 sub = tx_word_const[2], test = tx_word_const[3];
    u32 x, odd;

    do {
        odd = *w++;
        FOLD(odd);
        x = *w++;
        FOLD(x);
        odd |= x;
        x = *w++;
        FOLD(x);
        odd |= x;
        x = *w++;
        FOLD(x);
        odd |= x;
        odd &= test;
        if (odd != 0)
            goto found;
    } while (--k != 0);
    return (const u8 *)w;

found:
    /* In which of the four? Backwards, and the last one met is it. */
    k = 4;
    odd = 0;
    do {
        x = *--w;
        FOLD(x);
        x &= test;
        odd <<= 1;
        if (x != 0)
            odd |= 1;
    } while (--k != 0);
    while ((odd & 1) == 0) {
        odd >>= 1;
        w++;
    }
    return (const u8 *)w;
}

const u8 *tx_scan_mark(const u8 *p, const u8 *end)
{
    const u8 *q;
    u16 n;

    for (;;) {
        for (; ((size_t)p & (TX_ALIGN - 1)) != 0; p++)
            if (p == end || is_mark[*p])
                return p;
        n = (u16)(end - p);
        if (n >= 16) {
            q = p + (n & 0xFFF0U);
            p = skip_plain((const u32 *)(const void *)p, (u16)(n >> 4));
            n = (u16)(p == q ? n & 15 : 4);
        }
        for (; n != 0; n--) {
            if (is_mark[*p])
                return p;
            p++;
        }
        if (p == end)
            return p;
    }
}

static const u32 *hit[TX_HITS];     /* ends of the blocks with odd bytes */

#define NOTE if (is_mark[*p++]) *out++ = p - 1

/* Adds the marks in the first n (> 0) blocks of hit to a list. */
static APART const u8 **note_marks(TxIndex *ix, const u8 **out, u16 n)
{
    const u32 add = tx_word_const[0], fold = tx_word_const[1];
    const u32 sub = tx_word_const[2], test = tx_word_const[3];
    const u32 **h = hit;
    const u32 *w;
    const u8 *p;
    u32 x;

    do {
        w = *h++ - 4;
        do {
            x = *w++;
            FOLD(x);
            x &= test;
            if (x == 0)
                continue;
            /* All four: bytes that take from or carry into the next one up
             * can hide a mark there, though they always show themselves. */
            if (w[-1] & 0x80808080UL)
                ix->high = 1;
            p = (const u8 *)(w - 1);
            NOTE;
            NOTE;
            NOTE;
            NOTE;
        } while (w != h[-1]);
    } while (--n != 0);
    return out;
}

#if TX_INDEX_SUMS
#define SUM_WORD (a += x, b += a)
#else
#define SUM_WORD (void)0
#endif

/* Looks at 16 bytes a turn, with everything it needs for that in registers. */
APART void tx_index(TxIndex *ix, const u8 *p, u16 blocks, GusSum *sum)
{
    static GusSum none;
    const u32 add = tx_word_const[0], fold = tx_word_const[1];
    const u32 sub = tx_word_const[2], test = tx_word_const[3];
    const u32 *w = (const u32 *)(const void *)p;
    const u32 *const stop = w + 4 * blocks;
    const u32 **out = hit;
    const u8 **last = ix->mark;
    u32 x, odd;
#if TX_INDEX_SUMS
    u32 a, b;

    if (sum == NULL)
        sum = &none;
    a = sum->a;
    b = sum->b;
#endif

    ix->high = 0;
    do {
        x = *w++;
        SUM_WORD;
        FOLD(x);
        odd = x;
        x = *w++;
        SUM_WORD;
        FOLD(x);
        odd |= x;
        x = *w++;
        SUM_WORD;
        FOLD(x);
        odd |= x;
        x = *w++;
        SUM_WORD;
        FOLD(x);
        odd |= x;
        odd &= test;
        if (odd != 0) {
            *out++ = w;
            if (out == hit + TX_HITS)
                break;
        }
    } while (w != stop);
    ix->to = (const u8 *)w;
    if (out != hit)
        last = note_marks(ix, last, (u16)(out - hit));
    *last = ix->to;
#if TX_INDEX_SUMS
    sum->a = a;
    sum->b = b;
#else
    (void)sum;
    (void)none;
#endif
}

const u8 *tx_scan_byte(const u8 *p, const u8 *end, u8 c)
{
    u32 all;
    u16 k, n;

    if (end - p < 16) {
        while (p < end && *p != c)
            p++;
        return p;
    }
    all = (u32)c << 8 | c;
    all |= all << 16;
    for (;;) {
        for (; ((size_t)p & (TX_ALIGN - 1)) != 0; p++)
            if (p == end || *p == c)
                return p;
        n = (u16)(end - p);
        if (n >= 8) {
            k = skip_other((const u32 *)(const void *)p, (u16)(n >> 3), all);
            p += (u16)(((n >> 3) - k) << 3);
            n = (u16)(k != 0 ? 8 : n & 7);
        }
        for (; n != 0; n--) {
            if (*p == c)
                return p;
            p++;
        }
        if (p == end)
            return p;
    }
}

void tx_copy(u8 *q, const u8 *p, u16 n)
{
    u32 *to;
    const u32 *from;
    u16 k;

    if (n >= 8 && (((size_t)p ^ (size_t)q) & (TX_ALIGN - 1)) == 0) {
        for (; ((size_t)p & (TX_ALIGN - 1)) != 0; n--)
            *q++ = *p++;
        to = (u32 *)(void *)q;
        from = (const u32 *)(const void *)p;
        k = (u16)(n >> 5);
        if (k != 0) do {
            *to++ = *from++;
            *to++ = *from++;
            *to++ = *from++;
            *to++ = *from++;
            *to++ = *from++;
            *to++ = *from++;
            *to++ = *from++;
            *to++ = *from++;
        } while (--k != 0);
        k = (u16)((n >> 2) & 7);
        if (k != 0) do {
            *to++ = *from++;
        } while (--k != 0);
        q = (u8 *)to;
        p = (const u8 *)from;
        n &= 3;
    } else {
        k = (u16)(n >> 4);
        if (k != 0) do {
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
            *q++ = *p++;
        } while (--k != 0);
        n &= 15;
    }
    if (n != 0) do {
        *q++ = *p++;
    } while (--n != 0);
}
#else
const u8 *tx_scan_mark(const u8 *p, const u8 *end)
{
    while (p < end && !is_mark[*p])
        p++;
    return p;
}

const u8 *tx_scan_byte(const u8 *p, const u8 *end, u8 c)
{
    const u8 *q = NULL;

    if (p < end)
        q = (const u8 *)memchr(p, c, (u16)(end - p));
    return q != NULL ? q : end;
}

void tx_copy(u8 *q, const u8 *p, u16 n)
{
    memcpy(q, p, n);
}
#endif

/* ================= building ================= */

int tx_bld_begin(TxBld *b)
{
    memset(b, 0, sizeof *b);
    b->rc = tx_doc_new(&b->d);
    return b->rc;
}

/* Puts the finished chunk into the directory. */
static int add_chunk(TxBld *b, u16 chars)
{
    TxStore *t = b->d->text;
    int rc;

    if (chars > TX_MAX_LEN - t->len)
        return GE_TOOBIG;
    if (t->c.pn == TX_PAGE_ENTS) {
        rc = tx_pool_fill(&t->pgpool, (u16)(TX_PAGE_ENTS * sizeof(TxEnt)));
        if (rc == GE_OK)
            rc = tx_dir_room(t);
        tx_pool_free(&t->pgpool);
        if (rc != GE_OK)
            return rc;
    }
    /* The first goes before the paragraph mark the text was created with. */
    tx_dir_add(t, b->begun, b->h, chars, b->marks);
    b->begun = 1;
    return GE_OK;
}

/* Finishes the chunk being filled. */
static void close_chunk(TxBld *b)
{
    u16 *lo, *hi, len, attr, size, bytes, chars;

    if (b->h == 0)
        return;
    chars = (u16)(b->next - b->base - HEAD);
    /* The runs were added from the end of the block down. */
    lo = b->run;
    for (hi = lo + 2 * (b->runs - 1); lo < hi; lo += 2, hi -= 2) {
        len = lo[0];
        attr = lo[1];
        lo[0] = hi[0];
        lo[1] = hi[1];
        hi[0] = len;
        hi[1] = attr;
    }
    bytes = (u16)(b->runs * RUN);
    size = (u16)((HEAD + chars + bytes + SPARE + 3) & ~3U);
    if (size < TX_CHUNK)
        memmove(b->base + size - bytes, b->base + TX_CHUNK - bytes, bytes);
    else
        size = TX_CHUNK;
    ((u16 *)(void *)b->base)[0] = chars;
    ((u16 *)(void *)b->base)[1] = b->runs;
    mem_unlock(b->h);
    if (size < TX_CHUNK)
        (void)mem_resize(b->h, size);
    if (b->rc == GE_OK)
        b->rc = add_chunk(b, chars);
    if (b->rc != GE_OK)
        mem_free(b->h);
    b->h = 0;
    b->left = b->runs = 0;
}

static void open_chunk(TxBld *b)
{
    b->h = mem_alloc(TX_CHUNK);
    if (b->h == 0) {
        b->rc = GE_NOMEM;
        return;
    }
    b->base = (u8 *)mem_lock(b->h);
    b->run = (u16 *)(void *)(b->base + TX_CHUNK);
    b->next = b->base + HEAD;
    b->marks = b->runs = 0;
    b->left = TX_CHUNK - HEAD - SPARE;
}

/* Starts a run; there is room for it. */
#define ADD_RUN(b, at) \
    ((b)->runs++, (b)->attr = (at), (b)->run -= 2, (b)->run[0] = 0, \
     (b)->run[1] = (at), (b)->left = (u16)((b)->left - RUN))

void tx_bld_text(TxBld *b, const u8 *s, u16 n, u16 attr)
{
    u8 *q;
    u16 k;

    /* Nearly always it fits. */
    if (n + RUN <= b->left) {
        if (b->attr != attr) {
            if (n == 0)
                return;
            ADD_RUN(b, attr);
        }
        b->run[0] = (u16)(b->run[0] + n);
        b->left = (u16)(b->left - n);
        q = b->next;
        b->next += n;
        if (n >= 12) {
            tx_copy(q, s, n);
            return;
        }
        for (; n > 0; n--)
            *q++ = *s++;
        return;
    }
    while (n > 0) {
        if (b->left <= RUN) {
            close_chunk(b);
            if (b->rc == GE_OK)
                open_chunk(b);
            if (b->rc != GE_OK)
                return;
        }
        if (b->runs == 0 || b->attr != attr)
            ADD_RUN(b, attr);
        k = GUS_MIN(n, b->left);
        tx_copy(b->next, s, k);
        b->next += k;
        b->run[0] = (u16)(b->run[0] + k);
        b->left = (u16)(b->left - k);
        s += k;
        n = (u16)(n - k);
    }
}

void tx_bld_mark(TxBld *b, u16 pattr)
{
    static const u8 mark[1] = { '\n' };

    if (b->left <= RUN) {
        tx_bld_text(b, mark, 1, pattr);     /* into a new chunk */
        b->marks++;
        return;
    }
    b->marks++;
    if (b->attr != pattr)
        ADD_RUN(b, pattr);
    *b->next++ = '\n';
    b->run[0]++;
    b->left--;
}

u32 tx_bld_pos(const TxBld *b)
{
    /* Without the mark the text was created with. */
    return b->d->text->len - 1 +
           (b->h != 0 ? (u16)(b->next - b->base - HEAD) : 0U);
}

int tx_bld_end(TxBld *b, int rc, TxDoc **out)
{
    TxStore *t = b->d->text;

    *out = NULL;
    if (b->rc == GE_OK)
        b->rc = rc;
    if (b->rc == GE_OK && b->h == 0 && !b->begun)
        tx_bld_mark(b, 0);
    close_chunk(b);
    if (b->rc != GE_OK) {
        tx_doc_free(b->d);
        return b->rc;
    }
    /* The mark the text was created with has done its duty. */
    tx_seek(t, t->len - 1);
    mem_free(tx_dir_remove(t));
    tx_cmts_loaded(b->d);
    t->high = 1;                /* not known */
    *out = b->d;
    return GE_OK;
}

/* ================= walking ================= */

void tx_walk_begin(TxWalk *w, const TxStore *t)
{
    memset(w, 0, sizeof *w);
    w->t = t->self;
}

void tx_walk_drop(TxWalk *w)
{
    if (w->h != 0)
        mem_unlock(w->h);
    w->h = 0;
    w->n = 0;
}

/* Locks the chunk that holds pos. */
static void walk_open(TxWalk *w)
{
    TxCur *c = &w->t->c;
    const u16 *head;
    u16 size;

    tx_seek(w->t, w->pos);
    w->h = c->h;
    w->chars = c->chars;
    size = mem_size(c->h);
    w->base = (const u8 *)mem_lock(c->h);
    head = (const u16 *)(const void *)w->base;
    w->gap = head[0];
    w->room = (u16)(size - HEAD - head[1] * RUN - c->chars);
    w->run = (const u16 *)(const void *)(w->base + size) - 2 * head[1];
    w->off = (u16)(w->pos - c->start);
    for (size = w->off; size >= w->run[0]; w->run += 2)
        size = (u16)(size - w->run[0]);
    w->left = (u16)(w->run[0] - size);
}

int tx_walk_next(TxWalk *w)
{
    if (w->h != 0 && w->off == w->chars)
        tx_walk_drop(w);
    if (w->h == 0) {
        if (w->pos >= w->t->len)
            return 0;
        walk_open(w);
    } else if (w->left == 0) {
        w->run += 2;
        w->left = w->run[0];
    }
    w->attr = w->run[1];
    w->n = w->left;
    w->p = w->base + HEAD + w->off;
    if (w->off >= w->gap)
        w->p += w->room;
    else if (w->n > w->gap - w->off)
        w->n = (u16)(w->gap - w->off);
    return 1;
}

void tx_walk_take(TxWalk *w, u16 k)
{
    w->p += k;
    w->n = (u16)(w->n - k);
    w->off = (u16)(w->off + k);
    w->left = (u16)(w->left - k);
    w->pos += k;
}

u32 tx_find_high(const TxStore *t, u32 pos)
{
    TxWalk k;
    const u8 *p, *q, *end;
    u16 n;

    tx_walk_begin(&k, t);
    k.pos = pos;
    while (k.pos < t->len) {
        /* The chunk in one or two pieces, whatever its runs. */
        walk_open(&k);
        for (n = k.chars; k.off < n; k.off = (u16)(k.off + (end - p))) {
            p = k.base + HEAD + k.off + (k.off < k.gap ? 0 : k.room);
            end = p + (k.off < k.gap ? GUS_MIN(k.gap, n) : n) - k.off;
            q = io_high(p, end);
            k.pos += (u16)(q - p);
            if (q != end) {
                tx_walk_drop(&k);
                return k.pos;
            }
        }
        tx_walk_drop(&k);
    }
    return k.pos;
}

u16 tx_walk_pattr(TxWalk *w)
{
    const u8 *p, *end;
    const u16 *run;
    u16 at, stop;
    int clean = 1;

    (void)tx_walk_fill(w);
    w->clean = w->pos;
    for (at = w->off; at < w->chars; at = stop) {
        stop = at < w->gap ? w->gap : w->chars;
        p = w->base + HEAD + (at < w->gap ? 0U : w->room);
        end = p + stop;
        p += at;
        if (clean) {
            p = tx_scan_mark(p, end);
            clean = p == end;
            w->clean = w->pos + (u16)(stop - w->off - (u16)(end - p));
        }
        p = tx_scan_byte(p, end, '\n');
        at = (u16)(stop - (u16)(end - p));
        if (at < stop) {
            w->mark = w->pos + (u16)(at - w->off);
            run = w->run;
            for (stop = (u16)(w->off + w->left); at >= stop;
                 stop = (u16)(stop + run[0]))
                run += 2;
            return run[1];
        }
    }
    tx_walk_drop(w);
    w->mark = tx_para_end(w->t, w->pos);
    return tx_attr(w->t, w->mark);
}

/* ================= lines ================= */

int tx_line_read(IoRd *r, u8 *buf, u16 cap, u16 *n)
{
    const u8 *p, *q;
    u16 k, len = 0;

    *n = 0;
    if (io_peek(r) < 0)
        return io_rd_err(r) != GE_OK ? io_rd_err(r) : GE_EOF;
    while (io_peek(r) >= 0) {
        p = r->data + r->pos;
        k = (u16)(r->len - r->pos);
        k = (u16)GUS_MIN(k, cap - len);
        q = tx_scan_byte(p, p + k, '\n');
        tx_copy(buf + len, p, (u16)(q - p));
        len = (u16)(len + (u16)(q - p));
        r->pos = (u16)(r->pos + (u16)(q - p));
        if (q < p + k) {
            r->pos++;
            if (len > 0 && buf[len - 1] == '\r')
                len--;
            *n = len;
            return 1;
        }
        if (len == cap) {
            /* A CR may belong to the line end: it stays for the next piece. */
            if (buf[len - 1] == '\r') {
                r->pos--;
                len--;
            }
            *n = len;
            return 0;
        }
    }
    *n = len;
    return io_rd_err(r) != GE_OK ? io_rd_err(r) : 1;
}

void tx_put(IoWr *w, const u8 *s, u16 n)
{
    u8 *q;

    if (w->err != GE_OK || w->chars != 0 ||
        n > w->cap - w->len) {
        io_write(w, s, n);
        return;
    }
    q = w->buf + w->len;
    w->len = (u16)(w->len + n);
    w->total += n;
    if (n >= 12)
        tx_copy(q, s, n);
    else
        for (; n > 0; n--)
            *q++ = *s++;
}

void tx_put_eol(IoWr *w, int crlf)
{
    if (crlf)
        io_putc(w, '\r');
    io_putc(w, '\n');
}
