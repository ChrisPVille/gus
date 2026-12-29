/* caop.c -- operations on a workbook (docs/formats/gc.md, "Operations").
 *
 *     kind (CO_* and CO_REV), then by kind
 *     CELLS   sheet, code version (2), then for each cell
 *             row (2), column, cell after, cell before
 *     SHIFT   sheet, 1 for columns, 1 for deleting, at (2), n (2)
 *     SHEET   number, after, before: place (255: it is not there), text
 *     NAME    number (2), after, before: 1 if defined, text, sheet, r0 (2),
 *             c0, r1 (2), c1
 *     COLS    sheet, then: column, after, before: width, look
 *     PERM    sheet, r0 (2), c0, c1, n (2), n numbers (2)
 *     PROP    sheet or 255, key, after, before: length (2, 0xFFFF: not set),
 *             bytes
 *
 * A text is a length (1) and bytes. A look is a number: 0 the plain one, 255
 * a text follows, else the look that came with the i-th 255 in this
 * operation. A cell is flags (CE_FORMULA, CE_SOURCE, type of the value,
 * O_LOOK), the look if O_LOOK, the value (4 bytes, 8 bytes, 1 or a text) and
 * the code: length (2), bytes. Formulas are without their state.
 *
 * With CO_REV "before" is what the operation makes. */
#include "ca_int.h"
#include "caop.h"

/* ---- writing ---- */

static u8 *put_text(u8 *p, const char *s, u16 n)
{
    *p++ = (u8)n;
    memcpy(p, s, n);
    return p + n;
}

/* The look by its place in the operation. Returns NULL if it has too many. */
static u8 *put_look(CaEdit *e, u8 *p, u16 look)
{
    u8 i;

    if (look == 0) {
        *p++ = 0;
        return p;
    }
    for (i = 0; i < e->nlooks; i++)
        if (e->looks[i] == look) {
            *p++ = (u8)(i + 1);
            return p;
        }
    if (e->nlooks == CA_OPLOOKS)
        return NULL;
    e->looks[e->nlooks++] = look;
    *p++ = 255;
    *p = (u8)ca_look_text(e->b, look, (char *)p + 1);
    return p + 1 + *p;
}

u8 *ca_op_cell(CaEdit *e, u8 *p, const CaCell *c)
{
    u8 tag = (u8)(c->v.type | (c->flags & CE_CODE) | (c->look ? O_LOOK : 0));

    *p++ = tag;
    if (c->look) {
        p = put_look(e, p, c->look);
        if (!p)
            return NULL;
    }
    e->data = p;
    switch (c->v.type) {
    case FMV_INT:
        gus_put32(p, (u32)c->v.u.i);
        p += 4;
        break;
    case FMV_NUM:
        gus_put32(p, c->v.u.n.hi);
        gus_put32(p + 4, c->v.u.n.lo);
        p += 8;
        break;
    case FMV_BOOL:
    case FMV_ERR:
        *p++ = c->v.err;
        break;
    case FMV_TEXT:
        p = put_text(p, c->v.u.t, c->v.len);
        break;
    }
    if (tag & CE_CODE) {
        gus_put16(p, c->clen);
        memcpy(p + 2, c->code, c->clen);
        p += 2 + c->clen;
    }
    return p;
}

u8 *ca_op_col(CaEdit *e, u8 *p, const CaCol *c)
{
    *p++ = c->width;
    return put_look(e, p, c->look);
}

/* ---- reading ---- */

typedef struct Rd {
    CaBook *b;
    const u8 *p, *end;
    u8 bad;
    u8 nlooks;
    u16 looks[CA_OPLOOKS];
} Rd;

static u16 take(Rd *r, u16 n)
{
    u16 v = 0;

    if ((u16)(r->end - r->p) < n) {
        r->bad = 1;
        r->p = r->end;
        return 0;
    }
    if (n == 1)
        v = *r->p;
    else if (n == 2)
        v = gus_get16(r->p);
    r->p += n;
    return v;
}

static const char *take_text(Rd *r, u16 *n)
{
    const u8 *p;

    *n = take(r, 1);
    p = r->p;
    (void)take(r, *n);
    return (const char *)p;
}

/* Copies a text, at most size - 1 bytes. */
static void take_str(Rd *r, char *buf, u16 size)
{
    u16 n;
    const char *s = take_text(r, &n);

    if (n >= size || r->bad) {
        r->bad = 1;
        n = 0;
    }
    memcpy(buf, s, n);
    buf[n] = 0;
}

static u16 take_look(Rd *r)
{
    u16 i = take(r, 1), n;
    const char *s;
    int look;

    if (i == 0)
        return 0;
    if (i == 255) {
        s = take_text(r, &n);
        if (r->bad || r->nlooks == CA_OPLOOKS) {
            r->bad = 1;
            return 0;
        }
        look = r->b ? ca_look(r->b, s, n) : 0;
        if (look < 0) {
            r->bad = 2;
            look = 0;
        }
        r->looks[r->nlooks++] = (u16)look;
        return (u16)look;
    }
    if (i > r->nlooks) {
        r->bad = 1;
        return 0;
    }
    return r->looks[i - 1];
}

static void take_cell(Rd *r, CaCell *c)
{
    u8 tag = (u8)take(r, 1);
    const u8 *p;
    u16 n;

    memset(c, 0, sizeof *c);
    c->v.type = (u8)(tag & 7);
    c->flags = (u8)(tag & CE_CODE);
    if (tag & O_LOOK)
        c->look = take_look(r);
    p = r->p;
    switch (c->v.type) {
    case FMV_EMPTY:
        break;
    case FMV_INT:
        (void)take(r, 4);
        if (!r->bad)
            c->v.u.i = (i32)gus_get32(p);
        break;
    case FMV_NUM:
        (void)take(r, 8);
        if (!r->bad) {
            c->v.u.n.hi = gus_get32(p);
            c->v.u.n.lo = gus_get32(p + 4);
        }
        break;
    case FMV_BOOL:
    case FMV_ERR:
        c->v.err = (u8)take(r, 1);
        break;
    case FMV_TEXT:
        c->v.u.t = take_text(r, &n);
        c->v.len = n;
        break;
    default:
        r->bad = 1;
    }
    if (c->flags) {
        c->clen = take(r, 2);
        c->code = r->p;
        (void)take(r, c->clen);
        if (c->clen == 0 || c->clen > FM_SRC_MAX)
            r->bad = 1;
        c->flags |= CE_STALE;
    }
}

/* ---- cells ---- */

/* Puts a cell into the book, with all that goes with it. */
int ca_cell_put(CaBook *b, const FmCell *at, const CaCell *c)
{
    CaSheet *s = b->sheet[at->sheet];
    CaCell old;
    int rc;

    old.flags = 0;
    if (s->st.formulas)
        (void)ca_st_value(&s->st, at->row, at->col, &old);
    rc = ca_st_write(&s->st, at->row, at->col, c);
    if (rc)
        return rc;
    if (c->flags & CE_FORMULA)
        ca_deps_set(b, at, c->code, c->clen);
    else if (old.flags & CE_FORMULA)
        ca_deps_set(b, at, NULL, 0);
    if (c->flags & CE_SOURCE)
        ca_source_seen(b, at);
    return GE_OK;
}

static int apply_cells(CaBook *b, const u8 *op, u16 n)
{
    Rd r;
    CaCell c[2];
    FmCell at;
    FmRange area;
    u16 count = 0, undo = 0, i;
    int rc = GE_OK, back = 0, which = (op[0] & CO_REV) != 0;

    at.sheet = op[1];
    if (n < 4 || !ca_sheet(b, op[1]))
        return GE_FORMAT;
    if (gus_get16(op + 2) != fm_code_version())
        return GE_VERSION;
again:
    memset(&r, 0, sizeof r);
    r.b = b;
    r.p = op + 4;
    r.end = op + n;
    for (i = 0; r.p < r.end && !(back && i == undo); i++) {
        at.row = take(&r, 2);
        at.col = (u8)take(&r, 1);
        take_cell(&r, &c[0]);
        take_cell(&r, &c[1]);
        if (r.bad || at.row >= FM_ROWS) {
            rc = r.bad == 2 ? GE_NOMEM : GE_FORMAT;
        } else {
            int e = ca_cell_put(b, &at, &c[which ^ back]);

            if (!back)
                rc = e;
        }
        if (rc && !back) {      /* all or nothing: the first i go back */
            undo = i;
            back = 1;
            goto again;
        }
        if (count++ == 0) {
            ca_range_set(&area, at.sheet, at.row, at.col, at.row, at.col);
        } else if (at.row > area.r1 + 1U || at.row < area.r0 ||
                   at.col > area.c1 + 1U || at.col < area.c0) {
            ca_changed(b, &area, 0);
            ca_range_set(&area, at.sheet, at.row, at.col, at.row, at.col);
        } else {
            area.r1 = GUS_MAX(area.r1, at.row);
            area.c1 = GUS_MAX(area.c1, at.col);
        }
    }
    if (count)
        ca_changed(b, &area, 0);
    return rc;
}

/* ---- rows and columns ---- */

/* The adjustment that goes with a shift. */
void ca_shift_adjust(FmAdjust *a, u8 sheet, int cols, int del, u16 at, u16 n)
{
    memset(a, 0, sizeof *a);
    a->kind = cols ? (del ? FM_ADJ_DELCOLS : FM_ADJ_INSCOLS)
                   : (del ? FM_ADJ_DELROWS : FM_ADJ_INSROWS);
    a->area.sheet = sheet;
    if (cols)
        a->area.c0 = (u8)at;
    else
        a->area.r0 = at;
    a->n = n;
}

/* 1 if there is a cell in rows (columns) at..at+n-1. */
static int any_in(CaSheet *s, u8 id, int cols, u16 at, u16 n)
{
    FmRange r;
    FmCell c;
    u8 flags;

    ca_range_set(&r, id, 0, 0, FM_ROWS - 1, FM_COLS - 1);
    if (cols) {
        r.c0 = (u8)at;
        r.c1 = (u8)(at + n - 1);
    } else {
        r.r0 = at;
        r.r1 = (u16)(at + n - 1);
    }
    c.row = r.r0;
    c.col = r.c0;
    return ca_st_next(&s->st, &r, &c, CA_ANY, &flags);
}

static int shift_cols(CaSheet *s, u16 at, u16 n, int del)
{
    CaCol *t;
    u16 rest = (u16)(FM_COLS - at - n);

    if (!s->cols)
        return GE_OK;
    t = mem_lock(s->cols);
    if (del) {
        memmove(t + at, t + at + n, (u16)(rest * sizeof(CaCol)));
        memset(t + FM_COLS - n, 0, (u16)(n * sizeof(CaCol)));
    } else {
        memmove(t + at + n, t + at, (u16)(rest * sizeof(CaCol)));
        memset(t + at, 0, (u16)(n * sizeof(CaCol)));
    }
    mem_unlock(s->cols);
    return GE_OK;
}

static int apply_shift(CaBook *b, const u8 *op, u16 n)
{
    u8 *const was = ca_room->op_was, *const code = ca_room->op_code;
    CaSheet *s, *t;
    FmRange all, area;
    FmCell at, to;
    FmAdjust adj;
    CaCell c;
    u16 first, count, size;
    u8 flags, id;
    int cols, del, stale;

    if (n != 8)
        return GE_FORMAT;
    s = ca_sheet(b, op[1]);
    cols = op[2] != 0;
    del = (op[3] != 0) != ((op[0] & CO_REV) != 0);
    first = gus_get16(op + 4);
    count = gus_get16(op + 6);
    size = (u16)(cols ? FM_COLS : FM_ROWS);
    if (!s || count == 0 || first >= size || count > size - first)
        return GE_FORMAT;
    /* what is deleted, or falls off the sheet, must be empty */
    if (any_in(s, op[1], cols, (u16)(del ? first : size - count), count))
        return GE_FORMAT;
    ca_calc_stop(b);
    ca_compile_all(b);
    ca_shift_adjust(&adj, op[1], cols, del, first, count);
    ca_pend_shift(b, &adj);
    for (id = 0; id < CA_SHEETS; id++) {
        t = b->sheet[id];
        if (!t || t->st.formulas == 0)
            continue;
        ca_range_set(&all, id, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        memset(&at, 0, sizeof at);
        while (ca_st_next(&t->st, &all, &at, CA_FORMULAS, &flags)) {
            at.sheet = id;
            (void)ca_st_read(&t->st, at.row, at.col, &c);
            memcpy(was, c.code, c.clen);
            memcpy(code, c.code, c.clen);
            to = at;
            (void)fm_code_adjust(code, c.clen, &to, &adj);
            stale = (flags & CE_STATE) != 0;
            if (memcmp(was, code, c.clen) != 0) {
                ca_st_code(&t->st, at.row, at.col, code);
                stale = 1;
            } else if ((to.row != at.row || to.col != at.col) &&
                       (fm_code_uses(code, c.clen) & FM_USES_PLACE)) {
                stale = 1;
            }
            if (stale) {
                ca_st_state(&t->st, at.row, at.col, FM_STALE);
                ca_range_set(&area, id, to.row, to.col, to.row, to.col);
                ca_pend(b, &area);
            }
            if (at.col < FM_COLS - 1) {
                at.col++;
            } else {
                at.col = 0;
                at.row++;
            }
        }
    }
    if (del)
        ca_st_shift(&s->st, cols, (u16)(first + count), (i16)-(i16)count);
    else
        ca_st_shift(&s->st, cols, first, (i16)count);
    if (cols)
        (void)shift_cols(s, first, count, del);
    ca_range_set(&area, op[1], cols ? 0 : first, cols ? first : 0,
                 FM_ROWS - 1, FM_COLS - 1);
    if (b->touched)
        b->touched(b->touched_ctx, &area, 1);
    return GE_OK;
}

/* ---- the others ---- */

static int apply_sheet(CaBook *b, Rd *r, u8 id, int which)
{
    char name[2][FM_NAME_MAX + 1];
    u8 place[2];
    FmRange all;
    CaSheet *s;
    int i, rc = GE_OK, is;

    for (i = 0; i < 2; i++) {
        place[i] = (u8)take(r, 1);
        take_str(r, name[i], sizeof name[i]);
    }
    if (r->bad || id >= CA_SHEETS)
        return GE_FORMAT;
    s = b->sheet[id];
    if ((s != NULL) != (place[which ^ 1] != 255))
        return GE_FORMAT;
    if (place[which] != 255 && ((is = ca_sheet_find(b, name[which],
            (u16)strlen(name[which]))) >= 0) && is != id)
        return GE_FORMAT;
    if (place[which] == 255) {
        if (s->st.cells)
            return GE_FORMAT;
        ca_calc_stop(b);
        ca_sheet_drop(b, id);
    } else if (!s) {
        rc = ca_sheet_make(b, id, name[which], place[which]);
    } else {
        strcpy(s->name, name[which]);
        i = ca_sheet_place(b, id);
        memmove(b->order + i, b->order + i + 1,
                (u16)(b->nsheets - i - 1));
        i = GUS_MIN(place[which], b->nsheets - 1);
        memmove(b->order + i + 1, b->order + i,
                (u16)(b->nsheets - i - 1));
        b->order[i] = id;
    }
    if (rc == GE_OK && b->touched) {
        ca_range_set(&all, id, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        b->touched(b->touched_ctx, &all, 1);
    }
    return rc;
}

static int apply_name(CaBook *b, Rd *r, u16 id, int which)
{
    CaName t[2], *n;
    int i, rc;

    for (i = 0; i < 2; i++) {
        t[i].set = (u8)take(r, 1);
        take_str(r, t[i].name, sizeof t[i].name);
        t[i].r.sheet = (u8)take(r, 1);
        t[i].r.r0 = take(r, 2);
        t[i].r.c0 = (u8)take(r, 1);
        t[i].r.r1 = take(r, 2);
        t[i].r.c1 = (u8)take(r, 1);
    }
    if (r->bad || t[which].r.sheet >= CA_SHEETS ||
        t[which].r.r1 >= FM_ROWS || t[which].r.r0 > t[which].r.r1 ||
        t[which].r.c0 > t[which].r.c1)
        return GE_FORMAT;
    rc = ca_name_make(b, id);
    if (rc)
        return rc;
    n = ca_name(b, id);
    /* a name that was new keeps its text: formulas may have the number */
    if (t[which].name[0] == 0)
        strcpy(t[which].name, t[which ^ 1].name);
    *n = t[which];
    ca_name_changed(b, id);
    return GE_OK;
}

static int apply_cols(CaBook *b, Rd *r, u8 id, int which)
{
    CaSheet *s = ca_sheet(b, id);
    CaCol c[2];
    FmRange area;
    u16 col;
    int i, rc = GE_OK;

    if (!s)
        return GE_FORMAT;
    while (r->p < r->end && rc == GE_OK) {
        col = take(r, 1);
        for (i = 0; i < 2; i++) {
            c[i].width = (u8)take(r, 1);
            c[i].look = take_look(r);
            c[i].pad = 0;
        }
        /* only the first can fail for want of memory */
        if (r->bad)
            return r->bad == 2 ? GE_NOMEM : GE_FORMAT;
        rc = ca_col_set(s, col, &c[which]);
    }
    if (rc == GE_OK && b->touched) {
        ca_range_set(&area, id, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        b->touched(b->touched_ctx, &area, 1);
    }
    return rc;
}

static int apply_perm(CaBook *b, const u8 *op, u16 n, int which)
{
    CaSheet *s = n >= 8 ? ca_sheet(b, op[1]) : NULL;
    FmRange r;
    FmCell at;
    u8 flags;
    u16 count, i, k, *perm;
    int rc = GE_OK;

    if (!s)
        return GE_FORMAT;
    r.sheet = op[1];
    r.r0 = gus_get16(op + 2);
    r.c0 = op[4];
    r.c1 = op[5];
    count = gus_get16(op + 6);
    if (count == 0 || count > (DOC_OP_MAX - 8) / 2 || n != 8 + 2 * count ||
        r.c0 > r.c1 || (u32)r.r0 + count > FM_ROWS)
        return GE_FORMAT;
    r.r1 = (u16)(r.r0 + count - 1);
    perm = mem_palloc((u16)(count * sizeof(u16)));
    if (!perm)
        return GE_NOMEM;
    memset(perm, 0xFF, (u16)(count * sizeof(u16)));
    for (i = 0; i < count && rc == GE_OK; i++) {
        k = gus_get16(op + 8 + 2 * i);
        if (k >= count)
            rc = GE_FORMAT;
        else if (which)
            perm[k] = i;
        else
            perm[i] = k;
    }
    for (i = 0; i < count && rc == GE_OK && which; i++)
        if (perm[i] == 0xFFFFU)
            rc = GE_FORMAT;
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    if (rc == GE_OK) {
        if (ca_st_next(&s->st, &r, &at, CA_FORMULAS, &flags)) {
            ca_calc_stop(b);
            ca_compile_all(b);
        }
        rc = ca_st_permute(&s->st, &r, perm, count);
    }
    mem_pfree(perm);
    if (rc)
        return rc;
    ca_changed(b, &r, 0);
    return GE_OK;
}

static int apply_prop(CaBook *b, Rd *r, u8 sheet, int which)
{
    char key[32], *value = NULL;
    const char *v[2];
    u16 n[2];
    FmRange area;
    int i, rc;

    take_str(r, key, sizeof key);
    for (i = 0; i < 2; i++) {
        n[i] = take(r, 2);
        v[i] = (const char *)r->p;
        if (n[i] != 0xFFFFU)
            (void)take(r, n[i]);
    }
    if (r->bad)
        return GE_FORMAT;
    if (n[which] != 0xFFFFU) {
        value = mem_palloc((u16)(n[which] + 1));
        if (!value)
            return GE_NOMEM;
        memcpy(value, v[which], n[which]);
        value[n[which]] = 0;
    }
    rc = ca_prop_set(b, sheet, key, value);
    mem_pfree(value);
    if (rc == GE_OK && b->touched) {
        ca_range_set(&area, sheet, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        b->touched(b->touched_ctx, &area, 1);
    }
    return rc;
}

/* ---- the document type ---- */

static int op_apply(void *model, const u8 *op, u16 n)
{
    CaBook *b = model;
    Rd r;
    int which;

    if (n < 3)
        return GE_FORMAT;
    which = (op[0] & CO_REV) != 0;
    memset(&r, 0, sizeof r);
    r.b = b;
    r.end = op + n;
    r.p = op + 2;
    switch (op[0] & ~CO_REV) {
    case CO_CELLS:
        return apply_cells(b, op, n);
    case CO_SHIFT:
        return apply_shift(b, op, n);
    case CO_SHEET:
        return apply_sheet(b, &r, op[1], which);
    case CO_NAME:
        r.p = op + 3;
        return apply_name(b, &r, gus_get16(op + 1), which);
    case CO_COLS:
        return apply_cols(b, &r, op[1], which);
    case CO_PERM:
        return apply_perm(b, op, n, which);
    case CO_PROP:
        return apply_prop(b, &r, op[1], which);
    }
    return GE_FORMAT;
}

/* Operations are made in full. */
static int op_complete(void *model, const u8 *op, u16 n, u8 *out, u16 cap,
                       u16 *outlen)
{
    (void)model;
    if (n > cap)
        return GE_TOOBIG;
    memcpy(out, op, n);
    *outlen = n;
    return GE_OK;
}

static int op_invert(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    int rc = op_complete(NULL, op, n, out, cap, outlen);

    if (rc == GE_OK)
        out[0] ^= CO_REV;
    return rc;
}

static int op_create(void **model)
{
    CaBook *b;
    int rc = ca_book_new(&b);

    if (rc)
        return rc;
    rc = ca_sheet_make(b, 0, "Sheet1", 0);
    if (rc) {
        ca_book_free(b);
        return rc;
    }
    *model = b;
    return GE_OK;
}

static void op_destroy(void *model)
{
    ca_book_free(model);
}

static void op_set_rev(void *model, u32 rev)
{
    ((CaBook *)model)->rev = rev;
}

static u32 op_get_rev(void *model)
{
    return ((CaBook *)model)->rev;
}

const DocType ca_doctype = {
    "calc", "gc", op_create, ca_gc_load, ca_gc_save, op_destroy,
    op_complete, op_apply, op_invert, op_set_rev, op_get_rev,
    NULL, NULL
};
