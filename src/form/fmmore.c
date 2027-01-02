/* fmmore.c -- the second table of functions.
 *
 * On DOS it lies in the code segment of its overlay, where it takes nothing of
 * the memory that is always in use: so it is read by index, only here, and a
 * definition is copied out for whoever wants it. */
#include "form_int.h"
#include "fmwhat.h"

#ifdef GUS_DOS
#define MORE_CODE __based(__segname("_CODE"))
#else
#define MORE_CODE
#endif

#define A FMF_AREA
#define E FMF_ERRORS

/* Which function of C it is. */
enum { F_ARR, F_DAY, F_FUND, F_MANY, F_MORE, F_PAIR, F_SELECT, F_SUB };

typedef struct More {
    char name[12];
    u8 min, max, flags, what, fn;
} More;

/* In alphabetical order. The place of a function is its number, which is in files and
 * goes to other machines. So GUS-Lite, the edition for DOS, has the same rows, but
 * only SUBTOTAL of the functions: it reads, shows, copies and saves the others, and
 * they give #LITE!. fm_code_version() is the same in both. SPARK is a function of
 * Calc (cafunc.c), which adds it to this table: there it has the same number.
 *
 * Not in tools/mk/ovl.hot: the table and what reads it stay in one module. */
static const More MORE_CODE more[] = {
    { "ACOSH", 1, 1, 0, N_ACOSH, F_MORE },
    { "ADDRESS", 2, 5, 0, N_ADDRESS, F_MORE },
    { "ASINH", 1, 1, 0, N_ASINH, F_MORE },
    { "ATANH", 1, 1, 0, N_ATANH, F_MORE },
    { "AVEDEV", 1, 30, A, G_AVEDEV, F_MANY },
    { "AVERAGEIFS", 3, 29, A, G_AVERAGEIFS, F_MANY },
    { "BIN2DEC", 1, 1, 0, N_BIN2DEC, F_MORE },
    { "CLEAN", 1, 1, 0, N_CLEAN, F_MORE },
    { "COMBIN", 2, 2, 0, N_COMBIN, F_MORE },
    { "CORREL", 2, 2, A, J_CORREL, F_PAIR },
    { "COSH", 1, 1, 0, N_COSH, F_MORE },
    { "COUNTIFS", 2, 30, A, G_COUNTIFS, F_MANY },
    { "COVAR", 2, 2, A, J_COVAR, F_PAIR },
    { "CUMIPMT", 6, 6, 0, V_CUMIPMT, F_FUND },
    { "CUMPRINC", 6, 6, 0, V_CUMPRINC, F_FUND },
    { "DATEDIF", 3, 3, 0, X_DATEDIF, F_DAY },
    { "DAYS360", 2, 3, 0, X_DAYS360, F_DAY },
    { "DB", 4, 5, 0, V_DB, F_FUND },
    { "DEC2BIN", 1, 2, 0, N_DEC2BIN, F_MORE },
    { "DEC2HEX", 1, 2, 0, N_DEC2HEX, F_MORE },
    { "DEVSQ", 1, 30, A, G_DEVSQ, F_MANY },
    { "EFFECT", 2, 2, 0, V_EFFECT, F_FUND },
    { "FIXED", 1, 3, 0, N_FIXED, F_MORE },
    { "FORECAST", 3, 3, A | FMF_ONE0, J_FORECAST, F_PAIR },
    { "FREQUENCY", 2, 2, A | FMF_ARRAY, Z_FREQUENCY, F_ARR },
    { "GCD", 1, 30, A, G_GCD, F_MANY },
    { "GEOMEAN", 1, 30, A, G_GEOMEAN, F_MANY },
    { "HARMEAN", 1, 30, A, G_HARMEAN, F_MANY },
    { "HEX2DEC", 1, 1, 0, N_HEX2DEC, F_MORE },
    { "INDIRECT", 1, 2, FMF_DYNAMIC, N_INDIRECT, F_MORE },
    { "INTERCEPT", 2, 2, A, J_INTERCEPT, F_PAIR },
    { "ISEVEN", 1, 1, 0, N_ISEVEN, F_MORE },
    { "ISNONTEXT", 1, 1, E, N_ISNONTEXT, F_MORE },
    { "ISODD", 1, 1, 0, N_ISODD, F_MORE },
    { "ISOWEEKNUM", 1, 1, 0, X_ISOWEEKNUM, F_DAY },
    { "ISREF", 1, 1, A | E, N_ISREF, F_MORE },
    { "LCM", 1, 30, A, G_LCM, F_MANY },
    { "MDETERM", 1, 1, A | FMF_ARRAY, Z_MDETERM, F_ARR },
    { "MINVERSE", 1, 1, A | FMF_ARRAY, Z_MINVERSE, F_ARR },
    { "MIRR", 3, 3, A, V_MIRR, F_FUND },
    { "MMULT", 2, 2, A | FMF_ARRAY, Z_MMULT, F_ARR },
    { "MODE", 1, 30, A, G_MODE, F_MANY },
    { "MROUND", 2, 2, 0, N_MROUND, F_MORE },
    { "NETWORKDAYS", 2, 3, A, X_NETWORKDAYS, F_DAY },
    { "NOMINAL", 2, 2, 0, V_NOMINAL, F_FUND },
    { "OFFSET", 3, 5, A | FMF_DYNAMIC, N_OFFSET, F_MORE },
    { "PERCENTILE", 2, 2, A | FMF_ONE1, O_PERCENTILE, F_SELECT },
    { "PERCENTRANK", 2, 3, A | FMF_ONE1, G_PERCENTRANK, F_MANY },
    { "PERMUT", 2, 2, 0, N_PERMUT, F_MORE },
    { "QUARTILE", 2, 2, A | FMF_ONE1, O_QUARTILE, F_SELECT },
    { "RAND", 0, 0, FMF_VOLATILE, N_RAND, F_MORE },
    { "RANDBETWEEN", 2, 2, FMF_VOLATILE, N_RANDBETWEEN, F_MORE },
    { "RSQ", 2, 2, A, J_RSQ, F_PAIR },
    { "SINH", 1, 1, 0, N_SINH, F_MORE },
    { "SLOPE", 2, 2, A, J_SLOPE, F_PAIR },
    { "SUBTOTAL", 2, 30, A, 0, F_SUB },
    { "SUMIFS", 3, 29, A, G_SUMIFS, F_MANY },
    { "TANH", 1, 1, 0, N_TANH, F_MORE },
    { "TEXTJOIN", 3, 30, A, G_TEXTJOIN, F_MANY },
    { "TRANSPOSE", 1, 1, A | FMF_ARRAY, Z_TRANSPOSE, F_ARR },
    { "TYPE", 1, 1, A | E, N_TYPE, F_MORE },
    { "WEEKNUM", 1, 2, 0, X_WEEKNUM, F_DAY },
    { "WORKDAY", 2, 3, A, X_WORKDAY, F_DAY },
    { "YEARFRAC", 2, 3, 0, X_YEARFRAC, F_DAY },
#ifndef GUS_FULL
    { "SPARK", 1, 2, A, 0, F_MORE }     /* out of order: fm_more_find */
#endif
};

int fm_more_count(void)
{
    return (int)GUS_COUNT(more);
}

static int compare(int i, const char *name, u16 len)
{
    u16 k;
    int c = 0;

    for (k = 0; k <= len && c == 0; k++)
        c = (u8)more[i].name[k] - (k < len ? gus_toupper((u8)name[k]) : 0);
    return c;
}

int fm_more_find(const char *name, u16 len)
{
    int lo = 0, hi = (int)GUS_COUNT(more) - 1, mid, c;

    if (len >= sizeof more[0].name)
        return -1;
#ifndef GUS_FULL
    if (compare(hi, name, len) == 0)
        return hi;
    hi--;
#endif
    while (lo <= hi) {
        mid = (lo + hi) / 2;
        c = compare(mid, name, len);
        if (c == 0)
            return mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

const FmFuncDef *fm_more_def(u8 id)
{
    static FmFuncDef held[MORE_KEPT];
    static char names[MORE_KEPT][sizeof more[0].name];
    static u8 of[MORE_KEPT], last;      /* id + 1 */
    FmFuncDef *d;
    u8 i;

    for (i = 0; i < MORE_KEPT; i++)
        if (of[i] == id + 1)
            return &held[i];
    last = (u8)((last + 1) % MORE_KEPT);
    of[last] = (u8)(id + 1);
    d = &held[last];
    for (i = 0; i < sizeof names[0]; i++)
        names[last][i] = more[id].name[i];
    d->name = names[last];
    d->min = more[id].min;
    d->max = more[id].max;
    d->flags = more[id].flags;
    d->what = more[id].what;
    switch (more[id].fn) {
#ifdef GUS_FULL
    case F_ARR: d->fn = ff_arr; break;
    case F_DAY: d->fn = ff_day; break;
    case F_FUND: d->fn = ff_fund; break;
    case F_MANY: d->fn = ff_many; break;
    case F_PAIR: d->fn = ff_pair; break;
    case F_SELECT: d->fn = ff_select; break;
    case F_MORE: d->fn = ff_more; break;
    default: d->fn = ff_sub; break;
#else
    case F_SUB: d->fn = ff_sub; break;
    default: d->fn = NULL; break;
#endif
    }
    return d;
}

/* ---- what this edition has not ---- */

int fm_func_lacks(const char *name, u16 len)
{
#ifdef GUS_FULL
    (void)name;
    (void)len;
    return 0;
#else
    /* Only this table: the helper asks at each key. */
    const int i = fm_more_find(name, len);

    return i >= 0 && more[i].fn != F_SUB;
#endif
}

const char *fm_code_lacks(const u8 *code, u16 len)
{
    const FmFuncDef *d;
    const u8 *p;

    for (p = code; p < code + len; p += fm_op_len(p))
        if (*p == OP_FUNC && p[1] != FN_IF) {
            d = fm_func_def(p[1]);
            if (d->fn == NULL)
                return d->name;
        }
    return NULL;
}
