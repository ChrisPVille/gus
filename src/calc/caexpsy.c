/* caexpsy.c -- writing SYLK (CA-19). A picture for each look in use, P;P...,
 * numbered from 0; F lines name them. */
#include "ca_int.h"
#include "ca_more.h"

#ifndef GUS_DOS

typedef struct SlkOut {
    IoWr *w;
    const char *eol;
    u16 row, col;               /* of the cell */
    char text[FM_SRC_MAX];
} SlkOut;

/* A semicolon is doubled, a line end is a blank. */
static void put(IoWr *w, char c)
{
    if (c == ';')
        io_putc(w, ';');
    io_putc(w, (u8)c < ' ' ? ' ' : (u8)c);
}

static void put_part(IoWr *w, char what, u16 v, u16 here, int fixed)
{
    io_putc(w, what);
    if (fixed)
        io_put_u32(w, v + 1UL);
    else if (v != here)
        io_printf(w, "[%d]", (int)v - (int)here);
}

static int joins(char c)
{
    return gus_isalnum((u8)c) || c == '_' || c == '.' || c == '$';
}

/* The formula with places as R1C1. */
static void formula(SlkOut *o)
{
    const char *s = o->text + 1, *p;
    char before = 0;
    int quoted = 0, n;
    FmCell c;

    while (*s) {
        if (*s == '"' || *s == '\'')
            quoted = quoted == 0 ? *s : quoted == *s ? 0 : quoted;
        if (!quoted && !joins(before) &&
            (n = fm_cell_parse(s, (u16)GUS_MIN(strlen(s), 12), &c)) > 0 &&
            !joins(s[n]) && s[n] != '(' && s[n] != '!') {
            for (p = s + 1; p < s + n && *p != '$'; p++)
                ;
            put_part(o->w, 'R', c.row, o->row, p < s + n);
            put_part(o->w, 'C', c.col, o->col, *s == '$');
            s += n;
            before = '1';
            continue;
        }
        before = *s;
        put(o->w, *s++);
    }
}

static void cell(SlkOut *o, CaBook *b, const FmCell *at, CaCell *c)
{
    const char *t;
    char num[FM_NUMTEXT];
    IoWr *w = o->w;
    u16 i;

    io_printf(w, "C;Y%u;X%u;K", (unsigned)(at->row + 1),
              (unsigned)(at->col + 1));
    switch (c->v.type) {
    case FMV_INT:
        io_put_i32(w, c->v.u.i);
        break;
    case FMV_NUM:
        (void)fm_num_text(&c->v.u.n, num);
        io_puts(w, num);
        break;
    case FMV_BOOL:
        io_puts(w, c->v.err ? "TRUE" : "FALSE");
        break;
    case FMV_ERR:
        io_puts(w, fm_err_text(c->v.err == FME_LITE ? FME_NAME : c->v.err));
        break;
    case FMV_EMPTY:
        io_putc(w, '0');
        break;
    default:
        io_putc(w, '"');
        for (i = 0, t = c->v.u.t; i < c->v.len; i++) {
            if (t[i] == '"')
                io_putc(w, '"');
            put(w, t[i]);
        }
        io_putc(w, '"');
    }
    if ((c->flags & CE_FORMULA) &&
        fm_source(&b->host, at, c->code, c->clen, o->text) == GE_OK) {
        io_puts(w, ";E");
        formula(o);
    }
    io_puts(w, o->eol);
}

int ca_slk_save(CaBook *b, u8 sheet, const FmRange *r, IoWr *w)
{
    SlkOut *o = mem_pcalloc(sizeof *o);
    CaSheet *s = b->sheet[sheet];
    const CaLook *l;
    const char *p;
    FmCell at, to;
    CaCell c;
    CaCol col;
    u16 i, look, kind;
    u8 flags;

    if (o == NULL)
        return GE_NOMEM;
    o->w = w;
    o->eol = "\r\n";                    /* so has it always been */
    io_printf(w, "ID;PGUS%s", o->eol);
    for (i = 0; i < b->nlooks; i++) {
        l = ca_look_get(b, i);
        io_puts(w, "P;P");
        if (l->general)
            io_puts(w, "General");
        else
            for (p = l->text; *p; p++)
                put(w, *p);
        io_puts(w, o->eol);
    }
    /* What formulas give, behind them: first all of it is found out. */
    at.sheet = sheet;
    at.row = r->r0;
    at.col = r->c0;
    while (at.row <= r->r1 && ca_st_next(&s->st, r, &at, CA_FORMULAS, &flags)) {
        ca_kind_idle(b, &at);
        if (at.col < r->c1) {
            at.col++;
        } else {
            at.col = r->c0;
            at.row++;
        }
    }
    for (i = FMK_DATE; i < b->nkinds; i++) {
        io_puts(w, "P;P");
        for (p = ca_kind_text(b, (u8)i); *p; p++)
            put(w, *p);
        io_puts(w, o->eol);
    }
    io_printf(w, "B;Y%u;X%u%s", (unsigned)(r->r1 - r->r0 + 1),
              (unsigned)(r->c1 - r->c0 + 1), o->eol);
    for (i = r->c0; i <= r->c1; i++) {
        ca_col_get(s, i, &col);
        if (col.width)
            io_printf(w, "F;W%u %u %u%s", (unsigned)(i - r->c0 + 1),
                      (unsigned)(i - r->c0 + 1), (unsigned)col.width, o->eol);
    }
    at.sheet = to.sheet = sheet;
    at.row = r->r0;
    at.col = r->c0;
    while (at.row <= r->r1 && ca_st_next(&s->st, r, &at, CA_FILLED, &flags)) {
        (void)ca_st_read(&s->st, at.row, at.col, &c);
        to.row = (u16)(at.row - r->r0);
        to.col = (u8)(at.col - r->c0);
        look = ca_look_at(s, at.col, c.look);
        l = ca_look_get(b, look);
        kind = 0;
        if (l->general && *ca_format_at(b, s, at.col, &c) != 0)
            kind = (u16)(b->nlooks + ca_st_kind(&s->st, at.row, at.col) -
                         FMK_DATE);
        if (look || kind) {
            io_printf(w, "F;P%u;FG0%s;Y%u;X%u%s",
                      (unsigned)(kind ? kind : look),
                      (l->bits & CL_ALIGN) == FM_ALIGN_LEFT ? "L"
                      : (l->bits & CL_ALIGN) == FM_ALIGN_RIGHT ? "R"
                      : (l->bits & CL_ALIGN) == FM_ALIGN_CENTER ? "C" : "G",
                      (unsigned)(to.row + 1), (unsigned)(to.col + 1), o->eol);
        }
        o->row = to.row;
        o->col = to.col;
        if (r->r0 || r->c0)             /* its places would be others */
            c.flags = 0;
        cell(o, b, &to, &c);
        if (at.col < r->c1) {
            at.col++;
        } else {
            at.col = r->c0;
            at.row++;
        }
    }
    io_printf(w, "E%s", o->eol);
    mem_pfree(o);
    return GE_OK;
}

#else
typedef int ca_slk_none;
#endif
