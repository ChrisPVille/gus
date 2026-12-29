/* fmcard.c -- what a card can do beyond single operations: running sums, which
 * give the same bits as fm_add, and the elementary functions, which do not
 * and are used only if the host asked for them. */
#include "form_int.h"
#include "fmwhat.h"

#define EXPO(hi) ((i16)((u16)((hi) >> 16) >> 4 & 0x7FF))

/* Whether a number may go into a sum on the card. Its registers have a wider
 * range than a double, so a sum there would not notice an overflow, nor that
 * a result is too small for a double. Neither can happen with numbers from
 * 2^-959 to 2^961: 2^60 of them do not overflow, and a sum that is not 0
 * cannot be smaller than the last place of the smallest. */
#define MILD(hi) ((u16)(((u16)((hi) >> 16) & 0x7FFF) - 0x0400) < 0x7800)

int fm_sum_add(FmNum *s, const FmNum *a, u8 *held)
{
    if (fm_unit && MILD(a->hi)) {
        if (!*held) {
            if (s->hi != 0 && !MILD(s->hi))
                return fm_add(s, s, a);
            fm_unit->sum_set(s);
            *held = 1;
        }
        fm_unit->sum_add(a);
        return 0;
    }
    if (a->hi == 0)
        return 0;
    fm_sum_end(s, held);
    return fm_add(s, s, a);
}

void fm_sum_end(FmNum *s, u8 *held)
{
    if (*held)
        fm_unit->sum_get(s);
    *held = 0;
}

int fm_card_func(int what, FmNum *r, const FmNum *a)
{
    int f;

    if (!fm_unit || !fm_unit->func)
        return FM_NOCARD;
    switch (what) {
    case M_SIN: f = FM_SIN; break;
    case M_COS: f = FM_COS; break;
    case M_TAN: f = FM_TAN; break;
    case M_ATAN: f = FM_ATAN; break;
    case M_EXP: f = FM_EXP; break;
    case M_LN: f = FM_LN; break;
    case M_LOG10: f = FM_LOG10; break;
    case M_ASIN: f = FM_ASIN; break;
    case M_ACOS: f = FM_ACOS; break;
    default: return FM_NOCARD;
    }
    if (f == FM_LN || f == FM_LOG10) {
        if (a->hi == 0 || a->hi >> 31)
            return FM_NOCARD;           /* the usual way finds the error */
    } else if (f == FM_ASIN || f == FM_ACOS) {
        if (EXPO(a->hi) >= 1023)        /* 1 has its place there, too */
            return FM_NOCARD;
    } else if (f <= FM_TAN && EXPO(a->hi) >= 1023 + 27) {
        return FM_NOCARD;
    }
    fm_unit->func[f](r, a);
    return fm_unit_result(r);
}

int fm_card_power(FmNum *r, const FmNum *x, const FmNum *y)
{
    i32 v;

    if (!fm_unit || !fm_unit->power || x->hi == 0 || x->hi >> 31)
        return FM_NOCARD;
    /* what fx_pow does by multiplication is exact where it can be */
    if (fm_to_i32(y, &v) == FM_EXACT && v < 65536L && v > -65536L &&
        ((v <= FM_POWI && v >= -FM_POWI) || ((x->hi & 0xFFFFFUL) == 0 && x->lo == 0)))
        return FM_NOCARD;
    fm_unit->power(r, x, y);
    return fm_unit_result(r);
}
