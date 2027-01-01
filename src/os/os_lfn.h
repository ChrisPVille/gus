/* os_lfn.h -- long file names under DOS, private to src/os and its tests.
 * INT 21h AX=71xxh: the DOS of Windows 95 and later, DOSLFN and others. Only
 * the registers are filled in here; the interrupt itself is os_lfn_int() in
 * os_dos.c, in whose place the test on the host puts a DOS of its own. */
#ifndef OS_LFN_H
#define OS_LFN_H

#include "gusos.h"

typedef struct OsLfnRegs {
    u16 ax, bx, cx, dx, si, di;
    void *ds;                   /* in DS:DX; DS:SI if in_si is set */
    void *es;                   /* in ES:DI */
    u8 in_si;
    u8 cf;                      /* the carry flag afterwards */
} OsLfnRegs;
void os_lfn_int(OsLfnRegs *r);

/* What the functions below return if there are no long names on this drive
 * (a CD-ROM, a network): then the old function has to do it. Otherwise a DOS
 * error, 0: none. */
#define OS_LFN_NONE 0x7100

#define OS_LFN_DATA 320         /* bytes of a find */
/* A find in progress. */
typedef struct OsLfnFound {
    u16 attr;
    u16 date, time;             /* as DOS has them */
    u32 size;
    const char *name;           /* in the room given to os_lfn_init */
} OsLfnFound;

/* Set by os_lfn_init if the drive has them; room is for OS_LFN_DATA bytes that
 * are free from then on. */
extern u8 os_lfn_on;
void os_lfn_init(u8 *room, int drive);
/* Long names on the drive of this full path? */
int os_lfn_volume(int drive);
/* ax is that of the old function, 3900h, 3A00h, 3B00h or 4100h. */
u16 os_lfn_path(u16 ax, const char *path);
/* action: 1 open, 0x10 create what does not exist. */
u16 os_lfn_open(const char *path, u16 access, u16 action, int *fd);
u16 os_lfn_rename(const char *from, const char *to);
/* set 0: reads *attr. */
u16 os_lfn_attr(const char *path, int set, u16 *attr);
/* The first file of a pattern; *h is the search, for os_lfn_next and _close. */
u16 os_lfn_first(const char *pattern, u16 attr, u16 *h, OsLfnFound *f);
u16 os_lfn_next(u16 h, OsLfnFound *f);
void os_lfn_close(u16 h);
/* The current directory of a drive (1 = A), "X:/Long name". GE_* code. */
int os_lfn_cwd(char *buf, u16 size, int drive);
/* Puts the long names in the place of short ones in a full path, so that a
 * document has one name only. It stays as it is if it does not exist. */
void os_lfn_whole(char *path, u16 size);

#endif
