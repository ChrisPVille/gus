/* caexpwk.c -- writing WK1, the files of 1-2-3 Release 2 (CA-19).
 *
 * A formula is read from its text, by precedence, and put out in reverse
 * Polish form. One with something that 1-2-3 has not is written as its value.
 * INT and MOD of negative numbers are something else there. */
#include "ca_int.h"
#include "ca_more.h"

#ifndef GUS_DOS
#include "cawk1.h"

#define CODE_MAX 1200
#define NESTED 60               /* calls of expr() inside each other */

typedef struct Wk1Out {
    CaBook *b;
    u8 sheet;
    u16 row, col;
    const char *s;              /* what is left of the formula */
    u8 deep;
    u8 bad;
    u16 n;
    u8 code[CODE_MAX];
    char text[FM_SRC_MAX];
} Wk1Out;

static void put16(IoWr *w, u16 v)
{
    io_putc(w, v & 255);
    io_putc(w, v >> 8);
}

static void byte(Wk1Out *o, u8 c)
{
    if (o->n < CODE_MAX)
        o->code[o->n++] = c;
    else
        o->bad = 1;
}

static void word(Wk1Out *o, u16 v)
{
    byte(o, (u8)v);
    byte(o, (u8)(v >> 8));
}

static void number(Wk1Out *o, const FmNum *x)
{
    u8 p[8];
    i32 v;
    u16 i;

    if (fm_to_i32(x, &v) == FM_EXACT && v >= -32768L && v <= 32767L) {
        byte(o, WO_INT);
        word(o, (u16)v);
        return;
    }
    byte(o, WO_CONST);
    ca_exp_double(p, x);
    for (i = 0; i < 8; i++)
        byte(o, p[i]);
}

static void whole_number(Wk1Out *o, i16 v)
{
    byte(o, WO_INT);
    word(o, (u16)v);
}

static void expr(Wk1Out *o, int least);

/* ================= operands ================= */

/* One part of a place: with $ as it is, else as a distance. */
static void place(Wk1Out *o, const FmCell *c, int fixed_col, int fixed_row)
{
    word(o, (u16)(fixed_col ? c->col
                  : 0x8000U | ((u16)(c->col - o->col) & 0x3FFF)));
    word(o, (u16)(fixed_row ? c->row
                  : 0x8000U | ((u16)(c->row - o->row) & 0x3FFF)));
}

/* A cell at o->s, moved over. 0: there is none. */
static int cell(Wk1Out *o, FmCell *c, int *fixed_col, int *fixed_row)
{
    const char *s = o->s, *p;
    const int n = fm_cell_parse(s, (u16)GUS_MIN(strlen(s), 12), c);

    if (n == 0 || gus_isalnum((u8)s[n]) || s[n] == '_' || s[n] == '.' ||
        s[n] == '(' || s[n] == '!')
        return 0;
    *fixed_col = *s == '$';
    for (p = s + 1; p < s + n && *p != '$'; p++)
        ;
    *fixed_row = p < s + n;
    o->s += n;
    return 1;
}

static int reference(Wk1Out *o)
{
    FmCell a, b;
    int ca, ra, cb, rb;
    u16 at = o->n;

    if (!cell(o, &a, &ca, &ra))
        return 0;
    byte(o, WO_CELL);
    place(o, &a, ca, ra);
    if (*o->s == ':') {
        o->s++;
        if (!cell(o, &b, &cb, &rb)) {
            o->bad = 1;
            return 1;
        }
        if (!o->bad)
            o->code[at] = WO_RANGE;
        place(o, &b, cb, rb);
    }
    return 1;
}

/* Exchanges the code of arguments: theirs number how[i] is our argument i. */
static void order(Wk1Out *o, const u16 *at, const char *how, u16 k)
{
    u8 *t;
    u16 i, j, n = at[0];

    t = mem_palloc((u16)(at[k] - at[0] + 1));
    if (t == NULL) {
        o->bad = 1;
        return;
    }
    memcpy(t, o->code + at[0], (u16)(at[k] - at[0]));
    for (j = 0; j < k; j++) {
        for (i = 0; how[i] != (char)('0' + j); i++)
            ;
        memcpy(o->code + n, t + (at[i] - at[0]), (u16)(at[i + 1] - at[i]));
        n = (u16)(n + at[i + 1] - at[i]);
    }
    mem_pfree(t);
}

static void function(Wk1Out *o, const char *name, u16 len)
{
    const Wk1Fn *t = NULL;
    u16 at[FM_ARGS_MAX + 1], k = 0, i;
    const int logic = (len == 3 && memcmp(name, "AND", 3) == 0) ||
        (len == 2 && memcmp(name, "OR", 2) == 0);
    const int not = len == 3 && memcmp(name, "NOT", 3) == 0;
    const int date = len == 4 && memcmp(name, "DATE", 4) == 0;

    for (i = 0; i < ca_wk1_fns && t == NULL; i++)
        if (strlen(ca_wk1_fn[i].name) == len &&
            memcmp(ca_wk1_fn[i].name, name, len) == 0)
            t = &ca_wk1_fn[i];
    if (t == NULL && !logic && !not) {
        o->bad = 1;
        return;
    }
    o->s++;                             /* the parenthesis */
    at[0] = o->n;
    while (*o->s != ')' && !o->bad) {
        if (k == FM_ARGS_MAX || *o->s == ',' || *o->s == 0) {
            o->bad = 1;                 /* one is left out */
            return;
        }
        if (date && k == 0 && gus_isdigit((u8)*o->s)) {
            i32 year;

            /* 1-2-3 counts years from 1900 */
            i = (u16)gus_atoi(o->s, &year);
            if (o->s[i] != ',' || year > 3799) {
                o->bad = 1;
                return;
            }
            whole_number(o, (i16)(year >= 1900 ? year - 1900 : year));
            o->s += i;
        } else {
            expr(o, 1);
            if (date && k == 0) {
                whole_number(o, 1900);
                byte(o, WO_SUB);
            }
        }
        if (t != NULL && k < 8 && (t->plus >> k & 1)) {
            whole_number(o, 1);
            byte(o, WO_SUB);
        }
        if (logic && k > 0)
            byte(o, (u8)(len == 3 ? WO_AND : WO_OR));
        at[++k] = o->n;
        if (*o->s == ',')
            o->s++;
        else if (*o->s != ')')
            o->bad = 1;
    }
    o->s++;
    if (o->bad)
        return;
    if (logic || not) {
        if (k == 0)
            o->bad = 1;
        if (not)
            byte(o, WO_NOT);
        return;
    }
    if ((t->args >= 0 && k != (u16)t->args) || (t->args < 0 && k == 0)) {
        o->bad = 1;
        return;
    }
    if (*t->order)
        order(o, at, t->order, k);
    byte(o, t->op);
    if (t->args < 0)
        byte(o, (u8)k);
    if (t->neg)
        byte(o, WO_NEG);
    if (t->add) {                       /* ours is theirs - add */
        whole_number(o, (i16)-t->add);
        byte(o, WO_ADD);
    }
}

static void operand(Wk1Out *o)
{
    const char *s = o->s;
    char name[FM_NAME_MAX + 1];
    FmNum x;
    FmRange r;
    FmCell c;
    int n, id;
    u16 k = 0;

    if (*s == '-') {
        o->s++;
        operand(o);
        byte(o, WO_NEG);
        return;
    }
    if (*s == '(') {
        o->s++;
        expr(o, 1);
        if (*o->s != ')')
            o->bad = 1;
        else
            o->s++;
        byte(o, WO_PAREN);
    } else if (*s == '"') {
        byte(o, WO_TEXT);
        for (s++; *s && (*s != '"' || s[1] == '"'); s++) {
            if (*s == '"')
                s++;
            byte(o, (u8)*s);
        }
        byte(o, 0);
        o->s = *s ? s + 1 : s;
    } else if (gus_isdigit((u8)*s) || *s == '.') {
        n = fm_num_parse(s, (u16)strlen(s), &x);
        if (n <= 0) {
            o->bad = 1;
            return;
        }
        number(o, &x);
        o->s += n;
    } else if (*s == '#') {
        byte(o, (u8)(memcmp(s, "#N/A", 4) == 0 ? 0x1F : 0x20));
        for (o->s++; gus_isalnum((u8)*o->s) ||
                 (*o->s && strchr("/!?", *o->s) != NULL); o->s++)
            ;
    } else if (!reference(o)) {
        while (gus_isalnum((u8)s[k]) || s[k] == '_' || s[k] == '.')
            k++;
        if (k == 0 || k > FM_NAME_MAX || s[k] == '!') {
            o->bad = 1;                 /* another sheet, an array */
            return;
        }
        memcpy(name, s, k);
        name[k] = 0;
        o->s += k;
        id = ca_name_find(o->b, name, k);
        if (s[k] == '(') {
            function(o, name, k);
        } else if (strcmp(name, "TRUE") == 0 || strcmp(name, "FALSE") == 0) {
            byte(o, (u8)(name[0] == 'T' ? 0x34 : 0x33));
        } else if (id >= 0 && ca_name(o->b, (u16)id)->set) {
            r = ca_name(o->b, (u16)id)->r;
            if (r.sheet != o->sheet) {
                o->bad = 1;
                return;
            }
            c.sheet = r.sheet;
            c.row = r.r0;
            c.col = r.c0;
            byte(o, (u8)(r.r0 == r.r1 && r.c0 == r.c1 ? WO_CELL : WO_RANGE));
            place(o, &c, 1, 1);
            if (r.r0 != r.r1 || r.c0 != r.c1) {
                c.row = r.r1;
                c.col = r.c1;
                place(o, &c, 1, 1);
            }
        } else {
            o->bad = 1;
        }
    }
    for (; *o->s == '%'; o->s++) {
        whole_number(o, 100);
        byte(o, WO_DIV);
    }
}

/* Operators that bind at least as strongly as `least`. */
static void expr(Wk1Out *o, int least)
{
    char c;
    u8 op;
    int prec, two;

    if (++o->deep > NESTED)
        o->bad = 1;
    if (!o->bad)
        operand(o);
    while (!o->bad) {
        c = *o->s;
        two = (c == '<' && (o->s[1] == '=' || o->s[1] == '>')) ||
            (c == '>' && o->s[1] == '=');
        prec = c == '^' ? 5 : c == '*' || c == '/' ? 4 : c == '+' || c == '-'
            ? 3 : c == '&' ? 2 : c == '=' || c == '<' || c == '>' ? 1 : 0;
        if (prec == 0 || prec < least)
            break;
        op = (u8)(c == '^' ? WO_POW : c == '*' ? WO_MUL : c == '/' ? WO_DIV
                  : c == '+' ? WO_ADD : c == '-' ? WO_SUB : c == '&' ? WO_CAT
                  : c == '=' ? WO_EQ : c == '<' ? WO_LT : WO_GT);
        if (two)
            op = (u8)(o->s[1] == '>' ? WO_NE : c == '<' ? WO_LE : WO_GE);
        o->s += 1 + two;
        expr(o, prec + 1);
        byte(o, op);
    }
    o->deep--;
}

/* ================= cells ================= */

/* 1 if one of the characters of set is in s. */
static int has(const char *s, const char *set)
{
    for (; *s; s++)
        if (strchr(set, *s) != NULL)
            return 1;
    return 0;
}

/* The byte for a number format of ours. */
static u8 format_of(const char *f)
{
    static const struct {
        const char *fmt;
        u8 code;
    } dates[] = {
        { "dd-mmm-yy", 0x72 }, { "dd-mmm", 0x73 }, { "mmm-yy", 0x74 },
        { "hh:mm:ss", 0x77 }, { "hh:mm", 0x78 }, { "mm/dd/yy", 0x79 },
        { "mm/dd", 0x7A }, { "yyyy-mm-dd", 0x72 }, { "yyyy-mm-dd hh:mm", 0x72 },
        { "d.m.yyyy", 0x72 }, { "m/d/yyyy", 0x79 }, { "h:mm", 0x78 }
    };
    const char *p;
    u8 n = 0, kind;
    u16 i;

    if (*f == 0 || gus_stricmp(f, "General") == 0)
        return WF_GENERAL;
    for (i = 0; i < GUS_COUNT(dates); i++)
        if (gus_stricmp(f, dates[i].fmt) == 0)
            return dates[i].code;
    if (has(f, "yYdDhH"))
        return 0x72;
    p = strchr(f, '.');
    if (p != NULL)
        for (p++; *p == '0' || *p == '#'; p++)
            n++;
    kind = (u8)(strchr(f, '%') != NULL ? WF_PERCENT
                : strchr(f, 'E') != NULL ? WF_SCI
                : strchr(f, '$') != NULL ? WF_CURRENCY
                : strchr(f, ',') != NULL ? WF_COMMA : WF_FIXED);
    return (u8)(kind | GUS_MIN(n, 15));
}

static void head(IoWr *w, u16 type, u16 len, u8 fmt, u16 row, u16 col)
{
    put16(w, type);
    put16(w, len);
    io_putc(w, fmt);
    put16(w, col);
    put16(w, row);
}

static void text(IoWr *w, const char *s, u16 n)
{
    for (; n > 0; n--, s++)
        io_putc(w, (u8)*s == 0 ? ' ' : (u8)*s);
    io_putc(w, 0);
}

static void put_cell(Wk1Out *o, IoWr *w, const FmRange *r, u16 row, u16 col,
                     CaCell *c)
{
    const CaLook *l = ca_look_get(o->b, ca_look_at(o->b->sheet[o->sheet], col,
                                                   c->look));
    const u8 fmt = format_of(ca_format_at(o->b, o->b->sheet[o->sheet],
                                           col, c));
    FmCell at;
    FmNum x;
    u8 num[8];
    int formula = 0;

    at.sheet = o->sheet;
    at.row = row;
    at.col = (u8)col;
    o->row = row;
    o->col = col;
    row = (u16)(row - r->r0);
    col = (u16)(col - r->c0);
    if ((c->flags & CE_FORMULA) &&
        fm_source(&o->b->host, &at, c->code, c->clen, o->text) == GE_OK) {
        o->s = o->text + 1;
        o->n = 0;
        o->bad = o->deep = 0;
        expr(o, 1);
        byte(o, WO_END);
        /* only if all the file has the places it names */
        formula = !o->bad && *o->s == 0 && r->r0 == 0 && r->c0 == 0;
    }
    memset(&x, 0, sizeof x);
    if (c->v.type == FMV_INT || c->v.type == FMV_NUM)
        fm_val_num(&c->v, &x);
    else if (c->v.type == FMV_BOOL)
        fm_from_i32(&x, c->v.err);
    ca_exp_double(num, &x);
    if (formula) {
        head(w, WK_FORMULA, (u16)(15 + o->n), fmt, row, col);
        io_write(w, num, 8);
        put16(w, o->n);
        io_write(w, o->code, o->n);
        if (c->v.type == FMV_TEXT) {
            head(w, WK_STRING, (u16)(6 + c->v.len), fmt, row, col);
            text(w, c->v.u.t, c->v.len);
        }
    } else if (c->v.type == FMV_TEXT) {
        head(w, WK_LABEL, (u16)(7 + c->v.len), fmt, row, col);
        io_putc(w, (l->bits & CL_ALIGN) == FM_ALIGN_RIGHT ? '"'
                : (l->bits & CL_ALIGN) == FM_ALIGN_CENTER ? '^' : '\'');
        text(w, c->v.u.t, c->v.len);
    } else if (c->v.type == FMV_ERR) {  /* @NA or @ERR */
        static const u8 end[1] = { WO_END };

        head(w, WK_FORMULA, 17, fmt, row, col);
        io_write(w, num, 8);
        put16(w, 2);
        io_putc(w, c->v.err == FME_NA ? 0x1F : 0x20);
        io_write(w, end, 1);
    } else if (c->v.type == FMV_INT && c->v.u.i >= -32768L &&
               c->v.u.i <= 32767L) {
        head(w, WK_INT, 7, fmt, row, col);
        put16(w, (u16)c->v.u.i);
    } else if (c->v.type != FMV_EMPTY) {
        head(w, WK_NUM, 13, fmt, row, col);
        io_write(w, num, 8);
    }
}

static void put_names(CaBook *b, const FmRange *r, IoWr *w)
{
    const CaName *t;
    u16 i, k, n;

    for (i = 0; i < b->nnames; i++) {
        t = ca_name(b, i);
        n = (u16)strlen(t->name);
        if (!t->set || t->r.sheet != r->sheet || n > 15 || r->r0 || r->c0)
            continue;
        put16(w, WK_NAME);
        put16(w, 24);
        for (k = 0; k < 16; k++)
            io_putc(w, k < n ? t->name[k] : 0);
        put16(w, t->r.c0);
        put16(w, t->r.r0);
        put16(w, t->r.c1);
        put16(w, t->r.r1);
    }
}

int ca_wk1_save(CaBook *b, u8 sheet, const FmRange *r, IoWr *w)
{
    Wk1Out *o = mem_pcalloc(sizeof *o);
    CaSheet *s = b->sheet[sheet];
    FmCell at;
    CaCell c;
    u16 i;
    u8 flags;

    if (o == NULL)
        return GE_NOMEM;
    o->b = b;
    o->sheet = sheet;
    put16(w, WK_BOF);
    put16(w, 2);
    put16(w, WK1_VERSION);
    put16(w, WK_RANGE);
    put16(w, 8);
    put16(w, 0);
    put16(w, 0);
    put16(w, (u16)(r->c1 - r->c0));
    put16(w, (u16)(r->r1 - r->r0));
    for (i = r->c0; i <= r->c1; i++) {
        put16(w, WK_WIDTH);
        put16(w, 3);
        put16(w, (u16)(i - r->c0));
        io_putc(w, ca_col_width(s, i));
    }
    put_names(b, r, w);
    at.sheet = sheet;
    at.row = r->r0;
    at.col = r->c0;
    while (at.row <= r->r1 && ca_st_next(&s->st, r, &at, CA_FILLED, &flags)) {
        (void)ca_st_read(&s->st, at.row, at.col, &c);
        put_cell(o, w, r, at.row, at.col, &c);
        if (at.col < r->c1) {
            at.col++;
        } else {
            at.col = r->c0;
            at.row++;
        }
    }
    put16(w, WK_EOF);
    put16(w, 0);
    mem_pfree(o);
    return GE_OK;
}

#else
typedef int ca_wk1_none;
#endif
