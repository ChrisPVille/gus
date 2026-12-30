/* cachart.c -- charts of a workbook: their lines in the file, and the cells
 * they show.
 *
 * A chart is a property of the sheet its cells are on, "chart1", "chart2" ...
 * (gc.md): so undo, the journal and the file need nothing new. The range is in
 * its text and moves along with rows and columns (ca_charts_adjust). */
#include "ca_int.h"
#include "ca_chart.h"
#include "ca_rule.h"
#include "gusmem.h"

void ca_chart_key(char *key, u16 no)
{
    gus_fmt(key, CA_CHART_KEY, "chart%u", (unsigned)no);
}

u16 ca_chart_next(const CaBook *b, u8 sheet, u16 after)
{
    const CaProp *q;
    i32 n;
    u16 found = 0;
    int k;

    for (q = b->props; q != NULL; q = q->next) {
        if (q->sheet != sheet || strncmp(q->key, "chart", 5) != 0)
            continue;
        k = gus_atoi(q->key + 5, &n);
        if (k > 0 && q->key[5 + k] == 0 && n > (i32)after && n < 10000 &&
            (found == 0 || n < (i32)found))
            found = (u16)n;
    }
    return found;
}

/* ================= the text ================= */

/* Takes a word that is not of ChDesc. Returns as ch_desc_set. */
static int own_word(CaChart *c, u8 sheet, const char *key, const char *val)
{
    if (strcmp(key, "range") == 0)
        return ca_range_parse(c->b, val, sheet, &c->r) == GE_OK &&
            c->r.sheet == sheet ? 1 : GE_RANGE;
    if (strcmp(key, "by") == 0) {
        if (strcmp(val, "rows") != 0 && strcmp(val, "columns") != 0)
            return GE_RANGE;
        c->by_rows = (u8)(*val == 'r');
        return 1;
    }
    if (strcmp(key, "heads") == 0) {
        c->names = (u8)(strcmp(val, "names") == 0 || strcmp(val, "both") == 0);
        c->labels = (u8)(strcmp(val, "labels") == 0 ||
                         strcmp(val, "both") == 0);
        return c->names || c->labels || strcmp(val, "none") == 0 ? 1
                                                                 : GE_RANGE;
    }
    return 0;
}

int ca_chart_parse(CaChart *c, CaBook *b, u8 sheet, const char *text)
{
    char key[16];
    char *val = mem_palloc(CH_TEXT);
    int rc, got = 0;

    memset(c, 0, sizeof *c);
    ch_desc_init(&c->d);
    c->b = b;
    if (val == NULL)
        return GE_NOMEM;
    while ((rc = ch_next(&text, key, sizeof key, val, CH_TEXT)) != 0) {
        if (rc < 0 && rc != GE_TOOBIG)
            break;
        if (rc == GE_TOOBIG)            /* not a word of ours */
            continue;
        /* A word that is unknown or not possible is as if it were not there:
         * a newer version may have written it. */
        if (own_word(c, sheet, key, val) == 1)
            got |= strcmp(key, "range") == 0;
        else
            (void)ch_desc_set(&c->d, key, val);
    }
    mem_pfree(val);
    if (rc < 0 || !got)
        return GE_FORMAT;
    ca_chart_data(c);
    return GE_OK;
}

int ca_chart_read(CaChart *c, CaBook *b, u8 sheet, u16 no)
{
    char key[CA_CHART_KEY];
    const char *text;

    ca_chart_key(key, no);
    text = ca_prop(b, sheet, key);
    return text != NULL ? ca_chart_parse(c, b, sheet, text) : GE_NOTFOUND;
}

/* Whether a word is one that ca_chart_text writes. */
static int known(const char *key)
{
    static const char *const ours[] = {
        "range", "by", "heads", "kind", "title", "xtitle", "ytitle", "legend",
        "min", "max", "step", "format", "xformat"
    };
    u16 i;

    for (i = 0; i < GUS_COUNT(ours); i++)
        if (strcmp(key, ours[i]) == 0)
            return 1;
    return 0;
}

int ca_chart_text(const CaChart *c, const char *old, char *buf, u16 size)
{
    char range[24], key[16];
    char *val;
    int rc;

    buf[0] = 0;
    (void)ca_range_text(c->b, &c->r, 0, 0, range, sizeof range);
    rc = ch_put(buf, size, "range", range);
    if (rc == GE_OK && c->by_rows)
        rc = ch_put(buf, size, "by", "rows");
    if (rc == GE_OK)
        rc = ch_put(buf, size, "heads", c->names ? c->labels ? "both" : "names"
                    : c->labels ? "labels" : "none");
    if (rc == GE_OK)
        rc = ch_desc_put(&c->d, buf, size);
    if (rc != GE_OK || old == NULL)
        return rc;
    val = mem_palloc(CH_TEXT);
    if (val == NULL)
        return GE_NOMEM;
    while (rc == GE_OK && ch_next(&old, key, sizeof key, val, CH_TEXT) == 1)
        if (!known(key))
            rc = ch_put(buf, size, key, val);
    mem_pfree(val);
    return rc;
}

/* A text with another range, all else as it is. */
static int with_range(const char *old, const char *range, char *buf, u16 size)
{
    char key[16];
    char *val = mem_palloc(CA_PROP_MAX);
    int rc = val != NULL ? GE_OK : GE_NOMEM;

    buf[0] = 0;
    while (rc == GE_OK && (rc = ch_next(&old, key, sizeof key, val,
                                        CA_PROP_MAX)) == 1)
        rc = ch_put(buf, size, key, strcmp(key, "range") == 0 ? range : val);
    mem_pfree(val);
    return rc;
}

void ca_charts_adjust(CaEdit *e, const FmAdjust *a)
{
    const u8 sheet = a->area.sheet;
    char key[CA_CHART_KEY], range[24];
    CaChart *c;
    char *buf;
    u16 no = ca_chart_next(e->b, sheet, 0);
    int rc;

    if (no == 0 || e->rc != GE_OK)
        return;
    c = mem_palloc(sizeof *c);
    buf = mem_palloc(CA_PROP_MAX);
    if (c == NULL || buf == NULL)
        e->rc = GE_NOMEM;
    for (; no != 0 && e->rc == GE_OK; no = ca_chart_next(e->b, sheet, no)) {
        if (ca_chart_read(c, e->b, sheet, no) != GE_OK)
            continue;
        rc = fm_range_adjust(&c->r, a);
        if (rc == FM_ADJ_SAME)
            continue;
        ca_chart_key(key, no);
        if (rc == FM_ADJ_GONE) {
            ca_set_prop(e, sheet, key, NULL);
            continue;
        }
        (void)ca_range_text(e->b, &c->r, 0, 0, range, sizeof range);
        e->rc = with_range(ca_prop(e->b, sheet, key), range, buf,
                           CA_PROP_MAX);
        if (e->rc == GE_OK)
            ca_set_prop(e, sheet, key, buf);
    }
    mem_pfree(buf);
    mem_pfree(c);
}

/* ================= the cells ================= */

/* Column (series) and row (point) as places on the sheet. -1 stands for the
 * labels or the names. */
static void place(CaChart *c, int s, int i, u16 *row, u16 *col)
{
    const CaSheet *sheet = ca_sheet(c->b, c->r.sheet);
    int n = c->by_rows ? s : i;
    u16 base;

    const u16 down = (u16)((c->by_rows ? s : i) + (c->by_rows ? c->front
                                                              : c->names));
    const u16 across = (u16)((c->by_rows ? i : s) + (c->by_rows ? c->names
                                                                : c->front));

    *row = (u16)(c->r.r0 + down);
    if (sheet->hide != NULL && n >= 0) {        /* row n of those that show */
        base = (u16)(c->r.r0 + (c->by_rows ? c->front : c->names));
        if (c->last_row >= base && c->last_n <= (u16)n)
            *row = ca_row_step(sheet, c->last_row, (i16)(n - (int)c->last_n));
        else
            *row = ca_row_step(sheet, ca_row_shown(sheet, base, 0), (i16)n);
        c->last_n = (u16)n;
        c->last_row = *row;
    }
    *col = (u16)(c->r.c0 + across);
}

static int read_value(CaChart *c, u8 s, u16 i, FmNum *v)
{
    u16 row, col;
    CaCell cell;

    if (s == CH_X && c->front == 0) {   /* only one column: 1, 2, 3 ... */
        fm_from_i32(v, i + 1L);
        return 1;
    }
    place(c, s == CH_X ? -1 : (int)s, (int)i, &row, &col);
    if (!ca_st_value(&ca_sheet(c->b, c->r.sheet)->st, row, col, &cell) ||
        (cell.v.type != FMV_INT && cell.v.type != FMV_NUM))
        return 0;
    fm_val_num(&cell.v, v);
    return 1;
}

static int value(void *ctx, u8 s, u16 i, FmNum *v)
{
    CaChart *c = ctx;
    const u32 k = (u32)(s == CH_X ? c->data.series : s) * c->data.points + i;

    if (k >= CA_CH_KEPT)
        return read_value(c, s, i, v);
    if (c->has[k] == 0)
        c->has[k] = (u8)(1 + read_value(c, s, i, &c->kept[k]));
    *v = c->kept[k];
    return c->has[k] - 1;
}

/* What the cell shows; "" for none. */
static void shown(CaChart *c, int s, int i, char *buf, u16 size)
{
    CaSheet *sheet = ca_sheet(c->b, c->r.sheet);
    u16 row, col;
    CaCell cell;

    place(c, s, i, &row, &col);
    buf[0] = 0;
    if (ca_st_value(&sheet->st, row, col, &cell) &&
        cell.v.type != FMV_EMPTY)
        (void)ca_show(c->b, sheet, col, &cell, 0, buf, size, NULL);
}

static void label(void *ctx, u16 i, char *buf, u16 size)
{
    CaChart *c = ctx;

    if (c->labels)
        shown(c, -1, (int)i, buf, size);
    else
        gus_fmt(buf, size, "%u", (unsigned)i + 1);
}

static void name(void *ctx, u8 s, char *buf, u16 size)
{
    CaChart *c = ctx;
    char at[12];
    u16 row, col;

    buf[0] = 0;
    if (c->names)
        shown(c, (int)s, -1, buf, size);
    if (buf[0])
        return;
    place(c, (int)s, 0, &row, &col);
    if (c->by_rows)
        (void)gus_utoa(row + 1UL, at);
    else
        (void)fm_col_name(col, at);
    gus_strlcpy(buf, at, size);
}

/* The last row, or column, of a range with something in it: halves the way,
 * as one look finds whether there is a cell from a place on. */
static u16 last_of(const CaChart *c, const FmRange *all, int cols)
{
    CaStore *st = &ca_sheet(c->b, all->sheet)->st;
    FmRange r = *all;
    FmCell at;
    u16 lo = cols ? r.c0 : r.r0, hi = cols ? r.c1 : r.r1, mid;
    u8 flags;

    at.sheet = r.sheet;
    if (!cols)
        hi = GUS_MAX(lo, GUS_MIN(hi, ca_st_last_row(st)));
    while (lo < hi) {
        mid = (u16)(lo + (hi - lo + 1) / 2);
        if (cols)
            r.c0 = (u8)mid;
        else
            r.r0 = mid;
        at.row = r.r0;
        at.col = r.c0;
        if (ca_st_next(st, &r, &at, CA_FILLED, &flags))
            lo = mid;
        else
            hi = (u16)(mid - 1);
    }
    return lo;
}

void ca_chart_data(CaChart *c)
{
    const CaSheet *sheet = ca_sheet(c->b, c->r.sheet);
    FmRange r = c->r;
    int across, down, series, points;
    u16 head;

    /* Whole columns and rows end where their cells do. */
    if (r.r1 == FM_ROWS - 1)
        r.r1 = last_of(c, &r, 0);
    if (r.c1 == FM_COLS - 1)
        r.c1 = (u8)last_of(c, &r, 1);
    across = r.c1 - r.c0 + 1;
    down = r.r1 - r.r0 + 1;
    if (sheet != NULL && sheet->hide != NULL) {
        head = (u16)(!c->by_rows ? c->names             /* stays */
                     : c->labels || c->d.kind == CH_SCATTER);
        down = head;
        if (r.r0 + (u32)head <= r.r1)
            down += ca_rows_shown(sheet, (u16)(r.r0 + head), r.r1);
    }
    series = c->by_rows ? down : across;
    points = (c->by_rows ? across : down) - c->names;
    /* The first column of a scatter chart is x. */
    c->front = c->d.kind == CH_SCATTER ? (u8)(series > 1) : c->labels;
    series -= c->front;
    c->data.ctx = c;
    c->data.points = (u16)GUS_MAX(points, 0);
    c->data.series = (u8)GUS_MAX(GUS_MIN(series, 255), 0);
    c->data.value = value;
    c->data.label = label;
    c->data.name = name;
    memset(c->has, 0, sizeof c->has);
    c->last_n = c->last_row = 0;
}

int ca_chart_uses(const CaChart *c, const FmRange *r)
{
    return r->sheet == c->r.sheet && r->r0 <= c->r.r1 && r->r1 >= c->r.r0 &&
        r->c0 <= c->r.c1 && r->c1 >= c->r.c0;
}

/* ================= a guess for a new one ================= */

static u8 type_at(const CaChart *c, u16 row, u16 col, CaCell *cell)
{
    if (!ca_st_value(&ca_sheet(c->b, c->r.sheet)->st, row, col, cell))
        return FMV_EMPTY;
    return cell->v.type;
}

/* The format of a cell if it says something. */
static void format_at(CaChart *c, int s, char *buf, u16 size)
{
    CaSheet *sheet = ca_sheet(c->b, c->r.sheet);
    const CaLook *look;
    CaCell cell;
    u16 row, col;

    place(c, s, 0, &row, &col);
    if (type_at(c, row, col, &cell) == FMV_EMPTY)
        cell.look = 0;
    look = ca_look_get(c->b, ca_look_at(sheet, col, cell.look));
    if (!look->general && strlen(look->text) < size)
        strcpy(buf, look->text);
}

void ca_chart_guess(CaChart *c, CaBook *b, const FmRange *r)
{
    CaCell cell;
    u16 k;
    int texts = 0, corner, across, down;

    memset(c, 0, sizeof *c);
    ch_desc_init(&c->d);
    c->b = b;
    c->r = *r;
    /* The first row has names if there is a text behind its first cell and no
     * number; the first column labels if there is one below its first cell, or
     * names above an empty corner. */
    corner = type_at(c, r->r0, r->c0, &cell);
    for (k = r->c0; k <= r->c1; k++) {
        u8 t = type_at(c, r->r0, k, &cell);

        if (t == FMV_TEXT && (k > r->c0 || r->c0 == r->c1))
            texts = 1;
        if ((t == FMV_INT || t == FMV_NUM) && k > r->c0)
            break;
    }
    c->names = (u8)(texts && k > r->c1 && r->r1 > r->r0);
    if (r->c1 > r->c0)
        c->labels = (u8)(type_at(c, (u16)GUS_MIN(r->r0 + 1, r->r1), r->c0,
                                 &cell) == FMV_TEXT ||
                         (c->names && corner == FMV_EMPTY));
    across = r->c1 - r->c0 + 1 - c->labels;
    down = r->r1 - r->r0 + 1 - c->names;
    if (across > down && down <= CH_SERIES) {
        u8 t = c->names;

        c->by_rows = 1;                 /* the longer way is a series */
        c->names = c->labels;
        c->labels = t;
    }
    c->front = c->labels;
    format_at(c, 0, c->d.fmt, sizeof c->d.fmt);
    ca_chart_data(c);
}
