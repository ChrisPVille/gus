/* t_calcrnd.h -- for the tests of Calc: random changes to a workbook with a
 * sheet Two and the name rate. Behind t_calc.h, with TC_RANDOM. */
#ifndef T_CALCRND_H
#define T_CALCRND_H

#include "ca_rule.h"

#ifndef TC_NOTE                 /* makes a note, or takes it away */
#define TC_NOTE(at, on) ca_note_set(&ed, at, (on) ? "Look \"here\"" : NULL)
#endif

static CaEdit ed;
static int moved;               /* change() has moved cells */

static void where(FmRange *r, u16 rows, u16 cols)
{
    u16 r0 = tc_rnd(rows), c0 = tc_rnd(cols);

    ca_range_set(r, tc_b->order[tc_rnd(tc_b->nsheets)], r0, c0,
                 (u16)(r0 + tc_rnd(5)), (u16)(c0 + tc_rnd(3)));
}

/* A note, a check, a format, a filter, a group; or one of them goes. */
static void random_rule(const FmRange *r)
{
    char text[100], range[24];
    CaRule *q;
    FmCell at;
    int kind = tc_rnd(CR_KINDS);

    at.sheet = r->sheet;
    at.row = r->r0;
    at.col = r->c0;
    if (kind == CR_NOTE) {
        TC_NOTE(&at, tc_rnd(3));
        return;
    }
    if (kind == CR_SIFT) {
        if (tc_rnd(3) == 0) {
            ca_filter_off(&ed, r->sheet);
            return;
        }
        ca_filter_on(&ed, r);
        ca_filter_column(&ed, r->sheet, r->c0, "op=gt a=20");
        ca_filter_apply(&ed, r->sheet);
        return;
    }
    q = ca_rule_at(tc_b, kind, &at);
    if (q != NULL && tc_rnd(2)) {
        if (kind == CR_GROUP && tc_rnd(2))
            (void)ca_fold(&ed, r->sheet, r->r0, -1);
        else
            ca_rule_put(&ed, kind, r->sheet, q->no, NULL);
        return;
    }
    ca_range_text(tc_b, r, 0, 0, range, sizeof range);
    gus_fmt(text, sizeof text, "range=%s op=%s a=\"=B%u+Two!$A$2\" style=bold",
            range, tc_rnd(2) ? "gt" : "formula", 1 + tc_rnd(20));
    ca_rule_put(&ed, kind, r->sheet, ca_rule_new(tc_b, kind, r->sheet), text);
}

static void random_text(char *buf, u16 size)
{
    static const char *const forms[] = {
        "=%s%u+1", "=SUM(%s%u:%s%u)", "=$%s$%u*2", "=IF(%s%u>3,%s%u,7)",
        "=MAX(%s$%u:$%s%u)", "=Two!%s%u", "=ROW()+COLUMNS(%s%u:%s%u)",
        "=COUNT(%s1:%s8192)"
    };
    char a[3], b[3];
    u16 k = tc_rnd(14);

    fm_col_name(tc_rnd(8), a);
    fm_col_name(tc_rnd(8), b);
    if (k < 7)
        gus_fmt(buf, size, forms[k], a, 1 + tc_rnd(20), b, 1 + tc_rnd(20));
    else if (k == 7)
        gus_fmt(buf, size, forms[k], a, b);
    else if (k == 8)
        gus_strlcpy(buf, "text", size);
    else if (k == 9)
        buf[0] = 0;
    else
        gus_fmt(buf, size, "%u.%u", tc_rnd(100), tc_rnd(4));
}

/* One change, made of whatever. */
static int change(void)
{
    char text[64];
    FmRange r;
    FmCell at;
    CaCol col;
    u16 perm[8], i;

    where(&r, 20, 8);
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    ca_begin(&ed, tc_doc);
    switch (tc_rnd(26)) {
    case 0:
        ca_shift(&ed, r.sheet, 0, 0, r.r0, (u16)(1 + tc_rnd(3)));
        break;
    case 1:
        ca_shift(&ed, r.sheet, 0, 1, r.r0, (u16)(1 + tc_rnd(3)));
        break;
    case 2:
        ca_shift(&ed, r.sheet, 1, 0, r.c0, 1);
        break;
    case 3:
        ca_shift(&ed, r.sheet, 1, 1, r.c0, 1);
        break;
    case 4:
        at.row = tc_rnd(20);
        at.col = (u8)tc_rnd(8);
        if (tc_rnd(3) == 0)
            at.sheet = tc_b->order[tc_rnd(tc_b->nsheets)];
        ca_move(&ed, &r, &at);
        moved = 1;
        break;
    case 5:
        ca_fill(&ed, &r, tc_rnd(2));
        break;
    case 6:
        ca_clear(&ed, &r, 1 + tc_rnd(3));
        break;
    case 7:
        r.r1 = (u16)(r.r0 + 7);
        for (i = 0; i < 8; i++)
            perm[i] = (u16)((i * 3 + 5) % 8);
        ca_permute(&ed, &r, perm, 8);
        break;
    case 8:
        ca_format(&ed, &r, tc_rnd(2) ? "0.00" : NULL, CL_BOLD,
                  (u8)(tc_rnd(2) * CL_BOLD));
        break;
    case 9:
        memset(&col, 0, sizeof col);
        col.width = (u8)tc_rnd(30);
        ca_col(&ed, r.sheet, r.c0, &col);
        break;
    case 10:
        ca_set_name(&ed, 0, "rate", tc_rnd(3) ? &r : NULL);
        break;
    case 11:
    case 12:
    case 13:
    case 14:
    case 15:
    case 16:
        random_rule(&r);
        break;
    default:
        for (i = 1 + tc_rnd(4); i > 0; i--) {
            random_text(text, sizeof text);
            at.row = tc_rnd(20);
            at.col = (u8)tc_rnd(8);
            (void)ca_type(&ed, &at, text, NULL);
        }
        break;
    }
    return ca_end(&ed);
}

#endif
