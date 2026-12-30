/* fmcomp.c -- the parser: text of a formula to postfix code.
 *
 * Operators wait on a stack of their own, so nothing here is recursive. */
#include "form_int.h"

#define WAIT_MAX 64

/* What waits on the stack: a binary or unary OP_*, or one of these. */
#define W_PAREN 0xF0
#define W_FUNC 0xF1

typedef struct Wait {
    u8 what;
    u8 id;              /* W_FUNC: its number; FN_IF */
    u8 argc;            /* complete arguments */
    u8 known;           /* 0: a function nobody knows, name at pos */
    u16 pos;            /* in the text */
    u16 jump;           /* FN_IF: the jump to be completed */
} Wait;

static struct Parser {
    const FmHost *h;
    const FmCell *at;
    const char *s;
    u16 i, len;         /* the text */
    u8 *code;
    u16 n;              /* code so far */
    u16 last;           /* where the last operation starts */
    u8 depth;           /* values waiting at this point */
    u8 nest;
    u8 waits;
    u8 why;
    u16 where;
    Wait wait[WAIT_MAX];
} P;                    /* one formula at a time; no pointer stays in use */

static int fail(u8 why, u16 pos)
{
    if (!P.why) {
        P.why = why;
        P.where = pos;
    }
    return -1;
}

/* A character of the text, which ends with a NUL. */
#define ch(i) ((u8)P.s[i])

static u8 *emit(u8 op, u16 more)
{
    u8 *p = P.code + P.n;

    if (P.n + 1U + more > FM_CODE_MAX) {
        fail(FMP_LONG, P.i);
        return NULL;
    }
    P.last = P.n;
    P.n = (u16)(P.n + 1 + more);
    *p = op;
    return p;
}

/* Emits an operand: one more value on the stack at run time. */
static u8 *operand(u8 op, u16 more)
{
    if (++P.depth > FM_STACK_MAX) {
        fail(FMP_LONG, P.i);
        return NULL;
    }
    return emit(op, more);
}

/* ---- operators ---- */

static int rank(u8 op)
{
    switch (op) {
    case OP_NEG:
    case OP_PLUS:
        return 7;
    case OP_POW:
        return 6;
    case OP_MUL:
    case OP_DIV:
        return 5;
    case OP_ADD:
    case OP_SUB:
        return 4;
    case OP_CAT:
        return 3;
    case W_PAREN:
    case W_FUNC:
        return 0;
    default:
        return 2;
    }
}

/* A minus before a number becomes part of it. */
static int fold_minus(void)
{
    u8 *p = P.code + P.last;

    if (*p == OP_INT8 && (i8)p[1] > 0)
        p[1] = (u8)-(i8)p[1];
    else if (*p == OP_INT16 && !(p[1] & 0x80))
        gus_put16(p + 1, (u16)(0 - gus_get16(p + 1)));
    else if (*p == OP_INT32 && !(p[1] & 0x80))
        gus_put32(p + 1, 0 - gus_get32(p + 1));
    else if (*p == OP_NUM && !(p[1] & 0x80))
        p[1] |= 0x80;
    else
        return 0;
    return 1;
}

/* The operand just read belongs to an operator: a cell stands for its value. */
static void take_value(void)
{
    if (P.n && IS_REF(P.code[P.last]))
        P.code[P.last] |= REF_VALUE;
}

/* Emits the waiting operators that bind at least as strongly as r. */
static int flush(int r)
{
    u8 op;

    while (P.waits > 0) {
        op = P.wait[P.waits - 1].what;
        if (op >= W_PAREN || rank(op) < r)
            break;
        P.waits--;
        take_value();
        if (op == OP_NEG && fold_minus())
            continue;
        if (!emit(op, 0))
            return -1;
        if (IS_BINARY(op))
            P.depth--;
    }
    return 0;
}

static Wait *wait_for(u8 what)
{
    Wait *w = &P.wait[P.waits];

    if (P.waits == WAIT_MAX ||
        (what >= W_PAREN && ++P.nest > FM_NEST_MAX)) {
        fail(FMP_LONG, P.i);
        return NULL;
    }
    P.waits++;
    memset(w, 0, sizeof *w);
    w->what = what;
    w->pos = P.i;
    return w;
}

/* ---- operands ---- */

/* A cell at text position i: its length, and which parts have a dollar. */
static u16 cell_at(u16 i, u16 *row, u8 *col, u8 *abs)
{
    u16 start = i, n;
    u32 v = 0;

    *abs = 0;
    if (ch(i) == '$') {
        *abs |= REF_COL;
        i++;
    }
    for (n = 0; gus_isalpha(ch(i)) && n < 3; n++, i++)
        v = v * 26 + (u32)(gus_toupper(ch(i)) - 'A' + 1);
    if (n == 0 || v > FM_COLS)
        return 0;
    *col = (u8)(v - 1);
    if (ch(i) == '$') {
        *abs |= REF_ROW;
        i++;
    }
    if (!gus_isdigit(ch(i)) || ch(i) == '0')
        return 0;
    for (v = 0; gus_isdigit(ch(i)); i++)
        if (v < 100000UL)
            v = v * 10 + (u32)(ch(i) - '0');
    if (v > FM_ROWS)
        return 0;
    *row = (u16)(v - 1);
    return (u16)(i - start);
}

/* Whether a word could go on at i. */
static int word_goes_on(u16 i)
{
    int c = ch(i);

    return gus_isalnum(c) || c == '_' || c == '$' || c == '(' || c == '!' ||
        (c == '.' && ch((u16)(i + 1)) != '.');
}

/* A cell or range at P.i. Returns 0 if there is none, 1, or -1. */
static int reference(int sheet)
{
    RefAt r;
    u16 n, m, i;
    u8 a1, a2, op, *p;
    int c;

    n = cell_at(P.i, &r.r[0], &r.c[0], &a1);
    if (n == 0 || word_goes_on((u16)(P.i + n)))
        return 0;
    r.sheet = (u8)(sheet >= 0 ? sheet : P.at->sheet);
    op = (u8)(OP_REF | a1);
    i = (u16)(P.i + n);
    while (ch(i) == ' ')
        i++;
    c = ch(i);
    m = 0;
    if (c == ':' || (c == '.' && ch((u16)(i + 1)) == '.')) {
        i = (u16)(i + (c == ':' ? 1 : 2));
        while (ch(i) == ' ')
            i++;
        m = cell_at(i, &r.r[1], &r.c[1], &a2);
        if (m == 0 || word_goes_on((u16)(i + m)))
            return fail(FMP_REF, i);
        op = (u8)(OP_AREA | a1 | (a2 << 2));
        P.i = i;
        n = m;
    }
    P.i = (u16)(P.i + n);
    if (sheet >= 0)
        op |= REF_SHEET;
    p = operand(op, (u16)((sheet >= 0 ? 1 : 0) + (m ? 6 : 3)));
    if (!p)
        return -1;
    if (sheet >= 0)
        p[1] = (u8)sheet;
    fm_ref_put(p, P.at, &r);
    return 1;
}

static int number(void)
{
    FmNum v;
    FmVal x;
    u8 *p;
    int n = fm_num_parse(P.s + P.i, (u16)(P.len - P.i), &v);

    if (n <= 0 || gus_isalnum(ch((u16)(P.i + n))) ||
        ch((u16)(P.i + n)) == '.')
        return fail(FMP_NUMBER, P.i);
    fm_val_set(&x, &v);
    if (x.type == FMV_NUM) {
        p = operand(OP_NUM, 8);
        if (!p)
            return -1;
        gus_put32(p + 1, v.hi);
        gus_put32(p + 5, v.lo);
    } else if (x.u.i < 128) {
        p = operand(OP_INT8, 1);
        if (!p)
            return -1;
        p[1] = (u8)x.u.i;
    } else if (x.u.i < 32768L) {
        p = operand(OP_INT16, 2);
        if (!p)
            return -1;
        gus_put16(p + 1, (u16)x.u.i);
    } else {
        p = operand(OP_INT32, 4);
        if (!p)
            return -1;
        gus_put32(p + 1, (u32)x.u.i);
    }
    P.i = (u16)(P.i + n);
    return 0;
}

/* The text between quotes q at P.i, doubled quotes made single, into the
 * buffer to; returns its length and moves on, or -1. */
static i16 quoted(int q, char *to, u16 max, u8 why)
{
    u16 start = P.i++, n = 0;

    for (;; P.i++) {
        if (P.i >= P.len)
            return (i16)fail(why, start);
        if (ch(P.i) == q) {
            if (ch((u16)(P.i + 1)) != q)
                break;
            P.i++;
        }
        if (n >= max)
            return (i16)fail(why, start);
        to[n++] = (char)ch(P.i);
    }
    P.i++;
    return (i16)n;
}

static int text(void)
{
    u8 *p = operand(OP_STR, 1);
    i16 n;
    u16 room;

    if (!p)
        return -1;
    room = (u16)(FM_CODE_MAX - P.n);
    n = quoted('"', (char *)p + 2, GUS_MIN(room, FM_TEXT_MAX), FMP_STRING);
    if (n < 0)
        return -1;
    p[1] = (u8)n;
    P.n = (u16)(P.n + n);
    return 0;
}

static int error_value(void)
{
    const char *t;
    u8 e, *p;
    u16 n;

    for (e = 1; e < FME_CIRC; e++) {
        t = fm_err_text(e);
        n = (u16)strlen(t);
        if (P.i + n <= P.len && gus_strnicmp(P.s + P.i, t, n) == 0) {
            p = operand(OP_ERR, 1);
            if (!p)
                return -1;
            p[1] = e;
            P.i = (u16)(P.i + n);
            return 0;
        }
    }
    return fail(FMP_SYNTAX, P.i);
}

/* {1,2;3,4}: values, those of a row with commas between them. */
static int list(void)
{
    u16 start = P.i, at = P.n, n = 0;
    u8 rows = 1, cols = 0, col = 0, depth, *p;
    int c, minus;

    if (!operand(OP_LIST, 4))
        return -1;
    depth = P.depth;
    do {
        do
            P.i++;
        while (ch(P.i) == ' ');
        c = ch(P.i);
        minus = c == '-' || c == '+';
        if (minus)
            P.i++;
        P.depth = 0;
        if (P.i >= P.len)
            return fail(FMP_PAREN, start);
        if (gus_isdigit(ch(P.i)) || ch(P.i) == '.') {
            if (number())
                return -1;
            if (c == '-')
                fold_minus();
        } else if (minus) {
            return fail(FMP_SYNTAX, P.i);
        } else if (c == '"') {
            if (text())
                return -1;
        } else if (c == '#') {
            if (error_value())
                return -1;
        } else {
            n = (u16)(gus_strnicmp(P.s + P.i, "TRUE", 4) == 0 ? 4
                      : gus_strnicmp(P.s + P.i, "FALSE", 5) == 0 ? 5 : 0);
            if (n == 0)
                return fail(FMP_SYNTAX, P.i);
            p = emit(OP_BOOL, 1);
            if (!p)
                return -1;
            p[1] = (u8)(n == 4);
            P.i = (u16)(P.i + n);
        }
        col++;
        while (ch(P.i) == ' ')
            P.i++;
        c = ch(P.i);
        if (P.i >= P.len)
            return fail(FMP_PAREN, start);
        if (c != ',') {                 /* the row ends */
            if (cols == 0)
                cols = col;
            if (col != cols)
                return fail(FMP_SYNTAX, P.i);
            col = 0;
            if (c == ';')
                rows++;
            else if (c != '}')
                return fail(FMP_SYNTAX, P.i);
        }
    } while (c != '}');
    P.i++;
    P.depth = depth;
    P.last = at;
    p = P.code + at;
    gus_put16(p + 1, (u16)(P.n - at));
    p[3] = rows;
    p[4] = cols;
    return 0;
}

/* The reference after the name of a sheet, which ended before '!'. */
static int on_sheet(const char *name, u16 len, u16 start)
{
    int sheet = P.h->sheet_find ? P.h->sheet_find(P.h->ctx, name, len) : -1;
    int rc;
    u8 *p;

    if (sheet < 0)
        return fail(FMP_SHEET, start);
    P.i++;
    if (ch(P.i) == '#') {               /* Sheet!#REF!: how it was shown */
        rc = error_value();
        p = P.code + P.last;
        return rc == 0 && p[1] != FME_REF ? fail(FMP_REF, P.i) : rc;
    }
    rc = reference(sheet);
    if (rc == 0)
        return fail(FMP_REF, P.i);
    return rc < 0 ? -1 : 0;
}

/* A name, a function, TRUE or FALSE. Sets *func if a function begins. */
static int word(int *func)
{
    u16 start = P.i, i = P.i, n, k;
    const char *s = P.s + start;
    int id;
    i32 name;
    Wait *w;
    u8 *p;

    while (gus_isalnum(ch(i)) || ch(i) == '_' || ch(i) == '$' ||
           (ch(i) == '.' && ch((u16)(i + 1)) != '.'))
        i++;
    n = (u16)(i - start);
    if (n == 0)
        return fail(FMP_SYNTAX, start);
    if (ch(i) == '!') {
        P.i = i;
        return on_sheet(s, n, start);
    }
    if (n > FM_NAME_MAX)
        return fail(FMP_LONG, start);
    for (k = start; k < i; k++)         /* a cell that is off the sheet */
        if (ch(k) == '$')
            return fail(FMP_REF, start);
    if (ch(i) == '(') {
        id = n == 2 && gus_strnicmp(s, "IF", 2) == 0 ? FN_IF
            : fm_func_find(s, n);
        w = wait_for(W_FUNC);
        if (!w)
            return -1;
        if (id >= 0 && id != FN_IF &&
            (fm_func_def((u8)id)->flags & FMF_ARRAY) && !emit(OP_ARRAY, 0))
            return -1;
        w->id = (u8)id;
        w->known = (u8)(id >= 0);
        P.i = (u16)(i + 1);
        *func = 1;
        return 0;
    }
    P.i = i;
    if ((n == 4 && gus_strnicmp(s, "TRUE", 4) == 0) ||
        (n == 5 && gus_strnicmp(s, "FALSE", 5) == 0)) {
        p = operand(OP_BOOL, 1);
        if (!p)
            return -1;
        p[1] = (u8)(n == 4);
        return 0;
    }
    name = P.h->name_find ? P.h->name_find(P.h->ctx, s, n) : -1;
    if (name >= 0) {
        p = operand(OP_NAME, 2);
        if (!p)
            return -1;
        gus_put16(p + 1, (u16)name);
        return 0;
    }
    p = operand(OP_BADNAME, (u16)(1 + n));
    if (!p)
        return -1;
    p[1] = (u8)n;
    memcpy(p + 2, s, n);
    return 0;
}

/* ---- functions ---- */

static void patch(u16 jump)
{
    gus_put16(P.code + jump + 1, (u16)(P.n - (jump + 3)));
}

/* An argument of IF is complete, `last` if it closes. The code is
 *     test JF(a) first JMP(b) a: second b: FUNC(IF, arguments)
 * with FALSE as the second branch where there is none. */
static int if_argument(Wait *w, int last)
{
    u8 *p;

    if (w->argc == 1 && !last) {
        w->jump = P.n;
        P.depth--;
        return emit(OP_JF, 2) ? 0 : -1;
    }
    if (w->argc == 2) {
        u16 jf = w->jump;

        w->jump = P.n;
        P.depth--;
        if (!emit(OP_JMP, 2))
            return -1;
        patch(jf);
        if (last) {
            p = operand(OP_BOOL, 1);
            if (!p)
                return -1;
            p[1] = 0;
        }
    }
    if (last && w->argc >= 2)
        patch(w->jump);
    return 0;
}

static int argument(Wait *w, int last)
{
    if (++w->argc > FM_ARGS_MAX)
        return fail(FMP_ARGS, w->pos);
    return w->known && w->id == FN_IF ? if_argument(w, last) : 0;
}

static int close_function(Wait *w)
{
    const FmFuncDef *d;
    u8 *p;
    u16 n = 0;

    if (w->known) {
        d = w->id == FN_IF ? &fm_if_def : fm_func_def(w->id);
        if (w->argc < d->min || w->argc > d->max)
            return fail(FMP_ARGS, w->pos);
        p = emit(OP_FUNC, 2);
        if (!p)
            return -1;
        p[1] = w->id;
        p[2] = w->argc;
        if (w->id == FN_IF)
            return 0;               /* one value either way */
    } else {
        while (gus_isalnum(ch((u16)(w->pos + n))) ||
               ch((u16)(w->pos + n)) == '_' || ch((u16)(w->pos + n)) == '.')
            n++;
        p = emit(OP_BADFUNC, (u16)(2 + n));
        if (!p)
            return -1;
        p[1] = w->argc;
        p[2] = (u8)n;
        memcpy(p + 3, P.s + w->pos, n);
    }
    P.depth = (u8)(P.depth - w->argc);
    if (++P.depth > FM_STACK_MAX)
        return fail(FMP_LONG, P.i);
    return 0;
}

/* ')' after an operand, or after '(' or ',' of a function. */
static int close_paren(void)
{
    Wait *w;

    if (flush(1))
        return -1;
    if (P.waits == 0)
        return fail(FMP_PAREN, P.i);
    w = &P.wait[P.waits - 1];
    if (w->what == W_PAREN) {
        if (!emit(OP_PAREN, 0))
            return -1;
    } else if (argument(w, 1) || close_function(w)) {
        return -1;
    }
    P.waits--;
    P.nest--;
    P.i++;
    return 0;
}

/* ---- the two states ---- */

/* An operand is expected. Returns 1 when one is complete, 0 to go on. */
static int want_operand(void)
{
    int c = ch(P.i), rc, func = 0;
    Wait *w = P.waits ? &P.wait[P.waits - 1] : NULL;

    if (c == '@') {                     /* @SUM(...), as in 1-2-3 */
        if (!gus_isalpha(ch((u16)(P.i + 1))))
            return fail(FMP_SYNTAX, P.i);
        P.i++;
        c = ch(P.i);
    }
    if (c == '(') {
        if (!wait_for(W_PAREN))
            return -1;
        P.i++;
        return 0;
    }
    if (c == '-' || c == '+') {
        if (!wait_for((u8)(c == '-' ? OP_NEG : OP_PLUS)))
            return -1;
        P.i++;
        return 0;
    }
    if ((c == ',' || c == ')') && w && w->what == W_FUNC) {
        if (c == ')' && w->argc == 0) {     /* F() */
            if (close_function(w))
                return -1;
            P.waits--;
            P.nest--;
            P.i++;
            return 1;
        }
        return operand(OP_NONE, 0) ? 1 : -1;
    }
    if (gus_isdigit(c) || c == '.')
        return number() ? -1 : 1;
    if (c == '"')
        return text() ? -1 : 1;
    if (c == '#')
        return error_value() ? -1 : 1;
    if (c == '{')
        return list() ? -1 : 1;
    if (c == '\'') {
        char name[FM_NAME_MAX];
        u16 start = P.i;
        i16 n = quoted('\'', name, sizeof name, FMP_SHEET);

        if (n < 0)
            return -1;
        if (ch(P.i) != '!')
            return fail(FMP_SYNTAX, P.i);
        return on_sheet(name, (u16)n, start) ? -1 : 1;
    }
    if (c == '[') {                     /* [file.gc]Sheet!A1 */
        u16 start = P.i;

        while (ch(P.i) && ch(P.i) != '!')
            P.i++;
        if (ch(P.i) != '!' || P.i - start > FM_NAME_MAX)
            return fail(FMP_SHEET, start);
        return on_sheet(P.s + start, (u16)(P.i - start), start) ? -1 : 1;
    }
    if (gus_isalpha(c) || c == '$' || c == '_') {
        rc = reference(-1);
        if (rc)
            return rc;
        if (word(&func))
            return -1;
        return func ? 0 : 1;
    }
    return fail(c ? FMP_SYNTAX : P.nest ? FMP_PAREN : FMP_SYNTAX, P.i);
}

/* An operator is expected. Returns 1 when an operand must follow. */
static int want_operator(void)
{
    int c = ch(P.i), d = ch((u16)(P.i + 1));
    u16 n = 1;
    u8 op;

    switch (c) {
    case ')':
        return close_paren();
    case ',':
        if (flush(1))
            return -1;
        if (P.waits == 0 || P.wait[P.waits - 1].what != W_FUNC)
            return fail(FMP_SYNTAX, P.i);
        if (argument(&P.wait[P.waits - 1], 0))
            return -1;
        P.i++;
        return 1;
    case '%':
        P.i++;
        take_value();
        return emit(OP_PCT, 0) ? 0 : -1;
    case '+': op = OP_ADD; break;
    case '-': op = OP_SUB; break;
    case '*': op = OP_MUL; break;
    case '/': op = OP_DIV; break;
    case '^': op = OP_POW; break;
    case '&': op = OP_CAT; break;
    case '=': op = OP_EQ; break;
    case '<':
        op = (u8)(d == '>' ? OP_NE : d == '=' ? OP_LE : OP_LT);
        n = (u16)(op == OP_LT ? 1 : 2);
        break;
    case '>':
        op = (u8)(d == '=' ? OP_GE : OP_GT);
        n = (u16)(op == OP_GT ? 1 : 2);
        break;
    default:
        return fail(FMP_SYNTAX, P.i);
    }
    if (flush(rank(op)))
        return -1;
    take_value();
    if (!wait_for(op))
        return -1;
    P.i = (u16)(P.i + n);
    return 1;
}

/* The beginning of ARRAY(rows,cols,formula), or all of ARRAYPART(down,right).
 * Returns 0 if it is neither, 1 if the formula follows, 2, or -1. */
static int of_array(void)
{
    u16 v[2], n, start = P.i;
    u32 x;
    u8 part, k, *p;

    part = gus_strnicmp(P.s + P.i, "ARRAYPART(", 10) == 0;
    if (!part && gus_strnicmp(P.s + P.i, "ARRAY(", 6))
        return 0;
    P.i = (u16)(P.i + (part ? 10 : 6));
    for (k = 0; k < 2; k++) {
        x = 0;
        for (n = 0; gus_isdigit(ch(P.i)) && n < 5; n++, P.i++)
            x = x * 10 + (u32)(ch(P.i) - '0');
        if (n == 0 || x > FM_ROWS || ch(P.i) != (part && k ? ')' : ','))
            return fail(FMP_ARGS, start);
        v[k] = (u16)x;
        P.i++;
    }
    if (part ? v[0] > P.at->row || v[1] > P.at->col
        : v[0] == 0 || v[1] == 0 || (u32)v[0] * v[1] > FM_ARRAY_MAX ||
          P.at->row + v[0] > FM_ROWS || P.at->col + v[1] > FM_COLS)
        return fail(FMP_ARGS, start);
    p = emit((u8)(part ? OP_PART : OP_MATRIX), 4);
    if (!p)
        return -1;
    gus_put16(p + 1, v[0]);
    gus_put16(p + 3, v[1]);
    while (P.len > P.i && ch((u16)(P.len - 1)) == ' ')
        P.len--;
    if (part)
        return P.i < P.len ? fail(FMP_SYNTAX, P.i) : 2;
    if (P.len <= P.i || ch((u16)(P.len - 1)) != ')')
        return fail(FMP_PAREN, start);
    P.len--;
    return 1;
}

int fm_compile(const FmHost *h, const FmCell *at, const char *src, u8 *code,
               u16 *len, FmError *err)
{
    int operand_next = 1, rc = 0;

    memset(&P, 0, offsetof(struct Parser, wait));
    P.h = h;
    P.at = at;
    P.s = src;
    P.code = code;
    P.len = (u16)strlen(src);
    while (ch(P.i) == ' ')
        P.i++;
    if (ch(P.i) == '=')
        P.i++;
    while (ch(P.i) == ' ')
        P.i++;
    if (P.len >= FM_SRC_MAX)
        rc = fail(FMP_LONG, FM_SRC_MAX - 1);
    else if ((ch(P.i) | 0x20) == 'a') {
        rc = of_array();
        if (rc == 2)
            operand_next = 0;
    }
    while (rc >= 0) {
        while (ch(P.i) == ' ')
            P.i++;
        if (P.i >= P.len && !operand_next)
            break;
        if (operand_next) {
            rc = want_operand();
            if (rc == 1)
                operand_next = 0;
        } else {
            rc = want_operator();
            if (rc == 1)
                operand_next = 1;
        }
    }
    if (rc >= 0 && flush(1) == 0 && P.waits > 0)
        fail(FMP_PAREN, P.wait[P.waits - 1].pos);
    if (P.n == 0 && P.i >= P.len && P.waits == 0 && P.why == FMP_SYNTAX)
        P.why = FMP_EMPTY;
    if (err) {
        err->why = P.why;
        err->pos = P.why ? P.where : 0;
    }
    *len = P.n;
    return P.why ? GE_FORMAT : GE_OK;
}

int fm_ref_text(const FmHost *h, const FmCell *at, const char *s, u16 len,
                u8 *room, FmRange *r)
{
    char t[112];
    u16 n, pos = 0;

    while (len && *s == ' ') {
        s++;
        len--;
    }
    while (len && s[len - 1] == ' ')
        len--;
    if (len == 0 || len >= sizeof t || *s == '=')
        return 0;
    memcpy(t, s, len);
    t[len] = '\0';
    if (fm_compile(h, at, t, room, &n, NULL) || n == 0 ||
        !((*room & OP_REF) || *room == OP_NAME) || fm_op_len(room) != n)
        return 0;
    return fm_code_refs(h, at, room, n, &pos, r);
}

int fm_cell_parse(const char *s, u16 len, FmCell *c)
{
    char b[12];                 /* $IV$8192, and what follows it */
    u16 n = GUS_MIN(len, 11);
    u8 abs;

    memcpy(b, s, n);
    b[n] = '\0';
    P.s = b;
    n = cell_at(0, &c->row, &c->col, &abs);
    P.s = NULL;
    return (int)n;
}
