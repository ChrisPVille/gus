/* fmdep.c -- which formulas refer to which cells.
 *
 * Copies of a formula that lie together form a run: a rectangle of cells
 * whose references are the same distances (or the same absolute places). A
 * run is one entry, with one entry more for each reference. For a changed
 * cell the arithmetic of distances tells which cells of the run refer to it.
 *
 * An entry is found by the area it covers: the run by its own cells, a
 * reference by all the cells it can touch for the whole run. The rows are cut
 * into bins of 32, 256, 2048 and 8192; an entry is in the list of the
 * smallest bin that holds its rows, for its column or, if it covers more than
 * one, for "several columns". So a cell is looked for in eight short lists.
 *
 * When a sheet is read, its formulas come in row order. Then the runs grow
 * downwards from cell to cell, each in the column of its own, and only when
 * one ends does it go into the lists and is joined with its neighbours.
 *
 * What is found may be too much, never too little: a cell marked stale for
 * nothing is only calculated once more. */
#include "form_int.h"

#if defined(__GNUC__) && defined(__m68k__)
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc")          /* see fmnum.c */
#endif

typedef struct Rec {
    u16 next;               /* in its list */
    u16 link;               /* a run: its first reference; then the next */
    u16 run;                /* a reference: the run it belongs to */
    u8 flags;               /* D_*, and REF_* of a reference */
    u8 sheet;
    u16 r[2];               /* a run: first and last row; a reference: the */
    u8 c[2];                /* corners, as in the code (distance or place) */
} Rec;

#define D_RUN 0x40
#define D_REF 0x80
#define D_VOLATILE 0x20
#define D_DYNAMIC 0x10      /* of a run: reads other cells, too */
#define D_ARRAY 0x08        /* of a run: the cells of one array formula */
#define D_KIND (D_VOLATILE | D_DYNAMIC | D_ARRAY)
#define D_ABS (REF_ROW | REF_COL | REF_ROW2 | REF_COL2)

#define PER_BLOCK 128       /* entries */
#define BLOCKS 255          /* 32,640 entries */
#define HEADS 512           /* lists */
#define SEVERAL 256         /* in place of a column */
#define REFS_MAX (FM_CODE_MAX / 4)

struct FmDeps {
    const FmHost *host;
    u16 *heads;
    u16 free, nfree;        /* unused entries, by next */
    u16 blocks, runs, refs;
    u16 at_level[8];        /* entries in one column, then in several */
    u8 ordered;             /* so far all came in order: `last` */
    u8 open_sheet;
    u8 dynamic;             /* there may be formulas with D_DYNAMIC */
    u16 nopen;
    u32 last;               /* the cell of the last formula */
    u16 open[FM_COLS];      /* a run that may grow in this column */
    Rec *hand;                  /* REFS_MAX, to work in */
    Rec *block[BLOCKS];
};

/* Entry number i, 1.. */
#define REC(d, i) (&(d)->block[(i) >> 7][(i) & (PER_BLOCK - 1)])

/* The references of the formula in hand (d->hand). */
#define hand (d->hand)
static u16 in_hand;

/* ---- memory ---- */

/* Makes sure that n entries can be taken. */
static int reserve(FmDeps *d, u16 n)
{
    Rec *b;
    u16 i, first;

    while (d->nfree < n) {
        if (d->blocks == BLOCKS)
            return GE_NOMEM;
        b = mem_pcalloc((u16)(PER_BLOCK * sizeof(Rec)));
        if (!b)
            return GE_NOMEM;
        first = (u16)(d->blocks * PER_BLOCK);
        d->block[d->blocks++] = b;
        for (i = PER_BLOCK; i-- > 0; ) {
            if (first + i == 0)
                break;                      /* number 0 means none */
            b[i].next = d->free;
            d->free = (u16)(first + i);
            d->nfree++;
        }
    }
    return GE_OK;
}

static u16 take(FmDeps *d)
{
    u16 i = d->free;

    d->free = REC(d, i)->next;
    d->nfree--;
    return i;
}

static void give(FmDeps *d, u16 i)
{
    Rec *r = REC(d, i);

    r->flags = 0;
    r->next = d->free;
    d->free = i;
    d->nfree++;
}

FmDeps *fm_deps_new(const FmHost *h)
{
    FmDeps *d = mem_pcalloc(sizeof(FmDeps));

    if (!d)
        return NULL;
    d->host = h;
    d->ordered = 1;
    d->heads = mem_pcalloc(HEADS * sizeof(u16));
    hand = mem_palloc((u16)(REFS_MAX * sizeof(Rec)));
    if (!d->heads || !hand) {
        mem_pfree(hand);
        mem_pfree(d->heads);
        mem_pfree(d);
        return NULL;
    }
    return d;
}

void fm_deps_reset(FmDeps *d)
{
    while (d->blocks > 0)
        mem_pfree(d->block[--d->blocks]);
    d->free = d->nfree = d->runs = d->refs = 0;
    memset(d->heads, 0, HEADS * sizeof(u16));
    memset(d->at_level, 0, sizeof d->at_level);
    memset(d->open, 0, sizeof d->open);
    d->nopen = 0;
    d->dynamic = 0;
    d->last = 0;
    d->ordered = 1;
}

void fm_deps_free(FmDeps *d)
{
    if (!d)
        return;
    fm_deps_reset(d);
    mem_pfree(hand);
    mem_pfree(d->heads);
    mem_pfree(d);
}

u32 fm_deps_bytes(const FmDeps *d)
{
    return sizeof(FmDeps) + REFS_MAX * sizeof(Rec) + HEADS * sizeof(u16) +
        (u32)d->blocks * (PER_BLOCK * sizeof(Rec));
}

/* ---- distances ----
 * One dimension: rows or columns. A corner is a place (absolute) or a
 * distance modulo the size of the sheet. */
typedef struct Span {
    u16 lo, hi;
} Span;

/* The places a corner takes over the run's cells lo..hi. Returns 0 if they go
 * round the edge of the sheet. */
static int corner(int absolute, u16 v, const Span *run, u16 mask, Span *s)
{
    if (absolute) {
        s->lo = s->hi = v;
        return 1;
    }
    s->lo = (u16)((run->lo + v) & mask);
    s->hi = (u16)((run->hi + v) & mask);
    return s->lo <= s->hi;
}

/* All places between the corners, for any cell of the run. */
static void covered(int a0, u16 v0, int a1, u16 v1, const Span *run,
                    u16 mask, Span *s)
{
    Span t;

    if (!corner(a0, v0, run, mask, s) || !corner(a1, v1, run, mask, &t)) {
        s->lo = 0;
        s->hi = mask;
        return;
    }
    s->lo = GUS_MIN(s->lo, t.lo);
    s->hi = GUS_MAX(s->hi, t.hi);
}

/* The cells of the run whose span from corner to corner touches chg. Returns
 * 0 if there are none. */
static int touching(int a0, u16 v0, int a1, u16 v1, const Span *run,
                    u16 mask, const Span *chg, Span *s)
{
    Span p, q, t;
    i16 lo, hi, d;

    *s = *run;
    if (!corner(a0, v0, run, mask, &p) || !corner(a1, v1, run, mask, &q))
        return 1;                       /* round the edge: all of them */
    if (GUS_MIN(p.lo, q.lo) > chg->hi || GUS_MAX(p.hi, q.hi) < chg->lo)
        return 0;
    if (a0 && a1)
        return 1;
    lo = (i16)run->lo;
    hi = (i16)run->hi;
    if (!a0 && !a1) {
        if (p.lo > q.lo) {              /* p is the upper corner */
            t = p;
            p = q;
            q = t;
        }
        d = (i16)(run->lo + (i16)(chg->hi - p.lo));
        hi = GUS_MIN(hi, d);
        d = (i16)(run->lo + (i16)(chg->lo - q.lo));
        lo = GUS_MAX(lo, d);
    } else {
        t = a0 ? p : q;
        if (a0)
            p = q;
        /* t is fixed, p moves with the run */
        if (chg->hi < t.lo) {
            d = (i16)(run->lo + (i16)(chg->hi - p.lo));
            hi = GUS_MIN(hi, d);
        } else if (chg->lo > t.lo) {
            d = (i16)(run->lo + (i16)(chg->lo - p.lo));
            lo = GUS_MAX(lo, d);
        }
    }
    if (lo > hi)
        return 0;
    s->lo = (u16)lo;
    s->hi = (u16)hi;
    return 1;
}

/* ---- the index ---- */

static const u8 shifts[4] = { 5, 8, 11, 13 };

/* The list for a sheet, a column (or SEVERAL) and bin number `bin` of the
 * given level. */
static u16 list_of(u8 sheet, u16 col, u16 level, u16 bin)
{
    return (u16)((u16)(col * 37U + bin * 11U + level * 131U + sheet * 59U) &
                 (HEADS - 1));
}

static void run_spans(const Rec *run, Span *rows, Span *cols)
{
    rows->lo = run->r[0];
    rows->hi = run->r[1];
    cols->lo = run->c[0];
    cols->hi = run->c[1];
}

/* The cells an entry covers. */
static void area_of(const FmDeps *d, const Rec *r, FmRange *g)
{
    Span rows, cols, s;

    g->sheet = r->sheet;
    if (r->flags & D_RUN) {
        g->r0 = r->r[0];
        g->r1 = r->r[1];
        g->c0 = r->c[0];
        g->c1 = r->c[1];
        return;
    }
    run_spans(REC(d, r->run), &rows, &cols);
    covered(r->flags & REF_ROW, r->r[0], r->flags & REF_ROW2, r->r[1], &rows,
            FM_ROWS - 1, &s);
    g->r0 = s.lo;
    g->r1 = s.hi;
    covered(r->flags & REF_COL, r->c[0], r->flags & REF_COL2, r->c[1], &cols,
            FM_COLS - 1, &s);
    g->c0 = (u8)s.lo;
    g->c1 = (u8)s.hi;
}

static u16 home(const FmDeps *d, const Rec *r, u16 *kind)
{
    FmRange g;
    u16 level = 0;

    area_of(d, r, &g);
    while (g.r0 >> shifts[level] != g.r1 >> shifts[level])
        level++;
    *kind = (u16)(g.c0 == g.c1 ? level : level + 4);
    return list_of(g.sheet, g.c0 == g.c1 ? g.c0 : SEVERAL, level,
                   (u16)(g.r0 >> shifts[level]));
}

static void enter(FmDeps *d, u16 i)
{
    Rec *r = REC(d, i);
    u16 kind, *head = &d->heads[home(d, r, &kind)];

    d->at_level[kind]++;
    r->next = *head;
    *head = i;
}

static void leave(FmDeps *d, u16 i)
{
    Rec *r = REC(d, i);
    u16 kind, *p = &d->heads[home(d, r, &kind)];

    while (*p && *p != i)
        p = &REC(d, *p)->next;
    if (*p) {
        *p = r->next;
        d->at_level[kind]--;
    }
}

/* The run and its references leave the index, or come back. */
static void run_leave(FmDeps *d, u16 run)
{
    u16 i;

    for (i = run; i; i = REC(d, i)->link)
        leave(d, i);
}

static void run_enter(FmDeps *d, u16 run)
{
    u16 i;

    for (i = run; i; i = REC(d, i)->link)
        enter(d, i);
}

/* Gives a run another area. */
static void run_resize(FmDeps *d, u16 run, const FmRange *g)
{
    Rec *r = REC(d, run);

    run_leave(d, run);
    r->r[0] = g->r0;
    r->r[1] = g->r1;
    r->c[0] = g->c0;
    r->c[1] = g->c1;
    run_enter(d, run);
}

static void run_delete(FmDeps *d, u16 run)
{
    u16 i, next;

    run_leave(d, run);
    for (i = run; i; i = next) {
        next = REC(d, i)->link;
        if (i != run)
            d->refs--;
        give(d, i);
    }
    d->runs--;
}

/* The run that has this cell, or 0. */
static u16 run_at(const FmDeps *d, u8 sheet, u16 row, u8 col)
{
    const Rec *r;
    u16 level, i;
    int wide;

    for (wide = 0; wide < 2; wide++)
        for (level = 0; level < 4; level++) {
            if (!d->at_level[wide * 4 + level])
                continue;
            for (i = d->heads[list_of(sheet, wide ? SEVERAL : col, level,
                                      (u16)(row >> shifts[level]))];
                 i; i = r->next) {
                r = REC(d, i);
                if ((r->flags & D_RUN) && r->sheet == sheet &&
                    row >= r->r[0] && row <= r->r[1] &&
                    col >= r->c[0] && col <= r->c[1])
                    return i;
            }
        }
    return 0;
}

/* ---- formulas come and go ---- */

/* The references of a formula into hand[], each once. Returns its D_* flags;
 * those of an array formula are places, not distances: all its cells depend on
 * the same. */
static u8 take_in_hand(FmDeps *d, const FmCell *at, const u8 *code,
                       u16 len)
{
    const u8 *p, *q;
    FmVal v;
    FmRange g;
    Rec *r;
    RefAt ref;
    u16 i;
    u8 kind = (u8)(len && *code == OP_MATRIX ? D_ARRAY : 0), flags;

    in_hand = 0;
    for (p = code; p < code + len; p += fm_op_len(p)) {
        if (!(*p & OP_REF) && *p != OP_NAME)
            continue;
        r = &hand[in_hand];
        if (kind && *p != OP_NAME) {
            if (!fm_ref_get(p, at, &ref))
                continue;
            r->sheet = ref.sheet;
            r->flags = D_REF | D_ABS;
            r->r[0] = ref.r[0];
            r->r[1] = ref.r[1];
            r->c[0] = ref.c[0];
            r->c[1] = ref.c[1];
        } else if (IS_REF(*p) || IS_AREA(*p)) {
            q = p + 1;
            r->sheet = *p & REF_SHEET ? *q++ : at->sheet;
            r->flags = (u8)(D_REF | (*p & (IS_AREA(*p) ? D_ABS
                                           : REF_ROW | REF_COL)));
            r->r[0] = gus_get16(q);
            r->c[0] = q[2];
            if (r->r[0] == REF_DEAD_ROW)
                continue;
            if (IS_AREA(*p)) {
                q += 3;
            } else {
                r->flags |= (u8)((r->flags & (REF_ROW | REF_COL)) << 2);
            }
            r->r[1] = gus_get16(q);
            r->c[1] = q[2];
        } else if (*p == OP_NAME && d->host->name_get &&
                   d->host->name_get(d->host->ctx, gus_get16(p + 1), &v, &g)
                   == FM_NAME_RANGE) {
            r->sheet = g.sheet;
            r->flags = D_REF | D_ABS;
            r->r[0] = g.r0;
            r->r[1] = g.r1;
            r->c[0] = g.c0;
            r->c[1] = g.c1;
        } else {
            continue;
        }
        r->next = r->link = r->run = 0;
        for (i = 0; i < in_hand; i++)
            if (hand[i].r[0] == r->r[0] && hand[i].c[0] == r->c[0] &&
                hand[i].r[1] == r->r[1] && hand[i].c[1] == r->c[1] &&
                hand[i].flags == r->flags && hand[i].sheet == r->sheet)
                break;
        if (i == in_hand)
            in_hand++;
    }
    flags = fm_code_flags(code, len);
    if (flags & FMF_VOLATILE)
        kind |= D_VOLATILE;
    if (flags & FMF_DYNAMIC) {
        kind |= D_DYNAMIC;
        d->dynamic = 1;
    }
    return kind;
}

/* Whether a run has the references in hand. */
static int run_fits(const FmDeps *d, u16 run, u8 flags)
{
    const Rec *r = REC(d, run), *h = hand;
    u16 i, n = 0;

    if ((r->flags & D_KIND) != flags || (flags & D_ARRAY))
        return 0;
    for (i = r->link; i; i = r->link, h++) {
        r = REC(d, i);
        if (++n > in_hand || r->flags != h->flags || r->sheet != h->sheet ||
            r->r[0] != h->r[0] || r->r[1] != h->r[1] ||
            r->c[0] != h->c[0] || r->c[1] != h->c[1])
            return 0;
    }
    return n == in_hand;
}

/* Two runs with the same references. */
static int runs_alike(const FmDeps *d, u16 a, u16 b)
{
    const Rec *x = REC(d, a), *y = REC(d, b);

    if ((x->flags & D_KIND) != (y->flags & D_KIND) || (x->flags & D_ARRAY))
        return 0;
    while (x->link && y->link) {
        x = REC(d, x->link);
        y = REC(d, y->link);
        if (x->flags != y->flags || x->sheet != y->sheet ||
            x->r[0] != y->r[0] || x->r[1] != y->r[1] ||
            x->c[0] != y->c[0] || x->c[1] != y->c[1])
            return 0;
    }
    return x->link == y->link;          /* both 0 */
}

/* A new run with the area g and the references in hand. It is not in the
 * lists yet. */
static u16 run_new(FmDeps *d, const FmRange *g, u8 flags)
{
    u16 run = take(d), i, last = run, k;
    Rec *r = REC(d, run);

    r->link = 0;
    r->run = 0;
    r->flags = (u8)(D_RUN | flags);
    r->sheet = g->sheet;
    r->r[0] = g->r0;
    r->r[1] = g->r1;
    r->c[0] = g->c0;
    r->c[1] = g->c1;
    for (k = 0; k < in_hand; k++) {
        i = take(d);
        *REC(d, i) = hand[k];
        REC(d, i)->run = run;
        REC(d, i)->link = 0;
        REC(d, last)->link = i;
        last = i;
    }
    d->runs++;
    d->refs = (u16)(d->refs + in_hand);
    return run;
}

/* The references of a run into hand[]. */
static u16 run_in_hand(const FmDeps *d, u16 run)
{
    u16 i;

    in_hand = 0;
    for (i = REC(d, run)->link; i; i = REC(d, i)->link) {
        hand[in_hand] = *REC(d, i);
        in_hand++;
    }
    return in_hand;
}

/* Whether b begins where a ends, down (or to the right), so that the two are
 * one rectangle, which goes to *g. */
static int fit_together(const FmRange *a, const FmRange *b, FmRange *g)
{
    *g = *a;
    g->r1 = b->r1;
    g->c1 = b->c1;
    if (a->c0 == b->c0 && a->c1 == b->c1)
        return a->r1 + 1 == b->r0;
    return a->r0 == b->r0 && a->r1 == b->r1 && a->c1 + 1 == b->c0;
}

/* Joins the run with the neighbours that have the same references and make a
 * rectangle with it. */
static void join(FmDeps *d, u16 run)
{
    FmRange g, o, both;
    u16 other;
    int i;

    for (i = 0; i < 4; i++) {
        area_of(d, REC(d, run), &g);
        if (i == 0 ? g.r0 == 0 : i == 1 ? g.r1 == FM_ROWS - 1
            : i == 2 ? g.c0 == 0 : g.c1 == FM_COLS - 1)
            continue;
        other = run_at(d, g.sheet,
                       (u16)(i == 0 ? g.r0 - 1 : i == 1 ? g.r1 + 1 : g.r0),
                       (u8)(i == 2 ? g.c0 - 1 : i == 3 ? g.c1 + 1 : g.c0));
        if (!other)
            continue;
        area_of(d, REC(d, other), &o);
        if (!(i & 1 ? fit_together(&g, &o, &both)
              : fit_together(&o, &g, &both)) || !runs_alike(d, other, run))
            continue;
        run_delete(d, other);
        run_resize(d, run, &both);
    }
}

/* ---- formulas that come in order ---- */

/* The run that grew in this column is complete. */
static void close_run(FmDeps *d, u16 col)
{
    u16 run = d->open[col];

    d->open[col] = 0;
    d->nopen--;
    run_enter(d, run);
    join(d, run);
}

int fm_deps_settle(FmDeps *d)
{
    u16 col, n = 4;

    for (col = 0; d->nopen && col < FM_COLS; col++)
        if (d->open[col]) {
            if (n-- == 0)
                return 1;
            close_run(d, col);
        }
    /* What is typed from now on is entered at once: it may come in any order,
     * and on DOS closing a run is not among the code that is loaded then. */
    d->ordered = 0;
    return 0;
}

static void order_ends(FmDeps *d)
{
    while (fm_deps_settle(d))
        ;
}

/* The references in hand are those of an array formula. */
static int set_array(FmDeps *d, const FmCell *at, const u8 *code, u16 len,
                     u8 flags)
{
    FmRange g;
    int rc;

    if (!fm_array_range(at, code, len, &g))
        return GE_OK;
    rc = reserve(d, (u16)(in_hand + 1));
    if (rc)
        return rc;
    run_enter(d, run_new(d, &g, flags));
    return GE_OK;
}

/* The formula of a cell behind all others so far. */
static int set_next(FmDeps *d, const FmCell *at, const u8 *code, u16 len)
{
    u8 flags = take_in_hand(d, at, code, len);
    u16 run = d->open[at->col];
    FmRange g;
    Rec *r;
    int rc;

    if (len && *code == OP_PART)
        return GE_OK;                   /* it is in the run of the first */
    if (at->sheet != d->open_sheet) {
        order_ends(d);
        d->ordered = 1;
        d->open_sheet = at->sheet;
        run = 0;
        take_in_hand(d, at, code, len);
    }
    if (flags & D_ARRAY)
        return set_array(d, at, code, len, flags);
    if (in_hand == 0 && !flags)
        return GE_OK;                   /* it depends on nothing */
    if (run) {
        r = REC(d, run);
        if (r->r[1] + 1U == at->row && run_fits(d, run, flags)) {
            r->r[1] = at->row;
            return GE_OK;
        }
        close_run(d, at->col);
        take_in_hand(d, at, code, len);
    }
    rc = reserve(d, (u16)(in_hand + 1));
    if (rc)
        return rc;
    g.sheet = at->sheet;
    g.r0 = g.r1 = at->row;
    g.c0 = g.c1 = at->col;
    d->open[at->col] = run_new(d, &g, flags);
    d->nopen++;
    return GE_OK;
}

void fm_deps_clear(FmDeps *d, const FmCell *at)
{
    u16 run;
    FmRange g, part[4];
    u8 n = 0, i, flags;

    order_ends(d);
    run = run_at(d, at->sheet, at->row, at->col);
    if (!run)
        return;
    if (REC(d, run)->flags & D_ARRAY) {     /* it goes as a whole */
        run_delete(d, run);
        return;
    }
    area_of(d, REC(d, run), &g);
    if (at->row > g.r0) {
        part[n] = g;
        part[n++].r1 = (u16)(at->row - 1);
    }
    if (at->row < g.r1) {
        part[n] = g;
        part[n++].r0 = (u16)(at->row + 1);
    }
    g.r0 = g.r1 = at->row;
    if (at->col > g.c0) {
        part[n] = g;
        part[n++].c1 = (u8)(at->col - 1);
    }
    if (at->col < g.c1) {
        part[n] = g;
        part[n++].c0 = (u8)(at->col + 1);
    }
    if (n == 0) {
        run_delete(d, run);
        return;
    }
    if (n > 1) {
        run_in_hand(d, run);
        /* Without memory the run keeps the cell: more than needed is marked
         * then, never less. */
        if (reserve(d, (u16)((n - 1) * (in_hand + 1))))
            return;
        flags = (u8)(REC(d, run)->flags & D_KIND);
        for (i = 1; i < n; i++)
            run_enter(d, run_new(d, &part[i], flags));
    }
    run_resize(d, run, &part[0]);
}

int fm_deps_set(FmDeps *d, const FmCell *at, const u8 *code, u16 len)
{
    FmRange g;
    u16 run;
    u8 flags, i;
    u32 key;
    int rc;

    if (d->ordered) {
        key = ((u32)at->sheet << 24) + ((u32)at->row << 8) + at->col + 1;
        if (key > d->last) {
            d->last = key;
            return set_next(d, at, code, len);
        }
        order_ends(d);
    }
    run = run_at(d, at->sheet, at->row, at->col);
    if (len && *code == OP_PART) {
        if (run && !(REC(d, run)->flags & D_ARRAY))
            fm_deps_clear(d, at);
        return GE_OK;
    }
    if (len && *code == OP_MATRIX) {
        if (run)
            fm_deps_clear(d, at);
        flags = take_in_hand(d, at, code, len);
        return set_array(d, at, code, len, flags);
    }
    flags = take_in_hand(d, at, code, len);
    if (run) {
        if (run_fits(d, run, flags))
            return GE_OK;
        fm_deps_clear(d, at);
        take_in_hand(d, at, code, len);
    }
    if (in_hand == 0 && !flags)
        return GE_OK;                   /* it depends on nothing */
    for (i = 0; i < 4; i++) {           /* above, left, below, right */
        if (i == 0 ? at->row == 0 : i == 1 ? at->col == 0
            : i == 2 ? at->row == FM_ROWS - 1 : at->col == FM_COLS - 1)
            continue;
        run = run_at(d, at->sheet,
                     (u16)(i == 0 ? at->row - 1 : i == 2 ? at->row + 1
                           : at->row),
                     (u8)(i == 1 ? at->col - 1 : i == 3 ? at->col + 1
                          : at->col));
        if (!run)
            continue;
        area_of(d, REC(d, run), &g);
        if (i & 1 ? g.r0 != g.r1 : g.c0 != g.c1)
            continue;                   /* it would be no rectangle */
        if (!run_fits(d, run, flags))
            continue;
        if (i == 0)
            g.r1 = at->row;
        else if (i == 1)
            g.c1 = at->col;
        else if (i == 2)
            g.r0 = at->row;
        else
            g.c0 = at->col;
        run_resize(d, run, &g);
        join(d, run);
        return GE_OK;
    }
    rc = reserve(d, (u16)(in_hand + 1));
    if (rc)
        return rc;
    g.sheet = at->sheet;
    g.r0 = g.r1 = at->row;
    g.c0 = g.c1 = at->col;
    run_enter(d, run_new(d, &g, flags));
    return GE_OK;
}

/* ---- questions ---- */

/* The formulas of a run that read chg through reference r. */
static int readers(const FmDeps *d, const Rec *r, const FmRange *chg,
                   FmRange *g)
{
    const Rec *run = REC(d, r->run);
    Span rows, cols, sr, sc, c;
    FmRange all;

    if (r->sheet != chg->sheet)
        return 0;
    run_spans(run, &rows, &cols);
    c.lo = chg->c0;
    c.hi = chg->c1;
    if (!touching(r->flags & REF_COL, r->c[0], r->flags & REF_COL2, r->c[1],
                  &cols, FM_COLS - 1, &c, &sc))
        return 0;
    c.lo = chg->r0;
    c.hi = chg->r1;
    if (!touching(r->flags & REF_ROW, r->r[0], r->flags & REF_ROW2, r->r[1],
                  &rows, FM_ROWS - 1, &c, &sr))
        return 0;
    if (run->sheet == r->sheet && (rows.lo != rows.hi || cols.lo != cols.hi)) {
        /* The run may read its own cells, as a running balance does: then all
         * that follow (or, for sums from below, precede) are readers, too. It
         * saves asking for them one by one. */
        area_of(d, r, &all);
        if (all.r0 <= rows.hi && all.r1 >= rows.lo && all.c0 <= cols.hi &&
            all.c1 >= cols.lo) {
            if (all.r0 < rows.lo)
                sr.hi = rows.hi;
            if (all.r1 > rows.hi)
                sr.lo = rows.lo;
            if (all.c0 < cols.lo)
                sc.hi = cols.hi;
            if (all.c1 > cols.hi)
                sc.lo = cols.lo;
        }
    }
    g->sheet = run->sheet;
    g->r0 = sr.lo;
    g->r1 = sr.hi;
    g->c0 = (u8)sc.lo;
    g->c1 = (u8)sc.hi;
    return 1;
}

static void ask_list(FmDeps *d, u16 list, const FmRange *chg,
                     void (*fn)(void *arg, const FmRange *area), void *arg)
{
    const Rec *r;
    FmRange g;
    u16 i;

    for (i = d->heads[list]; i; i = r->next) {
        r = REC(d, i);
        if ((r->flags & D_REF) && readers(d, r, chg, &g))
            fn(arg, &g);
    }
}

void fm_deps_each(FmDeps *d, const FmRange *chg,
                  void (*fn)(void *arg, const FmRange *area), void *arg)
{
    u16 level, col, bin, last;
    u32 lists = 0;

    while (fm_deps_settle(d))
        ;
    for (level = 0; level < 4; level++)
        lists += (u16)((chg->r1 >> shifts[level]) -
                       (chg->r0 >> shifts[level]) + 1);
    lists *= (u16)(chg->c1 - chg->c0 + 2);
    if (lists >= HEADS) {
        for (col = 0; col < HEADS; col++)
            ask_list(d, col, chg, fn, arg);
        return;
    }
    for (level = 0; level < 4; level++) {
        last = (u16)(chg->r1 >> shifts[level]);
        for (bin = (u16)(chg->r0 >> shifts[level]); bin <= last; bin++) {
            for (col = chg->c0; col <= chg->c1 && d->at_level[level]; col++)
                ask_list(d, list_of(chg->sheet, col, level, bin), chg, fn,
                         arg);
            if (d->at_level[level + 4])
                ask_list(d, list_of(chg->sheet, SEVERAL, level, bin), chg,
                         fn, arg);
        }
    }
}

static void each_of(FmDeps *d, u8 kind,
                    void (*fn)(void *arg, const FmRange *area), void *arg)
{
    const Rec *r;
    FmRange g;
    u16 b, i;

    for (b = 0; b < d->blocks; b++)
        for (i = 0; i < PER_BLOCK; i++) {
            r = &d->block[b][i];
            if ((r->flags & (D_RUN | D_REF)) == D_RUN && (r->flags & kind)) {
                area_of(d, r, &g);
                fn(arg, &g);
            }
        }
}

void fm_deps_volatile(FmDeps *d, void (*fn)(void *arg, const FmRange *area),
                      void *arg)
{
    each_of(d, D_VOLATILE, fn, arg);
}

void fm_deps_dynamic(FmDeps *d, void (*fn)(void *arg, const FmRange *area),
                     void *arg)
{
    if (d->dynamic)
        each_of(d, D_DYNAMIC, fn, arg);
}

int fm_deps_check(FmDeps *d, u16 *runs, u16 *refs)
{
    const Rec *r;
    u16 list, i, nr = 0, nf = 0, free = 0, kind;

    while (fm_deps_settle(d))
        ;
    for (list = 0; list < HEADS; list++)
        for (i = d->heads[list]; i; i = r->next) {
            r = REC(d, i);
            if (home(d, r, &kind) != list || !(r->flags & (D_RUN | D_REF)))
                return GE_INTERNAL;
            if (r->flags & D_RUN)
                nr++;
            else
                nf++;
            if ((u32)nr + nf > (u32)d->blocks * PER_BLOCK)
                return GE_INTERNAL;
        }
    for (i = d->free; i; i = REC(d, i)->next)
        free++;
    *runs = nr;
    *refs = nf;
    return nr == d->runs && nf == d->refs && free == d->nfree &&
        (d->blocks == 0 ||
         (u32)nr + nf + free + 1 == (u32)d->blocks * PER_BLOCK)
        ? GE_OK : GE_INTERNAL;
}
