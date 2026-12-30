/* fmcode.c -- the byte code of formulas: its references, and what copying,
 * inserting, deleting and moving do to them. */
#include "form_int.h"

#define ROW_MASK (FM_ROWS - 1)

u16 fm_op_len(const u8 *p)
{
    u8 op = *p;

    if (IS_REF(op))
        return (u16)(op & REF_SHEET ? 5 : 4);
    if (IS_AREA(op))
        return (u16)(op & REF_SHEET ? 8 : 7);
    switch (op) {
    case OP_INT8:
    case OP_BOOL:
    case OP_ERR:
        return 2;
    case OP_INT16:
    case OP_NAME:
    case OP_FUNC:
    case OP_JF:
    case OP_JMP:
        return 3;
    case OP_INT32:
        return 5;
    case OP_NUM:
        return 9;
    case OP_STR:
    case OP_BADNAME:
        return (u16)(2 + p[1]);
    case OP_BADFUNC:
        return (u16)(3 + p[2]);
    case OP_MATRIX:
    case OP_PART:
        return 5;
    case OP_LIST:
        return gus_get16(p + 1);
    default:
        return 1;
    }
}

int fm_ref_get(const u8 *p, const FmCell *at, RefAt *r)
{
    u8 op = *p++;
    u16 row;

    r->sheet = op & REF_SHEET ? *p++ : at->sheet;
    row = gus_get16(p);
    if (row == REF_DEAD_ROW)
        return 0;
    r->r[0] = op & REF_ROW ? row : (u16)((at->row + row) & ROW_MASK);
    r->c[0] = op & REF_COL ? p[2] : (u8)(at->col + p[2]);
    if (IS_AREA(op)) {
        p += 3;
        row = gus_get16(p);
        r->r[1] = op & REF_ROW2 ? row : (u16)((at->row + row) & ROW_MASK);
        r->c[1] = op & REF_COL2 ? p[2] : (u8)(at->col + p[2]);
    } else {
        r->r[1] = r->r[0];
        r->c[1] = r->c[0];
    }
    return 1;
}

/* The operation byte is in place; a sheet byte, too, stays as it is. */
void fm_ref_put(u8 *p, const FmCell *at, const RefAt *r)
{
    u8 op = *p++;

    if (op & REF_SHEET)
        p++;
    gus_put16(p, op & REF_ROW ? r->r[0]
                              : (u16)((r->r[0] - at->row) & ROW_MASK));
    p[2] = op & REF_COL ? r->c[0] : (u8)(r->c[0] - at->col);
    if (IS_AREA(op)) {
        p += 3;
        gus_put16(p, op & REF_ROW2 ? r->r[1]
                                   : (u16)((r->r[1] - at->row) & ROW_MASK));
        p[2] = op & REF_COL2 ? r->c[1] : (u8)(r->c[1] - at->col);
    }
}

static void kill_ref(u8 *p)
{
    gus_put16(p + (*p & REF_SHEET ? 2 : 1), REF_DEAD_ROW);
}

void fm_ref_range(const RefAt *r, FmRange *g)
{
    g->sheet = r->sheet;
    g->r0 = GUS_MIN(r->r[0], r->r[1]);
    g->r1 = GUS_MAX(r->r[0], r->r[1]);
    g->c0 = GUS_MIN(r->c[0], r->c[1]);
    g->c1 = GUS_MAX(r->c[0], r->c[1]);
}

int fm_code_copy(u8 *code, u16 len, const FmCell *from, const FmCell *to)
{
    i16 dr = (i16)(to->row - from->row), dc = (i16)(to->col - from->col);
    RefAt r;
    u8 *p, i, op;
    i16 row, col;
    int lost = 0;

    for (p = code; p < code + len; p += fm_op_len(p)) {
        op = *p;
        if ((!IS_REF(op) && !IS_AREA(op)) || !fm_ref_get(p, from, &r))
            continue;
        for (i = 0; i <= (IS_AREA(op) ? 1 : 0); i++) {
            row = (i16)(r.r[i] + (op & (i ? REF_ROW2 : REF_ROW) ? 0 : dr));
            col = (i16)(r.c[i] + (op & (i ? REF_COL2 : REF_COL) ? 0 : dc));
            if (row < 0 || row >= FM_ROWS || col < 0 || col >= FM_COLS) {
                kill_ref(p);
                lost++;
                break;
            }
        }
    }
    return lost;
}

/* Rows or columns lo..hi (lo == hi for a cell; area: it is a range) after n
 * were inserted before `at` or deleted from there. Returns 0 if nothing is
 * left. */
static int shift_span(u16 *lo, u16 *hi, int area, int del, u16 at, u16 n,
                      u16 size)
{
    if (area && *lo == 0 && *hi == size - 1)    /* a whole row or column */
        return 1;
    if (!del) {
        if (*lo >= at)
            *lo = (u16)(*lo + n);
        if (*hi >= at)
            *hi = (u16)(*hi + n);
        if (*hi >= size)
            *hi = (u16)(size - 1);
        return *lo < size;
    }
    if (*lo >= at)
        *lo = (u16)(*lo - at < n ? at : *lo - n);
    if (*hi >= at) {
        if (*hi - at < n) {
            if (at == 0)
                return 0;
            *hi = (u16)(at - 1);
        } else {
            *hi = (u16)(*hi - n);
        }
    }
    return *lo <= *hi;
}

static int inside(const FmRange *a, u8 sheet, u16 r, u8 c)
{
    return sheet == a->sheet && r >= a->r0 && r <= a->r1 && c >= a->c0 &&
        c <= a->c1;
}

/* The place r after the operation. Returns 0 if it is gone. */
static int move_ref(RefAt *r, int area, const FmAdjust *a)
{
    u16 lo, hi;
    i16 row, col;
    u8 i;
    int del = a->kind == FM_ADJ_DELROWS || a->kind == FM_ADJ_DELCOLS;

    if (r->sheet != a->area.sheet)
        return 1;
    switch (a->kind) {
    case FM_ADJ_DELSHEET:
        return 0;
    case FM_ADJ_INSROWS:
    case FM_ADJ_DELROWS:
        i = (u8)(r->r[0] > r->r[1]);        /* the upper corner */
        lo = r->r[i];
        hi = r->r[1 - i];
        if (!shift_span(&lo, &hi, area, del, a->area.r0, a->n, FM_ROWS))
            return 0;
        r->r[i] = lo;
        r->r[1 - i] = hi;
        return 1;
    case FM_ADJ_INSCOLS:
    case FM_ADJ_DELCOLS:
        i = (u8)(r->c[0] > r->c[1]);
        lo = r->c[i];
        hi = r->c[1 - i];
        if (!shift_span(&lo, &hi, area, del, a->area.c0, a->n, FM_COLS))
            return 0;
        r->c[i] = (u8)lo;
        r->c[1 - i] = (u8)hi;
        return 1;
    case FM_ADJ_MOVE:
        if (!inside(&a->area, r->sheet, r->r[0], r->c[0]) ||
            !inside(&a->area, r->sheet, r->r[1], r->c[1]))
            return 1;
        for (i = 0; i < 2; i++) {
            row = (i16)(r->r[i] + a->drow);
            col = (i16)(r->c[i] + a->dcol);
            if (row < 0 || row >= FM_ROWS || col < 0 || col >= FM_COLS)
                return 0;
            r->r[i] = (u16)row;
            r->c[i] = (u8)col;
        }
        return 1;
    }
    return 1;
}

int fm_code_adjust(u8 *code, u16 len, FmCell *at, const FmAdjust *a)
{
    RefAt r, was;
    FmCell to;
    u8 *p;
    int changed = 0;

    r.sheet = at->sheet;            /* where the formula itself goes */
    r.r[0] = r.r[1] = at->row;
    r.c[0] = r.c[1] = at->col;
    if (!move_ref(&r, 0, a))
        return FM_ADJ_GONE;
    to.sheet = at->sheet;
    to.row = r.r[0];
    to.col = r.c[0];
    for (p = code; p < code + len; p += fm_op_len(p)) {
        if ((!IS_REF(*p) && !IS_AREA(*p)) || !fm_ref_get(p, at, &r))
            continue;
        was = r;
        if (!move_ref(&r, IS_AREA(*p), a)) {
            kill_ref(p);
            changed = 1;
            continue;
        }
        if (was.r[0] != r.r[0] || was.r[1] != r.r[1] ||
            was.c[0] != r.c[0] || was.c[1] != r.c[1] ||
            to.row != at->row || to.col != at->col) {
            fm_ref_put(p, &to, &r);
            changed = 1;
        }
    }
    *at = to;
    return changed ? FM_ADJ_CHANGED : FM_ADJ_SAME;
}

int fm_code_refs(const FmHost *h, const FmCell *at, const u8 *code, u16 len,
                 u16 *pos, FmRange *r)
{
    const u8 *p;
    RefAt ref;
    FmVal v;

    while (*pos < len) {
        p = code + *pos;
        *pos = (u16)(*pos + fm_op_len(p));
        if (IS_REF(*p) || IS_AREA(*p)) {
            if (fm_ref_get(p, at, &ref)) {
                fm_ref_range(&ref, r);
                return 1;
            }
        } else if (*p == OP_NAME && h->name_get &&
                   h->name_get(h->ctx, gus_get16(p + 1), &v, r) ==
                   FM_NAME_RANGE) {
            return 1;
        }
    }
    return 0;
}

int fm_code_uses_name(const u8 *code, u16 len, u16 id)
{
    const u8 *p;

    for (p = code; p < code + len; p += fm_op_len(p))
        if (*p == OP_NAME && gus_get16(p + 1) == id)
            return 1;
    return 0;
}

/* The flags of all its functions together. */
u8 fm_code_flags(const u8 *code, u16 len)
{
    const u8 *p;
    u8 flags = 0;

    for (p = code; p < code + len; p += fm_op_len(p))
        if (*p == OP_FUNC && p[1] != FN_IF)
            flags |= fm_func_def(p[1])->flags;
    return flags;
}

int fm_code_volatile(const u8 *code, u16 len)
{
    return (fm_code_flags(code, len) & FMF_VOLATILE) != 0;
}

int fm_code_array(const u8 *code, u16 len, u16 *rows, u16 *cols)
{
    if (len < 5 || (*code != OP_MATRIX && *code != OP_PART))
        return FM_ARR_NONE;
    *rows = gus_get16(code + 1);
    *cols = gus_get16(code + 3);
    return *code == OP_MATRIX ? FM_ARR_ANCHOR : FM_ARR_PART;
}

int fm_range_adjust(FmRange *r, const FmAdjust *a)
{
    RefAt ref;
    FmRange was = *r;

    ref.sheet = r->sheet;
    ref.r[0] = r->r0;
    ref.r[1] = r->r1;
    ref.c[0] = r->c0;
    ref.c[1] = r->c1;
    if (!move_ref(&ref, 1, a))
        return FM_ADJ_GONE;
    fm_ref_range(&ref, r);
    return was.r0 != r->r0 || was.r1 != r->r1 || was.c0 != r->c0 ||
        was.c1 != r->c1 ? FM_ADJ_CHANGED : FM_ADJ_SAME;
}

int fm_code_uses(const u8 *code, u16 len)
{
    const u8 *p;
    int uses = 0;

    for (p = code; p < code + len; p += fm_op_len(p)) {
        if (IS_REF(*p) || IS_AREA(*p)) {
            if (*p & REF_SHEET)
                uses |= FM_USES_SHEETS;
        } else if (*p == OP_NAME) {
            uses |= FM_USES_NAMES;
        } else if (*p == OP_BADNAME) {
            uses |= FM_USES_UNKNOWN;
        } else if (*p == OP_FUNC && p[1] != FN_IF &&
                   fm_func_def(p[1])->fn == ff_place) {
            uses |= FM_USES_PLACE;
        }
    }
    return uses;
}

#define CODE_VERSION 2          /* raised when the operations change */

/* The numbers of the functions are part of the code: their names go in. */
u16 fm_code_version(void)
{
    static u16 version;
    const FmFuncDef *f;
    u16 i, crc = CODE_VERSION;

    if (version == 0) {
        for (i = 0; (f = fm_func_at(i)) != NULL; i++)
            crc = gus_crc16(crc, (const u8 *)f->name,
                            (u16)(strlen(f->name) + 1));
        version = (u16)(crc ? crc : 1);
    }
    return version;
}
