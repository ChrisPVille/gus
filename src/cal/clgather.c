/* clgather.c -- the events of up to six weeks, in a list for each day that
 * is ordered by time. Single events are found by a pass over the index, those
 * that repeat by walking their rules. */
#include "cal_int.h"
#include <string.h>

#define STEP 8                  /* events or rules between looks at the clock */
#define ITEMS 64U               /* room at first */
#define ITEMS_MAX (MEM_BLOCK_MAX / sizeof(ClItem))

enum { PAGES, RULES, LOOSE, STAGES };

void cl_gather_free(ClGather *g)
{
    mem_pfree(g->item);
    memset(g, 0, sizeof *g);
}

void cl_gather_begin(ClGather *g, ClCal *const *cal, int ncal, int hidden,
                     i32 first, int days)
{
    int i;

    g->cal = cal;
    g->ncal = (u8)ncal;
    g->hidden = (u8)hidden;
    g->first = first;
    g->days = (u8)days;
    g->busy = 1;
    g->full = 0;
    g->n = 0;
    g->c = g->stage = 0;
    g->at = 0;
    g->walking = 0;
    for (i = 0; i < CL_DAYS; i++)
        g->head[i] = CL_NONE;
}

/* Room for one more item. */
static int room(ClGather *g)
{
    ClItem *p;
    u32 cap;

    if (g->n < g->cap)
        return 1;
    cap = g->cap == 0 ? ITEMS : (u32)g->cap * 2;
    cap = GUS_MIN(cap, ITEMS_MAX);
    p = cap > g->cap ? (ClItem *)mem_palloc((u16)(cap * sizeof *p)) : NULL;
    if (p == NULL) {
        g->full = 1;
        return 0;
    }
    if (g->n > 0)
        memcpy(p, g->item, (u16)(g->n * sizeof *p));
    mem_pfree(g->item);
    g->item = p;
    g->cap = (u16)cap;
    return 1;
}

/* Whether t comes after p on a day when they begin at the same time: always
 * the same, whichever was found first. */
static int after(const ClItem *t, const ClItem *p)
{
    if (t->cal != p->cal)
        return t->cal > p->cal;
    if ((t->flags ^ p->flags) & CLI_REP)
        return (t->flags & CLI_REP) != 0;
    return t->no > p->no;
}

/* Puts the last item into the list of its day: what lasts all day or began
 * earlier first, then by time. */
static void link_item(ClGather *g)
{
    const u16 k = g->n;
    ClItem *t = &g->item[k], *p;
    u16 *at = &g->head[t->off];
    u16 key = t->flags & (CLI_ALL | CLI_BEFORE) ? 0 : (u16)(t->from + 1),
        other;

    for (; *at != CL_NONE; at = &p->next) {
        p = &g->item[*at];
        other = p->flags & (CLI_ALL | CLI_BEFORE) ? 0 : (u16)(p->from + 1);
        if (other > key || (other == key && !after(t, p)))
            break;
    }
    t->next = *at;
    *at = k;
    g->touched[t->off] = 1;
    g->n++;
}

/* Adds one date of an event: it lasts from day to last. */
static void add(ClGather *g, RecNo no, i32 day, i32 last, i16 from, i16 to,
                int flags)
{
    i32 d = GUS_MAX(day, g->first), end = g->first + g->days - 1;
    ClItem *t;

    end = GUS_MIN(end, last);
    for (; d <= end; d++) {
        if (!room(g))
            return;
        t = &g->item[g->n];
        t->day = day;
        t->no = no;
        t->off = (u8)(d - g->first);
        t->cal = g->c;
        t->flags = (u8)flags;
        t->from = (u16)(from < 0 ? 0 : from);
        t->to = (u16)to;
        if (from < 0)
            t->flags |= CLI_ALL;
        if (d > day) {
            t->flags |= CLI_BEFORE;
            t->from = 0;
        }
        if (d < last) {
            t->flags |= CLI_AFTER;
            t->to = 1440;
        }
        link_item(g);
    }
}

/* Goes on with a page of the index. Returns 1 if time is up. */
static int do_page(ClGather *g, const ClCal *c, u32 from, u16 ms)
{
    const u16 lo = cl_short(g->first), hi = cl_short(g->first + g->days - 1);
    const MemH h = c->page[g->at >> CL_PAGE_BITS];
    const ClPage *p;
    const u16 *first, *last;
    u16 i, k = 0;
    ClEvent e;

    if (h == 0) {
        g->at = (u16)((g->at | (CL_PAGE - 1)) + 1);
        return 0;
    }
    p = (const ClPage *)mem_lock(h);
    i = g->at & (CL_PAGE - 1);
    for (first = p->first + i, last = p->last + i; i < CL_PAGE;
         i++, first++, last++) {
        if (*first > hi || *last < lo)
            continue;
        if (p->flag[i] & (CLX_RULE | CLX_LOOSE))
            continue;
        g->at = (u16)((g->at & ~(CL_PAGE - 1)) + i);
        if (cl_times(c, g->at, &e))
            add(g, g->at, e.day, e.last, e.from, e.to, 0);
        if (++k % STEP == 0 && os_ticks() - from >= ms) {
            g->at++;
            mem_unlock(h);
            return 1;
        }
    }
    mem_unlock(h);
    g->at = (u16)((g->at | (CL_PAGE - 1)) + 1);
    return 0;
}

/* Begins to walk the dates of g->rule. */
static void walk_begin(ClGather *g, const ClCal *c)
{
    const ClRule *r = &g->rule;
    i32 from = g->first - r->span;

    if (r->start > g->first + g->days - 1 ||
        (r->rep.until != GUS_DAY_NONE &&
         r->rep.until + (i32)r->span < g->first) ||
        rec_id(c->set, r->no) == 0)
        return;
    memset(g->mask, 0, sizeof g->mask);
    if (r->skips)
        cl_skips(c, r->no, g->first, g->days, g->mask);
    gus_rep_begin(&g->it, &r->rep, r->start, from);
    g->walking = 1;
}

/* Goes on for some dates. */
static void walk(ClGather *g, const ClCal *c)
{
    i32 day, off;
    u8 out;
    int rc = gus_rep_next(&g->it, &day);

    if (rc < 0)
        return;
    off = day - g->first;
    if (rc == 0 || off >= g->days) {
        g->walking = 0;
        return;
    }
    out = 0;
    if (off >= 0)
        out = (u8)(g->mask[(int)off >> 3] >> ((int)off & 7) & 1);
    else if (g->rule.skips)
        cl_skips(c, g->rule.no, day, 1, &out);
    if (!out)
        add(g, g->rule.no, day, day + g->rule.span, g->rule.from,
            g->rule.to, CLI_REP);
}

/* Makes g->rule from the record itself. */
static int read_rule(ClGather *g, const ClCal *c, RecNo no)
{
    ClEvent e;

    if (!cl_event(c, no, &e) || !cl_rule(c, no, &g->rule.rep))
        return 0;
    g->rule.no = no;
    g->rule.start = e.day;
    g->rule.from = e.from;
    g->rule.to = e.to;
    g->rule.span = (u16)GUS_MIN(e.last - e.day, 65535L);
    g->rule.skips = e.skips;
    return 1;
}

/* The next event with a rule that the list has no room for. */
static int next_loose(ClGather *g, const ClCal *c)
{
    while (g->at < c->at)
        if ((cl_flags(c, g->at++) & CLX_LOOSE) &&
            read_rule(g, c, (RecNo)(g->at - 1)))
            return 1;
    return 0;
}

/* 1 if record no is among the changes after number seen. */
static int in_log(const ClCal *c, u32 seen, RecNo no)
{
    while (seen != c->changes)
        if (c->log[++seen % CL_LOG] == no)
            return 1;
    return 0;
}

int cl_gather_fix(ClGather *g, int i, u32 seen)
{
    const ClCal *c = g->cal[i];
    ClItem *p;
    ClEvent e;
    RecNo no;
    u16 *at;
    int off;

    if (seen == c->changes)
        return 1;
    if (g->busy || g->full || !c->ready || c->again ||
        c->changes - seen > CL_LOG || g->n > ITEMS_MAX / 2 ||
        in_log(c, seen, CL_LOG_ALL))
        return 0;
    if (g->hidden >> i & 1)
        return 1;
    /* Out with what they had. The places in item[] stay unused. */
    for (off = 0; off < (int)g->days; off++)
        for (at = &g->head[off]; *at != CL_NONE; ) {
            p = &g->item[*at];
            if (p->cal == i && (rec_id(c->set, p->no) == 0 ||
                                in_log(c, seen, p->no))) {
                *at = p->next;
                g->touched[off] = 1;
            } else {
                at = &p->next;
            }
        }
    g->c = (u8)i;
    while (seen != c->changes) {
        no = c->log[++seen % CL_LOG];
        if (no == REC_NONE || in_log(c, seen, no))
            continue;                   /* once is enough */
        if (cl_flags(c, no) & (CLX_RULE | CLX_LOOSE)) {
            if (read_rule(g, c, no))
                walk_begin(g, c);
            while (g->walking)
                walk(g, c);
        } else if (cl_times(c, no, &e)) {
            add(g, no, e.day, e.last, e.from, e.to, 0);
        }
    }
    g->c = g->ncal;
    return 1;
}

int cl_gather_slice(ClGather *g, u16 ms)
{
    u32 from = 0;
    ClCal *c;
    u16 k = 0;
    u8 clock = 0;               /* it costs much: it is not read before the
                                 * index is ready, which knows its own time */

    while (g->busy) {
        if (g->c >= g->ncal) {
            g->busy = 0;
            break;
        }
        c = g->cal[g->c];
        if (g->hidden >> g->c & 1) {
            g->stage = STAGES;
        } else if (!c->ready || c->again) {
            if (cl_index_slice(c, ms))
                return 1;
        }
        if (!clock) {
            clock = 1;
            from = os_ticks();
        }
        if (g->walking) {
            walk(g, c);
        } else if (g->stage == PAGES) {
            if (g->at >= c->at)
                g->stage++;
            else if (do_page(g, c, from, ms))
                return 1;
            if (g->stage != PAGES)
                g->at = 0;
            continue;
        } else if (g->stage == RULES) {
            if (g->at < c->nrules) {
                cl_rule_at(c, g->at++, &g->rule);
                walk_begin(g, c);
            } else {
                g->stage++;
                g->at = 0;
            }
        } else if (g->stage == LOOSE) {
            if (c->loose > 0 && next_loose(g, c))
                walk_begin(g, c);
            else
                g->stage++;
        } else {
            g->c++;
            g->stage = PAGES;
            g->at = 0;
        }
        if (++k % STEP == 0 && os_ticks() - from >= ms)
            return 1;
    }
    return 0;
}

u16 cl_day_count(const ClGather *g, int off)
{
    u16 n = 0, i;

    for (i = g->head[off]; i != CL_NONE; i = g->item[i].next)
        n++;
    return n;
}

u16 cl_day_item(const ClGather *g, int off, int k)
{
    u16 i = off >= 0 && off < (int)g->days ? g->head[off] : (u16)CL_NONE;

    for (; k > 0 && i != CL_NONE; k--)
        i = g->item[i].next;
    return i;
}
