/* txblame.c -- who wrote what (SY-6): follows the operations between an earlier
 * version of a text and the text as it is, and says for each difference between
 * the two who made it and when. */
#include "tx_int.h"
#include "guscore.h"
#include "gusmem.h"
#include <string.h>

#define SEGS 2048               /* pieces, at most */
#define FIRST 32                /* room for so many at first */
#define NEW 0xFFFFFFFFUL

typedef struct Piece {
    u32 n;                      /* characters */
    u32 from;                   /* place in the old text, or NEW */
    u16 who;                    /* NEW, or deleted: by whom */
} Piece;

typedef struct List {
    Piece *p;
    u16 n, cap;
} List;

struct TxBlame {
    List now;                   /* the text as it is, from the front */
    List gone;                  /* deleted pieces of the old one, ascending */
    u16 i;                      /* a piece of `now`, */
    u32 at;                     /* and where it starts */
    /* while the differences are gone through: */
    const TxHunk *h, *hend;
    u32 shift;                  /* characters inserted by those before h */
    u16 g;                      /* the next one of `gone` */
    const TxWho *who;
    u16 whos;
    TxWho other;
};

static int room(List *l, u16 more)
{
    Piece *p;
    u16 cap;

    if (l->n + more <= l->cap)
        return GE_OK;
    cap = (u16)(l->cap ? l->cap * 2 : FIRST);
    if (cap > SEGS)
        return GE_TOOBIG;
    p = (Piece *)mem_palloc((u16)(cap * sizeof *p));
    if (p == NULL)
        return GE_NOMEM;
    if (l->n)
        memcpy(p, l->p, (u16)(l->n * sizeof *p));
    mem_pfree(l->p);
    l->p = p;
    l->cap = cap;
    return GE_OK;
}

/* Makes room for k pieces before piece i. */
static void open_up(List *l, u16 i, u16 k)
{
    memmove(l->p + i + k, l->p + i, (u16)((l->n - i) * sizeof *l->p));
    l->n = (u16)(l->n + k);
}

static void take_out(List *l, u16 i, u16 k)
{
    l->n = (u16)(l->n - k);
    memmove(l->p + i, l->p + i + k, (u16)((l->n - i) * sizeof *l->p));
}

int tx_blame_new(TxBlame **out, u32 len)
{
    TxBlame *b = (TxBlame *)mem_pcalloc(sizeof *b);
    int rc = b != NULL ? room(&b->now, 1) : GE_NOMEM;

    *out = b;
    if (rc == GE_OK && len > 0) {
        b->now.p[0].n = len;
        b->now.p[0].from = 0;
        b->now.p[0].who = 0;
        b->now.n = 1;
    }
    return rc;
}

void tx_blame_free(TxBlame *b)
{
    if (b != NULL) {
        mem_pfree(b->now.p);
        mem_pfree(b->gone.p);
    }
    mem_pfree(b);
}

/* Makes a piece begin at pos, and b->i that piece, or the end. */
static int split(TxBlame *b, u32 pos)
{
    Piece *p;
    u32 k;
    int rc;

    while (b->at > pos)
        b->at -= b->now.p[--b->i].n;
    while (b->i < b->now.n && b->at + b->now.p[b->i].n <= pos)
        b->at += b->now.p[b->i++].n;
    if (b->at == pos)
        return GE_OK;
    if (b->i == b->now.n)
        return GE_RANGE;        /* behind the end: not of this text */
    rc = room(&b->now, 1);
    if (rc != GE_OK)
        return rc;
    open_up(&b->now, b->i, 1);
    p = b->now.p + b->i;
    k = pos - b->at;
    p[1].n -= k;
    if (p[1].from != NEW)
        p[1].from += k;
    p[0].n = k;
    b->i++;
    b->at = pos;
    return GE_OK;
}

static int inserted(TxBlame *b, u32 pos, u32 n, u16 who)
{
    Piece *p;
    int rc = split(b, pos);

    if (rc != GE_OK)
        return rc;
    p = b->now.p + b->i;
    if (b->i > 0 && p[-1].from == NEW && p[-1].who == who) {
        p[-1].n += n;
        b->at += n;
        return GE_OK;
    }
    rc = room(&b->now, 1);
    if (rc != GE_OK)
        return rc;
    open_up(&b->now, b->i, 1);
    p = b->now.p + b->i;
    p->n = n;
    p->from = NEW;
    p->who = who;
    return GE_OK;
}

/* Notes that a piece of the old text has gone. */
static int note_gone(TxBlame *b, const Piece *old, u16 who)
{
    List *l = &b->gone;
    u16 lo = 0, hi = l->n, mid;
    Piece *p;
    int rc;

    while (lo < hi) {
        mid = (u16)((lo + hi) / 2);
        if (l->p[mid].from < old->from)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    p = l->p + lo;
    if (lo > 0 && p[-1].who == who && p[-1].from + p[-1].n == old->from) {
        p[-1].n += old->n;
        return GE_OK;
    }
    if (lo < l->n && p->who == who && old->from + old->n == p->from) {
        p->from = old->from;
        p->n += old->n;
        return GE_OK;
    }
    rc = room(l, 1);
    if (rc != GE_OK)
        return rc;
    open_up(l, lo, 1);
    l->p[lo] = *old;
    l->p[lo].who = who;
    return GE_OK;
}

static int deleted(TxBlame *b, u32 pos, u32 n, u16 who)
{
    u16 first, k;
    int rc = split(b, pos + n);

    if (rc == GE_OK)
        rc = split(b, pos);
    first = b->i;
    for (k = 0; rc == GE_OK && n > 0; k++) {
        const Piece *p = b->now.p + first + k;

        if (first + k >= b->now.n || p->n > n)
            return GE_RANGE;
        n -= p->n;
        if (p->from != NEW)
            rc = note_gone(b, p, who);
    }
    if (rc == GE_OK && k > 0)
        take_out(&b->now, first, k);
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
            rc = inserted(b, pos, c.n, who);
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
    while (b->i < b->now.n && b->at + b->now.p[b->i].n <= pos)
        b->at += b->now.p[b->i++].n;
    if (b->i == b->now.n)
        return 0;
    *left = b->at + b->now.p[b->i].n - pos;
    return 1;
}

/* Whoever made the first change within the difference h: for what it has more
 * than was typed, such as the rest of a word. */
static const TxWho *who_of(const TxBlame *b)
{
    const TxHunk *h = b->h;
    const Piece *p;
    u32 at = b->at;
    u16 i, best = b->whos;

    for (i = b->i; i > 0 && at > h->b; )
        at -= b->now.p[--i].n;
    for (; i < b->now.n && at < h->b + h->bn; at += b->now.p[i++].n)
        if (b->now.p[i].from == NEW && at + b->now.p[i].n > h->b) {
            best = b->now.p[i].who;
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
            best = p->who;
    }
    return best < b->whos ? &b->who[best] : &b->other;
}

/* Who made the change at pos of the marked text, and how many of the n
 * characters from there on. pos never gets smaller. */
static u16 origin(void *ctx, u32 pos, u16 n, const TxWho **who)
{
    TxBlame *b = (TxBlame *)ctx;
    const Piece *p;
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
            if (p->who < b->whos)
                *who = &b->who[p->who];
        } else {
            left = b->g < b->gone.n ? p->from - r : n;
            *who = who_of(b);
        }
    } else {
        r -= b->h->an;
        n = (u16)GUS_MIN(n, b->h->bn - r);
        if (!now_at(b, b->h->b + r, &left))
            return n;
        p = b->now.p + b->i;
        *who = p->from == NEW && p->who < b->whos ? &b->who[p->who]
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
    b->i = b->g = 0;
    b->at = 0;
    return tx_sug_adopt_by(marked, origin, b);
}

u32 tx_blame_len(const TxBlame *b)
{
    u32 n = 0;
    u16 i;

    for (i = 0; i < b->now.n; i++)
        n += b->now.p[i].n;
    return n;
}
