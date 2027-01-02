/* clgather.c -- the events of up to six weeks, in a list for each day that
 * is ordered by time. A pass over the index finds those that may have a date
 * on these days; then each is looked at.
 *
 * A slice ends when so much work is done. What a piece of it is worth was
 * measured on the 68010, in thousands of its cycles (8 a ms): looking at the
 * clock instead costs as much as three events. */
#include "cal_int.h"
#include <string.h>

#define PASS 27                 /* 512 keys */
#define LOOK 5                  /* whether there is a date in these days */
#define READ 11                 /* the times of an event */
#define DATE 3                  /* one date of it */
#define PARSE 30                /* a rule */
#define WALK 14                 /* a step along one */
#define ITEMS 64U               /* room at first */
#define ITEMS_MAX (MEM_BLOCK_MAX / sizeof(ClItem))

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
    g->c = 0;
    g->at = 0;
    g->nhit = g->hits = 0;
    g->walking = 0;
    cl_frame(&g->frame, first, days);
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

/* Adds one date of an event: it lasts from day to last. name: the date that it
 * has in its own zone. */
static void add_long(ClGather *g, RecNo no, i32 name, i32 day, i32 last,
                     i16 from, i16 to, int flags)
{
    i32 d = GUS_MAX(day, g->first), end = g->first + g->days - 1;
    ClItem *t;

    end = GUS_MIN(end, last);
    for (; d <= end; d++) {
        if (!room(g))
            return;
        t = &g->item[g->n];
        t->day = name;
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

/* The same; most last no longer than the day, which is number off here. */
static void add_short(ClGather *g, RecNo no, int off, i16 from, i16 to,
                      int flags)
{
    ClItem *t;

    if (!room(g))
        return;
    t = &g->item[g->n];
    t->day = g->first + off;
    t->no = no;
    t->off = (u8)off;
    t->cal = g->c;
    t->flags = (u8)(from < 0 ? flags | CLI_ALL : flags);
    t->from = (u16)(from < 0 ? 0 : from);
    t->to = (u16)to;
    link_item(g);
}

static void add(ClGather *g, RecNo no, i32 day, i32 last, i16 from, i16 to,
                int flags)
{
    const i32 off = day - g->first;

    if (day != last)
        add_long(g, no, day, day, last, from, to, flags);
    else if (off >= 0 && off < (i32)g->days)
        add_short(g, no, (int)off, from, to, flags);
}

/* The date `day` of an event with a zone, where it is for the user. e: its first
 * date. */
static void add_zoned(ClGather *g, const ClCal *c, RecNo no, const ClEvent *e,
                      i32 day, int flags)
{
    ClEvent x = *e;

    (void)cl_here(c, no, &x, day);
    if (x.last >= g->first)
        add_long(g, no, day, x.day, x.last, x.from, x.to, flags);
}

/* Begins to walk the dates of g->rule. */
static void walk_begin(ClGather *g, const ClCal *c)
{
    const ClRule *r = &g->rule;
    const i32 from = g->first - r->span - (r->zoned ? 2 : 0);

    if (r->start > g->first + g->days - 1 + (r->zoned ? 2 : 0) ||
        (r->rep.until != GUS_DAY_NONE && r->rep.until < from) ||
        rec_id(c->set, r->no) == 0)
        return;
    memset(g->mask, 0, sizeof g->mask);
    if (r->skips)
        cl_skips(c, r->no, g->first, g->days, g->mask);
    gus_rep_begin(&g->it, &r->rep, r->start, from);
    g->walking = 1;
}

/* Goes on to the next date. */
static void walk(ClGather *g, const ClCal *c)
{
    i32 day, off;
    u8 out;
    int rc = gus_rep_next(&g->it, &day);

    if (rc < 0)
        return;
    off = day - g->first;
    if (rc == 0 || off >= (i32)g->days + (g->rule.zoned ? 2 : 0)) {
        g->walking = 0;
        return;
    }
    out = 0;
    if (off >= 0 && off < (i32)g->days)
        out = (u8)(g->mask[(int)off >> 3] >> ((int)off & 7) & 1);
    else if (g->rule.skips)
        cl_skips(c, g->rule.no, day, 1, &out);
    if (out)
        return;
    if (g->rule.zoned) {
        ClEvent e;

        e.day = day;
        e.last = day + g->rule.span;
        e.from = g->rule.from;
        e.to = g->rule.to;
        add_zoned(g, c, g->rule.no, &e, day, CLI_REP);
    } else {
        add(g, g->rule.no, day, day + g->rule.span, g->rule.from,
            g->rule.to, CLI_REP);
    }
}

/* Makes g->rule from the record itself. */
static int read_rule(ClGather *g, const ClCal *c, RecNo no, u8 zoned)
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
    g->rule.zoned = zoned;
    return 1;
}

/* Adds the dates that the key says, all of a day each. */
static u16 add_dates(ClGather *g, const ClCal *c, RecNo no, const u8 *mask,
                     int skips)
{
    u8 out[(CL_DAYS + 7) / 8];
    u16 work = READ;
    i16 from, to;
    const int bytes = (int)(g->days + 7) / 8;
    int off, i, any = 0;
    u8 bits;

    for (i = 0; i < bytes; i++)
        any |= mask[i];
    if (!any || !cl_minutes(c, no, &from, &to))
        return LOOK;
    memset(out, 0, sizeof out);
    if (skips)
        cl_skips(c, no, g->first, g->days, out);
    for (i = 0; i < bytes; i++)
        for (bits = (u8)(mask[i] & ~out[i]), off = 8 * i; bits != 0;
             bits >>= 1, off++)
            if (bits & 1) {
                add_short(g, no, off, from, to, CLI_REP);
                work += DATE;
            }
    return work;
}

/* Adds an event that may have a date here, or begins to walk its rule.
 * Returns the work it was. */
static u16 enter(ClGather *g, const ClCal *c, RecNo no)
{
    u8 mask[8];
    ClKey k;
    ClEvent e;

    cl_key(c, no, &k);
    if (k.first > g->frame.hi || k.last < g->frame.lo)
        return 1;
    if (!(k.flag & CLX_RULE)) {
        if (!cl_times(c, no, &e))
            return READ;
        if (k.flag & CLX_ZONE)
            add_zoned(g, c, no, &e, e.day, 0);
        else
            add(g, no, e.day, e.last, e.from, e.to, 0);
        return READ + DATE;
    }
    if (cl_dates(&k, &g->frame, mask))
        return add_dates(g, c, no, mask, k.flag & CLX_SKIP);
    if (read_rule(g, c, no, (u8)((k.flag & CLX_ZONE) != 0)))
        walk_begin(g, c);
    return PARSE;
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
        (void)enter(g, c, no);
        while (g->walking)
            walk(g, c);
    }
    g->c = g->ncal;
    return 1;
}

/* The next events of g->c, or the next calendar. Returns the work it was. */
static u16 look_on(ClGather *g, const ClCal *c)
{
    if (g->walking) {
        walk(g, c);
        return WALK;
    }
    if (g->nhit < g->hits)
        return enter(g, c, g->hit[g->nhit++]);
    if (g->at != REC_NONE && !(g->hidden >> g->c & 1)) {
        g->nhit = 0;
        g->hits = (u8)rec_keys_range(c->keys, &g->at, g->frame.lo,
                                     g->frame.hi, g->hit, CL_HITS);
        return PASS;
    }
    g->c++;
    g->at = 0;
    g->nhit = g->hits = 0;
    return 1;
}

int cl_gather_slice(ClGather *g, u16 ms)
{
    const u16 most = (u16)GUS_MIN((u32)ms * 8, 60000UL);
    u16 work = 0;
    ClCal *c;

    while (g->busy && work < most) {
        if (g->c >= g->ncal) {
            g->busy = 0;
            break;
        }
        c = g->cal[g->c];
        if (!(g->hidden >> g->c & 1) && (!c->ready || c->again) &&
            cl_index_slice(c, ms))
            return 1;
        work = (u16)(work + look_on(g, c));
    }
    return g->busy;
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

/* ================= how full a day is ================= */

#define HALF 1                  /* minutes of a part of the strip that are */
#define MOST 90                 /* taken: from here half, from here full */

int cl_strip(const ClGather *g, int off, u8 *level)
{
    static const i16 edge[CL_STRIP + 1] = {
        0, 600, 720, 840, 960, 1080, 1440
    };
    i16 taken[CL_STRIP], from, to, a, b, done = 0;
    const ClItem *t;
    int k, any = 0;
    u16 i;

    memset(taken, 0, sizeof taken);
    /* They come by the time they begin: what several take counts once. */
    for (i = g->head[off]; i != CL_NONE; i = t->next) {
        t = &g->item[i];
        if (t->flags & CLI_ALL)
            continue;
        from = (i16)t->from;
        to = (i16)t->to;
        if (to <= from)
            to = (i16)(from + 1);       /* without a length: it shows, too */
        from = GUS_MAX(from, done);
        if (to <= from)
            continue;
        done = to;
        for (k = 0; k < CL_STRIP && edge[k] < to; k++) {
            a = GUS_MAX(from, edge[k]);
            b = GUS_MIN(to, edge[k + 1]);
            if (a < b)
                taken[k] = (i16)(taken[k] + (b - a));
        }
        any = 1;
    }
    for (k = 0; k < CL_STRIP; k++)
        level[k] = (u8)((taken[k] >= HALF) + (taken[k] >= MOST));
    return any;
}
