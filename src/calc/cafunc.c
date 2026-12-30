/* cafunc.c -- SPARK(range, width): a line of numbers as bars of eight
 * heights, in one cell. See ca_rule.h.
 *
 * The value is a text of the characters 1 to 8, and 9 where there is no
 * number, so that it does not depend on the screen: the window shows blocks
 * if the terminal has them (cawin.c), and ca_show() gives plain characters to
 * all others. */
#include "ca_rule.h"

/* The arguments are read twice: phase 0 finds the least, the greatest and how
 * many there are; phase 1 makes the text. s.n[0], s.n[1]: least, greatest;
 * s.n[2]: sum for this character; s.i[0]: cells; s.i[1]: how many have numbers;
 * s.i[2]: characters done; s.i[3]: the cell that is next. The text would be
 * lost when the work is interrupted: until all is there the characters are in
 * s.n[3] to s.n[5], four bits each. */
#define WIDEST 48

static u32 *place(FmCall *c, u16 i)
{
    FmNum *n = &c->s.n[3 + i / 16];

    return i & 8 ? &n->lo : &n->hi;
}

static int width_of(FmCall *c, i32 *w)
{
    int rc = 0;

    *w = 0;
    if (c->argc > 1)
        rc = fm_arg_int(c, 1, w);
    if (rc == 0 && (*w < 0 || *w > WIDEST))
        rc = FME_NUM;
    if (rc == 0)
        *w = GUS_MIN(*w ? *w : WIDEST, c->s.i[0]);
    return rc;
}

static int number(const FmVal *v)
{
    return v->type == FMV_INT || v->type == FMV_NUM;
}

/* 1..8 for x between the least and the greatest. */
static u8 level(FmCall *c, const FmNum *x)
{
    FmNum a, d, seven;
    i32 i = 0;

    if (fm_sub(&d, &c->s.n[1], &c->s.n[0]) != 0 || d.hi == 0 ||
        fm_sub(&a, x, &c->s.n[0]) != 0)
        return 4;
    fm_from_i32(&seven, 7);
    if (fm_mul(&a, &a, &seven) != 0 || fm_div(&a, &a, &d) != 0)
        return 4;
    fm_from_i32(&seven, 2);             /* rounded */
    if (fm_div(&d, &fm_one, &seven) == 0)
        (void)fm_add(&a, &a, &d);
    (void)fm_to_i32(&a, &i);
    return (u8)(1 + GUS_MIN(GUS_MAX(i, 0), 7));
}

static int spark(FmCall *c)
{
    FmRange r;
    FmCell at;
    FmVal v;
    FmNum x, k;
    i32 w, end;
    u16 across, n;
    u8 i;
    int rc = fm_arg_area(c, 0, &r);

    if (rc != 0)
        return rc;
    across = (u16)(r.c1 - r.c0 + 1);
    c->s.i[0] = (i32)(r.r1 - r.r0 + 1) * across;
    if (c->phase == 0) {
        if (c->argc > 1 && (rc = fm_arg_value(c, 1)) != 0)
            return rc;
        while ((rc = fm_scan(c, 0, 0, &v)) == 0) {
            if (!number(&v))
                continue;
            fm_val_num(&v, &x);
            if (c->s.i[1]++ == 0)
                c->s.n[0] = c->s.n[1] = x;
            else if (fm_cmp(&x, &c->s.n[0]) < 0)
                c->s.n[0] = x;
            else if (fm_cmp(&x, &c->s.n[1]) > 0)
                c->s.n[1] = x;
        }
        if (rc != FM_LAST)
            return rc;
        c->phase = 1;
        c->s.i[1] = 0;
    }
    rc = width_of(c, &w);
    if (rc != 0)
        return rc;
    at.sheet = r.sheet;
    for (; c->s.i[2] < w; c->s.i[2]++) {
        end = (c->s.i[2] + 1) * c->s.i[0] / w;
        for (; c->s.i[3] < end; c->s.i[3]++) {
            at.row = (u16)(r.r0 + c->s.i[3] / across);
            at.col = (u8)(r.c0 + c->s.i[3] % across);
            rc = fm_fetch(c, &at, &v);
            if (rc != 0)
                return rc;
            if (!number(&v))
                continue;
            fm_val_num(&v, &x);
            rc = fm_add(&c->s.n[2], &c->s.n[2], &x);
            if (rc != 0)
                return rc;
            c->s.i[1]++;
        }
        i = CA_SPARK_NONE;
        if (c->s.i[1] > 0) {            /* the mean of what is in it */
            fm_from_i32(&k, c->s.i[1]);
            if (c->s.i[1] > 1)
                (void)fm_div(&c->s.n[2], &c->s.n[2], &k);
            i = level(c, &c->s.n[2]);
        }
        *place(c, (u16)c->s.i[2]) |= (u32)i << (c->s.i[2] % 8 * 4);
        c->s.i[1] = 0;
        fm_from_i32(&c->s.n[2], 0);
    }
    for (n = 0; n < (u16)w; n++)
        c->text[n] = (char)(*place(c, n) >> (n % 8 * 4) & 15);
    return fm_ret_text(c, n);
}

void ca_func_add(void)
{
    static const FmFuncDef defs[1] = {
        { "SPARK", 1, 2, FMF_AREA, 0, spark }
    };
    static u8 done;

    if (!done)
        (void)fm_func_add(defs, 1);
    done = 1;
}

void ca_spark_plain(char *s, u16 n)
{
    static const char marks[] = "_.-:=+*# ";

    for (; n > 0; n--, s++)
        if (*s >= 1 && *s <= CA_SPARK_NONE)
            *s = marks[*s - 1];
}
