/* wrform.c -- formulas in the cells of tables (WR-15): a cell whose text
 * begins with '=' shows what the formula core makes of it. The cells of its
 * table are A1, B1 and so on; ABOVE and LEFT stand for the cells over it,
 * without the header rows, and before it.
 *
 * The values of the last tables asked for are kept. A change of a table lets
 * its old values stand until idle work has made new ones; other changes of
 * the text only move them. */
#include "wr_int.h"
#include "gusform.h"
#include <string.h>

#define TABLES 4                /* kept at a time */
#define MOST_ROWS 4000
#define MOST 800                /* formulas of a table */
#define SHOWN 31                /* characters of a text value */
#define OPS 10                  /* of the core in a slice */

typedef struct Form {           /* a cell with a formula */
    u16 row;
    u8 col;
    u8 state;                   /* FM_* */
    u8 type, err;               /* of the value */
    u8 len;
    union {
        i32 i;
        FmNum n;
        char t[SHOWN + 1];
    } u;
} Form;

typedef struct Tab {            /* values of a table */
    u32 from, to;               /* to = 0: free */
    MemH form;                  /* Form[], by row and column */
    u16 n;
    u16 rows;
    u8 head;
    u8 stale;                   /* the table has changed since */
    u8 used;                    /* when */
} Tab;

struct WrForms {
    const TxDoc *tx;
    Tab tab[TABLES];
    u8 clock;
    /* the table being calculated: */
    Tab now;                    /* to = 0: none */
    MemH rows;                  /* u32[]: where its rows begin */
    FmCalc *calc;
    FmHost host;
    char src[FM_SRC_MAX];       /* the cell read last */
    char ready[FM_SRC_MAX];
};

/* ================= cells ================= */

static u32 row_at(const struct WrForms *f, u16 row)
{
    const u32 at = ((const u32 *)mem_lock(f->rows))[row];

    mem_unlock(f->rows);
    return at;
}

/* Text of a cell without footnotes, fields and what is to be deleted. */
static u16 read_cell(const TxDoc *tx, u32 from, u32 to, char *buf, u16 size)
{
    u16 n, attr, used = 0;

    while (from < to && used < size - 1) {
        n = tx_run(tx->text, from, (u8 *)buf + used,
                   (u16)GUS_MIN(to - from, (u32)(size - 1 - used)), &attr);
        if (n == 0)
            break;
        from += n;
        if (!(attr & (TXA_NOTE | TXA_FIELD | TXA_SUG_DEL)))
            used = (u16)(used + n);
    }
    buf[used] = 0;
    return used;
}

/* Index of the first formula at or behind a cell. */
static u16 first_form(const Tab *t, u16 row, u8 col)
{
    const Form *e = (const Form *)mem_lock(t->form);
    u16 lo = 0, hi = t->n, mid;

    while (lo < hi) {
        mid = (u16)((lo + hi) >> 1);
        if (e[mid].row < row || (e[mid].row == row && e[mid].col < col))
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    mem_unlock(t->form);
    return lo;
}

/* The formula in a cell; 0 if there is none. */
static int find_form(const Tab *t, u16 row, u8 col, Form *out, u16 *at)
{
    *at = t->n > 0 ? first_form(t, row, col) : (u16)0;
    if (*at >= t->n)
        return 0;
    *out = ((const Form *)mem_lock(t->form))[*at];
    mem_unlock(t->form);
    return out->row == row && out->col == col;
}

static void put_form(const Tab *t, u16 at, const Form *in)
{
    ((Form *)mem_lock(t->form))[at] = *in;
    mem_unlock(t->form);
}

/* ================= what the core asks for ================= */

static int get(void *ctx, const FmCell *c, FmVal *v)
{
    struct WrForms *f = (struct WrForms *)ctx;
    const char *fmt;
    u32 from, to;
    Form e;
    u16 at;

    memset(v, 0, sizeof *v);
    if (c->row >= f->now.rows)
        return FM_CLEAN;
    if (find_form(&f->now, c->row, c->col, &e, &at)) {
        v->type = e.type;
        v->err = e.err;
        if (e.type == FMV_TEXT) {
            memcpy(f->src, e.u.t, sizeof e.u.t);
            v->len = e.len;
            v->u.t = f->src;
        } else if (e.type == FMV_NUM) {
            v->u.n = e.u.n;
        } else {
            v->u.i = e.u.i;
        }
        return e.state;
    }
    if (tx_cell_pos(f->tx->text, row_at(f, c->row), c->col, &from, &to)) {
        (void)read_cell(f->tx, from, to, f->src, FM_TEXT_MAX + 1);
        (void)fm_entry(&f->host, f->src, v, &fmt);
    }
    return FM_CLEAN;
}

static int next(void *ctx, const FmRange *r, FmCell *at, FmVal *v)
{
    const struct WrForms *f = (const struct WrForms *)ctx;
    int state;

    for (; at->row <= r->r1 && at->row < f->now.rows; at->row++) {
        for (; at->col <= r->c1 && at->col < TX_COLS * 4; at->col++) {
            state = get(ctx, at, v);
            if (state != FM_CLEAN || v->type != FMV_EMPTY)
                return state;
        }
        at->col = r->c0;
    }
    return FM_END;
}

/* Puts ranges for ABOVE and LEFT, outside of quotes, into the formula in
 * f->src. */
static void make_ready(struct WrForms *f, const FmCell *c)
{
    char with[24], col[4];
    const char *s = f->src;
    char *d = f->ready, *end = f->ready + sizeof f->ready - sizeof with;
    int quoted = 0, word = 0, n;

    while (*s && d < end) {
        n = quoted || word ? 0 : gus_strnicmp(s, "ABOVE", 5) == 0 ? 5
            : gus_strnicmp(s, "LEFT", 4) == 0 ? 4 : 0;
        if (n > 0 && (gus_isalnum((u8)s[n]) || s[n] == '(' || s[n] == '_'))
            n = 0;                      /* another word; LEFT() */
        if (n == 0) {
            quoted ^= *s == '"';
            word = gus_isalnum((u8)*s) || *s == '_' || *s == '$';
            *d++ = *s++;
            continue;
        }
        strcpy(with, "0");
        if (n == 5 && c->row > f->now.head) {
            (void)fm_col_name(c->col, col);
            gus_fmt(with, sizeof with, "%s%u:%s%u", col,
                    (unsigned)f->now.head + 1, col, (unsigned)c->row);
        } else if (n == 4 && c->col > 0) {
            (void)fm_col_name((u16)(c->col - 1), col);
            gus_fmt(with, sizeof with, "A%u:%s%u", (unsigned)c->row + 1, col,
                    (unsigned)c->row + 1);
        }
        strcpy(d, with);
        d += strlen(with);
        s += n;
        word = 1;
    }
    *d = 0;
}

static u16 code(void *ctx, const FmCell *c, u8 *buf)
{
    struct WrForms *f = (struct WrForms *)ctx;
    u32 from, to;
    Form e;
    u16 at, len;

    if (!find_form(&f->now, c->row, c->col, &e, &at) ||
        !tx_cell_pos(f->tx->text, row_at(f, c->row), c->col, &from, &to))
        return 0;
    (void)read_cell(f->tx, from, to, f->src, sizeof f->src);
    make_ready(f, c);
    if (fm_compile(&f->host, c, f->ready, buf, &len, NULL) == GE_OK)
        return len;
    /* What cannot be read is an error to those that use it, too. */
    return fm_compile(&f->host, c, "=NA()", buf, &len, NULL) == GE_OK ? len
                                                                      : (u16)0;
}

static void store(void *ctx, const FmCell *c, const FmVal *v)
{
    struct WrForms *f = (struct WrForms *)ctx;
    Form e;
    u16 at;

    if (!find_form(&f->now, c->row, c->col, &e, &at))
        return;
    e.state = FM_CLEAN;
    e.type = v->type;
    e.err = v->err;
    if (v->type == FMV_TEXT) {
        e.len = (u8)GUS_MIN(v->len, SHOWN);
        memcpy(e.u.t, v->u.t, e.len);
        e.u.t[e.len] = 0;
    } else if (v->type == FMV_NUM) {
        e.u.n = v->u.n;
    } else {
        e.u.i = v->type == FMV_INT ? v->u.i : 0;
    }
    put_form(&f->now, at, &e);
}

static void state(void *ctx, const FmCell *c, int s)
{
    struct WrForms *f = (struct WrForms *)ctx;
    Form e;
    u16 at;

    if (find_form(&f->now, c->row, c->col, &e, &at)) {
        e.state = (u8)s;
        put_form(&f->now, at, &e);
    }
}

static u16 mark(void *ctx, const FmRange *r)
{
    struct WrForms *f = (struct WrForms *)ctx;
    Form *e;
    u16 i, n = 0;

    if (f->now.n == 0)
        return 0;
    i = first_form(&f->now, r->r0, r->c0);
    e = (Form *)mem_lock(f->now.form);
    for (; i < f->now.n && e[i].row <= r->r1; i++)
        if (e[i].col >= r->c0 && e[i].col <= r->c1 && e[i].state == FM_CLEAN) {
            e[i].state = FM_STALE;
            n++;
        }
    mem_unlock(f->now.form);
    return n;
}

static int stale(void *ctx, const FmRange *r, FmCell *at)
{
    struct WrForms *f = (struct WrForms *)ctx;
    const Form *e;
    u16 i;
    int found = FM_END;

    if (f->now.n == 0)
        return FM_END;
    i = first_form(&f->now, at->row, at->col);
    e = (const Form *)mem_lock(f->now.form);
    for (; i < f->now.n && e[i].row <= r->r1; i++)
        if (e[i].col >= r->c0 && e[i].col <= r->c1 && e[i].state == FM_STALE) {
            at->row = e[i].row;
            at->col = e[i].col;
            found = FM_STALE;
            break;
        }
    mem_unlock(f->now.form);
    return found;
}

/* ================= tables ================= */

static void stop(struct WrForms *f)
{
    if (f->calc != NULL)
        fm_calc_free(f->calc);
    f->calc = NULL;
    mem_free(f->rows);
    mem_free(f->now.form);
    f->rows = 0;
    memset(&f->now, 0, sizeof f->now);
}

static int add_form(Tab *t, u16 row, u8 col)
{
    Form e;

    if (t->n >= MOST)
        return GE_OK;                   /* it shows its text */
    if (t->n % 20 == 0 &&
        (t->n == 0 ? (t->form = mem_alloc(20 * sizeof e)) == 0
         : mem_resize(t->form, (u16)((t->n + 20) * sizeof e)) != GE_OK))
        return GE_NOMEM;
    memset(&e, 0, sizeof e);
    e.row = row;
    e.col = col;
    put_form(t, t->n++, &e);
    return GE_OK;
}

/* Begins with the table that has a place. */
static int start(struct WrForms *f, u32 pos)
{
    TxTable t;
    u32 at, end, cell, stop_at;
    u16 row = 0, col;
    int rc = GE_OK;

    stop(f);
    if (!tx_table_at(f->tx, pos, &t))
        return GE_NOTFOUND;
    f->now.rows = GUS_MIN(t.rows, MOST_ROWS);
    f->now.head = (u8)GUS_MIN((int)t.head, 255);
    f->rows = mem_alloc((u16)(f->now.rows * sizeof(u32)));
    if (f->rows == 0)
        return GE_NOMEM;
    for (at = t.from; at < t.to && row < f->now.rows && rc == GE_OK;
         at = end + 1, row++) {
        end = tx_para_end(f->tx->text, at);
        ((u32 *)mem_lock(f->rows))[row] = at;
        mem_unlock(f->rows);
        for (cell = at, col = 0; cell <= end && rc == GE_OK && col < FM_COLS;
             cell = stop_at + 1, col++) {
            stop_at = tx_cell_end(f->tx->text, cell);
            if (stop_at > cell && tx_char(f->tx->text, cell) == '=')
                rc = add_form(&f->now, row, (u8)col);
        }
    }
    if (rc == GE_OK && f->now.n > 0) {
        f->calc = fm_calc_new(&f->host, NULL);
        if (f->calc == NULL)
            rc = GE_NOMEM;
        else
            fm_calc_all(f->calc, 1);
    }
    f->now.from = t.from;
    f->now.to = t.to;
    if (rc != GE_OK)
        stop(f);
    return rc;
}

/* The values of f->now are kept. */
static void done(struct WrForms *f)
{
    Tab *t = NULL;
    int i;

    for (i = 0; i < TABLES; i++)
        if (f->tab[i].to != 0 && f->tab[i].from < f->now.to &&
            f->tab[i].to > f->now.from) {
            if (t != NULL) {            /* two that are one now */
                mem_free(f->tab[i].form);
                memset(&f->tab[i], 0, sizeof f->tab[i]);
            } else {
                t = &f->tab[i];
            }
        }
    if (t == NULL)
        for (t = f->tab, i = 1; i < TABLES; i++)
            if (f->tab[i].to == 0 ||
                (t->to != 0 && (u8)(f->clock - f->tab[i].used) >
                               (u8)(f->clock - t->used)))
                t = &f->tab[i];
    mem_free(t->form);
    *t = f->now;
    t->used = ++f->clock;
    f->now.form = 0;
    stop(f);
}

u8 wr_without_math;

struct WrForms *wr_forms_new(const TxDoc *tx)
{
    struct WrForms *f = (struct WrForms *)mem_pcalloc(sizeof *f);
    u32 t = os_time();
    FmNum day, secs;

    if (f == NULL)
        return NULL;
    f->tx = tx;
    if (wr_without_math)
        return f;
    f->host.ctx = f;
    f->host.get = get;
    f->host.next = next;
    f->host.code = code;
    f->host.store = store;
    f->host.state = state;
    f->host.mark = mark;
    f->host.stale = stale;
    t += (u32)os_tz_offset(t);
    fm_from_i32(&day, 86400L);
    fm_from_i32(&secs, (i32)(t % 86400UL));
    (void)fm_div(&secs, &secs, &day);
    fm_from_i32(&day, (i32)(t / 86400UL) + 25569L);     /* 1970-01-01 */
    (void)fm_add(&f->host.now, &day, &secs);
    f->host.seed = t;
    return f;
}

void wr_forms_free(struct WrForms *f)
{
    int i;

    if (f == NULL)
        return;
    stop(f);
    for (i = 0; i < TABLES; i++)
        mem_free(f->tab[i].form);
    mem_pfree(f);
}

void wr_forms_op(struct WrForms *f, const u8 *op, u16 n)
{
    u32 a, b, old;
    i32 delta;
    Tab *t;
    int i;

    if (f == NULL || !tx_op_span(op, n, &a, &b, &delta))
        return;
    stop(f);
    old = b - (u32)delta;               /* where the change ended before */
    for (i = 0, t = f->tab; i < TABLES; i++, t++) {
        if (t->to == 0 || a >= t->to)
            continue;
        if (old <= t->from && !(a == t->from && old == a)) {
            t->from += (u32)delta;
            t->to += (u32)delta;
        } else if (a >= t->from && old < t->to) {
            t->to += (u32)delta;
            t->stale = 1;
        } else {
            mem_free(t->form);
            memset(t, 0, sizeof *t);
        }
    }
}

/* ================= showing ================= */

static Tab *kept(struct WrForms *f, u32 pos)
{
    int i;

    for (i = 0; i < TABLES; i++)
        if (pos >= f->tab[i].from && pos < f->tab[i].to)
            return &f->tab[i];
    return NULL;
}

/* The format of a result: as the number nearest over it, or before it, is
 * written. */
static const char *format_of(struct WrForms *f, const Tab *t, u32 row_pos, u16 row,
                             u8 col, char *own)
{
    const TxStore *s = f->tx->text;
    const char *fmt, *p;
    const u32 at = row_pos;
    FmVal v;
    u32 from, to;
    int k, n;

    for (k = 0; k < 8 + (int)col; k++) {
        if (k < 8) {                    /* over it */
            if (row_pos <= t->from || row <= t->head)
                continue;
            row--;
            row_pos = tx_para_start(s, row_pos - 1);
            n = tx_cell_pos(s, row_pos, col, &from, &to);
        } else {                        /* before it: from its row again */
            n = tx_cell_pos(s, at, (u16)(col - 1 - (k - 8)), &from, &to);
        }
        if (!n)
            continue;
        (void)read_cell(f->tx, from, to, f->src, 60);
        if (fm_entry(&f->host, f->src, &v, &fmt) != FM_ENT_VALUE)
            continue;
        if (fmt != NULL)
            return fmt;
        p = strchr(f->src, '.');
        for (n = 0; p != NULL && gus_isdigit((u8)p[n + 1]); n++)
            ;
        if (n == 0)
            continue;
        strcpy(own, "0.");
        n = GUS_MIN(n, 6);
        memset(own + 2, '0', (u16)n);
        own[n + 2] = 0;
        return own;
    }
    return "";
}

int wr_forms_value(struct WrForms *f, u32 pos, int wait, char *buf, u16 size)
{
    const TxStore *s = f->tx->text;
    const u32 row_pos = tx_para_start(s, pos);
    Tab *t = kept(f, pos);
    char own[12];
    FmVal v;
    Form e;
    u16 row, col, at;
    u8 align;

    buf[0] = 0;
    if (wr_without_math)
        return 0;
    if (t == NULL || (wait && t->stale)) {
        if (start(f, pos) != GE_OK)
            return 0;
        while (f->calc != NULL && fm_calc_step(f->calc, 500) > 0)
            ;
        done(f);
        t = kept(f, pos);
        if (t == NULL)
            return 0;
    }
    t->used = ++f->clock;
    row = (u16)(tx_para_index(s, row_pos) - tx_para_index(s, t->from));
    (void)tx_cell_at(s, pos, &col);
    if (!find_form(t, row, (u8)col, &e, &at))
        return 0;
    memset(&v, 0, sizeof v);
    v.type = e.type;
    v.err = e.err;
    if (e.state != FM_CLEAN) {          /* no memory for it */
        v.type = FMV_ERR;
        v.err = FME_NUM;
    } else if (e.type == FMV_TEXT) {
        v.len = e.len;
        v.u.t = e.u.t;
    } else if (e.type == FMV_NUM) {
        v.u.n = e.u.n;
    } else {
        v.u.i = e.u.i;
    }
    if (e.type == FMV_INT || e.type == FMV_NUM)
        (void)fm_format(&v, format_of(f, t, row_pos, row, e.col, own), 0, buf,
                        size, &align);
    else
        (void)fm_format(&v, "", 0, buf, size, &align);
    return 1;
}

int wr_forms_slice(struct WrForms *f, u32 *from, u32 *to)
{
    int i, rc;

    if (f->now.to == 0) {
        for (i = 0; i < TABLES; i++)
            if (f->tab[i].to != 0 && f->tab[i].stale)
                break;
        if (i == TABLES)
            return 0;
        f->tab[i].stale = 0;            /* without memory it stays so */
        *from = f->tab[i].from;
        *to = f->tab[i].to;
        rc = start(f, *from);
        if (rc == GE_NOTFOUND) {        /* it does not begin there now */
            mem_free(f->tab[i].form);
            memset(&f->tab[i], 0, sizeof f->tab[i]);
            return 2;
        }
        if (rc != GE_OK)
            return 0;
    }
    if (f->calc != NULL && fm_calc_step(f->calc, OPS) > 0)
        return 1;
    *from = f->now.from;
    *to = f->now.to;
    i = f->now.n > 0 ? 2 : 1;
    done(f);
    return i;
}

int wr_forms_replace(TxDoc *tx)
{
    struct WrForms *f = NULL;
    char text[64];
    u8 op[160];
    u32 pos, at, end, to;
    u16 n;
    int rc = GE_OK;

    if (wr_without_math)
        return GE_OK;
    /* From the end on: what has been done does not move the rest, and the
     * formulas over it have their values. */
    for (pos = tx_len(tx->text); pos > 0 && rc == GE_OK; pos = at) {
        at = tx_para_start(tx->text, pos - 1);
        if (!tx_is_row(tx_para_attr(tx->text, at)))
            continue;
        end = tx_para_end(tx->text, at);
        while (rc == GE_OK && end >= at) {
            u32 cell = tx_cell_at(tx->text, end, &n);

            to = tx_cell_end(tx->text, cell);
            if (to > cell && tx_char(tx->text, cell) == '=') {
                if (f == NULL && (f = wr_forms_new(tx)) == NULL)
                    return GE_NOMEM;
                if (wr_forms_value(f, cell, 0, text, sizeof text) &&
                    to - cell < TX_OP_SPAN) {
                    n = tx_op_add_retain(op, 0, sizeof op, cell);
                    n = tx_op_add_delete(op, n, sizeof op, to - cell);
                    if (text[0])
                        n = tx_op_add_insert(op, n, sizeof op,
                                             (const u8 *)text,
                                             (u16)strlen(text), 0);
                    rc = tx_op_apply(tx, op, n);
                    wr_forms_op(f, op, n);
                }
            }
            if (cell == at)
                break;
            end = cell - 1;
        }
    }
    wr_forms_free(f);
    return rc;
}

void wr_cell_value(void *ctx, EdView *v, u32 from, u32 to, char *buf, u16 size)
{
    WrDoc *d = ((WrWin *)ctx)->d;

    (void)v;
    if (d->forms == NULL)
        d->forms = wr_forms_new(d->tx);
    if (d->forms == NULL || !wr_forms_value(d->forms, from, 0, buf, size))
        (void)read_cell(d->tx, from, to, buf, size);
}
