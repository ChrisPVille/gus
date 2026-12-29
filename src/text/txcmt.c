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
    int k = *i, n;
    u32 p;

    if (t == NULL || t->n == 0)
        return -1;
    if (k == 0 && (from < t->w0 || to > t->w1))
        list_near(t, from, to);
    n = t->w1 > 0 ? (int)t->nhit : (int)t->n;
    for (; k < n; k++) {
        x = &t->c[t->w1 > 0 ? (int)t->hit[k] : k];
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
    u16 id = 1, i;

    if (t == NULL || t->n == 0)
        return 1;
    if (t->c[t->n - 1].id < 0xFFFF)
        return (u16)(t->c[t->n - 1].id + 1);
    for (i = 0; i < t->n && t->c[i].id == id; i++)
        id++;
    return id;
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
static u32 moved(u32 x, u32 pos, u32 n)
{
    return x <= pos ? x : x - pos >= n ? x - n : pos;
}

/* Whether the range from .. to of x can grow at its end. */
#define CAN_GROW(x, from, to) (((x)->flags & TXC_INS) && (from) < (to))

/* Moves a range over an insertion of n characters at pos. What is inserted at
 * an end stays outside of the range, unless it `joins` a suggested one; an
 * empty range stays where it is. */
static void widen(const TxCmt *x, u32 *from, u32 *to, u32 pos, u32 n,
                  int joins)
{
    if (*to > pos || (*to == pos && joins && CAN_GROW(x, *from, *to)))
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
            widen(x, from, to, pos, c.n, TX_JOINS(&c));
        } else if (c.kind == TXO_DELETE) {
            *from = moved(*from, pos, c.n);
            *to = moved(*to, pos, c.n);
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
        if (!CAN_GROW(x, x->from, x->to))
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

/* Moves all anchors as tx_cmt_map does. This runs for every character typed
 * into a text with comments. Returns where the last change was that needs
 * find_gap, or TX_FAR. */
static u32 shift(TxCmts *t, const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    TxCmt *x, *end = t->c + t->n;
    u32 pos = 0, at = TX_FAR;
    int joins;

    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0) {
        joins = c.kind == TXO_INSERT && c.n > 0 && TX_JOINS(&c);
        if ((c.kind == TXO_INSERT || c.kind == TXO_DELETE) &&
            !in_gap(t, c.kind, pos, c.n, joins)) {
            tx_cmts_settle(t);
            t->w1 = 0;
            at = c.kind == TXO_INSERT ? pos + c.n : pos;
        } else if (c.kind == TXO_DELETE) {
            continue;
        } else {
            pos += c.n;
            continue;
        }
        if (c.kind == TXO_INSERT) {
            for (x = t->c; x < end; x++)
                if (x->to >= pos)
                    widen(x, &x->from, &x->to, pos, c.n, joins);
        } else {
            for (x = t->c; x < end; x++) {
                if (x->to < pos)
                    continue;
                x->from = moved(x->from, pos, c.n);
                x->to = moved(x->to, pos, c.n);
            }
            continue;
        }
        pos += c.n;
    }
    return at;
}

/* The position a range can reach: the final paragraph mark can only be in one
 * that is about paragraph marks. */
static u32 limit(const TxCmt *x, u32 len)
{
    return x->flags & TXC_FMT ? len : len - 1;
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
    TxCmt *x, *y, *end;
    u16 na, nt;
    int i, gone = 0;

    tx_cmts_settle(t);
    t->w1 = 0;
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
    if (gone) {
        for (x = y = t->c, end = x + t->n; x < end; x++)
            if (x->body != &dead) {
                if (y != x)
                    *y = *x;
                y++;
            }
        t->n = (u16)(y - t->c);
    }
}

void tx_cmts_commit(TxDoc *d, const u8 *op, u16 n, int changes, TxBody *list)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    u32 at;

    if (t == NULL)
        return;
    at = shift(t, op, n);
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

void tx_cmts_loaded(TxDoc *d)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    const u32 len = tx_len(d->text);
    TxCmt *x;
    u16 i;

    if (t == NULL)
        return;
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
        if (x->body == NULL || ((x->flags & TXC_SUG) && x->from == x->to))
            take_out(t, i);
    }
}

/* Position of an entry of the order, and ends before starts. */
#define ORDER_POS(t, e) \
    ((e) & 1 ? 2 * (t)->c[(e) >> 1].to : 2 * (t)->c[(e) >> 1].from + 1)

const u16 *tx_cmts_order(TxCmts *t, u16 *n)
{
    u16 *order = (u16 *)&t->c[t->cap];
    const TxCmt *x;
    u32 pos;
    u16 i, k, e, gap, m = 0;

    tx_cmts_settle(t);
    for (i = 0, x = t->c; i < t->n; i++, x++) {
        if (TX_REPLY(x) || ((x->flags & TXC_SUG) && x->from == x->to))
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
