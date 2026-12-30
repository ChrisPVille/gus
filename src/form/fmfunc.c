/* fmfunc.c -- the table of functions and those that need no arithmetic. */
#include "form_int.h"
#include "fmwhat.h"

#define A FMF_AREA
#define E FMF_ERRORS

/* In alphabetical order: it is searched by halves. */
static const FmFuncDef builtin[] = {
    { "ABS", 1, 1, 0, M_ABS, ff_math },
    { "ACOS", 1, 1, 0, M_ACOS, ff_math },
    { "AND", 1, 30, A, L_AND, ff_logic },
    { "ASIN", 1, 1, 0, M_ASIN, ff_math },
    { "ATAN", 1, 1, 0, M_ATAN, ff_math },
    { "ATAN2", 2, 2, 0, M_ATAN2, ff_math },
    { "AVERAGE", 1, 30, A, S_AVERAGE, ff_stat },
    { "AVERAGEIF", 2, 3, A | FMF_ONE1, C_AVERAGEIF, ff_cond },
    { "CEILING", 2, 2, 0, R_CEILING, ff_round },
    { "CHAR", 1, 1, 0, T_CHAR, ff_text },
    { "CHOOSE", 2, 30, A | E | FMF_ONE0, F_CHOOSE, ff_flow },
    { "CODE", 1, 1, 0, T_CODE, ff_text },
    { "COLUMN", 0, 1, A, P_COLUMN, ff_place },
    { "COLUMNS", 1, 1, A, P_COLUMNS, ff_place },
    { "CONCATENATE", 1, 30, 0, T_CONCATENATE, ff_text },
    { "COS", 1, 1, 0, M_COS, ff_math },
    { "COUNT", 1, 30, A | E, S_COUNT, ff_stat },
    { "COUNTA", 1, 30, A | E, S_COUNTA, ff_stat },
    { "COUNTBLANK", 1, 1, A, C_COUNTBLANK, ff_cond },
    { "COUNTIF", 2, 2, A | FMF_ONE1, C_COUNTIF, ff_cond },
    { "DATE", 3, 3, 0, D_DATE, ff_date },
    { "DATEVALUE", 1, 1, 0, D_DATEVALUE, ff_date },
    { "DAY", 1, 1, 0, D_DAY, ff_date },
    { "DAYS", 2, 2, 0, D_DAYS, ff_date },
    { "DDB", 4, 5, 0, Y_DDB, ff_money },
    { "DEGREES", 1, 1, 0, M_DEGREES, ff_math },
    { "EDATE", 2, 2, 0, D_EDATE, ff_date },
    { "EOMONTH", 2, 2, 0, D_EOMONTH, ff_date },
    { "EVEN", 1, 1, 0, R_EVEN, ff_round },
    { "EXACT", 2, 2, 0, T_EXACT, ff_text },
    { "EXP", 1, 1, 0, M_EXP, ff_math },
    { "FACT", 1, 1, 0, M_FACT, ff_math },
    { "FALSE", 0, 0, 0, L_FALSE, ff_info },
    { "FIND", 2, 3, 0, T_FIND, ff_text },
    { "FLOOR", 2, 2, 0, R_FLOOR, ff_round },
    { "FV", 3, 5, 0, Y_FV, ff_money },
    { "HLOOKUP", 3, 4, A | FMF_ONE0, K_HLOOKUP, ff_look },
    { "HOUR", 1, 1, 0, D_HOUR, ff_date },
    { "IFERROR", 2, 2, E, F_IFERROR, ff_flow },
    { "IFNA", 2, 2, E, F_IFNA, ff_flow },
    { "INDEX", 2, 3, A | FMF_ONE1 | FMF_ONE2, K_INDEX, ff_look },
    { "INT", 1, 1, 0, R_INT, ff_round },
    { "IPMT", 4, 6, 0, Y_IPMT, ff_money },
    { "IRR", 1, 2, A, Y_IRR, ff_money },
    { "ISBLANK", 1, 1, E, I_BLANK, ff_info },
    { "ISERR", 1, 1, E, I_ERR, ff_info },
    { "ISERROR", 1, 1, E, I_ERROR, ff_info },
    { "ISLOGICAL", 1, 1, E, I_LOGICAL, ff_info },
    { "ISNA", 1, 1, E, I_NA, ff_info },
    { "ISNUMBER", 1, 1, E, I_NUMBER, ff_info },
    { "ISTEXT", 1, 1, E, I_TEXT, ff_info },
    { "LARGE", 2, 2, A | FMF_ONE1, O_LARGE, ff_select },
    { "LEFT", 1, 2, 0, T_LEFT, ff_text },
    { "LEN", 1, 1, 0, T_LEN, ff_text },
    { "LN", 1, 1, 0, M_LN, ff_math },
    { "LOG", 1, 2, 0, M_LOG, ff_math },
    { "LOG10", 1, 1, 0, M_LOG10, ff_math },
    { "LOOKUP", 2, 3, A | FMF_ONE0, K_LOOKUP, ff_look },
    { "LOWER", 1, 1, 0, T_LOWER, ff_text },
    { "MATCH", 2, 3, A | FMF_ONE0, K_MATCH, ff_look },
    { "MAX", 1, 30, A, S_MAX, ff_stat },
    { "MEDIAN", 1, 1, A, O_MEDIAN, ff_select },
    { "MID", 3, 3, 0, T_MID, ff_text },
    { "MIN", 1, 30, A, S_MIN, ff_stat },
    { "MINUTE", 1, 1, 0, D_MINUTE, ff_date },
    { "MOD", 2, 2, 0, R_MOD, ff_round },
    { "MONTH", 1, 1, 0, D_MONTH, ff_date },
    { "N", 1, 1, 0, I_N, ff_info },
    { "NA", 0, 0, 0, L_NA, ff_info },
    { "NOT", 1, 1, 0, L_NOT, ff_info },
    { "NOW", 0, 0, FMF_VOLATILE, D_NOW, ff_date },
    { "NPER", 3, 5, 0, Y_NPER, ff_money },
    { "NPV", 2, 30, A, Y_NPV, ff_money },
    { "ODD", 1, 1, 0, R_ODD, ff_round },
    { "OR", 1, 30, A, L_OR, ff_logic },
    { "PI", 0, 0, 0, M_PI, ff_math },
    { "PMT", 3, 5, 0, Y_PMT, ff_money },
    { "POWER", 2, 2, 0, M_POWER, ff_math },
    { "PPMT", 4, 6, 0, Y_PPMT, ff_money },
    { "PRODUCT", 1, 30, A, S_PRODUCT, ff_stat },
    { "PROPER", 1, 1, 0, T_PROPER, ff_text },
    { "PV", 3, 5, 0, Y_PV, ff_money },
    { "QUOTIENT", 2, 2, 0, R_QUOTIENT, ff_round },
    { "RADIANS", 1, 1, 0, M_RADIANS, ff_math },
    { "RANK", 2, 3, A | FMF_ONE0, C_RANK, ff_cond },
    { "RATE", 3, 6, 0, Y_RATE, ff_money },
    { "REPLACE", 4, 4, 0, T_REPLACE, ff_edit },
    { "REPT", 2, 2, 0, T_REPT, ff_edit },
    { "RIGHT", 1, 2, 0, T_RIGHT, ff_text },
    { "ROUND", 2, 2, 0, R_ROUND, ff_round },
    { "ROUNDDOWN", 2, 2, 0, R_ROUNDDOWN, ff_round },
    { "ROUNDUP", 2, 2, 0, R_ROUNDUP, ff_round },
    { "ROW", 0, 1, A, P_ROW, ff_place },
    { "ROWS", 1, 1, A, P_ROWS, ff_place },
    { "SEARCH", 2, 3, 0, T_SEARCH, ff_text },
    { "SECOND", 1, 1, 0, D_SECOND, ff_date },
    { "SIGN", 1, 1, 0, M_SIGN, ff_math },
    { "SIN", 1, 1, 0, M_SIN, ff_math },
    { "SLN", 3, 3, 0, Y_SLN, ff_money },
    { "SMALL", 2, 2, A | FMF_ONE1, O_SMALL, ff_select },
    { "SQRT", 1, 1, 0, M_SQRT, ff_math },
    { "STDEV", 1, 30, A, S_STDEV, ff_stat },
    { "STDEVP", 1, 30, A, S_STDEVP, ff_stat },
    { "SUBSTITUTE", 3, 4, 0, T_SUBSTITUTE, ff_edit },
    { "SUM", 1, 30, A, S_SUM, ff_stat },
    { "SUMIF", 2, 3, A | FMF_ONE1, C_SUMIF, ff_cond },
    { "SUMPRODUCT", 1, 30, A | FMF_ARRAY, 0, ff_product },
    { "SUMSQ", 1, 30, A, S_SUMSQ, ff_stat },
    { "SYD", 4, 4, 0, Y_SYD, ff_money },
    { "T", 1, 1, 0, I_T, ff_info },
    { "TAN", 1, 1, 0, M_TAN, ff_math },
    { "TEXT", 2, 2, 0, T_TEXT, ff_edit },
    { "TIME", 3, 3, 0, D_TIME, ff_date },
    { "TIMEVALUE", 1, 1, 0, D_TIMEVALUE, ff_date },
    { "TODAY", 0, 0, FMF_VOLATILE, D_TODAY, ff_date },
    { "TRIM", 1, 1, 0, T_TRIM, ff_text },
    { "TRUE", 0, 0, 0, L_TRUE, ff_info },
    { "TRUNC", 1, 2, 0, R_TRUNC, ff_round },
    { "UPPER", 1, 1, 0, T_UPPER, ff_text },
    { "VALUE", 1, 1, 0, T_VALUE, ff_edit },
    { "VAR", 1, 30, A, S_VAR, ff_stat },
    { "VARP", 1, 30, A, S_VARP, ff_stat },
    { "VLOOKUP", 3, 4, A | FMF_ONE0, K_VLOOKUP, ff_look },
    { "WEEKDAY", 1, 2, 0, D_WEEKDAY, ff_date },
    { "XOR", 1, 30, A, L_XOR, ff_logic },
    { "YEAR", 1, 1, 0, D_YEAR, ff_date }
};

/* A variable: tools/mk/ovl.py compiles part of this file without the table. */
static const int builtins = (int)GUS_COUNT(builtin);
#define TABLES 8

/* Only its name and its arguments are used: IF is made of jumps. */
const FmFuncDef fm_if_def = { "IF", 2, 3, 0, 0, NULL };

static struct {
    const FmFuncDef *defs;
    u8 n;
} added[TABLES];
static u8 tables, total;

static int same(const char *def, const char *name, u16 len)
{
    return gus_strnicmp(def, name, len) == 0 && def[len] == '\0';
}

const FmFuncDef *fm_func_def(u8 id)
{
    u8 i;

    if (id < builtins)
        return &builtin[id];
    if (id < ADDED)
        return fm_more_def((u8)(id - MORE_FIRST));
    id = (u8)(id - ADDED);
    for (i = 0; i + 1 < tables && id >= added[i].n; i++)
        id = (u8)(id - added[i].n);
    return &added[i].defs[id];
}

int fm_func_find(const char *name, u16 len)
{
    int lo = 0, hi = builtins - 1, mid, c;

    while (lo <= hi) {
        mid = (lo + hi) / 2;
        c = gus_strnicmp(builtin[mid].name, name, len);
        if (c == 0 && builtin[mid].name[len])
            c = 1;
        if (c == 0)
            return mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    c = fm_more_find(name, len);
    if (c >= 0)
        return MORE_FIRST + c;
    for (c = 0; c < total; c++)
        if (same(fm_func_def((u8)(ADDED + c))->name, name, len))
            return ADDED + c;
    return -1;
}

int fm_func_add(const FmFuncDef *defs, u8 n)
{
    u8 i;

    if (tables == TABLES || total + n > 64)
        return GE_TOOBIG;
    for (i = 0; i < n; i++)
        if (fm_func_find(defs[i].name, (u16)strlen(defs[i].name)) >= 0 ||
            same("IF", defs[i].name, (u16)strlen(defs[i].name)))
            return GE_EXISTS;
    added[tables].defs = defs;
    added[tables].n = n;
    tables++;
    total = (u8)(total + n);
    return GE_OK;
}

/* Number i of the first table with IF where the alphabet puts it. */
static const FmFuncDef *first_table(u16 i)
{
    static int if_place;

    if (if_place == 0)
        while (strcmp(builtin[if_place].name, "IF") < 0)
            if_place++;
    if (i == (u16)if_place)
        return &fm_if_def;
    if (i > (u16)if_place)
        i--;
    return i < builtins ? &builtin[i] : NULL;
}

const FmFuncDef *fm_func_at(u16 i)
{
    static u16 at, a, b;        /* number `at` is a of one table or b of the */
    const FmFuncDef *x, *y;     /* other: they are asked for in order */
    const u16 more = (u16)fm_more_count();
    int c;

    if (i >= builtins + 1U + more) {
        i = (u16)(i - (builtins + 1U + more));
        return i < total ? fm_func_def((u8)(ADDED + i)) : NULL;
    }
    if (i < at)
        at = a = b = 0;
    for (;;) {
        x = first_table(a);
        y = b < more ? fm_more_def((u8)b) : NULL;
        c = !x ? 1 : !y ? -1 : strcmp(x->name, y->name);
        if (at == i)
            return c < 0 ? x : y;
        at++;
        if (c < 0)
            a++;
        else
            b++;
    }
}

/* ---- logic and types ---- */

/* AND, OR, XOR: of all booleans and numbers; text in cells is skipped. */
int ff_logic(FmCall *c)
{
    FmVal v;
    FmNum n;
    int rc, truth;

    /* s.i[0]: values seen; s.i[1]: how many were true */
    for (;;) {
        rc = fm_scan(c, 0, FM_ARGS_MAX, &v);
        if (rc)
            break;
        if (v.type == FMV_ERR)
            return v.err;
        if (v.type == FMV_TEXT) {
            if (c->direct)
                return FME_VALUE;
            continue;
        }
        fm_val_num(&v, &n);
        truth = n.hi != 0;
        c->s.i[0]++;
        c->s.i[1] += truth;
    }
    if (rc != FM_LAST)
        return rc;
    if (c->s.i[0] == 0)
        return FME_VALUE;
    return fm_ret_bool(c, c->def->what == L_AND ? c->s.i[1] == c->s.i[0]
                          : c->def->what == L_OR ? c->s.i[1] > 0
                          : (int)(c->s.i[1] & 1));
}

int ff_info(FmCall *c)
{
    const FmVal *v = c->arg;
    int b, rc;

    switch (c->def->what) {
    case L_TRUE:
        return fm_ret_bool(c, 1);
    case L_FALSE:
        return fm_ret_bool(c, 0);
    case L_NA:
        return FME_NA;
    case L_NOT:
        rc = fm_arg_bool(c, 0, &b);
        return rc ? rc : fm_ret_bool(c, !b);
    case I_BLANK:
        return fm_ret_bool(c, v->type == FMV_EMPTY);
    case I_ERR:
        return fm_ret_bool(c, v->type == FMV_ERR && v->err != FME_NA);
    case I_ERROR:
        return fm_ret_bool(c, v->type == FMV_ERR);
    case I_NA:
        return fm_ret_bool(c, v->type == FMV_ERR && v->err == FME_NA);
    case I_LOGICAL:
        return fm_ret_bool(c, v->type == FMV_BOOL);
    case I_NUMBER:
        return fm_ret_bool(c, v->type == FMV_INT || v->type == FMV_NUM);
    case I_TEXT:
        return fm_ret_bool(c, v->type == FMV_TEXT);
    case I_N:
        if (v->type == FMV_TEXT)
            return fm_ret_int(c, 0);
        fm_val_num(v, &c->s.n[0]);
        return fm_ret_num(c, &c->s.n[0]);
    default:                            /* I_T */
        if (v->type != FMV_TEXT)
            return fm_ret_text(c, 0);
        *c->ret = *v;
        return 0;
    }
}

int ff_flow(FmCall *c)
{
    const FmVal *v = c->arg;
    i32 i;
    int rc;

    if (c->def->what == F_CHOOSE) {
        rc = fm_arg_value(c, 0);
        if (!rc)
            rc = fm_arg_int(c, 0, &i);
        if (rc)
            return rc;
        if (i < 1 || i >= c->argc)
            return FME_VALUE;
        *c->ret = c->arg[i];
        return 0;
    }
    if (v->type == FMV_ERR && (c->def->what == F_IFERROR || v->err == FME_NA))
        v++;
    *c->ret = *v;
    return 0;
}

/* The numbers of all rows or columns of a range, as an array. */
static int numbers(FmCall *c, const FmRange *r, int rows)
{
    u16 first = rows ? r->r0 : r->c0, n, i;
    FmArr *a;

    n = (u16)((rows ? r->r1 : r->c1) - first + 1);
    a = fm_arr_new(c->eval, rows ? n : 1, rows ? 1 : n);
    if (!a)
        return FME_NUM;
    for (i = 0; i < n; i++) {
        a->v[i].type = FMV_INT;
        a->v[i].u.i = (i32)first + i + 1;
    }
    fm_arr_val(c->ret, a);
    return 0;
}

int ff_place(FmCall *c)
{
    FmRange r;
    int rc;

    if (c->argc && c->arg[0].type == FMV_ARRAY && c->def->what >= P_ROWS) {
        r.r0 = r.c0 = 0;
        r.r1 = (u16)(c->arg[0].u.a->rows - 1);
        r.c1 = (u8)(c->arg[0].u.a->cols - 1);
    } else if (c->argc == 0) {
        r.r0 = r.r1 = c->eval->at.row;
        r.c0 = r.c1 = c->eval->at.col;
        if (c->eval->arr)               /* of the cells it fills */
            (void)fm_array_range(&c->eval->at, c->eval->code, c->eval->len,
                                 &r);
    } else {
        rc = fm_arg_area(c, 0, &r);
        if (rc)
            return rc;
    }
    if (c->eval->arr && (c->def->what == P_ROW ? r.r0 != r.r1
                         : c->def->what == P_COLUMN && r.c0 != r.c1))
        return numbers(c, &r, c->def->what == P_ROW);
    switch (c->def->what) {
    case P_ROW:
        return fm_ret_int(c, (i32)r.r0 + 1);
    case P_COLUMN:
        return fm_ret_int(c, (i32)r.c0 + 1);
    case P_ROWS:
        return fm_ret_int(c, (i32)r.r1 - r.r0 + 1);
    default:
        return fm_ret_int(c, (i32)r.c1 - r.c0 + 1);
    }
}
