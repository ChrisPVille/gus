/* wrmerge.c -- mail merge (WR-26): a form and a record make a text. */
#include "wr_int.h"
#include <string.h>

#define VALUE 3900U             /* bytes of a field: more than any record
                                 * file has in one */
#define PREFIX 6                /* of WR_MERGE */

/* The name in the field code at pos, whose length is n. Returns 0 if it is
 * another kind of field. */
static int field_name(const TxStore *t, u32 pos, u16 n, char *name, u16 size)
{
    char head[PREFIX + 1];

    head[tx_read(t, pos, (u8 *)head, PREFIX)] = 0;
    if (n <= PREFIX || strcmp(head, WR_MERGE) != 0)
        return 0;
    n = (u16)GUS_MIN(n - PREFIX, size - 1);
    name[tx_read(t, pos + PREFIX, (u8 *)name, n)] = 0;
    return 1;
}

typedef struct Merge {
    WrBld *b;
    WrSource *s;
    u16 row;
    char *value;                /* VALUE bytes */
    char name[64];
} Merge;

/* The value of the field m->name; one that the data lacks shows its name. */
static void get_value(Merge *m)
{
    const int f = wr_src_field(m->s, m->name);

    if (f >= 0)
        wr_src_get(m->s, m->row, (u16)f, m->value, VALUE);
    else
        gus_fmt(m->value, VALUE, "\xAB%s\xBB", m->name);
}

/* 1 if a paragraph is there for its fields only, and all of them are
 * empty. */
static int is_void(Merge *m, const TxStore *t, u32 pos, u32 end)
{
    u8 buf[64];
    u16 n, attr, i;
    int fields = 0;

    for (; pos < end; pos += n) {
        n = tx_run(t, pos, buf, (u16)GUS_MIN(end - pos, sizeof buf), &attr);
        if (attr & TXA_FIELD) {
            n = wr_part(t, pos, end, TXA_FIELD);
            if (!field_name(t, pos, n, m->name, sizeof m->name))
                return 0;
            get_value(m);
            if (m->value[0])
                return 0;
            fields = 1;
            continue;
        }
        for (i = 0; i < n; i++)
            if (gus_isalnum(buf[i]) || buf[i] >= 0x80)
                return 0;
    }
    return fields;
}

/* A value in place of its field. attr: of the field; pattr: what ends a line of
 * it, 0xFFFF if it must stay on one. */
static void put_value(Merge *m, u16 attr, u16 pattr)
{
    const char *p = m->value, *e;

    for (;;) {
        for (e = p; *e && *e != '\n' && *e != '\t'; e++)
            ;
        if (e > p) {
            wr_bld_text(m->b, (const u8 *)p, (u16)(e - p), attr);
            attr &= (u16)~TXA_FIRST;
        }
        if (*e == 0)
            break;
        if (*e == '\n' && pattr != 0xFFFFU)
            wr_bld_para(m->b, pattr);
        else
            wr_bld_str(m->b, " ", attr);
        p = e + 1;
    }
}

static void add_para(Merge *m, const TxDoc *form, u32 pos, u32 end, u16 brk)
{
    const TxStore *t = form->text;
    const u16 own = tx_attr(t, end);
    const u16 pattr = (u16)(wr_bld_pattr(m->b, form, own) | brk);
    const int row = WR_IS_ROW(own & TXP_STYLE);
    u16 n, attr, note = 0;
    u8 buf[128];

    for (; pos < end; pos += n) {
        n = tx_run(t, pos, buf, (u16)GUS_MIN(end - pos, sizeof buf), &attr);
        /* A note whose first field was empty begins with what follows. */
        if (attr & TXA_NOTE)
            attr |= note;
        if (attr & TXA_FIELD) {
            n = wr_part(t, pos, end, TXA_FIELD);
            if (field_name(t, pos, n, m->name, sizeof m->name)) {
                get_value(m);
                note = m->value[0] ? 0 : (u16)(attr & TXA_NOTE_1);
                put_value(m, (u16)(attr & ~(TXA_FIELD | TXA_FIELD_1)),
                          row || (attr & TXA_NOTE) ? 0xFFFFU : pattr);
                continue;
            }
            wr_bld_copy(m->b, form, pos, pos + n);
        } else {
            wr_bld_text(m->b, buf, n, attr);
        }
        note = 0;
    }
    wr_bld_para(m->b, pattr);
}

void wr_merge_add(WrBld *b, const TxDoc *form, WrSource *s, u16 row, int brk)
{
    const TxStore *t = form->text;
    const u32 len = tx_len(t);
    Merge *m = (Merge *)mem_palloc(sizeof *m);
    u32 pos, end;

    if (m != NULL) {
        m->b = b;
        m->s = s;
        m->row = row;
        m->value = (char *)mem_palloc(VALUE);
    }
    if (m == NULL || m->value == NULL) {
        mem_pfree(m);
        b->rc = b->rc == GE_OK ? GE_NOMEM : b->rc;
        return;
    }
    for (pos = 0; pos < len && b->rc == GE_OK; pos = end + 1) {
        end = tx_para_end(t, pos);
        if (is_void(m, t, pos, end))
            continue;
        add_para(m, form, pos, end, (u16)(brk ? TXP_BREAK : 0));
        brk = 0;
    }
    mem_pfree(m->value);
    mem_pfree(m);
}

int wr_merge_one(TxDoc **out, const TxDoc *form, WrSource *s, u16 row)
{
    WrBld *b = (WrBld *)mem_palloc(sizeof *b);
    int rc = b != NULL ? wr_bld_begin(b) : GE_NOMEM;

    *out = NULL;
    if (rc == GE_OK) {
        wr_bld_props(b, form);
        wr_merge_add(b, form, s, row, 0);
        rc = wr_bld_end(b, GE_OK, out);
    }
    mem_pfree(b);
    return rc;
}

int wr_merge_all(TxDoc **out, const TxDoc *form, WrSource *s,
                 int (*fn)(u16 permille))
{
    WrBld *b = (WrBld *)mem_palloc(sizeof *b);
    int rc = b != NULL ? wr_bld_begin(b) : GE_NOMEM;
    u16 i;

    *out = NULL;
    if (rc == GE_OK) {
        wr_bld_props(b, form);
        for (i = 0; i < s->rows && b->rc == GE_OK && rc == GE_OK; i++) {
            if (fn != NULL)
                rc = fn((u16)((u32)i * 1000 / s->rows));
            wr_merge_add(b, form, s, i, i > 0);
        }
        rc = wr_bld_end(b, rc, out);
    }
    mem_pfree(b);
    return rc;
}

int wr_merge_check(const TxDoc *form, const WrSource *s, char *buf, u16 size)
{
    const TxStore *t = form->text;
    const u32 len = tx_len(t);
    u32 pos;
    u16 n, attr;
    int some = -1;

    for (pos = 0; pos < len; pos += n) {
        n = tx_run(t, pos, NULL, 0x4000, &attr);
        if (!(attr & TXA_FIELD) || tx_char(t, pos) == '\n')
            continue;
        n = wr_part(t, pos, len, TXA_FIELD);
        if (!field_name(t, pos, n, buf, size))
            continue;
        if (wr_src_field(s, buf) < 0)
            return 1;
        some = 0;
    }
    return some;
}
