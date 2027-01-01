/* syin.c -- merging a packet. */
#include "sy_int.h"
#include "app_int.h"
#include "gusadmin.h"
#include "gusmaint.h"
#include "gusrec.h"
#include "gusres.h"
#include <string.h>

typedef struct DocHead {
    int kind;
    char name[OS_NAME_MAX], schema[REC_NAME_MAX];
    u32 id, seq, seen;
    int all;
} DocHead;

int sy_read_head(IoRd *r, SyncIn *in)
{
    char magic[SY_MAGIC_LEN];
    u32 n = 0;
    int rc = io_read(r, magic, SY_MAGIC_LEN);

    if (rc != GE_OK || memcmp(magic, SY_MAGIC, SY_MAGIC_LEN - 2) != 0)
        return GE_FORMAT;
    if (memcmp(magic, SY_MAGIC, SY_MAGIC_LEN) != 0)
        return GE_VERSION;
    rc = sy_get_text(r, in->from, SY_NAME);
    if (rc == GE_OK)
        rc = sy_get_text(r, in->to, SY_NAME);
    if (rc == GE_OK)
        rc = sy_get32(r, &in->time);
    if (rc == GE_OK)
        rc = io_get_varint(r, &n);
    in->docs = (u16)n;
    return rc == GE_OK && n <= 1000 ? GE_OK : GE_FORMAT;
}

int sync_look(const char *file, SyncIn *in)
{
    OsFile f = os_open(file, OS_RD);
    u8 *buf;
    IoRd r;
    u32 sum = 0, end;
    i32 size, left;
    i16 n = 0;
    int rc;

    memset(in, 0, sizeof *in);
    if (f < 0)
        return (int)f;
    buf = (u8 *)mem_palloc(SY_IO);
    rc = buf != NULL ? GE_OK : GE_NOMEM;
    size = os_seek(f, 0, OS_SEEK_END);
    if (rc == GE_OK && size < SY_MAGIC_LEN + 8)
        rc = GE_FORMAT;
    if (rc == GE_OK) {
        os_seek(f, 0, OS_SEEK_SET);
        io_rd_file(&r, f, buf, SY_IO);
        rc = sy_read_head(&r, in);
        os_seek(f, 0, OS_SEEK_SET);
    }
    for (left = size - 4; rc == GE_OK && left > 0; left -= n) {
        n = os_read(f, buf, (u16)GUS_MIN(left, SY_IO));
        if (n <= 0)
            rc = n < 0 ? n : GE_FORMAT;
        else
            sum = gus_crc32(sum, buf, (u16)n);
    }
    if (rc == GE_OK) {
        io_rd_file(&r, f, buf, SY_IO);
        rc = sy_get32(&r, &end);
        if (rc == GE_OK && end != sum)
            rc = GE_FORMAT;
    }
    mem_pfree(buf);
    os_close(f);
    return rc;
}

static int read_doc_head(IoRd *r, DocHead *h)
{
    int rc;

    h->kind = io_getc(r);
    if (h->kind != 'R' && h->kind != 'F')
        return GE_FORMAT;
    rc = sy_get_text(r, h->name, sizeof h->name);
    if (rc == GE_OK)
        rc = sy_get_text(r, h->schema, sizeof h->schema);
    if (rc == GE_OK)
        rc = sy_get32(r, &h->id);
    if (rc == GE_OK)
        rc = io_get_varint(r, &h->seq);
    if (rc == GE_OK)
        rc = io_get_varint(r, &h->seen);
    h->all = io_getc(r);
    /* A name, not a way to somewhere else. */
    if (rc == GE_OK && (h->all < 0 || h->name[0] == 0 || h->name[0] == '.' ||
                        strchr(h->name, '/') != NULL ||
                        strchr(h->name, '\\') != NULL ||
                        strchr(h->name, ':') != NULL))
        rc = GE_FORMAT;
    return rc;
}

/* A name of there as DOS can have it: at most 8 characters and 3. */
static void fit_name(char *name)
{
    char ext[4], *dot = strrchr(name, '.'), *p;

    if (!os_names_83())
        return;
    ext[0] = 0;
    if (dot != NULL) {
        gus_strlcpy(ext, dot + 1, sizeof ext);
        *dot = 0;
    }
    name[8] = 0;
    for (p = name; *p; p++)
        if (!gus_isalnum((u8)*p) && *p != '_' && *p != '-')
            *p = '_';
    if (ext[0]) {
        gus_strlcat(name, ".", OS_NAME_MAX);
        gus_strlcat(name, ext, OS_NAME_MAX);
    }
}

/* Copies size bytes to a new file, as text of this system or as they are. w
 * may be -1: only reads over them. */
static int copy_out(IoRd *r, u32 size, int text, OsFile f)
{
    const int cr = text && os_names_83();
    u8 *io = f >= 0 ? (u8 *)mem_palloc(SY_IO) : NULL;
    IoWr w;
    int c, rc = f >= 0 && io == NULL ? GE_NOMEM : GE_OK;

    if (io != NULL)
        io_wr_file(&w, f, io, SY_IO);
    for (; size > 0 && rc == GE_OK; size--) {
        c = io_getc(r);
        if (c < 0)
            rc = GE_FORMAT;
        else if (io != NULL) {
            if (c == '\n' && cr)
                io_putc(&w, '\r');
            io_putc(&w, c);
        }
    }
    if (rc == GE_OK && io != NULL)
        rc = io_flush(&w);
    mem_pfree(io);
    return rc;
}

/* A document goes to the trash with its history. */
static int to_trash(const char *path)
{
    char journal[GUS_PATH_MAX];
    int rc = app_trash(path);

    if (rc == GE_OK &&
        os_path_sidecar(journal, sizeof journal, path, 'j') == GE_OK &&
        mt_is_journal(journal))
        rc = app_trash(journal);        /* or it would be taken for that of
                                         * the new file */
    return rc;
}

/* Merges a document without records. known: they have met. */
static int merge_whole(IoRd *r, SyState *s, int known, int apply, IoWr *sum)
{
    char tmp[GUS_PATH_MAX];
    const char *name = os_path_base(s->path);
    DocLockInfo who;
    OsStat st;
    OsFile f = -1;
    u32 theirs, seen, size = 0, here = 0, n;
    int has, text = 0, there, keep = 0, rc = sy_get32(r, &theirs), rc2;

    if (rc == GE_OK)
        rc = sy_get32(r, &seen);
    has = io_getc(r);
    if (rc == GE_OK && has > 0) {
        text = io_getc(r);
        rc = io_get_varint(r, &size);
    }
    if (rc != GE_OK || has < 0 || text < 0)
        return GE_FORMAT;
    if (!apply)
        return copy_out(r, size, 0, -1);
    there = os_stat(s->path, &st) == GE_OK;
    if (there) {
        if (doc_lock_query(s->path, &who) == GE_OK && !who.stale)
            rc = GE_LOCKED;
        else if (doc_check(s->path) != GE_OK || ad_unsaved(s->path) != 0)
            rc = GE_BUSY;
        else
            rc = sy_file_sum(s->path, &here, &n, &rc2, NULL);
        if (rc != GE_OK) {
            rc2 = copy_out(r, size, 0, -1);
            return rc2 != GE_OK ? rc2 : rc;
        }
    }
    if (!has) {
        if (here == seen || here == theirs)
            s->mine_sum = here;
        s->their_sum = theirs;
        sy_line(sum, STR_SY_NOTHING, name, 0);
        return GE_OK;
    }
    if (here == theirs || (theirs == s->their_sum && known)) {
        /* The same, or they have not changed it since. */
        rc = copy_out(r, size, 0, -1);
        if (here == theirs)
            s->mine_sum = here;
        s->their_sum = theirs;
        sy_line(sum, STR_SY_NOTHING, name, 0);
        return rc;
    }
    keep = there && here != seen && !(known && here == s->mine_sum);
    rc = sy_beside(tmp, sizeof tmp, s->path);
    if (rc != GE_OK)
        return rc;
    if (keep && !known)
        gus_strlcpy(s->path, tmp, sizeof s->path);      /* another document */
    f = os_open(tmp, OS_WR | OS_CREATE | OS_EXCL);
    if (f < 0)
        return (int)f;
    rc = copy_out(r, size, text, f);
    rc2 = os_close_sync(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc == GE_OK && !keep && there)
        rc = to_trash(s->path);
    if (rc == GE_OK && !keep)
        rc = os_rename(tmp, s->path);
    if (rc != GE_OK) {
        os_remove(tmp);
        return rc;
    }
    s->their_sum = theirs;
    if (!keep || !known)
        s->mine_sum = theirs;
    if (!keep)
        sy_line(sum, there ? STR_SY_REPLACED : STR_SY_NEW, name, 0);
    else
        sy_line(sum, known ? STR_SY_BOTH : STR_SY_NEW, os_path_base(tmp), 0);
    return GE_OK;
}

/* Merges a record file, or puts it where there is none. */
static int merge_book(IoRd *r, OsFile f, SyState *s, const DocHead *h,
                      int known, IoWr *sum)
{
    char schema[REC_NAME_MAX], name[GUS_PATH_MAX];
    const u32 at = io_rd_tell(r);
    OsStat st;
    int rc, there = os_stat(s->path, &st) == GE_OK;

    if (!there && known && !h->all)
        return GE_NOTFOUND;             /* only changes, and none to change */
    if (there) {
        rc = GE_EXISTS;
        if (rec_file_schema(s->path, schema, sizeof schema) == GE_OK &&
            strcmp(schema, h->schema) == 0)
            rc = sy_merge_records(r, f, s, h->schema, 0, known, sum);
        if (rc != GE_EXISTS || known)
            return rc;
        /* Another file of this name. */
        rc = sy_beside(name, sizeof name, s->path);
        if (rc != GE_OK)
            return rc;
        gus_strlcpy(s->path, name, sizeof s->path);
        os_seek(f, (i32)at, OS_SEEK_SET);
        io_rd_file(r, f, r->buf, r->cap);
        r->tell = app_tell_only;
        r->offset = at;
    }
    return sy_merge_records(r, f, s, h->schema, 1, 0, sum);
}

static int one_doc(IoRd *r, OsFile f, const char *dir, const SyncIn *in,
                   char *line, IoWr *sum)
{
    DocHead h;
    SyState *s;
    u32 at;
    int rc = read_doc_head(r, &h), known, bad = GE_OK;

    if (rc != GE_OK)
        return rc;
    s = sy_state_new();
    if (s == NULL)
        return GE_NOMEM;
    at = io_rd_tell(r);
    rc = sy_state_find(s, NULL, h.id, in->from);
    known = rc == GE_OK;
    if (rc == GE_NOTFOUND) {
        gus_strlcpy(s->me, in->to, sizeof s->me);
        fit_name(h.name);
        rc = os_path_join(s->path, sizeof s->path, dir, h.name);
    }
    if (rc != GE_OK) {
        bad = rc;
    } else if (known && h.seq <= s->in) {
        sy_line(sum, STR_SY_OLD, os_path_base(s->path), 0);
        bad = GE_EXISTS;
    } else if (h.kind == 'F') {
        bad = merge_whole(r, s, known, 1, sum);
    } else {
        sy_confirm(s, h.seen);
        bad = merge_book(r, f, s, &h, known, sum);
    }
    if (bad == GE_OK) {
        s->in = h.seq;
        bad = sy_state_save(s);
    }
    if (bad != GE_OK) {
        if (bad != GE_EXISTS)
            sy_line(sum, bad == GE_LOCKED ? STR_SY_LOCKED
                         : bad == GE_BUSY ? STR_SY_UNSAVED
                         : bad == GE_NOTFOUND ? STR_SY_GONE
                         : STR_SY_FAILED, os_path_base(s->path), 0);
        /* To the next document. */
        os_seek(f, (i32)at, OS_SEEK_SET);
        io_rd_file(r, f, r->buf, r->cap);
        r->tell = app_tell_only;
        r->offset = at;
        rc = h.kind == 'F' ? merge_whole(r, s, 0, 0, sum)
                           : sy_skip_records(r, line);
        if (rc < 0) {
            sy_state_free(s);
            return rc;
        }
    }
    sy_state_free(s);
    return bad == GE_EXISTS ? GE_OK : bad;
}

int sync_import(const char *file, const char *dir, IoWr *sum)
{
    SyncIn in;
    char *line, full[GUS_PATH_MAX];
    OsFile f;
    IoRd r;
    u8 *io;
    u16 i;
    int first = GE_OK, rc = sync_look(file, &in);

    if (rc == GE_OK)
        rc = os_path_abs(full, sizeof full, dir);
    if (rc != GE_OK)
        return rc;
    f = os_open(file, OS_RD);
    if (f < 0)
        return (int)f;
    io = (u8 *)mem_palloc(SY_IO);
    line = (char *)mem_palloc(SY_LINE);
    rc = io != NULL && line != NULL ? GE_OK : GE_NOMEM;
    if (rc == GE_OK) {
        io_rd_file(&r, f, io, SY_IO);
        rc = sy_read_head(&r, &in);
    }
    /* Only between two documents can it be stopped: what was merged is kept,
     * and the same packet brings the rest. */
    r.tell = app_tell_only;
    for (i = 0; i < in.docs && rc == GE_OK; i++) {
        rc = app_tell(io_rd_tell(&r));
        if (rc != GE_OK)
            break;
        rc = one_doc(&r, f, full, &in, line, sum);
        if (rc != GE_OK && first == GE_OK)
            first = rc;
        /* Where a document ends is known unless the packet is wrong. */
        if (rc != GE_FORMAT && rc != GE_NOMEM)
            rc = GE_OK;
    }
    /* The packet back must have this name, not one of the user's choice. */
    if (rc == GE_OK && in.docs > 0)
        (void)app_setting_set("sync.peer", in.from);
    mem_pfree(line);
    mem_pfree(io);
    os_close(f);
    return rc != GE_OK ? rc : first;
}
