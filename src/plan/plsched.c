/* plsched.c -- moves tasks behind those they come after. Works in slices:
 *
 *   KEYS    a hash table from the ids of the tasks to their numbers
 *   READ    a link from each task to those that come after it. Only tasks
 *           with a link are looked at from here on, their dates when it is
 *           their turn; of the others the key says that they have none
 *   ORDER   takes tasks that wait for none that was not taken yet, and moves
 *           them; what is left over at the end waits for itself in a circle
 *   APPLY   changes the plan, all as one undo step
 *
 * All arrays are by record number. A day is a u16, days since 1970; what
 * lies outside of 1970 to 2149 has no date here. */
#include "pl_int.h"
#include <string.h>

enum { KEYS, READ, BEGIN, ORDER, APPLY, READY };

#define KEYS_AT_ONCE 48
#define READ_AT_ONCE 24          /* one that has links counts for eight */
#define ORDER_AT_ONCE 12
#define LINKS 8000U             /* most dependencies */
#define NIL 0xFFFFU

enum { A_START, A_END, A_FIRST, A_WAITS, A_QUEUE, A_EARLY, ARRAYS };

struct PlSched {
    Doc *d;
    PlMap m;
    MemH a[ARRAYS];             /* u16[top] */
    MemH hash;                  /* u16[mask + 1] */
    MemH to, next;              /* of each link: the task after, and the next
                                 * link of the same task */
    u16 mask, top;
    u16 links, cap;
    u16 head, tail;             /* of the queue */
    u16 moved, circle, live;
    RecNo no;
    u8 phase;
    int flags;
    u32 rev;                    /* of the plan that was read */
};

static u16 get(MemH h, u16 i)
{
    u16 v = ((const u16 *)mem_lock(h))[i];

    mem_unlock(h);
    return v;
}

static void put(MemH h, u16 i, u16 v)
{
    ((u16 *)mem_lock(h))[i] = v;
    mem_unlock(h);
}

static MemH array(u16 n, int fill)
{
    MemH h = mem_alloc((u16)(2 * n + 2));

    if (h != 0) {
        memset(mem_lock(h), fill, (u16)(2 * n + 2));
        mem_unlock(h);
    }
    return h;
}

void pl_sched_free(PlSched *j)
{
    int i;

    if (j == NULL)
        return;
    for (i = 0; i < ARRAYS; i++)
        mem_free(j->a[i]);
    mem_free(j->hash);
    mem_free(j->to);
    mem_free(j->next);
    mem_pfree(j);
}

int pl_sched_new(PlSched **out, Doc *d, const PlMap *m)
{
    PlSched *j = (PlSched *)mem_pcalloc(sizeof *j);
    u16 size = 64;
    int i, ok = 1;
    RecNo no;

    *out = NULL;
    if (j == NULL)
        return GE_NOMEM;
    j->d = d;
    j->m = *m;
    for (no = REC_NONE; (no = rec_next(rec_of(d), no)) != REC_NONE; )
        j->top = GUS_MAX(j->top, no + 1U);
    j->no = REC_NONE;
    j->rev = doc_revision(d);
    while (size < 2 * j->top && size < 0x2000)
        size = (u16)(size * 2);
    j->mask = (u16)(size - 1);
    for (i = 0; i < ARRAYS && ok; i++) {
        j->a[i] = array(j->top, i == A_FIRST ? 0xFF : 0);
        ok = j->a[i] != 0;
    }
    if (ok)
        j->hash = array(size, 0xFF);
    if (!ok || j->hash == 0) {
        pl_sched_free(j);
        return GE_NOMEM;
    }
    *out = j;
    return GE_OK;
}

void pl_sched_result(const PlSched *j, u16 *moved, u16 *circle)
{
    *moved = j->moved;
    *circle = j->circle;
}

/* ---- reading ---- */

static void enter_key(PlSched *j, RecNo no)
{
    u16 *h = (u16 *)mem_lock(j->hash);
    u16 i = (u16)(rec_id(rec_of(j->d), no) & j->mask);

    while (h[i] != NIL)
        i = (u16)((i + 1) & j->mask);
    h[i] = no;
    mem_unlock(j->hash);
}

static RecNo find_key(const PlSched *j, u32 id)
{
    u16 i = (u16)(id & j->mask);
    RecNo no;

    while ((no = get(j->hash, i)) != NIL && rec_id(rec_of(j->d), no) != id)
        i = (u16)((i + 1) & j->mask);
    return no;
}

static int add_link(PlSched *j, RecNo from, RecNo to)
{
    u16 cap;
    int rc;

    if (j->links == j->cap) {
        if (j->cap == LINKS)
            return GE_TOOBIG;
        cap = (u16)GUS_MIN(j->cap + 500U, LINKS);
        if (j->to == 0) {
            j->to = array(cap, 0);
            j->next = array(cap, 0);
            if (j->to == 0 || j->next == 0)
                return GE_NOMEM;
        } else {
            rc = mem_resize(j->to, (u16)(2 * cap + 2));
            if (rc == GE_OK)
                rc = mem_resize(j->next, (u16)(2 * cap + 2));
            if (rc != GE_OK)
                return rc;
        }
        j->cap = cap;
    }
    put(j->to, j->links, to);
    put(j->next, j->links, get(j->a[A_FIRST], from));
    put(j->a[A_FIRST], from, j->links++);
    put(j->a[A_WAITS], to, (u16)(get(j->a[A_WAITS], to) + 1));
    return GE_OK;
}

static u16 as_day(i32 day)
{
    return (u16)(day > 0 && day < 65000L ? day : 0);
}

static int read_task(PlSched *j, RecNo no)
{
    const RecSet *s = rec_of(j->d);
    char list[200];
    int i, rc = GE_OK;
    u32 id;
    RecNo before;

    rec_get(s, no, j->m.f[PF_AFTER], list, sizeof list);
    /* What is done has been done: it waits for nothing. */
    if (list[0] == 0 || pl_status(s, &j->m, no) == PL_DONE)
        return GE_OK;
    for (i = 0; (id = pl_after(list, i)) != 0 && rc == GE_OK; i++) {
        before = find_key(j, id);
        if (before != REC_NONE)
            rc = add_link(j, before, no);
    }
    return rc;
}

/* The tasks that others wait for, and that wait for none, are the first in the
 * queue. */
static void begin_order(PlSched *j, RecNo no)
{
    if (get(j->a[A_WAITS], no) == 0 && get(j->a[A_FIRST], no) == NIL)
        return;
    j->live++;
    if (get(j->a[A_WAITS], no) == 0)
        put(j->a[A_QUEUE], j->tail++, no);
}

/* ---- the order ---- */

static void take(PlSched *j, RecNo no)
{
    u16 a = 0, b = 0, k, to, n, early = get(j->a[A_EARLY], no);
    i32 from, end;

    if (pl_span(rec_of(j->d), &j->m, no, &from, &end)) {
        put(j->a[A_START], no, a = as_day(from));
        put(j->a[A_END], no, b = as_day(end));
    }
    if (a != 0 && b != 0 && early > a) {
        b = (u16)GUS_MIN((u32)b + (early - a), 65000UL);
        put(j->a[A_END], no, b);
        put(j->a[A_START], no, early);
    } else {
        put(j->a[A_EARLY], no, 0);      /* it stays where it is */
    }
    for (k = get(j->a[A_FIRST], no); k != NIL; k = get(j->next, k)) {
        to = get(j->to, k);
        if (b != 0 && get(j->a[A_EARLY], to) < b + 1U)
            put(j->a[A_EARLY], to, (u16)(b + 1));
        n = (u16)(get(j->a[A_WAITS], to) - 1);
        put(j->a[A_WAITS], to, n);
        if (n == 0)
            put(j->a[A_QUEUE], j->tail++, to);
    }
}

/* ---- the changes ---- */

static int apply(PlSched *j, RecNo no)
{
    const RecSet *s = rec_of(j->d);
    u32 id = rec_id(s, no);
    i32 start = pl_date(s, &j->m, no, PF_START);
    i32 due = pl_date(s, &j->m, no, PF_DUE);
    int rc = GE_OK;

    if (start != PLAN_NO_DATE) {
        rc = rec_set_num(j->d, id, j->m.f[PF_START],
                         get(j->a[A_START], no), j->flags);
        j->flags = DOC_JOIN;
    }
    if (rc == GE_OK && due != PLAN_NO_DATE) {
        rc = rec_set_num(j->d, id, j->m.f[PF_DUE], get(j->a[A_END], no),
                         j->flags);
        j->flags = DOC_JOIN;
    }
    if (rc == GE_OK)
        j->moved++;
    j->rev = doc_revision(j->d);
    return rc;
}

int pl_sched_slice(PlSched *j)
{
    RecSet *s = rec_of(j->d);
    int n, rc = GE_OK;
    RecNo no;
    PlKey k;

    if (j->phase == READY)
        return GE_OK;
    if (doc_revision(j->d) != j->rev)
        return GE_BUSY;
    switch (j->phase) {
    case KEYS:
    case READ:
    case BEGIN:
        for (n = j->phase == READ ? READ_AT_ONCE : KEYS_AT_ONCE; n > 0; n--) {
            j->no = rec_next(s, j->no);
            if (j->no == REC_NONE) {
                j->phase++;
                break;
            }
            if (j->phase == KEYS)
                enter_key(j, j->no);
            else if (j->phase == READ) {
                pl_key(s, &j->m, j->no, &k);
                if (k.look & PL_K_AFTER) {
                    rc = read_task(j, j->no);
                    n -= 7;
                }
            } else
                begin_order(j, j->no);
            if (rc != GE_OK)
                return rc;
        }
        return 1;
    case ORDER:
        for (n = ORDER_AT_ONCE; n > 0 && j->head < j->tail; n--)
            take(j, get(j->a[A_QUEUE], j->head++));
        if (j->head == j->tail) {
            j->circle = (u16)(j->live - j->tail);
            j->head = 0;
            j->phase = APPLY;
        }
        return 1;
    }
    for (n = 64; n > 0 && j->head < j->tail; n--) {
        no = get(j->a[A_QUEUE], j->head++);
        if (get(j->a[A_EARLY], no) != 0) {
            rc = apply(j, no);
            return rc != GE_OK ? rc : 1;
        }
    }
    if (j->head < j->tail)
        return 1;
    j->phase = READY;
    return GE_OK;
}
