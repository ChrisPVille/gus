/* gusio.c -- buffered byte streams. See gusio.h. */
#include "gusio.h"
#include "guscore.h"
#include <string.h>

void io_rd_file(IoRd *r, OsFile f, u8 *buf, u16 cap)
{
    r->f = f;
    r->buf = buf;
    r->data = buf;
    r->cap = cap;
    r->pos = r->len = 0;
    r->offset = 0;
    r->err = GE_OK;
    r->eof = 0;
    r->crc_on = 0;
    r->crc = 0;
    r->crc_from = 0;
}

void io_rd_mem(IoRd *r, const u8 *data, u16 n)
{
    r->f = -1;
    r->buf = NULL;
    r->data = data;
    r->cap = n;
    r->pos = 0;
    r->len = n;
    r->offset = 0;
    r->err = GE_OK;
    r->eof = 0;
    r->crc_on = 0;
    r->crc = 0;
    r->crc_from = 0;
}

/* Adds the delivered bytes that are still in the buffer to the CRC. */
static void rd_sum(IoRd *r)
{
    if (r->crc_on && r->pos > r->crc_from) {
        r->crc = gus_crc32(r->crc, r->data + r->crc_from,
                           (u16)(r->pos - r->crc_from));
        r->crc_from = r->pos;
    }
}

void io_rd_crc(IoRd *r, int on)
{
    if (on) {
        r->crc = 0;
        r->crc_from = r->pos;
    } else {
        rd_sum(r);
    }
    r->crc_on = on != 0;
}

/* Refills an empty buffer. Returns 1 if bytes are available. */
static int rd_fill(IoRd *r)
{
    i16 n;

    if (r->pos < r->len)
        return 1;
    rd_sum(r);
    if (r->eof || r->err != GE_OK || r->f < 0) {
        r->eof = 1;
        return 0;
    }
    r->offset += r->len;
    r->pos = r->len = r->crc_from = 0;
    n = os_read(r->f, r->buf, r->cap);
    if (n < 0) {
        r->err = n;
        return 0;
    }
    if (n == 0) {
        r->eof = 1;
        return 0;
    }
    r->len = (u16)n;
    return 1;
}

int io_getc(IoRd *r)
{
    if (!rd_fill(r))
        return -1;
    return r->data[r->pos++];
}

int io_peek(IoRd *r)
{
    if (!rd_fill(r))
        return -1;
    return r->data[r->pos];
}

int io_read(IoRd *r, void *dst, u16 n)
{
    u8 *d = (u8 *)dst;

    while (n > 0) {
        u16 k;

        if (!rd_fill(r))
            return r->err != GE_OK ? r->err : GE_EOF;
        k = (u16)(r->len - r->pos);
        if (k > n)
            k = n;
        memcpy(d, r->data + r->pos, k);
        r->pos = (u16)(r->pos + k);
        d += k;
        n = (u16)(n - k);
    }
    return GE_OK;
}

int io_get_varint(IoRd *r, u32 *v)
{
    u32 acc = 0;
    int shift = 0, c, count = 0;

    for (;;) {
        c = io_getc(r);
        if (c < 0) {
            if (r->err != GE_OK)
                return r->err;
            return count == 0 ? GE_EOF : GE_FORMAT;
        }
        if (++count > 5)
            return GE_FORMAT;
        acc |= (u32)(c & 0x7F) << shift;
        if (!(c & 0x80))
            break;
        shift += 7;
    }
    *v = acc;
    return GE_OK;
}

i16 io_get_line(IoRd *r, char *dst, u16 size, int *more)
{
    u16 n = 0;
    int c;

    if (more)
        *more = 0;
    c = io_peek(r);
    if (c < 0) {
        dst[0] = 0;
        return (i16)(r->err != GE_OK ? r->err : GE_EOF);
    }
    for (;;) {
        c = io_peek(r);
        if (c < 0)
            break;
        if (c == '\n') {
            r->pos++;
            break;
        }
        if (n + 1 >= size) {
            if (more)
                *more = 1;
            dst[n] = 0;
            return GE_TOOBIG;
        }
        if (c == '\r') {
            r->pos++;
            if (io_peek(r) == '\n') {
                r->pos++;
                break;
            }
            dst[n++] = '\r';   /* a lone CR is data */
            continue;
        }
        dst[n++] = (char)c;
        r->pos++;
    }
    dst[n] = 0;
    return (i16)n;
}

u32 io_rd_tell(const IoRd *r)
{
    return r->offset + r->pos;
}

int io_rd_err(const IoRd *r)
{
    return r->err;
}

void io_wr_file(IoWr *w, OsFile f, u8 *buf, u16 cap)
{
    w->f = f;
    w->buf = buf;
    w->cap = cap;
    w->len = 0;
    w->total = 0;
    w->err = GE_OK;
    w->crc_on = 0;
    w->crc = 0;
    w->crc_from = 0;
}

void io_wr_mem(IoWr *w, u8 *buf, u16 cap)
{
    io_wr_file(w, -1, buf, cap);
}

/* Adds the accepted bytes that are still in the buffer to the CRC. */
static void wr_sum(IoWr *w)
{
    if (w->crc_on && w->len > w->crc_from) {
        w->crc = gus_crc32(w->crc, w->buf + w->crc_from,
                           (u16)(w->len - w->crc_from));
        w->crc_from = w->len;
    }
}

void io_wr_crc(IoWr *w, int on)
{
    if (on) {
        w->crc = 0;
        w->crc_from = w->len;
    } else {
        wr_sum(w);
    }
    w->crc_on = on != 0;
}

int io_flush(IoWr *w)
{
    wr_sum(w);
    if (w->err == GE_OK && w->f >= 0 && w->len > 0) {
        i16 n = os_write(w->f, w->buf, w->len);

        if (n < 0)
            w->err = n;
        w->len = w->crc_from = 0;
    }
    return w->err;
}

void io_putc(IoWr *w, int c)
{
    if (w->err != GE_OK)
        return;
    if (w->len >= w->cap) {
        if (w->f < 0) {
            w->err = GE_TOOBIG;
            return;
        }
        if (io_flush(w) != GE_OK)
            return;
    }
    w->buf[w->len++] = (u8)c;
    w->total++;
}

void io_write(IoWr *w, const void *src, u16 n)
{
    const u8 *s = (const u8 *)src;

    while (n > 0 && w->err == GE_OK) {
        u16 k = (u16)(w->cap - w->len);

        if (k == 0) {
            if (w->f < 0) {
                w->err = GE_TOOBIG;
                return;
            }
            if (io_flush(w) != GE_OK)
                return;
            continue;
        }
        if (k > n)
            k = n;
        memcpy(w->buf + w->len, s, k);
        w->len = (u16)(w->len + k);
        w->total += k;
        s += k;
        n = (u16)(n - k);
    }
}

void io_puts(IoWr *w, const char *s)
{
    io_write(w, s, (u16)strlen(s));
}

void io_put_varint(IoWr *w, u32 v)
{
    u8 tmp[5];

    io_write(w, tmp, (u16)gus_vput(tmp, v));
}

void io_put_u32(IoWr *w, u32 v)
{
    char tmp[12];

    io_write(w, tmp, (u16)gus_utoa(v, tmp));
}

void io_put_i32(IoWr *w, i32 v)
{
    char tmp[13];

    io_write(w, tmp, (u16)gus_itoa(v, tmp));
}

void io_printf(IoWr *w, const char *fmt, ...)
{
    static char tmp[256];
    va_list ap;
    u16 n;

    va_start(ap, fmt);
    n = gus_vfmt(tmp, (u16)sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n > sizeof(tmp) - 1)
        n = (u16)(sizeof(tmp) - 1);
    io_write(w, tmp, n);
}

u32 io_wr_tell(const IoWr *w)
{
    return w->total;
}

int io_wr_err(const IoWr *w)
{
    return w->err;
}
