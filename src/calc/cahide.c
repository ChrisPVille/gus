/* cahide.c -- rows that do not show: filters, and groups that are folded to
 * their subtotal. See ca_rule.h.
 *
 * Which rows are hidden is in properties of the sheet, "hide0" to "hide15"
 * (by a filter) and "fold0" to "fold15", each for 512 rows: "3-5 9 12-30". So
 * the file opens as it was left, and nothing is filtered again until the user
 * says so. The bits in CaSheet.hide are made from them. */
#include "ca_rule.h"
#include "ca_chart.h"

#define HIDE_TEXT 1300          /* bytes of one, at most: every other row */
#define BYTES (CA_PER_PROP / 8)

int (*ca_say)(u16 permille);

static int say(u32 done, u32 all)
{
    return ca_say != NULL ? ca_say((u16)(done * 1000 / GUS_MAX(all, 1)))
                          : GE_OK;
}

/* ================= bits and properties ================= */

int ca_hide_set(CaBook *b, u8 sheet, const char *key, const char *value)
{
    CaSheet *s = ca_sheet(b, sheet);
    const int fold = strncmp(key, "fold", 4) == 0;
    i32 k, from, to;
    u16 i;
    u8 *bits;
    int n;

    if (s == NULL || (!fold && strncmp(key, "hide", 4) != 0))
        return GE_OK;
    n = gus_atoi(key + 4, &k);
    if (n == 0 || key[4 + n] || k < 0 || k >= (i32)(FM_ROWS / CA_PER_PROP))
        return GE_OK;
    if (s->hide == NULL) {
        if (value == NULL)
            return GE_OK;
        s->hide = mem_pcalloc(2 * CA_BITS);
        if (s->hide == NULL)
            return GE_NOMEM;
    }
    bits = s->hide + (fold ? CA_BITS : 0);
    memset(bits + (u16)k * BYTES, 0, BYTES);
    while (value != NULL && *value) {
        n = gus_atoi(value, &from);
        if (n == 0)
            break;
        value += n;
        to = from;
        if (*value == '-') {
            n = gus_atoi(++value, &to);
            value += n;
        }
        for (; from <= to && to <= (i32)FM_ROWS; from++)
            if (from > 0 && (from - 1) / (i32)CA_PER_PROP == k)
                bits[(u16)(from - 1) >> 3] |= (u8)(1 << ((u16)(from - 1) & 7));
        while (*value == ' ')
            value++;
    }
    for (i = 0; i < 2 * CA_BITS && s->hide[i] == 0; i++)
        ;
    if (i == 2 * CA_BITS) {
        mem_pfree(s->hide);
        s->hide = NULL;
    }
    return GE_OK;
}

#define BIT(bits, row) ((bits)[(row) >> 3] & 1 << ((row) & 7))

static void put_text(char *buf, const u8 *bits, u16 k)
{
    const u16 end = (u16)((k + 1) * CA_PER_PROP);
    u16 row = (u16)(k * CA_PER_PROP), from, n = 0;

    while (row < end) {
        if (!BIT(bits, row)) {
            row++;
            continue;
        }
        for (from = row; row < end && BIT(bits, row); row++)
            ;
        if (n)
            buf[n++] = ' ';
        n = (u16)(n + gus_utoa(from + 1UL, buf + n));
        if (row > from + 1U) {
            buf[n++] = '-';
            n = (u16)(n + gus_utoa(row, buf + n));
        }
    }
    buf[n] = 0;
}

void ca_hide_put(CaEdit *e, u8 sheet, int fold, const u8 *bits)
{
    CaSheet *s = ca_sheet(e->b, sheet);
    char key[8], *buf = mem_palloc(HIDE_TEXT);
    u16 k, i;
    const u8 *now;

    if (buf == NULL && e->rc == GE_OK)
        e->rc = GE_NOMEM;
    for (k = 0; k < FM_ROWS / CA_PER_PROP && e->rc == GE_OK; k++) {
        now = s->hide == NULL ? NULL
            : s->hide + (fold ? CA_BITS : 0) + k * BYTES;
        for (i = 0; i < BYTES; i++)
            if (bits[k * BYTES + i] != (now != NULL ? now[i] : 0))
                break;
        if (i == BYTES)
            continue;
        put_text(buf, bits, k);
        gus_fmt(key, sizeof key, "%s%u", fold ? "fold" : "hide", (unsigned)k);
        ca_set_prop(e, sheet, key, buf[0] ? buf : NULL);
    }
    mem_pfree(buf);
}

/* A copy of the bits, or none set. NULL: e->rc says why. */
static u8 *copy_bits(CaEdit *e, u8 sheet, int fold)
{
    const CaSheet *s = ca_sheet(e->b, sheet);
    u8 *t = mem_pcalloc(CA_BITS);

    if (t == NULL)
        e->rc = GE_NOMEM;
    else if (s->hide != NULL)
        memcpy(t, s->hide + (fold ? CA_BITS : 0), CA_BITS);
    return t;
}

void ca_hide_shift(CaEdit *e, u8 sheet, int del, u16 at, u16 n)
{
    CaSheet *s = ca_sheet(e->b, sheet);
    u8 *was, *t;
    u16 row, to;
    int fold;

    for (fold = 0; fold < 2 && e->rc == GE_OK && s->hide != NULL; fold++) {
        was = copy_bits(e, sheet, fold);
        t = mem_pcalloc(CA_BITS);
        if (t == NULL)
            e->rc = GE_NOMEM;
        for (row = 0; row < FM_ROWS && e->rc == GE_OK && (fold ||
                 ca_prop(e->b, sheet, "filter") != NULL); row++) {
            if (was[row >> 3] == 0) {
                row |= 7;
                continue;
            }
            if (!BIT(was, row) || (del && row >= at && row - at < n))
                continue;
            to = row < at ? row : (u16)(del ? row - n : row + n);
            if (to < FM_ROWS)
                t[to >> 3] |= (u8)(1 << (to & 7));
        }
        if (e->rc == GE_OK)
            ca_hide_put(e, sheet, fold, t);
        mem_pfree(was);
        mem_pfree(t);
    }
}

/* ---- going over them ---- */

u16 ca_row_shown(const CaSheet *s, u16 row, int up)
{
    if (s == NULL || s->hide == NULL)
        return row;
    while (row < FM_ROWS && ca_hidden(s, row))
        if (!up)
            row++;
        else if (row-- == 0)
            return FM_ROWS;
    return row;
}

u16 ca_row_step(const CaSheet *s, u16 row, i16 n)
{
    u16 to;

    if (s == NULL || s->hide == NULL)
        return n >= 0 ? (u16)GUS_MIN((u32)row + (u16)n, FM_ROWS - 1U)
            : (u16)-n > row ? 0 : (u16)(row - (u16)-n);
    for (; n != 0; n = (i16)(n < 0 ? n + 1 : n - 1)) {
        if (n < 0 ? row == 0 : row >= FM_ROWS - 1)
            break;
        to = ca_row_shown(s, (u16)(n < 0 ? row - 1 : row + 1), n < 0);
        if (to >= FM_ROWS)
            break;
        row = to;
    }
    return row;
}

u16 ca_rows_shown(const CaSheet *s, u16 r0, u16 r1)
{
    u16 n = 0;

    if (r0 > r1)
        return 0;
    if (s->hide == NULL)
        return (u16)(r1 - r0 + 1);
    for (; r0 <= r1; r0++)
        n = (u16)(n + !ca_hidden(s, r0));
    return n;
}

/* ================= filters ================= */

/* Property of the sheet: the rows below the list are none of it. */
static const char exact[] = "filterend";

static int row_filled(CaStore *st, const FmRange *in, u16 row);

int ca_filter_get(CaBook *b, u8 sheet, FmRange *r)
{
    const char *v = ca_prop(b, sheet, "filter");

    return v != NULL && ca_range_parse(b, v, sheet, r) == GE_OK &&
        r->sheet == sheet;
}

static void put_range(CaEdit *e, const FmRange *r)
{
    char buf[24];

    (void)ca_range_text(e->b, r, 0, 0, buf, sizeof buf);
    ca_set_prop(e, r->sheet, "filter", buf);
}

void ca_filter_on(CaEdit *e, const FmRange *r)
{
    ca_filter_off(e, r->sheet);
    put_range(e, r);
}

void ca_filter_off(CaEdit *e, u8 sheet)
{
    CaRule *q;
    u8 *none = mem_pcalloc(CA_BITS);

    if (none == NULL) {
        e->rc = GE_NOMEM;
        return;
    }
    while (e->rc == GE_OK &&
           (q = ca_rule_next(e->b, CR_SIFT, sheet, NULL)) != NULL)
        ca_rule_put(e, CR_SIFT, sheet, q->no, NULL);
    ca_hide_put(e, sheet, 0, none);
    ca_set_prop(e, sheet, "filter", NULL);
    ca_set_prop(e, sheet, exact, NULL);
    mem_pfree(none);
}

void ca_filter_column(CaEdit *e, u8 sheet, u8 col, const char *text)
{
    CaRule *q = NULL;
    FmRange r;
    char *buf;
    u16 no;

    if (!ca_filter_get(e->b, sheet, &r))
        return;
    while ((q = ca_rule_next(e->b, CR_SIFT, sheet, q)) != NULL)
        if (q->r.c0 == col)
            break;
    if (text == NULL) {
        if (q != NULL)
            ca_rule_put(e, CR_SIFT, sheet, q->no, NULL);
        return;
    }
    no = q != NULL ? q->no : ca_rule_new(e->b, CR_SIFT, sheet);
    buf = mem_palloc(CA_PROP_MAX);
    if (buf == NULL) {
        e->rc = GE_NOMEM;
        return;
    }
    r.c0 = r.c1 = col;
    strcpy(buf, "range=");
    (void)ca_range_text(e->b, &r, 0, 0, buf + 6, 24);
    gus_strlcat(buf, " ", CA_PROP_MAX);
    if (gus_strlcat(buf, text, CA_PROP_MAX) >= CA_PROP_MAX)
        e->rc = GE_TOOBIG;
    else
        ca_rule_put(e, CR_SIFT, sheet, no, buf);
    mem_pfree(buf);
}

static int row_filled(CaStore *st, const FmRange *in, u16 row)
{
    FmRange r = *in;
    FmCell at;
    u8 flags;

    r.r0 = r.r1 = at.row = row;
    at.sheet = r.sheet;
    at.col = r.c0;
    return ca_st_next(st, &r, &at, CA_FILLED, &flags);
}

void ca_filter_exact(CaEdit *e, const FmRange *r)
{
    if (e->rc == GE_OK && r->r1 < FM_ROWS - 1 &&
        row_filled(&ca_sheet(e->b, r->sheet)->st, r, (u16)(r->r1 + 1)))
        ca_set_prop(e, r->sheet, exact, "1");
}

void ca_filter_apply(CaEdit *e, u8 sheet)
{
    CaBook *b = e->b;
    CaSheet *s = ca_sheet(b, sheet);
    FmRange r, one;
    FmCell at;
    CaRule *q;
    CaTest *t;
    u8 *bits;
    u16 end;

    if (e->rc != GE_OK || !ca_filter_get(b, sheet, &r))
        return;
    /* Rows that were added below belong to it, unless there were some that the
     * user left out. */
    end = r.r1;
    while (ca_prop(b, sheet, exact) == NULL && r.r1 < FM_ROWS - 1 &&
           row_filled(&s->st, &r, (u16)(r.r1 + 1)))
        r.r1++;
    if (r.r1 != end) {
        put_range(e, &r);
        for (at.col = r.c0; ; at.col++) {
            for (q = NULL; (q = ca_rule_next(b, CR_SIFT, sheet, q)) != NULL; )
                if (q->r.c0 == at.col && q->r.r1 != r.r1) {
                    one = q->r;
                    one.r1 = r.r1;
                    ca_rule_move(e, q, &one);
                    break;
                }
            if (at.col == r.c1 || e->rc != GE_OK)
                break;
        }
    }
    bits = mem_pcalloc(CA_BITS);
    if (bits == NULL && e->rc == GE_OK)
        e->rc = GE_NOMEM;
    at.sheet = sheet;
    for (at.row = (u16)(r.r0 + 1); at.row <= r.r1 && e->rc == GE_OK;
         at.row++) {
        for (q = NULL; (q = ca_rule_next(b, CR_SIFT, sheet, q)) != NULL; ) {
            at.col = q->r.c0;
            t = ca_rule_test(b, q);
            if (t != NULL && !ca_test(b, t, &at)) {
                bits[at.row >> 3] |= (u8)(1 << (at.row & 7));
                break;
            }
        }
        if (at.row % 64 == 0 &&
            say(at.row - r.r0, r.r1 - r.r0 + 1UL) != GE_OK)
            e->rc = GE_CANCEL;
    }
    if (e->rc == GE_OK)
        ca_hide_put(e, sheet, 0, bits);
    mem_pfree(bits);
}

/* ================= subtotals ================= */

static void key_text(CaBook *b, u8 sheet, u16 row, u8 col, char *buf)
{
    CaSheet *s = ca_sheet(b, sheet);
    CaCell c;

    (void)ca_st_value(&s->st, row, col, &c);
    (void)ca_show(b, s, col, &c, 0, buf, FM_TEXT_MAX + 1, NULL);
}

/* The look of a cell in bold. */
static u16 bold_like(CaBook *b, u8 sheet, u16 row, u8 col)
{
    CaSheet *s = ca_sheet(b, sheet);
    CaCell c;
    int look;

    (void)ca_st_value(&s->st, row, col, &c);
    look = ca_look_with(b, ca_look_at(s, col, c.look), NULL, CL_BOLD, CL_BOLD);
    return (u16)(look < 0 ? c.look : look);
}

/* The row for the rows r0..row-1. */
static void total_row(CaEdit *e, const CaSubtotal *how, u16 r0, u16 row,
                      const char *label)
{
    CaBook *b = e->b;
    char text[60], a[4];
    FmCell at;
    CaCell c;

    at.sheet = how->r.sheet;
    at.row = row;
    for (at.col = how->r.c0; e->rc == GE_OK; at.col++) {
        memset(&c, 0, sizeof c);
        if (at.col == how->key) {
            c.v.type = FMV_TEXT;
            c.v.u.t = label;
            c.v.len = (u16)strlen(label);
        } else if (how->sums[at.col >> 3] & 1 << (at.col & 7)) {
            (void)fm_col_name(at.col, a);
            gus_fmt(text, sizeof text, "=SUBTOTAL(%u,%s%u:%s%u)",
                    (unsigned)how->func, a, r0 + 1U, a, (unsigned)row);
            e->rc = fm_compile(&b->host, &at, text, ca_room->rule_code,
                               &c.clen, NULL);
            c.flags = CE_FORMULA;
            c.code = ca_room->rule_code;
        }
        if (e->rc == GE_OK && (c.flags || c.v.type != FMV_EMPTY)) {
            c.look = bold_like(b, at.sheet, (u16)(r0), at.col);
            ca_put(e, &at, &c);
        }
        if (at.col == how->r.c1)
            break;
    }
    ca_flush(e);
}

static void put_group(CaEdit *e, const FmRange *in, u16 r0, u16 r1)
{
    char buf[40];
    FmRange r = *in;

    r.r0 = r0;
    r.r1 = r1;
    strcpy(buf, "range=");
    (void)ca_range_text(e->b, &r, 0, 0, buf + 6, sizeof buf - 6);
    ca_rule_put(e, CR_GROUP, r.sheet, ca_rule_new(e->b, CR_GROUP, r.sheet),
                buf);
}

int ca_subtotal(CaEdit *e, const CaSubtotal *given)
{
    CaSubtotal how = *given;
    char *const a = ca_room->sort_a, *const c = ca_room->sort_b;
    char *const label = ca_room->sort_text;
    const u8 sheet = how.r.sheet;
    u16 *start, n = 0, row, i, end;

    how.r.r1 = (u16)(how.r.r1 - ca_subtotal_remove(e, &how.r));
    if (e->rc != GE_OK)
        return e->rc;
    if (how.r.r1 <= how.r.r0)
        return e->rc = GE_RANGE;
    start = mem_palloc((u16)((CA_GROUPS + 1) * sizeof *start));
    if (start == NULL)
        return e->rc = GE_NOMEM;
    a[0] = 0;
    for (row = (u16)(how.r.r0 + 1); row <= how.r.r1; row++) {
        key_text(e->b, sheet, row, how.key, c);
        if (n == 0 || gus_stricmp(a, c) != 0) {
            if (n == CA_GROUPS) {
                e->rc = GE_TOOBIG;
                break;
            }
            start[n++] = row;
            strcpy(a, c);
        }
    }
    start[n] = (u16)(how.r.r1 + 1);
    if (e->rc == GE_OK && how.r.r1 + (u32)n + 1 >= FM_ROWS)
        e->rc = GE_TOOBIG;
    /* From the bottom, so that the places above stay. */
    ca_shift(e, sheet, 0, 0, start[n], 2);
    for (i = (u16)(n - 1); i > 0 && e->rc == GE_OK; i--) {
        ca_shift(e, sheet, 0, 0, start[i], 1);
        if (say((u32)(n - i) * 9, n * 10UL) != GE_OK)
            e->rc = GE_CANCEL;
    }
    for (i = 0; i < n && e->rc == GE_OK; i++) {
        row = (u16)(start[i] + i);
        end = (u16)(start[i + 1] + i);          /* where its total is */
        key_text(e->b, sheet, row, how.key, a);
        gus_fmt(label, FM_TEXT_MAX + 1, how.total, a);
        total_row(e, &how, row, end, label);
        put_group(e, &how.r, row, end);
    }
    if (e->rc == GE_OK) {
        end = (u16)(how.r.r1 + 1 + n);
        total_row(e, &how, (u16)(how.r.r0 + 1), end, how.grand);
        put_group(e, &how.r, (u16)(how.r.r0 + 1), end);
    }
    mem_pfree(start);
    return e->rc;
}

/* 1 if a formula with SUBTOTAL is in this row of the group. */
static int is_total(CaBook *b, const CaRule *q)
{
    CaSheet *s = ca_sheet(b, q->r.sheet);
    FmRange r = q->r;
    FmCell at;
    CaCell c;
    u8 flags;

    r.r0 = at.row = r.r1;
    at.sheet = r.sheet;
    at.col = r.c0;
    while (ca_st_next(&s->st, &r, &at, CA_FORMULAS, &flags)) {
        (void)ca_st_read(&s->st, at.row, at.col, &c);
        ca_edit_text(b, &at, &c, ca_room->edit_src);
        if (gus_strstr(ca_room->edit_src, "SUBTOTAL(", 1) != NULL)
            return 1;
        if (at.col++ == r.c1)
            break;
    }
    return 0;
}

static int meets(const FmRange *a, const FmRange *r)
{
    return a->r0 <= r->r1 && a->r1 >= r->r0 && a->c0 <= r->c1 &&
        a->c1 >= r->c0;
}

u16 ca_subtotal_remove(CaEdit *e, const FmRange *r)
{
    CaBook *b = e->b;
    CaRule *q, *last;
    FmRange area = *r;
    u8 *bits;
    u16 row, n = 0;
    int total;

    ca_compile_all(b);
    while (e->rc == GE_OK) {
        last = NULL;
        for (q = NULL; (q = ca_rule_next(b, CR_GROUP, r->sheet, q)) != NULL; )
            if (meets(&q->r, &area) &&
                (last == NULL || q->r.r1 > last->r.r1))
                last = q;
        if (last == NULL)
            break;
        row = last->r.r1;
        total = is_total(b, last);
        area.r0 = GUS_MIN(area.r0, last->r.r0);
        bits = copy_bits(e, r->sheet, 1);
        if (bits == NULL)
            break;
        for (; row > last->r.r0; row--)
            bits[(row - 1) >> 3] &= (u8)~(1 << ((row - 1) & 7));
        row = last->r.r1;
        ca_hide_put(e, r->sheet, 1, bits);
        mem_pfree(bits);
        last = ca_rule_next(b, CR_GROUP, r->sheet, NULL);
        while (last != NULL && last->r.r1 != row)
            last = ca_rule_next(b, CR_GROUP, r->sheet, last);
        if (last == NULL)
            break;
        ca_rule_put(e, CR_GROUP, r->sheet, last->no, NULL);
        if (total) {
            ca_shift(e, r->sheet, 0, 1, row, 1);
            n++;
        }
        if (n % 8 == 7 && say(n, n + 20UL) != GE_OK)
            e->rc = GE_CANCEL;
    }
    return n;
}

/* ================= folding ================= */

static void set_rows(u8 *bits, u16 r0, u16 end, int on)
{
    for (; r0 < end; r0++)
        if (on)
            bits[r0 >> 3] |= (u8)(1 << (r0 & 7));
        else
            bits[r0 >> 3] &= (u8)~(1 << (r0 & 7));
}

int ca_fold(CaEdit *e, u8 sheet, u16 row, int how)
{
    CaBook *b = e->b;
    CaRule *q = NULL, *in = NULL;
    u8 *bits;

    while ((q = ca_rule_next(b, CR_GROUP, sheet, q)) != NULL)
        if (row >= q->r.r0 && row <= q->r.r1 &&
            (in == NULL || q->r.r1 - q->r.r0 < in->r.r1 - in->r.r0))
            in = q;
    if (in == NULL)
        return GE_NOTFOUND;
    bits = copy_bits(e, sheet, 1);
    if (bits == NULL)
        return e->rc;
    if (how < 0)
        how = !BIT(bits, in->r.r0);
    set_rows(bits, in->r.r0, in->r.r1, how);
    ca_hide_put(e, sheet, 1, bits);
    mem_pfree(bits);
    return e->rc;
}

/* 1 for the outermost ones. */
static int depth(CaBook *b, const CaRule *of)
{
    CaRule *q = NULL;
    int n = 1;

    while ((q = ca_rule_next(b, CR_GROUP, of->r.sheet, q)) != NULL)
        if (q != of && q->r.r0 <= of->r.r0 && q->r.r1 >= of->r.r1 &&
            q->r.r1 - q->r.r0 > of->r.r1 - of->r.r0)
            n++;
    return n;
}

void ca_fold_level(CaEdit *e, u8 sheet, int level)
{
    CaRule *q = NULL;
    u8 *bits = mem_pcalloc(CA_BITS);

    if (bits == NULL) {
        e->rc = GE_NOMEM;
        return;
    }
    while (level > 0 &&
           (q = ca_rule_next(e->b, CR_GROUP, sheet, q)) != NULL)
        if (depth(e->b, q) >= level)
            set_rows(bits, q->r.r0, q->r.r1, 1);
    ca_hide_put(e, sheet, 1, bits);
    mem_pfree(bits);
}

char ca_fold_mark(CaBook *b, u8 sheet, u16 row)
{
    const CaSheet *s = ca_sheet(b, sheet);
    CaRule *q = NULL;

    while ((q = ca_rule_next(b, CR_GROUP, sheet, q)) != NULL)
        if (q->r.r1 == row && q->r.r1 > q->r.r0)
            return ca_folded(s, (u16)(row - 1)) ? '+' : '-';
    return 0;
}
