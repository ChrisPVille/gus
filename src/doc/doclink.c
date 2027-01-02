/* doclink.c -- the client's side of a document that several people change: its
 * lists, the events of docs/phase3/transform.md, 3.3, and undo, 2.2. What a key
 * needs is at the top and stays resident on DOS (tools/mk/ovl.hot). */
#include "doc_int.h"
#include "doclink.h"
#include "guscore.h"
#include <string.h>

DocLink *doc_link(Doc *d)
{
    return d->link;
}

/* ================= for a key ================= */

static u8 flags_at(const DocOps *l, u16 off, u16 *next)
{
    const u8 *p = (const u8 *)mem_lock(l->h) + off;
    const u8 flags = p[2];

    *next = (u16)(off + DOC_OPS_HEAD + gus_get16(p));
    mem_unlock(l->h);
    return flags;
}

/* Takes the oldest steps out of a list for undo until it has at most `most`
 * bytes. */
static void trim(DocOps *l, u16 most)
{
    u16 off = 0, next, n = 0;
    u8 flags, *p;

    while (off < l->len) {
        flags = flags_at(l, off, &next);
        if (l->len - off <= most && !(flags & (DOC_JOIN | DOC_OTHERS)))
            break;
        off = next;
        n++;
    }
    if (off >= l->len) {
        doc_ops_free(l);
        return;
    }
    p = (u8 *)mem_lock(l->h);
    memmove(p, p + off, (u16)(l->len - off));
    mem_unlock(l->h);
    l->len = (u16)(l->len - off);
    l->n = (u16)(l->n - n);
}

/* Sees to it that n more bytes may come to the lists for undo; the lists are
 * emptied if that is too many. */
static void undo_room(DocLink *l, u16 n)
{
    const u32 need = (u32)n + DOC_OPS_HEAD;

    if (need + l->undo.len + l->redo.len <= DOC_UNDO_MAX)
        return;
    if (need + l->redo.len < DOC_UNDO_MAX)
        trim(&l->undo, (u16)(DOC_UNDO_MAX - need - l->redo.len));
    else
        doc_ops_free(&l->undo);
    if (need + l->undo.len + l->redo.len > DOC_UNDO_MAX)
        doc_ops_free(&l->redo);
}

/* Puts one into such a list, in its bare form. Without its first operation a
 * step is of no use, nor is what others do if there is none of ours. */
static void undo_put(Doc *d, DocOps *to, const u8 *op, u16 n, u8 flags)
{
    DocLink *l = d->link;
    u8 *b;
    int rc;

    if (to->n == 0 && (flags & (DOC_JOIN | DOC_OTHERS)))
        return;
    if ((u32)n + DOC_OPS_HEAD + l->undo.len + l->redo.len <= DOC_UNDO_MAX) {
        rc = doc_ops_bare(to, d->type->bare, op, n, flags);
    } else {
        /* It can be much shorter than its full form, and then others stay. */
        b = (u8 *)mem_palloc(n);
        rc = b == NULL ? GE_NOMEM : d->type->bare(op, n, b, n, &n);
        if (rc == GE_OK) {
            undo_room(l, n);
            if (to->n > 0 || !(flags & (DOC_JOIN | DOC_OTHERS)))
                rc = doc_ops_add(to, b, n, flags);
        }
        mem_pfree(b);
    }
    if (rc != GE_OK)
        doc_ops_free(to);
}

/* The same for the inverse of a full operation. */
static void undo_put_inverse(Doc *d, DocOps *to, const u8 *op, u16 n, u8 flags)
{
    u8 *back;
    u16 len;

    if (doc_invert(d, op, n, IN_OP, &back, &len) == GE_OK)
        undo_put(d, to, back, len, flags);
    else
        doc_ops_free(to);
}

/* Cuts a list behind offset off; n: operations that go. */
static void cut_end(DocOps *l, u16 off, u16 n)
{
    l->len = off;
    l->n = (u16)(l->n - n);
}

/* Where the last operation of a list begins. */
static u16 last_of(const DocOps *l)
{
    u16 off = 0, next;

    for (;;) {
        (void)flags_at(l, off, &next);
        if (next >= l->len)
            return off;
        off = next;
    }
}

/* Typing goes on: the operation becomes one with the last of the buffer. */
static int join_last(Doc *d, const u8 *op, u16 n)
{
    DocLink *l = d->link;
    u16 len = l->last_n, off, next;
    u8 flags;
    int undo;

    if (len == 0 || d->type->join == NULL ||
        !d->type->join(l->last, &len, sizeof l->last, op, n))
        return 0;
    flags = flags_at(&l->buf, l->last_at, &next);
    cut_end(&l->buf, l->last_at, 1);
    l->last_n = len;
    if (doc_ops_bare(&l->buf, d->type->bare, l->last, len, flags) != GE_OK) {
        doc_link_fail(d, DOC_L_BROKEN);
        return 1;
    }
    undo = l->last_undo && l->undo.n > 0;
    if (undo) {
        off = last_of(&l->undo);
        flags = flags_at(&l->undo, off, &next);
        cut_end(&l->undo, off, 1);
        undo_put_inverse(d, &l->undo, l->last, len, flags);
    }
    return 1;
}

void doc_link_did(Doc *d, u16 n, u32 off, int jflags, int origin)
{
    DocLink *l = d->link;
    const u8 *op = doc_opfull;
    const u8 flags = (u8)((jflags & JRF_JOIN ? DOC_JOIN : 0) |
                          (jflags & JRF_DERIVED ? DOC_DERIVED : 0));
    const int plain = origin == DOC_FROM_LOCAL && !(jflags & JRF_NOUNDO);

    if (l->state == DOC_S_LOST)
        return;
    if (plain && l->redo.n > 0)
        doc_ops_free(&l->redo);
    if (plain && flags == DOC_JOIN && join_last(d, op, n))
        return;
    /* What does not fit is read from the journal when its turn comes. */
    if (l->rest_off == 0 && l->buf.n + l->fly.n > 0 &&
        ((u32)l->buf.len + l->fly.len + n > GUS_MAX(l->most, DOC_OWN_MAX) ||
         l->buf.n + l->fly.n >= GUS_MAX(l->most_ops, DOC_OWN_OPS))) {
        l->rest_off = off;
        l->last_n = 0;
        l->step_off = 0;
    }
    if (l->rest_off == 0) {
        l->last_at = l->buf.len;
        if (!(flags & DOC_JOIN)) {
            l->step_off = off;
            l->step_at = l->buf.len;
            l->step_n = l->buf.n;
        }
        if (doc_ops_bare(&l->buf, d->type->bare, op, n, flags) != GE_OK) {
            doc_link_fail(d, DOC_L_BROKEN);
            return;
        }
        l->last_n = plain && !(flags & DOC_DERIVED) && n <= sizeof l->last ? n
                                                                           : 0;
        if (l->last_n != 0)
            memcpy(l->last, op, n);
    }
    l->last_undo = 0;
    if (jflags & JRF_NOUNDO) {          /* as if somebody else had done it */
        undo_put(d, &l->undo, op, n, DOC_OTHERS);
        undo_put(d, &l->redo, op, n, DOC_OTHERS);
    } else {
        undo_put_inverse(d, origin == DOC_FROM_UNDO ? &l->redo : &l->undo, op,
                         n, flags);
        l->last_undo = (u8)(l->undo.n > 0);
    }
}

/* ================= states ================= */

static void tell(Doc *d, int what, const DocNote *note)
{
    DocTold t;

    memset(&t, 0, sizeof t);
    t.what = (u8)what;
    t.who = note != NULL ? note->who : "";
    t.note = note;
    t.name = d->link->copy;
    d->link->host->tell(d->link->ctx, d, &t);
}

static void drop_lists(DocLink *l)
{
    doc_ops_free(&l->fly);
    doc_ops_free(&l->buf);
    doc_ops_free(&l->undo);
    doc_ops_free(&l->redo);
    l->last_n = l->flying = 0;
    l->step_off = l->rest_off = 0;
}

void doc_link_fail(Doc *d, int why)
{
    DocLink *l = d->link;

    if (l->state == DOC_S_LOST)
        return;
    l->state = DOC_S_LOST;
    l->lost = (u8)why;
    doc_merge_free(d);
    drop_lists(l);
    (void)jr_server(&d->j, d->rev, d->clock, d->author, JRS_DETACHED, 1, 2, 0,
                    0);
    doc_link_undone(d);
    tell(d, why, NULL);
}

static int put_entry(Doc *d, int what, int n, u32 a, u32 b)
{
    return jr_server(&d->j, d->rev, d->clock, d->author, what, n, a, b, 0);
}

/* The model is exactly the server's revision srv_rev. */
static void clean_now(Doc *d)
{
    d->link->clean_off = doc_journal_end(d);
    d->link->clean_rev = d->link->srv_rev;
}

/* Nothing of ours is under way any more: notes it, in the journal, too. */
static void settled(Doc *d)
{
    DocLink *l = d->link;

    if (l->buf.n + l->fly.n > 0 || l->rest_off != 0)
        return;
    l->most = l->most_ops = 0;
    l->away = 0;
    if (put_entry(d, JRS_CLEAN, 2, l->srv_rev, l->seq) == GE_OK)
        clean_now(d);
}

int doc_link_make(Doc *d, const DocHost *host, void *ctx, u32 rev, u32 seq)
{
    const int modified = doc_modified(d);
    DocLink *l;
    int rc;

    if (d->link != NULL || doc_busy)
        return GE_BUSY;
    if (d->type->transform == NULL || d->type->bare == NULL ||
        d->type->co == NULL)
        return GE_UNSUPPORTED;
    if (d->read_only || (d->j.f < 0 && !d->later))
        return GE_PERM;
    rc = doc_need_journal(d);
    if (rc == GE_OK)
        rc = jr_share(&d->j);
    if (rc != GE_OK)
        return rc;
    l = (DocLink *)mem_pcalloc(sizeof *l);
    if (l == NULL)
        return GE_NOMEM;
    l->work = (u8 *)mem_palloc(DOC_LINK_WORK);
    l->host = host;
    l->ctx = ctx;
    l->srv_rev = rev;
    l->seq = seq;
    doc_undo_clear(d);
    if (!modified)
        d->save_pos = d->undo_pos;
    d->brk = 1;
    d->link = l;
    if (d->type->co->share != NULL)
        d->type->co->share(d->model, 1);
    return GE_OK;
}

int doc_link_open(Doc *d, const DocHost *host, void *ctx, u32 rev, u32 seq)
{
    int rc = doc_link_make(d, host, ctx, rev, seq);

    if (rc != GE_OK)
        return rc;
    rc = put_entry(d, JRS_CLEAN, 2, rev, seq);
    if (rc == GE_OK) {
        clean_now(d);
    } else {
        doc_link_free(d);
        if (d->type->co->share != NULL)
            d->type->co->share(d->model, 0);
    }
    return rc;
}

void doc_link_free(Doc *d)
{
    DocLink *l = d->link;

    if (l == NULL)
        return;
    doc_merge_free(d);
    drop_lists(l);
    mem_pfree(l->work);
    mem_free(l->notes);
    doc_who_free(&l->who);
    mem_pfree(l);
    d->link = NULL;
}

void doc_link_close(Doc *d)
{
    if (d->link == NULL)
        return;
    if (d->link->state != DOC_S_LOST) {
        settled(d);                     /* a new start has nothing to do then */
        (void)put_entry(d, JRS_DETACHED, 0, 0, 0);
    }
    doc_link_free(d);
    d->brk = 1;
    if (d->type->co->share != NULL)
        d->type->co->share(d->model, 0);
}

void doc_link_down(Doc *d)
{
    DocLink *l = d->link;

    if (l->state == DOC_S_LOST || l->state == DOC_S_DETACHED)
        return;
    doc_merge_free(d);
    l->state = DOC_S_DETACHED;
    (void)put_entry(d, JRS_DETACHED, 0, 0, 0);
}

int doc_link_ask(Doc *d)
{
    DocLink *l = d->link;
    const u16 n = (u16)(l->buf.n + l->fly.n);
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_CATCHUP;
    m.rev = l->srv_rev;
    m.seq = l->seq;
    m.who = "";
    if (n > 0)
        m.most = n < DOC_NEAR_PAIRS / DOC_NEAR ? DOC_NEAR
                                               : DOC_NEAR_PAIRS / n + 1;
    l->state = DOC_S_RESYNC;
    return l->host->send(l->ctx, d, &m);
}

void doc_link_up(Doc *d)
{
    DocLink *l = d->link;

    if (l->state != DOC_S_DETACHED)
        return;
    l->away = (u8)(l->away || l->buf.n + l->fly.n > 0 || l->rest_off != 0);
    if (l->rest_off != 0)
        doc_merge_begin(d, 0);
    else
        (void)doc_link_ask(d);
}

/* ================= sending ================= */

/* Sends what is in flight, perhaps once more. */
static void send_fly(Doc *d)
{
    DocLink *l = d->link;
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_OP;
    m.rev = l->srv_rev;
    m.seq = l->seq;
    m.who = "";
    m.ops = l->fly;
    l->state = DOC_S_WAITING;
    l->flying = 1;
    if (doc_names_out(d, &l->fly, &m.names) == GE_OK)
        (void)l->host->send(l->ctx, d, &m);
    else
        doc_link_fail(d, DOC_L_BROKEN);
    doc_ops_free(&m.names);
}

void doc_link_send(Doc *d)
{
    DocLink *l = d->link;

    if (doc_busy || l->stepping || l->state != DOC_S_SYNCED || l->buf.n == 0)
        return;
    /* If this cannot be noted the next tick tries again. */
    if ((l->rest_off != 0 ? doc_link_part(d, l->seq + 1)
                          : put_entry(d, JRS_SENT, 1, l->seq + 1, 0)) != GE_OK)
        return;
    if (d->type->whole_steps)
        d->brk = 1;                     /* what comes is another step */
    l->seq++;
    l->fly = l->buf;
    memset(&l->buf, 0, sizeof l->buf);
    l->last_n = 0;
    l->step_off = 0;
    send_fly(d);
}

void doc_link_tick(Doc *d, u32 now)
{
    DocLink *l = d->link;

    /* Here, so that a key does not have to. */
    if ((u32)l->undo.len + l->redo.len > DOC_UNDO_MAX / 4 * 3)
        undo_room(l, DOC_UNDO_MAX / 2);
    if (l->state != DOC_S_SYNCED || l->buf.n == 0 || now - l->sent_at < DOC_SEND_MS)
        return;
    l->sent_at = now;
    doc_link_send(d);
}

/* ================= conflicts ================= */

int doc_link_note(Doc *d, u16 i, DocNote *note)
{
    DocLink *l = d->link;

    if (l == NULL || i >= l->nnotes || i >= DOC_NOTES)
        return GE_NOTFOUND;
    *note = ((DocNote *)mem_lock(l->notes))[(l->nnotes - 1 - i) % DOC_NOTES];
    mem_unlock(l->notes);
    return GE_OK;
}

void doc_link_note_put(Doc *d, const DocNote *note)
{
    DocLink *l = d->link;
    DocNote was;

    if (l->notes == 0)
        l->notes = mem_alloc(DOC_NOTES * sizeof(DocNote));
    /* The same place twice in a batch is one conflict. */
    if (l->notes != 0 && (doc_link_note(d, 0, &was) != GE_OK ||
                          memcmp(&was, note, sizeof was) != 0)) {
        ((DocNote *)mem_lock(l->notes))[l->nnotes % DOC_NOTES] = *note;
        mem_unlock(l->notes);
        /* Goes on counting where it has come around. */
        if (++l->nnotes == 2 * DOC_NOTES)
            l->nnotes = DOC_NOTES;
    }
    tell(d, DOC_L_NOTE, note);
}

/* Tells of the changes that lost against a batch of `who`, before that is
 * applied. */
static void tell_notes(Doc *d, const DocOps *list, const char *who)
{
    DocNote note;
    const u8 *p;
    u8 rec[2 + DOC_NOTE_KEY + DOC_NOTE_MAX], flags;
    u16 off, n, k;

    for (off = 0; off < list->len; ) {
        off = doc_ops_at((const u8 *)mem_lock(list->h), list->len, off, &p, &n,
                         &flags);
        if (off != 0 && n <= sizeof rec)
            memcpy(rec, p, n);
        mem_unlock(list->h);
        if (off == 0 || n < 2 || n > sizeof rec || n < (k = rec[1]) + 2)
            return;
        memset(&note, 0, sizeof note);
        (void)gus_strlcpy(note.who, who, sizeof note.who);
        if (d->type->co->lost == NULL ||
            !d->type->co->lost(d->model, rec[0], rec + 2, k, rec + 2 + k,
                               (u16)(n - 2 - k), &note))
            continue;
        doc_link_note_put(d, &note);
    }
}

/* ================= what comes ================= */

typedef struct Xf {
    DocKinds kinds;
    DocOps notes;               /* what we have lost */
} Xf;

static void xf_note(void *ctx, int what, int loser, const u8 *key, u16 klen,
                    const u8 *value, u16 vlen)
{
    if (loser == DOC_XF_B)
        doc_note_put(&((Xf *)ctx)->notes, what, key, klen, value, vlen, 0);
}

static int xf_kind(void *ctx, u16 id)
{
    return doc_kind_of(&((Xf *)ctx)->kinds, id);
}

static void ack(Doc *d, const DocMsg *m)
{
    DocLink *l = d->link;

    l->srv_rev = m->rev;
    l->flying = 0;
    doc_ops_free(&l->fly);
    (void)put_entry(d, JRS_ACK, 2, l->seq, m->rev);
    if (l->rest_off != 0 && l->buf.n == 0)
        (void)doc_link_more(d);
    settled(d);
    if (l->state == DOC_S_WAITING)
        l->state = DOC_S_SYNCED;
}

/* What the server refused, or what does not go together with a batch of `who`, is
 * taken back; if it is much, and made while he was away, only what has to be. */
static void give_up(Doc *d, int why, const char *who, u32 seq)
{
    DocLink *l = d->link;

    if (l->rest_off != 0 ||
        (l->away && (seq != 0 || why == DOC_XF_REFUSE) &&
         (doc_ops_steps(&l->buf) + doc_ops_steps(&l->fly) > DOC_ASK_STEPS ||
          (u32)l->buf.len + l->fly.len > DOC_ASK_BYTES)))
        doc_merge_begin(d, why == DOC_XF_REFUSE ? 0 : seq);
    else
        doc_resync(d, why, who);
}

/* A colleague's batch: through what is ours and then into the model. */
static int remote(Doc *d, const DocMsg *m)
{
    DocLink *l = d->link;
    DocOps x;
    DocXf with;
    Xf f;
    u16 off, next;
    u32 who = 0;
    u8 *p;
    int rc;

    if (l->rest_off != 0) {
        doc_merge_begin(d, 0);
        return GE_OK;
    }
    memset(&x, 0, sizeof x);
    memset(&f, 0, sizeof f);
    memset(&with, 0, sizeof with);
    f.kinds.d = d;
    f.kinds.list[0] = &m->ops;
    f.kinds.list[1] = &l->fly;
    f.kinds.list[2] = &l->buf;
    with.note = xf_note;
    with.kind_of = d->type->co->kind != NULL ? xf_kind : NULL;
    with.ctx = &f;
    with.work = l->work;
    with.room = DOC_LINK_WORK;
    rc = doc_ops_append(&x, &m->ops);
    if (rc == GE_OK)
        rc = doc_names_in(d, &x, &m->names);
    if (rc == GE_OK)
        rc = doc_who(d, &l->who, m->who, &who);
    if (rc == GE_OK)
        rc = doc_xf_lists(d->type->transform, &x, &l->fly, &with);
    if (rc == GE_OK)
        rc = doc_xf_lists(d->type->transform, &x, &l->buf, &with);
    l->last_n = 0;
    l->step_off = 0;
    if (rc == GE_OK) {
        tell_notes(d, &f.notes, m->who);
        tell_notes(d, &m->notes, m->who);
        rc = put_entry(d, JRS_REV, 1, m->rev, 0);
    }
    if (rc == GE_OK)
        rc = doc_apply_list(d, &x, JRF_REMOTE | JRF_NOUNDO, who, NULL);
    if (rc == GE_OK) {
        d->brk = 1;
        l->srv_rev = m->rev;
        if (l->undo.n + l->redo.n > 0 && x.n > 0) {
            p = (u8 *)mem_lock(x.h);
            for (off = 0; off < x.len; off = next) {
                next = (u16)(off + DOC_OPS_HEAD + gus_get16(p + off));
                p[off + 2] |= DOC_OTHERS;
            }
            mem_unlock(x.h);
            undo_room(l, (u16)GUS_MIN(2UL * x.len, 65000UL));
            if (l->undo.n > 0 && doc_ops_append(&l->undo, &x) != GE_OK)
                doc_ops_free(&l->undo);
            if (l->redo.n > 0 && doc_ops_append(&l->redo, &x) != GE_OK)
                doc_ops_free(&l->redo);
        }
        /* Not in the journal: a start from there finds it by itself. */
        if (l->buf.n + l->fly.n == 0)
            clean_now(d);
    }
    doc_ops_free(&x);
    doc_ops_free(&f.notes);
    if (rc == GE_OK || l->state == DOC_S_LOST)
        return GE_OK;
    /* With nothing of ours to take back it would fail for ever, and be asked for again
     * each time: this copy is not what the server has. */
    if (l->bad_rev == m->rev && l->buf.n + l->fly.n == 0) {
        doc_link_fail(d, DOC_L_BROKEN);
        return GE_OK;
    }
    l->bad_rev = m->rev;
    give_up(d, rc, m->who, 0);
    return GE_OK;
}

void doc_link_undone(Doc *d)
{
    DocLink *l = d->link;
    DocTold t;

    if (l->back_steps == 0)
        return;
    memset(&t, 0, sizeof t);
    t.what = DOC_L_BACK;
    t.why = l->back_why;
    t.steps = l->back_steps;
    t.who = l->back_who;
    l->back_steps = 0;
    l->host->tell(l->ctx, d, &t);
}

/* All that we missed has come. */
static void joined(Doc *d, const DocMsg *m)
{
    DocLink *l = d->link;

    l->state = DOC_S_SYNCED;
    /* After a power failure he can know more of ours than we do. */
    if (l->fly.n == 0)
        l->seq = GUS_MAX(l->seq, m->seq);
    if (l->rest_off != 0 && l->buf.n + l->fly.n == 0)
        (void)doc_link_more(d);
    settled(d);
    doc_link_undone(d);
    /* What he never got, in the form that it has by now. */
    l->flying = 0;
    if (l->fly.n > 0)
        send_fly(d);
}

/* Compares with the server's checksum, which goes only if nothing of ours is
 * under way. */
static void check(Doc *d, const DocMsg *m)
{
    DocLink *l = d->link;

    if (m->rev == l->srv_rev && l->buf.n + l->fly.n == 0 && l->rest_off == 0 &&
        d->type->checksum != NULL && d->type->checksum(d->model) != m->sum)
        doc_link_fail(d, DOC_L_DIVERGED);
}

int doc_link_msg(Doc *d, const DocMsg *m)
{
    DocLink *l = d->link;
    const int mine = l->flying && m->seq == l->seq;

    if (doc_busy || l->stepping)
        return GE_BUSY;
    if (l->state == DOC_S_LOST || l->state == DOC_S_DETACHED)
        return GE_OK;
    if (l->state == DOC_S_MERGE)
        return doc_merge_msg(d, m);
    switch (m->kind) {
    case DOC_M_ACK:
    case DOC_M_REMOTE:
        if (m->rev <= l->srv_rev)       /* we have had it */
            break;
        if (m->rev != l->srv_rev + 1)
            /* While waiting for a catch-up these are of the time before. */
            return l->state == DOC_S_RESYNC ? GE_OK : doc_link_ask(d);
        if (mine)
            ack(d, m);
        else if (m->kind == DOC_M_REMOTE)
            return remote(d, m);
        break;
    case DOC_M_NAK:
        if (mine)
            give_up(d, m->why, m->who, m->seq);
        break;
    case DOC_M_STALE:
        /* A batch is transformed here as the others' come in, so by now it is
         * based on what the server has. */
        if (mine && l->state == DOC_S_WAITING)
            send_fly(d);
        else if (m->seq == 0 && l->state == DOC_S_RESYNC)
            doc_merge_begin(d, 0);      /* asks for more, or finds no way */
        break;
    case DOC_M_JOINED:
        if (l->state == DOC_S_RESYNC && m->rev == l->srv_rev)
            joined(d, m);
        break;
    case DOC_M_CHECK:
        check(d, m);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

/* ================= undo and redo ================= */

/* The step has not been sent, and nothing came after it: it goes as if it had
 * never been. A list for undo that does not have it has nothing. */
int doc_link_cancel(Doc *d)
{
    DocLink *l = d->link;
    u16 off, next, n, at, before;
    u8 flags;
    int rc;

    if (doc_busy || l->stepping)
        return GE_BUSY;
    if (l->state == DOC_S_LOST)
        return GE_NOTFOUND;
    if (l->step_off == 0) {
        rc = doc_link_step(d, 0);
        doc_ops_free(&l->redo);
        return rc;
    }
    rc = doc_take_back(d, l->step_off, doc_journal_end(d), DOC_P_RESYNC);
    if (rc != GE_OK) {
        doc_link_fail(d, DOC_L_BROKEN);
        return rc;
    }
    if (l->step_at == 0) {
        doc_ops_free(&l->buf);
    } else {
        l->buf.len = l->step_at;
        l->buf.n = l->step_n;
    }
    for (off = n = at = before = 0; off < l->undo.len; off = next, n++) {
        flags = flags_at(&l->undo, off, &next);
        if (!(flags & (DOC_JOIN | DOC_OTHERS))) {
            at = off;
            before = n;
        }
    }
    if (at == 0) {
        doc_ops_free(&l->undo);
    } else {
        l->undo.len = at;
        l->undo.n = before;
    }
    l->last_n = 0;
    l->step_off = 0;
    d->brk = 1;
    return GE_OK;
}

/* Copies the bytes [from, to) of a list, n operations. */
static int copy_part(DocOps *to_list, const DocOps *l, u16 from, u16 to)
{
    DocOps part;
    u16 off, next;
    u8 *p;
    int rc;

    memset(&part, 0, sizeof part);
    if (from == to)
        return GE_OK;
    part.h = mem_alloc((u16)(to - from));
    if (part.h == 0)
        return GE_NOMEM;
    p = (u8 *)mem_lock(part.h);
    memcpy(p, (const u8 *)mem_lock(l->h) + from, (u16)(to - from));
    mem_unlock(l->h);
    part.len = (u16)(to - from);
    for (off = 0; off < part.len; off = next) {
        next = (u16)(off + DOC_OPS_HEAD + gus_get16(p + off));
        p[off + 2] &= (u8)~DOC_OTHERS;
        part.n++;
    }
    mem_unlock(part.h);
    rc = doc_ops_append(to_list, &part);
    doc_ops_free(&part);
    return rc;
}

/* Where the last step of a list begins; its offsets of our own operations from
 * there on, in a block that the caller frees. */
static int find_step(const DocOps *l, MemH *block, u16 *count)
{
    u16 off, next, n = 0;
    u8 flags;

    *block = mem_alloc((u16)GUS_MIN(2UL * l->n, MEM_BLOCK_MAX));
    if (*block == 0)
        return GE_NOMEM;
    for (off = 0; off < l->len; off = next) {
        flags = flags_at(l, off, &next);
        if (flags & DOC_OTHERS)
            continue;
        if (!(flags & DOC_JOIN))
            n = 0;
        if (2UL * n >= mem_size(*block))
            return GE_TOOBIG;
        ((u16 *)mem_lock(*block))[n++] = off;
        mem_unlock(*block);
    }
    *count = n;
    return n > 0 ? GE_OK : GE_NOTFOUND;
}

/* Carries the last step of a list over what the others did since: *todo gets what
 * is to be applied now, and in the list the step is gone. */
static int carry(Doc *d, DocOps *l, DocOps *todo)
{
    DocOps one, above;
    DocXf with;
    Xf f;
    MemH block = 0;
    u16 k = 0, from = 0, next, end = l->len, off, n;
    u8 *p;
    int rc = find_step(l, &block, &k);

    memset(&above, 0, sizeof above);
    memset(&with, 0, sizeof with);
    memset(&f, 0, sizeof f);
    f.kinds.d = d;
    f.kinds.list[0] = l;
    with.kind_of = d->type->co->kind != NULL ? xf_kind : NULL;
    with.ctx = &f;
    while (rc == GE_OK && k-- > 0) {
        from = ((u16 *)mem_lock(block))[k];
        mem_unlock(block);
        (void)flags_at(l, from, &next);
        memset(&one, 0, sizeof one);
        rc = copy_part(&one, l, from, next);
        /* Behind it: what came before the one after it, then the rest as if
         * that had never been. */
        if (rc == GE_OK && next < end) {
            DocOps b;

            memset(&b, 0, sizeof b);
            rc = copy_part(&b, l, next, end);
            if (rc == GE_OK)
                rc = doc_ops_append(&b, &above);
            doc_ops_free(&above);
            above = b;
        }
        if (rc == GE_OK)
            rc = doc_xf_lists(d->type->transform, &one, &above, &with);
        if (rc == GE_OK)
            rc = doc_ops_append(todo, &one);
        doc_ops_free(&one);
        end = from;
    }
    mem_free(block);
    if (rc == GE_OK) {
        /* What lies above now stands as if the step had never been made. */
        for (off = n = 0; off < end; off = next, n++)
            (void)flags_at(l, off, &next);
        l->len = end;
        l->n = n;
        if (above.n > 0 && l->n > 0) {
            p = (u8 *)mem_lock(above.h);
            for (off = 0; off < above.len; off = next) {
                next = (u16)(off + DOC_OPS_HEAD + gus_get16(p + off));
                p[off + 2] |= DOC_OTHERS;
            }
            mem_unlock(above.h);
            rc = doc_ops_append(l, &above);
        }
        if (l->n == 0 || rc != GE_OK)
            doc_ops_free(l);
    }
    doc_ops_free(&above);
    return rc;
}

/* Applies one of them. */
static int step_one(Doc *d, const DocOps *todo, u16 *off, int redo, int join)
{
    DocDone done;
    const u8 *op;
    u8 *buf, flags;
    u16 n;
    int rc = GE_OK, jflags;

    if (doc_ops_at((const u8 *)mem_lock(todo->h), todo->len, *off, &op, &n,
                   &flags) == 0)
        rc = GE_FORMAT;
    buf = rc == GE_OK ? (u8 *)mem_palloc(n) : NULL;
    if (buf != NULL)
        memcpy(buf, op, n);
    mem_unlock(todo->h);
    if (buf == NULL)
        return rc != GE_OK ? rc : GE_NOMEM;
    *off = (u16)(*off + DOC_OPS_HEAD + n);
    rc = doc_in_full(d, &buf, &n);
    jflags = (redo ? JRF_REDO : JRF_UNDO) | (join ? JRF_JOIN : 0) |
             (flags & DOC_DERIVED ? JRF_DERIVED : 0);
    if (rc == GE_OK)
        rc = doc_apply_as(d, buf, n, jflags,
                          redo ? DOC_FROM_REDO : DOC_FROM_UNDO, 0, &done);
    if (rc == GE_OK && done.len > 0)
        doc_link_did(d, done.len, done.off, jflags,
                     redo ? DOC_FROM_REDO : DOC_FROM_UNDO);
    mem_pfree(buf);
    return rc == GE_OK ? done.len > 0 : rc;
}

int doc_link_step(Doc *d, int redo)
{
    DocLink *l = d->link;
    DocOps *list = redo ? &l->redo : &l->undo, todo;
    u16 off = 0;
    int rc, did = 0, kept = 0;

    if (doc_busy || l->stepping)
        return GE_BUSY;
    if (list->n == 0)
        return GE_NOTFOUND;
    memset(&todo, 0, sizeof todo);
    l->last_n = 0;
    rc = carry(d, list, &todo);
    if (rc == DOC_XF_REFUSE || rc == GE_TOOBIG || rc == GE_FORMAT) {
        /* The steps before it could be had only through this one. */
        doc_ops_free(list);
        doc_ops_free(&todo);
        tell(d, DOC_L_KEPT, NULL);
        kept = 1;
        rc = GE_OK;
    }
    l->stepping = 1;
    while (rc == GE_OK && off < todo.len) {
        rc = step_one(d, &todo, &off, redo, did);
        if (rc > 0) {
            did = 1;
            rc = GE_OK;
        }
    }
    l->stepping = 0;
    if (rc == GE_OK && !did && !kept)
        tell(d, DOC_L_GONE, NULL);
    doc_ops_free(&todo);
    d->brk = 1;
    l->last_n = 0;
    if (did)
        doc_lose_saved(d);
    if (rc != GE_OK && did) {
        /* Half of it is done: that goes the other way again. */
        doc_ops_free(list);
        if (doc_link_step(d, !redo) != GE_OK)
            doc_ops_free(redo ? &l->undo : &l->redo);
        doc_ops_free(list);
    }
    return rc;
}
