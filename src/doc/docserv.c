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
    u32 at;                     /* where its operations begin in DocSrv.mem, as
                                 * if nothing had ever been cut from that, */
    u16 len, n;                 /* and how many bytes and operations they are */
    i16 from;                   /* the client */
} Past;

#define WORK 1024               /* multiple of 4 */

typedef struct Client {
    u32 seq, rev;               /* his last batch that was taken */
    u32 who;                    /* his number in the journal; 0: not asked yet */
    u32 since;                  /* batches up to this revision are of somebody who
                                 * had his number before */
    u8 known, here;
    char name[32];
} Client;

#define SUM_STEP 1000           /* characters: 0.2 s on the 68010 */

struct DocSrv {
    Doc *d;
    const DocSrvHost *host;
    void *ctx;
    u32 rev;
    u16 back, room;             /* doc_srv_limit() */
    Past *past;                 /* of revision r at r % DOC_SRV_BACK */
    u32 npast;                  /* revisions that are there, up to rev */
    u32 base, base_off;         /* the first revision known, and where its entry is; */
    u8 begun;                   /* that is where the next one begins, not it */
    DocOps mem;                 /* the operations of the last in_mem of them, one
                                 * batch after the other, as they were applied;
                                 * in front of them some that are out of use */
    u32 cut;                    /* Past.at of the first byte of mem */
    u32 in_mem;
    /* Lists for one batch. Their blocks stay, if they are short. */
    DocOps x, spare, done, names;
    DocOps authors;             /* all in the journal: number (4), name */
    u32 next_author;            /* 0: the journal was not read yet */
    i16 map[256];               /* styles: the number here of the sender's, -1 */
    u8 seen[32];                /* a bit for each number met, else 0 */
    i16 top;                    /* above the last client that is known */
    Client client[DOC_SRV_CLIENTS];
    u8 *work;                   /* WORK bytes */
    u32 sum_at, sum, sum_rev;   /* doc_srv_check_some(); sum_at 0: none is under way */
};

/* Whether a document can be served at all. */
static int can_serve(const Doc *d)
{
    if (d->type->transform == NULL || d->type->bare == NULL ||
        d->type->co == NULL)
        return GE_UNSUPPORTED;
    return d->read_only || d->link != NULL || (d->j.f < 0 && !d->later)
               ? GE_PERM : GE_OK;
}

static void srv_free(DocSrv *s)
{
    doc_ops_free(&s->mem);
    doc_ops_free(&s->x);
    doc_ops_free(&s->spare);
    doc_ops_free(&s->done);
    doc_ops_free(&s->names);
    doc_ops_free(&s->authors);
    mem_pfree(s->work);
    mem_pfree(s->past);
    mem_pfree(s);
}

static DocSrv *srv_make(Doc *d, const DocSrvHost *host, void *ctx)
{
    DocSrv *s = (DocSrv *)mem_pcalloc(sizeof *s);

    if (s == NULL)
        return NULL;
    s->past = (Past *)mem_pcalloc((u16)(DOC_SRV_BACK * sizeof(Past)));
    s->work = (u8 *)mem_palloc(WORK);
    if (s->past == NULL || s->work == NULL) {
        srv_free(s);
        return NULL;
    }
    memset(s->map, 0xFF, sizeof s->map);
    s->d = d;
    s->host = host;
    s->ctx = ctx;
    doc_srv_limit(s, DOC_SRV_BACK, DOC_SRV_MEM);
    return s;
}

/* It is served from now on. */
static void srv_begin(DocSrv *s)
{
    Doc *d = s->d;

    d->served = 1;
    if (d->type->co->share != NULL)
        d->type->co->share(d->model, 1);
}

int doc_srv_open(DocSrv **out, Doc *d, const DocSrvHost *host, void *ctx,
                 u32 rev)
{
    DocSrv *s;
    u32 off = 0;
    int rc = can_serve(d);

    *out = NULL;
    if (rc == GE_OK)
        rc = doc_need_journal(d);
    if (rc == GE_OK && rev == 0 && d->type->co->tidy != NULL)
        rc = d->type->co->tidy(d);
    if (rc == GE_OK)
        rc = jr_share(&d->j);
    if (rc == GE_OK) {
        off = doc_journal_end(d);
        rc = jr_server(&d->j, d->rev, d->clock, d->author, JRS_CLEAN, 1, rev,
                       0, 0);
    }
    if (rc != GE_OK)
        return rc;
    s = srv_make(d, host, ctx);
    if (s == NULL)
        return GE_NOMEM;
    s->rev = s->base = rev;
    s->base_off = off;
    s->begun = 1;
    doc_undo_clear(d);
    srv_begin(s);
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
    srv_free(s);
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
    if (!k->known)
        k->since = k->rev = s->rev;
    k->known = k->here = 1;
    s->top = (i16)GUS_MAX(s->top, c + 1);
    return c;
}

void doc_srv_leave(DocSrv *s, int c)
{
    s->client[c].here = 0;
}

void doc_srv_forget(DocSrv *s, int c)
{
    memset(&s->client[c], 0, sizeof s->client[c]);
}

u32 doc_srv_rev(const DocSrv *s)
{
    return s->rev;
}

u32 doc_srv_seq(const DocSrv *s, int c)
{
    return s->client[c].seq;
}

void doc_srv_slot(const DocSrv *s, int c, DocSrvSlot *slot)
{
    const Client *k = &s->client[c];

    slot->name = k->known ? k->name : NULL;
    slot->seq = k->seq;
    slot->rev = k->rev;
    slot->since = k->since;
}

u32 doc_srv_oldest(const DocSrv *s)
{
    return s->rev - s->npast;
}

static Past *past_of(const DocSrv *s, u32 rev)
{
    return &s->past[rev % DOC_SRV_BACK];
}

/* Whose batch p, revision rev, was; -1: of somebody whose number another one has now. */
static int from_of(const DocSrv *s, u32 rev, const Past *p)
{
    const int c = p->from;

    return s->client[c].known && rev > s->client[c].since ? c : -1;
}

u32 doc_srv_off(const DocSrv *s, u32 rev)
{
    if (rev == s->base)
        return s->base_off;
    return rev <= s->rev && s->rev - rev < s->npast ? past_of(s, rev)->off : 0;
}

u32 doc_srv_end(const DocSrv *s)
{
    return doc_journal_end(s->d);
}

/* The last revision that begins before off. */
static int rev_before(const DocSrv *s, u32 off, u32 *rev)
{
    u32 r;

    for (r = s->rev; s->rev - r < s->npast; r--)
        if (past_of(s, r)->off < off)
            break;
    *rev = r;
    /* Where the numbering began the file was written. */
    return s->rev - r < s->npast || (s->begun && r == s->base) ? GE_OK
                                                               : GE_NOTFOUND;
}

int doc_srv_filed(const DocSrv *s, u32 *rev)
{
    return rev_before(s, s->d->snap_end, rev);
}

int doc_srv_pointed(const DocSrv *s, u32 *rev)
{
    return s->d->point != 0 ? rev_before(s, s->d->point, rev) : GE_NOTFOUND;
}

void doc_srv_saving(const DocSrv *s, u32 *done, u32 *of)
{
    const DocJob *job = s->d->job;

    *of = s->d->file.size + s->d->file.size / 8 + 1;
    *done = job != NULL && job->step >= JS_STEP
                ? GUS_MIN(io_wr_tell(&job->w), *of) : 0;
}

/* ================= loading ================= */

int doc_srv_load(Doc **out, const DocType *type, const char *path,
                 const DocSrvFrom *from, DocOpenInfo *info)
{
    int rc;

    doc_from = from;
    rc = doc_open(out, type, path, 0, info);
    doc_from = NULL;
    return rc;
}

u32 doc_srv_names(const Doc *d)
{
    return d->names_at != 0 ? d->names_at : doc_journal_end(d);
}

/* The buffers of who is interrupted stay as they are: there is a second set. */
static DocBufs *others;

int doc_apart(int on)
{
    DocBufs *b = others;

    if (b == NULL && !on)
        return GE_OK;
    if (b == NULL) {
        b = (DocBufs *)mem_palloc(sizeof *b);
        if (b == NULL)
            return GE_NOMEM;
        b->op = b->small;
        b->op_size = OP_SMALL;
    }
    others = doc_bufs;
    doc_bufs = b;
    jr_forget();                        /* each has journals that the other changed */
    return GE_OK;
}

void doc_apart_end(void)
{
    if (others != NULL && others->op != others->small)
        mem_pfree(others->op);
    mem_pfree(others);
    others = NULL;
}

/* ================= the server's entries in a journal ================= */

/* A SERVER entry: what, and up to three numbers. */
typedef struct Said {
    u8 what, n;
    u32 v[3];
} Said;

/* The next entry of a journal whose operations were all looked at when it was opened:
 * they are passed over. *what is 0 if it is no SERVER entry. */
static int next_said(JrReader *jr, JrEntry *e, Said *a)
{
    const u8 *p, *end;
    int k = 1, rc = jr_pass(jr, e);

    memset(a, 0, sizeof *a);
    if (rc != GE_OK || e->kind != JR_SERVER || e->n == 0)
        return rc;
    a->what = e->data[0];
    p = e->data + 1;
    end = e->data + e->n;
    while (a->n < 3 && p < end && (k = gus_vget(p, end, &a->v[a->n])) > 0) {
        p += k;
        a->n++;
    }
    return k > 0 ? GE_OK : GE_FORMAT;
}

static int read_from(Doc *d, JrReader *jr, u32 off)
{
    int rc = jr_write(&d->j);

    if (rc == GE_OK && off > d->j.size)
        rc = GE_FORMAT;
    if (rc == GE_OK)
        rc = jr_rd_open(jr, d->j.f, off, d->j.size);
    jr->r.cap = sizeof doc_iobuf;
    return rc;
}

int doc_srv_places(Doc *d, u16 every, int (*tell)(void *ctx, u32 rev, u32 off),
                   void *ctx)
{
    JrReader jr;
    JrEntry e;
    JrHead h;
    Said a;
    u32 rev = 0, half = 0;
    u16 n = 0;
    int rc, begun = 0;

    rc = read_from(d, &jr, 0);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &h);
    while (rc == GE_OK && (rc = next_said(&jr, &e, &a)) == GE_OK) {
        if ((++n & 15) == 0 && doc_say(DOC_P_OPEN, e.off, d->j.size))
            return GE_CANCEL;
        if (a.what == JRS_REV) {
            half = e.off;
        } else if (a.what == JRS_CLEAN && a.v[0] == 0 && (!begun || rev != 0)) {
            begun = 1;
            rev = 0;
            rc = tell(ctx, 0, e.off);
        } else if (a.what == JRS_BATCH && begun && a.v[2] == rev + 1) {
            rev++;
            if (rev % every == 0)
                rc = tell(ctx, rev, half);
        }
    }
    return rc == GE_EOF ? GE_OK : rc;
}

/* ================= batches that were ================= */

/* Where the operations of revision rev begin in s->mem. */
static u16 mem_at(const DocSrv *s, u32 rev)
{
    return (u16)(past_of(s, rev)->at - s->cut);
}

static int in_memory(const DocSrv *s, u32 rev)
{
    return s->rev - rev < s->in_mem;
}

/* Revision rev from the memory. */
static int from_mem(const DocSrv *s, u32 rev, DocOps *out)
{
    const Past *p = past_of(s, rev);

    if (p->len == 0)
        return GE_OK;
    out->h = mem_alloc(p->len);
    if (out->h == 0)
        return GE_NOMEM;
    memcpy(mem_lock(out->h), (const u8 *)mem_lock(s->mem.h) + mem_at(s, rev),
           p->len);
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
    return in_memory(s, rev) ? from_mem(s, rev, out)
                             : from_journal(s, past_of(s, rev), out);
}

/* Room for n more bytes in s->mem. What is out of use there is cut off only when
 * the block is full, a quarter longer than what may be in use: so a byte is moved
 * four times and not with every batch. GE_NOMEM: as it was. */
static int mem_room(DocSrv *s, u16 n)
{
    const u16 most = (u16)(s->room + s->room / 4);
    u16 cut, want;
    u8 *m;

    if (s->mem.h != 0 && (u32)s->mem.len + n <= mem_size(s->mem.h))
        return GE_OK;
    if ((u32)s->mem.len + n > most) {
        cut = s->in_mem > 0 ? mem_at(s, s->rev + 1 - s->in_mem) : s->mem.len;
        if (cut > 0) {
            m = (u8 *)mem_lock(s->mem.h);
            memmove(m, m + cut, (u16)(s->mem.len - cut));
            mem_unlock(s->mem.h);
            s->mem.len = (u16)(s->mem.len - cut);
            s->cut += cut;
        }
    }
    n = (u16)(s->mem.len + n);
    if (s->mem.h != 0 && n <= mem_size(s->mem.h))
        return GE_OK;
    want = (u16)GUS_MIN(GUS_MAX(2UL * n, 256), most);
    if (s->mem.h == 0) {
        s->mem.h = mem_alloc(want);
        return s->mem.h != 0 ? GE_OK : GE_NOMEM;
    }
    return mem_resize(s->mem.h, want);
}

/* Revision s->rev + 1 is applied: keeps its operations. */
static void remember(DocSrv *s, int c, u32 seq, u32 off, const DocOps *done)
{
    Past *p = past_of(s, s->rev + 1);
    u32 used;

    /* The oldest in memory go; this is one that came after them. */
    used = s->in_mem > 0 ? (u16)(s->mem.len - mem_at(s, s->rev + 1 - s->in_mem))
                         : 0;
    while (s->in_mem > 0 &&
           (used + done->len > s->room || s->in_mem == s->back)) {
        used -= past_of(s, s->rev + 1 - s->in_mem)->len;
        s->in_mem--;
    }
    if (done->len > s->room || mem_room(s, done->len) != GE_OK) {
        doc_ops_free(&s->mem);          /* then from the journal */
        s->in_mem = 0;
    } else {
        s->in_mem++;
    }
    p->off = off;
    p->seq = seq;
    p->from = (i16)c;
    p->at = s->cut + s->mem.len;
    p->len = done->len;
    p->n = done->n;
    s->rev++;
    if (s->npast < s->back)
        s->npast++;
    if (s->in_mem > 0)                  /* there is room */
        (void)doc_ops_append(&s->mem, done);
    s->mem.n = (u16)(s->mem.len > 0);   /* nobody counts them */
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

/* Gives a list of the server back its state between two batches. */
static void clear(DocOps *l)
{
    if (l->h != 0 && mem_size(l->h) > WORK)
        doc_ops_free(l);
    l->len = l->n = 0;
}

/* A copy of the operation at *off, in s->work or, if it is long, in a block:
 * let_go() afterwards. *off becomes that of the next one. */
static u8 *take_op(DocSrv *s, const DocOps *l, u16 *off, u16 *n, u8 *flags,
                   int *rc)
{
    const u8 *op;
    u8 *buf = NULL;

    *off = doc_ops_at((const u8 *)mem_lock(l->h), l->len, *off, &op, n, flags);
    *rc = GE_FORMAT;
    if (*off != 0) {
        *rc = GE_NOMEM;
        buf = *n <= WORK ? s->work : (u8 *)mem_palloc(*n);
        if (buf != NULL) {
            memcpy(buf, op, *n);
            *rc = GE_OK;
        }
    }
    mem_unlock(l->h);
    return buf;
}

static void let_go(DocSrv *s, u8 *buf)
{
    if (buf != s->work)
        mem_pfree(buf);
}

/* ---- styles ----
 * Few operations have a number of a style that the user made: DocCo.look() says
 * which. */

/* DOC_LOOK_* for all of a list, or an error. */
static int look_at(const DocSrv *s, const DocOps *l)
{
    const DocCo *co = s->d->type->co;
    const u8 *p, *op;
    u8 flags;
    u16 off = 0, n;
    int look = 0, k = 0;

    if (co->look == NULL)
        return DOC_LOOK_WORDS | DOC_LOOK_MODEL;
    if (l->len == 0)
        return 0;
    p = (const u8 *)mem_lock(l->h);
    while (k >= 0 && off < l->len) {
        off = doc_ops_at(p, l->len, off, &op, &n, &flags);
        k = off != 0 ? co->look(op, n) : GE_FORMAT;
        look |= k;
        if (off == 0)
            break;
    }
    mem_unlock(l->h);
    return k < 0 ? k : look;
}

static int word_in(void *ctx, int id)
{
    const DocSrv *s = (const DocSrv *)ctx;

    return id >= 0 && id < 256 && s->map[id] >= 0 ? s->map[id] : GE_FORMAT;
}

static int word_seen(void *ctx, int id)
{
    if (id < 0 || id > 255)
        return GE_FORMAT;
    ((DocSrv *)ctx)->seen[id >> 3] |= (u8)(1 << (id & 7));
    return id;
}

/* DocCo.words() for all operations of a list, where they lie. */
static int all_words(DocSrv *s, DocOps *l, int (*fn)(void *ctx, int id))
{
    const u8 *op;
    u8 *p, flags;
    u16 off = 0, at, n;
    int rc = GE_OK;

    if (l->len == 0)
        return GE_OK;
    p = (u8 *)mem_lock(l->h);
    while (rc == GE_OK && off < l->len) {
        at = off;
        off = doc_ops_at(p, l->len, off, &op, &n, &flags);
        if (off == 0) {
            rc = GE_FORMAT;
            break;
        }
        rc = s->d->type->co->words(p + at + DOC_OPS_HEAD, n, fn, s);
    }
    mem_unlock(l->h);
    return rc;
}

/* As doc_names_in(). Each name is looked up, and the table is empty again after
 * it. */
static int names_in(DocSrv *s, DocOps *x, const DocOps *names)
{
    const u8 *p;
    char name[33];
    u8 flags, no = 0;
    u16 off, n;
    int rc = GE_OK, pass, id;

    for (pass = 0; pass < 2; pass++) {
        for (off = 0; off < names->len; ) {
            off = doc_ops_at((const u8 *)mem_lock(names->h), names->len, off,
                             &p, &n, &flags);
            if (off != 0 && n >= 2 && n <= sizeof name) {
                no = p[0];
                memcpy(name, p + 1, (u16)(n - 1));
                name[n - 1] = '\0';
            } else {
                off = 0;
            }
            mem_unlock(names->h);
            if (off == 0) {
                rc = GE_FORMAT;
                break;
            }
            id = pass == 0 && rc == GE_OK
                     ? s->d->type->co->word_id(s->d->model, name) : -1;
            s->map[no] = (i16)id;
            if (pass == 0 && id < 0) {
                rc = id;
                break;
            }
        }
        if (pass == 0 && rc == GE_OK)
            rc = all_words(s, x, word_in);
    }
    return rc;
}

/* As doc_names_out(). */
static int names_out(DocSrv *s, DocOps *l, DocOps *names)
{
    const DocCo *co = s->d->type->co;
    u8 rec[1 + 32];
    const char *t;
    int rc, i, bits;
    u16 n;

    rc = all_words(s, l, word_seen);
    for (i = 0; i < 256; i++) {
        bits = s->seen[i >> 3];
        if (bits == 0) {
            i |= 7;
            continue;
        }
        if ((i & 7) == 7)
            s->seen[i >> 3] = 0;
        if (rc != GE_OK || !(bits & (1 << (i & 7))))
            continue;
        t = co->word(s->d->model, i);
        if (t == NULL) {
            rc = GE_FORMAT;
            continue;
        }
        n = (u16)GUS_MIN(strlen(t), 32);
        rec[0] = (u8)i;
        memcpy(rec + 1, t, n);
        rc = doc_ops_add(names, rec, (u16)(n + 1), 0);
    }
    return rc;
}

/* ---- against what was ---- */

/* Carries the batch s->x over what its sender had not seen. *who: the client whose
 * batch it does not go together with. */
static int over_past(DocSrv *s, const DocMsg *m, Xf *f, int *who)
{
    const DocTransform fn = s->d->type->transform;
    DocXf with;
    DocOps was;
    const Past *p;
    u32 r;
    u16 at;
    int rc = GE_OK;

    memset(&with, 0, sizeof with);
    with.note = xf_note;
    with.kind_of = s->d->type->co->kind != NULL ? xf_kind : NULL;
    with.ctx = f;
    with.work = s->work;
    with.room = WORK;
    f->kinds.d = s->d;
    f->kinds.list[0] = &m->ops;
    f->kinds.list[1] = &s->mem;
    for (r = m->rev + 1; rc == GE_OK && r <= s->rev; r++) {
        p = past_of(s, r);
        f->from = (i16)from_of(s, r, past_of(s, r));
        if (in_memory(s, r)) {
            at = mem_at(s, r);
            rc = doc_xf_over(fn, &s->mem, at, (u16)(at + p->len), &s->x,
                             &s->spare, &with);
        } else {
            rc = past_ops(s, r, &was);
            f->kinds.list[2] = &was;
            if (rc == GE_OK)
                rc = doc_xf_over(fn, &was, 0, was.len, &s->x, &s->spare, &with);
            f->kinds.list[2] = NULL;
            doc_ops_free(&was);
        }
        if (rc != GE_OK)
            *who = f->from;
    }
    return rc;
}

/* What the role of client c allows. */
static int allowed(DocSrv *s, int c, const DocOps *x)
{
    u8 *buf, flags;
    u16 off = 0, n;
    int rc = GE_OK;

    if (s->host->may == NULL)
        return GE_OK;
    while (rc == GE_OK && off < x->len) {
        buf = take_op(s, x, &off, &n, &flags, &rc);
        if (rc == GE_OK)
            rc = s->host->may(s->ctx, c, buf, n);
        let_go(s, buf);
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

/* Revision rev to client c, who asks for it. */
static int send_rev(DocSrv *s, int c, u32 rev, const Past *p, const DocOps *ops,
                    const DocOps *names)
{
    const int from = from_of(s, rev, p);
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_REMOTE;
    m.rev = rev;
    m.seq = from == c ? p->seq : 0;
    m.who = from >= 0 ? s->client[from].name : "";
    m.ops = *ops;
    m.names = *names;
    s->host->send(s->ctx, c, &m);
    return GE_OK;
}

/* ---- authors ---- */

/* When the list is full, after some 800 names, the others get a new number each
 * time the server starts. */
static int author_add(DocSrv *s, u32 index, const u8 *name, u16 n)
{
    u8 rec[4 + 32];
    int rc;

    n = (u16)GUS_MIN(n, 32);
    gus_put32(rec, index);
    memcpy(rec + 4, name, n);
    rc = doc_ops_add(&s->authors, rec, (u16)(4 + n), 0);
    return rc == GE_TOOBIG ? GE_OK : rc;
}

/* Reads who is in the journal: once for a document, as it can have hundreds of
 * thousands of entries. From then on nobody but the server adds one. */
static int read_authors(DocSrv *s)
{
    Doc *d = s->d;
    JrReader jr;
    JrEntry e;
    JrHead h;
    const u8 *p, *end;
    u32 i, len;
    int k, rc = jr_write(&d->j);

    s->next_author = 1;
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, d->j.f, 0, d->j.size);
    if (rc == GE_OK) {
        jr.r.cap = sizeof doc_iobuf;
        rc = jr_rd_header(&jr, &h);
    }
    while (rc == GE_OK && (rc = jr_skim(&jr, &e)) == GE_OK) {
        if (e.kind != JR_AUTHOR)
            continue;
        p = e.data;
        end = p + e.n;
        k = gus_vget(p, end, &i);
        if (k == 0)
            continue;
        p += k;
        if (i >= s->next_author)
            s->next_author = i + 1;
        k = gus_vget(p, end, &len);
        p += k;
        if (k != 0 && len == (u32)(end - p))
            rc = author_add(s, i, p, (u16)len);
    }
    if (rc == GE_EOF)
        return GE_OK;
    s->next_author = 0;
    doc_ops_free(&s->authors);
    return rc;
}

/* The number of client c as an author. */
static int author_of(DocSrv *s, int c, u32 *who)
{
    Client *k = &s->client[c];
    const char *name = k->name[0] != '\0' ? k->name : "?";
    const u16 len = (u16)strlen(name);
    const u8 *p, *rec;
    u8 flags;
    u16 off, n;
    int rc = GE_OK;

    if (k->who == 0 && s->next_author == 0)
        rc = read_authors(s);
    if (k->who == 0 && rc == GE_OK && s->authors.len > 0) {
        p = (const u8 *)mem_lock(s->authors.h);
        /* The last with this name, as in doc_who(). */
        for (off = 0; off < s->authors.len; ) {
            off = doc_ops_at(p, s->authors.len, off, &rec, &n, &flags);
            if (off == 0)
                break;
            if (n == len + 4 && memcmp(rec + 4, name, len) == 0)
                k->who = gus_get32(rec);
        }
        mem_unlock(s->authors.h);
    }
    if (k->who == 0 && rc == GE_OK) {
        rc = author_add(s, s->next_author, (const u8 *)name, len);
        if (rc == GE_OK)
            rc = doc_put_name(s->d, s->next_author, name);
        if (rc == GE_OK)
            k->who = s->next_author++;
        else
            s->next_author = 0;         /* reads it again */
    }
    if (rc != GE_OK && s->next_author == 0)
        doc_ops_free(&s->authors);
    *who = k->who;
    return rc;
}

/* ---- the batch itself ---- */

/* doc_apply_list() for the operation op alone. */
static int apply_slowly(DocSrv *s, const u8 *op, u16 n, u8 flags, u32 who)
{
    DocOps one;
    int rc;

    memset(&one, 0, sizeof one);
    rc = doc_ops_add(&one, op, n, flags);
    if (rc == GE_OK)
        rc = doc_apply_list(s->d, &one, JRF_REMOTE | JRF_NOUNDO, who, &s->done);
    doc_ops_free(&one);
    return rc;
}

/* Applies s->x; s->done gets what was done. look: DOC_LOOK_* of it. */
static int apply_all(DocSrv *s, int look, u32 who)
{
    Doc *d = s->d;
    const DocCo *co = d->type->co;
    DocDone one;
    u8 *buf, flags;
    u16 off = 0, n;
    int rc = GE_OK;

    while (rc == GE_OK && off < s->x.len) {
        buf = take_op(s, &s->x, &off, &n, &flags, &rc);
        if (rc != GE_OK)
            break;
        flags &= DOC_JOIN | DOC_DERIVED;
        if (co->whole != NULL && (look & DOC_LOOK_MODEL)) {
            rc = apply_slowly(s, buf, n, flags, who);
            let_go(s, buf);
            continue;
        }
        if (co->clash != NULL && (look & DOC_LOOK_MODEL))
            rc = co->clash(d->model, buf, n);
        if (rc == GE_OK)
            rc = doc_apply_as(d, buf, n, JRF_REMOTE | JRF_NOUNDO |
                              (flags & DOC_JOIN ? JRF_JOIN : 0) |
                              (flags & DOC_DERIVED ? JRF_DERIVED : 0),
                              DOC_FROM_REMOTE, who, &one);
        if (rc == GE_TOOBIG && co->cut != NULL) {
            rc = apply_slowly(s, buf, n, flags, who);
        } else if (rc == GE_OK && one.len > 0) {
            /* Where nothing had to be added to it, it is its bare form: look()
             * has seen that nothing is recorded in it. */
            if (co->look != NULL && one.len == n &&
                memcmp(doc_opfull, buf, n) == 0)
                rc = doc_ops_add(&s->done, buf, n, flags);
            else
                rc = doc_ops_bare(&s->done, d->type->bare, doc_opfull, one.len,
                                  flags);
        }
        let_go(s, buf);
    }
    return rc;
}

/* DocSrvHost.fits. */
static int fits(const DocSrv *s, const DocOps *ops, const DocOps *names,
                const DocOps *notes)
{
    return s->host->fits == NULL ? 1
        : s->host->fits(s->ctx, ops->len, names->len,
                        (u16)(notes != NULL ? notes->len : 0));
}

/* Takes back what is there of the batch whose SERVER entry is at off. */
static int batch_back(DocSrv *s, u32 who, u32 off)
{
    Doc *d = s->d;
    const u32 end = doc_journal_end(d);
    int rc = jr_server(&d->j, d->rev, d->clock, who, JRS_BACK, 1, s->rev, 0, 0);

    if (rc == GE_OK)
        rc = doc_take_back(d, off, end, DOC_P_RESYNC);
    if (rc == GE_OK)
        rc = jr_server(&d->j, d->rev, d->clock, who, JRS_CLEAN, 1, s->rev, 0, 0);
    return rc;
}

/* Applies s->x, batch seq of client c; *at: where in the journal it begins. s->names
 * gets the names of what was done. What was applied before an operation that does not
 * fit is taken back, as is all if it has grown too long for a message, or if the
 * journal cannot take its end. */
static int take_in(DocSrv *s, int c, u32 seq, int look, u32 *at)
{
    Doc *d = s->d;
    u32 who = 0, off;
    int rc = author_of(s, c, &who);

    *at = off = doc_journal_end(d);     /* behind the entry of a new author */
    if (rc == GE_OK)
        rc = jr_server(&d->j, d->rev, d->clock, who, JRS_REV, 1, s->rev + 1, 0,
                       0);
    if (rc != GE_OK)
        return rc;                      /* nothing has begun */
    rc = apply_all(s, look, who);
    if (rc == GE_OK && d->type->co->words != NULL && (look & DOC_LOOK_WORDS))
        rc = names_out(s, &s->done, &s->names);
    if (rc == GE_OK && fits(s, &s->done, &s->names, NULL) < 0)
        rc = GE_TOOBIG;
    if (rc == GE_OK)
        rc = jr_server(&d->j, d->rev, d->clock, who, JRS_BATCH, 3, (u32)c, seq,
                       s->rev + 1);
    return rc == GE_OK || batch_back(s, who, off) == GE_OK ? rc : GE_IO;
}

/* The batch of client c, as the others get it. */
static void tell_all(DocSrv *s, int c, const DocOps *notes)
{
    Client *k = s->client, *const end = k + s->top;
    DocMsg m;
    int i;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_REMOTE;
    m.rev = s->rev;
    m.who = s->client[c].name;
    m.ops = s->done;
    m.names = s->names;
    for (i = 0; k < end; i++, k++) {
        if (!k->here || i == c)
            continue;
        if (notes->len > 0)
            notes_for(notes, i, &m.notes);
        if (m.notes.len > 0 && fits(s, &m.ops, &m.names, &m.notes) <= 0)
            doc_ops_free(&m.notes);
        s->host->send(s->ctx, i, &m);
        if (notes->len > 0)
            doc_ops_free(&m.notes);
    }
}

static int batch(DocSrv *s, int c, const DocMsg *m)
{
    Client *k = &s->client[c];
    const int words = s->d->type->co->words != NULL ? DOC_LOOK_WORDS : 0;
    Xf f;
    u32 off = 0;
    int rc, who = -1, dead = 0, look;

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
    memset(&f, 0, sizeof f);
    look = look_at(s, &m->ops);
    rc = look < 0 ? look : doc_ops_append(&s->x, &m->ops);
    if (rc == GE_OK && (look & words))
        rc = names_in(s, &s->x, &m->names);
    if (rc == GE_OK && m->rev < s->rev) {
        rc = over_past(s, m, &f, &who);
        /* It can have got ranges of comments that it did not have. */
        if (rc == GE_OK && s->d->type->co->look != NULL) {
            look = look_at(s, &s->x);
            rc = look < 0 ? look : GE_OK;
        }
    }
    if (rc == GE_OK)
        rc = allowed(s, c, &s->x);
    if (rc == GE_OK && fits(s, &s->x, &m->names, NULL) < 0)
        rc = GE_TOOBIG;
    if (rc == GE_OK) {
        rc = take_in(s, c, m->seq, look, &off);
        dead = rc == GE_IO;
    }
    if (rc == GE_OK) {
        remember(s, c, m->seq, off, &s->done);
        k->seq = m->seq;
        k->rev = s->rev;
        answer(s, c, DOC_M_ACK, k->rev, k->seq, 0);
        tell_all(s, c, &f.notes);
    } else if (!dead) {
        refuse(s, c, m->seq, rc, who);
    }
    clear(&s->x);
    clear(&s->spare);
    clear(&s->done);
    clear(&s->names);
    doc_ops_free(&f.notes);
    return dead ? rc : GE_OK;
}

/* A revision that is not in the table any more. */
typedef struct Older {
    u32 rev, at;                /* the next one, and where it begins; 0: to be looked
                                 * for */
    Past p;                     /* the one before that */
} Older;

static int older_at(void *ctx, u32 rev, u32 off)
{
    Older *o = (Older *)ctx;

    if (rev == 0)
        o->at = 0;                      /* those before have other numbers */
    else if (rev == o->rev)
        o->at = off;
    return GE_OK;
}

/* Reads the next one into o->p. GE_NOTFOUND: the journal does not have it. */
static int older(const DocSrv *s, Older *o)
{
    JrReader jr;
    JrEntry e;
    Said a;
    u32 rev = o->rev;
    int rc = GE_OK;

    memset(&o->p, 0, sizeof o->p);
    if (o->at == 0 && (s->host->place == NULL ||
                       s->host->place(s->ctx, &rev, &o->at) != GE_OK)) {
        o->at = 0;
        rc = doc_srv_places(s->d, 1, older_at, o);
    }
    if (rc == GE_OK && o->at == 0)
        return GE_NOTFOUND;
    if (rc == GE_OK)
        rc = read_from(s->d, &jr, o->at);
    while (rc == GE_OK && (rc = next_said(&jr, &e, &a)) == GE_OK) {
        if (a.what == JRS_REV)
            o->p.off = e.off;           /* of several only the last was taken */
        if (a.what != JRS_BATCH)
            continue;
        if (a.v[2] < o->rev)
            continue;                   /* the place was an earlier one */
        if (a.v[2] > o->rev || a.v[0] >= DOC_SRV_CLIENTS)
            return GE_NOTFOUND;
        o->p.from = (i16)a.v[0];
        o->p.seq = a.v[1];
        o->rev++;
        o->at = e.end;
        return GE_OK;
    }
    return rc == GE_EOF ? GE_NOTFOUND : rc;
}

static int catch_up(DocSrv *s, int c, const DocMsg *m)
{
    const int words = s->d->type->co->words != NULL;
    DocOps ops;
    Older old;
    const Past *p;
    u32 r;
    int rc = GE_OK, look;

    memset(&old, 0, sizeof old);
    old.rev = m->rev + 1;
    if (m->rev <= s->rev && m->most != 0 && s->rev - m->rev > m->most) {
        answer(s, c, DOC_M_STALE, s->rev, 0, 0);
        return GE_OK;
    }
    if (m->rev <= s->rev && s->rev - m->rev > s->npast)
        rc = older(s, &old);
    if (m->rev > s->rev || rc == GE_NOTFOUND) {
        answer(s, c, DOC_M_STALE, s->rev, 0, GE_NOTFOUND);
        return GE_OK;
    }
    for (r = m->rev + 1; rc == GE_OK && r <= s->rev; r++) {
        memset(&ops, 0, sizeof ops);
        p = &old.p;
        if (s->rev - r < s->npast) {
            p = past_of(s, r);
            rc = past_ops(s, r, &ops);
        } else {
            /* The first was read above. */
            rc = old.rev > r ? GE_OK : older(s, &old);
            if (rc == GE_OK)
                rc = from_journal(s, p, &ops);
        }
        look = words && rc == GE_OK ? look_at(s, &ops) : 0;
        if (look < 0)
            rc = look;
        else if (look & DOC_LOOK_WORDS)
            rc = names_out(s, &ops, &s->names);
        if (rc == GE_OK)
            rc = send_rev(s, c, r, p, &ops, &s->names);
        clear(&s->names);
        doc_ops_free(&ops);
    }
    if (rc == GE_OK)
        answer(s, c, DOC_M_JOINED, s->rev, s->client[c].seq, 0);
    return rc;
}

int doc_srv_lost(const DocSrv *s)
{
    return s->d->read_only;
}

int doc_srv_msg(DocSrv *s, int c, const DocMsg *m)
{
    if (c < 0 || c >= DOC_SRV_CLIENTS || !s->client[c].known)
        return GE_RANGE;
    if (doc_srv_lost(s))
        return GE_NOMEM;
    if (m->kind == DOC_M_OP)
        return batch(s, c, m);
    if (m->kind == DOC_M_CATCHUP)
        return catch_up(s, c, m);
    return GE_OK;
}

static void tell_sum(DocSrv *s, u32 sum)
{
    DocMsg m;
    int i;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_CHECK;
    m.rev = s->rev;
    m.sum = sum;
    m.who = "";
    for (i = 0; i < DOC_SRV_CLIENTS; i++)
        if (s->client[i].here)
            s->host->send(s->ctx, i, &m);
}

void doc_srv_check(DocSrv *s)
{
    tell_sum(s, s->d->type->checksum(s->d->model));
}

int doc_srv_check_some(DocSrv *s)
{
    const DocType *type = s->d->type;
    int rc;

    if (type->co->sum_some == NULL) {
        doc_srv_check(s);
        return GE_OK;
    }
    if (s->sum_at == 0 || s->sum_rev != s->rev)
        s->sum_at = s->sum = 0;
    s->sum_rev = s->rev;
    rc = type->co->sum_some(s->d->model, &s->sum_at, &s->sum, SUM_STEP);
    if (rc == GE_BUSY)
        return rc;
    s->sum_at = 0;
    tell_sum(s, s->sum);
    return GE_OK;
}

/* ================= what was before ================= */

/* Revision s->rev + 1, which begins at off, was batch seq of client c. */
static int was_taken(DocSrv *s, u32 off, u32 c, u32 seq)
{
    Past *p = past_of(s, s->rev + 1);
    Client *k;

    if (c >= DOC_SRV_CLIENTS)
        return GE_FORMAT;
    memset(p, 0, sizeof *p);
    p->off = off;
    p->seq = seq;
    p->from = (i16)c;
    s->rev++;
    if (s->npast < DOC_SRV_BACK)
        s->npast++;
    k = &s->client[c];
    if (k->known && s->rev > k->since) {
        k->seq = seq;
        k->rev = s->rev;
    }
    return GE_OK;
}

/* Reads the batches from off on, where revision rev begins. */
static int read_past(DocSrv *s, u32 rev, u32 off)
{
    JrReader jr;
    JrEntry e;
    Said a;
    u32 half = 0;               /* where one begins that has not ended yet */
    u16 n = 0;
    int back = 0, rc = read_from(s->d, &jr, off);

    if (rc == GE_OK)
        rc = next_said(&jr, &e, &a);
    /* The place itself: the numbering or a batch begins here, or what comes after it. */
    while (rc == GE_OK && a.what == 0 && e.kind != JR_OP)
        rc = next_said(&jr, &e, &a);
    s->rev = s->base = rev;
    s->base_off = off;
    s->begun = rc == GE_EOF || a.what == JRS_CLEAN || a.v[0] == rev + 1;
    if (rc == GE_OK && (a.n != 1 || (a.what != JRS_REV && a.what != JRS_CLEAN) ||
                        (a.v[0] != rev && !(s->begun && a.what == JRS_REV))))
        rc = GE_FORMAT;
    /* Nothing came after it: then the file has all there is. */
    if (rc == GE_EOF)
        return s->d->ops_since == 0 ? GE_OK : GE_FORMAT;
    if (rc != GE_OK)
        return rc;
    if (!s->begun)
        s->rev--;
    if (a.what == JRS_REV)
        half = e.off;
    while (rc == GE_OK && (rc = next_said(&jr, &e, &a)) == GE_OK) {
        if ((++n & 15) == 0 && doc_say(DOC_P_REPLAY, e.off - off, s->d->j.size - off))
            return GE_CANCEL;
        if (e.kind == JR_OP && half == 0)
            rc = GE_FORMAT;             /* who has made this? */
        if (e.kind != JR_SERVER)
            continue;
        rc = GE_FORMAT;
        if (a.what == JRS_REV && half == 0 && a.v[0] == s->rev + 1) {
            half = e.off;
            rc = GE_OK;
        } else if (a.what == JRS_BATCH && half != 0 && !back && a.n == 3 &&
                   a.v[2] == s->rev + 1) {
            rc = was_taken(s, half, a.v[0], a.v[1]);
            half = 0;
        } else if (a.what == JRS_BACK && half != 0 && a.v[0] == s->rev) {
            back = 1;
            rc = GE_OK;
        } else if (a.what == JRS_CLEAN && a.v[0] == s->rev &&
                   (half == 0 || back)) {
            half = 0;
            back = 0;
            rc = GE_OK;
        }
    }
    return rc == GE_EOF && half == 0 ? GE_OK : rc == GE_EOF ? GE_FORMAT : rc;
}

int doc_srv_resume(DocSrv **out, Doc *d, const DocSrvHost *host, void *ctx,
                   u32 from_rev, u32 from_off, const DocSrvSlot *slot, int nslots)
{
    DocSrv *s;
    Client *k;
    int i, rc = can_serve(d);

    *out = NULL;
    if (rc == GE_OK && d->later)
        rc = GE_FORMAT;                 /* there is no journal */
    if (rc != GE_OK)
        return rc;
    s = srv_make(d, host, ctx);
    if (s == NULL)
        return GE_NOMEM;
    for (i = 0; i < nslots && i < DOC_SRV_CLIENTS; i++) {
        if (slot[i].name == NULL)
            continue;
        k = &s->client[i];
        (void)gus_strlcpy(k->name, slot[i].name, sizeof k->name);
        k->known = 1;
        k->seq = slot[i].seq;
        k->rev = slot[i].rev;
        k->since = slot[i].since;
        s->top = (i16)(i + 1);
    }
    rc = read_past(s, from_rev, from_off);
    if (rc == GE_OK)
        rc = jr_share(&d->j);           /* it is: for Journal.shared */
    if (rc != GE_OK) {
        srv_free(s);
        return rc;
    }
    srv_begin(s);
    *out = s;
    return GE_OK;
}
