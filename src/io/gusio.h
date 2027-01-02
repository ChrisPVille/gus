/* gusio.h -- buffered byte streams over OS files or memory, for format
 * readers and writers (design rule 7: formats are byte streams).
 * The caller owns the stream structure and its buffer; nothing is heap
 * allocated. Errors are sticky: after one, calls do nothing and io_*_err()
 * reports the first error. */
#ifndef GUSIO_H
#define GUSIO_H

#include "gus.h"
#include "gusos.h"
#include "guscore.h"

typedef struct IoRd {
    OsFile f;           /* -1 for a memory stream */
    u8 *buf;            /* refill buffer (NULL for memory) */
    const u8 *data;     /* bytes being read: buf, or the memory */
    u16 cap;            /* buffer size */
    u16 pos, len;       /* next byte and count of valid bytes in buf */
    u32 offset;         /* stream offset of buf[0] */
    int err;            /* GE_OK, or the first error */
    u8 eof;
    u8 whole;           /* set it after io_rd_file for a file on a disk: then
                         * the end is where a read comes up short, and does
                         * not take another one to find */
    u8 sum_on;
    GusSum sum;         /* see io_rd_sum */
    u16 sum_from;       /* first byte in the buffer that sum lacks */
    int (*tell)(u32 at);        /* see below; NULL after io_rd_file */
    /* For io_rd_chars: */
    u8 chars;           /* IO_CH_*, 0: bytes */
    u8 other;
    u8 high;            /* there was a character above 127 */
    u8 cut;
    u16 rest, end;      /* bytes still to be translated */
    u8 tag[12];
#ifndef GUS_DOS
    /* If not NULL: looks at the bytes of the file in the buffer from p on.
     * Returns up to where there is no character above 127, or NULL: not known.
     * 128 to 0x9A alone, which are no UTF-8, may be there. */
    const u8 *(*look)(struct IoRd *r, const u8 *p);
#endif
} IoRd;

/* Progress: if set, tell is called with the offset in the stream when a buffer
 * of a file has been read, or written. Nonzero ends the stream with
 * GE_CANCEL. */

/* Reads from an open file through buf (cap >= 16). For files as
 * long as documents 8 KB at an even address, a multiple of 4: on the CMMC-68
 * 1 KB pieces take twice as long to read, and to write. */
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
/* Starts (on != 0) a checksum (GusSum) of the bytes delivered from now on, or
 * ends it: then r->sum is valid. It is computed a buffer at a time. A reader
 * that looks at the buffer itself (tx_gw_load) may add bytes beforehand and
 * move sum_from: then the sum is that of the file only once all is read. */
void io_rd_sum(IoRd *r, int on);

/* ---- characters (gusioch.c) ----
 * Text is one byte a character in memory and UTF-8 in files (guschar.h). */
#define IO_CH_KEEP 1        /* a file of GUS, or one that is only looked at:
                             * what GUS has not stays as it is */
#define IO_CH_GW 2          /* a file of GUS that says it is UTF-8: it becomes
                             * \c{u+0159}, */
#define IO_CH_IMPORT 3      /* and in other files {u+0159} */
#define IO_CH_RAW 0x80      /* none of these, whatever the format says */
#define IO_TAG 12
#define IO_CH_TAGS 0x20     /* IoWr.chars: {u+0159} goes out as the character */
/* From here on the stream gives characters: what is UTF-8 as one byte, and a
 * byte that is not as `other` (CH_*) has it; CH_AUTO is code page 1252. Once
 * for a stream, and only for one of a file. io_rd_tell() is right at the ends of
 * the buffers only, as at that of the file. */
void io_rd_chars(IoRd *r, int kind, int other);
int io_rd_next(IoRd *r);    /* fills the buffer of such a stream */
/* For a text of another program: UTF-8, and what is not as the code page of DOS
 * has it, or 1252. io_tags: the characters that GUS has not since then. */
void io_rd_import(IoRd *r);
int io_system_set(void);    /* that code page: CH_*, 0: 1252 */
u8 io_other_char(int set, u8 c);    /* a byte that is no UTF-8 */
extern u16 io_tags;
/* The same for a text in a field of size bytes, without the code page. Returns
 * its length. */
u16 io_text_import(char *s, u16 size);
/* The first byte above 127 in [p, end), or end. */
const u8 *io_high(const u8 *p, const u8 *end);
/* The same as io_rd_chars for bytes in memory, in place, like IO_CH_KEEP.
 * Returns how many are left. *cut of them, at the end, begin a character and are
 * as they were. */
u16 io_from_file(u8 *p, u16 n, u8 *cut);

typedef struct IoWr {
    OsFile f;           /* -1 for a memory stream */
    u8 *buf;
    u16 cap;
    u16 len;            /* bytes pending in buf */
    u32 total;          /* bytes written so far, including pending */
    int err;
    u8 sum_on;
    GusSum sum;         /* see io_wr_sum */
    u16 sum_from;       /* first byte in the buffer that sum lacks */
    int (*tell)(u32 at);
    u8 chars;           /* see io_wr_chars; 0: bytes */
    u32 brace;          /* total after a "{" that came from "{u+007b}" */
} IoWr;

void io_wr_file(IoWr *w, OsFile f, u8 *buf, u16 cap);
/* Writes into buf; when it is full the stream fails with GE_TOOBIG.
 * The result is buf[0 .. w->len). */
void io_wr_mem(IoWr *w, u8 *buf, u16 cap);
/* From here on what is written are characters, and go out in a set: CH_UTF8,
 * CH_437, CH_ASCII ...; CH_WIN is code page 1252. What the set has not is
 * written as a tag like {e'}. */
void io_wr_chars(IoWr *w, int set);
void io_wr_text(IoWr *w, const u8 *s, u16 n);   /* for io_write */
/* The set that files of text for other programs are written in: CSV, plain text,
 * Markdown. The user chooses it in the export dialog, or with the setting
 * export.charset: ascii, 1252, 437, 850, utf8; io_text_no is its place in this
 * list. A stream into memory stays as it is.
 * A tag such as {u+0159} goes out as the character that it stands for, if the set
 * has it. */
#define IO_TEXT_UTF8 4
extern u8 io_text_no;
void io_text_set(const char *name);
void io_wr_export(IoWr *w);
int io_wr_part(IoWr *w);    /* io_flush() in the middle of such a stream: what may
                             * be the beginning of a tag stays in the buffer */
void io_putc(IoWr *w, int c);
void io_write(IoWr *w, const void *src, u16 n);
void io_puts(IoWr *w, const char *s);
/* IO_PUT_CODE(w, "text"): io_puts for a constant that on DOS lies in the code of
 * its file and not in resident memory: see GUS_CODE in gus.h. */
#ifdef GUS_DOS
#define IO_PUT_CODE(w, text) do { \
        static const char GUS_CODE ic_text[] = text; \
        u16 ic_i; \
        for (ic_i = 0; ic_text[ic_i] != 0; ic_i++) \
            io_putc(w, ic_text[ic_i]); \
    } while (0)
#else
#define IO_PUT_CODE(w, text) io_puts(w, text)
#endif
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
/* The same for the bytes accepted from now on, in w->sum. */
void io_wr_sum(IoWr *w, int on);

#endif
