/* recop.c -- operations on record sets, drafts. The formats are described in
 * rec_int.h. */
#include "rec_int.h"
#include <string.h>

/* ================= reading an operation ================= */

static int get_text(const u8 **p, const u8 *end, RecOpText *t)
{
    u32 n;
    int k = gus_vget(*p, end, &n);

    if (k <= 0 || n > (u32)(end - *p - k))
        return GE_FORMAT;
    t->p = *p + k;
    t->n = (u16)n;
    *p = t->p + n;
    return GE_OK;
}

static int get_num(const u8 **p, const u8 *end, u32 *v)
{
    int k = gus_vget(*p, end, v);

    if (k <= 0)
        return GE_FORMAT;
    *p += k;
    return GE_OK;
}

int rec_op_read(RecOp *o, const u8 *op, u16 n)
{
    const u8 *p = op + 1, *end = op + n;
    int full, rc = GE_OK;

    memset(o, 0, sizeof *o);
    if (n < 2)
        return GE_FORMAT;
    o->kind = op[0];
    full = o->kind < 'a';
    switch (o->kind) {
    case 'A':
    case 'D':
        rc = get_num(&p, end, &o->id);
        o->old.p = o->new_.p = p;
        o->old.n = o->new_.n = (u16)(end - p);
        p = end;
        break;
    case 'B':
    case 'C':
        rc = get_num(&p, end, &o->id);
        o->new_.p = p;
        o->new_.n = (u16)(end - p);
        if (rc == GE_OK && (p == end || end[-1] != '\n'))
            rc = GE_FORMAT;
        p = end;
        break;
    case 's':
    case 'S':
        rc = get_num(&p, end, &o->id);
        if (rc == GE_OK)
            rc = get_num(&p, end, &o->field);
        break;
    case 'p':
    case 'P':
        rc = get_text(&p, end, &o->key);
        if (rc == GE_OK && (o->key.n == 0 || o->key.n >= REC_NAME_MAX))
            rc = GE_FORMAT;
        break;
    case 'f':
    case 'F':
        rc = get_num(&p, end, &o->field);
        break;
    default:
        return GE_FORMAT;
    }
    if (rc != GE_OK || (o->kind >= 'A' && o->kind <= 'D'))
        return rc;
    if (full)
        rc = get_text(&p, end, &o->old);
    if (rc == GE_OK)
        rc = get_text(&p, end, &o->new_);
    if (rc == GE_OK && (p != end || o->field >= 256))
        rc = GE_FORMAT;
    return rc;
}

int rec_op_kind(const u8 *op, u16 n, u32 *id)
{
    RecOp o;
    int rc = rec_op_read(&o, op, n);

    *id = o.id;
    return rc == GE_OK ? o.kind : rc;
}

/* ================= writing one ================= */

static void put_text(IoWr *w, const RecOpText *t)
{
    io_put_varint(w, t->n);
    io_write(w, t->p, t->n);
}

int rec_op_write(const RecOp *o, u8 *out, u16 cap, u16 *outlen)
{
    IoWr w;

    io_wr_mem(&w, out, cap);
    io_putc(&w, o->kind);
    switch (o->kind) {
    case 'A':
    case 'D':
        io_put_varint(&w, o->id);
        io_write(&w, o->kind == 'A' ? o->new_.p : o->old.p,
                 o->kind == 'A' ? o->new_.n : o->old.n);
        *outlen = w.len;
        return w.err;
    case 'B':
    case 'C':
        io_put_varint(&w, o->id);
        io_write(&w, o->new_.p, o->new_.n);
        *outlen = w.len;
        return w.err;
    case 's':
    case 'S':
        io_put_varint(&w, o->id);
        io_put_varint(&w, o->field);
        break;
    case 'p':
    case 'P':
        put_text(&w, &o->key);
        break;
    default:
        io_put_varint(&w, o->field);
        break;
    }
    if (o->kind < 'a')
        put_text(&w, &o->old);
    put_text(&w, &o->new_);
    *outlen = w.len;
    return w.err;
}

static void key_of(const RecOp *o, char *key)
{
    memcpy(key, o->key.p, o->key.n);
    key[o->key.n] = 0;
}

/* What a bulk that goes deletes may not be what was added once: somebody else
 * may have changed it since. So the full form has what is there now, or taking
 * it back would not be exact. */
static int complete_bulk(const RecSet *s, const RecOp *o, u8 *out, u16 cap,
                         u16 *outlen)
{
    const u8 *p = o->new_.p, *end = p + o->new_.n, *q;
    u32 id = o->id;
    RecNo no;
    u16 n;
    MemH h;
    IoWr w;

    io_wr_mem(&w, out, cap);
    io_putc(&w, 'C');
    io_put_varint(&w, id);
    for (; p < end && w.err == GE_OK; id++) {
        no = rec_find(s, id);
        if (no == REC_NONE)
            return GE_NOTFOUND;
        q = rec_lock(s, no, &n, &h);
        io_write(&w, q, n);
        mem_unlock(h);
        if (s->err != GE_OK)
            return s->err;              /* it could not be read */
        io_putc(&w, '\n');
        p = (const u8 *)memchr(p, '\n', (size_t)(end - p)) + 1;
    }
    *outlen = w.len;
    return w.err;
}

int rec_type_complete(void *model, const u8 *op, u16 n, u8 *out, u16 cap,
                      u16 *outlen)
{
    RecSet *s = (RecSet *)model;
    char key[REC_NAME_MAX];
    const u8 *p;
    MemH h = 0;
    RecOp o;
    u16 len;
    RecNo no;
    int rc = rec_op_read(&o, op, n);

    if (rc == GE_OK)
        rc = rec_all(s);
    if (rc != GE_OK)
        return rc;
    switch (o.kind) {
    case 'C':
        return complete_bulk(s, &o, out, cap, outlen);
    case 'D':
    case 's':
    case 'S':
        no = rec_find(s, o.id);
        if (no == REC_NONE)
            return GE_NOTFOUND;
        p = rec_lock(s, no, &len, &h);
        if (s->err != GE_OK) {
            mem_unlock(h);              /* it could not be read */
            return s->err;
        }
        o.old.p = p;
        o.old.n = len;
        if (o.kind != 'D')
            o.old.p = rec_col(p, p + len, (int)o.field, &o.old.n);
        break;
    case 'p':
    case 'P':
        key_of(&o, key);
        o.old.p = (const u8 *)rec_head_find(s->head.p, key, &o.old.n);
        break;
    case 'f':
    case 'F':
        o.old.p = (const u8 *)rec_head_def(s, (int)o.field, &o.old.n);
        break;
    }
    if (o.kind >= 'a')
        o.kind = (u8)(o.kind - 32);
    if (o.kind > 'D' && o.old.n == o.new_.n &&
        (o.old.n == 0 || memcmp(o.old.p, o.new_.p, o.old.n) == 0))
        *outlen = 0;                    /* changes nothing */
    else
        rc = rec_op_write(&o, out, cap, outlen);
    if (h != 0)
        mem_unlock(h);
    return rc;
}

int rec_type_invert(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    RecOp o;
    RecOpText t;
    int rc = rec_op_read(&o, op, n);

    if (rc != GE_OK)
        return rc;
    if (o.kind >= 'a')
        return GE_FORMAT;
    if (o.kind == 'B' || o.kind == 'C') {
        if (n > cap)
            return GE_TOOBIG;
        memcpy(out, op, n);
        out[0] = (u8)('B' + 'C' - o.kind);
        *outlen = n;
        return GE_OK;
    }
    if (o.kind == 'A' || o.kind == 'D')
        o.kind = (u8)('A' + 'D' - o.kind);
    t = o.old;
    o.old = o.new_;
    o.new_ = t;
    return rec_op_write(&o, out, cap, outlen);
}

/* ================= applying ================= */

/* A value must not have the characters that end one. */
static int clean(const RecOpText *t, int tabs)
{
    const u8 *p = t->p;
    u16 n;

    for (n = t->n; n > 0; n--, p++)
        if (*p == '\n' || *p == '\r' || (*p == '\t' && !tabs))
            return 0;
    return 1;
}

static int apply_record(RecSet *s, const RecOp *o)
{
    RecNo no = rec_find(s, o->id);
    RecSlot t;
    int rc;

    if (o->kind == 'D') {
        if (no == REC_NONE)
            return GE_NOTFOUND;
        rec_views_dropped(s, no);
        rec_drop(s, no);
        rec_ix_changed(s, no);
        rec_keys_changed(s, no);
        return GE_OK;
    }
    if (o->id == 0 || o->id >= 0xFFFFFFF0UL || !clean(&o->new_, 1))
        return GE_RANGE;
    if (no != REC_NONE)
        return GE_EXISTS;
    rc = rec_views_reserve(s);
    if (rc != GE_OK)
        return rc;
    no = rec_number(s);
    if (no == REC_NONE)
        return s->top >= REC_MAX ? GE_TOOBIG : GE_NOMEM;
    rc = rec_put(s, no, o->new_.p, o->new_.n, &t);
    if (rc != GE_OK)
        return rc;
    t.id = o->id;
    s->lined = 0;
    rec_enter(s, no, &t);
    rec_ix_changed(s, no);
    rec_keys_changed(s, no);
    rec_views_added(s, no);
    rec_ids_used(s, o->id, 1);
    s->hit = o->id;
    return GE_OK;
}

/* The first k records of a bulk go again. */
static void bulk_drop(RecSet *s, u32 id, u16 k, int views)
{
    RecNo no;

    /* From the last one on: doing it once more gives them the same numbers. */
    while (k > 0) {
        no = rec_find(s, id + --k);
        if (views)
            rec_views_dropped(s, no);
        rec_drop(s, no);
        rec_ix_changed(s, no);
        rec_keys_changed(s, no);
    }
}

/* Looks at the ids and the text of a bulk before anything is done. Returns the
 * number of records, 0 if it is wrong. Ids from a grant are often below the
 * next one: then a look at all records, once for the whole bulk. */
static u16 bulk_check(const RecSet *s, const RecOp *o)
{
    const u8 *p = o->new_.p, *end = p + o->new_.n;
    u16 n = 0;
    u32 id = o->id;

    if (id == 0 || id >= 0xFFFF0000UL || memchr(p, '\r', o->new_.n) != NULL)
        return 0;
    for (; p < end; n++, id++) {
        if (o->kind == 'C' && rec_find(s, id) == REC_NONE)
            return 0;
        p = (const u8 *)memchr(p, '\n', (size_t)(end - p)) + 1;
    }
    return o->kind == 'B' && rec_any(s, o->id, n) ? 0 : n;
}

/* Many records at once: all of them, or none. */
static int apply_bulk(RecSet *s, const RecOp *o)
{
    const u8 *p = o->new_.p, *q;
    const u16 n = bulk_check(s, o);
    RecSlot t;
    RecNo no;
    u16 i;
    int rc, sort;

    if (n == 0)
        return GE_RANGE;
    if (o->kind == 'C') {
        bulk_drop(s, o->id, n, 1);
        return GE_OK;
    }
    rc = rec_views_bulk(s, n, &sort);
    for (i = 0; i < n && rc == GE_OK; i++, p = q + 1) {
        q = (const u8 *)memchr(p, '\n', (size_t)(o->new_.p + o->new_.n - p));
        no = rec_number(s);
        rc = no != REC_NONE ? rec_put(s, no, p, (u16)(q - p), &t)
            : s->top >= REC_MAX ? GE_TOOBIG : GE_NOMEM;
        if (rc != GE_OK)
            break;
        t.id = o->id + i;
        rec_enter(s, no, &t);
        rec_ix_changed(s, no);
        rec_keys_bulk(s, no);
        if (sort)
            rec_views_append(s, no);
        else
            rec_views_added(s, no);
    }
    if (i > 0)
        s->lined = 0;
    if (rc != GE_OK)
        bulk_drop(s, o->id, i, 1);
    else
        rec_ids_used(s, o->id, n);
    if (sort)
        rec_views_resort(s);
    s->hit = o->id;
    return rc;
}

static int apply_def(RecSet *s, const RecOp *o)
{
    int rc;
    u16 i = (u16)o->field;

    if (i > s->nfields || (i == s->nfields && o->new_.n == 0) ||
        (o->new_.n == 0 && i + 1 != s->nfields))
        return GE_RANGE;
    if (i == REC_FIELDS)
        return GE_TOOBIG;
    if (o->new_.n > 0 && !rec_def_ok((const char *)o->new_.p, o->new_.n))
        return GE_FORMAT;
    rc = rec_head_def_set(s, (int)i, (const char *)o->new_.p, o->new_.n);
    if (rc != GE_OK)
        return rc;
    rc = rec_head_parse(s);
    if (rc != GE_OK) {
        /* Shorter again or as long as it was: this needs no memory but for
         * the line, which was there a moment ago. */
        (void)rec_head_def_set(s, (int)i, (const char *)o->old.p, o->old.n);
        return rc;
    }
    s->lined = 0;
    rec_ix_changed(s, REC_NONE);
    rec_keys_changed(s, REC_NONE);
    rec_views_reset(s);
    return GE_OK;
}

int rec_type_apply(void *model, const u8 *op, u16 n)
{
    RecSet *s = (RecSet *)model;
    char key[REC_NAME_MAX];
    RecOp o;
    RecNo no;
    u16 i;
    int rc = rec_op_read(&o, op, n);

    if (rc == GE_OK)
        rc = rec_all(s);
    if (rc != GE_OK)
        return rc;
    switch (o.kind) {
    case 'A':
    case 'D':
        return apply_record(s, &o);
    case 'B':
    case 'C':
        return apply_bulk(s, &o);
    case 's':
    case 'S':
        no = rec_find(s, o.id);
        if (no == REC_NONE)
            return GE_NOTFOUND;
        if (!clean(&o.new_, 0) || o.new_.n > REC_TEXT_MAX)
            return GE_RANGE;
        rc = rec_views_reserve(s);
        if (rc == GE_OK)
            rc = rec_put_col(s, no, (int)o.field, o.new_.p, o.new_.n);
        if (rc != GE_OK)
            return rc;
        for (i = 0; i < s->sort.n; i++)
            if (s->sort.field[i] == o.field)
                s->lined = 0;
        rec_ix_changed(s, no);
        rec_keys_changed(s, no);
        rec_views_changed(s, no, (int)o.field);
        s->hit = o.id;
        return GE_OK;
    case 'p':
    case 'P':
        key_of(&o, key);
        if (!clean(&o.new_, 1) || strcmp(key, "schema") == 0 ||
            strcmp(key, "sort") == 0 || strcmp(key, "field") == 0 ||
            strcmp(key, "rev") == 0 || strcmp(key, "next") == 0)
            return GE_RANGE;
        for (i = 0; key[i]; i++)
            if (!gus_islower((u8)key[i]))
                return GE_RANGE;
        return rec_head_set(s, key, (const char *)o.new_.p, o.new_.n);
    default:
        return apply_def(s, &o);
    }
}

/* ================= changes of a document ================= */

/* Builds an operation and applies it. */
static int apply_op(Doc *d, const RecOp *o, int flags)
{
    u16 cap = (u16)(REC_OP_HEAD + 2 * REC_NAME_MAX + o->new_.n), n;
    u8 *op;
    int rc;

    rec_make_room(rec_of(d));
    op = (u8 *)mem_palloc(cap);
    if (op == NULL)
        return GE_NOMEM;
    rc = rec_op_write(o, op, cap, &n);
    if (rc == GE_OK)
        rc = doc_apply(d, op, n, flags);
    mem_pfree(op);
    return rc;
}

/* The stored form of a text for a field, to be freed with mem_pfree(). */
static int encode(const RecSet *s, int field, const char *text, u8 **out,
                  u16 *n)
{
    int memo = field < s->nfields && s->field[field].type == REC_T_MEMO;

    *n = rec_encode(text, memo, NULL, 0);
    if (*n > REC_TEXT_MAX)
        return GE_TOOBIG;
    *out = (u8 *)mem_palloc((u16)(*n + 1));
    if (*out == NULL)
        return GE_NOMEM;
    rec_encode(text, memo, *out, *n);
    return GE_OK;
}

int rec_set(Doc *d, u32 id, int field, const char *text, int flags)
{
    RecOp o;
    u8 *p;
    int rc;

    memset(&o, 0, sizeof o);
    o.kind = 's';
    o.id = id;
    o.field = (u32)field;
    if (field < 0 || field >= rec_of(d)->nfields)
        return GE_RANGE;
    rc = encode(rec_of(d), field, text, &p, &o.new_.n);
    if (rc != GE_OK)
        return rc;
    o.new_.p = p;
    rc = apply_op(d, &o, flags);
    mem_pfree(p);
    return rc;
}

int rec_set_num(Doc *d, u32 id, int field, i32 v, int flags)
{
    char buf[64];
    const RecSet *s = rec_of(d);

    if (field < 0 || field >= s->nfields)
        return GE_RANGE;
    rec_num_text(s->field[field].type, s->field[field].args, v, buf,
                 sizeof buf);
    return rec_set(d, id, field, buf, flags);
}

int rec_delete(Doc *d, u32 id, int flags)
{
    RecOp o;

    memset(&o, 0, sizeof o);
    o.kind = 'D';
    o.id = id;
    return apply_op(d, &o, flags);
}

int rec_prop_set(Doc *d, const char *key, const char *value, int flags)
{
    RecOp o;

    memset(&o, 0, sizeof o);
    o.kind = 'p';
    o.key.p = (const u8 *)key;
    o.new_.p = (const u8 *)value;
    if (strlen(key) >= REC_NAME_MAX || strlen(value) > REC_TEXT_MAX)
        return GE_TOOBIG;
    o.key.n = (u16)strlen(key);
    o.new_.n = (u16)strlen(value);
    return apply_op(d, &o, flags);
}

int rec_field_change(Doc *d, int field, const char *def, int flags)
{
    const RecSet *s = rec_of(d);
    RecOp o;
    u16 k = 0;

    memset(&o, 0, sizeof o);
    o.kind = 'f';
    o.field = (u32)field;
    o.new_.p = (const u8 *)def;
    if (field < 0 || field > s->nfields)
        return GE_RANGE;
    if (field < s->nfields) {
        k = (u16)strlen(s->field[field].name);
        if (strncmp(def, s->field[field].name, k) != 0 || def[k] != ' ')
            return GE_RANGE;
    }
    if (strlen(def) > REC_TEXT_MAX)
        return GE_TOOBIG;
    o.new_.n = (u16)strlen(def);
    return apply_op(d, &o, flags);
}

int rec_field_add(Doc *d, const char *def, int flags)
{
    const RecSet *s = rec_of(d);
    char name[REC_NAME_MAX];
    u16 n;

    for (n = 0; def[n] && def[n] != ' ' && n < sizeof name - 1; n++)
        name[n] = def[n];
    name[n] = 0;
    if (def[n] != ' ')
        return GE_FORMAT;
    if (rec_field(s, name) >= 0)
        return GE_EXISTS;
    return rec_field_change(d, s->nfields, def, flags);
}

/* ================= drafts ================= */

static void count_tabs(RecDraft *r)
{
    const u8 *p = r->data, *end = p + r->len;

    for (r->cols = 0; p < end; )
        if (*p++ == '\t')
            r->cols++;
}

int rec_draft_new(RecDraft **out, const RecSet *s, RecNo no)
{
    RecDraft *r;
    const u8 *p;
    MemH h;

    rec_make_room(s);
    *out = r = (RecDraft *)mem_palloc(sizeof *r);
    if (r == NULL)
        return GE_NOMEM;
    r->set = s;
    r->id = 0;
    r->len = r->cols = 0;
    if (no != REC_NONE) {
        r->id = rec_id(s, no);
        p = rec_lock(s, no, &r->len, &h);
        memcpy(r->data, p, r->len);
        mem_unlock(h);
    }
    r->data[r->len] = '\n';
    count_tabs(r);
    return GE_OK;
}

void rec_draft_clear(RecDraft *r)
{
    r->id = 0;
    r->len = r->cols = 0;
    r->data[0] = '\n';
}

void rec_draft_as_new(RecDraft *r)
{
    r->id = 0;
}

void rec_draft_free(RecDraft *r)
{
    mem_pfree(r);
}

int rec_draft_put(RecDraft *r, int f, const u8 *p, u16 n)
{
    u8 *q = r->data, *end = r->data + r->len;
    u16 have, tabs = 0;
    int i = f;

    if (f > (int)r->cols) {             /* behind all others: usual */
        tabs = (u16)(f - (int)r->cols);
        if (n == 0)
            return GE_OK;
        if ((u32)r->len + tabs + n > REC_SIZE_MAX)
            return GE_TOOBIG;
        memset(end, '\t', tabs);
        memcpy(end + tabs, p, n);
        r->len = (u16)(r->len + tabs + n);
        r->data[r->len] = '\n';
        r->cols = (u16)f;
        return GE_OK;
    }
    for (; i > 0 && q < end; q++)
        if (*q == '\t')
            i--;
    if (i > 0)
        tabs = (u16)i;
    (void)rec_col(q, end, 0, &have);
    if (n == 0 && have == 0)
        return GE_OK;
    if ((u32)r->len + tabs + n > (u32)REC_SIZE_MAX + have)
        return GE_TOOBIG;
    memmove(q + tabs + n, q + have, (u16)(end - q - have));
    memset(q, '\t', tabs);
    memcpy(q + tabs, p, n);
    r->len = (u16)(r->len - have + tabs + n);
    while (r->len > 0 && r->data[r->len - 1] == '\t')
        r->len--;
    r->data[r->len] = '\n';
    if (n == 0)
        count_tabs(r);
    return GE_OK;
}

int rec_draft_set(RecDraft *r, int field, const char *text)
{
    const char *s;
    u8 *p;
    u16 n;
    int rc;

    if (field < 0 || field >= r->set->nfields)
        return GE_RANGE;
    for (s = text; (u8)*s >= ' ' && *s != '\\'; s++)
        ;
    if (*s == 0 && s - text <= (long)REC_TEXT_MAX)    /* as it is stored */
        return rec_draft_put(r, field, (const u8 *)text, (u16)(s - text));
    rc = encode(r->set, field, text, &p, &n);
    if (rc != GE_OK)
        return rc;
    rc = rec_draft_put(r, field, p, n);
    mem_pfree(p);
    return rc;
}

u16 rec_draft_get(const RecDraft *r, int field, char *buf, u16 size)
{
    u16 n;
    const u8 *p = rec_col(r->data, r->data + r->len, field, &n);

    return rec_decode(p, n, buf, size);
}

/* ================= many new records ================= */

struct RecBulk {
    Doc *doc;
    u32 id;                     /* of the first one in it */
    u32 ids;                    /* so many there are from there on */
    u32 end;                    /* of the grant they are from, or 0 */
    u16 n;                      /* records, and bytes of op */
    u16 len;
    int flags;
    u8 op[DOC_OP_MAX];
};

int rec_bulk_new(RecBulk **out, Doc *d)
{
    RecBulk *b;
    int rc = rec_all(rec_of(d));        /* for the next id */

    *out = NULL;
    if (rc != GE_OK)
        return rc;
    b = (RecBulk *)mem_palloc(sizeof *b);
    if (b == NULL)
        return GE_NOMEM;
    b->doc = d;
    b->end = 0;
    b->n = 0;
    b->flags = 0;
    *out = b;
    return GE_OK;
}

int rec_bulk_flush(RecBulk *b)
{
    int rc;

    if (b->n == 0)
        return GE_OK;
    rc = doc_apply(b->doc, b->op, b->len, b->flags);
    if (rc == GE_OK)
        b->flags |= DOC_JOIN;
    b->n = 0;
    return rc;
}

int rec_bulk_fits(const RecBulk *b, const RecDraft *r)
{
    return b->n == 0 ||
           ((u32)b->len + r->len + 1 <= DOC_OP_MAX && b->n < b->ids);
}

int rec_bulk_add(RecBulk *b, const RecDraft *r, int flags, u32 *id)
{
    IoWr w;
    int rc;

    if (!rec_bulk_fits(b, r)) {
        rc = rec_bulk_flush(b);
        if (rc != GE_OK)
            return rc;
    }
    if (b->n == 0) {
        rc = rec_ids_bulk(rec_of(b->doc), &b->end, &b->id, &b->ids);
        if (rc != GE_OK)
            return rc;
        b->flags |= flags;
        io_wr_mem(&w, b->op, DOC_OP_MAX);
        io_putc(&w, 'B');
        io_put_varint(&w, b->id);
        b->len = w.len;
    }
    memcpy(b->op + b->len, r->data, r->len);
    b->len = (u16)(b->len + r->len);
    b->op[b->len++] = '\n';
    *id = b->id + b->n++;
    return GE_OK;
}

void rec_bulk_free(RecBulk *b)
{
    mem_pfree(b);
}

/* Whether column f of the draft is the same as in the set. */
static int same_col(const RecDraft *r, RecNo no, int f)
{
    u16 len, n, k;
    const u8 *p, *q = rec_col(r->data, r->data + r->len, f, &k);
    MemH h;
    int same;

    p = rec_lock(r->set, no, &len, &h);
    p = rec_col(p, p + len, f, &n);
    same = n == k && memcmp(p, q, n) == 0;
    mem_unlock(h);
    return same;
}

int rec_draft_commit(Doc *d, RecDraft *r, int flags, u32 *id)
{
    RecSet *s = rec_of(d);
    RecNo no;
    RecOp o;
    int f, rc = GE_OK;

    memset(&o, 0, sizeof o);
    if (r->id == 0) {
        rc = rec_all(s);                /* for the next id */
        if (rc != GE_OK)
            return rc;
        o.kind = 'A';
        rc = rec_ids_one(s, &o.id);
        if (rc != GE_OK)
            return rc;
        o.new_.p = r->data;
        o.new_.n = r->len;
        rc = apply_op(d, &o, flags);
        if (rc == GE_OK)
            r->id = o.id;
    } else {
        no = rec_find(s, r->id);
        if (no == REC_NONE)
            return GE_NOTFOUND;
        o.kind = 's';
        o.id = r->id;
        for (f = 0; f < s->nfields && rc == GE_OK; f++) {
            if (same_col(r, no, f))
                continue;
            o.field = (u32)f;
            o.new_.p = rec_col(r->data, r->data + r->len, f, &o.new_.n);
            rc = apply_op(d, &o, flags);
            flags |= DOC_JOIN;
        }
    }
    if (id != NULL)
        *id = r->id;
    return rc;
}
