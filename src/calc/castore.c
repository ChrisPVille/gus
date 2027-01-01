/* castore.c -- the cells of one sheet. See castore.h. */
#include "castore.h"
#include "guscore.h"
#include "gustui.h"
#include <string.h>

/* Recalculating, painting and sorting go through here for every cell. The
 * options left out keep more in registers than the 68010 has. */
#if defined(__GNUC__) && defined(__m68k__)
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc")
#endif

typedef struct CaDir {
    u32 first;                  /* no key in the block is lower */
    u32 cols;                   /* columns that may be in it, modulo 32 */
    MemH h;
    u16 n;                      /* its entries */
} CaDir;

#define HEAD 8                  /* bytes before the entries */
#define VAR CA_VAR
#define TYPE 0x07               /* FMV_*, in the flags */
#define KEY(row, col) CA_KEY(row, col)
#define ROW(key) ((u16)((key) >> 16))
#define COL(key) ((u16)((u16)(key) >> 8))
#define FLAGS(key) ((u8)(key))
#define BIT(col) ((u32)1 << ((col) & 31))
#define FREE(b) ((u16)((b)->low - HEAD - (b)->n * sizeof(CaEnt)))

static u8 scratch[FM_SRC_MAX + 256];    /* code and text of ca_st_read */

void ca_st_init(CaStore *s)
{
    memset(s, 0, sizeof *s);
}

void ca_st_free(CaStore *s)
{
    CaDir *d;
    u16 i;

    if (s->dir) {
        d = mem_lock(s->dir);
        for (i = 0; i < s->n; i++)
            mem_free(d[i].h);
        mem_unlock(s->dir);
        mem_free(s->dir);
    }
    ca_st_init(s);
}

/* ---- looking up ---- */

/* s->h, lo and hi are no longer right. */
#define forget(s) ((s)->hi = 0)

/* The block a key belongs into: the last one that does not begin after it,
 * or the first. */
static u16 block_of(CaStore *s, const CaDir *d, u32 key)
{
    u16 lo = s->last, hi, mid;

    if (lo < s->n && d[lo].first <= key &&
        (lo + 1U == s->n || d[lo + 1].first > key))
        return lo;
    lo++;                               /* often it is the next one */
    if (lo < s->n && d[lo].first <= key &&
        (lo + 1U == s->n || d[lo + 1].first > key)) {
        forget(s);
        return s->last = lo;
    }
    lo = 0;
    hi = s->n;
    while (hi - lo > 1) {
        mid = (u16)((lo + hi) >> 1);
        if (d[mid].first <= key)
            lo = mid;
        else
            hi = mid;
    }
    forget(s);
    s->last = lo;
    return lo;
}

/* The first entry from number lo on whose key is not lower. */
static u16 entry_of(const CaBlk *b, u16 lo, u32 key)
{
    const CaEnt *e = &b->e[lo];
    u16 n = (u16)(b->n - lo), half;

    while (n > 0) {
        half = n >> 1;
        if (e[half].key < key) {
            e += half;
            e++;
            n -= half;
            n--;
        } else {
            n = half;
        }
    }
    return (u16)(e - b->e);
}

#define NEAR 6                  /* entries looked at before searching */

/* The same for the whole block; often it is close to the entry of the last
 * time, or as far away as that was from the one before. */
static u16 entry_near(CaStore *s, const CaBlk *b, u32 key)
{
    const CaEnt *e;
    u16 i = s->hit, was = i, k;

    if (i < b->n) {
        e = &b->e[i];
        if (e->key < key) {
            for (k = NEAR; k > 0; k--) {
                e++;
                i++;
                if (i == b->n || e->key >= key)
                    return s->hit = i;
            }
            i = (u16)(was + s->step);
            if (i > was && i < b->n && b->e[i].key >= key &&
                b->e[i - 1].key < key)
                return s->hit = i;
        } else {
            for (k = NEAR; k > 0; k--) {
                if (i == 0 || e[-1].key < key)
                    return s->hit = i;
                e--;
                i--;
            }
        }
    }
    i = entry_of(b, 0, key);
    if (i > was)
        s->step = (u16)(i - was);
    return s->hit = i;
}

/* Notes which keys block number i has, so that the next look-up does without
 * the directory. Whoever changes the directory calls forget(). */
static MemH note(CaStore *s, const CaDir *d, u16 i)
{
    s->last = i;
    s->lo = d[i].first;
    s->hi = i + 1U < s->n ? d[i + 1].first : 0xFFFFFFFFUL;
    return s->h = d[i].h;
}

#define NOTED(s, key) ((key) >= (s)->lo && (key) < (s)->hi)

/* The block for a key, which is s->last then. */
static MemH block_for(CaStore *s, u32 key)
{
    const CaDir *d = mem_lock(s->dir);
    MemH h = note(s, d, block_of(s, d, key));

    mem_unlock(s->dir);
    return h;
}

/* Finds a cell. Returns its block, locked as *h, and its number, or NULL. */
static CaBlk *find(CaStore *s, u16 row, u16 col, MemH *h, u16 *at)
{
    u32 key = KEY(row, col);
    CaBlk *b;
    u16 i;

    if (NOTED(s, key)) {
        *h = s->h;
    } else {
        if (s->n == 0)
            return NULL;
        *h = block_for(s, key);
    }
    b = mem_lock(*h);
    i = s->hit;
    if (i >= b->n || (b->e[i].key ^ key) >= 256)
        i = entry_near(s, b, key);
    if (i < b->n && (b->e[i].key ^ key) < 256) {
        *at = i;
        return b;
    }
    mem_unlock(*h);
    return NULL;
}

/* The value of an entry; a text is copied into scratch. */
static void get_value(const CaBlk *b, const CaEnt *e, FmVal *v)
{
    const u8 *var;

    v->type = (u8)(e->key & TYPE);
    v->err = 0;
    v->len = 0;
    v->u.n = e->n;
    if (v->type <= FMV_NUM) {
        if (v->type == FMV_INT)
            v->u.i = (i32)e->n.hi;
    } else if (v->type == FMV_TEXT) {
        var = (const u8 *)b + e->var;
        v->len = var[2];
        memcpy(scratch + FM_SRC_MAX, var + VAR + CA_CLEN(var), v->len);
        v->u.t = (const char *)scratch + FM_SRC_MAX;
    } else {
        v->err = (u8)e->n.hi;
    }
}

static int read_cell(CaStore *s, u16 row, u16 col, CaCell *c, int code)
{
    MemH h;
    u16 i;
    const CaBlk *b = find(s, row, col, &h, &i);
    const CaEnt *e;
    const u8 *var;

    if (!b) {
        memset(c, 0, sizeof *c);
        return 0;
    }
    e = &b->e[i];
    get_value(b, e, &c->v);
    c->flags = (u8)(FLAGS(e->key) & ~TYPE);
    c->look = e->look;
    c->clen = 0;
    c->code = NULL;
    c->kind = 0;
    c->row = row;
    if (c->flags & CE_CODE) {
        var = (const u8 *)b + e->var;
        c->kind = CA_KIND(var);
        c->clen = CA_CLEN(var);
        if (code) {
            memcpy(scratch, var + VAR, c->clen);
            c->code = scratch;
        }
    }
    mem_unlock(h);
    return 1;
}

int ca_st_read(CaStore *s, u16 row, u16 col, CaCell *c)
{
    return read_cell(s, row, col, c, 1);
}

int ca_st_value(CaStore *s, u16 row, u16 col, CaCell *c)
{
    return read_cell(s, row, col, c, 0);
}

int ca_st_get(CaStore *s, u16 row, u16 col, FmVal *v)
{
    MemH h;
    u16 i;
    const CaBlk *b = find(s, row, col, &h, &i);
    const CaEnt *e;

    if (!b) {
        v->type = FMV_EMPTY;
        return FM_CLEAN;
    }
    e = &b->e[i];
    get_value(b, e, v);
    i = (u16)e->key;
    mem_unlock(h);
    return (i & CE_STATE) >> CE_STATE_AT;
}

u16 ca_st_formula(CaStore *s, u16 row, u16 col, u8 *buf)
{
    MemH h;
    u16 i, n = 0;
    const CaBlk *b = find(s, row, col, &h, &i);
    const u8 *var;

    if (!b)
        return 0;
    if (b->e[i].key & CE_FORMULA) {
        var = (const u8 *)b + b->e[i].var;
        n = CA_CLEN(var);
        memcpy(buf, var + VAR, n);
    }
    mem_unlock(h);
    return n;
}

/* ---- changing blocks ---- */

/* Bytes of an entry's variable part. */
static u16 var_size(const CaBlk *b, const CaEnt *e)
{
    const u8 *var = (const u8 *)b + e->var;

    return (u16)(e->var ? VAR + CA_CLEN(var) + var[2] : 0);
}

/* An empty block at place i of the directory. */
static int new_block(CaStore *s, u16 i)
{
    CaDir *d;
    CaBlk *b;
    MemH h;
    u16 cap;

    if (s->n == s->cap) {
        cap = (u16)(s->cap ? s->cap + s->cap / 2 : 8);
        if (cap > MEM_BLOCK_MAX / sizeof(CaDir))
            cap = (u16)(MEM_BLOCK_MAX / sizeof(CaDir));
        if (cap == s->cap)
            return GE_NOMEM;
        if (s->dir == 0) {
            s->dir = mem_alloc((u16)(cap * sizeof(CaDir)));
            if (s->dir == 0)
                return GE_NOMEM;
        } else if (mem_resize(s->dir, (u16)(cap * sizeof(CaDir)))) {
            return GE_NOMEM;
        }
        s->cap = cap;
    }
    h = mem_alloc(CA_BLOCK);
    if (!h)
        return GE_NOMEM;
    forget(s);
    b = mem_lock(h);
    b->n = b->waste = 0;
    b->low = CA_BLOCK;
    mem_unlock(h);
    d = mem_lock(s->dir);
    memmove(d + i + 1, d + i, (u16)((s->n - i) * sizeof(CaDir)));
    d[i].h = h;
    d[i].n = 0;
    d[i].first = d[i].cols = 0;
    mem_unlock(s->dir);
    s->n++;
    return GE_OK;
}

static void drop_block(CaStore *s, u16 i)
{
    CaDir *d = mem_lock(s->dir);

    forget(s);
    mem_free(d[i].h);
    s->n--;
    memmove(d + i, d + i + 1, (u16)((s->n - i) * sizeof(CaDir)));
    mem_unlock(s->dir);
    s->last = 0;
}

/* Appends entry e of block `from` to block b, which has the room. */
static void take_entry(CaBlk *b, const CaBlk *from, const CaEnt *e)
{
    CaEnt *to = &b->e[b->n++];
    u16 n = var_size(from, e);

    *to = *e;
    if (n) {
        b->low = (u16)(b->low - n);
        memcpy((u8 *)b + b->low, (const u8 *)from + e->var, n);
        to->var = b->low;
    }
}

/* Writes block i again without its waste. With half set the second half of
 * the entries goes to a new block after it. */
static int rewrite(CaStore *s, u16 i, int half)
{
    MemH from, to;
    const CaBlk *b;
    CaBlk *t;
    CaDir *d;
    u32 cols;
    u16 k = 0, bytes = 0, want = (u16)((CA_BLOCK - HEAD) / 2);
    int part;

    if (half && new_block(s, (u16)(i + 1)))
        return GE_NOMEM;
    to = mem_alloc(CA_BLOCK);
    if (!to) {
        if (half)
            drop_block(s, (u16)(i + 1));
        return GE_NOMEM;
    }
    forget(s);
    d = mem_lock(s->dir);
    from = d[i].h;
    b = mem_lock(from);
    for (part = 0; part <= half; part++) {
        if (part)
            to = d[i + 1].h;
        else
            d[i].h = to;
        t = mem_lock(to);
        t->n = t->waste = 0;
        t->low = CA_BLOCK;
        cols = 0;
        for (; k < b->n; k++) {
            /* both halves get at least one */
            if (half && !part && k > 0 &&
                (bytes >= want || k + 1U == b->n))
                break;
            bytes = (u16)(bytes + sizeof(CaEnt) + var_size(b, &b->e[k]));
            cols |= BIT(COL(b->e[k].key));
            take_entry(t, b, &b->e[k]);
        }
        d[i + part].n = t->n;
        d[i + part].cols = cols;
        if (part)
            d[i + 1].first = t->e[0].key & ~(u32)255;
        mem_unlock(to);
    }
    mem_unlock(from);
    mem_unlock(s->dir);
    mem_free(from);
    return GE_OK;
}

/* Makes room for `need` bytes in the block for key, splitting or tidying it.
 * Returns the block's number in *at. */
static int make_room(CaStore *s, u32 key, u16 need, u16 *at)
{
    CaDir *d;
    const CaBlk *b;
    MemH h;
    u16 i, room, waste;
    int end, rc;

    if (s->n == 0) {
        *at = 0;
        rc = new_block(s, 0);
        if (rc == GE_OK) {
            d = mem_lock(s->dir);
            d[0].first = key;
            mem_unlock(s->dir);
            forget(s);
        }
        return rc;
    }
    for (;;) {
        d = mem_lock(s->dir);
        i = block_of(s, d, key);
        h = d[i].h;
        mem_unlock(s->dir);
        b = mem_lock(h);
        room = FREE(b);
        waste = b->waste;
        end = i + 1U == s->n && b->n > 0 && b->e[b->n - 1].key < key;
        mem_unlock(h);
        *at = i;
        if (room >= need)
            return GE_OK;
        if (room + waste >= need && waste >= CA_BLOCK / 8) {
            rc = rewrite(s, i, 0);
        } else if (end) {               /* a sheet is being filled */
            i++;
            rc = new_block(s, i);
            if (rc)
                return rc;
            d = mem_lock(s->dir);
            d[i].first = key;
            mem_unlock(s->dir);
            forget(s);
            s->last = *at = i;
            return GE_OK;
        } else {
            rc = rewrite(s, i, 1);
        }
        if (rc)
            return rc;
    }
}

/* Puts block i + 1 into block i if it goes in as it is. */
static int join(CaStore *s, u16 i)
{
    CaDir *d;
    CaBlk *b;
    const CaBlk *t;
    u16 k, size;
    int fits;

    if (i + 1U >= s->n)
        return 0;
    d = mem_lock(s->dir);
    b = mem_lock(d[i].h);
    t = mem_lock(d[i + 1].h);
    size = (u16)(CA_BLOCK - HEAD - FREE(t) - t->waste);
    fits = size <= FREE(b);
    if (fits) {
        for (k = 0; k < t->n; k++)
            take_entry(b, t, &t->e[k]);
        d[i].n = b->n;
        d[i].cols |= d[i + 1].cols;
    }
    mem_unlock(d[i + 1].h);
    mem_unlock(d[i].h);
    mem_unlock(s->dir);
    if (fits)
        drop_block(s, (u16)(i + 1));
    return fits;
}

static void remove_cell(CaStore *s, u16 row, u16 col)
{
    MemH h;
    u16 i, left, used;
    CaBlk *b = find(s, row, col, &h, &i);
    CaDir *d;

    if (!b)
        return;
    b->waste = (u16)(b->waste + var_size(b, &b->e[i]));
    s->cells--;
    if (b->e[i].key & CE_CODE)
        s->formulas--;
    left = --b->n;
    memmove(&b->e[i], &b->e[i + 1], (u16)((left - i) * sizeof(CaEnt)));
    used = (u16)(CA_BLOCK - FREE(b) - b->waste);
    mem_unlock(h);
    i = s->last;
    if (left == 0) {
        drop_block(s, i);
        return;
    }
    d = mem_lock(s->dir);
    d[i].n = left;
    mem_unlock(s->dir);
    if (used < CA_BLOCK / 3 && !(i > 0 && join(s, (u16)(i - 1))))
        join(s, i);
}

/* The number, type and flags of a cell into its entry. */
static void set_entry(CaEnt *e, u32 key, u8 flags, const FmVal *v)
{
    e->key = key | flags | v->type;
    e->n.hi = e->n.lo = 0;
    if (v->type == FMV_NUM)
        e->n = v->u.n;
    else if (v->type == FMV_INT)
        e->n.hi = (u32)v->u.i;
    else if (v->type == FMV_BOOL || v->type == FMV_ERR)
        e->n.hi = v->err;
}

/* Puts code and text at the end of the free part. The room is there. */
static void set_var(CaBlk *b, CaEnt *e, const u8 *code, u16 clen, u8 kind,
                    const char *text, u16 tlen)
{
    u8 *var;

    e->var = 0;
    if (clen + tlen == 0 && (e->key & TYPE) != FMV_TEXT)
        return;
    b->low = (u16)(b->low - VAR - clen - tlen);
    e->var = b->low;
    var = (u8 *)b + b->low;
    gus_put16(var, (u16)(clen | (u16)kind << 10));
    var[2] = (u8)tlen;
    if (clen)
        memcpy(var + VAR, code, clen);
    if (tlen)
        memcpy(var + VAR + clen, text, tlen);
}

int ca_st_write(CaStore *s, u16 row, u16 col, const CaCell *c)
{
    u32 key = KEY(row, col);
    u16 i, at, size, tlen = 0, clen, was = 0;
    MemH h;
    CaBlk *b;
    CaEnt *e;
    CaDir *d;
    int rc, old = 0;

    clen = (u16)(c->flags & CE_CODE ? c->clen : 0);
    if (c->v.type == FMV_EMPTY && clen == 0 && c->look == 0) {
        remove_cell(s, row, col);
        return GE_OK;
    }
    if (c->v.type == FMV_TEXT)
        tlen = c->v.len;
    size = (u16)(clen || c->v.type == FMV_TEXT ? VAR + clen + tlen : 0);
    b = find(s, row, col, &h, &i);
    if (b) {
        /* the same place does, if the new parts are not larger */
        old = 1;
        was = var_size(b, &b->e[i]);
        if (size <= was || size <= FREE(b)) {
            at = s->last;
            goto put;
        }
        mem_unlock(h);
    }
    rc = make_room(s, key, (u16)(size + sizeof(CaEnt)), &at);
    if (rc)
        return rc;
    d = mem_lock(s->dir);
    h = d[at].h;
    d[at].cols |= BIT(col);
    if (key < d[at].first) {
        d[at].first = key;
        forget(s);
    }
    if (!old)
        d[at].n++;
    mem_unlock(s->dir);
    b = mem_lock(h);
    i = b->n;
    if (i > 0 && b->e[i - 1].key >= key)
        i = entry_of(b, 0, key);
    if (!old) {
        memmove(&b->e[i + 1], &b->e[i], (u16)((b->n - i) * sizeof(CaEnt)));
        b->n++;
        s->cells++;
        b->e[i].key = 0;
    }
put:
    e = &b->e[i];
    if (e->key & CE_CODE)
        s->formulas--;
    if (clen)
        s->formulas++;
    e->look = c->look;
    set_entry(e, key, (u8)(clen ? c->flags & (CE_CODE | CE_STATE) : 0),
              &c->v);
    if (old && size && size <= was) {
        u8 *var = (u8 *)b + e->var;

        gus_put16(var, (u16)(clen | (u16)(clen ? c->kind : 0) << 10));
        var[2] = (u8)tlen;
        if (clen)
            memcpy(var + VAR, c->code, clen);
        if (tlen)
            memcpy(var + VAR + clen, c->v.u.t, tlen);
        b->waste = (u16)(b->waste + was - size);
    } else {
        b->waste = (u16)(b->waste + was);
        set_var(b, e, c->code, clen, (u8)(clen ? c->kind : 0), c->v.u.t,
                tlen);
    }
    mem_unlock(h);
    return GE_OK;
}

void ca_walk_begin(CaWalk *w, CaStore *s)
{
    memset(w, 0, sizeof *w);
    w->s = s;
}

void ca_walk_at(CaWalk *w, CaStore *s, u16 row, u16 col)
{
    const u32 key = KEY(row, col);
    u16 i;

    ca_walk_begin(w, s);
    if (s->n == 0)
        return;
    w->h = NOTED(s, key) ? s->h : block_for(s, key);
    w->di = (u16)(s->last + 1);
    w->b = mem_lock(w->h);
    i = entry_near(s, w->b, key);
    s->hit = i;
    w->e = &w->b->e[i];
    w->left = (u16)(w->b->n - i);
}

void ca_walk_end(CaWalk *w)
{
    if (w->h)
        mem_unlock(w->h);
    w->h = 0;
    w->left = 0;
}

/* The cell of an entry; its text and its code are where they lie. */
static void cell_there(const CaBlk *b, const CaEnt *e, CaCell *c)
{
    const u8 *p;

    get_value(b, e, &c->v);
    c->flags = (u8)(FLAGS(e->key) & ~TYPE);
    c->look = e->look;
    c->clen = 0;
    c->code = NULL;
    c->kind = 0;
    c->row = ROW(e->key);
    if (e->var) {
        p = (const u8 *)b + e->var;
        c->clen = CA_CLEN(p);
        c->kind = CA_KIND(p);
        c->code = p + VAR;
    }
}

int ca_walk(CaWalk *w, u16 *row, u16 *col, CaCell *c)
{
    const CaEnt *e;
    const CaDir *d;

    while (w->left == 0) {
        ca_walk_end(w);
        if (w->di >= w->s->n)
            return 0;
        d = mem_lock(w->s->dir);
        w->h = d[w->di++].h;
        mem_unlock(w->s->dir);
        w->b = mem_lock(w->h);
        w->e = w->b->e;
        w->left = w->b->n;
    }
    e = w->e++;
    w->left--;
    *row = ROW(e->key);
    *col = COL(e->key);
    cell_there(w->b, e, c);
    return 1;
}

void ca_add_begin(CaAdd *a, CaStore *s)
{
    memset(a, 0, sizeof *a);
    a->s = s;
}

void ca_add_end(CaAdd *a)
{
    CaStore *s = a->s;
    CaDir *d;

    if (!a->h)
        return;
    d = mem_lock(s->dir);
    d[s->n - 1U].n = a->b->n;
    d[s->n - 1U].cols |= a->cols;
    mem_unlock(s->dir);
    mem_unlock(a->h);
    a->h = 0;
    a->cols = 0;
}

/* The usual ways of ca_add fail: a block is full, or it is the first cell. */
static int add_slow(CaAdd *a, u16 row, u16 col, const CaCell *c)
{
    CaStore *s = a->s;
    CaDir *d;
    int rc;

    ca_add_end(a);
    rc = ca_st_write(s, row, col, c);
    if (rc || s->n == 0)
        return rc;
    d = mem_lock(s->dir);
    a->h = d[s->n - 1U].h;
    mem_unlock(s->dir);
    a->b = mem_lock(a->h);
    a->e = &a->b->e[a->b->n];
    a->last = a->e[-1].key | 255;
    a->room = FREE(a->b);
    return GE_OK;
}

int ca_add(CaAdd *a, u16 row, u16 col, const CaCell *c)
{
    CaEnt *e = a->e;
    u32 key = KEY(row, col);
    u16 clen = c->clen, tlen, size = sizeof(CaEnt);
    u8 type = c->v.type;

    if (type == FMV_TEXT || clen) {
        tlen = (u16)(type == FMV_TEXT ? c->v.len : 0);
        size = (u16)(size + VAR + clen + tlen);
    } else {
        tlen = 0;
    }
    if (!a->h || key <= a->last || size > a->room ||
        (size == sizeof(CaEnt) && type == FMV_EMPTY))
        return add_slow(a, row, col, c);
    a->room = (u16)(a->room - size);
    a->last = key | 255;
    a->cols |= BIT(col);
    a->e = e + 1;
    a->b->n++;
    a->s->cells++;
    e->look = c->look;
    e->var = 0;
    if (type == FMV_NUM) {
        e->n = c->v.u.n;
    } else {
        e->n.hi = type == FMV_INT ? (u32)c->v.u.i : c->v.err;
        e->n.lo = 0;
    }
    e->key = key | c->flags | type;
    if (size != sizeof(CaEnt)) {
        if (clen)
            a->s->formulas++;
        set_var(a->b, e, c->code, clen, (u8)(clen ? c->kind : 0), c->v.u.t,
                tlen);
    }
    return GE_OK;
}

int ca_st_result(CaStore *s, u16 row, u16 col, const FmVal *v)
{
    MemH h;
    u16 i, was, tlen;
    CaBlk *b = find(s, row, col, &h, &i);
    CaEnt *e;
    CaCell c;
    u8 *var;

    if (!b)
        return GE_NOTFOUND;
    e = &b->e[i];
    var = (u8 *)b + e->var;
    tlen = (u16)(v->type == FMV_TEXT ? v->len : 0);
    if (e->var && tlen <= var[2]) {     /* nearly always: 0 <= 0 */
        was = var[2];
        if ((e->key & TYPE) == v->type && tlen == was &&
            (v->type == FMV_INT ? e->n.hi == (u32)v->u.i
             : v->type == FMV_NUM ? e->n.hi == v->u.n.hi &&
                                    e->n.lo == v->u.n.lo
             : v->type == FMV_TEXT ? memcmp(var + VAR + CA_CLEN(var),
                                            v->u.t, tlen) == 0
             : e->n.hi == v->err)) {
            e->key &= ~(u32)CE_STATE;
            mem_unlock(h);
            return CA_SAME;
        }
        set_entry(e, e->key & ~(u32)255,
                  (u8)(FLAGS(e->key) & CE_CODE), v);
        if (was) {
            b->waste = (u16)(b->waste + was - tlen);
            var[2] = (u8)tlen;
            if (tlen)
                memcpy(var + VAR + CA_CLEN(var), v->u.t, tlen);
        }
        mem_unlock(h);
        return GE_OK;
    }
    mem_unlock(h);
    if (!ca_st_read(s, row, col, &c))
        return GE_NOTFOUND;
    c.v = *v;
    c.flags &= CE_CODE;
    return ca_st_write(s, row, col, &c);
}

void ca_st_state(CaStore *s, u16 row, u16 col, int state)
{
    MemH h;
    u16 i;
    CaBlk *b = find(s, row, col, &h, &i);

    if (!b)
        return;
    if (b->e[i].key & CE_CODE)
        b->e[i].key = (b->e[i].key & ~(u32)CE_STATE) |
            (u8)(state << CE_STATE_AT);
    mem_unlock(h);
}

void ca_st_look(CaStore *s, u16 row, u16 col, u16 look)
{
    MemH h;
    u16 i;
    CaBlk *b = find(s, row, col, &h, &i);

    if (!b)
        return;
    b->e[i].look = look;
    i = (u16)(look == 0 && (b->e[i].key & (TYPE | CE_CODE)) == 0);
    mem_unlock(h);
    if (i)
        remove_cell(s, row, col);
}

void ca_st_code(CaStore *s, u16 row, u16 col, const u8 *code)
{
    MemH h;
    u16 i;
    CaBlk *b = find(s, row, col, &h, &i);
    u8 *var;

    if (!b)
        return;
    if (b->e[i].key & CE_CODE) {
        var = (u8 *)b + b->e[i].var;
        memcpy(var + VAR, code, CA_CLEN(var));
    }
    mem_unlock(h);
}

u8 ca_st_kind(CaStore *s, u16 row, u16 col)
{
    MemH h;
    u16 i;
    const CaBlk *b = find(s, row, col, &h, &i);
    u8 kind = 0;

    if (!b)
        return 0;
    if (b->e[i].key & CE_FORMULA)
        kind = CA_KIND((const u8 *)b + b->e[i].var);
    mem_unlock(h);
    return kind;
}

void ca_st_kind_set(CaStore *s, u16 row, u16 col, u8 kind)
{
    MemH h;
    u16 i;
    CaBlk *b = find(s, row, col, &h, &i);
    u8 *var;

    if (!b)
        return;
    if (b->e[i].key & CE_FORMULA) {
        var = (u8 *)b + b->e[i].var;
        var[0] = (u8)((var[0] & 3) | kind << 2);
    }
    mem_unlock(h);
}

int ca_st_other(CaStore *s, const FmRange *r, FmCell *at, u16 *look, u8 *kind,
                u16 *work)
{
    const u32 end = KEY(r->r1, r->c1);
    u32 key = KEY(at->row, at->col), k;
    const CaDir *d;
    const CaBlk *b;
    const CaEnt *e;
    MemH h;
    u16 di, i, col;
    u8 kd;
    int more;

    if (s->n == 0 || *work == 0)
        return 0;
    d = mem_lock(s->dir);
    di = block_of(s, d, key);
    mem_unlock(s->dir);
    for (;;) {
        d = mem_lock(s->dir);
        more = di < s->n && d[di].first <= end;
        h = more ? d[di].h : 0;
        mem_unlock(s->dir);
        if (!more)
            return 0;
        b = mem_lock(h);
        for (i = entry_of(b, 0, key); i < b->n; i++) {
            e = &b->e[i];
            k = e->key;
            if (k > (end | 255) || --*work == 0) {
                mem_unlock(h);
                return 0;
            }
            col = COL(k);
            if (col < r->c0 || col > r->c1) {
                key = KEY(col < r->c0 ? ROW(k) : ROW(k) + 1U, r->c0);
                i = (u16)(entry_of(b, i, key) - 1);
                continue;               /* the loop goes on to it */
            }
            if (k & CE_FORMULA)
                kd = CA_KIND((const u8 *)b + e->var);
            else if (((u8)k & TYPE) == FMV_INT || ((u8)k & TYPE) == FMV_NUM)
                kd = 1;
            else
                continue;
            if (e->look == *look && kd == *kind)
                continue;
            *look = e->look;
            *kind = kd;
            at->sheet = r->sheet;
            at->row = ROW(k);
            at->col = (u8)col;
            mem_unlock(h);
            return 1;
        }
        mem_unlock(h);
        di++;
    }
}

/* ---- going through a range ---- */

static int next(CaStore *s, const FmRange *r, FmCell *at, int what, u8 *flags,
                FmVal *v)
{
    u32 key, k, want = 0, end;
    u16 row = at->row, col = at->col, i, di;
    const u8 mask = (u8)(r->c0 > 0 || r->c1 < FM_COLS - 1 ? 0
                         : what == CA_FORMULAS ? CE_CODE
                         : what == CA_STALE ? CE_STALE : 0);
    const CaDir *d;
    const CaBlk *b;
    const CaEnt *e;
    MemH h;

    if (row < r->r0) {
        row = r->r0;
        col = r->c0;
    }
    if (col < r->c0) {
        col = r->c0;
    } else if (col > r->c1) {
        col = r->c0;
        row++;
    }
    if (row > r->r1 || s->n == 0)
        return 0;
    key = KEY(row, col);
    h = NOTED(s, key) ? s->h : block_for(s, key);
    for (;;) {
        b = mem_lock(h);
        i = entry_near(s, b, key);
        for (e = &b->e[i]; i < b->n; e++, i++) {
            k = e->key;
            if (mask && !((u8)k & mask))
                continue;               /* any column: only the flags count */
            if (k < key)
                continue;
            row = ROW(k);
            if (row > r->r1) {
                mem_unlock(h);
                return 0;
            }
            col = COL(k);
            if (col < r->c0 || col > r->c1) {
                key = KEY(col < r->c0 ? row : row + 1U, r->c0);
                s->hit = i;
                i = (u16)(entry_near(s, b, key) - 1);
                e = &b->e[i];           /* the loop goes on to it */
                continue;
            }
            if (what == CA_STALE ? (k & CE_STATE) == CE_STALE
                : what == CA_ANY || (k & CE_CODE) ||
                  (what == CA_FILLED && (k & TYPE) != FMV_EMPTY)) {
                at->sheet = r->sheet;
                at->row = row;
                at->col = (u8)col;
                *flags = FLAGS(k);
                if (v)
                    get_value(b, e, v);
                mem_unlock(h);
                if (i > s->hit)
                    s->step = (u16)(i - s->hit);
                s->hit = i;
                return 1;
            }
        }
        mem_unlock(h);
        /* the next block that has one of the columns */
        end = KEY(r->r1, r->c1);
        d = mem_lock(s->dir);
        for (di = (u16)(s->last + 1); di < s->n && d[di].first <= end; di++) {
            if (want == 0) {
                if (r->c1 - r->c0 >= 31)
                    want = 0xFFFFFFFFUL;
                else
                    for (i = r->c0; i <= r->c1; i++)
                        want |= BIT(i);
            }
            if (d[di].cols & want)
                break;
        }
        if (di >= s->n || d[di].first > end) {
            mem_unlock(s->dir);
            return 0;
        }
        h = note(s, d, di);
        mem_unlock(s->dir);
        s->hit = 0;
    }
}

/* Recalculating asks for the next stale cell just after it has stored the one
 * before: then it is mostly in the same block, not far behind it. */
static int next_stale(CaStore *s, const FmRange *r, FmCell *at, u8 *flags)
{
    const u32 key = KEY(at->row, at->col);
    const CaBlk *b;
    const CaEnt *e;
    u32 k;
    u16 i = s->hit;
    int found = 0;

    if (!NOTED(s, key) || at->row < r->r0)
        return 0;
    b = mem_lock(s->h);
    if (i < b->n && b->e[i].key < key) {
        e = &b->e[i];
        do {
            e++;
            i++;
        } while (i < b->n &&
                 (((u8)e->key & CE_STATE) != CE_STALE || e->key < key));
        k = i < b->n ? e->key : 0xFFFFFFFFUL;
        if (ROW(k) <= r->r1 && COL(k) >= r->c0 && COL(k) <= r->c1) {
            at->sheet = r->sheet;
            at->row = ROW(k);
            at->col = (u8)COL(k);
            *flags = FLAGS(k);
            s->hit = i;
            found = 1;
        }
    }
    mem_unlock(s->h);
    return found;
}

int ca_st_next(CaStore *s, const FmRange *r, FmCell *at, int what, u8 *flags)
{
    if (what == CA_STALE && next_stale(s, r, at, flags))
        return 1;
    return next(s, r, at, what, flags, NULL);
}

int ca_st_fetch(CaStore *s, const FmRange *r, FmCell *at, FmVal *v)
{
    u8 flags;

    if (!next(s, r, at, CA_FILLED, &flags, v))
        return FM_END;
    return (flags & CE_STATE) >> CE_STATE_AT;
}

u16 ca_st_mark(CaStore *s, const FmRange *r)
{
    FmCell at;
    CaDir *d;
    CaBlk *b;
    MemH h;
    u32 key, end = KEY(r->r1, r->c1), k;
    u16 di, i, n = 0;

    at.row = r->r0;
    at.col = r->c0;
    if (s->n == 0)
        return 0;
    d = mem_lock(s->dir);
    key = KEY(at.row, at.col);
    for (di = block_of(s, d, key); di < s->n && d[di].first <= end; di++) {
        h = d[di].h;
        b = mem_lock(h);
        for (i = entry_of(b, 0, key); i < b->n; i++) {
            k = b->e[i].key;
            if (k > (end | 255))
                break;
            if (COL(k) < r->c0 || COL(k) > r->c1)
                continue;
            if ((k & CE_CODE) && !(k & CE_STATE)) {
                b->e[i].key = k | CE_STALE;
                n++;
            }
        }
        mem_unlock(h);
    }
    mem_unlock(s->dir);
    return n;
}

int ca_st_used(CaStore *s, int what, FmRange *r)
{
    const CaDir *d;
    const CaBlk *b;
    const CaEnt *e;
    u32 k, first = 0, last = 0;
    u16 di, i, col, c0 = FM_COLS, c1 = 0;
    MemH h;

    for (di = 0; di < s->n; di++) {
        d = mem_lock(s->dir);
        h = d[di].h;
        mem_unlock(s->dir);
        b = mem_lock(h);
        for (e = b->e, i = b->n; i > 0; i--, e++) {
            k = e->key;
            if (!(what == CA_ANY || ((u8)k & CE_CODE) ||
                  (what == CA_FILLED && ((u8)k & TYPE) != FMV_EMPTY)))
                continue;
            if (c0 == FM_COLS)
                first = k;
            last = k;
            col = COL(k);
            c0 = GUS_MIN(c0, col);
            c1 = GUS_MAX(c1, col);
        }
        mem_unlock(h);
    }
    if (c0 == FM_COLS)
        return 0;
    r->r0 = ROW(first);
    r->r1 = ROW(last);
    r->c0 = (u8)c0;
    r->c1 = (u8)c1;
    return 1;
}

u16 ca_st_last_row(CaStore *s)
{
    const CaDir *d;
    const CaBlk *b;
    MemH h;
    u16 row = 0;

    if (s->n == 0)
        return 0;
    d = mem_lock(s->dir);
    h = d[s->n - 1U].h;
    mem_unlock(s->dir);
    b = mem_lock(h);
    if (b->n)
        row = ROW(b->e[b->n - 1U].key);
    mem_unlock(h);
    return row;
}

/* ---- rows and columns ---- */

void ca_st_shift(CaStore *s, int cols, u16 at, i16 n)
{
    u16 di, i;
    u32 k, set, add = (u32)(i32)n << (cols ? 8 : 16);
    CaDir *d;
    CaBlk *b;
    MemH h;

    if (s->n == 0)
        return;
    forget(s);
    d = mem_lock(s->dir);
    for (di = 0; di < s->n; di++) {
        if (!cols && di + 1U < s->n && ROW(d[di + 1].first) < at)
            continue;
        h = d[di].h;
        b = mem_lock(h);
        set = 0;
        for (i = 0; i < b->n; i++) {
            k = b->e[i].key;
            if ((cols ? COL(k) : ROW(k)) >= at)
                k = b->e[i].key = k + add;
            set |= BIT(COL(k));
        }
        d[di].cols = set;
        d[di].first = b->e[0].key & ~(u32)255;
        mem_unlock(h);
    }
    mem_unlock(s->dir);
}

/* An entry of a sheet, whose block is locked while it is looked at. */
typedef struct Spot {
    u16 di, i;                  /* block and entry */
} Spot;

typedef struct Look {
    CaStore *s;
    MemH h;                     /* 0: none */
    const CaBlk *b;
    Spot at;
    u16 last;                   /* the last block to look at */
} Look;

static void look_end(Look *l)
{
    if (l->h)
        mem_unlock(l->h);
    l->h = 0;
}

/* The entry at l->at, or the first one of the next block if that is past the
 * end. NULL: there is none. */
static const CaEnt *look(Look *l)
{
    const CaDir *d;

    for (;;) {
        if (l->h) {
            if (l->at.i < l->b->n)
                return &l->b->e[l->at.i];
            look_end(l);
            l->at.di++;
            l->at.i = 0;
        }
        if (l->at.di > l->last)
            return NULL;
        d = mem_lock(l->s->dir);
        l->h = d[l->at.di].h;
        mem_unlock(l->s->dir);
        l->b = mem_lock(l->h);
    }
}

static void look_at(Look *l, const Spot *at)
{
    if (l->h && l->at.di != at->di)
        look_end(l);
    l->at = *at;
}

/* Copies the cells c0..c1 of a row, which begins where l is, as row `to`. */
static int copy_part(Look *l, CaAdd *a, u16 row, u16 c0, u16 c1, u16 to)
{
    const CaEnt *e;
    CaCell c;
    int rc = GE_OK;

    while (rc == GE_OK && (e = look(l)) != NULL && ROW(e->key) == row &&
           COL(e->key) <= c1) {
        if (COL(e->key) >= c0) {
            cell_there(l->b, e, &c);
            rc = ca_add(a, to, COL(e->key), &c);
        }
        l->at.i++;
    }
    return rc;
}

/* The cells of the blocks first..last into t, the rows of r in their new
 * order. from: room for the place where each of the n rows begins. Shows how
 * far it is, if the command has begun to show progress: then the window may be
 * painted, from the cells as they were, so nothing is locked meanwhile. */
static int permuted(CaStore *s, CaStore *t, const FmRange *r, const u16 *perm,
                    u16 n, Spot *from, u16 first, u16 last)
{
    Look l;
    Spot own;                   /* one block is locked at a time */
    const CaEnt *e;
    CaAdd a;
    CaCell c;
    u16 i = 0, row;
    int rc = GE_OK;

    memset(&l, 0, sizeof l);
    l.s = s;
    l.last = last;
    l.at.di = first;
    own = l.at;
    while (i < n) {                     /* where the rows begin */
        e = look(&l);
        row = (u16)(r->r0 + i);
        if (e == NULL || ROW(e->key) >= row)
            from[i++] = l.at;
        else
            l.at.i++;
    }
    look_at(&l, &own);
    ca_add_begin(&a, t);
    while (rc == GE_OK && (e = look(&l)) != NULL && ROW(e->key) < r->r0) {
        cell_there(l.b, e, &c);
        rc = ca_add(&a, ROW(e->key), COL(e->key), &c);
        l.at.i++;
    }
    for (i = 0; i < n && rc == GE_OK; i++) {
        row = (u16)(r->r0 + i);
        if (i % 32 == 31) {
            own = l.at;
            look_end(&l);
            ca_add_end(&a);
            (void)tui_progress_update((u16)((u32)i * 1000 / n));
            ca_add_begin(&a, t);
            l.at = own;
        }
        if (r->c0 > 0)
            rc = copy_part(&l, &a, row, 0, (u16)(r->c0 - 1), row);
        own = l.at;
        look_at(&l, &from[perm[i]]);
        if (rc == GE_OK)
            rc = copy_part(&l, &a, (u16)(r->r0 + perm[i]), r->c0, r->c1,
                           row);
        look_at(&l, &own);
        if (rc == GE_OK)                /* passes over the old ones */
            rc = copy_part(&l, &a, row, r->c1 + 1U, FM_COLS - 1, row);
    }
    while (rc == GE_OK && (e = look(&l)) != NULL) {
        cell_there(l.b, e, &c);
        rc = ca_add(&a, ROW(e->key), COL(e->key), &c);
        l.at.i++;
    }
    ca_add_end(&a);
    look_end(&l);
    return rc;
}

int ca_st_permute(CaStore *s, const FmRange *r, const u16 *perm, u16 n)
{
    CaStore t;
    CaDir *d, *e;
    Spot *from;
    u16 first, last, i, row;
    int rc;

    if (s->n == 0 || n == 0)
        return GE_OK;
    /* the blocks that have cells of these rows */
    d = mem_lock(s->dir);
    first = block_of(s, d, KEY(r->r0, 0));
    last = block_of(s, d, KEY(r->r0 + n - 1U, 255));
    mem_unlock(s->dir);
    from = mem_palloc((u16)(n * sizeof(Spot)));
    if (from == NULL)
        return GE_NOMEM;
    ca_st_init(&t);
    rc = permuted(s, &t, r, perm, n, from, first, last);
    mem_pfree(from);
    /* the old blocks out, the new ones in */
    i = (u16)(last - first + 1);
    if (rc == GE_OK && s->n - i + t.n > s->cap) {
        rc = GE_NOMEM;
        if ((u16)(s->n - i + t.n) <= MEM_BLOCK_MAX / sizeof(CaDir))
            rc = mem_resize(s->dir,
                            (u16)((s->n - i + t.n) * sizeof(CaDir)));
        if (rc == GE_OK)
            s->cap = (u16)(s->n - i + t.n);
    }
    if (rc) {
        ca_st_free(&t);
        return rc;
    }
    d = mem_lock(s->dir);
    for (row = first; row <= last; row++)
        mem_free(d[row].h);
    memmove(d + first + t.n, d + last + 1,
            (u16)((s->n - last - 1) * sizeof(CaDir)));
    if (t.n) {
        e = mem_lock(t.dir);
        memcpy(d + first, e, (u16)(t.n * sizeof(CaDir)));
        mem_unlock(t.dir);
    }
    mem_unlock(s->dir);
    s->n = (u16)(s->n - i + t.n);
    s->last = 0;
    forget(s);
    mem_free(t.dir);
    return GE_OK;
}

/* ---- figures ---- */

u32 ca_st_bytes(const CaStore *s)
{
    return (u32)s->n * CA_BLOCK + (u32)s->cap * sizeof(CaDir);
}

int ca_st_check(CaStore *s)
{
    const CaDir *d;
    const CaBlk *b;
    u32 before = 0, cells = 0, formulas = 0, k;
    u16 di, i, var;
    int bad = 0;

    if (s->n == 0)
        return s->cells || s->formulas ? GE_INTERNAL : GE_OK;
    d = mem_lock(s->dir);
    for (di = 0; di < s->n; di++) {
        b = mem_lock(d[di].h);
        var = 0;
        bad |= b->n == 0 || b->n != d[di].n;
        bad |= HEAD + b->n * sizeof(CaEnt) > b->low;
        bad |= di > 0 && d[di].first <= before;
        for (i = 0; i < b->n; i++) {
            k = b->e[i].key;
            bad |= k < d[di].first || (cells && k <= before);
            bad |= !(d[di].cols & BIT(COL(k)));
            bad |= ROW(k) >= FM_ROWS;
            before = k | 255;
            cells++;
            formulas += (k & CE_CODE) != 0;
            var = (u16)(var + var_size(b, &b->e[i]));
        }
        bad |= b->low + var + b->waste != CA_BLOCK;
        mem_unlock(d[di].h);
    }
    mem_unlock(s->dir);
    bad |= cells != s->cells || formulas != s->formulas;
    return bad ? GE_INTERNAL : GE_OK;
}
