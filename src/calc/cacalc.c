/* cacalc.c -- recalculation in idle slices: compiling what a file had only as
 * text, finding out who refers to what, and calculating what changed. */
#include "ca_int.h"
#include "caop.h"
#include "ca_rule.h"
#include "gusos.h"
#include "gustui.h"            /* tui_date_dmy: no more of it */

#define code_buf (ca_room->calc_code)
#define src_buf (ca_room->calc_src)

/* Work between two looks at the clock, which costs 2 ms on the CMMC-68: as much
 * as was found to take most of a slice. In operations of the formula core;
 * looking for who refers to what is done for a quarter as many formulas. */
#define STEP_FIRST 20
#define STEP_MIN 5
#define STEP_MAX 2000             /* without a clock */
#define STEP_TIMED 45            /* or a slice after cheap work is too long */

static int any_formula(const CaBook *b)
{
    int i;

    for (i = 0; i < CA_SHEETS; i++)
        if (b->sheet[i] && b->sheet[i]->st.formulas)
            return 1;
    return 0;
}

/* ---- what has changed ---- */

static u32 cells_of(const FmRange *r)
{
    return (u32)(r->r1 - r->r0 + 1U) * (u16)(r->c1 - r->c0 + 1U);
}

/* Puts r into *p if the area of both has little else in it. */
static int join(FmRange *p, const FmRange *r)
{
    FmRange u = *p;

    if (p->sheet != r->sheet)
        return 0;
    u.r0 = GUS_MIN(u.r0, r->r0);
    u.r1 = GUS_MAX(u.r1, r->r1);
    u.c0 = GUS_MIN(u.c0, r->c0);
    u.c1 = GUS_MAX(u.c1, r->c1);
    if (cells_of(&u) > cells_of(p) + cells_of(r))
        return 0;
    *p = u;
    return 1;
}

int ca_area_add(FmRange *a, u8 *n, u8 max, const FmRange *r)
{
    if (*n && join(&a[*n - 1], r))
        return 1;
    /* The last one is complete; it may be the next row of the others. */
    while (*n > 1 && join(&a[*n - 2], &a[*n - 1]))
        --*n;
    if (*n == max)
        return 0;
    a[(*n)++] = *r;
    return 1;
}

void ca_pend(CaBook *b, const FmRange *r)
{
    if (!b->all && !ca_area_add(b->pend, &b->npend, CA_PENDING, r))
        b->all = 1;
}

void ca_pend_shift(CaBook *b, const FmAdjust *a)
{
    FmRange *r;
    u16 i;

    for (i = 0; i < b->npend; i++) {
        r = &b->pend[i];
        if (r->sheet != a->area.sheet)
            continue;
        if (fm_range_adjust(r, a) == FM_ADJ_GONE) {
            /* Formulas that referred to it have other code now, but for
             * those with whole columns or rows: they refer to the cells
             * beside it, too. */
            if (a->kind == FM_ADJ_DELROWS)
                r->r0 = r->r1 = GUS_MIN(a->area.r0, FM_ROWS - 1);
            else
                r->c0 = r->c1 = a->area.c0;
        }
    }
}

void ca_changed(CaBook *b, const FmRange *r, int layout)
{
    ca_pend(b, r);
    if (b->rules && b->rules->wide)
        ca_rules_values(b);
    if (b->touched)
        b->touched(b->touched_ctx, r, layout);
}

/* ---- dependencies ---- */

void ca_calc_stop(CaBook *b)
{
    if (b->calc)
        fm_calc_all(b->calc, 0);        /* gives up what it was doing */
    if (b->busy) {
        b->busy = 0;
        b->all = 1;
    }
    if (b->deps)
        fm_deps_reset(b->deps);
    b->known = 0;
    b->step = STEP_FIRST;
    memset(&b->at, 0, sizeof b->at);
}

/* Too large for this machine: every change calculates everything. */
static void give_up_deps(CaBook *b)
{
    b->poor = 1;
    fm_calc_free(b->calc);
    fm_deps_free(b->deps);
    b->calc = NULL;
    b->deps = NULL;
    b->busy = 0;
    b->all = 1;
}

void ca_deps_set(CaBook *b, const FmCell *at, const u8 *code, u16 len)
{
    if (!b->deps)
        return;                 /* they are collected later */
    if (len == 0)
        fm_deps_clear(b->deps, at);
    else if (fm_deps_set(b->deps, at, code, len))
        give_up_deps(b);
}

void ca_source_seen(CaBook *b, const FmCell *at)
{
    if (!b->sources || at->sheet < b->at.sheet ||
        (at->sheet == b->at.sheet && at->row <= b->at.row))
        memset(&b->at, 0, sizeof b->at);
    b->sources = 1;
}

/* The next cell with a formula at or after b->at. */
static int next_formula(CaBook *b, u8 *flags)
{
    FmRange all;

    for (; b->at.sheet < CA_SHEETS; b->at.sheet++) {
        if (b->sheet[b->at.sheet]) {
            ca_range_set(&all, b->at.sheet, 0, 0, FM_ROWS - 1, FM_COLS - 1);
            if (b->at.row < FM_ROWS &&
                ca_st_next(&b->sheet[b->at.sheet]->st, &all, &b->at,
                           CA_FORMULAS, flags))
                return 1;
        }
        b->at.row = 0;
        b->at.col = 0;
    }
    memset(&b->at, 0, sizeof b->at);
    return 0;
}

static void step_on(FmCell *at)
{
    if (at->col < FM_COLS - 1) {
        at->col++;
    } else {
        at->col = 0;
        at->row++;
    }
}

/* Compiles the formula of a cell. One that cannot be read becomes a text. */
static int compile_cell(CaBook *b, const FmCell *at)
{
    CaSheet *s = b->sheet[at->sheet];
    CaCell c;
    FmRange r;
    int rc;

    (void)ca_st_read(&s->st, at->row, at->col, &c);
    memcpy(src_buf, c.code, c.clen);
    src_buf[c.clen] = 0;
    rc = fm_compile(&b->host, at, src_buf, code_buf, &c.clen, NULL);
    if (rc == GE_OK) {
        c.code = code_buf;
        c.flags = CE_FORMULA | CE_STALE;
    } else {
        c.flags = 0;
        c.v.type = FMV_TEXT;
        c.v.u.t = src_buf;
        c.v.len = (u16)GUS_MIN(strlen(src_buf), FM_TEXT_MAX);
    }
    rc = ca_cell_put(b, at, &c);
    ca_range_set(&r, at->sheet, at->row, at->col, at->row, at->col);
    if (rc == GE_OK)
        ca_changed(b, &r, 0);
    return rc;
}

void ca_compile_all(CaBook *b)
{
    FmCell was = b->at;
    u8 flags;

    if (!b->sources)
        return;
    memset(&b->at, 0, sizeof b->at);
    b->sources = 0;
    while (next_formula(b, &flags)) {
        if (flags & CE_SOURCE)
            (void)compile_cell(b, &b->at);
        step_on(&b->at);
    }
    b->sources = 0;
    b->at = was;
    b->at.row = b->at.col = 0;
}

void ca_name_changed(CaBook *b, u16 id)
{
    FmRange all, r;
    FmCell at;
    CaCell c;
    u8 flags, i;

    for (i = 0; i < CA_SHEETS; i++) {
        if (!b->sheet[i] || b->sheet[i]->st.formulas == 0)
            continue;
        ca_range_set(&all, i, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        memset(&at, 0, sizeof at);
        while (at.row < FM_ROWS &&
               ca_st_next(&b->sheet[i]->st, &all, &at, CA_FORMULAS,
                          &flags)) {
            if (flags & CE_FORMULA) {
                (void)ca_st_read(&b->sheet[i]->st, at.row, at.col, &c);
                if (fm_code_uses_name(c.code, c.clen, id)) {
                    ca_deps_set(b, &at, c.code, c.clen);
                    ca_range_set(&r, i, at.row, at.col, at.row, at.col);
                    ca_pend(b, &r);
                }
            }
            step_on(&at);
        }
    }
}

/* ---- working ---- */

void ca_calc_clock(CaBook *b)
{
    u32 t = os_time();

    fm_from_time(t + (u32)os_tz_offset(t), &b->host.now);
    b->host.dmy = tui_date_dmy;
    b->host.seed = b->host.seed * 1103515245UL + t + 1;     /* for RAND */
}

int ca_calc_pending(const CaBook *b)
{
    return (b->npend || b->all || b->busy || b->sources) && any_formula(b);
}

void ca_calc_all(CaBook *b)
{
    b->npend = 0;
    b->all = 1;
    b->now = 1;
    b->full = 0;
    b->clock = 1;
}

static u8 sheets_end(const CaBook *b)
{
    int i = CA_SHEETS;

    while (i > 0 && !b->sheet[i - 1])
        i--;
    return (u8)i;
}

static int make_calc(CaBook *b)
{
    if (b->calc)
        return GE_OK;
    if (!b->deps && !b->poor) {
        b->deps = fm_deps_new(&b->host);
        b->known = 0;
        memset(&b->at, 0, sizeof b->at);
        if (!b->deps)
            b->poor = 1;
    }
    b->calc = fm_calc_new(&b->host, b->deps);
    return b->calc ? GE_OK : GE_NOMEM;
}

/* Some milliseconds of work. Returns 1 while there is more. */
static int work(CaBook *b)
{
    FmCell at;
    u8 flags;
    u16 i;
    int rc;

    if (b->sources) {
        for (i = 0; i < 3; i++) {
            if (!next_formula(b, &flags)) {
                b->sources = 0;
                break;
            }
            at = b->at;
            step_on(&b->at);
            if ((flags & CE_SOURCE) && compile_cell(b, &at)) {
                b->full = 1;
                b->sources = 0;
                return 0;
            }
        }
        return 1;
    }
    if (make_calc(b)) {
        b->full = 1;
        return 0;
    }
    if (!b->known && !b->poor) {
        for (i = (u16)(b->step / 4 + 1); i > 0; i--) {
            if (!next_formula(b, &flags)) {
                b->known = 1;
                break;
            }
            at = b->at;
            step_on(&b->at);
            ca_deps_set(b, &at, code_buf,
                        ca_st_formula(&b->sheet[at.sheet]->st, at.row, at.col,
                                      code_buf));
            ca_kind_idle(b, &at);
            if (b->poor)
                break;
        }
        return 1;
    }
    if (b->deps && fm_deps_settle(b->deps))
        return 1;
    if (b->rough && !b->busy && !b->poor) {
        for (i = (u16)(b->step / 4 + 1); i > 0; i--) {
            if (!next_formula(b, &flags)) {     /* another round, or not */
                b->rough = (u8)(b->rough & 0x80 ? (b->rough & 0x7F) + 1 : 0);
                break;
            }
            at = b->at;
            step_on(&b->at);
            ca_kind_idle(b, &at);
        }
        return 1;
    }
    if (b->manual && !b->now)
        return 0;
    if (b->clock || b->npend || b->all)
        ca_calc_clock(b);
    if (b->clock) {
        b->clock = 0;
        if (b->poor)
            b->all = 1;
        else if (!b->all && fm_calc_volatile(b->calc) == GE_OK)
            b->busy = 1;
    }
    if (b->poor && b->npend)
        b->all = 1;
    for (i = 0; i < b->npend && !b->all; i++)
        if (fm_calc_changed(b->calc, &b->pend[i]))
            b->all = 1;
        else
            b->busy = 1;
    b->npend = 0;
    if (b->all) {
        fm_calc_all(b->calc, sheets_end(b));
        b->all = 0;
        b->busy = 1;
    }
    if (!b->busy) {
        b->now = b->rekind = 0;
        return b->rough != 0;
    }
    rc = fm_calc_step(b->calc, b->step);
    if (rc > 0)
        return 1;
    b->busy = b->now = b->rekind = 0;
    if (rc < 0) {
        /* The chain of formulas is too long for the memory. F9 tries again. */
        fm_calc_all(b->calc, 0);
        b->full = 1;
    }
    return b->rough != 0;
}

/* 1 if there is something to do. */
int ca_calc_needed(CaBook *b)
{
    int ready;

    if (!any_formula(b)) {
        b->npend = b->all = b->now = b->sources = b->clock = 0;
        if (b->busy)
            ca_calc_stop(b);
        b->all = 0;
        return 0;
    }
    ready = !b->sources && b->calc && (b->known || b->poor);
    if (!ready || (b->rough && !b->poor))
        return 1;
    if (!b->busy && !b->all && !b->npend && !b->clock)
        b->now = 0;                 /* the usual case: it must cost little */
    else if (!b->manual || b->now)
        return 1;
    return 0;
}

int ca_calc_slice(CaBook *b, u32 now, u16 ms)
{
    u16 took;

    if (b->step == 0)
        b->step = STEP_FIRST;
    if (!ca_calc_needed(b))
        return 0;
    if (ms == 0) {
        b->step = STEP_MAX;
        while (work(b))
            ;
        b->step = STEP_FIRST;
        return 0;
    }
    /* How long the last slice took is known when the next one begins: that
     * saves a look at the clock. If there was more to do between the two, the
     * work of a slice becomes less for a while. */
    if (b->since == 0) {
        b->step = STEP_FIRST;
        b->since_at = now;
    } else if (now != b->since_at) {    /* it is read every few slices only */
        took = (u16)(GUS_MIN(now - b->since_at, 1000) / b->since);
        took = (u16)GUS_MAX(took, ms / 2);      /* twice as many at most */
        b->step = (u16)((u32)b->step * ms / took);
        b->step = (u16)GUS_MAX(GUS_MIN(b->step, STEP_TIMED), STEP_MIN);
        b->since = 0;
        b->since_at = now;
    }
    if (!work(b))
        return b->since = 0;
    b->since += b->since < 255;
    return 1;
}

int ca_calc_some(CaBook *b, u16 steps)
{
    if (!ca_calc_needed(b))
        return 0;
    b->step = 20;
    while (steps-- > 0)
        if (!work(b))
            return 0;
    return 1;
}
