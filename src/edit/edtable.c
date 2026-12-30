/* edtable.c -- paragraphs that are no running text on the screen: the rows of a
 * table (WR-15), drawn as a grid whose cells wrap, and objects, paragraphs
 * whose text only their host understands (a section, a picture).
 *
 * Such a paragraph is TALL: all its lines have the same EdRow.pos and are told
 * apart by EdRow.sub. A row has the lines of its tallest cell and the rule
 * below it, the first one of a table without a definition also the rule above;
 * the definition is that rule. Columns are laid out once for a table and kept
 * until a TAB or a paragraph mark comes or goes. */
#include "ed_int.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusres.h"
#include <string.h>

#define PIECE 128
#define PAD(tab) ((tab)->pad)
#define NO_TABLE 0xFFFFFFFFUL

/* ================= kinds ================= */

/* Of a style, once looked up. */
u8 ed_tall(EdView *v, u16 pattr)
{
    u16 id = (u16)(pattr & TXP_STYLE);

    (void)ed_screen(v, pattr);
    return v->tall[id < TXS_MAX ? id : TXS_P];
}

u8 ed_tall_kind(EdView *v, u16 id, const GssScreen *s)
{
    const char *name = tx_style_name(v->tx, id);

    if (s->flags & GSS_S_ROW)
        return ED_ROW;
    if (id < TXS_USER || name == NULL)
        return 0;
    if (strcmp(name, "table") == 0)
        return ED_DEF;
    return (u8)(v->hooks.object != NULL &&
                v->hooks.object(v->hooks.ctx, v, name, 0, 0, NULL, 0) > 0
                ? ED_OBJECT : 0);
}

/* ================= columns ================= */

static void columns(EdTab *b, const TxTable *t, int room)
{
    const int n = GUS_MAX(1, (int)t->cols);
    int cells[TX_COLS], fixed = 0, parts = 0, others = 0, i, k, x, least;
    int avail = room - 1;

    b->pad = (u8)(avail >= n * 6);
    least = b->pad ? 4 : 2;
    for (i = 0; i < n; i++) {
        cells[i] = 0;
        if (t->width[i] != 0) {
            cells[i] = GUS_MAX((int)(t->width[i] * 5UL / 127) + 1, least);
            fixed += cells[i];
        } else {
            parts += t->part[i] ? t->part[i] : 1;
            others++;
        }
    }
    k = GUS_MAX(avail - others * least, n);
    if (fixed > k) {            /* narrower than the paper */
        for (i = 0, x = 0; i < n; i++) {
            cells[i] = (int)((i32)cells[i] * k / fixed);
            x += cells[i];
        }
        fixed = x;
    }
    avail = GUS_MAX(avail - fixed, others);
    for (i = x = 0; i < n; i++) {
        b->x[i] = (u8)x;
        b->align[i] = t->align[i];
        if (cells[i] == 0) {
            k = t->part[i] ? t->part[i] : 1;
            cells[i] = (int)((i32)avail * k / parts);
            avail -= cells[i];
            parts -= k;
        }
        x += GUS_MAX(cells[i], 1);
    }
    b->x[n] = (u8)GUS_MIN(x, 254);
    b->n = (u8)n;
}

/* The columns of the table that the row or definition at pos belongs to; NULL
 * without memory. */
static const EdTab *table_of(EdView *v, u32 pos)
{
    EdTab *b = v->tab;
    TxTable t;

    if (b == NULL) {
        b = v->tab = (EdTab *)mem_palloc(sizeof *b);
        if (b == NULL)
            return NULL;
        b->from = b->to = 0;
    }
    if (pos >= b->from && pos < b->to && b->width == v->width)
        return b;
    if (!tx_table_at(v->tx, pos, &t)) {
        t.def = tx_para_start(v->t, pos);
        t.to = tx_para_end(v->t, pos) + 1;
        t.cols = 0;
        memset(t.width, 0, sizeof t.width);
    }
    b->from = t.def;
    b->to = t.to;
    b->width = v->width;
    columns(b, &t, v->width);
    if (t.cols == 0)
        b->n = 0;
    return b;
}

void ed_tab_drop(EdView *v)
{
    if (v->tab != NULL)
        v->tab->to = v->tab->from = 0;
}

void ed_tab_shift(EdView *v, u32 from, i32 delta)
{
    EdTab *b = v->tab;

    if (b == NULL || b->to == 0)
        return;
    if (from < b->from)
        b->from += (u32)delta;
    if (from < b->to)
        b->to += (u32)delta;
}

static int cell_width(const EdTab *b, int col)
{
    return GUS_MAX(b->x[col + 1] - b->x[col] - 1 - 2 * PAD(b), 1);
}

/* ================= lines of a cell ================= */

/* Start of the line after the one at pos in a cell that ends at `to`, `to` if
 * there is none; w cells wide. */
static u32 next_line(const EdView *v, u32 pos, u32 to, int w)
{
    u8 buf[256];
    u16 n;
    int i;

    if (to - pos <= (u32)w)
        return to;
    n = tx_read(v->t, pos, buf, (u16)(w + 1));
    for (i = (int)n - 1; i > 0 && buf[i] != ' '; i--)
        ;
    if (i <= 0)
        return pos + (u32)w;
    return pos + (u32)i + 1;
}

/* End of cell col at `at` of a row that ends at `end`: the last column takes in
 * whatever cells are left. */
static u32 cell_end(const EdView *v, const EdTab *b, int col, u32 at, u32 end)
{
    return col >= (int)b->n - 1 ? end : tx_cell_end(v->t, at);
}

/* 1 if a cell shows something else than its text: the value of a formula. */
static int has_value(const EdView *v, u32 from, u32 to)
{
    return v->hooks.cell != NULL && from < to &&
           (v->cur < from || v->cur > to) && tx_char(v->t, from) == '=';
}

static int cell_lines(const EdView *v, u32 from, u32 to, int w)
{
    int n = 1;

    if (has_value(v, from, to))
        return 1;
    while ((from = next_line(v, from, to, w)) < to)
        n++;
    return n;
}

static int has_top(EdView *v, u32 pos)
{
    const u16 was = pos > 0 ? tx_attr(v->t, pos - 1) : (u16)0;

    return pos == 0 || (!tx_is_row(was) && !tx_is_table_def(v->tx, was));
}

int ed_tall_height(EdView *v, u32 pos, u32 end, u16 pattr)
{
    const u8 kind = ed_tall(v, pattr);
    const EdTab *b;
    u32 at, to;
    int col, n = 1;

    if (kind == ED_DEF)
        return 1;
    if (kind == ED_OBJECT) {
        n = v->hooks.object(v->hooks.ctx, v,
                            tx_style_name(v->tx, pattr & TXP_STYLE), pos, 0,
                            NULL, 0);
        return GUS_MAX(1, GUS_MIN(n, ED_SUBS));
    }
    b = table_of(v, pos);
    if (b == NULL)
        return 2;
    for (col = 0, at = pos; col < (int)b->n && at <= end; col++) {
        to = cell_end(v, b, col, at, end);
        n = GUS_MAX(n, cell_lines(v, at, to, cell_width(b, col)));
        at = to + 1;
    }
    n += 1 + has_top(v, pos);
    return GUS_MIN(n, ED_SUBS);
}

/* ================= places ================= */

/* What is in a line of a cell. */
typedef struct Piece {
    u32 cell, end;              /* the cell */
    u32 from, to;               /* the characters of the line */
    int col, line;
    int left;                   /* cells in front of them in the column */
    u8 last;                    /* no more lines */
} Piece;

/* The piece of cell col, which begins at `at`, that holds pos, or if pos is
 * NO_TABLE that of line `line`. Returns 0 if the cell has no such line. */
static int piece_at(EdView *v, const EdTab *b, u16 pattr, u32 at, u32 end,
                    int col, int line, u32 pos, Piece *p)
{
    const int w = cell_width(b, col);
    int align = b->align[col];
    u32 next;

    p->cell = p->from = at;
    p->end = cell_end(v, b, col, at, end);
    p->col = col;
    p->line = 0;
    for (;;) {
        next = next_line(v, p->from, p->end, w);
        p->last = (u8)(next >= p->end);
        if (pos != NO_TABLE ? pos < next || p->last : p->line == line)
            break;
        if (p->last)
            return 0;
        p->from = next;
        p->line++;
    }
    p->to = p->last ? p->end : next;
    /* Blanks at the end of a line hang over its edge. */
    while (!p->last && p->to > p->from && tx_char(v->t, p->to - 1) == ' ')
        p->to--;
    if (align == 0)
        align = ed_align(v, pattr) >> 8;
    p->left = w - (int)GUS_MIN(p->to - p->from, (u32)w);
    p->left = align == 2 ? p->left / 2 : align == 3 ? p->left : 0;
    return 1;
}

/* The piece pos is in, of the row that starts at `row`. */
static int piece_of(EdView *v, u32 row, u16 pattr, u32 pos, Piece *p)
{
    const EdTab *b = table_of(v, row);
    const u32 end = tx_para_end(v->t, row);
    u32 at = row, to;
    int col;

    if (b == NULL || b->n == 0)
        return 0;
    pos = GUS_MIN(pos, end);
    for (col = 0; (to = cell_end(v, b, col, at, end)) < pos; col++)
        at = to + 1;
    return piece_at(v, b, pattr, at, end, col, 0, pos, p);
}

int ed_tall_sub(EdView *v, u32 row, u16 pattr, u32 pos)
{
    Piece p;

    if (ed_tall(v, pattr) != ED_ROW || !piece_of(v, row, pattr, pos, &p))
        return 0;
    return GUS_MIN(p.line + has_top(v, row), ED_SUBS - 1);
}

int ed_tall_col(EdView *v, const EdRow *r, u32 pos)
{
    const EdTab *b;
    Piece p;
    int n;

    if (ed_tall(v, r->pattr) != ED_ROW ||
        !piece_of(v, r->pos, r->pattr, pos, &p))
        return 0;
    b = v->tab;
    n = (int)GUS_MIN(pos - p.from, (u32)cell_width(b, p.col));
    return b->x[p.col] + 1 + PAD(b) + p.left + n;
}

/* The place in cell x of a line; for a rule the one next to it. */
u32 ed_tall_pos(EdView *v, const EdRow *r, int x)
{
    const EdTab *b;
    const u32 end = tx_para_end(v->t, r->pos);
    u32 at = r->pos;
    Piece p;
    int col, line, n;

    if (ed_tall(v, r->pattr) != ED_ROW)
        return at;
    b = table_of(v, at);
    if (b == NULL || b->n == 0)
        return at;
    for (col = 0; col < (int)b->n - 1 && x >= b->x[col + 1]; col++) {
        p.end = tx_cell_end(v->t, at);
        if (p.end >= end)
            break;
        at = p.end + 1;
    }
    line = GUS_MAX(0, (int)r->sub - has_top(v, r->pos));
    while (!piece_at(v, b, r->pattr, at, end, col, line, NO_TABLE, &p))
        line--;
    n = GUS_MAX(0, x - b->x[col] - 1 - PAD(b) - p.left);
    return GUS_MIN(p.from + (u32)n, p.to);
}

/* The edges of the cell pos is in; 0 if it is in no table. */
int ed_cell(EdView *v, u32 pos, u32 *from, u32 *to)
{
    u16 col;

    if (ed_tall(v, tx_para_attr(v->t, pos)) != ED_ROW)
        return 0;
    *from = tx_cell_at(v->t, pos, &col);
    *to = tx_cell_end(v->t, *from);
    return 1;
}

/* ================= painting ================= */

/* A rule: `over` and `under` say whether there are rows above and below. */
static void paint_rule(EdLine *l, const EdTab *b, int over, int under)
{
    const ScrAttr a = tui_text_attr(TUI_TA_DIM);
    int i;
    u8 ch;

    for (i = 0; i <= (int)b->n; i++) {
        if (!over)
            ch = (u8)(i == 0 ? SG_ULCORNER : i == (int)b->n ? SG_URCORNER
                      : SG_TTEE);
        else if (!under)
            ch = (u8)(i == 0 ? SG_LLCORNER : i == (int)b->n ? SG_LRCORNER
                      : SG_BTEE);
        else
            ch = (u8)(i == 0 ? SG_LTEE : i == (int)b->n ? SG_RTEE : SG_CROSS);
        ed_fill(l, b->x[i] - l->x, SG_HLINE, a);
        ed_fill(l, 1, ch, a);
    }
}

/* The value of a formula, at the right unless the column says otherwise. */
static void paint_value(EdLine *l, const EdTab *b, int col, u32 from, u32 to)
{
    EdView *v = l->v;
    char buf[64];
    const int w = cell_width(b, col);
    int n, sel = from >= l->s0 && from < l->s1 ? TUI_TA_SEL : 0;

    buf[0] = 0;
    v->hooks.cell(v->hooks.ctx, v, from, to, buf, sizeof buf);
    n = GUS_MIN((int)strlen(buf), w);
    ed_fill(l, b->align[col] == 1 ? 0 : b->align[col] == 2 ? (w - n) / 2
            : w - n, ' ', tui_attr(TR_TEXT));
    ed_put(l, (const u8 *)buf, n, tui_text_attr(l->style | sel));
}

static void paint_cells(EdLine *l, const EdRow *r, const EdTab *b, int line)
{
    EdView *v = l->v;
    const u32 end = tx_para_end(v->t, r->pos);
    const int edge = l->end;
    const ScrAttr a = tui_attr(TR_TEXT), dim = tui_text_attr(TUI_TA_DIM);
    u32 at = r->pos;
    Piece p;
    int col;

    for (col = 0; col < (int)b->n; col++) {
        ed_fill(l, 1, SG_VLINE, dim);
        ed_fill(l, PAD(b), ' ', a);
        l->end = GUS_MIN(edge, b->x[col + 1] - PAD(b));
        if (at <= end) {
            p.end = cell_end(v, b, col, at, end);
            if (has_value(v, at, p.end)) {
                if (line == 0)
                    paint_value(l, b, col, at, p.end);
            } else if (piece_at(v, b, r->pattr, at, end, col, line, NO_TABLE,
                                &p)) {
                ed_fill(l, p.left, ' ', a);
                if (p.from < p.to)
                    ed_ask_marks(l, p.from, p.to);
                (void)ed_paint_range(l, p.from, p.to);
                if (p.last && p.end >= l->s0 && p.end < l->s1)
                    ed_fill(l, 1, ' ', tui_text_attr(TUI_TA_SEL));
            }
            at = p.end + 1;
        }
        l->end = edge;
        ed_fill(l, b->x[col + 1] - l->x, ' ', a);
    }
    ed_fill(l, 1, SG_VLINE, dim);
}

static void paint_object(EdLine *l, const EdRow *r)
{
    EdView *v = l->v;
    char buf[160];
    const int sel = r->pos >= l->s0 && r->pos < l->s1;

    buf[0] = 0;
    if (ed_tall(v, r->pattr) == ED_OBJECT)
        (void)v->hooks.object(v->hooks.ctx, v,
                              tx_style_name(v->tx, r->pattr & TXP_STYLE),
                              r->pos, r->sub, buf, sizeof buf);
    else
        gus_strlcpy(buf, tui_str(STR_ED_TABLE), sizeof buf);
    ed_put(l, (const u8 *)buf, (int)strlen(buf),
           tui_text_attr(TUI_TA_DIM | (sel ? TUI_TA_SEL : 0)));
}

void ed_paint_tall(EdLine *l, const EdRow *r)
{
    EdView *v = l->v;
    const u32 next = tx_para_end(v->t, r->pos) + 1;
    const EdTab *b = NULL;
    const u8 kind = ed_tall(v, r->pattr);
    int top;

    if (kind != ED_OBJECT)
        b = table_of(v, r->pos);
    if (b == NULL || b->n == 0) {
        paint_object(l, r);
        return;
    }
    if (kind == ED_DEF) {
        paint_rule(l, b, 0, 1);
        return;
    }
    top = has_top(v, r->pos);
    if (top && r->sub == 0)
        paint_rule(l, b, 0, 1);
    else if (r->flags & ER_END)
        paint_rule(l, b, 1, next < tx_len(v->t) &&
                   tx_is_row(tx_para_attr(v->t, next)));
    else
        paint_cells(l, r, b, (int)r->sub - top);
}
