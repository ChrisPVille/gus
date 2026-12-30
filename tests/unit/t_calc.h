/* t_calc.h -- for the tests of Calc: typing into a workbook without a screen,
 * looking at it, and a checksum over all that a user can see. */
#ifndef T_CALC_H
#define T_CALC_H

#include "gtest.h"
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusio.h"
#include "gusos.h"
#include "gusdoc.h"
#include "ca_int.h"
#include <string.h>

static Doc *tc_doc;
static CaBook *tc_b;

#ifdef TC_RANDOM
static u32 tc_seed = 1;

static u16 tc_rnd(u16 n)
{
    tc_seed = tc_seed * 1103515245UL + 12345;
    return (u16)((tc_seed >> 16) % n);
}
#endif

static void tc_new(void)
{
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, NULL, DOC_CREATE, NULL), GE_OK);
    tc_b = doc_model(tc_doc);
}

static void tc_close(void)
{
    doc_discard(tc_doc);
    tc_doc = NULL;
    tc_b = NULL;
}

/* "B7" or "Sheet!B7:C9" */
static void tc_range(const char *name, FmRange *r)
{
    CHECK_EQ(ca_range_parse(tc_b, name, tc_b->order[0], r), GE_OK);
}

static void tc_at(const char *name, FmCell *c)
{
    FmRange r;

    tc_range(name, &r);
    c->sheet = r.sheet;
    c->row = r.r0;
    c->col = r.c0;
}

static void tc_calc(void)
{
    while (ca_calc_slice(tc_b, os_ticks(), 1000))
        ;
}

static void tc_type(const char *name, const char *text)
{
    CaEdit e;
    FmCell at;

    tc_at(name, &at);
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_type(&e, &at, text, NULL), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
}

/* What the entry line shows; valid until the next call. */
static const char *tc_src(const char *name)
{
    static char buf[FM_SRC_MAX];
    FmCell at;
    CaCell c;

    tc_at(name, &at);
    (void)ca_st_read(&ca_sheet(tc_b, at.sheet)->st, at.row, at.col, &c);
    ca_edit_text(tc_b, &at, &c, buf);
    return buf;
}

/* What the cell shows when it is wide. */
static const char *tc_val(const char *name)
{
    static char buf[300];
    FmCell at;
    CaCell c;
    CaSheet *s;
    u8 align;

    tc_at(name, &at);
    s = ca_sheet(tc_b, at.sheet);
    (void)ca_st_value(&s->st, at.row, at.col, &c);
    ca_show(tc_b, s, at.col, &c, 0, buf, sizeof buf, &align);
    return buf;
}

static u32 tc_crc;

static void tc_add(const char *s)
{
    tc_crc = gus_crc32(tc_crc, (const u8 *)s, (u16)(strlen(s) + 1));
}

#define TC_VALUES 1             /* the results of formulas count */

/* A checksum over contents, looks, names, columns and properties. */
static u32 tc_sum(CaBook *b, int what)
{
    static char buf[FM_SRC_MAX];
    FmRange all;
    FmCell at;
    CaCell c;
    CaCol col;
    CaSheet *s;
    const CaProp *p;
    u32 props = 0;
    u16 i, k;
    u8 flags, id;

    tc_crc = 0;
    for (i = 0; i < b->nsheets; i++) {
        id = b->order[i];
        s = ca_sheet(b, id);
        gus_utoa(id, buf);
        tc_add(buf);
        tc_add(s->name);
        CHECK_EQ(ca_st_check(&s->st), GE_OK);
        if (s->hide)
            tc_crc = gus_crc32(tc_crc, s->hide, 2 * FM_ROWS / 8);
        for (k = 0; k < FM_COLS; k++) {
            ca_col_get(s, k, &col);
            if (col.width || col.look) {
                gus_fmt(buf, sizeof buf, "col %u %u ", k, col.width);
                tc_add(buf);
                ca_look_text(b, col.look, buf);
                tc_add(buf);
            }
        }
        ca_range_set(&all, id, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        memset(&at, 0, sizeof at);
        while (at.row < FM_ROWS &&
               ca_st_next(&s->st, &all, &at, CA_ANY, &flags)) {
            at.sheet = id;
            gus_fmt(buf, sizeof buf, "%u %u", at.row, at.col);
            tc_add(buf);
            (void)ca_st_read(&s->st, at.row, at.col, &c);
            ca_look_text(b, c.look, buf);
            tc_add(buf);
            ca_edit_text(b, &at, &c, buf);
            tc_add(buf);
            if (what & TC_VALUES) {
                (void)ca_st_value(&s->st, at.row, at.col, &c);
                c.look = 0;
                buf[0] = (char)('0' + c.v.type);
                fm_format(&c.v, "", 0, buf + 1, 300, NULL);
                tc_add(buf);
            }
            if (++at.col == 0)
                at.row++;
        }
    }
    for (i = 0; i < b->nnames; i++)
        if (ca_name(b, i)->set) {
            tc_add(ca_name(b, i)->name);
            ca_range_text(b, &ca_name(b, i)->r, 1, 0, buf, sizeof buf);
            tc_add(buf);
        }
    for (p = b->props; p; p = p->next) {    /* in any order */
        u32 h = gus_crc32(p->sheet, (const u8 *)p->key,
                          (u16)strlen(p->key));

        props += gus_crc32(h, (const u8 *)p->value,
                           (u16)strlen(p->value));
    }
    gus_utoa(props, buf);
    tc_add(buf);
    return tc_crc;
}

static u8 tc_io[4096];

/* Writes the workbook to a file and reads it again. */
static CaBook *tc_copy(CaBook *b, int crlf)
{
    OsFile f = os_open("copy.gc", OS_CREATE | OS_WR | OS_TRUNC);
    IoWr w;
    IoRd r;
    void *model = NULL;

    CHECK(f >= 0);
    io_wr_file(&w, f, tc_io, sizeof tc_io);
    CHECK_EQ(ca_gc_save(b, &w, crlf), GE_OK);
    CHECK_EQ(io_flush(&w), GE_OK);
    os_close(f);
    f = os_open("copy.gc", OS_RD);
    io_rd_file(&r, f, tc_io, sizeof tc_io);
    CHECK_EQ(ca_gc_load(&model, &r), GE_OK);
    os_close(f);
    return model;
}

#endif
