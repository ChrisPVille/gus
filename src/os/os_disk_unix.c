/* os_disk_unix.c -- room on a disk. */
#include "gus.h"
#include "gusos.h"
#include <errno.h>
#include <sys/statvfs.h>

int os_disk_free(const char *path, u32 *kb, u16 *permille)
{
    struct statvfs v;
    double unit, have, all;

    if (statvfs(path, &v) != 0)
        return errno == ENOENT || errno == ENOTDIR ? GE_NOTFOUND
             : errno == EACCES ? GE_PERM : GE_IO;
    unit = v.f_frsize != 0 ? (double)v.f_frsize : (double)v.f_bsize;
    have = (double)v.f_bavail * unit / 1024.0;
    if (have < 0 || v.f_bavail > v.f_blocks)    /* the reserve is in use */
        have = 0;
    /* What root keeps for itself does not count. */
    all = (double)(v.f_blocks - v.f_bfree + v.f_bavail) * unit / 1024.0;
    *kb = have > 4294967040.0 ? 0xFFFFFFFFUL : (u32)have;
    *permille = (u16)(all > 0 ? have * 1000.0 / all : 0);
    return GE_OK;
}
