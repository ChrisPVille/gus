/* t_form.c -- formulas: the conformance vectors, text and code, errors of the
 * parser, evaluation in slices, copying, inserting and deleting. */
#include "t_form.h"

static char text[FM_TEXT_MAX + 8], other[FM_SRC_MAX];
static u8 code[FM_CODE_MAX], code2[FM_CODE_MAX];

/* ---- the vectors ---- */

typedef struct Vector {
    char kind;
    const char *a, *b;
} Vector;

#define S(cell, t) { 'S', cell, t },
#define V(f, v) { 'V', f, v },
#define A(f, v) { 'A', f, v },
static const Vector vectors[] = {
#include "../data/form/conform.inc"
    { 0, NULL, NULL }
};
#undef S
#undef V
#undef A

/* The checksum of all results. After a change of conform.inc take the new one
 * from the message of the host, if nothing else fails there. */
#define T_FORM_CRC 884953070UL
static u32 crc;

static int equal(char kind, const char *got, const char *want)
{
    FmVal a, b;
    char x[32], y[32];

    if (strcmp(got, want) == 0)
        return 1;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    a.type = b.type = FMV_NUM;
    if (fm_num_parse(got, (u16)strlen(got), &a.u.n) != (int)strlen(got) ||
        fm_num_parse(want, (u16)strlen(want), &b.u.n) != (int)strlen(want))
        return 0;
    if (kind != 'A')                    /* two of 17 digits can be right */
        return a.u.n.hi == b.u.n.hi && a.u.n.lo == b.u.n.lo;
    fm_format(&a, "0.00000000000000E+000", 0, x, sizeof x, NULL);
    fm_format(&b, "0.00000000000000E+000", 0, y, sizeof y, NULL);
    return strcmp(x, y) == 0;
}

/* One formula: compiled, evaluated, evaluated in single steps, shown as text
 * and compiled again. */
static void one_vector(const Vector *t)
{
    static const FmCell at = { 0, 15, 0 };
    FmError err;
    FmCell need;
    u16 len, len2, budget, n = 0;
    int rc;

    gt_checks++;
    rc = fm_compile(&t_host, &at, t->a, code, &len, &err);
    if (rc) {
        GT_FAIL_AT();
        printf("%s: not compiled: %d at %d\n", t->a, err.why, err.pos);
        return;
    }
    t_show(fm_eval_now(t_eval, &at, code, len), text);
    crc = gus_crc32(crc, (const u8 *)text, (u16)strlen(text));
    if (!equal(t->kind, text, t->b)) {
        GT_FAIL_AT();
        printf("%s gives %s, not %s\n", t->a, text, t->b);
    }
    /* the same in slices of one operation */
    strcpy(other, text);
    fm_eval_begin(t_eval, &at, code, len);
    do {
        budget = 1;
        rc = fm_eval_run(t_eval, &budget);
        n++;
    } while (rc == FM_MORE && n < 10000);
    fm_eval_need(t_eval, &need);
    CHECK_EQ(rc, FM_DONE);
    t_show(fm_eval_result(t_eval), text);
    CHECK_STR(text, other);
    /* text and back */
    CHECK_EQ(fm_source(&t_host, &at, code, len, other), GE_OK);
    rc = fm_compile(&t_host, &at, other, code2, &len2, &err);
    if (rc || len2 != len || memcmp(code, code2, len) != 0) {
        GT_FAIL_AT();
        printf("%s shown as %s\n", t->a, other);
    }
}

static void run_vectors(void)
{
    const Vector *t;

    crc = 0;
    for (t = vectors; t->kind; t++)
        if (t->kind == 'S')
            t_type(t->a, t->b);
    CHECK_EQ(t_calc_naive(), 0);
    for (t = vectors; t->kind; t++)
        if (t->kind != 'S')
            one_vector(t);
    CHECK_EQ(t_nomem, 0);
}

static void test_vectors(void)
{
    const FmArith *card = os_fpu_arith();
    FmArith plain;

    /* Every bit of every result is the same on all machines, unless a card
     * does the functions. */
    if (card) {
        plain = *card;
        plain.func = NULL;
        plain.power = NULL;
        fm_arith_set(&plain);
    }
    run_vectors();
    CHECK_EQ(crc, T_FORM_CRC);
    fm_arith_set(card);
    if (card && card->func)
        run_vectors();
}

/* ---- text ---- */

static void shows(const char *src, const char *want)
{
    static const FmCell at = { 0, 2, 2 };
    u16 len;

    CHECK_EQ(fm_compile(&t_host, &at, src, code, &len, NULL), GE_OK);
    CHECK_EQ(fm_source(&t_host, &at, code, len, other), GE_OK);
    CHECK_STR(other, want);
}

static void test_source(void)
{
    shows("=a1+b2", "=A1+B2");
    shows("a1 + $b$2", "=A1+$B$2");
    shows("= sum( a1 : b2 , 3 )", "=SUM(A1:B2,3)");
    shows("=SUM(a1..b2)", "=SUM(A1:B2)");
    shows("=@sum(a1)", "=SUM(A1)");
    shows("=if(a1,\"x\")", "=IF(A1,\"x\")");
    shows("=if(a1,,2)", "=IF(A1,,2)");
    shows("=if(a1,if(b1,1,2),if(c1,3))", "=IF(A1,IF(B1,1,2),IF(C1,3))");
    shows("=1.50+007", "=1.5+7");
    shows("=0.1", "=0.1");
    shows("=3.14159265358979323846", "=3.141592653589793");
    shows("=1e30", "=1E+30");
    shows("=(1+2)*3%", "=(1+2)*3%");
    shows("=--1", "=--1");
    shows("=-(1)", "=-(1)");
    shows("=\"a\"\"b\"&\"\"", "=\"a\"\"b\"&\"\"");
    shows("='my data'!a1:$b2", "='My Data'!A1:$B2");
    shows("=SHEET1!A1", "=Sheet1!A1");
    shows("=TAX+Rate", "=tax+rate");
    shows("=Foo+bar(1,,2)", "=Foo+bar(1,,2)");
    shows("=pi()*true", "=PI()*TRUE");
    shows("=#n/a", "=#N/A");
    shows("=1<=2<>3>=4", "=1<=2<>3>=4");
    shows("=A1:C3", "=A1:C3");
    shows("=log10(iv8192)", "=LOG10(IV8192)");
    shows("=C3+B1", "=C3+B1");
}

static void refuses(const char *src, int why, int pos)
{
    static const FmCell at = { 0, 0, 0 };
    FmError err;
    u16 len;

    CHECK_EQ(fm_compile(&t_host, &at, src, code, &len, &err), GE_FORMAT);
    if (err.why != why || err.pos != pos) {
        GT_FAIL_AT();
        printf("%.40s: %d at %d, not %d at %d\n", src, err.why, err.pos, why,
               pos);
    }
}

static void test_parser_errors(void)
{
    u16 len, i;
    static const FmCell at = { 0, 0, 0 };

    refuses("", FMP_EMPTY, 0);
    refuses("=", FMP_EMPTY, 1);
    refuses("=1+", FMP_SYNTAX, 3);
    refuses("=*2", FMP_SYNTAX, 1);
    refuses("=1 2", FMP_SYNTAX, 3);
    refuses("=1,2", FMP_SYNTAX, 2);
    refuses("=(1,2)", FMP_SYNTAX, 3);
    refuses("=A1 B1", FMP_SYNTAX, 4);
    refuses("=1&", FMP_SYNTAX, 3);
    refuses("={1}", FMP_SYNTAX, 1);
    refuses("=1=>2", FMP_SYNTAX, 3);
    refuses("=(1+2", FMP_PAREN, 1);
    refuses("=1+2)", FMP_PAREN, 4);
    refuses("=SUM(1", FMP_PAREN, 1);
    refuses("=SUM(1,", FMP_PAREN, 7);
    refuses("=()", FMP_SYNTAX, 2);
    refuses("=ABS()", FMP_ARGS, 1);
    refuses("=ABS(1,2)", FMP_ARGS, 1);
    refuses("=1+PI(1)", FMP_ARGS, 3);
    refuses("=IF(1)", FMP_ARGS, 1);
    refuses("=IF(1,2,3,4)", FMP_ARGS, 1);
    refuses("=A1:", FMP_REF, 4);
    refuses("=A1:5", FMP_REF, 4);
    refuses("=A1:IW3", FMP_REF, 4);
    refuses("=$A$9000", FMP_REF, 1);
    refuses("=Sheet1!", FMP_REF, 8);
    refuses("=Sheet1!foo", FMP_REF, 8);
    refuses("=Sheet9!A1", FMP_SHEET, 1);
    refuses("='No'!A1", FMP_SHEET, 1);
    refuses("='My Data", FMP_SHEET, 1);
    refuses("=\"abc", FMP_STRING, 1);
    refuses("=1+\"a\"\"", FMP_STRING, 3);
    refuses("=1.2.3", FMP_NUMBER, 1);
    refuses("=12abc", FMP_NUMBER, 1);
    refuses("=1e999", FMP_NUMBER, 1);
    refuses("=.", FMP_NUMBER, 1);
    refuses("=#OOPS!", FMP_SYNTAX, 1);

    /* too long, too deep, too many */
    memset(other, ' ', sizeof other);
    other[0] = '=';
    other[FM_SRC_MAX - 2] = '1';
    other[FM_SRC_MAX - 1] = '\0';
    CHECK_EQ(fm_compile(&t_host, &at, other, code, &len, NULL), GE_OK);
    memset(other, '(', 40);
    strcpy(other + 40, "1");
    CHECK_EQ(fm_compile(&t_host, &at, other, code, &len, NULL), GE_FORMAT);
    strcpy(other, "=SUM(1");
    for (i = 0; i < 29; i++)
        strcat(other, ",1");
    strcat(other, ")");
    CHECK_EQ(fm_compile(&t_host, &at, other, code, &len, NULL), GE_OK);
    other[strlen(other) - 1] = '\0';
    strcat(other, ",1)");
    CHECK_EQ(fm_compile(&t_host, &at, other, code, &len, NULL), GE_FORMAT);
    memset(other, '-', 100);
    strcpy(other + 100, "1");
    CHECK_EQ(fm_compile(&t_host, &at, other, code, &len, NULL), GE_FORMAT);
}

/* Any bytes at all: an error or a formula, never a crash; what compiles comes
 * back the same. */
static void test_parser_noise(void)
{
    static const char *const bits[] = {
        "A1", "$B$2", "(", ")", ",", "+", "-", "*", "/", "^", "&", "=", "<",
        ">", "%", "1", "2.5", "\"x\"", "SUM(", "IF(", "A1:B3", "Sheet1!", "'",
        "\"", "#N/A", "foo", "bar(", " ", ":", "TRUE", "!", "@", "tax", "$",
        "PI()", "."
    };
    static const FmCell at = { 0, 5, 5 };
    u32 seed = 12345;
    u16 i, k, len, len2, good = 0;
#ifdef GUS_HOST
    const u16 rounds = 60000U;
#else
    const u16 rounds = 1500;
#endif

    for (i = 0; i < rounds; i++) {
        other[0] = '\0';
        seed = seed * 1103515245UL + 12345;
        for (k = (u16)(1 + (seed >> 16) % 9); k > 0; k--) {
            seed = seed * 1103515245UL + 12345;
            strcat(other, bits[(seed >> 16) % GUS_COUNT(bits)]);
        }
        if (fm_compile(&t_host, &at, other, code, &len, NULL))
            continue;
        good++;
        fm_eval_now(t_eval, &at, code, len);
        CHECK_EQ(fm_source(&t_host, &at, code, len, other), GE_OK);
        CHECK_EQ(fm_compile(&t_host, &at, other, code2, &len2, NULL), GE_OK);
        if (len != len2 || memcmp(code, code2, len) != 0) {
            GT_FAIL_AT();
            printf("not the same again: %s\n", other);
        }
    }
    CHECK(good > rounds / 50);
}

/* ---- changes of the sheet ---- */

static void copies(const char *src, const char *from, const char *to,
                   const char *want)
{
    FmCell a, b;
    u16 len;

    t_where(from, &a);
    t_where(to, &b);
    CHECK_EQ(fm_compile(&t_host, &a, src, code, &len, NULL), GE_OK);
    fm_code_copy(code, len, &a, &b);
    CHECK_EQ(fm_source(&t_host, &b, code, len, other), GE_OK);
    CHECK_STR(other, want);
}

static void test_copy(void)
{
    u16 len, len2;
    FmCell a, b;

    copies("=A1+$B$2+C$3+$D4", "E5", "F7", "=B3+$B$2+D$3+$D6");
    copies("=SUM(A1:A10)", "A11", "C11", "=SUM(C1:C10)");
    copies("=SUM(A$1:A10)", "B10", "B12", "=SUM(A$1:A12)");
    copies("=A1", "B2", "A2", "=#REF!");
    copies("=A1", "B2", "B1", "=#REF!");
    copies("=$A1", "B2", "A2", "=$A1");
    copies("=SUM(A1:B2)+1", "C3", "B3", "=SUM(#REF!)+1");
    copies("=IV8192", "A1", "A2", "=#REF!");
    copies("=IV1", "A1", "B1", "=#REF!");
    copies("='My Data'!B2", "A1", "My Data!C3", "='My Data'!D4");
    copies("=B2", "A1", "My Data!C3", "=D4");
    copies("=tax*\"A1\"", "A1", "C3", "=tax*\"A1\"");
    /* copies have equal code */
    t_where("C5", &a);
    t_where("C900", &b);
    CHECK_EQ(fm_compile(&t_host, &a, "=A5*B4+$A$1", code, &len, NULL), 0);
    CHECK_EQ(fm_compile(&t_host, &b, "=A900*B899+$A$1", code2, &len2, NULL),
             0);
    CHECK_EQ(len, len2);
    CHECK_MEM(code, code2, len);
}

static FmAdjust adj;

static void set_adj(FmAdjKind kind, const char *at, u16 n)
{
    FmCell c;

    memset(&adj, 0, sizeof adj);
    t_where(at, &c);
    adj.kind = kind;
    adj.area.sheet = c.sheet;
    adj.area.r0 = adj.area.r1 = c.row;
    adj.area.c0 = adj.area.c1 = c.col;
    adj.n = n;
}

/* A formula at `from` becomes `want`; rc is what fm_code_adjust returns. */
static void adjusts(const char *from, const char *src, const char *want,
                    int rc)
{
    FmCell at;
    u16 len;

    t_where(from, &at);
    CHECK_EQ(fm_compile(&t_host, &at, src, code, &len, NULL), GE_OK);
    CHECK_EQ(fm_code_adjust(code, len, &at, &adj), rc);
    if (rc == FM_ADJ_GONE)
        return;
    CHECK_EQ(fm_source(&t_host, &at, code, len, other), GE_OK);
    CHECK_STR(other, want);
}

static void test_insert_delete(void)
{
    set_adj(FM_ADJ_INSROWS, "A5", 2);
    adjusts("B1", "=A4+A5", "=A4+A7", FM_ADJ_CHANGED);
    adjusts("B1", "=A4", "=A4", FM_ADJ_SAME);
    adjusts("B9", "=A4+A5+A$5", "=A4+A7+A$7", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A1:A10)", "=SUM(A1:A12)", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A10:A1)", "=SUM(A12:A1)", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A5:A10)", "=SUM(A7:A12)", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A1:A4)", "=SUM(A1:A4)", FM_ADJ_SAME);
    adjusts("B1", "=A8192", "=#REF!", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A9:A8192)", "=SUM(A11:A8192)", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A1:A8192)", "=SUM(A1:A8192)", FM_ADJ_SAME);
    adjusts("My Data!B1", "=A9+Sheet1!A9", "=A9+Sheet1!A11", FM_ADJ_CHANGED);
    adjusts("B8192", "=1", "", FM_ADJ_GONE);

    set_adj(FM_ADJ_DELROWS, "A5", 3);
    adjusts("B1", "=A4+A5+A7+A8", "=A4+#REF!+#REF!+A5", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A1:A10)", "=SUM(A1:A7)", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A1:A6)", "=SUM(A1:A4)", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A6:A10)", "=SUM(A5:A7)", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A5:A7)", "=SUM(#REF!)", FM_ADJ_CHANGED);
    adjusts("B1", "=SUM(A10:$A$6)", "=SUM(A7:$A$5)", FM_ADJ_CHANGED);
    adjusts("B10", "=A9+A1", "=A6+A1", FM_ADJ_CHANGED);
    adjusts("B6", "=1", "", FM_ADJ_GONE);
    adjusts("B1", "=#REF!", "=#REF!", FM_ADJ_SAME);

    set_adj(FM_ADJ_INSCOLS, "C1", 1);
    adjusts("D1", "=B1+C1+D$1", "=B1+D1+E$1", FM_ADJ_CHANGED);
    adjusts("A1", "=SUM(A1:F1)", "=SUM(A1:G1)", FM_ADJ_CHANGED);
    adjusts("A1", "=IV1", "=#REF!", FM_ADJ_CHANGED);
    adjusts("IV1", "=1", "", FM_ADJ_GONE);

    set_adj(FM_ADJ_DELCOLS, "A1", 2);
    adjusts("D1", "=A1+B1+C1", "=#REF!+#REF!+A1", FM_ADJ_CHANGED);
    adjusts("D1", "=SUM(A1:C3)", "=SUM(A1:A3)", FM_ADJ_CHANGED);
    adjusts("D1", "=SUM(A1:B3)", "=SUM(#REF!)", FM_ADJ_CHANGED);

    set_adj(FM_ADJ_DELSHEET, "My Data!A1", 0);
    adjusts("A1", "=A2+'My Data'!A2", "=A2+#REF!", FM_ADJ_CHANGED);
    adjusts("My Data!A1", "=A2", "", FM_ADJ_GONE);
}

static void test_move(void)
{
    set_adj(FM_ADJ_MOVE, "A1", 0);
    adj.area.r1 = 1;
    adj.area.c1 = 1;            /* A1:B2 ... */
    adj.drow = 9;
    adj.dcol = 3;               /* ... to D10:E11 */
    adjusts("C5", "=A1+$B$2+C3", "=D10+$E$11+C3", FM_ADJ_CHANGED);
    adjusts("C5", "=SUM(A1:B2)", "=SUM(D10:E11)", FM_ADJ_CHANGED);
    adjusts("C5", "=SUM(A1:B3)", "=SUM(A1:B3)", FM_ADJ_SAME);
    adjusts("A1", "=B1+C3", "=E10+C3", FM_ADJ_CHANGED);
    adj.drow = -1;
    adjusts("C5", "=A1", "=#REF!", FM_ADJ_CHANGED);
}

static void test_refs(void)
{
    FmCell at;
    FmRange r;
    u16 len, pos = 0;

    t_where("C3", &at);
    CHECK_EQ(fm_compile(&t_host, &at, "=B2+SUM('My Data'!B9:A7)*sales+#REF!",
                        code, &len, NULL), GE_OK);
    CHECK_EQ(fm_code_refs(&t_host, &at, code, len, &pos, &r), 1);
    CHECK(r.sheet == 0 && r.r0 == 1 && r.r1 == 1 && r.c0 == 1 && r.c1 == 1);
    CHECK_EQ(fm_code_refs(&t_host, &at, code, len, &pos, &r), 1);
    CHECK(r.sheet == 1 && r.r0 == 6 && r.r1 == 8 && r.c0 == 0 && r.c1 == 1);
    CHECK_EQ(fm_code_refs(&t_host, &at, code, len, &pos, &r), 1);
    CHECK(r.sheet == 0 && r.r0 == 0 && r.r1 == 4 && r.c0 == 3 && r.c1 == 3);
    CHECK_EQ(fm_code_refs(&t_host, &at, code, len, &pos, &r), 0);
    CHECK_EQ(fm_code_uses_name(code, len, 1), 1);
    CHECK_EQ(fm_code_uses_name(code, len, 0), 0);
    CHECK_EQ(fm_code_volatile(code, len), 0);
    CHECK_EQ(fm_compile(&t_host, &at, "=IF(A1,NOW(),2)", code, &len, NULL),
             GE_OK);
    CHECK_EQ(fm_code_volatile(code, len), 1);
}

/* ---- functions of a module ---- */

static int fn_twice(FmCall *c)
{
    FmNum n;
    int rc = fm_arg_num(c, 0, &n);

    if (!rc)
        rc = fm_add(&n, &n, &n);
    return rc ? rc : fm_ret_num(c, &n);
}

/* The longest text of the cells. */
static int fn_longest(FmCall *c)
{
    FmVal v;
    int rc;

    while ((rc = fm_scan(c, 0, 0, &v)) == 0)
        if (v.type == FMV_TEXT && v.len > c->s.i[0])
            c->s.i[0] = v.len;
    return rc == FM_LAST ? fm_ret_int(c, c->s.i[0]) : rc;
}

static const FmFuncDef mine[] = {
    { "TWICE", 1, 1, 0, 0, fn_twice },
    { "LONGEST", 1, 1, FMF_AREA, 0, fn_longest }
};
static const FmFuncDef clash[] = { { "SUM", 1, 1, 0, 0, fn_twice } };

static void test_registry(void)
{
    static const FmCell at = { 0, 15, 0 };
    const FmFuncDef *d, *last = NULL;
    u16 i, len;

    for (i = 0; (d = fm_func_at(i)) != NULL; i++) {
        if (last && strcmp(last->name, d->name) >= 0) {
            GT_FAIL_AT();
            printf("%s before %s\n", last->name, d->name);
        }
        last = d;
    }
    CHECK(i > 100);
    CHECK_EQ(fm_func_add(clash, 1), GE_EXISTS);
    CHECK_EQ(fm_func_add(mine, 2), GE_OK);
    CHECK(fm_func_at(i) == &mine[0] && fm_func_at((u16)(i + 1)) == &mine[1]);
    CHECK_EQ(fm_compile(&t_host, &at, "=twice(longest(B1:B4))*2", code, &len,
                        NULL), GE_OK);
    t_show(fm_eval_now(t_eval, &at, code, len), text);
    CHECK_STR(text, "24");
    CHECK_EQ(fm_source(&t_host, &at, code, len, other), GE_OK);
    CHECK_STR(other, "=TWICE(LONGEST(B1:B4))*2");
}

/* A field: names only, no cells. */
static void test_no_cells(void)
{
    static const FmCell at = { 0, 0, 0 };
    FmHost h;
    FmEval *e;
    u16 len;

    memset(&h, 0, sizeof h);
    h.name_find = t_name_find;
    h.name_get = t_name_get;
    e = fm_eval_new(&h);
    CHECK(e != NULL);
    CHECK_EQ(fm_compile(&h, &at, "=rate*200&label", code, &len, NULL), GE_OK);
    t_show(fm_eval_now(e, &at, code, len), text);
    CHECK_STR(text, "\"10note\"");
    CHECK_EQ(fm_compile(&h, &at, "=A1", code, &len, NULL), GE_OK);
    t_show(fm_eval_now(e, &at, code, len), text);
    CHECK_STR(text, "#REF!");
    CHECK_EQ(fm_compile(&h, &at, "=SUM(A1:A9)", code, &len, NULL), GE_OK);
    t_show(fm_eval_now(e, &at, code, len), text);
    CHECK_STR(text, "0");
    fm_eval_free(e);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(100000UL, 60000UL, 0) != GE_OK) {
        printf("FAIL no memory\n");
        return 1;
    }
    t_open();
    GT_RUN(test_vectors);
    GT_RUN(test_source);
    GT_RUN(test_parser_errors);
    GT_RUN(test_parser_noise);
    GT_RUN(test_copy);
    GT_RUN(test_insert_delete);
    GT_RUN(test_move);
    GT_RUN(test_refs);
    GT_RUN(test_registry);
    GT_RUN(test_no_cells);
    t_close();
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_locks(), 0);
    mem_shutdown();
    return GT_END();
}
