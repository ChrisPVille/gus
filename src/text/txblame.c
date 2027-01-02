/* txblame.c -- who wrote what (SY-6): follows the operations between an earlier
 * version of a text and the text as it is, and says for each difference between
 * the two who made it and when. */
#include "tx_int.h"
#include "guscore.h"
#include "gusmem.h"
#include <string.h>

#define FIRST 32                /* room for so many at first */

struct TxBlame {
    TxPieces now;               /* the text as it is; tag: who put it in */
    TxPieces gone;              /* deleted pieces of the old one, ascending; tag:
                                 * who took them out */
    /* while the differences are gone through: */
    const TxHunk *h, *hend;
    u32 shift;                  /* characters inserted by those before h */
    u16 g;                      /* the next one of `gone` */
    const TxWho *who;
    u16 whos;
    TxWho other;
};

/* ================= pieces ================= */

static int room(TxPieces *l, u16 more)
{
    TxPiece *p;
    u16 cap;

    if (l->n + more <= l->cap)
        return GE_OK;
    cap = (u16)(l->cap ? l->cap * 2 : FIRST);
    if (cap > TX_PIECES)
        return GE_TOOBIG;
    p = (TxPiece *)mem_palloc((u16)(cap * sizeof *p));
    if (p == NULL)
        return GE_NOMEM;
    if (l->n)
        memcpy(p, l->p, (u16)(l->n * sizeof *p));
    mem_pfree(l->p);
    l->p = p;
    l->cap = cap;
    return GE_OK;
}

/* Makes room for one piece before piece i. */
static void open_up(TxPieces *l, u16 i)
{
    memmove(l->p + i + 1, l->p + i, (u16)((l->n - i) * sizeof *l->p));
    l->n++;
}

int tx_pieces_begin(TxPieces *l, u32 len)
{
    int rc = room(l, 1);

    if (rc == GE_OK && len > 0) {
        memset(l->p, 0, sizeof *l->p);
        l->p[0].n = len;
        l->n = 1;
    }
    return rc;
}

void tx_pieces_take(TxPieces *l, u16 i, u16 k)
{
    l->n = (u16)(l->n - k);
    memmove(l->p + i, l->p + i + k, (u16)((l->n - i) * sizeof *l->p));
}

void tx_pieces_seek(TxPieces *l, u32 pos)
{
    while (l->at > pos)
        l->at -= l->p[--l->i].n;
    while (l->i < l->n && l->at + l->p[l->i].n <= pos)
        l->at += l->p[l->i++].n;
}

int tx_pieces_split(TxPieces *l, u32 pos)
{
    TxPiece *p;
    u32 k;
    int rc;

    tx_pieces_seek(l, pos);
    if (l->at == pos)
        return GE_OK;
    if (l->i == l->n)
        return GE_RANGE;        /* behind the end: not of this text */
    rc = room(l, 1);
    if (rc != GE_OK)
        return rc;
    open_up(l, l->i);
    p = l->p + l->i;
    p[0] = p[1];
    k = pos - l->at;
    p[1].n -= k;
    if (p[1].from != TX_NEW)
        p[1].from += k;
    p[0].n = k;
    l->i++;
    l->at = pos;
    return GE_OK;
}

int tx_pieces_insert(TxPieces *l, u32 pos, u32 n, u16 tag)
{
    TxPiece *p;
    int rc = tx_pieces_split(l, pos);

    if (rc != GE_OK)
        return rc;
    p = l->p + l->i;
    if (l->i > 0 && p[-1].from == TX_NEW && p[-1].tag == tag) {
        p[-1].n += n;
        l->at += n;
        return GE_OK;
    }
    rc = room(l, 1);
    if (rc != GE_OK)
        return rc;
    open_up(l, l->i);
    p = l->p + l->i;
    p->n = n;
    p->from = TX_NEW;
    p->tag = tag;
    p->marks = 0;
    return GE_OK;
}

int tx_pieces_range(TxPieces *l, u32 pos, u32 n, u16 *k)
{
    int rc = tx_pieces_split(l, pos + n);
    u16 i;

    if (rc == GE_OK)
        rc = tx_pieces_split(l, pos);
    if (rc != GE_OK)
        return rc;
    for (i = l->i; n > 0; i++) {
        if (i >= l->n || l->p[i].n > n)
            return GE_RANGE;
        n -= l->p[i].n;
    }
    *k = (u16)(i - l->i);
    return GE_OK;
}

u32 tx_pieces_len(const TxPieces *l)
{
    u32 n = 0;
    u16 i;

    for (i = 0; i < l->n; i++)
        n += l->p[i].n;
    return n;
}

/* ================= following the operations ================= */

int tx_blame_new(TxBlame **out, u32 len)
{
    TxBlame *b = (TxBlame *)mem_pcalloc(sizeof *b);

    *out = b;
    return b != NULL ? tx_pieces_begin(&b->now, len) : GE_NOMEM;
}

void tx_blame_free(TxBlame *b)
{
    if (b != NULL) {
        mem_pfree(b->now.p);
        mem_pfree(b->gone.p);
    }
    mem_pfree(b);
}

/* Notes that a piece of the old text has gone. */
static int note_gone(TxBlame *b, const TxPiece *old, u16 who)
{
    TxPieces *l = &b->gone;
    u16 lo = 0, hi = l->n, mid;
    TxPiece *p;
    int rc;

    while (lo < hi) {
        mid = (u16)((lo + hi) / 2);
        if (l->p[mid].from < old->from)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    p = l->p + lo;
    if (lo > 0 && p[-1].tag == who && p[-1].from + p[-1].n == old->from) {
        p[-1].n += old->n;
        return GE_OK;
    }
    if (lo < l->n && p->tag == who && old->from + old->n == p->from) {
        p->from = old->from;
        p->n += old->n;
        return GE_OK;
    }
    rc = room(l, 1);
    if (rc != GE_OK)
        return rc;
    open_up(l, lo);
    l->p[lo] = *old;
    l->p[lo].tag = who;
    return GE_OK;
}

static int deleted(TxBlame *b, u32 pos, u32 n, u16 who)
{
    u16 first, k = 0, i;
    int rc = tx_pieces_range(&b->now, pos, n, &k);

    first = b->now.i;
    for (i = first; rc == GE_OK && i < first + k; i++)
        if (b->now.p[i].from != TX_NEW)
            rc = note_gone(b, &b->now.p[i], who);
    if (rc == GE_OK)
        tx_pieces_take(&b->now, first, k);
    return rc;
}

int tx_blame_op(TxBlame *b, const u8 *op, u16 n, u16 who)
{
    TxScan s;
    TxComp c;
    u32 pos = 0;
    int more, rc = GE_OK;

    s.p = op;
    s.end = op + n;
    while (rc == GE_OK && (more = tx_comp_next(&s, &c)) != 0) {
        if (more < 0)
            return more;
        if (c.kind == TXO_INSERT) {
            rc = tx_pieces_insert(&b->now, pos, c.n, who);
            pos += c.n;
        } else if (c.kind == TXO_DELETE) {
            rc = deleted(b, pos, c.n, who);
        } else if (c.kind == TXO_RETAIN || c.kind == TXO_ATTR ||
                   c.kind == TXO_PATTR) {
            pos += c.n;
        }
    }
    return rc;
}

/* ================= the differences ================= */

/* Goes on to the piece with position pos, which never gets smaller. 0: there
 * is none; else *left is how much of it is left. */
static int now_at(TxBlame *b, u32 pos, u32 *left)
{
    tx_pieces_seek(&b->now, pos);
    if (b->now.i == b->now.n)
        return 0;
    *left = b->now.at + b->now.p[b->now.i].n - pos;
    return 1;
}

/* Whoever made the first change within the difference h: for what it has more
 * than was typed, such as the rest of a word. */
static const TxWho *who_of(const TxBlame *b)
{
    const TxHunk *h = b->h;
    const TxPiece *p;
    u32 at = b->now.at;
    u16 i, best = b->whos;

    for (i = b->now.i; i > 0 && at > h->b; )
        at -= b->now.p[--i].n;
    for (; i < b->now.n && at < h->b + h->bn; at += b->now.p[i++].n)
        if (b->now.p[i].from == TX_NEW && at + b->now.p[i].n > h->b) {
            best = b->now.p[i].tag;
            break;
        }
    for (i = b->g; i > 0 && b->gone.p[i - 1].from + b->gone.p[i - 1].n >
         h->a; )
        i--;
    for (; best == b->whos && i < b->gone.n; i++) {
        p = b->gone.p + i;
        if (p->from >= h->a + h->an)
            break;
        if (p->from + p->n > h->a)
            best = p->tag;
    }
    return best < b->whos ? &b->who[best] : &b->other;
}

/* Who made the change at pos of the marked text, and how many of the n
 * characters from there on. pos never gets smaller. */
static u16 origin(void *ctx, u32 pos, u16 n, const TxWho **who)
{
    TxBlame *b = (TxBlame *)ctx;
    const TxPiece *p;
    u32 r, left;

    for (; b->h < b->hend &&
           pos >= b->h->a + b->shift + b->h->an + b->h->bn; b->h++)
        b->shift += b->h->bn;
    *who = &b->other;
    if (b->h == b->hend || pos < b->h->a + b->shift)
        return n;               /* marked before: not of a difference */
    r = pos - b->h->a - b->shift;
    if (r < b->h->an) {
        left = b->h->an - r;
        n = (u16)GUS_MIN(n, left);
        r += b->h->a;
        while (b->g < b->gone.n &&
               b->gone.p[b->g].from + b->gone.p[b->g].n <= r)
            b->g++;
        p = b->gone.p + b->g;
        if (b->g < b->gone.n && p->from <= r) {
            left = p->from + p->n - r;
            if (p->tag < b->whos)
                *who = &b->who[p->tag];
        } else {
            left = b->g < b->gone.n ? p->from - r : n;
            *who = who_of(b);
        }
    } else {
        r -= b->h->an;
        n = (u16)GUS_MIN(n, b->h->bn - r);
        if (!now_at(b, b->h->b + r, &left))
            return n;
        p = b->now.p + b->now.i;
        *who = p->from == TX_NEW && p->tag < b->whos ? &b->who[p->tag]
                                                  : who_of(b);
    }
    return (u16)GUS_MIN(n, left);
}

int tx_blame_adopt(TxBlame *b, TxDoc *marked, const TxHunk *h, u16 n,
                   const TxWho *who, u16 whos, const TxWho *other)
{
    b->h = h;
    b->hend = h + n;
    b->shift = 0;
    b->who = who;
    b->whos = whos;
    b->other = *other;
    b->g = b->now.i = 0;
    b->now.at = 0;
    return tx_sug_adopt_by(marked, origin, b);
}

u32 tx_blame_len(const TxBlame *b)
{
    return tx_pieces_len(&b->now);
}
