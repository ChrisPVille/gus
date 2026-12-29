/* t_calc_store.c -- the cells of a sheet against a plain table. */
#include "gtest.h"
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "castore.h"
#include <string.h>

#define ROWS 60
#define COLS 40
#ifdef GUS_HOST
#define ROUNDS 60000L
#else
#define ROUNDS 1500L
#endif

static CaStore st;
static u16 grid[ROWS][COLS];    /* 0: no cell; else what is in it */
static u32 seed = 4711;
static u8 code[600];
static char text[256];

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

/* The cell that a number stands for. */
static void make(u16 id, CaCell *c)
{
    u16 i, n;

    memset(c, 0, sizeof *c);
    if (id == 0)
        return;
    c->look = (u16)(id % 7 == 0 ? id % 100 : 0);
    if (id % 4 == 1) {
        c->flags = (u8)(CE_FORMULA | (id % 3 << CE_STATE_AT));
        n = (u16)(1 + id % (id % 32 == 1 ? 510 : 30));
        for (i = 0; i < n; i++)
            code[i] = (u8)(id + i);
        c->code = code;
        c->clen = n;
    }
    switch (id % 11) {
    case 0: case 1: case 2: case 3:
        c->v.type = FMV_INT;
        c->v.u.i = (i32)id - 30000;
        break;
    case 4: case 5:
        c->v.type = FMV_NUM;
        c->v.u.n.hi = 0x40000000UL + id;
        c->v.u.n.lo = id;
        break;
    case 6: case 7: case 8:
        c->v.type = FMV_TEXT;
        c->v.len = (u16)(id % 25 == 0 ? id % 256 : id % 13);
        memset(text, 'a' + id % 26, 255);
        c->v.u.t = text;
        break;
    case 9:
        c->v.type = FMV_BOOL;
        c->v.err = (u8)(id & 1);
        break;
    case 10:
        if (!c->flags && !c->look)
            c->look = 1;            /* only a look */
        break;
    }
}

static int same_val(const FmVal *a, const FmVal *b)
{
    if (a->type != b->type)
        return 0;
    switch (a->type) {
    case FMV_INT:
        return a->u.i == b->u.i;
    case FMV_NUM:
        return a->u.n.hi == b->u.n.hi && a->u.n.lo == b->u.n.lo;
    case FMV_TEXT:
        return a->len == b->len && memcmp(a->u.t, b->u.t, a->len) == 0;
    case FMV_BOOL:
    case FMV_ERR:
        return a->err == b->err;
    }
    return 1;
}

static int same(const CaCell *a, const CaCell *b)
{
    return same_val(&a->v, &b->v) && a->flags == b->flags &&
        a->look == b->look && a->clen == b->clen &&
        (!a->clen || memcmp(a->code, b->code, a->clen) == 0);
}

static int cell_ok(u16 r, u16 c)
{
    CaCell a, b;

    make(grid[r][c], &b);
    ca_st_read(&st, r, c, &a);
    return same(&a, &b);
}

static void put(u16 r, u16 c, u16 id)
{
    CaCell x;

    make(id, &x);
    CHECK_EQ(ca_st_write(&st, r, c, &x), GE_OK);
    grid[r][c] = id;
}

static void all_ok(void)
{
    u16 r, c;
    u32 n = 0;
    int bad = 0;

    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++) {
            bad += !cell_ok(r, c);
            n += grid[r][c] != 0;
        }
    CHECK_EQ(bad, 0);
    CHECK_EQ((long)n, (long)st.cells);
    CHECK_EQ(ca_st_check(&st), GE_OK);
}

static int has(u16 id, int what)
{
    CaCell c;

    if (id == 0)
        return 0;
    make(id, &c);
    if (what == CA_ANY || c.clen)
        return 1;
    return what == CA_FILLED && c.v.type != FMV_EMPTY;
}

static void ranges(void)
{
    FmRange r;
    FmCell at;
    u16 row, col, a, b;
    u8 flags;
    int what, bad = 0, i;

    for (i = 0; i < 12; i++) {
        memset(&r, 0, sizeof r);
        a = rnd(ROWS);
        b = rnd(ROWS);
        r.r0 = GUS_MIN(a, b);
        r.r1 = GUS_MAX(a, b);
        a = rnd(COLS);
        b = i & 1 ? a : rnd(COLS);
        r.c0 = (u8)GUS_MIN(a, b);
        r.c1 = (u8)GUS_MAX(a, b);
        what = rnd(3);
        at.row = r.r0;
        at.col = r.c0;
        for (row = r.r0; row <= r.r1; row++)
            for (col = r.c0; col <= r.c1; col++) {
                if (!has(grid[row][col], what))
                    continue;
                if (!ca_st_next(&st, &r, &at, what, &flags) ||
                    at.row != row || at.col != col)
                    bad++;
                at.col++;
            }
        bad += ca_st_next(&st, &r, &at, what, &flags);
    }
    CHECK_EQ(bad, 0);
}

static void t_random(void)
{
    long i;
    u16 r, c;

    ca_st_init(&st);
    memset(grid, 0, sizeof grid);
    for (i = 0; i < ROUNDS; i++) {
        r = rnd(ROWS);
        c = rnd(COLS);
        put(r, c, (u16)(rnd(4) == 0 ? 0 : 1 + rnd(60000U)));
        if (!cell_ok(r, c))
            break;
        if (i % 500 == 0) {
            all_ok();
            ranges();
        }
    }
    CHECK_EQ(i, ROUNDS);
    all_ok();
    /* and everything out again, which never needs memory */
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            put(r, c, 0);
    CHECK_EQ(st.n, 0);
    CHECK_EQ((long)st.cells, 0);
    CHECK_EQ((long)st.formulas, 0);
    ca_st_free(&st);
    CHECK_EQ(mem_check(), GE_OK);
}

/* Filled in order, as from a file: the blocks are full. */
static void t_fill(void)
{
    CaCell x;
    u16 r, c;
    FmRange u;

    ca_st_init(&st);
    memset(&x, 0, sizeof x);
    x.v.type = FMV_INT;
    for (r = 0; r < 200; r++)
        for (c = 0; c < 10; c++) {
            x.v.u.i = r * 100 + c;
            CHECK_EQ(ca_st_write(&st, r, c, &x), GE_OK);
        }
    CHECK_EQ(st.n, 16);             /* 127 cells in a block */
    CHECK_EQ(ca_st_check(&st), GE_OK);
    CHECK(ca_st_used(&st, CA_FILLED, &u));
    CHECK(u.r0 == 0 && u.r1 == 199 && u.c0 == 0 && u.c1 == 9);
    ca_st_free(&st);
    CHECK(!ca_st_used(&st, CA_ANY, &u));
}

static void t_results(void)
{
    static const char *const words[] = { "", "ab", "abcdef", "abc", "x" };
    CaCell c;
    FmVal v;
    FmRange r;
    int i;

    ca_st_init(&st);
    memset(&c, 0, sizeof c);
    memset(&v, 0, sizeof v);
    c.flags = CE_FORMULA | CE_STALE;
    c.clen = 3;
    c.code = (const u8 *)"xyz";
    CHECK_EQ(ca_st_write(&st, 5, 5, &c), GE_OK);
    for (i = 0; i < 5; i++) {
        v.type = FMV_TEXT;
        v.u.t = words[i];
        v.len = (u16)strlen(words[i]);
        CHECK_EQ(ca_st_result(&st, 5, 5, &v), GE_OK);
        ca_st_read(&st, 5, 5, &c);
        CHECK(same_val(&c.v, &v));
        CHECK_EQ(c.flags, CE_FORMULA);
        CHECK(c.clen == 3 && memcmp(c.code, "xyz", 3) == 0);
        CHECK_EQ(ca_st_check(&st), GE_OK);
    }
    memset(&r, 0, sizeof r);
    r.r1 = 100;
    r.c1 = 4;
    CHECK_EQ(ca_st_mark(&st, &r), 0);
    r.c1 = 5;
    CHECK_EQ(ca_st_mark(&st, &r), 1);
    CHECK_EQ(ca_st_mark(&st, &r), 0);
    ca_st_code(&st, 5, 5, (const u8 *)"uvw");
    ca_st_state(&st, 5, 5, FM_BUSY);
    ca_st_look(&st, 5, 5, 9);
    ca_st_read(&st, 5, 5, &c);
    CHECK_EQ(c.flags, CE_FORMULA | (FM_BUSY << CE_STATE_AT));
    CHECK(c.look == 9 && c.code[0] == 'u');
    ca_st_free(&st);
}

static void t_shift(void)
{
    u16 r, c, at, n, i, k;

    ca_st_init(&st);
    memset(grid, 0, sizeof grid);
    for (i = 0; i < 400; i++)
        put(rnd(ROWS / 2), rnd(COLS / 2), (u16)(1 + rnd(60000U)));
    for (k = 0; k < 20; k++) {
        at = rnd(COLS / 2);
        n = (u16)(1 + rnd(8));
        ca_st_shift(&st, 1, at, (i16)n);
        for (r = 0; r < ROWS; r++)
            for (c = COLS; c-- > 0; )
                if (c >= at)
                    grid[r][c] = c >= at + n ? grid[r][c - n] : 0;
        if (k % 5 == 0)
            all_ok();
        /* put something in, take it out, close the gap */
        put(3, at, 77);
        put(3, at, 0);
        ca_st_shift(&st, 1, (u16)(at + n), (i16)-(i16)n);
        for (r = 0; r < ROWS; r++)
            for (c = at; c < COLS; c++)
                grid[r][c] = c + n < COLS ? grid[r][c + n] : 0;
        at = rnd(ROWS / 2);
        ca_st_shift(&st, 0, at, (i16)n);
        for (r = ROWS; r-- > at; )
            for (c = 0; c < COLS; c++)
                grid[r][c] = r >= at + n ? grid[r - n][c] : 0;
        if (k % 5 == 0)
            all_ok();
        ca_st_shift(&st, 0, (u16)(at + n), (i16)-(i16)n);
        for (r = at; r < ROWS; r++)
            for (c = 0; c < COLS; c++)
                grid[r][c] = r + n < ROWS ? grid[r + n][c] : 0;
    }
    all_ok();
    ca_st_free(&st);
}

static void t_permute(void)
{
    static u16 was[ROWS][COLS];
    u16 perm[ROWS], i, j, k, n, r, c, x;
    FmRange g;

    ca_st_init(&st);
    memset(grid, 0, sizeof grid);
    for (i = 0; i < 700; i++)       /* nothing in the first rows */
        put((u16)(5 + rnd(ROWS - 5)), rnd(COLS), (u16)(1 + rnd(60000U)));
    for (k = 0; k < 12; k++) {
        memset(&g, 0, sizeof g);
        g.r0 = rnd(k & 1 ? ROWS : 5);
        n = (u16)(1 + rnd((u16)(ROWS - g.r0)));
        g.r1 = (u16)(g.r0 + n - 1);
        g.c0 = (u8)rnd(COLS);
        g.c1 = (u8)(g.c0 + rnd((u16)(COLS - g.c0)));
        if (k % 4 == 0) {
            g.c0 = 0;
            g.c1 = 255;
        }
        for (i = 0; i < n; i++)
            perm[i] = i;
        for (i = n; i-- > 1; ) {
            j = rnd((u16)(i + 1));
            x = perm[i];
            perm[i] = perm[j];
            perm[j] = x;
        }
        CHECK_EQ(ca_st_permute(&st, &g, perm, n), GE_OK);
        memcpy(was, grid, sizeof grid);
        for (r = 0; r < n; r++)
            for (c = g.c0; c <= g.c1 && c < COLS; c++)
                grid[g.r0 + r][c] = was[g.r0 + perm[r]][c];
        all_ok();
    }
    ca_st_free(&st);
    CHECK_EQ(mem_check(), GE_OK);
}

/* Memory runs out: the cell is refused and the others are as they were. */
static void t_full(void)
{
    MemH fill[40];
    CaCell x;
    u16 r = 0, c = 0, n = 0, i;
    u32 cells;
    int rc = GE_OK;

    ca_st_init(&st);
    memset(grid, 0, sizeof grid);
    while (n < 40 && mem_largest() > 20000U &&
           (fill[n] = mem_alloc(16000)) != 0)
        n++;
    for (i = 0; i < 20000U && rc == GE_OK; i++) {
        r = rnd(ROWS);
        c = rnd(COLS);
        make((u16)(1 + i), &x);
        cells = st.cells;
        rc = ca_st_write(&st, r, c, &x);
        if (rc == GE_OK)
            grid[r][c] = (u16)(1 + i);
        else
            CHECK_EQ((long)cells, (long)st.cells);
    }
    if (rc) {
        CHECK_EQ(rc, GE_NOMEM);
        all_ok();
    }
    while (n > 0)
        mem_free(fill[--n]);
    ca_st_free(&st);
    CHECK_EQ(mem_check(), GE_OK);
}

int main(void)
{
    CHECK_EQ(mem_init(200000UL, 100000UL, 0), GE_OK);
    GT_RUN(t_random);
    GT_RUN(t_fill);
    GT_RUN(t_results);
    GT_RUN(t_shift);
    GT_RUN(t_permute);
    GT_RUN(t_full);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
