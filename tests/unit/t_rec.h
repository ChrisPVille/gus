/* t_rec.h -- shared by the tests of gusrec: a schema, files as strings. */
#ifndef T_REC_H
#define T_REC_H

#include "gus.h"
#include "guscore.h"
#include "gusdoc.h"
#include "gusio.h"
#include "gusmem.h"
#include "gusos.h"
#include "rec_int.h"
#include "gtest.h"

#ifndef TR_SCHEMA              /* tests/link/linkbot.c has another */
#define TR_SCHEMA "%schema toy\n%sort name given\n" \
    "%field name text:12 Name\n%field given text:10 Given\n" \
    "%field size int:6 Size\n%field born date Born\n" \
    "%field kind choice(low|normal|high):8 Kind\n%field cat tags:10 Tags\n" \
    "%field ok bool Good\n%field at stamp When\n%field note memo Notes"
#endif

enum { F_NAME, F_GIVEN, F_SIZE, F_BORN, F_KIND, F_CAT, F_OK, F_AT, F_NOTE };

static int tr_create(void **m)
{
    return rec_type_create(m, TR_SCHEMA);
}

static int tr_load(void **m, IoRd *r)
{
    return rec_type_load(m, r, TR_SCHEMA);
}

static const DocType tr_type = { "toy", "grf", tr_create, tr_load,
                                 REC_TYPE_REST };

static char tr_out[6000];       /* what tr_text() and tr_field() return */

/* A set as it would be saved. */
static const char *tr_text(void *m, int crlf)
{
    IoWr w;

    io_wr_mem(&w, (u8 *)tr_out, sizeof tr_out - 1);
    CHECK_EQ(rec_type_save(m, &w, crlf), GE_OK);
    tr_out[w.len] = 0;
    return tr_out;
}

static int tr_read(void **m, const char *text)
{
    IoRd r;

    io_rd_mem(&r, (const u8 *)text, (u16)strlen(text));
    return rec_type_load(m, &r, TR_SCHEMA);
}

static const char *tr_field(const RecSet *s, u32 id, int f)
{
    static char buf[200];

    rec_get(s, rec_find(s, id), f, buf, sizeof buf);
    return buf;
}

static void tr_write(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    os_write(f, text, (u16)strlen(text));
    os_close(f);
}

/* Adds a record with name and size. */
static u32 tr_add(Doc *d, const char *name, const char *given, i32 size,
                  int flags)
{
    RecDraft *r;
    char num[16];
    u32 id = 0;

    CHECK_EQ(rec_draft_new(&r, rec_of(d), REC_NONE), GE_OK);
    CHECK_EQ(rec_draft_set(r, F_NAME, name), GE_OK);
    CHECK_EQ(rec_draft_set(r, F_GIVEN, given), GE_OK);
    rec_num_text(REC_T_INT, "", size, num, sizeof num);
    CHECK_EQ(rec_draft_set(r, F_SIZE, num), GE_OK);
    CHECK_EQ(rec_draft_commit(d, r, flags, &id), GE_OK);
    rec_draft_free(r);
    return id;
}

static u32 tr_seed = 1;
static u16 tr_rand(u16 n)
{
    tr_seed = tr_seed * 1103515245UL + 12345;
    return (u16)((tr_seed >> 16) % n);
}

/* Not every test uses all of these. */
void tr_unused(void);
void tr_unused(void)
{
    (void)tr_type;
    (void)tr_text;
    (void)tr_read;
    (void)tr_field;
    (void)tr_write;
    (void)tr_add;
    (void)tr_rand;
}

#endif
