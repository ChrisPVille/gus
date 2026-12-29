/* doclock_unix.c -- the lock of a document is the system's lock (flock) on
 * its open journal, whose header names the holder. It ends with the process
 * that holds it, so there are no stale ones. Format: docs/formats/gj.md. */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

/* How often and how long to wait for a lock that is taken: whoever asks about
 * a lock (doc_lock_query) or is closing a document has it for a moment. */
#define TRIES 6
#define WAIT_MS 20

/* The first bytes of a journal: as many as a header can have. */
static u8 head[JR_HEAD_MAX];

/* Who has the journal f, which is locked. A name that a process left which is
 * gone is not the holder's: he is about to write his own. */
static void read_holder(OsFile f, DocLockInfo *info)
{
    char line[JR_HOLDER + 1];
    JrHead h;
    i16 n = os_seek(f, 0, OS_SEEK_SET) == 0 ? os_read(f, head, sizeof head)
                                            : 0;

    line[0] = '\0';
    if (n > 0 && jr_head_get(head, (u16)n, &h) == GE_OK && h.holder != 0) {
        memcpy(line, head + h.holder, JR_HOLDER);
        line[JR_HOLDER] = '\0';
    }
    if (!lk_parse(line, info) || !lk_same_host(info))
        return;
    if (os_pid_alive(info->pid) == 0)
        (void)lk_parse("", info);
    else
        info->mine = info->pid == os_pid();
}

static int query(const char *jpath, DocLockInfo *info)
{
    OsFile f = os_open(jpath, OS_RD);
    int rc;

    if (f < 0)
        return f;
    rc = os_lock_try(f, 0);
    if (rc == GE_LOCKED) {
        read_holder(f, info);
        rc = GE_OK;
    } else {
        rc = GE_NOTFOUND;
    }
    os_close(f);
    return rc;
}

/* Replaces a journal of an older version, which has no room for the holder,
 * by one with the same entries. The new file is locked before it gets the
 * name; whoever has opened the old one finds that it lost it. */
static int upgrade(LkGot *got, const char *jpath, const JrHead *h,
                   const OsStat *like)
{
    char tmp[GUS_PATH_MAX];
    OsFile g;
    u16 n;
    int rc = jr_alt_path(tmp, sizeof tmp, jpath, 't');

    if (rc != GE_OK)
        return rc;
    os_remove(tmp);
    g = os_create_like(tmp, like);
    if (g < 0)
        return g;
    n = jr_head_put(head, h->type, &got->info);
    rc = os_lock_try(g, 1);
    if (rc == GE_OK && os_write(g, head, n) != (i16)n)
        rc = GE_IO;
    if (rc == GE_OK)
        rc = jr_copy(got->f, h->len, got->size, g);
    if (rc == GE_OK)
        rc = os_sync(g);
    if (rc == GE_OK)
        rc = os_rename(tmp, jpath);
    if (rc != GE_OK) {
        os_close_remove(g, tmp);
        return rc;
    }
    os_close(got->f);
    got->f = g;
    got->size += n - (u32)h->len;
    return GE_OK;
}

/* Writes our name into the journal just locked. A file that is no journal is
 * left as it is: doc_open sets it aside and then starts one in its place. */
static int sign(LkGot *got, const char *jpath, const char *type,
                const OsStat *like)
{
    JrHead h;
    u16 at = 0, len;
    int zeros;
    i16 n = got->size == 0 ? 0 : os_read(got->f, head, sizeof head);

    got->empty = n == 0;
    if (n < 0)
        return n;
    lk_identity(&got->info);
    got->info.mine = 1;
    /* Zeros: a header that a power failure kept from the disk. */
    zeros = n == 0 || (n < (i16)sizeof head && head[0] == 0);
    if (!zeros && jr_head_get(head, (u16)n, &h) != GE_OK)
        return GE_OK;
    got->empty = zeros || n == (i16)h.len;
    if (!zeros && h.holder == 0)
        return upgrade(got, jpath, &h, like);
    if (zeros || (got->empty && strcmp(h.type, type) != 0)) {
        len = jr_head_put(head, type, &got->info);
        if (n > 0 && os_truncate(got->f, 0) != GE_OK)
            return GE_IO;
        got->size = len;
    } else {
        at = h.holder;
        len = JR_HOLDER;
        memset(head + at, 0, len);
        lk_line((char *)head + at, len, &got->info);
    }
    if (n > 0 && os_seek(got->f, at, OS_SEEK_SET) != (i32)at)
        return GE_IO;
    n = os_write(got->f, head + at, len);
    return n < 0 ? n : GE_OK;
}

int lk_take(const char *path, const char *jpath, const char *type,
            const OsStat *like, LkGot *got)
{
    int tries, rc;
    OsFile f;

    (void)path;
    memset(got, 0, sizeof *got);
    for (tries = 0; tries < TRIES; tries++) {
        f = got->f = os_open_locked(jpath, like, &got->size);
        if (f >= 0) {
            rc = sign(got, jpath, type, like);
            if (rc != GE_OK)
                lk_undo(path, jpath, got);
            return rc;
        }
        if (f == GE_PERM && query(jpath, &got->info) == GE_OK)
            return GE_LOCKED;
        if (f != GE_LOCKED)
            return f;
        os_sleep(WAIT_MS);
    }
    f = os_open(jpath, OS_RD);
    if (f >= 0) {
        read_holder(f, &got->info);
        os_close(f);
    } else {
        (void)lk_parse("", &got->info);
    }
    return GE_LOCKED;
}

void lk_undo(const char *path, const char *jpath, LkGot *got)
{
    (void)path;
    if (got->f >= 0 && got->empty)
        os_close_remove(got->f, jpath);
    else if (got->f >= 0)
        os_close(got->f);
    got->f = -1;
}

int lk_held(const Doc *d, const char *path, const char *jpath)
{
    (void)path;
    return d->j.f >= 0 && os_is_file(d->j.f, jpath);
}

void lk_release(const char *path, u32 time)
{
    (void)path;
    (void)time;
}

void lk_sync(const char *path)
{
    (void)path;
}

int doc_lock_query(const char *path, DocLockInfo *info)
{
    char jpath[GUS_PATH_MAX];
    int rc = os_path_sidecar(jpath, sizeof jpath, path, 'j');

    memset(info, 0, sizeof *info);
    return rc == GE_OK ? query(jpath, info) : rc;
}

/* Nobody can break this lock, and nobody has to: its holder is alive. */
int doc_lock_break(const char *path)
{
    DocLockInfo info;
    int rc = doc_lock_query(path, &info);

    return rc == GE_OK ? GE_LOCKED : rc;
}
