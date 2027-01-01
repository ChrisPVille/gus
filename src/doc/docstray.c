/* docstray.c -- documents that were never saved: where their journals are kept,
 * and what a crash has left of them. Format: docs/formats/gj.md.
 *
 * Such a document has a path like any other, in the settings directory, which
 * never gets a file: UNSAV01.GW to UNSAV16.GW. So its journal, its lock and its
 * recovery snapshot are those of a new document that was not saved yet. Users
 * are not told of that path: doc_path() says "". */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

#define PREFIX "unsav"
#define PREFIX_LEN 5
#define NUMBERED (PREFIX_LEN + 2)   /* and two digits */

/* The number in the name of such a document, 0: it is none. */
static int number_of(const char *name)
{
    int n;

    if (gus_strnicmp(name, PREFIX, PREFIX_LEN) != 0 ||
        !gus_isdigit((u8)name[PREFIX_LEN]) ||
        !gus_isdigit((u8)name[PREFIX_LEN + 1]) || name[NUMBERED] != '.')
        return 0;
    n = (name[PREFIX_LEN] - '0') * 10 + name[PREFIX_LEN + 1] - '0';
    return n <= DOC_UNSAVED_MAX ? n : 0;
}

int doc_unsaved_path(char *buf, u16 size, const char *name)
{
    char dir[GUS_PATH_MAX];
    int rc = os_dir_config(dir, sizeof dir);

    return rc == GE_OK ? os_path_join(buf, size, dir, name) : rc;
}

int doc_is_stray(const char *path)
{
    char buf[GUS_PATH_MAX], own[GUS_PATH_MAX], abs[GUS_PATH_MAX];
    const char *base = os_path_base(path);

    /* The settings directory is as HOME says, perhaps with "/" at the end. */
    return number_of(base) != 0 &&
           doc_unsaved_path(buf, sizeof buf, base) == GE_OK &&
           os_path_abs(own, sizeof own, buf) == GE_OK &&
           os_path_abs(abs, sizeof abs, path) == GE_OK &&
           (os_names_83() ? gus_stricmp(own, abs) : strcmp(own, abs)) == 0;
}

/* The name of the document that a file of the directory belongs to, "" if that
 * is none of these: .unsav01.gw.gj and .unsav01.gw.gs, UNSAV01.GWJ and so on.
 * Returns its number. */
static int owner_of(char *buf, u16 size, const char *file)
{
    u16 n;
    int no;

    if (!os_names_83() && *file++ != '.')
        return 0;
    no = number_of(file);
    n = (u16)strlen(file);
    if (no == 0 || n >= size || n < NUMBERED + 3)
        return 0;
    strcpy(buf, file);
    if (os_names_83()) {
        buf[n - 1] = '\0';
        return no;
    }
    /* Up to the second dot. */
    for (n = NUMBERED + 1; buf[n] && buf[n] != '.'; n++)
        ;
    buf[n] = '\0';
    return no;
}

/* ---- what is there ---- */

/* Names of these documents, by number; "" if there is nothing of one. */
typedef char Names[DOC_UNSAVED_MAX][DOC_UNSAVED_NAME];

static int read_names(Names names)
{
    char dir[GUS_PATH_MAX], name[DOC_UNSAVED_NAME + 8];
    OsDirEnt e;
    OsDir od;
    int no, rc = os_dir_config(dir, sizeof dir);

    memset(names, 0, sizeof(Names));
    if (rc == GE_OK)
        rc = os_opendir(&od, dir);
    if (rc != GE_OK)
        return rc;
    while (os_readdir_quick(&od, &e) == GE_OK) {
        no = e.is_dir ? 0 : owner_of(name, sizeof name, e.name);
        if (no > 0)
            gus_strlcpy(names[no - 1], name, DOC_UNSAVED_NAME);
    }
    os_closedir(&od);
    return GE_OK;
}

/* Reads the journal f: 1 if the document can be had again from it, 0 if not,
 * GE_* if that cannot be told now. u NULL: that is all that is asked. */
static int worth(OsFile f, DocUnsaved *u)
{
    i32 end = os_seek(f, 0, OS_SEEK_END);
    int made = 0, base = 0, good, rc;
    JrReader jr;
    JrState st;
    JrEntry e;
    JrHead h;
    u32 ops = 0;

    if (end < 0)
        return (int)end;
    rc = jr_rd_open(&jr, f, 0, (u32)end);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &h);
    if (rc != GE_OK)
        return rc == GE_FORMAT ? 0 : rc;    /* perhaps of a newer GUS */
    do {
        good = made ? base : ops > 0;
        rc = good && u == NULL ? GE_EOF : jr_skim(&jr, doc_opbuf, &e);
        if (rc != GE_OK)
            break;
        if (e.kind == JR_OP)
            ops++;
        else if (e.kind == JR_SNAPSHOT && jr_get_state(&e, &st))
            made = st.id.size == MADE_SIZE;
        else if (e.kind == JR_RECOVER)
            base = 1;
    } while (1);
    if (rc == GE_IO)
        return rc;
    if (u != NULL)
        u->ops = ops;
    return good;
}

/* Looks at the document `name`: 1: it was left, and can be had again; 0: it is
 * in use or cannot be read now; GE_NOTFOUND: there is nothing in it. */
static int look(const char *name, DocUnsaved *u)
{
    char path[GUS_PATH_MAX], jpath[GUS_PATH_MAX];
    DocLockInfo who;
    OsStat st;
    OsFile f;
    int rc = doc_unsaved_path(path, sizeof path, name);

    if (rc == GE_OK)
        rc = os_path_sidecar(jpath, sizeof jpath, path, 'j');
    if (rc != GE_OK)
        return 0;
    rc = doc_lock_query(path, &who);
    if (rc != GE_NOTFOUND && !(rc == GE_OK && who.stale))
        return 0;
    f = os_open(jpath, OS_RD);
    if (f < 0)
        return f == GE_NOTFOUND ? f : 0;
    rc = worth(f, u);
    os_close(f);
    if (rc == 1 && u != NULL) {
        gus_strlcpy(u->name, name, sizeof u->name);
        u->time = os_stat(jpath, &st) == GE_OK ? st.mtime : 0;
    }
    return rc == 0 ? GE_NOTFOUND : rc == 1;
}

/* Removes what belongs to a journal besides it. */
static void drop_beside(const char *jpath)
{
    char buf[GUS_PATH_MAX];

    if (jr_alt_path(buf, sizeof buf, jpath, 's') == GE_OK)
        os_remove(buf);
    if (jr_alt_path(buf, sizeof buf, jpath, 'o') == GE_OK)
        os_remove(buf);
}

int doc_unsaved_drop(const char *name)
{
    LkGot got;
    char path[GUS_PATH_MAX], jpath[GUS_PATH_MAX];
    int rc = number_of(name) != 0 ? doc_unsaved_path(path, sizeof path, name)
                                  : GE_RANGE;

    if (rc == GE_OK)
        rc = os_path_sidecar(jpath, sizeof jpath, path, 'j');
    /* Nobody else may have it, nor get it meanwhile. */
    if (rc == GE_OK)
        rc = lk_take(path, jpath, "", NULL, &got);
    if (rc != GE_OK)
        return rc;
    drop_beside(jpath);
    if (got.f >= 0)
        rc = os_close_remove(got.f, jpath);
    else
        rc = os_remove(jpath);
    lk_release(path, got.info.time);
    return rc == GE_NOTFOUND ? GE_OK : rc;
}

int doc_unsaved_list(DocUnsaved *list, int max)
{
    Names names;
    DocUnsaved u;
    int i, k, n = 0, rc;

    if (read_names(names) != GE_OK || doc_bufs_get() != GE_OK)
        return 0;
    for (i = 0; i < DOC_UNSAVED_MAX; i++) {
        if (names[i][0] == '\0')
            continue;
        rc = look(names[i], list != NULL ? &u : NULL);
        if (rc == GE_NOTFOUND)
            (void)doc_unsaved_drop(names[i]);
        if (rc != 1)
            continue;
        if (list == NULL) {
            n++;
            continue;
        }
        /* The newest first. */
        for (k = n; k > 0 && list[k - 1].time < u.time; k--)
            if (k < max)
                list[k] = list[k - 1];
        if (k < max)
            list[k] = u;
        if (n < max)
            n++;
    }
    doc_bufs_put();
    return n;
}

/* ---- a new one ---- */

/* Removes the oldest document that was left, for its number: there are
 * DOC_UNSAVED_MAX. Returns the number, 0 if all are in use. */
static int drop_oldest(Names names)
{
    DocUnsaved u;
    u32 oldest = 0;
    int i, no = 0;

    for (i = 0; i < DOC_UNSAVED_MAX; i++)
        if (names[i][0] != '\0' && look(names[i], &u) == 1 &&
            (no == 0 || u.time < oldest)) {
            no = i + 1;
            oldest = u.time;
        }
    return no != 0 && doc_unsaved_drop(names[no - 1]) == GE_OK ? no : 0;
}

/* Takes the number no for d. GE_EXISTS: another session was quicker. */
static int take(Doc *d, int no)
{
    LkGot got;
    char name[DOC_UNSAVED_NAME];
    OsStat st;
    int rc;

    gus_fmt(name, sizeof name, PREFIX "%02d.%s", no, d->type->ext);
    /* Nobody else is to read it; the group is that of the directory. */
    rc = os_dir_config(d->path, sizeof d->path);
    if (rc == GE_OK)
        rc = os_stat(d->path, &st);
    st.perm = 0600;
    if (rc == GE_OK)
        rc = doc_unsaved_path(d->path, sizeof d->path, name);
    if (rc == GE_OK)
        rc = os_path_sidecar(d->jpath, sizeof d->jpath, d->path, 'j');
    if (rc == GE_OK)
        rc = lk_take(d->path, d->jpath, d->type->name, &st, &got);
    if (rc != GE_OK)
        return rc == GE_LOCKED ? GE_EXISTS : rc;
    if (got.f >= 0 ? !got.empty : os_stat(d->jpath, &st) == GE_OK) {
        lk_undo(d->path, d->jpath, &got);
        return GE_EXISTS;
    }
    drop_beside(d->jpath);
    doc_set_locked(d, &got);
    d->j.f = got.f;
    d->j.size = got.size;
    d->later = 1;
    return GE_OK;
}

int doc_stray_begin(Doc *d)
{
    Names names;
    int no, rc = read_names(names);

    for (no = 1; no <= DOC_UNSAVED_MAX && rc == GE_OK; no++) {
        if (names[no - 1][0] != '\0')
            continue;
        rc = take(d, no);
        if (rc == GE_OK)
            break;
        if (rc == GE_EXISTS)
            rc = GE_OK;
    }
    if (rc == GE_OK && no > DOC_UNSAVED_MAX) {
        no = drop_oldest(names);
        rc = no != 0 ? take(d, no) : GE_EXISTS;
    }
    if (rc != GE_OK) {
        d->path[0] = '\0';
        return rc;
    }
    d->stray = d->nofile = 1;
    if (d->made)
        d->file.size = MADE_SIZE;
    return GE_OK;
}
