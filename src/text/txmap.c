/* txmap.c -- the map of changes (SY-16, docs/phase3/transform.md, 8.2): follows
 * the operations made on a text since a base, and writes one with the effect of
 * them all. The pieces are those of txblame.c. */
#include "tx_int.h"
#include "guscore.h"
#include <string.h>

#define IDS TXC_MAX
#define KEYS TX_PROPS_MAX
#define HEAD_MAX 24             /* a retain, and a component without its bytes */
#define CMT_MAX 1060            /* a comment in full, at the most */

typedef struct Id {
    u16 id;
    u16 old;                    /* only its range was set: 0. Else what its value
                                 * was before takes at most, + 1 */
} Id;

typedef char Key[TX_KEY_MAX + 1];

struct TxMap {
    TxPieces l;
    u32 base, len;              /* of the text then and now */
    Id *ids;                    /* of comments, ascending */
    Key *keys;                  /* of properties */
    u16 nid, idcap, nkey, keycap;
    int rc;                     /* not GE_OK: an operation is taken in half */
};

/* ================= taking operations ================= */

int tx_map_new(TxMap **out, u32 len)
{
    TxMap *m = (TxMap *)mem_pcalloc(sizeof *m);

    *out = m;
    if (m == NULL)
        return GE_NOMEM;
    m->base = m->len = len;
    return m->rc = tx_pieces_begin(&m->l, len);
}

void tx_map_free(TxMap *m)
{
    if (m != NULL) {
        mem_pfree(m->l.p);
        mem_pfree(m->ids);
        mem_pfree(m->keys);
    }
    mem_pfree(m);
}

/* Makes room for one more behind n things of `size` bytes: the block that has
 * them then, or NULL. */
static void *grow(TxMap *m, void *old, u16 n, u16 *cap, u16 size, u16 max)
{
    void *p;
    u16 k;

    if (n < *cap)
        return old;
    if (n == max) {
        m->rc = GE_TOOBIG;
        return NULL;
    }
    k = (u16)GUS_MIN(n + n / 2 + 8, max);
    p = mem_palloc((u16)(k * size));
    if (p == NULL) {
        m->rc = GE_NOMEM;
        return NULL;
    }
    if (n > 0)
        memcpy(p, old, (u16)(n * size));
    mem_pfree(old);
    *cap = k;
    return p;
}

/* Makes one of pieces i - 1 and i if they are alike and belong together. */
static void unite(TxPieces *l, u16 i)
{
    TxPiece *p = l->p + i;

    if (i == 0 || i >= l->n || p->tag != p[-1].tag ||
        p->marks != p[-1].marks ||
        (p->from == TX_NEW ? p[-1].from != TX_NEW
                           : p[-1].from == TX_NEW ||
                             p[-1].from + p[-1].n != p->from))
        return;
    if (l->i == i) {
        l->i--;
        l->at -= p[-1].n;
    } else if (l->i > i) {
        l->i--;
    }
    p[-1].n += p->n;
    tx_pieces_take(l, i, 1);
}

static int deleted(TxPieces *l, u32 pos, u32 n)
{
    u16 k = 0;
    int rc = tx_pieces_range(l, pos, n, &k);

    if (rc == GE_OK) {
        tx_pieces_take(l, l->i, k);
        unite(l, l->i);
    }
    return rc;
}

static int inserted(TxPieces *l, u32 pos, u32 n)
{
    int rc = tx_pieces_insert(l, pos, n, 0);

    if (rc == GE_OK) {
        unite(l, (u16)(l->i + 1));
        unite(l, l->i);
    }
    return rc;
}

static int changed(TxPieces *l, u32 pos, const TxComp *c)
{
    TxPiece *p;
    u16 k = 0, i, first;
    int rc = tx_pieces_range(l, pos, c->n, &k);

    if (rc != GE_OK)
        return rc;
    first = l->i;
    for (i = k, p = l->p + first; i > 0; i--, p++) {
        if (p->from == TX_NEW)
            continue;
        if (c->kind == TXO_ATTR)
            p->tag |= c->mask;
        else
            p->marks |= c->mask;
    }
    for (i = (u16)(first + k); i > first; i--)
        unite(l, i);
    unite(l, first);
    return GE_OK;
}

static void prop(TxMap *m, const TxComp *c)
{
    Key key;
    Key *p;
    u16 i;

    memset(key, 0, sizeof key);
    memcpy(key, c->key, c->klen);
    for (i = 0; i < m->nkey; i++)
        if (strcmp(m->keys[i], key) == 0)
            return;
    p = (Key *)grow(m, m->keys, m->nkey, &m->keycap, sizeof *p, KEYS);
    if (p == NULL)
        return;
    m->keys = p;
    memcpy(p[m->nkey++], key, sizeof key);
}

static void comment(TxMap *m, const TxComp *c)
{
    u16 lo = 0, hi = m->nid, i;
    Id *p = m->ids;

    while (lo < hi) {
        i = (u16)((lo + hi) / 2);
        if (p[i].id < c->attr)
            lo = (u16)(i + 1);
        else
            hi = i;
    }
    if (lo == m->nid || p[lo].id != c->attr) {
        p = (Id *)grow(m, p, m->nid, &m->idcap, sizeof *p, IDS);
        if (p == NULL)
            return;
        m->ids = p;
        memmove(p + lo + 1, p + lo, (u16)((m->nid - lo) * sizeof *p));
        m->nid++;
        p[lo].id = c->attr;
        p[lo].old = 0;
    }
    /* The first one that sets it knows what the base has. Its range may have
     * become longer to write. */
    if (c->kind == TXO_CMT && p[lo].old == 0)
        p[lo].old = (u16)(1 + (c->tag == TXO_CMT_F ? c->olen + 8 : CMT_MAX));
}

int tx_map_op(TxMap *m, const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    u32 pos = 0;
    int rc;

    if (m->rc != GE_OK)
        return m->rc;
    rc = tx_op_validate(op, n, m->len);
    if (rc != GE_OK)
        return rc;
    s.p = op;
    s.end = op + n;
    while (m->rc == GE_OK && tx_comp_next(&s, &c) > 0) {
        if (c.kind == TXO_PROP)
            prop(m, &c);
        else if (c.kind > TXO_PROP)
            comment(m, &c);
        else if (c.n == 0)
            continue;
        else if (c.kind == TXO_INSERT)
            m->rc = inserted(&m->l, pos, c.n);
        else if (c.kind == TXO_DELETE)
            m->rc = deleted(&m->l, pos, c.n);
        else if (c.kind != TXO_RETAIN && c.mask != 0)
            m->rc = changed(&m->l, pos, &c);
        if (c.kind < TXO_PROP && c.kind != TXO_DELETE)
            pos += c.n;
    }
    m->len += (u32)tx_op_delta(op, n);
    return m->rc;
}

/* ================= writing ================= */

/* An operation has to fit in its full form, too, wherever it is completed. What
 * a deletion records is at most 4 bytes for a character: an attribute, a length
 * and itself. RESERVE is for the ranges that are recorded with it, and for what
 * others have made longer meanwhile. */
#define RESERVE 2048
#define DELETED 4

typedef struct Writer {
    const TxDoc *d;
    TxEmit emit;
    void *ctx;
    u8 *buf;
    u16 cap, len;
    u16 more;                   /* what completing it adds, at the most */
    u32 pos;                    /* in the text as it is */
    u32 gap;                    /* of that, retained since what was written */
    int rc;
} Writer;

static void flush(Writer *w)
{
    if (w->len > 0 && w->rc == GE_OK)
        w->rc = w->emit(w->ctx, w->buf, w->len);
    w->len = w->more = 0;
    w->gap = w->pos;            /* the next one begins at the start again */
}

/* How many bytes the operation at hand can still take, recorded ones too. */
static u16 left(const Writer *w, int recorded)
{
    const u16 used = (u16)(w->len + w->more);
    const u16 max = (u16)(TX_OP_MAX - (recorded || w->more > 0 ? RESERVE : 0));

    return (u16)(used < max ? max - used : 0);
}

/* Room for a component of n bytes that records `more`, behind what is
 * retained. 0: not even in an operation of its own, or an error. */
static int room(Writer *w, u16 n, u16 more)
{
    u16 need;

    for (;;) {
        need = (u16)(n + (w->gap > 0 ? 1 + gus_vlen(w->gap) : 0));
        if (need <= (u16)(w->cap - w->len) && need + more <= left(w, more > 0))
            break;
        if (w->len == 0)
            w->rc = GE_TOOBIG;
        else
            flush(w);
        if (w->rc != GE_OK)
            return 0;
    }
    if (w->gap > 0)
        w->len = tx_op_add_retain(w->buf, w->len, w->cap, w->gap);
    w->gap = 0;
    w->more = (u16)(w->more + more);
    return 1;
}

/* How many of n characters a component can be about that records `each` bytes
 * for one. */
static u16 some(Writer *w, u32 n, u16 each)
{
    if (left(w, 1) < HEAD_MAX + 64 * each)
        flush(w);
    return (u16)GUS_MIN(n, (u32)((left(w, 1) - HEAD_MAX) / each));
}

static void put_delete(Writer *w, u32 n)
{
    u16 k;

    for (; n > 0; n -= k) {
        k = some(w, n, DELETED);
        if (!room(w, (u16)(1 + gus_vlen(k)), (u16)(k * DELETED)))
            return;
        w->len = tx_op_add_delete(w->buf, w->len, w->cap, k);
    }
}

/* The n characters at w->pos are new. */
static void put_insert(Writer *w, u32 n)
{
    u16 k, max, attr;

    for (; n > 0; n -= k) {
        max = (u16)GUS_MIN(w->cap - w->len, left(w, 0));
        if (max < HEAD_MAX + 64 && w->len > 0) {
            flush(w);
            max = w->cap;
        }
        if (max <= HEAD_MAX)
            w->rc = GE_TOOBIG;
        if (w->rc != GE_OK)
            return;
        k = tx_run(w->d->text, w->pos, NULL,
                   (u16)GUS_MIN(n, (u32)max - HEAD_MAX), &attr);
        if (!room(w, (u16)(1 + gus_vlen(attr) + gus_vlen(k) + k), 0))
            return;
        w->buf[w->len++] = TXO_INSERT;
        w->len = (u16)(w->len + gus_vput(w->buf + w->len, attr));
        w->len = (u16)(w->len + gus_vput(w->buf + w->len, k));
        (void)tx_run(w->d->text, w->pos, w->buf + w->len, k, &attr);
        w->len = (u16)(w->len + k);
        w->pos += k;
    }
}

/* A change of attributes that may go on. */
typedef struct Attr {
    u32 n;
    u16 mask, value;
    u8 kind;                    /* 0: none */
} Attr;

static void put_attr(Writer *w, Attr *a)
{
    const u16 each = (u16)(1 + gus_vlen(a->mask));
    u16 k;

    for (; a->kind != 0 && a->n > 0; a->n -= k) {
        k = some(w, a->n, each);
        if (!room(w, (u16)(1 + gus_vlen(k) + gus_vlen(a->mask) +
                           gus_vlen(a->value)), (u16)(k * each)))
            return;
        w->len = (a->kind == TXO_ATTR ? tx_op_add_attr : tx_op_add_pattr)
            (w->buf, w->len, w->cap, k, a->mask, a->value);
        w->pos += k;
    }
    a->kind = 0;
}

/* The piece at w->pos is of the base. */
static void put_kept(Writer *w, const TxPiece *p)
{
    const TxStore *t = w->d->text;
    Attr a;
    u32 at = w->pos, n = p->n;
    u16 k, attr, mask;
    u8 kind;

    if ((p->tag | p->marks) == 0) {
        w->pos += n;
        w->gap += n;
        return;
    }
    memset(&a, 0, sizeof a);
    for (; n > 0 && w->rc == GE_OK; n -= k, at += k) {
        k = tx_run(t, at, NULL, (u16)GUS_MIN(n, 0x7FFF), &attr);
        kind = (u8)(tx_char(t, at) == '\n' ? TXO_PATTR : TXO_ATTR);
        mask = kind == TXO_PATTR ? p->marks : p->tag;
        if (mask == 0) {
            /* What is set does not concern it, so it can be in between. */
            if (a.kind != 0) {
                a.n += k;
            } else {
                w->pos += k;
                w->gap += k;
            }
            continue;
        }
        attr &= mask;
        if (a.kind != kind || a.value != attr) {
            put_attr(w, &a);
            a.kind = kind;
            a.mask = mask;
            a.value = attr;
            a.n = 0;
        }
        a.n += k;
    }
    put_attr(w, &a);
}

static void put_text(Writer *w, const TxMap *m)
{
    const TxPiece *p = m->l.p, *const end = p + m->l.n;
    u32 from = 0;               /* in the base */

    for (; p < end && w->rc == GE_OK; p++) {
        if (p->from == TX_NEW) {
            put_insert(w, p->n);
            continue;
        }
        put_delete(w, p->from - from);
        put_kept(w, p);
        from = p->from + p->n;
    }
}

/* ---- properties and comments ---- */

#define GONE 1                  /* those that are taken out */
#define SET 2                   /* the others */

static void put_props(Writer *w, const TxMap *m, int which)
{
    const char *v;
    u16 i, n;

    for (i = 0; i < m->nkey; i++) {
        v = tx_prop_get(w->d, m->keys[i]);
        if (v == NULL)
            v = "";
        if (!(which & (*v == '\0' ? GONE : SET)))
            continue;
        n = (u16)strlen(v);
        if (!room(w, (u16)(1 + 1 + strlen(m->keys[i]) + gus_vlen(n) + n),
                  TX_VALUE_MAX + 2))
            return;
        w->len = (u16)(w->len + tx_op_prop(w->buf + w->len,
                                           (u16)(w->cap - w->len),
                                           m->keys[i], v));
    }
}

static void put_cmt(Writer *w, const TxComment *c, u16 old)
{
    u16 n = HEAD_MAX;

    if (c->text != NULL)
        n = (u16)(n + 8 + strlen(c->author) + strlen(c->text));
    if (room(w, n, old))
        w->len = tx_op_add_cmt(w->buf, w->len, w->cap, c);
}

static void put_anchor(Writer *w, const TxComment *c)
{
    if (room(w, (u16)(1 + gus_vlen(c->id) + gus_vlen(c->from) +
                      gus_vlen(c->to)), 8))
        w->len = tx_op_add_anchor(w->buf, w->len, w->cap, c->id, c->from,
                                  c->to);
}

/* Whether an end of a range, now at x, has to be told although no operation has
 * named it. Around it there may be new text, and where that is, text of the
 * base may have gone: then what is written deletes at this end, which each of
 * the operations may have done a little beside it. An end that grows (`grows`)
 * depends on the order in which the new text has come. */
static int unsure(TxMap *m, u32 x, int grows)
{
    TxPieces *l = &m->l;
    const TxPiece *p = l->p;
    u16 lo, hi;
    u32 a, b;

    tx_pieces_seek(l, x);
    lo = hi = l->i;
    if (l->at < x && p[lo].from != TX_NEW)
        return 0;
    while (lo > 0 && p[lo - 1].from == TX_NEW)
        lo--;
    while (hi < l->n && p[hi].from == TX_NEW)
        hi++;
    if (grows && hi > lo)
        return 1;
    a = lo > 0 ? p[lo - 1].from + p[lo - 1].n : 0;
    b = hi < l->n ? p[hi].from : m->base;
    return b > a;
}

static void put_cmts(Writer *w, TxMap *m, int which)
{
    TxComment c, none;
    const Id *p = m->ids, *const end = p + m->nid;
    int i, there;

    memset(&none, 0, sizeof none);
    for (i = 0; w->rc == GE_OK; i++) {
        there = tx_cmt_get(w->d, i, &c) == GE_OK;
        for (; p < end && (!there || p->id < c.id); p++) {
            none.id = p->id;
            if (p->old > 0 && (which & GONE))
                put_cmt(w, &none, (u16)(p->old - 1));
        }
        if (!there)
            break;
        if (p < end && p->id == c.id) {
            if (!(which & SET))
                ;
            else if (p->old > 0)
                put_cmt(w, &c, (u16)(p->old - 1));
            else if (!TX_REPLY(&c))
                put_anchor(w, &c);
            p++;
        } else if ((which & SET) && !TX_REPLY(&c) &&
                   (unsure(m, c.from, 0) ||
                    unsure(m, c.to, c.flags & TXC_INS))) {
            put_anchor(w, &c);
        }
    }
}

/* Whether the base may have had so much that what is new finds no room in one
 * operation with what goes: an operation counts as if nothing went. */
static int is_tight(const TxMap *m, const TxDoc *d)
{
    u16 i, props = 0, cmts = 0;

    for (i = 0; i < m->nkey; i++)
        props += tx_prop_get(d, m->keys[i]) == NULL;
    for (i = 0; i < m->nid; i++)
        cmts += m->ids[i].old > 0 && tx_cmt_find(d, m->ids[i].id) < 0;
    return props + tx_prop_count(d) > TX_PROPS_MAX ||
           cmts + tx_cmt_count(d) > TXC_MAX;
}

int tx_map_write(TxMap *m, const TxDoc *d, u8 *buf, u16 cap, TxEmit emit,
                 void *ctx)
{
    Writer w;
    int which = GONE | SET;

    if (m->rc != GE_OK)
        return m->rc;
    if (tx_len(d->text) != m->len)
        return GE_RANGE;
    memset(&w, 0, sizeof w);
    w.d = d;
    w.emit = emit;
    w.ctx = ctx;
    w.buf = buf;
    w.cap = (u16)GUS_MIN(cap, TX_OP_MAX);
    put_text(&w, m);
    w.pos = w.gap = 0;          /* the rest does not stand at a place */
    if (is_tight(m, d)) {
        put_props(&w, m, GONE);
        put_cmts(&w, m, GONE);
        flush(&w);
        which = SET;
    }
    put_props(&w, m, which);
    put_cmts(&w, m, which);
    flush(&w);
    return w.rc;
}
