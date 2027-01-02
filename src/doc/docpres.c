/* docpres.c -- colleagues in a shared document and their cursors: see docpres.h.
 *
 * What an operation needs comes first and lies in the section of doclink.c on DOS
 * (tools/mk/ovl.hot). */
#include "docpres.h"
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

DocPresHost doc_pres_host;
u8 doc_pres_any;

DocPeer *doc_peers_of(const Doc *d)
{
    return d->pres != NULL ? d->pres->first : NULL;
}

/* ================= places follow the text ================= */

static void move(DocPres *s, Doc *d, const u8 *op, u16 n, DocPlace *first)
{
    s->op = op;
    s->opn = n;
    if (doc_pres_host != NULL)
        (void)doc_pres_host(d, DOC_PRES_MOVE, NULL, first);
}

static void follow(DocPres *s, Doc *d, int slot, const u8 *op, u16 n)
{
    DocPeer *p;

    s->own.his = (u8)(slot == s->own_slot);
    for (p = s->first; p != NULL; p = p->next) {
        p->at.his = (u8)(p->slot == slot);
        if (p->row)
            p->row = 1;                 /* rows may have moved, too */
    }
    move(s, d, op, n, &s->own);
}

/* The places get what was noted. */
static void catch_up(DocPres *s, Doc *d)
{
    DocPeer *p;
    u16 at, n;

    for (at = 0; at < s->nlate; at = (u16)(at + 3 + n)) {
        n = gus_get16(s->late + at + 1);
        follow(s, d, s->late[at], s->late + at + 3, n);
    }
    s->nlate = 0;
    if (s->skipped)
        for (p = s->first; p != NULL; p = p->next)
            p->torn = 1;
    s->skipped = 0;
}

void doc_pres_settle(Doc *d)
{
    if (d->pres != NULL && d->pres->nlate > 0)
        catch_up(d->pres, d);
}

DocPeer *doc_peers_now(const Doc *d)
{
    DocPres *s = d->pres;

    if (s == NULL)
        return NULL;
    if (s->nlate > 0) {
        s->skipped = 1;
        return NULL;
    }
    return s->first;
}

static void at_once(DocPres *s, Doc *d, const u8 *op, u16 n, int others)
{
    if (s->nlate > 0)
        catch_up(s, d);
    follow(s, d, others ? s->from : s->own_slot, op, n);
    if (others) {
        s->heard_at = os_ticks();
        if (s->heard_at - s->sent_at < DOC_PRES_QUIET)
            s->crossed = 1;
    }
}

/* Something was applied to the document, by whomever. For a key it is noted and no more. */
static void on_op(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    DocPres *s = (DocPres *)ctx;
    const int others = origin == DOC_FROM_REMOTE && s->from != s->own_slot;
    u8 *to;

    s->todo = DOC_PT_PAINT | DOC_PT_REST | DOC_PT_OWN;
    if (others || n >= DOC_PRES_LATE - 3U - s->nlate) {
        at_once(s, d, op, n, others);
        return;
    }
    to = s->late + s->nlate;
    to[0] = s->own_slot;
    gus_put16(to + 1, n);
    memcpy(to + 3, op, n);
    s->nlate = (u16)(s->nlate + 3 + n);
}

void doc_pres_marks(const Doc *d, char *buf)
{
    const DocPeer *p = doc_peers(d);
    int n = 0;

    for (; p != NULL && n < (d->pres->count > 4 ? 3 : 4); p = p->next)
        buf[n++] = (char)p->mark;
    if (p != NULL) {
        buf[n++] = '+';
        n += gus_utoa((u32)(d->pres->count - 3), buf + n);
    }
    buf[n] = '\0';
}

/* ================= who is there ================= */

/* own, and after it the places of all. */
static void chain(DocPres *s)
{
    DocPlace **at = &s->own.next;
    DocPeer *p;

    for (p = s->first; p != NULL; p = p->next) {
        *at = &p->at;
        p->at.next = &p->shown;
        p->shown.next = &p->was;
        at = &p->was.next;
    }
    *at = NULL;
}

static void inform(Doc *d, int what, const DocPeer *p)
{
    if (d != NULL && doc_pres_host != NULL)
        (void)doc_pres_host(d, what, p, NULL);
}

/* An unshared document, and one where nobody else is, has no listener and no list. */
static void tie(DocPres *s, Doc *d)
{
    const int on = s->first != NULL;

    if (d == NULL || on == s->on)
        return;
    s->nlate = 0;
    if (!on)
        doc_unlisten(d, on_op, s);
    else if (d->type->co == NULL || doc_listen(d, on_op, s) != GE_OK)
        return;
    s->on = (u8)on;
    d->pres = on ? s : NULL;
    if (on)
        doc_pres_any++;
    else
        doc_pres_any--;
}

static DocPeer **find(DocPres *s, int slot)
{
    DocPeer **at;

    for (at = &s->first; *at != NULL && (*at)->slot != slot; at = &(*at)->next)
        ;
    return at;
}

static void text(char *to, u16 size, const LkStr *s)
{
    const u16 n = (u16)GUS_MIN(s->n, size - 1U);

    if (n > 0)
        memcpy(to, s->p, n);
    to[n] = '\0';
}

/* Takes one off the list. */
static void gone(DocPres *s, Doc *d, DocPeer **at)
{
    DocPeer *p = *at;

    inform(d, DOC_PRES_HIDE, p);
    *at = p->next;
    s->count--;
    mem_pfree(p);
    chain(s);
}

int doc_pres_who(DocPres **ps, Doc *d, u8 own_slot, const LkMsg *m)
{
    DocPres *s = *ps;
    DocPeer *p, **at;

    if (s == NULL) {
        s = *ps = (DocPres *)mem_pcalloc(sizeof *s);
        if (s == NULL)
            return GE_OK;               /* it goes without */
        s->own_slot = s->from = own_slot;
        s->sent_at = os_ticks() - DOC_PRES_QUIET;
    }
    if (s->nlate > 0)
        catch_up(s, d);
    s->todo = DOC_PT_PAINT | DOC_PT_REST | DOC_PT_OWN;
    at = find(s, m->u.who.slot);
    if (*at != NULL)
        gone(s, d, at);
    if (m->u.who.here) {
        p = (DocPeer *)mem_pcalloc(sizeof *p);
        if (p != NULL) {
            p->slot = m->u.who.slot;
            p->mark = m->u.who.mark;
            p->role = m->u.who.role;
            p->drawn_at = os_ticks() - DOC_PRES_MS;
            text(p->user, sizeof p->user, &m->u.who.name);
            text(p->full, sizeof p->full, &m->u.who.full);
            for (at = &s->first; *at != NULL && (*at)->mark < p->mark;
                 at = &(*at)->next)
                ;
            p->next = *at;
            *at = p;
            s->count++;
            s->due = 1;
            chain(s);
        }
    }
    tie(s, d);
    inform(d, DOC_PRES_LIST, NULL);
    return GE_OK;
}

void doc_pres_join(DocPres *s, Doc *d)
{
    if (s == NULL)
        return;
    tie(s, d);
    inform(d, DOC_PRES_LIST, NULL);
}

void doc_pres_end(DocPres **ps, Doc *d)
{
    DocPres *s = *ps;

    if (s == NULL)
        return;
    while (s->first != NULL)
        gone(s, d, &s->first);
    tie(s, d);
    *ps = NULL;
    mem_pfree(s);
    inform(d, DOC_PRES_LIST, NULL);
}

const char *doc_pres_name(const DocPres *s, int slot)
{
    const DocPeer *p = s != NULL ? s->first : NULL;

    while (p != NULL && p->slot != slot)
        p = p->next;
    return p != NULL ? p->user : "";
}

/* ================= PRESENCE ================= */

/* A place as the server knows the document, moved over what the user has done and the
 * server does not have. */
static void unsent(Doc *d, const DocOps *l, DocPlace *at)
{
    const u8 *p, *op;
    u16 off = 0, n;
    u8 flags;

    if (l->n == 0)
        return;
    p = (const u8 *)mem_lock(l->h);
    while (off < l->len && (off = doc_ops_at(p, l->len, off, &op, &n, &flags)) != 0)
        move(d->pres, d, op, n, at);
    mem_unlock(l->h);
}

void doc_pres_came(DocPres *s, Doc *d, const LkMsg *m)
{
    const DocLink *l = doc_link(d);
    DocPeer *p = s != NULL ? *find(s, m->u.presence.slot) : NULL;
    LkStr left = m->u.presence.at;
    DocPlace at;

    if (p == NULL || l == NULL || !s->on)
        return;
    if (s->nlate > 0)
        catch_up(s, d);
    s->todo |= DOC_PT_PAINT;
    memset(&at, 0, sizeof at);
    at.back = (u8)((m->u.presence.state & LK_PRES_BACK) != 0);
    while (at.n < DOC_PLACE && at.n < m->u.presence.count &&
           lk_num_get(&left, &at.at[at.n]) == 1)
        at.n++;
    if (at.n > 0) {
        unsent(d, &l->fly, &at);
        unsent(d, &l->buf, &at);
    }
    at.next = p->at.next;
    p->at = at;
    p->idle = (u8)((m->u.presence.state & LK_PRES_IDLE) != 0);
}

static int same(const DocPlace *a, const DocPlace *b)
{
    return a->n == b->n && a->back == b->back &&
        memcmp(a->at, b->at, a->n * sizeof a->at[0]) == 0;
}

static void soon(u16 *due, u32 ms)
{
    ms = GUS_MIN(GUS_MAX(ms, 1), 60000UL);
    if (*due == 0 || ms < *due)
        *due = (u16)ms;
}

/* Whether that is ms ago; else when it will be. */
static int past(u32 now, u32 since, u32 ms, u16 *due)
{
    if (now - since >= ms)
        return 1;
    soon(due, ms - (now - since));
    return 0;
}

static void set(DocPlace *to, const DocPlace *from)
{
    DocPlace *next = to->next;

    *to = *from;
    to->next = next;
    to->his = 0;
}

/* One row of him, 0: there is nothing to paint, or it is too early (due). */
static int draw(DocPeer *p, Doc *d, u32 now, u16 *due)
{
    if (p->row == 0) {
        if (p->torn) {                  /* all of him */
            p->torn = 0;
            p->was.n = 0;
        } else if (same(&p->at, &p->shown) || !past(now, p->drawn_at, DOC_PRES_MS, due)) {
            return 0;
        } else {
            set(&p->was, &p->shown);
            set(&p->shown, &p->at);
            p->drawn_at = now;
        }
        p->row = 1;
    }
    p->row = (u8)doc_pres_host(d, DOC_PRES_SHOW, p, NULL);
    return 1;
}

/* His own place, and whether the others are to be told. */
static int own_place(DocPres *s, Doc *d, u32 now, u32 still, u16 *due, LkMsg *m, u8 *buf)
{
    const DocLink *l = doc_link(d);
    DocPlace own;
    u16 n = 0;
    int i;
    const int idle = still >= DOC_PRES_AWAY;

    if (m == NULL || l == NULL || l->state != DOC_S_SYNCED || l->buf.n > 0 ||
        !past(now, l->sent_at, DOC_PRES_MS, due) ||
        !past(now, s->sent_at, DOC_PRES_MS, due))
        return 0;
    if (s->crossed) {
        if (past(now, s->heard_at, DOC_PRES_QUIET, due)) {
            s->crossed = 0;
            s->due = 1;
        }
    }
    if (!s->crossed)
        s->todo &= ~DOC_PT_OWN;
    memset(&own, 0, sizeof own);
    if (!doc_pres_host(d, DOC_PRES_ASK, NULL, &own)) {
        own = s->own;                       /* as it was when he was here last */
        if (own.n == 0)
            return 0;
    }
    if (!s->due && idle == s->idle && same(&own, &s->own))
        return 0;
    memset(m, 0, sizeof *m);
    m->u.presence.state = (u8)((own.back ? LK_PRES_BACK : 0) |
                               (idle ? LK_PRES_IDLE : 0));
    m->u.presence.count = own.n;
    for (i = 0; i < own.n; i++)
        (void)lk_num_put(own.at[i], buf, DOC_PRES_BUF, &n);
    m->u.presence.at.p = buf;
    m->u.presence.at.n = n;
    set(&s->own, &own);
    s->idle = (u8)idle;
    s->due = 0;
    s->sent_at = now;
    return 1;
}

int doc_pres_idle(DocPres *s, Doc *d, u32 now, u16 *due, LkMsg *m, u8 *buf)
{
    DocPlace own;
    DocPeer *p;
    u32 still;
    int some = 0;

    if (s == NULL || !s->on || doc_pres_host == NULL)
        return 0;
    if (s->nlate > 0) {
        catch_up(s, d);
        soon(due, 1);
        return 0;
    }
    (void)doc_pres_host(d, DOC_PRES_STILL, NULL, &own);
    still = own.at[0];
    if (own.at[1] != s->stamp) {
        s->stamp = own.at[1];
        s->todo |= DOC_PT_REST | DOC_PT_OWN;
    }
    if (still < DOC_PRES_AWAY)
        soon(due, DOC_PRES_AWAY - still);
    if ((still >= DOC_PRES_AWAY) != (int)s->idle)
        s->todo |= DOC_PT_OWN;
    if (s->todo == 0)
        return 0;
    if (still < DOC_PRES_MS / 2) {          /* never for a key */
        soon(due, DOC_PRES_MS / 2 - still);
        return 0;
    }
    if (s->todo & DOC_PT_PAINT) {
        for (p = s->first; p != NULL; p = p->next) {
            if (draw(p, d, now, due)) {
                s->todo |= DOC_PT_REST;     /* what stands in the border goes along */
                soon(due, 1);
                return 0;
            }
            some |= !same(&p->at, &p->shown);
        }
        if (!some)
            s->todo &= ~DOC_PT_PAINT;
    }
    if (s->todo & DOC_PT_REST) {
        if (doc_pres_host(d, DOC_PRES_REST, NULL, NULL) == 0) {
            s->todo &= ~DOC_PT_REST;
            soon(due, 1);
            return 0;
        }
    }
    return s->todo & DOC_PT_OWN ? own_place(s, d, now, still, due, m, buf) : 0;
}
