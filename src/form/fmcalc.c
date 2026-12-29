/* fmcalc.c -- recalculation in slices.
 *
 * Two passes over one list of areas ("jobs"). The marking pass makes the
 * formulas of an area stale and adds the areas of formulas that refer to it
 * at the end of the list; an area with nothing new in it is dropped. When all
 * is marked the evaluating pass goes through the list again and calculates
 * what is still stale.
 *
 * A formula that asks for a stale cell waits on a stack while that cell is
 * calculated first. The stack only holds which cell it is; a formula that has
 * already done much work is put away as it stands, the others begin again.
 * A formula that asks for one that waits has found a circle. */
#include "form_int.h"

#if defined(__GNUC__) && defined(__m68k__)
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc")          /* see fmnum.c */
#endif

typedef struct Job {
    FmRange area;
    u8 flags;
} Job;

#define J_FORCE 1               /* its cells have changed: ask who reads them */
#define J_ALL 2                 /* everything is marked anyway: do not ask */
#define J_DROP 4                /* nothing to calculate */

typedef struct Frame {
    FmCell cell;
    MemH parked;                /* the state of its formula, or 0 */
} Frame;

#define JOBS 256                /* in a block */
#define JOB_BLOCKS 64
#define FRAMES 256
#define FRAME_BLOCKS 128
#define WORTH_KEEPING 8         /* operations done: then a formula is parked */

struct FmCalc {
    const FmHost *host;
    FmDeps *deps;
    FmEval *eval;
    Job *job[JOB_BLOCKS];
    Frame *frame[FRAME_BLOCKS];
    u16 jobs;                   /* in the list */
    u16 marked;                 /* the first job that is not marked yet */
    u16 calculated;             /* the first that may have stale cells */
    const FmRange *area;        /* of `calculated`, if begun */
    FmCell at;                  /* where work on the current job goes on */
    u8 begun;                   /* `at` is valid */
    u8 fresh;                   /* the marking pass found something new */
    u8 loaded;                  /* eval holds the formula on top */
    u16 depth;                  /* formulas on the stack */
    int failed;                 /* no memory for a job */
    u32 done, found;
};

#define JOB(c, i) (&(c)->job[(i) >> 8][(i) & (JOBS - 1)])
#define FRAME(c, i) (&(c)->frame[(i) >> 8][(i) & (FRAMES - 1)])

/* ---- the list of areas ---- */

static int add_job(FmCalc *c, const FmRange *r, u8 flags)
{
    Job *j;
    u16 b = (u16)(c->jobs >> 8);

    if (c->jobs > c->marked) {      /* often the same area many times */
        j = JOB(c, c->jobs - 1U);
        if (j->flags == flags && j->area.sheet == r->sheet &&
            r->r0 >= j->area.r0 && r->r1 <= j->area.r1 &&
            r->c0 >= j->area.c0 && r->c1 <= j->area.c1 &&
            !(c->jobs - 1U == c->marked && c->begun))
            return GE_OK;
    }
    if (b == JOB_BLOCKS)
        return GE_NOMEM;
    if (!c->job[b]) {
        c->job[b] = mem_palloc((u16)(JOBS * sizeof(Job)));
        if (!c->job[b])
            return GE_NOMEM;
    }
    j = JOB(c, c->jobs);
    j->area = *r;
    j->flags = flags;
    c->jobs++;
    return GE_OK;
}

static void add_readers(void *arg, const FmRange *area)
{
    FmCalc *c = arg;

    if (add_job(c, area, 0))
        c->failed = GE_NOMEM;
}

static void empty_list(FmCalc *c)
{
    u16 b;

    for (b = 1; b < JOB_BLOCKS && c->job[b]; b++) {
        mem_pfree(c->job[b]);
        c->job[b] = NULL;
    }
    c->jobs = c->marked = c->calculated = 0;
    c->begun = 0;
    c->failed = GE_OK;
}

/* ---- the stack ---- */

static int push(FmCalc *c, const FmCell *cell)
{
    Frame *f;
    u16 b = (u16)(c->depth >> 8);

    if (b == FRAME_BLOCKS)
        return GE_NOMEM;
    if (!c->frame[b]) {
        c->frame[b] = mem_palloc((u16)(FRAMES * sizeof(Frame)));
        if (!c->frame[b])
            return GE_NOMEM;
    }
    f = FRAME(c, c->depth);
    f->cell = *cell;
    f->parked = 0;
    c->depth++;
    c->loaded = 0;
    return GE_OK;
}

/* The formulas that wait are stale again, as if not begun. */
static void unwind(FmCalc *c)
{
    Frame *f;
    u16 b;

    while (c->depth > 0) {
        c->depth--;
        f = FRAME(c, c->depth);
        mem_free(f->parked);
        c->host->state(c->host->ctx, &f->cell, FM_STALE);
    }
    c->loaded = 0;
    for (b = 1; b < FRAME_BLOCKS && c->frame[b]; b++) {
        mem_pfree(c->frame[b]);
        c->frame[b] = NULL;
    }
}

/* ---- life ---- */

FmCalc *fm_calc_new(const FmHost *h, FmDeps *d)
{
    FmCalc *c = mem_pcalloc(sizeof(FmCalc));

    if (!c)
        return NULL;
    c->host = h;
    c->deps = d;
    c->eval = fm_eval_new(h);
    /* with these fm_calc_all always works */
    c->job[0] = mem_palloc((u16)(JOBS * sizeof(Job)));
    c->frame[0] = mem_palloc((u16)(FRAMES * sizeof(Frame)));
    if (!c->eval || !c->job[0] || !c->frame[0]) {
        fm_calc_free(c);
        return NULL;
    }
    return c;
}

void fm_calc_free(FmCalc *c)
{
    if (!c)
        return;
    if (c->job[0] && c->frame[0]) {
        unwind(c);
        empty_list(c);
    }
    mem_pfree(c->job[0]);
    mem_pfree(c->frame[0]);
    fm_eval_free(c->eval);
    mem_pfree(c);
}

/* New work comes: what is under way begins again. */
static void begin_again(FmCalc *c)
{
    unwind(c);
    if (c->jobs == 0)
        c->done = c->found = 0;
    if (c->marked == c->jobs)
        c->begun = 0;           /* the evaluating pass was at work */
}

int fm_calc_changed(FmCalc *c, const FmRange *r)
{
    int rc;

    begin_again(c);
    rc = add_job(c, r, J_FORCE);
    if (rc)
        c->failed = rc;
    return rc;
}

void fm_calc_all(FmCalc *c, u8 sheets)
{
    FmRange r;
    u8 i;

    unwind(c);
    empty_list(c);
    c->done = c->found = 0;
    r.r0 = 0;
    r.r1 = FM_ROWS - 1;
    r.c0 = 0;
    r.c1 = FM_COLS - 1;
    for (i = 0; i < sheets; i++) {
        r.sheet = i;
        add_job(c, &r, J_ALL);  /* the first block has room for them */
    }
}

int fm_calc_volatile(FmCalc *c)
{
    if (!c->deps)
        return GE_OK;
    begin_again(c);
    fm_deps_volatile(c->deps, add_readers, c);
    return c->failed;
}

void fm_calc_progress(const FmCalc *c, u32 *done, u32 *found)
{
    *done = c->done;
    *found = c->found;
}

/* ---- the marking pass ---- */

/* Marks a piece of the first area that is not marked: whole rows, about 64
 * cells. */
static void mark_some(FmCalc *c, u16 *budget)
{
    const FmHost *h = c->host;
    Job *j = JOB(c, c->marked);
    FmRange r = j->area;
    FmVal v;
    u16 n, wide = (u16)(r.c1 - r.c0 + 1), rows;
    int more = 1;

    if (!c->begun) {
        c->begun = 1;
        c->fresh = 0;
        c->at.sheet = r.sheet;
        c->at.row = r.r0;
        c->at.col = r.c0;
    }
    c->at.col = r.c0;
    rows = (u16)(wide < 64 ? 64 / wide : 1);
    if (r.r1 - c->at.row >= rows)       /* large: skip what is empty */
        more = h->next(h->ctx, &j->area, &c->at, &v) != FM_END;
    if (more) {
        r.r0 = c->at.row;
        if (r.r1 - r.r0 >= rows)
            r.r1 = (u16)(r.r0 + rows - 1);
        n = h->mark(h->ctx, &r);
        if (n)
            c->fresh = 1;
        c->found += n;
        n = (u16)(1 + n / 8);
        *budget = (u16)(*budget > n ? *budget - n : 0);
        c->at.row = (u16)(r.r1 + 1);
        if (r.r1 < j->area.r1)
            return;
    }
    if (!c->fresh && !(j->flags & (J_FORCE | J_ALL)))
        j->flags |= J_DROP;
    r = j->area;
    n = (u16)(c->deps && !(j->flags & J_ALL) &&
              (c->fresh || (j->flags & J_FORCE)));
    c->begun = 0;
    c->marked++;
    if (n) {
        fm_deps_each(c->deps, &r, add_readers, c);
        *budget = (u16)(*budget > 4 ? *budget - 4 : 0);
    }
}

/* ---- the evaluating pass ---- */

static void step_on(FmCalc *c, const FmRange *r)
{
    if (c->at.col < r->c1) {
        c->at.col++;
    } else {
        c->at.col = r->c0;
        c->at.row++;
    }
}

/* Finds the next stale cell. Returns 0 if there is none; *found is 0 if the
 * budget ended before. */
static int next_cell(FmCalc *c, u16 *budget, int *found)
{
    const FmHost *h = c->host;
    const FmRange *r = c->area;
    const Job *j;
    FmVal v;
    int state;
    u16 left = *budget;

    *found = 0;
    for (;;) {
        if (!c->begun) {
            if (c->calculated >= c->jobs)
                return 0;
            j = JOB(c, c->calculated);
            if (j->flags & J_DROP) {
                c->calculated++;
                continue;
            }
            c->begun = 1;
            c->area = r = &j->area;
            c->at.sheet = r->sheet;
            c->at.row = r->r0;
            c->at.col = r->c0;
        }
        if (c->at.row > r->r1)
            state = FM_END;
        else if (h->stale)
            state = h->stale(h->ctx, r, &c->at);
        else
            state = h->next(h->ctx, r, &c->at, &v);
        if (state == FM_END) {
            c->calculated++;
            c->begun = 0;
            continue;
        }
        if (state == FM_STALE) {
            *found = 1;
            break;
        }
        if (!h->stale)
            step_on(c, r);
        if (--left == 0)
            break;
    }
    *budget = left;
    return 1;
}

/* The formula on top needs another cell first: that one goes on top. */
static int waits(FmCalc *c)
{
    FmEval *e = c->eval;
    Frame *f = FRAME(c, c->depth - 1U);
    FmCell need;

    if (e->cost >= WORTH_KEEPING)
        f->parked = fm_eval_park(e);
    /* only now can another formula ask for this one */
    c->host->state(c->host->ctx, &f->cell, FM_BUSY);
    fm_eval_need(e, &need);
    return push(c, &need);
}

/* Works on the formula on top of the stack. */
static int calculate(FmCalc *c, u16 *budget)
{
    const FmHost *h = c->host;
    FmEval *e = c->eval;
    Frame *f = FRAME(c, c->depth - 1U);
    u16 len;
    int rc;

    if (!c->loaded) {
        len = h->code(h->ctx, &f->cell, e->code);
        if (len == 0) {                 /* it is no formula any more */
            mem_free(f->parked);
            h->state(h->ctx, &f->cell, FM_CLEAN);
            c->depth--;
            return GE_OK;
        }
        if (f->parked)
            fm_eval_unpark(e, f->parked, e->code, len);
        else
            fm_eval_begin(e, &f->cell, e->code, len);
        f->parked = 0;
        c->loaded = 1;
    }
    rc = fm_eval_run(e, budget);
    if (rc == FM_MORE)
        return GE_OK;
    if (rc == FM_BLOCKED)
        return waits(c);
    h->store(h->ctx, &f->cell, fm_eval_result(e));
    c->done++;
    c->loaded = 0;
    if (--c->depth == 0)
        step_on(c, c->area);
    return GE_OK;
}

/* Calculates a stale cell with nothing on the stack. A formula that cannot be
 * finished at once goes there. */
static int single(FmCalc *c, u16 *budget)
{
    const FmHost *h = c->host;
    FmEval *e = c->eval;
    u16 len = h->code(h->ctx, &c->at, e->code);

    if (len) {
        fm_eval_begin(e, &c->at, e->code, len);
        if (fm_eval_run(e, budget) == FM_DONE) {
            h->store(h->ctx, &c->at, &e->ret);
            c->done++;
            step_on(c, c->area);
            return GE_OK;
        }
        push(c, &c->at);                /* the first block is there */
        c->loaded = 1;
        return e->blocked ? waits(c) : GE_OK;
    }
    push(c, &c->at);
    return GE_OK;
}

int fm_calc_step(FmCalc *c, u16 ops)
{
    int rc, found;

    if (c->failed)
        return c->failed;
    while (ops > 0) {
        if (c->marked < c->jobs) {
            mark_some(c, &ops);
            if (c->failed)
                return c->failed;
        } else if (c->depth > 0) {
            rc = calculate(c, &ops);
            if (rc) {
                unwind(c);
                return rc;
            }
        } else if (!next_cell(c, &ops, &found)) {
            unwind(c);                  /* gives the memory back */
            empty_list(c);
            return 0;
        } else if (found) {
            rc = single(c, &ops);
            if (rc) {
                unwind(c);
                return rc;
            }
        }
    }
    return 1;
}
