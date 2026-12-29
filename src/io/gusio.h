/* gusio.h -- buffered byte streams over OS files or memory, for format
 * readers and writers (design rule 7: formats are byte streams).
 * The caller owns the stream structure and its buffer; nothing is heap
 * allocated. Errors are sticky: after one, calls do nothing and io_*_err()
 * reports the first error. */
#ifndef GUSIO_H
#define GUSIO_H

#include "gus.h"
#include "gusos.h"

typedef struct IoRd {
    OsFile f;           /* -1 for a memory stream */
    u8 *buf;            /* refill buffer (NULL for memory) */
    const u8 *data;     /* bytes being read: buf, or the memory */
    u16 cap;            /* buffer size */
    u16 pos, len;       /* next byte and count of valid bytes in buf */
    u32 offset;         /* stream offset of buf[0] */
    int err;            /* GE_OK, or the first error */
    u8 eof;
    u8 crc_on;
    u32 crc;            /* see io_rd_crc */
    u16 crc_from;       /* first byte in the buffer that crc lacks */
} IoRd;

/* Reads from an open file through buf (cap >= 16; 512 is a good size). */
void io_rd_file(IoRd *r, OsFile f, u8 *buf, u16 cap);
/* Reads from n bytes of memory (n <= 32767). */
void io_rd_mem(IoRd *r, const u8 *data, u16 n);
/* Next byte 0..255, or -1 at end of stream or on error. */
int io_getc(IoRd *r);
/* Next byte without consuming it, or -1. */
int io_peek(IoRd *r);
/* Reads exactly n bytes; returns GE_OK, or GE_EOF/GE_IO if fewer exist. */
int io_read(IoRd *r, void *dst, u16 n);
/* Reads a varint; GE_FORMAT if malformed, GE_EOF at a clean end of stream
 * (no byte read). */
int io_get_varint(IoRd *r, u32 *v);
/* Reads one text line into dst without its LF or CR LF terminator and
 * terminates it with NUL. Returns the line length (>= 0), GE_EOF when no
 * byte is left, or GE_TOOBIG when the line is longer than size-1: then
 * size-1 bytes were stored and the rest of the line is still to be read
 * (the next call continues it; *more, if not NULL, is set to 1 when the
 * stored text is not the end of the line, else 0). */
i16 io_get_line(IoRd *r, char *dst, u16 size, int *more);
/* Stream offset of the next byte to be read. */
u32 io_rd_tell(const IoRd *r);
int io_rd_err(const IoRd *r);
/* Keeps a CRC-32 of the bytes delivered from now on (on != 0, starting at 0)
 * in r->crc. It is computed a buffer at a time: the field is complete once a
 * call has met the end of the stream, or after switching it off. */
void io_rd_crc(IoRd *r, int on);

typedef struct IoWr {
    OsFile f;           /* -1 for a memory stream */
    u8 *buf;
    u16 cap;
    u16 len;            /* bytes pending in buf */
    u32 total;          /* bytes written so far, including pending */
    int err;
    u8 crc_on;
    u32 crc;            /* see io_wr_crc */
    u16 crc_from;       /* first byte in the buffer that crc lacks */
} IoWr;

void io_wr_file(IoWr *w, OsFile f, u8 *buf, u16 cap);
/* Writes into buf; when it is full the stream fails with GE_TOOBIG.
 * The result is buf[0 .. w->len). */
void io_wr_mem(IoWr *w, u8 *buf, u16 cap);
void io_putc(IoWr *w, int c);
void io_write(IoWr *w, const void *src, u16 n);
void io_puts(IoWr *w, const char *s);
void io_put_varint(IoWr *w, u32 v);
/* Decimal number. */
void io_put_u32(IoWr *w, u32 v);
void io_put_i32(IoWr *w, i32 v);
/* gus_fmt into the stream (the formatted text is limited to 255 bytes). */
void io_printf(IoWr *w, const char *fmt, ...);
/* Writes pending bytes to the file. Returns the stream's error state. */
int io_flush(IoWr *w);
u32 io_wr_tell(const IoWr *w);
int io_wr_err(const IoWr *w);
/* Keeps a CRC-32 of the bytes accepted from now on (on != 0, starting at 0)
 * in w->crc: complete after io_flush or after switching it off. */
void io_wr_crc(IoWr *w, int on);

#endif
