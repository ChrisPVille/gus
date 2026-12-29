/* doclock_dos.c -- lock files beside documents, for a system that has no
 * locks which end with their holder. Format: docs/formats/gj.md. */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

#define LK_LINE 128

/* The open document of this process that wrote this lock, or NULL. */
static Doc *find_owner(const char *path, u32 time)
{
    const char *base = os_path_base(path);
    Doc *d;

    for (d = doc_list; d != NULL; d = d->next)
        if (d->locked && d->lock_time == time &&
            gus_stricmp(os_path_base(d->path), base) == 0)
            return d;
    return NULL;
}

/* As doc_lock_query; *owner gets the open document of this process that
 * holds the lock, or NULL. */
static int lk_query(const char *path, DocLockInfo *info, Doc **owner)
{
    char name[GUS_PATH_MAX], line[LK_LINE];
    DocLockInfo me;
    OsFile f;
    i16 n;
    int rc;

    *owner = NULL;
    memset(info, 0, sizeof *info);
    rc = os_path_sidecar(name, sizeof name, path, 'l');
    if (rc != GE_OK)
        return rc;
    f = os_open(name, OS_RD);
    if (f < 0)
        return f;
    n = os_read(f, line, sizeof line - 1);
    os_close(f);
    if (n < 0)
        return n;
    line[n] = '\0';
    /* Damaged, or its owner is just writing it: held by someone, and only the
     * user can decide otherwise. */
    if (!lk_parse(line, info))
        return GE_OK;
    lk_identity(&me);
    if (strcmp(info->host, me.host) != 0)
        return GE_OK;
    /* Our own process id without an open document is a leftover of an
     * earlier process with the same number (on DOS it is always 1). */
    if (info->pid == me.pid)
        *owner = find_owner(path, info->time);
    info->mine = *owner != NULL;
    info->stale = *owner == NULL &&
                  (info->pid == me.pid || os_pid_alive(info->pid) == 0);
    return GE_OK;
}

/* Creates the lock file with its line; GE_EXISTS if there is one. Others on
 * this machine and on the same server see it at once, and who holds it.
 * Forcing it to disk (lk_sync) takes 75 ms on the 68010 and matters only
 * after a power failure: a lock without its contents is then nobody's in
 * particular, and the user must break it. So is one whose owner ended
 * between creating and writing it. */
static int create_lock(const char *name, DocLockInfo *me)
{
    char line[LK_LINE];
    u16 n;
    i16 w;
    int rc;
    OsFile f = os_open(name, OS_WR | OS_CREATE | OS_EXCL);

    if (f < 0)
        return f;
    lk_identity(me);
    me->mine = 1;
    n = lk_line(line, sizeof line, me);
    w = os_write(f, line, n);
    rc = w < 0 ? w : GE_OK;
    if (os_close(f) != GE_OK && rc == GE_OK)
        rc = GE_IO;
    if (rc != GE_OK)
        os_remove(name);
    return rc;
}

/* Takes the lock of path, replacing a stale one. */
static int take(const char *path, DocLockInfo *info)
{
    char name[GUS_PATH_MAX];
    Doc *owner;
    int rc, tries;

    rc = os_path_sidecar(name, sizeof name, path, 'l');
    if (rc != GE_OK)
        return rc;
    for (tries = 0; tries < 4; tries++) {
        rc = create_lock(name, info);
        if (rc != GE_EXISTS)
            return rc;
        rc = lk_query(path, info, &owner);
        if (rc == GE_NOTFOUND)
            continue;               /* released meanwhile */
        if (rc == GE_PERM)
            return GE_LOCKED;       /* not even readable: not ours */
        if (rc != GE_OK)
            return rc;
        if (!info->stale)
            return GE_LOCKED;
        rc = os_remove(name);
        if (rc != GE_OK && rc != GE_NOTFOUND)
            return rc;
    }
    return GE_LOCKED;
}

int lk_take(const char *path, const char *jpath, const char *type,
            const OsStat *like, LkGot *got)
{
    (void)jpath;
    (void)type;
    (void)like;
    got->f = -1;
    got->empty = 0;
    return take(path, &got->info);
}

void lk_undo(const char *path, const char *jpath, LkGot *got)
{
    (void)jpath;
    lk_release(path, got->info.time);
}

int lk_held(const Doc *d, const char *path, const char *jpath)
{
    DocLockInfo info;
    Doc *owner;

    (void)jpath;
    return lk_query(path, &info, &owner) == GE_OK && owner == d;
}

void lk_sync(const char *path)
{
    char name[GUS_PATH_MAX];
    OsFile f;

    if (os_path_sidecar(name, sizeof name, path, 'l') != GE_OK)
        return;
    f = os_open(name, OS_WR);
    if (f < 0)
        return;
    (void)os_sync(f);
    os_close(f);
}

void lk_release(const char *path, u32 time)
{
    char name[GUS_PATH_MAX];
    DocLockInfo info, me;
    Doc *owner;

    lk_identity(&me);
    if (lk_query(path, &info, &owner) == GE_OK && info.pid == me.pid &&
        info.time == time && strcmp(info.host, me.host) == 0 &&
        os_path_sidecar(name, sizeof name, path, 'l') == GE_OK)
        os_remove(name);
}

int doc_lock_query(const char *path, DocLockInfo *info)
{
    Doc *owner;

    return lk_query(path, info, &owner);
}

int doc_lock_break(const char *path)
{
    char name[GUS_PATH_MAX];
    int rc = os_path_sidecar(name, sizeof name, path, 'l');

    return rc == GE_OK ? os_remove(name) : rc;
}
