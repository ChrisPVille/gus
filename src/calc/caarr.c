/* caarr.c -- array formulas in the cells of a workbook (CA-26).
 *
 * The first cell has the formula, every other one a short code that says how
 * far it is from there (gusform.h). A change may take an array away or put it
 * somewhere else, but not leave a part of it: ca_put() notes the arrays it
 * touches, and ca_end() looks whether they are whole. */
#include "ca_ui.h"
#include "ca_more.h"
#include "gusres.h"

#define ALL 255                 /* e->narr: too many to know: look at all */

/* Reads what a cell is: FM_ARR_*. *a, *b as fm_code_array. */
static int kind_of(CaBook *b, const FmCell *at, u16 *a, u16 *c)
{
    CaSheet *s = ca_sheet(b, at->sheet);
    CaCell cell;

    if (s == NULL || !ca_st_read(&s->st, at->row, at->col, &cell) ||
        !(cell.flags & CE_FORMULA))
        return FM_ARR_NONE;
    return fm_code_array(cell.code, cell.clen, a, c);
}

static int range_from(const FmCell *at, u16 rows, u16 cols, FmRange *r)
{
    if (at->row + (u32)rows > FM_ROWS || at->col + cols > FM_COLS)
        return 0;
    ca_range_set(r, at->sheet, at->row, at->col, (u16)(at->row + rows - 1),
                 (u16)(at->col + cols - 1));
    return 1;
}

int ca_array_at(CaBook *b, const FmCell *at, FmRange *r)
{
    FmCell first = *at;
    u16 x, y;
    int kind = kind_of(b, at, &x, &y);

    if (kind == FM_ARR_PART) {
        if (x > at->row || y > at->col)
            return 0;
        first.row = (u16)(at->row - x);
        first.col = (u8)(at->col - y);
        if (kind_of(b, &first, &x, &y) != FM_ARR_ANCHOR)
            return 0;
    } else if (kind != FM_ARR_ANCHOR) {
        return 0;
    }
    return range_from(&first, x, y, r) && at->row <= r->r1 &&
        at->col <= r->c1;
}

void ca_array_show(CaBook *b, const FmCell *at, char *buf)
{
    FmCell first = *at;
    CaCell c;
    char *p;
    u16 x, y, n, i;
    int kind;

    if (memcmp(buf, "=ARRAY", 6) != 0)
        return;
    kind = kind_of(b, at, &x, &y);
    if (kind == FM_ARR_PART && x <= at->row && y <= at->col) {
        first.row = (u16)(at->row - x);
        first.col = (u8)(at->col - y);
        if (kind_of(b, &first, &x, &y) != FM_ARR_ANCHOR)
            return;
        (void)ca_st_read(&ca_sheet(b, at->sheet)->st, first.row, first.col,
                         &c);
        if (fm_source(&b->host, &first, c.code, c.clen, buf) != GE_OK)
            return;
    } else if (kind != FM_ARR_ANCHOR) {
        return;
    }
    /* =ARRAY(rows,cols,body) */
    for (p = buf, i = 0; *p && i < 2; p++)
        i = (u16)(i + (*p == ','));
    n = (u16)strlen(p);
    if (i < 2 || n == 0)
        return;
    memmove(buf + 2, p, n);             /* the parenthesis becomes a brace */
    buf[0] = '{';
    buf[1] = '=';
    buf[n + 1] = '}';
    buf[n + 2] = 0;
}

/* ================= whole or gone ================= */

static void note(CaEdit *e, const FmRange *r)
{
    FmRange *p;
    u8 i;

    if (e->narr == ALL)
        return;
    for (i = 0; i < e->narr; i++) {
        p = &e->arr[i];
        if (p->sheet == r->sheet && p->r0 == r->r0 && p->c0 == r->c0) {
            p->r1 = GUS_MAX(p->r1, r->r1);
            p->c1 = GUS_MAX(p->c1, r->c1);
            return;
        }
    }
    if (e->narr == CA_ARRAYS)
        e->narr = ALL;
    else
        e->arr[e->narr++] = *r;
}

/* Reads no cell: *c may be in the buffers of the store. */
void ca_array_note(CaEdit *e, const FmCell *at, const CaCell *c)
{
    FmRange r;
    FmCell first = *at;
    u16 x, y;
    int kind;

    if (e->narr == ALL)
        return;
    if (c->flags & CE_SOURCE) {         /* not compiled yet */
        if (c->clen > 7 && memcmp(c->code, "=ARRAY", 6) == 0)
            e->narr = ALL;
        return;
    }
    kind = fm_code_array(c->code, c->clen, &x, &y);
    if (kind == FM_ARR_PART) {
        if (x > at->row || y > at->col) {
            /* Moved so near the edge that its array would begin outside. */
            e->narr = ALL;
            return;
        }
        first.row = (u16)(at->row - x);
        first.col = (u8)(at->col - y);
        ca_range_set(&r, at->sheet, first.row, first.col, at->row, at->col);
        for (y = 0; y < e->narr; y++)
            if (e->arr[y].sheet == r.sheet && e->arr[y].r0 == r.r0 &&
                e->arr[y].c0 == r.c0 && e->arr[y].r1 >= r.r1 &&
                e->arr[y].c1 >= r.c1)
                return;                 /* known: this is the usual case */
        note(e, &r);
    } else if (kind == FM_ARR_ANCHOR && range_from(at, x, y, &r)) {
        note(e, &r);
    }
}

/* Every cell of r that is part of an array belongs to one that is there, and
 * an array that begins at its first cell is complete. */
static int whole(CaBook *b, const FmRange *r)
{
    FmRange a;
    FmCell at;
    u16 rows = 0, cols = 0, x, y, n = 0, want = 0;
    int kind;

    if (ca_sheet(b, r->sheet) == NULL)
        return 1;
    at.sheet = r->sheet;
    at.row = r->r0;
    at.col = r->c0;
    if (kind_of(b, &at, &rows, &cols) == FM_ARR_ANCHOR)
        want = (u16)(rows * cols - 1);
    for (at.row = r->r0; at.row <= r->r1; at.row++)
        for (at.col = r->c0; ; at.col++) {
            kind = kind_of(b, &at, &x, &y);
            if (kind == FM_ARR_PART) {
                if (at.row - x == r->r0 && at.col - y == r->c0) {
                    if (want == 0 || x >= rows || y >= cols)
                        return 0;
                    n++;
                } else if (!ca_array_at(b, &at, &a)) {
                    return 0;
                }
            }
            if (at.col == r->c1)
                break;
        }
    return n == want;
}

/* All of the workbook. */
static int all_whole(CaBook *b)
{
    FmRange all, r;
    FmCell at;
    u16 x, y;
    u8 flags, i;
    int kind;

    ca_compile_all(b);
    for (i = 0; i < CA_SHEETS; i++) {
        if (b->sheet[i] == NULL || b->sheet[i]->st.formulas == 0)
            continue;
        ca_range_set(&all, i, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        at.sheet = i;
        at.row = 0;
        at.col = 0;
        while (at.row < FM_ROWS &&
               ca_st_next(&b->sheet[i]->st, &all, &at, CA_FORMULAS, &flags)) {
            kind = kind_of(b, &at, &x, &y);
            if (kind == FM_ARR_PART && !ca_array_at(b, &at, &r))
                return 0;
            if (kind == FM_ARR_ANCHOR &&
                (!range_from(&at, x, y, &r) || !whole(b, &r)))
                return 0;
            if (at.col == FM_COLS - 1) {
                at.col = 0;
                at.row++;
            } else {
                at.col++;
            }
        }
    }
    return 1;
}

void ca_array_check(CaEdit *e)
{
    FmRange *r, all;
    FmCell at;
    u16 x, y;
    u8 i;

    if (e->rc != GE_OK || e->narr == 0)
        return;
    if (e->narr == ALL) {
        if (!all_whole(e->b))
            e->rc = GE_UNSUPPORTED;
        return;
    }
    for (i = 0; i < e->narr; i++) {
        r = &e->arr[i];
        at.sheet = r->sheet;
        at.row = r->r0;
        at.col = r->c0;
        /* what was noted may be a part of it */
        if (ca_sheet(e->b, r->sheet) != NULL &&
            kind_of(e->b, &at, &x, &y) == FM_ARR_ANCHOR &&
            range_from(&at, x, y, &all)) {
            r->r1 = GUS_MAX(r->r1, all.r1);
            r->c1 = GUS_MAX(r->c1, all.c1);
        }
        if (!whole(e->b, r)) {
            e->rc = GE_UNSUPPORTED;
            return;
        }
    }
}

int ca_array_cut(CaBook *b, u8 sheet, int cols, u16 at)
{
    CaSheet *s = ca_sheet(b, sheet);
    FmRange r;
    FmCell c;
    u16 x, y;
    u8 flags;

    if (s == NULL || at == 0 || at >= (cols ? FM_COLS : FM_ROWS) ||
        s->st.formulas == 0)
        return 0;
    if (cols)
        ca_range_set(&r, sheet, 0, at, FM_ROWS - 1, at);
    else
        ca_range_set(&r, sheet, at, 0, at, FM_COLS - 1);
    c.sheet = sheet;
    c.row = r.r0;
    c.col = r.c0;
    while (c.row <= r.r1 && ca_st_next(&s->st, &r, &c, CA_FORMULAS, &flags)) {
        if (kind_of(b, &c, &x, &y) == FM_ARR_PART && (cols ? y : x) > 0)
            return 1;
        if (c.col == r.c1) {
            c.col = r.c0;
            c.row++;
        } else {
            c.col++;
        }
    }
    return 0;
}

int ca_array_in(CaBook *b, const FmRange *r)
{
    CaSheet *s = ca_sheet(b, r->sheet);
    FmCell c;
    u16 x, y;
    u8 flags;
    int kind;

    if (s == NULL || s->st.formulas == 0)
        return 0;
    c.sheet = r->sheet;
    c.row = r->r0;
    c.col = r->c0;
    while (c.row <= r->r1 && ca_st_next(&s->st, r, &c, CA_FORMULAS, &flags)) {
        kind = kind_of(b, &c, &x, &y);
        if (kind == FM_ARR_PART || (kind == FM_ARR_ANCHOR && x * y > 1))
            return 1;
        if (c.col == r->c1) {
            c.col = r->c0;
            c.row++;
        } else {
            c.col++;
        }
    }
    return 0;
}

/* ================= entering ================= */

int ca_array_type(CaEdit *e, const FmCell *cell, const FmRange *where,
                  const char *text, FmError *err)
{
    u8 *const code = ca_room->edit_code;
    char *src;
    CaSheet *s = ca_sheet(e->b, cell->sheet);
    FmCell at, first = *cell;
    FmRange r;
    CaCell c;
    u16 n, head, len;
    int rc, brace = *text == '{';

    if (e->rc != GE_OK || s == NULL)
        return e->rc;
    if (where != NULL)
        r = *where;
    else if (!ca_array_at(e->b, cell, &r))
        ca_range_set(&r, cell->sheet, cell->row, cell->col, cell->row,
                     cell->col);
    if ((u32)(r.r1 - r.r0 + 1U) * (u16)(r.c1 - r.c0 + 1U) > FM_ARRAY_MAX)
        return e->rc = GE_TOOBIG;
    first.sheet = r.sheet;
    first.row = r.r0;
    first.col = r.c0;
    text += brace;
    if (*text == '=')
        text++;
    n = (u16)strlen(text);
    while (n > 0 && text[n - 1] == ' ')
        n--;
    if (brace && n > 0 && text[n - 1] == '}')
        n--;
    src = mem_palloc(FM_SRC_MAX + 40);
    if (src == NULL)
        return e->rc = GE_NOMEM;
    head = gus_fmt(src, 40, "=ARRAY(%u,%u,", (unsigned)(r.r1 - r.r0 + 1),
                   (unsigned)(r.c1 - r.c0 + 1));
    n = GUS_MIN(n, FM_SRC_MAX - 1);
    memcpy(src + head, text, n);
    src[head + n] = ')';
    src[head + n + 1] = 0;
    rc = n == 0 ? GE_FORMAT
        : fm_compile(&e->b->host, &first, src, code, &len, err);
    mem_pfree(src);
    if (rc != GE_OK) {
        if (err != NULL) {              /* the place in what was typed */
            if (n == 0) {
                err->why = FMP_EMPTY;
                err->pos = 0;
            }
            err->pos = (u16)(err->pos > head ? err->pos - head : 0);
            err->pos = (u16)(GUS_MIN(err->pos, n) + 1 + brace);
        }
        return rc;
    }
    at.sheet = r.sheet;
    for (at.row = r.r0; at.row <= r.r1 && e->rc == GE_OK; at.row++)
        for (at.col = r.c0; ; at.col++) {
            (void)ca_st_value(&s->st, at.row, at.col, &c);
            memset(&c.v, 0, sizeof c.v);
            c.flags = CE_FORMULA;
            c.code = code;
            c.clen = len;
            ca_put(e, &at, &c);
            if (at.col == r.c1 && at.row == r.r1)
                break;
            len = at.col == r.c1
                ? fm_code_part(code, (u16)(at.row + 1 - r.r0), 0)
                : fm_code_part(code, (u16)(at.row - r.r0),
                               (u16)(at.col + 1 - r.c0));
            if (at.col == r.c1)
                break;
        }
    return e->rc;
}
