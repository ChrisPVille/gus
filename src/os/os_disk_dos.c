/* os_disk_dos.c -- room on a disk. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include <dos.h>

int os_disk_free(const char *path, u32 *kb, u16 *permille)
{
    char abs[GUS_PATH_MAX];
    struct _diskfree_t d;
    u32 cluster;                /* in half KB */
    int rc = os_path_abs(abs, sizeof abs, path);

    if (rc != GE_OK)
        return rc;
    if (_dos_getdiskfree(gus_toupper((u8)abs[0]) - 'A' + 1, &d) != 0)
        return GE_NOTFOUND;
    cluster = (u32)d.sectors_per_cluster * (d.bytes_per_sector >> 9);
    *kb = (u32)d.avail_clusters * cluster / 2;
    *permille = (u16)(d.total_clusters
                      ? (u32)d.avail_clusters * 1000 / d.total_clusters : 0);
    return GE_OK;
}
