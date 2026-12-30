/* caimpwk.c -- reading WK1, the files of 1-2-3 Release 2 (CA-19). */
#include "ca_int.h"
#include "ca_more.h"

#ifndef GUS_DOS
#include "cawk1.h"

#define REC_MAX 2300            /* a formula is the longest that counts */
#define DEEP 40                 /* values waiting */
#define TEXT_MAX_ 1500          /* all of them as text */

const Wk1Fn ca_wk1_fn[] = {
    { 0x1F, 0, "NA", "", 0, 0, 0 }, { 0x21, 1, "ABS", "", 0, 0, 0 },
    { 0x22, 1, "TRUNC", "", 0, 0, 0 }, { 0x22, 1, "INT", "", 0, 0, 0 },
    { 0x23, 1, "SQRT", "", 0, 0, 0 }, { 0x24, 1, "LOG10", "", 0, 0, 0 },
    { 0x25, 1, "LN", "", 0, 0, 0 }, { 0x26, 0, "PI", "", 0, 0, 0 },
    { 0x27, 1, "SIN", "", 0, 0, 0 }, { 0x28, 1, "COS", "", 0, 0, 0 },
    { 0x29, 1, "TAN", "", 0, 0, 0 }, { 0x2A, 2, "ATAN2", "", 0, 0, 0 },
    { 0x2B, 1, "ATAN", "", 0, 0, 0 }, { 0x2C, 1, "ASIN", "", 0, 0, 0 },
    { 0x2D, 1, "ACOS", "", 0, 0, 0 }, { 0x2E, 1, "EXP", "", 0, 0, 0 },
    { 0x2F, 2, "MOD", "", 0, 0, 0 }, { 0x30, -1, "CHOOSE", "", 1, 0, 0 },
    { 0x31, 1, "ISNA", "", 0, 0, 0 }, { 0x32, 1, "ISERR", "", 0, 0, 0 },
    { 0x35, 0, "RAND", "", 0, 0, 0 }, { 0x36, 3, "DATE", "", 0, 0, 0 },
    { 0x37, 0, "NOW", "", 0, 0, 0 }, { 0x38, 3, "PMT", "120", 0, 0, 1 },
    { 0x39, 3, "PV", "120", 0, 0, 1 }, { 0x3A, 3, "FV", "120", 0, 0, 1 },
    { 0x3B, 3, "IF", "", 0, 0, 0 }, { 0x3C, 1, "DAY", "", 0, 0, 0 },
    { 0x3D, 1, "MONTH", "", 0, 0, 0 }, { 0x3E, 1, "YEAR", "", 0, -1900, 0 },
    { 0x3F, 2, "ROUND", "", 0, 0, 0 }, { 0x40, 3, "TIME", "", 0, 0, 0 },
    { 0x41, 1, "HOUR", "", 0, 0, 0 }, { 0x42, 1, "MINUTE", "", 0, 0, 0 },
    { 0x43, 1, "SECOND", "", 0, 0, 0 }, { 0x44, 1, "ISNUMBER", "", 0, 0, 0 },
    { 0x45, 1, "ISTEXT", "", 0, 0, 0 }, { 0x46, 1, "LEN", "", 0, 0, 0 },
    { 0x47, 1, "VALUE", "", 0, 0, 0 }, { 0x49, 3, "MID", "", 2, 0, 0 },
    { 0x4A, 1, "CHAR", "", 0, 0, 0 }, { 0x4B, 1, "CODE", "", 0, 0, 0 },
    { 0x4C, 3, "FIND", "", 4, -1, 0 }, { 0x4D, 1, "DATEVALUE", "", 0, 0, 0 },
    { 0x4E, 1, "TIMEVALUE", "", 0, 0, 0 }, { 0x50, -1, "SUM", "", 0, 0, 0 },
    { 0x51, -1, "AVERAGE", "", 0, 0, 0 }, { 0x52, -1, "COUNTA", "", 0, 0, 0 },
    { 0x53, -1, "MIN", "", 0, 0, 0 }, { 0x54, -1, "MAX", "", 0, 0, 0 },
    { 0x55, 3, "VLOOKUP", "", 4, 0, 0 }, { 0x56, 2, "NPV", "", 0, 0, 0 },
    { 0x57, -1, "VARP", "", 0, 0, 0 }, { 0x58, -1, "STDEVP", "", 0, 0, 0 },
    { 0x59, 2, "IRR", "10", 0, 0, 0 }, { 0x5A, 3, "HLOOKUP", "", 4, 0, 0 },
    { 0x62, 3, "INDEX", "021", 6, 0, 0 }, { 0x63, 1, "COLUMNS", "", 0, 0, 0 },
    { 0x64, 1, "ROWS", "", 0, 0, 0 }, { 0x65, 2, "REPT", "", 0, 0, 0 },
    { 0x66, 1, "UPPER", "", 0, 0, 0 }, { 0x67, 1, "LOWER", "", 0, 0, 0 },
    { 0x68, 2, "LEFT", "", 0, 0, 0 }, { 0x69, 2, "RIGHT", "", 0, 0, 0 },
    { 0x6A, 4, "REPLACE", "", 2, 0, 0 }, { 0x6B, 1, "PROPER", "", 0, 0, 0 },
    { 0x6D, 1, "TRIM", "", 0, 0, 0 }, { 0x6E, 1, "CLEAN", "", 0, 0, 0 },
    { 0x6F, 1, "T", "", 0, 0, 0 }, { 0x70, 1, "N", "", 0, 0, 0 },
    { 0x71, 2, "EXACT", "", 0, 0, 0 }, { 0x73, 1, "INDIRECT", "", 0, 0, 0 },
    { 0x77, 3, "SLN", "", 0, 0, 0 }, { 0x78, 4, "SYD", "", 0, 0, 0 },
    { 0x79, 4, "DDB", "", 0, 0, 0 }
};
const u8 ca_wk1_fns = (u8)GUS_COUNT(ca_wk1_fn);

/* The parts of a formula as text, one behind the other in s. */
typedef struct Rpn {
    char s[TEXT_MAX_];
    u16 at[DEEP + 1];           /* where part i begins; at[n]: the end */
    u8 prec[DEEP];              /* how strongly its last operator binds */
    u16 n;
    u8 bad;
} Rpn;

enum { PR_CMP = 1, PR_CAT, PR_ADD, PR_MUL, PR_POW, PR_NEG, PR_ONE };

typedef struct Wk1 {
    CaBook *b;
    u8 sheet;
    CaImp *im;
    u8 rec[REC_MAX];
    u16 n;                      /* bytes in it */
    Rpn f;
    char text[FM_SRC_MAX + 2];
    u16 row, col;               /* of the last formula: for WK_STRING */
    u8 dflt;                    /* the usual format of cells */
} Wk1;

/* ================= formulas ================= */

#define FRONT 0
#define BACK 1

/* Puts text to the front or the back of part k. */
static void put(Rpn *f, u16 k, int back, const char *s)
{
    const u16 n = (u16)strlen(s), end = f->at[f->n];
    const u16 at = f->at[k + back];

    if (end + n >= TEXT_MAX_) {
        f->bad = 1;
        return;
    }
    memmove(f->s + at + n, f->s + at, (u16)(end - at));
    memcpy(f->s + at, s, n);
    for (k++; k <= f->n; k++)
        f->at[k] = (u16)(f->at[k] + n);
}

static void push(Rpn *f, const char *s, u8 prec)
{
    if (f->n == DEEP) {
        f->bad = 1;
        return;
    }
    f->prec[f->n] = prec;
    f->at[f->n + 1] = f->at[f->n];
    f->n++;
    put(f, (u16)(f->n - 1), BACK, s);
}

static void wrap(Rpn *f, u16 k)
{
    put(f, k, FRONT, "(");
    put(f, k, BACK, ")");
    f->prec[k] = PR_ONE;
}

/* All parts from `first` on become one. */
static void join(Rpn *f, u16 first, u8 prec)
{
    f->at[first + 1] = f->at[f->n];
    f->n = (u16)(first + 1);
    f->prec[first] = prec;
}

static void binary(Rpn *f, const char *op, u8 prec)
{
    if (f->n < 2) {
        f->bad = 1;
        return;
    }
    if (f->prec[f->n - 1] <= prec)
        wrap(f, (u16)(f->n - 1));
    if (f->prec[f->n - 2] < prec)
        wrap(f, (u16)(f->n - 2));
    put(f, (u16)(f->n - 1), FRONT, op);
    join(f, (u16)(f->n - 2), prec);
}

static void negative(Rpn *f, u16 k)
{
    if (f->prec[k] < PR_ONE)
        wrap(f, k);
    put(f, k, FRONT, "-");
    f->prec[k] = PR_NEG;
}

/* The last k parts become the arguments of a function: NAME(a,b) */
static void call(Rpn *f, const char *name, u16 k)
{
    u16 i, first;

    if (f->n < k) {
        f->bad = 1;
        return;
    }
    if (k == 0) {
        push(f, name, PR_ONE);
        if (!f->bad)
            put(f, (u16)(f->n - 1), BACK, "()");
        return;
    }
    first = (u16)(f->n - k);
    for (i = 1; i < k; i++)
        put(f, (u16)(first + i), FRONT, ",");
    join(f, first, PR_ONE);
    wrap(f, first);
    put(f, first, FRONT, name);
}

/* Puts the last k parts into another order: part i was how[i]. */
static void order(Rpn *f, const char *how, u16 k)
{
    u16 i, j, n, first, len, from[4], size[4];
    u8 prec[4];
    char *t;

    if (f->n < k || k > 4 || f->bad) {
        f->bad = 1;
        return;
    }
    first = (u16)(f->n - k);
    len = (u16)(f->at[f->n] - f->at[first]);
    t = mem_palloc((u16)(len + 1));
    if (t == NULL) {
        f->bad = 1;
        return;
    }
    memcpy(t, f->s + f->at[first], len);
    for (i = 0; i < k; i++) {
        from[i] = (u16)(f->at[first + i] - f->at[first]);
        size[i] = (u16)(f->at[first + i + 1] - f->at[first + i]);
        prec[i] = f->prec[first + i];
    }
    for (i = 0, n = f->at[first]; i < k; i++) {
        j = (u16)(how[i] - '0');
        f->at[first + i] = n;
        f->prec[first + i] = prec[j];
        memcpy(f->s + n, t + from[j], size[j]);
        n = (u16)(n + size[j]);
    }
    mem_pfree(t);
}

/* One is added to part k: to a number at once. */
static void one_more(Rpn *f, u16 k)
{
    const u16 a = f->at[k], z = f->at[k + 1], n = (u16)(z - a);
    char num[12];
    i32 v;
    u16 i;

    if (n < 6) {
        memcpy(num, f->s + a, n);
        num[n] = 0;
        if (gus_isdigit((u8)num[0]) && gus_atoi(num, &v) == (int)n) {
            memmove(f->s + a, f->s + z, (u16)(f->at[f->n] - z));
            for (i = (u16)(k + 1); i <= f->n; i++)
                f->at[i] = (u16)(f->at[i] - n);
            gus_utoa((u32)v + 1, num);
            put(f, k, FRONT, num);
            return;
        }
    }
    /* x-1, as we write it, is x again */
    if (f->prec[k] == PR_ADD && n > 2 && memcmp(f->s + z - 2, "-1", 2) == 0 &&
        (gus_isdigit((u8)f->s[z - 3]) || f->s[z - 3] == ')')) {
        memmove(f->s + z - 2, f->s + z, (u16)(f->at[f->n] - z));
        for (i = (u16)(k + 1); i <= f->n; i++)
            f->at[i] = (u16)(f->at[i] - 2);
        return;
    }
    if (f->prec[k] < PR_ADD)
        wrap(f, k);
    put(f, k, BACK, "+1");
    f->prec[k] = PR_ADD;
}

/* A place: bit 15: relative, a distance in 14 bits. */
static void place(const u8 *p, u16 row, u16 col, char *buf)
{
    const u16 c = gus_get16(p), r = gus_get16(p + 2);
    u16 x, y, n = 0;

    x = (u16)((c & 0x8000U ? col + (c & 0x3FFF) : c) & 0xFF);
    y = (u16)((r & 0x8000U ? row + (r & 0x3FFF) : r) & 0x1FFF);
    if (!(c & 0x8000U))
        buf[n++] = '$';
    n = (u16)(n + fm_col_name(x, buf + n));
    if (!(r & 0x8000U))
        buf[n++] = '$';
    gus_utoa(y + 1UL, buf + n);
}

/* gus_get16 reads high byte first: a copy with each pair turned round. */
static void turn(u8 *to, const u8 *from, u16 n)
{
    for (; n > 1; n = (u16)(n - 2), to += 2, from += 2) {
        to[0] = from[1];
        to[1] = from[0];
    }
}

static void function(Rpn *f, const Wk1Fn *t, u16 k)
{
    char num[8];
    u16 j, first;

    if (f->n < k || f->bad) {
        f->bad = 1;
        return;
    }
    first = (u16)(f->n - k);
    if (*t->order)
        order(f, t->order, k);
    for (j = 0; j < k && j < 8 && !f->bad; j++)
        if (t->plus >> j & 1)
            one_more(f, (u16)(first + j));
    call(f, t->name, k);
    if (f->bad)
        return;
    if (t->neg)
        negative(f, first);
    if (t->add) {
        gus_itoa(t->add, num);
        put(f, first, BACK, num);
        f->prec[first] = PR_ADD;
    }
}

/* Those without a counterpart are made of others. */
static void special(Rpn *f, u8 op)
{
    if (op == 0x20) {                   /* @ERR */
        push(f, "#VALUE!", PR_ONE);
    } else if (op == 0x33 || op == 0x34) {
        push(f, op == 0x33 ? "FALSE" : "TRUE", PR_ONE);
    } else if (op == 0x48) {            /* @STRING(x,n) */
        push(f, "TRUE", PR_ONE);
        call(f, "FIXED", 3);
    } else if (op == 0x74) {            /* @RATE(fv,pv,n): (fv/pv)^(1/n)-1 */
        push(f, "1", PR_ONE);
        order(f, "0132", 4);
        binary(f, "/", PR_MUL);
        order(f, "201", 3);
        binary(f, "/", PR_MUL);
        order(f, "10", 2);
        binary(f, "^", PR_POW);
        push(f, "1", PR_ONE);
        binary(f, "-", PR_ADD);
    } else if (op == 0x75) {            /* @TERM(pmt,int,fv) */
        push(f, "0", PR_ONE);
        order(f, "1032", 4);
        if (!f->bad)
            negative(f, (u16)(f->n - 3));
        call(f, "NPER", 4);
    } else if (op == 0x76) {            /* @CTERM(int,fv,pv) */
        binary(f, "/", PR_MUL);         /* ln(fv/pv) / ln(1+int) */
        call(f, "LN", 1);
        order(f, "10", 2);
        push(f, "1", PR_ONE);
        order(f, "10", 2);
        binary(f, "+", PR_ADD);
        call(f, "LN", 1);
        binary(f, "/", PR_MUL);
    } else {
        f->bad = 1;
    }
}

/* The formula as text into w->text; 0 if it cannot be. */
static int formula(Wk1 *w, const u8 *p, u16 n, u16 row, u16 col)
{
    static const char *const ops[] = {
        "+", "-", "*", "/", "^", "=", "<>", "<=", ">=", "<", ">"
    };
    static const u8 precs[] = {
        PR_ADD, PR_ADD, PR_MUL, PR_MUL, PR_POW, PR_CMP, PR_CMP, PR_CMP,
        PR_CMP, PR_CMP, PR_CMP
    };
    Rpn *f = &w->f;
    char buf[FM_NUMTEXT + 10];
    u8 pair[8];
    FmNum x;
    u16 i = 0, k, len;
    int args;
    u8 op;

    f->n = 0;
    f->at[0] = 0;
    f->bad = 0;
    while (i < n && !f->bad) {
        op = p[i++];
        if (op == WO_END)
            break;
        if (op == WO_CONST) {
            if (i + 8 > n || !ca_imp_double(p + i, &x))
                return 0;
            (void)fm_num_text(&x, buf);
            push(f, buf, (u8)(buf[0] == '-' ? PR_NEG : PR_ONE));
            i = (u16)(i + 8);
        } else if (op == WO_CELL || op == WO_RANGE) {
            k = (u16)(op == WO_CELL ? 4 : 8);
            if (i + k > n)
                return 0;
            turn(pair, p + i, k);
            place(pair, row, col, buf);
            if (op == WO_RANGE) {
                len = (u16)strlen(buf);
                buf[len] = ':';
                place(pair + 4, row, col, buf + len + 1);
            }
            push(f, buf, PR_ONE);
            i = (u16)(i + k);
        } else if (op == WO_INT) {
            if (i + 2 > n)
                return 0;
            gus_itoa((i16)(p[i] | p[i + 1] << 8), buf);
            push(f, buf, (u8)(buf[0] == '-' ? PR_NEG : PR_ONE));
            i = (u16)(i + 2);
        } else if (op == WO_TEXT) {
            push(f, "\"", PR_ONE);
            for (; i < n && p[i] != 0; i++) {
                buf[0] = (char)p[i];
                buf[1] = (char)(p[i] == '"' ? '"' : 0);
                buf[2] = 0;
                put(f, (u16)(f->n - 1), BACK, buf);
            }
            put(f, (u16)(f->n - 1), BACK, "\"");
            i++;
        } else if (op == WO_PAREN) {
            if (f->n == 0)
                return 0;
            wrap(f, (u16)(f->n - 1));
        } else if (op == WO_NEG || op == WO_PLUS || op == WO_NOT) {
            if (f->n == 0)
                return 0;
            if (op == WO_NOT) {
                call(f, "NOT", 1);
            } else if (op == WO_NEG) {
                negative(f, (u16)(f->n - 1));
            }
        } else if (op == WO_AND || op == WO_OR) {
            call(f, op == WO_AND ? "AND" : "OR", 2);
        } else if (op >= WO_ADD && op <= WO_GT) {
            binary(f, ops[op - WO_ADD], precs[op - WO_ADD]);
        } else if (op == WO_CAT) {
            binary(f, "&", PR_CAT);
        } else if (op >= WO_FN && op < WO_FN_END) {
            for (k = 0; k < ca_wk1_fns && ca_wk1_fn[k].op != op; k++)
                ;
            if (k == ca_wk1_fns) {
                special(f, op);
                continue;
            }
            args = ca_wk1_fn[k].args;
            if (args < 0) {
                if (i >= n)
                    return 0;
                args = p[i++];
            }
            function(f, &ca_wk1_fn[k], (u16)args);
        } else {
            return 0;
        }
    }
    if (f->bad || f->n != 1 || f->at[1] >= FM_SRC_MAX - 1)
        return 0;
    w->text[0] = '=';
    memcpy(w->text + 1, f->s, f->at[1]);
    w->text[f->at[1] + 1] = 0;
    return 1;
}

/* ================= records ================= */

static const char *format_of(u8 f, char *buf)
{
    static const char *const special_ones[] = {
        "", "", "dd-mmm-yy", "dd-mmm", "mmm-yy", "", "", "hh:mm:ss", "hh:mm",
        "mm/dd/yy", "mm/dd", "hh:mm:ss", "hh:mm", "", "", ""
    };
    const u8 kind = (u8)(f & 0x70);
    u8 digits = (u8)(f & 15);

    buf[0] = 0;
    if (kind == WF_SPECIAL || kind == 0x50 || kind == 0x60)
        return kind == WF_SPECIAL ? special_ones[digits] : "";
    if (kind == WF_CURRENCY)
        strcpy(buf, "$");
    strcat(buf, kind == WF_COMMA || kind == WF_CURRENCY ? "#,##0" : "0");
    if (digits > 0) {
        strcat(buf, ".");
        for (; digits > 0; digits--)
            strcat(buf, "0");
    }
    if (kind == WF_SCI)
        strcat(buf, "E+00");
    if (kind == WF_PERCENT)
        strcat(buf, "%");
    return buf;
}

static u16 look_of(Wk1 *w, u8 f, int align)
{
    char buf[32];

    if ((f & 0x7F) == WF_DEFAULT)
        f = w->dflt;
    return ca_imp_look(w->b, format_of(f, buf), align);
}

/* Characters above 127 are those of 1-2-3's own set (LICS), which from 160
 * on has nearly those of Latin-1. */
static u16 characters(u8 *p, u16 n)
{
    u16 i;

    for (i = 0; i < n && p[i] != 0; i++)
        if (p[i] < 32)
            p[i] = ' ';
        else if (p[i] >= 0x7F && p[i] < 0xA0)
            p[i] = '?';
    return i;
}

static int label(Wk1 *w, u16 row, u16 col)
{
    u8 *p = w->rec + 5;
    u16 n = characters(p, (u16)(w->n - 5)), i, width;
    int align = FM_ALIGN_AUTO;
    CaCell c;

    memset(&c, 0, sizeof c);
    if (n > 0 && strchr("'\"^\\|", p[0]) != NULL) {
        align = p[0] == '"' ? FM_ALIGN_RIGHT
            : p[0] == '^' ? FM_ALIGN_CENTER : FM_ALIGN_AUTO;
        if (p[0] == '\\' && n > 1 && col < FM_COLS) {
            /* repeated over the column: as wide as it is now */
            width = ca_col_width(w->b->sheet[w->sheet], col);
            n--;
            for (i = 0; i < width && i < FM_TEXT_MAX; i++)
                w->text[i] = (char)p[1 + i % n];
            n = i;
            p = (u8 *)w->text;
        } else {
            p++;
            n--;
        }
    }
    ca_imp_text(&c, (const char *)p, n);
    c.look = align == FM_ALIGN_AUTO ? 0 : look_of(w, WF_GENERAL, align);
    return n == 0 ? GE_OK
        : ca_imp_cell(w->b, w->sheet, w->im, row, col, &c);
}

static int cell(Wk1 *w, u16 type)
{
    const u8 *p = w->rec;
    const u16 col = (u16)(p[1] | p[2] << 8), row = (u16)(p[3] | p[4] << 8);
    CaCell c;
    FmNum x;
    u16 n;

    if (type == WK_LABEL)
        return label(w, row, col);
    memset(&c, 0, sizeof c);
    c.look = look_of(w, p[0], FM_ALIGN_AUTO);
    if (type == WK_BLANK)
        return ca_imp_cell(w->b, w->sheet, w->im, row, col, &c);
    if (type == WK_INT) {
        if (w->n < 7)
            return GE_FORMAT;
        c.v.type = FMV_INT;
        c.v.u.i = (i16)(p[5] | p[6] << 8);
        return ca_imp_cell(w->b, w->sheet, w->im, row, col, &c);
    }
    if (w->n < 13)
        return GE_FORMAT;
    if (ca_imp_double(p + 5, &x)) {
        fm_val_set(&c.v, &x);
    } else {
        c.v.type = FMV_ERR;
        c.v.err = FME_NA;
    }
    if (type == WK_NUM)
        return ca_imp_cell(w->b, w->sheet, w->im, row, col, &c);
    if (w->n < 15)
        return GE_FORMAT;
    n = (u16)(p[13] | p[14] << 8);
    n = (u16)GUS_MIN(n, w->n - 15);
    w->row = row;
    w->col = col;
    return ca_imp_formula(w->b, w->sheet, w->im, row, col,
                          formula(w, p + 15, n, row, col) ? w->text : NULL,
                          &c);
}

/* The result of the formula before, if it is a text. */
static int string(Wk1 *w)
{
    const u16 col = (u16)(w->rec[1] | w->rec[2] << 8);
    const u16 row = (u16)(w->rec[3] | w->rec[4] << 8);
    CaStore *st = &w->b->sheet[w->sheet]->st;
    const u16 n = characters(w->rec + 5, (u16)(w->n - 5));
    CaCell c;
    u8 flags;

    if (row != w->row || col != w->col || row >= FM_ROWS || col >= FM_COLS ||
        !ca_st_value(st, row, col, &c))
        return GE_OK;
    flags = c.flags;
    ca_imp_text(&c, (const char *)w->rec + 5, n);
    if (flags & CE_CODE)
        return GE_OK;                   /* it is calculated anyway */
    return ca_st_write(st, row, col, &c);
}

static int name(Wk1 *w)
{
    char s[17];
    CaName *t;
    u16 v[4], i;

    if (w->n < 24)
        return GE_OK;
    memcpy(s, w->rec, 16);
    s[16] = 0;
    for (i = 0; i < 4; i++)
        v[i] = (u16)(w->rec[16 + 2 * i] | w->rec[17 + 2 * i] << 8);
    if (!ca_name_ok(s) || v[0] >= FM_COLS || v[2] >= FM_COLS ||
        v[1] >= FM_ROWS || v[3] >= FM_ROWS ||
        ca_name_find(w->b, s, (u16)strlen(s)) >= 0 ||
        ca_name_make(w->b, w->b->nnames) != GE_OK)
        return GE_OK;
    t = ca_name(w->b, (u16)(w->b->nnames - 1));
    strcpy(t->name, s);
    t->set = 1;
    ca_range_set(&t->r, w->sheet, v[1], v[0], v[3], v[2]);
    return GE_OK;
}

int ca_wk1_load(CaBook *b, u8 sheet, IoRd *r, CaImp *im)
{
    Wk1 *w = mem_pcalloc(sizeof *w);
    u8 head[4];
    u16 type, len, k;
    int rc, first = 1;

    if (w == NULL)
        return GE_NOMEM;
    w->b = b;
    w->sheet = sheet;
    w->im = im;
    w->dflt = WF_GENERAL;
    w->row = 0xFFFF;
    for (;;) {
        rc = io_read(r, head, 4);
        if (rc != GE_OK) {              /* no end: what there is counts */
            rc = first ? GE_FORMAT : GE_OK;
            break;
        }
        type = (u16)(head[0] | head[1] << 8);
        len = (u16)(head[2] | head[3] << 8);
        w->n = (u16)GUS_MIN(len, REC_MAX);
        memset(w->rec, 0, 25);
        rc = io_read(r, w->rec, w->n);
        for (k = w->n; rc == GE_OK && k < len; k++)
            rc = io_getc(r) < 0 ? GE_EOF : GE_OK;
        if (first && (type != WK_BOF || len != 2 || rc != GE_OK ||
                      w->rec[1] != 4 || w->rec[0] < 4 || w->rec[0] > 6)) {
            rc = GE_FORMAT;
            break;
        }
        first = 0;
        if (rc != GE_OK || type == WK_EOF) {
            rc = GE_OK;
            break;
        }
        if (type == WK_WIDTH && len >= 3)
            ca_imp_width(b, sheet, (u16)(w->rec[0] | w->rec[1] << 8),
                         w->rec[2]);
        else if (type == WK_WINDOW && len >= 5)
            w->dflt = (u8)((w->rec[4] & 0x7F) == WF_DEFAULT ? WF_GENERAL
                                                            : w->rec[4]);
        else if (type >= WK_BLANK && type <= WK_FORMULA && len >= 5)
            rc = cell(w, type);
        else if (type == WK_STRING && len >= 5)
            rc = string(w);
        else if (type == WK_NAME)
            rc = name(w);
        if (rc == GE_FORMAT)
            rc = GE_OK;                 /* a record that is too short */
        if (rc != GE_OK)
            break;
    }
    mem_pfree(w);
    return rc;
}

#else
typedef int ca_wk1_none;
#endif
