/* cabare.c -- operations on a workbook without what was before, for documents that
 * several people change (CO_BARE in ca_int.h; docs/phase3/transform.md, 1.6.2).
 * Not in caop.c, because that is loaded for every workbook. */
#include "ca_int.h"
#include "caop.h"
#include "caxf.h"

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

/* ---- what else co-editing needs (DocCo) ---- */

static void co_share(void *model, int on)
{
    ca_grant_end(model);
    /* One is enough to take no number that is not granted. */
    if (on)
        (void)ca_grant(model, CA_GRANT_SHEET, 1, 0);
}

static int co_cut(const u8 *op, u16 n, int second, u8 *out, u16 cap,
                  u16 *outlen)
{
    u16 look[CA_OPLOOKS], i, count = 0;
    u8 map[CA_OPLOOKS + 1], *p;
    CaRaw r;
    CaRawPart c;
    u32 key;

    if (n < 3 || n > cap || !(op[0] & CO_BARE) ||
        ((op[0] & ~CO_BARE) != CO_CELLS && (op[0] & ~CO_BARE) != CO_COLS))
        return GE_TOOBIG;
    ca_raw_begin(&r, op, n, look);
    for (; ca_raw_place(&r, &key); count++)
        ca_raw_part(&r, &c);
    if (r.bad || count < 2)
        return r.bad ? GE_FORMAT : GE_TOOBIG;
    memset(map, 0, sizeof map);
    ca_raw_begin(&r, op, n, look);
    memcpy(out, op, r.at);
    p = out + r.at;
    for (i = 0; ca_raw_place(&r, &key); i++) {
        ca_raw_part(&r, &c);
        if ((i >= count / 2) == (second != 0))
            p = ca_raw_put(&r, &c, ca_raw_key(&r, key, p), map);
    }
    *outlen = (u16)(p - out);
    return GE_OK;
}

static int same_text(const char *s, const u8 *t, u16 n)
{
    return strlen(s) == n && gus_strnicmp(s, (const char *)t, n) == 0;
}

/* Two have given one name to two things, each with a number of his own: the
 * transform cannot see that. */
static int co_clash(void *model, const u8 *op, u16 n)
{
    CaBook *b = model;
    const CaName *t;
    const CaSheet *s;
    u16 i;

    if (op[0] == (CO_NAME | CO_BARE) && n > 5 && op[3]) {
        for (i = 0; i < b->nnames; i++) {
            t = ca_name(b, i);
            if (i != gus_get16(op + 1) && t != NULL && t->set &&
                same_text(t->name, op + 5, op[4]))
                return GE_EXISTS;
        }
    } else if (op[0] == (CO_SHEET | CO_BARE) && n > 4 && op[2] != 255) {
        for (i = 0; i < CA_SHEETS; i++) {
            s = ca_sheet(b, (u8)i);
            if (i != op[1] && s != NULL && same_text(s->name, op + 4, op[3]))
                return GE_EXISTS;
        }
    }
    return GE_OK;
}

/* A cell as an operation has it, as text. */
static void cell_text(CaBook *b, const FmCell *at, u8 tag, const u8 *p, u16 n,
                      char *was, u16 size)
{
    char *buf = mem_palloc(FM_SRC_MAX);
    CaCell c;
    u16 k = 0;

    if (buf == NULL)
        return;
    memset(&c, 0, sizeof c);
    c.v.type = (u8)(tag & 7);
    c.flags = (u8)(tag & CE_CODE);
    switch (c.v.type) {
    case FMV_INT:
        k = 4;
        if (n >= k)
            c.v.u.i = (i32)gus_get32(p);
        break;
    case FMV_NUM:
        k = 8;
        if (n >= k) {
            c.v.u.n.hi = gus_get32(p);
            c.v.u.n.lo = gus_get32(p + 4);
        }
        break;
    case FMV_BOOL:
    case FMV_ERR:
        k = 1;
        c.v.err = *p;
        break;
    case FMV_TEXT:
        c.v.u.t = (const char *)p + 1;
        c.v.len = (u16)GUS_MIN(p[0], n - 1);    /* it can have been cut */
        k = (u16)(1 + p[0]);
        break;
    }
    strcpy(buf, "=...");
    if (!(tag & CE_CODE)) {
        if (k <= n || c.v.type == FMV_TEXT)
            ca_edit_text(b, at, &c, buf);
    } else if (k + 2 <= n && k + 2 + gus_get16(p + k) <= n) {
        c.clen = gus_get16(p + k);
        c.code = p + k + 2;
        ca_edit_text(b, at, &c, buf);
    }
    (void)gus_strlcpy(was, buf, size);
    mem_pfree(buf);
}

static int co_lost(void *model, int what, const u8 *key, u16 klen,
                   const u8 *value, u16 vlen, DocNote *note)
{
    CaBook *b = model;
    const CaSheet *s = klen > 0 && what != CXN_NAME ? ca_sheet(b, key[0]) : NULL;
    FmCell at;
    u16 n;

    if (s != NULL && (b->nsheets > 1 || what == CXN_SHEET_GONE))
        (void)gus_strlcpy(note->of, s->name, sizeof note->of);
    switch (what) {
    case CXN_CELL:
    case CXN_CELL_GONE:
        if (klen < 5 || s == NULL)
            return 0;
        note->what = what == CXN_CELL ? DOC_LOST_VALUE : DOC_LOST_PLACE;
        at.sheet = key[0];
        at.row = gus_get16(key + 1);
        at.col = key[3];
        n = (u16)fm_col_name(at.col, note->where);
        (void)fm_utext(at.row + 1UL, note->where + n);
        if (vlen > 0)
            cell_text(b, &at, key[4], value, vlen, note->was, sizeof note->was);
        return 1;
    case CXN_SHEET_GONE:
        note->what = DOC_LOST_SHEET;
        return s != NULL;
    case CXN_NAME:
        note->what = DOC_LOST_SET;
        if (vlen > 2)
            memcpy(note->where, value + 2,
                   (u16)GUS_MIN((u16)GUS_MIN(value[1], vlen - 2), sizeof note->where - 1));
        return 1;
    default:
        note->what = DOC_LOST_SET;
        if (klen < 2)
            return 0;
        memcpy(note->where, key + 2, GUS_MIN((u16)(klen - 2), sizeof note->where - 1));
        memcpy(note->was, value, GUS_MIN(vlen, sizeof note->was - 1));
        return 1;
    }
}

/* Whether two CELLS, both bare, have a cell in common. */
static int have_cell(const u8 *a, u16 an, const u8 *b, u16 bn)
{
    u16 look[CA_OPLOOKS], look2[CA_OPLOOKS];
    CaRaw r, o;
    CaRawPart c;
    u32 key, other, low = 0xFFFFFFFFUL, high = 0;

    ca_raw_begin(&r, a, an, look);
    while (ca_raw_place(&r, &key)) {
        ca_raw_part(&r, &c);
        low = GUS_MIN(low, key);
        high = GUS_MAX(high, key);
    }
    ca_raw_begin(&o, b, bn, look2);
    while (ca_raw_place(&o, &other)) {
        ca_raw_part(&o, &c);
        if (other < low || other > high)
            continue;
        ca_raw_begin(&r, a, an, look);
        while (ca_raw_place(&r, &key)) {
            if (key == other)
                return 1;
            ca_raw_part(&r, &c);
        }
    }
    return r.bad || o.bad;
}

/* Cells that are not to be leave every other one where it is, and a property its
 * neighbours. Everything behind another change refers to the sheet as it would
 * have been; and so that the places of what is gone stay comparable, a change
 * that moves cells goes with the first of these. */
static int co_needs(const u8 *gone, u16 gn, u8 gflags, const u8 *op, u16 n)
{
    const u8 k = (u8)(gone[0] & ~(CO_REV | CO_BARE)),
             m = (u8)(op[0] & ~(CO_REV | CO_BARE));

    if (gn < 3 || n < 3)
        return 1;
    /* Rows or columns that go leave #REF! where a formula, on any sheet, or a name
     * means them, and the editor puts next to that what was there. For one that it
     * did not see, as this was in its place, nobody has done so, and the change
     * could not be taken back. */
    if (m == CO_SHIFT && (k == CO_CELLS || k == CO_NAME))
        return 1;
    if (k == CO_NAME || m == CO_NAME)
        return k == m && gus_get16(gone + 1) == gus_get16(op + 1);
    if (gone[1] != op[1] || (gflags & DOC_DERIVED))
        return 0;
    if (k == CO_PROP)
        return m == CO_PROP && gone[2] == op[2] && n >= op[2] + 3 &&
               gn >= op[2] + 3 && memcmp(gone + 3, op + 3, op[2]) == 0;
    if (k == CO_CELLS && m == CO_CELLS)
        return have_cell(gone, gn, op, n);
    return !((k == CO_CELLS || k == CO_COLS) &&
             (m == CO_PROP || (k != m && (m == CO_CELLS || m == CO_COLS))));
}

static void co_about(void *model, const u8 *op, u16 n, char *buf, u16 size)
{
    const u8 k = (u8)(op[0] & ~(CO_REV | CO_BARE));
    const CaSheet *s = n < 2 || k == CO_NAME ? NULL
                                             : ca_sheet((CaBook *)model, op[1]);

    if (s != NULL)
        (void)gus_strlcpy(buf, s->name, size);
}

/* Takes the numbers of a new sheet, name or property out of the grants. */
static void co_used(void *model, const u8 *op, u16 n)
{
    const CaBook *b = (const CaBook *)model;
    const u8 k = (u8)(op[0] & ~(CO_REV | CO_BARE));
    char key[24];
    u16 i, no = 0;

    if (k == CO_SHEET && n > 2)
        ca_grant_used(b, CA_GRANT_SHEET, op[1]);
    if (k == CO_NAME && n > 3)
        ca_grant_used(b, CA_GRANT_NAME, gus_get16(op + 1));
    if (k != CO_PROP || n < 3 || op[2] >= sizeof key || n < op[2] + 3)
        return;
    for (i = 0; i < op[2] && (op[3 + i] < '0' || op[3 + i] > '9'); i++)
        key[i] = (char)op[3 + i];
    key[i] = '\0';
    for (; i < op[2] && op[3 + i] >= '0' && op[3 + i] <= '9'; i++)
        no = (u16)(10 * no + op[3 + i] - '0');
    ca_grant_used(b, key, no);
}

const DocCo ca_co = {
    co_share, NULL, NULL, NULL, NULL, NULL, NULL, co_cut, co_clash, co_lost,
    NULL, NULL, co_needs, co_about, co_used, NULL, ca_place
};
