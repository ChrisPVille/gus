/* pr_zip.c -- compression of PDF pages (PR-18): deflate (RFC 1951) in the zlib
 * format (RFC 1950), which PDF calls FlateDecode.
 *
 * LZ77 over a window of 4 KB with one candidate for each hash, and the fixed
 * Huffman codes in one block: what a page holds is mostly numbers and
 * operators that return after some 20 bytes, and a table of codes for each
 * block would cost another pass over the text.
 *
 * What is to be compressed is written to z->in, a memory stream whose buffer
 * is the window itself. pr_zip_feed() has to come after each piece of at most
 * PR_ZIP_ROOM bytes. */
#include "pr_int.h"
#include <string.h>

#define MIN_MATCH 4
#define MAX_MATCH 258
#define LOOK 64U                /* bytes kept back, for matches to go on in
                                 * the next piece */

#define HASH(p) \
    ((u16)(((u16)((u16)(p)[0] << 5) ^ (u16)((u16)(p)[1] << 3) ^ \
            (u16)((p)[2] << 1) ^ (p)[3]) & (PR_ZIP_HASH - 1)))

/* ---- bits, the lowest first ---- */

static void flush_out(PrZip *z)
{
    io_write(z->to, z->out, z->nout);
    z->nout = 0;
}

/* Adds n bits; there may be up to 7 waiting. */
static void put_bits(PrZip *z, u16 v, u8 n)
{
    z->bits |= (u32)v << z->nbits;
    z->nbits = (u8)(z->nbits + n);
    while (z->nbits >= 8) {
        if (z->nout == sizeof z->out)
            flush_out(z);
        z->out[z->nout++] = (u8)z->bits;
        z->bits >>= 8;
        z->nbits = (u8)(z->nbits - 8);
    }
}

/* The low n bits of v in reverse: Huffman codes begin with the highest bit. */
static u16 reversed(u16 v, u8 n)
{
    u16 r = 0;

    for (; n > 0; n--, v >>= 1)
        r = (u16)((u16)(r << 1) | (v & 1));
    return r;
}

static void put_literal(PrZip *z, u8 c)
{
    if (c < 144)
        put_bits(z, z->code[c], 8);
    else
        put_bits(z, reversed((u16)(400 + (c - 144)), 9), 9);
}

/* A match of len bytes (3 .. 258), dist bytes back (1 .. 4096). */
static void put_match(PrZip *z, u16 len, u16 dist)
{
    u16 v = (u16)(len - 3), base;
    u8 extra = 0;

    /* Codes 257 .. 284 come in groups of 4 with one more extra bit each. */
    if (len == MAX_MATCH) {
        put_bits(z, reversed(0xC5, 8), 8);
    } else {
        for (base = v; base >= 8; base >>= 1)
            extra++;
        base = (u16)(base + extra * 4 + 1);     /* symbol - 256 */
        if (base < 24)
            put_bits(z, reversed(base, 7), 7);
        else
            put_bits(z, reversed((u16)(0xC0 + base - 24), 8), 8);
        if (extra > 0)
            put_bits(z, (u16)(v & ((1U << extra) - 1)), extra);
    }
    /* The same for distances, in groups of 2. */
    v = (u16)(dist - 1);
    extra = 0;
    for (base = v; base >= 4; base >>= 1)
        extra++;
    put_bits(z, reversed((u16)(base + extra * 2), 5), 5);
    if (extra > 0) {
        if (extra > 8) {
            put_bits(z, (u16)(v & 0xFF), 8);
            v >>= 8;
            extra = (u8)(extra - 8);
        }
        put_bits(z, (u16)(v & ((1U << extra) - 1)), extra);
    }
}

/* ---- */

static void add_sum(PrZip *z, const u8 *p, u16 n)
{
    u32 a = z->a, b = z->b;

    for (; n > 0; n--) {
        a += *p++;
        b += a;
    }
    /* At most PR_ZIP_ROOM + LOOK bytes a time: b stays below 2^32. */
    z->a = a % 65521UL;
    z->b = b % 65521UL;
}

/* Compresses what is in the buffer up to its last `keep` bytes. */
static void run(PrZip *z, u16 keep)
{
    u8 *const buf = z->buf;
    const u16 end = z->in.len;
    u16 at = z->done, h, from, n, most;

    if (end - at <= keep)
        return;
    while (at + keep < end) {
        most = (u16)(end - at);
        n = 0;
        from = 0;
        if (most >= MIN_MATCH) {
            h = HASH(buf + at);
            from = z->head[h];
            z->head[h] = (u16)(at + 1);
            most = GUS_MIN(most, (u16)MAX_MATCH);
            if (from != 0 && at + 1 - from <= (int)PR_ZIP_WINDOW) {
                from--;
                while (n < most && buf[from + n] == buf[at + n])
                    n++;
            }
        }
        if (n < MIN_MATCH) {
            put_literal(z, buf[at++]);
            continue;
        }
        put_match(z, n, (u16)(at - from));
        /* The places inside the match: every other one is enough. */
        for (h = (u16)(at + 1); h + MIN_MATCH <= (int)end && h < at + n;
             h = (u16)(h + 2))
            z->head[HASH(buf + h)] = (u16)(h + 1);
        at = (u16)(at + n);
    }
    add_sum(z, buf + z->done, (u16)(at - z->done));
    z->done = at;
}

/* Drops the oldest bytes when the buffer is nearly full. */
static void slide(PrZip *z)
{
    u16 i, d;

    if (z->in.len + PR_ZIP_ROOM <= sizeof z->buf)
        return;
    d = (u16)(z->done - PR_ZIP_WINDOW);
    memmove(z->buf, z->buf + d, (u16)(z->in.len - d));
    z->in.len = (u16)(z->in.len - d);
    z->done = PR_ZIP_WINDOW;
    for (i = 0; i < PR_ZIP_HASH; i++)
        z->head[i] = (u16)(z->head[i] > d ? z->head[i] - d : 0);
}

PrZip *pr_zip_new(IoWr *to)
{
    PrZip *z = (PrZip *)mem_palloc(sizeof(PrZip));
    u16 i;

    if (z == NULL)
        return NULL;
    z->to = to;
    for (i = 0; i < 144; i++)
        z->code[i] = (u8)reversed((u16)(0x30 + i), 8);
    return z;
}

void pr_zip_begin(PrZip *z)
{
    io_wr_mem(&z->in, z->buf, sizeof z->buf);
    memset(z->head, 0, sizeof z->head);
    z->done = 0;
    z->a = 1;
    z->b = 0;
    z->nout = 0;
    z->out[z->nout++] = 0x48;   /* deflate, 4 KB window */
    z->out[z->nout++] = 0x0D;   /* makes both a multiple of 31 */
    z->bits = 3;                /* the last block, fixed codes */
    z->nbits = 3;
}

int pr_zip_feed(PrZip *z)
{
    if (z->in.err != GE_OK)
        return z->in.err;
    if ((u16)(z->in.len - z->done) >= PR_ZIP_PIECE) {
        run(z, LOOK);
        slide(z);
    }
    return io_wr_err(z->to);
}

int pr_zip_end(PrZip *z)
{
    int i;

    if (z->in.err != GE_OK)
        return z->in.err;
    run(z, 0);
    put_bits(z, 0, 7);          /* end of block */
    if (z->nbits > 0)
        put_bits(z, 0, (u8)(8 - z->nbits));
    flush_out(z);
    for (i = 8; i >= 0; i -= 8)
        io_putc(z->to, (int)(z->b >> i) & 0xFF);
    for (i = 8; i >= 0; i -= 8)
        io_putc(z->to, (int)(z->a >> i) & 0xFF);
    return io_wr_err(z->to);
}
