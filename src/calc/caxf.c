/* caxf.c -- two operations on a workbook that were made on the same state: what
 * each has to be after the other (SY-9, docs/phase3/transform.md, 1.6). Also
 * the checksum that is equal for equal replicas, and numbers from a grant.
 *
 * Operations are bare here (ca_int.h). Where the earlier and the later say
 * something about the same thing, the later wins, except that what only
 * follows from another change (DOC_DERIVED) loses against what does not.
 *
 * An operation that takes away or moves what the other one has just written
 * gets a helper in front: it empties what goes, and it writes formulas as they
 * are when the change is taken back. So the operation finds what it must find,
 * and its inverse is exact. Helpers are derived. */
#include "ca_int.h"
#include "caop.h"
#include "caxf.h"

/* One of the two. */
typedef struct Side {
    const u8 *op;
    u16 n;
    u8 flags;
    u8 kind;
    u8 side;                    /* DOC_XF_A, DOC_XF_B */
} Side;

/* The beginning of DocXf.work; operations are made behind it. */
#define BITS 2048
typedef struct Work {
    u16 look[2][CA_OPLOOKS];
    u8 map[CA_OPLOOKS + 1];
    u8 bits[BITS / 8];
} Work;

#define OUT(x) ((x)->work + sizeof(Work))

static int emit(DocXf *x, const Side *s, const u8 *op, u16 n, u8 flags)
{
    return x->emit(x->ctx, s->side, op, n, flags);
}

static int stays(DocXf *x, const Side *s)
{
    return emit(x, s, s->op, s->n, s->flags);
}

static int both_stay(DocXf *x, const Side *p, const Side *q)
{
    const int rc = stays(x, p);

    return rc != GE_OK ? rc : stays(x, q);
}

/* A helper in front of s takes its place in the undo step. */
static int helped(DocXf *x, const Side *s, const u8 *op, u16 n)
{
    int rc = GE_OK;

    if (n > 0)
        rc = emit(x, s, op, n, (u8)((s->flags & DOC_JOIN) | DOC_DERIVED));
    return rc != GE_OK ? rc
        : emit(x, s, s->op, s->n, (u8)(s->flags | (n > 0 ? DOC_JOIN : 0)));
}

/* 1 if p loses where both say something about the same thing. */
static int loses(const Side *p, const Side *q)
{
    const int pd = p->flags & DOC_DERIVED, qd = q->flags & DOC_DERIVED;

    return pd != qd ? pd != 0 : p->side == DOC_XF_A;
}

static int neither_derived(const Side *p, const Side *q)
{
    return !((p->flags | q->flags) & DOC_DERIVED);
}

/* ---- cells and columns ---- */

/* Notes a cell that is lost; not one that was only emptied. */
static void note_cell(DocXf *x, int what, const Side *s, u32 key,
                      const CaRawPart *c)
{
    u8 k[5];

    if (x->note == NULL || c->tag == 0 || s->kind != CO_CELLS ||
        (s->flags & DOC_DERIVED))
        return;
    k[0] = s->op[1];
    gus_put16(k + 1, (u16)(key >> 8));
    k[3] = (u8)key;
    k[4] = c->tag;
    x->note(x->ctx, what, s->side, k, sizeof k, s->op + c->rest, c->n);
}

static const u8 *code_in(const CaRaw *r, const CaRawPart *c)
{
    return r->op + c->rest + c->n - c->clen;
}

static u16 bit_of(u32 key)
{
    return (u16)(((u16)(key >> 8) * 16U + (u16)(key & 255)) % BITS);
}

static int same_part(const CaRaw *r, const CaRawPart *c, const CaRaw *s,
                     const CaRawPart *d)
{
    const u8 *t, *u;

    if (c->tag != d->tag || c->n != d->n || !c->look != !d->look ||
        memcmp(r->op + c->rest, s->op + d->rest, c->n) != 0)
        return 0;
    if (c->look == 0)
        return 1;
    t = r->op + r->look[c->look - 1];
    u = s->op + s->look[d->look - 1];
    return *t == *u && memcmp(t, u, (u16)(*t + 1)) == 0;
}

/* 1 if only one of two cells is of an array, or they are of arrays that are not the
 * same: one of the two would be left with a hole. */
static int other_array(const CaRaw *r, const CaRawPart *c, const CaRaw *s,
                       const CaRawPart *d)
{
    u16 a[2], b[2];
    int k = FM_ARR_NONE, m = FM_ARR_NONE;

    if (!r->cols && (c->tag & CE_FORMULA))
        k = fm_code_array(code_in(r, c), c->clen, &a[0], &a[1]);
    if (!s->cols && (d->tag & CE_FORMULA))
        m = fm_code_array(code_in(s, d), d->clen, &b[0], &b[1]);
    return k != m ||
        (k != FM_ARR_NONE && (a[0] != b[0] || a[1] != b[1]));
}

/* Finds key in *w, from where it stands: operations mostly have
 * the same order. */
static int find(CaRaw *w, const Side *s, u32 key, CaRawPart *c)
{
    u32 k;
    int round;

    for (round = 0; round < 2; round++) {
        while (ca_raw_place(w, &k)) {
            ca_raw_part(w, c);
            if (k == key && !w->bad)
                return 1;
        }
        if (w->bad)
            return 0;
        ca_raw_begin(w, s->op, s->n, w->look);
    }
    return 0;
}

/* CELLS and CELLS, COLS and COLS, of one sheet. */
static int same_cells(DocXf *x, const Side *p, const Side *q)
{
    Work *const w = (Work *)x->work;
    const Side *const lost = loses(p, q) ? p : q, *const won = lost == p ? q : p;
    const int real = neither_derived(p, q);
    CaRaw r, o;
    CaRawPart c, d;
    u8 *out;
    u32 key;
    u16 i;

    ca_raw_begin(&o, won->op, won->n, w->look[1]);
    while (ca_raw_place(&o, &key)) {
        ca_raw_part(&o, &d);
        i = bit_of(key);
        w->bits[i / 8] |= (u8)(1 << i % 8);
    }
    ca_raw_begin(&r, lost->op, lost->n, w->look[0]);
    if (r.bad || o.bad)
        return GE_FORMAT;
    memcpy(OUT(x), lost->op, r.at);
    out = OUT(x) + r.at;
    while (ca_raw_place(&r, &key)) {
        ca_raw_part(&r, &c);
        if (r.bad)
            break;
        i = bit_of(key);
        if ((w->bits[i / 8] >> i % 8 & 1) && find(&o, won, key, &d)) {
            if (real && other_array(&r, &c, &o, &d))
                return DOC_XF_REFUSE;
            if (real && !same_part(&r, &c, &o, &d))
                note_cell(x, CXN_CELL, lost, key, &c);
            continue;
        }
        out = ca_raw_put(&r, &c, ca_raw_key(&r, key, out), w->map);
    }
    if (r.bad)
        return GE_FORMAT;
    i = (u16)(out - OUT(x));
    if (i > (r.cols ? 2 : 4)) {
        const int rc = emit(x, lost, OUT(x), i, lost->flags);

        if (rc != GE_OK)
            return rc;
    }
    return stays(x, won);
}

/* 1 if there is a cut between the rows (columns) b - 1 and b through the array
 * that the cell is of. Each of its cells looks for itself. */
static int cut(const u8 *code, u16 clen, const FmCell *at, int cols, u16 b)
{
    const u16 here = cols ? at->col : at->row;
    u16 a[2];

    switch (fm_code_array(code, clen, &a[0], &a[1])) {
    case FM_ARR_ANCHOR:
        return here < b && (u32)here + a[cols] > b;
    case FM_ARR_PART:
        return here >= b && (u16)(here - a[cols]) < b;
    }
    return 0;
}

/* 1 if an operation writes the cell key once more behind where r is: a step may
 * do that, and the last one counts. */
static int again(CaRaw r, u32 key)
{
    CaRawPart c;
    u32 k;

    while (ca_raw_place(&r, &k)) {
        if (k == key)
            return 1;
        ca_raw_part(&r, &c);
    }
    return 0;
}

/* Cells or columns against what moves or takes them: rows or columns in or out
 * (inv: the adjustment back), or a sheet that goes (inv: NULL). The
 * formulas in cells of other sheets change, too. */
static int adjusted_cells(DocXf *x, const Side *p, const Side *q,
                          const FmAdjust *adj, const FmAdjust *inv)
{
    Work *const w = (Work *)x->work;
    const int by_cols = adj->kind == FM_ADJ_INSCOLS ||
        adj->kind == FM_ADJ_DELCOLS;
    const u16 b0 = by_cols ? adj->area.c0 : adj->area.r0;
    u16 b1;                     /* the other place where arrays are cut */
    CaRaw r;
    CaRawPart c;
    FmCell at, to;
    u8 *out, *code;
    u32 key;
    u16 head, i;
    int front, rc, was;

    b1 = adj->kind == FM_ADJ_DELROWS || adj->kind == FM_ADJ_DELCOLS
        ? (u16)(b0 + adj->n)
        : (u16)((by_cols ? FM_COLS : FM_ROWS) - adj->n);
    for (front = 1; front >= 0; front--) {
        memset(w->map, 0, sizeof w->map);
        ca_raw_begin(&r, p->op, p->n, w->look[0]);
        if (r.bad)
            return GE_FORMAT;
        head = r.at;
        memcpy(OUT(x), p->op, head);
        out = OUT(x) + head;
        while (ca_raw_place(&r, &key)) {
            ca_raw_part(&r, &c);
            if (r.bad)
                break;
            if (c.tag & CE_SOURCE && !r.cols)
                return DOC_XF_REFUSE;   /* what it refers to is not known */
            at.sheet = p->op[1];
            at.row = (u16)(key >> 8);
            at.col = (u8)key;
            code = x->work + x->room - c.clen;
            memcpy(code, code_in(&r, &c), c.clen);
            if (c.clen > 0 && inv != NULL && at.sheet == adj->area.sheet &&
                (cut(code, c.clen, &at, by_cols, b0) ||
                 cut(code, c.clen, &at, by_cols, b1)))
                return DOC_XF_REFUSE;
            to = at;
            rc = fm_code_adjust(code, c.clen, &to, adj);
            if (front && rc == FM_ADJ_GONE) {
                if (c.tag != 0 || c.look != 0) {
                    out = ca_raw_key(&r, key, out);
                    *out++ = 0;
                    if (r.cols)
                        *out++ = 0;
                }
            } else if (front && rc == FM_ADJ_CHANGED) {
                was = 1;
                if (inv != NULL) {
                    (void)fm_code_adjust(code, c.clen, &to, inv);
                    was = memcmp(code, code_in(&r, &c), c.clen) != 0;
                }
                if (was && !again(r, key)) {
                    out = ca_raw_put(&r, &c, ca_raw_key(&r, key, out), w->map);
                    memcpy(out - c.clen, code, c.clen);
                }
            } else if (!front && rc == FM_ADJ_GONE) {
                note_cell(x, CXN_CELL_GONE, p, key, &c);
            } else if (!front) {
                out = ca_raw_key(&r, r.cols ? to.col
                                 : ((u32)to.row << 8) + to.col, out);
                out = ca_raw_put(&r, &c, out, w->map);
                memcpy(out - c.clen, code, c.clen);
            }
        }
        if (r.bad)
            return GE_FORMAT;
        i = (u16)(out - OUT(x));
        if (i == head)
            i = 0;
        rc = front ? helped(x, q, OUT(x), i)
            : i > 0 ? emit(x, p, OUT(x), i, p->flags) : GE_OK;
        if (rc != GE_OK)
            return rc;
    }
    return GE_OK;
}

/* 1 if an operation has formulas that are not compiled. What they mean depends
 * on the names and sheets there are when they will be. */
static int has_source(DocXf *x, const Side *p)
{
    CaRaw r;
    CaRawPart c;
    u32 key;

    ca_raw_begin(&r, p->op, p->n, ((Work *)x->work)->look[0]);
    while (ca_raw_place(&r, &key)) {
        ca_raw_part(&r, &c);
        if (c.tag & CE_SOURCE)
            return 1;
    }
    return 0;
}

/* ---- sorts ---- */

/* Cells against a sort: what is written goes along with its row, a formula as it
 * is (ca_st_permute). */
static int sorted_cells(DocXf *x, const Side *p, const Side *q)
{
    Work *const w = (Work *)x->work;
    const u16 r0 = gus_get16(q->op + 2), n = gus_get16(q->op + 6);
    CaRaw r;
    CaRawPart c;
    FmCell at, to;
    u8 *out, *code;
    u32 key;
    u16 i, a[2];
    int rc;

    ca_raw_begin(&r, p->op, p->n, w->look[0]);
    if (r.bad)
        return GE_FORMAT;
    memcpy(OUT(x), p->op, 4);
    out = OUT(x) + 4;
    while (ca_raw_place(&r, &key)) {
        ca_raw_part(&r, &c);
        if (r.bad)
            break;
        at.sheet = p->op[1];
        at.row = (u16)(key >> 8);
        at.col = (u8)key;
        if (at.row >= r0 && at.row - r0 < n && at.col >= q->op[4] &&
            at.col <= q->op[5]) {
            for (i = 0; i < n && gus_get16(q->op + 8 + 2 * i) != at.row - r0;
                 i++)
                ;
            to = at;
            to.row = (u16)(r0 + i);
            code = x->work + x->room - c.clen;
            memcpy(code, code_in(&r, &c), c.clen);
            if (i == n || (c.tag & CE_SOURCE) ||
                fm_code_array(code, c.clen, &a[0], &a[1]) != FM_ARR_NONE ||
                fm_code_copy(code, c.clen, &at, &to) > 0)
                return DOC_XF_REFUSE;   /* as a sort does, too */
            key = ((u32)to.row << 8) + to.col;
        }
        out = ca_raw_put(&r, &c, ca_raw_key(&r, key, out), w->map);
    }
    if (r.bad)
        return GE_FORMAT;
    rc = emit(x, p, OUT(x), (u16)(out - OUT(x)), p->flags);
    return rc != GE_OK ? rc : stays(x, q);
}

/* Columns in or out beside or behind what is sorted. */
static int shift_sorted(DocXf *x, const Side *p, const Side *q)
{
    const u16 at = gus_get16(p->op + 4), n = gus_get16(p->op + 6);
    const u16 c0 = q->op[4], c1 = q->op[5];
    int rc;

    if (p->op[2] == 0)          /* rows: see 1.6.3 */
        return DOC_XF_REFUSE;
    if (p->op[1] != q->op[1] || at > c1)
        return both_stay(x, p, q);
    if (p->op[3] ? at + n > c0 : at > c0 || c1 + n >= FM_COLS)
        return DOC_XF_REFUSE;
    memcpy(OUT(x), q->op, q->n);
    OUT(x)[4] = (u8)(p->op[3] ? c0 - n : c0 + n);
    OUT(x)[5] = (u8)(p->op[3] ? c1 - n : c1 + n);
    rc = emit(x, q, OUT(x), q->n, q->flags);
    return rc != GE_OK ? rc : stays(x, p);
}

static int overlap(const u8 *a, const u8 *b)
{
    const u16 r = gus_get16(a + 2), s = gus_get16(b + 2);

    return a[1] == b[1] && r < (u32)s + gus_get16(b + 6) &&
        s < (u32)r + gus_get16(a + 6) && a[4] <= b[5] && b[4] <= a[5];
}

/* ---- names and properties ---- */

/* NAME: kind, number (2), 1 if defined, text, sheet, row (2), column, row (2),
 * column. */
static int name_ok(const Side *s)
{
    return s->n >= 12 && s->n == 12 + s->op[4];
}

/* The same name, without its range or with another. */
static u16 name_with(u8 *out, const Side *s, const FmRange *r)
{
    u8 *p = out + s->n - 7;

    memcpy(out, s->op, s->n);
    if (r == NULL) {
        out[3] = 0;
        return s->n;
    }
    gus_put16(p + 1, r->r0);
    p[3] = r->c0;
    gus_put16(p + 4, r->r1);
    p[6] = r->c1;
    return s->n;
}

/* A shift, or a sheet that goes, against a name. */
static int adjusted_name(DocXf *x, const Side *p, const Side *q,
                         const FmAdjust *adj)
{
    const u8 *const o = q->op + q->n - 7;
    FmRange r;
    u16 n;
    int rc;

    ca_range_set(&r, o[0], gus_get16(o + 1), o[3], gus_get16(o + 4), o[6]);
    if (q->op[3] == 0 || r.sheet != adj->area.sheet)
        return both_stay(x, p, q);
    rc = fm_range_adjust(&r, adj);
    if (rc == FM_ADJ_SAME)
        return both_stay(x, p, q);
    n = name_with(OUT(x), q, rc == FM_ADJ_GONE ? NULL : &r);
    if (rc == FM_ADJ_GONE && x->note != NULL && !(q->flags & DOC_DERIVED))
        x->note(x->ctx, CXN_NAME, q->side, q->op + 1, 2, q->op + 3,
                (u16)(q->n - 3));
    rc = emit(x, q, OUT(x), n, q->flags);
    if (rc == GE_OK)
        rc = stays(x, p);
    /* where the name came first it is still the old one */
    return rc != GE_OK ? rc
        : emit(x, p, OUT(x), n, (u8)(p->flags | DOC_JOIN | DOC_DERIVED));
}

/* PROP: kind, sheet, key, length (2; 0xFFFF: none), value. */
static int prop_ok(const Side *s)
{
    u16 n;

    if (s->n < 5 || s->n < 5 + s->op[2])
        return 0;
    n = gus_get16(s->op + 3 + s->op[2]);
    return s->n - 5U - s->op[2] == (n == 0xFFFFU ? 0 : n);
}

/* They set the same thing: one of them is left. */
static int same_thing(DocXf *x, const Side *p, const Side *q, int what,
                      u16 key, u16 head)
{
    const Side *const lost = loses(p, q) ? p : q;

    if (x->note != NULL && neither_derived(p, q) &&
        (p->n != q->n || memcmp(p->op, q->op, p->n) != 0))
        x->note(x->ctx, what, lost->side, lost->op + 1, key, lost->op + head,
                (u16)(lost->n - head));
    return stays(x, lost == p ? q : p);
}

static int prop_addressed(const Side *s)
{
    char key[32];

    if (s->op[2] >= sizeof key)
        return 1;
    memcpy(key, s->op + 3, s->op[2]);
    key[s->op[2]] = 0;
    return ca_prop_addressed(key);
}

int ca_prop_addressed(const char *key)
{
    static const char *const none[] = {
        "header", "footer", "page", "lines", "protect", "link", "freeze",
        "calc", "history"
    };
    u16 i;

    for (i = 0; i < GUS_COUNT(none); i++)
        if (strcmp(key, none[i]) == 0)
            return 0;
    return 1;
}

/* Whether a property says something about cells of a sheet by its name: a rule
 * with a formula, or a tool. Which sheet cannot be known here. The '!' of a
 * note or of a chart, whose cells are on its own sheet, is only text. */
static int names_sheet(const Side *s)
{
    const u8 *const v = s->op + 5 + s->op[2];
    const u16 n = gus_get16(v - 2);

    return prop_addressed(s) && n != 0xFFFFU && memchr(v, '!', n) != NULL &&
        (s->op[2] < 5 || (memcmp(s->op + 3, "note", 4) != 0 &&
                          memcmp(s->op + 3, "chart", 5) != 0));
}

/* A property of a sheet that goes: the sheet is without it again. */
static int prop_of_gone(DocXf *x, const Side *p, const Side *q)
{
    const u16 head = (u16)(3 + q->op[2]);

    if (q->op[2] == 0)          /* one of several: it cannot be named */
        return DOC_XF_REFUSE;
    if (x->note != NULL && !(q->flags & DOC_DERIVED))
        x->note(x->ctx, CXN_SHEET_GONE, q->side, q->op + 1, 1, NULL, 0);
    memcpy(OUT(x), q->op, head);
    gus_put16(OUT(x) + head, 0xFFFFU);
    return helped(x, p, OUT(x),
                  (u16)(gus_get16(q->op + head) != 0xFFFFU ? head + 2 : 0));
}

/* ---- the table ---- */

/* The sheet goes that a CO_SHEET says something about. */
#define GOES(s) ((s)->op[2] == 255)

static int valid(const Side *s)
{
    u16 i, n;

    if (s->n < 3 || (s->op[0] & CO_REV))
        return 0;
    switch (s->kind) {
    case CO_CELLS:
        return s->n > 4 && s->op[0] == (CO_CELLS | CO_BARE);
    case CO_COLS:
        return s->op[0] == (CO_COLS | CO_BARE);
    case CO_SHEET:
        return s->op[0] == (CO_SHEET | CO_BARE) && s->n >= 4 &&
            s->n == 4 + s->op[3];
    case CO_NAME:
        return s->op[0] == (CO_NAME | CO_BARE) && name_ok(s);
    case CO_PROP:
        return s->op[0] == (CO_PROP | CO_BARE) && prop_ok(s);
    case CO_SHIFT:
        i = s->op[2] ? FM_COLS : FM_ROWS;
        if (s->n != 8 || s->op[0] != CO_SHIFT)
            return 0;
        n = gus_get16(s->op + 6);
        return n > 0 && n <= i && gus_get16(s->op + 4) <= i - n;
    case CO_PERM:
        return s->op[0] == CO_PERM && s->n >= 10 &&
            s->n == 8 + 2 * (u32)gus_get16(s->op + 6);
    }
    return 0;
}

/* A shift against an operation of a kind behind it. */
static int shifted(DocXf *x, const Side *p, const Side *q, FmAdjust *adj)
{
    const int same = p->op[1] == q->op[1];
    FmAdjust inv;

    ca_shift_adjust(adj, p->op[1], p->op[2], p->op[3], gus_get16(p->op + 4),
                    gus_get16(p->op + 6));
    switch (q->kind) {
    case CO_CELLS:
        ca_shift_adjust(&inv, p->op[1], p->op[2], !p->op[3],
                        gus_get16(p->op + 4), gus_get16(p->op + 6));
        return adjusted_cells(x, q, p, adj, &inv);
    case CO_COLS:
        if (same && p->op[2])
            return adjusted_cells(x, q, p, adj, adj);
        break;
    case CO_SHIFT:
        if (same)
            return DOC_XF_REFUSE;
        break;
    case CO_SHEET:
        if (same && GOES(q))
            return DOC_XF_REFUSE;
        break;
    case CO_NAME:
        return adjusted_name(x, p, q, adj);
    case CO_PERM:
        return shift_sorted(x, p, q);
    case CO_PROP:
        if (same ? prop_addressed(q) : names_sheet(q))
            return DOC_XF_REFUSE;
        break;
    }
    return both_stay(x, p, q);
}

/* A change to the set of sheets against an operation of another kind. */
static int resheeted(DocXf *x, const Side *p, const Side *q, FmAdjust *adj)
{
    memset(adj, 0, sizeof *adj);
    adj->kind = FM_ADJ_DELSHEET;
    adj->area.sheet = p->op[1];
    if (q->kind == CO_CELLS && has_source(x, q))
        return DOC_XF_REFUSE;
    if (q->kind == CO_PROP && !(GOES(p) && q->op[1] == p->op[1]) &&
        names_sheet(q))
        return DOC_XF_REFUSE;
    if (!GOES(p))
        return both_stay(x, p, q);
    if (q->kind == CO_CELLS)
        return adjusted_cells(x, q, p, adj, NULL);
    if (q->kind == CO_NAME)
        return adjusted_name(x, p, q, adj);
    if (q->op[1] != p->op[1])
        return both_stay(x, p, q);
    if (q->kind == CO_COLS)
        return adjusted_cells(x, q, p, adj, NULL);
    if (q->kind == CO_PROP)
        return prop_of_gone(x, p, q);
    if (x->note != NULL)                /* a sort: nothing is left of it */
        x->note(x->ctx, CXN_SHEET_GONE, q->side, q->op + 1, 1, NULL, 0);
    return stays(x, p);
}

int ca_transform(const u8 *a, u16 an, u8 aflags, const u8 *b, u16 bn,
                 u8 bflags, DocXf *x)
{
    Side s[2];
    const Side *p, *q;
    FmAdjust adj;
    int i;

    s[0].op = a;
    s[0].n = an;
    s[0].flags = aflags;
    s[0].side = DOC_XF_A;
    s[1].op = b;
    s[1].n = bn;
    s[1].flags = bflags;
    s[1].side = DOC_XF_B;
    for (i = 0; i < 2; i++) {
        s[i].kind = (u8)(s[i].n > 0 ? s[i].op[0] & ~(CO_REV | CO_BARE) : 0);
        if (!valid(&s[i]))
            return GE_FORMAT;
        if (s[i].kind == CO_CELLS &&
            gus_get16(s[i].op + 2) != fm_code_version())
            return GE_VERSION;
    }
    if ((u32)2 * (an + (u32)bn) + 512 > x->room &&
        sizeof(Work) + 2 * (u32)GUS_MAX(an, bn) > x->room)
        return GE_TOOBIG;
    memset(x->work, 0, sizeof(Work));
    /* p is the one that does more */
    i = s[1].kind == CO_SHIFT ||
        (s[1].kind == CO_SHEET && s[0].kind != CO_SHIFT);
    p = &s[i];
    q = &s[1 - i];
    if (p->kind == CO_SHIFT)
        return shifted(x, p, q, &adj);
    if (p->kind == CO_SHEET)
        return q->kind == CO_SHEET ? DOC_XF_REFUSE
            : resheeted(x, p, q, &adj);
    i = a[1] == b[1];           /* the sheet; not of names */
    if (p->kind == q->kind) {
        switch (p->kind) {
        case CO_CELLS:
        case CO_COLS:
            if (i)
                return same_cells(x, p, q);
            break;
        case CO_NAME:
            if (gus_get16(a + 1) == gus_get16(b + 1))
                return same_thing(x, p, q, CXN_NAME, 2, 3);
            break;
        case CO_PERM:
            if (overlap(a, b))
                return DOC_XF_REFUSE;
            break;
        case CO_PROP:
            if (i && a[2] == b[2] && memcmp(a + 3, b + 3, a[2]) == 0)
                return a[2] == 0 ? DOC_XF_REFUSE
                    : same_thing(x, p, q, CXN_PROP, (u16)(2 + a[2]),
                                 (u16)(5 + a[2]));
            break;
        }
        return both_stay(x, p, q);
    }
    if (q->kind == CO_CELLS || q->kind == CO_PERM) {
        p = q;
        q = p == &s[0] ? &s[1] : &s[0];
    }
    if (p->kind == CO_PERM && q->kind == CO_CELLS) {
        p = q;
        q = p == &s[0] ? &s[1] : &s[0];
    }
    if (p->kind == CO_CELLS && q->kind == CO_PERM && i)
        return sorted_cells(x, p, q);
    if (p->kind == CO_CELLS && q->kind == CO_NAME && has_source(x, p))
        return DOC_XF_REFUSE;
    if (p->kind == CO_PERM && q->kind == CO_PROP && i && prop_addressed(q))
        return DOC_XF_REFUSE;
    return both_stay(x, p, q);
}

/* ---- the checksum ---- */

static u32 add_look(CaBook *b, u32 crc, u16 look, char *buf)
{
    return gus_crc32(crc, (const u8 *)buf, ca_look_text(b, look, buf));
}

/* What a cell has: not the value of a formula, which may not be known yet. */
static u32 add_cell(CaBook *b, u32 crc, const FmCell *at, const CaCell *c,
                    char *buf)
{
    u8 h[16];
    u16 n = 6;

    h[0] = 'c';
    h[1] = at->sheet;
    gus_put16(h + 2, at->row);
    h[4] = at->col;
    h[5] = (u8)(c->flags & CE_CODE);
    crc = add_look(b, crc, c->look, buf);
    if (h[5]) {
        gus_put16(h + n, c->clen);
        crc = gus_crc32(crc, h, (u16)(n + 2));
        return gus_crc32(crc, c->code, c->clen);
    }
    h[n++] = c->v.type;
    switch (c->v.type) {
    case FMV_INT:
        gus_put32(h + n, (u32)c->v.u.i);
        n += 4;
        break;
    case FMV_NUM:
        gus_put32(h + n, c->v.u.n.hi);
        gus_put32(h + n + 4, c->v.u.n.lo);
        n += 8;
        break;
    case FMV_BOOL:
    case FMV_ERR:
        h[n++] = c->v.err;
        break;
    case FMV_TEXT:
        gus_put16(h + n, c->v.len);
        n += 2;
        crc = gus_crc32(crc, (const u8 *)c->v.u.t, c->v.len);
        break;
    }
    return gus_crc32(crc, h, n);
}

static u32 add_sheet(CaBook *b, u32 crc, u8 id, char *buf)
{
    CaSheet *s = ca_sheet(b, id);
    FmRange all;
    FmCell at;
    CaCell c;
    CaCol col;
    u16 i;
    u8 flags, h[3];

    h[0] = 's';
    h[1] = id;
    crc = gus_crc32(crc, h, 2);
    crc = gus_crc32(crc, (const u8 *)s->name, (u16)(strlen(s->name) + 1));
    for (i = 0; i < FM_COLS; i++) {
        ca_col_get(s, i, &col);
        if (col.width == 0 && col.look == 0)
            continue;
        h[0] = 'w';
        h[1] = (u8)i;
        h[2] = col.width;
        crc = add_look(b, gus_crc32(crc, h, 3), col.look, buf);
    }
    ca_range_set(&all, id, 0, 0, FM_ROWS - 1, FM_COLS - 1);
    at.sheet = id;
    at.row = 0;
    at.col = 0;
    while (at.row < FM_ROWS && ca_st_next(&s->st, &all, &at, CA_ANY, &flags)) {
        at.sheet = id;
        (void)ca_st_read(&s->st, at.row, at.col, &c);
        crc = add_cell(b, crc, &at, &c, buf);
        if (at.col == FM_COLS - 1) {
            at.col = 0;
            at.row++;
        } else {
            at.col++;
        }
    }
    return crc;
}

u32 ca_checksum(void *model)
{
    CaBook *const b = model;
    char *const buf = ca_room->find_text;
    const CaProp *p;
    const CaName *n;
    u32 crc = 0, sum = 0, one;
    u16 i;
    u8 h[10];

    ca_compile_all(b);
    for (i = 0; i < b->nsheets; i++)
        crc = add_sheet(b, crc, b->order[i], buf);
    for (i = 0; i < b->nnames; i++) {
        n = ca_name(b, i);
        if (!n->set)
            continue;
        h[0] = 'n';
        gus_put16(h + 1, i);
        h[3] = n->r.sheet;
        gus_put16(h + 4, n->r.r0);
        h[6] = n->r.c0;
        gus_put16(h + 7, n->r.r1);
        h[9] = n->r.c1;
        crc = gus_crc32(crc, h, sizeof h);
        crc = gus_crc32(crc, (const u8 *)n->name, (u16)(strlen(n->name) + 1));
    }
    for (p = b->props; p != NULL; p = p->next) {    /* in any order */
        one = gus_crc32(p->sheet, (const u8 *)p->key,
                        (u16)(strlen(p->key) + 1));
        sum += gus_crc32(one, (const u8 *)p->value, (u16)strlen(p->value));
    }
    gus_put32(h, sum);
    return gus_crc32(crc, h, 4);
}

/* ---- numbers from a grant ---- */

typedef struct CaGrant {
    struct CaGrant *next;
    char what[8];
    u16 at, end;                /* the next number; behind the last */
} CaGrant;

int ca_grant(CaBook *b, const char *what, u16 first, u16 n)
{
    CaGrant *g, **at;

    if (strlen(what) >= sizeof g->what || (u32)first + n > CA_NO_NUMBER)
        return GE_RANGE;
    g = mem_pcalloc(sizeof *g);
    if (g == NULL)
        return GE_NOMEM;
    strcpy(g->what, what);
    g->at = first;
    g->end = (u16)(first + n);
    for (at = &b->grants; *at != NULL; at = &(*at)->next)
        ;                       /* they are used in their order */
    *at = g;
    return GE_OK;
}

u16 ca_grant_take(const CaBook *b, const char *what)
{
    CaGrant *g;

    for (g = b->grants; g != NULL; g = g->next)
        if (g->at < g->end && strcmp(g->what, what) == 0)
            return g->at++;
    return CA_NO_NUMBER;
}

u16 ca_grant_left(const CaBook *b, const char *what)
{
    const CaGrant *g;
    u16 n = 0;

    for (g = b->grants; g != NULL; g = g->next)
        if (strcmp(g->what, what) == 0)
            n = (u16)(n + (g->end - g->at));
    return n;
}

void ca_grant_used(const CaBook *b, const char *what, u16 no)
{
    CaGrant *g;

    for (g = b->grants; g != NULL; g = g->next)
        if (no >= g->at && no < g->end && strcmp(g->what, what) == 0)
            g->at = (u16)(no + 1);
}

void ca_grant_end(CaBook *b)
{
    CaGrant *g;

    while ((g = b->grants) != NULL) {
        b->grants = g->next;
        mem_pfree(g);
    }
}
