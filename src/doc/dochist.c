/* dochist.c -- versions of a document, read back from its journal, and the
 * journal kept within its limit. Format: docs/formats/gj.md.
 *
 * A version is a POINT entry, or a SNAPSHOT that says that the file was
 * written then. Undoing the operations between one and the state of the file
 * on disk gives the document as it was then; a save point later than the file
 * is reached by applying them. */
#include "doc_int.h"
#include "doclink.h"
#include "guscore.h"
#include <string.h>

#define REC_MIN 32          /* versions the list has room for at first */
#define REC_MAX 1600        /* and at most */
#define AUTHORS 32
#define WORDS 128           /* names an epoch may define, see collect() */
#define RING_MAX 8000       /* offsets kept while going back */
#define RING_MIN 64
#define IS_WORD 0x80000000UL
#define HOLD_MAX 400        /* a longer operation takes in no other: each
                             * join copies all */

typedef struct HistRec {
    u32 end;                /* offset after the SNAPSHOT */
    u32 rev, time;
    u32 label;              /* offset of the NAME entry, 0: none */
    u16 ops, author;
} HistRec;

struct DocHist {
    Doc *d;
    Journal j;              /* the document's, or the file opened for this;
                             * only f and size count */
    u8 own;                 /* f is ours to close */
    u8 damaged;
    JrState file[2];        /* the last two states of a file described, the
                             * last first: a crash may have kept the file
                             * from becoming that */
    u32 start;              /* offset behind the last damage */
    u16 n, cap;
    HistRec *rec;           /* oldest first */
    char *author[AUTHORS];
};

/* ---- the list ---- */

void doc_hist_close(DocHist *h)
{
    Doc *d;
    int i;

    if (h == NULL)
        return;
    for (d = doc_list; d != NULL; d = d->next)
        if (d == h->d && d->lists > 0)
            d->lists--;
    for (i = 0; i < AUTHORS; i++)
        mem_pfree(h->author[i]);
    if (h->own)
        jr_close(&h->j);
    mem_pfree(h->rec);
    mem_pfree(h);
}

/* Takes a name of an AUTHOR or WORD entry apart: number and text. */
static int get_name(const JrEntry *e, u32 *i, char *buf, u16 size)
{
    const u8 *p = e->data, *end = p + e->n;
    u32 len;
    int k = gus_vget(p, end, i);

    p += k;
    if (k == 0 || (k = gus_vget(p, end, &len)) == 0 ||
        len != (u32)(end - p - k) || len >= size)
        return GE_FORMAT;
    memcpy(buf, p + k, (u16)len);
    buf[len] = '\0';
    return GE_OK;
}

static int note_author(DocHist *h, const JrEntry *e)
{
    char name[32];
    u32 i;

    if (get_name(e, &i, name, sizeof name) != GE_OK || i >= AUTHORS)
        return GE_OK;               /* he is shown as unknown */
    mem_pfree(h->author[i]);
    h->author[i] = (char *)mem_palloc((u16)(strlen(name) + 1));
    if (h->author[i] == NULL)
        return GE_NOMEM;
    strcpy(h->author[i], name);
    return GE_OK;
}

/* A free record at the end. The oldest go if there are too many. */
static HistRec *new_rec(DocHist *h)
{
    HistRec *r;
    u16 cap;

    if (h->n == h->cap) {
        cap = (u16)(h->cap ? h->cap * 2 : REC_MIN);
        r = cap <= REC_MAX ? (HistRec *)mem_palloc((u16)(cap * sizeof *r))
                           : NULL;
        if (r != NULL) {
            if (h->n)
                memcpy(r, h->rec, (u16)(h->n * sizeof *r));
            mem_pfree(h->rec);
            h->rec = r;
            h->cap = cap;
        } else if (h->n == 0) {
            return NULL;
        } else {
            h->n = (u16)(h->n / 2);
            memmove(h->rec, h->rec + (h->cap - h->n),
                    (u16)(h->n * sizeof *r));
        }
    }
    return &h->rec[h->n++];
}

/* Adds the version a SNAPSHOT or POINT makes. One without operations since the one
 * before is the same, but may bring a comment. */
static int add_version(DocHist *h, const JrEntry *e, u32 ops, u32 label)
{
    HistRec *r = h->n ? &h->rec[h->n - 1] : NULL;

    if (r != NULL && ops == 0 && (label == 0 || r->label == 0)) {
        r->end = e->end;
        if (label == 0)
            return GE_OK;
    } else {
        r = new_rec(h);
        if (r == NULL)
            return GE_NOMEM;
        r->ops = (u16)GUS_MIN(ops, 0xFFFFUL);
    }
    r->end = e->end;
    r->rev = e->rev;
    r->time = e->time;
    r->label = label;
    r->author = (u16)GUS_MIN(e->author, 0xFFFFUL);
    return GE_OK;
}

/* Reads the entries [off, end). Going on after a damaged place, the versions
 * before it are out of reach. */
static int read_list(DocHist *h, u32 off, u32 end)
{
    u32 ops = 0, label = 0;
    JrReader jr;
    JrEntry e;
    JrState st;
    int rc = jr_rd_open(&jr, h->j.f, off, end);

    h->start = off;
    jr.r.cap = sizeof doc_iobuf;
    while (rc == GE_OK) {
        rc = jr_skim(&jr, &e);
        if (rc == GE_FORMAT) {
            off = e.off + 1;
            rc = jr_resync(h->j.f, &off, end);
            if (rc != GE_OK)
                break;              /* a torn end is no damage */
            h->damaged = 1;
            h->n = 0;
            h->start = off;
            label = 0;
            rc = jr_rd_open(&jr, h->j.f, off, end);
            jr.r.cap = sizeof doc_iobuf;
        } else if (rc != GE_OK) {
            break;
        } else if (e.kind == JR_OP) {
            ops++;
            label = 0;
        } else if (e.kind == JR_NAME) {
            label = e.off;
        } else if (e.kind == JR_AUTHOR) {
            rc = note_author(h, &e);
        } else if (e.kind == JR_SNAPSHOT) {
            /* That of version 1 cannot be compared with the file, but only
             * the last one has to be. One of no file is the empty start of
             * a new document. One for an earlier state is no version: the
             * POINT there is. */
            if (!jr_get_state(&e, &st)) {
                memset(&st, 0, sizeof st);
                st.at = e.end;
            }
            h->file[1] = h->file[0];
            h->file[0] = st;
            if (st.at == e.end) {
                if (st.id.size != 0 || st.id.a != 0 || e.n != JR_ID)
                    rc = add_version(h, &e, ops, label);
                ops = 0;
            }
            label = 0;
        } else if (e.kind == JR_POINT) {
            rc = add_version(h, &e, ops, label);
            ops = 0;
            label = 0;
        }
    }
    return rc == GE_EOF || rc == GE_NOTFOUND ? GE_OK : rc;
}

/* Finds the journal: the document's own, or for one that is read-only the
 * file beside it. */
static int find_journal(DocHist *h)
{
    Doc *d = h->d;
    i32 end;
    int rc;

    if (*doc_path(d) == '\0' || d->later)
        return GE_NOTFOUND;
    if (d->j.f >= 0) {
        rc = jr_write(&d->j);
        h->j.f = d->j.f;
        h->j.size = d->j.size;
        return rc;
    }
    h->j.f = os_open(d->jpath, OS_RD);
    if (h->j.f < 0)
        return h->j.f;
    h->own = 1;
    end = os_seek(h->j.f, 0, OS_SEEK_END);
    h->j.size = end < 0 ? 0 : (u32)end;
    return end < 0 ? (int)end : GE_OK;
}

int doc_hist_open(DocHist **out, Doc *d)
{
    DocHist *h = (DocHist *)mem_pcalloc(sizeof *h);
    JrReader jr;
    JrHead head;
    int rc;

    *out = NULL;
    if (h == NULL)
        return GE_NOMEM;
    if (doc_busy) {
        mem_pfree(h);
        return GE_BUSY;
    }
    doc_shrink_drop(d);         /* the list has offsets in the journal */
    h->d = d;
    h->j.f = -1;
    rc = find_journal(h);
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, h->j.f, 0, h->j.size);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &head);
    if (rc == GE_OK && strncmp(head.type, d->type->name,
                               JR_NAME_MAX - 1) != 0)
        rc = GE_NOTFOUND;
    if (rc == GE_OK)
        rc = read_list(h, head.len, h->j.size);
    if (rc == GE_FORMAT || rc == GE_VERSION)
        h->damaged = 1;
    if (rc == GE_NOMEM || rc == GE_IO) {
        doc_hist_close(h);
        return rc;
    }
    if (rc != GE_OK)
        h->n = 0;
    d->lists++;
    *out = h;
    return GE_OK;
}

u16 doc_hist_count(const DocHist *h)
{
    return h->n;
}

int doc_hist_damaged(const DocHist *h)
{
    return h->damaged;
}

int doc_hist_get(DocHist *h, u16 i, DocVersion *v)
{
    const HistRec *r;
    const char *name = NULL;
    JrReader jr;
    JrEntry e;
    u32 n;
    int k;

    if (i >= h->n)
        return GE_RANGE;
    r = &h->rec[h->n - 1 - i];
    v->rev = r->rev;
    v->time = r->time;
    v->ops = r->ops;
    v->label[0] = '\0';
    if (r->author < AUTHORS)
        name = h->author[r->author];
    gus_strlcpy(v->author, name != NULL ? name : "?", sizeof v->author);
    if (r->label != 0 &&
        jr_rd_near(&jr, &h->j, r->label, GUS_MIN(r->label + 200,
                                                 r->end)) == GE_OK &&
        jr_next(&jr, &e) == GE_OK && e.kind == JR_NAME) {
        k = gus_vget(e.data, e.data + e.n, &n);
        n = GUS_MIN(n, (u32)e.n - (u32)k);
        n = GUS_MIN(n, DOC_LABEL_MAX - 1);
        memcpy(v->label, e.data + k, (u16)n);
        v->label[n] = '\0';
    }
    return GE_OK;
}

/* ---- going back ---- */

typedef struct Back {
    u32 *ring;              /* offsets, the last cap of those wanted */
    u16 cap, next;          /* next: where another would go */
    u32 count;              /* entries met */
    u32 want;               /* only the first so many are wanted */
    u32 word[WORDS];        /* WORD entries of this epoch */
    u16 nwords;
    DocJoin join;
    u8 *held, *spare;       /* an operation still to be undone, and room */
    u16 n;                  /* bytes in held */
} Back;

static void push(Back *b, u32 off)
{
    if (b->count++ >= b->want)
        return;
    b->ring[b->next] = off;
    if (++b->next == b->cap)
        b->next = 0;
}

/* The end of an epoch: its names, in an order that going back reads as 0, 1
 * and so on. */
static void push_words(Back *b)
{
    while (b->nwords > 0)
        push(b, b->word[--b->nwords] | IS_WORD);
}

/* Lists what has to be read, in the order opposite to that of reading, to
 * undo the operations of [from, to). The numbers of names hold for an epoch,
 * which begins at a WORD for number 0: before the operations of an epoch are
 * undone all its names must have their numbers. */
static int collect(Back *b, OsFile f, u32 from, u32 to)
{
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_open(&jr, f, from, to);

    jr.r.cap = sizeof doc_iobuf;
    b->count = 0;
    b->next = b->nwords = 0;
    while (rc == GE_OK && (rc = jr_skim(&jr, &e)) == GE_OK) {
        if (e.kind == JR_OP) {
            push(b, e.off);
        } else if (e.kind == JR_WORD) {
            if (e.n > 0 && e.data[0] == 0)
                push_words(b);
            if (b->nwords == WORDS)
                return GE_TOOBIG;
            b->word[b->nwords++] = e.off;
        }
    }
    push_words(b);
    return rc == GE_EOF ? GE_OK : rc;
}

/* Undoes the operations held back. */
static int back_held(Doc *v, Back *b)
{
    u16 len = 0;
    int rc = GE_OK;

    if (b->n > 0)
        rc = v->type->invert(b->held, b->n, doc_opfull, DOC_OP_MAX, &len);
    if (rc == GE_OK && b->n > 0)
        rc = v->type->apply(v->model, doc_opfull, len);
    b->n = 0;
    return rc;
}

/* Undoes the entry at off, which ends before limit, in the model of v; or
 * holds it back, to do it with those before it. */
static int back_one(Doc *v, Back *b, const Journal *j, u32 off, u32 limit)
{
    JrReader jr;
    JrEntry e;
    u8 *other;
    u16 n;
    int rc = jr_rd_near(&jr, j, off & ~IS_WORD, limit);

    if (rc == GE_OK)
        rc = jr_next(&jr, &e);
    if (rc == GE_OK && (off & IS_WORD)) {
        rc = back_held(v, b);
        return rc == GE_OK ? doc_set_word(v, &e) : rc;
    }
    if (rc != GE_OK)
        return rc == GE_EOF ? GE_FORMAT : rc;
    if (b->n > 0 && b->n <= HOLD_MAX && e.n <= HOLD_MAX && b->join != NULL) {
        n = e.n;
        memcpy(b->spare, e.data, n);
        if (b->join(b->spare, &n, DOC_OP_MAX, b->held, b->n)) {
            other = b->held;
            b->held = b->spare;
            b->spare = other;
            b->n = n;
            return GE_OK;
        }
    }
    rc = back_held(v, b);
    memcpy(b->held, e.data, e.n);
    b->n = e.n;
    return rc;
}

int doc_go_back(Doc *v, const Journal *j, u32 from, u32 to, int what)
{
    Back *b = (Back *)mem_pcalloc(sizeof *b);
    u32 off, limit = to, all;
    u16 k = 0;
    int rc;

    if (b == NULL)
        return GE_NOMEM;
    for (b->cap = RING_MAX; b->cap >= RING_MIN && b->ring == NULL;
         b->cap = (u16)(b->cap / 2))
        /* Not all that is there: the model may grow. */
        if (mem_avail() / 4 > b->cap * 4UL)
            b->ring = (u32 *)mem_palloc((u16)(b->cap * 4));
    b->cap = (u16)(b->cap * 2);
    b->want = 0xFFFFFFFFUL;
    b->join = v->type->join;
    b->held = (u8 *)mem_palloc(DOC_OP_MAX);
    b->spare = (u8 *)mem_palloc(DOC_OP_MAX);
    if (b->spare == NULL)
        b->join = NULL;         /* then one by one, which takes longer */
    rc = b->ring != NULL && b->held != NULL
             ? collect(b, j->f, from, to) : GE_NOMEM;
    all = b->count;
    if (rc == GE_OK)
        b->want = b->count;
    while (rc == GE_OK && b->want > 0) {
        if (k == b->cap) {
            k = 0;
            rc = collect(b, j->f, from, to);
            if (rc != GE_OK)
                break;
        }
        b->next = (u16)((b->next == 0 ? b->cap : b->next) - 1);
        off = b->ring[b->next];
        /* A WORD may lie before operations still to be undone. */
        rc = back_one(v, b, j, off, off & IS_WORD ?
                         GUS_MIN((off & ~IS_WORD) + 64, to) : limit);
        if (!(off & IS_WORD))
            limit = off;
        b->want--;
        k++;
        if (rc == GE_OK && what != 0 && (b->want & 31) == 0 &&
            all > SAY_OPS && doc_say(what, all - b->want, all))
            rc = GE_CANCEL;
    }
    if (rc == GE_OK)
        rc = back_held(v, b);
    mem_pfree(b->held);
    mem_pfree(b->spare);
    mem_pfree(b->ring);
    mem_pfree(b);
    return rc;
}

/* Finds the state in the journal that the file has. */
static int file_state(const DocHist *h, const FileId *id, u32 *at)
{
    const JrState *s = h->file;
    int i;

    if (h->d->j.f >= 0) {
        *at = h->d->snap_end;
        return doc_same_file(id, &h->d->file) ? GE_OK : GE_BUSY;
    }
    for (i = 0; i < 2; i++, s++) {
        /* A SNAPSHOT of version 1 has another checksum: the size has to
         * do. */
        if (s->at != 0 && (doc_same_file(id, &s->id) ||
                           (s->id.size == 0 && s->id.a == 0 && i == 0))) {
            *at = s->at;
            return GE_OK;
        }
    }
    return GE_BUSY;
}

/* Makes of the file's state in the model of v that of the version r. */
static int go_to(DocHist *h, Doc *v, const HistRec *r, u32 at)
{
    u32 done = 0, stop;

    if (at < h->start)
        return GE_FORMAT;
    if (r->end <= at)
        return doc_go_back(v, &h->j, r->end, at, DOC_P_VERSION);
    return doc_replay(v, h->j.f, at, r->end, h->j.size / 14, DOC_P_VERSION,
                      &done, &stop);
}

int doc_hist_load(DocHist *h, u16 i, Doc **out)
{
    Doc *v;
    FileId id;
    u32 at;
    int rc;

    *out = NULL;
    if (i >= h->n)
        return GE_RANGE;
    v = doc_alloc(h->d->type);
    if (v == NULL)
        return GE_NOMEM;
    v->read_only = 1;
    rc = doc_load_model(v, h->d->path, &id);
    if (rc == GE_OK)
        rc = file_state(h, &id, &at);
    if (rc == GE_OK)
        rc = go_to(h, v, &h->rec[h->n - 1 - i], at);
    doc_say_end();
    doc_op_shrink();
    if (rc != GE_OK) {
        doc_abandon(v);
        return rc;
    }
    v->rev = h->rec[h->n - 1 - i].rev;
    v->next = doc_list;
    doc_list = v;
    *out = v;
    return GE_OK;
}

int doc_hist_ops(DocHist *h, u16 i, DocHistFn fn, void *ctx)
{
    const char *who;
    JrReader jr;
    JrEntry e;
    u32 end = h->d->j.f >= 0 ? h->j.size : h->file[0].at;
    int rc;

    if (doc_busy)
        return GE_BUSY;
    if (i >= h->n)
        return GE_RANGE;
    if (end < h->rec[h->n - 1 - i].end)
        return GE_BUSY;
    rc = jr_rd_open(&jr, h->j.f, h->rec[h->n - 1 - i].end, end);
    jr.r.cap = sizeof doc_iobuf;
    while (rc == GE_OK && (rc = jr_next(&jr, &e)) == GE_OK) {
        who = e.author < AUTHORS ? h->author[e.author] : NULL;
        if (e.kind == JR_OP)
            rc = fn(ctx, e.data, e.n, who != NULL ? who : "?", e.time);
        else if (e.kind == JR_POINT || e.kind == JR_SNAPSHOT)
            rc = fn(ctx, NULL, 0, "", e.time);
    }
    doc_op_shrink();
    return rc == GE_EOF ? GE_OK : rc;
}

int doc_restore(Doc *d, Doc *version, DocMorph morph)
{
    u32 rev = d->rev;
    int rc;

    if (d->read_only)
        return GE_PERM;
    doc_undo_break(d);
    rc = morph(d, version);
    if (rc != GE_OK && d->rev != rev)
        (void)doc_undo(d);
    doc_undo_break(d);
    return rc;
}

/* ---- the limit ---- */

void doc_history_limit(Doc *d, u32 bytes)
{
    d->hist_max = bytes;
}

u32 doc_hist_bytes = HIST_MAX;
static DocKeep keep_fn;

void doc_history_policy(u32 bytes, DocKeep keep)
{
    doc_hist_bytes = bytes;
    keep_fn = keep;
}

/* Moves the bytes [from, end) of a file down to offset `to`, which becomes
 * the offset behind them. */
static int move_down(OsFile f, u32 *to, u32 from, u32 end)
{
    i16 n;

    for (; from < end; from += (u32)n, *to += (u32)n) {
        if (os_seek(f, (i32)from, OS_SEEK_SET) < 0)
            return GE_IO;
        n = os_read(f, doc_iobuf, (u16)GUS_MIN(end - from,
                                               sizeof doc_iobuf));
        if (n <= 0)
            return GE_IO;
        if (os_seek(f, (i32)*to, OS_SEEK_SET) < 0 ||
            os_write(f, doc_iobuf, (u16)n) != n)
            return GE_IO;
    }
    return GE_OK;
}

#define SQ_BYTES 100U       /* of the old journal read in a slice, */
#define SQ_FAST 1024U       /* and in the foreground */
#define SQ_CUTS 64          /* places where the smaller journal may begin */

/* How far it is. */
#define SQ_JOIN 0           /* entries are copied, operations joined */
#define SQ_MOVE 1           /* the oldest versions are taken out */
#define SQ_COPY 2           /* the entries of this session are copied */

/* A smaller journal being written to the temporary file. Until that has the
 * journal's name, the old one is used and written. */
typedef struct DocShrink {
    Journal out;            /* first, for its buffer's address */
    u8 step;
    u16 head;               /* length of the header */
    u32 pos;                /* the old journal is read to here */
    u32 to;                 /* and joined to here */
    u32 new_to;             /* where that is in the new one */
    u32 from;               /* SQ_MOVE: what stays from here on goes */
    u32 put;                /* to this place */
    JrEntry h;              /* the operation in held: n bytes, 0 for none */
    u16 n;
    u8 *held;
    u32 name;               /* offset of the NAME just written, or 0 */
    u32 cut[SQ_CUTS];       /* where versions begin, some of them if there */
    u16 cuts;               /* are many; the last always */
    u8 ops;                 /* there are operations after it */
    u32 who[AUTHORS][2];    /* the AUTHOR entries */
    u16 whos;
    u32 kept;               /* time of the last version that stays */
    JrEntry v;              /* a version that goes if an operation follows, */
    u8 vdata[JR_ID];        /* or else is still the newest */
    u8 wait;                /* there is one */
    u8 ends;                /* the journal is not used any more: after Save As the
                             * index for undo is that of another one */
} DocShrink;

void doc_shrink_free(Doc *d)
{
    DocShrink *q = d->shrink;

    if (q == NULL)
        return;
    if (q->out.f >= 0)
        os_close(q->out.f);
    mem_pfree(q->held);
    mem_pfree(q);
    d->shrink = NULL;
}

void doc_shrink_drop(Doc *d)
{
    char path[GUS_PATH_MAX];

    if (d->shrink == NULL)
        return;
    doc_shrink_free(d);
    if (doc_temp_path(d, path, sizeof path) == GE_OK)
        os_remove(path);
    d->temp = d->back = 0;
}

/* Begins a new journal with the header of the old one. to: see
 * doc_shrink_slice. */
static int shrink_start(Doc *d, u32 to)
{
    char path[GUS_PATH_MAX];
    DocShrink *q;
    JrHead h;
    i16 n;
    int rc = doc_temp_path(d, path, sizeof path);

    if (rc != GE_OK)
        return rc;
    q = d->shrink = (DocShrink *)mem_pcalloc(sizeof *q);
    if (q == NULL)
        return GE_NOMEM;
    q->out.f = -1;
    q->held = d->type->join != NULL ? (u8 *)mem_palloc(DOC_OP_MAX) : NULL;
    if (os_seek(d->j.f, 0, OS_SEEK_SET) < 0)
        return GE_IO;
    n = os_read(d->j.f, doc_iobuf, JR_HEAD_MAX);
    rc = n < 0 ? n : jr_head_get(doc_iobuf, (u16)n, &h);
    if (rc != GE_OK)
        return rc;
    q->out.f = os_open(path, OS_RDWR | OS_CREATE | OS_TRUNC);
    if (q->out.f < 0)
        return q->out.f;
    (void)os_copy_mode(d->jpath, path);
    memcpy(q->out.buf, doc_iobuf, h.len);
    q->out.len = h.len;
    q->pos = q->head = h.len;
    q->to = to;
    q->ops = 1;
    return jr_write(&q->out);
}

/* Writes the operation in held. */
static int put_held(DocShrink *q)
{
    const JrEntry *h = &q->h;
    u16 n = q->n;

    q->n = 0;
    q->name = 0;
    return n == 0 ? GE_OK : jr_append(&q->out, JR_OP, h->flags, h->rev,
                                      h->time, h->author, q->held, n);
}

/* Notes where a version begins; of too many every other one. */
static void note_cut(DocShrink *q, u32 at)
{
    u16 i;

    if (q->cuts == SQ_CUTS) {
        for (i = 0; i < SQ_CUTS / 2; i++)
            q->cut[i] = q->cut[2 * i + 1];
        q->cuts = SQ_CUTS / 2;
    }
    q->cut[q->cuts++] = at;
}

/* Copies an entry other than an operation, unless it is of no use later. */
static int put_other(DocShrink *q, const JrEntry *e)
{
    u32 at = q->out.size + q->out.len, name = q->name;
    int rc;

    if (e->kind == JR_RECOVER || (e->kind == JR_SNAPSHOT && e->n > JR_ID))
        return GE_OK;
    rc = jr_append(&q->out, e->kind, e->flags, e->rev, e->time, e->author,
                   e->data, e->n);
    q->name = e->kind == JR_NAME ? at : 0;
    if (e->kind == JR_AUTHOR && q->whos < AUTHORS) {
        q->who[q->whos][0] = at;
        q->who[q->whos++][1] = q->out.size + q->out.len;
    } else if ((e->kind == JR_SNAPSHOT || e->kind == JR_POINT) &&
               (q->ops || name != 0)) {
        /* Without operations it is the version before. */
        note_cut(q, name != 0 ? name : at);
        q->ops = 0;
    }
    if (e->kind == JR_SNAPSHOT || e->kind == JR_POINT)
        q->kept = e->time;
    return rc;
}

/* Whether a version may go for its age. */
static int too_many(const DocShrink *q, const JrEntry *e)
{
    return keep_fn != NULL && (e->kind == JR_POINT || e->kind == JR_SNAPSHOT)
           && e->n <= JR_ID && q->name == 0 && q->ops &&
           !keep_fn(os_time(), q->kept, e->time);
}

/* Writes the version that waits: nothing was changed after it. */
static int put_waiting(DocShrink *q)
{
    int rc;

    if (!q->wait)
        return GE_OK;
    q->wait = 0;
    rc = put_held(q);
    q->v.data = q->vdata;
    return rc == GE_OK ? put_other(q, &q->v) : rc;
}

/* What lies before damage is of no use: starts again behind it. */
static int skip_damage(Doc *d, DocShrink *q, u32 off)
{
    q->pos = off + 1;
    q->out.size = q->head;
    q->out.len = 0;
    q->n = 0;
    q->name = 0;
    q->cuts = q->whos = 0;
    q->wait = 0;
    q->kept = 0;
    q->ops = 1;
    return jr_resync(d->j.f, &q->pos, q->to);
}

/* Decides what goes, once all is joined, and moves the AUTHOR entries. */
static int choose_cut(Doc *d, DocShrink *q)
{
    const u32 most = d->hist_max / 4 * 3;
    u32 rest = q->head;
    u16 i, w = 0;
    int rc = put_waiting(q);

    if (rc == GE_OK)
        rc = put_held(q);
    if (rc == GE_OK)
        rc = jr_write(&q->out);
    q->step = SQ_COPY;
    q->new_to = q->out.size;
    if (rc != GE_OK || q->out.size <= most || q->cuts == 0)
        return rc;
    for (i = 0; i < q->cuts; i++) {
        for (; w < q->whos && q->who[w][0] < q->cut[i]; w++)
            rest += q->who[w][1] - q->who[w][0];
        if (q->out.size - q->cut[i] + rest <= most)
            break;
    }
    q->from = q->cut[GUS_MIN(i, q->cuts - 1)];
    q->put = q->head;
    for (i = 0; i < w && rc == GE_OK; i++)
        rc = move_down(q->out.f, &q->put, q->who[i][0], q->who[i][1]);
    if (q->put < q->from)
        q->step = SQ_MOVE;
    return rc;
}

/* Copies entries while joining operations that go together, which saves nine
 * tenths of typed text. */
static int slice_join(Doc *d, DocShrink *q, u16 bytes)
{
    const u32 end = GUS_MIN(q->pos + bytes, q->to);
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_open(&jr, d->j.f, q->pos, q->to);

    jr.r.cap = (u16)(bytes + bytes / 2);
    while (rc == GE_OK && q->pos < end) {
        rc = jr_next(&jr, &e);
        if (rc == GE_FORMAT)
            return skip_damage(d, q, e.off);
        if (rc != GE_OK)
            return rc;
        q->pos = e.end;
        if (e.kind == JR_OP) {
            q->ops = 1;
            q->wait = 0;
        } else if (too_many(q, &e)) {
            q->v = e;               /* one that waits is the same version */
            memcpy(q->vdata, e.data, e.n);
            q->wait = 1;
            continue;
        } else if (e.kind == JR_SNAPSHOT && e.n > JR_ID) {
            continue;               /* of a file being written: of no use */
        } else {
            rc = put_waiting(q);
            if (rc != GE_OK)
                return rc;
        }
        if (q->n > 0 && e.kind == JR_OP && e.author == q->h.author &&
            ((e.flags ^ q->h.flags) & (JRF_REMOTE | JRF_DERIVED)) == 0 &&
            q->n <= HOLD_MAX && d->type->join(q->held, &q->n, DOC_OP_MAX,
                                              e.data, e.n)) {
            q->h.rev = e.rev;
            q->h.time = e.time;
            continue;
        }
        if (q->n > 0)
            rc = put_held(q);
        if (rc == GE_OK && e.kind == JR_OP && q->held != NULL) {
            memcpy(q->held, e.data, e.n);
            q->n = e.n;
            q->h = e;
        } else if (rc == GE_OK && e.kind == JR_OP) {
            q->name = 0;
            rc = jr_append(&q->out, JR_OP, e.flags, e.rev, e.time, e.author,
                           e.data, e.n);
        } else if (rc == GE_OK) {
            rc = put_other(q, &e);
        }
    }
    return rc == GE_OK && q->pos >= q->to ? choose_cut(d, q) : rc;
}

/* Moves the versions that stay to their place. */
static int slice_move(DocShrink *q)
{
    u32 end = GUS_MIN(q->from + sizeof doc_iobuf, q->out.size);
    int rc = move_down(q->out.f, &q->put, q->from, end);

    q->from = end;
    if (rc != GE_OK || end < q->out.size)
        return rc;
    q->out.size = q->new_to = q->put;
    q->step = SQ_COPY;
    return os_truncate(q->out.f, q->put);
}

/* Gives the new journal, which is complete and on the disk, the old one's
 * name. The lock goes on: the new file is locked before that. DOS has a lock
 * of its own, but cannot rename open files. */
static int take_over(Doc *d, DocShrink *q)
{
    char path[GUS_PATH_MAX];
    const int dos = os_names_83();
    u32 size = d->j.size;
    int rc = doc_temp_path(d, path, sizeof path);

    if (rc == GE_OK && !dos) {
        rc = os_lock_try(q->out.f, 1);
        if (rc == GE_UNSUPPORTED)
            rc = GE_OK;
    }
    if (rc == GE_OK && !lk_held(d, d->path, d->jpath))
        rc = GE_LOCKED;
    if (rc != GE_OK)
        return rc;
    if (dos) {
        rc = os_close(q->out.f);
        q->out.f = -1;
        jr_close(&d->j);
    }
    if (rc == GE_OK)
        rc = os_rename(path, d->jpath);
    if (rc == GE_OK && !dos) {
        jr_close(&d->j);
        d->j.f = q->out.f;
        q->out.f = -1;
    } else if (dos) {
        d->j.f = os_open(d->jpath, OS_RDWR);
        if (d->j.f < 0) {
            d->j.f = -1;            /* there is no undo any more */
            if (!q->ends)
                doc_undo_clear(d);
            return GE_IO;
        }
    }
    d->j.size = rc == GE_OK ? q->out.size : size;
    if (rc != GE_OK)
        return rc;
    d->temp = d->back = 0;
    if (!q->ends)
        doc_undo_shift(d, q->to, q->new_to);
    /* Between the SNAPSHOT of the file and the session's start there are no
     * operations. */
    d->snap_end = d->snap_end >= q->to ? d->snap_end - q->to + q->new_to
                                       : q->new_to;
    d->sess_start = q->new_to;
    return GE_OK;
}

/* Copies what this session has written, also since the last slice, and in the
 * end changes the files. Each piece goes to the disk by itself: all at once
 * would take too long. */
static int slice_copy(Doc *d, DocShrink *q)
{
    u32 end;
    int rc = jr_write(&d->j);

    end = GUS_MIN(q->pos + sizeof doc_iobuf, d->j.size);
    if (rc == GE_OK && os_seek(q->out.f, (i32)q->out.size, OS_SEEK_SET) < 0)
        rc = GE_IO;
    if (rc == GE_OK && q->pos < end)
        rc = jr_copy(d->j.f, q->pos, end, q->out.f);
    if (rc == GE_OK)
        rc = os_sync(q->out.f);
    if (rc != GE_OK)
        return rc;
    q->out.size += end - q->pos;
    q->pos = end;
    if (end < d->j.size)
        return GE_BUSY;
    rc = take_over(d, q);
    if (rc == GE_OK)
        doc_shrink_free(d);
    return rc;
}

int doc_shrink_due(Doc *d)
{
    if (!d->shrunk &&
        (d->served || d->hist_max == 0 || d->sess_start <= d->hist_max ||
         doc_unsettled(d)))
        d->shrunk = 1;
    return !d->shrunk;
}

int doc_shrink_slice(Doc *d, u32 to)
{
    DocShrink *q = d->shrink;
    int rc;

    if (q == NULL)
        rc = shrink_start(d, to != 0 ? to : d->sess_start);
    else if (q->step == SQ_JOIN)
        rc = slice_join(d, q, to != 0 ? SQ_FAST : SQ_BYTES);
    else if (q->step == SQ_MOVE)
        rc = slice_move(q);
    else
        rc = slice_copy(d, q);
    if (rc == GE_OK && d->shrink != NULL)
        return GE_BUSY;
    if (rc != GE_OK && rc != GE_BUSY)
        doc_shrink_drop(d);
    return rc;
}

void doc_prune(Doc *d)
{
    const u32 all = d->j.size;
    int rc;

    if (d->hist_max == 0) {
        jr_drop(&d->j, d->jpath);
        return;
    }
    do {
        rc = doc_shrink_slice(d, all);
        if (d->shrink != NULL)
            d->shrink->ends = 1;
        if (rc == GE_BUSY && d->shrink->step == SQ_JOIN &&
            doc_say(DOC_P_SHRINK, d->shrink->pos, all))
            rc = GE_CANCEL;
    } while (rc == GE_BUSY);
    doc_say_end();
    doc_shrink_drop(d);
}
