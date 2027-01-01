/* recidx.c -- the index beside a record file (docs/formats/gri.md): where its
 * records are, the orders that views had, and the keys of modules (RecKeys).
 * With it a file that did not change opens without being looked through or
 * sorted.
 *
 * What the index says is a function of the bytes of one file, whose length and
 * checksum it names. The file is read whole and its checksum is worked out at
 * every opening anyway, so an index is either that of these bytes or it is not
 * used. Nothing depends on when it was written: it needs no journal, no sync
 * and no order of writes, and any crash leaves one that is right or one that
 * is seen not to be. Changes made after loading go to the orders and keys in
 * memory, as do those that the journal brings back after a crash.
 *
 * It is written in idle time, in small steps: after a save, after a file was
 * opened that had none, and when a view had an order that is not in it. */
#include "rec_int.h"
#include "gusos.h"
#include <stddef.h>
#include <string.h>

#define VERSION 1U
#define PARTS 10
#define CHANGES 32              /* records changed since then that an order is
                                 * corrected for */
#define PIECE 768U              /* bytes written in a step */
#define TAKE 192U               /* records entered in a step */
#define SPARE 64U               /* free entries of a list */

enum { P_ID = 1, P_LEN, P_ORDER, P_KEYS };

typedef struct Part {
    u8 kind, size;              /* bytes of an entry */
    u8 info[10];                /* RecSort, or the name of the keys */
    u32 at, len;
    u32 a, b;                   /* checksum */
} Part;

typedef struct Head {
    u8 magic[8];
    u16 version;                /* another order of bytes shows here */
    u16 count;                  /* records */
    u32 size, a, b;             /* of the record file */
    u32 next;                   /* id for the next new record */
    u8 crlf, lined, nparts, spare;
    Part part[PARTS];
    u32 ha, hb;                 /* checksum of all before it */
} Head;

static const char magic[] = "GUSGRI\r\n";

typedef struct Writer {
    OsFile f;
    u8 part;                    /* being written */
    u8 prepared;
    u8 missed;                  /* no memory for an order */
    u8 carry, fixed;            /* part of the old index being taken over */
    u8 nchanged, lost;          /* those of the set when this began */
    u8 held;                    /* by a save in steps: changes are undone
                                 * whenever this goes on */
    u16 i;                      /* its next entry */
    MemH map;                   /* place in the file -> number, 0: the same */
    MemH rank;                  /* and back */
    MemH list[PARTS];           /* the orders, as numbers */
    const RecKeys *keys[PARTS];
    GusSum sum;
    u32 at;
    Head h;
    u8 buf[PIECE];
} Writer;

struct RecIx {
    char path[GUS_PATH_MAX];
    u32 size, a, b;             /* the record file, as read or saved last */
    u8 known;                   /* that is known */
    u8 try;                     /* the index was not looked at yet */
    u8 ok;                      /* h is that of the file as it was before
                                 * the changes, */
    u8 lost;                    /* which are too many or too large, */
    u8 nchanged;                /* or these */
    u8 since;                   /* changed since it was read or saved */
    u8 want;                    /* is to be written */
    u8 own;                     /* the index file, if any, is ours */
    u8 saved;                   /* the file is as we write it; else as it was
                                 * read */
    u8 crlf;                    /* and its lines end so */
    u8 full;                    /* the index lacks an order it has no room
                                 * for */
    u8 stage;                   /* of the try */
    RecNo changed[CHANGES];
    MemH map;                   /* place in the file -> number, 0: the same */
    OsFile f;
    MemH ids, lens;             /* of the try */
    u16 i;                      /* the next record */
    u16 had;                    /* those that the scan had found */
    u16 piece, at;              /* where its line is */
    RecNo after[CHANGES];       /* changed since a save in steps began */
    u8 nafter, alost;           /* as the two above */
    Head h;
    Writer *w;
};

/* ================= the file of the index ================= */

static void sum_of(const void *p, u16 n, u32 *a, u32 *b)
{
    GusSum s;

    gus_sum_begin(&s);
    gus_sum_add(&s, (const u8 *)p, n);
    gus_sum_end(&s);
    *a = s.a;
    *b = s.b;
}

#define SUMMED ((u16)offsetof(Head, ha))

static void ix_close(RecIx *x)
{
    if (x->f >= 0)
        os_close(x->f);
    x->f = -1;
}

/* Reads bytes of the index. */
static int ix_read(RecIx *x, u32 at, void *p, u16 n)
{
    if (x->f < 0)
        x->f = os_open(x->path, OS_RD);
    return x->f >= 0 && os_seek(x->f, (i32)at, OS_SEEK_SET) >= 0 &&
        os_read(x->f, p, n) == (i16)n;
}

/* Reads a part into a new block with room for `more` bytes; 0 if it cannot be
 * read or its checksum is wrong. */
static MemH read_part(RecIx *x, const Part *p, u16 more)
{
    MemH h = mem_alloc((u16)(p->len + more));
    u32 a, b;
    int ok;
    void *q;

    if (h == 0)
        return 0;
    q = mem_lock(h);
    ok = ix_read(x, p->at, q, (u16)p->len);
    if (ok) {
        sum_of(q, (u16)p->len, &a, &b);
        ok = a == p->a && b == p->b;
    }
    mem_unlock(h);
    if (ok)
        return h;
    mem_free(h);
    return 0;
}

static const Part *find_part(const RecIx *x, int kind, const void *info,
                             u16 n)
{
    int i;

    for (i = 0; i < x->h.nparts; i++)
        if (x->h.part[i].kind == kind &&
            (n == 0 || memcmp(x->h.part[i].info, info, n) == 0))
            return &x->h.part[i];
    return NULL;
}

/* Whether h is what this program wrote for the record file. */
static int head_ok(const RecIx *x, const Head *h)
{
    u32 a, b;
    const Part *p;
    int i;

    if (memcmp(h->magic, magic, 8) != 0 || h->version != VERSION ||
        h->size != x->size || h->a != x->a || h->b != x->b ||
        h->nparts > PARTS || h->count > REC_MAX)
        return 0;
    sum_of(h, SUMMED, &a, &b);
    if (a != h->ha || b != h->hb)
        return 0;
    for (i = 0; i < h->nparts; i++) {
        p = &h->part[i];
        if (p->size == 0 || p->size > REC_KEY_MAX ||
            p->len != (u32)p->size * h->count)
            return 0;
    }
    return 1;
}

/* ================= life ================= */

static void writer_free(RecIx *x)
{
    Writer *w = x->w;
    int i;

    if (w == NULL)
        return;
    if (w->f >= 0)
        os_close(w->f);
    for (i = 0; i < PARTS; i++)
        mem_free(w->list[i]);
    mem_free(w->map);
    mem_free(w->rank);
    mem_pfree(w);
    x->w = NULL;
}

static void try_free(RecIx *x)
{
    mem_free(x->ids);
    mem_free(x->lens);
    x->ids = x->lens = 0;
    x->try = 0;
}

void rec_ix_free(RecSet *s)
{
    RecIx *x = s->ix;

    if (x == NULL)
        return;
    writer_free(x);
    try_free(x);
    ix_close(x);
    mem_free(x->map);
    mem_pfree(x);
    s->ix = NULL;
}

/* The path of the index of a file: that of its journal with an i. */
static int ix_path(char *buf, const char *path)
{
    int rc = os_path_sidecar(buf, GUS_PATH_MAX, path, 'j');
    u16 n = (u16)strlen(buf);

    if (rc != GE_OK)
        return rc;
    buf[n - 1] = (char)(buf[n - 1] == 'J' ? 'I' : 'i');
    return os_names_83() && gus_stricmp(buf, path) == 0 ? GE_EXISTS : GE_OK;
}

static const char *hint;

void rec_ix_hint(const char *path)
{
    hint = path;
    rec_text_hint(path);
}

static RecIx *ix_new(RecSet *s, const char *path)
{
    RecIx *x = (RecIx *)mem_pcalloc(sizeof *x);

    if (x == NULL)
        return NULL;
    x->f = -1;
    if (ix_path(x->path, path) != GE_OK) {
        mem_pfree(x);
        return NULL;
    }
    s->ix = x;
    return x;
}

void rec_ix_loaded(RecSet *s, u32 size, const GusSum *sum)
{
    RecIx *x = s->ix;

    if (x == NULL && hint != NULL)
        x = ix_new(s, hint);
    if (x == NULL)
        return;
    x->size = size;
    x->a = sum->a;
    x->b = sum->b;
    x->known = 1;
    x->piece = 1;
    x->at = 0;
    x->saved = 0;
    x->try = s->scan != NULL;
    x->want = 1;
}

void rec_ix_named(RecSet *s, const char *path)
{
    char buf[GUS_PATH_MAX];
    RecIx *x = s->ix;

    (void)rec_text_named(s, path);
    if (x == NULL) {
        (void)ix_new(s, path);
    } else if (ix_path(buf, path) != GE_OK) {
        rec_ix_free(s);
    } else if (strcmp(buf, x->path) != 0) {
        writer_free(x);
        ix_close(x);
        x->ok = x->own = 0;
        gus_strlcpy(x->path, buf, sizeof x->path);
    }
}

void rec_ix_saved(RecSet *s, const IoWr *w, int crlf)
{
    RecIx *x = s->ix;
    GusSum sum = w->sum;

    if (x == NULL || !w->sum_on || w->len != 0 || w->err != GE_OK)
        return;
    writer_free(x);
    gus_sum_end(&sum);
    x->size = io_wr_tell(w);
    x->a = sum.a;
    x->b = sum.b;
    x->known = 1;
    x->since = x->full = 0;
    x->saved = 1;
    x->crlf = crlf != 0;
    x->want = 1;
}

/* Adds a number to a list of those changed. */
static void note(RecNo *list, u8 *n, u8 *lost, RecNo no)
{
    int i;

    if (no == REC_NONE)
        *lost = 1;
    for (i = 0; i < *n && list[i] != no; i++)
        ;
    if (i < *n)
        return;
    if (i < CHANGES)
        list[(*n)++] = no;
    else
        *lost = 1;
}

void rec_ix_changed(RecSet *s, RecNo no)
{
    RecIx *x = s->ix;

    if (x == NULL)
        return;
    x->since = 1;
    if (x->w != NULL && x->w->held)
        note(x->after, &x->nafter, &x->alost, no);
    else
        writer_free(x);
    note(x->changed, &x->nchanged, &x->lost, no);
}

/* ================= where the records are ================= */

/* Reads the head and the two parts, a step at a time. 0: no. */
static int try_read(RecIx *x)
{
    const Part *p;

    switch (x->stage++) {
    case 0:
        return ix_read(x, 0, &x->h, sizeof x->h) && head_ok(x, &x->h);
    case 1:
        p = find_part(x, P_ID, NULL, 0);
        x->ids = p != NULL && (p->size == 2 || p->size == 4)
            ? read_part(x, p, 0) : 0;
        return x->ids != 0;
    default:
        p = find_part(x, P_LEN, NULL, 0);
        x->lens = p != NULL && p->size == 2 ? read_part(x, p, 0) : 0;
        return x->lens != 0;
    }
}

/* Enters up to n records whose lines follow each other from *at of piece i on,
 * which has `size` bytes, into slots t. The index is that of these bytes, so
 * they need not be looked at. Returns how many end in this piece; *at is the
 * line after them. */
static REC_APART u16 enter(u16 i, u16 size, u16 *at, RecSlot *t,
                           const u16 *id2, const u32 *id4, const u16 *len,
                           u16 n, u16 eol)
{
    const u16 left = n;
    u16 pos = *at, k, d;
    u32 id;

    for (; n > 0 && pos < size; n--, t++) {
        if (id2 != NULL) {
            d = *id2++;
            id = d;
            k = (u16)(d < 100 ? (d < 10 ? 2 : 3) :
                      d < 1000 ? 4 : d < 10000 ? 5 : 6);
        } else {
            id = *id4++;
            k = (u16)(rec_digits(id) + 1);
        }
        d = *len++;
        if (d > REC_SIZE_MAX || id == 0)
            break;
        if (d != 0)
            k++;
        t->id = id;
        t->h = i;
        t->off = (u16)(pos + k);
        t->len = (u16)(d | REC_FILED);
        k = (u16)(k + d + eol);
        if (k > (u16)(size - pos))
            break;
        pos = (u16)(pos + k);
    }
    *at = pos;
    return (u16)(left - n);
}

/* The next step of that. */
static int try_enter(RecSet *s, RecIx *x)
{
    const int wide = find_part(x, P_ID, NULL, 0)->size == 4;
    const void *ids;
    const u16 *len;
    MemH *page = &s->page[x->i >> REC_PAGE_BITS];
    RecPiece *p;
    RecSlot *t, was;
    u16 n = (u16)GUS_MIN(TAKE, (u16)(REC_PAGE - (x->i & (REC_PAGE - 1)))), k,
        left;
    int ok = 1;

    n = (u16)GUS_MIN(n, (u16)(x->h.count - x->i));
    if (*page == 0)
        *page = mem_alloc((u16)(REC_PAGE * sizeof(RecSlot)));
    if (*page == 0)
        return 0;
    /* What the scan found itself must be the same: its last one is. */
    memset(&was, 0, sizeof was);
    if (x->i < x->had) {
        n = (u16)GUS_MIN(n, (u16)(x->had - x->i));
        rec_slot(s, (RecNo)(x->i + n - 1), &was);
    }
    t = (RecSlot *)mem_lock(*page) + (x->i & (REC_PAGE - 1));
    ids = mem_lock(x->ids);
    len = (const u16 *)mem_lock(x->lens) + x->i;
    for (left = n; left > 0 && ok; left = (u16)(left - k)) {
        ok = x->piece < s->text[0].n;
        k = 0;
        if (!ok)
            break;
        p = &s->text[0].piece[x->piece];
        if (x->at == 0)
            p->lo = x->i;
        k = enter(x->piece, p->len, &x->at, t,
                  wide ? NULL : (const u16 *)ids + x->i,
                  wide ? (const u32 *)ids + x->i : NULL, len, left,
                  (u16)(x->h.crlf ? 2 : 1));
        t += k;
        len += k;
        x->i = (u16)(x->i + k);
        p->n = (u16)(x->i - p->lo);
        /* A piece ends with a line. */
        ok = k == left || (k > 0 && x->at == p->len);
        if (x->at == p->len) {
            x->piece++;
            x->at = 0;
        }
    }
    if (ok && was.id != 0)
        ok = t[-1].id == was.id && t[-1].off == was.off &&
            t[-1].len == was.len && t[-1].h == was.h;
    mem_unlock(x->lens);
    mem_unlock(x->ids);
    mem_unlock(*page);
    return ok;
}

int rec_ix_trying(const RecSet *s)
{
    return s->ix != NULL && s->ix->try;
}

/* One step. Returns 1 while there is more to do; at the end the records are
 * known, or the scan goes on where it was. */
int rec_ix_try(RecSet *s)
{
    RecIx *x = s->ix;
    int ok;

    if (x == NULL || !x->try)
        return 0;
    if (x->stage < 3) {
        ok = try_read(x);
        x->had = s->top;
    } else {
        ok = try_enter(s, x);
        if (ok && x->i == x->h.count) {
            x->ok = 1;
            x->want = 0;
            s->plain = 1;
            s->lined = x->h.lined;
            s->next = GUS_MAX(s->next, x->h.next);
            s->top = s->count = x->i;
            try_free(x);
            rec_scan_from(s, x->piece, x->at);
            return 0;
        }
    }
    if (!ok)
        try_free(x);
    return ok;
}

/* ================= orders ================= */

/* Bits for a quick look at whether a number can be among those changed. */
static void sieve(const RecIx *x, int n, u8 *bits)
{
    int i;

    memset(bits, 0, 32);
    for (i = 0; i < n; i++)
        bits[(u8)x->changed[i] >> 3] |= (u8)(1 << (x->changed[i] & 7));
}

static int is_changed(const RecIx *x, int n, const u8 *bits, RecNo no)
{
    int i;

    if (!(bits[(u8)no >> 3] >> (no & 7) & 1))
        return 0;
    for (i = 0; i < n; i++)
        if (x->changed[i] == no)
            return 1;
    return 0;
}

/* Makes numbers of now from places in the file, without the first nchanged of
 * those that have changed. Returns how many, REC_NONE if it makes no sense. */
static u16 to_numbers(const RecIx *x, int nchanged, u16 *p)
{
    const u16 *map = x->map ? (const u16 *)mem_lock(x->map) : NULL;
    u16 i, n = 0, no;
    u8 bits[32];
    const u16 count = x->h.count;

    if (map == NULL && nchanged == 0) {         /* as mostly */
        for (i = count; i > 0; i--)
            if (*p++ >= count)
                return REC_NONE;
        return count;
    }
    sieve(x, nchanged, bits);
    for (i = 0; i < count; i++) {
        no = p[i];
        if (no >= count) {
            n = REC_NONE;
            break;
        }
        if (map != NULL)
            no = map[no];
        if (nchanged == 0 || !is_changed(x, nchanged, bits, no))
            p[n++] = no;
    }
    if (map != NULL)
        mem_unlock(x->map);
    return n;
}

static void insert(const RecSet *s, const RecSort *o, MemH h, u16 *n, RecNo no)
{
    u16 lo = 0, hi = *n, mid, x, *p;

    while (lo < hi) {
        mid = (u16)(lo + (hi - lo) / 2);
        x = ((const u16 *)mem_lock(h))[mid];
        mem_unlock(h);
        if (rec_cmp(s, o, x, no) < 0)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    p = (u16 *)mem_lock(h) + lo;
    memmove(p + 1, p, (u16)(2 * (*n - lo)));
    *p = no;
    ++*n;
    mem_unlock(h);
}

/* An order of the index as it was when that was made, without the first
 * nchanged records that have changed. p NULL: that of the file. */
static MemH old_order(RecSet *s, const Part *p, int nchanged, u16 *n)
{
    RecIx *x = s->ix;
    const u16 room = (u16)(GUS_MAX(s->count, x->h.count) + 1 + SPARE);
    MemH h = p != NULL ? read_part(x, p, (u16)(2 * (room - x->h.count)))
        : mem_alloc((u16)(2 * room));
    u16 i, *q;

    if (h == 0)
        return 0;
    if (p == NULL) {
        for (q = (u16 *)mem_lock(h), i = 0; i < x->h.count; i++)
            *q++ = i;
        mem_unlock(h);
    }
    *n = to_numbers(x, nchanged, (u16 *)mem_lock(h));
    mem_unlock(h);
    if (*n != REC_NONE)
        return h;
    mem_free(h);
    return 0;
}

int rec_ix_order(RecSet *s, const RecSort *o, MemH *list, u16 *cap)
{
    RecIx *x = s->ix;
    const Part *p;
    MemH h;
    u16 n;
    int i;

    *list = 0;
    if (x == NULL || !x->ok || x->lost)
        return 0;
    p = find_part(x, P_ORDER, o, sizeof *o);
    if (p == NULL && !(x->h.lined && rec_same_sort(o, &s->sort)))
        return 0;
    h = old_order(s, p, x->nchanged, &n);
    if (h == 0)
        return 0;
    for (i = 0; i < x->nchanged; i++)
        if (rec_id(s, x->changed[i]) != 0)
            insert(s, o, h, &n, x->changed[i]);
    if (n != s->count) {
        mem_free(h);
        return 0;
    }
    *list = h;
    *cap = (u16)(mem_size(h) / 2);
    return 1;
}

/* ================= keys ================= */

struct RecKeys {
    RecKeys *next;
    RecSet *set;
    char name[REC_KEY_NAME];
    u8 size;
    u8 ready;
    u8 load;                    /* 1: they may be in the index */
    u16 at;                     /* the next record to be read */
    RecKeyFn fn;
    void *ctx;
    GusSum sum;
    MemH page[REC_PAGES];       /* 0: there was no memory */
    MemH spare;                 /* one key, made when it is asked for */
};

/* Where a key is written, NULL if it has no place. Pages are made for their
 * first key only: one that comes later would lack those before. */
static u8 *key_at(RecKeys *k, RecNo no)
{
    MemH *h = &k->page[no >> REC_PAGE_BITS];

    if (*h == 0 && (no & (REC_PAGE - 1)) == 0 && no + 1U >= k->at)
        *h = mem_calloc((u16)(REC_PAGE * k->size));
    return *h == 0 ? NULL
        : (u8 *)mem_lock(*h) + (u16)((no & (REC_PAGE - 1)) * k->size);
}

/* The key of a record as it is now; the block is one for u32. */
static void key_of(const RecKeys *k, RecNo no, u32 *key)
{
    memset(key, 0, REC_KEY_MAX);
    *(u16 *)(void *)key = 0xFFFFU;      /* in no range */
    if (rec_id(k->set, no) != 0)
        k->fn(k->ctx, no, key);
}

static void key_make(RecKeys *k, RecNo no)
{
    u32 key[REC_KEY_MAX / 4];
    u8 *p;

    key_of(k, no, key);
    p = key_at(k, no);
    if (p == NULL)
        return;
    memcpy(p, key, k->size);
    mem_unlock(k->page[no >> REC_PAGE_BITS]);
}

int rec_keys_new(RecKeys **out, RecSet *s, const char *name, u16 size,
                 RecKeyFn fn, void *ctx)
{
    RecKeys *k = (RecKeys *)mem_pcalloc(sizeof *k);

    *out = k;
    if (k == NULL)
        return GE_NOMEM;
    k->spare = mem_alloc(REC_KEY_MAX);
    if (k->spare == 0) {
        mem_pfree(k);
        *out = NULL;
        return GE_NOMEM;
    }
    k->set = s;
    gus_strlcpy(k->name, name, sizeof k->name);
    k->size = (u8)size;
    k->fn = fn;
    k->ctx = ctx;
    k->load = 1;
    k->next = s->keys;
    s->keys = k;
    return GE_OK;
}

RecKeys *rec_keys_of(const RecSet *s, const char *name)
{
    RecKeys *k;

    for (k = s->keys; k != NULL && strcmp(k->name, name) != 0; k = k->next)
        ;
    return k;
}

u8 rec_keys_size(const RecKeys *k)
{
    return k->size;
}

void *rec_keys_ctx(const RecKeys *k)
{
    return k->ctx;
}

void rec_keys_free(RecKeys *k)
{
    RecKeys **p;
    int i;

    if (k == NULL)
        return;
    for (p = &k->set->keys; *p != NULL && *p != k; p = &(*p)->next)
        ;
    if (*p != NULL)
        *p = k->next;
    if (k->set->ix != NULL)
        writer_free(k->set->ix);
    for (i = 0; i < REC_PAGES; i++)
        mem_free(k->page[i]);
    mem_free(k->spare);
    mem_pfree(k);
}

/* Reads the next page of keys from the index. 0: it has none. */
static int key_load(RecKeys *k)
{
    RecIx *x = k->set->ix;
    const Part *p = NULL;
    u16 n;
    u32 at;
    u8 *q;
    int i, ok;

    if (x != NULL && x->ok && !x->lost && x->map == 0)
        p = find_part(x, P_KEYS, k->name, sizeof k->name);
    if (p == NULL || p->size != k->size)
        return 0;
    if (k->at == 0)
        gus_sum_begin(&k->sum);
    n = (u16)GUS_MIN(REC_PAGE, (u16)(x->h.count - k->at));
    at = p->at + (u32)k->at * k->size;
    q = key_at(k, k->at);
    if (q == NULL)
        return 0;
    n = (u16)(n * k->size);
    ok = ix_read(x, at, q, n);
    if (ok)
        gus_sum_add(&k->sum, q, n);
    mem_unlock(k->page[k->at >> REC_PAGE_BITS]);
    if (!ok)
        return 0;
    k->at = (u16)(k->at + n / k->size);
    if (k->at < x->h.count)
        return 1;
    gus_sum_end(&k->sum);
    if (k->sum.a != p->a || k->sum.b != p->b)
        return 0;
    k->load = 0;
    for (i = 0; i < x->nchanged; i++)
        if (x->changed[i] < k->at)
            key_make(k, x->changed[i]);
    return 1;
}

int rec_keys_slice(RecKeys *k, u16 n)
{
    RecSet *s = k->set;

    if (k->ready)
        return 0;
    if (s->scan != NULL && (s->ix == NULL || !s->ix->try) && k->at == s->top) {
        (void)rec_scan(s, n);
        return 1;
    }
    if (s->ix != NULL && s->ix->try) {
        (void)rec_scan(s, n);
        return 1;
    }
    if (k->load) {
        if (s->scan == NULL && key_load(k))
            return 1;
        k->load = 0;
        k->at = 0;
    }
    for (; n > 0 && k->at < s->top; n--)
        key_make(k, k->at++);
    k->ready = (u8)(k->at == s->top && s->scan == NULL);
    if (k->ready && s->ix != NULL && s->ix->ok &&
        find_part(s->ix, P_KEYS, k->name, sizeof k->name) == NULL)
        s->ix->want = 1;
    return !k->ready;
}

int rec_keys_ready(const RecKeys *k)
{
    return k->ready;
}

RecNo rec_keys_known(const RecKeys *k)
{
    return k->load ? 0 : k->at;
}

void rec_keys_get(const RecKeys *k, RecNo no, void *key)
{
    const MemH h = k->page[no >> REC_PAGE_BITS];
    u32 now[REC_KEY_MAX / 4];

    if (h == 0 || k->load || no >= k->at) {
        key_of(k, no, now);
        memcpy(key, now, k->size);
        return;
    }
    memcpy(key, (const u8 *)mem_lock(h) + (u16)((no & (REC_PAGE - 1)) *
                                                k->size), k->size);
    mem_unlock(h);
}

const void *rec_keys_lock(const RecKeys *k, RecNo no, u16 *n, MemH *h)
{
    const u16 i = no & (REC_PAGE - 1);
    u32 *p;

    *h = k->page[no >> REC_PAGE_BITS];
    if (no >= k->at) {
        *n = 0;
        return NULL;
    }
    if (*h == 0) {
        *h = k->spare;
        *n = 1;
        p = (u32 *)mem_lock(k->spare);
        key_of(k, no, p);
        return p;
    }
    *n = (u16)GUS_MIN(REC_PAGE - i, (u16)(k->at - no));
    return (const u8 *)mem_lock(*h) + (u16)(i * k->size);
}

u16 rec_keys_range(const RecKeys *k, RecNo *at, u16 lo, u16 hi, RecNo *out,
                   u16 max)
{
    const u16 step = k->size;
    const u8 *p;
    u16 n, found = 0;
    RecNo no = *at;
    MemH h;

    p = (const u8 *)rec_keys_lock(k, no, &n, &h);
    if (p == NULL) {
        *at = REC_NONE;
        return 0;
    }
    for (; n > 0 && found < max; n--, no++, p += step)
        if (((const u16 *)(const void *)p)[0] <= hi &&
            ((const u16 *)(const void *)p)[1] >= lo)
            out[found++] = no;
    mem_unlock(h);
    *at = no < k->at ? no : (RecNo)REC_NONE;
    return found;
}

void rec_keys_changed(RecSet *s, RecNo no)
{
    RecKeys *k;

    for (k = s->keys; k != NULL; k = k->next) {
        if (no == REC_NONE) {
            k->at = k->ready = k->load = 0;
        } else if (k->load) {
            k->at = 0;                  /* begins to load again */
        } else if (no < k->at) {
            key_make(k, no);
        } else if (k->ready) {
            key_make(k, no);
            k->at = (u16)(no + 1);
        }
    }
}

int rec_keys_trim(RecSet *s)
{
    RecKeys *k;
    int i;

    for (k = s->keys; k != NULL; k = k->next)
        for (i = REC_PAGES - 1; i >= 0; i--)
            if (k->page[i] != 0) {
                mem_free(k->page[i]);
                k->page[i] = 0;
                return 1;
            }
    return 0;
}

void rec_keys_bulk(RecSet *s, RecNo no)
{
    RecKeys *k;

    for (k = s->keys; k != NULL; k = k->next)
        if (!k->load && no == k->at)
            k->ready = 0;               /* it goes on from here */
        else if (k->load || no < k->at)
            rec_keys_changed(s, no);
}

/* ================= writing ================= */

/* A part that is to be written. */
static Part *add_part(Writer *w, int kind, u16 size)
{
    Part *p = &w->h.part[w->h.nparts++];

    p->kind = (u8)kind;
    p->size = (u8)size;
    p->len = (u32)size * w->h.count;
    return p;
}

static MemH list_copy(MemH from, u16 n)
{
    MemH h = mem_alloc((u16)(2 * n + 2));

    if (h == 0)
        return 0;
    memcpy(mem_lock(h), mem_lock(from), (u16)(2 * n));
    mem_unlock(from);
    mem_unlock(h);
    return h;
}

/* Which number has the record in each place of the file, and back. */
static int make_map(const RecSet *s, Writer *w)
{
    const RecView *v = rec_view_filed(s);
    u16 i, *map, *rank;

    /* As it was read, or as good as that? */
    if (!s->ix->saved || (v == NULL && s->lined))
        return s->count == s->top;
    if (v == NULL)
        return 0;
    w->map = list_copy(rec_view_list(v), s->count);
    if (w->map == 0)
        return 0;
    map = (u16 *)mem_lock(w->map);
    for (i = 0; i < s->count && map[i] == i; i++)
        ;
    if (i == s->count && s->count == s->top) {
        mem_unlock(w->map);
        mem_free(w->map);
        w->map = 0;
        return 1;
    }
    w->rank = mem_alloc((u16)(2 * s->top));
    if (w->rank != 0) {
        rank = (u16 *)mem_lock(w->rank);
        for (i = 0; i < s->count; i++)
            rank[map[i]] = i;
        mem_unlock(w->rank);
    }
    mem_unlock(w->map);
    return w->rank != 0;
}

static int has_order(const Writer *w, const void *o)
{
    int i;

    for (i = 0; i < w->h.nparts; i++)
        if (w->h.part[i].kind == P_ORDER &&
            memcmp(w->h.part[i].info, o, sizeof(RecSort)) == 0)
            return 1;
    return 0;
}

/* What will be in the index. 0: not now. */
static int plan(RecSet *s, Writer *w)
{
    RecIx *x = s->ix;
    Head *h = &w->h;
    const RecView *v;
    const RecKeys *k;
    Part *p;

    if (!make_map(s, w))
        return 0;
    h->count = s->count;
    h->size = x->size;
    h->a = x->a;
    h->b = x->b;
    h->next = s->next;
    h->crlf = x->saved ? x->crlf : s->crlf;
    h->lined = (u8)(x->saved || s->lined);
    (void)add_part(w, P_ID, s->next > 0xFFFFU ? 4 : 2);
    (void)add_part(w, P_LEN, 2);
    for (k = s->keys; k != NULL && h->nparts < PARTS; k = k->next) {
        w->keys[h->nparts] = k;
        p = add_part(w, P_KEYS, k->size);
        memcpy(p->info, k->name, sizeof k->name);
    }
    for (v = NULL; h->nparts < PARTS && (v = rec_order_next(s, v)) != NULL; ) {
        if (has_order(w, rec_view_order(v)) ||
            (h->lined && rec_same_sort(rec_view_order(v), &s->sort)))
            continue;
        w->list[h->nparts] = list_copy(rec_view_list(v), s->count);
        if (w->list[h->nparts] == 0) {
            w->missed = 1;
            break;
        }
        p = add_part(w, P_ORDER, 2);
        memcpy(p->info, rec_view_order(v), sizeof(RecSort));
    }
    return 1;
}

/* Takes an order over from the old index, a few changes at a time. Returns 0
 * when there are no more. */
static int carry(RecSet *s, Writer *w)
{
    RecIx *x = s->ix;
    const Part *p;
    Part *q;
    RecSort o;
    MemH *l = &w->list[w->h.nparts];
    u16 n;
    int i;

    if (!x->ok || w->lost || w->carry >= x->h.nparts ||
        w->h.nparts >= PARTS)
        return 0;
    p = &x->h.part[w->carry];
    if (p->kind != P_ORDER || has_order(w, p->info)) {
        w->carry++;
        return 1;
    }
    memcpy(&o, p->info, sizeof o);
    if (*l == 0) {
        w->fixed = 0;
        *l = old_order(s, p, w->nchanged, &w->i);
        if (*l == 0)
            w->carry++;
        return 1;
    }
    for (i = 0; i < 2 && w->fixed < w->nchanged; i++, w->fixed++)
        if (rec_id(s, x->changed[w->fixed]) != 0)
            insert(s, &o, *l, &w->i, x->changed[w->fixed]);
    if (w->fixed < w->nchanged)
        return 1;
    n = w->i;
    w->i = 0;
    w->carry++;
    if (n != s->count) {
        mem_free(*l);
        *l = 0;
        return 1;
    }
    q = add_part(w, P_ORDER, 2);
    memcpy(q->info, &o, sizeof o);
    return 1;
}

/* On DOS the name could be that of a file of the user. */
static int may_write(RecIx *x)
{
    char m[8];
    OsFile f;
    int ok;

    if (x->own)
        return 1;
    f = os_open(x->path, OS_RD);
    if (f < 0)
        return f == GE_NOTFOUND;
    ok = os_read(f, m, 8) == 8 && memcmp(m, magic, 8) == 0;
    os_close(f);
    return ok;
}

static int begin_file(RecIx *x, Writer *w, const char *like)
{
    Head *h = &w->h;

    if (!may_write(x))
        return 0;
    ix_close(x);
    x->ok = 0;                          /* the old one goes */
    w->f = os_open(x->path, OS_RDWR | OS_CREATE);
    if (w->f < 0)
        return 0;
    x->own = 1;
    (void)os_copy_mode(like, x->path);
    memcpy(h->magic, magic, 8);
    w->at = sizeof *h;
    /* No version: this is no index until the head is written, at the end. */
    return os_write(w->f, h, sizeof *h) == (i16)sizeof *h;
}

/* What a part says of the records i .. i + n - 1, which are in the file in
 * this order, into the buffer. */
static void fill_run(const RecSet *s, const Writer *w, u16 i, u16 n, u8 *out)
{
    const Part *p = &w->h.part[w->part];
    const void *q;
    const RecSlot *t;
    u16 some, k, *o2 = (u16 *)(void *)out;
    u32 *o4 = (u32 *)(void *)out;
    MemH h;

    for (; n > 0; n = (u16)(n - some), i = (u16)(i + some)) {
        if (p->kind == P_KEYS) {
            q = rec_keys_lock(w->keys[w->part], i, &some, &h);
            some = (u16)GUS_MIN(some, n);
            memcpy(out, q, (u16)(some * p->size));
            out += (u16)(some * p->size);
            mem_unlock(h);
            continue;
        }
        k = i & (REC_PAGE - 1);
        some = (u16)GUS_MIN(REC_PAGE - k, n);
        h = s->page[i >> REC_PAGE_BITS];
        t = (const RecSlot *)mem_lock(h) + k;
        for (k = some; k > 0; k--, t++)
            if (p->kind == P_LEN)
                *o2++ = REC_LEN(t);
            else if (p->size == 4)
                *o4++ = t->id;
            else
                *o2++ = (u16)t->id;
        mem_unlock(h);
    }
}

/* Entries i .. i + n - 1 of a part into the buffer. */
static void fill(const RecSet *s, const Writer *w, u16 i, u16 n, u8 *out)
{
    const Part *p = &w->h.part[w->part];
    const u16 *map = w->map ? (const u16 *)mem_lock(w->map) : NULL;
    const u16 *rank = NULL, *list = NULL;
    u16 *o2 = (u16 *)(void *)out;
    u32 *o4 = (u32 *)(void *)out;
    RecNo no;
    RecSlot t;

    if (map == NULL && p->kind != P_ORDER) {
        fill_run(s, w, i, n, out);
        return;
    }
    if (p->kind == P_ORDER) {
        list = (const u16 *)mem_lock(w->list[w->part]) + i;
        rank = w->rank ? (const u16 *)mem_lock(w->rank) : NULL;
        for (; n > 0; n--, list++)
            *o2++ = rank != NULL ? rank[*list] : *list;
        mem_unlock(w->list[w->part]);
        if (rank != NULL)
            mem_unlock(w->rank);
    } else {
        for (; n > 0; n--, i++) {
            no = map != NULL ? map[i] : i;
            if (p->kind == P_KEYS) {
                rec_keys_get(w->keys[w->part], no, out);
                out += p->size;
                continue;
            }
            rec_slot(s, no, &t);
            if (p->kind == P_LEN)
                *o2++ = REC_LEN(&t);
            else if (p->size == 4)
                *o4++ = t.id;
            else
                *o2++ = (u16)t.id;
        }
    }
    if (map != NULL)
        mem_unlock(w->map);
}

/* Writes the next piece. 0: that failed. */
static int write_piece(RecSet *s, Writer *w)
{
    Part *p = &w->h.part[w->part];
    u16 n = GUS_MIN((u16)(PIECE / p->size), w->map != 0 ? 80U : 256U), bytes;

    if (w->i == 0) {
        gus_sum_begin(&w->sum);
        p->at = w->at;
    }
    n = (u16)GUS_MIN(n, (u16)(w->h.count - w->i));
    fill(s, w, w->i, n, w->buf);
    bytes = (u16)(n * p->size);
    gus_sum_add(&w->sum, w->buf, bytes);
    if (os_write(w->f, w->buf, bytes) != (i16)bytes)
        return 0;
    w->at += bytes;
    w->i = (u16)(w->i + n);
    if (w->i < w->h.count)
        return 1;
    gus_sum_end(&w->sum);
    p->a = w->sum.a;
    p->b = w->sum.b;
    w->i = 0;
    w->part++;
    return 1;
}

/* The head makes it an index. */
static int end_file(RecIx *x, Writer *w)
{
    Head *h = &w->h;
    int ok;

    h->version = VERSION;
    sum_of(h, SUMMED, &h->ha, &h->hb);
    ok = os_truncate(w->f, w->at) == GE_OK &&
        os_seek(w->f, 0, OS_SEEK_SET) >= 0 &&
        os_write(w->f, h, sizeof *h) == (i16)sizeof *h;
    if (os_close(w->f) != GE_OK)
        ok = 0;
    w->f = -1;
    if (ok) {
        x->h = *h;
        x->ok = 1;
        x->lost = x->nchanged = 0;
        if (w->held) {
            memcpy(x->changed, x->after, sizeof x->changed);
            x->nchanged = x->nafter;
            x->lost = x->alost;
        }
        mem_free(x->map);
        x->map = w->map;
        w->map = 0;
    }
    return ok;
}

/* Whether everything the index is made of is there and is that of the file. */
static int can_write(const RecSet *s)
{
    const RecIx *x = s->ix;
    const RecKeys *k;
    const RecView *v = NULL;

    if (!x->known || x->since || s->scan != NULL || s->err != GE_OK ||
        (!x->saved && (!s->plain || s->tail.len != 0)) || s->count == 0 ||
        x->size <= rec_lazy || rec_views_busy(s))
        return 0;
    for (k = s->keys; k != NULL; k = k->next)
        if (!k->ready)
            return 0;
    if (x->want)
        return 1;
    /* An order that is not in it yet? */
    while (x->ok && !x->full && x->nchanged == 0 && x->h.nparts < PARTS &&
           (v = rec_order_next(s, v)) != NULL)
        if (!(x->h.lined && rec_same_sort(rec_view_order(v), &s->sort)) &&
            find_part(x, P_ORDER, rec_view_order(v), sizeof(RecSort)) == NULL)
            return 1;
    return 0;
}

int rec_indexing(const RecSet *s)
{
    const RecIx *x = s->ix;
    const RecKeys *k;

    if (x == NULL || x->try || x->since || x->size <= rec_lazy)
        return 0;
    for (k = s->keys; k != NULL; k = k->next)
        if (!k->ready)
            return 1;
    return s->scan != NULL || x->w != NULL;
}

/* Begins to write. 0: not now. */
static int begin(RecSet *s)
{
    RecIx *x = s->ix;
    Writer *w;

    if (!can_write(s)) {
        ix_close(x);
        return 0;
    }
    x->want = 0;
    w = (Writer *)mem_pcalloc(sizeof *w);
    if (w == NULL)
        return 0;
    w->f = -1;
    w->nchanged = x->nchanged;
    w->lost = x->lost;
    x->w = w;
    if (plan(s, w))
        return 1;
    writer_free(x);
    return 0;
}

static int slice(RecSet *s, const char *path)
{
    RecIx *x = s->ix;
    Writer *w = x->w;
    int ok = 1;

    if (w == NULL) {
        if (can_write(s))
            return begin(s);
        ix_close(x);
        return 0;
    }
    if (!w->prepared) {
        w->prepared = (u8)!carry(s, w);
    } else if (w->f < 0) {
        ok = begin_file(x, w, path);
    } else if (w->part < w->h.nparts) {
        ok = write_piece(s, w);
    } else {
        x->full = w->missed;
        (void)end_file(x, w);
        ok = 0;
    }
    if (ok)
        return 1;
    writer_free(x);
    return 0;
}

/* Asked in every round of idle work, also while the user types in another
 * module: on DOS slice() is not to be loaded for a small file, which has no
 * index. */
int rec_ix_due(const RecSet *s)
{
    const RecIx *x = s->ix;

    return x != NULL && !x->try &&
        (x->size > rec_lazy || x->w != NULL || x->f >= 0);
}

int rec_ix_slice(RecSet *s, const char *path)
{
    return rec_ix_due(s) && slice(s, path);
}

int rec_ix_trim(RecSet *s)
{
    if (s->ix == NULL || s->ix->w == NULL)
        return 0;
    writer_free(s->ix);
    s->ix->want = 1;                    /* another time */
    return 1;
}

int rec_ix_hold(RecSet *s, const IoWr *w, int crlf)
{
    RecIx *x = s->ix;

    rec_ix_saved(s, w, crlf);
    if (x == NULL || x->try || !begin(s))
        return 0;
    x->w->held = 1;
    x->nafter = x->alost = 0;
    return 1;
}

void rec_ix_release(RecSet *s)
{
    RecIx *x = s->ix;

    if (x != NULL && x->w != NULL && x->w->held) {
        writer_free(x);
        x->want = 1;                    /* another time */
    }
}

void rec_ix_finish(RecSet *s, const char *path)
{
    while (rec_ix_slice(s, path))
        ;
}

int rec_doc_save(Doc *d, int index)
{
    RecSet *s = rec_of(d);
    RecKeys *k;
    int rc;

    if (!index)
        index = s->ix != NULL && s->ix->ok;     /* that is quickly renewed */
    else if (s->ix == NULL)
        rec_ix_named(s, doc_path(d));           /* the file is a new one */
    rc = doc_save(d);
    if (rc != GE_OK || !index)
        return rc;
    if (s->ix == NULL || !s->ix->known || s->ix->size <= rec_lazy ||
        rec_all(s) != GE_OK)
        return GE_OK;
    for (k = s->keys; k != NULL; k = k->next)
        while (rec_keys_slice(k, 64))
            ;
    rec_ix_finish(s, doc_path(d));
    return GE_OK;
}
