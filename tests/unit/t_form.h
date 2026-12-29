/* t_form.h -- a small workbook for the tests of the formula core: the host
 * that Calc will be, with as little as possible. Two sheets of T_ROWS rows and
 * 16 columns; rows are allocated when something is put into them. */
#ifndef T_FORM_H
#define T_FORM_H

#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusform.h"
#include "gtest.h"

#ifndef T_ROWS
#define T_ROWS 64
#endif
#define T_COLS 16
#define T_SHEETS 2

typedef struct TCell {
    FmVal v;
    char *text;         /* v's, allocated */
    u8 state;
    u16 len;            /* of the code; 0: no formula */
    u8 *code;
} TCell;

static TCell *t_row[T_SHEETS][T_ROWS];
static FmHost t_host;
static FmEval *t_eval;
static long t_gets, t_nexts, t_stores, t_marks;
static int t_nomem;

static TCell *t_cell(u8 sheet, u16 row, u8 col)
{
    if (sheet >= T_SHEETS || row >= T_ROWS || col >= T_COLS ||
        !t_row[sheet][row])
        return NULL;
    return &t_row[sheet][row][col];
}

static int t_get(void *ctx, const FmCell *c, FmVal *v)
{
    TCell *t = t_cell(c->sheet, c->row, c->col);

    (void)ctx;
    t_gets++;
    if (!t) {
        v->type = FMV_EMPTY;
        return FM_CLEAN;
    }
    *v = t->v;
    return t->state;
}

static int t_next(void *ctx, const FmRange *r, FmCell *at, FmVal *v)
{
    TCell *t;
    u16 row = at->row, col = at->col;

    (void)ctx;
    t_nexts++;
    for (; row <= r->r1 && row < T_ROWS; row++, col = r->c0) {
        t = r->sheet < T_SHEETS ? t_row[r->sheet][row] : NULL;
        if (!t)
            continue;
        for (; col <= r->c1 && col < T_COLS; col++)
            if (t[col].v.type != FMV_EMPTY || t[col].len) {
                at->sheet = r->sheet;
                at->row = row;
                at->col = (u8)col;
                *v = t[col].v;
                return t[col].state;
            }
    }
    return FM_END;
}

static const char *const t_sheets[T_SHEETS] = { "Sheet1", "My Data" };

static int t_sheet_find(void *ctx, const char *name, u16 len)
{
    int i;

    (void)ctx;
    for (i = 0; i < T_SHEETS; i++)
        if (strlen(t_sheets[i]) == len &&
            gus_strnicmp(t_sheets[i], name, len) == 0)
            return i;
    return -1;
}

static void t_sheet_name(void *ctx, u8 sheet, char *buf)
{
    (void)ctx;
    strcpy(buf, t_sheets[sheet]);
}

static const char *const t_names[4] = { "tax", "sales", "rate", "label" };

static i32 t_name_find(void *ctx, const char *name, u16 len)
{
    int i;

    (void)ctx;
    for (i = 0; i < 4; i++)
        if (strlen(t_names[i]) == len &&
            gus_strnicmp(t_names[i], name, len) == 0)
            return i;
    return -1;
}

static void t_name_text(void *ctx, u16 id, char *buf)
{
    (void)ctx;
    strcpy(buf, t_names[id]);
}

static int t_name_get(void *ctx, u16 id, FmVal *v, FmRange *r)
{
    (void)ctx;
    memset(r, 0, sizeof *r);
    if (id == 0) {                          /* K1 */
        r->c0 = r->c1 = 10;
        return FM_NAME_RANGE;
    }
    if (id == 1) {                          /* D1:D5 */
        r->c0 = r->c1 = 3;
        r->r1 = 4;
        return FM_NAME_RANGE;
    }
    memset(v, 0, sizeof *v);
    if (id == 2) {
        v->type = FMV_NUM;
        fm_num_parse("0.05", 4, &v->u.n);
    } else {
        v->type = FMV_TEXT;
        v->u.t = "note";
        v->len = 4;
    }
    return FM_NAME_VALUE;
}

static u16 t_code(void *ctx, const FmCell *c, u8 *buf)
{
    TCell *t = t_cell(c->sheet, c->row, c->col);

    (void)ctx;
    if (!t || !t->len)
        return 0;
    memcpy(buf, t->code, t->len);
    return t->len;
}

static void t_set_val(TCell *t, const FmVal *v)
{
    char *p = NULL;

    if (v->type == FMV_TEXT) {
        p = mem_palloc((u16)(v->len + 1));
        if (!p)
            t_nomem = 1;
        else
            memcpy(p, v->u.t, v->len);
    }
    mem_pfree(t->text);
    t->text = p;
    t->v = *v;
    if (v->type == FMV_TEXT) {
        t->v.u.t = p;
        if (!p)
            t->v.type = FMV_EMPTY;
    }
}

static void t_store(void *ctx, const FmCell *c, const FmVal *v)
{
    TCell *t = t_cell(c->sheet, c->row, c->col);

    (void)ctx;
    t_stores++;
    t_set_val(t, v);
    t->state = FM_CLEAN;
}

static void t_state(void *ctx, const FmCell *c, int state)
{
    (void)ctx;
    t_cell(c->sheet, c->row, c->col)->state = (u8)state;
}

static u16 t_mark(void *ctx, const FmRange *r)
{
    TCell *t;
    u16 row, col, n = 0;

    (void)ctx;
    t_marks++;
    for (row = r->r0; row <= r->r1 && row < T_ROWS; row++) {
        t = r->sheet < T_SHEETS ? t_row[r->sheet][row] : NULL;
        if (!t)
            continue;
        for (col = r->c0; col <= r->c1 && col < T_COLS; col++)
            if (t[col].len && t[col].state == FM_CLEAN) {
                t[col].state = FM_STALE;
                n++;
            }
    }
    return n;
}

static void t_open(void)
{
    memset(&t_host, 0, sizeof t_host);
    t_host.get = t_get;
    t_host.next = t_next;
    t_host.sheet_find = t_sheet_find;
    t_host.sheet_name = t_sheet_name;
    t_host.name_find = t_name_find;
    t_host.name_text = t_name_text;
    t_host.name_get = t_name_get;
    t_host.code = t_code;
    t_host.store = t_store;
    t_host.state = t_state;
    t_host.mark = t_mark;
    fm_from_time(1798554600UL, &t_host.now);    /* 2026-12-29 14:30 */
    fm_arith_set(os_fpu_arith());       /* but for functions, the same bits */
    t_eval = fm_eval_new(&t_host);
    CHECK(t_eval != NULL);
}

static void t_clear_cell(TCell *t)
{
    FmVal v;

    memset(&v, 0, sizeof v);
    t_set_val(t, &v);
    mem_pfree(t->code);
    t->code = NULL;
    t->len = 0;
    t->state = FM_CLEAN;
}

static void t_wipe(void)
{
    u16 s, r, c;

    for (s = 0; s < T_SHEETS; s++)
        for (r = 0; r < T_ROWS; r++) {
            if (!t_row[s][r])
                continue;
            for (c = 0; c < T_COLS; c++)
                t_clear_cell(&t_row[s][r][c]);
            mem_pfree(t_row[s][r]);
            t_row[s][r] = NULL;
        }
}

static void t_close(void)
{
    t_wipe();
    fm_eval_free(t_eval);
    t_eval = NULL;
}

#ifndef T_VALUES_ONLY          /* the test has no use for a sheet */
static FmDeps *t_deps;          /* kept up to date by t_put if not NULL */

/* Types text into a cell, as a user would; the formula is not calculated. */
static int t_put(const FmCell *at, const char *text)
{
    static u8 code[FM_CODE_MAX];
    TCell *t;
    FmVal v;
    const char *fmt;
    u16 len = 0;
    int kind, rc = GE_OK;

    if (!t_row[at->sheet][at->row]) {
        t_row[at->sheet][at->row] =
            mem_pcalloc((u16)(T_COLS * sizeof(TCell)));
        if (!t_row[at->sheet][at->row]) {
            t_nomem = 1;
            return GE_NOMEM;
        }
    }
    t = t_cell(at->sheet, at->row, at->col);
    kind = fm_entry(&t_host, text, &v, &fmt);
    if (kind == FM_ENT_FORMULA) {
        rc = fm_compile(&t_host, at, text, code, &len, NULL);
        if (rc)
            return rc;
    }
    t_clear_cell(t);
    if (kind == FM_ENT_FORMULA) {
        t->code = mem_palloc(len);
        if (!t->code) {
            t_nomem = 1;
            return GE_NOMEM;
        }
        memcpy(t->code, code, len);
        t->len = len;
    } else if (kind != FM_ENT_EMPTY) {
        t_set_val(t, &v);
    }
    if (t_deps) {
        if (len)
            rc = fm_deps_set(t_deps, at, code, len);
        else
            fm_deps_clear(t_deps, at);
    }
    return rc;
}

/* "B7" or "My Data!B7". */
static void t_where(const char *name, FmCell *c)
{
    const char *p = strchr(name, '!');

    c->sheet = 0;
    if (p) {
        c->sheet = (u8)t_sheet_find(NULL, name, (u16)(p - name));
        name = p + 1;
    }
    CHECK(fm_cell_parse(name, (u16)strlen(name), c) == (int)strlen(name));
}

static void t_type(const char *name, const char *text)
{
    FmCell c;

    t_where(name, &c);
    CHECK_EQ(t_put(&c, text), GE_OK);
}

#endif

/* The exact text of a value: the notation of conform.inc. */
static void t_show(const FmVal *v, char *buf)
{
    FmNum n;

    switch (v->type) {
    case FMV_INT:
    case FMV_NUM:
        fm_val_num(v, &n);
        fm_num_text(&n, buf);
        break;
    case FMV_TEXT:
        buf[0] = '"';
        memcpy(buf + 1, v->u.t, v->len);
        strcpy(buf + 1 + v->len, "\"");
        break;
    case FMV_BOOL:
        strcpy(buf, v->err ? "TRUE" : "FALSE");
        break;
    case FMV_ERR:
        strcpy(buf, fm_err_text(v->err));
        break;
    default:
        strcpy(buf, "(empty)");
        break;
    }
}

#ifndef T_VALUES_ONLY
/* Calculates all formulas by going round until nothing changes: slow, and
 * simple enough to be right. What is left waits for itself. Returns how many
 * formulas are circular. */
static int t_calc_naive(void)
{
    static u8 code[FM_CODE_MAX];
    FmCell at;
    TCell *t;
    FmVal v;
    u16 budget, row, len;
    int again = 1, left = 0, rc, col, sheet;

    for (sheet = 0; sheet < T_SHEETS; sheet++)
        for (row = 0; row < T_ROWS; row++)
            for (col = 0; col < T_COLS && t_row[sheet][row]; col++)
                if (t_row[sheet][row][col].len)
                    t_row[sheet][row][col].state = FM_STALE;
    while (again) {
        again = left = 0;
        for (sheet = 0; sheet < T_SHEETS; sheet++)
            for (row = 0; row < T_ROWS; row++)
                for (col = 0; col < T_COLS && t_row[sheet][row]; col++) {
                    t = &t_row[sheet][row][col];
                    if (t->state != FM_STALE)
                        continue;
                    at.sheet = (u8)sheet;
                    at.row = row;
                    at.col = (u8)col;
                    len = t_code(NULL, &at, code);
                    fm_eval_begin(t_eval, &at, code, len);
                    do {
                        budget = 30000;
                        rc = fm_eval_run(t_eval, &budget);
                    } while (rc == FM_MORE);
                    if (rc == FM_DONE) {
                        t_store(NULL, &at, fm_eval_result(t_eval));
                        again = 1;
                    } else {
                        left++;
                    }
                }
    }
    memset(&v, 0, sizeof v);
    v.type = FMV_ERR;
    v.err = FME_CIRC;
    for (sheet = 0; sheet < T_SHEETS && left; sheet++)
        for (row = 0; row < T_ROWS; row++)
            for (col = 0; col < T_COLS && t_row[sheet][row]; col++)
                if (t_row[sheet][row][col].state == FM_STALE) {
                    t_set_val(&t_row[sheet][row][col], &v);
                    t_row[sheet][row][col].state = FM_CLEAN;
                }
    return left;
}

#endif
#endif
