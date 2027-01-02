/* docjrnl.c -- the journal file: appending, reading, cutting, and the dump
 * and check tools. Format: docs/formats/gj.md. */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

#define JR_SHARED 4         /* of a document that is or was attached to a server */
#define JR_VERSION 3        /* 1: SNAPSHOT and RECOVER had a CRC-32,
                             * 1 and 2: no holder in the header */
#define BODY_MIN 5          /* kind, flags and three one-byte varints */
#define SNAP_MAX 33         /* bytes of a SNAPSHOT entry at most */
#define HEAD_MAX 19         /* length, kind, flags and three varints */

u32 jr_syncs;

/* The window may hold what is gone now, or belong to a handle whose number
 * will be used again. */
void jr_forget(void)
{
    if (doc_bufs != NULL)
        doc_bufs->win_f = -1;
}

static const u8 magic[4] = { 'G', 'U', 'S', 'J' };

/* ---- appending ---- */

int jr_write(Journal *j)
{
    i32 at;
    i16 w;

    if (j->len == 0)
        return GE_OK;
    /* Reading for undo moves the file position. */
    at = os_seek(j->f, (i32)j->size, OS_SEEK_SET);
    if (at < 0)
        return (int)at;
    w = os_write(j->f, j->buf, j->len);
    if (w < 0)
        return w;
    j->size += j->len;
    j->len = 0;
    j->wr_timed = 0;
    j->unsynced = 1;
    return GE_OK;
}

int jr_sync(Journal *j)
{
    int rc = jr_write(j);

    if (rc == GE_OK && j->unsynced) {
        jr_syncs++;
        rc = os_sync(j->f);
        if (rc == GE_OK)
            j->unsynced = j->sy_timed = 0;
    }
    return rc;
}

void jr_close(Journal *j)
{
    if (j->f >= 0)
        os_close(j->f);
    jr_forget();
    j->f = -1;
    j->size = 0;
    j->len = 0;
    j->unsynced = 0;
    j->fresh = j->wr_timed = j->sy_timed = 0;
}

void jr_drop(Journal *j, const char *path)
{
    if (j->f >= 0)
        os_close_remove(j->f, path);
    j->f = -1;
    jr_close(j);
}

/* Adds bytes, writing the buffer whenever it is full. */
static int put_bytes(Journal *j, const u8 *p, u16 n)
{
    while (n > 0) {
        u16 k = (u16)(JR_BUF - j->len);

        if (k == 0) {
            int rc = jr_write(j);

            if (rc != GE_OK)
                return rc;
            continue;
        }
        if (k > n)
            k = n;
        memcpy(j->buf + j->len, p, k);
        j->len = (u16)(j->len + k);
        p += k;
        n = (u16)(n - k);
    }
    return GE_OK;
}

int jr_append(Journal *j, int kind, int flags, u32 rev, u32 time, u32 author,
              const u8 *data, u16 n)
{
    u8 head[HEAD_MAX], tail[2];
    u8 *p, *at;
    u32 start;
    u16 crc, hn;
    /* All but the long ones are made where they go. */
    const int here = n <= JR_BUF - HEAD_MAX - 2;
    int rc;

    if (here && (u16)(j->len + HEAD_MAX + n + 2) > JR_BUF) {
        rc = jr_write(j);
        if (rc != GE_OK)
            return rc;
    }
    at = here ? j->buf + j->len : head;
    p = at + 2;
    *p++ = (u8)kind;
    *p++ = (u8)flags;
    p += gus_vput(p, rev);
    p += gus_vput(p, time);
    p += gus_vput(p, author);
    hn = (u16)(p - at);
    gus_put16(at, (u16)(hn - 2 + n));
    if (here) {
        memcpy(p, data, n);
        gus_put16(p + n, gus_crc16(0xFFFF, at + 2, (u16)(hn - 2 + n)));
        j->len = (u16)(j->len + hn + n + 2);
        j->fresh = 1;
        return GE_OK;
    }
    crc = gus_crc16(0xFFFF, head + 2, (u16)(hn - 2));
    gus_put16(tail, gus_crc16(crc, data, n));
    rc = jr_write(j);
    if (rc != GE_OK)
        return rc;
    j->fresh = 1;
    start = j->size;
    rc = put_bytes(j, head, hn);
    if (rc == GE_OK)
        rc = put_bytes(j, data, n);
    if (rc == GE_OK)
        rc = put_bytes(j, tail, 2);
    if (rc != GE_OK) {
        /* Only an entry longer than the empty buffer gets here. */
        j->size = start;
        j->len = 0;
    }
    return rc;
}

u16 jr_head_put(u8 *b, const char *type, const DocLockInfo *holder)
{
    u16 n = (u16)GUS_MIN(strlen(type), JR_NAME_MAX - 1);

    memcpy(b, magic, 4);
    b[4] = JR_VERSION;
    b[5] = (u8)n;
    memcpy(b + 6, type, n);
    n = (u16)(n + 6);
    gus_put16(b + n, gus_crc16(0xFFFF, b, n));
    n = (u16)(n + 2);
    memset(b + n, 0, JR_HOLDER);
    if (holder != NULL)
        lk_line((char *)b + n, JR_HOLDER, holder);
    return (u16)(n + JR_HOLDER);
}

/* Gives a header at b the version of shared documents. */
static void head_share(u8 *b)
{
    const u16 n = (u16)(6 + b[5]);

    b[4] = JR_SHARED;
    gus_put16(b + n, gus_crc16(0xFFFF, b, n));
}

int jr_head_get(const u8 *b, u16 n, JrHead *h)
{
    u16 k;

    if (n < 6 || memcmp(b, magic, 4) != 0)
        return GE_FORMAT;
    if (b[4] < 1 || b[4] > JR_SHARED)
        return GE_VERSION;
    k = b[5];
    if (k >= JR_NAME_MAX || n < k + 8U ||
        gus_get16(b + 6 + k) != gus_crc16(0xFFFF, b, (u16)(6 + k)))
        return GE_FORMAT;
    memcpy(h->type, b + 6, k);
    h->type[k] = '\0';
    h->len = (u16)(k + 8);
    h->holder = 0;
    h->shared = (u8)(b[4] == JR_SHARED);
    if (b[4] >= 3) {
        h->holder = h->len;
        h->len = (u16)(h->len + JR_HOLDER);
    }
    return n < h->len ? GE_FORMAT : GE_OK;
}

int jr_create(Journal *j, const char *path, const char *type, int mode)
{
    OsFile f = os_open(path, OS_RDWR | OS_CREATE | mode);

    if (f < 0)
        return f;
    j->f = f;
    j->size = 0;
    j->unsynced = 0;
    j->fresh = j->wr_timed = j->sy_timed = 0;
    j->len = jr_head_put(j->buf, type, NULL);
    if (j->shared)
        head_share(j->buf);
    return GE_OK;
}

int jr_restart(Journal *j, const char *type, const DocLockInfo *holder)
{
    int rc;

    jr_forget();
    j->size = 0;
    j->len = jr_head_put(j->buf, type, holder);
    if (j->shared)
        head_share(j->buf);
    rc = jr_write(j);
    return rc == GE_OK ? os_truncate(j->f, j->size) : rc;
}

int jr_share(Journal *j)
{
    u8 b[6 + JR_NAME_MAX + 2];
    JrHead h;
    i16 n;
    u16 len;
    int rc = jr_write(j);

    if (rc != GE_OK)
        return rc;
    if (os_seek(j->f, 0, OS_SEEK_SET) != 0)
        return GE_IO;
    jr_forget();
    n = os_read(j->f, doc_iobuf, JR_HEAD_MAX);
    rc = n < 0 ? n : jr_head_get(doc_iobuf, (u16)n, &h);
    if (rc != GE_OK)
        return rc;
    if (h.holder == 0)
        return GE_VERSION;
    j->shared = 1;
    if (doc_iobuf[4] == JR_SHARED)
        return GE_OK;
    len = h.holder;
    memcpy(b, doc_iobuf, len);
    head_share(b);
    /* One write of a few bytes in one sector: all of it reaches the disk, or
     * nothing. */
    if (os_seek(j->f, 0, OS_SEEK_SET) != 0 || os_write(j->f, b, len) != (i16)len)
        rc = GE_IO;
    if (rc == GE_OK)
        rc = os_sync(j->f);
    if (rc != GE_OK)
        j->shared = 0;
    return rc;
}

int jr_server(Journal *j, u32 rev, u32 time, u32 author, int what, int n, u32 a,
              u32 b, u32 c)
{
    u8 p[JRS_MAX];
    u16 len = 1;

    p[0] = (u8)what;
    if (n > 0)
        len = (u16)(len + gus_vput(p + len, a));
    if (n > 1)
        len = (u16)(len + gus_vput(p + len, b));
    if (n > 2)
        len = (u16)(len + gus_vput(p + len, c));
    return jr_append(j, JR_SERVER, 0, rev, time, author, p, len);
}

/* ---- reading ---- */

int jr_rd_open(JrReader *jr, OsFile f, u32 off, u32 limit)
{
    i32 at = os_seek(f, (i32)off, OS_SEEK_SET);

    if (at < 0)
        return (int)at;
    io_rd_file(&jr->r, f, doc_iobuf, 512);
    jr->base = off;
    jr->limit = limit;
    return GE_OK;
}

void jr_rd_mem(JrReader *jr, const u8 *p, u16 n, u32 off)
{
    io_rd_mem(&jr->r, p, n);
    jr->base = off;
    jr->limit = off + n;
}

int jr_rd_near(JrReader *jr, const Journal *j, u32 off, u32 limit)
{
    DocBufs *b = doc_bufs;

    if (limit > j->size || limit - off > JR_WINDOW)
        return jr_rd_open(jr, j->f, off, GUS_MIN(limit, j->size));
    if (b->win_f != j->f || off < b->win_off ||
        limit > b->win_off + b->win_len) {
        /* Going forward (redo) the window starts here, else it ends here. */
        u32 from = b->win_f == j->f && off >= b->win_off ? off
                   : limit > JR_WINDOW ? limit - JR_WINDOW : 0;
        i32 at = os_seek(j->f, (i32)from, OS_SEEK_SET);
        i16 n;

        b->win_f = -1;
        if (at < 0)
            return (int)at;
        n = os_read(j->f, b->win, (u16)GUS_MIN(j->size - from, JR_WINDOW));
        if (n < 0)
            return n;
        if (from + (u32)n < limit)
            return GE_IO;
        b->win_f = j->f;
        b->win_off = from;
        b->win_len = (u16)n;
    }
    jr_rd_mem(jr, b->win + (u16)(off - b->win_off), (u16)(limit - off), off);
    return GE_OK;
}

/* A read that came up short: damage, unless the system reported an error. */
static int short_read(const JrReader *jr)
{
    return io_rd_err(&jr->r) != GE_OK ? io_rd_err(&jr->r) : GE_FORMAT;
}

int jr_rd_header(JrReader *jr, JrHead *h)
{
    u8 b[JR_HEAD_MAX];
    u16 n;

    if (io_read(&jr->r, b, 6) != GE_OK)
        return short_read(jr);
    n = b[5] < JR_NAME_MAX ? (u16)(b[5] + 2) : 0;
    if (b[4] >= 3)
        n = (u16)(n + JR_HOLDER);
    /* No journal: do not read on, it may be shorter than that. */
    if (memcmp(b, magic, 4) == 0 && io_read(&jr->r, b + 6, n) != GE_OK)
        return short_read(jr);
    return jr_head_get(b, (u16)(6 + n), h);
}

/* How much of an entry is wanted. */
#define ALL 0
#define BRIEF 1             /* of a long operation all but its data */
#define PLACE 2             /* of an operation kind and place; no CRC */

/* Takes the head of the entry apart that lies from p on. Returns its payload, or
 * NULL if it is damaged. */
static const u8 *take_head(JrEntry *e, const u8 *p, const u8 *end)
{
    int k1, k2, k3;

    e->kind = p[0];
    e->flags = p[1];
    p += 2;
    k1 = gus_vget(p, end, &e->rev);
    p += k1;
    k2 = gus_vget(p, end, &e->time);
    p += k2;
    k3 = gus_vget(p, end, &e->author);
    return k1 == 0 || k2 == 0 || k3 == 0 ? NULL : p + k3;
}

/* Reads the rest of an entry that is too long for doc_opbuf, in pieces. Only an
 * operation can be. */
static int next_long(JrReader *jr, JrEntry *e, u16 len, int how)
{
    u8 *const body = doc_opbuf;
    u8 tail[2];
    u16 left = len, k, crc = 0xFFFF;
    int good = 0;

    for (; left > 0; left = (u16)(left - k)) {
        k = GUS_MIN(left, doc_bufs->op_size);
        if (io_read(&jr->r, body, k) != GE_OK)
            return short_read(jr);
        if (left == len)
            good = take_head(e, body, body + k) != NULL && e->kind == JR_OP;
        if (!good)
            return GE_FORMAT;
        if (how == BRIEF)
            crc = gus_crc16(crc, body, k);
    }
    if (io_read(&jr->r, tail, 2) != GE_OK)
        return short_read(jr);
    if (how == BRIEF && crc != gus_get16(tail))
        return GE_FORMAT;
    e->data = body;
    e->n = 0;
    e->end = e->off + len + 4;
    return GE_OK;
}

static int next(JrReader *jr, JrEntry *e, int how)
{
    u8 lenb[2];
    u8 *body;
    u32 left;
    u16 len;

    e->off = jr->base + io_rd_tell(&jr->r);
    if (e->off >= jr->limit)
        return GE_EOF;
    left = jr->limit - e->off;
    if (left < 2)
        return GE_FORMAT;
    if (io_read(&jr->r, lenb, 2) != GE_OK)
        return short_read(jr);
    len = gus_get16(lenb);
    if (len < BODY_MIN || len > JR_BODY_MAX - 2 || (u32)len + 4 > left)
        return GE_FORMAT;
    if (len + 2U > doc_bufs->op_size) {
        if (how != ALL)
            return next_long(jr, e, len, how);
        if (doc_op_grow() != GE_OK)
            return GE_NOMEM;
    }
    body = doc_opbuf;
    if (io_read(&jr->r, body, (u16)(len + 2)) != GE_OK)
        return short_read(jr);
    if (!(how == PLACE && body[0] == JR_OP) &&
        gus_crc16(0xFFFF, body, len) != gus_get16(body + len))
        return GE_FORMAT;
    e->data = take_head(e, body, body + len);
    if (e->data == NULL)
        return GE_FORMAT;
    e->n = (u16)(body + len - e->data);
    e->end = e->off + len + 4;
    return GE_OK;
}

int jr_next(JrReader *jr, JrEntry *e)
{
    return next(jr, e, ALL);
}

int jr_brief(JrReader *jr, JrEntry *e)
{
    return next(jr, e, BRIEF);
}

int jr_skim(JrReader *jr, JrEntry *e)
{
    IoRd *r = &jr->r;
    const u8 *p = r->data + r->pos;
    u16 have = (u16)(r->len - r->pos), len;

    if (have > 4 && (p[2] == JR_OP || p[2] == JR_SERVER)) {
        len = gus_get16(p);
        e->off = jr->base + io_rd_tell(r);
        e->end = e->off + len + 4;
        if (len >= BODY_MIN && len <= have - 4 && e->end <= jr->limit) {
            e->kind = p[2];
            r->pos = (u16)(r->pos + len + 4);
            return GE_OK;
        }
    }
    return next(jr, e, PLACE);
}

int jr_pass(JrReader *jr, JrEntry *e)
{
    const IoRd *r = &jr->r;

    return r->len - r->pos > 4 && r->data[r->pos + 2] == JR_OP ? jr_skim(jr, e)
                                                               : jr_brief(jr, e);
}

int jr_get_state(const JrEntry *e, JrState *s)
{
    const u8 *p = e->data + JR_ID, *end = e->data + e->n;
    u32 back;
    int k;

    if (e->n < JR_ID)
        return 0;
    s->id.size = gus_get32(e->data);
    s->id.a = gus_get32(e->data + 4);
    s->id.b = gus_get32(e->data + 8);
    s->at = e->end;
    s->ops = 0;
    if (e->n == JR_ID)
        return 1;
    k = gus_vget(p, end, &back);
    if (k == 0 || back > e->off || gus_vget(p + k, end, &s->ops) == 0)
        return 0;
    s->at = e->off - back;
    return 1;
}

int jr_tail(OsFile f, u32 end, JrEntry *e, JrState *st)
{
    /* Bytes of a SNAPSHOT entry: 18 and three varints. */
    enum { SHORTEST = 18 + 3 };
    u8 tail[SNAP_MAX];
    JrReader jr;
    u16 n;

    if (end < SNAP_MAX || os_seek(f, (i32)(end - SNAP_MAX), OS_SEEK_SET) < 0 ||
        os_read(f, tail, SNAP_MAX) != SNAP_MAX)
        return 0;
    for (n = SHORTEST; n <= SNAP_MAX; n++) {
        jr_rd_mem(&jr, tail + SNAP_MAX - n, n, end - n);
        if (jr_next(&jr, e) == GE_OK && e->end == end &&
            e->kind == JR_SNAPSHOT && e->n == JR_ID)
            return jr_get_state(e, st);
    }
    return 0;
}

int jr_resync(OsFile f, u32 *off, u32 end)
{
    JrReader jr;
    JrEntry e;
    i16 n;
    u16 i;

    for (; *off < end; *off += (u32)(n - SNAP_MAX)) {
        if (os_seek(f, (i32)*off, OS_SEEK_SET) < 0)
            return GE_IO;
        n = os_read(f, doc_iobuf, sizeof doc_iobuf);
        if (n < 0)
            return n;
        for (i = 0; i + 4 < n; i++) {
            if (doc_iobuf[i] != 0 || doc_iobuf[i + 2] != JR_SNAPSHOT ||
                doc_iobuf[i + 1] > SNAP_MAX)
                continue;
            jr_rd_mem(&jr, doc_iobuf + i, (u16)GUS_MIN(n - i, SNAP_MAX),
                      *off + i);
            if (jr_next(&jr, &e) == GE_OK && e.n == JR_ID) {
                *off += i;
                return GE_OK;
            }
        }
        if (n <= SNAP_MAX)
            break;
    }
    return GE_NOTFOUND;
}

/* ---- cutting ---- */

int jr_alt_path(char *buf, u16 size, const char *jpath, char which)
{
    u16 n = gus_strlcpy(buf, jpath, size);

    if (n + 2U > size || n == 0)
        return GE_TOOBIG;
    if (os_names_83()) {
        buf[n - 1] = (char)gus_toupper(which);
    } else if (which == 's') {
        buf[n - 1] = which;             /* .gs */
    } else {
        buf[n] = which;
        buf[n + 1] = '\0';
    }
    return GE_OK;
}

int jr_copy(OsFile src, u32 off, u32 end, OsFile dst)
{
    i32 at = os_seek(src, (i32)off, OS_SEEK_SET);

    if (at < 0)
        return (int)at;
    while (off < end) {
        u16 k = (u16)GUS_MIN(end - off, sizeof doc_iobuf);
        i16 n = os_read(src, doc_iobuf, k);

        if (n == 0)
            return GE_EOF;
        if (n > 0)
            n = os_write(dst, doc_iobuf, (u16)n);
        if (n < 0)
            return n;
        off += (u32)n;
    }
    return GE_OK;
}

/* Where a journal goes that is set aside: over the last one that was. A file
 * that is no journal belongs to the user, which can only be on DOS. */
static int aside_path(char *buf, u16 size, const char *jpath)
{
    const char *which = os_names_83() ? "O6789" : "o";
    u8 b[4];
    OsFile f;
    i16 n;
    int rc = GE_EXISTS;

    for (; *which; which++) {
        rc = jr_alt_path(buf, size, jpath, *which);
        if (rc != GE_OK || !os_names_83())
            return rc;
        f = os_open(buf, OS_RD);
        if (f == GE_NOTFOUND)
            return GE_OK;
        n = f >= 0 ? os_read(f, b, 4) : 0;
        if (f >= 0)
            os_close(f);
        if (n == 4 && memcmp(b, magic, 4) == 0)
            return GE_OK;
        rc = GE_EXISTS;
    }
    return rc;
}

int jr_keep_aside(const Journal *j, u32 size, const char *jpath)
{
    char old[GUS_PATH_MAX];
    OsFile out;
    int rc = aside_path(old, sizeof old, jpath), rc2;

    if (rc != GE_OK)
        return rc;
    out = os_open(old, OS_WR | OS_CREATE | OS_TRUNC);
    if (out < 0)
        return out;
    (void)os_copy_mode(jpath, old);     /* the document may be private */
    rc = jr_copy(j->f, 0, size, out);
    if (rc == GE_OK)
        rc = os_sync(out);
    rc2 = os_close(out);
    return rc != GE_OK ? rc : rc2;
}

int jr_cut(Journal *j, u32 len)
{
    int rc = os_truncate(j->f, len);

    jr_forget();
    if (rc != GE_OK)
        return rc;
    j->size = len;
    j->len = 0;
    j->unsynced = 1;
    return jr_sync(j);
}

/* ---- tools ---- */

static void tool_close(OsFile f)
{
    os_close(f);
    doc_bufs_put();
}

/* Opens a journal file and reads its header. */
static int tool_open(const char *path, OsFile *f, u32 *size, JrReader *jr)
{
    JrHead head;
    i32 end;
    int rc;

    rc = doc_bufs_get();
    if (rc != GE_OK)
        return rc;
    *f = os_open(path, OS_RD);
    if (*f < 0) {
        doc_bufs_put();
        return *f;
    }
    end = os_seek(*f, 0, OS_SEEK_END);
    *size = end < 0 ? 0 : (u32)end;
    rc = end < 0 ? (int)end : jr_rd_open(jr, *f, 0, *size);
    if (rc == GE_OK)
        rc = jr_rd_header(jr, &head);
    if (rc != GE_OK)
        tool_close(*f);
    return rc;
}

static void dump_hex(IoWr *w, const u8 *p, u16 n)
{
    static const char digit[] = "0123456789abcdef";

    for (; n > 0; n--, p++) {
        io_putc(w, digit[*p >> 4]);
        io_putc(w, digit[*p & 15]);
    }
}

/* A name inside a payload, as printable text. */
static void dump_name(IoWr *w, const u8 *p, const u8 *end)
{
    u32 len = 0;

    p += gus_vget(p, end, &len);
    io_putc(w, '"');
    for (; p < end && len > 0; p++, len--)
        io_putc(w, *p < ' ' || *p == 127 ? '?' : *p);
    io_putc(w, '"');
}

static void dump_entry(IoWr *w, const JrEntry *e)
{
    static const char *const kinds[] = { "?", "AUTHOR", "SNAPSHOT", "OP",
                                         "NAME", "RECOVER", "WORD", "POINT",
                                         "SERVER" };
    static const char *const server[] = { "?", "rev", "ack", "sent", "clean",
                                          "detached", "back", "batch",
                                          "merge", "done" };
    /* JOIN UNDO REDO NOUNDO, and if it has any of them DERIVED REMOTE */
    static const char marks[] = "JURNDO";
    const u8 *end = e->data + e->n;
    char day[12], hm[8];
    GusDate t;
    JrState st;
    u32 v = 0;
    int i;

    gus_date_from_time(e->time, &t);
    gus_fmt_date(day, &t);
    gus_fmt_hm(hm, &t);
    io_printf(w, "%lu %s ", (unsigned long)e->off,
              e->kind <= JR_SERVER ? kinds[e->kind] : kinds[0]);
    for (i = 0; i < (e->flags >> 4 != 0 ? 6 : 4); i++)
        io_putc(w, e->flags & (1 << i) ? marks[i] : '-');
    io_printf(w, " rev=%lu %s %s:%02d author=%lu ", (unsigned long)e->rev,
              day, hm, (int)t.sec, (unsigned long)e->author);
    if (e->kind == JR_AUTHOR || e->kind == JR_WORD) {
        i = gus_vget(e->data, end, &v);
        io_printf(w, "%lu=", (unsigned long)v);
        dump_name(w, e->data + i, end);
    } else if (e->kind == JR_NAME) {
        dump_name(w, e->data, end);
    } else if (e->kind == JR_SERVER && e->n > 0) {
        const u8 *p = e->data + 1;

        io_printf(w, "%s", *e->data <= JRS_DONE ? server[*e->data] : server[0]);
        for (; p < end && (i = gus_vget(p, end, &v)) > 0; p += i)
            io_printf(w, " %lu", (unsigned long)v);
    } else if ((e->kind == JR_SNAPSHOT || e->kind == JR_RECOVER) &&
               jr_get_state(e, &st)) {
        io_printf(w, "size=%lu sum=%08lx%08lx", (unsigned long)st.id.size,
                  (unsigned long)st.id.a, (unsigned long)st.id.b);
        if (e->n > JR_ID)
            io_printf(w, " at=%lu ops=%lu", (unsigned long)st.at,
                      (unsigned long)st.ops);
    } else if ((e->kind == JR_SNAPSHOT || e->kind == JR_RECOVER) &&
               e->n == JR_ID1) {
        io_printf(w, "size=%lu crc=%08lx", (unsigned long)gus_get32(e->data),
                  (unsigned long)gus_get32(e->data + 4));
    } else {
        dump_hex(w, e->data, e->n);
    }
    io_putc(w, '\n');
}

int doc_journal_dump(const char *journal_path, IoWr *w)
{
    JrReader jr;
    JrEntry e;
    OsFile f;
    u32 size;
    int rc = tool_open(journal_path, &f, &size, &jr);

    if (rc != GE_OK)
        return rc;
    while ((rc = jr_next(&jr, &e)) == GE_OK &&
           io_wr_err(w) == GE_OK)
        dump_entry(w, &e);
    tool_close(f);
    if (io_wr_err(w) != GE_OK)
        return io_wr_err(w);
    return rc == GE_EOF ? GE_OK : rc;
}

int doc_journal_check(const char *journal_path, int repair, u32 *entries)
{
    JrReader jr;
    JrEntry e;
    OsFile f;
    u32 size, count = 0;
    int rc, rc2;

    if (entries != NULL)
        *entries = 0;
    /* A file without a good header has no good entry to keep: it is
     * reported and left alone (doc_open sets it aside). */
    rc = tool_open(journal_path, &f, &size, &jr);
    if (rc != GE_OK)
        return rc;
    while ((rc = jr_brief(&jr, &e)) == GE_OK)
        count++;
    tool_close(f);
    if (entries != NULL)
        *entries = count;
    if (rc == GE_EOF)
        return GE_OK;
    if (rc == GE_FORMAT && repair) {
        f = os_open(journal_path, OS_RDWR);
        if (f < 0)
            return f;
        rc2 = os_truncate(f, e.off);
        if (rc2 == GE_OK)
            rc2 = os_sync(f);
        os_close(f);
        if (rc2 != GE_OK)
            return rc2;
    }
    return rc;
}
