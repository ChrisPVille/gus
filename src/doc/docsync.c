/* docsync.c -- documents that several people change: what the client's side
 * (doclink.c) and the server's (docserv.c) share, and the resync
 * (docs/phase3/transform.md, 3.6). Nothing here runs for a key. */
#include "doc_int.h"
#include "doclink.h"
#include "guscore.h"
#include <string.h>

/* ================= applying a list ================= */

u8 *doc_ops_copy(const DocOps *l, u16 off, u16 *n, u8 *flags, u16 *next)
{
    const u8 *op;
    u8 *buf = NULL;

    *next = doc_ops_at((const u8 *)mem_lock(l->h), l->len, off, &op, n, flags);
    if (*next != 0) {
        buf = (u8 *)mem_palloc(*n);
        if (buf != NULL)
            memcpy(buf, op, *n);
    }
    mem_unlock(l->h);
    return buf;
}

/* One operation is too long in full, since the model holds more where it writes
 * than that of whoever made it: cut in two, and again if need be. */
static int apply_cut(Doc *d, const u8 *op, u16 n, int jflags, u32 author,
                     DocOps *done)
{
    DocOps todo, next;
    DocDone one;
    u8 *buf, *half, flags;
    u16 len, off;
    int rc, k;

    memset(&todo, 0, sizeof todo);
    rc = doc_ops_add(&todo, op, n, 0);
    half = (u8 *)mem_palloc(DOC_OP_MAX);
    if (rc == GE_OK && half == NULL)
        rc = GE_NOMEM;
    while (rc == GE_OK && todo.n > 0) {
        buf = doc_ops_copy(&todo, 0, &n, &flags, &off);
        if (buf == NULL) {
            rc = GE_NOMEM;
            break;
        }
        memset(&next, 0, sizeof next);
        rc = doc_apply_as(d, buf, n, jflags, DOC_FROM_REMOTE, author, &one);
        if (rc == GE_TOOBIG) {
            for (rc = k = 0; k < 2 && rc == GE_OK; k++) {
                rc = d->type->co->cut(buf, n, k, half, DOC_OP_MAX, &len);
                if (rc == GE_OK)
                    rc = doc_ops_add(&next, half, len, 0);
            }
        } else if (rc == GE_OK && one.len > 0) {
            if (done != NULL)
                rc = doc_ops_bare(done, d->type->bare, doc_opfull, one.len,
                                  (u8)(jflags & JRF_JOIN ? DOC_JOIN : 0));
            jflags |= JRF_JOIN;
        }
        mem_pfree(buf);
        /* What is left comes behind the halves. */
        while (rc == GE_OK && off < todo.len) {
            buf = doc_ops_copy(&todo, off, &n, &flags, &off);
            rc = buf != NULL ? doc_ops_add(&next, buf, n, 0) : GE_NOMEM;
            mem_pfree(buf);
        }
        doc_ops_free(&todo);
        todo = next;
    }
    mem_pfree(half);
    doc_ops_free(&todo);
    return rc;
}

int doc_in_full(Doc *d, u8 **buf, u16 *n)
{
    const DocCo *co = d->type->co;
    u8 *out;
    u16 len = 0;
    int rc;

    if (co->whole == NULL)
        return GE_OK;
    out = (u8 *)mem_palloc(DOC_OP_MAX);
    if (out == NULL)
        return GE_NOMEM;
    rc = co->whole(d->model, *buf, *n, out, DOC_OP_MAX, &len);
    if (rc == GE_OK && len > 0) {
        mem_pfree(*buf);
        *buf = out;
        *n = len;
    } else {
        mem_pfree(out);
    }
    return rc;
}

int doc_apply_list(Doc *d, const DocOps *x, int jflags, u32 author,
                   DocOps *done)
{
    DocDone one;
    u8 *buf, flags;
    u16 off = 0, n;
    int rc = GE_OK, jf;

    while (rc == GE_OK && off < x->len) {
        buf = doc_ops_copy(x, off, &n, &flags, &off);
        if (buf == NULL)
            return off == 0 ? GE_FORMAT : GE_NOMEM;
        jf = jflags | (flags & DOC_JOIN ? JRF_JOIN : 0) |
             (flags & DOC_DERIVED ? JRF_DERIVED : 0);
        one.len = 0;
        if (done != NULL && d->type->co->clash != NULL)
            rc = d->type->co->clash(d->model, buf, n);
        if (rc == GE_OK && done != NULL)
            rc = doc_in_full(d, &buf, &n);
        if (rc == GE_OK)
            rc = doc_apply_as(d, buf, n, jf, DOC_FROM_REMOTE, author, &one);
        if (rc == GE_TOOBIG && d->type->co->cut != NULL)
            rc = apply_cut(d, buf, n, jf, author, done);
        else if (rc == GE_OK && one.len > 0 && done != NULL)
            rc = doc_ops_bare(done, d->type->bare, doc_opfull, one.len,
                              (u8)(flags & (DOC_JOIN | DOC_DERIVED)));
        mem_pfree(buf);
    }
    return rc;
}

/* ================= names with numbers ================= */

typedef struct Words {
    Doc *d;
    i16 map[256];               /* in: what a number is here, -1: not given */
    u8 seen[32];                /* out: those met, a bit each */
} Words;

static int word_in(void *ctx, int id)
{
    const Words *w = (const Words *)ctx;

    return id >= 0 && id < 256 && w->map[id] >= 0 ? w->map[id] : GE_FORMAT;
}

static int word_seen(void *ctx, int id)
{
    Words *w = (Words *)ctx;

    if (id < 0 || id > 255)
        return GE_FORMAT;
    w->seen[id >> 3] |= (u8)(1 << (id & 7));
    return id;
}

/* Calls words() for all operations of a list. */
static int all_words(DocOps *l, const DocCo *co,
                     int (*fn)(void *ctx, int id), Words *w)
{
    u8 *buf, *p, flags;
    u16 off = 0, next, n;
    int rc = GE_OK;

    for (; rc == GE_OK && off < l->len; off = next) {
        buf = doc_ops_copy(l, off, &n, &flags, &next);
        if (buf == NULL)
            return next == 0 ? GE_FORMAT : GE_NOMEM;
        rc = co->words(buf, n, fn, w);
        if (rc == GE_OK) {
            p = (u8 *)mem_lock(l->h);
            memcpy(p + off + DOC_OPS_HEAD, buf, n);
            mem_unlock(l->h);
        }
        mem_pfree(buf);
    }
    return rc;
}

/* Whether an operation of the list may hold the number of a name. What the type
 * cannot tell is found by going through them. */
static int has_words(const DocOps *l, const DocCo *co)
{
    const u8 *p, *op;
    u8 flags;
    u16 off = 0, n;
    int k = 0;

    if (co->look == NULL)
        return l->len > 0;
    if (l->len == 0)
        return 0;
    p = (const u8 *)mem_lock(l->h);
    while (k == 0 && off < l->len) {
        off = doc_ops_at(p, l->len, off, &op, &n, &flags);
        k = off != 0 ? co->look(op, n) : GE_FORMAT;
        if (k > 0)
            k &= DOC_LOOK_WORDS;
        if (off == 0)
            break;
    }
    mem_unlock(l->h);
    return k != 0;
}

int doc_names_in(Doc *d, DocOps *l, const DocOps *names)
{
    const DocCo *co = d->type->co;
    char name[33];
    const u8 *p;
    u8 flags, no;
    u16 off = 0, n;
    Words *w;
    int rc = GE_OK, i;

    if (co->words == NULL || !has_words(l, co))
        return GE_OK;
    w = (Words *)mem_palloc(sizeof *w);
    if (w == NULL)
        return GE_NOMEM;
    memset(w->map, 0xFF, sizeof w->map);
    while (rc == GE_OK && off < names->len) {
        off = doc_ops_at((const u8 *)mem_lock(names->h), names->len, off, &p,
                         &n, &flags);
        if (off == 0 || n < 2 || n > sizeof name) {
            rc = GE_FORMAT;
        } else {
            no = p[0];
            memcpy(name, p + 1, n - 1);
            name[n - 1] = '\0';
        }
        mem_unlock(names->h);
        if (rc == GE_OK) {
            i = co->word_id(d->model, name);
            w->map[no] = (i16)i;
            rc = i < 0 ? i : GE_OK;
        }
    }
    if (rc == GE_OK)
        rc = all_words(l, co, word_in, w);
    mem_pfree(w);
    return rc;
}

static int names_of(Doc *d, const DocOps *l, DocOps *names)
{
    const DocCo *co = d->type->co;
    DocOps same = *l;               /* word_seen changes nothing */
    u8 rec[1 + 32];
    const char *s;
    Words *w;
    int rc, i;
    u16 n;

    w = (Words *)mem_pcalloc(sizeof *w);
    if (w == NULL)
        return GE_NOMEM;
    rc = all_words(&same, co, word_seen, w);
    for (i = 0; i < 256 && rc == GE_OK; i++) {
        if (w->seen[i >> 3] == 0)
            i |= 7;
        if (!(w->seen[i >> 3] & (1 << (i & 7))))
            continue;
        s = co->word(d->model, i);
        if (s == NULL) {
            rc = GE_FORMAT;
            break;
        }
        n = (u16)GUS_MIN(strlen(s), 32);
        rec[0] = (u8)i;
        memcpy(rec + 1, s, n);
        rc = doc_ops_add(names, rec, (u16)(n + 1), 0);
    }
    mem_pfree(w);
    return rc;
}

int doc_names_out(Doc *d, const DocOps *l, DocOps *names)
{
    const DocCo *co = d->type->co;

    return co->words != NULL && has_words(l, co) ? names_of(d, l, names) : GE_OK;
}

/* ================= authors ================= */

int doc_author_of(Doc *d, const char *name, u32 *index)
{
    char want[32];
    JrReader jr;
    JrEntry e;
    JrHead h;
    u32 i, len, next = 1, found = 0;
    const u8 *p, *end;
    int k, rc;

    (void)gus_strlcpy(want, name[0] != '\0' ? name : "?", sizeof want);
    rc = jr_write(&d->j);
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, d->j.f, 0, d->j.size);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &h);
    while (rc == GE_OK && (rc = jr_brief(&jr, &e)) == GE_OK) {
        if (e.kind != JR_AUTHOR)
            continue;
        p = e.data;
        end = p + e.n;
        k = gus_vget(p, end, &i);
        if (k == 0)
            continue;
        p += k;
        if (i >= next)
            next = i + 1;
        k = gus_vget(p, end, &len);
        p += k;
        if (k != 0 && len == (u32)(end - p) && len == strlen(want) &&
            memcmp(p, want, (u16)len) == 0)
            found = i;
    }
    if (rc != GE_EOF)
        return rc;
    rc = GE_OK;
    if (found == 0) {
        found = next;
        rc = doc_put_name(d, found, want);
    }
    *index = found;
    return rc;
}

int doc_who(Doc *d, DocWho *w, const char *name, u32 *index)
{
    DocWhoOne *one;
    char want[32];
    u8 k;
    int rc;

    (void)gus_strlcpy(want, name, sizeof want);
    for (k = 0; k < w->n; k++)
        if (strcmp(w->one[k].name, want) == 0) {
            *index = w->one[k].index;
            return GE_OK;
        }
    rc = doc_author_of(d, name, index);
    if (rc != GE_OK)
        return rc;
    if (w->n == w->room && w->room < DOC_WHO) {
        one = (DocWhoOne *)mem_palloc((u16)((w->room + 4) * sizeof *one));
        if (one == NULL)
            return GE_OK;               /* then the journal is asked again */
        if (w->n > 0)
            memcpy(one, w->one, w->n * sizeof *one);
        mem_pfree(w->one);
        w->one = one;
        w->room = (u8)(w->room + 4);
    }
    k = w->n < w->room ? w->n++ : w->next;
    if (w->n == DOC_WHO)
        w->next = (u8)((k + 1) % DOC_WHO);
    memcpy(w->one[k].name, want, sizeof want);
    w->one[k].index = *index;
    return GE_OK;
}

void doc_who_free(DocWho *w)
{
    mem_pfree(w->one);
    memset(w, 0, sizeof *w);
}

/* ================= for the transform ================= */

int doc_kind_of(const DocKinds *k, u16 id)
{
    const DocCo *co = k->d->type->co;
    const DocOps *l;
    const u8 *p, *op;
    u8 flags;
    u16 off, n;
    u16 i;
    int kind = co->kind(k->d->model, id);

    for (i = 0; i < GUS_COUNT(k->list) && kind < 0; i++) {
        l = k->list[i];
        if (l == NULL || l->n == 0)
            continue;
        p = (const u8 *)mem_lock(l->h);
        for (off = 0; off < l->len && kind < 0; ) {
            off = doc_ops_at(p, l->len, off, &op, &n, &flags);
            if (off == 0)
                break;
            kind = co->op_kind(op, n, id);
        }
        mem_unlock(l->h);
    }
    return kind;
}

void doc_note_put(DocOps *l, int what, const u8 *key, u16 klen, const u8 *value,
                  u16 vlen, u8 flags)
{
    u8 rec[2 + DOC_NOTE_KEY + DOC_NOTE_MAX];

    klen = GUS_MIN(klen, DOC_NOTE_KEY);
    vlen = GUS_MIN(vlen, DOC_NOTE_MAX);
    rec[0] = (u8)what;
    rec[1] = (u8)klen;
    if (klen > 0)
        memcpy(rec + 2, key, klen);
    if (vlen > 0)
        memcpy(rec + 2 + klen, value, vlen);
    /* Without memory the user is not told, no more. */
    (void)doc_ops_add(l, rec, (u16)(2 + klen + vlen), flags);
}

/* ================= resync ================= */

/* What an operation of a colleague has cut in two counts once. */
u16 doc_ops_steps(const DocOps *l)
{
    const u8 *p;
    u16 off, k = 0;

    if (l->n == 0)
        return 0;
    p = (const u8 *)mem_lock(l->h);
    for (off = 0; off < l->len;
         off = (u16)(off + DOC_OPS_HEAD + gus_get16(p + off)))
        if (off == 0 || !(p[off + 2] & DOC_JOIN))
            k++;
    mem_unlock(l->h);
    return k;
}

void doc_resync(Doc *d, int why, const char *who)
{
    DocLink *l = d->link;
    const u32 from = l->clean_off, to = doc_journal_end(d);
    int rc = from != 0 ? GE_OK : GE_NOTFOUND;

    l->back_steps = (u16)(l->back_steps + doc_ops_steps(&l->fly) +
                          doc_ops_steps(&l->buf));
    l->back_why = (u8)(why < 0 ? -why : 0);
    (void)gus_strlcpy(l->back_who, who, sizeof l->back_who);
    if (rc == GE_OK)
        rc = jr_server(&d->j, d->rev, d->clock, d->author, JRS_BACK, 1,
                       l->clean_rev, 0, 0);
    if (rc == GE_OK)
        rc = doc_take_back(d, from, to, DOC_P_RESYNC);
    if (rc == GE_OK)
        rc = jr_server(&d->j, d->rev, d->clock, d->author, JRS_CLEAN, 1,
                       l->clean_rev, 0, 0);
    if (rc != GE_OK || l->state == DOC_S_LOST) {
        doc_link_fail(d, DOC_L_BROKEN);
        return;
    }
    doc_ops_free(&l->fly);
    doc_ops_free(&l->buf);
    doc_ops_free(&l->undo);
    doc_ops_free(&l->redo);
    l->last_n = l->flying = 0;
    l->step_off = 0;
    l->srv_rev = l->clean_rev;
    l->clean_off = doc_journal_end(d);
    d->brk = 1;
    (void)doc_link_ask(d);
}
