/* txcmt.c -- comments on ranges of a text (WR-13, SY-7).
 *
 * They lie beside the text, sorted by number: the text itself is not changed
 * by them. A comment that is no reply has an anchor, two positions that are
 * moved with every operation. What a deletion does to an anchor cannot be
 * undone by moving it back, so the full form of an operation that deletes
 * text at an anchor also records the anchor (record_anchors in txop.c). */
#include "tx_int.h"
#include "guscore.h"
#include <string.h>

#define GROW 8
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
    u16 i;

    if (t != NULL)
        for (i = 0; i < t->n; i++)
            if (t->c[i].id == id)
                return (int)i;
    return -1;
}

int tx_cmt_get(const TxDoc *d, int i, TxComment *out)
{
    const TxCmts *t = TX_IMPL(d)->cmts;
    const TxCmt *c, *at;
    int up;

    if (i < 0 || i >= tx_cmt_count(d))
        return GE_NOTFOUND;
    c = at = &t->c[i];
    if (c->parent != 0 && (up = tx_cmt_find(d, c->parent)) >= 0)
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
    return c->parent == 0 && !(c->flags & TXC_DONE);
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
            x->parent != 0 ||
            (x->flags & TXC_DONE))
            continue;
        if (t->nhit == TX_NEAR) {
            t->w1 = 0;
            return;
        }
        t->hit[t->nhit++] = i;
    }
}

int tx_cmt_near(const TxDoc *d, u32 from, u32 to, int *i, u32 *a, u32 *b)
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
        if (p <= from || x->parent != 0 || (x->flags & TXC_DONE))
            continue;
        *b = p;
        *i = k + 1;
        return (int)(x - t->c);
    }
    *i = n;
    return -1;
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
    t = (TxCmts *)mem_palloc((u16)(sizeof(TxCmts) + cap * sizeof(TxCmt)));
    if (t == NULL)
        return GE_NOMEM;
    memset(t, 0, sizeof(TxCmts));
    if (n > 0)
        tx_cmts_settle(old);
    if (n > 0)
        memcpy(t->c, old->c, n * sizeof(TxCmt));
    t->n = n;
    t->cap = cap;
    mem_pfree(old);
    TX_IMPL(d)->cmts = t;
    return GE_OK;
}

/* The place for a comment; there is room if it is a new one. */
static TxCmt *place(TxCmts *t, u16 id)
{
    u16 i = t->n;

    while (i > 0 && t->c[i - 1].id > id)
        i--;
    if (i > 0 && t->c[i - 1].id == id)
        return &t->c[i - 1];
    memmove(&t->c[i + 1], &t->c[i], (u16)((t->n - i) * sizeof(TxCmt)));
    t->n++;
    memset(&t->c[i], 0, sizeof(TxCmt));
    t->c[i].id = id;
    return &t->c[i];
}

static void take_out(TxCmts *t, u16 i)
{
    mem_pfree(t->c[i].body);
    t->n--;
    memmove(&t->c[i], &t->c[i + 1], (u16)((t->n - i) * sizeof(TxCmt)));
}

static TxBody *new_body(const u8 *author, u16 na, const u8 *text, u16 nt)
{
    TxBody *b = (TxBody *)mem_palloc((u16)(sizeof(TxBody) + na + nt + 1));

    if (b == NULL)
        return NULL;
    b->next = NULL;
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

/* Moves one end of an anchor over an insertion or deletion of n characters
 * at pos. What is inserted at an end stays outside of the range. */
static u32 moved(u32 x, int kind, u32 pos, u32 n, int start)
{
    if (kind == TXO_INSERT)
        return x > pos || (x == pos && start) ? x + n : x;
    return x <= pos ? x : x - pos >= n ? x - n : pos;
}

void tx_cmt_map(const u8 *op, u16 n, u32 *from, u32 *to)
{
    TxScan s;
    TxComp c;
    u32 pos = 0;

    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0) {
        if (c.kind == TXO_INSERT || c.kind == TXO_DELETE) {
            *from = moved(*from, c.kind, pos, c.n, 1);
            *to = moved(*to, c.kind, pos, c.n, 0);
        }
        if (c.kind != TXO_DELETE)
            pos += c.n;
    }
    if (*from > *to)            /* text at an empty range goes behind it */
        *from = *to;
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
    t->starts = 1;
    for (x = t->c; x < end; x++)
        if (x->to == hi)
            t->starts = 0;
    t->lo = lo;
    t->hi = hi;
}

/* Tries to move the anchors by changing `add` alone. */
static int in_gap(TxCmts *t, int kind, u32 pos, u32 n)
{
    u32 hi = t->hi + t->add;

    if (kind == TXO_INSERT) {
        if (t->lo >= pos || (t->starts ? pos > hi : pos >= hi))
            return 0;
        t->add += n;
        if (pos < t->w1)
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
 * into a text with comments. */
static void shift(TxCmts *t, const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    TxCmt *x, *end = t->c + t->n;
    u32 pos = 0, at = 0;
    int all = 0;

    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0) {
        if ((c.kind == TXO_INSERT || c.kind == TXO_DELETE) &&
            !in_gap(t, c.kind, pos, c.n)) {
            tx_cmts_settle(t);
            t->w1 = 0;
            all = 1;
            at = c.kind == TXO_INSERT ? pos + c.n : pos;
        } else if (c.kind == TXO_DELETE) {
            continue;
        } else {
            pos += c.n;
            continue;
        }
        if (c.kind == TXO_INSERT) {
            for (x = t->c; x < end; x++) {
                if (x->to > pos)
                    x->to += c.n;
                if (x->from >= pos)     /* an empty range stays */
                    x->from = GUS_MIN(x->from + c.n, x->to);
            }
        } else {
            for (x = t->c; x < end; x++) {
                x->from = moved(x->from, TXO_DELETE, pos, c.n, 1);
                x->to = moved(x->to, TXO_DELETE, pos, c.n, 0);
            }
            continue;
        }
        pos += c.n;
    }
    if (all)
        find_gap(t, at);
}

void tx_cmts_commit(TxDoc *d, const u8 *op, u16 n, int changes, TxBody *list)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    const u32 last = tx_len(d->text) - 1;
    const u8 *a, *b;
    TxBody *body;
    TxScan s;
    TxComp c;
    TxCmt *x;
    u16 na, nt;
    int i;

    if (t == NULL)
        return;
    shift(t, op, n);
    if (!changes)
        return;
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
            (void)tx_cmt_decode(c.data, c.size, x, &a, &na, &b, &nt);
            body = list;
            list = body->next;
            body->next = NULL;
            mem_pfree(x->body);
            x->body = body;
        } else {
            if (c.kind == TXO_CMT && i >= 0)
                take_out(t, (u16)i);
            continue;
        }
        x->to = GUS_MIN(x->to, last);
        x->from = GUS_MIN(x->from, x->to);
    }
}

/* ---- loading and saving ---- */

#define UNSET 0xFFFFFFFFUL

int tx_cmts_load_anchor(TxDoc *d, u16 id, int start, u32 pos)
{
    int i = tx_cmt_find(d, id), rc;
    TxCmt *x;

    if (i < 0) {
        rc = room(d, 1);
        if (rc != GE_OK)
            return rc;
        x = place(TX_IMPL(d)->cmts, id);
        x->from = x->to = UNSET;
    } else {
        x = &TX_IMPL(d)->cmts->c[i];
    }
    /* Text copied by a program that does not know comments may have an end
     * twice. */
    if (start && x->from == UNSET)
        x->from = pos;
    if (!start && x->to == UNSET)
        x->to = pos;
    return GE_OK;
}

int tx_cmts_load(TxDoc *d, const TxComment *c)
{
    int rc = tx_cmts_load_anchor(d, c->id, 1, UNSET);
    TxCmt *x;

    if (rc != GE_OK)
        return rc;
    x = place(TX_IMPL(d)->cmts, c->id);
    if (x->body != NULL)
        return GE_EXISTS;
    x->body = new_body((const u8 *)c->author, (u16)strlen(c->author),
                       (const u8 *)c->text, (u16)strlen(c->text));
    if (x->body == NULL)
        return GE_NOMEM;
    x->parent = c->parent;
    x->flags = c->flags;
    x->time = c->time;
    return GE_OK;
}

void tx_cmts_loaded(TxDoc *d)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    TxCmt *x;
    u16 i;

    if (t == NULL)
        return;
    for (i = t->n; i-- > 0; ) {
        x = &t->c[i];
        if (x->body == NULL) {
            take_out(t, i);
            continue;
        }
        if (x->from == UNSET)
            x->from = x->to == UNSET ? 0 : x->to;
        if (x->to == UNSET || x->to < x->from)
            x->to = x->from;
    }
}
