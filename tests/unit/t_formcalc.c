/* t_formcalc.c -- dependencies and recalculation. The oracle for both is slow
 * and simple: every formula calculated until nothing changes (t_calc_naive),
 * and every formula asked for its references. */
#define T_ROWS 40
#include "t_form.h"
#include "form_int.h"

#define USED_COLS 10

static FmCalc *calc;
static u8 code[FM_CODE_MAX];
static char line[FM_SRC_MAX];
static u32 seed = 1;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

/* ---- the values, kept to be compared ---- */

static u32 sums[T_SHEETS][T_ROWS][USED_COLS];

static u32 val_sum(const FmVal *v)
{
    static char buf[FM_TEXT_MAX + 8];

    t_show(v, buf);
    return gus_crc32((u32)v->type, (const u8 *)buf, (u16)strlen(buf));
}

static void remember(void)
{
    static const FmVal none;
    int s, r, c;

    for (s = 0; s < T_SHEETS; s++)
        for (r = 0; r < T_ROWS; r++)
            for (c = 0; c < USED_COLS; c++)
                sums[s][r][c] = val_sum(t_row[s][r] ? &t_row[s][r][c].v
                                        : &none);
}

/* Differences from what is remembered; also counts cells not clean. */
static int differ(const char *what)
{
    static const FmVal none;
    static char buf[FM_TEXT_MAX + 8];
    int s, r, c, n = 0;
    const TCell *t;

    for (s = 0; s < T_SHEETS; s++)
        for (r = 0; r < T_ROWS; r++)
            for (c = 0; c < USED_COLS; c++) {
                t = t_row[s][r] ? &t_row[s][r][c] : NULL;
                if (sums[s][r][c] == val_sum(t ? &t->v : &none) &&
                    (!t || t->state == FM_CLEAN))
                    continue;
                if (n++ < 3) {
                    t_show(t ? &t->v : &none, buf);
                    printf("%s: %s!%c%d is %s, state %d\n", what,
                           t_sheets[s], 'A' + c, r + 1, buf,
                           t ? t->state : 0);
                }
            }
    return n;
}

/* ---- a random sheet ---- */

static void random_cell(char *p, const FmCell *at)
{
    /* mostly cells above and to the left, so that not all is one circle */
    int row = rnd(12) ? (int)rnd((u16)(at->row + 1)) : (int)rnd(T_ROWS);
    int col = rnd(USED_COLS);

    if (rnd(8) == 0)
        p += gus_fmt(p, 20, "%s", rnd(2) ? "'My Data'!" : "Sheet1!");
    gus_fmt(p, 12, "%s%c%s%d", rnd(5) ? "" : "$", 'A' + col,
            rnd(5) ? "" : "$", row + 1);
}

static void random_area(char *p, const FmCell *at)
{
    int r0 = rnd((u16)(at->row + 1)), r1 = r0 + rnd(8);
    int c0 = rnd(USED_COLS), c1 = rnd(3) ? c0 : c0 + rnd(3);

    if (c1 >= USED_COLS)
        c1 = USED_COLS - 1;
    if (r1 >= T_ROWS)
        r1 = T_ROWS - 1;
    gus_fmt(p, 24, "%c%s%d:%s%c%d", 'A' + c0, rnd(4) ? "" : "$", r0 + 1,
            rnd(4) ? "" : "$", 'A' + c1, r1 + 1);
}

static void random_text(const FmCell *at)
{
    char a[32], b[32], g[32];

    random_cell(a, at);
    random_cell(b, at);
    random_area(g, at);
    switch (rnd(17)) {
    case 0: case 1: case 2:
        gus_fmt(line, sizeof line, "%d", (int)rnd(100));
        break;
    case 3:
        gus_fmt(line, sizeof line, "%s", rnd(2) ? "word" : "0.1");
        break;
    case 4: line[0] = '\0'; break;
    case 5: gus_fmt(line, sizeof line, "=%s+%s", a, b); break;
    case 6: gus_fmt(line, sizeof line, "=%s-1", a); break;
    case 7: gus_fmt(line, sizeof line, "=SUM(%s)", g); break;
    case 8:
        gus_fmt(line, sizeof line, "=IF(%s>50,%s,SUM(%s))", a, b, g);
        break;
    case 9: gus_fmt(line, sizeof line, "=IFERROR(%s/%s,0)", a, b); break;
    case 10: gus_fmt(line, sizeof line, "=MAX(%s,%s)", g, a); break;
    case 11: gus_fmt(line, sizeof line, "=COUNTIF(%s,\">20\")", g); break;
    case 12: gus_fmt(line, sizeof line, "=%s&\"x\"", a); break;
    case 13: gus_fmt(line, sizeof line, "=%s*tax+SUM(sales)", a); break;
    case 14: gus_fmt(line, sizeof line, "=MATCH(%s,%s,0)", a, g); break;
    case 15: gus_fmt(line, sizeof line, "=%s", a); break;
    default: gus_fmt(line, sizeof line, "=ISERROR(%s)", a); break;
    }
}

static int changed_cell(const FmCell *at)
{
    FmRange r;

    if (!calc)
        return GE_OK;
    r.sheet = at->sheet;
    r.r0 = r.r1 = at->row;
    r.c0 = r.c1 = at->col;
    return fm_calc_changed(calc, &r);
}

/* What Calc does when something is typed into a cell. */
static void enter(const FmCell *at, const char *text)
{
    TCell *t;

    CHECK_EQ(t_put(at, text), GE_OK);
    t = t_cell(at->sheet, at->row, at->col);
    if (t->len)
        t->state = FM_STALE;
    CHECK_EQ(changed_cell(at), GE_OK);
}

/* A formula copied over an area, as Fill does. */
static void fill(const FmCell *from, u16 rows, u8 cols)
{
    TCell *s = t_cell(from->sheet, from->row, from->col), *t;
    FmCell to = *from;
    u16 r, len = s->len;
    u8 c;

    for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++) {
            to.row = (u16)(from->row + r);
            to.col = (u8)(from->col + c);
            if ((r == 0 && c == 0) || to.row >= T_ROWS || to.col >= USED_COLS)
                continue;
            CHECK_EQ(t_put(&to, ""), GE_OK);
            t = t_cell(to.sheet, to.row, to.col);
            memcpy(code, s->code, len);
            fm_code_copy(code, len, from, &to);
            t->code = mem_palloc(len);
            if (!t->code) {
                t_nomem = 1;
                return;
            }
            memcpy(t->code, code, len);
            t->len = len;
            t->state = FM_STALE;
            CHECK_EQ(fm_deps_set(t_deps, &to, code, len), GE_OK);
            CHECK_EQ(changed_cell(&to), GE_OK);
        }
}

static long run_calc(u16 slice)
{
    long steps = 0;
    int rc;

    while ((rc = fm_calc_step(calc, slice)) == 1)
        if (++steps > 4000000L)
            break;
    CHECK_EQ(rc, 0);
    return steps;
}

static void open_calc(void)
{
    t_deps = fm_deps_new(&t_host);
    CHECK(t_deps != NULL);
    calc = fm_calc_new(&t_host, t_deps);
    CHECK(calc != NULL);
}

static void close_calc(void)
{
    fm_calc_free(calc);
    calc = NULL;
    fm_deps_free(t_deps);
    t_deps = NULL;
    t_wipe();
}

/* ---- the questions of the graph ---- */

static u8 found[T_SHEETS][T_ROWS][USED_COLS];
static int strange;             /* areas outside the sheet */

static void note(void *arg, const FmRange *g)
{
    u16 r, c;

    (void)arg;
    if (g->sheet >= T_SHEETS || g->r1 >= FM_ROWS || g->r0 > g->r1 ||
        g->c0 > g->c1)
        strange++;
    for (r = g->r0; r <= g->r1 && r < T_ROWS; r++)
        for (c = g->c0; c <= g->c1 && c < USED_COLS; c++)
            found[g->sheet][r][c] = 1;
}

/* Every formula that refers to an area must be found: directly, or because
 * it is in a run that reads itself. How many others are found is counted. */
static void ask(const FmRange *chg, long *extra, long *right)
{
    FmCell at;
    FmRange g;
    TCell *t;
    u16 pos;
    int reads, missing = 0, s, r, c;

    memset(found, 0, sizeof found);
    fm_deps_each(t_deps, chg, note, NULL);
    for (s = 0; s < T_SHEETS; s++)
        for (r = 0; r < T_ROWS; r++)
            for (c = 0; c < USED_COLS && t_row[s][r]; c++) {
                t = &t_row[s][r][c];
                at.sheet = (u8)s;
                at.row = (u16)r;
                at.col = (u8)c;
                reads = 0;
                pos = 0;
                while (t->len && fm_code_refs(&t_host, &at, t->code, t->len,
                                              &pos, &g))
                    if (g.sheet == chg->sheet && g.r0 <= chg->r1 &&
                        g.r1 >= chg->r0 && g.c0 <= chg->c1 &&
                        g.c1 >= chg->c0)
                        reads = 1;
                if (reads && !found[s][r][c])
                    missing++;
                *right += reads;
                *extra += !reads && found[s][r][c];
            }
    CHECK_EQ(missing, 0);
}

static void test_graph(void)
{
    FmCell at;
    FmRange g;
    u16 i, runs, refs, k;
    long extra = 0, right = 0;
#ifdef GUS_HOST
    const u16 rounds = 6000;
#else
    const u16 rounds = 250;
#endif

    t_deps = fm_deps_new(&t_host);
    for (i = 0; i < rounds; i++) {
        at.sheet = (u8)(rnd(4) == 0);
        at.row = rnd(T_ROWS);
        at.col = (u8)rnd(USED_COLS);
        random_text(&at);
        CHECK_EQ(t_put(&at, line), GE_OK);
        if (rnd(6) == 0 && line[0] == '=')
            fill(&at, (u16)(1 + rnd(20)), (u8)(1 + rnd(3)));
        if (i % 50 == 0)
            CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
        g.sheet = (u8)rnd(2);
        g.r0 = rnd(T_ROWS);
        g.c0 = (u8)rnd(USED_COLS);
        g.r1 = (u16)(g.r0 + (rnd(3) ? 0 : rnd(10)));
        g.c1 = (u8)(g.c0 + (rnd(3) ? 0 : rnd(4)));
        if (rnd(50) == 0) {
            g.r1 = FM_ROWS - 1;
            g.c1 = FM_COLS - 1;
        }
        ask(&g, &extra, &right);
    }
    CHECK_EQ(strange, 0);
    CHECK(right > rounds);
    CHECK(extra < right / 2);
    /* all formulas away: nothing may be left */
    for (k = 0; k < T_SHEETS; k++)
        for (at.row = 0; at.row < T_ROWS; at.row++)
            for (at.col = 0; at.col < USED_COLS; at.col++) {
                at.sheet = (u8)k;
                fm_deps_clear(t_deps, &at);
            }
    CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
    CHECK_EQ(runs, 0);
    CHECK_EQ(refs, 0);
    fm_deps_reset(t_deps);
    CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
    close_calc();
}

/* A column of copies is one run however it is made. */
static void test_runs(void)
{
    FmCell at;
    u16 runs, refs;

    open_calc();
    t_type("C1", "=A1*B1+$D$1");
    t_where("C1", &at);
    fill(&at, 30, 1);
    CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
    CHECK_EQ(runs, 1);
    CHECK_EQ(refs, 3);
    t_type("C10", "5");
    CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
    CHECK_EQ(runs, 2);
    t_type("C10", "=A10*B10+$D$1");
    CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
    CHECK_EQ(runs, 1);
    CHECK_EQ(refs, 3);
    fill(&at, 30, 4);           /* row by row, over the old ones */
    CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
    CHECK_EQ(runs, 1);
    t_type("D7", "");           /* a hole in the middle */
    CHECK_EQ(fm_deps_check(t_deps, &runs, &refs), GE_OK);
    CHECK_EQ(runs, 4);
    CHECK_EQ(refs, 12);
    close_calc();
}

/* ---- calculation ---- */

/* Random edits: calculating what depends on them gives the same as
 * calculating everything the slow way. */
static void test_random(void)
{
    FmCell at;
    u16 i, k, n;
    u32 done, all;
    int bad = 0;
#ifdef GUS_HOST
    const u16 rounds = 3000;
#else
    const u16 rounds = 25;
#endif

    open_calc();
    for (i = 0; i < rounds && bad < 3; i++) {
        n = (u16)(i % 40 == 0 ? 60 : 1 + rnd(4));
        for (k = 0; k < n; k++) {
            at.sheet = (u8)(rnd(4) == 0);
            at.row = rnd(T_ROWS);
            at.col = (u8)rnd(USED_COLS);
            random_text(&at);
            enter(&at, line);
            if (rnd(8) == 0 && line[0] == '=')
                fill(&at, (u16)(1 + rnd(12)), (u8)(1 + rnd(2)));
            if (rnd(3) == 0)            /* new input in the middle of it */
                fm_calc_step(calc, (u16)(1 + rnd(40)));
        }
        run_calc((u16)(1 + rnd(200)));
        fm_calc_progress(calc, &done, &all);
        CHECK(done >= 1 || all == 0);
        remember();
        t_calc_naive();
        bad += differ("changes") != 0;
        if (i % 97 == 0) {              /* and everything anew */
            fm_calc_all(calc, T_SHEETS);
            run_calc(1000);
            bad += differ("all") != 0;
        }
        if (i % 40 == 39)
            t_wipe(), fm_deps_reset(t_deps);
    }
    CHECK_EQ(bad, 0);
    CHECK_EQ(t_nomem, 0);
    close_calc();
}

/* The same whatever the size of the slices. */
static void test_slices(void)
{
    FmCell at;
    u16 i, slice;
    int bad = 0;

    open_calc();
    seed = 77;
    for (i = 0; i < 120; i++) {
        at.sheet = (u8)(rnd(6) == 0);
        at.row = rnd(T_ROWS);
        at.col = (u8)rnd(USED_COLS);
        random_text(&at);
        enter(&at, line);
    }
    run_calc(30000);
    remember();
#ifdef GUS_HOST
    for (slice = 1; slice <= 300; slice++) {
#else
    for (slice = 1; slice <= 81; slice = (u16)(slice * 3)) {
#endif
        fm_calc_all(calc, T_SHEETS);
        run_calc(slice);
        bad += differ("slices") != 0;
        if (bad > 2)
            break;
    }
    CHECK_EQ(bad, 0);
    close_calc();
}

static void is(const char *cell, const char *want)
{
    static char buf[FM_TEXT_MAX + 8];
    FmCell c;

    t_where(cell, &c);
    t_show(&t_cell(c.sheet, c.row, c.col)->v, buf);
    CHECK_STR(buf, want);
}

static void put(const char *cell, const char *text)
{
    FmCell c;

    t_where(cell, &c);
    enter(&c, text);
}

static void test_circles(void)
{
    open_calc();
    put("A1", "=A1+1");
    put("B1", "=B2");
    put("B2", "=B3+1");
    put("B3", "=B1");
    put("C1", "=B2*2");                 /* reads a circle */
    put("C2", "=IFERROR(B1,5)");        /* that cannot be hidden */
    put("C3", "=IF(TRUE,7,B1)");        /* the branch not taken is not read */
    put("D1", "=SUM(D1:D3)");
    put("E1", "=SUM(E2:E3)");
    put("E2", "4");
    run_calc(50);
    is("A1", "#CIRC!");
    is("B1", "#CIRC!");
    is("B2", "#CIRC!");
    is("B3", "#CIRC!");
    is("C1", "#CIRC!");
    is("C2", "#CIRC!");
    is("C3", "7");
    is("D1", "#CIRC!");
    is("E1", "4");
    put("B3", "10");                    /* broken: all is well again */
    run_calc(50);
    is("B1", "11");
    is("C1", "22");
    is("C2", "11");
    is("A1", "#CIRC!");
    /* a circle only for some values */
    put("F1", "1");
    put("F2", "=IF(F1=1,5,F3)");
    put("F3", "=F2+1");
    run_calc(50);
    is("F3", "6");
    put("F1", "2");
    run_calc(50);
    is("F2", "#CIRC!");
    is("F3", "#CIRC!");
    put("F1", "1");
    run_calc(50);
    is("F2", "5");
    is("F3", "6");
    close_calc();
}

/* TODAY() is calculated when asked, and what reads it. */
static void test_volatile(void)
{
    FmNum now = t_host.now;

    open_calc();
    put("A1", "=TODAY()");
    put("A2", "=A1+1");
    put("A3", "=5+1");
    run_calc(50);
    is("A2", "46386");
    fm_from_i32(&t_host.now, 50000L);
    t_stores = 0;
    CHECK_EQ(fm_calc_volatile(calc), GE_OK);
    run_calc(50);
    is("A2", "50001");
    CHECK_EQ(t_stores, 2);
    t_host.now = now;
    close_calc();
}

/* Only what depends on a change is calculated, in few questions. */
static void test_small_change(void)
{
    FmCell at;
    u32 done, all;

    open_calc();
    t_type("A1", "10");
    t_type("B1", "=A1*2");
    t_where("B1", &at);
    fill(&at, 40, 1);
    t_type("C1", "=B1");
    t_type("C2", "=C1+B2");             /* a running balance */
    t_where("C2", &at);
    fill(&at, 39, 1);
    t_type("D1", "=SUM(B1:B40)");
    fm_calc_all(calc, 1);
    run_calc(1000);
    is("C40", "20");
    is("D1", "20");
    t_stores = t_marks = t_gets = t_nexts = 0;
    put("A40", "1");
    run_calc(1000);
    is("C40", "22");
    is("D1", "22");
    CHECK_EQ(t_stores, 3);
    fm_calc_progress(calc, &done, &all);
    CHECK_EQ(done, 3);
    CHECK_EQ(all, 3);
    CHECK(t_marks < 10);
    put("A1", "0");
    run_calc(1000);
    is("C40", "2");
    CHECK_EQ(t_stores, 3 + 42);
    close_calc();
}

/* A workbook just read from a file: every formula is stale from the start. */
static void test_all_stale(void)
{
    FmCell at;

    open_calc();
    t_type("A1", "=A2+1");
    t_type("A2", "4");
    t_type("My Data!B2", "=Sheet1!A1*2");
    t_where("A1", &at);
    t_state(NULL, &at, FM_STALE);
    t_where("My Data!B2", &at);
    t_state(NULL, &at, FM_STALE);
    fm_calc_all(calc, T_SHEETS);
    run_calc(50);
    is("A1", "5");
    is("My Data!B2", "10");
    close_calc();
}

/* A long chain the wrong way round: each formula needs the one below. */
static void test_chain(void)
{
    FmCell at;
    char buf[40];
    static void *hog[200];
    u16 i, n;
    int rc;

    open_calc();
    for (i = 0; i < T_ROWS * 8U - 1; i++) {
        at.sheet = 0;
        at.row = (u16)(i % T_ROWS);
        at.col = (u8)(i / T_ROWS);
        if (at.row == T_ROWS - 1)
            gus_fmt(buf, sizeof buf, "=%c1+1", 'B' + at.col);
        else
            gus_fmt(buf, sizeof buf, "=%c%d+1", 'A' + at.col, at.row + 2);
        CHECK_EQ(t_put(&at, buf), GE_OK);
    }
    t_type("H40", "0");
    fm_calc_all(calc, 1);
    run_calc(7);
    is("A1", "319");
    /* no memory for so many that wait: it says so, and nothing is lost */
    n = 0;
    while (n < GUS_COUNT(hog) && (hog[n] = mem_palloc(1000)) != NULL)
        n++;
    CHECK(n < GUS_COUNT(hog));
    put("H40", "1");
    fm_calc_all(calc, 1);
    while ((rc = fm_calc_step(calc, 100)) == 1)
        ;
    CHECK_EQ(rc, GE_NOMEM);
    while (n > 0)
        mem_pfree(hog[--n]);
    run_calc(100);
    is("A1", "320");
    /* sums of sums, which are parked half done */
    for (i = 0; i < 20; i++) {
        gus_fmt(buf, sizeof buf, "=SUM(I%d:I40)", i + 2);
        at.sheet = 0;
        at.row = i;
        at.col = 8;
        enter(&at, buf);
    }
    put("I40", "1");
    run_calc(3);
    is("I20", "1");
    is("I1", "524288");
    close_calc();
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(150000UL, 60000UL, 0) != GE_OK) {
        printf("FAIL no memory\n");
        return 1;
    }
    t_open();
    GT_RUN(test_graph);
    GT_RUN(test_runs);
    GT_RUN(test_circles);
    GT_RUN(test_volatile);
    GT_RUN(test_small_change);
    GT_RUN(test_all_stale);
    GT_RUN(test_chain);
    GT_RUN(test_random);
    GT_RUN(test_slices);
    t_close();
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_locks(), 0);
    mem_shutdown();
    return GT_END();
}
