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

/* What docs/phase0/catalogue.md marks "Full" is not in the DOS edition: whole
 * files are in FULLONLY of tools/mk/ovl.mk, commands in src/res/full.lst, and code in
 * files that DOS needs is within this. */
#ifdef GUS_UNIX
#define GUS_FULL 1
#endif

#ifdef __NetBSD__
/* Strict C89 hides it in <stdlib.h>, which gives it this name: under its own it
 * is one for old programs, and the linker complains. */
extern int putenv(char *) __asm__("__putenv50");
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
#define GUS_VERSION_STR "0.3.0-dev"   /* as the file VERSION */

/* No object, block or buffer is larger than this (design rule 4). */
#define GUS_BLOCK_MAX 32768UL

/* Longest path the suite handles, including the terminating NUL. */
#define GUS_PATH_MAX 200

/* static const u8 GUS_CODE table[] = ...: on DOS it lies in the code segment of
 * its file, which is an overlay, and takes no resident memory. Only functions of
 * the same file that are not in tools/mk/ovl.hot may read it, and only as
 * table[i]: the linker takes its address, when passed to a function or kept, for
 * that of a function and puts a vector there, and what is read is garbage. */
#ifdef GUS_DOS
#define GUS_CODE __based(__segname("_CODE"))
#else
#define GUS_CODE
#endif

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
#define GE_FULL (-16)       /* the disk is full */
#define GE_NOTREADY (-17)   /* a printer that is off or has no paper */
#define GE_NOIDS (-18)      /* no numbers left for new things in a shared
                             * document until it was connected again */

#define GUS_MIN(a, b) ((a) < (b) ? (a) : (b))
#define GUS_MAX(a, b) ((a) > (b) ? (a) : (b))
#define GUS_COUNT(a) (sizeof(a) / sizeof((a)[0]))

#endif
