/* cakeep.c -- values that must not get lost while a workbook is written in
 * slices (DR-18).
 *
 * The document service undoes what the user did since the save, writes a
 * piece, and applies it again. An operation has the formulas of cells, but
 * their values only as they were when it was made. So the value of a formula
 * that an operation takes out of a cell is set aside, and it is there again
 * when the formula comes back: nothing has to be calculated.
 *
 * What is calculated meanwhile belongs to the changed workbook, while the
 * file gets the values as of the save. These are noted when they change for
 * the first time. */
#include "ca_int.h"
#include "caop.h"

/* ---- values ---- */

static int val_in(CaKept *k, const FmCell *at, const FmVal *v, u8 state)
{
    k->at = *at;
    k->kind = (u8)(v->type | state);
    k->err = v->type == FMV_TEXT ? (u8)v->len : v->err;
    k->n.hi = k->n.lo = 0;
    if (v->type == FMV_NUM) {
        k->n = v->u.n;
    } else if (v->type == FMV_INT) {
        k->n.hi = (u32)v->u.i;
    } else if (v->type == FMV_TEXT && v->len) {
        MemH h = mem_alloc(v->len);

        if (!h)
            return GE_NOMEM;
        memcpy(mem_lock(h), v->u.t, v->len);
        mem_unlock(h);
        k->n.hi = (u32)h;
    }
    return GE_OK;
}

/* text has FM_TEXT_MAX bytes. */
static void val_out(const CaKept *k, FmVal *v, char *text)
{
    memset(v, 0, sizeof *v);
    v->type = (u8)(k->kind & ~CE_STATE);
    if (v->type == FMV_NUM) {
        v->u.n = k->n;
    } else if (v->type == FMV_INT) {
        v->u.i = (i32)k->n.hi;
    } else if (v->type == FMV_TEXT) {
        v->len = k->err;
        v->u.t = text;
        if (k->err) {
            memcpy(text, mem_lock((MemH)k->n.hi), k->err);
            mem_unlock((MemH)k->n.hi);
        }
    } else {
        v->err = k->err;
    }
}

static void val_free(const CaKept *k)
{
    if ((k->kind & ~CE_STATE) == FMV_TEXT && k->n.hi)
        mem_free((MemH)k->n.hi);
}

#define SAME_CELL(a, b) \
    ((a)->row == (b)->row && (a)->col == (b)->col && (a)->sheet == (b)->sheet)

/* ---- set aside, until the formula comes back ---- */

void ca_aside_clear(void)
{
    while (ca_room->nasides)
        val_free(&ca_room->aside[--ca_room->nasides]);
    ca_room->aside_of = NULL;
    ca_room->aside_lost = 0;
}

/* Tells apart the formulas that a cell had one after the other. 0: a text not
 * compiled yet, which may be any. */
static u16 formula_id(const CaCell *c)
{
    const u16 id = (u16)gus_crc32(0, c->code, c->clen);

    return c->flags & CE_SOURCE ? 0 : id ? id : 1;
}

void ca_aside_put(CaBook *b, const FmCell *at, const CaCell *c)
{
    if (ca_room->aside_of != b) {
        ca_aside_clear();
        ca_room->aside_of = b;
    }
    if (ca_room->nasides == CA_ASIDES ||
        val_in(&ca_room->aside[ca_room->nasides], at, &c->v,
               (u8)(c->flags & CE_STATE)))
        ca_room->aside_lost = 1;
    else
        ca_room->aside[ca_room->nasides++].next = formula_id(c);
}

int ca_aside_get(CaBook *b, const FmCell *at, CaCell *c)
{
    CaKept *k;
    u16 i, id;

    if (ca_room->aside_of != b)
        return 0;
    id = formula_id(c);
    for (i = ca_room->nasides; i > 0; i--) {    /* the last one counts */
        k = &ca_room->aside[i - 1];
        if (!SAME_CELL(&k->at, at) ||
            (id != 0 && k->next != 0 && k->next != id))
            continue;
        val_out(k, &c->v, ca_room->aside_text);
        c->flags = (u8)((c->flags & ~CE_STATE) | (k->kind & CE_STATE));
        val_free(k);
        ca_room->nasides--;
        memmove(k, k + 1, (u16)((ca_room->nasides - (i - 1)) * sizeof *k));
        return 1;
    }
    return 0;
}

/* ---- values as of the save ---- */

#define KEEP_FIRST 32U          /* values there is room for at first */
#define KEEP_MAX (MEM_BLOCK_MAX / sizeof(CaKept) - 1)
#define NONE 0xFFFFU
#define SLOT(at) (((at)->row * 5U + (at)->col) & (CA_KEEP_SLOTS - 1))

int ca_keep_start(CaBook *b)
{
    CaKeep *k;

    ca_keep_end(b);
    b->keep = k = (CaKeep *)mem_pcalloc(sizeof *k);
    if (!k)
        return GE_NOMEM;
    memset(k->head, 0xFF, sizeof k->head);
    /* What waits to be calculated is not right yet; what else depends on it
     * nobody knows. */
    k->lost = (u8)(ca_calc_pending(b) || b->full);
    return GE_OK;
}

void ca_keep_end(CaBook *b)
{
    CaKeep *k = b->keep;
    const CaKept *v;
    u16 i;

    if (!k)
        return;
    if (k->h) {
        v = (const CaKept *)mem_lock(k->h);
        for (i = 0; i < k->n; i++)
            val_free(&v[i]);
        mem_unlock(k->h);
        mem_free(k->h);
    }
    mem_pfree(k);
    b->keep = NULL;
}

/* The number of a cell's value, or NONE. */
static u16 kept(const CaKeep *k, const CaKept *v, const FmCell *at)
{
    u16 i;

    for (i = k->head[SLOT(at)]; i != NONE; i = v[i].next)
        if (SAME_CELL(&v[i].at, at))
            break;
    return i;
}

void ca_keep_put(CaBook *b, const FmCell *at, const FmVal *was)
{
    CaKeep *k = b->keep;
    CaKept *v;
    u16 cap;

    if (!k || k->lost)
        return;
    if (k->moved) {             /* where it was then nobody knows */
        k->lost = 1;
        return;
    }
    if (k->n == k->cap) {
        cap = (u16)(k->cap ? GUS_MIN(k->cap * 2U, KEEP_MAX) : KEEP_FIRST);
        if (k->cap == 0) {
            k->h = mem_alloc((u16)(cap * sizeof(CaKept)));
        } else if (cap == k->cap ||
                   mem_resize(k->h, (u16)(cap * sizeof(CaKept)))) {
            k->lost = 1;
            return;
        }
        if (!k->h) {
            k->lost = 1;
            return;
        }
        k->cap = cap;
    }
    v = (CaKept *)mem_lock(k->h);
    if (kept(k, v, at) == NONE) {
        if (val_in(&v[k->n], at, was, 0)) {
            k->lost = 1;
        } else {
            v[k->n].next = k->head[SLOT(at)];
            k->head[SLOT(at)] = k->n++;
        }
    }
    mem_unlock(k->h);
}

int ca_keep_get(CaBook *b, const FmCell *at, FmVal *v, char *text)
{
    const CaKeep *k = b->keep;
    const CaKept *t;
    u16 i;

    if (!k || k->n == 0)
        return 0;
    t = (const CaKept *)mem_lock(k->h);
    i = kept(k, t, at);
    if (i != NONE)
        val_out(&t[i], v, text);
    mem_unlock(k->h);
    return i != NONE;
}

void ca_keep_heard(CaBook *b, int moves)
{
    u16 i;
    FmVal v;

    if (!b->keep)
        return;
    if (moves)
        b->keep->moved = 1;
    if (ca_room->aside_of != b)
        return;
    if (ca_room->aside_lost)
        b->keep->lost = 1;
    for (i = 0; i < ca_room->nasides; i++) {
        val_out(&ca_room->aside[i], &v, ca_room->aside_text);
        ca_keep_put(b, &ca_room->aside[i].at, &v);
    }
}
