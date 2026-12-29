/* doclock.c -- lock files beside documents. Format: docs/formats/gj.md. */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

#define LK_LINE 128

/* Makes a name one non-empty word, as the line format needs. */
static void one_word(char *s)
{
    if (*s == '\0') {
        s[0] = '-';
        s[1] = '\0';
    }
    for (; *s; s++)
        if ((u8)*s <= ' ')
            *s = '_';
}

/* Who we are, cut to the size of the fields; a longer name is no error. */
static void identity(DocLockInfo *me)
{
    memset(me, 0, sizeof *me);
    if (os_user_name(me->user, sizeof me->user) == GE_TOOBIG)
        me->user[sizeof me->user - 1] = '\0';
    if (os_host_name(me->host, sizeof me->host) == GE_TOOBIG)
        me->host[sizeof me->host - 1] = '\0';
    one_word(me->user);
    one_word(me->host);
    me->pid = os_pid();
    me->time = os_time();
}

/* Copies the next space-separated word; returns the rest of the line. */
static const char *next_word(const char *s, char *word, u16 size)
{
    u16 n = 0;

    while (*s == ' ')
        s++;
    for (; (u8)*s > ' '; s++)
        if (n + 1U < size)
            word[n++] = *s;
    word[n] = '\0';
    return s;
}

static int parse_u32(const char *s, u32 *v)
{
    u32 acc = 0;

    if (!gus_isdigit((u8)*s))
        return 0;
    for (; gus_isdigit((u8)*s); s++)
        acc = acc * 10 + (u32)(*s - '0');
    *v = acc;
    return *s == '\0';
}

static int parse_line(const char *s, DocLockInfo *info)
{
    char word[16];

    s = next_word(s, word, sizeof word);
    if (strcmp(word, "gus-lock") != 0)
        return 0;
    s = next_word(s, word, sizeof word);
    if (strcmp(word, "1") != 0)
        return 0;
    s = next_word(s, info->user, sizeof info->user);
    s = next_word(s, info->host, sizeof info->host);
    s = next_word(s, word, sizeof word);
    if (!parse_u32(word, &info->pid))
        return 0;
    next_word(s, word, sizeof word);
    return parse_u32(word, &info->time);
}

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

/* Writes the contents of a lock file that lk_take has left empty. */
static int write_lock(OsFile f, DocLockInfo *me)
{
    char line[LK_LINE];
    u16 n;
    i16 w;

    identity(me);
    me->mine = 1;
    n = gus_fmt(line, sizeof line, "gus-lock 1 %s %s %lu %lu\n", me->user,
                me->host, (unsigned long)me->pid, (unsigned long)me->time);
    w = os_write(f, line, n);
    return w < 0 ? w : GE_OK;
}

void lk_finish(Doc *d)
{
    DocLockInfo me;

    if (d->lock_f < 0 || os_seek(d->lock_f, 0, OS_SEEK_SET) < 0 ||
        write_lock(d->lock_f, &me) != GE_OK)
        return;
    os_close(d->lock_f);
    d->lock_f = -1;
    d->lock_time = me.time;
}

int lk_query(const char *path, DocLockInfo *info, Doc **owner)
{
    char name[GUS_PATH_MAX], line[LK_LINE];
    DocLockInfo me;
    Doc *d;
    OsFile f;
    i16 n;
    int rc;

    *owner = NULL;
    memset(info, 0, sizeof *info);
    for (d = doc_list; d != NULL; d = d->next)
        lk_finish(d);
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
    if (!parse_line(line, info)) {
        /* Damaged, or its owner is just writing it: held by someone, and
         * only the user can decide otherwise. */
        memset(info, 0, sizeof *info);
        info->user[0] = info->host[0] = '?';
        return GE_OK;
    }
    identity(&me);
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

/* Creates the lock file; GE_EXISTS if there is one. Others on this machine
 * and on the same server see it at once. Forcing it to disk (lk_sync) takes
 * 75 ms on the 68010 and matters only after a power failure: a lock without
 * its contents is then nobody's in particular, and the user must break it.
 * With keep the file stays empty and open for lk_finish. */
static int create_lock(const char *name, DocLockInfo *me, OsFile *keep)
{
    int rc;
    OsFile f = os_open(name, OS_WR | OS_CREATE | OS_EXCL);

    if (f < 0)
        return f;
    if (keep != NULL) {
        *keep = f;
        me->mine = 1;
        return GE_OK;
    }
    rc = write_lock(f, me);
    if (os_close(f) != GE_OK && rc == GE_OK)
        rc = GE_IO;
    if (rc != GE_OK)
        os_remove(name);
    return rc;
}

int lk_take(const char *path, DocLockInfo *info, OsFile *keep)
{
    char name[GUS_PATH_MAX];
    Doc *owner;
    int rc, tries;

    rc = os_path_sidecar(name, sizeof name, path, 'l');
    if (rc != GE_OK)
        return rc;
    for (tries = 0; tries < 4; tries++) {
        rc = create_lock(name, info, keep);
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

    identity(&me);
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
