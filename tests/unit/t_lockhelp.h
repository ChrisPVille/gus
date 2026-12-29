/* t_lockhelp.h -- another session that holds a document, for tests: its lock
 * is taken here, in this process, but under another name. And a second
 * process, for those that end without cleaning up. */
#ifndef T_LOCKHELP_H
#define T_LOCKHELP_H

#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "gusdoc.h"
#include "doc_int.h"
#include "gtest.h"

static LkGot other_got;         /* the lock of the other session (Unix) */

/* Whether anybody holds the document at path. */
static int held(const char *path)
{
    DocLockInfo info;

    return doc_lock_query(path, &info) == GE_OK;
}

/* "someone" on the machine "elsewhere" opens the document at path. */
static void other_lock(const char *path)
{
    static const char line[] = "gus-lock 1 someone elsewhere 77 1000\n";
    char name[GUS_PATH_MAX];
    u8 b[JR_HEAD_MAX];
    JrHead h;
    OsStat st;
    OsFile f;
    i16 n;

    CHECK_EQ(os_path_sidecar(name, sizeof name, path,
                             os_names_83() ? 'l' : 'j'), GE_OK);
    if (os_names_83()) {
        f = os_open(name, OS_WR | OS_CREATE | OS_TRUNC);
        CHECK_EQ(os_write(f, line, sizeof line - 1), sizeof line - 1);
        os_close(f);
        return;
    }
    CHECK_EQ(lk_take(path, name, "toy", os_stat(path, &st) == GE_OK ? &st
                     : NULL, &other_got), GE_OK);
    os_seek(other_got.f, 0, OS_SEEK_SET);
    n = os_read(other_got.f, b, sizeof b);
    CHECK_EQ(jr_head_get(b, (u16)n, &h), GE_OK);
    memset(b, 0, JR_HOLDER);
    memcpy(b, line, sizeof line - 1);
    os_seek(other_got.f, h.holder, OS_SEEK_SET);
    CHECK_EQ(os_write(other_got.f, b, JR_HOLDER), JR_HOLDER);
}

/* It closes the document again. */
static void other_unlock(const char *path)
{
    char name[GUS_PATH_MAX];

    if (os_names_83()) {
        CHECK_EQ(doc_lock_break(path), GE_OK);
    } else if (os_path_sidecar(name, sizeof name, path, 'j') == GE_OK) {
        lk_undo(path, name, &other_got);
    }
}

#endif
