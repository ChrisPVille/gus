/* unlz.h -- unpacks what tools/release/floppy.py has packed for the floppies.
 *
 * A packed file: "GUSPACK1", the length (4 bytes, little-endian) and the CRC-32
 * (4) of the contents, then groups of a byte of flags and eight items, the
 * lowest bit first: 1: a byte as it is; 0: two bytes, b0 and b1, which stand for
 * a piece of the last 8 KB: distance 1 + b0 + 256 * (b1 & 31), length 3 +
 * (b1 >> 5), and if that is 10 one byte more to add; 255 there: another one.
 *
 * Nothing in a damaged file makes it write anywhere else or run on for ever. */
#ifndef UNLZ_H
#define UNLZ_H

#define LZ_WINDOW 8192U
#define LZ_HEAD 16

typedef struct Lz {
    int (*get)(void *ctx);              /* next byte, or -1 */
    int (*put)(void *ctx, const unsigned char *p, unsigned n);  /* 0: well */
    void *ctx;
    unsigned char window[LZ_WINDOW];
    unsigned at;
    unsigned long left, crc;
} Lz;

static unsigned long lz_table[256];

static unsigned long lz_crc(unsigned long crc, const unsigned char *p, unsigned n)
{
    unsigned i, k;
    unsigned long c;

    if (lz_table[1] == 0)
        for (i = 0; i < 256; i++) {
            c = i;
            for (k = 0; k < 8; k++)
                c = c & 1 ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
            lz_table[i] = c;
        }
    crc ^= 0xFFFFFFFFUL;
    while (n-- > 0)
        crc = lz_table[(unsigned)(crc ^ *p++) & 255] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFUL;
}

static unsigned long lz_long(Lz *z)
{
    unsigned long v = 0;
    int i;

    for (i = 0; i < 4; i++)
        v |= (unsigned long)(z->get(z->ctx) & 255) << (8 * i);
    return v;
}

static int lz_out(Lz *z, int c)
{
    z->window[z->at++] = (unsigned char)c;
    z->left--;
    if (z->at < LZ_WINDOW && z->left > 0)
        return 0;
    z->crc = lz_crc(z->crc, z->window, z->at);
    if (z->put(z->ctx, z->window, z->at) != 0)
        return 2;
    z->at = 0;
    return 0;
}

/* get, put and ctx are set. 0: well; 1: the file is damaged; 2: put failed. */
static int lz_unpack(Lz *z)
{
    static const char magic[] = "GUSPACK1";
    unsigned flags = 0, i, from, n;
    unsigned long want, done = 0;
    int a, b, r;

    for (i = 0; i < 8; i++)
        if (z->get(z->ctx) != magic[i])
            return 1;
    z->left = lz_long(z);
    want = lz_long(z);
    z->crc = 0;
    z->at = 0;
    for (; z->left > 0; flags >>= 1) {
        if (flags < 2) {
            a = z->get(z->ctx);
            if (a < 0)
                return 1;
            flags = (unsigned)a | 256;
        }
        a = z->get(z->ctx);
        if (a < 0)
            return 1;
        if (flags & 1) {
            r = lz_out(z, a);
            if (r)
                return r;
            done++;
            continue;
        }
        b = z->get(z->ctx);
        if (b < 0)
            return 1;
        from = 1 + (unsigned)a + ((unsigned)(b & 31) << 8);
        n = 3 + ((unsigned)b >> 5);
        if (n == 10)
            do {
                a = z->get(z->ctx);
                if (a < 0 || n > 60000U)
                    return 1;
                n += (unsigned)a;
            } while (a == 255);
        if (from > done || n > z->left)
            return 1;
        done += n;
        from = (z->at + LZ_WINDOW - from) % LZ_WINDOW;
        while (n-- > 0) {
            r = lz_out(z, z->window[from]);
            if (r)
                return r;
            from = (from + 1) % LZ_WINDOW;
        }
    }
    return z->crc == want ? 0 : 1;
}

#endif
