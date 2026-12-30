/* guscore.h -- portable helpers used by every library.
 * No OS calls, no heap, no floating point. */
#ifndef GUSCORE_H
#define GUSCORE_H

#include "gus.h"
#include <stdarg.h>

/* ---- byte-stream integers (design rule 7) ----
 * Fixed-width values are big-endian. Variable-length integers ("varints")
 * are little-endian base-128: seven bits per byte, low group first, high bit
 * set on every byte but the last. A u32 takes one to five bytes. */
void gus_put16(u8 *p, u16 v);
void gus_put32(u8 *p, u32 v);
u16 gus_get16(const u8 *p);
u32 gus_get32(const u8 *p);

/* Writes v at p; returns bytes written (1..5). The caller provides 5 bytes. */
int gus_vput(u8 *p, u32 v);
/* Reads a varint from p, not reading at or past end. Returns bytes consumed,
 * or 0 if the varint is truncated or longer than five bytes. */
int gus_vget(const u8 *p, const u8 *end, u32 *v);
/* Bytes gus_vput would write. */
int gus_vlen(u32 v);

/* ---- checksums ---- */
/* CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF): crc16(0xFFFF, "123456789", 9)
 * == 0x29B1. Pass the previous result to continue over more data. */
u16 gus_crc16(u16 crc, const u8 *p, u16 n);
/* CRC-32 (IEEE, reflected, as zlib): start with crc = 0;
 * gus_crc32(0, "123456789", 9) == 0xCBF43926. */
u32 gus_crc32(u32 crc, const u8 *p, u16 n);
/* The checksum of whole files: cheap, about 6 cycles a byte on the 68010 (the
 * CRC-32: 134). The bytes are taken as big-endian 32-bit words, the last one
 * filled up with zeros; a is the sum of the words and b the sum of all values
 * a has had, both modulo 2^32. Any change within one word shows. It does not
 * know the length: compare that too. */
typedef struct GusSum {
    u32 a, b;
    u32 part;               /* bytes of an unfinished word */
    u16 npart;
} GusSum;
/* Set where words in memory are big-endian and can be added as they are. */
#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__)
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define GUS_SUM_DIRECT 1
#endif
#endif
void gus_sum_begin(GusSum *s);
void gus_sum_add(GusSum *s, const u8 *p, u16 n);
void gus_sum_end(GusSum *s);        /* now a and b are valid */

/* ---- characters (ASCII only; bytes >= 128 are never alpha/space) ---- */
int gus_isalpha(int c);
int gus_isdigit(int c);
int gus_isalnum(int c);
int gus_isspace(int c);     /* space, \t, \n, \r, \f, \v */
int gus_isupper(int c);
int gus_islower(int c);
int gus_isxdigit(int c);
int gus_ispunct(int c);
int gus_toupper(int c);
int gus_tolower(int c);

/* ---- strings ---- */
/* Copies at most size-1 bytes and always terminates (size > 0). Returns the
 * length of src, so truncation happened when the result >= size. */
u16 gus_strlcpy(char *dst, const char *src, u16 size);
u16 gus_strlcat(char *dst, const char *src, u16 size);
/* ASCII case-insensitive comparisons. */
int gus_stricmp(const char *a, const char *b);
int gus_strnicmp(const char *a, const char *b, u16 n);
/* First occurrence of needle in hay, case-insensitive if nocase; NULL if none. */
const char *gus_strstr(const char *hay, const char *needle, int nocase);

/* ---- number conversion ---- */
/* Decimal text of v into buf (at least 12 bytes); returns the length. */
int gus_utoa(u32 v, char *buf);
int gus_itoa(i32 v, char *buf);
/* Parses an optionally signed decimal integer. Skips no white space.
 * Returns characters consumed, 0 if there is no digit. Overflow saturates. */
int gus_atoi(const char *s, i32 *v);

/* ---- formatting ----
 * A small printf: %s %c %d %u %x %X %ld %lu %lx %%, with optional '-' and
 * '0' flags and a decimal width (or '*'). %d/%u/%x take int/unsigned,
 * %ld/%lu/%lx take i32/u32 ARGUMENTS CAST TO long/unsigned long.
 * %{one|many} is the first text if the number before it was 1, else the
 * second: "%u record%{|s} %{was|were} read".
 * Always terminates; returns the length that would have been written. */
u16 gus_fmt(char *buf, u16 size, const char *fmt, ...);
u16 gus_vfmt(char *buf, u16 size, const char *fmt, va_list ap);

/* ---- calendar ----
 * Time values are seconds since 1970-01-01 00:00 in a u32 (good to 2106).
 * These are pure arithmetic on the proleptic Gregorian calendar; time zones
 * are applied by the caller (see os_tz_offset). */
typedef struct GusDate {
    i16 year;       /* e.g. 2026 */
    u8 month;       /* 1..12 */
    u8 day;         /* 1..31 */
    u8 hour, min, sec;
    u8 wday;        /* 0 = Sunday */
    u16 yday;       /* 0..365 */
} GusDate;

void gus_date_from_time(u32 t, GusDate *d);
u32 gus_date_to_time(const GusDate *d);     /* ignores wday and yday */
/* Days since 1970-01-01 for a civil date, and back. */
i32 gus_days_from_civil(int y, int m, int d);
void gus_civil_from_days(i32 days, int *y, int *m, int *d);
int gus_days_in_month(int y, int m);
int gus_is_leap(int y);
/* "2026-12-29" (11 bytes with NUL) and "13:05" (6 bytes with NUL). */
void gus_fmt_date(char *buf, const GusDate *d);
void gus_fmt_hm(char *buf, const GusDate *d);

/* ---- sorting ----
 * Shell sort of n elements of the given size (n*size <= 32 KB) in place.
 * No recursion, no heap. cmp returns <0, 0, >0. Not stable. */
void gus_sort(void *base, u16 n, u16 size,
              int (*cmp)(const void *a, const void *b));

#endif
