/* cabare.c -- operations on a workbook without what was before, for documents that
 * several people change (CO_BARE in ca_int.h; docs/phase3/transform.md, 1.6.2).
 * Not in caop.c, because that is loaded for every workbook. */
#include "ca_int.h"
#include "caop.h"

/* ---- cells and columns as they lie there ---- */

void ca_raw_begin(CaRaw *r, const u8 *op, u16 n, u16 *look)
{
    r->op = op;
    r->cols = (u8)((op[0] & ~(CO_REV | CO_BARE)) == CO_COLS);
    r->at = (u16)(r->cols ? 2 : 4);
    r->end = n;
    r->look = look;
    r->nlooks = 0;
    r->bad = (u8)(n < r->at);
}

/* Passes over n bytes; returns where they are. */
static u16 pass(CaRaw *r, u16 n)
{
    const u16 at = r->at;

    if (r->bad || (u16)(r->end - at) < n) {
        r->bad = 1;
        return 0;                       /* there is at least a header */
    }
    r->at = (u16)(at + n);
    return at;
}

int ca_raw_place(CaRaw *r, u32 *key)
{
    const u8 *p;

    if (r->bad || r->at >= r->end)
        return 0;
    p = r->op + pass(r, (u16)(r->cols ? 1 : 3));
    if (r->bad)
        return 0;
    *key = r->cols ? p[0] : ((u32)gus_get16(p) << 8) + p[2];
    if (*key >= (u32)FM_ROWS << 8)
        r->bad = 1;
    return !r->bad;
}

void ca_raw_part(CaRaw *r, CaRawPart *c)
{
    u16 at;

    memset(c, 0, sizeof *c);
    c->tag = r->op[pass(r, 1)];
    if (r->cols || (c->tag & O_LOOK)) {
        c->look = r->op[pass(r, 1)];
        if (c->look == 255) {
            at = pass(r, 1);
            (void)pass(r, r->op[at]);
            if (r->nlooks == CA_OPLOOKS) {
                r->bad = 1;
                return;
            }
            r->look[r->nlooks++] = at;
            c->look = r->nlooks;
        }
        if (c->look > r->nlooks)
            r->bad = 1;
    }
    c->rest = r->at;
    if (r->cols || r->bad)
        return;
    switch (c->tag & 7) {
    case FMV_EMPTY:
        break;
    case FMV_INT:
        (void)pass(r, 4);
        break;
    case FMV_NUM:
        (void)pass(r, 8);
        break;
    case FMV_BOOL:
    case FMV_ERR:
        (void)pass(r, 1);
        break;
    case FMV_TEXT:
        at = pass(r, 1);
        (void)pass(r, r->op[at]);
        break;
    default:
        r->bad = 1;
    }
    if (c->tag & CE_CODE) {
        at = pass(r, 2);
        c->clen = r->bad ? 0 : gus_get16(r->op + at);
        (void)pass(r, c->clen);
        if (c->clen == 0 || c->clen > FM_SRC_MAX)
            r->bad = 1;
    }
    c->n = (u16)(r->at - c->rest);
}

u8 *ca_raw_key(const CaRaw *r, u32 key, u8 *p)
{
    if (!r->cols) {
        gus_put16(p, (u16)(key >> 8));
        p += 2;
    }
    *p++ = (u8)key;
    return p;
}

u8 *ca_raw_put(const CaRaw *r, const CaRawPart *c, u8 *p, u8 *map)
{
    const u8 *s;

    *p++ = c->tag;
    if (r->cols || (c->tag & O_LOOK)) {
        if (c->look == 0) {
            *p++ = 0;
        } else if (map[c->look]) {
            *p++ = map[c->look];
        } else {                        /* map[0] counts them */
            map[c->look] = ++map[0];
            *p++ = 255;
            s = r->op + r->look[c->look - 1];
            memcpy(p, s, (u16)(*s + 1));
            p += *s + 1;
        }
    }
    memcpy(p, r->op + c->rest, c->n);
    return p + c->n;
}

/* One of the two forms from a full operation: cells and columns. */
static int bare_raw(const u8 *op, u16 n, u8 *out, u16 *outlen)
{
    const int which = (op[0] & CO_REV) != 0;
    u16 look[CA_OPLOOKS];
    u8 map[CA_OPLOOKS + 1];
    CaRaw r;
    CaRawPart c[2];
    u32 key;
    u8 *p;

    ca_raw_begin(&r, op, n, look);
    if (r.bad)
        return GE_FORMAT;
    memset(map, 0, sizeof map);
    memcpy(out, op, r.at);
    p = out + r.at;
    while (ca_raw_place(&r, &key)) {
        ca_raw_part(&r, &c[0]);
        ca_raw_part(&r, &c[1]);
        if (r.bad)
            break;
        p = ca_raw_put(&r, &c[which], ca_raw_key(&r, key, p), map);
    }
    *outlen = (u16)(p - out);
    return r.bad ? GE_FORMAT : GE_OK;
}

/* ---- the others ---- */

/* Where the two sides of a SHEET, a NAME or a PROP begin. */
static u16 sides_at(const u8 *op, u8 kind)
{
    return (u16)(kind == CO_PROP ? 3 + op[2] : kind == CO_NAME ? 3 : 2);
}

/* Behind the side that begins at `at`; 0 if the operation is too short. */
static u16 side_end(const u8 *op, u16 n, u16 at, u8 kind)
{
    u32 end;

    if (at == 0 || n < 2 || at > n - 2)
        return 0;
    if (kind == CO_PROP) {
        end = gus_get16(op + at);
        end = (u32)at + 2 + (end == 0xFFFFU ? 0 : end);
    } else {
        end = (u32)at + 2 + op[at + 1] + (kind == CO_NAME ? 7 : 0);
    }
    return end <= n ? (u16)end : 0;
}

int ca_op_bare(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    const int rev = n > 0 && (op[0] & CO_REV);
    u16 i, k, count, mid;
    u8 kind;
    int rc;

    if (n < 3 || n > cap)
        return n < 3 ? GE_FORMAT : GE_TOOBIG;
    if (op[0] & CO_BARE)
        return GE_FORMAT;
    kind = (u8)(op[0] & ~CO_REV);
    switch (kind) {
    case CO_CELLS:
    case CO_COLS:
        rc = bare_raw(op, n, out, outlen);
        out[0] = (u8)(kind | CO_BARE);
        return rc;
    case CO_SHIFT:
        if (n != 8)
            return GE_FORMAT;
        memcpy(out, op, n);
        out[3] = (u8)((op[3] != 0) != rev);
        break;
    case CO_PERM:
        count = (u16)((n - 8) / 2);
        if (n < 10 || (n & 1) || gus_get16(op + 6) != count)
            return GE_FORMAT;
        memcpy(out, op, n);
        for (i = 0; rev && i < count; i++) {
            k = gus_get16(op + 8 + 2 * i);
            if (k >= count)
                return GE_FORMAT;
            gus_put16(out + 8 + 2 * k, i);
        }
        break;
    case CO_SHEET:
    case CO_NAME:
    case CO_PROP:
        k = sides_at(op, kind);
        mid = side_end(op, n, k, kind);
        if (side_end(op, n, mid, kind) != n)
            return GE_FORMAT;
        memcpy(out, op, k);
        i = rev ? mid : k;
        n = (u16)(rev ? n - mid : mid - k);
        memcpy(out + k, op + i, n);
        n = (u16)(n + k);
        kind |= CO_BARE;
        break;
    default:
        return GE_FORMAT;
    }
    out[0] = kind;
    *outlen = n;
    return GE_OK;
}

/* ---- in full again ---- */

/* As it would have been made in this workbook: cells and columns. room has
 * O_CELL_MAX bytes. */
static int full_cells(CaBook *b, const u8 *op, u16 n, u8 *out, u16 cap,
                      u16 *outlen, u8 *room)
{
    CaSheet *s = ca_sheet(b, op[1]);
    u16 look[CA_OPLOOKS];
    CaRaw r;
    CaRawPart c;
    CaEdit e;                   /* for the numbers of the looks */
    CaCell cell;
    CaCol col;
    u8 *p = out, *q;
    const u8 *t;
    u32 key;
    int i, k;

    ca_raw_begin(&r, op, n, look);
    if (r.bad || s == NULL)
        return GE_FORMAT;
    if (!r.cols && gus_get16(op + 2) != fm_code_version())
        return GE_VERSION;
    memset(&e, 0, sizeof e);
    e.b = b;
    memcpy(p, op, r.at);
    p += r.at;
    while (ca_raw_place(&r, &key)) {
        ca_raw_part(&r, &c);
        if (r.bad)
            break;
        if (cap - (u16)(p - out) < 3)
            return GE_TOOBIG;
        p = ca_raw_key(&r, key, p);
        for (i = 0; i < 2; i++) {
            q = room;
            if (i == 0) {               /* a tag and a look are like a column */
                col.width = c.tag;
                col.look = 0;
                if (c.look != 0) {
                    t = op + look[c.look - 1];
                    k = ca_look(b, (const char *)t + 1, *t);
                    if (k < 0)
                        return GE_NOMEM;
                    col.look = (u16)k;
                }
                if (r.cols || (c.tag & O_LOOK))
                    q = ca_op_col(&e, q, &col);
                else
                    *q++ = c.tag;
                if (q != NULL) {
                    memcpy(q, op + c.rest, c.n);
                    q += c.n;
                }
            } else if (r.cols) {
                ca_col_get(s, (u16)key, &col);
                q = ca_op_col(&e, q, &col);
            } else {
                (void)ca_st_read(&s->st, (u16)(key >> 8), (u16)(key & 255),
                                 &cell);
                q = ca_op_cell(&e, q, &cell);
            }
            if (q == NULL || (u16)(q - room) > cap - (u16)(p - out))
                return GE_TOOBIG;
            memcpy(p, room, (u16)(q - room));
            p += q - room;
        }
    }
    if (r.bad)
        return GE_FORMAT;
    i = r.cols ? 2 : 4;
    *outlen = (u16)(p - out);
    if (*outlen == (u16)i)              /* nothing is no operation */
        *outlen = 0;
    return GE_OK;
}

/* The others: what is there now goes behind what comes. */
static int full_other(CaBook *b, const u8 *op, u16 n, u8 *out, u16 cap,
                      u16 *outlen)
{
    const u8 kind = (u8)(op[0] & ~CO_BARE);
    char key[32];
    const CaSheet *s = NULL;
    const CaName *t = NULL;
    const char *v = "";
    u8 *q = out + n;
    u16 len, at;

    if (kind != CO_SHEET && kind != CO_NAME && kind != CO_PROP)
        return GE_FORMAT;
    at = n < 4 ? 0 : sides_at(op, kind);
    if (at == 0 || side_end(op, n, at, kind) != n)
        return GE_FORMAT;
    if (kind == CO_PROP) {
        if (op[2] >= sizeof key)
            return GE_FORMAT;
        memcpy(key, op + 3, op[2]);
        key[op[2]] = 0;
        v = ca_prop(b, op[1], key);
        if (key[0] == 0 && gus_get16(op + at) != 0xFFFFU)
            v = NULL;                   /* one more: see ca_prop() */
    } else if (kind == CO_NAME) {
        t = ca_name(b, gus_get16(op + 1));
        if (t != NULL)
            v = t->name;
    } else {
        s = ca_sheet(b, op[1]);
        if (s != NULL)
            v = s->name;
    }
    len = (u16)(v != NULL ? strlen(v) : 0);
    if (cap < n || (u16)(cap - n) < (u16)(len + 10))
        return GE_TOOBIG;
    memcpy(out, op, n);
    if (kind == CO_PROP) {
        gus_put16(q, v != NULL ? len : 0xFFFFU);
    } else {
        q[0] = (u8)(kind == CO_NAME ? t != NULL && t->set
                    : s != NULL ? ca_sheet_place(b, op[1]) : 255);
        q[1] = (u8)len;
    }
    q += 2;
    if (len > 0)
        memcpy(q, v, len);
    q += len;
    if (kind == CO_NAME) {
        memset(q, 0, 7);
        if (t != NULL) {
            q[0] = t->r.sheet;
            gus_put16(q + 1, t->r.r0);
            q[3] = t->r.c0;
            gus_put16(q + 4, t->r.r1);
            q[6] = t->r.c1;
        }
        q += 7;
    }
    *outlen = (u16)(q - out);
    return GE_OK;
}

int ca_bare_full(CaBook *b, const u8 *op, u16 n, u8 *out, u16 cap,
                 u16 *outlen)
{
    const u8 kind = (u8)(op[0] & ~CO_BARE);
    u8 *room;
    int rc;

    if (n < 2 || n > cap)
        return n < 2 ? GE_FORMAT : GE_TOOBIG;
    if (kind == CO_CELLS || kind == CO_COLS) {
        room = mem_palloc(O_CELL_MAX);
        rc = room == NULL ? GE_NOMEM
            : full_cells(b, op, n, out, cap, outlen, room);
        mem_pfree(room);
    } else {
        rc = full_other(b, op, n, out, cap, outlen);
    }
    if (rc == GE_OK)
        out[0] = kind;
    return rc;
}

int ca_bare_apply(CaBook *b, const u8 *op, u16 n)
{
    u8 *full = mem_palloc(DOC_OP_MAX);
    u16 len;
    int rc = GE_NOMEM;

    if (full != NULL)
        rc = ca_bare_full(b, op, n, full, DOC_OP_MAX, &len);
    if (rc == GE_OK && len > 0)
        rc = ca_doctype.apply(b, full, len);
    mem_pfree(full);
    return rc;
}
