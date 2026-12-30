/* gus.h -- base types and error codes shared by every GUS source file. */
#ifndef GUS_H
#define GUS_H

#include <limits.h>
#include <stddef.h>

#if !defined(GUS_UNIX) && !defined(GUS_DOS)
#if defined(__WATCOMC__) && defined(__DOS__)
#define GUS_DOS 1
#else
#define GUS_UNIX 1
#endif
#endif

typedef unsigned char u8;
typedef signed char i8;
typedef unsigned short u16;
typedef short i16;
#if UINT_MAX == 0xFFFFFFFFUL
typedef unsigned int u32;
typedef int i32;
#else
typedef unsigned long u32;
typedef long i32;
#endif

#define GUS_VERSION_MAJOR 0
#define GUS_VERSION_MINOR 2
#define GUS_VERSION_STR "0.2.0-alpha1"   /* as the file VERSION */

/* No object, block or buffer is larger than this (design rule 4). */
#define GUS_BLOCK_MAX 32768UL

/* Longest path the suite handles, including the terminating NUL. */
#define GUS_PATH_MAX 200

/* Status codes. Functions return GE_OK or one of the negative values. */
#define GE_OK 0
#define GE_NOMEM (-1)       /* out of working memory: refuse, never crash */
#define GE_IO (-2)          /* read or write failed */
#define GE_NOTFOUND (-3)
#define GE_EXISTS (-4)
#define GE_LOCKED (-5)      /* held by another user */
#define GE_FORMAT (-6)      /* malformed file or stream */
#define GE_VERSION (-7)     /* unknown major format version */
#define GE_RANGE (-8)       /* argument out of range */
#define GE_TOOBIG (-9)      /* does not fit a buffer or a budget */
#define GE_PERM (-10)       /* permission denied or read-only */
#define GE_UNSUPPORTED (-11)
#define GE_CANCEL (-12)     /* the user cancelled */
#define GE_INTERNAL (-13)
#define GE_EOF (-14)
#define GE_BUSY (-15)

#define GUS_MIN(a, b) ((a) < (b) ? (a) : (b))
#define GUS_MAX(a, b) ((a) > (b) ? (a) : (b))
#define GUS_COUNT(a) (sizeof(a) / sizeof((a)[0]))

#endif
