/* recxf.c -- two operations on a record set that were made on the same state
 * (SY-9). The table is in docs/phase3/transform.md, 1.7.2. All operations say
 * which record, field or header line they mean by a number or a name, never by
 * a place, so most pairs leave each other alone. And the number by which
 * replicas find out whether they are still the same (6.3). */
#include "rec_int.h"
#include <string.h>

/* One side. */
typedef struct Side {
    RecOp o;
    const u8 *op;
    u16 n;
    u8 flags;
    u8 side;
    u32 end;                    /* A, B, C, D: after the last of its ids */
} Side;

static int adds(const Side *s)
{
    return s->o.kind == 'A' || s->o.kind == 'B';
}

static int deletes(const Side *s)
{
    return s->o.kind == 'D' || s->o.kind == 'C';
}

/* The line after k more lines; there are so many. */
static const u8 *skip(const u8 *p, const u8 *end, u32 k)
{
    while (k-- > 0)
        p = (const u8 *)memchr(p, '\n', (size_t)(end - p)) + 1;
    return p;
}

static int get_side(Side *s, int side, const u8 *op, u16 n, u8 flags)
{
    const u8 *p, *end = op + n;
    u32 count = 1;
    int rc = rec_op_read(&s->o, op, n);

    if (rc != GE_OK)
        return rc;
    s->op = op;
    s->n = n;
    s->flags = flags;
    s->side = (u8)side;
    switch (s->o.kind) {
    case 'B':
    case 'C':
        for (count = 0, p = s->o.new_.p; p < end; count++)
            p = skip(p, end, 1);
        break;
    case 'D':
        if (s->o.old.n > 0)
            return GE_FORMAT;           /* the full form */
        break;
    case 'p':
        if (memchr(s->o.key.p, 0, s->o.key.n) != NULL)
            return GE_FORMAT;           /* the model would see less of it */
        break;
    case 'S':
    case 'P':
    case 'F':
        return GE_FORMAT;
    }
    if (s->o.id > 0xFFFFFFFFUL - count)
        return GE_FORMAT;
    s->end = s->o.id + count;
    return GE_OK;
}

static int emit(DocXf *x, const Side *s)
{
    return x->emit(x->ctx, s->side, s->op, s->n, s->flags);
}

/* Whether two operations on whole records have an id in common. */
static int meet(const Side *a, const Side *b)
{
    return a->o.id < b->end && b->o.id < a->end;
}

/* What a deletion still has to delete after another: of a C the records before
 * those of the other, and those behind them. */
static int emit_rest(DocXf *x, const Side *s, const Side *gone)
{
    const u8 *p = s->o.new_.p, *end = s->op + s->n;
    u8 flags = s->flags;
    RecOp o = s->o;
    u16 n;
    int rc = GE_OK;

    if (!meet(s, gone))
        return emit(x, s);
    if (gone->o.id > s->o.id) {
        p = skip(p, end, gone->o.id - s->o.id);
        rc = x->emit(x->ctx, s->side, s->op, (u16)(p - s->op), flags);
        flags |= DOC_JOIN;
        o.id = gone->o.id;
    }
    if (rc != GE_OK || gone->end >= s->end)
        return rc;
    p = skip(p, end, gone->end - o.id);
    o.id = gone->end;
    o.new_.p = p;
    o.new_.n = (u16)(end - p);
    rc = rec_op_write(&o, x->work, x->room, &n);
    return rc == GE_OK ? x->emit(x->ctx, s->side, x->work, n, flags) : rc;
}

static int same(const RecOpText *a, const RecOpText *b)
{
    return a->n == b->n && memcmp(a->p, b->p, a->n) == 0;
}

/* A field that is set in a record the other one deletes. */
static int set_in(const Side *del, const Side *set)
{
    return deletes(del) && set->o.kind == 's' && set->o.id >= del->o.id &&
           set->o.id < del->end;
}

/* A field that is set while the other one takes it out of the schema. */
static int set_gone(const Side *def, const Side *set)
{
    return def->o.kind == 'f' && def->o.new_.n == 0 && set->o.kind == 's' &&
           set->o.field == def->o.field;
}

/* Tells that what one side set is gone. */
static void lost(DocXf *x, const Side *s, int what)
{
    const RecOp *o = &s->o;
    u8 key[10];
    u16 n;

    if (x->note == NULL)
        return;
    if (what == REC_LOST_PROP) {
        x->note(x->ctx, what, s->side, o->key.p, o->key.n, o->new_.p,
                o->new_.n);
        return;
    }
    n = (u16)gus_vput(key, o->id);
    n = (u16)(n + gus_vput(key + n, o->field));
    x->note(x->ctx, what, s->side, key, n, o->new_.p, o->new_.n);
}

int rec_type_transform(const u8 *a, u16 an, u8 aflags, const u8 *b, u16 bn,
                       u8 bflags, DocXf *x)
{
    Side p, q;
    int rc = get_side(&p, DOC_XF_A, a, an, aflags);

    if (rc == GE_OK)
        rc = get_side(&q, DOC_XF_B, b, bn, bflags);
    if (rc != GE_OK)
        return rc;
    if ((p.o.kind == 'f' && q.o.kind == 'f') || set_gone(&p, &q) ||
        set_gone(&q, &p) || (adds(&p) && adds(&q) && meet(&p, &q)))
        return DOC_XF_REFUSE;
    if (deletes(&p) && deletes(&q)) {
        rc = emit_rest(x, &p, &q);
        return rc == GE_OK ? emit_rest(x, &q, &p) : rc;
    }
    if (set_in(&p, &q)) {
        lost(x, &q, REC_LOST_RECORD);
        return emit(x, &p);
    }
    if (set_in(&q, &p)) {
        lost(x, &p, REC_LOST_RECORD);
        return emit(x, &q);
    }
    if (p.o.kind == q.o.kind &&
        ((p.o.kind == 's' && p.o.id == q.o.id && p.o.field == q.o.field) ||
         (p.o.kind == 'p' && same(&p.o.key, &q.o.key)))) {
        if (!same(&p.o.new_, &q.o.new_))
            lost(x, &p, p.o.kind == 's' ? REC_LOST_FIELD : REC_LOST_PROP);
        return emit(x, &q);             /* the later wins */
    }
    rc = emit(x, &p);
    return rc == GE_OK ? emit(x, &q) : rc;
}

int rec_type_bare(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    RecOp o;
    int rc = rec_op_read(&o, op, n);

    if (rc != GE_OK)
        return rc;
    if (o.kind == 'D')
        o.old.n = 0;
    else if (o.kind > 'D' && o.kind < 'a')
        o.kind = (u8)(o.kind + 32);
    return rec_op_write(&o, out, cap, outlen);
}

/* ================= are two replicas the same? ================= */

/* A line or a record with its number. */
static u32 sum_of(u32 number, const u8 *p, u16 n)
{
    u8 b[4];

    gus_put32(b, number);
    return gus_crc32(gus_crc32(0, b, 4), p, n);
}

/* The sums of all parts are added, so that their order does not count: that of
 * records and of header lines can differ. That of the fields counts.
 * Empty columns at the end of a record mean nothing (grf.md), and whether they
 * are there can differ: setting a field in a file that somebody has edited by
 * hand drops them, and a refused change is taken back in one replica only. */
u32 rec_type_checksum(void *model)
{
    RecSet *s = (RecSet *)model;
    const char *line = s->head.p;
    const u8 *p;
    u32 sum = 0, fields = 0;
    RecNo no = REC_NONE;
    u16 n;
    MemH h;
    int field;

    if (rec_all(s) != GE_OK)
        return 0;
    for (; line != NULL && *line; line += n + (line[n] != 0)) {
        for (n = 0; line[n] && line[n] != '\n'; n++)
            ;
        field = strncmp(line, "%field", 6) == 0 && (u8)line[6] <= ' ';
        sum += sum_of(field ? ++fields : 0, (const u8 *)line, n);
    }
    if (s->tail.len > 0)
        sum += sum_of(0, (const u8 *)s->tail.p, s->tail.len);
    while ((no = rec_next(s, no)) != REC_NONE) {
        p = rec_lock(s, no, &n, &h);
        while (n > 0 && p[n - 1] == '\t')
            n--;
        sum += sum_of(rec_id(s, no), p, n);
        mem_unlock(h);
    }
    return s->err == GE_OK ? sum : 0;
}

/* ================= for co-editing ================= */

static void co_share(void *model, int on)
{
    rec_grant_only((RecSet *)model, on);
}

/* A change that lost: of a record by its first field, of a field by its label. */
static int co_lost(void *model, int what, const u8 *key, u16 klen,
                   const u8 *value, u16 vlen, DocNote *note)
{
    const RecSet *s = (const RecSet *)model;
    const u8 *const end = key + klen;
    u32 id = 0, field = 0;
    u16 i, n = 0;
    RecNo no;
    int k;

    if (what == REC_LOST_PROP) {
        note->what = DOC_LOST_SET;
        memcpy(note->where, key, GUS_MIN(klen, sizeof note->where - 1));
    } else {
        note->what = what == REC_LOST_RECORD ? DOC_LOST_PLACE : DOC_LOST_VALUE;
        k = gus_vget(key, end, &id);
        if (k == 0 || gus_vget(key + k, end, &field) == 0)
            return 0;
        no = rec_find(s, id);
        for (k = 0; no != REC_NONE && k < rec_field_count(s); k++)
            if (!rec_hidden(rec_field_info(s, k)) &&
                rec_get(s, no, k, note->of, sizeof note->of) > 0)
                break;
        if (field < (u32)rec_field_count(s)) {
            if (rec_hidden(rec_field_info(s, (int)field)))
                return 0;
            (void)gus_strlcpy(note->where, rec_field_info(s, (int)field)->label,
                              sizeof note->where);
        }
    }
    /* As it is stored: with \n and \t. */
    for (i = 0; i < vlen && n < sizeof note->was - 1; i++) {
        if (value[i] == '\\' && i + 1 < vlen) {
            i++;
            note->was[n++] = (char)(value[i] == '\\' ? '\\' : ' ');
        } else {
            note->was[n++] = (char)value[i];
        }
    }
    return 1;
}

/* The next line of the header that has the key of a line before it. Key in
 * key[REC_NAME_MAX], the value of the first one in *value. */
static int second_line(const RecSet *s, char *key, const char **value, u16 *n)
{
    const char *p, *v;
    u16 k;

    for (p = s->head.p; p != NULL && *p; p += *p == '\n') {
        for (k = 0; k < REC_NAME_MAX - 1 && gus_islower((u8)p[1 + k]); k++)
            key[k] = p[1 + k];
        key[k] = '\0';
        if (*p == '%' && k > 0 && (u8)p[1 + k] <= ' ' &&
            strcmp(key, "field") != 0 && strcmp(key, "schema") != 0 &&
            strcmp(key, "sort") != 0 && strcmp(key, "rev") != 0 &&
            strcmp(key, "next") != 0) {
            v = rec_head_find(s->head.p, key, n);
            if (v != NULL && v < p) {
                *value = v;
                return 1;
            }
        }
        while (*p && *p != '\n')
            p++;
    }
    return 0;
}

/* An operation changes the first line with its key, and the one after it would
 * count once that is gone: the first stays, the others go. */
static int co_tidy(Doc *d)
{
    const RecSet *s = (const RecSet *)doc_model(d);
    char key[REC_NAME_MAX], *value;
    const char *v;
    u16 n;
    int rc = GE_OK;

    while (rc == GE_OK && second_line(s, key, &v, &n)) {
        value = (char *)mem_palloc((u16)(n + 1));
        if (value == NULL)
            return GE_NOMEM;
        memcpy(value, v, n);
        value[n] = '\0';
        while (rc == GE_OK && rec_head_find(s->head.p, key, &n) != NULL &&
               (rc = rec_prop_set(d, key, "", DOC_NOUNDO)) == GE_OK)
            if (n == 0)
                break;
        if (rc == GE_OK)
            rc = rec_prop_set(d, key, value, DOC_NOUNDO);
        mem_pfree(value);
    }
    return rc;
}

/* Whether a record that is added has text in field f. */
static int text_in(const Side *s, u32 f)
{
    const u8 *p = s->o.new_.p, *end = p + s->o.new_.n;
    u32 at = 0;

    for (; p < end; p++) {
        if (*p == '\n')
            at = 0;
        else if (*p == '\t')
            at++;
        else if (at == f)
            return 1;
    }
    return 0;
}

/* Bare operations. Fields have their place as number, and a record all of them. */
static int co_needs(const u8 *gone, u16 gn, u8 gflags, const u8 *op, u16 n)
{
    Side g, o;

    if (get_side(&g, DOC_XF_A, gone, gn, gflags) != GE_OK ||
        get_side(&o, DOC_XF_B, op, n, 0) != GE_OK)
        return 1;
    if (g.o.kind == 'f')
        return (o.o.kind == 'f' && o.o.field >= g.o.field) ||
               (o.o.kind == 's' && o.o.field == g.o.field) ||
               (adds(&o) && text_in(&o, g.o.field));
    if (!adds(&g))
        return 0;
    return o.o.kind == 's' ? o.o.id >= g.o.id && o.o.id < g.end
                           : (adds(&o) || deletes(&o)) && meet(&g, &o);
}

static void co_used(void *model, const u8 *op, u16 n)
{
    Side s;
    u32 i;

    if (n == 0 || (op[0] != 'A' && op[0] != 'B') ||
        get_side(&s, DOC_XF_A, op, n, 0) != GE_OK)
        return;
    /* In each grant that has some of them. */
    for (i = s.o.id; i < s.end; i += GUS_MIN(s.end - i, 1000))
        rec_ids_used((RecSet *)model, i, (u16)GUS_MIN(s.end - i, 1000));
}

const DocCo rec_co = {
    co_share, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, co_lost, co_tidy,
    NULL, co_needs, NULL, co_used, NULL, rec_place
};
