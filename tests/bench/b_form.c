/* b_form.c -- cost of the formula core: arithmetic, compiling, evaluating,
 * recalculating a sheet of 1,000 formulas, one changed input, memory. Prints
 * cycles at 8 MHz for one operation. Spec budgets: 1,000 dependent cells
 * recalculated in 3 s without the FPU (24,000 cycles a cell), a cell with up
 * to 50 dependents edited in 100 ms (800,000 cycles).
 *
 * With the FPU card (the emulator's default; --sim-arg=-fpu --sim-arg=none
 * takes it out) arithmetic and formulas are measured without and with it.
 *
 * The host here keeps its cells in an array: a real sheet needs longer to
 * find one, so the figures are the share of the library. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusform.h"
#include "form_int.h"
#include "fmwhat.h"
#include <stdio.h>
#include <string.h>

#define ROWS 1001
#define COLS 6                  /* on two sheets the formulas of F */

typedef struct Cell {
    FmVal v;
    u8 state, len;
    u8 code[38];
} Cell;

static Cell *rows[ROWS];
static FmHost host;
static FmEval *eval;
static FmDeps *deps;
static FmCalc *calc;
static u8 code[FM_CODE_MAX];
static long reads;

static Cell *cell(const FmCell *c)
{
    return c->sheet || c->row >= ROWS || c->col >= COLS ? NULL
        : &rows[c->row][c->col];
}

static int get(void *ctx, const FmCell *c, FmVal *v)
{
    Cell *t = cell(c);

    (void)ctx;
    reads++;
    if (!t) {
        v->type = FMV_EMPTY;
        return FM_CLEAN;
    }
    fm_val_copy(v, &t->v);
    return t->state;
}

static int next(void *ctx, const FmRange *r, FmCell *at, FmVal *v)
{
    u16 row = at->row, col = at->col;
    Cell *t;

    (void)ctx;
    reads++;
    for (; row <= r->r1 && row < ROWS; row++, col = r->c0)
        for (t = &rows[row][col]; col <= r->c1 && col < COLS; col++, t++)
            if (t->v.type != FMV_EMPTY || t->len) {
                at->sheet = 0;
                at->row = row;
                at->col = (u8)col;
                fm_val_copy(v, &t->v);
                return t->state;
            }
    return FM_END;
}

static u16 get_code(void *ctx, const FmCell *c, u8 *buf)
{
    Cell *t = cell(c);

    (void)ctx;
    memcpy(buf, t->code, t->len);
    return t->len;
}

static void store(void *ctx, const FmCell *c, const FmVal *v)
{
    Cell *t = cell(c);

    (void)ctx;
    fm_val_copy(&t->v, v);
    t->state = FM_CLEAN;
}

static void state(void *ctx, const FmCell *c, int s)
{
    (void)ctx;
    cell(c)->state = (u8)s;
}

static u16 mark(void *ctx, const FmRange *r)
{
    u16 row, col, n = 0;
    Cell *t;

    (void)ctx;
    for (row = r->r0; row <= r->r1 && row < ROWS; row++)
        for (col = r->c0, t = &rows[row][col]; col <= r->c1 && col < COLS;
             col++, t++)
            if (t->len && t->state == FM_CLEAN) {
                t->state = FM_STALE;
                n++;
            }
    return n;
}

static void put(u16 row, u8 col, const char *text)
{
    FmCell at;
    FmVal v;
    const char *fmt;
    u16 len;
    Cell *t;

    at.sheet = 0;
    at.row = row;
    at.col = col;
    t = cell(&at);
    t->len = 0;
    t->state = FM_CLEAN;
    if (fm_entry(&host, text, &v, &fmt) == FM_ENT_FORMULA) {
        if (fm_compile(&host, &at, text, code, &len, NULL) ||
            len > sizeof t->code || fm_deps_set(deps, &at, code, len))
            printf("FAILED %s\n", text);
        memcpy(t->code, code, len);
        t->len = (u8)len;
        v.type = FMV_INT;
        v.u.i = 0;
    }
    t->v = v;
}

static void report(const char *what, u32 ms, u32 times)
{
    printf("  %-44s %9lu cycles\n", what,
           (unsigned long)(ms * 8000UL / times));
}

/* ---- arithmetic ---- */

#define REPEAT(n, what, stmt) do { \
        u32 t0_ = os_ticks(); \
        u16 i_; \
        for (i_ = 0; i_ < (n); i_++) { \
            stmt; \
        } \
        report(what, os_ticks() - t0_, (n)); \
    } while (0)

static void arithmetic(void)
{
    FmNum a, b, r;
    char buf[40];
    i32 v;

    fm_num_parse("19.99", 5, &a);
    fm_num_parse("1.2", 3, &b);
    printf("arithmetic, 19.99 and 1.2\n");
    REPEAT(1000, "nothing", r = a);
    REPEAT(1000, "add", fm_add(&r, &a, &b));
    REPEAT(1000, "subtract", fm_sub(&r, &a, &b));
    REPEAT(1000, "multiply", fm_mul(&r, &a, &b));
    REPEAT(1000, "divide", fm_div(&r, &a, &b));
    REPEAT(1000, "compare", fm_cmp15(&a, &b));
    REPEAT(1000, "from integer", fm_from_i32(&r, 1234));
    REPEAT(1000, "to integer", fm_to_i32(&a, &v));
    REPEAT(200, "square root", fm_sqrt(&r, &a));
    REPEAT(200, "text to number, 19.99", fm_num_parse("19.99", 5, &r));
    REPEAT(200, "number to text, exact", fm_num_text(&a, buf));
}

static void showing(void)
{
    FmVal v;
    char buf[40];
    const char *fmt;

    printf("typing and showing a cell\n");
    REPEAT(200, "fm_entry of 1234.56", fm_entry(&host, "1234.56", &v, &fmt));
    REPEAT(200, "fm_format, General", fm_format(&v, "", 10, buf, 40, NULL));
    REPEAT(200, "fm_format, #,##0.00",
           fm_format(&v, "#,##0.00", 10, buf, 40, NULL));
    fm_entry(&host, "2026-12-29", &v, &fmt);
    REPEAT(200, "fm_format, yyyy-mm-dd",
           fm_format(&v, "yyyy-mm-dd", 10, buf, 40, NULL));
    fm_entry(&host, "1234", &v, &fmt);
    REPEAT(200, "fm_format of an integer, General",
           fm_format(&v, "", 10, buf, 40, NULL));
}

/* ---- the card itself ---- */

static const FmArith *card;     /* NULL: none, or not wanted now */

static void first_use(void)
{
    u32 t0 = os_ticks();
    int there = os_fpu_probe();

    printf("FPU card: %s, found out in %lu ms\n", there ? "yes" : "no",
           (unsigned long)(os_ticks() - t0));
}

static void routines(void)
{
    static const char *const names[FM_FUNCS] = {
        "sin", "cos", "tan", "atan", "exp", "ln", "log10", "asin", "acos"
    };
    static const FmNum part = { 0x3FD33333UL, 0x33333333UL };       /* 0.3 */
    FmNum a, b, r;
    int i;

    fm_num_parse("19.99", 5, &a);
    fm_num_parse("1.2", 3, &b);
    printf("routines of the card\n");
    REPEAT(4000, "add", card->add(&r, &a, &b));
    REPEAT(4000, "subtract", card->sub(&r, &a, &b));
    REPEAT(4000, "multiply", card->mul(&r, &a, &b));
    REPEAT(4000, "divide", card->div(&r, &a, &b));
    REPEAT(4000, "square root", card->sqrt(&r, &a));
    card->sum_set(&a);
    REPEAT(4000, "add to the running sum", card->sum_add(&b));
    for (i = 0; i < FM_FUNCS; i++)
        REPEAT(4000, names[i], card->func[i](&r, i < FM_ASIN ? &b : &part));
    REPEAT(4000, "power", card->power(&r, &a, &b));
}

/* The steps that functions are made of, with 64 bits, on the card or not. */
static void steps(const char *where)
{
    FmNum a, b;
    FmX x, y, r, r2;

    fm_num_parse("19.99", 5, &a);
    fm_num_parse("1.2", 3, &b);
    fx_from(&x, &a);
    fx_from(&y, &b);
    printf("steps of 64 bits, %s\n", where);
    REPEAT(1000, "fx add", fx_add(&r, &x, &y));
    REPEAT(1000, "fx multiply", fx_mul(&r, &x, &y));
    REPEAT(1000, "fx divide", fx_div(&r, &x, &y));
    REPEAT(100, "fx exp", fx_exp(&r, &y));
    REPEAT(100, "fx ln", fx_ln(&r, &x));
    REPEAT(100, "fx atan", fx_atan(&r, &y));
    REPEAT(100, "fx sin and cos", fx_sincos(&r, &r2, &y));
    REPEAT(100, "fx x^y", fx_pow(&r, &x, &y));
    REPEAT(500, "round to 2 places", fm_round_dec(&a, &a, 2, 0));
}

/* Results of the card's functions against the library's: how many of 2,000
 * differ, at all and in 15 digits, and the largest relative difference, in
 * units of 2^-52. */
static u32 differ, differ15, worst;

static void differs(const FmNum *a, const FmNum *b)
{
    char ta[FM_NUMTEXT], tb[FM_NUMTEXT];
    FmNum d, k = { 0x43300000UL, 0 };
    i32 ulps;
    u16 la, lb;

    if (fm_cmp(a, b) == 0)
        return;
    differ++;
    la = fm_general(a, 0, ta);
    lb = fm_general(b, 0, tb);
    if (la != lb || memcmp(ta, tb, la) != 0)
        differ15++;
    if (fm_sub(&d, a, b) || fm_div(&d, &d, b) || fm_mul(&d, &d, &k))
        return;
    d.hi &= 0x7FFFFFFFUL;
    fm_add(&d, &d, &fm_one);            /* rounded up */
    fm_to_i32(&d, &ulps);
    if ((u32)ulps > worst)
        worst = (u32)ulps;
}

static void accuracy(void)
{
    static const u8 what[FM_FUNCS] = {
        M_SIN, M_COS, M_TAN, M_ATAN, M_EXP, M_LN, M_LOG10,
        M_ASIN, M_ACOS
    };
    static const char *const names[FM_FUNCS + 1] = {
        "sin, -100 to 100", "cos, -100 to 100", "tan, -100 to 100",
        "atan, -100 to 100", "exp, -100 to 100", "ln, 0 to 1E6",
        "log10, 0 to 1E6", "asin, -1 to 1", "acos, -1 to 1", "x^y, x to 100, y to 100"
    };
    FmNum x, y, k, r, r2, hundred;
    FmX fx, fy, half;
    u32 seed = 1;
    u16 i;
    int f, rc, rc2;

    fm_from_i32(&hundred, 100);
    fx_int(&half, 1);
    half.e--;
    printf("functions on the card, 2,000 arguments each\n");
    for (f = 0; f <= FM_FUNCS; f++) {
        differ = differ15 = worst = 0;
        for (i = 0; i < 2000; i++) {
            seed = seed * 1664525UL + 1013904223UL;
            fm_from_i32(&x, (i32)(seed >> 1));
            fm_from_i32(&k, f == FM_LN || f == FM_LOG10 ? 2147L : 21474836L);
            fm_div(&x, &x, &k);
            seed = seed * 1664525UL + 1013904223UL;
            fm_from_i32(&y, (i32)(seed >> 1));
            fm_div(&y, &y, &k);
            if (f == FM_ASIN || f == FM_ACOS)
                fm_div(&x, &x, &hundred);
            if ((f < FM_LN || f == FM_ASIN || f == FM_ACOS) &&
                (seed & 0x10000UL))
                fm_neg(&x, &x);
            fm_arith_set(card);
            rc = f < FM_FUNCS ? fm_card_func(what[f], &r, &x)
                : fm_card_power(&r, &x, &y);
            fm_arith_set(NULL);
            fx_from(&fx, &x);
            fx_from(&fy, &y);
            switch (f) {
            case FM_SIN: rc2 = fx_sincos(&fx, &fy, &fx); break;
            case FM_COS: rc2 = fx_sincos(&fy, &fx, &fx); break;
            case FM_TAN:
                rc2 = fx_sincos(&fx, &fy, &fx);
                fx_div(&fx, &fx, &fy);
                break;
            case FM_ATAN: rc2 = 0; fx_atan(&fx, &fx); break;
            case FM_EXP: rc2 = fx_exp(&fx, &fx); break;
            case FM_LN: rc2 = fx_ln(&fx, &fx); break;
            case FM_LOG10:
                rc2 = fx_ln(&fx, &fx);
                fx_div(&fx, &fx, &fx_ln10);
                break;
            case FM_ASIN:
            case FM_ACOS:                   /* atan(x / sqrt(1 - x^2)) */
                fx_mul(&fy, &fx, &fx);
                fx_sub(&fy, &fx_one, &fy);
                rc2 = fx_pow(&fy, &fy, &half);
                fx_div(&fx, &fx, &fy);
                fx_atan(&fx, &fx);
                if (f == FM_ACOS)
                    fx_sub(&fx, &fx_half_pi, &fx);
                break;
            default: rc2 = fx_pow(&fx, &fx, &fy); break;
            }
            if (!rc2)
                rc2 = fx_to(&r2, &fx);
            if (rc == FM_NOCARD)
                continue;
            if (rc != rc2)
                printf("  error %d, card %d\n", rc2, rc);
            else if (!rc)
                differs(&r, &r2);
        }
        printf("  %-28s %5lu differ, %4lu in 15 digits, by %lu/2^52\n",
               names[f], (unsigned long)differ, (unsigned long)differ15,
               (unsigned long)worst);
    }
}

/* ---- single formulas ---- */

static void one(const char *src, u16 n)
{
    static const FmCell at = { 0, 5, 200 };
    u16 len = 0;
    char buf[60];

    fm_compile(&host, &at, src, code, &len, NULL);
    if (!card) {
        gus_fmt(buf, sizeof buf, "compile  %s", src);
        REPEAT(50, buf, fm_compile(&host, &at, src, code, &len, NULL));
    }
    gus_fmt(buf, sizeof buf, "evaluate %s", src);
    REPEAT(n, buf, fm_eval_now(eval, &at, code, len));
    if (fm_eval_result(eval)->type == FMV_ERR)
        printf("  gives %s\n", fm_err_text(fm_eval_result(eval)->err));
}

static void formulas(void)
{
    char buf[24];
    u16 i;

    for (i = 0; i < 100; i++) {
        gus_fmt(buf, sizeof buf, "%d.%d", i + 1, i % 9 + 1);
        put(i, 0, buf);
        gus_fmt(buf, sizeof buf, "%d", i * 3);
        put(i, 1, buf);
        put(i, 2, "19.99");
        gus_fmt(buf, sizeof buf, "%d", i + 1);
        put(i, 3, buf);
    }
    printf("formulas\n");
    one("=B2*D2+D3", 500);              /* integers */
    one("=A1*B2+C1", 500);
    one("=SUM(A1:A100)", 20);
    one("=SUM(D1:D100)", 20);
    one("=IF(A1>0,B2*1.2,0)", 500);
    one("=VLOOKUP(100,D1:F100,2,FALSE)", 20);
    one("=PMT(0.05/12,360,200000)", 50);
    one("=ROUND(A1*C1,2)", 200);
    one("=SIN(A1)", 100);
    one("=A1^1.5", 100);
    one("=SQRT(A1)", 200);
    one("=AVERAGE(A1:A100)", 20);
    one("=STDEV(A1:A100)", 20);
    one("=SUMIF(D1:D100,\">50\",A1:A100)", 20);
    one("=A1", 500);                    /* what is no arithmetic */
}

/* ---- a sheet ---- */

/* Slices as an idle loop makes them, without a look at the clock, which
 * takes as long as a formula does. */
static u32 calculate(void)
{
    u32 t0 = os_ticks();

    while (fm_calc_step(calc, 10))
        ;
    return os_ticks() - t0;
}

static u32 longest_slice(void)
{
    u32 t, longest = 0;
    int more;

    do {
        t = os_ticks();
        more = fm_calc_step(calc, 10);
        t = os_ticks() - t;
        if (t > longest)
            longest = t;
    } while (more);
    return longest;
}

static void changed(u16 row, u8 col)
{
    FmRange r;

    r.sheet = 0;
    r.r0 = r.r1 = row;
    r.c0 = r.c1 = col;
    fm_calc_changed(calc, &r);
}

static void sheet(const char *name, const char *formula, int down)
{
    char buf[60];
    u32 t0, ms, done, all;
    u16 i;

    fm_deps_reset(deps);
    fm_calc_all(calc, 0);
    for (i = 0; i < 1000; i++) {
        gus_fmt(buf, sizeof buf, down ? "%d" : "%d.25", i % 50 + 1);
        put(i, 0, buf);
        put(i, 1, down ? "3" : "19.99");
        put(i, 2, "");
        put(i, 3, "");
        put(i, 4, "");
        put(i, 5, "");
    }
    t0 = os_ticks();
    for (i = down ? 1 : 0; i < 1000; i++) {
        gus_fmt(buf, sizeof buf, formula, i + 1, i + 1, i);
        put(i, 2, buf);
    }
    printf("%s\n", name);
    report("typing the formulas, each", os_ticks() - t0, 1000);
    printf("  %-44s %9lu bytes\n", "dependencies in all",
           (unsigned long)fm_deps_bytes(deps));
    fm_calc_all(calc, 1);
    reads = 0;
    ms = calculate();
    fm_calc_progress(calc, &done, &all);
    printf("  %-44s %9lu ms, %lu formulas, %ld cells read\n",
           "everything", (unsigned long)ms, (unsigned long)done, reads);
    fm_calc_all(calc, 1);
    printf("  %-44s %9lu ms\n", "longest slice of 10 operations",
           (unsigned long)longest_slice());
}

static void ten_times(const char *what)
{
    u32 ms = 0, done, all;
    u16 i;

    for (i = 0; i < 10; i++) {
        changed(0, 4);
        ms += calculate();
    }
    fm_calc_progress(calc, &done, &all);
    printf("  %-44s %9lu.%lu ms, %lu formulas\n", what,
           (unsigned long)(ms / 10), (unsigned long)(ms % 10),
           (unsigned long)done);
}

static void small_change(void)
{
    char buf[60];
    u16 i;

    fm_deps_reset(deps);
    for (i = 0; i < 1000; i++) {
        put(i, 2, "");
        gus_fmt(buf, sizeof buf, "=A%d*B%d", i + 1, i + 1);
        put(i, 2, buf);
    }
    for (i = 0; i < 10; i++) {
        gus_fmt(buf, sizeof buf, "=C%d*$E$1", i + 1);
        put(i, 3, buf);
    }
    put(0, 4, "1.2");
    put(0, 5, "=SUM(D1:D10)");
    fm_calc_all(calc, 1);
    calculate();
    put(0, 4, "1.3");
    printf("one input changed, among 1,011 formulas\n");
    ten_times("10 cells and one total");
    for (i = 10; i < 50; i++) {
        gus_fmt(buf, sizeof buf, "=C%d*$E$1", i + 1);
        put(i, 3, buf);
    }
    ten_times("50 cells and one total");
}

/* 1,000 different formulas, none of which can share an entry. */
static void worst_memory(void)
{
    char buf[60];
    u32 t0;
    u16 i;

    fm_deps_reset(deps);
    t0 = os_ticks();
    for (i = 0; i < 1000; i++) {
        gus_fmt(buf, sizeof buf, "=A%d*B%d", (i * 7) % 900 + 1,
                (i * 11) % 800 + 1);
        put(i, 2, buf);
    }
    printf("1,000 formulas all different\n");
    report("typing the formulas, each", os_ticks() - t0, 1000);
    printf("  %-44s %9lu bytes\n", "dependencies in all",
           (unsigned long)fm_deps_bytes(deps));
}

static void all(void)
{
    arithmetic();
    formulas();
    sheet("1,000 formulas =A1*B1", "=A%d*B%d", 0);
    sheet("1,000 formulas, a running balance of integers",
          "=A%d*B%d+C%d", 1);
    sheet("1,000 formulas =A1*1.2+B1", "=A%d*1.2+B%d", 0);
    sheet("1,000 formulas =IF(A1>10,ROUND(A1*B1,2),0)",
          "=IF(A%d>10,ROUND(A%d*1.2,2),0)", 0);
    small_change();
}

int main(int argc, char **argv)
{
    u16 i;
    u32 before;

    os_init(argc, argv);
    if (mem_init(500000UL, 400000UL, 0) != GE_OK)
        return 1;
    host.get = get;
    host.next = next;
    host.code = get_code;
    host.store = store;
    host.state = state;
    host.mark = mark;
    for (i = 0; i < ROWS; i++) {
        rows[i] = mem_pcalloc(COLS * sizeof(Cell));
        if (!rows[i])
            return 1;
    }
    before = mem_used();
    eval = fm_eval_new(&host);
    printf("FmEval %lu bytes", (unsigned long)(mem_used() - before));
    before = mem_used();
    deps = fm_deps_new(&host);
    printf(", FmDeps %lu", (unsigned long)(mem_used() - before));
    before = mem_used();
    calc = fm_calc_new(&host, deps);
    printf(", FmCalc %lu\n", (unsigned long)(mem_used() - before));
    if (!eval || !deps || !calc)
        return 1;
    showing();
    worst_memory();
    all();
    first_use();
    if (os_fpu_probe()) {
        static FmArith unit;

        card = os_fpu_arith();
        routines();
        fm_arith_set(NULL);
        steps("integer code");
        fm_arith_set(card);
        steps("card");
        fm_arith_set(NULL);
        accuracy();
        printf("\nWITH THE CARD\n");      /* as by default */
        fm_arith_set(card);
        all();
        unit = *card;
        unit.func = NULL;
        unit.power = NULL;
        fm_arith_set(&unit);
        unit.wide = NULL;
        printf("\nFUNCTIONS OFF THE CARD\n");
        formulas();
    }
    return 0;
}
