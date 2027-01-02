/* txcmt.c -- comments on ranges of a text (WR-13, SY-7).
 *
 * They lie beside the text, sorted by number: the text itself is not changed
 * by them. A comment that is no reply has an anchor, two positions that are
 * moved with every operation. What a deletion does to an anchor cannot be
 * undone by moving it back, so the full form of an operation that deletes
 * text at an anchor also records the anchor (record_anchors in txop.c).
 * Suggestions (txsug.c) are in the same table: only here it matters that the
 * range of an insertion grows with what is typed at its end. */
#include "tx_int.h"
#include "guscore.h"
#include <string.h>

#define GROW 8
#define NEIGHBOURS 12       /* that are asked for a body like the own */
#define SHARED_TEXT 24
#define AROUND 500          /* characters listed around those asked for */

/* Where a position of an anchor is now. */
#define NOW(t, x) ((x) > (t)->lo ? (x) + (t)->add : (x))

int tx_cmt_count(const TxDoc *d)
{
    const TxCmts *t = TX_IMPL(d)->cmts;

    return t != NULL ? (int)t->n : 0;
}

int tx_cmt_find(const TxDoc *d, u16 id)
{
    const TxCmts *t = TX_IMPL(d)->cmts;
    u16 lo = 0, hi, i;

    if (t == NULL)
        return -1;
    for (hi = t->n; lo < hi; ) {
        i = (u16)((lo + hi) / 2);
        if (t->c[i].id < id)
            lo = (u16)(i + 1);
        else
            hi = i;
    }
    return lo < t->n && t->c[lo].id == id ? (int)lo : -1;
}

int tx_cmt_get(const TxDoc *d, int i, TxComment *out)
{
    const TxCmts *t = TX_IMPL(d)->cmts;
    const TxCmt *c, *at;
    int up;

    if (i < 0 || i >= tx_cmt_count(d))
        return GE_NOTFOUND;
    c = at = &t->c[i];
    if (TX_REPLY(c) && (up = tx_cmt_find(d, c->parent)) >= 0)
        at = &t->c[up];
    out->id = c->id;
    out->parent = c->parent;
    out->flags = c->flags;
    out->time = c->time;
    out->from = NOW(t, at->from);
    out->to = NOW(t, at->to);
    /* A reply whose comment is gone: nobody has moved the numbers it has as
     * they should be, and they can be behind every text. */
    if (TX_REPLY(at))
        out->from = out->to = 0;
    out->author = c->body->s;
    out->text = c->body->s + strlen(c->body->s) + 1;
    return GE_OK;
}

int tx_cmt_range(const TxDoc *d, int i, u32 *from, u32 *to)
{
    const TxCmts *t = TX_IMPL(d)->cmts;
    const TxCmt *c = &t->c[i];

    *from = NOW(t, c->from);
    *to = NOW(t, c->to);
    return c->parent == 0 && !(c->flags & (TXC_DONE | TXC_SUG));
}

/* Lists the comments around [from, to); without the list if they are many. */
static void list_near(TxCmts *t, u32 from, u32 to)
{
    const TxCmt *x;
    u16 i;

    /* The gap stays: the next character typed needs it. */
    t->w0 = from > AROUND ? from - AROUND : 0;
    t->w1 = to + AROUND;
    t->nhit = 0;
    for (i = 0, x = t->c; i < t->n; i++, x++) {
        if (NOW(t, x->from) >= t->w1 || NOW(t, x->to) < t->w0 ||
            TX_REPLY(x) || (x->flags & TXC_DONE))
            continue;
        if (t->nhit == TX_NEAR) {
            t->w1 = 0;
            return;
        }
        t->hit[t->nhit++] = i;
    }
}

/* tx_cmt_near, or tx_sug_near if sug is TXC_SUG and not 0. */
static int near_one(const TxDoc *d, u32 from, u32 to, int *i, u32 *a, u32 *b,
                    u8 sug)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    const TxCmt *x;
    const u16 *hit;
    int k = *i, n;
    u32 p;

    if (t == NULL || t->n == 0)
        return -1;
    if (k == 0 && (from < t->w0 || to > t->w1))
        list_near(t, from, to);
    hit = t->w1 > 0 ? t->hit : NULL;
    n = hit != NULL ? (int)t->nhit : (int)t->n;
    for (; k < n; k++) {
        x = &t->c[hit != NULL ? (int)hit[k] : k];
        p = x->from;
        p = NOW(t, p);
        if (p >= to)
            continue;
        *a = p;
        p = x->to;
        p = NOW(t, p);
        if (p <= from || (x->flags & TXC_DONE) || TX_REPLY(x) ||
            ((x->flags & TXC_SUG) != 0) != (sug != 0))
            continue;
        *b = p;
        *i = k + 1;
        return (int)(x - t->c);
    }
    *i = n;
    return -1;
}

int tx_cmt_next(const TxDoc *d, u32 pos, int back, u32 *at)
{
    const TxCmts *t = TX_IMPL(d)->cmts;
    const TxCmt *x, *end;
    u32 a;
    int found = 0;

    if (t == NULL)
        return 0;
    for (x = t->c, end = x + t->n; x < end; x++) {
        a = NOW(t, x->from);
        if (back ? a >= pos || (found && a <= *at)
                 : a <= pos || (found && a >= *at))
            continue;
        if ((x->flags & TXC_SUG)
            ? x->from == x->to || (x->parent != 0 &&
                                   tx_cmt_find(d, x->parent) >= 0)
            : x->parent != 0 || (x->flags & TXC_DONE) != 0)
            continue;
        *at = a;
        found = 1;
    }
    return found;
}

int tx_cmt_near(const TxDoc *d, u32 from, u32 to, int *i, u32 *a, u32 *b)
{
    const TxCmts *t = TX_IMPL(d)->cmts;

    if (t == NULL || t->n == t->nsug)
        return -1;
    return near_one(d, from, to, i, a, b, 0);
}

int tx_sug_count(const TxDoc *d)
{
    const TxCmts *t = TX_IMPL(d)->cmts;

    return t != NULL ? (int)t->nsug : 0;
}

int tx_sug_near(const TxDoc *d, u32 from, u32 to, int *i, u32 *a, u32 *b)
{
    int k;

    if (tx_sug_count(d) == 0)
        return -1;
    do
        k = near_one(d, from, to, i, a, b, TXC_SUG);
    while (k >= 0 && *a == *b);
    return k;
}

u16 tx_cmt_new_id(const TxDoc *d)
{
    const TxCmts *t = TX_IMPL(d)->cmts;
    TxImpl *const m = TX_IMPL(d);
    u16 id = 1, i;

    if (m->granted) {
        for (; m->ngrants > 0; m->ngrants--) {
            if (m->grant[0].n > 0) {
                m->grant[0].n--;
                return m->grant[0].at++;
            }
            for (i = 1; i < m->ngrants; i++)
                m->grant[i - 1] = m->grant[i];
        }
        return 0;
    }
    if (t == NULL || t->n == 0)
        return 1;
    if (t->c[t->n - 1].id < 0xFFFF)
        return (u16)(t->c[t->n - 1].id + 1);
    for (i = 0; i < t->n && t->c[i].id == id; i++)
        id++;
    return id;
}

void tx_cmt_grant_only(TxDoc *d, int on)
{
    TX_IMPL(d)->granted = (u8)(on != 0);
    TX_IMPL(d)->ngrants = 0;
}

int tx_cmt_grant(TxDoc *d, u16 first, u16 n)
{
    TxImpl *const m = TX_IMPL(d);

    if (first == 0 || n == 0 || (u32)first + n > 0x10000UL)
        return GE_RANGE;
    if (m->ngrants == TX_GRANTS)
        return GE_TOOBIG;
    m->grant[m->ngrants].at = first;
    m->grant[m->ngrants++].n = n;
    m->granted = 1;
    return GE_OK;
}

void tx_cmt_grant_used(TxDoc *d, u16 id)
{
    TxImpl *m = TX_IMPL(d);
    u16 i, k;

    for (i = 0; i < m->ngrants; i++) {
        k = (u16)(id - m->grant[i].at);
        if (id >= m->grant[i].at && k < m->grant[i].n) {
            m->grant[i].at = (u16)(id + 1);
            m->grant[i].n = (u16)(m->grant[i].n - k - 1);
        }
    }
}

u16 tx_cmt_grant_left(const TxDoc *d)
{
    const TxImpl *const m = TX_IMPL(d);
    u32 n = 0;
    u8 i;

    for (i = 0; i < m->ngrants; i++)
        n += m->grant[i].n;
    return (u16)GUS_MIN(n, 0xFFFF);
}

/* ---- the encoded comment ---- */

/* Text without NUL and CR, on one line if it is a name. */
static int chars_ok(const u8 *p, u16 n, int name)
{
    for (; n > 0; n--, p++)
        if (*p == 0 || *p == '\r' || (name && *p < ' '))
            return 0;
    return 1;
}

int tx_cmt_decode(const u8 *p, u16 n, TxCmt *c, const u8 **author, u16 *na,
                  const u8 **text, u16 *nt)
{
    TxScan s;
    u32 v[5], len;
    u16 i;

    s.p = p;
    s.end = p + n;
    for (i = 0; i < 5; i++)
        if (!tx_scan_num(&s, &v[i], i == 4 ? 0xFFFFFFFFUL
                         : i == 3 ? 255UL : i == 2 ? 0xFFFFUL : TX_MAX_LEN))
            return 0;
    if (!tx_scan_num(&s, &len, TXC_AUTHOR_MAX) || len > (u32)(s.end - s.p))
        return 0;
    *author = s.p;
    *na = (u16)len;
    s.p += *na;
    if (!tx_scan_num(&s, &len, TXC_TEXT_MAX) || len != (u32)(s.end - s.p))
        return 0;
    *text = s.p;
    *nt = (u16)len;
    c->from = v[0];
    c->to = v[1];
    c->parent = (u16)v[2];
    c->flags = (u8)v[3];
    c->time = v[4];
    return v[0] <= v[1] && chars_ok(*author, *na, 1) &&
           chars_ok(*text, *nt, 0);
}

int tx_cmt_ok(const u8 *p, u16 n)
{
    TxCmt c;
    const u8 *a, *t;
    u16 na, nt;

    return n == 0 || tx_cmt_decode(p, n, &c, &a, &na, &t, &nt);
}

/* ---- the table ---- */

/* Makes room for `more` further comments. */
static int room(TxDoc *d, u16 more)
{
    TxCmts *old = TX_IMPL(d)->cmts, *t;
    u16 n = old != NULL ? old->n : 0, cap;

    if (more > TXC_MAX - n)
        return GE_TOOBIG;
    if (old != NULL && n + more <= old->cap)
        return GE_OK;
    cap = (u16)GUS_MIN(n + more + GUS_MAX(n / 2, GROW), TXC_MAX);
    t = (TxCmts *)mem_palloc((u16)(sizeof(TxCmts) +
                                   cap * (sizeof(TxCmt) + 2 * sizeof(u16))));
    if (t == NULL)
        return GE_NOMEM;
    memset(t, 0, sizeof(TxCmts));
    if (n > 0)
        tx_cmts_settle(old);
    if (n > 0)
        memcpy(t->c, old->c, n * sizeof(TxCmt));
    t->n = n;
    t->nsug = old != NULL ? old->nsug : 0;
    t->cap = cap;
    mem_pfree(old);
    TX_IMPL(d)->cmts = t;
    return GE_OK;
}

/* The place for a comment; there is room if it is a new one. */
static TxCmt *place(TxCmts *t, u16 id)
{
    u16 i = t->n, lo = 0, k;

    if (i > 0 && t->c[i - 1].id > id)
        while (lo < i) {
            k = (u16)((lo + i) / 2);
            if (t->c[k].id > id)
                i = k;
            else
                lo = (u16)(k + 1);
        }
    if (i > 0 && t->c[i - 1].id == id)
        return &t->c[i - 1];
    memmove(&t->c[i + 1], &t->c[i], (u16)((t->n - i) * sizeof(TxCmt)));
    t->n++;
    memset(&t->c[i], 0, sizeof(TxCmt));
    t->c[i].id = id;
    return &t->c[i];
}

static void drop_body(TxBody *b)
{
    if (b != NULL && --b->refs == 0)
        mem_pfree(b);
}

static TxBody dead;             /* that of a record about to go */

/* A body like b that a neighbour of number i has, which x can use as well:
 * suggestions have few authors and hardly any text. Many small blocks would
 * make every search for free memory slow. */
static TxBody *shared_body(const TxCmts *t, u16 i, const char *author,
                           const char *text)
{
    const u16 na = (u16)(strlen(author) + 1);
    TxBody *b;
    u16 k;

    if (strlen(text) > SHARED_TEXT)
        return NULL;
    for (k = 1; k <= NEIGHBOURS && k <= i; k++) {
        b = t->c[i - k].body;
        if (b != NULL && b != &dead && b->refs < 0xFFFF &&
            b->s[0] == author[0] &&
            strcmp(b->s, author) == 0 && strcmp(b->s + na, text) == 0)
            return b;
    }
    return NULL;
}

static void take_out(TxCmts *t, u16 i)
{
    drop_body(t->c[i].body);
    if (t->c[i].flags & TXC_SUG)
        t->nsug--;
    t->n--;
    memmove(&t->c[i], &t->c[i + 1], (u16)((t->n - i) * sizeof(TxCmt)));
}

static TxBody *new_body(const u8 *author, u16 na, const u8 *text, u16 nt)
{
    TxBody *b = (TxBody *)mem_palloc((u16)(sizeof(TxBody) + na + nt + 1));

    if (b == NULL)
        return NULL;
    b->next = NULL;
    b->refs = 1;
    memcpy(b->s, author, na);
    b->s[na] = '\0';
    memcpy(b->s + na + 1, text, nt);
    b->s[na + 1 + nt] = '\0';
    return b;
}

void tx_cmts_free(TxDoc *d)
{
    TxCmts *t = TX_IMPL(d)->cmts;

    if (t == NULL)
        return;
    while (t->n > 0)
        take_out(t, (u16)(t->n - 1));
    mem_pfree(t);
    TX_IMPL(d)->cmts = NULL;
}

static TxBody *body_like(const TxBody *b)
{
    const u16 na = (u16)strlen(b->s);
    const char *text = b->s + na + 1;

    return new_body((const u8 *)b->s, na, (const u8 *)text,
                    (u16)strlen(text));
}

int tx_cmts_copy(TxDoc *d, const TxDoc *from)
{
    TxCmts *t = TX_IMPL(from)->cmts, *to;
    const TxCmt *x, *end;
    TxCmt *y;
    int rc;

    if (t == NULL || t->nsug == 0)
        return GE_OK;
    tx_cmts_settle(t);
    rc = room(d, t->nsug);
    if (rc != GE_OK)
        return rc;
    to = TX_IMPL(d)->cmts;
    y = to->c;
    for (x = t->c, end = x + t->n; x < end; x++) {
        if (!(x->flags & TXC_SUG) || x->from == x->to)
            continue;
        *y = *x;
        /* The bodies are shared: nothing changes one. */
        if (x->body->refs == 0xFFFF)
            y->body = body_like(x->body);
        else
            x->body->refs++;
        if (y->body == NULL)
            return GE_NOMEM;
        y++;
        to->n++;
        to->nsug++;
    }
    return GE_OK;
}

/* ---- operations ---- */

void tx_cmts_drop(TxBody *list)
{
    TxBody *b;

    while ((b = list) != NULL) {
        list = b->next;
        mem_pfree(b);
    }
}

int tx_cmts_prepare(TxDoc *d, const u8 *op, u16 n, TxBody **list)
{
    TxScan s;
    TxComp c;
    TxCmt x;
    TxBody **last = list;
    const u8 *a, *t;
    u16 na, nt, more = 0;
    int rc = GE_OK;

    *list = NULL;
    s.p = op;
    s.end = op + n;
    while (rc == GE_OK && tx_comp_next(&s, &c) > 0) {
        if (c.kind != TXO_CMT || c.size == 0)
            continue;
        (void)tx_cmt_decode(c.data, c.size, &x, &a, &na, &t, &nt);
        *last = new_body(a, na, t, nt);
        if (*last == NULL) {
            rc = GE_NOMEM;
            break;
        }
        last = &(*last)->next;
        if (tx_cmt_find(d, c.attr) < 0)
            more++;
    }
    if (rc == GE_OK)
        rc = room(d, more);
    if (rc != GE_OK) {
        tx_cmts_drop(*list);
        *list = NULL;
    }
    return rc;
}

/* Moves one end of an anchor over a deletion of n characters at pos. */
u32 tx_cmt_moved(u32 x, u32 pos, u32 n)
{
    return x <= pos ? x : x - pos >= n ? x - n : pos;
}

/* Whether the range from .. to of something with these flags can grow at its
 * end. */
#define CAN_GROW(flags, from, to) (((flags) & TXC_INS) && (from) < (to))

/* Moves a range over an insertion of n characters at pos. What is inserted at
 * an end stays outside of the range, unless it `joins` a suggested one; an
 * empty range stays where it is. */
void tx_cmt_widen(u8 flags, u32 *from, u32 *to, u32 pos, u32 n, int joins)
{
    if (*to > pos || (*to == pos && joins && CAN_GROW(flags, *from, *to)))
        *to += n;
    if (*from >= pos)
        *from = GUS_MIN(*from + n, *to);
}

void tx_cmt_map(const u8 *op, u16 n, const TxCmt *x, u32 *from, u32 *to)
{
    TxScan s;
    TxComp c;
    u32 pos = 0;

    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0) {
        if (c.kind == TXO_INSERT && c.n > 0) {
            tx_cmt_widen(x->flags, from, to, pos, c.n, TX_JOINS(&c));
        } else if (c.kind == TXO_DELETE) {
            *from = tx_cmt_moved(*from, pos, c.n);
            *to = tx_cmt_moved(*to, pos, c.n);
        }
        if (c.kind != TXO_DELETE)
            pos += c.n;
    }
}

void tx_cmts_settle(TxCmts *t)
{
    TxCmt *x, *end = t->c + t->n;

    if (t->add != 0) {
        for (x = t->c; x < end; x++) {
            x->from = NOW(t, x->from);
            x->to = NOW(t, x->to);
        }
    }
    t->add = 0;
    t->lo = TX_FAR;
    t->hi = 0;
}

int tx_cmts_apart(const TxCmts *t, u32 pos, u32 n)
{
    return t->lo < pos && pos + n < t->hi + t->add;
}

/* Finds the gap around pos. The anchors are up to date. */
static void find_gap(TxCmts *t, u32 pos)
{
    const TxCmt *x, *end = t->c + t->n;
    u32 lo = 0, hi = TX_FAR;

    for (x = t->c; x < end; x++) {
        if (TX_REPLY(x))
            continue;           /* its own range counts for nothing */
        if (x->from < pos)
            lo = GUS_MAX(lo, x->from);
        else
            hi = GUS_MIN(hi, x->from);
        if (x->to < pos)
            lo = GUS_MAX(lo, x->to);
        else
            hi = GUS_MIN(hi, x->to);
    }
    if (hi <= lo)
        return;                 /* both at the start of the text */
    t->starts = t->grows = 1;
    for (x = t->c; x < end; x++) {
        if (x->to != hi || TX_REPLY(x))
            continue;
        t->starts = 0;
        if (!CAN_GROW(x->flags, x->from, x->to))
            t->grows = 0;
    }
    t->lo = lo;
    t->hi = hi;
}

/* Tries to move the anchors by changing `add` alone. */
static int in_gap(TxCmts *t, int kind, u32 pos, u32 n, int joins)
{
    u32 hi = t->hi + t->add;

    if (kind == TXO_INSERT) {
        if (t->lo >= pos || pos > hi ||
            (pos == hi && !t->starts && !(joins && t->grows)))
            return 0;
        t->add += n;
        if (pos <= t->w1 && t->w1 > 0)
            t->w1 += n;
        if (pos < t->w0)
            t->w0 += n;
        return 1;
    }
    if (t->lo > pos || pos + n > hi)
        return 0;
    t->add -= n;
    if (pos + n <= t->w0) {
        t->w0 -= n;
        t->w1 -= n;
    } else if (pos < t->w1) {
        if (pos < t->w0 || pos + n > t->w1)
            t->w1 = 0;
        else
            t->w1 -= n;
    }
    return 1;
}

/* ---- many changes at once ----
 * An operation can change the text in many places. The table is gone through
 * once for up to SITES of them, not once for each. */
#ifdef GUS_DOS
#define SITES 8                 /* these stay in memory */
#else
#define SITES 24
#endif

typedef struct Site {           /* text put in or taken out */
    u32 pos, end;               /* the same if it is put in; positions before
                                 * any of those listed */
    u32 n;
    u32 before;                 /* what those in front of it add to the length,
                                 * modulo 2^32 */
    u8 kind;                    /* TXO_INSERT or TXO_DELETE */
    u8 joins;                   /* TX_JOINS, or as mark_ends() has it */
} Site;

typedef struct Sites {
    TxScan s;                   /* the components still to come, */
    u32 at;                     /* and where they are */
    u32 grown;                  /* what those listed add */
    u16 n;
    Site site[SITES];
} Sites;

static Sites sl;

/* Lists the next of them; 0: there are none. */
static int more_sites(void)
{
    Site *x = sl.site;
    TxComp c;

    sl.grown = 0;
    sl.n = 0;
    while (sl.n < SITES && tx_comp_next(&sl.s, &c) > 0) {
        if (c.n == 0)
            continue;
        if (c.kind == TXO_INSERT || c.kind == TXO_DELETE) {
            x->pos = sl.at;
            x->end = c.kind == TXO_DELETE ? sl.at + c.n : sl.at;
            x->n = c.n;
            x->before = sl.grown;
            x->kind = c.kind;
            x->joins = (u8)(c.kind == TXO_INSERT && TX_JOINS(&c));
            sl.grown += c.kind == TXO_INSERT ? c.n : 0UL - c.n;
            sl.n++;
            x++;
        }
        if (c.kind != TXO_INSERT)
            sl.at += c.n;
    }
    return sl.n > 0;
}

/* The first site that does not end in front of pos, looked for from x on in
 * either direction: ranges near each other in the table are so in the text,
 * most often. One does. */
static const Site *site_near(const Site *x, u32 pos)
{
    while (x > sl.site && x[-1].end >= pos)
        x--;
    while (x->end < pos)
        x++;
    return x;
}

/* Moves all ranges over the sites listed. */
static void shift_all(TxCmts *t)
{
    const Site *const stop = sl.site + sl.n, *first = sl.site, *s;
    const u32 start = sl.site[0].pos, end = stop[-1].end;
    TxCmt *x, *last = t->c + t->n;
    u32 at;

    for (x = t->c; x < last; x++) {
        if (x->to < start)
            continue;
        if (x->from > end) {
            x->from += sl.grown;
            x->to += sl.grown;
            continue;
        }
        first = site_near(first, x->from);
        x->from += first->before;
        x->to += first->before;
        for (s = first; s < stop && (at = s->pos + s->before) <= x->to; s++) {
            if (s->kind == TXO_INSERT) {
                tx_cmt_widen(x->flags, &x->from, &x->to, at, s->n, s->joins);
            } else {
                x->from = tx_cmt_moved(x->from, at, s->n);
                x->to = tx_cmt_moved(x->to, at, s->n);
            }
        }
    }
}

/* Moves all anchors as tx_cmt_map does. This runs for every character typed
 * into a text with comments. Returns where the change was if there is but one
 * and it needs find_gap, or TX_FAR. */
static u32 shift(TxCmts *t, const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    const u8 *p;
    u32 pos = 0, at = TX_FAR;
    u16 sites = 0;

    s.p = op;
    s.end = op + n;
    for (p = op; tx_comp_next(&s, &c) > 0; p = s.p) {
        if ((c.kind == TXO_INSERT || c.kind == TXO_DELETE) &&
            !in_gap(t, c.kind, pos, c.n,
                    c.kind == TXO_INSERT && c.n > 0 && TX_JOINS(&c)))
            break;
        if (c.kind != TXO_DELETE)
            pos += c.n;
    }
    if (p == s.end)
        return at;
    tx_cmts_settle(t);
    t->w1 = 0;
    sl.s.p = p;
    sl.s.end = s.end;
    for (sl.at = pos; more_sites(); sl.at += sl.grown) {
        shift_all(t);
        sites = (u16)(sites + sl.n);
        at = sl.site[0].pos;
        if (sl.site[0].kind == TXO_INSERT)
            at += sl.site[0].n;
    }
    return sites == 1 ? at : TX_FAR;
}

/* Whether putting back what site x takes out would make the insertion that is
 * suggested up to there grow over it again: typing in suggest mode and taking
 * it back is not to become expensive. */
static int all_join(const TxStore *t, Site *x)
{
    u32 pos;
    u16 k, attr;

    if (x->joins != 2)
        return x->joins;
    x->joins = 0;
    if (x->n > 64)
        return 0;
    for (pos = x->pos; pos < x->end; pos += k) {
        k = tx_run(t, pos, NULL, (u16)(x->end - pos), &attr);
        if (!(attr & (tx_char(t, pos) == '\n' ? TXP_SUG_INS : TXA_SUG_INS)))
            return 0;
    }
    x->joins = 1;
    return 1;
}

/* Marks the ranges of which an end lies in or at what a listed site takes out.
 * text: leaves out those that find their end again; NULL: none. */
static int mark_ends(TxCmts *t, const TxStore *text)
{
    Site *const stop = sl.site + sl.n, *s;
    const Site *first = sl.site;
    const u32 start = sl.site[0].pos, end = stop[-1].end;
    TxCmt *x, *last = t->c + t->n;
    int any = 0;

    for (s = sl.site; s < stop; s++)
        s->joins = 2;                   /* not known */
    for (x = t->c; x < last; x++) {
        if (x->to < start || x->from > end || TX_REPLY(x))
            continue;
        first = site_near(first, x->from);
        for (s = sl.site + (first - sl.site); s < stop && s->pos <= x->to;
             s++) {
            if (s->kind != TXO_DELETE ||
                (x->from < s->pos && x->to > s->end) ||
                (text != NULL && (x->flags & TXC_INS) &&
                 x->from < s->pos && x->to == s->end && all_join(text, s)))
                continue;
            any = x->mark = 1;
            break;
        }
    }
    return any;
}

int tx_cmts_mark(const TxDoc *d, const u8 *op, u16 n)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    const TxStore *text = TX_IMPL(d)->shared ? NULL : d->text;
    TxScan s;
    TxComp c;
    Site x;
    const u8 *p;
    u32 pos = 0;
    int any = 0, i;

    s.p = op;
    s.end = op + n;
    for (p = op; tx_comp_next(&s, &c) > 0; p = s.p) {
        if (c.kind == TXO_DELETE && !tx_cmts_apart(t, pos, c.n)) {
            x.pos = pos;
            x.end = pos + c.n;
            x.n = c.n;
            x.joins = 2;
            /* What was typed last into an insertion comes back into it. */
            if (!(text != NULL && t->grows && t->lo < pos && x.end == t->hi + t->add &&
                  t->nsug > 0 && all_join(text, &x)))
                break;
        }
        if (c.kind != TXO_INSERT)
            pos += c.n;
    }
    if (p == s.end)
        return 0;
    tx_cmts_settle(t);
    sl.s.p = p;
    sl.s.end = s.end;
    for (sl.at = pos; more_sites(); )
        any |= mark_ends(t, text);
    /* Those the operation itself sets have their old place in it. */
    for (s.p = p; any && tx_comp_next(&s, &c) > 0; )
        if ((c.kind == TXO_CMT || c.kind == TXO_ANCHOR) &&
            (i = tx_cmt_find(d, c.attr)) >= 0)
            t->c[i].mark = 0;
    return any;
}

/* The position a range can reach: the final paragraph mark can only be in one
 * that is about paragraph marks. */
static u32 limit(const TxCmt *x, u32 len)
{
    return x->flags & TXC_FMT ? len : len - 1;
}

/* Makes places for the comments that the operation adds if they are more than
 * one: one by one each would move the others. */
static void open_places(TxDoc *d, const u8 *op, u16 n)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    u16 *id = (u16 *)(void *)&t->c[t->cap], k = 0, i;
    TxCmt *x, *to;
    TxScan s;
    TxComp c;

    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0) {
        if (c.kind != TXO_CMT || c.size == 0 || tx_cmt_find(d, c.attr) >= 0)
            continue;
        for (i = k; i > 0 && id[i - 1] > c.attr; i--)
            ;
        if (i > 0 && id[i - 1] == c.attr)
            continue;
        memmove(id + i + 1, id + i, (u16)((k - i) * sizeof *id));
        id[i] = c.attr;
        k++;
    }
    if (k < 2)
        return;
    x = t->c + t->n;
    t->n = (u16)(t->n + k);
    for (to = t->c + t->n; k > 0; ) {
        for (i = 0; x > t->c && x[-1].id > id[k - 1]; i++)
            x--;
        if (i > 0) {
            to -= i;
            memmove(to, x, (u16)(i * sizeof *x));
        }
        memset(--to, 0, sizeof *to);
        to->id = id[--k];
        to->body = &dead;
    }
}

/* The records that the operation itself sets or takes out. Not kept resident
 * on DOS: a character typed seldom does that. */
static void set_records(TxDoc *d, const u8 *op, u16 n, TxBody *list)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    const u32 len = tx_len(d->text);
    const u8 *a, *b;
    TxBody *body, *same;
    TxScan s;
    TxComp c;
    TxCmt *x, *y, *end, *from;
    u16 na, nt;
    int i, gone = 0;

    tx_cmts_settle(t);
    t->w1 = 0;
    open_places(d, op, n);
    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0) {
        i = c.kind == TXO_CMT || c.kind == TXO_ANCHOR
            ? tx_cmt_find(d, c.attr) : -1;
        if (c.kind == TXO_ANCHOR && i >= 0) {
            x = &t->c[i];
            x->from = c.at[0];
            x->to = c.at[1];
        } else if (c.kind == TXO_CMT && c.size > 0) {
            x = place(t, c.attr);
            if (x->body == &dead)
                x->body = NULL;
            else if (x->flags & TXC_SUG)
                t->nsug--;
            (void)tx_cmt_decode(c.data, c.size, x, &a, &na, &b, &nt);
            if (x->flags & TXC_SUG)
                t->nsug++;
            body = list;
            list = body->next;
            body->next = NULL;
            drop_body(x->body);
            x->body = NULL;
            same = shared_body(t, (u16)(x - t->c), body->s,
                               body->s + strlen(body->s) + 1);
            if (same != NULL) {
                same->refs++;
                drop_body(body);
                body = same;
            }
            x->body = body;
        } else {
            /* Many can go at once: the table closes up at the end. */
            if (c.kind == TXO_CMT && i >= 0 && t->c[i].body != &dead) {
                drop_body(t->c[i].body);
                t->c[i].body = &dead;
                if (t->c[i].flags & TXC_SUG)
                    t->nsug--;
                gone = 1;
            }
            continue;
        }
        x->to = GUS_MIN(x->to, limit(x, len));
        x->from = GUS_MIN(x->from, x->to);
    }
    for (x = y = t->c, end = x + t->n; gone && x < end; x++) {
        /* Those that stay move in as few pieces as they are in. */
        for (from = x; x < end && x->body != &dead; x++)
            ;
        if (y != from)
            memmove(y, from, (u16)((u8 *)x - (u8 *)from));
        y += x - from;
    }
    if (gone)
        t->n = (u16)(y - t->c);
}

int tx_has_high(const char *s)
{
    for (; *s; s++)
        if (*s & 0x80)
            return 1;
    return 0;
}

void tx_cmts_commit(TxDoc *d, const u8 *op, u16 n, int changes, TxBody *list)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    const TxBody *b;
    u32 at;

    if (t == NULL)
        return;
    at = shift(t, op, n);
    for (b = list; b != NULL && d->text->high == 0; b = b->next)
        d->text->high = (u8)(tx_has_high(b->s) ||
                             tx_has_high(b->s + strlen(b->s) + 1));
    if (changes)
        set_records(d, op, n, list);
    /* Most often more is typed there. */
    if (at != TX_FAR)
        find_gap(t, at);
}

/* ---- loading and saving ---- */

#define UNSET 0xFFFFFFFFUL

/* The comment `id`, made if there is none; NULL: no room for it, *rc says
 * why. */
static TxCmt *load_place(TxDoc *d, u16 id, int *rc)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    TxCmt *x;
    int i;

    /* Most often it is the last, or a new one behind it. */
    *rc = GE_OK;
    if (t != NULL && t->n > 0 && t->c[t->n - 1].id >= id) {
        i = t->c[t->n - 1].id == id ? (int)t->n - 1 : tx_cmt_find(d, id);
        if (i >= 0)
            return &t->c[i];
    }
    if (t == NULL || t->n == t->cap) {
        *rc = room(d, 1);
        if (*rc != GE_OK)
            return NULL;
        t = TX_IMPL(d)->cmts;
    }
    x = place(t, id);
    x->from = x->to = UNSET;
    return x;
}

int tx_cmts_load_anchor(TxDoc *d, u16 id, int start, u32 pos)
{
    int rc;
    TxCmt *x = load_place(d, id, &rc);

    if (x == NULL)
        return rc;
    /* Text copied by a program that does not know comments may have an end
     * twice. */
    if (start && x->from == UNSET)
        x->from = pos;
    if (!start && x->to == UNSET)
        x->to = pos;
    return GE_OK;
}

int tx_cmts_load_sug(TxDoc *d, u16 id, int kind, u32 pos)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    TxCmt *x;
    int rc;

    if (kind == 0) {
        if (t == NULL || t->n == 0)
            return 0;
        x = &t->c[t->n - 1];
        if (x->id != id) {
            rc = tx_cmt_find(d, id);
            if (rc < 0)
                return 0;
            x = &t->c[rc];
        }
        if (!(x->flags & TXC_SUG) || x->to != UNSET)
            return 0;
        x->to = pos;
        return x->flags;
    }
    x = load_place(d, id, &rc);
    if (x == NULL)
        return rc;
    if (x->from != UNSET || x->to != UNSET)
        return 0;
    x->from = pos;
    x->flags = (u8)kind;
    TX_IMPL(d)->cmts->nsug++;
    return kind;
}

/* Gives x, number i of the table, its body. */
static int load_body(TxCmts *t, u16 i, const char *author, const char *text)
{
    TxCmt *x = &t->c[i];
    TxBody *b = shared_body(t, i, author, text);

    if (b != NULL) {
        x->body = b;
        b->refs++;
        return GE_OK;
    }
    x->body = new_body((const u8 *)author, (u16)strlen(author),
                       (const u8 *)text,
                       (u16)strlen(text));
    return x->body != NULL ? GE_OK : GE_NOMEM;
}

int tx_cmts_load(TxDoc *d, const TxComment *c)
{
    const int sug = c->flags & TXC_SUG;
    TxCmts *t = TX_IMPL(d)->cmts;
    TxCmt *x;
    int i, rc;

    if (sug) {
        /* Without its marks it is about nothing. */
        if (t == NULL)
            return GE_OK;
        i = t->at < t->n && t->c[t->at].id == c->id ? (int)t->at
                                                    : tx_cmt_find(d, c->id);
        if (i < 0)
            return GE_OK;
        x = &t->c[i];
    } else {
        x = load_place(d, c->id, &rc);
        if (x == NULL)
            return rc;
        t = TX_IMPL(d)->cmts;
        i = (int)(x - t->c);
    }
    if (x->body != NULL || (sug && !(x->flags & TXC_SUG)))
        return GE_EXISTS;
    if (!sug) {
        /* The marks said that it is a suggestion: they are not its own. */
        if (x->flags & TXC_SUG) {
            x->from = x->to = UNSET;
            t->nsug--;
        }
        x->flags = c->flags;
    }
    x->parent = c->parent;
    x->time = c->time;
    t->at = (u16)(i + 1);
    return load_body(t, (u16)i, c->author, c->text);
}

/* What follows the line whose rest at p is the author, a tab and the text of
 * b; NULL: it is another. */
static const u8 *same_body(const TxBody *b, const u8 *p)
{
    const u8 *s = (const u8 *)b->s;

    while (*s == *p && *s != '\0') {
        s++;
        p++;
    }
    if (*s++ != '\0' || *p++ != '\t')
        return NULL;
    while (*s == *p && *s != '\0') {
        s++;
        p++;
    }
    return *s == '\0' && *p == '\n' ? p + 1 : NULL;
}

const u8 *tx_cmts_load_same(TxDoc *d, u16 id, u16 parent, u32 time,
                            const u8 *rest)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    const u8 *next;
    TxBody *b;
    TxCmt *x;
    u16 k;

    if (t == NULL || t->at >= t->n)
        return NULL;
    x = &t->c[t->at];
    if (x->id != id || x->body != NULL || !(x->flags & TXC_SUG))
        return NULL;
    for (k = 1; k <= NEIGHBOURS && k <= t->at; k++) {
        b = x[-(int)k].body;
        if (b == NULL || b->refs == 0xFFFF ||
            (next = same_body(b, rest)) == NULL)
            continue;
        x->parent = parent;
        x->time = time;
        x->body = b;
        b->refs++;
        t->at++;
        return next;
    }
    return NULL;
}

/* A file from elsewhere has ranges that belong to nothing: ends of paragraphs in
 * these are not suggested. */
static void clear_marks(const TxDoc *d, const TxCmts *t)
{
    const u32 len = tx_len(d->text);
    const TxCmt *x;
    u32 pos, at;
    u16 i, bits;

    for (pos = 0; pos < len; pos = at + 1) {
        at = tx_para_end(d->text, pos);
        bits = (u16)(tx_attr(d->text, at) & TXP_SUG);
        for (i = 0; i < t->n && bits != 0; i++) {
            x = &t->c[i];
            if (x->from <= at && at < x->to)
                bits &= (u16)~((x->flags & TXC_INS ? TXP_SUG_INS : 0) |
                               (x->flags & TXC_DEL ? TXP_SUG_DEL : 0));
        }
        if (bits != 0)
            (void)tx_set_pattr(d->text, at, 1, bits, 0);
    }
}

/* A suggestion without text, number i, that a shared document still needs gets
 * the text it had. */
static int keep_void(TxCmts *t, u16 i)
{
    TxBody *was = t->c[i].body;
    const char *text = was->s + strlen(was->s) + 1;

    if (*text != TX_VOID)
        return 0;
    t->c[i].body = NULL;
    if (load_body(t, i, was->s, text + 1) != GE_OK) {
        t->c[i].body = was;
        return 0;
    }
    drop_body(was);
    return 1;
}

void tx_cmts_loaded(TxDoc *d)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    const u32 len = tx_len(d->text);
    TxCmt *x;
    u16 i, had;

    if (t == NULL)
        return;
    had = t->nsug;
    for (i = t->n; i-- > 0; ) {
        x = &t->c[i];
        if (x->to == UNSET && x->from != UNSET && (x->flags & TXC_FMT))
            x->to = len;        /* behind the last line there is no place */
        if (x->from == UNSET)
            x->from = x->to == UNSET ? 0 : x->to;
        if (x->to == UNSET || x->to < x->from)
            x->to = x->from;
        x->to = GUS_MIN(x->to, limit(x, len));
        x->from = GUS_MIN(x->from, x->to);
        if (x->body == NULL || ((x->flags & TXC_SUG) && x->from == x->to &&
                                !keep_void(t, i)))
            take_out(t, i);
    }
    if (t->nsug != had)
        clear_marks(d, t);
}

/* Position of an entry of the order, and ends before starts. */
#define ORDER_POS(t, e) \
    ((e) & 1 ? 2 * (t)->c[(e) >> 1].to : 2 * (t)->c[(e) >> 1].from + 1)

/* void_too: with suggestions that have no text left. */
const u16 *tx_cmts_order(TxCmts *t, u16 *n, int void_too)
{
    u16 *order = (u16 *)&t->c[t->cap];
    const TxCmt *x;
    u32 pos;
    u16 i, k, e, gap, m = 0;

    tx_cmts_settle(t);
    for (i = 0, x = t->c; i < t->n; i++, x++) {
        if (TX_REPLY(x) ||
            (!void_too && (x->flags & TXC_SUG) && x->from == x->to))
            continue;
        order[m++] = (u16)(2 * i);
        if (x->from < x->to)
            order[m++] = (u16)(2 * i + 1);
    }
    for (gap = 1; gap < m / 3; gap = (u16)(3 * gap + 1))
        ;
    for (; gap > 0; gap /= 3) {
        for (i = gap; i < m; i++) {
            e = order[i];
            pos = ORDER_POS(t, e);
            for (k = i; k >= gap && (ORDER_POS(t, order[k - gap]) > pos ||
                 (ORDER_POS(t, order[k - gap]) == pos && order[k - gap] > e));
                 k = (u16)(k - gap))
                order[k] = order[k - gap];
            order[k] = e;
        }
    }
    *n = m;
    return order;
}
