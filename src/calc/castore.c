/* castore.c -- the cells of one sheet. See castore.h. */
#include "castore.h"
#include "guscore.h"
#include <string.h>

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

/* The block a key belongs into: the last one that does not begin after it,
 * or the first. */
static u16 block_of(CaStore *s, const CaDir *d, u32 key)
{
    u16 lo = s->last, hi, mid;

    if (lo < s->n && d[lo].first <= key &&
        (lo + 1U == s->n || d[lo + 1].first > key))
        return lo;
    lo = 0;
    hi = s->n;
    while (hi - lo > 1) {
        mid = (u16)((lo + hi) >> 1);
        if (d[mid].first <= key)
            lo = mid;
        else
            hi = mid;
    }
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

/* The same for the whole block; often it is the entry of the last time, the
 * one after it, or as far away as that was from the one before. */
static u16 entry_near(CaStore *s, const CaBlk *b, u32 key)
{
    const CaEnt *e;
    u16 i = s->hit;

    if (i < b->n) {
        e = &b->e[i];
        if (e->key < key) {
            i++;
            if (i == b->n || e[1].key >= key)
                return s->hit = i;
            i = (u16)(i - 1 + s->step);
            if (s->step && i < b->n && b->e[i].key >= key &&
                b->e[i - 1].key < key)
                return i;               /* next() sets hit and step */
        } else if (i == 0 || e[-1].key < key) {
            return i;
        }
    }
    return s->hit = entry_of(b, 0, key);
}

/* Finds a cell. Returns its block, locked as *h, and its number, or NULL. */
static CaBlk *find(CaStore *s, u16 row, u16 col, MemH *h, u16 *at)
{
    u32 key = KEY(row, col);
    CaDir *d;
    CaBlk *b;
    u16 i;

    if (s->n == 0)
        return NULL;
    d = mem_lock(s->dir);
    *h = d[block_of(s, d, key)].h;
    mem_unlock(s->dir);
    b = mem_lock(*h);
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
        memcpy(scratch + FM_SRC_MAX, var + VAR + gus_get16(var), v->len);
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
    if (c->flags & CE_CODE) {
        var = (const u8 *)b + e->var;
        c->clen = gus_get16(var);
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

/* ---- changing blocks ---- */

/* Bytes of an entry's variable part. */
static u16 var_size(const CaBlk *b, const CaEnt *e)
{
    const u8 *var = (const u8 *)b + e->var;

    return (u16)(e->var ? VAR + gus_get16(var) + var[2] : 0);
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
static void set_var(CaBlk *b, CaEnt *e, const u8 *code, u16 clen,
                    const char *text, u16 tlen)
{
    u8 *var;

    e->var = 0;
    if (clen + tlen == 0 && (e->key & TYPE) != FMV_TEXT)
        return;
    b->low = (u16)(b->low - VAR - clen - tlen);
    e->var = b->low;
    var = (u8 *)b + b->low;
    gus_put16(var, clen);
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
    if (key < d[at].first)
        d[at].first = key;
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

        gus_put16(var, clen);
        var[2] = (u8)tlen;
        if (clen)
            memcpy(var + VAR, c->code, clen);
        if (tlen)
            memcpy(var + VAR + clen, c->v.u.t, tlen);
        b->waste = (u16)(b->waste + was - size);
    } else {
        b->waste = (u16)(b->waste + was);
        set_var(b, e, c->code, clen, c->v.u.t, tlen);
    }
    mem_unlock(h);
    return GE_OK;
}

void ca_walk_begin(CaWalk *w, CaStore *s)
{
    memset(w, 0, sizeof *w);
    w->s = s;
}

void ca_walk_end(CaWalk *w)
{
    if (w->h)
        mem_unlock(w->h);
    w->h = 0;
    w->left = 0;
}

int ca_walk(CaWalk *w, u16 *row, u16 *col, CaCell *c)
{
    const CaEnt *e;
    const CaDir *d;
    const u8 *p;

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
    get_value(w->b, e, &c->v);
    c->flags = (u8)(FLAGS(e->key) & ~TYPE);
    c->look = e->look;
    c->clen = 0;
    c->code = NULL;
    if (e->var) {
        p = (const u8 *)w->b + e->var;
        c->clen = gus_get16(p);
        c->code = p + VAR;
    }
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
        set_var(a->b, e, c->code, clen, c->v.u.t, tlen);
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
        set_entry(e, e->key & ~(u32)255,
                  (u8)(FLAGS(e->key) & CE_CODE), v);
        if (was) {
            b->waste = (u16)(b->waste + was - tlen);
            var[2] = (u8)tlen;
            if (tlen)
                memcpy(var + VAR + gus_get16(var), v->u.t, tlen);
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
        memcpy(var + VAR, code, gus_get16(var));
    }
    mem_unlock(h);
}

/* ---- going through a range ---- */

#define NEAR 8                  /* entries looked at before searching */

static int next(CaStore *s, const FmRange *r, FmCell *at, int what, u8 *flags,
                FmVal *v)
{
    u32 key, k, want = 0;
    u16 row = at->row, col = at->col, i, di, near_;
    const CaDir *d;
    const CaBlk *b;
    MemH h;
    int all = r->c1 - r->c0 >= 31;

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
    for (i = r->c0; i <= r->c1 && !all; i++)
        want |= BIT(i);
    key = KEY(row, col);
    d = mem_lock(s->dir);
    for (di = block_of(s, d, key); di < s->n; di++) {
        if (d[di].first > KEY(r->r1, r->c1))
            break;
        if (!all && !(d[di].cols & want))
            continue;
        h = d[di].h;
        b = mem_lock(h);
        i = entry_near(s, b, key);
        near_ = 0;
        while (i < b->n) {
            k = b->e[i].key;
            if (k < key) {
                if (++near_ == NEAR) {
                    i = entry_of(b, i, key);
                    near_ = 0;
                } else {
                    i++;
                }
                continue;
            }
            row = ROW(k);
            col = COL(k);
            if (row > r->r1)
                break;
            if (col < r->c0) {
                key = KEY(row, r->c0);
                continue;
            }
            if (col > r->c1) {
                key = KEY(row + 1U, r->c0);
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
                    get_value(b, &b->e[i], v);
                mem_unlock(h);
                mem_unlock(s->dir);
                s->last = di;
                if (i > s->hit)
                    s->step = (u16)(i - s->hit);
                s->hit = i;
                return 1;
            }
            i++;
        }
        i = i < b->n;                   /* row > r->r1 */
        mem_unlock(h);
        if (i)
            break;
    }
    mem_unlock(s->dir);
    return 0;
}

int ca_st_next(CaStore *s, const FmRange *r, FmCell *at, int what, u8 *flags)
{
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
    FmRange all;
    FmCell at;
    u8 flags;
    u16 last = 0, c0 = FM_COLS, c1 = 0;

    memset(&all, 0, sizeof all);
    all.r1 = FM_ROWS - 1;
    all.c1 = FM_COLS - 1;
    memset(&at, 0, sizeof at);
    while (ca_st_next(s, &all, &at, what, &flags)) {
        if (c1 < c0 && c0 == FM_COLS)
            r->r0 = at.row;
        last = at.row;
        c0 = GUS_MIN(c0, at.col);
        c1 = GUS_MAX(c1, at.col);
        /* on in this row only behind the last column */
        if (at.col == FM_COLS - 1) {
            at.col = 0;
            at.row++;
        } else {
            at.col++;
        }
    }
    if (c0 == FM_COLS)
        return 0;
    r->r1 = last;
    r->c0 = (u8)c0;
    r->c1 = (u8)c1;
    return 1;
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

/* Copies cell row, col of s as row `to` to the end of t. */
static int copy_cell(CaStore *s, CaStore *t, u16 row, u16 col, u16 to)
{
    CaCell c;

    if (!ca_st_read(s, row, col, &c))
        return GE_OK;
    return ca_st_write(t, to, col, &c);
}

int ca_st_permute(CaStore *s, const FmRange *r, const u16 *perm, u16 n)
{
    CaStore t;
    FmRange a;
    FmCell at;
    CaDir *d, *e;
    u16 first, last, i, row, r0, r1, part;
    u8 flags;
    int rc = GE_OK;

    if (s->n == 0 || n == 0)
        return GE_OK;
    /* the blocks that have cells of these rows, and their rows */
    d = mem_lock(s->dir);
    first = block_of(s, d, KEY(r->r0, 0));
    last = block_of(s, d, KEY(r->r0 + n - 1U, 255));
    r0 = GUS_MIN(ROW(d[first].first), r->r0);   /* a row may get its first */
    r1 = (u16)(last + 1U < s->n ? ROW(d[last + 1].first) : FM_ROWS - 1);
    mem_unlock(s->dir);
    ca_st_init(&t);
    memset(&a, 0, sizeof a);
    for (row = r0; row <= r1 && rc == GE_OK; row++) {
        i = (u16)(row - r->r0);
        for (part = 0; part < 3 && rc == GE_OK; part++) {
            a.r0 = a.r1 = row;
            a.c0 = 0;
            a.c1 = FM_COLS - 1;
            if (row >= r->r0 && i < n) {
                if (part == 0) {
                    if (r->c0 == 0)
                        continue;
                    a.c1 = (u8)(r->c0 - 1);
                } else if (part == 1) {
                    a.r0 = a.r1 = (u16)(r->r0 + perm[i]);
                    a.c0 = r->c0;
                    a.c1 = r->c1;
                } else {
                    if (r->c1 == FM_COLS - 1)
                        continue;
                    a.c0 = (u8)(r->c1 + 1);
                }
            } else if (part) {
                break;
            }
            at.row = a.r0;
            at.col = a.c0;
            while (rc == GE_OK && ca_st_next(s, &a, &at, CA_ANY, &flags)) {
                /* only what is in the blocks to be replaced */
                if (s->last >= first && s->last <= last)
                    rc = copy_cell(s, &t, at.row, at.col, row);
                if (at.col == a.c1)
                    break;
                at.col++;
            }
        }
        if (row < r1 && (row + 1U < r->r0 || row + 1U >= r->r0 + n)) {
            /* rows without cells are passed over */
            a.r0 = (u16)(row + 1);
            a.r1 = (u16)(a.r0 < r->r0 ? r->r0 : r1);
            a.c0 = 0;
            a.c1 = FM_COLS - 1;
            at.row = a.r0;
            at.col = 0;
            if (ca_st_next(s, &a, &at, CA_ANY, &flags))
                row = (u16)(at.row - 1);
            else if (a.r0 < r->r0)
                row = (u16)(r->r0 - 1);
            else
                break;
        }
    }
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
