/* fmtext.c -- code back to text. */
#include "form_int.h"

static const char err_names[FME_COUNT_][8] = {
    "", "#DIV/0!", "#VALUE!", "#REF!", "#NAME?", "#NUM!", "#N/A", "#CIRC!",
    "#LITE!"
};

const char *fm_err_text(int err)
{
    return err > 0 && err < FME_COUNT_ ? err_names[err] : "";
}

int fm_col_name(u16 col, char *buf)
{
    int n = 0;
    char c = 'A' - 1;

    /* at most 9 times: less than a division */
    for (; col >= 26; col = (u16)(col - 26))
        c++;
    if (c >= 'A')
        buf[n++] = c;
    buf[n++] = (char)('A' + col);
    buf[n] = '\0';
    return n;
}

/* Two digits at a time: a division takes 140 cycles of the 68010. */
static const char pairs[201] =
    "00010203040506070809101112131415161718192021222324"
    "25262728293031323334353637383940414243444546474849"
    "50515253545556575859606162636465666768697071727374"
    "75767778798081828384858687888990919293949596979899";

static char *put_pair(char *p, u16 v)
{
    const char *s = pairs + v + v;

    *p++ = *s++;
    *p++ = *s;
    return p;
}

/* A number below 10,000, with all four digits. */
static char *put_four(char *p, u16 v)
{
    u32 d = fm_divu(v, 100);

    return put_pair(put_pair(p, (u16)d), (u16)(d >> 16));
}

int fm_utext(u32 v, char *buf)
{
    u16 group[2], w;
    char *p = buf;
    u32 d;
    u8 k = 0;

    while (v > 0xFFFFUL) {              /* four digits off the end */
        d = fm_divu(v >> 16, 10000);
        w = (u16)d;
        d = fm_divu((d & 0xFFFF0000UL) | (u16)v, 10000);
        group[k++] = (u16)(d >> 16);
        v = (u32)w << 16 | (u16)d;
    }
    w = (u16)v;
    if (w < 10) {
        *p++ = (char)('0' + w);
    } else if (w < 100) {
        p = put_pair(p, w);
    } else if (w >= 10000) {
        d = fm_divu(w, 10000);
        *p++ = (char)('0' + (u16)d);
        p = put_four(p, (u16)(d >> 16));
    } else if (w >= 1000) {
        p = put_four(p, w);
    } else {
        d = fm_divu(w, 100);
        *p++ = (char)('0' + (u16)d);
        p = put_pair(p, (u16)(d >> 16));
    }
    while (k > 0)
        p = put_four(p, group[--k]);
    *p = '\0';
    return (int)(p - buf);
}

typedef struct Text {
    char *p;
    u16 n;
    int full;
} Text;

/* Puts len bytes in at `at`. */
static void insert(Text *t, u16 at, const char *s, u16 len)
{
    if (t->full || t->n + len >= FM_SRC_MAX) {
        t->full = 1;
        return;
    }
    if (len == 1) {                     /* mostly: an operator, a bracket */
        char *p = t->p + t->n;

        for (; at < t->n; at++, p--)
            *p = p[-1];
        *p = *s;
        t->n++;
        return;
    }
    if (at < t->n)
        memmove(t->p + at + len, t->p + at, (u16)(t->n - at));
    memcpy(t->p + at, s, len);
    t->n = (u16)(t->n + len);
}

static void add(Text *t, const char *s)
{
    insert(t, t->n, s, (u16)strlen(s));
}

static void add_cell(Text *t, u16 row, u8 col, int row_abs, int col_abs)
{
    char tmp[12], *b;
    int n = 0;

    /* directly into the text if there is room for the longest one */
    b = t->n + sizeof tmp < FM_SRC_MAX ? t->p + t->n : tmp;

    if (col_abs)
        b[n++] = '$';
    n += fm_col_name(col, b + n);
    if (row_abs)
        b[n++] = '$';
    n += fm_utext((u32)row + 1, b + n);
    if (t->full || t->n + n >= FM_SRC_MAX) {
        t->full = 1;
        return;
    }
    if (b == tmp)
        memcpy(t->p + t->n, tmp, (u16)n);
    t->n = (u16)(t->n + n);
}

/* The name of a sheet, in quotes if it needs them. */
static void add_sheet(Text *t, const FmHost *h, u8 sheet)
{
    char name[FM_NAME_MAX + 1];
    const char *s;
    FmCell c;
    int plain;

    name[0] = '\0';
    if (h->sheet_name)
        h->sheet_name(h->ctx, sheet, name);
    plain = gus_isalpha((u8)name[0]) || name[0] == '_';
    for (s = name; *s; s++)
        if (!gus_isalnum((u8)*s) && *s != '_')
            plain = 0;
    if (fm_cell_parse(name, (u16)strlen(name), &c) == (int)strlen(name))
        plain = 0;
    if (plain) {
        add(t, name);
    } else {
        add(t, "'");
        for (s = name; *s; s++) {
            if (*s == '\'')
                add(t, "'");
            insert(t, t->n, s, 1);
        }
        add(t, "'");
    }
    add(t, "!");
}

static void add_ref(Text *t, const FmHost *h, const FmCell *at, const u8 *p)
{
    RefAt r;

    if (!fm_ref_get(p, at, &r)) {
        add(t, "#REF!");
        return;
    }
    if (*p & REF_SHEET)
        add_sheet(t, h, r.sheet);
    add_cell(t, r.r[0], r.c[0], *p & REF_ROW, *p & REF_COL);
    if (IS_AREA(*p)) {
        add(t, ":");
        add_cell(t, r.r[1], r.c[1], *p & REF_ROW2, *p & REF_COL2);
    }
}

/* An operand that is not a reference. */
static void add_operand(Text *t, const FmHost *h, const u8 *p)
{
    char b[FM_NAME_MAX + 1];
    FmNum n;
    u16 i;

    b[0] = '\0';
    switch (*p) {
    case OP_INT8:
        gus_itoa((i8)p[1], b);
        break;
    case OP_INT16:
        gus_itoa((i16)gus_get16(p + 1), b);
        break;
    case OP_INT32:
        gus_itoa((i32)gus_get32(p + 1), b);
        break;
    case OP_NUM:
        n.hi = gus_get32(p + 1);
        n.lo = gus_get32(p + 5);
        fm_num_text(&n, b);
        break;
    case OP_BOOL:
        add(t, p[1] ? "TRUE" : "FALSE");
        return;
    case OP_ERR:
        add(t, fm_err_text(p[1]));
        return;
    case OP_NAME:
        if (h->name_text)
            h->name_text(h->ctx, gus_get16(p + 1), b);
        break;
    case OP_BADNAME:
        insert(t, t->n, (const char *)p + 2, p[1]);
        return;
    case OP_STR:
        add(t, "\"");
        for (i = 0; i < p[1]; i++) {
            if (p[2 + i] == '"')
                add(t, "\"");
            insert(t, t->n, (const char *)p + 2 + i, 1);
        }
        add(t, "\"");
        return;
    default:                        /* OP_NONE */
        return;
    }
    add(t, b);
}

/* An array constant. */
static void add_list(Text *t, const FmHost *h, const u8 *p)
{
    const u8 *end = p + fm_op_len(p);
    u8 cols = p[4], i = 0;

    add(t, "{");
    for (p += 5; p < end; p += fm_op_len(p)) {
        add_operand(t, h, p);
        if (++i == cols)
            i = 0;
        if (p + fm_op_len(p) < end)
            add(t, i ? "," : ";");
    }
    add(t, "}");
}

int fm_source(const FmHost *h, const FmCell *at, const u8 *code, u16 len,
              char *buf)
{
    static const char ops[OP_GE - OP_ADD + 1][3] = {
        "+", "-", "*", "/", "^", "&", "=", "<>", "<", "<=", ">", ">="
    };
    /* where the text of each value begins; an IF holds two more of them than
     * the evaluation has values */
    u16 start[FM_STACK_MAX + 2 * FM_NEST_MAX + 2];
    const u8 *p, *name;
    const char *s;
    u8 sp = 0, argc, i;
    u16 first, n;
    Text t;

    t.p = buf;
    t.n = 1;
    t.full = 0;
    buf[0] = '=';
    if (len >= 5 && (*code == OP_MATRIX || *code == OP_PART)) {
        add(&t, *code == OP_MATRIX ? "ARRAY(" : "ARRAYPART(");
        t.n = (u16)(t.n + fm_utext(gus_get16(code + 1), buf + t.n));
        add(&t, ",");
        t.n = (u16)(t.n + fm_utext(gus_get16(code + 3), buf + t.n));
        add(&t, *code == OP_MATRIX ? "," : ")");
    }
    for (p = code; p < code + len; p += fm_op_len(p)) {
        u8 op = *p;

        if (IS_REF(op) || IS_AREA(op)) {
            start[sp++] = t.n;
            add_ref(&t, h, at, p);
        } else if (IS_BINARY(op)) {
            s = ops[op - OP_ADD];
            sp--;
            insert(&t, start[sp], s, (u16)strlen(s));
        } else if (op == OP_NEG || op == OP_PLUS) {
            insert(&t, start[sp - 1], op == OP_NEG ? "-" : "+", 1);
        } else if (op == OP_PCT) {
            add(&t, "%");
        } else if (op == OP_PAREN) {
            insert(&t, start[sp - 1], "(", 1);
            add(&t, ")");
        } else if (op == OP_FUNC || op == OP_BADFUNC) {
            if (op == OP_FUNC) {
                argc = p[2];
                s = p[1] == FN_IF ? fm_if_def.name
                    : fm_func_def(p[1])->name;
                n = (u16)strlen(s);
                if (p[1] == FN_IF) {    /* always three on the stack */
                    sp--;
                    if (argc == 2)      /* the FALSE that nobody wrote */
                        t.n = start[sp];
                    else
                        sp++;
                }
            } else {
                argc = p[1];
                name = p + 3;
                s = (const char *)name;
                n = p[2];
            }
            first = argc ? start[sp - argc] : t.n;
            for (i = 1; i < argc; i++)
                insert(&t, start[sp - i], ",", 1);
            insert(&t, first, "(", 1);
            insert(&t, first, s, n);
            add(&t, ")");
            sp = (u8)(sp - argc);
            start[sp++] = first;
        } else if (op == OP_LIST) {
            start[sp++] = t.n;
            add_list(&t, h, p);
        } else if (op != OP_JF && op != OP_JMP && op != OP_MATRIX &&
                   op != OP_PART && op != OP_ARRAY) {
            start[sp++] = t.n;
            add_operand(&t, h, p);
        }
    }
    if (len && *code == OP_MATRIX)
        add(&t, ")");
    buf[t.n] = '\0';
    return t.full ? GE_TOOBIG : GE_OK;
}
