/* caxtab.c -- crosstabs (CA-23): a list is counted or summed by the values of
 * one column down and of another one across.
 *
 * Each row of the list gets the number of its line in the result (and of its
 * column); then the lines are made one after the other, so that only one line
 * of sums is in memory whatever the size of the result. */
#include "ca_int.h"
#include "ca_more.h"
#include "ca_rule.h"
#include "gustui.h"
#include "gusres.h"

#define LINES 4000              /* of a result */
#define COLUMNS 250

/* What has come together in a cell of the result. */
typedef struct Acc {
    FmNum n;
    u16 count;                  /* numbers; XF_COUNT: cells with something */
    u8 err;                     /* the first error value */
} Acc;

/* The different values of a column, in order: rows of the list that have them. */
typedef struct Keys {
    u16 *row;
    u16 n, max;
    u8 col;
} Keys;

typedef struct Work {
    CaBook *b;
    CaStore *st;
    CaCross *x;
    Keys down, across;
    u16 *line;                  /* of each row of the list */
    u16 *order;                 /* the rows by line */
    u8 *place;                  /* and column */
    u16 rows;                   /* of the list, without its titles */
    Acc *acc, *sums;            /* of a line; of the columns */
    u16 cols;                   /* of results, without the last one */
    char text[FM_TEXT_MAX + 1];
    int (*tick)(u16 permille);
    u8 ticks;
} Work;

/* ================= the values of a column ================= */

/* Numbers, then texts, booleans, errors, and what is empty. */
static int rank(const FmVal *v)
{
    return v->type == FMV_INT || v->type == FMV_NUM ? 0
        : v->type == FMV_TEXT ? (v->len ? 1 : 4)
        : v->type == FMV_BOOL ? 2 : v->type == FMV_ERR ? 3 : 4;
}

/* v has its text in w->text. */
static int compare(Work *w, const FmVal *v, u16 row, u8 col)
{
    CaCell c;
    FmNum a, b;
    int d;

    (void)ca_st_value(w->st, row, col, &c);
    d = rank(v) - rank(&c.v);
    if (d != 0 || rank(v) == 4)
        return d;
    if (v->type == FMV_TEXT) {
        d = gus_strnicmp(v->u.t, c.v.u.t, GUS_MIN(v->len, c.v.len));
        return d != 0 ? d : (int)v->len - (int)c.v.len;
    }
    if (v->type == FMV_BOOL || v->type == FMV_ERR)
        return (int)v->err - (int)c.v.err;
    fm_val_num(v, &a);
    fm_val_num(&c.v, &b);
    return fm_cmp15(&a, &b);
}

/* The number of the value of a cell; put in if it is new. Negative: GE_*. */
static int find_key(Work *w, Keys *k, u16 row, int add)
{
    CaCell c;
    u16 lo = 0, hi = k->n, mid;
    int d;

    (void)ca_st_value(w->st, row, k->col, &c);
    if (c.v.type == FMV_TEXT) {
        memcpy(w->text, c.v.u.t, c.v.len);
        c.v.u.t = w->text;
    }
    while (lo < hi) {
        mid = (u16)((lo + hi) / 2);
        d = compare(w, &c.v, k->row[mid], k->col);
        if (d == 0)
            return (int)mid;
        if (d < 0)
            hi = mid;
        else
            lo = (u16)(mid + 1);
    }
    if (!add)
        return GE_INTERNAL;
    if (k->n == k->max)
        return GE_TOOBIG;
    memmove(k->row + lo + 1, k->row + lo, (k->n - lo) * sizeof k->row[0]);
    k->row[lo] = row;
    k->n++;
    return (int)lo;
}

static int tick(Work *w, u16 permille)
{
    return w->tick != NULL && ++w->ticks % 32 == 0 ? w->tick(permille)
        : GE_OK;
}

static int prepare(Work *w)
{
    const CaCross *x = w->x;
    const u16 first = (u16)(x->list.r0 + 1);
    u16 i, *start;
    int rc, k;

    for (i = 0; i < w->rows; i++) {
        rc = find_key(w, &w->down, (u16)(first + i), 1);
        if (rc >= 0 && !x->no_col)
            rc = find_key(w, &w->across, (u16)(first + i), 1);
        if (rc >= 0)
            rc = tick(w, (u16)((u32)i * 300 / w->rows));
        if (rc < 0)
            return rc;
    }
    start = mem_pcalloc((u16)((w->down.n + 1) * sizeof *start));
    if (start == NULL)
        return GE_NOMEM;
    rc = GE_OK;
    for (i = 0; i < w->rows && rc == GE_OK; i++) {
        k = find_key(w, &w->down, (u16)(first + i), 0);
        w->line[i] = (u16)k;
        start[k + 1]++;
        w->place[i] = (u8)(x->no_col ? 0
                           : find_key(w, &w->across, (u16)(first + i), 0));
        rc = tick(w, (u16)(300 + (u32)i * 300 / w->rows));
    }
    for (i = 1; i <= w->down.n; i++)
        start[i] = (u16)(start[i] + start[i - 1]);
    for (i = 0; i < w->rows; i++)       /* in the order of the list */
        w->order[start[w->line[i]]++] = i;
    mem_pfree(start);
    return rc;
}

/* ================= adding up ================= */

static void take(Acc *a, const FmVal *v, u8 fn)
{
    FmNum n;
    int err = 0;

    if (v->type == FMV_EMPTY || a->err)
        return;
    if (fn == XF_COUNT) {
        a->count++;
        return;
    }
    if (v->type == FMV_ERR) {
        a->err = v->err;
        return;
    }
    if (v->type != FMV_INT && v->type != FMV_NUM)
        return;
    fm_val_num(v, &n);
    if (a->count == 0)
        a->n = n;
    else if (fn == XF_MIN || fn == XF_MAX) {
        if ((fm_cmp(&n, &a->n) < 0) == (fn == XF_MIN))
            a->n = n;
    } else {
        err = fm_add(&a->n, &a->n, &n);
    }
    a->count++;
    a->err = (u8)err;
}

static void result(const Acc *a, u8 fn, FmVal *v)
{
    FmNum n, k;
    int err = a->err;

    memset(v, 0, sizeof *v);
    if (fn == XF_COUNT) {
        v->type = FMV_INT;
        v->u.i = a->count;
        if (a->count == 0)
            v->type = FMV_EMPTY;
        return;
    }
    if (!err && a->count == 0)
        return;                         /* nothing there: empty */
    n = a->n;
    if (!err && fn == XF_AVERAGE) {
        fm_from_i32(&k, a->count);
        err = fm_div(&n, &n, &k);
    }
    if (err) {
        v->type = FMV_ERR;
        v->err = (u8)err;
    } else {
        fm_val_set(v, &n);
    }
}

/* ================= writing ================= */

static u16 bold(CaBook *b, u16 look)
{
    const int k = ca_look_with(b, look, NULL, CL_BOLD, CL_BOLD);

    return (u16)(k < 0 ? look : k);
}

static void put(CaEdit *e, const CaCross *x, u16 down, u16 right,
                const FmVal *v, u16 look)
{
    FmCell at;
    CaCell c;

    memset(&c, 0, sizeof c);
    c.v = *v;
    c.look = look;
    at.sheet = x->to.sheet;
    at.row = (u16)(x->to.row + down);
    at.col = (u8)(x->to.col + right);
    ca_put(e, &at, &c);
}

static void put_text(CaEdit *e, const CaCross *x, u16 down, u16 right,
                     u16 str, u16 look)
{
    char buf[60];
    FmVal v;

    gus_strlcpy(buf, tui_str(str), sizeof buf);
    memset(&v, 0, sizeof v);
    v.type = FMV_TEXT;
    v.u.t = buf;
    v.len = (u16)strlen(buf);
    put(e, x, down, right, &v, look);
}

/* A cell of the list: a title or a key. */
static void put_key(CaEdit *e, Work *w, u16 down, u16 right, u16 row, u8 col)
{
    CaCell c;

    (void)ca_st_value(w->st, row, col, &c);
    c.look = bold(w->b, ca_look_at(w->b->sheet[w->x->list.sheet], col,
                                   c.look));
    if (rank(&c.v) == 4)
        put_text(e, w->x, down, right, STR_CX_BLANK, c.look);
    else
        put(e, w->x, down, right, &c.v, c.look);
}

/* The cells it needs are empty, or those of the last time. */
static int room(CaEdit *e, const CaCross *x, const FmRange *need)
{
    CaSheet *s = ca_sheet(e->b, need->sheet);
    FmCell at;
    u8 flags;

    if (s == NULL)
        return GE_RANGE;
    at.sheet = need->sheet;
    at.row = need->r0;
    at.col = need->c0;
    while (at.row <= need->r1 &&
           ca_st_next(&s->st, need, &at, CA_FILLED, &flags)) {
        if (x->was.sheet != need->sheet || at.row < x->was.r0 ||
            at.row > x->was.r1 || at.col < x->was.c0 || at.col > x->was.c1)
            return GE_EXISTS;
        if (at.col < need->c1) {
            at.col++;
        } else {
            at.col = need->c0;
            at.row++;
        }
    }
    return GE_OK;
}

static int write_all(CaEdit *e, Work *w, const FmRange *need)
{
    CaCross *x = w->x;
    const u16 last = (u16)(w->down.n + 1), first = (u16)(x->list.r0 + 1);
    u16 i, k = 0, look, plain;
    CaCell c;
    FmVal v;
    Acc *a, line;
    int rc = GE_OK;

    if (x->was.sheet != 255)
        ca_clear(e, &x->was, CA_CONTENT | CA_LOOKS_TOO);
    ca_flush(e);
    /* numbers look like the first one of the list */
    (void)ca_st_value(w->st, first, x->val, &c);
    plain = x->fn == XF_COUNT ? 0
        : ca_look_at(w->b->sheet[x->list.sheet], x->val, c.look);
    look = bold(w->b, plain);
    put_key(e, w, 0, 0, x->list.r0, x->row);
    if (x->no_col) {
        put_key(e, w, 0, 1, x->list.r0, x->val);
    } else {
        for (i = 0; i < w->cols; i++)
            put_key(e, w, 0, (u16)(i + 1), w->across.row[i], x->col);
        put_text(e, w->x, 0, (u16)(w->cols + 1), STR_CX_TOTAL, look);
    }
    for (i = 0; i < w->down.n && rc == GE_OK; i++) {
        memset(w->acc, 0, w->cols * sizeof *w->acc);
        memset(&line, 0, sizeof line);
        for (; k < w->rows && w->line[w->order[k]] == i; k++) {
            (void)ca_st_value(w->st, (u16)(first + w->order[k]), x->val, &c);
            a = &w->acc[w->place[w->order[k]]];
            take(a, &c.v, x->fn);
            take(&w->sums[w->place[w->order[k]]], &c.v, x->fn);
            take(&line, &c.v, x->fn);
            take(&w->sums[w->cols], &c.v, x->fn);
        }
        put_key(e, w, (u16)(i + 1), 0, w->down.row[i], x->row);
        for (a = w->acc; a < w->acc + w->cols; a++) {
            result(a, x->fn, &v);
            put(e, x, (u16)(i + 1), (u16)(a - w->acc + 1), &v, plain);
        }
        if (!x->no_col) {
            result(&line, x->fn, &v);
            put(e, x, (u16)(i + 1), (u16)(w->cols + 1), &v, look);
        }
        rc = e->rc != GE_OK ? e->rc
            : tick(w, (u16)(600 + (u32)i * 400 / w->down.n));
    }
    put_text(e, x, last, 0, STR_CX_TOTAL, look);
    for (i = 0; i <= w->cols; i++) {
        if (x->no_col && i == w->cols)
            break;
        result(&w->sums[i], x->fn, &v);
        put(e, x, last, (u16)(i + 1), &v, look);
    }
    x->was = *need;
    if (rc == GE_OK)
        rc = e->rc;
    return rc;
}

int ca_cross_run(CaEdit *e, CaCross *x, int (*say)(u16 permille))
{
    Work *w;
    CaSheet *s = ca_sheet(e->b, x->list.sheet);
    FmRange need, used;
    u32 r1, c1;
    int rc;

    if (e->rc != GE_OK)
        return e->rc;
    /* a whole column has 8,192 rows: only those that are used */
    if (s == NULL || !ca_st_used(&s->st, CA_FILLED, &used) ||
        GUS_MIN(used.r1, x->list.r1) <= x->list.r0)
        return e->rc = GE_RANGE;
    w = mem_pcalloc(sizeof *w);
    if (w == NULL)
        return e->rc = GE_NOMEM;
    w->b = e->b;
    w->st = &s->st;
    w->x = x;
    w->tick = say;
    w->rows = (u16)(GUS_MIN(used.r1, x->list.r1) - x->list.r0);
    w->down.max = GUS_MIN(w->rows, LINES);
    w->across.max = GUS_MIN(w->rows, COLUMNS);
    w->down.col = x->row;
    w->across.col = x->col;
    w->down.row = mem_palloc((u16)(w->down.max * sizeof(u16)));
    w->across.row = mem_palloc((u16)(w->across.max * sizeof(u16)));
    w->line = mem_palloc((u16)(w->rows * sizeof(u16)));
    w->order = mem_palloc((u16)(w->rows * sizeof(u16)));
    w->place = mem_palloc(w->rows);
    rc = w->down.row && w->across.row && w->line && w->order && w->place
        ? prepare(w) : GE_NOMEM;
    if (rc == GE_OK) {
        w->cols = x->no_col ? 1 : w->across.n;
        w->acc = mem_pcalloc((u16)(w->cols * sizeof *w->acc));
        w->sums = mem_pcalloc((u16)((w->cols + 1) * sizeof *w->sums));
        r1 = (u32)x->to.row + w->down.n + 1;
        c1 = (u32)x->to.col + w->cols + !x->no_col;
        if (w->acc == NULL || w->sums == NULL) {
            rc = GE_NOMEM;
        } else if (r1 >= FM_ROWS || c1 >= FM_COLS) {
            rc = GE_TOOBIG;
        } else {
            ca_range_set(&need, x->to.sheet, x->to.row, x->to.col, (u16)r1,
                         (u16)c1);
            rc = room(e, x, &need);
        }
    }
    if (rc == GE_OK)
        rc = write_all(e, w, &need);
    mem_pfree(w->down.row);
    mem_pfree(w->across.row);
    mem_pfree(w->line);
    mem_pfree(w->order);
    mem_pfree(w->place);
    mem_pfree(w->acc);
    mem_pfree(w->sums);
    mem_pfree(w);
    if (e->rc == GE_OK)
        e->rc = rc;
    return rc;
}

/* ================= its definition ================= */

static const char *word_of(u8 fn)
{
    return fn == XF_COUNT ? "count" : fn == XF_AVERAGE ? "average"
        : fn == XF_MIN ? "min" : fn == XF_MAX ? "max" : "sum";
}

void ca_cross_text(const CaBook *b, const CaCross *x, char *buf, u16 size)
{
    char col[4];
    FmRange r;

    *buf = 0;
    ca_tool_range(b, buf, size, "list", &x->list);
    (void)fm_col_name((u16)(x->row - x->list.c0), col);
    ca_tool_word(buf, size, "down", col);
    if (!x->no_col) {
        (void)fm_col_name((u16)(x->col - x->list.c0), col);
        ca_tool_word(buf, size, "across", col);
    }
    (void)fm_col_name((u16)(x->val - x->list.c0), col);
    ca_tool_word(buf, size, "of", col);
    ca_tool_word(buf, size, "func", word_of(x->fn));
    ca_range_set(&r, x->to.sheet, x->to.row, x->to.col, x->to.row, x->to.col);
    ca_tool_range(b, buf, size, "to", &r);
    if (x->was.sheet != 255)
        ca_tool_range(b, buf, size, "was", &x->was);
}

/* A column of the list, counted from its first one: A. */
static int column(const char *text, const char *key, const FmRange *list,
                  u8 *col)
{
    char buf[8];
    u16 n = 0, i;

    if (!ca_word(text, key, buf, sizeof buf))
        return 0;
    for (i = 0; gus_isalpha((u8)buf[i]) && i < 2; i++)
        n = (u16)(n * 26 + gus_toupper((u8)buf[i]) - 'A' + 1);
    if (n == 0 || buf[i] != 0 || list->c0 + n - 1 > list->c1)
        return 0;
    *col = (u8)(list->c0 + n - 1);
    return 1;
}

int ca_cross_parse(const CaBook *b, u8 sheet, const char *text, CaCross *x)
{
    char buf[8];
    FmRange r;

    memset(x, 0, sizeof *x);
    if (ca_tool_get(b, sheet, text, "list", &x->list) != GE_OK ||
        ca_tool_get(b, sheet, text, "to", &r) != GE_OK ||
        !column(text, "down", &x->list, &x->row) ||
        !column(text, "of", &x->list, &x->val))
        return GE_FORMAT;
    x->no_col = (u8)!column(text, "across", &x->list, &x->col);
    x->to.sheet = r.sheet;
    x->to.row = r.r0;
    x->to.col = r.c0;
    if (ca_word(text, "func", buf, sizeof buf))
        for (x->fn = XF_COUNT_OF - 1; x->fn > 0; x->fn--)
            if (strcmp(buf, word_of(x->fn)) == 0)
                break;
    if (ca_tool_get(b, sheet, text, "was", &x->was) != GE_OK)
        x->was.sheet = 255;
    return GE_OK;
}
