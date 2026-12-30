/* chdraw.c -- the steps of a drawing, and what cells and print share. */
#include "ch_int.h"
#include "guscore.h"
#include <string.h>

/* ================= angles ================= */

/* 16384 * sine of 0, 1/128 ... 32/128 of a circle. */
static const i16 sines[33] = {
    0, 804, 1606, 2404, 3196, 3981, 4756, 5520, 6270, 7005, 7723, 8423,
    9102, 9760, 10394, 11003, 11585, 12140, 12665, 13160, 13623, 14053,
    14449, 14811, 15137, 15426, 15679, 15893, 16069, 16207, 16305, 16364,
    16384
};

i16 ch_sin(u16 angle)
{
    const u16 half = (u16)(angle & 0x7FFF);
    const u16 a = (u16)(half > 0x4000 ? 0x8000U - half : half);
    const int k = a >> 9;
    int v = sines[k];

    if (k < 32)
        v += (int)((i32)(sines[k + 1] - v) * (a & 511) >> 9);
    return (i16)(angle & 0x8000U ? -v : v);
}

u16 ch_angle(i16 x, i16 y)
{
    const i32 ax = x < 0 ? -(i32)x : x, ay = y < 0 ? -(i32)y : y;
    const i32 big = GUS_MAX(ax, ay), small = GUS_MIN(ax, ay);
    u16 t, a;

    if (big == 0)
        return 0;
    /* atan z = z (pi/4 + 0.273 (1 - z)), good to a quarter of a degree. */
    t = (u16)((small << 12) / big);
    a = (u16)(((u32)t * (8192 + ((u32)(2847 * (4096L - t)) >> 12))) >> 12);
    if (ax > ay)                /* from the vertical */
        a = (u16)(0x4000 - a);
    if (y > 0)
        a = (u16)(0x8000U - a);
    return (u16)(x < 0 ? 0U - a : a);
}

/* ================= shared ================= */

u16 ch_share(u32 i, u16 size, u16 n)
{
    const u32 t = i * size;

    /* mostly a division that the 68010 has */
    return (u16)(t < 0x10000UL ? (u16)t / n : t / n);
}

int ch_middle(const ChDraw *w, u16 i)
{
    const u16 n = w->data->points;
    const u32 a = ch_share(i, (u16)w->pw, n);
    const u32 b = ch_share((u32)i + 1, (u16)w->pw, n);

    return (int)(b > a ? (a + b - (w->o == NULL)) / 2 : a);
}

int ch_next_point(ChDraw *w)
{
    if (++w->i < w->data->points)
        return 0;
    w->i = 0;
    w->lastx = -1;
    return ++w->s >= w->series;
}

void ch_series_name(const ChDraw *w, int s, char *buf, u16 size)
{
    *buf = 0;
    w->data->name(w->data->ctx, (u8)s, buf, size);
    if (*buf == 0)
        gus_fmt(buf, size, "%d", s + 1);
}

void ch_wedge_name(const ChDraw *w, int k, char *buf, u16 size)
{
    *buf = 0;
    if (w->wedge[k] == 0xFFFF)
        gus_strlcpy(buf, "...", size);
    else
        w->data->label(w->data->ctx, w->wedge[k], buf, size);
    if (*buf == 0)
        gus_fmt(buf, size, "%u", (unsigned)w->wedge[k] + 1);
}

/* ================= looking at the data ================= */

static void widen(FmNum *lo, FmNum *hi, const FmNum *v, int first)
{
    if (first || fm_cmp(v, lo) < 0)
        *lo = *v;
    if (first || fm_cmp(v, hi) > 0)
        *hi = *v;
}

/* Lowest and highest value; the sum of a pie. */
static int scan(ChDraw *w)
{
    const int scatter = w->d->kind == CH_SCATTER;
    const u8 s = (u8)(scatter && w->s == 0 ? CH_X : w->s - scatter);
    FmNum v;
    int rc = w->data->value(w->data->ctx, s, w->i, &v);

    if (rc < 0)
        return rc;
    if (rc > 0 && w->d->kind == CH_PIE) {
        if (fm_cmp(&v, &fm_zero) > 0) {
            w->any = 1;
            if (fm_add(&w->sum, &w->sum, &v) != 0)
                return GE_RANGE;
        }
    } else if (rc > 0 && s == CH_X) {
        widen(&w->xlo, &w->xhi, &v, !(w->any & 2));
        w->any |= 2;
    } else if (rc > 0) {
        widen(&w->lo, &w->hi, &v, !(w->any & 1));
        w->any |= 1;
    }
    if (++w->i < w->data->points)
        return 0;
    w->i = 0;
    if (++w->s < w->series + scatter)
        return 0;
    w->s = 0;
    return w->any == (scatter ? 3 : 1) ? 1 : GE_NOTFOUND;
}

/* The wedges of a pie: the places where they end, by the sum so far. */
static int shares(ChDraw *w)
{
    FmNum v, t;
    i32 at;
    int k = w->nwedge, rc;

    if (w->i == 0)
        w->lo = fm_zero;
    rc = w->data->value(w->data->ctx, 0, w->i, &v);
    if (rc < 0)
        return rc;
    if (rc > 0 && fm_cmp(&v, &fm_zero) > 0) {
        if (k == CH_WEDGES) {
            w->wedge[--k] = 0xFFFF;
            if (fm_add(&w->hi, &w->hi, &v) != 0)
                return GE_RANGE;
        } else {
            w->wedge[k] = w->i;
            w->hi = v;
            w->nwedge++;
        }
        if (fm_add(&w->lo, &w->lo, &v) != 0)
            return GE_RANGE;
        fm_from_i32(&t, 65535L);
        if (fm_div(&v, &w->lo, &w->sum) != 0 || fm_mul(&v, &v, &t) != 0 ||
            ch_round(&v, &at) != 0)
            return GE_RANGE;
        w->edge[k] = (u16)GUS_MIN(at, 65535L);
        fm_from_i32(&t, 100);
        if (fm_div(&v, &w->hi, &w->sum) != 0 || fm_mul(&v, &v, &t) != 0 ||
            ch_round(&v, &at) != 0)
            return GE_RANGE;
        w->pct[k] = (u8)GUS_MIN(at, 100L);
    }
    if (++w->i < w->data->points)
        return 0;
    w->i = 0;
    w->edge[w->nwedge - 1] = 65535U;
    return 1;
}

/* ================= steps ================= */

static void begin(ChDraw *w, const ChDesc *d, const ChData *data)
{
    memset(w, 0, sizeof *w);
    w->d = d;
    w->data = data;
    w->series = (u8)(d->kind == CH_PIE ? 1 : GUS_MIN(data->series, CH_SERIES));
    w->sum = fm_zero;
    w->lastx = -1;
}

void ch_cells_begin(ChDraw *w, const ChDesc *d, const ChData *data,
                    const ChCanvas *c)
{
    const u16 n = (u16)((u16)c->cols * (u16)c->rows);

    begin(w, d, data);
    w->c = *c;
    memset(c->ch, ' ', n);
    memset(c->look, CH_L_TEXT, n);
}

void ch_print_begin(ChDraw *w, const ChDesc *d, const ChData *data, PrOut *o,
                    PrLen x, PrLen y, PrLen width, PrLen height)
{
    begin(w, d, data);
    w->o = o;
    w->left = x / 100;
    w->top = y / 100;
    w->width = width / 100;
    w->height = height / 100;
}

/* One value or line. Returns 1 while there is more. */
static int one(ChDraw *w)
{
    int rc;

    switch (w->phase) {
    case CP_SCAN:
        rc = w->data->points == 0 || w->series == 0 ? GE_NOTFOUND : scan(w);
        break;
    case CP_SHARES:
        rc = w->d->kind == CH_PIE ? shares(w) : 1;
        break;
    case CP_DONE:
        return 0;
    default:
        rc = w->o != NULL ? ch_print_phase(w) : ch_cells_phase(w);
        break;
    }
    if (rc < 0)
        return rc;
    if (rc > 0) {
        w->phase++;
        w->i = 0;
        w->s = 0;
        w->lastx = -1;
    }
    return w->phase != CP_DONE;
}

int ch_step(ChDraw *w, u16 work)
{
    int rc = 1;
    u16 cost;

    for (; rc == 1 && work > 0; work = (u16)(work - GUS_MIN(work, cost))) {
        /* An axis and a row of a pie are much work. */
        cost = (u16)(w->phase == CP_SCAN ? 1
                     : w->phase == CP_LAYOUT ? (w->i == 0 ? 18 : 2)
                     : w->phase == CP_SHARES ? 5
                     : w->phase != CP_PLOT ? 2
                     : w->d->kind == CH_PIE ? 9
                     : w->d->kind == CH_SCATTER ? 6
                     : w->d->kind == CH_LINES ? 4 : 3);
        rc = one(w);
    }
    return rc;
}
