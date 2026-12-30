/* caimp.c -- what the readers and writers of other programs' files share
 * (CA-19): cells, looks, the numbers and characters of a PC. */
#include "ca_int.h"
#include "ca_more.h"
#include "ca_ui.h"
#include "gusres.h"

#ifndef GUS_DOS

int ca_imp_cell(CaBook *b, u8 sheet, CaImp *im, u32 row, u32 col,
                const CaCell *c)
{
    if (c->v.type == FMV_EMPTY && c->flags == 0 && c->look == 0)
        return GE_OK;
    if (row >= FM_ROWS || col >= FM_COLS) {
        im->lost++;
        return GE_OK;
    }
    return ca_st_write(&b->sheet[sheet]->st, (u16)row, (u16)col, c);
}

int ca_imp_formula(CaBook *b, u8 sheet, CaImp *im, u32 row, u32 col,
                   const char *text, CaCell *c)
{
    u8 *const code = ca_room->csv_code;
    FmCell at;
    u16 n;

    if (row >= FM_ROWS || col >= FM_COLS) {
        im->lost++;
        return GE_OK;
    }
    at.sheet = sheet;
    at.row = (u16)row;
    at.col = (u8)col;
    if (text != NULL && fm_compile(&b->host, &at, text, code, &c->clen,
                                   NULL) == GE_OK) {
        c->flags = CE_FORMULA | CE_STALE;
        c->code = code;
    } else {
        c->flags = 0;
        c->clen = 0;
        if (im->valued++ == 0) {
            n = (u16)fm_col_name(at.col, im->first);
            gus_utoa(row + 1, im->first + n);
        }
    }
    return ca_imp_cell(b, sheet, im, row, col, c);
}

void ca_imp_width(CaBook *b, u8 sheet, u32 col, u32 width)
{
    CaCol c;

    if (col >= FM_COLS)
        return;
    ca_col_get(b->sheet[sheet], (u16)col, &c);
    c.width = (u8)GUS_MIN(GUS_MAX(width, 1), CA_WIDTH_MAX);
    if (c.width == CA_WIDTH)
        c.width = 0;
    (void)ca_col_set(b->sheet[sheet], (u16)col, &c);
}

u16 ca_imp_look(CaBook *b, const char *fmt, int align)
{
    int look = ca_look_with(b, 0, fmt, CL_ALIGN, (u8)align);

    return (u16)GUS_MAX(look, 0);
}

void ca_imp_text(CaCell *c, const char *s, u16 n)
{
    memset(&c->v, 0, sizeof c->v);
    c->v.type = FMV_TEXT;
    c->v.u.t = s;
    c->v.len = GUS_MIN(n, FM_TEXT_MAX);
}

int ca_imp_double(const u8 *p, FmNum *n)
{
    u16 e;

    n->lo = (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
    n->hi = (u32)p[4] | (u32)p[5] << 8 | (u32)p[6] << 16 | (u32)p[7] << 24;
    e = (u16)(n->hi >> 20 & 0x7FF);
    if (e == 0x7FF)                     /* infinite, or an error value */
        return 0;
    if (e == 0)                         /* 0, or too small to count */
        n->hi = n->lo = 0;
    return 1;
}

void ca_exp_double(u8 *p, const FmNum *n)
{
    int i;

    for (i = 0; i < 4; i++) {
        p[i] = (u8)(n->lo >> 8 * i);
        p[4 + i] = (u8)(n->hi >> 8 * i);
    }
}

/* The characters 128 to 255; '?' has nothing like it in Latin-1. */
static const u8 pages[2][128] = {
    {
        0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF,
        0xEE, 0xEC, 0xC4, 0xC5, 0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2, 0xFB, 0xF9,
        0xFF, 0xD6, 0xDC, 0xA2, 0xA3, 0xA5, '?', 'f', 0xE1, 0xED, 0xF3, 0xFA,
        0xF1, 0xD1, 0xAA, 0xBA, 0xBF, '?', 0xAC, 0xBD, 0xBC, 0xA1, 0xAB, 0xBB,
        '#', '#', '#', '|', '+', '+', '+', '+', '+', '+', '|', '+', '+', '+',
        '+', '+', '+', '+', '+', '+', '-', '+', '+', '+', '+', '+', '+', '+',
        '+', '-', '+', '+', '+', '+', '+', '+', '+', '+', '+', '+', '+', '+',
        '+', '#', '#', '#', '#', '#', 'a', 0xDF, '?', '?', '?', '?', 0xB5, '?',
        '?', '?', '?', '?', '?', '?', '?', '?', '=', 0xB1, '>', '<', '?', '?',
        0xF7, '~', 0xB0, 0xB7, 0xB7, '?', 'n', 0xB2, '#', 0xA0
    }, {
        0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF,
        0xEE, 0xEC, 0xC4, 0xC5, 0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2, 0xFB, 0xF9,
        0xFF, 0xD6, 0xDC, 0xF8, 0xA3, 0xD8, 0xD7, 'f', 0xE1, 0xED, 0xF3, 0xFA,
        0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0xAE, 0xAC, 0xBD, 0xBC, 0xA1, 0xAB, 0xBB,
        '#', '#', '#', '|', '+', 0xC1, 0xC2, 0xC0, 0xA9, '+', '|', '+', '+',
        0xA2, 0xA5, '+', '+', '+', '+', '+', '-', '+', 0xE3, 0xC3, '+', '+',
        '+', '+', '+', '-', '+', 0xA4, 0xF0, 0xD0, 0xCA, 0xCB, 0xC8, 'i', 0xCD,
        0xCE, 0xCF, '+', '+', '#', '#', 0xA6, 0xCC, '#', 0xD3, 0xDF, 0xD4, 0xD2,
        0xF5, 0xD5, 0xB5, 0xFE, 0xDE, 0xDA, 0xDB, 0xD9, 0xFD, 0xDD, 0xAF, 0xB4,
        0xAD, 0xB1, '=', 0xBE, 0xB6, 0xA7, 0xF7, 0xB8, 0xB0, 0xA8, 0xB7, 0xB9,
        0xB3, 0xB2, '#', 0xA0
    }
};

u8 ca_cp_in(int cp, u8 c)
{
    return c < 0x80 ? c : pages[cp][c - 0x80];
}

u8 ca_cp_out(int cp, u8 c)
{
    u16 i;

    if (c < 0x80)
        return c;
    for (i = 0; i < 128; i++)
        if (pages[cp][i] == c)
            return (u8)(i + 0x80);
    return '?';
}

int ca_other_load(CaBook *b, u8 sheet, IoRd *r, int fmt, CaImp *im)
{
    int rc;

    memset(im, 0, sizeof *im);
    if (ca_sheet(b, sheet) == NULL)
        return GE_RANGE;
    rc = fmt == CF_WK1 ? ca_wk1_load(b, sheet, r, im)
        : fmt == CF_SLK ? ca_slk_load(b, sheet, r, im)
        : fmt == CF_DBF ? ca_dbf_load(b, sheet, r, im)
        : fmt == CF_SC ? ca_sc_load(b, sheet, r, im) : GE_UNSUPPORTED;
    b->all = 1;
    b->clock = 1;
    if (rc == GE_OK)
        rc = io_rd_err(r);
    return rc == GE_OK && im->lost ? GE_TOOBIG : rc;
}

int ca_other_book(CaBook **out, IoRd *r, int fmt, CaImp *im)
{
    char name[FM_NAME_MAX + 1];
    CaBook *b;
    int rc = ca_book_new(&b);

    *out = NULL;
    if (rc != GE_OK)
        return rc;
    gus_fmt(name, sizeof name, tui_str(STR_CA_SHEET), 1);
    rc = ca_sheet_make(b, 0, name, 0);
    if (rc == GE_OK)
        rc = ca_other_load(b, 0, r, fmt, im);
    if (rc != GE_OK && rc != GE_TOOBIG) {
        ca_book_free(b);
        return rc;
    }
    *out = b;
    return rc;
}

int ca_other_save(CaBook *b, u8 sheet, const FmRange *r, IoWr *w, int fmt)
{
    CaSheet *s = ca_sheet(b, sheet);
    FmRange all;
    int rc;

    if (s == NULL)
        return GE_RANGE;
    ca_compile_all(b);
    if (r == NULL) {
        if (!ca_st_used(&s->st, CA_FILLED, &all))
            memset(&all, 0, sizeof all);
        all.sheet = sheet;
        if (fmt != CF_DBF)
            all.r0 = 0, all.c0 = 0;
        r = &all;
    }
    rc = fmt == CF_WK1 ? ca_wk1_save(b, sheet, r, w)
        : fmt == CF_SLK ? ca_slk_save(b, sheet, r, w)
        : fmt == CF_DBF ? ca_dbf_save(b, sheet, r, w) : GE_UNSUPPORTED;
    return rc == GE_OK ? io_wr_err(w) : rc;
}

#else
typedef int ca_imp_none;        /* C89 wants something */
#endif
