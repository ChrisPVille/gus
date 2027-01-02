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
 * With CO_REV "before" is what the operation makes. With CO_BARE there is no
 * "before", and the looks are numbered without those of it. */
#include "ca_int.h"
#include "caop.h"
#include "ca_rule.h"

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

int ca_cell_put(CaBook *b, const FmCell *at, const CaCell *c)
{
    int rc = ca_st_write(&b->sheet[at->sheet]->st, at->row, at->col, c);

    if (rc == GE_OK && (c->flags & CE_FORMULA))
        ca_deps_set(b, at, c->code, c->clen);
    return rc;
}

static int number(const FmVal *v)
{
    return v->type == FMV_INT || v->type == FMV_NUM;
}

/* A cell of an operation. The value of a formula that goes is set aside, and
 * one that comes back gets its own (cakeep.c). */
static int put_cell(CaBook *b, const FmCell *at, CaCell *c)
{
    CaSheet *s = b->sheet[at->sheet];
    CaCell old;

    if (!b->rekind) {
        /* Whoever refers to it shows differently if its look, its formula or
         * its being a number are other ones. */
        (void)ca_st_value(&s->st, at->row, at->col, &old);
        b->rekind = (u8)(((old.flags | c->flags) & CE_CODE) ||
                         old.look != c->look ||
                         number(&old.v) != number(&c->v));
    }
    if (b->listens) {
        old.flags = 0;
        if (s->st.formulas)
            (void)ca_st_value(&s->st, at->row, at->col, &old);
        if (old.flags & CE_CODE)
            (void)ca_st_read(&s->st, at->row, at->col, &old);
        if (b->quiet && ca_room->nasides && (c->flags & CE_CODE))
            (void)ca_aside_get(b, at, c);
        if (old.flags & CE_CODE)
            ca_aside_put(b, at, &old);
    }
    if (c->flags & CE_SOURCE)
        ca_source_seen(b, at);
    return ca_st_write(&s->st, at->row, at->col, c);
}

/* The cells of an operation, one after the other. */
static int next_cell(Rd *r, FmCell *at, CaCell *c)
{
    if (r->p >= r->end || r->bad)
        return 0;
    at->row = take(r, 2);
    at->col = (u8)take(r, 1);
    take_cell(r, &c[0]);
    take_cell(r, &c[1]);
    if (at->row >= FM_ROWS)
        r->bad = 1;
    return 1;
}

static void cells_begin(Rd *r, CaBook *b, const u8 *op, u16 n)
{
    memset(r, 0, sizeof *r);
    r->b = b;
    r->p = op + 4;
    r->end = op + n;
}

int ca_op_each(const u8 *op, u16 n,
               int (*fn)(void *ctx, const FmCell *at, CaCell *c), void *ctx)
{
    Rd r;
    CaCell c[2];
    FmCell at;
    int rc = GE_OK;

    if (n < 4)
        return GE_FORMAT;
    if (gus_get16(op + 2) != fm_code_version())
        return GE_VERSION;
    at.sheet = op[1];
    cells_begin(&r, NULL, op, n);
    while (rc == GE_OK && next_cell(&r, &at, c) && !r.bad)
        rc = fn(ctx, &at, c);
    return rc;
}

static int apply_cells(CaBook *b, const u8 *op, u16 n)
{
    Rd r;
    CaCell c[2];
    FmCell at;
    u16 i, undo;
    int rc = GE_OK, which = (op[0] & CO_REV) != 0;

    at.sheet = op[1];
    if (n < 4 || !ca_sheet(b, op[1]))
        return GE_FORMAT;
    if (gus_get16(op + 2) != fm_code_version())
        return GE_VERSION;
    cells_begin(&r, b, op, n);
    for (undo = 0; next_cell(&r, &at, c); undo++) {
        rc = r.bad ? (r.bad == 2 ? GE_NOMEM : GE_FORMAT)
                   : put_cell(b, &at, &c[which]);
        if (rc)
            break;
    }
    if (rc) {                   /* all or nothing: the first ones go back */
        cells_begin(&r, b, op, n);
        for (i = 0; i < undo && next_cell(&r, &at, c); i++)
            (void)put_cell(b, &at, &c[which ^ 1]);
    }
    return rc;
}

static void heard_cells(CaBook *b, const u8 *op, u16 n)
{
    Rd r;
    CaCell c[2];
    FmCell at;
    FmRange area;
    u16 count = 0;
    int which = (op[0] & CO_REV) != 0;

    at.sheet = op[1];
    cells_begin(&r, NULL, op, n);
    while (next_cell(&r, &at, c)) {
        if (c[which].flags & CE_FORMULA)
            ca_deps_set(b, &at, c[which].code, c[which].clen);
        else if (c[which ^ 1].flags & CE_FORMULA)
            ca_deps_set(b, &at, NULL, 0);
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
    ca_compile_all(b);
    ca_shift_adjust(&adj, op[1], cols, del, first, count);
    b->nmoved = 0;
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
            if (stale && b->nmoved <= CA_MOVED) {
                ca_range_set(&area, id, to.row, to.col, to.row, to.col);
                if (!ca_area_add(b->moved, &b->nmoved, CA_MOVED, &area))
                    b->nmoved = CA_MOVED + 1;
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
    return GE_OK;
}

/* Stops calculating after cells have moved. What was being calculated is not
 * where it was: it is found by its state. */
static void stop_moved(CaBook *b)
{
    const int busy = b->busy;
    FmRange all;
    FmCell at;
    u8 flags, id;

    ca_calc_stop(b);
    for (id = 0; id < CA_SHEETS && busy; id++) {
        if (!b->sheet[id] || b->sheet[id]->st.formulas == 0)
            continue;
        ca_range_set(&all, id, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        memset(&at, 0, sizeof at);
        while (at.row < FM_ROWS && ca_st_next(&b->sheet[id]->st, &all, &at,
                                              CA_FORMULAS, &flags)) {
            if ((flags & CE_STATE) == FM_BUSY << CE_STATE_AT)
                ca_st_state(&b->sheet[id]->st, at.row, at.col, FM_STALE);
            if (++at.col == 0)
                at.row++;
        }
    }
}

static void heard_shift(CaBook *b, const u8 *op)
{
    FmRange area;
    FmAdjust adj;
    const u16 first = gus_get16(op + 4);
    const int cols = op[2] != 0;
    u8 i;

    stop_moved(b);
    b->rekind = 1;
    ca_shift_adjust(&adj, op[1], cols,
                    (op[3] != 0) != ((op[0] & CO_REV) != 0), first,
                    gus_get16(op + 6));
    ca_pend_shift(b, &adj);
    if (b->quiet != 1 || b->nmoved > CA_MOVED)
        b->all = 1;
    for (i = 0; i < b->nmoved && !b->all; i++)
        ca_pend(b, &b->moved[i]);
    ca_range_set(&area, op[1], cols ? 0 : first, cols ? first : 0,
                 FM_ROWS - 1, FM_COLS - 1);
    if (b->touched)
        b->touched(b->touched_ctx, &area, 1);
}

/* ---- the others ---- */

static int apply_sheet(CaBook *b, Rd *r, u8 id, int which)
{
    char name[2][FM_NAME_MAX + 1];
    u8 place[2];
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
    return GE_OK;
}

static int apply_cols(CaBook *b, Rd *r, u8 id, int which)
{
    CaSheet *s = ca_sheet(b, id);
    CaCol c[2];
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
    return rc;
}

/* 1 if columns have other looks: those from r->c0 to r->c1. */
static int heard_cols(CaBook *b, const u8 *op, u16 n, FmRange *r)
{
    Rd rd;
    u16 col, look;
    int any = 0;

    memset(&rd, 0, sizeof rd);
    rd.b = b;
    rd.p = op + 2;
    rd.end = op + n;
    while (rd.p < rd.end && !rd.bad) {
        col = take(&rd, 1);
        (void)take(&rd, 1);
        look = take_look(&rd);
        (void)take(&rd, 1);
        if (take_look(&rd) != look && !rd.bad) {
            r->c0 = (u8)(any ? GUS_MIN(r->c0, col) : col);
            r->c1 = (u8)(any ? GUS_MAX(r->c1, col) : col);
            any = b->rekind = 1;
        }
    }
    return any;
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
        if (ca_st_next(&s->st, &r, &at, CA_FORMULAS, &flags))
            ca_compile_all(b);
        rc = ca_st_permute(&s->st, &r, perm, count);
    }
    mem_pfree(perm);
    return rc;
}

static void heard_perm(CaBook *b, const u8 *op)
{
    FmRange r;
    FmCell at;
    u8 flags;

    ca_range_set(&r, op[1], gus_get16(op + 2), op[4],
                 (u16)(gus_get16(op + 2) + gus_get16(op + 6) - 1), op[5]);
    at.row = r.r0;
    at.col = r.c0;
    b->rekind = 1;
    if (ca_st_next(&b->sheet[op[1]]->st, &r, &at, CA_FORMULAS, &flags))
        stop_moved(b);
    ca_changed(b, &r, 0);
}

static int apply_prop(CaBook *b, Rd *r, u8 sheet, int which)
{
    char key[32], *value = NULL;
    const char *v[2];
    u16 n[2];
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
    return rc;
}

/* ---- the document type ---- */

static int change(CaBook *b, const u8 *op, u16 n)
{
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

/* A number for what an operation does, the negative one for the opposite. */
static u16 mark_of(const u8 *op, u16 n)
{
    u16 i, h = (u16)(op[0] & ~CO_REV);

    for (i = 1; i < n && i < 12; i++)
        h = (u16)((h << 3) + (h >> 13) + op[i]);
    h = (u16)(h + n);
    return op[0] & CO_REV ? (u16)(0U - h) : h;
}

static int apply_bare(CaBook *b, const u8 *op, u16 n);

static int op_apply(void *model, const u8 *op, u16 n)
{
    CaBook *b = model;
    int rc;

    if (n > 0 && (op[0] & CO_BARE))
        return apply_bare(b, op, n);
    if (!b->listens) {
        rc = change(b, op, n);
        b->quiet = 1;
        if (rc == GE_OK)
            ca_op_heard(b, op, n);
        b->quiet = 0;
        return rc;
    }
    if (b->away == 0)           /* a slice of a save put all back */
        b->quiet = 0;
    if (b->quiet == 0 && ca_room->aside_of)     /* spares loading it on DOS */
        ca_aside_clear();
    rc = change(b, op, n);
    if (rc)
        return rc;
    b->away = (u16)(b->away + mark_of(op, n));
    if (b->quiet < 2)
        b->quiet++;
    if (b->quiet == 2 && ca_room->aside_lost && ca_room->aside_of == b &&
        (op[0] & ~CO_REV) == CO_CELLS)
        b->all = 1;                 /* values are missing */
    return GE_OK;
}

void ca_op_heard(CaBook *b, const u8 *op, u16 n)
{
    FmRange all;
    Rd r;
    char key[32];
    const u8 kind = (u8)(op[0] & ~CO_REV);

    if (b->keep)
        ca_keep_heard(b, kind == CO_SHIFT || kind == CO_PERM);
    ca_range_set(&all, op[1], 0, 0, FM_ROWS - 1, FM_COLS - 1);
    switch (kind) {
    case CO_CELLS:
        heard_cells(b, op, n);
        break;
    case CO_SHIFT:
        heard_shift(b, op);
        break;
    case CO_PERM:
        heard_perm(b, op);
        break;
    case CO_NAME:
        if (b->rules != NULL)
            b->rules->good = 0;
        b->rekind = 1;
        ca_name_changed(b, gus_get16(op + 1));
        break;
    case CO_PROP:
        /* What is seen in the cells: the frozen ones, and what ca_rule.h
         * has. */
        r.p = op + 2;
        r.end = op + n;
        r.bad = 0;
        take_str(&r, key, sizeof key);
        if (op[1] != CA_BOOK && ca_prop_rows(key, &all))
            ca_pend(b, &all);           /* for SUBTOTAL */
        if (b->touched)
            b->touched(b->touched_ctx, &all, ca_prop_shows(key)
                                             ? CA_LAYOUT : CA_PROPERTY);
        break;
    case CO_SHEET:
        if (b->rules != NULL)
            b->rules->good = 0;
        b->rekind = 1;
        if (!b->sheet[op[1]])
            ca_calc_stop(b);
        /* fall through */
    default:
        if (kind == CO_COLS && heard_cols(b, op, n, &all))
            ca_pend(b, &all);
        if (b->touched) {
            ca_range_set(&all, op[1], 0, 0, FM_ROWS - 1, FM_COLS - 1);
            b->touched(b->touched_ctx, &all, CA_LAYOUT);
        }
    }
    b->quiet = 0;
    b->away = 0;
}

/* ---- bare operations ---- */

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

/* Passes over what an operation of the other kinds says of one time. */
static void side_of(Rd *r, u8 kind)
{
    u16 n;

    if (kind != CO_PROP) {
        (void)take(r, 1);
        (void)take_text(r, &n);
        if (kind == CO_NAME)
            (void)take(r, 7);
    } else if ((n = take(r, 2)) != 0xFFFFU) {
        (void)take(r, n);
    }
}

/* r is where the two sides begin; returns the kind. */
static u8 sides_begin(Rd *r, const u8 *op, u16 n)
{
    const u8 kind = (u8)(op[0] & ~(CO_REV | CO_BARE));
    u16 k;

    memset(r, 0, sizeof *r);
    r->p = op;
    r->end = op + n;
    (void)take(r, (u16)(kind == CO_NAME ? 3 : 2));
    if (kind == CO_PROP)
        (void)take_text(r, &k);
    return kind;
}

static int op_bare(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    const int rev = n > 0 && (op[0] & CO_REV);
    const u8 *from, *mid;
    Rd r;
    u16 i, k, count;
    u8 kind;
    int rc;

    if (n < 3 || n > cap)
        return n < 3 ? GE_FORMAT : GE_TOOBIG;
    if (op[0] & CO_BARE)
        return GE_FORMAT;
    kind = sides_begin(&r, op, n);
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
        from = r.p;
        side_of(&r, kind);
        mid = r.p;
        side_of(&r, kind);
        if (r.bad || r.p != r.end)
            return GE_FORMAT;
        k = (u16)(from - op);
        memcpy(out, op, k);
        if (!rev) {
            n = (u16)(mid - op);
            memcpy(out + k, from, (u16)(n - k));
        } else {
            n = (u16)(k + (r.end - mid));
            memcpy(out + k, mid, (u16)(n - k));
        }
        kind |= CO_BARE;
        break;
    default:
        return GE_FORMAT;
    }
    out[0] = kind;
    *outlen = n;
    return GE_OK;
}

/* A bare operation as it would have been made in this workbook: cells and
 * columns. room has O_CELL_MAX bytes. */
static int full_cells(CaBook *b, const u8 *op, u16 n, u8 *out, u16 cap,
                      u16 *outlen, u8 *room)
{
    const int cols = op[0] == (CO_COLS | CO_BARE);
    const u16 head = (u16)(cols ? 2 : 4);
    CaSheet *s = ca_sheet(b, op[1]);
    Rd r;
    CaEdit e;                   /* for the numbers of the looks */
    CaCell c;
    CaCol col;
    FmCell at;
    u8 *q;
    u16 k = head, size, where;
    int i;

    if (n < head || s == NULL)
        return GE_FORMAT;
    if (!cols && gus_get16(op + 2) != fm_code_version())
        return GE_VERSION;
    memset(&e, 0, sizeof e);
    e.b = b;
    cells_begin(&r, b, op, n);
    r.p = op + head;
    memcpy(out, op, head);
    while (r.p < r.end) {
        where = (u16)(r.p - op);
        at.row = cols ? 0 : take(&r, 2);
        at.col = (u8)take(&r, 1);
        if (cols) {
            col.width = (u8)take(&r, 1);
            col.look = take_look(&r);
        } else {
            take_cell(&r, &c);
        }
        if (r.bad || at.row >= FM_ROWS)
            return r.bad == 2 ? GE_NOMEM : GE_FORMAT;
        size = (u16)(cols ? 1 : 3);
        if (cap - k < size)
            return GE_TOOBIG;
        memcpy(out + k, op + where, size);
        k = (u16)(k + size);
        for (i = 0; i < 2; i++) {
            if (i > 0 && cols)
                ca_col_get(s, at.col, &col);
            else if (i > 0)
                (void)ca_st_read(&s->st, at.row, at.col, &c);
            q = cols ? ca_op_col(&e, room, &col) : ca_op_cell(&e, room, &c);
            if (q == NULL || q - room > cap - k)
                return GE_TOOBIG;
            memcpy(out + k, room, (u16)(q - room));
            k = (u16)(k + (q - room));
        }
    }
    *outlen = (u16)(k > head ? k : 0);  /* nothing is no operation */
    return GE_OK;
}

/* The others: what is there now goes behind what comes. */
static int full_other(CaBook *b, const u8 *op, u16 n, u8 *out, u16 cap,
                      u16 *outlen)
{
    char key[32];
    const CaSheet *s;
    const CaName *t;
    const char *v = "";
    Rd r;
    u8 *q = out + n;
    const u8 kind = sides_begin(&r, op, n);
    u16 len;

    if (kind != CO_SHEET && kind != CO_NAME && kind != CO_PROP)
        return GE_FORMAT;
    side_of(&r, kind);
    if (r.bad || r.p != r.end)
        return GE_FORMAT;
    if (kind == CO_PROP) {
        r.p = op + 2;
        take_str(&r, key, sizeof key);
        v = ca_prop(b, op[1], key);
        if (r.bad)
            return GE_FORMAT;
        if (key[0] == 0 && take(&r, 2) != 0xFFFFU)
            v = NULL;                   /* one more: see ca_prop() */
        len = (u16)(v != NULL ? strlen(v) : 0);
    } else if (kind == CO_NAME) {
        t = ca_name(b, gus_get16(op + 1));
        if (t != NULL)
            v = t->name;
        len = (u16)strlen(v);
    } else {
        s = ca_sheet(b, op[1]);
        if (s != NULL)
            v = s->name;
        len = (u16)strlen(v);
    }
    if (cap < n || (u16)(cap - n) < (u16)(len + 10))
        return GE_TOOBIG;
    memcpy(out, op, n);
    if (kind == CO_PROP) {
        gus_put16(q, v != NULL ? len : 0xFFFFU);
        q += 2;
        if (v != NULL)
            memcpy(q, v, len);
        q += len;
    } else if (kind == CO_NAME) {
        *q++ = (u8)(t != NULL && t->set);
        q = put_text(q, v, len);
        memset(q, 0, 7);
        if (t != NULL) {
            q[0] = t->r.sheet;
            gus_put16(q + 1, t->r.r0);
            q[3] = t->r.c0;
            gus_put16(q + 4, t->r.r1);
            q[6] = t->r.c1;
        }
        q += 7;
    } else {
        *q++ = (u8)(s != NULL ? ca_sheet_place(b, op[1]) : 255);
        q = put_text(q, v, len);
    }
    *outlen = (u16)(q - out);
    return GE_OK;
}

static int full_from(CaBook *b, const u8 *op, u16 n, u8 *out, u16 cap,
                     u16 *outlen)
{
    const u8 kind = (u8)(op[0] & ~CO_BARE);
    u8 *room;
    int rc;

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

static int apply_bare(CaBook *b, const u8 *op, u16 n)
{
    u8 *full = mem_palloc(DOC_OP_MAX);
    u16 len;
    int rc = GE_NOMEM;

    if (full != NULL)
        rc = full_from(b, op, n, full, DOC_OP_MAX, &len);
    if (rc == GE_OK && len > 0)
        rc = op_apply(b, full, len);
    mem_pfree(full);
    return rc;
}

/* What the program makes itself is full. */
static int op_complete(void *model, const u8 *op, u16 n, u8 *out, u16 cap,
                       u16 *outlen)
{
    if (n > 0 && (op[0] & CO_BARE))
        return full_from(model, op, n, out, cap, outlen);
    if (n > cap)
        return GE_TOOBIG;
    memcpy(out, op, n);
    *outlen = n;
    return GE_OK;
}

static int op_invert(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    int rc = n > 0 && (op[0] & CO_BARE) ? GE_FORMAT
        : op_complete(NULL, op, n, out, cap, outlen);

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
    NULL, NULL, &ca_gc_steps, ca_transform, op_bare, ca_checksum, 1
};
