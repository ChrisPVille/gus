/* caedit.c -- making changes to a workbook: from what the user wants to
 * operations. */
#include "ca_int.h"
#include "ca_more.h"
#include "ca_chart.h"
#include "ca_rule.h"
#include "caop.h"

#define code_buf (ca_room->edit_code)

/* 1, and e->rc is set, if the sheet is protected. */
static int guarded(CaEdit *e, u8 sheet)
{
    const CaSheet *s = ca_sheet(e->b, sheet);

    if (e->rc == GE_OK && s != NULL && s->prot && !e->force)
        e->rc = GE_PERM;
    return e->rc != GE_OK;
}

/* ---- collecting ---- */

void ca_begin(CaEdit *e, Doc *d)
{
    memset(e, 0, sizeof *e);
    e->doc = d;
    e->b = d ? doc_model(d) : NULL;
    e->cap = DOC_OP_MAX;
    e->buf = mem_palloc(e->cap);
    if (!e->buf) {
        e->cap = 2 * O_CELL_MAX + 16;
        e->buf = mem_palloc(e->cap);
        if (!e->buf)
            e->rc = GE_NOMEM;
    }
}

/* Applies the operation in e->buf. */
static void apply(CaEdit *e)
{
    int rc;

    if (e->rc || e->n == 0)
        return;
    if (e->doc)
        rc = doc_apply(e->doc, e->buf, e->n, (e->done ? DOC_JOIN : 0) |
                                            (e->derived ? DOC_DERIVED : 0));
    else
        rc = ca_doctype.apply(e->b, e->buf, e->n);
    if (rc)
        e->rc = rc;
    else
        e->done = 1;
    e->n = 0;
    e->nlooks = 0;
}

void ca_flush(CaEdit *e)
{
    apply(e);
    e->n = 0;
}

int ca_end(CaEdit *e)
{
    ca_flush(e);
    ca_array_check(e);
    mem_pfree(e->buf);
    e->buf = NULL;
    if (e->rc && e->done && e->doc)
        (void)doc_cancel(e->doc);
    return e->rc;
}

void ca_put(CaEdit *e, const FmCell *at, const CaCell *c)
{
    CaSheet *s = ca_sheet(e->b, at->sheet);
    CaCell old;
    const u8 *after, *before;
    u8 *p, *q;
    u8 looks, tag;
    u16 look = c->look;

    if (e->rc)
        return;
    if (!s) {
        e->rc = GE_RANGE;
        return;
    }
    if (s->prot && !e->force && ca_locked(e->b, at)) {
        e->rc = GE_PERM;
        return;
    }
    if (e->n && (e->sheet != at->sheet || (e->buf[0] & ~CO_REV) != CO_CELLS ||
                 e->cap - e->n < 2 * O_CELL_MAX + 8 ||
                 e->nlooks + 2 > CA_OPLOOKS))
        ca_flush(e);
    if (e->rc)
        return;
    if (c->flags & CE_CODE)
        ca_array_note(e, at, c);
    if (e->n == 0) {
        e->buf[0] = CO_CELLS;
        e->buf[1] = e->sheet = at->sheet;
        gus_put16(e->buf + 2, fm_code_version());
        e->n = 4;
    }
    looks = e->nlooks;
    p = e->buf + e->n;
    gus_put16(p, at->row);
    p[2] = at->col;
    q = ca_op_cell(e, p + 3, c);        /* first: *c may be in the scratch */
    after = e->data;                    /* of the store */
    tag = p[3];
    (void)ca_st_read(&s->st, at->row, at->col, &old);
    if (old.flags & CE_CODE)
        ca_array_note(e, at, &old);
    before = q;
    q = ca_op_cell(e, q, &old);
    if (look == old.look && tag == *before &&
        before - after == q - e->data &&
        memcmp(after, e->data, (u16)(before - after)) == 0) {
        e->nlooks = looks;              /* nothing changes */
        if (e->n == 4)
            e->n = 0;
        return;
    }
    e->n = (u16)(q - e->buf);
}

u16 ca_need_width(CaBook *b, CaSheet *s, u16 col, const CaCell *c)
{
    const char *fmt = ca_format_at(b, s, col, c);
    CaCell day = *c;
    char buf[64];

    if (fmt[0] == 0 || (c->v.type != FMV_INT && c->v.type != FMV_NUM))
        return 0;
    if (strchr(fmt, 'y') != NULL) {
        memset(&day.v, 0, sizeof day.v);
        day.v.type = FMV_INT;
        day.v.u.i = gus_days_from_civil(2028, 12, 28) + FM_DAY_1970;
    }
    return (u16)(ca_show(b, s, col, &day, 0, buf, sizeof buf, NULL) + 1);
}

void ca_widen(CaEdit *e, const FmCell *at, const CaCell *c)
{
    CaSheet *s = ca_sheet(e->b, at->sheet);
    CaCol col;
    u16 n;

    if (e->rc || !s || (s->prot && !e->force))
        return;
    ca_col_get(s, at->col, &col);
    if (col.width || (n = ca_need_width(e->b, s, at->col, c)) <= CA_WIDTH)
        return;
    col.width = (u8)GUS_MIN(n, CA_WIDTH_MAX);
    ca_col(e, at->sheet, at->col, &col);
}

int ca_type(CaEdit *e, const FmCell *at, const char *text, FmError *err)
{
    CaSheet *s = ca_sheet(e->b, at->sheet);
    const char *fmt;
    CaCell c;
    int kind, look;

    if (e->rc || !s)
        return e->rc;
    if (text[0] == '{' && text[1] == '=')
        return ca_array_type(e, at, NULL, text, err);
    (void)ca_st_value(&s->st, at->row, at->col, &c);
    c.flags = 0;
    c.clen = 0;
    c.code = NULL;
    kind = fm_entry(&e->b->host, text, &c.v, &fmt);
    if (kind == FM_ENT_FORMULA) {
        look = fm_compile(&e->b->host, at, text, code_buf, &c.clen, err);
        if (look)
            return look;
        memset(&c.v, 0, sizeof c.v);
        c.flags = CE_FORMULA;
        c.code = code_buf;
    } else if (kind == FM_ENT_EMPTY) {
        c.v.type = FMV_EMPTY;
    } else if (kind == FM_ENT_TEXT && c.v.len > FM_TEXT_MAX) {
        if (err) {
            err->why = FMP_LONG;
            err->pos = FM_TEXT_MAX;
        }
        return GE_FORMAT;
    } else if (fmt &&
               ca_look_get(e->b, ca_look_at(s, at->col, c.look))->general) {
        look = ca_look_with(e->b, ca_look_at(s, at->col, c.look), fmt, 0, 0);
        if (look >= 0)
            c.look = (u16)look;
    }
    ca_put(e, at, &c);
    if (kind == FM_ENT_VALUE && fmt)
        ca_widen(e, at, &c);
    if (kind == FM_ENT_FORMULA) {       /* room for the date it will show */
        c.kind = ca_kind_code(e->b, at, code_buf, c.clen);
        c.v.type = FMV_INT;
        if (c.kind != FMK_UNKNOWN)
            ca_widen(e, at, &c);
    }
    return e->rc;
}

/* ---- going through cells ---- */

/* The next cell of a range from *at on; moves on after it with step(). */
static int next(CaBook *b, const FmRange *r, FmCell *at, int what, u8 *flags)
{
    CaSheet *s = ca_sheet(b, r->sheet);

    return s && at->row <= r->r1 && ca_st_next(&s->st, r, at, what, flags);
}

static void start(const FmRange *r, FmCell *at)
{
    at->sheet = r->sheet;
    at->row = r->r0;
    at->col = r->c0;
}

static void step(const FmRange *r, FmCell *at)
{
    if (at->col < r->c1) {
        at->col++;
    } else {
        at->col = r->c0;
        at->row++;
    }
}

static void whole(u8 sheet, FmRange *r)
{
    ca_range_set(r, sheet, 0, 0, FM_ROWS - 1, FM_COLS - 1);
}

static int inside(const FmRange *r, const FmCell *c)
{
    return c->sheet == r->sheet && c->row >= r->r0 && c->row <= r->r1 &&
        c->col >= r->c0 && c->col <= r->c1;
}

/* ---- columns, properties, names ---- */

void ca_col(CaEdit *e, u8 sheet, u16 col, const CaCol *c)
{
    CaSheet *s = ca_sheet(e->b, sheet);
    CaCol old;
    u8 *p;

    if (e->rc || !s)
        return;
    ca_col_get(s, col, &old);
    if ((old.width == c->width && old.look == c->look) || guarded(e, sheet))
        return;
    if (e->n && ((e->buf[0] & ~CO_REV) != CO_COLS || e->sheet != sheet ||
                 e->cap - e->n < 2 * CA_LOOK_MAX + 16 ||
                 e->nlooks + 2 > CA_OPLOOKS))
        ca_flush(e);
    if (e->rc)
        return;
    if (e->n == 0) {
        e->buf[0] = CO_COLS;
        e->buf[1] = e->sheet = sheet;
        e->n = 2;
    }
    p = e->buf + e->n;
    *p++ = (u8)col;
    p = ca_op_col(e, p, c);
    p = ca_op_col(e, p, &old);
    e->n = (u16)(p - e->buf);
}

static u8 *put_str(u8 *p, const char *s)
{
    *p = (u8)strlen(s);
    memcpy(p + 1, s, *p);
    return p + 1 + *p;
}

static u8 *put_value(u8 *p, const char *s)
{
    u16 n = (u16)(s ? strlen(s) : 0xFFFFU);

    gus_put16(p, n);
    if (s)
        memcpy(p + 2, s, n);
    return p + 2 + (s ? n : 0);
}

void ca_set_prop(CaEdit *e, u8 sheet, const char *key, const char *value)
{
    const char *old = ca_prop(e->b, sheet, key);
    u8 *p;
    u16 no;

    if (value && !*key)
        old = NULL;
    if (e->rc || (!old && !value) ||
        (old && value && strcmp(old, value) == 0))
        return;
    /* How it is looked at and printed can change; not what it says. */
    if ((ca_rule_kind(key, &no) >= 0 || strcmp(key, "filter") == 0 ||
         strncmp(key, "chart", 5) == 0) && guarded(e, sheet))
        return;
    ca_flush(e);
    if (e->rc)
        return;
    if ((value ? strlen(value) : 0) + (old ? strlen(old) : 0) + 80 > e->cap) {
        e->rc = GE_TOOBIG;
        return;
    }
    e->buf[0] = CO_PROP;
    e->buf[1] = sheet;
    p = put_str(e->buf + 2, key);
    p = put_value(p, value);
    p = put_value(p, old);
    e->n = (u16)(p - e->buf);
    ca_flush(e);
}

static u8 *put_name(u8 *p, int set, const char *name, const FmRange *r)
{
    *p = (u8)set;
    p = put_str(p + 1, name);
    p[0] = r->sheet;
    gus_put16(p + 1, r->r0);
    p[3] = r->c0;
    gus_put16(p + 4, r->r1);
    p[6] = r->c1;
    return p + 7;
}

/* Compiles the formulas with unknown names again. */
static void learn_names(CaEdit *e)
{
    char *const src = ca_room->edit_src;
    CaBook *b = e->b;
    FmRange all;
    FmCell at;
    CaCell c;
    u16 len;
    u8 flags, i;
    const u8 force = e->force, derived = e->derived;

    ca_flush(e);
    e->force = 1;
    e->derived = 1;
    for (i = 0; i < CA_SHEETS && !e->rc; i++) {
        whole(i, &all);
        start(&all, &at);
        while (next(b, &all, &at, CA_FORMULAS, &flags)) {
            if (flags & CE_FORMULA) {
                (void)ca_st_read(&b->sheet[i]->st, at.row, at.col, &c);
                if ((fm_code_uses(c.code, c.clen) & FM_USES_UNKNOWN) &&
                    fm_source(&b->host, &at, c.code, c.clen, src) == GE_OK &&
                    fm_compile(&b->host, &at, src, code_buf, &len, NULL) ==
                    GE_OK) {
                    c.code = code_buf;
                    c.clen = len;
                    ca_put(e, &at, &c);
                }
            }
            step(&all, &at);
        }
    }
    ca_flush(e);
    e->force = force;
    e->derived = derived;
}

void ca_set_name(CaEdit *e, u16 id, const char *name, const FmRange *r)
{
    CaName old, *n = ca_name(e->b, id);
    u8 *p;

    ca_flush(e);
    if (e->rc)
        return;
    if (id == CA_NO_NUMBER) {
        e->rc = CA_RC_NO_NUMBER;
        return;
    }
    memset(&old, 0, sizeof old);
    if (n)
        old = *n;
    if (!name)
        name = old.name;
    if (r ? old.set && strcmp(old.name, name) == 0 &&
            ca_range_same(&old.r, r) : !old.set)
        return;
    e->buf[0] = CO_NAME;
    gus_put16(e->buf + 1, id);
    p = put_name(e->buf + 3, r != NULL, name, r ? r : &old.r);
    p = put_name(p, old.set, old.name, &old.r);
    e->n = (u16)(p - e->buf);
    ca_flush(e);
    if (r && !old.set && !e->rc)
        learn_names(e);
}

/* ---- ranges ---- */

void ca_clear(CaEdit *e, const FmRange *r, int what)
{
    CaSheet *s = ca_sheet(e->b, r->sheet);
    FmCell at;
    CaCell c, empty;
    CaCol col;
    u8 flags;
    u16 i;

    if (!s)
        return;
    memset(&empty, 0, sizeof empty);
    start(r, &at);
    while (!e->rc && next(e->b, r, &at, CA_ANY, &flags)) {
        if (what == (CA_CONTENT | CA_LOOKS_TOO)) {
            ca_put(e, &at, &empty);
        } else {
            (void)ca_st_read(&s->st, at.row, at.col, &c);
            if (what == CA_CONTENT) {
                empty.look = c.look;
                ca_put(e, &at, &empty);
            } else {
                c.look = 0;
                ca_put(e, &at, &c);
            }
        }
        step(r, &at);
    }
    if ((what & CA_LOOKS_TOO) && r->r0 == 0 && r->r1 == FM_ROWS - 1)
        for (i = r->c0; i <= r->c1; i++) {
            ca_col_get(s, i, &col);
            col.look = 0;
            ca_col(e, r->sheet, i, &col);
        }
}

void ca_copy(CaEdit *e, const CaCell *c, const FmCell *from,
             const FmCell *to)
{
    CaCell t = *c;

    if (c->flags & CE_CODE) {
        memcpy(code_buf, c->code, c->clen);
        if (c->flags & CE_FORMULA)
            (void)fm_code_copy(code_buf, c->clen, from, to);
        t.code = code_buf;
        t.v.type = FMV_EMPTY;
    }
    ca_put(e, to, &t);
}

void ca_fill(CaEdit *e, const FmRange *r, int right)
{
    CaSheet *s = ca_sheet(e->b, r->sheet);
    CaCell c;
    FmCell from, to;
    u16 k, i;

    if (!s)
        return;
    ca_compile_all(e->b);
    from.sheet = to.sheet = r->sheet;
    if (right) {
        for (i = r->r0; i <= r->r1; i++)
            for (k = r->c0 + 1U; k <= r->c1 && !e->rc; k++) {
                from.row = to.row = i;
                from.col = r->c0;
                to.col = (u8)k;
                (void)ca_st_read(&s->st, from.row, from.col, &c);
                ca_copy(e, &c, &from, &to);
            }
        return;
    }
    for (i = r->r0 + 1U; i <= r->r1; i++)
        for (k = r->c0; k <= r->c1 && !e->rc; k++) {
            from.row = r->r0;
            to.row = i;
            from.col = to.col = (u8)k;
            (void)ca_st_read(&s->st, from.row, from.col, &c);
            ca_copy(e, &c, &from, &to);
        }
}

/* The own look of a cell in this column that makes it look like `look`. */
static int own_look(CaBook *b, const CaSheet *s, u16 col, int look)
{
    CaCol c;

    ca_col_get(s, col, &c);
    if (look == (int)c.look)
        return 0;
    return look == 0 ? ca_look(b, "General", 7) : look;
}

#define EMPTIES 4096            /* empty cells that get a look at a time */

void ca_format(CaEdit *e, const FmRange *r, const char *fmt, u8 mask, u8 bits)
{
    CaSheet *s = ca_sheet(e->b, r->sheet);
    CaCell c;
    CaCol col;
    FmCell at;
    FmRange area = *r;
    int columns = r->r0 == 0 && r->r1 == FM_ROWS - 1, all, look;
    int from = -1, to = 0;              /* the last pair: mostly the same */
    u8 flags;
    u16 i;

    if (!s)
        return;
    for (i = r->c0; columns && i <= r->c1; i++) {
        ca_col_get(s, i, &col);
        look = ca_look_with(e->b, col.look, fmt, mask, bits);
        if (look < 0) {
            e->rc = look;
            return;
        }
        col.look = (u16)look;
        ca_col(e, r->sheet, i, &col);
    }
    ca_flush(e);
    all = !columns && (u32)(r->r1 - r->r0 + 1U) *
        (u16)(r->c1 - r->c0 + 1U) <= EMPTIES;
    start(&area, &at);
    while (!e->rc && at.row <= area.r1) {
        if (!all && !next(e->b, &area, &at, CA_ANY, &flags))
            break;
        (void)ca_st_read(&s->st, at.row, at.col, &c);
        if (c.look || !columns) {
            look = ca_look_at(s, at.col, c.look);
            if (look != from) {
                from = look;
                to = ca_look_with(e->b, (u16)look, fmt, mask, bits);
            }
            look = to < 0 ? to : own_look(e->b, s, at.col, to);
            if (look < 0) {
                e->rc = look;
                return;
            }
            c.look = (u16)look;
            ca_put(e, &at, &c);
        }
        step(&area, &at);
    }
}

/* ---- rows, columns, sheets ----
 * Much of what these do follows from the one thing the user wants: formulas that
 * point elsewhere, names, charts, notes that move along. Those operations have
 * old contents in a new place, so if somebody else changes the same thing at the
 * same moment his change counts: e->derived. The names and the formulas that
 * ca_move() changes are not among them: there is no operation that says
 * that the cells have moved, from which a transform could find them again. */

/* Changes all formulas and names as `a` says. With inv set only so far that
 * the operation to come can be taken back: a reference that a deletion cuts
 * off, say, is cut off now, in an operation that knows the old one. */
static void adjust_all(CaEdit *e, const FmAdjust *a, const FmAdjust *inv,
                       const FmRange *skip, const FmRange *skip2)
{
    u8 *const code = ca_room->edit_code2;
    CaBook *b = e->b;
    FmRange all;
    FmCell at, to;
    CaCell c;
    u8 flags, i;
    const u8 force = e->force;

    e->force = 1;
    for (i = 0; i < CA_SHEETS && !e->rc; i++) {
        whole(i, &all);
        start(&all, &at);
        while (next(b, &all, &at, CA_FORMULAS, &flags)) {
            if (!(skip && inside(skip, &at)) &&
                !(skip2 && inside(skip2, &at))) {
                (void)ca_st_read(&b->sheet[i]->st, at.row, at.col, &c);
                memcpy(code, c.code, c.clen);
                to = at;
                if (fm_code_adjust(code, c.clen, &to, a) != FM_ADJ_GONE) {
                    if (inv)
                        (void)fm_code_adjust(code, c.clen, &to, inv);
                    if (memcmp(code, c.code, c.clen) != 0) {
                        c.code = code;
                        ca_put(e, &at, &c);
                        if (e->rc)
                            break;
                    }
                }
            }
            step(&all, &at);
        }
    }
    ca_flush(e);
    e->force = force;
}

static void adjust_names(CaEdit *e, const FmAdjust *a)
{
    CaName *n;
    FmRange r;
    u16 i;
    int rc;

    for (i = 0; i < e->b->nnames && !e->rc; i++) {
        n = ca_name(e->b, i);
        if (!n->set || n->r.sheet != a->area.sheet)
            continue;
        r = n->r;
        rc = fm_range_adjust(&r, a);
        if (rc != FM_ADJ_SAME)
            ca_set_name(e, i, NULL, rc == FM_ADJ_GONE ? NULL : &r);
    }
}

/* Properties that are a range move along. */
static void adjust_props(CaEdit *e, const FmAdjust *a)
{
    static const char *const keys[3] = { "print", "titles", "filter" };
    const char *v;
    char buf[40];
    FmRange r;
    int i, rc;

    for (i = 0; i < 3; i++) {
        v = ca_prop(e->b, a->area.sheet, keys[i]);
        if (!v || ca_range_parse(e->b, v, a->area.sheet, &r))
            continue;
        rc = fm_range_adjust(&r, a);
        if (rc == FM_ADJ_SAME)
            continue;
        (void)ca_range_text(e->b, &r, 0, 0, buf, sizeof buf);
        ca_set_prop(e, a->area.sheet, keys[i],
                    rc == FM_ADJ_GONE ? NULL : buf);
    }
}

static void shift(CaEdit *e, u8 sheet, int cols, int del, u16 at, u16 n)
{
    CaSheet *s = ca_sheet(e->b, sheet);
    u16 size = (u16)(cols ? FM_COLS : FM_ROWS), i, from;
    FmRange r;
    FmCell c;
    FmAdjust a, inv;
    CaCol col;
    u8 flags;

    ca_flush(e);
    if (e->rc)
        return;
    if (!s || n == 0 || at >= size || n > size - at) {
        e->rc = GE_RANGE;
        return;
    }
    /* what goes, or what falls off the end */
    from = (u16)(del ? at : size - n);
    whole(sheet, &r);
    if (cols) {
        r.c0 = (u8)from;
        r.c1 = (u8)(from + n - 1);
    } else {
        r.r0 = from;
        r.r1 = (u16)(from + n - 1);
    }
    start(&r, &c);
    if (!del && next(e->b, &r, &c, CA_FILLED, &flags)) {
        e->rc = GE_TOOBIG;
        return;
    }
    ca_compile_all(e->b);
    if (ca_array_cut(e->b, sheet, cols, at) ||
        (del && ca_array_cut(e->b, sheet, cols, (u16)(at + n)))) {
        e->rc = GE_UNSUPPORTED;
        return;
    }
    ca_clear(e, &r, CA_CONTENT | CA_LOOKS_TOO);
    memset(&col, 0, sizeof col);
    for (i = r.c0; cols && i <= r.c1; i++)
        ca_col(e, sheet, i, &col);
    ca_flush(e);
    ca_shift_adjust(&a, sheet, cols, del, at, n);
    ca_shift_adjust(&inv, sheet, cols, !del, at, n);
    e->derived = 1;
    adjust_all(e, &a, &inv, NULL, NULL);
    e->derived = 0;
    if (e->rc)
        return;
    e->buf[0] = CO_SHIFT;
    e->buf[1] = sheet;
    e->buf[2] = (u8)(cols != 0);
    e->buf[3] = (u8)(del != 0);
    gus_put16(e->buf + 4, at);
    gus_put16(e->buf + 6, n);
    e->n = 8;
    ca_flush(e);
    e->derived = 1;
    adjust_names(e, &a);
    adjust_props(e, &a);
    ca_charts_adjust(e, &a);
    ca_rules_adjust(e, &a);
    ca_tools_adjust(e, &a);
    if (!cols)
        ca_hide_shift(e, sheet, del, at, n);
    e->derived = 0;
}

void ca_shift(CaEdit *e, u8 sheet, int cols, int del, u16 at, u16 n)
{
    const u8 force = e->force;

    if (guarded(e, sheet))
        return;
    e->force = 1;
    shift(e, sheet, cols, del, at, n);
    e->force = force;
}

void ca_permute(CaEdit *e, const FmRange *r, const u16 *perm, u16 n)
{
    u16 i;

    ca_flush(e);
    if (guarded(e, r->sheet))
        return;
    if (ca_array_in(e->b, r)) {
        e->rc = GE_UNSUPPORTED;
        return;
    }
    if (8 + 2 * (u32)n > e->cap) {
        e->rc = GE_TOOBIG;
        return;
    }
    e->buf[0] = CO_PERM;
    e->buf[1] = r->sheet;
    gus_put16(e->buf + 2, r->r0);
    e->buf[4] = r->c0;
    e->buf[5] = r->c1;
    gus_put16(e->buf + 6, n);
    for (i = 0; i < n; i++)
        gus_put16(e->buf + 8 + 2 * i, perm[i]);
    e->n = (u16)(8 + 2 * n);
    ca_flush(e);
    e->derived = 1;
    ca_notes_permute(e, r, perm, n);
    e->derived = 0;
}

void ca_set_sheet(CaEdit *e, u8 id, const char *name, int place)
{
    CaSheet *s = ca_sheet(e->b, id);
    int was = ca_sheet_place(e->b, id);
    const CaProp *q;
    FmAdjust a;
    FmRange r;
    char old[FM_NAME_MAX + 1];
    u8 *p;

    ca_flush(e);
    if (!name)
        name = s ? s->name : "";
    if (s)
        strcpy(old, s->name);
    if (place < 0) {
        if (!s || guarded(e, id))
            return;
        ca_compile_all(e->b);
        whole(id, &r);
        ca_clear(e, &r, CA_CONTENT | CA_LOOKS_TOO);
        ca_flush(e);
        memset(&a, 0, sizeof a);
        a.kind = FM_ADJ_DELSHEET;
        a.area.sheet = id;
        e->derived = 1;
        adjust_all(e, &a, NULL, NULL, NULL);
        adjust_names(e, &a);
        ca_rules_adjust(e, &a);
        ca_tools_adjust(e, &a);
        e->derived = 0;
        for (was = 0; was < FM_COLS; was++) {
            CaCol col;

            memset(&col, 0, sizeof col);
            ca_col(e, id, (u16)was, &col);
        }
        was = ca_sheet_place(e->b, id);
        do {
            for (q = e->b->props; q && q->sheet != id; q = q->next)
                ;
            if (q)
                ca_set_prop(e, id, q->key, NULL);
        } while (q && !e->rc);
        ca_flush(e);
    }
    if (e->rc)
        return;
    e->buf[0] = CO_SHEET;
    e->buf[1] = id;
    p = e->buf + 2;
    *p++ = (u8)(place < 0 ? 255 : place);
    p = put_str(p, name);
    *p++ = (u8)(was < 0 ? 255 : was);
    p = put_str(p, s ? s->name : "");
    e->n = (u16)(p - e->buf);
    ca_flush(e);
    if (s && place >= 0) {
        e->derived = 1;
        ca_rules_renamed(e, id, old);
        ca_tools_renamed(e, id, old);
        e->derived = 0;
    }
}

void ca_move(CaEdit *e, const FmRange *from, const FmCell *to)
{
    CaSheet *s = ca_sheet(e->b, from->sheet);
    CaStore t;
    FmRange dest;
    FmAdjust a;
    FmCell at, c;
    CaCell cell, empty;
    u8 flags;
    int same = from->sheet == to->sheet;

    ca_flush(e);
    if (e->rc || !s || !ca_sheet(e->b, to->sheet) ||
        (same && from->r0 == to->row && from->c0 == to->col))
        return;
    if ((u32)to->row + from->r1 - from->r0 >= FM_ROWS ||
        (u16)to->col + from->c1 - from->c0 >= FM_COLS) {
        e->rc = GE_RANGE;
        return;
    }
    ca_compile_all(e->b);
    ca_range_set(&dest, to->sheet, to->row, to->col,
                 (u16)(to->row + from->r1 - from->r0),
                 (u16)(to->col + from->c1 - from->c0));
    memset(&a, 0, sizeof a);
    a.kind = FM_ADJ_MOVE;
    a.area = *from;
    a.drow = (i16)(to->row - from->r0);
    a.dcol = (i16)(to->col - from->c0);
    memset(&empty, 0, sizeof empty);
    /* a copy, because the two areas may overlap */
    ca_st_init(&t);
    start(from, &at);
    while (!e->rc && next(e->b, from, &at, CA_ANY, &flags)) {
        (void)ca_st_read(&s->st, at.row, at.col, &cell);
        e->rc = ca_st_write(&t, at.row, at.col, &cell);
        step(from, &at);
    }
    if (!e->rc && same) {
        adjust_all(e, &a, NULL, from, &dest);
        adjust_names(e, &a);
        e->derived = 1;
        ca_charts_adjust(e, &a);
        ca_rules_adjust(e, &a);
        ca_tools_adjust(e, &a);
        e->derived = 0;
    }
    start(from, &at);
    while (!e->rc && next(e->b, from, &at, CA_ANY, &flags)) {
        if (!inside(&dest, &at))
            ca_put(e, &at, &empty);
        step(from, &at);
    }
    for (at.row = from->r0; at.row <= from->r1; at.row++) {
        FmRange line = dest;

        line.r0 = line.r1 = (u16)(at.row + a.drow);
        start(&line, &c);               /* what the target has more */
        while (!e->rc && next(e->b, &line, &c, CA_ANY, &flags)) {
            if (!ca_st_value(&t, at.row, (u16)(c.col - a.dcol), &cell))
                ca_put(e, &c, &empty);
            step(&line, &c);
        }
        line = *from;
        line.r0 = line.r1 = at.row;
        start(&line, &c);
        while (!e->rc && c.row <= line.r1 &&
               ca_st_next(&t, &line, &c, CA_ANY, &flags)) {
            FmCell src = c, dst;

            (void)ca_st_read(&t, c.row, c.col, &cell);
            dst.sheet = to->sheet;
            dst.row = (u16)(c.row + a.drow);
            dst.col = (u8)(c.col + a.dcol);
            if (same && (cell.flags & CE_FORMULA)) {
                memcpy(code_buf, cell.code, cell.clen);
                src.sheet = from->sheet;
                (void)fm_code_adjust(code_buf, cell.clen, &src, &a);
                cell.code = code_buf;
                ca_put(e, &dst, &cell);
            } else {
                src.sheet = from->sheet;
                ca_copy(e, &cell, &src, &dst);
            }
            step(&line, &c);
        }
    }
    ca_st_free(&t);
    ca_flush(e);
    e->derived = 1;
    ca_notes_move(e, from, to);
    e->derived = 0;
}
