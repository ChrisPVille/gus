/* tmxfer.h -- XMODEM and YMODEM, both ways, as something that is asked again
 * and again to do a little: it never waits, so that the caller can show how
 * far it is and look for a key. The line and the files are the caller's, which
 * is how t_tmxfer.c lets two of them talk over a bad line.
 *
 * XMODEM: one file, 128 bytes a block, with CRC-16 or, if the other side does
 * not know that, a sum of 8 bits. It does not tell the length, so the last block
 * is filled up with Ctrl+Z and stays so. YMODEM: several files with name,
 * length and date, blocks of 1 KB. ZMODEM is left to rz and sz. */
#ifndef TMXFER_H
#define TMXFER_H

#include "gus.h"
#include "gusos.h"

#define XM_YMODEM 1             /* flags; without: XMODEM */
#define XM_SEND 2
#define XM_1K 4                 /* XMODEM that sends blocks of 1 KB */

typedef struct XmIo {
    void *ctx;
    /* As os_ser_read() and os_ser_write(). */
    i16 (*read)(void *ctx, u8 *buf, u16 n);
    i16 (*write)(void *ctx, const u8 *buf, u16 n);
    u32 (*clock)(void *ctx);    /* milliseconds */
    /* Sending: opens the next file. Returns its handle, GE_EOF after the last
     * one or another error, which ends all. */
    OsFile (*next)(void *ctx, char *name, u16 size, u32 *len, u32 *mtime);
    /* Receiving: a file of this name (XMODEM: "") and length (0: not told)
     * comes. Returns a handle open for writing. */
    OsFile (*create)(void *ctx, const char *name, u32 len);
    /* The file is complete, or (whole = 0) not: closes it. */
    int (*done)(void *ctx, OsFile f, int whole, u32 mtime);
} XmIo;

typedef struct Xm {
    XmIo io;
    u8 flags, state;
    u8 sums;                    /* 8-bit sums instead of the CRC */
    u8 no;                      /* number of the block */
    u8 tries, cans, eots;
    u8 header;                  /* the block in hand is YMODEM's block 0 */
    u8 last_file;
    OsFile f;
    u32 size, at;               /* of the file: length (0: unknown), done */
    u32 mtime;
    u32 since;                  /* when it began to wait */
    u16 errors;                 /* blocks sent again */
    u16 files;                  /* complete */
    u16 data;                   /* bytes of the file in the block */
    u16 len, pos;               /* packet: how much is there, has gone */
    int result;
    char name[64];
    u8 p[3 + 1024 + 2];         /* the packet */
} Xm;

void xm_start(Xm *x, int flags, const XmIo *io);
/* Does what can be done at once. Returns GE_BUSY while it goes on; else it has
 * ended: GE_OK, GE_CANCEL (by the other side), GE_IO (no or no sensible answer)
 * or what the calls for files gave. */
int xm_step(Xm *x);
/* The user has had enough: tells the other side. */
void xm_cancel(Xm *x);

#endif
