/* cagoal.c -- formulas with other inputs: goal seek and what-if tables
 * (CA-24).
 *
 * A CaTry has a store of its own for each sheet, with the inputs and the
 * formulas that depend on them. The formula core sees it through a host that
 * looks there first, and in the workbook for all else. So the workbook and
 * what is on the screen stay as they are, whatever is tried. */
#include "ca_int.h"
#include "ca_more.h"
#include "ca_rule.h"

struct CaTry {
    FmHost host;                /* ctx: the CaTry */
    CaBook *b;
    FmCalc *calc;
    CaStore *st[CA_SHEETS];     /* NULL: nothing on this sheet */
    FmCell in[CA_TRY_INPUTS];
    u8 inputs;
    u8 bad;                     /* no memory for a cell */
    char text[FM_TEXT_MAX + 1];
};

/* ================= the host ================= */

static int is_input(const CaTry *t, u8 sheet, u16 row, u8 col)
{
    u8 i;

    for (i = 0; i < t->inputs; i++)
        if (t->in[i].sheet == sheet && t->in[i].row == row &&
            t->in[i].col == col)
            return 1;
    return 0;
}

static CaStore *store_of(CaTry *t, u8 sheet)
{
    if (t->st[sheet] == NULL) {
        t->st[sheet] = mem_palloc(sizeof(CaStore));
        if (t->st[sheet] == NULL)
            t->bad = 1;
        else
            ca_st_init(t->st[sheet]);
    }
    return t->st[sheet];
}

/* 1: the cell is here. */
static int here(CaTry *t, const FmCell *c, CaCell *cell)
{
    return c->sheet < CA_SHEETS && t->st[c->sheet] != NULL &&
        ca_st_value(t->st[c->sheet], c->row, c->col, cell);
}

static int t_get(void *ctx, const FmCell *c, FmVal *v)
{
    CaTry *t = ctx;
    CaCell cell;

    if (here(t, c, &cell)) {
        *v = cell.v;
        return (cell.flags & CE_STATE) >> CE_STATE_AT;
    }
    (void)t->b->host.get(t->b, c, v);
    return FM_CLEAN;
}

static int t_next(void *ctx, const FmRange *r, FmCell *at, FmVal *v)
{
    CaTry *t = ctx;
    FmCell a = *at, b = *at;
    CaStore *st = r->sheet < CA_SHEETS ? t->st[r->sheet] : NULL;
    u8 flags;
    int rc;

    rc = t->b->host.next(t->b, r, &a, v);
    if (st == NULL || !ca_st_next(st, r, &b, CA_FILLED, &flags)) {
        if (rc == FM_END)
            return FM_END;
        *at = a;
        return FM_CLEAN;
    }
    if (rc != FM_END &&
        (a.row < b.row || (a.row == b.row && a.col < b.col))) {
        *at = a;
        return FM_CLEAN;
    }
    *at = b;
    at->sheet = r->sheet;
    return t_get(ctx, at, v);
}

static int t_stale(void *ctx, const FmRange *r, FmCell *at)
{
    CaTry *t = ctx;
    u8 flags;

    return r->sheet < CA_SHEETS && t->st[r->sheet] != NULL &&
        ca_st_next(t->st[r->sheet], r, at, CA_STALE, &flags) ? FM_STALE
                                                             : FM_END;
}

static u16 t_code(void *ctx, const FmCell *c, u8 *buf)
{
    CaTry *t = ctx;

    return is_input(t, c->sheet, c->row, c->col) ? 0
        : t->b->host.code(t->b, c, buf);
}

static void t_store(void *ctx, const FmCell *c, const FmVal *v)
{
    CaTry *t = ctx;
    FmVal err;

    if (t->st[c->sheet] != NULL &&
        ca_st_result(t->st[c->sheet], c->row, c->col, v) < 0) {
        t->bad = 1;
        memset(&err, 0, sizeof err);
        err.type = FMV_ERR;
        err.err = FME_VALUE;
        (void)ca_st_result(t->st[c->sheet], c->row, c->col, &err);
    }
}

static void t_state(void *ctx, const FmCell *c, int state)
{
    CaTry *t = ctx;

    if (t->st[c->sheet] != NULL)
        ca_st_state(t->st[c->sheet], c->row, c->col, state);
}

/* Formulas of the workbook come here when they are needed. */
static u16 t_mark(void *ctx, const FmRange *r)
{
    static const u8 none[1] = { 0 };
    CaTry *t = ctx;
    CaSheet *s = ca_sheet(t->b, r->sheet);
    CaStore *st;
    CaCell c;
    FmCell at;
    u8 flags;
    u16 n = 0;

    if (s == NULL)
        return 0;
    at.sheet = r->sheet;
    at.row = r->r0;
    at.col = r->c0;
    while (at.row <= r->r1 &&
           ca_st_next(&s->st, r, &at, CA_FORMULAS, &flags)) {
        st = store_of(t, r->sheet);
        if (st == NULL)
            break;
        if (!is_input(t, at.sheet, at.row, at.col)) {
            if (!ca_st_value(st, at.row, at.col, &c)) {
                memset(&c, 0, sizeof c);
                c.flags = CE_FORMULA | CE_STALE;
                c.code = none;
                c.clen = 1;
                if (ca_st_write(st, at.row, at.col, &c) != GE_OK) {
                    t->bad = 1;
                    break;
                }
                n++;
            } else if ((c.flags & CE_STATE) == 0) {
                ca_st_state(st, at.row, at.col, FM_STALE);
                n++;
            }
        }
        if (at.col < r->c1) {
            at.col++;
        } else {
            at.col = r->c0;
            at.row++;
        }
    }
    return n;
}

#define BOOK(ctx) (((CaTry *)(ctx))->b)

static int t_sheet_find(void *ctx, const char *name, u16 len)
{
    return BOOK(ctx)->host.sheet_find(BOOK(ctx), name, len);
}

static void t_sheet_name(void *ctx, u8 sheet, char *buf)
{
    BOOK(ctx)->host.sheet_name(BOOK(ctx), sheet, buf);
}

static i32 t_name_find(void *ctx, const char *name, u16 len)
{
    return BOOK(ctx)->host.name_find(BOOK(ctx), name, len);
}

static void t_name_text(void *ctx, u16 id, char *buf)
{
    BOOK(ctx)->host.name_text(BOOK(ctx), id, buf);
}

static int t_name_get(void *ctx, u16 id, FmVal *v, FmRange *r)
{
    return BOOK(ctx)->host.name_get(BOOK(ctx), id, v, r);
}

static int t_hidden(void *ctx, u8 sheet, u16 row)
{
    return BOOK(ctx)->host.hidden(BOOK(ctx), sheet, row);
}

/* ================= trying ================= */

CaTry *ca_try_new(CaBook *b)
{
    CaTry *t;

    if (b->deps == NULL || !b->known)
        return NULL;
    t = mem_pcalloc(sizeof *t);
    if (t == NULL)
        return NULL;
    t->b = b;
    t->host = b->host;                  /* the settings */
    t->host.ctx = t;
    t->host.get = t_get;
    t->host.next = t_next;
    t->host.stale = t_stale;
    t->host.sheet_find = t_sheet_find;
    t->host.sheet_name = t_sheet_name;
    t->host.name_find = t_name_find;
    t->host.name_text = t_name_text;
    t->host.name_get = t_name_get;
    t->host.code = t_code;
    t->host.store = t_store;
    t->host.state = t_state;
    t->host.mark = t_mark;
    t->host.hidden = b->host.hidden != NULL ? t_hidden : NULL;
    t->calc = fm_calc_new(&t->host, b->deps);
    if (t->calc == NULL) {
        mem_pfree(t);
        return NULL;
    }
    return t;
}

void ca_try_free(CaTry *t)
{
    u16 i;

    if (t == NULL)
        return;
    fm_calc_free(t->calc);
    for (i = 0; i < CA_SHEETS; i++)
        if (t->st[i] != NULL) {
            ca_st_free(t->st[i]);
            mem_pfree(t->st[i]);
        }
    mem_pfree(t);
}

int ca_try_set(CaTry *t, int i, const FmCell *at, const FmVal *v)
{
    CaStore *st = store_of(t, at->sheet);
    CaCell c;
    FmRange r;
    int rc;

    if (st == NULL)
        return GE_NOMEM;
    t->in[i] = *at;
    t->inputs = (u8)GUS_MAX(t->inputs, i + 1);
    memset(&c, 0, sizeof c);
    c.v = *v;
    /* an empty one must be found here, too: it has a look */
    c.look = 1;
    rc = ca_st_write(st, at->row, at->col, &c);
    if (rc != GE_OK)
        return rc;
    ca_range_set(&r, at->sheet, at->row, at->col, at->row, at->col);
    return fm_calc_changed(t->calc, &r);
}

int ca_try_step(CaTry *t, u16 ops)
{
    const int rc = fm_calc_step(t->calc, ops);

    return t->bad ? GE_NOMEM : rc;
}

void ca_try_get(CaTry *t, const FmCell *at, FmVal *v)
{
    (void)t_get(t, at, v);
    if (v->type == FMV_TEXT) {
        memcpy(t->text, v->u.t, v->len);
        v->u.t = t->text;
    }
}

/* ================= goal seek ================= */

typedef struct Point {
    FmNum x, y;                 /* y: how far from the goal */
} Point;

static void absolute(FmNum *n)
{
    n->hi &= 0x7FFFFFFFUL;
}

static int negative(const FmNum *n)
{
    return (n->hi & 0x80000000UL) != 0;
}

/* p->y for p->x; the nearest so far is kept in g. 1: the result is no
 * number. */
static int try_x(CaTry *t, CaGoal *g, Point *p, FmNum *best,
                 int (*tick)(u16 permille))
{
    FmVal v;
    FmNum y, d;
    int rc;

    if (g->tries >= CA_GOAL_TRIES)
        return GE_NOTFOUND;
    fm_val_set(&v, &p->x);
    rc = ca_try_set(t, 0, &g->input, &v);
    while (rc == GE_OK && (rc = ca_try_step(t, 100)) == 1)
        rc = tick != NULL ? tick((u16)(g->tries * 1000UL / CA_GOAL_TRIES))
            : GE_OK;
    if (rc != GE_OK)
        return rc;
    g->tries++;
    ca_try_get(t, &g->target, &v);
    if (v.type != FMV_INT && v.type != FMV_NUM)
        return 1;
    fm_val_num(&v, &y);
    if (fm_sub(&p->y, &y, &g->goal) != 0)
        return 1;
    d = p->y;
    absolute(&d);
    if (g->tries == 1 || fm_cmp(&d, best) < 0) {
        *best = d;
        g->x = p->x;
        g->y = y;
    }
    return GE_OK;
}

/* x where the line through both points is 0. Returns 0 if there is none. */
static int secant(const Point *a, const Point *b, FmNum *x)
{
    FmNum dx, dy;

    return fm_sub(&dx, &b->x, &a->x) == 0 && fm_sub(&dy, &b->y, &a->y) == 0 &&
        fm_div(&dx, &dx, &dy) == 0 && fm_mul(&dx, &dx, &b->y) == 0 &&
        fm_sub(x, &b->x, &dx) == 0;
}

static void middle(const Point *a, const Point *b, FmNum *x)
{
    FmNum half;

    half.hi = 0x3FE00000UL;
    half.lo = 0;
    if (fm_sub(x, &b->x, &a->x) || fm_mul(x, x, &half) || fm_add(x, x, &a->x))
        *x = a->x;
}

/* The next place to look for a result on the other side of the goal, when lines
 * lead nowhere: x/2, x/4..., then x + s and x - s for s that doubles. */
#define LINES 25
#define SCAN 75

static int scan(int k, const FmNum *from, FmNum *x)
{
    FmNum two, s;

    fm_from_i32(&two, 2);
    s = *from;
    absolute(&s);
    if (fm_cmp(&s, &fm_zero) == 0)
        s = fm_one;
    *x = *from;
    if (k < 15) {
        for (; k >= 0; k--)
            (void)fm_div(x, x, &two);
        return 1;
    }
    k -= 15;
    if (k >= 30)
        fm_neg(&s, &s);
    k %= 30;
    for (; k < 10; k++)                 /* from a thousandth on */
        (void)fm_div(&s, &s, &two);
    for (; k > 10; k--)
        (void)fm_mul(&s, &s, &two);
    return fm_add(x, x, &s) == 0;
}

static int seek(CaTry *t, CaGoal *g, int (*tick)(u16 permille))
{
    Point a, b, c;
    FmNum best, close, k, width, was;
    FmVal v;
    int rc, bracket, i, slow = 0, k_scan = 0;
    Point start;

    best = was = fm_zero;
    /* near enough: 1e-9 of the goal, or 1e-9 */
    (void)fm_num_parse("1E-9", 4, &k);
    close = g->goal;
    absolute(&close);
    if (fm_cmp(&close, &fm_one) < 0)
        close = fm_one;
    (void)fm_mul(&close, &close, &k);

    ca_try_get(t, &g->input, &v);
    if (v.type == FMV_INT || v.type == FMV_NUM)
        fm_val_num(&v, &a.x);
    else
        a.x = fm_zero;
    rc = try_x(t, g, &a, &best, tick);
    if (rc == 1) {                      /* 1/x with nothing in it */
        a.x = fm_one;
        g->tries = 0;
        rc = try_x(t, g, &a, &best, tick);
        if (rc == 1)
            return GE_FORMAT;
    }
    if (rc != GE_OK || fm_cmp(&best, &close) <= 0)
        return rc;
    start = a;
    /* a second point: a hundredth further, or 1 */
    (void)fm_num_parse("1.01", 4, &k);
    if (fm_mul(&b.x, &a.x, &k) != 0 || fm_cmp(&a.x, &fm_zero) == 0)
        (void)fm_add(&b.x, &a.x, &fm_one);
    rc = try_x(t, g, &b, &best, tick);
    for (i = 0; rc == 1 && i < 40; i++) {
        middle(&a, &b, &b.x);
        rc = try_x(t, g, &b, &best, tick);
    }
    fm_from_i32(&k, 10);
    while (rc == GE_OK && fm_cmp(&best, &close) > 0) {
        bracket = negative(&a.y) != negative(&b.y);
        if (!bracket && g->tries >= LINES) {
            if (k_scan == SCAN)
                return GE_NOTFOUND;
            if (k_scan % 15 == 0 && k_scan != 30 && k_scan != 60)
                a = start;
            if (scan(k_scan++, &start.x, &c.x)) {
                rc = try_x(t, g, &c, &best, tick);
                if (rc == GE_OK) {
                    b = c;
                    if (negative(&a.y) == negative(&b.y))
                        a = b;
                } else if (rc == 1) {
                    rc = GE_OK;
                }
            }
            continue;
        }
        if (fm_sub(&width, &b.x, &a.x) != 0)
            return GE_NOTFOUND;
        absolute(&width);
        if (bracket) {
            /* the line, unless the interval does not get smaller fast */
            if (slow >= 2 || !secant(&a, &b, &c.x) ||
                fm_cmp(&c.x, &a.x) == fm_cmp(&c.x, &b.x)) {
                middle(&a, &b, &c.x);
                slow = 0;
            }
            if (fm_cmp(&c.x, &a.x) == 0 || fm_cmp(&c.x, &b.x) == 0) {
                middle(&a, &b, &c.x);
                if (fm_cmp(&c.x, &a.x) == 0 || fm_cmp(&c.x, &b.x) == 0)
                    return GE_NOTFOUND; /* it jumps over the goal */
            }
        } else {
            if (!secant(&a, &b, &c.x) || fm_cmp(&c.x, &b.x) == 0) {
                /* flat: further away */
                if (fm_mul(&width, &width, &k) != 0 ||
                    fm_add(&c.x, &b.x, &width) != 0)
                    return GE_NOTFOUND;
            } else {                    /* not further than 10 times */
                FmNum off;

                if (fm_sub(&off, &c.x, &b.x) != 0 ||
                    fm_mul(&width, &width, &k) != 0)
                    return GE_NOTFOUND;
                if (negative(&off))
                    fm_neg(&width, &width);
                absolute(&off);
                was = width;
                absolute(&was);
                if (fm_cmp(&off, &was) > 0 &&
                    fm_add(&c.x, &b.x, &width) != 0)
                    return GE_NOTFOUND;
            }
        }
        rc = try_x(t, g, &c, &best, tick);
        for (i = 0; rc == 1 && i < 40; i++) {
            middle(&b, &c, &c.x);
            rc = try_x(t, g, &c, &best, tick);
        }
        if (rc != GE_OK)
            break;
        if (bracket) {
            FmNum now;

            if (negative(&c.y) == negative(&a.y))
                a = c;
            else
                b = c;
            (void)fm_sub(&now, &b.x, &a.x);
            absolute(&now);
            (void)fm_add(&now, &now, &now);
            slow = fm_cmp(&now, &width) > 0 ? slow + 1 : 0;
        } else {
            a = b;
            b = c;
        }
    }
    return rc == 1 ? GE_NOTFOUND : rc;
}

int ca_goal_run(CaBook *b, CaGoal *g, int (*tick)(u16 permille))
{
    CaSheet *s = ca_sheet(b, g->target.sheet);
    CaCell c;
    CaTry *t;
    int rc;

    g->tries = 0;
    g->x = g->y = fm_zero;
    if (s == NULL || ca_sheet(b, g->input.sheet) == NULL)
        return GE_RANGE;
    if (!ca_st_value(&s->st, g->target.row, g->target.col, &c) ||
        !(c.flags & CE_FORMULA))
        return GE_FORMAT;
    t = ca_try_new(b);
    if (t == NULL)
        return GE_NOMEM;
    rc = seek(t, g, tick);
    ca_try_free(t);
    return rc;
}

/* ================= what-if tables ================= */

void ca_what_text(const CaBook *b, const CaWhat *t, char *buf, u16 size)
{
    FmRange r;

    *buf = 0;
    ca_tool_range(b, buf, size, "range", &t->r);
    ca_range_set(&r, t->in[0].sheet, t->in[0].row, t->in[0].col, t->in[0].row,
                 t->in[0].col);
    ca_tool_range(b, buf, size, "in1", &r);
    if (t->two) {
        ca_range_set(&r, t->in[1].sheet, t->in[1].row, t->in[1].col,
                     t->in[1].row, t->in[1].col);
        ca_tool_range(b, buf, size, "in2", &r);
    } else if (t->across) {
        ca_tool_word(buf, size, "values", "across");
    }
}

static int cell_of(const CaBook *b, u8 sheet, const char *text,
                   const char *key, FmCell *at)
{
    FmRange r;
    const int rc = ca_tool_get(b, sheet, text, key, &r);

    if (rc == GE_OK) {
        at->sheet = r.sheet;
        at->row = r.r0;
        at->col = r.c0;
    }
    return rc;
}

int ca_what_parse(const CaBook *b, u8 sheet, const char *text, CaWhat *t)
{
    char buf[10];

    memset(t, 0, sizeof *t);
    if (ca_tool_get(b, sheet, text, "range", &t->r) != GE_OK ||
        cell_of(b, sheet, text, "in1", &t->in[0]) != GE_OK ||
        t->r.r0 == t->r.r1 || t->r.c0 == t->r.c1)
        return GE_FORMAT;
    t->two = (u8)(cell_of(b, sheet, text, "in2", &t->in[1]) == GE_OK);
    t->across = (u8)(ca_word(text, "values", buf, sizeof buf) &&
                     strcmp(buf, "across") == 0);
    return GE_OK;
}

struct CaWhatJob {
    CaBook *b;
    CaWhat w;
    CaTry *t;
    CaStore res;                /* the results, at their places */
    u16 i, j;                   /* the next one: j is the inner loop */
    u8 set;                     /* its inputs are in */
};

CaWhatJob *ca_whatjob_new(CaBook *b, const CaWhat *w)
{
    CaWhatJob *j = mem_pcalloc(sizeof *j);

    if (j == NULL)
        return NULL;
    j->b = b;
    j->w = *w;
    j->i = j->j = 1;
    ca_st_init(&j->res);
    j->t = ca_try_new(b);
    if (j->t == NULL) {
        mem_pfree(j);
        return NULL;
    }
    return j;
}

void ca_whatjob_free(CaWhatJob *j)
{
    if (j == NULL)
        return;
    ca_try_free(j->t);
    ca_st_free(&j->res);
    mem_pfree(j);
}

/* i counts values of the first input, j the second's or the formulas. */
static void sizes(const CaWhat *w, u16 *i, u16 *j)
{
    const u16 rows = (u16)(w->r.r1 - w->r.r0 + 1);
    const u16 cols = (u16)(w->r.c1 - w->r.c0 + 1);
    const int turned = w->across && !w->two;

    *i = turned ? cols : rows;
    *j = turned ? rows : cols;
}

static void place(const CaWhat *w, u16 i, u16 j, FmCell *at)
{
    const int turned = w->across && !w->two;

    at->sheet = w->r.sheet;
    at->row = (u16)(w->r.r0 + (turned ? j : i));
    at->col = (u8)(w->r.c0 + (turned ? i : j));
}

static int input(CaWhatJob *j, int no, const FmCell *from)
{
    CaCell c;
    FmVal v;

    /* as the workbook has it, not as it is with other inputs */
    (void)ca_st_value(&j->b->sheet[from->sheet]->st, from->row, from->col, &c);
    v = c.v;
    return ca_try_set(j->t, no, &j->w.in[no], &v);
}

int ca_whatjob_step(CaWhatJob *j, u16 ops)
{
    FmCell at, formula;
    CaCell c;
    u16 ni, nj;
    int rc;

    sizes(&j->w, &ni, &nj);
    if (j->i >= ni)
        return 0;
    if (!j->set) {
        place(&j->w, j->i, 0, &at);
        rc = j->j == 1 ? input(j, 0, &at) : GE_OK;
        if (rc == GE_OK && j->w.two) {
            place(&j->w, 0, j->j, &at);
            rc = input(j, 1, &at);
        }
        if (rc != GE_OK)
            return rc;
        j->set = 1;
    }
    rc = ca_try_step(j->t, ops);
    if (rc != 0)
        return rc;
    memset(&c, 0, sizeof c);
    place(&j->w, 0, j->w.two ? 0 : j->j, &formula);
    ca_try_get(j->t, &formula, &c.v);
    place(&j->w, j->i, j->j, &at);
    rc = ca_st_write(&j->res, at.row, at.col, &c);
    if (rc != GE_OK)
        return rc;
    if (++j->j < nj) {
        j->set = (u8)!j->w.two;         /* the next formula, same input */
        return 1;
    }
    j->j = 1;
    j->set = 0;
    return ++j->i < ni;
}

u16 ca_whatjob_done(const CaWhatJob *j)
{
    u16 ni, nj;

    sizes(&j->w, &ni, &nj);
    return (u16)(((u32)(j->i - 1) * (nj - 1) + j->j - 1) * 1000 /
                 ((u32)(ni - 1) * (nj - 1)));
}

void ca_whatjob_put(CaWhatJob *j, CaEdit *e)
{
    CaStore *st = &j->b->sheet[j->w.r.sheet]->st;
    FmCell at;
    CaCell c, old;
    u16 row, col;

    at.sheet = j->w.r.sheet;
    for (row = (u16)(j->w.r.r0 + 1); row <= j->w.r.r1 && !e->rc; row++)
        for (col = (u16)(j->w.r.c0 + 1); col <= j->w.r.c1; col++) {
            at.row = row;
            at.col = (u8)col;
            (void)ca_st_value(st, row, col, &old);
            (void)ca_st_value(&j->res, row, col, &c);
            c.look = old.look;
            ca_put(e, &at, &c);
        }
}
