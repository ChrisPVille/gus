/* wrlinkc.c -- the cells that tables and charts of a document come from
 * (WR-27): a workbook of Calc, read as it was saved last, asked, and closed
 * again, so that it takes no memory afterwards. */
#include "ca_chart.h"           /* before wr_int.h: the names of columns */
#include "guscalc.h"
#include "wr_int.h"
#include <string.h>

struct WrCells {
    CaBook *b;
    FmRange r;
};

int wr_cells_open(WrCells **out, const char *path)
{
    WrCells *c;
    void *model = NULL;
    int rc;

    *out = NULL;
    if (app_module("calc") == NULL)
        return GE_UNSUPPORTED;  /* it was not installed */
    if (gus_stricmp(os_path_ext(path), "gc") != 0)
        return GE_FORMAT;
    rc = doc_read(&model, &ca_doctype, path);
    if (rc != GE_OK)
        return rc;
    c = (WrCells *)mem_pcalloc(sizeof *c);
    if (c == NULL) {
        ca_book_free((CaBook *)model);
        return GE_NOMEM;
    }
    c->b = (CaBook *)model;
    while (ca_calc_slice(c->b, 0, 0))
        ;
    *out = c;
    return GE_OK;
}

void wr_cells_close(WrCells *c)
{
    if (c != NULL)
        ca_book_free(c->b);
    mem_pfree(c);
}

const char *wr_cells_sheet(const WrCells *c, u16 i)
{
    return i < c->b->nsheets ? ca_sheet(c->b, c->b->order[i])->name : NULL;
}

int wr_cells_range(WrCells *c, const char *sheet, const char *range,
                   u16 *rows, u16 *cols)
{
    int id = c->b->order[0], rc;

    if (sheet[0])
        id = ca_sheet_find(c->b, sheet, (u16)strlen(sheet));
    if (id < 0)
        return GE_NOTFOUND;
    rc = ca_range_parse(c->b, range, (u8)id, &c->r);
    if (rc != GE_OK)
        return rc;
    *rows = (u16)(c->r.r1 - c->r.r0 + 1);
    *cols = (u16)(c->r.c1 - c->r.c0 + 1);
    return GE_OK;
}

void wr_cells_text(WrCells *c, u16 row, u16 col, char *buf, u16 size)
{
    CaSheet *s = ca_sheet(c->b, c->r.sheet);
    CaCell cell;
    char *p;
    u8 align;

    row = (u16)(row + c->r.r0);
    col = (u16)(col + c->r.c0);
    buf[0] = 0;
    if (!ca_st_value(&s->st, row, col, &cell))
        return;
    /* What a table takes for a formula is none. */
    if (cell.v.type == FMV_TEXT && cell.v.len > 0 && cell.v.u.t[0] == '=') {
        buf[0] = ' ';
        buf++;
        size--;
    }
    (void)ca_show(c->b, s, col, &cell, 0, buf, size, &align);
    for (p = buf; *p; p++)
        if (*p == '\t' || *p == '\n')
            *p = ' ';
}

/* ================= charts ================= */

/* Appends key="a;b;c" with the n texts that get() gives. */
static int put_list(char *buf, u16 size, const char *key, const ChData *d,
                    int what, u16 n)
{
    char *list = (char *)mem_palloc(WR_CHART_MAX), one[64], *p;
    u16 i;
    FmNum v;
    int rc = list != NULL ? GE_OK : GE_NOMEM;

    for (i = 0; i < n && rc >= GE_OK; i++) {
        one[0] = 0;
        if (what == WR_LIST_LABELS) {
            d->label(d->ctx, i, one, sizeof one);
        } else if (what == WR_LIST_NAMES) {
            d->name(d->ctx, (u8)i, one, sizeof one);
        } else {
            rc = d->value(d->ctx, (u8)what, i, &v);
            if (rc == 1)
                (void)fm_num_text(&v, one);
        }
        for (p = one; *p; p++)
            if (*p == ';')
                *p = ',';
        if (i == 0)
            list[0] = 0;
        else if (gus_strlcat(list, ";", WR_CHART_MAX) >= WR_CHART_MAX)
            rc = GE_TOOBIG;
        if (gus_strlcat(list, one, WR_CHART_MAX) >= WR_CHART_MAX)
            rc = GE_TOOBIG;
    }
    if (rc >= GE_OK && n > 0)
        rc = ch_put(buf, size, key, list);
    mem_pfree(list);
    return GUS_MIN(rc, GE_OK);
}

/* The chart of the range as the words want it. */
static int make_chart(CaChart *k, WrCells *c, const char *words)
{
    char *text = (char *)mem_palloc(CA_PROP_MAX);
    int rc = text != NULL ? GE_OK : GE_NOMEM;

    if (rc == GE_OK) {
        ca_chart_guess(k, c->b, &c->r);
        rc = ca_chart_text(k, NULL, text, CA_PROP_MAX);
    }
    if (rc == GE_OK) {          /* the later word counts */
        gus_strlcat(text, " ", CA_PROP_MAX);
        rc = gus_strlcat(text, words, CA_PROP_MAX) >= CA_PROP_MAX
            ? GE_TOOBIG : ca_chart_parse(k, c->b, c->r.sheet, text);
    }
    mem_pfree(text);
    return rc;
}

int wr_cells_chart(WrCells *c, const char *words, char *buf, u16 size)
{
    CaChart *k = (CaChart *)mem_palloc(sizeof *k);
    const ChData *d;
    char key[4];
    u8 s;
    int rc = k != NULL ? make_chart(k, c, words) : GE_NOMEM;

    if (rc == GE_OK) {
        d = &k->data;
        if (d->series == 0 || d->points == 0)
            rc = GE_NOTFOUND;
        else if (d->series > CH_SERIES)
            rc = GE_TOOBIG;
        if (rc == GE_OK)
            rc = put_list(buf, size, "labels", d, WR_LIST_LABELS, d->points);
        if (rc == GE_OK)
            rc = put_list(buf, size, "names", d, WR_LIST_NAMES, d->series);
        if (rc == GE_OK && k->d.kind == CH_SCATTER)
            rc = put_list(buf, size, "x", d, CH_X, d->points);
        for (s = 0; s < d->series && rc == GE_OK; s++) {
            gus_fmt(key, sizeof key, "v%d", s + 1);
            rc = put_list(buf, size, key, d, s, d->points);
        }
    }
    mem_pfree(k);
    return rc;
}
