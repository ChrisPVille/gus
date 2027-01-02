/* os_dos.c -- gusos for DOS 3.3 and later, Open Watcom, large model, 8086.
 * See gusos.h for the contract. File handles are DOS handles; errors come
 * from the INT 21h return codes, not from errno. */
#include "gusos.h"
#include "guscore.h"
#include "os_prn_dos.h"
#include "os_lfn.h"

#include <conio.h>
#include <direct.h>
#include <dos.h>
#include <i86.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FDS 32
#define FD_OPEN 1
#define FD_APPEND 2
static u8 fd_flags[MAX_FDS];

/* A search for the entries of a directory. */
typedef struct Search { struct find_t ft; u8 first; } Search;
/* Those in progress. Not from the heap, which gusmem may have
 * used up. With long names DOS keeps them itself and OsDir.impl has what it
 * calls them: then it is the room for os_lfn_dos.c. */
#define MAX_DIRS 6
static union {
    struct { Search s; u8 used; } d[MAX_DIRS];
    u8 lfn[OS_LFN_DATA];
} room;
#define dirs room.d

#define ATTR_ANY (_A_HIDDEN | _A_SYSTEM | _A_SUBDIR)
/* Left to DOS and to the C library. */
#define MEM_RESERVE 4096UL

#define BIOS_U8(off) (*(volatile u8 __far *)MK_FP(0x40, off))
#define BIOS_U16(off) (*(volatile u16 __far *)MK_FP(0x40, off))
#define TICKS_PER_DAY 0x1800B0UL

static char prog_dir[GUS_PATH_MAX];     /* absolute, no '/' at the end */

static OsVideo vid;
static int vid_is_open;
static u16 __far *vid_mem;
static u8 vid_old_mode, vid_old_break;
static u16 vid_old_shape;

/* ---- helpers ---- */

static int map_dos(unsigned e)
{
    switch (e) {
    case 0:
        return GE_OK;
    case 2:                 /* file not found */
    case 3:                 /* path not found */
    case 15:                /* invalid drive */
    case 18:                /* no more files */
        return GE_NOTFOUND;
    case 5:                 /* access denied */
    case 19:                /* write-protected disk */
        return GE_PERM;
    case 8:
    case 4:                 /* no handles left */
        return GE_NOMEM;
    case 32:                /* sharing violation */
    case 33:                /* lock violation */
        return GE_LOCKED;
    case 80:
        return GE_EXISTS;
    case 39:                /* no space to finish */
    case 82:                /* the root directory is full */
        return GE_FULL;
    default:
        return GE_IO;
    }
}

static int copy_out(char *buf, u16 size, const char *s)
{
    return gus_strlcpy(buf, s, size) < size ? GE_OK : GE_TOOBIG;
}

/* INT 21h function ah (in the high byte of ax) on one path. Returns the
 * DOS error, 0 if none. */
static unsigned dos_path_call(u16 ax, const char *path)
{
    union REGS r;
    struct SREGS sr;

    if (os_lfn_on) {
        r.w.ax = os_lfn_path(ax, path);
        if (r.w.ax != OS_LFN_NONE)
            return r.w.ax;
    }
    segread(&sr);
    r.w.ax = ax;
    r.w.cx = 0;
    r.w.dx = FP_OFF(path);
    sr.ds = FP_SEG(path);
    intdosx(&r, &r, &sr);
    if (!r.w.cflag)
        return 0;
    return r.w.ax ? r.w.ax : 1;
}

void os_lfn_int(OsLfnRegs *l)
{
    union REGS r;
    struct SREGS sr;

    segread(&sr);
    r.w.ax = l->ax;
    r.w.bx = l->bx;
    r.w.cx = l->cx;
    r.w.dx = l->dx;
    r.w.si = l->si;
    r.w.di = l->di;
    if (l->ds != NULL) {
        sr.ds = FP_SEG(l->ds);
        if (l->in_si)
            r.w.si = FP_OFF(l->ds);
        else
            r.w.dx = FP_OFF(l->ds);
    }
    if (l->es != NULL) {
        sr.es = FP_SEG(l->es);
        r.w.di = FP_OFF(l->es);
    }
    intdosx(&r, &r, &sr);
    l->ax = r.w.ax;
    l->bx = r.w.bx;
    l->cx = r.w.cx;
    l->cf = (u8)(r.w.cflag != 0);
}

static u32 dos_time(u16 date, u16 time)
{
    GusDate d;

    d.year = (i16)(1980 + (date >> 9));
    d.month = (u8)((date >> 5) & 15);
    d.day = (u8)(date & 31);
    d.hour = (u8)(time >> 11);
    d.min = (u8)((time >> 5) & 63);
    d.sec = (u8)((time & 31) * 2);
    if (d.month == 0)
        d.month = 1;
    if (d.day == 0)
        d.day = 1;
    return gus_date_to_time(&d);
}

/* ---- start-up ---- */

/* A drive that is not ready or a printer without paper is an error code for
 * the caller, not an "Abort, Retry, Fail?" on top of the screen. DOS calls
 * this on its own stack, so there must be no stack check. */
#pragma off(check_stack)
static int __far crit_error(unsigned deverr, unsigned errcode,
                            unsigned __far *devhdr)
{
    (void)deverr;
    (void)errcode;
    (void)devhdr;
    return _HARDERR_FAIL;
}
#pragma on(check_stack)

int os_init(int argc, char **argv)
{
    char *base;
    unsigned drive;
    int rc;

    /* To keep the arguments and a table of the environment the C library has made its
     * near heap as large as it can get, 27 KB. What is not in use goes back to DOS.
     * It cannot grow again, as the working memory comes to lie behind it: nothing here
     * calls malloc(), and the library does not after the start. */
    _nheapshrink();
    _harderr(crit_error);
    _dos_getdrive(&drive);
    os_lfn_init(room.lfn, (int)drive);
    memset(fd_flags, 0, sizeof fd_flags);
    /* DOS passes the full path of the program. */
    rc = os_path_abs(prog_dir, sizeof prog_dir,
                     argc > 0 && argv[0] != NULL ? argv[0] : "X");
    if (rc != GE_OK)
        return rc;
    base = prog_dir + (os_path_base(prog_dir) - prog_dir);
    if (base > prog_dir + 3)
        base--;                         /* but keep the slash of "C:/" */
    *base = '\0';
    return GE_OK;
}

void os_shutdown(void)
{
    int i;

    os_ser_close();
    os_xmem_close();
    os_vid_close();
    for (i = 0; i < MAX_FDS; i++)
        if (fd_flags[i] & FD_OPEN)
            os_close(i);
}

void os_exit(int status)
{
    os_shutdown();
    exit(status);
}

const char *os_getenv(const char *name)
{
    return getenv(name);
}

/* DOS 3.3 and later can tell; the older ones have the one of the card. */
u16 os_codepage(void)
{
    union REGS r;

    r.w.ax = 0x6601;
    r.w.bx = 0;
    intdos(&r, &r);
    return (u16)(r.w.cflag || r.w.bx == 0 ? 437 : r.w.bx);
}

/* The session sets only $GUSTERM, for a serial terminal, which there is none
 * of here. The function of the C library takes 3 KB. */
int putenv(const char *s)
{
    (void)s;
    return 0;
}

/* ---- files ---- */

/* Opens a file, or makes one that must not be there. */
static unsigned dos_open(const char *path, unsigned acc, int make, int *fd)
{
    unsigned e;

    if (os_lfn_on) {
        e = os_lfn_open(path, (u16)acc, (u16)(make ? 0x10 : 1), fd);
        if (e != OS_LFN_NONE)
            return e;
    }
    return make ? _dos_creatnew(path, _A_NORMAL, fd)
                : _dos_open(path, acc, fd);
}

OsFile os_open(const char *path, int mode)
{
    OsStat st;
    int fd = -1;
    unsigned e, n;
    unsigned acc = (mode & OS_RDWR) == OS_RDWR ? 2 : (mode & OS_WR) ? 1 : 0;

    if (!(mode & OS_RDWR))
        return GE_RANGE;
    if ((mode & (OS_CREATE | OS_EXCL)) == (OS_CREATE | OS_EXCL)) {
        e = dos_open(path, acc, 1, &fd);
        /* Some networks and emulators say "access denied" instead. */
        if (e == 5 && os_stat(path, &st) == GE_OK)
            e = 80;
    } else {
        /* Opening first keeps the attributes of an existing file and lets
         * device names through. */
        e = dos_open(path, acc, 0, &fd);
        if (e == 0 && (mode & OS_TRUNC))
            e = _dos_write(fd, path, 0, &n);    /* 0 bytes: cut here */
        else if (e == 2 && (mode & OS_CREATE))
            e = dos_open(path, acc, 1, &fd);
    }
    if (e != 0) {
        if (fd >= 0)
            _dos_close(fd);
        return map_dos(e);
    }
    if (fd >= MAX_FDS) {
        _dos_close(fd);
        return GE_NOMEM;
    }
    fd_flags[fd] = (u8)(FD_OPEN | ((mode & OS_APPEND) ? FD_APPEND : 0));
    return fd;
}

i16 os_read(OsFile f, void *buf, u16 n)
{
    unsigned got, e;

    if (n > 32767)
        return GE_RANGE;
    e = _dos_read(f, buf, n, &got);
    return e ? (i16)map_dos(e) : (i16)got;
}

i16 os_write(OsFile f, const void *buf, u16 n)
{
    unsigned put, e;

    if (n > 32767)
        return GE_RANGE;
    if (n == 0)
        return 0;               /* DOS would truncate the file here */
    if (f == OS_PRN)
        return os_prn_write(buf, n);
    if (f >= 0 && f < MAX_FDS && (fd_flags[f] & FD_APPEND))
        os_seek(f, 0, OS_SEEK_END);
    e = _dos_write(f, buf, n, &put);
    if (e)
        return (i16)map_dos(e);
    return put == n ? (i16)n : GE_FULL;
}

/* INT 21h AH=42h. */
static int seek_raw(OsFile f, i32 off, int whence, i32 *pos)
{
    union REGS r;

    r.w.ax = (u16)(0x4200 | whence);
    r.w.bx = (u16)f;
    r.w.cx = (u16)((u32)off >> 16);
    r.w.dx = (u16)off;
    intdos(&r, &r);
    if (r.w.cflag)
        return map_dos(r.w.ax);
    *pos = (i32)(((u32)r.w.dx << 16) | r.w.ax);
    return GE_OK;
}

i32 os_seek(OsFile f, i32 off, int whence)
{
    i32 pos, base;
    int rc;

    if (whence < OS_SEEK_SET || whence > OS_SEEK_END)
        return GE_RANGE;
    if (off < 0) {
        /* DOS accepts a position before the start; check it here. */
        if (whence == OS_SEEK_SET)
            return GE_RANGE;
        rc = seek_raw(f, 0, OS_SEEK_CUR, &pos);
        base = pos;
        if (rc == GE_OK && whence == OS_SEEK_END)
            rc = seek_raw(f, 0, OS_SEEK_END, &base);
        if (rc != GE_OK)
            return rc;
        if (base + off < 0) {
            seek_raw(f, pos, OS_SEEK_SET, &pos);
            return GE_RANGE;
        }
    }
    rc = seek_raw(f, off, whence, &pos);
    if (rc != GE_OK)
        return rc;
    return pos < 0 ? GE_RANGE : pos;
}

int os_close_sync(OsFile f)
{
    const int rc = os_sync(f), rc2 = os_close(f);

    return rc != GE_OK ? rc : rc2;
}

int os_truncate(OsFile f, u32 size)
{
    unsigned put;
    i32 at = os_seek(f, (i32)size, OS_SEEK_SET);

    if (at < 0)
        return (int)at;
    return map_dos(_dos_write(f, &put, 0, &put));   /* 0 bytes: cut here */
}

int os_sync(OsFile f)
{
    union REGS r;

    r.h.ah = 0x68;              /* commit file, DOS 3.3 */
    r.h.al = 0;
    r.w.bx = (u16)f;
    intdos(&r, &r);
    if (!r.w.cflag)
        return GE_OK;
    /* Closing a duplicate handle also writes the directory entry. */
    r.h.ah = 0x45;
    r.w.bx = (u16)f;
    intdos(&r, &r);
    if (r.w.cflag)
        return map_dos(r.w.ax);
    return map_dos(_dos_close(r.w.ax));
}

int os_close(OsFile f)
{
    if (f >= 0 && f < MAX_FDS)
        fd_flags[f] = 0;
    return map_dos(_dos_close(f));
}

int os_stat(const char *path, OsStat *st)
{
    char abs[GUS_PATH_MAX];
    /* Always at the same address: emu2 has a table of search areas by their
     * address, which searches at every stack depth would fill. */
    static struct find_t ft;
    struct _diskfree_t df;
    OsLfnFound f;
    u16 h;
    unsigned e;
    int rc;

    if (strpbrk(path, "*?") != NULL || *path == '\0')
        return GE_NOTFOUND;
    rc = os_path_abs(abs, sizeof abs, path);
    if (rc != GE_OK)
        return rc;
    memset(st, 0, sizeof *st);
    if (abs[3] == '\0') {
        /* A root directory has no entry to find. */
        if (_dos_getdiskfree(abs[0] - 'A' + 1, &df) != 0)
            return GE_NOTFOUND;
        st->is_dir = 1;
        return GE_OK;
    }
    e = OS_LFN_NONE;
    if (os_lfn_on) {
        e = os_lfn_first(abs, ATTR_ANY, &h, &f);
        if (e == 0) {
            os_lfn_close(h);
            ft.attrib = (char)f.attr;
            ft.size = f.size;
            ft.wr_date = f.date;
            ft.wr_time = f.time;
        }
    }
    if (e == OS_LFN_NONE)
        e = _dos_findfirst(abs, ATTR_ANY, &ft);
    if (e)
        return map_dos(e);
    st->is_dir = (ft.attrib & _A_SUBDIR) != 0;
    st->read_only = (ft.attrib & _A_RDONLY) != 0;
    st->size = st->is_dir ? 0 : ft.size;
    st->mtime = dos_time(ft.wr_date, ft.wr_time);
    return GE_OK;
}

int os_remove(const char *path)
{
    if (strpbrk(path, "*?") != NULL)
        return GE_NOTFOUND;
    return map_dos(dos_path_call(0x4100, path));
}

int os_rename(const char *from, const char *to)
{
    char a[GUS_PATH_MAX], b[GUS_PATH_MAX];
    union REGS r;
    struct SREGS sr;
    OsStat st;
    int rc;

    rc = os_stat(from, &st);
    if (rc == GE_OK)
        rc = os_path_abs(a, sizeof a, from);
    if (rc == GE_OK)
        rc = os_path_abs(b, sizeof b, to);
    if (rc != GE_OK)
        return rc;
    if (gus_stricmp(a, b) == 0)
        return GE_OK;           /* names have no case: nothing to do */
    if (os_stat(b, &st) == GE_OK) {
        if (st.is_dir)
            return GE_EXISTS;
        rc = os_remove(b);
        if (rc != GE_OK)
            return rc;
    }
    if (os_lfn_on) {
        r.w.ax = os_lfn_rename(a, b);
        if (r.w.ax != OS_LFN_NONE)
            return map_dos(r.w.ax);
    }
    segread(&sr);
    r.w.ax = 0x5600;
    r.w.cx = 0;
    r.w.dx = FP_OFF(a);
    sr.ds = FP_SEG(a);
    r.w.di = FP_OFF(b);
    sr.es = FP_SEG(b);
    intdosx(&r, &r, &sr);
    return r.w.cflag ? map_dos(r.w.ax) : GE_OK;
}

int os_copy_mode(const char *from, const char *to)
{
    unsigned attr, e;
    u16 a;

    if (os_lfn_on) {
        e = os_lfn_attr(from, 0, &a);
        a &= _A_RDONLY | _A_HIDDEN | _A_SYSTEM | _A_ARCH;
        if (e == 0)
            e = os_lfn_attr(to, 1, &a);
        if (e != OS_LFN_NONE)
            return map_dos(e);
    }
    e = _dos_getfileattr(from, &attr);
    if (e == 0)
        e = _dos_setfileattr(to, attr & (_A_RDONLY | _A_HIDDEN | _A_SYSTEM |
                                         _A_ARCH));
    return map_dos(e);
}

OsFile os_create_like(const char *path, const OsStat *like)
{
    (void)like;
    return os_open(path, OS_RDWR | OS_CREATE | OS_EXCL);
}

int os_lock_try(OsFile f, int exclusive)
{
    (void)f;
    (void)exclusive;
    return GE_UNSUPPORTED;
}

OsFile os_open_locked(const char *path, const OsStat *like, u32 *size)
{
    (void)path;
    (void)like;
    (void)size;
    return GE_UNSUPPORTED;
}

int os_unlock(OsFile f)
{
    (void)f;
    return GE_UNSUPPORTED;
}

int os_is_file(OsFile f, const char *path)
{
    (void)f;
    (void)path;
    return 1;
}

int os_close_remove(OsFile f, const char *path)
{
    os_close(f);
    return os_remove(path);
}

int os_mkdir(const char *path)
{
    OsStat st;
    unsigned e = dos_path_call(0x3900, path);

    /* DOS says "access denied" when the name is taken. */
    if (e != 0 && os_stat(path, &st) == GE_OK)
        return GE_EXISTS;
    return map_dos(e);
}

int os_rmdir(const char *path)
{
    return map_dos(dos_path_call(0x3A00, path));
}

/* ---- directories ---- */

/* With long names impl is a search of DOS, its number with LFN_OPEN above it, or
 * one of these. On a drive that has none (LFN_OLD) the search lies behind the
 * path, which is short there. */
#define LFN_NEW ((void *)1L)            /* nothing was read yet */
#define LFN_END ((void *)2L)
#define LFN_OLD ((void *)3L)
#define LFN_OPEN 0x10000L
#define OLD_AT 150
#define OLD_SEARCH(d) ((Search *)(void *)((d)->path + OLD_AT))

static int lfn_opendir(OsDir *d)
{
    char pat[GUS_PATH_MAX];
    unsigned e;

    d->impl = LFN_NEW;
    if (os_lfn_volume(d->path[0] - 'A' + 1))
        return GE_OK;
    if (strlen(d->path) + 5 > OLD_AT)
        return GE_TOOBIG;
    (void)os_path_join(pat, sizeof pat, d->path, "*.*");
    e = _dos_findfirst(pat, ATTR_ANY, &OLD_SEARCH(d)->ft);
    OLD_SEARCH(d)->first = e == 0;
    d->impl = e == 0 ? LFN_OLD : LFN_END;
    return e == 0 || e == 2 || e == 18 ? GE_OK : map_dos(e);
}

/* The next entry of an old search. */
static int search_next(Search *s, OsDirEnt *e)
{
    struct find_t *ft = &s->ft;

    for (;;) {
        /* `first`: ft holds an entry that was not returned yet. */
        if (!s->first && (ft->name[0] == '\0' || _dos_findnext(ft))) {
            ft->name[0] = '\0';
            return GE_EOF;
        }
        s->first = 0;
        if (strcmp(ft->name, ".") != 0 && strcmp(ft->name, "..") != 0)
            break;
    }
    gus_strlcpy(e->name, ft->name, OS_NAME_MAX);
    e->is_dir = (ft->attrib & _A_SUBDIR) != 0;
    e->size = e->is_dir ? 0 : ft->size;
    e->mtime = dos_time(ft->wr_date, ft->wr_time);
    e->partial = e->is_link = 0;
    return GE_OK;
}

static int lfn_readdir(OsDir *d, OsDirEnt *e)
{
    char pat[GUS_PATH_MAX];
    OsLfnFound f;
    u16 h = (u16)(u32)d->impl;
    unsigned r;

    if (d->impl == LFN_OLD)
        return search_next(OLD_SEARCH(d), e);
    do {
        if (d->impl == LFN_END || d->impl == NULL)
            return GE_EOF;
        if (d->impl == LFN_NEW) {
            r = os_path_join(pat, sizeof pat, d->path, "*") != GE_OK ? 3
                : os_lfn_first(pat, ATTR_ANY, &h, &f);
            if (r == 0)
                d->impl = (void *)(LFN_OPEN | h);
        } else {
            r = os_lfn_next(h, &f);
            if (r != 0)
                os_lfn_close(h);
        }
        if (r != 0)
            d->impl = LFN_END;
    } while (r != 0 || strcmp(f.name, ".") == 0 || strcmp(f.name, "..") == 0);
    gus_strlcpy(e->name, f.name, OS_NAME_MAX);
    e->is_dir = (f.attr & _A_SUBDIR) != 0;
    e->size = e->is_dir ? 0 : f.size;
    e->mtime = dos_time(f.date, f.time);
    e->partial = e->is_link = 0;
    return GE_OK;
}

int os_opendir(OsDir *d, const char *path)
{
    char pat[GUS_PATH_MAX];
    OsStat st;
    unsigned e;
    int i, rc;

    d->impl = NULL;
    rc = os_stat(path, &st);
    if (rc != GE_OK)
        return rc;
    if (!st.is_dir)
        return GE_NOTFOUND;
    if (os_lfn_on) {
        rc = os_path_abs(d->path, sizeof d->path, path);
        return rc == GE_OK ? lfn_opendir(d) : rc;
    }
    for (i = 0; i < MAX_DIRS && dirs[i].used; i++)
        ;
    if (i == MAX_DIRS)
        return GE_NOMEM;
    rc = os_path_abs(d->path, sizeof d->path, path);
    if (rc == GE_OK)
        rc = os_path_join(pat, sizeof pat, d->path, "*.*");
    if (rc != GE_OK)
        return rc;
    e = _dos_findfirst(pat, ATTR_ANY, &dirs[i].s.ft);
    if (e != 0 && e != 2 && e != 18)    /* these two: it is empty */
        return map_dos(e);
    dirs[i].used = 1;
    dirs[i].s.first = e == 0;
    d->impl = &dirs[i];
    return GE_OK;
}

int os_readdir(OsDir *d, OsDirEnt *e)
{
    int i;

    if (os_lfn_on)
        return lfn_readdir(d, e);
    for (i = 0; i < MAX_DIRS && d->impl != (void *)&dirs[i]; i++)
        ;
    return i == MAX_DIRS ? GE_EOF : search_next(&dirs[i].s, e);
}

int os_readdir_quick(OsDir *d, OsDirEnt *e)
{
    return os_readdir(d, e);
}

int os_dir_stat(OsDir *d, const char *name, OsStat *st)
{
    char path[GUS_PATH_MAX];
    int rc = os_path_join(path, sizeof path, d->path, name);

    return rc == GE_OK ? os_stat(path, st) : rc;
}

void os_closedir(OsDir *d)
{
    int i;

    if ((u32)d->impl & LFN_OPEN && os_lfn_on)
        os_lfn_close((u16)(u32)d->impl);
    for (i = 0; i < MAX_DIRS && !os_lfn_on; i++) {
        if (d->impl == (void *)&dirs[i]) {
            _dos_findclose(&dirs[i].s.ft);
            dirs[i].used = 0;
        }
    }
    d->impl = NULL;
}

/* ---- paths ---- */

static int is_sep(char c)
{
    return c == '/' || c == '\\';
}

char *os_path_show(char *path)
{
    char *p;

    for (p = path; *p; p++)
        if (*p == '/')
            *p = '\\';
    return path;
}

/* Current directory of a drive (1 = A) as "X:/DIR"; buf holds GUS_PATH_MAX
 * bytes. */
static int drive_cwd(char *buf, u8 drive)
{
    union REGS r;
    struct SREGS sr;
    char *p = buf + 3;
    int rc;

    if (os_lfn_on) {
        rc = os_lfn_cwd(buf, GUS_PATH_MAX, drive);
        if (rc != GE_UNSUPPORTED)
            return rc;
    }
    segread(&sr);
    r.w.ax = 0x4700;
    r.w.dx = drive;
    r.w.si = FP_OFF(p);
    sr.ds = FP_SEG(p);
    intdosx(&r, &r, &sr);
    if (r.w.cflag)
        return GE_NOTFOUND;
    buf[0] = (char)('A' + drive - 1);
    buf[1] = ':';
    buf[2] = '/';
    for (; *p; p++)
        if (*p == '\\')
            *p = '/';
    return GE_OK;
}

int os_getcwd(char *buf, u16 size)
{
    char cwd[GUS_PATH_MAX];
    unsigned drive;
    int rc;

    _dos_getdrive(&drive);
    rc = drive_cwd(cwd, (u8)drive);
    return rc == GE_OK ? copy_out(buf, size, cwd) : rc;
}

int os_chdir(const char *path)
{
    unsigned total;
    unsigned e = dos_path_call(0x3B00, path);

    if (e != 0)
        return map_dos(e);
    if (path[0] && path[1] == ':')
        _dos_setdrive((unsigned)(gus_toupper((u8)path[0]) - 'A' + 1), &total);
    return GE_OK;
}

/* The result has a drive, only '/' and no "." or ".." elements. */
int os_path_abs(char *buf, u16 size, const char *path)
{
    char out[GUS_PATH_MAX];
    const char *elem;
    unsigned drive;
    u16 n, len;
    int rc;

    if (gus_isalpha((u8)path[0]) && path[1] == ':') {
        drive = (unsigned)(gus_toupper((u8)path[0]) - 'A' + 1);
        path += 2;
    } else {
        _dos_getdrive(&drive);
    }
    if (is_sep(*path)) {
        out[0] = (char)('A' + drive - 1);
        out[1] = ':';
        out[2] = '/';
        out[3] = '\0';
    } else {
        rc = drive_cwd(out, (u8)drive);
        if (rc != GE_OK)
            return rc;
    }
    n = (u16)strlen(out);
    while (*path) {
        while (is_sep(*path))
            path++;
        elem = path;
        while (*path && !is_sep(*path))
            path++;
        len = (u16)(path - elem);
        if (len == 0 || (len == 1 && elem[0] == '.'))
            continue;
        if (len == 2 && elem[0] == '.' && elem[1] == '.') {
            while (n > 3 && out[n - 1] != '/')
                n--;
            if (n > 3)
                n--;
        } else {
            if (len + 2U > sizeof out - n)
                return GE_TOOBIG;
            if (n > 3)
                out[n++] = '/';
            memcpy(out + n, elem, len);
            n = (u16)(n + len);
        }
        out[n] = '\0';
    }
    if (os_lfn_on)
        os_lfn_whole(out, sizeof out);
    return copy_out(buf, size, out);
}

int os_dir_home(char *buf, u16 size)
{
    const char *home = getenv("GUSHOME");

    if (home != NULL && *home)
        return os_path_abs(buf, size, home);
    return copy_out(buf, size, prog_dir);
}

int os_in_home(void)
{
    char home[GUS_PATH_MAX], cwd[GUS_PATH_MAX];

    return os_getcwd(cwd, sizeof cwd) != GE_OK ||
           (os_dir_home(home, sizeof home) == GE_OK &&
            gus_stricmp(home, cwd) == 0);
}

static int home_subdir(char *buf, u16 size, const char *name)
{
    char home[GUS_PATH_MAX];
    int rc = os_dir_home(home, sizeof home);

    if (rc == GE_OK)
        rc = os_path_join(buf, size, home, name);
    if (rc == GE_OK) {
        rc = os_mkdir(buf);
        if (rc == GE_EXISTS)
            rc = GE_OK;
    }
    return rc;
}

int os_dir_config(char *buf, u16 size)
{
    return home_subdir(buf, size, "GUSCFG");
}

int os_dir_data(char *buf, u16 size)
{
    return home_subdir(buf, size, "GUSDATA");
}

int os_dir_lib(char *buf, u16 size)
{
    const char *lib = os_getenv("GUSLIB");

    return copy_out(buf, size, lib != NULL && *lib ? lib : prog_dir);
}

int os_prog_path(char *buf, u16 size, const char *name)
{
    return os_path_join(buf, size, prog_dir, name);
}

int os_tmp_name(char *buf, u16 size)
{
    static u16 seq;
    char dir[GUS_PATH_MAX], name[13];
    const char *t = getenv("TEMP");
    OsStat st;
    int rc;

    if (t == NULL || *t == '\0')
        t = getenv("TMP");
    if (t != NULL && *t)
        rc = os_path_abs(dir, sizeof dir, t);
    else
        rc = os_dir_home(dir, sizeof dir);
    if (rc != GE_OK)
        return rc;
    if (seq == 0)
        seq = (u16)BIOS_U16(0x6C);
    do {
        gus_fmt(name, sizeof name, "GUS%05u.TMP", (unsigned)seq++);
        rc = os_path_join(buf, size, dir, name);
    } while (rc == GE_OK && os_stat(buf, &st) == GE_OK);
    return rc;
}

int os_path_sidecar(char *buf, u16 size, const char *doc, int kind)
{
    const char *ext = os_path_ext(doc);
    u16 n = (u16)(ext - doc);
    u16 k = (u16)GUS_MIN(strlen(ext), 2);
    u16 dot = (u16)(n == 0 || doc[n - 1] != '.');   /* has none yet */

    if (kind != 'j' && kind != 'l' && kind != 'k')
        return GE_RANGE;
    if (n + dot + k + 2U > size)
        return GE_TOOBIG;
    memcpy(buf, doc, n);
    if (dot)
        buf[n++] = '.';
    memcpy(buf + n, ext, k);
    n = (u16)(n + k);
    buf[n++] = (char)(kind - 'a' + 'A');
    buf[n] = '\0';
    return GE_OK;
}

int os_names_83(void)
{
    return 1;
}

int os_names_long(const char *dir)
{
    char abs[GUS_PATH_MAX];

    return os_lfn_on && os_path_abs(abs, sizeof abs, dir) == GE_OK &&
        os_lfn_volume(abs[0] - 'A' + 1);
}

/* ---- time ---- */

/* Timer ticks since the first call, carried over midnight, when the BIOS
 * starts again at 0. */
static u32 tick_count(void)
{
    static u32 last, sum;
    static u8 started;
    u32 now;

    _disable();
    now = ((u32)BIOS_U16(0x6E) << 16) | BIOS_U16(0x6C);
    _enable();
    if (!started) {
        started = 1;
        last = now;
    }
    if (now < last)
        sum += TICKS_PER_DAY;
    sum += now - last;
    last = now;
    return sum;
}

u32 os_ticks(void)
{
    u32 t = tick_count();

    /* One tick is 54.9254 ms; 54 + 237/256 is right to 7 in a million. */
    return t * 54 + (t >> 8) * 237 + (((t & 255) * 237) >> 8);
}

u32 os_time(void)
{
    struct dosdate_t d, d2;
    struct dostime_t t;
    GusDate g;

    _dos_getdate(&d2);
    do {
        d = d2;
        _dos_gettime(&t);
        _dos_getdate(&d2);
    } while (d.day != d2.day);          /* midnight passed in between */
    g.year = (i16)d.year;
    g.month = d.month;
    g.day = d.day;
    g.hour = t.hour;
    g.min = t.minute;
    g.sec = t.second;
    return gus_date_to_time(&g);
}

i32 os_tz_offset(u32 t)
{
    (void)t;
    return 0;
}

/* Lets TSRs (INT 28h) and a multitasker (INT 2Fh AX=1680h) run. */
static void idle(void)
{
    union REGS r;

    int86(0x28, &r, &r);
    r.w.ax = 0x1680;
    int86(0x2F, &r, &r);
}

void os_sleep(u16 ms)
{
    u32 t0 = os_ticks();

    while (os_ticks() - t0 < ms)
        idle();
}

/* ---- identity and processes ---- */

static char given[32];

void os_user_given(const char *name)
{
    strncpy(given, name, sizeof given - 1);
}

int os_user_name(char *buf, u16 size)
{
    const char *s = getenv("GUSUSER");

    if (s == NULL || !*s)
        s = given[0] ? given : "user";
    return copy_out(buf, size, s);
}

int os_author_name(char *buf, u16 size)
{
    return os_user_name(buf, size);
}

int os_host_name(char *buf, u16 size)
{
    const char *s = getenv("GUSHOST");

    return copy_out(buf, size, s != NULL && *s ? s : "dos");
}

u32 os_pid(void)
{
    return 1;
}

int os_pid_alive(u32 pid)
{
    (void)pid;
    return 0;
}

int os_run(const char *cmdline, const char *in_path, const char *out_path)
{
    (void)cmdline;
    (void)in_path;
    (void)out_path;
    return GE_UNSUPPORTED;
}

OsFile os_spool_open(const char *name)
{
    union REGS r;
    OsFile f;

    f = os_prn_open(name);
    if (f != GE_NOTFOUND)
        return f;
    /* A name that is no device becomes a file: printing to disk. */
    f = os_open(name != NULL ? name : "PRN", OS_WR | OS_CREATE);
    if (f < 0)
        return f;
    /* Raw mode: the driver must pass tabs and Ctrl-Z through. */
    r.w.ax = 0x4400;
    r.w.bx = (u16)f;
    intdos(&r, &r);
    if (!r.w.cflag && (r.w.dx & 0x80)) {
        r.w.ax = 0x4401;
        r.w.bx = (u16)f;
        r.w.dx = (u16)((r.w.dx & 0xFF) | 0x20);
        intdos(&r, &r);
    }
    return f;
}

int os_spool_close(OsFile f)
{
    return f == OS_PRN ? os_prn_close() : os_close(f);
}

/* ---- memory ---- */

/* Memory blocks of DOS itself: the heap of the C library adds nothing to
 * them but its code. */
void *os_seg_alloc(u16 size)
{
    unsigned seg;

    if (size == 0 || size > GUS_BLOCK_MAX ||
        _dos_allocmem((size + 15U) >> 4, &seg) != 0)
        return NULL;
    return MK_FP(seg, 0);
}

void os_seg_free(void *seg)
{
    if (seg != NULL)
        _dos_freemem(FP_SEG(seg));
}

void os_seg_touch(void *p, u16 n)
{
    (void)p;
    (void)n;
}

int os_prog_touch(void)
{
    return 0;
}

u32 os_mem_budget(void)
{
    unsigned paras;
    u32 bytes;

    _dos_allocmem(0xFFFF, &paras);      /* fails and reports the most */
    bytes = (u32)paras << 4;
    return bytes > MEM_RESERVE ? bytes - MEM_RESERVE : 0;
}

/* ---- serial terminal: not on this platform ---- */

int os_tty_open(void)
{
    return GE_UNSUPPORTED;
}

void os_tty_close(void)
{
}

void os_tty_size(int *cols, int *rows)
{
    *cols = 80;
    *rows = 25;
}

u32 os_tty_baud(void)
{
    return 0;
}

int os_tty_utf8(void)
{
    return 0;
}

const char *os_tty_type(void)
{
    return "";
}

i16 os_tty_read(u8 *buf, u16 n, u16 timeout_ms)
{
    (void)buf;
    (void)n;
    (void)timeout_ms;
    return GE_UNSUPPORTED;
}

int os_tty_write(const u8 *buf, u16 n)
{
    (void)buf;
    (void)n;
    return GE_UNSUPPORTED;
}

int os_tty_resized(void)
{
    return 0;
}

/* ---- PC console ---- */

/* Copies n cells to CGA memory, each in a horizontal retrace, when the
 * adapter leaves the memory alone. Interrupts are off for one cell. The
 * segment of src is in dx: with ax the compiler swaps the halves. */
extern void snow_copy(u16 __far *dst, const u8 __far *src, u16 n);
#pragma aux snow_copy = \
    "push ds" \
    "mov ds, dx" \
    "mov dx, 3DAh" \
    "cld" \
    "next: lodsw" \
    "mov bx, ax" \
    "cli" \
    "busy: in al, dx" \
    "test al, 1" \
    "jnz busy" \
    "wait1: in al, dx" \
    "test al, 1" \
    "jz wait1" \
    "mov ax, bx" \
    "stosw" \
    "sti" \
    "loop next" \
    "pop ds" \
    parm [es di] [dx si] [cx] \
    modify exact [ax bx cx dx si di];

/* INT 16h function 01h or 11h: the next key without taking it, or 0xFFFF. */
extern u16 key_peek(u8 fn);
#pragma aux key_peek = \
    "int 16h" \
    "jnz got" \
    "mov ax, 0FFFFh" \
    "got:" \
    parm [ah] value [ax] modify [ax];

static u16 bios_video(u16 ax, u16 bx, u16 cx, u16 dx)
{
    union REGS r;

    r.w.ax = ax;
    r.w.bx = bx;
    r.w.cx = cx;
    r.w.dx = dx;
    int86(0x10, &r, &r);
    return r.w.ax;
}

int os_vid_open(OsVideo *v)
{
    union REGS r;
    u32 __far *vec33 = (u32 __far *)MK_FP(0, 0x33 * 4);
    u8 mode;
    int ega;

    if (vid_is_open)
        return GE_BUSY;
    memset(&vid, 0, sizeof vid);
    mode = (u8)(bios_video(0x0F00, 0, 0, 0) & 0x7F);
    vid_old_mode = mode;
    vid_old_shape = BIOS_U16(0x60);
    if (mode != 2 && mode != 3 && mode != 7) {
        /* 40 columns or graphics */
        bios_video(0x0003, 0, 0, 0);
        mode = 3;
    }
    bios_video(0x0500, 0, 0, 0);        /* page 0 */

    /* EGA and VGA BIOSes answer 12h/10h; MCGA and VGA answer 1Ah. */
    r.w.ax = 0x1200;
    r.w.bx = 0xFF10;
    r.w.cx = 0;
    int86(0x10, &r, &r);
    ega = r.h.bl != 0x10 && r.h.bh <= 1;
    vid.mono = mode == 7;
    vid.cols = (u8)BIOS_U16(0x4A);
    vid.rows = ega && BIOS_U8(0x84) >= 24 ? (u8)(BIOS_U8(0x84) + 1) : 25;
    vid.snow = !ega && !vid.mono &&
        (bios_video(0x1A00, 0, 0, 0) & 0xFF) != 0x1A;
    vid_mem = (u16 __far *)MK_FP(vid.mono ? 0xB000 : 0xB800, 0);

    /* Without a driver the vector is empty or points at an IRET. */
    if (*vec33 != 0 && *(u8 __far *)*(void __far * __far *)vec33 != 0xCF) {
        r.w.ax = 0;
        int86(0x33, &r, &r);
        vid.has_mouse = r.w.ax == 0xFFFF;
    }

    /* Ctrl-C is a key like any other: no break checks in disk calls. */
    r.w.ax = 0x3300;
    intdos(&r, &r);
    vid_old_break = r.h.dl;
    r.w.ax = 0x3301;
    r.h.dl = 0;
    intdos(&r, &r);

    vid_is_open = 1;
    *v = vid;
    return GE_OK;
}

void os_vid_close(void)
{
    union REGS r;

    if (!vid_is_open)
        return;
    vid_is_open = 0;
    if ((bios_video(0x0F00, 0, 0, 0) & 0x7F) != vid_old_mode)
        bios_video(vid_old_mode, 0, 0, 0);
    bios_video(0x0100, 0, vid_old_shape, 0);
    bios_video(0x0200, 0, 0, (u16)((vid.rows - 1) << 8));
    r.w.ax = 0x3301;
    r.h.dl = vid_old_break;
    intdos(&r, &r);
}

void os_vid_put(int x, int y, const u8 *src, u16 ncells)
{
    u16 __far *dst;

    if (!vid_is_open || x < 0 || y < 0 || x >= vid.cols || y >= vid.rows)
        return;
    ncells = (u16)GUS_MIN(ncells, (u16)(vid.cols - x));
    if (ncells == 0)
        return;
    dst = vid_mem + (y * vid.cols + x);
    if (vid.snow)
        snow_copy(dst, src, ncells);
    else
        memcpy(dst, src, ncells * 2);
}

void os_vid_cursor(int x, int y, int visible)
{
    u16 shape;

    if (!vid_is_open)
        return;
    if (visible == 0)
        shape = 0x2000;
    else if (visible == 1)
        shape = vid.mono ? 0x0B0C : 0x0607;
    else
        shape = vid.mono ? 0x000C : 0x0007;
    bios_video(0x0100, 0, shape, 0);
    if (visible)
        bios_video(0x0200, 0, 0, (u16)(((u16)y << 8) | (u8)x));
}

u16 os_kbd_read(u16 timeout_ms)
{
    /* The extended calls also report F11, F12 and the grey keys. */
    u8 ext = (BIOS_U8(0x96) & 0x10) ? 0x10 : 0;
    u32 t0 = 0;
    union REGS r;

    if (timeout_ms != 0)
        t0 = os_ticks();
    for (;;) {
        if (key_peek((u8)(ext + 1)) != 0xFFFF) {
            r.w.ax = (u16)(ext << 8);
            int86(0x16, &r, &r);
            if (r.w.ax != 0)
                return r.w.ax;
            continue;           /* Ctrl-Break leaves an empty key behind */
        }
        if (timeout_ms == 0)
            return 0;
        if (timeout_ms != 0xFFFF && os_ticks() - t0 >= timeout_ms)
            return 0;
        idle();
    }
}

u8 os_kbd_shift(void)
{
    return BIOS_U8(0x17);
}

int os_mouse_get(int *x, int *y, int *buttons)
{
    union REGS r;

    *x = *y = *buttons = 0;
    if (!vid_is_open || !vid.has_mouse)
        return 0;
    r.w.ax = 3;
    int86(0x33, &r, &r);
    *x = r.w.cx >> 3;
    *y = r.w.dx >> 3;
    *buttons = r.w.bx & 3;
    return 1;
}
