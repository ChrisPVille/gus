/* cakind.c -- how the result of a formula shows when nobody has given its cell
 * a format: as what the formula gives. A date plus a number is a date.
 *
 * What it gives (fm_code_kind) is found out once and kept with the cell, in
 * bits that were free: CaCell.kind. Kinds from FMK_HOST on are formats of cells
 * that formulas refer to. It is asked for when a cell is shown for the first
 * time, and for all formulas in idle time while it is found out who refers to
 * whom. After a change that may make a difference (a format, a formula) the
 * book has b->rekind set, and all that depends on the change gets its kind
 * again while it is calculated. Files do not hold it. */
#include "ca_int.h"
#include "gusform.h"

#define DEEP 32                 /* formulas that wait for each other */
#define CELLS 40                /* formulas looked at in one go */
#define WORK 2000               /* cells of ranges, the same */
#define RANGE 1000              /* and for one formula: these speak for all */

typedef struct Find {
    CaBook *b;
    FmCell need;                /* has no kind yet */
    u16 work;                   /* cells that may be looked at, in all */
    u16 range;                  /* for this formula */
} Find;

/* The formats of the kinds that no cell has given. */
static const char *own_text(u8 kind)
{
    switch (kind) {
    case FMK_DATE:
        return "yyyy-mm-dd";
    case FMK_TIME:
        return "h:mm";
    case FMK_STAMP:
        return "yyyy-mm-dd hh:mm";
    case FMK_SPAN:
        return "[h]:mm";
    }
    return "";
}

/* Whether a format shows dates, times or both. */
static u8 class_of(const char *s)
{
    int day = 0, time = 0;

    for (; *s != 0 && *s != ';'; s++) {
        switch (*s) {
        case '"':
            while (s[1] != 0 && *++s != '"')
                ;
            break;
        case '\\':
        case '_':
        case '*':
            if (s[1] != 0)
                s++;
            break;
        case '[':
            time |= strchr("hHmMsS", s[1]) != NULL && s[1] != 0 &&
                (s[2] == ']' || s[2] == s[1]);
            while (s[1] != 0 && *s != ']')
                s++;
            break;
        case 'd': case 'D': case 'y': case 'Y':
            day = 1;
            break;
        case 'h': case 'H': case 's': case 'S':
            time = 1;
            break;
        case 'm': case 'M':             /* a month if there is no hour */
            if (!time)
                day |= 2;
            break;
        case 'G': case 'g':             /* General */
        case '#': case '0':
            if (!time && !day)
                return FMK_PLAIN;
            break;
        }
    }
    if (time && !(day & 1))
        return FMK_TIME;
    return day ? (time ? FMK_STAMP : FMK_DATE) : FMK_PLAIN;
}

static void begin(CaBook *b)
{
    u8 i;

    if (b->nkinds == 0) {
        for (i = 0; i < FMK_HOST; i++)
            b->kind_class[i] = i == FMK_UNKNOWN ? (u8)FMK_PLAIN
                : i == FMK_SPAN ? (u8)FMK_TIME : i;
        b->nkinds = FMK_HOST;
    }
}

const char *ca_kind_text(const CaBook *b, u8 kind)
{
    return kind < FMK_HOST ? own_text(kind)
        : kind < b->nkinds ? ca_look_get(b, b->kind_look[kind])->text : "";
}

/* The kind of a number in a cell with this look. */
static u8 kind_of(CaBook *b, u16 look)
{
    CaLook *l = &b->look[look >> 6][look & 63];
    u8 i;

    if (l->general)
        return FMK_PLAIN;
    if (l->kind)
        return l->kind;
    for (i = FMK_DATE; i < b->nkinds; i++)
        if (strcmp(ca_kind_text(b, i), l->text) == 0)
            return l->kind = i;
    i = class_of(l->text);
    if (b->nkinds < CA_KINDS) {
        b->kind_look[b->nkinds] = look;
        b->kind_class[b->nkinds] = i;
        i = b->nkinds++;
    }
    return l->kind = i;
}

/* FmKinds.cells. */
static int cells(void *ctx, const FmRange *r)
{
    Find *f = ctx;
    CaBook *b = f->b;
    CaSheet *s = ca_sheet(b, r->sheet);
    const CaLook *l;
    FmCell at;
    u16 look = CA_NO_LOOK, most, left, own;
    u8 kind = 0;
    int k = -1, one;

    if (s == NULL)
        return -1;
    at.sheet = r->sheet;
    at.row = r->r0;
    at.col = r->c0;
    most = left = (u16)GUS_MIN(f->work, f->range);
    while (ca_st_other(&s->st, r, &at, &look, &kind, &left)) {
        own = ca_look_at(s, at.col, look);
        l = ca_look_get(b, own);
        if (l->text != NULL && l->text[0] != 0) {
            one = kind_of(b, own);
        } else if (kind == 0) {
            f->need = at;
            k = FMK_UNKNOWN;
            break;
        } else {
            one = kind;
        }
        if (k < 0)
            k = one;
        else if (k != one)
            k = b->kind_class[k] == b->kind_class[one] ? b->kind_class[k]
                                                       : FMK_PLAIN;
        if (k == FMK_PLAIN)
            break;
    }
    most = (u16)(most - left);
    f->work = (u16)(f->work - most);
    f->range = (u16)(f->range - most);
    return k;
}

u8 ca_kind_code(CaBook *b, const FmCell *at, const u8 *code, u16 len)
{
    FmKinds k;
    Find f;

    begin(b);
    f.b = b;
    f.work = f.range = RANGE;
    k.ctx = &f;
    k.cls = b->kind_class;
    k.cells = cells;
    return (u8)fm_code_kind(&b->host, &k, at, code, len);
}

static int same(const FmCell *a, const FmCell *b)
{
    return a->row == b->row && a->col == b->col && a->sheet == b->sheet;
}

u8 ca_kind_find(CaBook *b, const FmCell *at)
{
    FmCell wait[DEEP];
    u8 *const code = ca_room->calc_code;
    FmKinds k;
    Find f;
    u16 n = 1, i, len, cells_left = CELLS;
    int kind = FMK_UNKNOWN;

    begin(b);
    f.b = b;
    f.work = WORK;
    k.ctx = &f;
    k.cls = b->kind_class;
    k.cells = cells;
    wait[0] = *at;
    while (n > 0) {
        if (cells_left-- == 0)
            return FMK_UNKNOWN;
        at = &wait[n - 1];
        f.range = RANGE;
        len = ca_st_formula(&b->sheet[at->sheet]->st, at->row, at->col, code);
        kind = len ? fm_code_kind(&b->host, &k, at, code, len) : FMK_PLAIN;
        if (f.work < 2)
            return FMK_UNKNOWN;
        if (kind == FMK_UNKNOWN) {
            for (i = 0; i < n && !same(&wait[i], &f.need); i++)
                ;
            if (i == n) {
                if (n == DEEP)
                    return FMK_UNKNOWN;
                wait[n++] = f.need;
                continue;
            }
            kind = FMK_PLAIN;           /* it refers to itself */
        }
        ca_st_kind_set(&b->sheet[at->sheet]->st, at->row, at->col, (u8)kind);
        n--;
    }
    return (u8)kind;
}

int ca_kind_again(CaBook *b, const FmCell *at)
{
    CaStore *st = &b->sheet[at->sheet]->st;
    const u8 was = ca_st_kind(st, at->row, at->col);
    u8 now;

    ca_st_kind_set(st, at->row, at->col, 0);
    now = ca_kind_find(b, at);
    if (now == FMK_UNKNOWN && b->rough == 0)
        b->rough = 1;
    return GUS_MAX(was, FMK_PLAIN) != GUS_MAX(now, FMK_PLAIN);
}

void ca_kind_idle(CaBook *b, const FmCell *at)
{
    CaStore *st = &b->sheet[at->sheet]->st;
    FmRange r;
    u8 k;

    if (ca_st_kind(st, at->row, at->col) != FMK_UNKNOWN)
        return;
    k = ca_kind_find(b, at);
    if (k == FMK_UNKNOWN) {
        if ((b->rough & 0x7F) < CA_ROUGH) {
            b->rough |= 0x80;           /* once more */
            return;
        }
        ca_st_kind_set(st, at->row, at->col, FMK_PLAIN);
    }
    if (k > FMK_PLAIN && b->touched) {
        ca_range_set(&r, at->sheet, at->row, at->col, at->row, at->col);
        b->touched(b->touched_ctx, &r, 0);
    }
}

const char *ca_kind_format(CaBook *b, const CaSheet *s, u16 col,
                           const CaCell *c)
{
    FmCell at;
    u8 kind = c->kind;

    if (kind == FMK_UNKNOWN) {
        for (at.sheet = 0; at.sheet < CA_SHEETS; at.sheet++)
            if (b->sheet[at.sheet] == s)
                break;
        if (at.sheet == CA_SHEETS)
            return "";
        at.row = c->row;
        at.col = (u8)col;
        kind = ca_kind_find(b, &at);
    }
    begin(b);
    if (kind >= b->nkinds)
        return "";
    /* There is no day before the first. */
    if (b->kind_class[kind] != FMK_PLAIN &&
        (c->v.type == FMV_INT ? c->v.u.i < 0 : (c->v.u.n.hi >> 31) != 0))
        return "";
    return ca_kind_text(b, kind);
}
