/* docmerge.c -- a client of a shared document that was away for long, had more to
 * send than goes into memory, or starts again (docs/phase3/transform.md, 3.5 and 8).
 *
 * All of these are one thing. The journal has what we did since the last clean
 * point; the server is asked for what the others did since then, and it is put aside
 * in a file until all of it is there. Then, in one go:
 *   1. Ours is read from the journal and carried over what the others did, each
 *      operation at the place where it was made. Nothing changes: the user can stop
 *      it, and what does not go together is found here.
 *   2. He is asked about that.
 *   3. All since the clean point is taken back, the others' is applied as the server
 *      has it, and ours again, as it is now.
 * The third step lies between two entries of the journal, and without the second of
 * them doc_open() forgets all of it. So after a crash at any moment the document is
 * as it was before, and the whole begins again. The file is never needed then. */
#include "doc_int.h"
#include "doclink.h"
#include "guscore.h"
#include <string.h>

#define CHUNK 4000U             /* bytes of a list; undo steps are not divided */
#define SQUEEZE 16              /* of fewer operations it is not worth it */
#define CHUNKS 4000             /* lists */
#ifdef GUS_DOS
#define CHUNK_MOST 16000U
#define SPOOL_MAX 1000000UL     /* bytes of what the others did */
#else
#define CHUNK_MOST 24000U
#define SPOOL_MAX 16000000UL
#endif
#define HEAD 21                 /* of an item in the file */
#define SPOOL_HEAD 8
#define BACK 16                 /* operations that an undo is known to belong to */

static const u8 spool_magic[SPOOL_HEAD] = { 'G', 'U', 'S', 'O', 1, 0, 0, 0 };

typedef struct DocMerge {
    u32 rev;                    /* the others' is there up to this one */
    u32 refused;                /* a batch of ours that the server does not want,
                                 * or 0 */
    u8 running;                 /* the three steps are being done: what comes now */
    u8 missed, down;            /* is not taken, or the line has gone */
    u8 own;                     /* there was something of ours in any case */
    OsFile f;                   /* -1: none */
    u32 size;
    u16 items;                  /* in it */
    /* Ours, in several lists one after the other. */
    DocOps *w;
    u16 nw, cap;
    u16 nf;                     /* so many of them are the batch under way, */
    u32 fseq;                   /* with this number */
    u8 close;                   /* the next operation begins another list */
    /* The journal. */
    u32 at, end;                /* read up to here; its end */
    u32 last;                   /* the last revision that is in it */
    u32 seq;                    /* the last batch of ours that the server has */
    u32 tail;                   /* only our own operations from here on, */
    u16 tail_ops;               /* so many */
    u16 tail_steps;             /* and so many steps */
    u16 tail_undone;            /* steps there that an undo took back, and these
                                 * undos */
    u8 tail_done;
    u8 sent_first;              /* and what is left when they come was in them */
    u8 unknown;                 /* the server has batches of ours that the journal
                                 * does not know of */
    u8 skip;                    /* what comes takes something back */
    u32 sent_at, sent_end, sent_seq;    /* the next batch that was sent: its
                                 * entry, where what belongs to it ends, its
                                 * number; 0: none */
    u16 split;                  /* lists before sent_end + 1; 0: it is not reached */
    /* What came of it. */
    DocOps gone;                /* of ours, since it does not go together */
    u8 all_gone;                /* and everything that comes now */
    u8 step_gone;               /* the step that is being read */
    u32 back[BACK];             /* the entries of the last operations of the last */
    u8 nback;                   /* list, so many */
    u16 lost, steps;            /* steps: gone, and all */
    u16 packed;                 /* steps that are one now, the last; */
    u8 packed_gone;
    u8 kept;                    /* the copy is written */
    u16 asked;                  /* so many of them he knows of */
    u16 theirs, both;
    char of[20];
    DocOps comments;            /* others' operations for doc_kind_of */
    MemH notes;
    u16 nnotes;
    char path[GUS_PATH_MAX];
    char copy[GUS_PATH_MAX];
} DocMerge;

/* ================= where the journal is ================= */

/* Takes the numbers of a SERVER entry: what it is, or 0. */
static int numbers(const JrEntry *e, u32 *a, u32 *b)
{
    const u8 *p = e->data + 1, *end = e->data + e->n;
    int k;

    *a = *b = 0;
    if (e->kind != JR_SERVER || e->n == 0)
        return 0;
    k = p < end ? gus_vget(p, end, a) : 0;
    if (k > 0 && p + k < end)
        (void)gus_vget(p + k, end, b);
    return *e->data;
}

int doc_since(Doc *d, DocSince *s)
{
    JrReader jr;
    JrEntry e;
    JrHead h;
    u32 a, b;
    u8 found = 0;
    int rc = jr_write(&d->j);

    memset(s, 0, sizeof *s);
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, d->j.f, 0, d->j.size);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &h);
    while (rc == GE_OK && (rc = jr_brief(&jr, &e)) == GE_OK) {
        if (e.kind == JR_OP && !(e.flags & JRF_REMOTE)) {
            s->ops = found;
        } else if (e.kind == JR_OP && !s->ops) {
            s->at = e.end;
            s->rev = s->srv;
        }
        switch (numbers(&e, &a, &b)) {
        case JRS_CLEAN:
            found = 1;
            s->ops = s->lost = 0;
            s->at = e.end;
            s->rev = s->srv = a;
            s->seq = GUS_MAX(s->seq, b);
            break;
        case JRS_REV:
            s->srv = a;
            if (!s->ops) {
                s->at = e.end;
                s->rev = a;
            }
            break;
        case JRS_ACK:
            s->srv = b;
            break;
        case JRS_SENT:
            s->seq = a;
            break;
        case JRS_DETACHED:
            s->lost = (u8)(a == 2);
            break;
        }
    }
    if (rc != GE_EOF)
        return rc;
    return found ? GE_OK : GE_NOTFOUND;
}

int doc_unsettled(Doc *d)
{
    DocSince s;

    return d->j.shared && d->j.f >= 0 && !d->later &&
           doc_since(d, &s) == GE_OK && s.ops && !s.lost;
}

/* ================= the file ================= */

/* A name in the settings directory that belongs to this document: what a crash
 * has left there is written over. */
static int spool_path(const Doc *d, char *buf, u16 size)
{
    char dir[GUS_PATH_MAX], name[16];
    u32 crc;
    int rc = os_path_abs(buf, size, d->jpath);

    crc = gus_crc32(0, (const u8 *)buf, (u16)strlen(buf));
    if (rc == GE_OK)
        rc = os_dir_config(buf, size);
    if (rc == GE_OK)
        rc = os_path_join(dir, sizeof dir, buf, "sync");
    if (rc == GE_OK) {
        rc = os_mkdir(dir);
        if (rc == GE_EXISTS)
            rc = GE_OK;
    }
    gus_fmt(name, sizeof name, "%08lx.gso", crc);
    return rc == GE_OK ? os_path_join(buf, size, dir, name) : rc;
}

static int put(DocMerge *m, const void *p, u16 n)
{
    const i16 k = n > 0 ? os_write(m->f, p, n) : 0;

    if (k < 0)
        return k;
    m->size += n;
    return k == (i16)n ? GE_OK : GE_FULL;
}

static int put_list(DocMerge *m, const DocOps *l)
{
    int rc;

    if (l->len == 0)
        return GE_OK;
    rc = put(m, mem_lock(l->h), l->len);
    mem_unlock(l->h);
    return rc;
}

/* Puts a revision behind the others. */
static int item_put(DocMerge *m, const DocMsg *c)
{
    u8 h[HEAD];
    const u16 n = (u16)GUS_MIN(strlen(c->who), 31);
    u16 i;
    const DocOps *l[3];
    int rc = GE_OK;

    l[0] = &c->ops;
    l[1] = &c->names;
    l[2] = &c->notes;
    if (m->size + c->ops.len > SPOOL_MAX || m->items == 0xFFFF)
        return GE_TOOBIG;
    gus_put32(h, c->rev);
    gus_put32(h + 4, c->seq);
    for (i = 0; i < 3; i++) {
        gus_put16(h + 8 + 4 * i, l[i]->len);
        gus_put16(h + 10 + 4 * i, l[i]->n);
    }
    h[20] = (u8)n;
    if (os_seek(m->f, (i32)m->size, OS_SEEK_SET) < 0)
        return GE_IO;
    rc = put(m, h, HEAD);
    if (rc == GE_OK)
        rc = put(m, c->who, n);
    for (i = 0; i < 3 && rc == GE_OK; i++)
        rc = put_list(m, l[i]);
    if (rc == GE_OK)
        m->items++;
    return rc;
}

static void item_free(DocMsg *c)
{
    doc_ops_free(&c->ops);
    doc_ops_free(&c->names);
    doc_ops_free(&c->notes);
}

/* Reads the revision at *pos. who: 32 bytes. head: without the lists. */
static int item_get(const DocMerge *m, u32 *pos, DocMsg *c, char *who, int head)
{
    u8 h[HEAD];
    DocOps *l[3];
    u32 all = HEAD;
    u16 i;

    memset(c, 0, sizeof *c);
    l[0] = &c->ops;
    l[1] = &c->names;
    l[2] = &c->notes;
    if (os_seek(m->f, (i32)*pos, OS_SEEK_SET) < 0 ||
        os_read(m->f, h, HEAD) != HEAD || h[20] > 31 ||
        os_read(m->f, who, h[20]) != h[20])
        return GE_IO;
    who[h[20]] = '\0';
    c->kind = DOC_M_REMOTE;
    c->who = who;
    c->rev = gus_get32(h);
    c->seq = gus_get32(h + 4);
    all += h[20];
    for (i = 0; i < 3; i++) {
        const u16 len = gus_get16(h + 8 + 4 * i);

        all += len;
        if (head || len == 0)
            continue;
        l[i]->h = mem_alloc(len);
        if (l[i]->h == 0) {
            item_free(c);
            return GE_NOMEM;
        }
        l[i]->len = len;
        l[i]->n = gus_get16(h + 10 + 4 * i);
        if (os_read(m->f, mem_lock(l[i]->h), len) != (i16)len) {
            mem_unlock(l[i]->h);
            item_free(c);
            return GE_IO;
        }
        mem_unlock(l[i]->h);
    }
    *pos += all;
    return GE_OK;
}

/* ================= begin and end ================= */

static void drop_lists(DocMerge *m)
{
    u16 i;

    for (i = 0; i < m->nw; i++)
        doc_ops_free(&m->w[i]);
    mem_pfree(m->w);
    m->w = NULL;
    m->nw = m->cap = m->nf = 0;
    doc_ops_free(&m->gone);
    doc_ops_free(&m->comments);
}

void doc_merge_free(Doc *d)
{
    DocMerge *m = d->link->merge;

    if (m == NULL)
        return;
    if (m->running) {           /* the line went while the user was asked */
        m->down = 1;
        return;
    }
    d->link->merge = NULL;
    if (m->f >= 0)
        (void)os_close_remove(m->f, m->path);
    drop_lists(m);
    mem_free(m->notes);
    mem_pfree(m);
}

static void tell(Doc *d, DocTold *t, int what, int why)
{
    t->what = (u8)what;
    t->why = (u8)(why < 0 ? -why : why);
    t->who = "";
    d->link->host->tell(d->link->ctx, d, t);
}

/* It is not to be now. Ours waits in the journal. */
static void later(Doc *d, int why)
{
    DocLink *l = d->link;
    DocTold t;

    if (l->merge != NULL)
        l->merge->running = 0;
    doc_merge_free(d);
    l->state = DOC_S_DETACHED;
    (void)jr_server(&d->j, d->rev, d->clock, d->author, JRS_DETACHED, 0, 0, 0,
                    0);
    memset(&t, 0, sizeof t);
    tell(d, &t, DOC_L_LATER, why);
}

int doc_beside(char *buf, u16 size, const char *path)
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

/* The name for a copy of the document. One without a name gets that of its type, in
 * the home directory; one of the shelf goes to the user's documents, where he finds it. */
static int copy_name(Doc *d, char *buf, u16 size)
{
    char dir[GUS_PATH_MAX], name[GUS_PATH_MAX];
    int rc;

    if (*doc_path(d) && !doc_share(d))
        return doc_beside(buf, size, doc_path(d));
    if (*doc_path(d))
        (void)gus_strlcpy(name, os_path_base(doc_path(d)), sizeof name);
    else
        gus_fmt(name, 40, "%.20s.%.8s", d->type->name, d->type->ext);
    rc = doc_share(d) ? os_dir_data(dir, sizeof dir) : os_dir_home(dir, sizeof dir);
    if (rc == GE_OK)
        rc = os_path_join(buf, size, dir, name);
    gus_strlcpy(name, buf, sizeof name);
    return rc == GE_OK ? doc_beside(buf, size, name) : rc;
}

/* Writes the document as it is into the file m->copy. */
static int write_copy(Doc *d, DocMerge *m)
{
    enum { ROOM = 2048 };
    u8 *buf = (u8 *)mem_palloc(ROOM);
    OsFile f;
    IoWr w;
    int rc, rc2;

    if (buf == NULL)
        return GE_NOMEM;
    f = os_open(m->copy, OS_WR | OS_CREATE | OS_EXCL);
    if (f < 0) {
        mem_pfree(buf);
        return f;
    }
    if (*doc_path(d))
        (void)os_copy_mode(d->path, m->copy);
    io_wr_file(&w, f, buf, ROOM);
    rc = doc_write(d, &w, os_names_83());
    if (rc == GE_OK)
        rc = io_flush(&w);
    rc2 = os_close_sync(f);
    mem_pfree(buf);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK)
        os_remove(m->copy);
    return rc;
}

/* The server does not know any more what happened since then. Our version stays as
 * a file of its own, and the document has to be fetched anew. */
static void too_late(Doc *d)
{
    DocLink *l = d->link;
    DocMerge *m = l->merge;
    int rc;

    if (m->own) {
        rc = copy_name(d, m->copy, sizeof m->copy);
        if (rc == GE_OK)
            rc = write_copy(d, m);
        if (rc == GE_OK)
            l->copy = m->copy;
    }
    m->running = 1;                     /* the name is in there */
    doc_link_fail(d, DOC_L_STALE);
    l->copy = NULL;
    m->running = 0;
    doc_merge_free(d);
}

void doc_merge_begin(Doc *d, u32 refused)
{
    DocLink *l = d->link;
    DocMerge *m;
    DocMsg q;
    int rc;

    m = (DocMerge *)mem_pcalloc(sizeof *m);
    if (m == NULL) {
        l->rest_off = l->clean_off;
    } else {
        m->f = -1;
        m->own = l->rest_off != 0 || l->buf.n + l->fly.n > 0;
        l->merge = m;
    }
    doc_ops_free(&l->fly);
    doc_ops_free(&l->buf);
    l->last_n = l->flying = 0;
    l->step_off = 0;
    l->most = l->most_ops = 0;
    if (m == NULL) {
        later(d, GE_NOMEM);
        return;
    }
    l->rest_off = l->clean_off;
    if (l->clean_off == 0) {
        too_late(d);
        return;
    }
    m->rev = l->clean_rev;
    m->refused = refused;
    rc = spool_path(d, m->path, sizeof m->path);
    if (rc == GE_OK) {
        m->f = os_open(m->path, OS_RDWR | OS_CREATE | OS_TRUNC);
        rc = m->f < 0 ? m->f : put(m, spool_magic, SPOOL_HEAD);
    }
    if (rc != GE_OK) {
        later(d, rc);
        return;
    }
    memset(&q, 0, sizeof q);
    q.kind = DOC_M_CATCHUP;
    q.rev = l->clean_rev;
    q.seq = l->seq;
    q.who = "";
    l->state = DOC_S_MERGE;
    (void)l->host->send(l->ctx, d, &q);
}

/* ================= ours ================= */

/* Another list behind the others: GE_TOOBIG, GE_NOMEM. */
static int another(DocMerge *m)
{
    DocOps *w;
    u16 cap;

    if (m->nw == m->cap) {
        if (m->cap >= CHUNKS)
            return GE_TOOBIG;
        cap = (u16)(m->cap + m->cap / 2 + 8);
        w = (DocOps *)mem_palloc((u16)(cap * sizeof *w));
        if (w == NULL)
            return GE_NOMEM;
        if (m->nw > 0)
            memcpy(w, m->w, (u16)(m->nw * sizeof *w));
        mem_pfree(m->w);
        m->w = w;
        m->cap = cap;
    }
    memset(&m->w[m->nw++], 0, sizeof *m->w);
    m->close = 0;
    m->nback = 0;
    return GE_OK;
}

/* Whether an operation has to go since something before it has gone. */
static int needs(const Doc *d, const DocMerge *m, const u8 *op, u16 n)
{
    const DocCo *co = d->type->co;
    const u8 *p, *gone;
    u16 off = 0, gn;
    u8 flags;
    int yes = 0;

    if (m->all_gone)
        return 1;
    if (m->gone.n == 0)
        return 0;
    if (co->needs == NULL)
        return 1;
    p = (const u8 *)mem_lock(m->gone.h);
    while (!yes && off < m->gone.len) {
        off = doc_ops_at(p, m->gone.len, off, &gone, &gn, &flags);
        if (off == 0)
            break;
        yes = co->needs(gone, gn, flags, op, n);
    }
    mem_unlock(m->gone.h);
    return yes;
}

/* An operation of ours is not to be. */
static void lose(Doc *d, DocMerge *m, const u8 *op, u16 n, u8 flags)
{
    const DocCo *co = d->type->co;
    char of[sizeof m->of];

    if (!(flags & DOC_JOIN)) {
        m->lost++;
        /* A type that can tell it shorter has all go that is behind the first. */
        if (m->packed > 0 && !m->packed_gone) {
            m->packed_gone = 1;
            m->lost = (u16)(m->lost + m->packed - 1);
        }
        of[0] = '\0';
        if (co->about != NULL)
            co->about(d->model, op, n, of, sizeof of);
        if (m->lost == 1)
            gus_strlcpy(m->of, of, sizeof m->of);
        else if (strcmp(m->of, of) != 0)
            m->of[0] = '\0';
    }
    if (doc_ops_add(&m->gone, op, n, flags) != GE_OK)
        m->all_gone = 1;
}

/* Puts one behind the others, in its bare form. */
static int add(Doc *d, DocMerge *m, const u8 *op, u16 n, u8 flags, int full)
{
    DocOps *l = m->nw > 0 ? &m->w[m->nw - 1] : NULL;
    DocOps one;
    const u8 *p;
    u16 len;
    int rc = GE_OK;

    if (!(flags & DOC_JOIN))
        m->step_gone = 0;
    if (m->gone.n > 0 || m->all_gone) {
        memset(&one, 0, sizeof one);
        rc = full ? doc_ops_bare(&one, d->type->bare, op, n, flags)
                  : doc_ops_add(&one, op, n, flags);
        if (rc != GE_OK || one.n == 0)
            return rc;
        p = (const u8 *)mem_lock(one.h) + DOC_OPS_HEAD;
        len = (u16)(one.len - DOC_OPS_HEAD);
        if (m->step_gone || needs(d, m, p, len)) {
            lose(d, m, p, len, flags);
            m->step_gone = 1;
        }
        mem_unlock(one.h);
        doc_ops_free(&one);
        if (m->step_gone)
            return GE_OK;
    }
    if (l == NULL || m->close || (l->len >= CHUNK && !(flags & DOC_JOIN)) ||
        (u32)l->len + n > CHUNK_MOST) {
        rc = another(m);
        if (rc != GE_OK)
            return rc;
        l = &m->w[m->nw - 1];
    }
    return full ? doc_ops_bare(l, d->type->bare, op, n, flags)
                : doc_ops_add(l, op, n, flags);
}

static u8 list_flags(const JrEntry *e)
{
    return (u8)((e->flags & JRF_JOIN ? DOC_JOIN : 0) |
                (e->flags & JRF_DERIVED ? DOC_DERIVED : 0));
}

/* Looks for the next batch that was sent, from `from` on; seq: for that one. */
static int next_sent(Doc *d, DocMerge *m, u32 from, u32 seq)
{
    JrReader jr;
    JrEntry e;
    u32 a, b;
    int rc = jr_rd_open(&jr, d->j.f, from, m->end);

    m->sent_seq = 0;
    m->split = 0;
    while (rc == GE_OK && (rc = jr_brief(&jr, &e)) == GE_OK)
        if (numbers(&e, &a, &b) == JRS_SENT && (seq == 0 || a == seq)) {
            m->sent_seq = a;
            m->sent_at = e.off;
            m->sent_end = e.off - b;
            return GE_OK;
        }
    return rc == GE_EOF ? GE_OK : rc;
}

/* What the journal has as a whole. seq: the last batch of ours that the server
 * has. */
static int survey(Doc *d, DocMerge *m, u32 seq)
{
    u32 sent = 0;               /* operations that may be of a batch that is not
                                 * noted, */
    u16 after = 0;              /* and steps since the new start after that */
    u16 open = 0;               /* steps of the tail that an undo can mean */
    u8 started = 0;
    JrReader jr;
    JrEntry e;
    u32 a, b;
    u8 skip = 0;
    int rc;

    m->at = m->tail = d->link->clean_off;
    m->end = d->j.size;
    m->last = d->link->clean_rev;
    rc = jr_rd_open(&jr, d->j.f, m->at, m->end);
    while (rc == GE_OK && (rc = jr_brief(&jr, &e)) == GE_OK) {
        if (e.kind == JR_SERVER) {
            const int what = numbers(&e, &a, &b);

            skip = what == JRS_BACK;
            if (what == JRS_REV || what == JRS_ACK)
                m->last = what == JRS_REV ? a : b;
            if (what == JRS_SENT) {
                sent = b;               /* bytes, but not 0 if there are any */
                after = started = 0;
            }
            if (what == JRS_DETACHED) {
                started = (u8)(started || a == 1);
                continue;
            }
        } else if (e.kind != JR_OP) {
            continue;
        } else if (!skip && !(e.flags & JRF_REMOTE)) {
            if (m->tail_ops < 0xFFFF)
                m->tail_ops++;
            if (!(e.flags & JRF_JOIN) || m->steps == 0) {
                m->steps++;
                m->tail_steps++;
                after = (u16)(after + started);
                if (!(e.flags & JRF_UNDO)) {
                    open++;
                } else if (open > 0) {
                    open--;
                    m->tail_undone = (u16)(m->tail_undone + 2);
                }
            }
            if (!started)
                sent++;
            continue;
        }
        m->tail = e.end;
        m->tail_ops = m->tail_steps = m->tail_undone = open = 0;
    }
    if (rc != GE_EOF)
        return rc;
    /* The power failed before the entry of a batch was on the disk. Then nothing
     * that came after it is there, and what there is up to the new start was sent
     * with it: a part of it, perhaps, so that nobody can say how the work after
     * the start goes together with the whole. The last number that is noted can
     * lie before the clean point, and be one that the server has refused. */
    m->unknown = (u8)(seq > d->link->seq);
    if (m->unknown && sent > 0) {
        if (after > 0) {
            m->steps = after;
            return GE_RANGE;
        }
        m->sent_first = 1;
    }
    return next_sent(d, m, m->at, 0);
}

#define TO_END 0
#define TO_REV 1                /* behind the entry of revision v, or in front of a
                                 * later one */
#define TO_SENT 2               /* behind that of batch v */

/* Where the last operation of a list begins. */
static u16 last_of(const DocOps *l)
{
    const u8 *p = (const u8 *)mem_lock(l->h), *op;
    u16 off = 0, at = 0, n;
    u8 flags;

    while (off != 0 || at == 0) {
        off = doc_ops_at(p, l->len, off, &op, &n, &flags);
        if (off == 0 || off >= l->len)
            break;
        at = off;
    }
    mem_unlock(l->h);
    return at;
}

/* The bare form of what undoes op as a list of one, or of op itself. */
static int bare_of(Doc *d, DocOps *l, const u8 *op, u16 n, int inverse)
{
    u8 *back;
    int rc = GE_OK;

    memset(l, 0, sizeof *l);
    if (inverse) {
        rc = doc_invert(d, op, n, IN_FULL, &back, &n);
        op = back;
    }
    return rc == GE_OK ? doc_ops_bare(l, d->type->bare, op, n, 0) : rc;
}

/* 1 if the one operation of list one is that at `at` of l. */
static int is_op(const DocOps *one, const DocOps *l, u16 at)
{
    int same = one->n == 1 && one->len <= l->len - at;

    if (same) {
        same = memcmp((const u8 *)mem_lock(one->h) + DOC_OPS_HEAD,
                      (const u8 *)mem_lock(l->h) + at + DOC_OPS_HEAD,
                      (u16)(one->len - DOC_OPS_HEAD)) == 0;
        mem_unlock(l->h);
        mem_unlock(one->h);
    }
    return same;
}

/* So many steps were none, seen as a whole. */
static void fewer(DocMerge *m, int n)
{
    m->steps = (u16)(m->steps - GUS_MIN(m->steps, (u16)n));
}

/* Undo, and a command that the editor did not finish, leave an operation and
 * what takes it back in the journal. Ours as a whole did neither, and between
 * the two nothing of the others' may come. If e takes back the last one of the
 * list exactly, that is gone and 1 is returned. Otherwise e is there again. */
static int takes_back(Doc *d, DocMerge *m, JrReader *jr, JrEntry *e, u32 limit)
{
    DocOps *l = m->nw > 0 ? &m->w[m->nw - 1] : NULL;
    DocOps one, two;
    const u32 off = e->off;
    const int begins = !(e->flags & JRF_JOIN);
    u16 at;
    int rc, rc2, same;

    if (l == NULL || m->close || m->nback == 0 || l->n == 0 ||
        !(e->flags & (JRF_UNDO | JRF_NOUNDO)))
        return 0;
    at = last_of(l);
    rc = bare_of(d, &one, e->data, e->n, 1);
    same = rc == GE_OK && one.len == l->len - at && is_op(&one, l, at);
    doc_ops_free(&one);
    if (rc == GE_NOMEM)
        return rc;
    /* The one before did what e does the other way. Whether it also found what
     * e leaves, its entry knows. */
    if (same) {
        rc = bare_of(d, &one, e->data, e->n, 0);
        if (rc == GE_OK)
            rc = jr_rd_open(jr, d->j.f, m->back[m->nback - 1], limit);
        if (rc == GE_OK)
            rc = jr_next(jr, e);
        if (rc == GE_OK && e->kind == JR_OP) {
            rc2 = bare_of(d, &two, e->data, e->n, 1);
            same = rc2 == GE_OK && one.len == two.len && is_op(&one, &two, 0);
            doc_ops_free(&two);
        } else {
            same = 0;
        }
        doc_ops_free(&one);
        if (rc == GE_OK && !same)
            rc = jr_rd_open(jr, d->j.f, off, limit);
        if (rc == GE_OK && !same)
            rc = jr_next(jr, e);
        if (rc != GE_OK || !same)
            return rc;
        fewer(m, begins + !(e->flags & JRF_JOIN));
        m->nback--;
        l->len = at;
        if (--l->n == 0)
            doc_ops_free(l);
    }
    /* The buffer of the reader is that of the full operation, too. */
    rc = jr_rd_open(jr, d->j.f, m->at, limit);
    return rc == GE_OK ? same : rc;
}

/* Its entry is at off. */
static void added(DocMerge *m, u32 off)
{
    if (m->nback == BACK)
        memmove(m->back, m->back + 1, --m->nback * sizeof *m->back);
    m->back[m->nback++] = off;
}

/* Goes on reading the journal, up to `limit` at most. */
static int walk(Doc *d, DocMerge *m, int to, u32 v, u32 limit)
{
    JrReader jr;
    JrEntry e;
    u32 a, b;
    u16 nw, n;
    int rc = jr_rd_open(&jr, d->j.f, m->at, limit), what;

    while (rc == GE_OK && (rc = jr_next(&jr, &e)) == GE_OK) {
        what = numbers(&e, &a, &b);
        if (to == TO_REV && what == JRS_REV && a > v)
            break;
        m->at = e.end;
        if (e.kind == JR_OP) {
            if (m->skip || (e.flags & JRF_REMOTE))
                continue;
            if (m->sent_seq != 0 && m->split == 0 && e.off >= m->sent_end) {
                m->split = (u16)(m->nw + 1);
                m->close = 1;
            }
            rc = takes_back(d, m, &jr, &e, limit);
            if (rc == 1) {
                rc = GE_OK;
                continue;
            }
            nw = m->nw;
            n = nw > 0 ? m->w[nw - 1].n : 0;
            if (rc == GE_OK)
                rc = add(d, m, e.data, e.n, list_flags(&e), 1);
            if (rc == GE_OK && m->nw > 0 &&
                (m->nw != nw || m->w[nw - 1].n != n))
                added(m, e.off);
        }
        if (what == 0)
            continue;
        m->skip = what == JRS_BACK;
        if (what == JRS_SENT && a == m->sent_seq) {
            m->nf = m->split != 0 ? (u16)(m->split - 1) : m->nw;
            m->fseq = a;
            m->close = 1;
            rc = next_sent(d, m, e.end, 0);
            if (rc == GE_OK && !(to == TO_SENT && a == v))
                rc = jr_rd_open(&jr, d->j.f, m->at, limit);
        }
        if ((to == TO_REV && what == JRS_REV && a == v) ||
            (to == TO_SENT && what == JRS_SENT && a == v))
            break;
    }
    doc_op_shrink();
    return rc != GE_EOF ? rc : to == TO_SENT ? GE_FORMAT : GE_OK;
}

typedef struct Tail {
    Doc *d;
    DocMerge *m;
} Tail;

static int each_tail(void *src, DocPut fn, void *ctx)
{
    const Tail *t = (const Tail *)src;
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_open(&jr, t->d->j.f, t->m->tail, t->m->end);

    while (rc == GE_OK && (rc = jr_next(&jr, &e)) == GE_OK)
        if (e.kind == JR_OP)
            rc = fn(ctx, e.data, e.n, list_flags(&e));
    return rc == GE_EOF ? GE_OK : rc;
}

static int put_tail(void *ctx, const u8 *op, u16 n, u8 flags)
{
    const Tail *t = (const Tail *)ctx;

    return add(t->d, t->m, op, n, flags, 0);
}

/* The rest of ours: of many operations few, if the type can do that. */
static int all_of_ours(Doc *d, DocMerge *m)
{
    Tail t;
    int rc;

    if (m->tail_done)
        return GE_OK;
    m->tail_done = 1;
    rc = walk(d, m, TO_END, 0, m->tail);
    if (rc != GE_OK)
        return rc;
    if (m->tail_ops < SQUEEZE || d->type->co->squeeze == NULL || m->gone.n > 0 ||
        m->all_gone)
        return walk(d, m, TO_END, 0, m->end);
    t.d = d;
    t.m = m;
    m->at = m->end;
    fewer(m, (int)m->tail_undone);
    m->packed = (u16)(m->tail_steps - GUS_MIN(m->tail_steps, m->tail_undone));
    rc = d->type->co->squeeze(d->model, each_tail, &t, put_tail, &t);
    doc_op_shrink();
    return rc;
}

/* The first k lists have become a revision of the server. */
static void taken(DocMerge *m, u16 k)
{
    u16 i;

    for (i = 0; i < k; i++) {
        m->steps = (u16)(m->steps - GUS_MIN(m->steps, doc_ops_steps(&m->w[i])));
        doc_ops_free(&m->w[i]);
    }
    m->nw = (u16)(m->nw - k);
    memmove(m->w, m->w + k, (u16)(m->nw * sizeof *m->w));
    m->nf = 0;
    m->fseq = 0;
    if (m->split > k)
        m->split = (u16)(m->split - k);
    m->close = 1;
}

/* A revision of the server is batch seq of ours. *theirs: it is as if somebody
 * else had made it. */
static int was_ours(Doc *d, DocMerge *m, u32 seq, int *theirs)
{
    int rc = GE_OK;

    *theirs = 0;
    if (m->fseq != seq) {
        rc = next_sent(d, m, m->at, seq);
        if (rc == GE_OK && m->sent_seq == seq) {
            rc = next_sent(d, m, m->at, 0);
            if (rc == GE_OK)
                rc = walk(d, m, TO_SENT, seq, m->end);
        } else if (rc == GE_OK && m->unknown && m->sent_first) {
            rc = walk(d, m, TO_END, 0, m->end);
            m->nf = m->nw;
            m->tail_done = 1;
        } else if (rc == GE_OK) {
            *theirs = 1;
            return m->unknown ? GE_OK : GE_FORMAT;
        }
    }
    if (rc == GE_OK && m->nf > 0)
        taken(m, m->nf);
    m->fseq = 0;
    return rc;
}

/* ================= ours against theirs ================= */

typedef struct Xf {
    DocKinds kinds;
    DocOps notes;
    u16 both;
} Xf;

static void xf_note(void *ctx, int what, int loser, const u8 *key, u16 klen,
                    const u8 *value, u16 vlen)
{
    Xf *f = (Xf *)ctx;

    if (loser == DOC_XF_B)
        doc_note_put(&f->notes, what, key, klen, value, vlen, 0);
    else
        f->both++;
}

static int xf_kind(void *ctx, u16 id)
{
    return doc_kind_of(&((Xf *)ctx)->kinds, id);
}

/* Keeps what of ours has lost, for when it is done. */
static void keep_notes(Doc *d, DocMerge *m, const DocOps *list, const char *who)
{
    DocNote note;
    u8 *rec, flags;
    u16 off = 0, n;

    while (off < list->len) {
        rec = doc_ops_copy(list, off, &n, &flags, &off);
        if (rec == NULL)
            return;
        memset(&note, 0, sizeof note);
        (void)gus_strlcpy(note.who, who, sizeof note.who);
        if (n >= 2 && n >= rec[1] + 2 && d->type->co->lost != NULL &&
            d->type->co->lost(d->model, rec[0], rec + 2, rec[1],
                              rec + 2 + rec[1], (u16)(n - 2 - rec[1]), &note)) {
            if (m->notes == 0)
                m->notes = mem_alloc(DOC_NOTES * sizeof note);
            if (m->notes != 0) {
                ((DocNote *)mem_lock(m->notes))[m->nnotes % DOC_NOTES] = note;
                mem_unlock(m->notes);
                if (++m->nnotes == 2 * DOC_NOTES)
                    m->nnotes = DOC_NOTES;
            }
        }
        mem_pfree(rec);
    }
}

/* x through list l: both change. news: it is not known here yet. */
static int through(Doc *d, DocMerge *m, DocOps *x, DocOps *l, const char *who,
                   int news)
{
    DocXf with;
    Xf f;
    int rc;

    memset(&f, 0, sizeof f);
    memset(&with, 0, sizeof with);
    f.kinds.d = d;
    f.kinds.list[0] = x;
    f.kinds.list[1] = l;
    f.kinds.list[2] = &m->comments;
    with.note = news ? xf_note : NULL;
    with.kind_of = d->type->co->kind != NULL ? xf_kind : NULL;
    with.ctx = &f;
    rc = doc_xf_lists(d->type->transform, x, l, &with);
    if (rc == GE_OK && news) {
        keep_notes(d, m, &f.notes, who);
        m->both = (u16)(m->both + f.both);
    }
    doc_ops_free(&f.notes);
    return rc;
}

/* A list with the operation at off of l. */
static int one_of(const DocOps *l, u16 off, DocOps *one, u16 *next)
{
    u8 *op, flags;
    u16 n;
    int rc;

    memset(one, 0, sizeof *one);
    op = doc_ops_copy(l, off, &n, &flags, next);
    if (op == NULL)
        return *next == 0 ? GE_FORMAT : GE_NOMEM;
    rc = doc_ops_add(one, op, n, flags);
    mem_pfree(op);
    return rc;
}

/* The operation at off belongs to the step of the one before it. */
static int joins(const DocOps *l, u16 off)
{
    const int yes = l->n > 0 &&
                    (((const u8 *)mem_lock(l->h))[off + 2] & DOC_JOIN);

    if (l->n > 0)
        mem_unlock(l->h);
    return yes;
}

/* Where in list l the undo step begins whose operation does not go together with
 * x. */
static int culprit(Doc *d, DocMerge *m, const DocOps *x, const DocOps *l,
                   u16 *step)
{
    DocOps a, b;
    u16 off = 0, next, at = 0;
    int rc;

    memset(&a, 0, sizeof a);
    *step = 0;
    rc = doc_ops_append(&a, x);
    while (rc == GE_OK && off < l->len) {
        if (!joins(l, off))
            at = off;
        rc = one_of(l, off, &b, &next);
        if (rc == GE_OK)
            rc = through(d, m, &a, &b, "", 0);
        doc_ops_free(&b);
        off = next;
    }
    doc_ops_free(&a);
    if (rc == DOC_XF_REFUSE) {
        *step = at;
        rc = GE_OK;
    }
    return rc;
}

/* Takes the step at offset `at` of list k out of ours, or if `whole` all of the
 * lists from k to before nf, and what cannot be without them. */
static int weed(Doc *d, DocMerge *m, u16 k, u16 at, int whole)
{
    DocOps keep, step, one;
    u16 off, next, i;
    int rc = GE_OK, first;
    u8 go = 0;

    m->nback = 0;
    for (i = k; rc == GE_OK && i < m->nw; i++) {
        memset(&keep, 0, sizeof keep);
        for (off = 0; rc == GE_OK && off < m->w[i].len; off = next) {
            /* A whole step, and whether it goes. */
            memset(&step, 0, sizeof step);
            go = (u8)(whole ? i < m->nf
                            : (i == k && off == at) ||
                              (go && off == 0 && joins(&m->w[i], 0)));
            next = off;
            for (first = 1; rc == GE_OK && next < m->w[i].len; first = 0) {
                if (!first && !joins(&m->w[i], next))
                    break;
                rc = one_of(&m->w[i], next, &one, &next);
                if (rc == GE_OK && !go) {
                    go = (u8)needs(d, m, (const u8 *)mem_lock(one.h) +
                                   DOC_OPS_HEAD, (u16)(one.len - DOC_OPS_HEAD));
                    mem_unlock(one.h);
                }
                if (rc == GE_OK)
                    rc = doc_ops_append(&step, &one);
                doc_ops_free(&one);
            }
            if (rc == GE_OK && !go) {
                rc = doc_ops_append(&keep, &step);
            } else if (rc == GE_OK) {
                for (off = 0; rc == GE_OK && off < step.len; ) {
                    u8 *op, flags;
                    u16 n;

                    op = doc_ops_copy(&step, off, &n, &flags, &off);
                    if (op == NULL) {
                        rc = GE_NOMEM;
                        break;
                    }
                    if (off == (u16)(n + DOC_OPS_HEAD))
                        flags &= (u8)~DOC_JOIN;
                    lose(d, m, op, n, flags);
                    mem_pfree(op);
                }
            }
            doc_ops_free(&step);
        }
        if (rc == GE_OK) {
            doc_ops_free(&m->w[i]);
            m->w[i] = keep;
        } else {
            doc_ops_free(&keep);
        }
    }
    return rc;
}

/* A revision of somebody else: ours is carried over it. */
static int was_theirs(Doc *d, DocMerge *m, DocMsg *c)
{
    const int news = c->rev > m->last && c->seq == 0;
    const DocCo *co = d->type->co;
    const u16 steps = doc_ops_steps(&c->ops);
    u16 i, at;
    int rc;

    rc = c->rev > m->last ? all_of_ours(d, m)
                          : walk(d, m, TO_REV, c->rev, m->end);
    if (rc == GE_OK)
        rc = doc_names_in(d, &c->ops, &c->names);
    /* The model does not have the comments that they have made. */
    if (rc == GE_OK && co->op_kind != NULL) {
        DocOps one;

        for (i = 0; rc == GE_OK && i < c->ops.len; i = at) {
            rc = one_of(&c->ops, i, &one, &at);
            if (rc == GE_OK &&
                co->op_kind((const u8 *)mem_lock(one.h) + DOC_OPS_HEAD,
                            (u16)(one.len - DOC_OPS_HEAD), 0) >= 0) {
                mem_unlock(one.h);
                rc = doc_ops_append(&m->comments, &one);
            } else if (rc == GE_OK) {
                mem_unlock(one.h);
            }
            doc_ops_free(&one);
        }
    }
    for (i = 0; rc == GE_OK && i < m->nw; i++) {
        rc = through(d, m, &c->ops, &m->w[i], c->who, news);
        if (rc == DOC_XF_REFUSE) {
            rc = culprit(d, m, &c->ops, &m->w[i], &at);
            /* A step in two lists: of the first a part is done already. */
            if (rc == GE_OK && at == 0 && i > 0 && joins(&m->w[i], 0))
                rc = GE_RANGE;
            if (rc == GE_OK)
                rc = weed(d, m, i, at, 0);
            i--;                        /* the same again, without that */
        }
    }
    if (rc == GE_OK && news)
        m->theirs = (u16)(m->theirs + steps);
    return rc;
}

/* The first of the three steps. */
static int look(Doc *d, DocMerge *m, u32 seq)
{
    DocMsg c;
    char who[32];
    u32 pos = SPOOL_HEAD;
    u16 i;
    int rc = jr_write(&d->j), theirs;

    if (rc == GE_OK)
        rc = survey(d, m, seq);
    for (i = 0; rc == GE_OK && i < m->items; i++) {
        if (doc_say(DOC_P_MERGE, i, m->items))
            return GE_CANCEL;
        rc = item_get(m, &pos, &c, who, 0);
        if (rc != GE_OK)
            break;
        theirs = c.seq == 0;
        if (!theirs)
            rc = was_ours(d, m, c.seq, &theirs);
        if (rc == GE_OK && theirs)
            rc = was_theirs(d, m, &c);
        item_free(&c);
    }
    if (rc == GE_OK)
        rc = all_of_ours(d, m);
    /* What was sent and did not get there is like the rest. */
    if (rc == GE_OK && m->refused != 0 && m->fseq == m->refused && m->nf > 0)
        rc = weed(d, m, 0, 0, 1);
    return rc;
}

/* ================= doing it ================= */

static int entry(Doc *d, int what, int n, u32 a, u32 b)
{
    return jr_server(&d->j, d->rev, d->clock, d->author, what, n, a, b, 0);
}

/* One undo step of ours, again. What does not fit the model any more goes, too. */
static int again(Doc *d, DocMerge *m, const DocOps *step)
{
    const u32 from = doc_journal_end(d);
    DocOps done;
    u8 *op, flags;
    u16 off = 0, n;
    int rc = GE_OK, bad = 0;

    while (off < step->len && !bad) {
        op = doc_ops_copy(step, off, &n, &flags, &off);
        if (op == NULL)
            return GE_NOMEM;
        bad = needs(d, m, op, n);
        mem_pfree(op);
    }
    if (!bad) {
        /* As the server does, which would refuse what does not fit. */
        memset(&done, 0, sizeof done);
        rc = doc_apply_list(d, step, JRF_NOUNDO, 0, &done);
        doc_ops_free(&done);
        if (rc == GE_OK || rc == GE_NOMEM || rc == GE_IO || rc == GE_FULL ||
            d->keep_err != GE_OK)
            return rc;
        rc = doc_take_back(d, from, doc_journal_end(d), DOC_P_JOIN);
    }
    for (off = 0; rc == GE_OK && off < step->len; ) {
        op = doc_ops_copy(step, off, &n, &flags, &off);
        if (op == NULL)
            return GE_NOMEM;
        lose(d, m, op, n, flags);
        mem_pfree(op);
    }
    return rc;
}

static int all_again(Doc *d, DocMerge *m, u32 *done, u32 all)
{
    DocOps step, one;
    u16 i, off, next;
    int rc = GE_OK;

    memset(&step, 0, sizeof step);
    for (i = 0; rc == GE_OK && i < m->nw; i++) {
        for (off = 0; rc == GE_OK && off < m->w[i].len; off = next) {
            if (step.n > 0 && !joins(&m->w[i], off)) {
                rc = again(d, m, &step);
                doc_ops_free(&step);
            }
            if (rc == GE_OK)
                rc = one_of(&m->w[i], off, &one, &next);
            if (rc == GE_OK)
                rc = doc_ops_append(&step, &one);
            doc_ops_free(&one);
            /* A long one goes in pieces. */
            if (rc == GE_OK && step.len > CHUNK_MOST) {
                rc = again(d, m, &step);
                doc_ops_free(&step);
            }
        }
        (void)doc_say(DOC_P_JOIN, ++*done, all);
    }
    if (rc == GE_OK && step.n > 0)
        rc = again(d, m, &step);
    doc_ops_free(&step);
    return rc;
}

/* The third step. */
static int join(Doc *d, DocMerge *m)
{
    DocLink *l = d->link;
    const u32 from = l->clean_off;
    u32 to, pos = SPOOL_HEAD, who, done = 0, all = (u32)m->items + m->nw + 1;
    char name[32];
    DocMsg c;
    u16 i;
    int rc = entry(d, JRS_MERGE, 0, 0, 0);

    to = doc_journal_end(d);
    if (rc == GE_OK)
        rc = jr_sync(&d->j);
    if (rc == GE_OK)
        rc = entry(d, JRS_BACK, 1, l->clean_rev, 0);
    if (rc == GE_OK)
        rc = doc_take_back(d, from, to, DOC_P_JOIN);
    if (rc == GE_OK)
        rc = entry(d, JRS_CLEAN, 1, l->clean_rev, 0);
    for (i = 0; rc == GE_OK && i < m->items; i++) {
        (void)doc_say(DOC_P_JOIN, ++done, all);
        rc = item_get(m, &pos, &c, name, 0);
        if (rc != GE_OK)
            break;
        rc = doc_names_in(d, &c.ops, &c.names);
        if (rc == GE_OK)
            rc = doc_who(d, &l->who, c.who, &who);
        if (rc == GE_OK)
            rc = entry(d, JRS_REV, 1, c.rev, 0);
        if (rc == GE_OK)
            rc = doc_apply_list(d, &c.ops, JRF_REMOTE | JRF_NOUNDO, who, NULL);
        item_free(&c);
    }
    if (rc == GE_OK)
        rc = entry(d, JRS_CLEAN, 2, m->rev, m->seq);
    l->clean_off = l->rest_off = doc_journal_end(d);
    l->clean_rev = l->srv_rev = m->rev;
    if (rc == GE_OK)
        rc = all_again(d, m, &done, all);
    /* Something did not fit, and he does not know of it. */
    if (rc == GE_OK && m->lost > m->asked)
        rc = DOC_XF_REFUSE;
    if (rc == GE_OK)
        rc = entry(d, JRS_DONE, 0, 0, 0);
    if (rc == GE_OK)
        rc = jr_sync(&d->j);
    return rc;
}

/* All of step 3, or nothing. GE_INTERNAL: neither. */
static int join_or_not(Doc *d, DocMerge *m)
{
    DocLink *l = d->link;
    const u32 at = doc_journal_end(d), rev = d->rev, ops = d->ops_since,
              off = l->clean_off, clean = l->clean_rev, srv = l->srv_rev;
    const int names = d->names_done;
    int rc;

    doc_stop_slices(d);
    rc = join(d, m);
    if (rc == GE_OK)
        return rc;
    l->who.n = l->who.next = 0;         /* the entries of their names go */
    if (doc_take_back(d, at, doc_journal_end(d), DOC_P_JOIN) != GE_OK ||
        jr_cut(&d->j, at) != GE_OK)
        return GE_INTERNAL;
    d->rev = rev;
    d->ops_since = ops;
    d->names_done = names;
    l->clean_off = l->rest_off = off;
    l->clean_rev = clean;
    l->srv_rev = srv;
    return rc;
}

/* ================= all of it ================= */

/* Ours cannot be merged at all: as with whole files, it stays beside theirs. */
static int give_all(DocMerge *m)
{
    DocMsg c;
    char who[32];
    u32 pos = SPOOL_HEAD;
    u16 i;
    int rc = GE_OK;

    drop_lists(m);
    m->lost = m->steps;
    m->of[0] = '\0';
    m->nnotes = m->both = m->theirs = 0;
    for (i = 0; rc == GE_OK && i < m->items; i++) {
        rc = item_get(m, &pos, &c, who, 0);
        if (rc == GE_OK && c.seq == 0 && c.rev > m->last)
            m->theirs = (u16)(m->theirs + doc_ops_steps(&c.ops));
        if (rc == GE_OK)
            item_free(&c);
    }
    return rc;
}

static int ask(Doc *d, DocMerge *m)
{
    DocLink *l = d->link;
    DocAsk a;

    if (l->host->ask == NULL)
        return DOC_ASK_KEEP;
    a.steps = m->lost;
    memcpy(a.of, m->of, sizeof a.of);
    a.name = os_path_base(m->copy);
    return l->host->ask(l->ctx, d, &a);
}

/* Asks him, and writes the copy that he wants. */
static int consent(Doc *d, DocMerge *m, int whole)
{
    int rc = GE_OK, what = DOC_ASK_KEEP;

    m->asked = m->lost;
    if (m->kept)
        return GE_OK;
    if (m->copy[0] == '\0')
        rc = copy_name(d, m->copy, sizeof m->copy);
    if (rc == GE_OK && !whole)
        what = ask(d, m);
    if (rc == GE_OK && what == DOC_ASK_KEEP) {
        rc = write_copy(d, m);
        m->kept = (u8)(rc == GE_OK);
    }
    return what == DOC_ASK_LATER ? GE_CANCEL : rc;
}

static void finish(Doc *d, u32 seq)
{
    DocLink *l = d->link;
    DocMerge *m = l->merge;
    DocTold t;
    DocNote note;
    u16 i, n, len, lost;
    int rc, whole = 0, missed, down, packed_gone;

    m->running = 1;
    m->seq = GUS_MAX(l->seq, seq);
    d->brk = 1;
    rc = look(d, m, seq);
    if (rc == GE_TOOBIG || rc == GE_RANGE || rc == GE_FORMAT) {
        rc = give_all(m);
        whole = m->lost > 0;
    }
    doc_say_end();
    if (rc == GE_OK && m->lost > 0)
        rc = consent(d, m, whole);
    if (rc == GE_OK) {
        lost = m->lost;
        packed_gone = m->packed_gone;
        len = m->gone.len;
        n = m->gone.n;
        rc = join_or_not(d, m);
        if (rc == DOC_XF_REFUSE) {
            doc_say_end();
            rc = consent(d, m, 0);
            m->lost = lost;             /* it is counted again */
            m->packed_gone = (u8)packed_gone;
            m->all_gone = 0;
            m->gone.len = len;
            m->gone.n = n;
            if (rc == GE_OK)
                rc = join_or_not(d, m);
        }
    }
    doc_say_end();
    doc_op_shrink();
    down = m->down;
    if (rc != GE_OK) {
        if (m->kept)
            os_remove(m->copy);
        m->running = 0;
        if (rc == GE_INTERNAL) {
            doc_link_fail(d, DOC_L_BROKEN);
            return;
        }
        later(d, rc);
        return;
    }
    memset(&t, 0, sizeof t);
    t.steps = (u16)(m->steps - GUS_MIN(m->steps, m->lost));
    t.lost = m->lost;
    t.theirs = m->theirs;
    t.both = m->both;
    if (m->kept)
        t.name = m->copy;
    doc_ops_free(&l->undo);
    doc_ops_free(&l->redo);
    l->seq = m->seq;
    l->state = DOC_S_SYNCED;
    d->brk = 1;
    doc_lose_saved(d);
    (void)doc_link_more(d);
    l->away = (u8)(l->buf.n > 0);
    for (i = 0; i < DOC_NOTES && i < m->nnotes; i++) {
        n = (u16)((m->nnotes > DOC_NOTES ? m->nnotes : 0) + i);
        note = ((DocNote *)mem_lock(m->notes))[n % DOC_NOTES];
        mem_unlock(m->notes);
        doc_link_note_put(d, &note);
    }
    doc_link_undone(d);
    if (m->steps > 0)
        tell(d, &t, DOC_L_MERGED, 0);
    missed = m->missed;
    m->running = 0;
    doc_merge_free(d);
    if (down)
        doc_link_down(d);
    else if (missed)
        (void)doc_link_ask(d);
}

int doc_merge_msg(Doc *d, const DocMsg *q)
{
    DocLink *l = d->link;
    DocMerge *m = l->merge;
    int rc = GE_OK;

    if (m->running) {
        m->missed = (u8)(m->missed || q->kind == DOC_M_REMOTE);
        return GE_OK;
    }
    switch (q->kind) {
    case DOC_M_REMOTE:
        if (q->rev <= m->rev)
            break;
        /* Of an answer to an earlier question some can be there still. */
        if (q->rev == m->rev + 1) {
            rc = item_put(m, q);
            m->rev = q->rev;
        }
        break;
    case DOC_M_STALE:
        if (q->seq == 0 && q->why == GE_NOTFOUND)
            too_late(d);
        break;
    case DOC_M_JOINED:
        if (q->rev == m->rev)
            finish(d, q->seq);
        break;
    default:                            /* of the time before */
        break;
    }
    if (rc == GE_TOOBIG)
        too_late(d);
    else if (rc != GE_OK)
        later(d, rc);
    return GE_OK;
}

/* ================= what is in the journal only ================= */

int doc_link_more(Doc *d)
{
    DocLink *l = d->link;
    JrReader jr;
    JrEntry e;
    u16 len, n;
    u8 flags;
    int rc;

    if (l->rest_off == 0)
        return GE_OK;
    rc = jr_write(&d->j);
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, d->j.f, l->rest_off, d->j.size);
    while (rc == GE_OK && (rc = jr_next(&jr, &e)) == GE_OK) {
        if (e.kind != JR_OP || (e.flags & JRF_REMOTE))
            continue;
        len = l->buf.len;
        n = l->buf.n;
        flags = list_flags(&e);
        rc = doc_ops_bare(&l->buf, d->type->bare, e.data, e.n, flags);
        if (rc == GE_TOOBIG && n > 0)
            rc = GE_OK;
        else if (rc != GE_OK ||
                 n == 0 || (l->buf.len <= DOC_LOAD_MAX && n < DOC_LOAD_OPS) ||
                 ((flags & DOC_JOIN) && l->buf.len <= CHUNK_MOST))
            continue;
        /* Not this one. */
        l->buf.len = len;
        l->buf.n = n;
        l->rest_off = e.off;
        break;
    }
    if (rc == GE_EOF) {
        l->rest_off = 0;
        rc = GE_OK;
    }
    doc_op_shrink();
    l->last_n = 0;
    l->step_off = 0;
    l->most = (u16)(l->buf.len + DOC_OWN_MAX);
    l->most_ops = (u16)(l->buf.n + DOC_OWN_OPS);
    if (rc != GE_OK) {                  /* once more when the next message comes */
        doc_ops_free(&l->buf);
        l->rest_off = l->clean_off;
    }
    return rc;
}

int doc_link_part(Doc *d, u32 seq)
{
    const u32 at = doc_journal_end(d);
    int rc = entry(d, JRS_SENT, 2, seq, at - d->link->rest_off);

    /* If this were lost nobody would know how much of ours the batch was. */
    return rc == GE_OK ? jr_sync(&d->j) : rc;
}

/* ================= a new start ================= */

int doc_link_resume(Doc *d, const DocHost *host, void *ctx)
{
    char path[GUS_PATH_MAX];
    DocSince s;
    DocLink *l;
    int rc;

    if (d->link != NULL || doc_busy)
        return GE_BUSY;
    if (d->later || d->j.f < 0 || !d->j.shared)
        return GE_NOTFOUND;
    rc = doc_since(d, &s);
    if (rc == GE_OK && s.lost)
        rc = GE_NOTFOUND;
    if (rc == GE_OK)
        rc = doc_link_make(d, host, ctx, s.srv, s.seq);
    if (rc != GE_OK)
        return rc;
    l = d->link;
    l->state = DOC_S_DETACHED;
    l->clean_off = s.at;
    l->clean_rev = s.rev;
    if (s.ops)
        l->rest_off = s.at;
    /* It is not to be made smaller in front of our back. */
    d->sess_start = GUS_MIN(d->sess_start, s.at);
    /* What a merge had left. */
    if (spool_path(d, path, sizeof path) == GE_OK)
        os_remove(path);
    rc = entry(d, JRS_DETACHED, 1, 1, 0);
    if (rc != GE_OK)
        doc_link_free(d);
    return rc;
}

int doc_link_granted(Doc *d)
{
    JrReader jr;
    JrEntry e;
    JrHead h;
    int rc = jr_write(&d->j);

    if (d->type->co->used == NULL)
        return GE_OK;
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, d->j.f, 0, d->j.size);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &h);
    while (rc == GE_OK && (rc = jr_next(&jr, &e)) == GE_OK)
        if (e.kind == JR_OP && !(e.flags & JRF_REMOTE))
            d->type->co->used(d->model, e.data, e.n);
    doc_op_shrink();
    return rc == GE_EOF ? GE_OK : rc;
}
