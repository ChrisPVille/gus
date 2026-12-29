/* dochist.c -- versions of a document, read back from its journal, and the
 * journal kept within its limit. Format: docs/formats/gj.md.
 *
 * A version is a SNAPSHOT entry. The document's file is what the last one
 * describes; undoing the operations between an earlier one and the last
 * gives the document as it was then. */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

#define REC_MIN 32          /* versions the list has room for at first */
#define REC_MAX 1600        /* and at most */
#define AUTHORS 32
#define WORDS 128           /* names an epoch may define, see collect() */
#define RING_MAX 8000       /* offsets kept while going back */
#define RING_MIN 64
#define IS_WORD 0x80000000UL
#define SNAP_MAX 33         /* bytes of a SNAPSHOT entry at most */
#define HOLD_MAX 400        /* going back: each join copies all */
#define JOIN_MAX 2048       /* a longer operation takes in no other */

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
    FileId id;              /* the file of the last SNAPSHOT */
    u16 n, cap;
    HistRec *rec;           /* oldest first */
    char *author[AUTHORS];
};

/* ---- the list ---- */

void doc_hist_close(DocHist *h)
{
    int i;

    if (h == NULL)
        return;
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

/* Adds the version a SNAPSHOT makes. One without operations since the one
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

/* Finds the next SNAPSHOT at or after offset off: where to go on behind
 * damage. GE_NOTFOUND. */
static int resync(OsFile f, u32 *off, u32 end)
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
            if (jr_next(&jr, doc_opbuf, &e) == GE_OK && e.n == JR_ID) {
                *off += i;
                return GE_OK;
            }
        }
        if (n <= SNAP_MAX)
            break;
    }
    return GE_NOTFOUND;
}

/* Reads the entries [off, end). Going on after a damaged place, the versions
 * before it are out of reach. */
static int read_list(DocHist *h, u32 off, u32 end)
{
    u32 ops = 0, label = 0;
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_open(&jr, h->j.f, off, end);

    jr.r.cap = sizeof doc_iobuf;
    while (rc == GE_OK) {
        rc = jr_skim(&jr, doc_opbuf, &e);
        if (rc == GE_FORMAT) {
            off = e.off + 1;
            rc = resync(h->j.f, &off, end);
            if (rc != GE_OK)
                break;              /* a torn end is no damage */
            h->damaged = 1;
            h->n = 0;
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
             * a new document. */
            memset(&h->id, 0, sizeof h->id);
            if (e.n == JR_ID)
                doc_get_id(&e, &h->id);
            if (h->id.size != 0 || h->id.a != 0 || e.n != JR_ID)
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

    if (d->path[0] == '\0' || d->later)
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
        jr_next(&jr, doc_opbuf, &e) == GE_OK && e.kind == JR_NAME) {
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
    while (rc == GE_OK && (rc = jr_skim(&jr, doc_opbuf, &e)) == GE_OK) {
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
        rc = jr_next(&jr, doc_opbuf, &e);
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

/* Undoes the operations of [from, to), last first. */
static int go_back(Doc *v, const Journal *j, u32 from, u32 to)
{
    Back *b = (Back *)mem_pcalloc(sizeof *b);
    u32 off, limit = to;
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
    b->join = doc_join_of(v->type);
    b->held = (u8 *)mem_palloc(DOC_OP_MAX);
    b->spare = (u8 *)mem_palloc(DOC_OP_MAX);
    if (b->spare == NULL)
        b->join = NULL;         /* then one by one, which takes longer */
    rc = b->ring != NULL && b->held != NULL
             ? collect(b, j->f, from, to) : GE_NOMEM;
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
    }
    if (rc == GE_OK)
        rc = back_held(v, b);
    mem_pfree(b->held);
    mem_pfree(b->spare);
    mem_pfree(b->ring);
    mem_pfree(b);
    return rc;
}

int doc_hist_load(DocHist *h, u16 i, Doc **out)
{
    Doc *v;
    FileId id;
    int rc;

    *out = NULL;
    if (i >= h->n)
        return GE_RANGE;
    v = doc_alloc(h->d->type);
    if (v == NULL)
        return GE_NOMEM;
    v->read_only = 1;
    rc = doc_load_model(v, h->d->path, &id);
    /* A SNAPSHOT of version 1 has another checksum: the size has to do. */
    if (rc == GE_OK && !doc_same_file(&id, &h->id) &&
        (h->id.size != 0 || h->id.a != 0))
        rc = GE_BUSY;
    if (rc == GE_OK)
        rc = go_back(v, &h->j, h->rec[h->n - 1 - i].end,
                     h->rec[h->n - 1].end);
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

/* Copies the entries of d's journal from offset off on to `out`, joining
 * operations that go together, which saves nine tenths of typed text. */
static int squeeze(Doc *d, u32 off, Journal *out)
{
    DocJoin join = doc_join_of(d->type);
    u8 *held = join != NULL ? (u8 *)mem_palloc(DOC_OP_MAX) : NULL;
    u16 n = 0;              /* bytes of the operation in held */
    JrEntry e, h;
    JrReader jr;
    u16 head = out->len;
    int rc = jr_rd_open(&jr, d->j.f, off, d->j.size);

    memset(&h, 0, sizeof h);
    jr.r.cap = sizeof doc_iobuf;
    if (rc == GE_OK)
        rc = jr_write(out);
    while (rc == GE_OK && (rc = jr_next(&jr, doc_opbuf, &e)) != GE_EOF) {
        if (rc == GE_FORMAT) {
            /* What lies before damage is of no use: start again behind it. */
            off = e.off + 1;
            rc = resync(d->j.f, &off, d->j.size);
            if (rc == GE_OK)
                rc = jr_rd_open(&jr, d->j.f, off, d->j.size);
            jr.r.cap = sizeof doc_iobuf;
            out->size = head;
            out->len = 0;
            n = 0;
            continue;
        }
        if (rc != GE_OK)
            break;
        if (n > 0 && e.kind == JR_OP && e.author == h.author &&
            n <= JOIN_MAX && join(held, &n, DOC_OP_MAX, e.data, e.n)) {
            h.rev = e.rev;
            h.time = e.time;
            continue;
        }
        if (n > 0)
            rc = jr_append(out, JR_OP, h.flags, h.rev, h.time, h.author,
                           held, n);
        n = 0;
        if (rc == GE_OK && held != NULL && e.kind == JR_OP) {
            memcpy(held, e.data, e.n);
            n = e.n;
            h = e;
        } else if (rc == GE_OK && e.kind != JR_RECOVER) {
            rc = jr_append(out, e.kind, e.flags, e.rev, e.time, e.author,
                           e.data, e.n);
        }
    }
    /* After the last SNAPSHOT there are no operations. */
    mem_pfree(held);
    if (rc == GE_EOF)
        rc = jr_write(out);
    return rc == GE_OK ? os_truncate(out->f, out->size) : rc;
}

/* Finds the oldest version from which on a journal has at most `most` bytes,
 * the last one if there is none:
 * the offset where its entries start, that of its NAME if it has one. The
 * AUTHOR entries before it are listed in at[], *n of them. */
static int find_cut(const Journal *j, u32 off, u32 most, u32 *cut,
                    u32 at[AUTHORS][2], u16 *n)
{
    u32 name = 0, rest = off;       /* what stays besides the versions */
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_open(&jr, j->f, off, j->size);

    jr.r.cap = sizeof doc_iobuf;
    *cut = 0;
    *n = 0;
    while (rc == GE_OK && (rc = jr_skim(&jr, doc_opbuf, &e)) == GE_OK) {
        if (e.kind == JR_AUTHOR && *n < AUTHORS) {
            at[*n][0] = e.off;
            at[(*n)++][1] = e.end;
            rest += e.end - e.off;
        } else if (e.kind == JR_SNAPSHOT) {
            *cut = name != 0 ? name : e.off;
            if (j->size - *cut + rest <= most)
                return GE_OK;
        }
        name = e.kind == JR_NAME ? e.off : 0;
    }
    return rc == GE_EOF ? GE_OK : rc;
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

/* Takes the oldest versions out of a journal that nobody uses yet. off: the
 * end of its header. */
static int drop_oldest(Journal *j, u32 off, u32 most)
{
    u32 at[AUTHORS][2], cut, to = off;
    u16 n, i;
    int rc = find_cut(j, off, most, &cut, at, &n);

    if (rc != GE_OK || cut <= off)
        return rc;
    for (i = 0; i < n && rc == GE_OK && at[i][0] < cut; i++)
        rc = move_down(j->f, &to, at[i][0], at[i][1]);
    if (rc == GE_OK)
        rc = move_down(j->f, &to, cut, j->size);
    if (rc == GE_OK)
        rc = os_truncate(j->f, to);
    j->size = to;
    return rc;
}

/* Fills the new journal `out`, whose file is open and empty. */
static int make_smaller(Doc *d, Journal *out)
{
    u8 head[JR_HEAD_MAX];
    JrHead h;
    i16 n;
    int rc;

    if (os_seek(d->j.f, 0, OS_SEEK_SET) < 0)
        return GE_IO;
    n = os_read(d->j.f, head, sizeof head);
    rc = n < 0 ? n : jr_head_get(head, (u16)n, &h);
    if (rc != GE_OK)
        return rc;
    memcpy(out->buf, head, h.len);
    out->len = h.len;
    rc = squeeze(d, h.len, out);
    if (rc == GE_OK && out->size > d->hist_max / 4 * 3)
        rc = drop_oldest(out, h.len, d->hist_max / 4 * 3);
    return rc == GE_OK ? os_sync(out->f) : rc;
}

void doc_prune(Doc *d)
{
    char tmp[GUS_PATH_MAX];
    Journal *out;
    int rc = jr_alt_path(tmp, sizeof tmp, d->jpath, 't');

    if (d->hist_max == 0) {
        jr_drop(&d->j, d->jpath);
        return;
    }
    if (rc != GE_OK ||
        (os_names_83() && gus_stricmp(tmp, d->path) == 0))
        return;
    out = (Journal *)mem_pcalloc(sizeof *out);
    if (out == NULL)
        return;
    out->f = os_open(tmp, OS_RDWR | OS_CREATE | OS_TRUNC);
    if (out->f >= 0) {
        (void)os_copy_mode(d->jpath, tmp);
        rc = make_smaller(d, out);
        if (os_close(out->f) != GE_OK && rc == GE_OK)
            rc = GE_IO;
        /* The old journal is open, and locked, until the new one is in its
         * place. DOS cannot replace an open file. */
        if (rc == GE_OK && os_names_83())
            jr_close(&d->j);
        if (rc != GE_OK || os_rename(tmp, d->jpath) != GE_OK)
            os_remove(tmp);
    }
    mem_pfree(out);
}
