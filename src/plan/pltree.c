/* pltree.c -- the outline: branches, moving them, room for new tasks. */
#include "pl_int.h"
#include <string.h>

#define GAP 65536L              /* between tasks added one after the other */
#define NEXT 256L               /* a task put into a gap leaves so much before
                                 * it: usually the next one goes after it */
#define TIGHT 16L               /* a place is made if the gaps are smaller */
#define LAST_POS 2147000000L

/* ================= looking about ================= */

static int level_at(const RecView *tree, const PlMap *m, u16 row)
{
    return pl_level(rec_view_set(tree), m, rec_view_at(tree, row));
}

static u32 id_at(const RecView *tree, u16 row)
{
    return rec_id(rec_view_set(tree), rec_view_at(tree, row));
}

u16 pl_branch_end(const RecView *tree, const PlMap *m, u16 row)
{
    u16 n = rec_view_count(tree);
    int level = level_at(tree, m, row);

    for (row++; row < n && level_at(tree, m, row) > level; row++)
        ;
    return row;
}

u16 pl_parent(const RecView *tree, const PlMap *m, u16 row)
{
    int level = level_at(tree, m, row);

    while (level > 0 && row > 0)
        if (level_at(tree, m, --row) < level)
            return row;
    return REC_NONE;
}

int pl_depends(const RecSet *s, const PlMap *m, u32 id, u32 of)
{
    /* Goes through all tasks before `id`, each once. */
    u8 *seen = (u8 *)mem_pcalloc(REC_MAX / 8 + 1);
    u16 *todo = (u16 *)mem_palloc(2 * REC_MAX);
    char list[120];
    u16 n = 0;
    int i, found = id == of;
    RecNo no = pl_find(s, id);

    if (seen != NULL && todo != NULL && no != REC_NONE)
        todo[n++] = no;
    while (n > 0 && !found) {
        rec_get(s, todo[--n], m->f[PF_AFTER], list, sizeof list);
        for (i = 0; (id = pl_after(list, i)) != 0 && !found; i++) {
            found = id == of;
            no = pl_find(s, id);
            if (no == REC_NONE || (seen[no >> 3] >> (no & 7) & 1))
                continue;
            seen[no >> 3] |= (u8)(1 << (no & 7));
            todo[n++] = no;
        }
    }
    mem_pfree(todo);
    mem_pfree(seen);
    return found;
}

/* ================= positions ================= */

static int set_pos(Doc *d, const PlMap *m, u32 id, i32 pos, int *flags)
{
    char buf[14];
    int rc;

    gus_fmt(buf, sizeof buf, "%010ld", (long)pos);
    rc = rec_set(d, id, m->f[PF_POS], buf, *flags);
    *flags = DOC_JOIN;
    return rc;
}

static i32 pos_at(const RecView *tree, const PlMap *m, u16 row)
{
    return pl_pos(rec_view_set(tree), m, rec_view_at(tree, row));
}

/* The ids in rows a .. b-1, to be freed with mem_pfree(). NULL: no memory. */
static u32 *ids_of(const RecView *tree, u16 a, u16 b)
{
    u32 *id = (u32 *)mem_palloc((u16)(4 * (b - a) + 4));
    u16 i;

    for (i = a; id != NULL && i < b; i++)
        id[i - a] = id_at(tree, i);
    return id;
}

/* Gives the tasks around a row new positions, evenly spread, with room for n
 * more in front of it. Takes in as many as are needed to get wide gaps. */
static int spread(Doc *d, RecView *tree, const PlMap *m, u16 row, u16 n,
                  i32 *first, i32 *step, int *flags)
{
    u16 all = rec_view_count(tree), a, b, i, wide = 16;
    i32 lo, hi;
    u32 *id;
    int rc = GE_OK;

    for (;;) {
        a = (u16)(row > wide ? row - wide : 0);
        b = (u16)GUS_MIN((u32)row + wide, all);
        lo = a > 0 ? pos_at(tree, m, (u16)(a - 1)) : 0;
        hi = b < all ? pos_at(tree, m, b) : LAST_POS;
        /* After the last one there is room for ever. */
        if (b == all && lo >= 0)
            hi = GUS_MIN(LAST_POS, lo + ((i32)(b - a) + n + 1) * GAP);
        *step = lo < 0 || hi < lo ? 0 : (hi - lo) / ((i32)(b - a) + n + 1);
        if (*step >= TIGHT || (a == 0 && b == all))
            break;
        wide = (u16)GUS_MIN(2UL * wide, REC_MAX);
    }
    if (*step < 1)
        return GE_TOOBIG;
    id = ids_of(tree, a, b);
    if (id == NULL)
        return GE_NOMEM;
    for (i = 0; i < b - a && rc == GE_OK; i++)
        rc = set_pos(d, m, id[i],
                     lo + ((i32)i + 1 + (a + i >= row ? n : 0)) * *step,
                     flags);
    *first = lo + ((i32)(row - a) + 1) * *step;
    mem_pfree(id);
    return rc;
}

int pl_room(Doc *d, RecView *tree, const PlMap *m, u16 row, u16 n, i32 *first,
            i32 *step, int *flags)
{
    i32 lo, hi;
    u16 all;

    rec_view_finish(tree);
    all = rec_view_count(tree);
    lo = row > 0 ? pos_at(tree, m, (u16)(row - 1)) : 0;
    if (row >= all) {
        if (lo >= 0 && lo < LAST_POS - ((i32)n + 1) * GAP) {
            *first = lo + GAP;
            *step = GAP;
            return GE_OK;
        }
        return spread(d, tree, m, all, n, first, step, flags);
    }
    hi = pos_at(tree, m, row);
    if (lo < 0 || hi <= lo || (hi - lo) / ((i32)n + 1) < 1)
        return spread(d, tree, m, row, n, first, step, flags);
    *step = (hi - lo) / ((i32)n + 1);
    if (*step > NEXT)
        *step = NEXT;
    *first = lo + *step;
    return GE_OK;
}

/* ================= moving ================= */

/* Puts the branch in rows a .. b-1 in front of a row outside of it, `deeper`
 * levels down (or up), and into a list if that is not NULL. */
static int put_branch(Doc *d, RecView *tree, const PlMap *m, u16 a, u16 b,
                      u16 row, int deeper, const char *list)
{
    u32 *id = ids_of(tree, a, b);
    const RecSet *s = rec_view_set(tree);
    i32 first = 0, step = 0;
    int flags = 0, rc = GE_OK, level;
    u16 i, n = (u16)(b - a);

    if (id == NULL)
        return GE_NOMEM;
    if (row != a && row != b)
        rc = pl_room(d, tree, m, row, n, &first, &step, &flags);
    for (i = 0; i < n && rc == GE_OK; i++) {
        if (step != 0)
            rc = set_pos(d, m, id[i], first + (i32)i * step, &flags);
        if (rc == GE_OK && deeper != 0) {
            level = pl_level(s, m, pl_find(s, id[i])) + deeper;
            rc = rec_set_num(d, id[i], m->f[PF_LEVEL], GUS_MAX(level, 0),
                             flags);
            flags = DOC_JOIN;
        }
        if (rc == GE_OK && list != NULL) {
            rc = rec_set(d, id[i], m->f[PF_LIST], list, flags);
            flags = DOC_JOIN;
        }
    }
    mem_pfree(id);
    return rc;
}

static int seen_in(const RecView *shown, const RecView *tree, u16 row)
{
    return shown == NULL ||
        rec_view_row(shown, rec_view_at(tree, row)) != REC_NONE;
}

/* The task before the one in this row with the same parent, one that is
 * shown; REC_NONE. */
static u16 sibling(const RecView *tree, const PlMap *m, u16 row,
                   const RecView *shown)
{
    int level = level_at(tree, m, row), k;

    while (row > 0) {
        k = level_at(tree, m, --row);
        if (k < level)
            break;
        if (k == level && seen_in(shown, tree, row))
            return row;
    }
    return REC_NONE;
}

static int go_in(Doc *d, RecView *tree, const PlMap *m, u16 a, u16 b,
                 const RecView *shown)
{
    const RecSet *s = rec_view_set(tree);
    char list[PL_NAME], own[PL_NAME];
    u16 above = sibling(tree, m, a, shown);

    if (above == REC_NONE)
        return GE_NOTFOUND;
    rec_get(s, rec_view_at(tree, above), m->f[PF_LIST], list, sizeof list);
    rec_get(s, rec_view_at(tree, a), m->f[PF_LIST], own, sizeof own);
    return put_branch(d, tree, m, a, b, pl_branch_end(tree, m, above), 1,
                      strcmp(list, own) != 0 ? list : NULL);
}

int pl_move(Doc *d, RecView *tree, const PlMap *m, u32 id, int how,
            RecView *shown)
{
    u16 a, b, to;
    int level;

    rec_view_finish(tree);
    if (shown != NULL)
        rec_view_finish(shown);
    a = rec_view_row(tree, pl_find(rec_view_set(tree), id));
    if (a == REC_NONE)
        return GE_NOTFOUND;
    b = pl_branch_end(tree, m, a);
    level = level_at(tree, m, a);
    switch (how) {
    case PL_IN:
        return go_in(d, tree, m, a, b, shown);
    case PL_OUT:
        if (level == 0)
            return GE_NOTFOUND;
        to = pl_parent(tree, m, a);
        if (to == REC_NONE)             /* a file changed by hand */
            return put_branch(d, tree, m, a, b, a, -level, NULL);
        return put_branch(d, tree, m, a, b, pl_branch_end(tree, m, to),
                          level_at(tree, m, to) - level, NULL);
    case PL_UP:
        to = sibling(tree, m, a, shown);
        break;
    default:
        for (to = b; to < rec_view_count(tree); ) {
            if (level_at(tree, m, to) != level)
                return GE_NOTFOUND;
            how = seen_in(shown, tree, to);
            to = pl_branch_end(tree, m, to);
            if (how)
                break;
            if (to == rec_view_count(tree))
                return GE_NOTFOUND;
        }
        if (to == b)
            return GE_NOTFOUND;
        break;
    }
    return to == REC_NONE ? GE_NOTFOUND
        : put_branch(d, tree, m, a, b, to, 0, NULL);
}

int pl_delete(Doc *d, RecView *tree, const PlMap *m, u32 id, u16 *gone)
{
    u16 a, b, i;
    u32 *ids;
    int rc = GE_OK, flags = 0;

    rec_view_finish(tree);
    *gone = 0;
    a = rec_view_row(tree, pl_find(rec_view_set(tree), id));
    if (a == REC_NONE)
        return GE_NOTFOUND;
    b = pl_branch_end(tree, m, a);
    ids = ids_of(tree, a, b);
    if (ids == NULL)
        return GE_NOMEM;
    for (i = (u16)(b - a); i > 0 && rc == GE_OK; i--) {
        rc = rec_delete(d, ids[i - 1], flags);
        flags = DOC_JOIN;
        if (rc == GE_OK)
            ++*gone;
    }
    mem_pfree(ids);
    return rc;
}

/* ================= imported tasks ================= */

i32 pl_last_pos(const RecSet *s, const PlMap *m)
{
    i32 last = 0, pos;
    RecNo no;

    for (no = REC_NONE; (no = rec_next(s, no)) != REC_NONE; ) {
        pos = pl_pos(s, m, no);
        last = GUS_MAX(last, pos);
    }
    return last;
}

int pl_settle(Doc *d, const PlMap *m, u16 n, i32 last, int flags)
{
    const RecSet *s = rec_of(d);
    u32 id, end = 0;
    RecNo no;
    int rc = GE_OK;

    /* Ids only go up: the last n are those of the new tasks. */
    for (no = REC_NONE; (no = rec_next(s, no)) != REC_NONE; ) {
        id = rec_id(s, no);
        end = GUS_MAX(end, id);
    }

    /* Positions of another plan would mix with those here, and the numbers
     * of the tasks that some come after are not theirs any more. */
    for (id = end - n + 1; id <= end && rc == GE_OK; id++) {
        no = pl_find(s, id);
        if (no == REC_NONE)
            continue;
        last += PL_STEP;
        if (last > LAST_POS)
            return GE_TOOBIG;
        rc = set_pos(d, m, id, last, &flags);
        if (rc == GE_OK && rec_get(s, no, m->f[PF_AFTER], NULL, 0) > 0)
            rc = rec_set(d, id, m->f[PF_AFTER], "", DOC_JOIN);
        if (rc == GE_OK && rec_get(s, no, m->f[PF_PRIO], NULL, 0) == 0)
            rc = rec_set(d, id, m->f[PF_PRIO], "normal", DOC_JOIN);
    }
    return rc;
}
