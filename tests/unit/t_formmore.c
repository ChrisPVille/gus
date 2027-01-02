/* t_formmore.c -- the second table of functions, arrays and array formulas:
 * conformance vectors, text and code, recalculation in slices, circles. */
#define T_ROWS 48
#include "t_form.h"
#include "form_int.h"

static char text[FM_TEXT_MAX + 8], other[FM_SRC_MAX];
static u8 code[FM_CODE_MAX], code2[FM_CODE_MAX];

typedef struct Vector {
    char kind;
    const char *a, *b;
} Vector;

/* Only the sheet of the first file. */
#define S(cell, t) { 'S', cell, t },
#define V(f, v)
#define A(f, v)
static const Vector typed[] = {
#include "../data/form/conform.inc"
    { 0, NULL, NULL }
};
#undef V
#undef A
#define V(f, v) { 'V', f, v },
#define A(f, v) { 'A', f, v },
static const Vector vectors[] = {
#include "../data/form/conform2.inc"
    { 0, NULL, NULL }
};
#undef S
#undef V
#undef A

/* The checksum of all results: see t_form.c. */
#define T_MORE_CRC 2766829712UL
#include "t_formvec.h"

#ifdef GUS_FULL
static void test_vectors(void)
{
    const FmArith *card = os_fpu_arith();
    FmArith plain;
    const Vector *t;

    if (card) {                         /* the same bits on all machines */
        plain = *card;
        plain.func = NULL;
        plain.power = NULL;
        fm_arith_set(&plain);
    }
    crc = 0;
    for (t = typed; t->kind; t++)
        t_type(t->a, t->b);
    for (t = vectors; t->kind; t++)
        if (t->kind == 'S')
            t_type(t->a, t->b);
    CHECK_EQ(t_calc_naive(), 0);
    for (t = vectors; t->kind; t++)
        if (t->kind != 'S')
            one_vector(t);
    CHECK_EQ(t_nomem, 0);
    CHECK_EQ(crc, T_MORE_CRC);
    fm_arith_set(card);
    t_wipe();
}
#endif

/* ---- text ---- */

static void shows(const char *src, const char *want)
{
    static const FmCell at = { 0, 2, 2 };
    u16 len = 0;

    CHECK_EQ(fm_compile(&t_host, &at, src, code, &len, NULL), GE_OK);
    CHECK_EQ(fm_source(&t_host, &at, code, len, other), GE_OK);
    CHECK_STR(other, want);
}

static void refuses(const char *src, int why, int pos)
{
    static const FmCell at = { 0, 2, 2 };
    FmError err;
    u16 len;

    CHECK_EQ(fm_compile(&t_host, &at, src, code, &len, &err), GE_FORMAT);
    if (err.why != why || err.pos != pos) {
        GT_FAIL_AT();
        printf("%s: %d at %d, not %d at %d\n", src, err.why, err.pos, why,
               pos);
    }
}

static void test_source(void)
{
    FmRange r;
    FmCell at;
    u16 len, a, b;

    shows("={1, -2.5 ;\"a\"\"b\",true}", "={1,-2.5;\"a\"\"b\",TRUE}");
    shows("={#n/a}+1", "={#N/A}+1");
    shows("= array(2,3, a1:c2*2 )", "=ARRAY(2,3,A1:C2*2)");
    shows("=ARRAYPART(1,2)", "=ARRAYPART(1,2)");
    shows("=sumproduct((A1:A3>1)*1)", "=SUMPRODUCT((A1:A3>1)*1)");
    shows("=Arrays(1)", "=Arrays(1)");
    refuses("={1", FMP_PAREN, 1);
    refuses("={}", FMP_SYNTAX, 2);
    refuses("={1,2;3}", FMP_SYNTAX, 7);
    refuses("={A1}", FMP_SYNTAX, 2);
    refuses("={1+1}", FMP_SYNTAX, 3);
    refuses("={-\"a\"}", FMP_SYNTAX, 3);
    refuses("={\"a}", FMP_STRING, 2);
    refuses("=ARRAY(0,1,1)", FMP_ARGS, 1);
    refuses("=ARRAY(100,100,1)", FMP_ARGS, 1);
    refuses("=ARRAY(8191,1,1)", FMP_ARGS, 1);
    refuses("=ARRAY(1,1,1", FMP_PAREN, 1);
    refuses("=ARRAY(1,1,)", FMP_SYNTAX, 11);
    refuses("=ARRAYPART(3,0)", FMP_ARGS, 1);
    refuses("=ARRAYPART(1,1)+1", FMP_SYNTAX, 15);
    refuses("=1+ARRAY(1,1,2)*{", FMP_PAREN, 16);

    at.sheet = 0;
    at.row = 2;
    at.col = 2;
    CHECK_EQ(fm_compile(&t_host, &at, "=ARRAY(2,3,1)", code, &len, NULL), 0);
    CHECK_EQ(fm_code_array(code, len, &a, &b), FM_ARR_ANCHOR);
    CHECK(a == 2 && b == 3);
    CHECK(fm_array_range(&at, code, len, &r));
    CHECK(r.r0 == 2 && r.r1 == 3 && r.c0 == 2 && r.c1 == 4);
    len = fm_code_part(code, 1, 2);
    CHECK_EQ(fm_code_array(code, len, &a, &b), FM_ARR_PART);
    CHECK(a == 1 && b == 2);
    CHECK(!fm_array_range(&at, code, len, &r));
}

#ifdef GUS_DOS
#define NOISE 2000              /* an emulated 8086 takes its time */
#else
#define NOISE 40000L
#endif

/* Texts that are nearly formulas: refused or accepted, but nothing breaks. */
static void test_noise(void)
{
    static const char *const bits[] = {
        "{", "}", ";", ",", "1", "-", "\"a\"", "TRUE", "ARRAY(2,2,", ")",
        "MMULT(", "SUM(", "A1:B2", "*", "IF(", "INDIRECT(", "OFFSET(",
        "{1,2;3,4}", "TRANSPOSE(", "\"A1\"", "RAND()", "ROW(", "LEN(", "FREQUENCY("
    };
    static const FmCell at = { 0, 5, 5 };
    u32 seed = 7;
    long i, good = 0;
    int k, n;
    u16 len, len2;

    t_type("A1", "3");
    t_type("B2", "x");
    for (i = 0; i < NOISE; i++) {
        strcpy(other, "=");
        for (n = 0; n < 10; n++) {
            seed = seed * 1103515245UL + 12345;
            k = (int)((seed >> 16) % GUS_COUNT(bits));
            strcat(other, bits[k]);
            if (fm_compile(&t_host, &at, other, code, &len, NULL))
                continue;
            good++;
            t_show(fm_eval_now(t_eval, &at, code, len), text);
            CHECK_EQ(fm_source(&t_host, &at, code, len, other), GE_OK);
            CHECK_EQ(fm_compile(&t_host, &at, other, code2, &len2, NULL), 0);
            CHECK(len == len2 && memcmp(code, code2, len) == 0);
        }
    }
    CHECK(good > NOISE / 20);
    t_wipe();
}

/* ---- recalculation ---- */

static FmCalc *calc;

static void open_calc(void)
{
    t_deps = fm_deps_new(&t_host);
    calc = fm_calc_new(&t_host, t_deps);
    CHECK(t_deps != NULL && calc != NULL);
}

static void close_calc(void)
{
    fm_calc_free(calc);
    fm_deps_free(t_deps);
    calc = NULL;
    t_deps = NULL;
    t_wipe();
}

static void put_at(const FmCell *at, const char *t)
{
    FmRange r;
    TCell *c;

    CHECK_EQ(t_put(at, t), GE_OK);
    c = t_cell(at->sheet, at->row, at->col);
    if (c->len)
        c->state = FM_STALE;
    r.sheet = at->sheet;
    r.r0 = r.r1 = at->row;
    r.c0 = r.c1 = at->col;
    CHECK_EQ(fm_calc_changed(calc, &r), GE_OK);
}

static void put(const char *cell, const char *t)
{
    FmCell c;

    t_where(cell, &c);
    put_at(&c, t);
}

/* An array formula from a cell on; body NULL takes it away. */
static void put_array(const char *cell, u16 rows, u16 cols, const char *body)
{
    static char s[FM_SRC_MAX];
    FmCell first, at;
    u16 i, j;

    t_where(cell, &first);
    at = first;
    for (i = 0; i < rows; i++)
        for (j = 0; j < cols; j++) {
            at.row = (u16)(first.row + i);
            at.col = (u8)(first.col + j);
            if (!body)
                s[0] = '\0';
            else if (i || j)
                gus_fmt(s, sizeof s, "=ARRAYPART(%u,%u)", i, j);
            else
                gus_fmt(s, sizeof s, "=ARRAY(%u,%u,%s)", rows, cols, body);
            put_at(&at, s);
        }
}

static void run_calc(u16 slice)
{
    long steps = 0;
    int rc;

    while ((rc = fm_calc_step(calc, slice)) == 1)
        if (++steps > 4000000L)
            break;
    CHECK_EQ(rc, 0);
}

static void is(const char *cell, const char *want)
{
    FmCell c;
    TCell *t;

    t_where(cell, &c);
    t = t_cell(c.sheet, c.row, c.col);
    t_show(&t->v, text);
    if (strcmp(text, want) || t->state != FM_CLEAN) {
        GT_FAIL_AT();
        printf("%s is %s, state %d, not %s\n", cell, text, t->state, want);
    }
    gt_checks++;
}

#ifdef GUS_FULL
#define AT_E1 6                 /* cells of the array at E1 */
#else
#define AT_E1 0
#endif

static void test_array_formulas(void)
{
    static const u16 slices[] = { 1, 3, 1000 };
    u16 i, s, runs, refs;

    for (i = 0; i < GUS_COUNT(slices); i++) {
        s = slices[i];
        open_calc();
        put("A1", "1");
        put("A2", "2");
        put("A3", "=A2+1");
        put("B1", "10");
        put("B2", "20");
        put("B3", "30");
        put_array("D1", 3, 1, "A1:A3*B1:B3");
#ifdef GUS_FULL
        put_array("E1", 2, 3, "TRANSPOSE(A1:B3)");
#endif
        put_array("H1", 4, 2, "A1:A3");         /* repeated, and too long */
        put("D5", "=SUM(D1:D3)");
        put("D6", "=D2+1");
        put_array("A10", 2, 2, "7");
        put_array("C10", 1, 2, "\"text\"&A1:B1");
        put_array("A13", 3, 1, "ROW()");
        put_array("B13", 1, 2, "IF(A1:B1>5,\"big\",A1:B1)");
#ifdef GUS_FULL
        put_array("E13", 2, 1, "MMULT({1,1;2,2},A1:A2)");
#endif
        run_calc(s);
        is("D1", "10");
        is("D2", "40");
        is("D3", "90");
        is("D5", "140");
        is("D6", "41");
#ifdef GUS_FULL
        is("E1", "1");
        is("G1", "3");
        is("F2", "20");
        is("E14", "6");
#endif
        is("H3", "3");
        is("I3", "3");
        is("H4", "#N/A");
        is("B11", "7");
        is("D10", "\"text10\"");
        is("A14", "14");
        is("B13", "1");
        is("C13", "\"big\"");
        CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
        /* only what depends on a change */
        t_stores = 0;
        put("B2", "50");
        run_calc(s);
        is("D2", "100");
        is("D5", "200");
        is("D6", "101");
#ifdef GUS_FULL
        is("F2", "50");
#endif
        is("H2", "2");
        CHECK_EQ(t_stores, 3 + 2 + AT_E1);
        t_stores = 0;
        put("A2", "5");                 /* A3, too */
        run_calc(s);
        is("D3", "180");
#ifdef GUS_FULL
        is("E14", "12");
#endif
        is("H3", "6");
        /* one takes the place of another, and goes */
        put_array("D1", 3, 1, "A1:A3");
        run_calc(s);
        is("D3", "6");
        is("D5", "12");
        put_array("D1", 3, 1, NULL);
        put("D2", "4");
        run_calc(s);
        is("D5", "4");
        t_stores = 0;
        put("A1", "2");
        run_calc(s);
        is("D5", "4");
#ifdef GUS_FULL
        is("E1", "2");
#endif
        CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
        fm_calc_all(calc, T_SHEETS);
        run_calc(s);
#ifdef GUS_FULL
        is("E1", "2");
        is("G2", "30");
#endif
        close_calc();
    }
}

/* A formula that waits inside an array, arrays that wait for each other, and
 * circles. */
static void test_waiting(void)
{
    static const u16 slices[] = { 1, 2, 7, 1000 };
    u16 i, s;

    for (i = 0; i < GUS_COUNT(slices); i++) {
        s = slices[i];
        open_calc();
        put_array("A1", 4, 1, "B1:B4+SUM(C1:C4)*{1;2;3;4}");
        put_array("B1", 4, 1, "C1:C4*LEN({\"a\";\"bb\";\"c\";\"dd\"})");
        put_array("C1", 4, 1, "D1:D4&\"\"");
        put_array("E1", 4, 1, "VALUE(C1:C4)+0");
        put("D1", "=D2+1");
        put("D2", "=D3+1");
        put("D3", "=D4+1");
        put("D4", "=1+0");
        put("F1", "=SUM(E1:E4)");
        run_calc(s);
        is("C1", "\"4\"");
        is("B2", "6");
        is("A4", "2");
        is("F1", "10");
        /* an array that reads itself */
        put_array("A6", 3, 1, "A7:A9+1");
        put("B6", "=A8");
        /* two that read each other */
        put_array("C6", 2, 1, "D6:D7");
        put_array("D6", 2, 1, "C7:C8");
        put("E6", "=1+C7");
        run_calc(s);
        is("A6", "#CIRC!");
        is("A8", "#CIRC!");
        is("B6", "#CIRC!");
        is("C7", "#CIRC!");
        is("D6", "#CIRC!");
        is("E6", "#CIRC!");
        put_array("D6", 2, 1, "{8;9}");
        put_array("A6", 3, 1, NULL);
        put("A8", "1");
        run_calc(s);
        is("C7", "9");
        is("E6", "10");
        is("B6", "1");
        close_calc();
    }
}

/* A member without its formula, as in a damaged file. */
static void test_damaged(void)
{
    open_calc();
    put("B2", "=ARRAYPART(1,1)");
    put("A5", "=ARRAY(2,2,5)");         /* its cells are not there */
    put("B5", "=1+1");
    run_calc(5);
    is("B2", "#REF!");
    is("A5", "5");
    is("B5", "2");
    CHECK_EQ(t_cell(0, 5, 0) ? t_cell(0, 5, 0)->v.type : 0, FMV_EMPTY);
    close_calc();
}

#ifdef GUS_FULL
/* INDIRECT and OFFSET follow changes that their code does not name. */
static void test_dynamic(void)
{
    open_calc();
    put("A1", "3");
    put("A2", "=1+4");
    put("B1", "A2");
    put("C1", "=INDIRECT(B1)");
    put("C2", "=C1*2");
    put("C3", "=SUM(OFFSET(A1,0,0,2,1))");
    put("C4", "=1+1");
    run_calc(20);
    is("C2", "10");
    is("C3", "8");
    t_stores = 0;
    put("A2", "=1+5");
    run_calc(20);
    is("C1", "6");
    is("C2", "12");
    is("C3", "9");
    CHECK_EQ(t_stores, 4);
    put("B1", "A1");
    run_calc(1);
    is("C2", "6");
    put("B1", "C2");                    /* a circle that nobody can see */
    run_calc(1);
    is("C2", "#CIRC!");
    put("B1", "A1");
    run_calc(1);
    is("C2", "6");
    close_calc();
}
#endif

static int hidden_rows(void *ctx, u8 sheet, u16 row)
{
    (void)ctx;
    return sheet ? 0 : row == 1 ? FM_HID_FILTER : row == 2 ? FM_HID_USER : 0;
}

static void test_subtotal(void)
{
    FmRange r;

    t_host.hidden = hidden_rows;
    open_calc();
    put("A1", "1");
    put("A2", "10");
    put("A3", "100");
    put("A4", "=SUBTOTAL(9,A1:A3)");
    put("A5", "1000");
    put("A6", "=SUBTOTAL(9,A1:A5)");
    put("B6", "=SUBTOTAL(109,A1:A5)");
    put("C6", "=SUM(A1:A5)");
    put("D6", "=SUBTOTAL(2,A1:B5)");
    run_calc(1);
    is("A4", "101");
    is("A6", "1101");
    is("B6", "1001");
    is("C6", "1212");
    is("D6", "3");
    t_host.hidden = NULL;
    memset(&r, 0, sizeof r);
    r.r1 = 4;
    CHECK_EQ(fm_calc_changed(calc, &r), GE_OK);
    run_calc(100);
    is("A6", "1111");
    close_calc();
}

#ifdef GUS_FULL
/* The same seed gives the same numbers, in any order of calculation; another
 * one others. The numbers spread evenly. */
static void test_random(void)
{
    char first[32];
    FmCell at;
    FmNum half, n;
    int i, low = 0;

    open_calc();
    t_host.seed = 1;
    put("A1", "=RAND()");
    put("A2", "=A1*0+RAND()");
    run_calc(50);
    t_show(&t_cell(0, 0, 0)->v, first);
    CHECK(strlen(first) > 8);
    fm_calc_all(calc, 1);
    run_calc(1);
    is("A1", first);
    t_host.seed = 2;
    CHECK_EQ(fm_calc_volatile(calc), GE_OK);
    run_calc(50);
    t_show(&t_cell(0, 0, 0)->v, text);
    CHECK(strcmp(text, first) != 0);
    fm_num_parse("0.5", 3, &half);
    at.sheet = at.col = 0;
    for (i = 0; i < 2000; i++) {
        u16 len;

        at.row = (u16)i;
        fm_compile(&t_host, &at, "=RAND()", code, &len, NULL);
        fm_val_num(fm_eval_now(t_eval, &at, code, len), &n);
        CHECK(!(n.hi >> 31) && fm_cmp(&n, &fm_one) < 0);
        low += fm_cmp(&n, &half) < 0;
    }
    CHECK(low > 900 && low < 1100);
    t_host.seed = 0;
    close_calc();
}
#endif

/* The largest array, and one more. */
static void test_limits(void)
{
    static const FmCell at = { 0, 9, 0 };
    u16 len, len2;

    CHECK_EQ(fm_compile(&t_host, &at, "=SUM(ROW(A1:A2040)*1)", code, &len,
                        NULL), GE_OK);
    len2 = len;
    code[len2++] = OP_ARRAY;            /* as inside an array formula */
    memmove(code + 1, code, len);
    code[0] = OP_ARRAY;
    t_show(fm_eval_now(t_eval, &at, code, len2), text);
    CHECK_STR(text, "2081820");
    CHECK_EQ(fm_compile(&t_host, &at, "=ARRAY(1,1,SUM(ROW(A1:A2041)))", code,
                        &len, NULL), GE_OK);
    t_show(fm_eval_now(t_eval, &at, code, len), text);
    CHECK_STR(text, "#NUM!");
    CHECK_EQ(fm_compile(&t_host, &at, "=ARRAY(1,1,SUM(A1:IV8192*1))", code,
                        &len, NULL), GE_OK);
    t_show(fm_eval_now(t_eval, &at, code, len), text);
    CHECK_STR(text, "#NUM!");
}

#ifdef GUS_FULL
static void test_registry(void)
{
    const FmFuncDef *d;
    char last[32];
    int i, n = 0;

    CHECK_EQ(fm_func_find("XOR", 3) + 0 > 0, 1);
    CHECK_EQ(MORE_FIRST, fm_func_find("YEAR", 4) + 1);
    CHECK(MORE_FIRST + fm_more_count() <= ADDED);
    CHECK_EQ(fm_func_find("acosh", 5), MORE_FIRST);
    CHECK_EQ(fm_func_find("ACOS", 4) < MORE_FIRST, 1);
    CHECK_EQ(fm_func_find("RANDBETWEE", 10), -1);
    CHECK_EQ(fm_func_find("RANDBETWEENX", 12), -1);
    CHECK_EQ(fm_func_find("ACOSHACOSHACOSH", 15), -1);
    last[0] = '\0';
    for (i = 0; (d = fm_func_at((u16)i)) != NULL; i++) {
        CHECK(strcmp(last, d->name) < 0);
        strcpy(last, d->name);
        n++;
    }
    CHECK_EQ(n, MORE_FIRST + 1 + fm_more_count());
}
#endif

/* A tag, {u+0141}, is one character: the results stay when GUS learns it. */
static void test_tags(void)
{
    open_calc();
    put("A1", "Z{u+0142}oty 1");
    put("B1", "=LEN(A1)");
    put("B2", "=LEFT(A1,2)");
    put("B3", "=RIGHT(A1,5)");
    put("B4", "=MID(A1,2,2)");
    put("B5", "=FIND(\"o\",A1)");
    put("B6", "=FIND(\"1\",A1)");
    put("B7", "=UPPER(A1)");
    put("B8", "=PROPER(\"{u+0142}oty ab\")");
    put("B9", "=REPLACE(A1,2,1,\"l\")");
    put("C1", "=SUBSTITUTE(A1,\"1\",\"2\")");
    put("C2", "=FIND(\"y\",A1,3)");
    put("C3", "=LEN(\"{U+0142}\")");
    run_calc(1000);
    is("B1", "7");
    is("B2", "\"Z{u+0142}\"");
    is("B3", "\"oty 1\"");
    is("B4", "\"{u+0142}o\"");
    is("B5", "3");
    is("B6", "7");
    is("B7", "\"Z{u+0142}OTY 1\"");
    is("B8", "\"{u+0142}oty Ab\"");
    is("B9", "\"Zloty 1\"");
    is("C1", "\"Z{u+0142}oty 2\"");
    is("C2", "5");
    is("C3", "8");
    close_calc();
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(200000UL, 60000UL, 0) != GE_OK) {
        printf("FAIL no memory\n");
        return 1;
    }
    t_open();
#ifdef GUS_FULL
    GT_RUN(test_vectors);
#endif
    GT_RUN(test_source);
    GT_RUN(test_noise);
#ifdef GUS_FULL
    GT_RUN(test_registry);
#endif
    GT_RUN(test_array_formulas);
    GT_RUN(test_waiting);
    GT_RUN(test_tags);
    GT_RUN(test_damaged);
#ifdef GUS_FULL
    GT_RUN(test_dynamic);
#endif
    GT_RUN(test_subtotal);
#ifdef GUS_FULL
    GT_RUN(test_random);
#endif
    GT_RUN(test_limits);
    t_close();
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_locks(), 0);
    mem_shutdown();
    return GT_END();
}
