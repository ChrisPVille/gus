/* mtdump.c -- binary files as text (FF-8): what each format is, and those that
 * no module has a printer for. Every length and offset in a file is taken for
 * wrong until it was compared with what is there. */
#include "mt_int.h"
#include "gussync.h"
#include "gusfind.h"
#include "gustui.h"
#include "gusres.h"
#include <string.h>

static int dump_journal(const char *path, IoWr *w)
{
    return doc_journal_dump(path, w);
}

/* A new binary format is one more line here. */
static const MtDumper dumpers[] = {
    { "journal", "GUSJ", 4, dump_journal },                 /* gj.md */
    { "record index", "GUSGRI\r\n", 8, mt_dump_index },     /* gri.md */
    { "dictionary", "GSD\032", 4, mt_dump_dict },           /* gsd.md */
    { "help", "GUSHLP2\n", 8, mt_dump_help },               /* hlp.md */
#ifdef GUS_FULL
    { "search index", "GUSGFI\r\n", 8, find_index_dump },   /* gfi.md */
#endif
    { "packet", "GUSPKT1\n", 8, sync_dump }                 /* gsp.md */
};

const MtDumper *mt_dumper(const char *path)
{
    char b[8];
    OsFile f = os_open(path, OS_RD);
    i16 n;
    u16 i;

    if (f < 0)
        return NULL;
    n = os_read(f, b, sizeof b);
    os_close(f);
    for (i = 0; i < GUS_COUNT(dumpers); i++)
        if (n >= (i16)dumpers[i].n &&
            memcmp(b, dumpers[i].magic, dumpers[i].n) == 0)
            return &dumpers[i];
    return NULL;
}

/* Offset, 16 bytes, and what of them is printable. */
static int dump_bytes(const char *path, IoWr *w)
{
    u8 b[16];
    OsFile f = os_open(path, OS_RD);
    u32 at = 0;
    i16 n = 0;
    int i;

    if (f < 0)
        return f;
    while (io_wr_err(w) == GE_OK && (n = os_read(f, b, sizeof b)) > 0) {
        io_printf(w, "%08lx ", (unsigned long)at);
        for (i = 0; i < 16; i++)
            if (i < n)
                io_printf(w, " %02x", (unsigned)b[i]);
            else
                io_puts(w, "   ");
        io_puts(w, "  ");
        for (i = 0; i < n; i++)
            io_putc(w, b[i] >= 32 && b[i] < 127 ? b[i] : '.');
        mt_nl(w);
        at += (u16)n;
    }
    os_close(f);
    return n < 0 ? n : GE_OK;
}

int mt_dump(const char *path, IoWr *w)
{
    const MtDumper *d = mt_dumper(path);
    OsStat st;
    int r = os_stat(path, &st);

    if (r != GE_OK)
        return r;
    if (st.is_dir)
        return GE_UNSUPPORTED;
    io_printf(w, tui_str(STR_MT_D1), d != NULL ? d->name : "bytes",
              (unsigned long)st.size);
    mt_nl(w);
    return d != NULL ? d->dump(path, w) : dump_bytes(path, w);
}

/* ================= pieces of files ================= */

/* n bytes from an offset; GE_FORMAT if there are fewer. */
static int read_at(OsFile f, u32 off, void *p, u16 n)
{
    i32 at;
    i16 r;

    if (off > 0x7FFFFFFFUL)
        return GE_FORMAT;
    at = os_seek(f, (i32)off, OS_SEEK_SET);
    if (at < 0)
        return (int)at;
    r = os_read(f, p, n);
    return r < 0 ? r : r == (i16)n ? GE_OK : GE_FORMAT;
}

static void put_name(IoWr *w, const u8 *p, u16 n)
{
    for (; n > 0 && *p; p++, n--)
        io_putc(w, *p >= 32 && *p < 127 ? *p : '?');
}

/* ================= the index of a record file ================= */

#define IX_HEAD 320U
#define IX_PARTS 10

/* Numbers are in the order of the machine that wrote it: `big` for this file,
 * whichever this machine has. */
static u32 num(const u8 *p, int n, int big)
{
    u32 v = 0;
    int i;

    for (i = 0; i < n; i++)
        v = v << 8 | p[big ? i : n - 1 - i];
    return v;
}

static int sum_is(OsFile f, u32 at, u32 len, const u8 *want, int big, u8 *buf,
                  u16 cap)
{
    GusSum s;
    u16 n;

    gus_sum_begin(&s);
    while (len > 0) {
        n = (u16)GUS_MIN(len, (u32)cap);
        if (read_at(f, at, buf, n) != GE_OK)
            return 0;
        gus_sum_add(&s, buf, n);
        at += n;
        len -= n;
    }
    gus_sum_end(&s);
    return s.a == num(want, 4, big) && s.b == num(want + 4, 4, big);
}

static int index_part(OsFile f, IoWr *w, const u8 *e, u16 count, int big,
                      u8 *buf)
{
    static const char *const kinds[] = { "?", "ID", "LEN", "ORDER", "KEYS" };
    const u16 size = e[1];
    const u32 at = num(e + 12, 4, big), len = num(e + 16, 4, big);
    u16 i, k;
    int r, bad;

    io_printf(w, tui_str(STR_MT_D2), kinds[e[0] < 5 ? e[0] : 0],
              (unsigned)size, (unsigned long)at, (unsigned long)len);
    if (e[0] == 4) {
        put_name(w, e + 2, 10);
    } else if (e[0] == 3) {
        io_puts(w, "fields=");
        for (i = 0; i < 3 && i < e[2]; i++)
            io_printf(w, i ? ",%u" : "%u", (unsigned)e[3 + i]);
        io_printf(w, tui_str(STR_MT_D3), (unsigned)e[6]);
    }
    if (size == 0 || size > 16 || len != (u32)count * size) {
        io_puts(w, tui_str(STR_MT_D4));
        mt_nl(w);
        return GE_FORMAT;
    }
    bad = !sum_is(f, at, len, e + 20, big, buf, 512);
    io_puts(w, bad ? tui_str(STR_MT_D5) : " ok");
    mt_nl(w);
    for (i = 0; i < count && io_wr_err(w) == GE_OK; i++) {
        r = read_at(f, at + (u32)i * size, buf, size);
        if (r != GE_OK)
            return r;
        io_printf(w, "  %u ", (unsigned)i);
        if (size == 2 || size == 4)
            io_put_u32(w, num(buf, size, big));
        else
            for (k = 0; k < size; k++)
                io_printf(w, "%02x", (unsigned)buf[k]);
        mt_nl(w);
    }
    return bad ? GE_FORMAT : GE_OK;
}

int mt_dump_index(const char *path, IoWr *w)
{
    u8 *b = (u8 *)mem_palloc(IX_HEAD + 512);
    OsFile f;
    u16 count, i;
    int big, r, r2;

    if (b == NULL)
        return GE_NOMEM;
    f = os_open(path, OS_RD);
    r = f < 0 ? f : read_at(f, 0, b, IX_HEAD);
    if (r != GE_OK)
        goto out;
    big = b[8] == 0 && b[9] != 0;
    count = (u16)num(b + 10, 2, big);
    io_printf(w, tui_str(STR_MT_D6), (unsigned)num(b + 8, 2, big),
              big ? "big" : "little");
    mt_nl(w);
    io_printf(w, tui_str(STR_MT_D7), (unsigned)count,
              (unsigned long)num(b + 12, 4, big),
              (unsigned long)num(b + 16, 4, big),
              (unsigned long)num(b + 20, 4, big),
              (unsigned long)num(b + 24, 4, big), (unsigned)b[28],
              (unsigned)b[29]);
    mt_nl(w);
    if (num(b + 8, 2, big) != 1) {
        r = GE_VERSION;                 /* or a write that was cut short */
        goto out;
    }
    if (!sum_is(f, 0, 312, b + 312, big, b + IX_HEAD, 512)) {
        io_puts(w, tui_str(STR_MT_D8));
        mt_nl(w);
        r = GE_FORMAT;
    }
    for (i = 0; i < b[30] && i < IX_PARTS; i++) {
        r2 = index_part(f, w, b + 32 + 28 * i, count, big, b + IX_HEAD);
        if (r == GE_OK)
            r = r2;
    }
    if (b[30] > IX_PARTS)
        r = GE_FORMAT;
out:
    if (f >= 0)
        os_close(f);
    mem_pfree(b);
    return r;
}

/* ================= a dictionary ================= */

#define BLOCK 1024U
#define WORD 40

typedef struct Dict {
    u8 head[32];
    u8 codes[128][8];
    u8 block[BLOCK];
    char word[WORD + 1];
} Dict;

/* Prints the entries of a block. Returns 0 at the first that cannot be. */
static int dict_block(Dict *d, u16 ncodes, IoWr *w)
{
    const u8 *p, *b = d->block, *end = b + gus_get16(b), *tail;
    const char *s;
    u16 n = 0, keep, len, i, cls;

    if (gus_get16(b) > BLOCK || b[2] == 0 || 3U + 2U * b[2] > gus_get16(b))
        return 0;
    p = b + gus_get16(b + 3);
    if (p < b + 3 + 2 * b[2])
        return 0;
    while (p < end) {
        keep = (u16)(*p >> 4);
        len = (u16)(*p++ & 15);
        if (keep == 15 && p < end)
            keep = (u16)(keep + *p++);
        if (len == 15 && p < end)
            len = (u16)(len + *p++);
        if (keep > n || len > (u16)(end - p))
            return 0;
        n = keep;
        cls = 0;
        for (tail = p + len; p < tail; p++) {
            if (*p >= 0x80) {
                if (*p - 0x80U >= ncodes)
                    return 0;
                s = (const char *)d->codes[*p - 0x80];
                for (i = 0; i < 8 && s[i]; i++) {
                    if (n >= WORD)
                        return 0;
                    d->word[n++] = s[i];
                }
            } else if (*p > 7) {
                if (n >= WORD)
                    return 0;
                d->word[n++] = (char)*p;
            } else {
                cls = *p++;
                break;
            }
        }
        for (i = 0; i < n; i++) {
            const u8 *q = p;

            for (; (cls & 3) == 3 && q < tail && *q != i; q++)
                ;
            io_putc(w, (cls & 3) == 2 || ((cls & 3) == 1 && i == 0) ||
                       ((cls & 3) == 3 && q < tail)
                       ? gus_toupper(d->word[i]) : d->word[i]);
        }
        if (cls & 4)
            io_putc(w, '!');
        mt_nl(w);
        p = tail;
    }
    return 1;
}

int mt_dump_dict(const char *path, IoWr *w)
{
    Dict *d = (Dict *)mem_palloc(sizeof *d);
    u16 nblocks, ncodes, i, n;
    u32 crc, all = 0, at, left;
    OsFile f;
    int r, bad = 0;

    if (d == NULL)
        return GE_NOMEM;
    f = os_open(path, OS_RD);
    r = f < 0 ? f : read_at(f, 0, d->head, 32);
    if (r != GE_OK)
        goto out;
    nblocks = gus_get16(d->head + 12);
    ncodes = gus_get16(d->head + 14);
    io_printf(w, tui_str(STR_MT_D9),
              (unsigned)d->head[4], (unsigned)d->head[5],
              (unsigned long)gus_get32(d->head + 8), (unsigned)nblocks,
              (unsigned)ncodes);
    mt_nl(w);
    if (d->head[4] != 1) {
        r = GE_VERSION;
        goto out;
    }
    r = GE_FORMAT;
    if (nblocks == 0 || nblocks > 512 || ncodes > 128 ||
        gus_get16(d->head + 6) != BLOCK)
        goto out;
    crc = gus_crc32(0, d->head, 16);
    left = 8UL * ncodes + 8UL * nblocks;
    for (at = 32; left > 0; at += n, left -= n) {
        n = (u16)GUS_MIN(left, (u32)BLOCK);
        if (read_at(f, at, d->block, n) != GE_OK)
            goto out;
        crc = gus_crc32(crc, d->block, n);
    }
    if (ncodes > 0 && read_at(f, 32, d->codes, (u16)(8 * ncodes)) != GE_OK)
        goto out;
    if (crc != gus_get32(d->head + 16)) {
        io_puts(w, tui_str(STR_MT_D10));
        mt_nl(w);
        bad = 1;
    }
    at = (at + BLOCK - 1) / BLOCK * BLOCK;
    r = GE_OK;
    for (i = 0; i < nblocks && io_wr_err(w) == GE_OK; i++, at += BLOCK) {
        r = read_at(f, at, d->block, BLOCK);
        if (r != GE_OK)
            break;
        all = gus_crc32(all, d->block, BLOCK);
        if (!dict_block(d, ncodes, w)) {
            io_printf(w, tui_str(STR_MT_D11), (unsigned)i);
            mt_nl(w);
            bad = 1;
        }
    }
    if (r == GE_OK && i == nblocks && all != gus_get32(d->head + 20)) {
        io_puts(w, tui_str(STR_MT_D12));
        mt_nl(w);
        bad = 1;
    }
    if (r == GE_OK && bad)
        r = GE_FORMAT;
out:
    if (f >= 0)
        os_close(f);
    mem_pfree(d);
    return r;
}

/* ================= the help file ================= */

#define H_HEAD 14
#define H_NAME 32U              /* bytes of a name in the index */
#define H_ENTRY (H_NAME + 6)

int mt_dump_help(const char *path, IoWr *w)
{
    u8 *b = (u8 *)mem_palloc(512);
    OsFile f;
    OsStat st;
    u16 n, i, k, len;
    u32 at;
    int r;

    if (b == NULL)
        return GE_NOMEM;
    r = os_stat(path, &st);
    f = r == GE_OK ? os_open(path, OS_RD) : r;
    r = f < 0 ? f : read_at(f, 0, b, H_HEAD);
    if (r == GE_OK) {
        n = gus_get16(b + 8);
        io_printf(w, tui_str(STR_MT_D13), (unsigned)n,
                  (unsigned)gus_get16(b + 10), (unsigned)gus_get16(b + 12));
        mt_nl(w);
        for (i = 0; i < n && r == GE_OK && io_wr_err(w) == GE_OK; i++) {
            r = read_at(f, H_HEAD + (u32)i * H_ENTRY, b, H_ENTRY);
            if (r != GE_OK)
                break;
            at = gus_get32(b + H_NAME);
            len = gus_get16(b + H_NAME + 4);
            io_puts(w, "@topic ");
            put_name(w, b, H_NAME);
            io_printf(w, tui_str(STR_MT_D14), (unsigned long)at, (unsigned)len);
            mt_nl(w);
            if (at > st.size || len > st.size - at) {
                r = GE_FORMAT;
                break;
            }
            for (; len > 0 && r == GE_OK; len = (u16)(len - k), at += k) {
                k = GUS_MIN(len, 512);
                r = read_at(f, at, b, k);
                if (r == GE_OK)
                    io_write(w, b, k);
            }
            mt_nl(w);
        }
    }
    if (f >= 0)
        os_close(f);
    mem_pfree(b);
    return r;
}
