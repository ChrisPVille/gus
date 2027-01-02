/* docserv.c -- the server's side of a document that several people change
 * (docs/phase3/transform.md, 3.4): gives the batches their order, transforms each
 * against what its sender had not seen, and tells everybody. Not in the DOS
 * edition: nobody serves documents from there. */
#include "doc_int.h"
#include "doclink.h"
#include "guscore.h"
#include <string.h>

/* A revision, for who is behind. */
typedef struct Past {
    u32 off;                    /* of its SERVER entry in the journal */
    u32 seq;
    i16 from;                   /* the client */
    u16 len, n;                 /* its operations in DocSrv.mem, if it is there */
} Past;

typedef struct Client {
    u32 seq, rev;               /* his last batch that was taken */
    u32 who;                    /* his number in the journal; 0: not asked yet */
    u8 known, here;
    char name[32];
} Client;

struct DocSrv {
    Doc *d;
    const DocSrvHost *host;
    void *ctx;
    u32 rev;
    u16 back, room;             /* doc_srv_limit() */
    Past *past;                 /* of revision r at r % DOC_SRV_BACK */
    u32 npast;                  /* revisions that are there, up to rev */
    DocOps mem;                 /* the operations of the last in_mem of them, one
                                 * batch after the other, as they were applied */
    u32 in_mem;
    Client client[DOC_SRV_CLIENTS];
};

static Past *past_of(const DocSrv *s, u32 rev)
{
    return &s->past[rev % DOC_SRV_BACK];
}

/* ================= what the journal knows ================= */

/* Names of the authors with the last numbers. */
#define AUTHORS 64
typedef struct Author {
    u32 index;
    char name[32];
} Author;

static void learn_author(Author *all, const JrEntry *e)
{
    const u8 *p = e->data, *end = p + e->n;
    u32 i, len;
    int k = gus_vget(p, end, &i), m = k > 0 ? gus_vget(p + k, end, &len) : 0;

    if (m == 0 || len != (u32)(end - p - k - m) || len >= sizeof all->name)
        return;
    all += i % AUTHORS;
    all->index = i;
    memcpy(all->name, p + k + m, (u16)len);
    all->name[len] = '\0';
}

/* The numbers of a SERVER entry; what it is, or 0. */
static int numbers(const JrEntry *e, u32 *v)
{
    const u8 *p = e->data + 1, *end = e->data + e->n;
    int i, k;

    v[0] = v[1] = v[2] = 0;
    if (e->kind != JR_SERVER || e->n == 0)
        return 0;
    for (i = 0; i < 3 && p < end && (k = gus_vget(p, end, &v[i])) > 0; i++)
        p += k;
    return *e->data;
}

/* Who was there and what they did: as far as the journal has it, and only if it
 * ends with the revision that is served. */
static int from_before(DocSrv *s)
{
    Doc *d = s->d;
    Author *who;
    JrReader jr;
    JrEntry e;
    JrHead h;
    Past *p;
    Client *k;
    u32 v[3], off = 0, last = 0;
    int rc = jr_write(&d->j);

    who = (Author *)mem_pcalloc((u16)(AUTHORS * sizeof *who));
    if (who == NULL)
        return GE_NOMEM;
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, d->j.f, 0, d->j.size);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &h);
    while (rc == GE_OK && (rc = jr_brief(&jr, &e)) == GE_OK) {
        if (e.kind == JR_AUTHOR)
            learn_author(who, &e);
        switch (numbers(&e, v)) {
        case JRS_REV:
            off = e.off;
            break;
        case JRS_CLEAN:                 /* where it began to be served */
            if (v[0] != last) {
                s->npast = 0;
                last = v[0];
            }
            break;
        case JRS_BATCH:
            if (v[0] >= DOC_SRV_CLIENTS || v[2] != last + 1)
                break;
            last = v[2];
            p = past_of(s, last);
            p->off = off;
            p->seq = v[1];
            p->from = (i16)v[0];
            s->npast = GUS_MIN(s->npast + 1, DOC_SRV_BACK);
            k = &s->client[v[0]];
            k->seq = v[1];
            k->rev = last;
            k->known = 1;
            if (who[e.author % AUTHORS].index == e.author)
                strcpy(k->name, who[e.author % AUTHORS].name);
            break;
        }
    }
    mem_pfree(who);
    if (last != s->rev) {
        s->npast = 0;
        memset(s->client, 0, sizeof s->client);
    }
    return rc == GE_EOF ? GE_OK : rc;
}

/* A revision that is older than the ring; *at: where to look from, and where the
 * next one is. GE_NOTFOUND. */
static int older(const DocSrv *s, u32 rev, u32 *at, Past *p)
{
    Doc *d = s->d;
    JrReader jr;
    JrEntry e;
    JrHead h;
    u32 v[3];
    int rc = jr_rd_open(&jr, d->j.f, *at, d->j.size);

    memset(p, 0, sizeof *p);
    if (rc == GE_OK && *at == 0)
        rc = jr_rd_header(&jr, &h);
    while (rc == GE_OK && (rc = jr_brief(&jr, &e)) == GE_OK)
        switch (numbers(&e, v)) {
        case JRS_REV:
            p->off = e.off;
            break;
        case JRS_BATCH:
            if (v[2] < rev)
                break;
            if (v[2] > rev || v[0] >= DOC_SRV_CLIENTS)
                return GE_NOTFOUND;
            p->from = (i16)v[0];
            p->seq = v[1];
            *at = e.end;
            return GE_OK;
        }
    return rc == GE_EOF ? GE_NOTFOUND : rc;
}

/* ================= open and close ================= */

int doc_srv_open(DocSrv **out, Doc *d, const DocSrvHost *host, void *ctx,
                 u32 rev)
{
    DocSrv *s;
    int rc;

    *out = NULL;
    if (d->type->transform == NULL || d->type->bare == NULL ||
        d->type->co == NULL)
        return GE_UNSUPPORTED;
    if (d->read_only || d->link != NULL || (d->j.f < 0 && !d->later))
        return GE_PERM;
    rc = doc_need_journal(d);
    if (rc == GE_OK && rev == 0 && d->type->co->tidy != NULL)
        rc = d->type->co->tidy(d);
    if (rc == GE_OK)
        rc = jr_share(&d->j);
    if (rc != GE_OK)
        return rc;
    s = (DocSrv *)mem_pcalloc(sizeof *s);
    if (s != NULL)
        s->past = (Past *)mem_pcalloc((u16)(DOC_SRV_BACK * sizeof(Past)));
    if (s == NULL || s->past == NULL) {
        mem_pfree(s);
        return GE_NOMEM;
    }
    s->d = d;
    s->host = host;
    s->ctx = ctx;
    s->rev = rev;
    rc = rev != 0 ? from_before(s) : GE_OK;
    if (rc == GE_OK)
        rc = jr_server(&d->j, d->rev, d->clock, d->author, JRS_CLEAN, 1, rev,
                       0, 0);
    if (rc != GE_OK) {
        mem_pfree(s->past);
        mem_pfree(s);
        return rc;
    }
    d->served = 1;
    doc_srv_limit(s, DOC_SRV_BACK, DOC_SRV_MEM);
    doc_undo_clear(d);
    if (d->type->co->share != NULL)
        d->type->co->share(d->model, 1);
    *out = s;
    return GE_OK;
}

void doc_srv_limit(DocSrv *s, u16 back, u16 mem)
{
    s->back = (u16)GUS_MAX(1, GUS_MIN(back, DOC_SRV_BACK));
    s->room = (u16)GUS_MIN(mem, DOC_SRV_MEM);
}

void doc_srv_close(DocSrv *s)
{
    if (s == NULL)
        return;
    if (s->d->type->co->share != NULL)
        s->d->type->co->share(s->d->model, 0);
    s->d->served = 0;
    doc_ops_free(&s->mem);
    mem_pfree(s->past);
    mem_pfree(s);
}

int doc_srv_join(DocSrv *s, int c, const char *name)
{
    Client *k;

    if (c < 0)
        for (c = 0; c < DOC_SRV_CLIENTS && s->client[c].known; c++)
            ;
    if (c >= DOC_SRV_CLIENTS)
        return GE_TOOBIG;
    k = &s->client[c];
    (void)gus_strlcpy(k->name, name, sizeof k->name);
    k->who = 0;
    k->known = k->here = 1;
    return c;
}

void doc_srv_leave(DocSrv *s, int c)
{
    s->client[c].here = 0;
}

u32 doc_srv_rev(const DocSrv *s)
{
    return s->rev;
}

u32 doc_srv_seq(const DocSrv *s, int c)
{
    return s->client[c].seq;
}

/* ================= batches that were ================= */

/* Revision rev from the memory. */
static int from_mem(const DocSrv *s, u32 rev, DocOps *out)
{
    const Past *p = past_of(s, rev);
    u16 off = 0;
    u32 r;

    for (r = s->rev - s->in_mem + 1; r < rev; r++)
        off = (u16)(off + past_of(s, r)->len);
    if (p->len == 0)
        return GE_OK;
    out->h = mem_alloc(p->len);
    if (out->h == 0)
        return GE_NOMEM;
    memcpy(mem_lock(out->h), (const u8 *)mem_lock(s->mem.h) + off, p->len);
    mem_unlock(s->mem.h);
    mem_unlock(out->h);
    out->len = p->len;
    out->n = p->n;
    return GE_OK;
}

/* The same from the journal: what was applied, in its bare form, as in the
 * memory. */
static int from_journal(const DocSrv *s, const Past *p, DocOps *out)
{
    Doc *d = s->d;
    JrReader jr;
    JrEntry e;
    int rc = p->off < d->j.size ? GE_OK : jr_write(&d->j);

    if (rc == GE_OK && doc_journal_end(d) > d->j.size)
        rc = jr_write(&d->j);
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, d->j.f, p->off, d->j.size);
    if (rc == GE_OK)
        rc = jr_next(&jr, &e);
    if (rc == GE_OK && (e.kind != JR_SERVER || e.n < 2 || e.data[0] != JRS_REV))
        rc = GE_FORMAT;
    while (rc == GE_OK && (rc = jr_next(&jr, &e)) == GE_OK &&
           e.kind != JR_SERVER)
        if (e.kind == JR_OP)
            rc = doc_ops_bare(out, d->type->bare, e.data, e.n,
                              (u8)((e.flags & JRF_JOIN ? DOC_JOIN : 0) |
                                   (e.flags & JRF_DERIVED ? DOC_DERIVED : 0)));
    doc_op_shrink();
    return rc == GE_EOF ? GE_FORMAT : rc;
}

static int past_ops(const DocSrv *s, u32 rev, DocOps *out)
{
    memset(out, 0, sizeof *out);
    return s->rev - rev < s->in_mem ? from_mem(s, rev, out)
                                    : from_journal(s, past_of(s, rev), out);
}

/* Revision s->rev + 1 is applied: keeps its operations. */
static void remember(DocSrv *s, int c, u32 seq, u32 off, const DocOps *done)
{
    Past *p = past_of(s, s->rev + 1);
    u16 cut = 0, n = 0;
    u8 *m;

    /* The oldest in memory go; this is one that came after them. */
    while (s->in_mem > 0 && ((u32)s->mem.len - cut + done->len > s->room ||
                             s->in_mem == s->back)) {
        cut = (u16)(cut + past_of(s, s->rev + 1 - s->in_mem)->len);
        n = (u16)(n + past_of(s, s->rev + 1 - s->in_mem)->n);
        s->in_mem--;
    }
    if (cut > 0) {
        m = (u8 *)mem_lock(s->mem.h);
        memmove(m, m + cut, (u16)(s->mem.len - cut));
        mem_unlock(s->mem.h);
        s->mem.len = (u16)(s->mem.len - cut);
        s->mem.n = (u16)(s->mem.n - n);
    }
    p->off = off;
    p->seq = seq;
    p->from = (i16)c;
    p->len = done->len;
    p->n = done->n;
    s->rev++;
    if (s->npast < s->back)
        s->npast++;
    if (done->len <= s->room && doc_ops_append(&s->mem, done) == GE_OK) {
        s->in_mem++;
    } else {
        doc_ops_free(&s->mem);          /* then from the journal */
        s->in_mem = 0;
    }
}

/* ================= a batch ================= */

typedef struct Xf {
    DocKinds kinds;
    DocOps notes;               /* who lost: the client in the flags */
    i16 from;                   /* whose batch it is against */
} Xf;

static void xf_note(void *ctx, int what, int loser, const u8 *key, u16 klen,
                    const u8 *value, u16 vlen)
{
    Xf *f = (Xf *)ctx;

    /* What the sender lost he finds himself when the other batch gets to him. */
    if (loser == DOC_XF_A)
        doc_note_put(&f->notes, what, key, klen, value, vlen, (u8)f->from);
}

static int xf_kind(void *ctx, u16 id)
{
    return doc_kind_of(&((Xf *)ctx)->kinds, id);
}

static void answer(DocSrv *s, int c, int kind, u32 rev, u32 seq, int why)
{
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = (u8)kind;
    m.rev = rev;
    m.seq = seq;
    m.why = why;
    m.who = "";
    s->host->send(s->ctx, c, &m);
}

static void refuse(DocSrv *s, int c, u32 seq, int why, int who)
{
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_NAK;
    m.rev = s->rev;
    m.seq = seq;
    m.why = why;
    m.who = who >= 0 && who != c ? s->client[who].name : "";
    s->host->send(s->ctx, c, &m);
}

/* Carries the batch x over what its sender had not seen. *who: the client whose
 * batch it does not go together with. */
static int over_past(DocSrv *s, const DocMsg *m, DocOps *x, Xf *f, int *who)
{
    DocXf with;
    DocOps was;
    u32 r;
    int rc = GE_OK;

    memset(&with, 0, sizeof with);
    with.note = xf_note;
    with.kind_of = s->d->type->co->kind != NULL ? xf_kind : NULL;
    with.ctx = f;
    f->kinds.d = s->d;
    f->kinds.list[0] = &m->ops;
    f->kinds.list[1] = &s->mem;
    for (r = m->rev + 1; rc == GE_OK && r <= s->rev; r++) {
        rc = past_ops(s, r, &was);
        f->from = past_of(s, r)->from;
        f->kinds.list[2] = &was;
        if (rc == GE_OK)
            rc = doc_xf_lists(s->d->type->transform, &was, x, &with);
        f->kinds.list[2] = NULL;
        doc_ops_free(&was);
        if (rc != GE_OK)
            *who = f->from;
    }
    return rc;
}

/* What the role of client c allows. */
static int allowed(const DocSrv *s, int c, const DocOps *x)
{
    const u8 *op;
    u8 *buf, flags;
    u16 off = 0, n;
    int rc = GE_OK;

    if (s->host->may == NULL)
        return GE_OK;
    while (rc == GE_OK && off < x->len) {
        off = doc_ops_at((const u8 *)mem_lock(x->h), x->len, off, &op, &n,
                         &flags);
        buf = off != 0 ? (u8 *)mem_palloc(n) : NULL;
        if (buf != NULL)
            memcpy(buf, op, n);
        mem_unlock(x->h);
        if (buf == NULL)
            return off == 0 ? GE_FORMAT : GE_NOMEM;
        rc = s->host->may(s->ctx, c, buf, n);
        mem_pfree(buf);
    }
    return rc;
}

/* The notes for client c. */
static void notes_for(const DocOps *all, int c, DocOps *out)
{
    const u8 *op;
    u8 rec[2 + DOC_NOTE_KEY + DOC_NOTE_MAX], flags;
    u16 off = 0, n;

    while (off < all->len) {
        off = doc_ops_at((const u8 *)mem_lock(all->h), all->len, off, &op, &n,
                         &flags);
        if (off != 0 && n <= sizeof rec)
            memcpy(rec, op, n);
        mem_unlock(all->h);
        if (off == 0)
            return;
        if (flags == (u8)c && n <= sizeof rec)
            (void)doc_ops_add(out, rec, n, 0);
    }
}

/* Revision rev to client c. */
static int send_rev(DocSrv *s, int c, u32 rev, const Past *p, const DocOps *ops,
                    const DocOps *names, const DocOps *notes)
{
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_REMOTE;
    m.rev = rev;
    m.seq = p->from == c ? p->seq : 0;
    m.who = s->client[p->from].name;
    m.ops = *ops;
    m.names = *names;
    if (notes != NULL)
        notes_for(notes, c, &m.notes);
    s->host->send(s->ctx, c, &m);
    doc_ops_free(&m.notes);
    return GE_OK;
}

/* The number of client c as an author. To ask for it reads the whole journal: once
 * for each who joins, however many there are. */
static int author_of(DocSrv *s, int c, u32 *who)
{
    Client *k = &s->client[c];
    int rc = k->who == 0 ? doc_author_of(s->d, k->name, &k->who) : GE_OK;

    *who = k->who;
    return rc;
}

/* Applies x, batch number seq of client c; *done gets what was done, *at where
 * in the journal it begins. What was applied before an operation that does not
 * fit is taken back. The numbers of a client have gaps: one of a refused batch
 * is not used again. */
static int take_in(DocSrv *s, int c, u32 seq, const DocOps *x, DocOps *done,
                   u32 *at)
{
    Doc *d = s->d;
    u32 who = 0, off, end;
    int rc = author_of(s, c, &who), rc2;

    *at = off = doc_journal_end(d);     /* behind the entry of a new author */
    if (rc == GE_OK)
        rc = jr_server(&d->j, d->rev, d->clock, who, JRS_REV, 1, s->rev + 1, 0,
                       0);
    if (rc == GE_OK)
        rc = doc_apply_list(d, x, JRF_REMOTE | JRF_NOUNDO, who, done);
    if (rc == GE_OK)
        return jr_server(&d->j, d->rev, d->clock, who, JRS_BATCH, 3, (u32)c,
                         seq, s->rev + 1);
    end = doc_journal_end(d);
    rc2 = jr_server(&d->j, d->rev, d->clock, who, JRS_BACK, 1, s->rev, 0, 0);
    if (rc2 == GE_OK)
        rc2 = doc_take_back(d, off, end, DOC_P_RESYNC);
    if (rc2 == GE_OK)
        rc2 = jr_server(&d->j, d->rev, d->clock, who, JRS_CLEAN, 1, s->rev, 0,
                        0);
    return rc2 != GE_OK ? GE_IO : rc;
}

static int batch(DocSrv *s, int c, const DocMsg *m)
{
    Client *k = &s->client[c];
    DocOps x, done, names;
    Xf f;
    u32 off = 0;
    int rc, who = -1, i, dead = 0;

    if (m->seq <= k->seq) {             /* once more, after a break */
        answer(s, c, DOC_M_ACK, k->rev, m->seq, 0);
        return GE_OK;
    }
    if (m->rev > s->rev) {
        refuse(s, c, m->seq, GE_RANGE, -1);
        return GE_OK;
    }
    if (s->rev - m->rev > s->npast) {
        answer(s, c, DOC_M_STALE, s->rev, m->seq, 0);
        return GE_OK;
    }
    memset(&x, 0, sizeof x);
    memset(&done, 0, sizeof done);
    memset(&names, 0, sizeof names);
    memset(&f, 0, sizeof f);
    rc = doc_ops_append(&x, &m->ops);
    if (rc == GE_OK)
        rc = doc_names_in(s->d, &x, &m->names);
    if (rc == GE_OK)
        rc = over_past(s, m, &x, &f, &who);
    if (rc == GE_OK)
        rc = allowed(s, c, &x);
    if (rc == GE_OK) {
        rc = take_in(s, c, m->seq, &x, &done, &off);
        dead = rc == GE_IO;
    }
    if (rc == GE_OK) {
        remember(s, c, m->seq, off, &done);
        k->seq = m->seq;
        k->rev = s->rev;
        rc = doc_names_out(s->d, &done, &names);
        dead = rc != GE_OK;
    }
    if (rc == GE_OK) {
        answer(s, c, DOC_M_ACK, k->rev, k->seq, 0);
        for (i = 0; i < DOC_SRV_CLIENTS; i++)
            if (i != c && s->client[i].here)
                (void)send_rev(s, i, s->rev, past_of(s, s->rev), &done,
                               &names, &f.notes);
    } else if (!dead) {
        refuse(s, c, m->seq, rc, who);
    }
    doc_ops_free(&x);
    doc_ops_free(&done);
    doc_ops_free(&names);
    doc_ops_free(&f.notes);
    return dead ? rc : GE_OK;
}

static int catch_up(DocSrv *s, int c, const DocMsg *m)
{
    DocOps ops, names;
    Past old;
    const Past *p;
    u32 r, at = 0;
    int rc = jr_write(&s->d->j);

    if (m->rev <= s->rev && m->most != 0 && s->rev - m->rev > m->most) {
        answer(s, c, DOC_M_STALE, s->rev, 0, 0);
        return GE_OK;
    }
    if (rc == GE_OK && m->rev <= s->rev && s->rev - m->rev > s->npast)
        rc = older(s, m->rev + 1, &at, &old);
    if (m->rev > s->rev || rc == GE_NOTFOUND) {
        answer(s, c, DOC_M_STALE, s->rev, 0, GE_NOTFOUND);
        return GE_OK;
    }
    for (r = m->rev + 1, at = 0; rc == GE_OK && r <= s->rev; r++) {
        memset(&names, 0, sizeof names);
        memset(&ops, 0, sizeof ops);
        p = &old;
        if (s->rev - r < s->npast) {
            p = past_of(s, r);
            rc = past_ops(s, r, &ops);
        } else {
            rc = older(s, r, &at, &old);
            if (rc == GE_OK)
                rc = from_journal(s, p, &ops);
        }
        if (rc == GE_OK)
            rc = doc_names_out(s->d, &ops, &names);
        if (rc == GE_OK)
            rc = send_rev(s, c, r, p, &ops, &names, NULL);
        doc_ops_free(&names);
        doc_ops_free(&ops);
    }
    if (rc == GE_OK)
        answer(s, c, DOC_M_JOINED, s->rev, s->client[c].seq, 0);
    return rc;
}

int doc_srv_msg(DocSrv *s, int c, const DocMsg *m)
{
    if (c < 0 || c >= DOC_SRV_CLIENTS || !s->client[c].known)
        return GE_RANGE;
    if (m->kind == DOC_M_OP)
        return batch(s, c, m);
    if (m->kind == DOC_M_CATCHUP)
        return catch_up(s, c, m);
    return GE_OK;
}

void doc_srv_check(DocSrv *s)
{
    DocMsg m;
    int i;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_CHECK;
    m.rev = s->rev;
    m.sum = s->d->type->checksum(s->d->model);
    m.who = "";
    for (i = 0; i < DOC_SRV_CLIENTS; i++)
        if (s->client[i].here)
            s->host->send(s->ctx, i, &m);
}
