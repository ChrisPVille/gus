/* casort.c -- sorting the rows of a range.
 *
 * The first key of every row is taken out of the sheet beforehand (12 bytes),
 * and only rows alike in it look at their cells again: finding a cell for
 * each comparison would take most of the time. A merge sort, so that rows
 * alike in all keys keep their order. */
#include "ca_int.h"
#include "ca_ui.h"
#include "ca_rule.h"

#define ROWS_MAX 4000U          /* fit into one operation */
#define PER_BLOCK 2048U

typedef struct Key {
    u32 hi, lo;                 /* the number, or the beginning of the text */
    u8 rank;                    /* RK_* */
    u8 more;                    /* the text goes on */
} Key;

enum { RK_NUM, RK_TEXT, RK_BOOL, RK_ERROR, RK_EMPTY };

typedef struct Sorter {
    CaSheet *s;
    const FmRange *r;
    const CaSort *how;
    Key *key[(ROWS_MAX + PER_BLOCK - 1) / PER_BLOCK];
} Sorter;

static Sorter so;

static void read_key(u16 row, u16 col, Key *k, char *text)
{
    CaCell c;
    FmNum n;
    u16 i;

    (void)ca_st_value(&so.s->st, row, col, &c);
    memset(k, 0, sizeof *k);
    switch (c.v.type) {
    case FMV_INT:
    case FMV_NUM:
        k->rank = RK_NUM;
        n = c.v.u.n;
        if (c.v.type == FMV_INT)
            fm_from_i32(&n, c.v.u.i);
        k->hi = n.hi;
        k->lo = n.lo;
        break;
    case FMV_TEXT:
        k->rank = RK_TEXT;
        k->more = c.v.len > 8;
        for (i = 0; i < c.v.len; i++)
            text[i] = (char)gus_tolower((u8)c.v.u.t[i]);
        text[i] = 0;
        for (i = 0; i < 8; i++)
            if (i < 4)
                k->hi = k->hi << 8 | (u8)(i < c.v.len ? text[i] : 0);
            else
                k->lo = k->lo << 8 | (u8)(i < c.v.len ? text[i] : 0);
        break;
    case FMV_BOOL:
        k->rank = RK_BOOL;
        k->hi = c.v.err;
        break;
    case FMV_ERR:
        k->rank = RK_ERROR;
        k->hi = c.v.err;
        break;
    default:
        k->rank = RK_EMPTY;
    }
}

/* Negative, 0, positive; empty cells are last in either direction. */
static int cmp_keys(const Key *a, const Key *b, int down)
{
    FmNum x, y;
    int d;

    if (a->rank != b->rank) {
        d = a->rank < b->rank ? -1 : 1;
        return down && a->rank != RK_EMPTY && b->rank != RK_EMPTY ? -d : d;
    }
    if (a->rank == RK_NUM) {
        x.hi = a->hi;
        x.lo = a->lo;
        y.hi = b->hi;
        y.lo = b->lo;
        d = fm_cmp(&x, &y);
    } else {
        d = a->hi != b->hi ? (a->hi < b->hi ? -1 : 1)
            : a->lo != b->lo ? (a->lo < b->lo ? -1 : 1) : 0;
    }
    return down ? -d : d;
}

static int cmp_rows(u16 a, u16 b)
{
    char *const ta = ca_room->sort_a, *const tb = ca_room->sort_b;
    const Key *ka = &so.key[a / PER_BLOCK][a % PER_BLOCK];
    const Key *kb = &so.key[b / PER_BLOCK][b % PER_BLOCK];
    Key x, y;
    int i, d = cmp_keys(ka, kb, so.how->down[0]);

    if (d || (so.how->keys == 1 && !(ka->more && kb->more)))
        return d;
    for (i = ka->more && kb->more ? 0 : 1; i < so.how->keys; i++) {
        read_key((u16)(so.r->r0 + a), so.how->key[i], &x, ta);
        read_key((u16)(so.r->r0 + b), so.how->key[i], &y, tb);
        d = cmp_keys(&x, &y, so.how->down[i]);
        if (d == 0 && x.rank == RK_TEXT) {
            d = strcmp(ta, tb);
            if (so.how->down[i])
                d = -d;
        }
        if (d)
            return d;
    }
    return 0;
}

/* Returns GE_CANCEL if the user gives up. */
static int merge_sort(u16 *a, u16 *t, u16 n)
{
    u16 w, i, j, k, m, e, at, since = 0;

    for (w = 1; w < n; w = (u16)(w * 2)) {
        for (at = 0; at < n; at = e) {
            m = (u16)GUS_MIN((u32)at + w, n);
            e = (u16)GUS_MIN((u32)at + 2UL * w, n);
            since = (u16)(since + e - at);
            if (since >= 128) {
                since = 0;
                if (tui_progress_update(250) != GE_OK)
                    return GE_CANCEL;
            }
            i = at;
            j = m;
            /* often in order already */
            if (j < e && cmp_rows(a[m - 1], a[m]) <= 0) {
                memcpy(t + at, a + at, (u16)((e - at) * sizeof *a));
                continue;
            }
            for (k = at; k < e; k++)
                t[k] = j >= e || (i < m && cmp_rows(a[i], a[j]) <= 0)
                       ? a[i++] : a[j++];
        }
        memcpy(a, t, (u16)(n * sizeof *a));
    }
    return GE_OK;
}

/* GE_FORMAT if a formula would have to refer to rows above or below the
 * sheet, or GE_CANCEL. */
static int leaves_sheet(const FmRange *r, const u16 *perm, u16 *to, u16 n)
{
    u8 *const buf = ca_room->sort_code;
    FmRange all = *r;
    FmCell at, from;
    u16 i, len;
    u8 flags;

    for (i = 0; i < n; i++)             /* where each row goes */
        to[perm[i]] = i;
    all.c0 = 0;                         /* passes over the rest faster */
    all.c1 = FM_COLS - 1;
    memset(&from, 0, sizeof from);
    for (i = 1; ca_st_next(&so.s->st, &all, &from, CA_FORMULAS, &flags);
         i++) {
        if (i % 64 == 0 && tui_progress_update(500) != GE_OK)
            return GE_CANCEL;
        if ((flags & CE_FORMULA) && from.col >= r->c0 && from.col <= r->c1) {
            at = from;
            at.row = (u16)(r->r0 + to[from.row - r->r0]);
            len = ca_st_formula(&so.s->st, from.row, from.col, buf);
            if (at.row != from.row && fm_code_copy(buf, len, &from, &at) > 0)
                return GE_FORMAT;
        }
        if (from.col < FM_COLS - 1) {
            from.col++;
        } else {
            from.col = 0;
            from.row++;
        }
    }
    return GE_OK;
}

int ca_sort(Doc *doc, const FmRange *range, const CaSort *how)
{
    char *const text = ca_room->sort_text;
    CaBook *b = doc_model(doc);
    FmRange r = *range, used;
    u16 *a = NULL, *t = NULL, i, k, n;
    CaEdit e;
    const CaRule *group = NULL;
    int rc = GE_OK;

    so.s = ca_sheet(b, r.sheet);
    if (so.s == NULL || how->keys == 0)
        return GE_RANGE;
    /* A whole column is as long as what is in it. */
    if (!ca_st_used(&so.s->st, CA_ANY, &used))
        return GE_OK;
    r.r1 = GUS_MIN(r.r1, used.r1);
    if (r.r0 >= r.r1)
        return GE_OK;
    n = (u16)(r.r1 - r.r0 + 1);
    if (n > ROWS_MAX)
        return GE_TOOBIG;
    /* Rows with subtotals would end up anywhere. */
    while ((group = ca_rule_next(b, CR_GROUP, r.sheet, group)) != NULL)
        if (group->r.r0 <= r.r1 && group->r.r1 >= r.r0)
            return GE_EXISTS;
    ca_compile_all(b);
    so.r = &r;
    so.how = how;
    a = mem_palloc((u16)(n * sizeof *a));
    t = mem_palloc((u16)(n * sizeof *t));
    if (a == NULL || t == NULL)
        rc = GE_NOMEM;
    for (i = 0; i < GUS_COUNT(so.key); i++) {
        so.key[i] = NULL;
        if (rc == GE_OK && i * PER_BLOCK < n) {
            k = (u16)GUS_MIN(n - i * PER_BLOCK, PER_BLOCK);
            so.key[i] = mem_palloc((u16)(k * sizeof(Key)));
            if (so.key[i] == NULL)
                rc = GE_NOMEM;
        }
    }
    if (rc == GE_OK) {
        for (i = 0; i < n && rc == GE_OK; i++) {
            if (i % 64 == 63)
                rc = tui_progress_update((u16)((u32)i * 250 / n));
            a[i] = i;
            read_key((u16)(r.r0 + i), how->key[0],
                     &so.key[i / PER_BLOCK][i % PER_BLOCK], text);
        }
        if (rc == GE_OK)
            rc = merge_sort(a, t, n);
        if (rc == GE_OK)
            rc = leaves_sheet(&r, a, t, n);
        for (i = 0; i < n && a[i] == i; i++)
            ;
        if (rc == GE_OK && i < n) {
            ca_begin(&e, doc);
            ca_permute(&e, &r, a, n);
            ca_filter_apply(&e, r.sheet);
            rc = ca_end(&e);
        }
    }
    for (i = 0; i < GUS_COUNT(so.key); i++)
        mem_pfree(so.key[i]);
    mem_pfree(a);
    mem_pfree(t);
    return rc;
}
