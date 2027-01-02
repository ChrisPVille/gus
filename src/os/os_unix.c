/* os_unix.c -- gusos for NetBSD (CMMC-68) and Linux (build host).
 * POSIX, but for reading directories. See gusos.h for the contract. */
#ifdef __linux__
#define _GNU_SOURCE             /* getdents64 */
#endif
#include "gusos.h"
#include "guscore.h"

#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef __NetBSD__
#include <sys/sched.h>
#include <sys/sysctl.h>
#endif
#ifdef __linux__
#include <sys/sysmacros.h>
#endif
#include <sys/wait.h>
#include <dirent.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define MAX_FDS 64
#define MEM_BUDGET_KB 2560UL        /* session heap budget, 2.5 MB */
#define MEM_BUDGET_MAX_KB 0x3FFFFFUL

/* What each low descriptor was opened as, for os_shutdown(). Higher
 * descriptors work, but only the end of the process closes them. */
enum { FD_NONE, FD_FILE };
static u8 fd_use[MAX_FDS];

/* One printer stream at a time is normal; a few are allowed. */
#define MAX_SPOOL 4
static struct { int fd; pid_t pid; } spool[MAX_SPOOL];

extern const char __ehdr_start[];

static int tty_in = -1, tty_out = -1, tty_own = -1;
static struct termios tty_saved;
static volatile sig_atomic_t tty_winch;
static struct sigaction old_winch, old_hup;

/* ---- helpers ---- */

static int map_errno(int e)
{
    switch (e) {
    case ENOENT:
    case ENOTDIR:
        return GE_NOTFOUND;
    case EEXIST:
    case ENOTEMPTY:
        return GE_EXISTS;
    case EACCES:
    case EPERM:
    case EROFS:
    case EISDIR:
        return GE_PERM;
    case ENOMEM:
    case EAGAIN:
        return GE_NOMEM;
    case ENAMETOOLONG:
    case EFBIG:
    case EOVERFLOW:
        return GE_TOOBIG;
    case EINVAL:
        return GE_RANGE;
    case ENOSPC:
#ifdef EDQUOT
    case EDQUOT:
#endif
        return GE_FULL;
    default:
        return GE_IO;
    }
}

static int copy_out(char *buf, u16 size, const char *s)
{
    return gus_strlcpy(buf, s, size) < size ? GE_OK : GE_TOOBIG;
}

static int env_int(const char *name)
{
    const char *s = getenv(name);
    i32 v;

    return s != NULL && gus_atoi(s, &v) > 0 && v > 0 && v < 1000 ? (int)v : 0;
}

/* ---- start-up ---- */

static char share[GUS_PATH_MAX];    /* the files installed with the program */

/* 1 if dir/../share/gus has the help: a program installed below any prefix finds
 * its files there (AD-1). dir is the n bytes at p. */
static int share_beside(const char *p, size_t n)
{
    static const char tail[] = "/../share/gus", help[] = "/gus.hlp";

    if (n + sizeof tail + sizeof help > sizeof share)
        return 0;
    memcpy(share, p, n);
    memcpy(share + n, tail, sizeof tail);
    n += sizeof tail - 1;
    memcpy(share + n, help, sizeof help);
    if (access(share, R_OK) != 0)
        n = 0;
    share[n] = 0;
    return n > 0;
}

/* argv0 has a '/', or the shell has found it in $PATH. */
static void find_share(const char *argv0)
{
    const char *p, *e;
    char prog[GUS_PATH_MAX];

    share[0] = 0;
    if (argv0 == NULL)
        return;
    e = strrchr(argv0, '/');
    if (e != NULL) {
        share_beside(argv0, (size_t)(e - argv0));
        return;
    }
    for (p = getenv("PATH"); p != NULL && *p; p = *e ? e + 1 : e) {
        e = p + strcspn(p, ":");
        if (e == p || (size_t)(e - p) + strlen(argv0) + 2 > sizeof prog)
            continue;
        memcpy(prog, p, (size_t)(e - p));
        prog[e - p] = '/';
        strcpy(prog + (e - p) + 1, argv0);
        if (access(prog, X_OK) == 0) {
            share_beside(p, (size_t)(e - p));
            return;
        }
    }
}

int os_init(int argc, char **argv)
{
    int i;

    find_share(argc > 0 ? argv[0] : NULL);
    for (i = 0; i < MAX_SPOOL; i++)
        spool[i].fd = -1;
    /* A dead spooler must show as a write error, not end the session. */
    signal(SIGPIPE, SIG_IGN);
    return GE_OK;
}

void os_shutdown(void)
{
    int i;

    os_ser_close();
    os_tty_close();
    for (i = 0; i < MAX_FDS; i++) {
        if (fd_use[i] == FD_FILE)
            close(i);
        fd_use[i] = FD_NONE;
    }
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

u16 os_codepage(void)
{
    return 0;
}

/* ---- files ---- */

OsFile os_open(const char *path, int mode)
{
    struct stat sb;
    int flags, fd;

    if ((mode & OS_RDWR) == OS_RDWR)
        flags = O_RDWR;
    else if (mode & OS_WR)
        flags = O_WRONLY;
    else if (mode & OS_RD)
        flags = O_RDONLY;
    else
        return GE_RANGE;
    if (mode & OS_CREATE)
        flags |= O_CREAT;
    if (mode & OS_TRUNC)
        flags |= O_TRUNC;
    if (mode & OS_APPEND)
        flags |= O_APPEND;
    if ((mode & OS_EXCL) && (mode & OS_CREATE))
        flags |= O_EXCL;
    do
        fd = open(path, flags | O_CLOEXEC | O_NOCTTY, 0664);
    while (fd < 0 && errno == EINTR);
    if (fd < 0)
        return map_errno(errno);
    /* The system refuses only to write to a directory. */
    if (flags == O_RDONLY && !(mode & OS_PLAIN) && fstat(fd, &sb) == 0 && S_ISDIR(sb.st_mode)) {
        close(fd);
        return GE_PERM;
    }
    if (fd < MAX_FDS)
        fd_use[fd] = FD_FILE;
    return fd;
}

i16 os_read(OsFile f, void *buf, u16 n)
{
    ssize_t r;

    if (n > 32767)
        return GE_RANGE;
    do
        r = read(f, buf, n);
    while (r < 0 && errno == EINTR);
    return r < 0 ? (i16)map_errno(errno) : (i16)r;
}

i16 os_write(OsFile f, const void *buf, u16 n)
{
    const u8 *p = (const u8 *)buf;
    u16 left = n;
    ssize_t r;

    if (n > 32767)
        return GE_RANGE;
    while (left > 0) {
        r = write(f, p, left);
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0)
            return errno == ENOSPC
#ifdef EDQUOT
                   || errno == EDQUOT
#endif
                       ? GE_FULL : GE_IO;
        if (r == 0)
            return GE_IO;
        p += r;
        left = (u16)(left - r);
    }
    return (i16)n;
}

i32 os_seek(OsFile f, i32 off, int whence)
{
    off_t r;

    r = lseek(f, off, whence == OS_SEEK_SET ? SEEK_SET
                      : whence == OS_SEEK_CUR ? SEEK_CUR : SEEK_END);
    if (r < 0)
        return map_errno(errno);
    return r > 0x7FFFFFFF ? GE_RANGE : (i32)r;
}

int os_sync(OsFile f)
{
    /* EINVAL: a pipe or a device, which has nothing to sync. */
    return fsync(f) == 0 || errno == EINVAL ? GE_OK : map_errno(errno);
}

int os_close_sync(OsFile f)
{
    const int rc = os_sync(f), rc2 = os_close(f);

    return rc != GE_OK ? rc : rc2;
}

int os_truncate(OsFile f, u32 size)
{
    int rc;

    do
        rc = ftruncate(f, (off_t)size);
    while (rc != 0 && errno == EINTR);
    return rc == 0 ? GE_OK : map_errno(errno);
}

int os_close(OsFile f)
{
    if (f >= 0 && f < MAX_FDS)
        fd_use[f] = FD_NONE;
    /* After EINTR the descriptor is gone on Linux and NetBSD alike. */
    return close(f) == 0 || errno == EINTR ? GE_OK : map_errno(errno);
}

/* Whether the permission bits let this process write a file. access() would
 * ask the system, which costs the 68010 as much as three calls of stat(). */
static int may_write(const struct stat *sb)
{
    static gid_t group[64];
    static int groups = -1;
    static uid_t uid;
    static gid_t gid;
    int i;

    if (groups < 0) {
        uid = getuid();
        gid = getgid();
        groups = getgroups((int)(sizeof group / sizeof group[0]), group);
        if (groups < 0)
            groups = 0;
    }
    if (uid == 0)
        return 1;
    if (sb->st_uid == uid)
        return (sb->st_mode & S_IWUSR) != 0;
    for (i = 0; i < groups && group[i] != sb->st_gid; i++)
        ;
    if (i < groups || sb->st_gid == gid)
        return (sb->st_mode & S_IWGRP) != 0;
    return (sb->st_mode & S_IWOTH) != 0;
}

static int fill_stat(const struct stat *b, OsStat *st)
{
    st->size = b->st_size > (off_t)0xFFFFFFFFL ? 0xFFFFFFFFUL
                                               : (u32)b->st_size;
    st->mtime = (u32)b->st_mtime;
    st->is_dir = S_ISDIR(b->st_mode) != 0;
    st->read_only = !may_write(b);
    st->perm = (u32)b->st_mode & 0777;
    st->group = (u32)b->st_gid;
    return GE_OK;
}

int os_stat(const char *path, OsStat *st)
{
    struct stat sb;

    return stat(path, &sb) == 0 ? fill_stat(&sb, st) : map_errno(errno);
}

int os_remove(const char *path)
{
    return unlink(path) == 0 ? GE_OK : map_errno(errno);
}

int os_rename(const char *from, const char *to)
{
    return rename(from, to) == 0 ? GE_OK : map_errno(errno);
}

int os_copy_mode(const char *from, const char *to)
{
    struct stat sb;

    if (stat(from, &sb) != 0 || chmod(to, sb.st_mode & 0777) != 0)
        return map_errno(errno);
    return GE_OK;
}

/* The permissions of a file like that until its group is known to be the
 * same: the group gets what everybody gets. */
static mode_t safe_mode(const OsStat *like)
{
    mode_t m = (mode_t)(like->perm & 0666);

    return (m & ~(mode_t)070) | (m & (m << 3) & 070);
}

/* Gives a file whose state is sb the permissions and the group of like, as far
 * as the user may. */
static void set_like(int fd, const struct stat *sb, const OsStat *like)
{
    mode_t want = (mode_t)(like->perm & 0666);

    if (sb->st_gid != (gid_t)like->group &&
        fchown(fd, (uid_t)-1, (gid_t)like->group) != 0)
        want = safe_mode(like);
    /* The umask may have taken away what the other file has. A file system
     * without permissions refuses, which does no harm. */
    if ((sb->st_mode & 0777) != want)
        (void)fchmod(fd, want);
}

/* open() for reading and writing, creating the file as private as like. */
static int open_like(const char *path, int flags, const OsStat *like)
{
    int fd;

    do
        fd = open(path, O_RDWR | O_CLOEXEC | O_NOCTTY | flags,
                  like != NULL ? safe_mode(like) : 0664);
    while (fd < 0 && errno == EINTR);
    if (fd >= 0 && fd < MAX_FDS)
        fd_use[fd] = FD_FILE;
    return fd >= 0 ? fd : map_errno(errno);
}

OsFile os_create_like(const char *path, const OsStat *like)
{
    struct stat sb;
    int fd = open_like(path, O_CREAT | O_EXCL, like);

    if (fd >= 0 && like != NULL && fstat(fd, &sb) == 0)
        set_like(fd, &sb, like);
    return fd;
}

int os_lock_try(OsFile f, int exclusive)
{
    int rc;

    do
        rc = flock(f, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB);
    while (rc != 0 && errno == EINTR);
    if (rc == 0)
        return GE_OK;
    if (errno == EWOULDBLOCK)
        return GE_LOCKED;
    return errno == EBADF ? GE_IO : GE_UNSUPPORTED;
}

OsFile os_open_locked(const char *path, const OsStat *like, u32 *size)
{
    struct stat sb;
    int rc, fd, tries = 10;

    do {
        fd = open_like(path, O_CREAT, like);
        if (fd == GE_PERM) {
            /* Linux can refuse O_CREAT for the existing file of someone
             * else. */
            fd = open_like(path, 0, like);
            if (fd == GE_NOTFOUND)
                return GE_PERM;
        }
        if (fd < 0)
            return fd;
        rc = os_lock_try(fd, 1);
        if (rc != GE_LOCKED && fstat(fd, &sb) != 0)
            rc = GE_IO;
        if (rc == GE_OK && sb.st_nlink > 0) {
            if (like != NULL)
                set_like(fd, &sb, like);
            *size = (u32)sb.st_size;
            return fd;
        }
        /* No locks here: an empty file is most likely ours, and no loss. */
        if (rc == GE_UNSUPPORTED && sb.st_size == 0)
            os_remove(path);
        os_close(fd);
        /* Its last holder removed it since we opened it: again. */
    } while (rc == GE_OK && --tries > 0);
    return rc == GE_OK ? GE_LOCKED : rc;
}

int os_unlock(OsFile f)
{
    return flock(f, LOCK_UN) == 0 ? GE_OK : map_errno(errno);
}

int os_is_file(OsFile f, const char *path)
{
    struct stat a, b;

    return fstat(f, &a) == 0 && stat(path, &b) == 0 && a.st_ino == b.st_ino &&
           a.st_dev == b.st_dev;
}

int os_close_remove(OsFile f, const char *path)
{
    int rc = os_is_file(f, path) ? os_remove(path) : GE_NOTFOUND;

    os_close(f);
    return rc;
}

int os_mkdir(const char *path)
{
    return mkdir(path, 0777) == 0 ? GE_OK : map_errno(errno);
}

int os_rmdir(const char *path)
{
    return rmdir(path) == 0 ? GE_OK : map_errno(errno);
}

/* ---- directories ---- */

/* opendir of the NetBSD library makes four system calls that a program for
 * plain directories does not need, so the entries come from the system
 * directly. */
#ifdef __linux__
typedef struct dirent64 DirEnt;
#define GET_ENTRIES(f, p, n) getdents64(f, p, n)
#else
typedef struct dirent DirEnt;
#define GET_ENTRIES(f, p, n) getdents(f, p, n)
#endif

typedef struct Dir {
    int f;
    int at, len;                /* in buf */
    union {
        DirEnt e;               /* for the alignment */
        char b[4096];           /* no less than a block of a directory */
    } buf;
} Dir;

int os_opendir(OsDir *d, const char *path)
{
    Dir *r;
    int e;

    d->impl = NULL;
    if (gus_strlcpy(d->path, path, sizeof d->path) >= sizeof d->path)
        return GE_TOOBIG;
    r = (Dir *)malloc(sizeof *r);
    if (r == NULL)
        return GE_NOMEM;
    r->f = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (r->f < 0) {
        e = errno;
        free(r);
        return map_errno(e);
    }
    r->at = r->len = 0;
    d->impl = r;
    return GE_OK;
}

/* The next entry in use, NULL after the last or if the rest is unreadable. */
static const DirEnt *next_dirent(Dir *r)
{
    const DirEnt *e;

    do {
        if (r->at >= r->len) {
            r->at = 0;
            r->len = (int)GET_ENTRIES(r->f, r->buf.b, sizeof r->buf.b);
            if (r->len <= 0) {
                r->len = 0;
                return NULL;
            }
        }
        e = (const DirEnt *)(const void *)(r->buf.b + r->at);
        r->at += e->d_reclen;
    } while (e->d_ino == 0);
    return e;
}

static int next_entry(OsDir *d, OsDirEnt *e, int quick)
{
    const DirEnt *de;
    OsStat st;

    if (d->impl == NULL)
        return GE_EOF;
    while ((de = next_dirent((Dir *)d->impl)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        if (gus_strlcpy(e->name, de->d_name, OS_NAME_MAX) >= OS_NAME_MAX)
            continue;
        e->size = e->mtime = 0;
        e->is_dir = de->d_type == DT_DIR;
        e->is_link = de->d_type == DT_LNK;
        e->partial = 1;
        if (quick && (de->d_type == DT_DIR || de->d_type == DT_REG))
            return GE_OK;
        /* An entry that cannot be examined (removed meanwhile, dangling
         * link) could not be opened either: leave it out. */
        if (os_dir_stat(d, e->name, &st) != GE_OK)
            continue;
        e->size = st.size;
        e->mtime = st.mtime;
        e->is_dir = st.is_dir;
        e->partial = 0;
        return GE_OK;
    }
    return GE_EOF;
}

int os_readdir(OsDir *d, OsDirEnt *e)
{
    return next_entry(d, e, 0);
}

int os_readdir_quick(OsDir *d, OsDirEnt *e)
{
    return next_entry(d, e, 1);
}

int os_dir_stat(OsDir *d, const char *name, OsStat *st)
{
    struct stat sb;

    if (d->impl == NULL)
        return GE_NOTFOUND;
    return fstatat(((Dir *)d->impl)->f, name, &sb, 0) == 0
               ? fill_stat(&sb, st) : map_errno(errno);
}

void os_closedir(OsDir *d)
{
    if (d->impl != NULL) {
        close(((Dir *)d->impl)->f);
        free(d->impl);
    }
    d->impl = NULL;
}

/* ---- paths ---- */

int os_getcwd(char *buf, u16 size)
{
    if (getcwd(buf, size) != NULL)
        return GE_OK;
    return errno == ERANGE ? GE_TOOBIG : map_errno(errno);
}

int os_chdir(const char *path)
{
    return chdir(path) == 0 ? GE_OK : map_errno(errno);
}

int os_path_abs(char *buf, u16 size, const char *path)
{
    int rc;

    if (*path == '/')
        return copy_out(buf, size, path);
    rc = os_getcwd(buf, size);
    /* Leading "./" goes; ".." stays, as it may cross a symbolic link. */
    while (path[0] == '.' && (path[1] == '/' || path[1] == '\0')) {
        path++;
        while (*path == '/')
            path++;
    }
    if (rc != GE_OK || *path == '\0')
        return rc;
    if (buf[strlen(buf) - 1] != '/' && gus_strlcat(buf, "/", size) >= size)
        return GE_TOOBIG;
    return gus_strlcat(buf, path, size) < size ? GE_OK : GE_TOOBIG;
}

int os_dir_home(char *buf, u16 size)
{
    const char *home = getenv("HOME");

    return copy_out(buf, size, home != NULL && *home ? home : "/");
}

int os_in_home(void)
{
    char home[GUS_PATH_MAX];
    struct stat a, b;

    if (getcwd(home, sizeof home) == NULL || stat(".", &a) != 0 ||
        access(".", R_OK | X_OK) != 0)
        return 1;                       /* removed, or not for this user */
    /* Not by name: a link may lead to it. */
    return os_dir_home(home, sizeof home) == GE_OK && stat(home, &b) == 0 &&
           a.st_ino == b.st_ino && a.st_dev == b.st_dev;
}

/* made: the directory known to exist, which spares the system call. */
static int home_subdir(char *buf, u16 size, const char *name, char *made)
{
    char home[GUS_PATH_MAX];
    int rc = os_dir_home(home, sizeof home);

    if (rc == GE_OK)
        rc = os_path_join(buf, size, home, name);
    if (rc == GE_OK && strcmp(buf, made) != 0) {
        rc = os_mkdir(buf);
        if (rc == GE_EXISTS)
            rc = GE_OK;
        if (rc == GE_OK && gus_strlcpy(made, buf, GUS_PATH_MAX) >=
            GUS_PATH_MAX)
            *made = '\0';
    }
    return rc;
}

int os_dir_config(char *buf, u16 size)
{
    static char made[GUS_PATH_MAX];

    return home_subdir(buf, size, ".gus", made);
}

int os_dir_data(char *buf, u16 size)
{
    static char made[GUS_PATH_MAX];

    return home_subdir(buf, size, "gus", made);
}

int os_dir_lib(char *buf, u16 size)
{
    const char *lib = getenv("GUSLIB");

    return copy_out(buf, size, lib != NULL && *lib ? lib
                    : share[0] ? share : "/usr/share/gus");
}

int os_prog_path(char *buf, u16 size, const char *name)
{
    (void)buf;
    (void)size;
    (void)name;
    return GE_UNSUPPORTED;
}

int os_tmp_name(char *buf, u16 size)
{
    static u16 seq;
    char name[32];
    struct stat sb;
    const char *dir = getenv("TMPDIR");
    int rc;

    if (dir == NULL || *dir == '\0')
        dir = "/tmp";
    do {
        gus_fmt(name, sizeof name, "gus%lu.%u", (unsigned long)getpid(),
                (unsigned)seq++);
        rc = os_path_join(buf, size, dir, name);
    } while (rc == GE_OK && lstat(buf, &sb) == 0);
    return rc;
}

int os_path_sidecar(char *buf, u16 size, const char *doc, int kind)
{
    const char *base = os_path_base(doc);
    u16 dirlen = (u16)(base - doc);
    u16 n;

    if (kind != 'j' && kind != 'l' && kind != 'k')
        return GE_RANGE;
    if (dirlen >= size)
        return GE_TOOBIG;
    memcpy(buf, doc, dirlen);
    n = gus_fmt(buf + dirlen, (u16)(size - dirlen), ".%s.%s", base,
                kind == 'j' ? "gj" : kind == 'k' ? "gk" : "lk");
    return n < size - dirlen ? GE_OK : GE_TOOBIG;
}

int os_names_83(void)
{
    return 0;
}

/* ---- time ---- */

u32 os_ticks(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u32)ts.tv_sec * 1000U + (u32)(ts.tv_nsec / 1000000L);
}

u32 os_time(void)
{
    return (u32)time(NULL);
}

i32 os_tz_offset(u32 t)
{
    /* The home window asks each second, and localtime() takes 65 K cycles on
     * the CMMC-68. Clocks are changed at a quarter of an hour. */
    static u32 quarter = 0xFFFFFFFFUL;
    static i32 offset;
    time_t tt = (time_t)t;
    struct tm *tm;

    if (t / 900 != quarter) {
        tm = localtime(&tt);
        offset = tm != NULL ? (i32)tm->tm_gmtoff : 0;
        quarter = t / 900;
    }
    return offset;
}

/* Milliseconds of the processor that this process has used. */
static u32 own_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0)
        return 0;
    return (u32)ts.tv_sec * 1000U + (u32)(ts.tv_nsec / 1000000L);
}

int os_crowded(void)
{
#ifdef KERN_CP_TIME
    static const int name[2] = { CTL_KERN, KERN_CP_TIME };
    static u32 idle, all, own, tick;
    uint64_t t[CPUSTATES];
    size_t n = sizeof t;
    const u32 mine = own_ms();
    u32 sum = 0, others;
    int i, first = all == 0;

    if (tick == 0)
        tick = 1000U / (u32)sysconf(_SC_CLK_TCK);
    if (sysctl(name, 2, t, &n, NULL, 0) != 0)
        return 0;
    for (i = 0; i < CPUSTATES; i++)
        sum += (u32)t[i];
    others = (sum - all) - ((u32)t[CP_IDLE] - idle);
    i = (i32)others - (i32)((mine - own) / tick) > (i32)((sum - all) / 5);
    idle = (u32)t[CP_IDLE];
    all = sum;
    own = mine;
    return !first && i;
#else
    (void)own_ms;
    return 0;
#endif
}

void os_sleep(u16 ms)
{
    struct timespec ts;

    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

/* ---- identity and processes ---- */

int os_user_name(char *buf, u16 size)
{
    /* Not getpwuid(): in a static program it drags in the whole name
     * service switch. */
    const char *s = getlogin();
    char num[16];

    if (s == NULL || *s == '\0')
        s = getenv("LOGNAME");
    if (s == NULL || *s == '\0')
        s = getenv("USER");
    if (s == NULL || *s == '\0') {
        gus_fmt(num, sizeof num, "uid%lu", (unsigned long)getuid());
        s = num;
    }
    return copy_out(buf, size, s);
}

static char given[32];

void os_user_given(const char *name)
{
    strncpy(given, name, sizeof given - 1);
}

int os_author_name(char *buf, u16 size)
{
    return given[0] ? copy_out(buf, size, given) : os_user_name(buf, size);
}

int os_host_name(char *buf, u16 size)
{
    char name[256];

    if (gethostname(name, sizeof name) != 0)
        return map_errno(errno);
    name[sizeof name - 1] = '\0';
    /* A system may have none until somebody gives it one. */
    return copy_out(buf, size, name[0] ? name : "localhost");
}

u32 os_pid(void)
{
    return (u32)getpid();
}

int os_pid_alive(u32 pid)
{
    if (pid == 0 || pid > 0x7FFFFFFFU)
        return 0;
    if (kill((pid_t)pid, 0) == 0 || errno == EPERM)
        return 1;
    return errno == ESRCH ? 0 : GE_IO;
}

/* Starts a shell command with descriptors in and out (-1 = inherit) as its
 * standard input and output; mute sends standard error to out as well.
 * vfork, because copying the page tables of a 3 MB session is slow on a
 * 68010; the child only makes system calls before exec. arg is $1. */
/* Set while os_run() starts its command: what the two signals were. */
static struct sigaction run_int, run_quit;
static int run_child_signals;

static pid_t start_shell(const char *cmd, const char *arg, int in, int out,
                         int mute)
{
    pid_t pid = vfork();

    if (pid == 0) {
        if (run_child_signals) {
            sigaction(SIGINT, &run_int, NULL);
            sigaction(SIGQUIT, &run_quit, NULL);
        }
        signal(SIGPIPE, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        if (in >= 0)
            dup2(in, 0);
        if (out >= 0)
            dup2(out, 1);
        if (out >= 0 && mute)
            dup2(out, 2);
        execl("/bin/sh", "sh", "-c", cmd, "sh", arg, (char *)NULL);
        _exit(127);
    }
    return pid;
}

static int wait_status(pid_t pid)
{
    int st;

    while (waitpid(pid, &st, 0) < 0)
        if (errno != EINTR)
            return GE_IO;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

int os_run(const char *cmdline, const char *in_path, const char *out_path)
{
    int in = -1, out = -1, rc;
    pid_t pid;
    struct sigaction ign;

    if (in_path != NULL) {
        in = os_open(in_path, OS_RD);
        if (in < 0)
            return in;
    }
    if (out_path != NULL) {
        out = os_open(out_path, OS_WR | OS_CREATE | OS_TRUNC);
        if (out < 0) {
            if (in >= 0)
                os_close(in);
            return out;
        }
    }
    /* As system() does: an interrupt typed at the terminal is for the
     * command, not for us. The shell makes them the default again for what
     * it runs, having been told so by run_child_signals. */
    memset(&ign, 0, sizeof ign);
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    sigaction(SIGINT, &ign, &run_int);
    sigaction(SIGQUIT, &ign, &run_quit);
    run_child_signals = 1;
    pid = start_shell(cmdline, NULL, in, out, 0);
    run_child_signals = 0;
    rc = pid < 0 ? map_errno(errno) : wait_status(pid);
    sigaction(SIGINT, &run_int, NULL);
    sigaction(SIGQUIT, &run_quit, NULL);
    if (in >= 0)
        os_close(in);
    if (out >= 0)
        os_close(out);
    return rc;
}

OsFile os_spool_open(const char *name)
{
    const char *cmd = getenv("GUSLPR");
    int fds[2], i, null, err;
    pid_t pid;

    for (i = 0; i < MAX_SPOOL && spool[i].fd >= 0; i++)
        ;
    if (i == MAX_SPOOL)
        return GE_BUSY;
    /* The queue name reaches the shell as $1, so it needs no quoting; a
     * $GUSLPR command may use it too. */
    if (cmd == NULL || *cmd == '\0')
        cmd = name != NULL ? "exec lpr -P \"$1\"" : "exec lpr";
    if (pipe(fds) != 0)
        return map_errno(errno);
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    /* Messages of the spooler must not land on a full-screen display. */
    null = tty_in >= 0 ? open("/dev/null", O_WRONLY | O_CLOEXEC) : -1;
    pid = start_shell(cmd, name, fds[0], null, 1);
    err = errno;
    if (null >= 0)
        close(null);
    close(fds[0]);
    if (pid < 0) {
        close(fds[1]);
        return map_errno(err);
    }
    spool[i].fd = fds[1];
    spool[i].pid = pid;
    return fds[1];
}

int os_spool_close(OsFile f)
{
    int i, rc;

    if (f < 0)
        return GE_RANGE;
    for (i = 0; i < MAX_SPOOL; i++) {
        if (spool[i].fd == f) {
            close(f);
            spool[i].fd = -1;
            rc = wait_status(spool[i].pid);
            return rc > 0 ? GE_IO : rc;
        }
    }
    return GE_RANGE;
}

/* ---- memory ---- */

/* The segments are cut from one mapping of the whole budget: asking the C
 * library for 80 pieces of 32 KB took 0.7 s on a CMMC-68, the mapping takes
 * 4 ms (DR-15). What does not fit comes from malloc. */
u32 os_mem_budget(void);
static u8 *arena;
static u32 arena_size, arena_next;
static u16 arena_segs;

void *os_seg_alloc(u16 size)
{
    void *p;
    u32 need;

    if (size == 0 || size > GUS_BLOCK_MAX)
        return NULL;
    if (arena == NULL) {
        arena_size = os_mem_budget() + GUS_BLOCK_MAX;
        p = mmap(NULL, (size_t)arena_size, PROT_READ | PROT_WRITE,
                 MAP_ANON | MAP_PRIVATE, -1, (off_t)0);
        if (p != MAP_FAILED) {
            arena = (u8 *)p;
            arena_next = 0;
            arena_segs = 0;
        }
    }
    need = ((u32)size + 15) & ~(u32)15;
    if (arena != NULL && arena_size - arena_next >= need) {
        p = arena + arena_next;
        arena_next += need;
        arena_segs++;
        return p;
    }
    return malloc(size);
}

void os_seg_free(void *seg)
{
    u8 *p = (u8 *)seg;

    if (p == NULL)
        return;
    if (arena == NULL || p < arena || p >= arena + arena_size) {
        free(seg);
        return;
    }
    if (--arena_segs == 0) {
        munmap(arena, (size_t)arena_size);
        arena = NULL;
    }
}

void os_seg_touch(void *p, u16 n)
{
    volatile u8 *q = (volatile u8 *)p;
    u16 i;

    if (n == 0)
        return;
    for (i = 0; i < n; i = (u16)(i + 1024)) {
        q[i] = q[i];
        if (i > (u16)(0xFFFFU - 1024))
            break;
    }
    q[n - 1] = q[n - 1];
}

/* The program's code and constants are the executable segment of its file, and
 * its variables the writable one. The headers of the file lie in memory with
 * them. */
#if ULONG_MAX > 0xFFFFFFFFUL
typedef Elf64_Ehdr ElfHead;
typedef Elf64_Phdr ElfSeg;
#else
typedef Elf32_Ehdr ElfHead;
typedef Elf32_Phdr ElfSeg;
#endif

/* The addresses of the first segment of this type with these flags. Returns 0
 * if there is none. */
static int find_seg(unsigned type, unsigned flags, volatile char **from,
                    volatile char **end)
{
    char *base = (char *)(size_t)__ehdr_start;
    const ElfHead *head = (const ElfHead *)(const void *)base;
    const ElfSeg *seg = (const ElfSeg *)(const void *)(base + head->e_phoff);
    int i;

    for (i = 0; i < head->e_phnum; i++) {
        if (seg[i].p_type == type && (seg[i].p_flags & flags) == flags) {
            *from = base + seg[i].p_vaddr;
            if (head->e_type != ET_DYN)
                *from -= (size_t)base;  /* the addresses are absolute */
            *end = *from + seg[i].p_memsz;
            return 1;
        }
    }
    return 0;
}

/* Variables that are not in use yet are no more an error here than memory
 * between them. */
__attribute__((no_sanitize_address)) int os_prog_touch(void)
{
    static volatile char *at, *end;
    static int part;            /* 0: not begun, 1: code, 2: variables */
    volatile char *from, *to;
    int i;

    if (part == 0) {
        part = 1;
        if (find_seg(PT_LOAD, PF_X, &at, &end))
            at -= (size_t)at & 4095;
    }
    if (part == 1) {
        for (i = 0; i < 4 && at < end; i++, at += 4096)
            (void)*at;
        if (at < end)
            return 1;
        part = 2;
        if (!find_seg(PT_LOAD, PF_W, &at, &end))
            at = end;
        /* What was variable only while the program was loaded. */
        if (find_seg(PT_GNU_RELRO, 0, &from, &to) && to > at && to <= end)
            at = to + (4096 - ((size_t)to & 4095)) % 4096;
        return at < end;
    }
    /* A page that was never written to is made by writing. */
    if (at < end) {
        *at = *at;
        at += 4096 - ((size_t)at & 4095);
    }
    return at < end;
}

u32 os_mem_budget(void)
{
    const char *s = getenv("GUSMEM");
    i32 kb;

    if (s == NULL || gus_atoi(s, &kb) == 0 || kb <= 0)
        kb = (i32)MEM_BUDGET_KB;
    return (u32)GUS_MIN((u32)kb, MEM_BUDGET_MAX_KB) * 1024U;
}

/* ---- serial terminal ---- */

static void on_winch(int sig)
{
    (void)sig;
    tty_winch = 1;
}

/* 1 if a terminal is a pseudo-terminal: one of the file system /dev/pts or
 * of the old kind, /dev/ttyp*. ttyname() would tell as well, but it reads
 * all of /dev or its database first, 0.2 s on the CMMC-68. */
static int is_pty(int f)
{
    struct stat t, d, dev;

    if (fstat(f, &t) != 0)
        return 0;
    if (stat("/dev/pts", &d) == 0 && d.st_dev == t.st_dev &&
        stat("/dev", &dev) == 0 && dev.st_dev != d.st_dev)
        return 1;
    return stat("/dev/ttyp0", &d) == 0 && S_ISCHR(d.st_mode) &&
           major(d.st_rdev) == major(t.st_rdev);
}

static int pty;                 /* the open terminal is one */

/* ---- flow control ----
 * The terminal stops the output with XOFF (Ctrl+S) and starts it again with
 * XON (Ctrl+Q), its user or it itself when its buffer is full. The driver of
 * the system is not asked to see to it (IXON is off): the two arrive as bytes,
 * are taken out of the input here and obeyed with tcflow(), so GUS knows when
 * the output is stopped. While it is, os_tty_write() waits. */
#define XON 0x11
#define XOFF 0x13
#define TOLD_MS 1000            /* a stop this long is worth a word: those of */
                                /* a terminal with a full buffer are shorter */
static int flow;                /* it is obeyed */
static int stopped;
static u32 stopped_at;
static int resumed;             /* os_tty_stopped() is to tell so */
static u16 run;                 /* so many bytes the system takes at once */
static u16 unseen;              /* bytes written since line_ready() */
static u8 ahead[256];           /* typed while os_tty_write() had to wait */
static u16 nahead;

static void stop_line(void)
{
    if (stopped)
        return;
    (void)tcflow(tty_in, TCOOFF);
    stopped = 1;
    stopped_at = os_ticks();
}

static void start_line(void)
{
    if (!stopped)
        return;
    (void)tcflow(tty_in, TCOON);
    stopped = 0;
    resumed |= os_ticks() - stopped_at >= TOLD_MS;
}

/* Takes XON and XOFF out of n bytes of input; the last of them counts. Returns
 * how many bytes are left. */
static u16 sift(u8 *buf, u16 n)
{
    u16 i, k = 0;
    int last = 0;

    for (i = 0; i < n; i++)
        if (buf[i] == XON || buf[i] == XOFF)
            last = buf[i];
        else
            buf[k++] = buf[i];
    if (last == XOFF)
        stop_line();
    else if (last == XON)
        start_line();
    return k;
}

/* Waits until the line is not stopped and the system takes `run` bytes without
 * waiting itself, for it would not see an XOFF then. Keys typed meanwhile are
 * kept; if more come than there is room for they stay with the system, or,
 * while the line is stopped, are lost: the XON comes behind them. */
static int line_ready(void)
{
    struct pollfd pf[2];
    u8 more[32], *to;
    ssize_t r;
    u16 k;

    for (;;) {
        k = (u16)(sizeof ahead - nahead);
        pf[0].fd = k > 0 || stopped ? tty_in : -1;
        pf[0].events = POLLIN;
        pf[1].fd = stopped ? -1 : tty_out;
        pf[1].events = POLLOUT;
        pf[0].revents = pf[1].revents = 0;
        if (poll(pf, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            return GE_IO;
        }
        if (pf[0].revents == 0)
            return GE_OK;
        to = k > 0 ? ahead + nahead : more;
        r = read(tty_in, to, k > 0 ? k : sizeof more);
        if (r == 0 || (r < 0 && errno != EINTR && errno != EAGAIN))
            return GE_IO;       /* it has hung up */
        if (r > 0) {
            r = sift(to, (u16)r);
            if (k > 0)
                nahead = (u16)(nahead + r);
        }
    }
}

/* What ends the program: the line must not stay stopped or raw. */
static const int fatal[] = { SIGINT, SIGQUIT, SIGTERM, SIGABRT, SIGBUS, SIGSEGV };
#define FATALS ((int)(sizeof fatal / sizeof fatal[0]))
static struct sigaction old_fatal[FATALS];
static pid_t tty_pid;           /* not one of its children */

static void on_fatal(int sig, siginfo_t *info, void *context)
{
    int i;

    (void)context;
    if (tty_in >= 0 && getpid() == tty_pid) {
        (void)tcflow(tty_in, TCOON);
        (void)tcsetattr(tty_in, TCSANOW, &tty_saved);
    }
    for (i = 0; i < FATALS; i++)
        if (fatal[i] == sig)
            sigaction(sig, &old_fatal[i], NULL);
    /* A bad instruction is run again when this returns. */
    if (info->si_code <= 0)
        raise(sig);
}

static void catch_fatal(void)
{
    struct sigaction sa;
    int i;

    tty_pid = getpid();
    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = on_fatal;
    sa.sa_flags = SA_SIGINFO;
    for (i = 0; i < FATALS; i++) {
        sigaction(fatal[i], &sa, &old_fatal[i]);
        if (old_fatal[i].sa_handler == SIG_IGN)
            sigaction(fatal[i], &old_fatal[i], NULL);
    }
}

static void release_fatal(void)
{
    int i;

    for (i = 0; i < FATALS; i++)
        sigaction(fatal[i], &old_fatal[i], NULL);
}

int os_tty_open(void)
{
    struct termios t;
    struct sigaction sa;
    u32 bps;

    if (tty_in >= 0)
        return GE_BUSY;
    if (isatty(0) && isatty(1)) {
        tty_in = 0;
        tty_out = 1;
    } else {
        tty_own = open("/dev/tty", O_RDWR | O_CLOEXEC);
        if (tty_own < 0)
            return map_errno(errno);
        tty_in = tty_out = tty_own;
    }
    if (tcgetattr(tty_in, &tty_saved) != 0)
        goto fail;
    t = tty_saved;
    t.c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | INPCK | ISTRIP |
                             INLCR | IGNCR | ICRNL | IXON | IXOFF | IXANY);
    t.c_oflag &= ~(tcflag_t)OPOST;
    t.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    t.c_cflag &= ~(tcflag_t)(CSIZE | PARENB);
    t.c_cflag |= CS8 | CREAD;
    /* read() itself waits, but not for ever: see os_tty_read(). */
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = OS_TTY_QUIET / 100;
    catch_fatal();
    if (tcsetattr(tty_in, TCSADRAIN, &t) != 0) {
        release_fatal();
        goto fail;
    }

    pty = is_pty(tty_in);
    flow = !pty;
    stopped = resumed = 0;
    nahead = 0;
    /* When poll() says that there is room, NetBSD takes the bytes of one
     * second, and 60 at least, before a write() sleeps. */
    bps = os_tty_baud();
    run = (u16)(bps ? GUS_MAX(GUS_MIN(bps / 10, 512), 60) : 512);
    unseen = run;               /* who knows what waits already */
    tty_winch = 0;
    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = on_winch;           /* no SA_RESTART: wakes poll() */
    sigaction(SIGWINCH, &sa, &old_winch);
    sa.sa_handler = SIG_IGN;            /* reported by os_tty_read() */
    sigaction(SIGHUP, &sa, &old_hup);
    return GE_OK;

fail:
    if (tty_own >= 0)
        close(tty_own);
    tty_in = tty_out = tty_own = -1;
    return GE_IO;
}

void os_tty_close(void)
{
    if (tty_in < 0)
        return;
    start_line();
    tcsetattr(tty_in, TCSADRAIN, &tty_saved);
    release_fatal();
    sigaction(SIGWINCH, &old_winch, NULL);
    sigaction(SIGHUP, &old_hup, NULL);
    if (tty_own >= 0)
        close(tty_own);
    tty_in = tty_out = tty_own = -1;
}

int os_tty_flow(int mode)
{
    if (tty_in < 0)
        return 0;
    flow = mode == OS_FLOW_ON || (mode == OS_FLOW_LINE && !pty);
    if (!flow)
        start_line();
    return flow;
}

int os_tty_stopped(void)
{
    const int was = resumed;

    if (stopped)
        return 1;
    resumed = 0;
    return was ? OS_TTY_RESUMED : 0;
}

void os_tty_size(int *cols, int *rows)
{
    struct winsize ws;

    memset(&ws, 0, sizeof ws);
    if (ioctl(tty_out >= 0 ? tty_out : 1, TIOCGWINSZ, &ws) != 0)
        ws.ws_col = ws.ws_row = 0;
    *cols = ws.ws_col ? ws.ws_col : env_int("COLUMNS");
    *rows = ws.ws_row ? ws.ws_row : env_int("LINES");
    if (*cols == 0)
        *cols = 80;
    if (*rows == 0)
        *rows = 24;
}

u32 os_tty_baud(void)
{
    static const struct { speed_t code; u32 bps; } speeds[] = {
        { B300, 300 }, { B600, 600 }, { B1200, 1200 }, { B2400, 2400 },
        { B4800, 4800 }, { B9600, 9600 }, { B19200, 19200 },
        { B38400, 38400 }, { B57600, 57600 }, { B115200, 115200 },
        { B230400, 230400 }
    };
    speed_t sp;
    size_t i;

    if (tty_in < 0)
        return 0;
    /* A pseudo-terminal reports a speed that means nothing. */
    if (pty)
        return 0;
    sp = cfgetospeed(&tty_saved);
    for (i = 0; i < sizeof speeds / sizeof speeds[0]; i++)
        if (speeds[i].code == sp)
            return speeds[i].bps;
    return 0;
}

int os_tty_utf8(void)
{
    static const char *const names[] = { "LC_ALL", "LC_CTYPE", "LANG" };
    const char *s = NULL;
    int i;

    for (i = 0; i < 3 && (s == NULL || *s == 0); i++)
        s = getenv(names[i]);
    return s != NULL && (gus_strstr(s, "utf-8", 1) != NULL ||
                         gus_strstr(s, "utf8", 1) != NULL);
}

const char *os_tty_type(void)
{
    const char *s = getenv("TERM");

    return s != NULL && *s ? s : "vt100";
}

static int wakes[OS_WAKES];     /* descriptors that end a wait, too */
static u8 nwakes;
static u8 woke;                 /* the last one ended so */

int os_wake_add(int fd)
{
    if (nwakes == OS_WAKES)
        return GE_TOOBIG;
    wakes[nwakes++] = fd;
    return GE_OK;
}

void os_wake_remove(int fd)
{
    int i;

    for (i = 0; i < nwakes; i++)
        if (wakes[i] == fd) {
            wakes[i] = wakes[--nwakes];
            return;
        }
}

int os_woke(void)
{
    return woke;
}

/* Waits until the terminal has something: 1, or 0 if it has not. */
static int tty_wait(u16 timeout_ms)
{
    struct pollfd pf[1 + OS_WAKES];
    int i, k, n = 1;

    pf[0].fd = tty_in;
    if (timeout_ms != 0xFFFF)
        for (; n <= nwakes; n++)
            pf[n].fd = wakes[n - 1];
    for (i = 0; i < n; i++) {
        pf[i].events = POLLIN;
        pf[i].revents = 0;
    }
    k = poll(pf, (nfds_t)n, timeout_ms == 0xFFFF ? -1 : (int)timeout_ms);
    if (k < 0)
        /* A signal counts as a timeout, so that a resize is seen at once. */
        return errno == EINTR ? 0 : GE_IO;
    if (k > 0 && pf[0].revents == 0)
        woke = 1;
    return k > 0 && !woke;
}

/* Each system call on the terminal costs a CMMC-68 2 to 3 ms, a tenth of what
 * a key may. So there is one if possible: FIONREAD is the cheapest way to see
 * that nothing is there, and read() can wait for OS_TTY_QUIET, unless something
 * else may end the wait. */
i16 os_tty_read(u8 *buf, u16 n, u16 timeout_ms)
{
    ssize_t r;
    int k;

    woke = 0;
    if (tty_in < 0)
        return GE_IO;
    if (nahead > 0) {
        n = GUS_MIN(n, nahead);
        memcpy(buf, ahead, n);
        nahead = (u16)(nahead - n);
        memmove(ahead, ahead + n, nahead);
        return (i16)n;
    }
    if (timeout_ms == 0) {
        /* If this fails the line has hung up, as read() will tell. */
        if (ioctl(tty_in, FIONREAD, &k) == 0 && k == 0)
            return 0;
    } else if (timeout_ms != OS_TTY_QUIET || nwakes > 0) {
        k = tty_wait(timeout_ms);
        if (k <= 0)
            return (i16)k;
    }
    r = read(tty_in, buf, n > 32767 ? 32767 : n);
    if (r > 0)
        return (i16)(flow ? sift(buf, (u16)r) : r);
    if (r < 0 && (errno == EINTR || errno == EAGAIN))
        return 0;
    /* After OS_TTY_QUIET it is not known whether nobody typed or the line has
     * hung up: the next call that waits longer finds out. */
    return r == 0 && (timeout_ms == OS_TTY_QUIET || timeout_ms == 0)
               ? 0 : GE_EOF;
}

int os_tty_write(const u8 *buf, u16 n)
{
    struct pollfd pf;
    ssize_t r;
    u16 k;

    if (tty_out < 0)
        return GE_IO;
    while (n > 0) {
        k = n;
        if (flow) {
            /* What one key changes is mostly small: it costs a look at the
             * line, one system call, only every `run` bytes. */
            if (stopped || n > run - unseen) {
                if (line_ready() != GE_OK)
                    return GE_IO;
                unseen = 0;
            }
            k = GUS_MIN(n, run);
        }
        r = write(tty_out, buf, k);
        if (r > 0) {
            buf += r;
            n = (u16)(n - r);
            unseen = (u16)GUS_MIN(unseen + r, run);
        } else if (r < 0 && errno == EAGAIN) {
            pf.fd = tty_out;
            pf.events = POLLOUT;
            poll(&pf, 1, -1);
        } else if (r == 0 || errno != EINTR) {
            return GE_IO;
        }
    }
    return GE_OK;
}

int os_tty_resized(void)
{
    int r = tty_winch;

    if (r)
        tty_winch = 0;
    return r;
}

/* ---- PC console: not on this platform ---- */

int os_vid_open(OsVideo *v)
{
    (void)v;
    return GE_UNSUPPORTED;
}

void os_vid_close(void)
{
}

void os_vid_put(int x, int y, const u8 *src, u16 ncells)
{
    (void)x;
    (void)y;
    (void)src;
    (void)ncells;
}

void os_vid_cursor(int x, int y, int visible)
{
    (void)x;
    (void)y;
    (void)visible;
}

u16 os_kbd_read(u16 timeout_ms)
{
    (void)timeout_ms;
    return 0;
}

u8 os_kbd_shift(void)
{
    return 0;
}

int os_mouse_get(int *x, int *y, int *buttons)
{
    *x = *y = *buttons = 0;
    return 0;
}
