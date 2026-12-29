/* chaxis.c -- the scale of an axis. Steps are 1, 2 or 5 times a power of
 * ten, and ticks are whole multiples of the step.
 *
 * Every comparison and every rounding has the same small bias: a value
 * that is a hair below a limit counts as on it. Values that differ in the
 * last digits therefore choose the same scale and the same place. */
#include "ch_int.h"
#include "guscore.h"
#include <string.h>

static const FmNum half = { 0x3FE00002UL, 0 };          /* 1/2 + 2^-20 */
static const FmNum bias = { 0x3EB00000UL, 0 };          /* 2^-20 */
static const FmNum more = { 0x3FF00001UL, 0 };          /* 1 + 2^-20 */
static const FmNum tiny = { 0x3D700000UL, 0 };          /* 2^-40 */

static int whole_below(const FmNum *n, const FmNum *add, i32 *v)
{
    FmNum t;
    int rc;

    if (fm_add(&t, n, add) != 0)
        return FME_NUM;
    rc = fm_to_i32(&t, v);
    if (rc == FM_CUT && (t.hi & 0x80000000UL))
        --*v;
    return rc == FME_NUM ? rc : 0;
}

int ch_floor(const FmNum *n, i32 *v)
{
    return whole_below(n, &bias, v);
}

int ch_round(const FmNum *n, i32 *v)
{
    return whole_below(n, &half, v);
}

static int ch_ceil(const FmNum *n, i32 *v)
{
    FmNum t;
    int rc;

    fm_neg(&t, n);
    rc = ch_floor(&t, v);
    *v = -*v;
    return rc;
}

/* ---- steps ---- */

typedef struct Step {
    int m, k;                   /* m * 10^k */
} Step;

static int step_num(const Step *s, FmNum *n)
{
    char buf[16];
    u16 len = gus_fmt(buf, sizeof buf, "%de%d", s->m, s->k);

    return fm_num_parse(buf, len, n) == (int)len ? 0 : FME_NUM;
}

static void step_next(Step *s)
{
    if (s->m == 5) {
        s->m = 1;
        s->k++;
    } else {
        s->m = s->m == 1 ? 2 : 5;
    }
}

/* The first step not below raw. */
static int step_for(Step *s, const FmNum *raw, FmNum *n)
{
    const int e = (int)((raw->hi >> 20) & 0x7FF) - 1023;
    FmNum t;
    int rc;

    s->m = 1;
    s->k = (int)((i32)e * 301 / 1000) - 2;
    s->k = GUS_MAX(s->k, -300);
    for (;;) {
        rc = step_num(s, n);
        if (rc != 0 || fm_mul(&t, n, &more) != 0)
            return FME_NUM;
        if (fm_cmp(&t, raw) >= 0)
            return 0;
        step_next(s);
    }
}

/* ---- the axis ---- */

static int sign(const FmNum *n)
{
    return fm_cmp(n, &fm_zero);
}

/* Whether lo < hi, and not only in the last digits. */
static int apart(const FmNum *lo, const FmNum *hi)
{
    FmNum d, e;

    if (fm_cmp(lo, hi) >= 0)
        return 0;
    if (fm_sub(&d, hi, lo) != 0 || fm_mul(&e, hi, &tiny) != 0)
        return 1;
    e.hi &= 0x7FFFFFFFUL;
    return fm_cmp(&d, &e) > 0;
}

/* Moves one end so that there is a distance between them. */
static void spread(FmNum *lo, FmNum *hi, u8 flags)
{
    FmNum d = fm_one;

    if (apart(lo, hi))
        return;
    if (!(flags & (CH_F_MIN | CH_F_MAX))) {
        if (sign(lo) > 0)
            *lo = fm_zero;
        else if (sign(hi) < 0)
            *hi = fm_zero;
        else
            *hi = fm_one;
        return;
    }
    if (flags & CH_F_MIN) {
        if (sign(lo) != 0) {
            d = *lo;
            d.hi &= 0x7FFFFFFFUL;
        }
        if (fm_add(hi, lo, &d) != 0)
            *hi = *lo;
    } else {
        if (sign(hi) != 0) {
            d = *hi;
            d.hi &= 0x7FFFFFFFUL;
        }
        if (fm_sub(lo, hi, &d) != 0)
            *lo = *hi;
    }
}

/* Whether 0 is near a range that begins at lo > 0: a sixth of hi or less
 * would be empty otherwise. */
static int near_zero(const FmNum *lo, const FmNum *hi)
{
    FmNum d, six;

    fm_from_i32(&six, 6);
    return fm_sub(&d, hi, lo) == 0 && fm_mul(&d, &d, &six) == 0 &&
        fm_mul(&d, &d, &more) == 0 && fm_cmp(&d, hi) >= 0;
}

static int multiple(FmNum *r, i32 n, const FmNum *step)
{
    FmNum t;

    fm_from_i32(&t, n);
    return fm_mul(r, &t, step);
}

/* The ticks and ends for a step. Returns the number of steps, or a negative
 * number if it is too small for the numbers. */
static i32 with_step(ChAxis *a, const FmNum *lo, const FmNum *hi, u8 flags)
{
    FmNum q;
    i32 last;

    if (fm_div(&q, lo, &a->step) != 0)
        return -1;
    if ((flags & CH_F_MIN ? ch_ceil(&q, &a->first)
                          : ch_floor(&q, &a->first)) != 0)
        return -1;
    if (fm_div(&q, hi, &a->step) != 0)
        return -1;
    if ((flags & CH_F_MAX ? ch_floor(&q, &last) : ch_ceil(&q, &last)) != 0)
        return -1;
    if (a->first < -1000000000L || last > 1000000000L)
        return -1;
    a->min = *lo;
    a->max = *hi;
    if ((!(flags & CH_F_MIN) && multiple(&a->min, a->first, &a->step) != 0) ||
        (!(flags & CH_F_MAX) && multiple(&a->max, last, &a->step) != 0))
        return -1;
    last -= a->first;
    a->count = (i16)(last < 0 ? 0 : last > 1000 ? 1000 : last + 1);
    return GUS_MAX(last, 0L);
}

int ch_axis(ChAxis *a, const FmNum *lo0, const FmNum *hi0, const ChDesc *d,
            int zero, int most, i32 size)
{
    FmNum lo = *lo0, hi = *hi0, span, raw, t;
    u8 flags = (u8)(d != NULL ? d->flags : 0);
    i32 n = -1;
    Step s;

    most = GUS_MAX(most, 1);
    a->size = size;
    if ((flags & CH_F_MIN) && (flags & CH_F_MAX) &&
        fm_cmp(&d->min, &d->max) >= 0)
        flags &= (u8)~(CH_F_MIN | CH_F_MAX);
    if (flags & CH_F_MIN)
        lo = d->min;
    else if (sign(&lo) > 0 && (zero == CH_ZERO_IN || near_zero(&lo, &hi)))
        lo = fm_zero;
    if (flags & CH_F_MAX) {
        hi = d->max;
    } else if (sign(&hi) < 0) {
        fm_neg(&raw, &hi);
        fm_neg(&t, &lo);
        if (zero == CH_ZERO_IN || near_zero(&raw, &t))
            hi = fm_zero;
    }
    spread(&lo, &hi, flags);
    if (fm_sub(&span, &hi, &lo) != 0 || sign(&span) <= 0)
        return GE_RANGE;
    if (flags & CH_F_STEP) {
        a->step = d->step;
        a->places = -1;
        n = with_step(a, &lo, &hi, flags);
    }
    if (n < 0 || n > 2 * (i32)most) {
        fm_from_i32(&t, most);
        if (fm_div(&raw, &span, &t) != 0 || sign(&raw) <= 0 ||
            step_for(&s, &raw, &a->step) != 0)
            return GE_RANGE;
        while ((n = with_step(a, &lo, &hi, flags)) < 0 || n > most) {
            step_next(&s);
            if (step_num(&s, &a->step) != 0)
                return GE_RANGE;
        }
        a->places = (i16)(s.k < 0 ? -s.k : 0);
    }
    fm_from_i32(&t, size);
    if (fm_sub(&span, &a->max, &a->min) != 0 || sign(&span) <= 0 ||
        fm_div(&a->per, &t, &span) != 0)
        return GE_RANGE;
    return GE_OK;
}

int ch_axis_in(const ChAxis *a, const FmNum *v)
{
    FmNum d;
    i32 at;

    if (fm_cmp(v, &a->min) >= 0 && fm_cmp(v, &a->max) <= 0)
        return 1;
    /* A hair outside is inside. */
    return fm_sub(&d, v, &a->min) == 0 && fm_mul(&d, &d, &a->per) == 0 &&
        ch_floor(&d, &at) == 0 && at >= 0 &&
        fm_sub(&d, &a->max, v) == 0 && fm_mul(&d, &d, &a->per) == 0 &&
        ch_floor(&d, &at) == 0 && at >= 0;
}

i32 ch_axis_at(const ChAxis *a, const FmNum *v)
{
    FmNum d;
    i32 at;

    if (fm_cmp(v, &a->min) <= 0)
        return 0;
    if (fm_cmp(v, &a->max) >= 0)
        return a->size;
    if (fm_sub(&d, v, &a->min) != 0 || fm_mul(&d, &d, &a->per) != 0 ||
        ch_round(&d, &at) != 0)
        return a->size;
    return GUS_MIN(at, a->size);
}

u16 ch_tick(const ChAxis *a, int n, const char *fmt, i32 *at, char *buf,
            u16 size)
{
    char code[16];
    FmNum v;
    FmVal val;

    if (multiple(&v, a->first + n, &a->step) != 0)
        v = a->max;
    if (at != NULL)
        *at = ch_axis_at(a, &v);
    if (*fmt == 0 && a->places > 0 && a->places <= 9) {
        strcpy(code, "0.000000000");
        code[2 + a->places] = 0;
        fmt = code;
    }
    fm_val_set(&val, &v);
    return fm_format(&val, fmt, 0, buf, size, NULL);
}
