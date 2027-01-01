/* syout.c -- writing a packet: what has changed in documents since another
 * machine and this one had the same. */
#include "sy_int.h"
#include "gusrec.h"
#include "gusres.h"
#include <string.h>

typedef struct Out {
    IoWr w;
    u8 *io, *in;                /* SY_IO each */
    char *line;
    int all;
} Out;

static u32 number(const char **s)
{
    u32 v = 0;

    while (gus_isdigit((u8)**s))
        v = v * 10 + (u32)(*(*s)++ - '0');
    return v;
}

/* The id there, 0 if it is not known, and what was seen of it. */
static void put_theirs(Out *o, const SyRec *e)
{
    io_put_varint(&o->w, e->theirs != SY_OFFERED ? e->theirs : 0);
    sy_put32(&o->w, e->their_sum);
}

int (*sy_tell)(u32 at);

/* The header lines and the records that differ. */
static int put_records(Out *o, SyState *s, const char *path, u16 *count)
{
    OsFile f = os_open(path, OS_RD);
    const u8 *p;
    const char *text;
    IoRd r;
    SyRec e, *q;
    u32 id, sum;
    u16 k, i;
    u8 keep;
    i16 n;
    int rc = GE_OK, head = 1;

    if (f < 0)
        return (int)f;
    io_rd_file(&r, f, o->in, SY_IO);
    r.tell = sy_tell;
    while (rc == GE_OK && (n = io_get_line(&r, o->line, SY_LINE, NULL)) !=
           GE_EOF) {
        if (n < 0) {
            rc = n;
            break;
        }
        if (o->line[0] != '@') {
            if (head && n > 0 && strncmp(o->line, "%rev ", 5) != 0)
                sy_put_text(&o->w, o->line);
            continue;
        }
        if (head)
            io_putc(&o->w, 0);
        head = 0;
        text = o->line + 1;
        id = number(&text);
        if (*text == '\t')
            text++;
        p = (const u8 *)text;
        k = (u16)strlen(text);
        sum = sy_sum(p, k);
        sy_get(s, id, &e);
        keep = 0;
        if (e.theirs == 0 || e.mine_sum != sum || o->all) {
            io_putc(&o->w, 'S');
            io_put_varint(&o->w, id);
            put_theirs(o, &e);
            io_put_varint(&o->w, k);
            io_write(&o->w, p, k);
            ++*count;
        } else if (e.flags & SYF_ACK) {
            io_putc(&o->w, 'A');
            io_put_varint(&o->w, id);
            io_put_varint(&o->w, e.theirs);
            sy_put32(&o->w, sum);
            sy_put32(&o->w, e.their_sum);
            keep = SYF_ACK;
            if (e.sent == 0)
                e.sent = SY_MOD(s->out);
        }
        /* A new one, too, or nobody would tell them if it is deleted. */
        if (e.theirs == 0)
            e.theirs = SY_OFFERED;
        e.flags = (u8)(SYF_SEEN | keep);
        rc = sy_put(s, id, &e);
    }
    if (rc == GE_OK)
        rc = io_rd_err(&r);
    if (head)
        io_putc(&o->w, 0);
    os_close(f);
    /* What they have and this file no longer. */
    for (k = 0; rc == GE_OK && k < SY_CHUNKS; k++)
        for (i = 0; s->chunk[k] != 0 && i < SY_CHUNK; i++) {
            q = (SyRec *)mem_lock(s->chunk[k]) + i;
            e = *q;
            q->flags &= (u8)~SYF_SEEN;
            mem_unlock(s->chunk[k]);
            if (e.theirs == 0 || (e.flags & SYF_SEEN))
                continue;
            io_putc(&o->w, 'D');
            io_put_varint(&o->w, (u32)k * SY_CHUNK + i);
            put_theirs(o, &e);
            ++*count;
        }
    io_putc(&o->w, 0);
    return rc;
}

/* A document that has no records: whole, if it has changed. */
static int put_whole(Out *o, SyState *s, const char *path, u16 *count)
{
    u32 sum, size, sum2, size2;
    int text, rc = sy_file_sum(path, &sum, &size, &text, NULL), has;

    if (rc != GE_OK)
        return rc;
    has = o->all || s->mine_sum != sum;
    sy_put32(&o->w, sum);
    sy_put32(&o->w, s->their_sum);
    io_putc(&o->w, has);
    if (!has)
        return GE_OK;
    ++*count;
    io_putc(&o->w, text);
    io_put_varint(&o->w, size);
    rc = sy_file_sum(path, &sum2, &size2, &text, &o->w);
    return rc == GE_OK && (sum2 != sum || size2 != size) ? GE_BUSY : rc;
}

/* The name of a document. On DOS it has capitals or not as it comes, on Unix
 * the address book is cards.grf and nothing else: so in small letters. */
static void put_name(IoWr *w, const char *path)
{
    char name[OS_NAME_MAX];
    u16 i;

    gus_strlcpy(name, os_path_base(path), sizeof name);
    for (i = 0; os_names_83() && name[i]; i++)
        name[i] = (char)gus_tolower((u8)name[i]);
    sy_put_text(w, name);
}

static int put_doc(Out *o, SyState *s, const char *path)
{
    char schema[REC_NAME_MAX], tmp[GUS_PATH_MAX];
    const char *from = path;
    u16 count = 0;
    int rc, copy;
    const int records = rec_file_schema(path, schema, sizeof schema) == GE_OK;

    if (!records)
        schema[0] = 0;
    copy = doc_as_saved(path, tmp, sizeof tmp);
    if (copy < 0)
        return copy;
    if (copy)
        from = tmp;
    io_putc(&o->w, records ? 'R' : 'F');
    put_name(&o->w, path);
    sy_put_text(&o->w, schema);
    sy_put32(&o->w, s->id);
    io_put_varint(&o->w, ++s->out);
    io_put_varint(&o->w, s->in);
    io_putc(&o->w, o->all);
    rc = records ? put_records(o, s, from, &count)
                 : put_whole(o, s, from, &count);
    if (copy)
        os_remove(tmp);
    return rc;
}

/* Adds the checksum of the whole. */
static int seal(const char *path, u8 *buf)
{
    OsFile f = os_open(path, OS_RDWR);
    u32 sum = 0;
    IoWr w;
    u8 b[8];
    i16 n;
    int rc;

    if (f < 0)
        return (int)f;
    while ((n = os_read(f, buf, SY_IO)) > 0)
        sum = gus_crc32(sum, buf, (u16)n);
    io_wr_file(&w, f, b, sizeof b);
    sy_put32(&w, sum);
    rc = n < 0 ? n : io_flush(&w);
    n = (i16)os_close_sync(f);
    return rc != GE_OK ? rc : n;
}

/* The state for a document, a new one if they have not met. */
static int state_for(SyState *s, const char *path, const char *peer)
{
    char seed[GUS_PATH_MAX + 16];
    int rc = sy_state_find(s, path, 0, peer);

    if (rc == GE_NOTFOUND) {
        gus_fmt(seed, sizeof seed, "%lu %s", (unsigned long)os_time(), path);
        s->id = gus_crc32(os_pid() ^ os_ticks(), (const u8 *)seed,
                          (u16)strlen(seed)) | 1;
        rc = GE_OK;
    }
    return rc;
}

int sync_export(const char *file, const char *peer, const char *const *doc,
                int n, int all, IoWr *sum)
{
    char path[GUS_PATH_MAX], tmp[GUS_PATH_MAX];
    Out *o = (Out *)mem_pcalloc(sizeof *o);
    SyState **s = (SyState **)mem_pcalloc((u16)(n * (int)sizeof *s));
    OsFile f = GE_NOMEM;
    u32 done = 0;
    int i, rc = n > 0 ? GE_NOMEM : GE_NOTFOUND;

    tmp[0] = 0;
    if (o != NULL && s != NULL && n > 0) {
        o->all = all != 0;
        o->io = (u8 *)mem_palloc(SY_IO);
        o->in = (u8 *)mem_palloc(SY_IO);
        o->line = (char *)mem_palloc(SY_LINE);
        if (o->io != NULL && o->in != NULL && o->line != NULL)
            rc = sy_beside(tmp, sizeof tmp, file);
        if (rc == GE_OK) {
            f = os_open(tmp, OS_WR | OS_CREATE | OS_EXCL);
            rc = f < 0 ? (int)f : GE_OK;
        }
    }
    if (rc == GE_OK) {
        io_wr_file(&o->w, f, o->io, SY_IO);
        io_write(&o->w, SY_MAGIC, SY_MAGIC_LEN);
    }
    for (i = 0; i < n && rc == GE_OK; i++) {
        rc = os_path_abs(path, sizeof path, doc[i]);
        s[i] = rc == GE_OK ? sy_state_new() : NULL;
        if (rc == GE_OK && s[i] == NULL)
            rc = GE_NOMEM;
        if (rc == GE_OK)
            rc = state_for(s[i], path, peer);
        if (rc == GE_OK && i == 0) {
            sy_put_text(&o->w, s[0]->me);
            sy_put_text(&o->w, peer);
            sy_put32(&o->w, os_time());
            io_put_varint(&o->w, (u32)n);
        }
        if (rc == GE_OK && sy_tell != NULL) {
            app_tell_from(done);
            done += app_file_size(path);
        }
        if (rc == GE_OK)
            rc = put_doc(o, s[i], path);
        if (rc == GE_OK)
            rc = io_wr_err(&o->w);
        if (rc != GE_OK && rc != GE_CANCEL)
            sy_line(sum, STR_SY_FAILED, os_path_base(doc[i]), 0);
    }
    if (f >= 0) {
        io_putc(&o->w, 'E');
        if (rc == GE_OK)
            rc = io_flush(&o->w);
        os_close(f);
        if (rc == GE_OK)
            rc = seal(tmp, o->in);
        if (rc == GE_OK)
            rc = os_rename(tmp, file);
        if (rc != GE_OK)
            os_remove(tmp);
    }
    /* A state that cannot be kept only makes the next packet longer. */
    for (i = 0; s != NULL && i < n; i++) {
        if (rc == GE_OK && s[i] != NULL) {
            sy_state_save(s[i]);
            sy_line(sum, STR_SY_PACKED, os_path_base(s[i]->path), 0);
        }
        sy_state_free(s[i]);
    }
    if (o != NULL) {
        mem_pfree(o->line);
        mem_pfree(o->in);
        mem_pfree(o->io);
    }
    mem_pfree(o);
    mem_pfree(s);
    return rc;
}
