/* gusdoc.c -- the document service, local back end. See gusdoc.h for the
 * contract and docs/formats/gj.md for the journal's life cycle.
 *
 * Everything is single-threaded, so the operation buffers are shared by all
 * documents. While an operation is being applied and its listeners run they
 * are in use: a listener that calls doc_open, doc_apply, doc_undo, doc_redo
 * or a save, on any document, gets GE_BUSY. It must not close a document. */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

#define TICK_MS 900         /* between looks at the wall clock */
/* When doc_tick writes the journal. Forcing it to disk takes about 100 ms on
 * the 68010, so it waits for a pause in the typing, within reason. */
#define WRITE_MS 1000       /* age of the oldest entry in the buffer */
#define PAUSE_MS 500        /* without a new entry: the user paused */
#define SYNC_MS 5000        /* age of the oldest entry not on disk */
#define UNDO_SPARE 32       /* room doc_tick keeps free in the undo index */
#define NAME_TYPES 4        /* document types with names */
#define BIG_IO 24576U       /* a multiple of the disk's blocks of 8 KB */
#define RING 64             /* operations of a step collected without a block */

Doc *doc_list;
union DocIo doc_io;
u8 doc_opbuf[JR_BODY_MAX];          /* an entry read back, or an inverse */
u8 doc_opfull[DOC_OP_MAX];          /* the full operation being applied */
#define opfull doc_opfull
static u8 busy;

/* ---- undo index ---- */

/* The saved state can no longer be reached by undo or redo. */
static void lose_saved_state(Doc *d)
{
    d->save_pos = POS_NONE;
}

/* Forgets the oldest half of the undo steps. */
static void undo_drop(Doc *d)
{
    u16 k = (u16)GUS_MIN(d->undo_count / 2, d->undo_pos);
    u32 *idx = (u32 *)mem_lock(d->undo);

    memmove(idx, idx + k, (u16)((d->undo_count - k) * 4U));
    mem_unlock(d->undo);
    d->undo_count = (u16)(d->undo_count - k);
    d->undo_pos = (u16)(d->undo_pos - k);
    if (d->save_pos != POS_NONE)
        d->save_pos = d->save_pos < k ? POS_NONE : (u16)(d->save_pos - k);
}

/* Makes room for some more steps: a bigger block, else by forgetting. */
static void undo_reserve(Doc *d, u16 room)
{
    u16 cap;

    if (d->undo == 0 || d->undo_count + room <= d->undo_cap)
        return;
    cap = (u16)GUS_MIN((u16)(d->undo_cap * 2), UNDO_MAX);
    if (cap > d->undo_cap && mem_resize(d->undo, (u16)(cap * 4)) == GE_OK)
        d->undo_cap = cap;
    else
        undo_drop(d);
}

/* Records a new step that starts at journal offset off. */
static void undo_push(Doc *d, u32 off)
{
    u32 *idx;

    if (d->save_pos != POS_NONE && d->save_pos > d->undo_pos)
        lose_saved_state(d);
    d->undo_count = d->undo_pos;            /* clears the redo list */
    undo_reserve(d, 1);
    idx = (u32 *)mem_lock(d->undo);
    idx[d->undo_pos] = off;
    mem_unlock(d->undo);
    d->undo_count = ++d->undo_pos;
}

static u32 undo_get(const Doc *d, u16 i)
{
    u32 off = ((u32 *)mem_lock(d->undo))[i];

    mem_unlock(d->undo);
    return off;
}

static void undo_clear(Doc *d)
{
    d->undo_pos = d->undo_count = 0;
    lose_saved_state(d);
}

static int undo_init(Doc *d)
{
    if (d->undo != 0)
        return GE_OK;
    d->undo = mem_alloc(UNDO_MIN * 4);
    d->undo_cap = UNDO_MIN;
    return d->undo != 0 ? GE_OK : GE_NOMEM;
}

/* ---- document file ---- */

int doc_same_file(const FileId *x, const FileId *y)
{
    return x->size == y->size && x->a == y->a && x->b == y->b;
}

/* Writes the model to an open file; describes what was written. */
static int write_model(Doc *d, OsFile f, FileId *id)
{
    IoWr w;
    int rc, rc2;

    io_wr_file(&w, f, doc_iobuf, sizeof doc_iobuf);
    io_wr_sum(&w, 1);
    rc = d->type->save(d->model, &w, os_names_83());
    io_wr_sum(&w, 0);
    rc2 = io_flush(&w);
    if (rc == GE_OK)
        rc = rc2;
    id->size = io_wr_tell(&w);
    id->a = w.sum.a;
    id->b = w.sum.b;
    return rc;
}

/* Replaces the file at path by the model, through a temporary file beside
 * the journal jpath. The new file gets the permissions of the file `like`,
 * if there is one. */
static int write_file(Doc *d, const char *path, const char *jpath,
                      const char *like, FileId *id)
{
    char tmp[GUS_PATH_MAX];
    OsStat st;
    OsFile f;
    int rc, rc2;

    rc = jr_alt_path(tmp, sizeof tmp, jpath, 't');
    /* On DOS the temporary file of NOTES.TXT would be NOTES.TXT. */
    if (rc == GE_OK && os_names_83() &&
        (gus_stricmp(tmp, path) == 0 || gus_stricmp(tmp, like) == 0))
        rc = jr_alt_path(tmp, sizeof tmp, jpath, '$');
    if (rc != GE_OK)
        return rc;
    if (d->type->set_rev != NULL)
        d->type->set_rev(d->model, d->rev);
    f = os_open(tmp, OS_RDWR | OS_CREATE | OS_TRUNC);
    if (f < 0)
        return f;
    /* Before the first byte is in it: the document may be private. A file
     * system without permissions is no reason not to save. */
    (void)os_copy_mode(like, tmp);
    rc = write_model(d, f, id);
    if (rc == GE_OK)
        rc = os_sync(f);
    rc2 = os_close(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc == GE_OK) {
        rc = os_rename(tmp, path);
        /* On DOS the old file may be gone already: then the temporary file
         * is the only copy. */
        if (rc != GE_OK && os_stat(path, &st) == GE_NOTFOUND)
            return rc;
    }
    if (rc != GE_OK)
        os_remove(tmp);
    return rc;
}

/* ---- journal of a document ---- */

static u32 journal_end(const Doc *d)
{
    return d->j.size + d->j.len;
}

static int put_author(Doc *d, u32 index)
{
    char name[32];
    u8 b[5 + 1 + sizeof name];
    u16 n, len;
    int rc;

    if (os_user_name(name, sizeof name) == GE_TOOBIG)
        name[sizeof name - 1] = '\0';
    len = (u16)strlen(name);
    n = (u16)gus_vput(b, index);
    b[n++] = (u8)len;
    memcpy(b + n, name, len);
    rc = jr_append(&d->j, JR_AUTHOR, 0, d->rev, d->clock, index, b,
                   (u16)(n + len));
    if (rc == GE_OK)
        d->author = index;
    return rc;
}

static int put_id(Doc *d, int kind, const FileId *id)
{
    u8 b[JR_ID];

    gus_put32(b, id->size);
    gus_put32(b + 4, id->a);
    gus_put32(b + 8, id->b);
    d->names_done = 0;
    return jr_append(&d->j, kind, 0, d->rev, d->clock, d->author, b, JR_ID);
}

void doc_get_id(const JrEntry *e, FileId *id)
{
    id->size = gus_get32(e->data);
    id->a = gus_get32(e->data + 4);
    id->b = gus_get32(e->data + 8);
}

/* Notes that the file on disk now is the current revision. */
static int put_snapshot(Doc *d, const FileId *id)
{
    int rc = put_id(d, JR_SNAPSHOT, id);

    if (rc == GE_OK) {
        d->snap_end = journal_end(d);
        d->ops_since = d->side_ops = 0;
    }
    return rc;
}

/* ---- recovery snapshots ----
 * After many unsaved operations the whole model goes to a file beside the
 * journal, so that recovery replays only what came later. The user's file is
 * not touched: saving is his decision. */

/* Path of the recovery snapshot. On DOS the name may belong to a file of the
 * user, even to the document itself: GE_EXISTS, and there is none. */
static int side_path(const Doc *d, char *buf, u16 size)
{
    OsStat st;
    int rc = jr_alt_path(buf, size, d->jpath, 's');

    if (rc == GE_OK && os_names_83() &&
        (gus_stricmp(buf, d->path) == 0 ||
         (!d->side && os_stat(buf, &st) != GE_NOTFOUND)))
        rc = GE_EXISTS;
    return rc;
}

static void drop_side(Doc *d)
{
    char path[GUS_PATH_MAX];

    if (d->side && side_path(d, path, sizeof path) == GE_OK)
        os_remove(path);
    d->side = 0;
}

/* Writes a recovery snapshot and its journal entry. This blocks for 2 s for
 * 100 KB on the 68010, which is why it waits for a pause. The file is written
 * over the last one and not forced to disk: if a crash leaves it incomplete,
 * its checksum tells, and the operations are all in the journal still. */
static void write_side(Doc *d)
{
    char path[GUS_PATH_MAX];
    FileId id;
    OsFile f;
    int rc, rc2;

    d->side_ops = d->ops_since;         /* on an error: not at every tick */
    if (side_path(d, path, sizeof path) != GE_OK)
        return;
    if (d->type->set_rev != NULL)
        d->type->set_rev(d->model, d->rev);
    f = os_open(path, OS_RDWR | OS_CREATE);
    if (f < 0)
        return;
    d->side = 1;
    (void)os_copy_mode(d->path, path);  /* as in write_file */
    rc = write_model(d, f, &id);
    if (rc == GE_OK)
        rc = os_truncate(f, id.size);
    rc2 = os_close(f);
    if (rc != GE_OK || rc2 != GE_OK)
        drop_side(d);
    else if (put_id(d, JR_RECOVER, &id) == GE_OK)
        (void)jr_write(&d->j);
}

/* The entries every journal begins with: who, and which file. */
static int begin_journal(Doc *d)
{
    int rc = put_author(d, 1);

    if (rc == GE_OK)
        rc = put_snapshot(d, &d->file);
    if (rc == GE_OK) {
        d->later = 0;
        d->sess_start = journal_end(d);
    }
    return rc;
}

/* Before the first operation: the first entries of a journal that has none.
 * On DOS the journal itself is made here, or at the first pause if that comes
 * sooner. */
static int need_journal(Doc *d)
{
    int rc = GE_OK, made = d->j.f < 0;

    if (!d->later)
        return GE_OK;
    /* We have the lock, so nobody else can have made one. */
    if (made)
        rc = jr_create(&d->j, d->jpath, d->type->name, OS_EXCL);
    if (rc == GE_OK)
        rc = begin_journal(d);
    if (rc != GE_OK && made)
        jr_drop(&d->j, d->jpath);
    else if (rc != GE_OK)
        d->j.len = 0;
    return rc;
}

/* What reading a whole journal found. */
typedef struct Scan {
    u32 head;           /* length of the header, 0: it is no journal */
    u32 good;           /* end of the last good entry */
    u32 rev;            /* revision there */
    u32 match;          /* end of the last SNAPSHOT of our file, 0: none */
    u32 match_rev;
    u32 ops;            /* OP entries after it */
    u32 side;           /* end of the last RECOVER entry after the last
                         * SNAPSHOT of any file, 0: none */
    u32 side_ops;       /* `ops` there */
    u32 side_rev;
    FileId side_id;     /* the file it describes */
    u32 author;         /* index of the current user, 0: none */
    u32 author_end;
    u32 next_author;
} Scan;

static void scan_author(Scan *s, const JrEntry *e, const char *user)
{
    const u8 *p = e->data, *end = p + e->n;
    u32 index, len;
    int k = gus_vget(p, end, &index);

    p += k;
    if (k == 0 || (k = gus_vget(p, end, &len)) == 0)
        return;
    p += k;
    if (index >= s->next_author)
        s->next_author = index + 1;
    if (len == (u32)(end - p) && len == strlen(user) &&
        memcmp(p, user, (u16)len) == 0) {
        s->author = index;
        s->author_end = e->end;
    }
}

/* Whether a journal of `end` bytes ends with a SNAPSHOT of our file, as
 * every cleanly closed one does. */
static int tail_matches(OsFile f, u32 end, const FileId *id, Scan *s)
{
    /* Bytes of a SNAPSHOT entry: 18 and three varints. */
    enum { SHORTEST = 18 + 3, LONGEST = 18 + 15 };
    u8 tail[LONGEST];
    JrReader jr;
    JrEntry e;
    FileId found;
    u16 n;

    if (end < LONGEST || os_seek(f, (i32)(end - LONGEST), OS_SEEK_SET) < 0 ||
        os_read(f, tail, LONGEST) != LONGEST)
        return 0;
    for (n = SHORTEST; n <= LONGEST; n++) {
        jr_rd_mem(&jr, tail + LONGEST - n, n, end - n);
        if (jr_next(&jr, doc_opbuf, &e) == GE_OK && e.end == end &&
            e.kind == JR_SNAPSHOT && e.n == JR_ID) {
            doc_get_id(&e, &found);
            if (!doc_same_file(&found, id))
                return 0;
            s->good = s->match = end;
            s->rev = s->match_rev = e.rev;
            return 1;
        }
    }
    return 0;
}

/* CRC-32 of a document's file, for journals of version 1. */
static u32 file_crc(const Doc *d)
{
    OsFile f = os_open(d->path, OS_RD);
    u32 crc = 0;
    i16 n;

    if (f < 0)
        return 0;
    while ((n = os_read(f, doc_opbuf, sizeof doc_opbuf)) > 0)
        crc = gus_crc32(crc, doc_opbuf, (u16)n);
    os_close(f);
    return crc;
}

/* Whether a SNAPSHOT entry describes our file. *crc is the file's CRC-32 if
 * *have is set. */
static int is_ours(const Doc *d, const JrEntry *e, const FileId *id,
                   u32 *crc, int *have)
{
    FileId found;
    u32 want;

    if (e->n == JR_ID) {
        doc_get_id(e, &found);
        return doc_same_file(&found, id);
    }
    if (e->n != JR_ID1 || gus_get32(e->data) != id->size)
        return 0;
    want = gus_get32(e->data + 4);      /* file_crc uses the entry's buffer */
    if (!*have)
        *crc = file_crc(d);
    *have = 1;
    return *crc == want;
}

/* Reads a journal of `end` bytes, looking for the last SNAPSHOT of a file
 * like id. Not finding one, or a file that is no journal of
 * this type, is s->match == 0; the status is for read errors only. */
static int scan_journal(const Doc *d, u32 end, const FileId *id, Scan *s)
{
    char user[32];
    JrHead head;
    OsFile f = d->j.f;
    u32 crc = 0;
    int have = 0;
    JrReader jr;
    JrEntry e;
    u32 start;
    int rc;

    memset(s, 0, sizeof *s);
    s->next_author = 1;
    if (os_user_name(user, sizeof user) == GE_TOOBIG)
        user[sizeof user - 1] = '\0';
    rc = jr_rd_open(&jr, f, 0, end);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &head);
    if (rc == GE_FORMAT || rc == GE_VERSION)
        return GE_OK;
    if (rc != GE_OK)
        return rc;
    s->head = head.len;
    if (strncmp(head.type, d->type->name, JR_NAME_MAX - 1) != 0)
        return GE_OK;
    /* The usual case, a clean end and the user who started the journal,
     * must not cost a walk through years of history. */
    start = head.len;
    if (jr_next(&jr, doc_opbuf, &e) == GE_OK && e.kind == JR_AUTHOR)
        scan_author(s, &e, user);
    if (s->author != 0 && tail_matches(f, end, id, s))
        return GE_OK;
    rc = jr_rd_open(&jr, f, start, end);
    if (rc != GE_OK)
        return rc;
    while ((rc = jr_next(&jr, doc_opbuf, &e)) == GE_OK) {
        s->good = e.end;
        s->rev = e.rev;
        if (e.kind == JR_OP) {
            s->ops++;
        } else if (e.kind == JR_AUTHOR) {
            scan_author(s, &e, user);
        } else if (e.kind == JR_SNAPSHOT) {
            s->side = 0;
            if (is_ours(d, &e, id, &crc, &have)) {
                s->match = e.end;
                s->match_rev = e.rev;
                s->ops = 0;
            }
        } else if (e.kind == JR_RECOVER && e.n == JR_ID) {
            s->side = e.end;
            s->side_ops = s->ops;
            s->side_rev = e.rev;
            doc_get_id(&e, &s->side_id);
        }
    }
    return rc == GE_EOF || rc == GE_FORMAT ? GE_OK : rc;
}

int doc_set_word(Doc *d, const JrEntry *e)
{
    const u8 *p = e->data, *end = p + e->n;
    char name[32];
    u32 i, len;
    int k = gus_vget(p, end, &i);

    p += k;
    if (k == 0 || (k = gus_vget(p, end, &len)) == 0 ||
        len != (u32)(end - p - k) || len >= sizeof name || i > 0x7FFF)
        return GE_FORMAT;
    if (d->names == NULL)
        return GE_OK;
    memcpy(name, p + k, (u16)len);
    name[len] = '\0';
    return d->names->set(d->model, (int)i, name);
}

/* Applies the OP entries of [off, end). On an entry the model refuses,
 * *stop is its offset. */
static int replay(Doc *d, u32 off, u32 end, DocOpenInfo *info, u32 *stop)
{
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_open(&jr, d->j.f, off, end);

    *stop = end;
    while (rc == GE_OK && (rc = jr_next(&jr, doc_opbuf, &e)) == GE_OK) {
        if (e.kind == JR_OP) {
            rc = d->type->apply(d->model, e.data, e.n);
            if (rc != GE_OK) {
                *stop = e.off;
                return rc;
            }
            info->recovered = 1;
            info->recovered_ops++;
            lose_saved_state(d);
        } else if (e.kind == JR_WORD) {
            rc = doc_set_word(d, &e);
            if (rc != GE_OK) {
                *stop = e.off;
                return rc;
            }
        }
        d->rev = e.rev;
    }
    return rc == GE_EOF ? GE_OK : rc;
}

/* A bigger buffer for reading a whole document, if there is memory to spare:
 * each system call costs the 68010 as much as copying 5 KB. On DOS they are
 * cheap and memory is not. Returns NULL for doc_iobuf. (Writing is fastest in
 * pieces of 8 KB.) */
static u8 *big_buffer(void)
{
    return os_names_83() ? NULL : (u8 *)mem_palloc(BIG_IO);
}

int doc_load_model(Doc *d, const char *path, FileId *id)
{
    OsFile f = os_open(path, OS_RD | OS_PLAIN);
    IoRd r;
    u8 *big;
    int rc;

    if (f < 0)
        return f;
    big = big_buffer();
    if (big != NULL)
        io_rd_file(&r, f, big, BIG_IO);
    else
        io_rd_file(&r, f, doc_iobuf, sizeof doc_iobuf);
    r.whole = 1;
    io_rd_sum(&r, id != NULL);
    rc = d->type->load(&d->model, &r);
    if (rc != GE_OK)
        d->model = NULL;
    /* The sum is over the whole file, however far the type has read. */
    while (rc == GE_OK && id != NULL && io_peek(&r) >= 0)
        if (io_read(&r, doc_opbuf, sizeof doc_opbuf) == GE_IO)
            break;
    if (rc == GE_OK)
        rc = io_rd_err(&r);
    if (id != NULL) {
        io_rd_sum(&r, 0);
        id->size = io_rd_tell(&r);
        id->a = r.sum.a;
        id->b = r.sum.b;
    }
    mem_pfree(big);
    os_close(f);
    return rc;
}

static void drop_model(Doc *d)
{
    if (d->model != NULL)
        d->type->destroy(d->model);
    d->model = NULL;
}

/* Replaces the model, which is the document's file, by the recovery snapshot
 * of the scan. There may not be memory for both. If the snapshot is not what
 * the journal says, the file is read again and *used is 0. */
static int load_side(Doc *d, const Scan *s, int *used)
{
    char path[GUS_PATH_MAX];
    FileId id;

    *used = 0;
    if (side_path(d, path, sizeof path) != GE_OK)
        return GE_OK;
    drop_model(d);
    if (doc_load_model(d, path, &id) == GE_OK && doc_same_file(&id, &s->side_id)) {
        *used = 1;
        lose_saved_state(d);
        return GE_OK;
    }
    drop_model(d);
    return d->nofile ? d->type->create(&d->model)
                     : doc_load_model(d, d->path, NULL);
}

/* The journal does not belong to the file: keeps a copy under another name
 * and starts again in the same file, whose lock is that of the document. */
static int set_aside(Doc *d, u32 size, const DocLockInfo *me)
{
    int rc = jr_keep_aside(&d->j, size, d->jpath);

    if (rc == GE_OK)
        rc = jr_restart(&d->j, d->type->name, me);
    if (rc == GE_OK)
        d->later = 1;
    return rc;
}

/* Continues the journal that is open in d->j.f, whose scan matched the
 * file: recovers unsaved work, cuts what is torn or unwanted. */
static int resume_journal(Doc *d, const Scan *s, u32 filesize, int norecover,
                          DocOpenInfo *info)
{
    u32 cut = s->good, from = s->match, skipped = 0, stop;
    int rc = GE_OK, used = 0;

    d->snap_end = s->match;
    d->rev = s->rev;
    /* On Unix nobody else uses the name; a crash can have left the file
     * without its entry. */
    d->side = s->side != 0 || (s->ops > 0 && !os_names_83());
    if (s->ops > 0) {
        d->rev = s->match_rev;
        if (norecover) {
            cut = s->match;
            drop_side(d);
        } else {
            if (s->side != 0)
                rc = load_side(d, s, &used);
            if (rc != GE_OK)
                return rc;
            if (used) {
                info->recovered = 1;
                from = s->side;
                skipped = s->side_ops;
                d->rev = s->side_rev;
            }
            rc = replay(d, from, cut, info, &stop);
            if (rc != GE_OK && (rc == GE_NOMEM || stop == cut))
                return rc;
            if (rc != GE_OK) {
                /* An operation that does not fit the model. What came
                 * before it is kept; the whole journal stays aside. */
                cut = stop;
                info->journal_dropped = 1;
                rc = GE_OK;
            }
        }
    }
    if (cut < filesize) {
        if (info->journal_dropped)
            rc = jr_keep_aside(&d->j, filesize, d->jpath);
        if (rc == GE_OK)
            rc = jr_cut(&d->j, cut);
        if (rc != GE_OK)
            return rc;
    }
    d->j.size = cut;
    d->ops_since = skipped + info->recovered_ops;
    d->side_ops = skipped;
    if (s->author != 0 && s->author_end <= cut)
        d->author = s->author;
    else
        rc = put_author(d, s->next_author);
    return rc;
}

/* Reads the journal of a locked document whose file is `file`. */
static int attach_journal(Doc *d, int flags, DocOpenInfo *info)
{
    Scan s;
    i32 end;
    int rc;

    if (d->later)
        return GE_OK;
    if (d->j.f < 0) {
        /* DOS: the lock did not open it. */
        d->j.f = os_open(d->jpath, OS_RDWR);
        if (d->j.f == GE_NOTFOUND) {
            d->j.f = -1;
            d->later = 1;
            return GE_OK;
        }
        if (d->j.f < 0)
            return d->j.f;
        end = os_seek(d->j.f, 0, OS_SEEK_END);
        if (end < 0)
            return (int)end;
        d->j.size = (u32)end;
    }
    end = (i32)d->j.size;
    if (end == 0) {
        /* DOS: nothing was written before a crash. */
        jr_drop(&d->j, d->jpath);
        d->later = 1;
        return GE_OK;
    }
    rc = scan_journal(d, (u32)end, &d->file, &s);
    if (rc != GE_OK)
        return rc;
    if (s.head == (u32)end) {
        /* DOS: only a header, perhaps of another type. */
        d->later = 1;
        return jr_restart(&d->j, d->type->name, &info->lock);
    }
    if (s.match != 0)
        return resume_journal(d, &s, (u32)end, flags & DOC_NORECOVER, info);
    d->side = s.side != 0;
    drop_side(d);
    rc = set_aside(d, (u32)end, &info->lock);
    if (rc == GE_OK)
        info->journal_dropped = 1;
    return rc;
}

/* Closes a journal. With drop != 0 the entries after the last SNAPSHOT go;
 * else everything is written out for recovery. */
static void finish_journal(Doc *d, int drop)
{
    if (d->j.f < 0)
        return;
    if (d->later || d->path[0] == '\0' || (d->nofile && drop)) {
        /* It has no entries, or there is no document file this could be the
         * history of. */
        drop_side(d);
        jr_drop(&d->j, d->jpath);
        return;
    }
    if (drop)
        drop_side(d);
    if (drop && d->ops_since > 0) {
        if (d->j.size > d->snap_end) {
            /* If it cannot be cut the history goes too: dropped work must
             * not come back at the next opening. */
            if (jr_cut(&d->j, d->snap_end) != GE_OK) {
                jr_drop(&d->j, d->jpath);
                return;
            }
        } else {
            d->j.len = (u16)(d->snap_end - d->j.size);
        }
    }
    /* Nobody is left to tell about an error. */
    if (jr_sync(&d->j) == GE_OK && drop && d->j.size > d->hist_max)
        doc_prune(d);
    jr_close(&d->j);
}

/* ---- opening and closing ---- */

static struct TypeMore {
    const char *type;
    const DocNames *fns;
    DocJoin join;
} type_more[NAME_TYPES + 1];    /* the last one: nothing, for other types */

/* What is known about the document type beyond DocType. */
static struct TypeMore *more_of(const char *type, int add)
{
    int i;

    for (i = 0; i < NAME_TYPES; i++) {
        if (type_more[i].type == NULL && add)
            type_more[i].type = type;
        if (type_more[i].type == NULL)
            break;
        if (strcmp(type_more[i].type, type) == 0)
            return &type_more[i];
    }
    return add ? NULL : &type_more[NAME_TYPES];
}

void doc_type_names(const char *type, const DocNames *fns)
{
    struct TypeMore *t = more_of(type, 1);

    if (t != NULL)
        t->fns = fns;
}

void doc_type_join(const char *type, DocJoin join)
{
    struct TypeMore *t = more_of(type, 1);

    if (t != NULL)
        t->join = join;
}

DocJoin doc_join_of(const DocType *type)
{
    return more_of(type->name, 0)->join;
}

Doc *doc_alloc(const DocType *type)
{
    Doc *d = (Doc *)mem_pcalloc(sizeof *d);

    if (d == NULL)
        return NULL;
    d->type = type;
    d->names = more_of(type->name, 0)->fns;
    d->j.f = -1;
    d->brk = 1;
    d->hist_max = HIST_MAX;
    return d;
}

/* Frees a document's memory and handles; files stay as they are. */
static void doc_free(Doc *d)
{
    Doc **p;

    for (p = &doc_list; *p != NULL; p = &(*p)->next) {
        if (*p == d) {
            *p = d->next;
            break;
        }
    }
    jr_close(&d->j);
    drop_model(d);
    mem_free(d->undo);
    mem_pfree(d);
}

void doc_abandon(Doc *d)
{
    doc_free(d);
}

static void unlock(Doc *d)
{
    if (d->locked)
        lk_release(d->path, d->lock_time);
    d->locked = 0;
}

/* Notes that d has the lock it got. */
static void set_locked(Doc *d, const LkGot *got)
{
    d->locked = 1;
    d->lock_new = got->f < 0;
    d->lock_time = got->info.time;
}

/* Takes the lock for opening; not getting it makes the document read-only.
 * st describes the file, if there is one. */
static int lock_for_open(Doc *d, const OsStat *st, DocOpenInfo *info)
{
    static LkGot got;
    int rc = lk_take(d->path, d->jpath, d->type->name, d->nofile ? NULL : st,
                     &got);

    if (rc == GE_OK) {
        set_locked(d, &got);
        info->lock = got.info;
        d->j.f = got.f;
        d->j.size = got.size;
        d->later = got.empty;
        return GE_OK;
    }
    d->read_only = 1;
    if (rc == GE_LOCKED) {
        info->lock = got.info;
        info->locked_by_other = 1;
    } else if (rc == GE_PERM || rc == GE_UNSUPPORTED) {
        info->no_journal = 1;
    } else {
        return rc;
    }
    return GE_OK;
}

static int open_named(Doc *d, const char *path, int flags, DocOpenInfo *info)
{
    char alt[GUS_PATH_MAX];
    OsStat st;
    int rc;

    if (gus_strlcpy(d->path, path, sizeof d->path) >= sizeof d->path)
        return GE_TOOBIG;
    /* The longest companion name must fit too, or a save would fail. */
    rc = os_path_sidecar(d->jpath, sizeof d->jpath, path, 'j');
    if (rc == GE_OK)
        rc = jr_alt_path(alt, sizeof alt, d->jpath, 't');
    if (rc != GE_OK)
        return rc;
    rc = os_stat(path, &st);
    if (rc == GE_NOTFOUND && (flags & DOC_CREATE))
        d->nofile = 1;
    else if (rc != GE_OK)
        return rc;
    else if (st.is_dir)
        return GE_PERM;
    d->read_only = (flags & DOC_READONLY) || (!d->nofile && st.read_only);
    if (!d->read_only && !d->batch) {
        rc = lock_for_open(d, &st, info);
        if (rc != GE_OK)
            return rc;
        /* Someone may have saved it before we had the lock. */
        if (d->nofile && os_stat(path, &st) == GE_OK)
            d->nofile = 0;
    }
    rc = d->nofile ? d->type->create(&d->model)
                   : doc_load_model(d, d->path, d->locked ? &d->file : NULL);
    if (rc != GE_OK)
        return rc;
    if (d->type->get_rev != NULL)
        d->rev = d->type->get_rev(d->model);
    if (!d->locked)
        return GE_OK;
    rc = attach_journal(d, flags, info);
    if (rc == GE_PERM && !info->recovered) {
        /* The journal, or the directory, is someone else's: changes could
         * not be kept. */
        jr_close(&d->j);
        d->later = 0;
        unlock(d);
        d->read_only = 1;
        info->no_journal = 1;
        return GE_OK;
    }
    return rc;
}

static int open_untitled(Doc *d)
{
    int rc = d->type->create(&d->model);

    if (rc != GE_OK)
        return rc;
    if (d->type->get_rev != NULL)
        d->rev = d->type->get_rev(d->model);
    if (d->batch)
        return GE_OK;
    /* Undo needs a journal, even if nothing can be recovered from it. A
     * system without a usable temporary directory only loses undo. */
    if (os_tmp_name(d->jpath, sizeof d->jpath) != GE_OK)
        return GE_OK;
    d->later = 1;
    rc = need_journal(d);
    d->later = 0;
    return d->j.f < 0 ? GE_OK : rc;
}

int doc_open(Doc **out, const DocType *type, const char *path, int flags,
             DocOpenInfo *info)
{
    static DocOpenInfo unwanted;
    Doc *d;
    int rc;

    *out = NULL;
    if (info == NULL)
        info = &unwanted;
    memset(info, 0, sizeof *info);
    if (busy)
        return GE_BUSY;
    if (path != NULL && *path == '\0')
        path = NULL;
    if (path == NULL && !(flags & DOC_CREATE))
        return GE_RANGE;
    d = doc_alloc(type);
    if (d == NULL)
        return GE_NOMEM;
    d->batch = (flags & DOC_NOJOURNAL) != 0;
    d->clock = os_time();
    d->tick = os_ticks() - TICK_MS;
    rc = path != NULL ? open_named(d, path, flags, info) : open_untitled(d);
    if (rc == GE_OK && (d->j.f >= 0 || d->later))
        rc = undo_init(d);
    if (rc != GE_OK) {
        if (d->later)
            jr_drop(&d->j, d->jpath);
        unlock(d);
        doc_free(d);
        return rc;
    }
    d->sess_start = journal_end(d);
    d->j.fresh = 1;             /* the first tick sets the times */
    info->read_only = d->read_only;
    d->next = doc_list;
    doc_list = d;
    *out = d;
    return GE_OK;
}

static void close_doc(Doc *d, int drop)
{
    if (d == NULL || busy)
        return;
    finish_journal(d, drop || !doc_modified(d));
    unlock(d);
    doc_free(d);
}

void doc_close(Doc *d)
{
    close_doc(d, 0);
}

void doc_discard(Doc *d)
{
    close_doc(d, 1);
}

/* ---- queries ---- */

void *doc_model(Doc *d)
{
    return d->model;
}

const DocType *doc_type(const Doc *d)
{
    return d->type;
}

const char *doc_path(const Doc *d)
{
    return d->path;
}

int doc_read_only(const Doc *d)
{
    return d->read_only;
}

int doc_modified(const Doc *d)
{
    return d->save_pos != d->undo_pos;
}

u32 doc_revision(const Doc *d)
{
    return d->rev;
}

/* ---- listeners ---- */

int doc_listen(Doc *d, DocListener fn, void *ctx)
{
    if (d->listeners >= DOC_LISTEN_MAX)
        return GE_NOMEM;
    d->listener[d->listeners].fn = fn;
    d->listener[d->listeners].ctx = ctx;
    d->listeners++;
    return GE_OK;
}

void doc_unlisten(Doc *d, DocListener fn, void *ctx)
{
    int i;

    for (i = 0; i < d->listeners; i++)
        if (d->listener[i].fn == fn && d->listener[i].ctx == ctx)
            break;
    if (i == d->listeners)
        return;
    d->listeners--;
    memmove(&d->listener[i], &d->listener[i + 1],
            (u16)((d->listeners - i) * sizeof d->listener[0]));
    if (i <= d->notifying)
        d->notifying--;         /* a listener removed itself or an earlier */
}

static void notify(Doc *d, const u8 *op, u16 n, int origin)
{
    for (d->notifying = 0; d->notifying < (i8)d->listeners; d->notifying++)
        d->listener[d->notifying].fn(d->listener[d->notifying].ctx, d, op, n,
                                     origin);
    d->notifying = -1;
}

/* ---- changing ---- */

/* Journals the names that are not in it yet: the next operation may use
 * them. */
static int put_names(Doc *d)
{
    const char *s;
    u8 b[5 + 5 + 32];
    u16 n, len;
    int rc = GE_OK;

    while (d->names != NULL && rc == GE_OK &&
           (s = d->names->get(d->model, d->names_done)) != NULL) {
        len = (u16)GUS_MIN(strlen(s), 31);
        n = (u16)gus_vput(b, (u32)d->names_done);
        n = (u16)(n + gus_vput(b + n, len));
        memcpy(b + n, s, len);
        rc = jr_append(&d->j, JR_WORD, 0, d->rev, d->clock, d->author, b,
                       (u16)(n + len));
        if (rc == GE_OK)
            d->names_done++;
    }
    return rc;
}

/* Applies a full operation, journals it and tells the listeners. spare
 * (DOC_OP_MAX bytes) is overwritten if the journal refuses the entry. */
static int perform(Doc *d, const u8 *op, u16 n, u8 *spare, int jflags,
                   int origin)
{
    u16 len;
    int rc;

    busy = 1;
    rc = d->type->apply(d->model, op, n);
    if (rc == GE_OK && d->j.f >= 0) {
        rc = put_names(d);
        if (rc == GE_OK)
            rc = jr_append(&d->j, JR_OP, jflags, d->rev + 1, d->clock,
                           d->author, op, n);
        /* The disk is full: what cannot be journalled must not happen. */
        if (rc != GE_OK &&
            (d->type->invert(op, n, spare, DOC_OP_MAX, &len) != GE_OK ||
             d->type->apply(d->model, spare, len) != GE_OK))
            undo_clear(d);
    }
    if (rc == GE_OK) {
        d->rev++;
        d->ops_since++;
        notify(d, op, n, origin);
    }
    busy = 0;
    return rc;
}

int doc_apply(Doc *d, const u8 *op, u16 n, int flags)
{
    u32 off;
    u16 len = 0;
    int rc, jflags = 0;

    if (busy)
        return GE_BUSY;
    if (d->read_only)
        return GE_PERM;
    rc = d->type->complete(d->model, op, n, opfull, sizeof opfull, &len);
    if (rc == GE_OK && len > 0)
        rc = need_journal(d);
    if (rc != GE_OK || len == 0)
        return rc;
    if (flags & DOC_NOUNDO)
        jflags = JRF_NOUNDO;
    else if ((flags & DOC_JOIN) && !d->brk)
        jflags = JRF_JOIN;
    off = journal_end(d);
    rc = perform(d, opfull, len, doc_opbuf, jflags, DOC_FROM_LOCAL);
    if (rc != GE_OK)
        return rc;
    if (jflags == JRF_NOUNDO || d->j.f < 0) {
        lose_saved_state(d);
    } else if (jflags == 0) {
        undo_push(d, off);
        d->brk = 0;
    }
    return GE_OK;
}

void doc_undo_break(Doc *d)
{
    d->brk = 1;
}

int doc_can_undo(const Doc *d)
{
    return d->undo_pos > 0;
}

int doc_can_redo(const Doc *d)
{
    return d->undo_pos < d->undo_count;
}

/* Reads the entry at offset off, which ends at or before limit, into
 * doc_opbuf. */
static int read_entry(Doc *d, u32 off, u32 limit, JrEntry *e)
{
    JrReader jr;
    int rc = jr_rd_near(&jr, &d->j, off, limit);

    if (rc == GE_OK)
        rc = jr_next(&jr, doc_opbuf, e);
    return rc == GE_EOF ? GE_FORMAT : rc;
}

/* Finds the journal range [*from, *to) that contains step i, and makes sure
 * it is in the file. */
static int step_range(Doc *d, u16 i, u32 *from, u32 *to)
{
    *from = undo_get(d, i);
    *to = i + 1U < d->undo_count ? undo_get(d, (u16)(i + 1))
                                 : journal_end(d);
    return *to > d->j.size ? jr_write(&d->j) : GE_OK;
}

/* Walks the step (or rest of a step) that starts at offset from, not beyond
 * to. Counts its operations, keeps the offsets of the last cap of them in
 * ring (number i at i % cap; *next is where another would go) and finds the
 * end of the last one. */
static int scan_step(Doc *d, u32 from, u32 to, u32 *ring, u16 cap, u32 *count,
                     u16 *next, u32 *end)
{
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_near(&jr, &d->j, from, to);

    *count = 0;
    *next = 0;
    *end = from;
    while (rc == GE_OK && (rc = jr_next(&jr, doc_opbuf, &e)) == GE_OK) {
        if (e.kind != JR_OP || (e.flags & JRF_NOUNDO))
            continue;
        if (*count > 0 && (e.flags & (JRF_JOIN | JRF_UNDO | JRF_REDO)) !=
                              JRF_JOIN)
            return GE_OK;
        ring[*next] = e.off;
        if (++*next == cap)
            *next = 0;
        ++*count;
        *end = e.end;
    }
    return rc == GE_EOF ? GE_OK : rc;
}

/* A block for the offsets of a long step, or 0: then the small ring has to
 * do, with more passes over the journal. */
static MemH ring_alloc(u32 count, u16 *cap)
{
    u16 want = (u16)GUS_MIN(count, UNDO_MAX);
    MemH h = 0;

    for (; want > RING; want /= 2) {
        h = mem_alloc((u16)(want * 4));
        if (h != 0) {
            *cap = want;
            break;
        }
    }
    return h;
}

/* Applies the inverse of the operation at offset off, before limit. */
static int undo_entry(Doc *d, u32 off, u32 limit, int join)
{
    JrEntry e;
    u16 len = 0;
    int rc = read_entry(d, off, limit, &e);

    if (rc != GE_OK)
        return rc;
    rc = d->type->invert(e.data, e.n, opfull, sizeof opfull, &len);
    if (rc != GE_OK)
        return rc;
    return perform(d, opfull, len, doc_opbuf, JRF_UNDO | join,
                   DOC_FROM_UNDO);
}

/* Undoes the operations of one step within [from, to), last first. On an
 * error the operations from offset *stop on are undone, the others not. */
static int run_back(Doc *d, u32 from, u32 to, u32 *stop)
{
    static u32 small[RING];
    MemH block = 0;
    u32 count, end, off, *ring;
    u16 cap = RING, next, i, k;
    int rc, join = 0, tried = 0;

    *stop = to;
    for (;;) {
        ring = block ? (u32 *)mem_lock(block) : small;
        rc = scan_step(d, from, to, ring, cap, &count, &next, &end);
        if (block)
            mem_unlock(block);
        if (rc != GE_OK || count == 0)
            break;
        if (count > cap && !tried) {
            tried = 1;
            block = ring_alloc(count, &cap);
            if (block)
                continue;
        }
        k = (u16)GUS_MIN(count, cap);
        for (i = 0; i < k && rc == GE_OK; i++) {
            next = (u16)((next == 0 ? cap : next) - 1);
            /* The model may use memory blocks: do not hold a lock. */
            off = block ? ((u32 *)mem_lock(block))[next] : small[next];
            if (block)
                mem_unlock(block);
            rc = undo_entry(d, off, to, join);
            if (rc == GE_OK)
                *stop = to = off;
            join = JRF_JOIN;
        }
        if (rc != GE_OK || count <= cap)
            break;
    }
    mem_free(block);
    return rc;
}

/* Applies the operations of one step within [from, to) again. On an error
 * those before offset *stop were applied. */
static int run_forward(Doc *d, u32 from, u32 to, u32 *stop)
{
    JrEntry e;
    int rc, join = 0;

    for (*stop = from; *stop < to; *stop = e.end) {
        rc = read_entry(d, *stop, to, &e);
        if (rc != GE_OK)
            return rc;
        if (e.kind != JR_OP || (e.flags & JRF_NOUNDO))
            continue;
        rc = perform(d, e.data, e.n, opfull, JRF_REDO | join, DOC_FROM_REDO);
        if (rc != GE_OK)
            return rc;
        join = JRF_JOIN;
    }
    return GE_OK;
}

int doc_undo(Doc *d)
{
    static u32 ring[1];
    u32 from, to, stop, end, count;
    u16 next;
    int rc;

    if (busy)
        return GE_BUSY;
    if (!doc_can_undo(d))
        return GE_NOTFOUND;
    rc = step_range(d, (u16)(d->undo_pos - 1), &from, &to);
    if (rc != GE_OK)
        return rc;
    d->brk = 1;
    rc = run_back(d, from, to, &stop);
    if (rc == GE_OK) {
        d->undo_pos--;
        return GE_OK;
    }
    /* Undone in part: go forward again to the state the index describes. */
    if (stop < to &&
        (scan_step(d, from, to, ring, 1, &count, &next, &end) != GE_OK ||
         run_forward(d, stop, end, &stop) != GE_OK))
        undo_clear(d);
    return rc;
}

int doc_redo(Doc *d)
{
    static u32 ring[1];
    u32 from, to, end, stop, count;
    u16 next;
    int rc;

    if (busy)
        return GE_BUSY;
    if (!doc_can_redo(d))
        return GE_NOTFOUND;
    rc = step_range(d, d->undo_pos, &from, &to);
    if (rc != GE_OK)
        return rc;
    d->brk = 1;
    rc = scan_step(d, from, to, ring, 1, &count, &next, &end);
    if (rc != GE_OK)
        return rc;
    rc = run_forward(d, from, end, &stop);
    if (rc == GE_OK) {
        d->undo_pos++;
        return GE_OK;
    }
    if (stop > from && run_back(d, from, stop, &end) != GE_OK)
        undo_clear(d);
    return rc;
}

/* ---- saving ---- */

/* The model now equals the file. */
static void mark_saved(Doc *d)
{
    d->nofile = 0;
    d->save_pos = d->undo_pos;
    d->brk = 1;
}

/* Takes the lock of path, where the document is to be written. */
static int lock_for_save(Doc *d, const char *path, const char *jpath,
                         LkGot *got)
{
    OsStat st;
    int rc = os_stat(path, &st);

    if (rc == GE_OK && (st.is_dir || st.read_only))
        return GE_PERM;
    return lk_take(path, jpath, d->type->name, rc == GE_OK ? &st : NULL, got);
}

/* Fills the empty journal d->j: author, this session's entries
 * from the old journal (so that undo goes on working) and a SNAPSHOT.
 * *moved is the new offset of the first copied entry. */
static int fill_new_journal(Doc *d, OsFile old, u32 old_size,
                            const FileId *id, u32 *moved)
{
    int rc = put_author(d, d->author != 0 ? d->author : 1);

    if (rc == GE_OK)
        rc = jr_write(&d->j);
    *moved = d->j.size;
    if (rc == GE_OK && old >= 0) {
        rc = jr_copy(old, d->sess_start, old_size, d->j.f);
        d->j.size += old_size - d->sess_start;
    }
    if (rc == GE_OK)
        rc = put_snapshot(d, id);
    if (rc == GE_OK)
        rc = jr_sync(&d->j);
    return rc;
}

/* Moves the undo index to the journal copy. */
static void undo_shift(Doc *d, u32 from, u32 to)
{
    u32 *idx = (u32 *)mem_lock(d->undo);
    u16 i;

    for (i = 0; i < d->undo_count; i++)
        idx[i] = idx[i] - from + to;
    mem_unlock(d->undo);
}

/* Starts the journal jpath, which came with the lock got, for a document just
 * written to its new path, and finishes the old one. On an error the old one
 * stays in use; got is still to be undone. */
static int move_journal(Doc *d, const char *jpath, LkGot *got,
                        const FileId *id)
{
    OsFile old, fresh;
    u32 old_size, moved, old_snap = d->snap_end, old_ops = d->ops_since,
        old_side = d->side_ops;
    int rc = undo_init(d);

    if (rc == GE_OK)
        rc = jr_write(&d->j);
    if (rc != GE_OK)
        return rc;
    old = d->j.f;
    old_size = d->j.size;
    if (got->f < 0) {
        rc = jr_create(&d->j, jpath, d->type->name, OS_TRUNC);
    } else {
        d->j.f = got->f;
        got->f = -1;
        rc = jr_restart(&d->j, d->type->name, &got->info);
    }
    if (rc == GE_OK)
        rc = fill_new_journal(d, old, old_size, id, &moved);
    fresh = d->j.f;
    if (rc != GE_OK) {
        if (fresh != old)
            jr_drop(&d->j, jpath);
        d->j.f = old;
        d->j.size = old_size;
        d->snap_end = old_snap;
        d->ops_since = old_ops;
        d->side_ops = old_side;
        return rc;
    }
    if (old >= 0) {
        u32 new_size = d->j.size, new_snap = d->snap_end;

        undo_shift(d, d->sess_start, moved);
        /* The old file stays as last saved: its journal loses the work that
         * now lives in the new document. */
        d->j.f = old;
        d->j.size = old_size;
        d->snap_end = old_snap;
        d->ops_since = old_ops;
        finish_journal(d, 1);
        d->j.f = fresh;
        d->j.size = new_size;
        d->snap_end = new_snap;
        d->ops_since = d->side_ops = 0;
    }
    d->sess_start = moved;
    d->later = 0;
    return GE_OK;
}

int doc_save(Doc *d)
{
    static LkGot got;
    FileId id;
    int rc, again;

    if (busy)
        return GE_BUSY;
    if (d->read_only)
        return GE_PERM;
    if (d->path[0] == '\0')
        return GE_NOTFOUND;         /* untitled: doc_save_as */
    /* Someone may have removed our lock (on Unix: the journal). If the
     * document is free, take it again; if it has a new owner, his work must
     * not be overwritten. */
    again = d->locked && !lk_held(d, d->path, d->jpath);
    if (again) {
        rc = lock_for_save(d, d->path, d->jpath, &got);
        if (rc != GE_OK)
            return rc;
    }
    rc = write_file(d, d->path, d->jpath, d->path, &id);
    if (rc != GE_OK) {
        if (again)
            lk_undo(d->path, d->jpath, &got);
        return rc;
    }
    d->file = id;
    mark_saved(d);
    drop_side(d);
    /* An error from here on means the file is saved but its history is not. */
    if (again && got.f >= 0) {
        rc = move_journal(d, d->jpath, &got, &id);
        if (rc != GE_OK)
            lk_undo(d->path, d->jpath, &got);
    } else if (d->j.f >= 0 && !d->later) {
        rc = put_snapshot(d, &id);
    }
    if (again && rc == GE_OK)
        set_locked(d, &got);
    return rc == GE_OK && d->j.f >= 0 ? jr_sync(&d->j) : rc;
}

int doc_save_version(Doc *d, const char *label)
{
    u8 b[1 + DOC_LABEL_MAX];
    u16 n = (u16)GUS_MIN(strlen(label), DOC_LABEL_MAX - 1);
    int rc = GE_OK;

    if (busy)
        return GE_BUSY;
    if (d->read_only)
        return GE_PERM;
    if (d->path[0] == '\0')
        return GE_NOTFOUND;
    if (doc_modified(d) || d->nofile)
        rc = doc_save(d);
    if (rc == GE_OK)
        rc = need_journal(d);
    if (rc != GE_OK || d->j.f < 0)
        return rc != GE_OK ? rc : GE_UNSUPPORTED;
    b[0] = (u8)n;                       /* a varint: it is below 128 */
    memcpy(b + 1, label, n);
    /* The SNAPSHOT comes last, as doc_open likes it. */
    rc = jr_append(&d->j, JR_NAME, 0, d->rev, d->clock, d->author, b,
                   (u16)(n + 1));
    if (rc == GE_OK)
        rc = put_snapshot(d, &d->file);
    return rc == GE_OK ? jr_sync(&d->j) : rc;
}

int doc_save_as(Doc *d, const char *path)
{
    static LkGot got;
    char jpath[GUS_PATH_MAX];
    OsStat st;
    FileId id;
    int rc;

    if (busy)
        return GE_BUSY;
    if (path == NULL || *path == '\0')
        return GE_RANGE;
    if (strlen(path) >= sizeof d->path)
        return GE_TOOBIG;
    rc = os_path_sidecar(jpath, sizeof jpath, path, 'j');
    if (rc != GE_OK)
        return rc;
    if (d->locked && lk_held(d, path, jpath))
        return doc_save(d);
    if (!d->batch)
        rc = lock_for_save(d, path, jpath, &got);
    else if (os_stat(path, &st) == GE_OK && (st.is_dir || st.read_only))
        rc = GE_PERM;
    if (rc != GE_OK)
        return rc;
    rc = write_file(d, path, jpath, path, &id);
    if (rc == GE_OK && !d->batch)
        rc = move_journal(d, jpath, &got, &id);
    if (rc != GE_OK) {
        if (!d->batch)
            lk_undo(path, jpath, &got);
        return rc;
    }
    unlock(d);
    gus_strlcpy(d->path, path, sizeof d->path);
    gus_strlcpy(d->jpath, jpath, sizeof d->jpath);
    if (!d->batch) {
        set_locked(d, &got);
        d->file = id;
    }
    d->read_only = 0;
    mark_saved(d);
    return GE_OK;
}

int doc_write(Doc *d, IoWr *w, int crlf)
{
    int rc = d->type->save(d->model, w, crlf);

    return rc != GE_OK ? rc : io_wr_err(w);
}

/* ---- time ---- */

/* Writes the journal and forces it to disk as the policy above says. Returns
 * nonzero while the user pauses. */
static int tick_journal(Journal *j, u32 now)
{
    int paused, rc = GE_OK;

    if (j->fresh)
        j->last = now;
    j->fresh = 0;
    paused = now - j->last >= PAUSE_MS;
    if (j->len == 0 && !j->unsynced)
        return paused;
    if (j->len > 0 && !j->wr_timed) {
        j->wr_since = now;
        j->wr_timed = 1;
    }
    if (!j->sy_timed) {
        j->sy_since = now;
        j->sy_timed = 1;
    }
    if (paused || now - j->sy_since >= SYNC_MS)
        rc = jr_sync(j);
    else if (j->len > 0 && now - j->wr_since >= WRITE_MS)
        rc = jr_write(j);
    if (rc != GE_OK) {
        /* The entries stay buffered for another try, but not at once; when
         * the buffer is full doc_apply reports it. */
        j->last = j->wr_since = j->sy_since = now;
        return 0;
    }
    return paused;
}

void doc_tick(Doc *d, u32 now)
{
    int paused;

    if (now - d->tick >= TICK_MS) {
        d->tick = now;
        d->clock = os_time();
        /* Growing the index here keeps the copying off the keystroke path. */
        if (d->j.f >= 0)
            undo_reserve(d, UNDO_SPARE);
    }
    if (busy || (d->j.f < 0 && !d->later) || d->path[0] == '\0')
        return;
    paused = tick_journal(&d->j, now);
    if (!paused)
        return;
    /* One thing at a time; the last two are what opening leaves on DOS. */
    if (d->ops_since - d->side_ops > SIDE_OPS && doc_modified(d)) {
        write_side(d);
    } else if (d->lock_new) {
        d->lock_new = 0;
        lk_sync(d->path);
    } else if (d->later == 1 && d->j.f < 0) {
        if (need_journal(d) != GE_OK)
            d->later = 2;       /* the first operation will report it */
    }
}

int doc_flush(Doc *d)
{
    return d->j.f >= 0 ? jr_sync(&d->j) : GE_OK;
}
