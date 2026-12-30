/* docmend.c -- documents whose file is not what was saved last: after a crash
 * between the two stages of a save, after a power failure while DOS replaced
 * the file, or because another session is about to write it. For all who read
 * or copy files themselves. Formats: docs/formats/gj.md. */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

#define TYPES 8

static const DocType *types[TYPES];
static void (*more_types)(void);

void doc_types_set(void (*fn)(void))
{
    more_types = fn;
}

void doc_type_add(const DocType *type)
{
    int i;

    for (i = 0; i < TYPES; i++) {
        if (types[i] == type)
            return;
        if (types[i] == NULL) {
            types[i] = type;
            return;
        }
    }
}

static const DocType *known_type(const char *name)
{
    int i;

    for (i = 0; i < TYPES && types[i] != NULL; i++)
        if (strcmp(types[i]->name, name) == 0)
            return types[i];
    return NULL;
}

static const DocType *find_type(const char *name)
{
    const DocType *t = known_type(name);

    if (t != NULL || more_types == NULL)
        return t;
    more_types();
    return known_type(name);
}

/* ---- what the journal says ---- */

typedef struct Points {
    char type[JR_NAME_MAX];
    FileId last, prev;      /* the files that SNAPSHOTs described last */
    u8 n;                   /* how many of these there are, at most 2 */
    u8 pending;             /* the file asked about is not complete */
    char temp, back;        /* the letters of the last POINT, or 0 */
} Points;

/* Reads the SNAPSHOTs and POINTs of the journal at jpath. id: the document's
 * file, or NULL. GE_NOTFOUND: there is no journal of this type (NULL: any). */
static int read_points(const char *jpath, const char *type, const FileId *id,
                       Points *p)
{
    OsFile f = os_open(jpath, OS_RD);
    JrReader jr;
    JrEntry e;
    JrHead head;
    JrState st;
    i32 end;
    int rc;

    memset(p, 0, sizeof *p);
    if (f < 0)
        return f;
    end = os_seek(f, 0, OS_SEEK_END);
    rc = end < 0 ? (int)end : jr_rd_open(&jr, f, 0, (u32)end);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &head);
    if (rc == GE_OK) {
        strcpy(p->type, head.type);
        if (type != NULL && strcmp(type, head.type) != 0)
            rc = GE_NOTFOUND;
    } else if (rc != GE_IO) {
        rc = GE_NOTFOUND;
    }
    if (rc != GE_OK) {
        os_close(f);
        return rc;
    }
    while (rc == GE_OK && (rc = jr_skim(&jr, doc_opbuf, &e)) == GE_OK) {
        if (e.kind == JR_POINT) {
            p->pending = 1;
            p->temp = p->back = 0;
            if (e.n >= 2) {
                p->temp = (char)e.data[0];
                p->back = (char)e.data[1];
            }
        } else if (e.kind == JR_SNAPSHOT && jr_get_state(&e, &st)) {
            if (p->n == 0 || !doc_same_file(&p->last, &st.id)) {
                p->prev = p->last;
                p->last = st.id;
                if (p->n < 2)
                    p->n++;
            }
            if (id != NULL && doc_same_file(id, &st.id))
                p->pending = 0;
        }
    }
    os_close(f);
    return rc == GE_IO ? rc : GE_OK;
}

/* Whether another session has the document open; our own do not count. */
static int held_elsewhere(const char *path)
{
    DocLockInfo info;

    return doc_lock_query(path, &info) == GE_OK && !info.stale;
}

/* The open document that has the lock of path, or NULL. */
static Doc *find_open(const char *path, const char *jpath)
{
    Doc *d;

    for (d = doc_list; d != NULL; d = d->next)
        if (d->locked && lk_held(d, path, jpath))
            return d;
    return NULL;
}

/* ---- DOS: a document without its file ---- */

/* The companion with this letter, if it is a file like id. */
static int is_like(char *buf, u16 size, const char *path, const char *jpath,
                   char letter, const FileId *id)
{
    FileId is;
    OsStat st;

    return letter != 0 &&
           jr_alt_path(buf, size, jpath, letter) == GE_OK &&
           gus_stricmp(buf, path) != 0 && os_stat(buf, &st) == GE_OK &&
           !st.is_dir && st.size == id->size &&
           doc_file_id(buf, &is) == GE_OK && doc_same_file(&is, id);
}

/* Whether the old file is there under the name that the last POINT gives: that
 * was free then, and the contents are those before it. */
static int has_back(char *buf, u16 size, const char *path, const char *jpath,
                    const Points *p)
{
    return p->n == 2 && is_like(buf, size, path, jpath, p->back, &p->prev);
}

static int mend(const char *path, const char *jpath, const char *type,
                int strict)
{
    char old[GUS_PATH_MAX], tmp[GUS_PATH_MAX];
    const char *s = os_names_83() ? DOC_TEMPS "B" : "t";
    Points p;
    int back, found;

    if (read_points(jpath, type, NULL, &p) != GE_OK || p.n == 0 ||
        held_elsewhere(path))
        return 0;
    back = has_back(old, sizeof old, path, jpath, &p);
    if (strict && !back)
        return 0;
    found = is_like(tmp, sizeof tmp, path, jpath, p.temp, &p.last);
    /* A journal of an older version, or of a file that was replaced by "Save
     * As", does not name the letters. */
    for (; !found && !strict && *s; s++)
        found = is_like(tmp, sizeof tmp, path, jpath, *s, &p.last);
    if (found && os_rename(tmp, path) == GE_OK) {
        if (back)
            os_remove(old);
        return 1;
    }
    /* The new file did not reach the disk: with the old one the journal has
     * all that was saved. */
    return back && os_rename(old, path) == GE_OK;
}

int doc_mend(const char *path, const char *jpath, const char *type,
             int strict)
{
    int rc;

    if (doc_bufs_get() != GE_OK)
        return 0;
    rc = mend(path, jpath, type, strict);
    doc_bufs_put();
    return rc;
}

void doc_tidy(const char *path, const char *jpath, const FileId *id)
{
    char old[GUS_PATH_MAX];
    Points p;
    OsStat st;

    /* Without a file that has the first of these letters none has another. */
    if (jr_alt_path(old, sizeof old, jpath, DOC_BACKS[0]) == GE_OK &&
        os_stat(old, &st) == GE_OK &&
        read_points(jpath, NULL, NULL, &p) == GE_OK && p.n == 2 &&
        doc_same_file(&p.last, id) &&
        has_back(old, sizeof old, path, jpath, &p))
        os_remove(old);
}

int doc_mend_beside(const char *path)
{
    char jpath[GUS_PATH_MAX], doc[GUS_PATH_MAX];
    const char *ext = os_path_ext(path);
    const DocType *t;
    Points p;
    OsStat st;
    u16 n = (u16)strlen(path);
    int rc;

    if (!os_names_83() || strlen(ext) != 3 || n >= sizeof doc ||
        strchr(DOC_BACKS, gus_toupper((u8)ext[2])) == NULL ||
        jr_alt_path(jpath, sizeof jpath, path, 'j') != GE_OK ||
        os_stat(jpath, &st) != GE_OK || doc_bufs_get() != GE_OK)
        return 0;
    rc = read_points(jpath, NULL, NULL, &p);
    doc_bufs_put();
    if (rc != GE_OK)
        return 0;
    /* Its extension: that of the type, or the two letters that are left. */
    strcpy(doc, path);
    doc[n - 1] = '\0';
    t = find_type(p.type);
    if (t != NULL && gus_strnicmp(t->ext, ext, 2) == 0)
        gus_strlcpy(doc + n - 3, t->ext, (u16)(sizeof doc - n + 3));
    return os_stat(doc, &st) == GE_NOTFOUND &&
           doc_mend(doc, jpath, NULL, 1);
}

/* ---- a file that is older than the document ---- */

/* As doc_check, for a document that is not open here and has a journal; the
 * type's name is left in type[JR_NAME_MAX]. */
static int check(const char *path, const char *jpath, char *type)
{
    char tmp[GUS_PATH_MAX];
    OsFile f = os_open(jpath, OS_RD);
    JrEntry e;
    JrState js;
    OsStat st;
    FileId id;
    Points p;
    i32 end;
    int rc, clean;

    if (f < 0)
        return f == GE_NOTFOUND ? GE_OK : f;
    end = os_seek(f, 0, OS_SEEK_END);
    clean = end <= 0 || (jr_tail(f, (u32)end, &e, &js) &&
                         os_stat(path, &st) == GE_OK && st.size == js.id.size);
    os_close(f);
    /* The size alone does not tell a new file that still waits for its name
     * from the old one, but then there is a temporary file. */
    if (clean && jr_alt_path(tmp, sizeof tmp, jpath, 't') == GE_OK &&
        os_stat(tmp, &st) != GE_OK)
        return GE_OK;
    /* Without a save point there is no need to read the file. */
    rc = read_points(jpath, NULL, NULL, &p);
    if (rc == GE_OK && p.pending && p.n > 0) {
        rc = doc_file_id(path, &id);
        if (rc == GE_OK)
            rc = read_points(jpath, NULL, &id, &p);
    } else if (rc == GE_OK) {
        p.pending = 0;
    }
    if (rc != GE_OK)
        return rc == GE_NOTFOUND ? GE_OK : rc;
    strcpy(type, p.type);
    if (!p.pending)
        return GE_OK;
    return held_elsewhere(path) ? GE_LOCKED : GE_BUSY;
}

/* The same with the files looked for. *d: the document, if it is open here. */
static int look(const char *path, char *jpath, char *type, Doc **d)
{
    OsStat st;
    int rc;

    *d = NULL;
    type[0] = '\0';
    if (os_path_sidecar(jpath, GUS_PATH_MAX, path, 'j') != GE_OK)
        return GE_OK;               /* then it has no journal either */
    *d = find_open(path, jpath);
    if (*d != NULL || os_stat(jpath, &st) != GE_OK ||
        os_stat(path, &st) != GE_OK || st.is_dir)
        return GE_OK;
    rc = doc_bufs_get();
    if (rc != GE_OK)
        return rc;
    rc = check(path, jpath, type);
    doc_bufs_put();
    return rc;
}

/* DOS: the document has no file, as its replacement was cut in between. */
static int half_replaced(const char *path, const char *jpath)
{
    char old[GUS_PATH_MAX];
    Points p;
    OsStat st;
    int rc;

    if (!os_names_83() || os_stat(path, &st) != GE_NOTFOUND ||
        os_stat(jpath, &st) != GE_OK || doc_bufs_get() != GE_OK)
        return 0;
    rc = read_points(jpath, NULL, NULL, &p) == GE_OK &&
         has_back(old, sizeof old, path, jpath, &p) && !held_elsewhere(path);
    doc_bufs_put();
    return rc;
}

int doc_check(const char *path)
{
    char jpath[GUS_PATH_MAX], type[JR_NAME_MAX];
    Doc *d;
    int rc = look(path, jpath, type, &d);

    if (d != NULL)
        return GE_OK;
    return rc == GE_OK && half_replaced(path, jpath) ? GE_BUSY : rc;
}

/* The document that doc_settle_slice works on. */
static Doc *settling;

/* Finds the document at path if it is open here, or opens it if its file has
 * to be completed, and sets *mine. GE_OK and NULL: there is nothing to do. */
static int open_left(const char *path, Doc **d, int *mine)
{
    char jpath[GUS_PATH_MAX], type[JR_NAME_MAX];
    DocOpenInfo info;
    const DocType *t;
    OsStat st;
    int rc;

    *mine = 0;
    if (os_names_83() &&
        os_path_sidecar(jpath, sizeof jpath, path, 'j') == GE_OK &&
        os_stat(path, &st) == GE_NOTFOUND &&
        os_stat(jpath, &st) == GE_OK)
        (void)doc_mend(path, jpath, NULL, 1);
    rc = look(path, jpath, type, d);
    if (*d != NULL)
        return GE_OK;
    if (rc != GE_BUSY)
        return rc;
    t = find_type(type);
    if (t == NULL)
        return GE_BUSY;
    rc = doc_open(d, t, path, 0, &info);
    *mine = rc == GE_OK;
    if (rc != GE_OK || !info.read_only)
        return rc;
    doc_close(*d);
    *d = NULL;
    return info.locked_by_other ? GE_LOCKED : GE_PERM;
}

int doc_settle(const char *path)
{
    Doc *d;
    int rc, mine;

    if (doc_busy)
        return GE_BUSY;
    doc_settle_yield(path);
    rc = open_left(path, &d, &mine);
    if (rc != GE_OK || d == NULL)
        return rc;
    rc = doc_finish(d);
    if (mine)
        doc_close(d);
    return rc;
}

/* Writes the document, as it was saved last, to a new file that only those may
 * read who may read path. */
static int write_copy(const char *path, const DocType *t, char *buf, u16 size)
{
    void *model;
    u8 *io;
    IoWr w;
    OsFile f;
    int rc = doc_read(&model, t, path), rc2;

    if (rc != GE_OK)
        return rc;
    io = (u8 *)mem_palloc(4096);
    rc = io != NULL ? os_tmp_name(buf, size) : GE_NOMEM;
    f = rc == GE_OK ? os_open(buf, OS_WR | OS_CREATE | OS_EXCL) : rc;
    if (f >= 0) {
        (void)os_copy_mode(path, buf);
        io_wr_file(&w, f, io, 4096);
        rc = t->save(model, &w, os_names_83());
        rc2 = io_flush(&w);
        if (rc == GE_OK)
            rc = rc2;
        rc2 = os_close(f);
        if (rc == GE_OK)
            rc = rc2;
        if (rc != GE_OK)
            os_remove(buf);
    } else {
        rc = f;
    }
    mem_pfree(io);
    t->destroy(model);
    return rc;
}

int doc_as_saved(const char *path, char *buf, u16 size)
{
    char jpath[GUS_PATH_MAX], type[JR_NAME_MAX];
    const DocType *t;
    Doc *d;
    int rc = doc_settle(path);

    if (rc == GE_OK || rc == GE_NOMEM)
        return rc;
    if (look(path, jpath, type, &d) == GE_OK && d == NULL)
        return 0;                       /* completed meanwhile */
    t = d != NULL ? d->type : find_type(type);
    if (t == NULL)
        return GE_BUSY;
    rc = write_copy(path, t, buf, size);
    return rc == GE_OK ? 1 : rc;
}

void doc_settle_stop(void)
{
    Doc *d = settling;

    settling = NULL;
    doc_close(d);
}

void doc_settle_yield(const char *path)
{
    if (settling != NULL &&
        (os_names_83() ? gus_stricmp(settling->path, path)
                       : strcmp(settling->path, path)) == 0)
        doc_settle_stop();
}

int doc_settle_slice(const char *path)
{
    int rc, more, mine;
    Doc *d;

    if (doc_busy)
        return GE_BUSY;
    if (settling == NULL) {
        rc = open_left(path, &d, &mine);
        if (rc != GE_OK || !mine)       /* its window completes it */
            return rc == GE_BUSY ? GE_UNSUPPORTED : rc;
        settling = d;
        return 1;
    }
    doc_tick(settling, os_ticks());
    more = doc_idle(settling);
    if (doc_saving(settling) && doc_save_error(settling) == GE_OK)
        return more ? 1 : GE_BUSY;
    rc = doc_save_error(settling);
    doc_settle_stop();
    return rc;
}
