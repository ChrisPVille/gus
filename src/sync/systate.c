/* systate.c -- what this machine and another had in common of a document, and
 * small things that both ways need. */
#include "sy_int.h"
#include <string.h>

#define FIRST "%gus sync 1"

/* ================= the table of records ================= */

SyState *sy_state_new(void)
{
    return (SyState *)mem_pcalloc(sizeof(SyState));
}

void sy_state_clear(SyState *s)
{
    u16 i;

    for (i = 0; i < SY_CHUNKS; i++) {
        mem_free(s->chunk[i]);
        s->chunk[i] = 0;
    }
    s->differ = 0;
    s->mine_sum = s->their_sum = 0;
}

void sy_state_free(SyState *s)
{
    if (s != NULL)
        sy_state_clear(s);
    mem_pfree(s);
}

void sy_get(const SyState *s, u32 mine, SyRec *r)
{
    const u32 k = mine / SY_CHUNK;

    if (k >= SY_CHUNKS || s->chunk[k] == 0) {
        memset(r, 0, sizeof *r);
        return;
    }
    *r = ((const SyRec *)mem_lock(s->chunk[k]))[(u16)(mine % SY_CHUNK)];
    mem_unlock(s->chunk[k]);
}

int sy_put(SyState *s, u32 mine, const SyRec *r)
{
    const u32 k = mine / SY_CHUNK;
    const u16 size = (u16)(SY_CHUNK * sizeof(SyRec));
    SyRec *p;

    if (k >= SY_CHUNKS)
        return GE_TOOBIG;
    if (s->chunk[k] == 0) {
        s->chunk[k] = mem_alloc(size);
        if (s->chunk[k] == 0)
            return GE_NOMEM;
        memset(mem_lock(s->chunk[k]), 0, size);
        mem_unlock(s->chunk[k]);
    }
    p = (SyRec *)mem_lock(s->chunk[k]) + (u16)(mine % SY_CHUNK);
    if (p->theirs != 0 && p->theirs != SY_OFFERED && p->theirs != mine)
        s->differ--;
    *p = *r;
    if (r->theirs != 0 && r->theirs != SY_OFFERED && r->theirs != mine)
        s->differ++;
    mem_unlock(s->chunk[k]);
    return GE_OK;
}

u32 sy_mine(const SyState *s, u32 theirs)
{
    const SyRec *p;
    SyRec r;
    u32 mine = 0;
    u16 k, i;

    sy_get(s, theirs, &r);
    if (r.theirs == theirs)
        return theirs;
    /* Nearly always the ids are the same, or no record is known by it. */
    for (k = 0; s->differ > 0 && k < SY_CHUNKS && mine == 0; k++) {
        if (s->chunk[k] == 0)
            continue;
        p = (const SyRec *)mem_lock(s->chunk[k]);
        for (i = 0; i < SY_CHUNK && mine == 0; i++)
            if (p[i].theirs == theirs)
                mine = (u32)k * SY_CHUNK + i;
        mem_unlock(s->chunk[k]);
    }
    return mine;
}

void sy_confirm(SyState *s, u32 seen)
{
    SyRec *p;
    u16 k, i;

    for (k = 0; seen > 0 && k < SY_CHUNKS; k++) {
        if (s->chunk[k] == 0)
            continue;
        p = (SyRec *)mem_lock(s->chunk[k]);
        for (i = 0; i < SY_CHUNK; i++, p++)
            if ((p->flags & SYF_ACK) && p->sent != 0 &&
                (SY_MOD(seen) + 254U - p->sent) % 254 < 127)
                p->flags &= (u8)~SYF_ACK;
        mem_unlock(s->chunk[k]);
    }
}

/* ================= its file ================= */

/* A number of eight hexadecimal digits. */
static u32 hex(const char *s)
{
    u32 v = 0;

    for (; *s; s++)
        v = v << 4 | (u32)(gus_isdigit((u8)*s) ? *s - '0'
                                               : (*s | 32) - 'a' + 10);
    return v;
}

static u32 decimal(const char *s)
{
    i32 v = 0;

    return gus_atoi(s, &v) && v > 0 ? (u32)v : 0;
}

/* Reads the lines at the start. */
static int read_top(SyState *s, IoRd *r)
{
    char line[GUS_PATH_MAX + 16], *v;

    if (io_get_line(r, line, sizeof line, NULL) < 0 ||
        strcmp(line, FIRST) != 0)
        return GE_FORMAT;
    while (io_get_line(r, line, sizeof line, NULL) > 0) {
        v = strchr(line, ' ');
        if (v == NULL)
            continue;
        *v++ = 0;
        if (strcmp(line, "%path") == 0)
            gus_strlcpy(s->path, v, sizeof s->path);
        else if (strcmp(line, "%peer") == 0)
            gus_strlcpy(s->peer, v, sizeof s->peer);
        else if (strcmp(line, "%me") == 0)
            gus_strlcpy(s->me, v, sizeof s->me);
        else if (strcmp(line, "%id") == 0)
            s->id = hex(v);
        else if (strcmp(line, "%out") == 0)
            s->out = decimal(v);
        else if (strcmp(line, "%in") == 0)
            s->in = decimal(v);
        else if (strcmp(line, "%sums") == 0 && strlen(v) == 17) {
            v[8] = 0;
            s->mine_sum = hex(v);
            s->their_sum = hex(v + 9);
        }
    }
    return r->err;
}

static int read_table(SyState *s, IoRd *r)
{
    SyRec e;
    u32 mine;
    int rc, c;

    memset(&e, 0, sizeof e);
    while ((rc = io_get_varint(r, &mine)) == GE_OK && mine != 0) {
        rc = io_get_varint(r, &e.theirs);
        if (rc == GE_OK)
            rc = sy_get32(r, &e.mine_sum);
        if (rc == GE_OK)
            rc = sy_get32(r, &e.their_sum);
        c = io_getc(r);
        if (rc != GE_OK || c < 0)
            return GE_FORMAT;
        e.flags = (u8)(c ? SYF_ACK : 0);
        e.sent = (u8)(c > 1 ? c : 0);
        rc = sy_put(s, mine, &e);
        if (rc != GE_OK)
            return rc;
    }
    return rc == GE_OK ? GE_OK : GE_FORMAT;
}

/* The directory of the states. */
static int state_dir(char *buf, u16 size)
{
    char dir[GUS_PATH_MAX];
    int r = os_dir_config(dir, sizeof dir);

    if (r == GE_OK)
        r = os_path_join(buf, size, dir, "sync");
    if (r == GE_OK) {
        r = os_mkdir(buf);
        if (r == GE_EXISTS)
            r = GE_OK;
    }
    return r;
}

static int same_path(const char *a, const char *b)
{
    return os_names_83() ? gus_stricmp(a, b) == 0 : strcmp(a, b) == 0;
}

int sy_state_find(SyState *s, const char *path, u32 id, const char *peer)
{
    char dir[GUS_PATH_MAX], file[GUS_PATH_MAX], host[SY_NAME];
    OsDirEnt *e;
    OsDir d;
    OsFile f;
    IoRd r;
    u8 *io;
    int rc = state_dir(dir, sizeof dir), found = 0;

    if (rc != GE_OK)
        return rc;
    io = (u8 *)mem_palloc(SY_IO + sizeof *e);
    if (io == NULL)
        return GE_NOMEM;
    e = (OsDirEnt *)(void *)(io + SY_IO);
    rc = os_opendir(&d, dir);
    while (rc == GE_OK && !found && os_readdir(&d, e) == GE_OK) {
        if (gus_stricmp(os_path_ext(e->name), "gsx") != 0 ||
            os_path_join(file, sizeof file, dir, e->name) != GE_OK)
            continue;
        f = os_open(file, OS_RD);
        if (f < 0)
            continue;
        s->in = s->out = 0;
        io_rd_file(&r, f, io, SY_IO);
        if (read_top(s, &r) == GE_OK && gus_stricmp(s->peer, peer) == 0 &&
            (path != NULL ? same_path(s->path, path) : s->id == id)) {
            found = 1;
            gus_strlcpy(s->file, file, sizeof s->file);
            rc = read_table(s, &r);
        }
        os_close(f);
    }
    os_closedir(&d);
    mem_pfree(io);
    if (rc != GE_OK || found)
        return rc;
    memset(s, 0, sizeof *s);
    gus_strlcpy(s->peer, peer, sizeof s->peer);
    rc = os_host_name(host, sizeof host);
    gus_strlcpy(s->me, app_setting("sync.name", rc == GE_OK ? host : "gus"),
                sizeof s->me);
    if (path != NULL)
        gus_strlcpy(s->path, path, sizeof s->path);
    s->id = id;
    return GE_NOTFOUND;
}

int sy_state_save(SyState *s)
{
    char dir[GUS_PATH_MAX], tmp[GUS_PATH_MAX], name[16];
    const SyRec *p;
    u8 *io;
    OsFile f;
    IoWr w;
    SyRec e;
    u32 k;
    u16 i;
    int rc = state_dir(dir, sizeof dir);

    if (rc == GE_OK && s->file[0] == 0) {
        for (i = 0; s->peer[i]; i++)
            name[i % 8] = (char)gus_tolower((u8)s->peer[i]);
        k = s->id ^ gus_crc32(0, (const u8 *)name, GUS_MIN(i, 8));
        gus_fmt(name, sizeof name, "%08lx.gsx", (unsigned long)k);
        rc = os_path_join(s->file, sizeof s->file, dir, name);
    }
    if (rc == GE_OK)
        rc = os_path_join(tmp, sizeof tmp, dir, "new.tmp");
    if (rc != GE_OK)
        return rc;
    io = (u8 *)mem_palloc(SY_IO);
    f = io != NULL ? os_open(tmp, OS_WR | OS_CREATE | OS_TRUNC) : GE_NOMEM;
    if (f < 0) {
        mem_pfree(io);
        return (int)f;
    }
    io_wr_file(&w, f, io, SY_IO);
    io_printf(&w, "%s\n%%path %s\n", FIRST, s->path);
    io_printf(&w, "%%peer %s\n%%me %s\n", s->peer, s->me);
    io_printf(&w, "%%id %08lx\n%%out %lu\n%%in %lu\n", (unsigned long)s->id,
              (unsigned long)s->out, (unsigned long)s->in);
    io_printf(&w, "%%sums %08lx %08lx\n\n", (unsigned long)s->mine_sum,
              (unsigned long)s->their_sum);
    for (k = 0; k < SY_CHUNKS; k++) {
        if (s->chunk[k] == 0)
            continue;
        for (i = 0; i < SY_CHUNK; i++) {
            p = (const SyRec *)mem_lock(s->chunk[k]);
            e = p[i];
            mem_unlock(s->chunk[k]);
            if (e.theirs == 0)
                continue;
            io_put_varint(&w, k * SY_CHUNK + i);
            io_put_varint(&w, e.theirs);
            sy_put32(&w, e.mine_sum);
            sy_put32(&w, e.their_sum);
            /* 0; 1: to be told; else that and SY_MOD() of the packet. */
            io_putc(&w, e.flags & SYF_ACK ? GUS_MAX(e.sent, 1) : 0);
        }
    }
    io_putc(&w, 0);
    rc = io_flush(&w);
    i = (u16)os_close_sync(f);
    mem_pfree(io);
    if (rc == GE_OK && i != 0)
        rc = (i16)i;
    if (rc == GE_OK)
        rc = os_rename(tmp, s->file);
    if (rc != GE_OK)
        os_remove(tmp);
    return rc;
}

/* ================= texts ================= */

u32 sy_sum(const u8 *p, u16 n)
{
    u32 c;

    while (n > 0 && p[n - 1] == '\t')
        n--;
    c = gus_crc32(0, p, n);
    return c != 0 ? c : 1;
}

int sy_file_sum(const char *path, u32 *sum, u32 *size, int *text, IoWr *w)
{
    OsFile f = os_open(path, OS_RD);
    u8 *buf;
    i16 n;
    u16 i, k;
    int rc;

    *sum = 0;
    *size = 0;
    if (f < 0)
        return (int)f;
    buf = (u8 *)mem_palloc(SY_IO);
    rc = buf != NULL ? GE_OK : GE_NOMEM;
    *text = -1;
    while (rc == GE_OK && (n = os_read(f, buf, SY_IO)) != 0) {
        if (n < 0) {
            rc = n;
            break;
        }
        if (*text < 0)
            *text = n >= 4 && memcmp(buf, "%gus", 4) == 0;
        for (i = k = 0; i < (u16)n; i++)
            if (!*text || buf[i] != '\r')
                buf[k++] = buf[i];
        *sum = gus_crc32(*sum, buf, k);
        *size += k;
        if (w != NULL)
            io_write(w, buf, k);
        if (sy_tell != NULL && sy_tell(*size) != 0)
            rc = GE_CANCEL;
    }
    mem_pfree(buf);
    os_close(f);
    if (*text < 0)
        *text = 0;
    if (*sum == 0)
        *sum = 1;
    return rc == GE_OK && w != NULL ? io_wr_err(w) : rc;
}

int sy_beside(char *buf, u16 size, const char *path)
{
    char base[OS_NAME_MAX], end[OS_NAME_MAX];
    const char *ext = os_path_ext(path);
    OsStat st;
    u16 stem, keep, i;

    gus_strlcpy(base, os_path_base(path), sizeof base);
    stem = (u16)strlen(base);
    if (*ext)
        stem = (u16)(stem - strlen(ext) - 1);
    for (i = 1; i < 100; i++) {
        gus_fmt(end, sizeof end, "-%u%s%s", (unsigned)i, *ext ? "." : "",
                ext);
        keep = os_names_83() ? (u16)(i < 10 ? 6 : 5) : 50;
        base[GUS_MIN(stem, keep)] = 0;
        gus_strlcpy(buf, path, size);
        buf[GUS_MIN((u16)(os_path_base(path) - path), size - 1)] = 0;
        if (gus_strlcat(buf, base, size) >= size ||
            gus_strlcat(buf, end, size) >= size)
            return GE_TOOBIG;
        if (os_stat(buf, &st) == GE_NOTFOUND)
            return GE_OK;
    }
    return GE_EXISTS;
}

/* ================= pieces of a packet ================= */

void sy_put_text(IoWr *w, const char *s)
{
    const u16 n = (u16)strlen(s);

    io_put_varint(w, n);
    io_write(w, s, n);
}

int sy_get_text(IoRd *r, char *buf, u16 size)
{
    u32 n;
    int rc = io_get_varint(r, &n);

    if (rc != GE_OK || n >= size)
        return GE_FORMAT;
    buf[n] = 0;
    return n > 0 ? io_read(r, buf, (u16)n) : GE_OK;
}

void sy_put32(IoWr *w, u32 v)
{
    u8 b[4];

    b[0] = (u8)(v >> 24);
    b[1] = (u8)(v >> 16);
    b[2] = (u8)(v >> 8);
    b[3] = (u8)v;
    io_write(w, b, 4);
}

int sy_get32(IoRd *r, u32 *v)
{
    u8 b[4];
    int rc = io_read(r, b, 4);

    *v = (u32)b[0] << 24 | (u32)b[1] << 16 | (u32)b[2] << 8 | b[3];
    return rc;
}
