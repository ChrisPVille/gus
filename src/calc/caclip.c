/* caclip.c -- cells on the clipboard of the session (appclip.h), for other
 * modules, later sessions and other workbooks. */
#include "ca_ui.h"
#include "appclip.h"
#include "gusmem.h"
#include <string.h>

/* The value of a cell as the clipboard has it. Returns its kind. */
static char value_text(const FmVal *v, char *buf)
{
    FmNum n;

    switch (v->type) {
    case FMV_EMPTY:
        buf[0] = 0;
        return '-';
    case FMV_BOOL:
        strcpy(buf, v->err ? "TRUE" : "FALSE");
        return 'b';
    case FMV_ERR:
        gus_strlcpy(buf, fm_err_text(v->err), FM_TEXT_MAX + 1);
        return 'e';
    case FMV_TEXT:
        memcpy(buf, v->u.t, v->len);
        buf[v->len] = 0;
        return 't';
    }
    fm_val_num(v, &n);
    fm_num_text(&n, buf);
    return 'n';
}

/* One cell as a line of CLIP_CELLS. */
static void give_cell(CaBook *b, const FmRange *r, u16 row, u16 col,
                      const CaCell *c)
{
    char *src = (char *)mem_palloc(FM_SRC_MAX);
    char *const text = ca_room->clip_cell;
    char kind, at[24];
    FmCell from;

    if (src == NULL) {
        (void)app_clip_add("", 0);
        return;
    }
    kind = value_text(&c->v, text);
    gus_fmt(at, sizeof at, "%u\t%u\t%c\t", row, col, kind);
    (void)app_clip_add(at, (u16)strlen(at));
    (void)app_cells_field(text, (u16)strlen(text), '\t');
    src[0] = 0;
    if (c->flags & CE_FORMULA) {
        from.sheet = r->sheet;
        from.row = (u16)(r->r0 + row);
        from.col = (u8)(r->c0 + col);
        if (fm_source(&b->host, &from, c->code, c->clen, src) != GE_OK)
            src[0] = 0;
    }
    (void)app_cells_field(src, (u16)strlen(src), '\t');
    src[0] = 0;
    if (c->look)
        (void)ca_look_text(b, c->look, src);
    (void)app_cells_field(src, (u16)strlen(src), '\n');
    mem_pfree(src);
}

int ca_clip_give(CaBook *b, CaStore *st, const FmRange *r, int form, u16 row)
{
    char *const cell = ca_room->clip_cell;
    const u16 rows = (u16)(r->r1 - r->r0 + 1);
    const u16 cols = (u16)(r->c1 - r->c0 + 1);
    char head[50], at[8];
    FmRange all;
    FmCell k;
    CaCell c;
    u16 col, n, i;
    u8 flags;

    if (form == CLIP_CELLS) {
        if (row == 0) {
            fm_col_name(r->c0, at);
            gus_fmt(head, sizeof head, "cells\t1\t%u\t%u\t%s%u\n", rows, cols,
                    at, (unsigned)(r->r0 + 1));
            (void)app_clip_add(head, (u16)strlen(head));
        }
        ca_range_set(&all, 0, row, 0, row, (u16)(cols - 1));
        k.sheet = 0;
        k.row = row;
        k.col = 0;
        while (ca_st_next(st, &all, &k, CA_ANY, &flags) && k.row == row) {
            (void)ca_st_read(st, k.row, k.col, &c);
            give_cell(b, r, row, k.col, &c);
            if (k.col + 1U >= cols)
                break;
            k.col++;
        }
    } else {
        for (col = 0; col < cols; col++) {
            if (col)
                (void)app_clip_add("\t", 1);
            if (!ca_st_value(st, row, col, &c))
                continue;
            n = ca_show(b, ca_sheet(b, r->sheet), (u16)(r->c0 + col), &c, 0,
                        cell, FM_TEXT_MAX + 1, NULL);
            for (i = 0; i < n; i++)
                if ((u8)cell[i] < ' ')
                    cell[i] = ' ';
            (void)app_clip_add(cell, n);
        }
        (void)app_clip_add("\n", 1);
    }
    return row + 1U < rows ? GE_BUSY : GE_OK;
}

/* What a line of CLIP_CELLS says of a cell that was in *from. code has
 * FM_CODE_MAX bytes. */
static void take_cell(CaBook *b, const AppCell *a, const FmCell *from,
                      int values, u8 *code, CaCell *c)
{
    FmNum n;
    int k;

    memset(c, 0, sizeof *c);
    switch (a->kind) {
    case 'n':
        if (fm_num_parse(a->value, (u16)strlen(a->value), &n) <= 0)
            break;
        fm_val_set(&c->v, &n);
        break;
    case 'b':
        c->v.type = FMV_BOOL;
        c->v.err = (u8)(a->value[0] == 'T');
        break;
    case 'e':
        c->v.type = FMV_ERR;
        for (k = 1; k < FME_COUNT_; k++)
            if (strcmp(fm_err_text(k), a->value) == 0)
                break;
        c->v.err = (u8)(k < FME_COUNT_ ? k : FME_VALUE);
        break;
    case 't':
        c->v.type = FMV_TEXT;
        c->v.u.t = a->value;
        c->v.len = (u16)GUS_MIN(strlen(a->value), FM_TEXT_MAX);
        break;
    }
    if (values)
        return;
    if (a->format[0]) {
        k = ca_look(b, a->format, (u16)strlen(a->format));
        c->look = (u16)GUS_MAX(k, 0);
    }
    /* As within the session: a formula with names or other sheets means
     * nothing in another workbook, so its value comes. */
    if (a->formula[0] &&
        fm_compile(&b->host, from, a->formula, code, &c->clen, NULL) ==
            GE_OK &&
        !(fm_code_uses(code, c->clen) & (FM_USES_NAMES | FM_USES_SHEETS))) {
        c->flags = CE_FORMULA;
        c->code = code;
    } else {
        c->clen = 0;
    }
}

u32 ca_clip_filled(CaBook *b, const FmRange *r)
{
    CaSheet *s = ca_sheet(b, r->sheet);
    FmCell at;
    u32 n = 0;
    u8 flags;

    at.sheet = r->sheet;
    at.row = r->r0;
    at.col = r->c0;
    while (s != NULL && at.row <= r->r1 &&
           ca_st_next(&s->st, r, &at, CA_FILLED, &flags)) {
        n++;
        if (at.col < r->c1) {
            at.col++;
        } else {
            at.col = r->c0;
            at.row++;
        }
    }
    return n;
}

int ca_clip_take(CaEdit *e, const FmCell *to, int values, FmRange *out)
{
    const u16 size = 2 * FM_SRC_MAX + 1024;
    char *line = (char *)mem_palloc(size);
    u8 *code = (u8 *)mem_palloc(FM_CODE_MAX);
    const char *origin;
    AppCell a;
    FmCell from, base, dest;
    CaCell c;
    u32 pos = 0;
    u16 rows, cols;
    i16 n;
    int rc = GE_NOMEM;

    if (line != NULL && code != NULL)
        rc = app_clip_line(CLIP_CELLS, &pos, line, size) > 0
             ? app_cells_head(line, &rows, &cols, &origin) : GE_FORMAT;
    if (rc == GE_OK && !fm_cell_parse(origin, (u16)strlen(origin), &base))
        rc = GE_FORMAT;
    if (rc == GE_OK && (to->row + (u32)rows > FM_ROWS ||
                        to->col + (u32)cols > FM_COLS))
        rc = GE_TOOBIG;
    if (rc == GE_OK) {
        ca_range_set(out, to->sheet, to->row, to->col,
                     (u16)(to->row + rows - 1), (u16)(to->col + cols - 1));
        e->lost = ca_clip_filled(e->b, out);
        ca_clear(e, out, CA_CONTENT | (values ? 0 : CA_LOOKS_TOO));
    }
    while (rc == GE_OK && e->rc == GE_OK) {
        n = app_clip_line(CLIP_CELLS, &pos, line, size);
        if (n == GE_EOF)
            break;
        if (n < 0 && n != GE_TOOBIG)
            rc = n;
        if (n < 0 || app_cells_line(line, &a) != GE_OK || a.row >= rows ||
            a.col >= cols || base.row + (u32)a.row >= FM_ROWS ||
            base.col + (u32)a.col >= FM_COLS)
            continue;
        from.sheet = to->sheet;
        from.row = (u16)(base.row + a.row);
        from.col = (u8)(base.col + a.col);
        dest.sheet = to->sheet;
        dest.row = (u16)(to->row + a.row);
        dest.col = (u8)(to->col + a.col);
        take_cell(e->b, &a, &from, values, code, &c);
        ca_copy(e, &c, &from, &dest);
    }
    if (e->rc == GE_OK)
        e->rc = rc;
    mem_pfree(line);
    mem_pfree(code);
    return e->rc;
}
