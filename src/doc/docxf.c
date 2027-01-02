/* docxf.c -- the transform of lists of operations, over the function that a type
 * has for two (SY-9, docs/phase3/transform.md, 1.4). */
#include "docxf.h"
#include "guscore.h"
#include <string.h>

/* One call of doc_xf_lists(). */
typedef struct XfRun {
    DocTransform fn;
    const DocXf *with;
    DocXf x;
    DocOps *out[2];         /* where emit puts what the two sides become; NULL:
                             * nobody wants it */
    int rc;                 /* the first error of emit */
    MemH in;                /* copy of the two operations at hand */
    MemH work;
} XfRun;

/* ---- lists ---- */

void doc_ops_free(DocOps *l)
{
    mem_free(l->h);
    l->h = 0;
    l->len = l->n = 0;
}

u16 doc_ops_at(const u8 *p, u16 len, u16 off, const u8 **op, u16 *n, u8 *flags)
{
    if (off > len || len - off <= DOC_OPS_HEAD)
        return 0;
    *n = gus_get16(p + off);
    *flags = p[off + 2];
    *op = p + off + DOC_OPS_HEAD;
    if (*n == 0 || *n > DOC_OP_MAX || *n > len - off - DOC_OPS_HEAD)
        return 0;
    return (u16)(off + DOC_OPS_HEAD + *n);
}

/* Room for an operation of n bytes, and some more: lists grow by one
 * operation after the other. */
static int ops_room(DocOps *l, u16 n)
{
    u32 need = (u32)l->len + DOC_OPS_HEAD + n;
    u32 want = need + need / 2 + 16;

    if (need > MEM_BLOCK_MAX)
        return GE_TOOBIG;
    if (want > MEM_BLOCK_MAX)
        want = MEM_BLOCK_MAX;
    if (l->h == 0) {
        l->h = mem_alloc((u16)want);
        if (l->h == 0)
            l->h = mem_alloc((u16)need);
        return l->h != 0 ? GE_OK : GE_NOMEM;
    }
    if (need <= mem_size(l->h) || mem_resize(l->h, (u16)want) == GE_OK)
        return GE_OK;
    return mem_resize(l->h, (u16)need);
}

/* Puts an operation behind the last one; there is room. */
static void ops_put(DocOps *l, const u8 *op, u16 n, u8 flags)
{
    u8 *p = (u8 *)mem_lock(l->h) + l->len;

    gus_put16(p, n);
    p[2] = flags;
    memcpy(p + DOC_OPS_HEAD, op, n);
    mem_unlock(l->h);
    l->len = (u16)(l->len + DOC_OPS_HEAD + n);
    l->n++;
}

int doc_ops_add(DocOps *l, const u8 *op, u16 n, u8 flags)
{
    int rc;

    if (n == 0 || n > DOC_OP_MAX)
        return GE_RANGE;
    rc = ops_room(l, n);
    if (rc == GE_OK)
        ops_put(l, op, n, flags);
    return rc;
}

int doc_ops_bare(DocOps *l, int (*bare)(const u8 *op, u16 n, u8 *out, u16 cap,
                                        u16 *outlen),
                 const u8 *op, u16 n, u8 flags)
{
    u8 *p;
    u16 len = 0;
    int rc = n == 0 || n > DOC_OP_MAX ? GE_RANGE : ops_room(l, n);

    if (rc != GE_OK)
        return rc;
    p = (u8 *)mem_lock(l->h) + l->len;
    rc = bare(op, n, p + DOC_OPS_HEAD, n, &len);
    if (rc == GE_OK && len > 0) {
        gus_put16(p, len);
        p[2] = flags;
        l->len = (u16)(l->len + DOC_OPS_HEAD + len);
        l->n++;
    }
    mem_unlock(l->h);
    return rc;
}

/* The size of the operation at off; the offset of the next one or 0. */
static u16 ops_size(const DocOps *l, u16 off, u16 *n)
{
    const u8 *op;
    u8 flags;
    u16 next = doc_ops_at((const u8 *)mem_lock(l->h), l->len, off, &op, n,
                          &flags);

    mem_unlock(l->h);
    return next;
}

/* Appends the operation at off of another list. */
static int ops_copy(DocOps *to, const DocOps *from, u16 off)
{
    const u8 *op;
    u8 flags;
    u16 n;
    int rc;

    if (ops_size(from, off, &n) == 0)
        return GE_FORMAT;
    rc = ops_room(to, n);
    if (rc != GE_OK)
        return rc;
    (void)doc_ops_at((const u8 *)mem_lock(from->h), from->len, off, &op, &n,
                     &flags);
    ops_put(to, op, n, flags);
    mem_unlock(from->h);
    return GE_OK;
}

int doc_ops_append(DocOps *to, const DocOps *from)
{
    u32 len = (u32)to->len + from->len;
    int rc;

    if (from->len == 0)
        return GE_OK;
    if (len > MEM_BLOCK_MAX)
        return GE_TOOBIG;
    rc = ops_room(to, (u16)(from->len - DOC_OPS_HEAD));
    if (rc != GE_OK)
        return rc;
    memcpy((u8 *)mem_lock(to->h) + to->len, mem_lock(from->h), from->len);
    mem_unlock(from->h);
    mem_unlock(to->h);
    to->len = (u16)len;
    to->n = (u16)(to->n + from->n);
    return GE_OK;
}

/* When the first operation of an undo step has come to nothing, the one after it
 * begins the step: else that would be part of the step before. An operation with
 * these flags has given what `out` has from offset was on; *lost says that
 * a step still has no first operation. */
static void keep_first(DocOps *out, u16 was, u8 flags, int *lost)
{
    u8 *p;

    if (!(flags & DOC_JOIN))
        *lost = 1;
    if (out->len == was)
        return;
    if (*lost) {
        p = (u8 *)mem_lock(out->h) + was;
        p[2] = (u8)(p[2] & ~DOC_JOIN);
        mem_unlock(out->h);
    }
    *lost = 0;
}

static u8 ops_flags(const DocOps *l, u16 off)
{
    const u8 flags = ((const u8 *)mem_lock(l->h))[off + 2];

    mem_unlock(l->h);
    return flags;
}

/* ---- two operations ---- */

static int xf_emit(void *ctx, int side, const u8 *op, u16 n, u8 flags)
{
    XfRun *r = (XfRun *)ctx;
    DocOps *out = r->out[side != DOC_XF_A];
    int rc = out != NULL ? doc_ops_add(out, op, n, flags) : GE_OK;

    if (r->rc == GE_OK)
        r->rc = rc;
    return rc;
}

static void xf_note(void *ctx, int what, int loser, const u8 *key, u16 klen,
                    const u8 *value, u16 vlen)
{
    const DocXf *with = ((XfRun *)ctx)->with;

    with->note(with->ctx, what, loser, key, klen, value, vlen);
}

static int xf_kind_of(void *ctx, u16 id)
{
    const DocXf *with = ((XfRun *)ctx)->with;

    return with->kind_of(with->ctx, id);
}

/* Makes *h a block of n bytes or more. What was in it is lost. */
static int xf_block(MemH *h, u16 n)
{
    if (*h != 0 && mem_size(*h) >= n)
        return GE_OK;
    mem_free(*h);
    *h = mem_alloc(n);
    return *h != 0 ? GE_OK : GE_NOMEM;
}

/* The operation of `a` at aoff against that of `b` at boff; what they become is
 * appended to aout and bout. The type's function gets copies, so that
 * the blocks of the lists can move while it emits. */
static int xf_pair(XfRun *r, const DocOps *a, u16 aoff, const DocOps *b,
                   u16 boff, DocOps *aout, DocOps *bout)
{
    const u8 *op;
    u8 *p;
    u8 af, bf;
    u16 an, bn;
    u32 room;
    int rc, mine;

    if (ops_size(a, aoff, &an) == 0 || ops_size(b, boff, &bn) == 0)
        return GE_FORMAT;
    room = GUS_MIN(2 * ((u32)an + bn) + 512, 2UL * DOC_OP_MAX);
    r->x.room = (u16)room;
    mine = r->with != NULL && r->with->work != NULL &&
           room + an + bn <= r->with->room;
    if (mine) {
        r->x.work = r->with->work;
        p = r->x.work + r->x.room;
    } else {
        rc = xf_block(&r->in, (u16)(an + bn));
        if (rc == GE_OK)
            rc = xf_block(&r->work, r->x.room);
        if (rc != GE_OK)
            return rc;
        p = (u8 *)mem_lock(r->in);
    }
    (void)doc_ops_at((const u8 *)mem_lock(a->h), a->len, aoff, &op, &an, &af);
    memcpy(p, op, an);
    mem_unlock(a->h);
    (void)doc_ops_at((const u8 *)mem_lock(b->h), b->len, boff, &op, &bn, &bf);
    memcpy(p + an, op, bn);
    mem_unlock(b->h);
    r->out[DOC_XF_A] = aout;
    r->out[DOC_XF_B] = bout;
    r->x.only_b = (u8)(aout == NULL && room <= DOC_OP_MAX);
    if (!mine)
        r->x.work = (u8 *)mem_lock(r->work);
    rc = r->fn(p, an, af, p + an, bn, bf, &r->x);
    if (!mine) {
        mem_unlock(r->work);
        mem_unlock(r->in);
    }
    return rc != GE_OK ? rc : r->rc;
}

/* ---- lists against lists ---- */

/* One operation, that of `from` at foff, goes through a whole list of the other
 * side. The list becomes *out, the operation *one; both are empty at first, and
 * the caller frees them, also after an error.
 * side: that of the list. With A this is list_one() of the design, with B it is
 * one_list(). While the operation is still one it goes through the list pair by
 * pair. Once it has become several, each operation of the list goes
 * through those in turn: the same with the sides changed, one level deeper. */
static int xf_through(XfRun *r, int side, const DocOps *list,
                      const DocOps *from, u16 foff, DocOps *out, DocOps *one,
                      int depth)
{
    DocOps next, part;
    u16 off, end, n, was;
    int rc, lost = 0;

    if (depth > DOC_XF_DEPTH)
        return DOC_XF_REFUSE;
    rc = ops_copy(one, from, foff);
    for (off = 0; rc == GE_OK && off < list->len; off = end) {
        end = ops_size(list, off, &n);
        if (end == 0)
            return GE_FORMAT;
        was = out->len;
        if (one->n == 0) {
            rc = ops_copy(out, list, off);
            keep_first(out, was, ops_flags(list, off), &lost);
            continue;
        }
        memset(&next, 0, sizeof next);
        if (one->n > 1) {
            memset(&part, 0, sizeof part);
            rc = xf_through(r, !side, one, list, off, &next, &part, depth + 1);
            if (rc == GE_OK)
                rc = doc_ops_append(out, &part);
            doc_ops_free(&part);
        } else if (side == DOC_XF_A)
            rc = xf_pair(r, list, off, one, 0, out, &next);
        else
            rc = xf_pair(r, one, 0, list, off, &next, out);
        if (rc == GE_OK)
            keep_first(out, was, ops_flags(list, off), &lost);
        doc_ops_free(one);
        *one = next;
    }
    return rc;
}

static void xf_begin(XfRun *r, DocTransform fn, const DocXf *with)
{
    memset(r, 0, sizeof *r);
    r->fn = fn;
    r->with = with;
    r->x.emit = xf_emit;
    if (with != NULL && with->note != NULL)
        r->x.note = xf_note;
    if (with != NULL && with->kind_of != NULL)
        r->x.kind_of = xf_kind_of;
    r->x.ctx = r;
}

int doc_xf_lists(DocTransform fn, DocOps *a, DocOps *b, const DocXf *with)
{
    XfRun r;
    DocOps as, next, bs, one;       /* as: what a has become so far */
    u16 off = 0, end, n, was;
    int rc = GE_OK, lost = 0;

    if (a->n == 0 || b->n == 0)
        return GE_OK;
    xf_begin(&r, fn, with);
    memset(&bs, 0, sizeof bs);
    as = *a;
    while (rc == GE_OK && off < b->len) {
        end = ops_size(b, off, &n);
        if (end == 0) {
            rc = GE_FORMAT;
            break;
        }
        memset(&next, 0, sizeof next);
        memset(&one, 0, sizeof one);
        rc = xf_through(&r, DOC_XF_A, &as, b, off, &next, &one, 1);
        if (as.h != a->h)
            doc_ops_free(&as);
        as = next;
        was = bs.len;
        if (rc == GE_OK)
            rc = doc_ops_append(&bs, &one);
        if (rc == GE_OK)
            keep_first(&bs, was, ops_flags(b, off), &lost);
        doc_ops_free(&one);
        off = end;
    }
    mem_free(r.in);
    mem_free(r.work);
    if (rc != GE_OK) {
        if (as.h != a->h)
            doc_ops_free(&as);
        doc_ops_free(&bs);
        return rc;
    }
    doc_ops_free(a);
    doc_ops_free(b);
    if (as.h != 0)
        (void)mem_resize(as.h, as.len);     /* gives back what was spare */
    if (bs.h != 0)
        (void)mem_resize(bs.h, bs.len);
    *a = as;
    *b = bs;
    return GE_OK;
}

#define SHORT ((DOC_OP_MAX - 512) / 2)      /* then room <= DOC_OP_MAX */

int doc_xf_over(DocTransform fn, const DocOps *a, u16 off, u16 end, DocOps *b,
                DocOps *spare, const DocXf *with)
{
    XfRun r;
    DocOps next, rest;
    u16 n, to;
    int rc = GE_OK;

    if (off == end || b->n == 0)
        return GE_OK;
    xf_begin(&r, fn, with);
    /* While it is one operation: as nearly always. Not with long ones: what is too
     * big for the sender, who needs both sides, has to be refused here, too. */
    for (; rc == GE_OK && off < end && b->n == 1 &&
           (u32)(end - off) + b->len <= SHORT; off = to) {
        to = ops_size(a, off, &n);
        if (to == 0 || to > end) {
            rc = GE_FORMAT;
            break;
        }
        next = *spare;
        rc = xf_pair(&r, a, off, b, 0, NULL, &next);
        *spare = *b;
        spare->len = spare->n = 0;
        *b = next;
    }
    mem_free(r.in);
    mem_free(r.work);
    if (rc != GE_OK || off == end || b->n == 0)
        return rc;
    /* Its operations go one after the other through what those before them have
     * left of a. */
    memset(&rest, 0, sizeof rest);
    for (; rc == GE_OK && off < end; off = to) {
        to = ops_size(a, off, &n);
        rc = to != 0 && to <= end ? ops_copy(&rest, a, off) : GE_FORMAT;
    }
    if (rc == GE_OK)
        rc = doc_xf_lists(fn, &rest, b, with);
    doc_ops_free(&rest);
    return rc;
}
