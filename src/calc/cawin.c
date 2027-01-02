/* cawin.c -- the window of a workbook: the grid, the cursor and the
 * selection, scrolling, the status line.
 *
 *     row 0     the entry line (caline.c)
 *     row 1     the letters of the columns
 *     others    cells, with the numbers of the rows at the left
 *
 * Rows that are hidden have no line (rowno). The window can have up to four
 * parts: some rows above and some columns at the left that stay (frozen, a
 * property of the sheet), or the same sheet twice, each part with a place of
 * its own (split, only of the window). Parts have a number: CP_UP and CP_LEFT
 * set or not. While nothing is split all is one part, number 0, because rows
 * and columns are in order.
 *
 * Making the text of a cell takes 20,000 to 40,000 cycles, so each row of the
 * screen is kept as text (CaLine). Moving the cursor only paints from it, and
 * scrolling moves it along; a cell that changes makes its part be done
 * again. */
#include "ca_ui.h"
#include "ca_rule.h"
#include "gusres.h"

CaWin *ca_wins;

/* ================= places ================= */

CaWin *ca_win_of(const CaDoc *d)
{
    CaWin *w;

    for (w = ca_wins; w != NULL && w->d != d; w = w->next)
        ;
    return w;
}

void ca_sel(const CaWin *w, FmRange *r)
{
    r->sheet = w->sheet;
    r->r0 = r->r1 = w->row;
    r->c0 = r->c1 = (u8)w->col;
    if (w->sel) {
        r->r0 = GUS_MIN(w->row, w->arow);
        r->r1 = GUS_MAX(w->row, w->arow);
        r->c0 = (u8)GUS_MIN(w->col, w->acol);
        r->c1 = (u8)GUS_MAX(w->col, w->acol);
    }
    if (w->whole & CW_ROWS) {
        r->c0 = 0;
        r->c1 = FM_COLS - 1;
    }
    if (w->whole & CW_COLS) {
        r->r0 = 0;
        r->r1 = FM_ROWS - 1;
    }
}

void ca_cell_at(const CaWin *w, FmCell *at)
{
    at->sheet = w->sheet;
    at->row = w->row;
    at->col = (u8)w->col;
}

/* What is shown as selected: while pointing, the cells pointed at. */
static void marked(const CaWin *w, FmRange *r)
{
    ca_sel(w, r);
    if (w->mode == CM_POINT)
        ca_range_set(r, w->sheet, GUS_MIN(w->prow, w->parow),
                     GUS_MIN(w->pcol, w->pacol), GUS_MAX(w->prow, w->parow),
                     GUS_MAX(w->pcol, w->pacol));
}

static CaSheet *sheet_of(const CaWin *w)
{
    return ca_sheet(w->d->b, w->sheet);
}

/* ---- the parts ---- */

/* The lines [*a, *b) and the shown columns [*i, *j) of a part. 0: there is no
 * such part. */
static int part_rows(const CaWin *w, int part, u16 *a, u16 *b)
{
    *a = (u16)(w->split & CP_UP && !(part & CP_UP) ? w->up : 0);
    *b = (u16)(part & CP_UP ? w->up - 1 : w->rows);
    return !(part & CP_UP) || (w->split & CP_UP);
}

static int part_cols(const CaWin *w, int part, u16 *i, u16 *j)
{
    *i = (u16)(w->split & CP_LEFT && !(part & CP_LEFT) ? w->fn : 0);
    *j = (u16)(part & CP_LEFT ? w->fn : w->ncols);
    return !(part & CP_LEFT) || (w->split & CP_LEFT);
}

/* Where shown column i - 1 ends: x of the next one, but for the divider. */
static u16 end_of(const CaWin *w, u16 i)
{
    return (u16)(w->vx[i] - (w->split & CP_LEFT && i == w->fn));
}

/* The line of a row in the part of the cursor, or -1. */
static int line_of(const CaWin *w, u16 row)
{
    u16 y, end;

    (void)part_rows(w, w->pane, &y, &end);
    for (; y < end && w->rowno[y] <= row; y++)
        if (w->rowno[y] == row)
            return y;
    return -1;
}

/* Which rows are shown where. */
static void rows_of(CaWin *w)
{
    const CaSheet *s = sheet_of(w);
    u16 i = 0, row;

    if (w->split & CP_UP) {
        w->ftop = ca_row_shown(s, w->ftop, 0);
        for (row = w->ftop; i + 1U < w->srow; i++) {
            w->rowno[i] = row;
            row = row < FM_ROWS ? ca_row_shown(s, (u16)(row + 1), 0) : row;
        }
        w->rowno[i++] = CA_DIVIDER;
    } else {
        for (row = 0; row < w->frow && i + 1U < w->rows; row++)
            if (!ca_hidden(s, row))
                w->rowno[i++] = row;
    }
    w->up = (u8)i;
    row = ca_row_shown(s, w->top, 0);
    if (row >= FM_ROWS)                 /* the last that show */
        row = ca_row_shown(s, w->top, 1);
    if (row < FM_ROWS)
        w->top = row;
    for (row = w->top; i < w->rows; i++) {
        w->rowno[i] = row;
        row = row < FM_ROWS ? ca_row_shown(s, (u16)(row + 1), 0) : row;
    }
}

/* Which columns are shown where. */
static void columns(CaWin *w)
{
    const CaSheet *s = sheet_of(w);
    u16 x = CA_LABEL, c, n = 0, wide;

    w->fn = 0;
    if (w->split & CP_LEFT) {           /* only whole ones, but for a first */
        for (c = w->fleft; n < CA_VCOLS / 2 && c < FM_COLS; c++) {
            wide = ca_col_width(s, c);
            if (n > 0 && x + wide >= w->swide)
                break;
            w->vcol[n] = (u8)c;
            w->vx[n++] = (u8)x;
            x = (u16)GUS_MIN(x + wide, w->width - 8U);
        }
        w->fn = (u8)n;
        x++;
    }
    c = w->fcol ? 0 : w->left;
    w->full = 0;
    while (n < CA_VCOLS && x < w->width && c < FM_COLS) {
        wide = ca_col_width(s, c);
        w->vcol[n] = (u8)c;
        w->vx[n++] = (u8)x;
        x = (u16)(x + wide);
        if (x <= w->width)
            w->full = (u8)n;
        c++;
        if (c == w->fcol && w->left > c)
            c = w->left;
    }
    w->ncols = (u8)n;
    w->vx[n] = (u8)GUS_MIN(x, w->width);
}

/* The first shown column of a part that is not before col. */
static u16 index_in(const CaWin *w, u16 col, int part)
{
    u16 i, end;

    (void)part_cols(w, part, &i, &end);
    for (; i < end && w->vcol[i] < col; i++)
        ;
    return i;
}

/* ================= lines ================= */

static void lines_free(CaWin *w)
{
    u16 i;

    for (i = 0; i < CA_VROWS; i++) {
        mem_pfree(w->line[i]);
        w->line[i] = NULL;
    }
}

static int lines_make(CaWin *w)
{
    u16 i;

    for (i = 0; i < w->rows; i++) {
        w->line[i] = mem_palloc((u16)(sizeof(CaLine) + 2 * w->width));
        if (w->line[i] == NULL) {
            w->rows = i;                /* a lower window, then */
            return i > 0 ? GE_OK : GE_NOMEM;
        }
        w->line[i]->text = (u8 *)(w->line[i] + 1);
        w->line[i]->bad = 1;
        w->line[i]->d0 = 1;
        w->line[i]->d1 = 0;
    }
    return GE_OK;
}

/* Everything is made and painted again. */
static void all_bad(CaWin *w)
{
    u16 i;

    columns(w);
    rows_of(w);
    for (i = 0; i < w->rows; i++)
        w->line[i]->bad = 1;
    tui_win_invalidate(w->win, 0, 1, 0, 0);
}

/* The characters from..n-1 of buf into a line, at x. */
static void put_chars(CaWin *w, CaLine *l, u16 x, const char *buf, u16 n,
                      u8 bits)
{
    u8 *to = l->text + x, *fl = to + w->width, c;

    if (x >= w->width)
        return;
    n = (u16)GUS_MIN(n, w->width - x);
    if (bits) {
        memset(fl, bits, n);
        l->marked = 1;
    }
    while (n--) {
        c = (u8)*buf++;
        *to++ = (u8)(c < ' ' ? ' ' : c);
    }
}

/* The rest of a text that is longer than its cell, shown column i: it goes on
 * over empty cells at its right. It is still in win_text. */
static void put_over(CaWin *w, CaLine *l, u16 i, u16 n, u8 bits)
{
    CaSheet *s = sheet_of(w);
    const u16 from = ca_col_width(s, w->vcol[i]);
    u16 room = from, k;

    for (k = (u16)(i + 1); k < w->ncols && room < n; k++) {
        if ((w->split & CP_LEFT && k == w->fn) || w->vcol[k] != w->vcol[k - 1] + 1 ||
            (l->info[k] & CI_FILLED))
            break;
        l->info[k] = CI_COVER;
        room = (u16)(room + ca_col_width(s, w->vcol[k]));
    }
    n = GUS_MIN(n, room);
    if (n > from)
        put_chars(w, l, (u16)(w->vx[i] + from), ca_room->win_text + from,
                  (u16)(n - from), bits);
}

/* Numbers as bars, SPARK, over the plain characters that stand for them: what
 * the screen has. The set of a PC has no bars of eight heights. */
static void put_bars(const CaWin *w, CaLine *l, u16 x, const char *s, u16 n)
{
    static const u8 marks[] = {
        ' ', '_', SG_LSHADE, SG_LSHADE, SG_SHADE, SG_SHADE, 0xB2, 0xB2,
        SG_BLOCK, ' '
    };

    if (scr_caps()->tier < 2 || !scr_caps()->line_draw)
        return;
    for (; n > 0 && x < w->width; n--, x++, s++)
        if (*s >= 1 && *s <= CA_SPARK_NONE)
            l->text[x] = marks[(u8)*s];
}

/* Puts the text of a cell into a line. Returns its length if it is longer
 * than the cell, or 0. */
static u16 put_cell(CaWin *w, CaSheet *s, CaLine *l, u16 i, const CaCell *c,
                    u8 *bits)
{
    char *const buf = ca_room->win_text;
    CaBook *b = w->d->b;
    const CaLook *look;
    const u16 wide = (u16)(i + 1U < w->ncols && i + 1U != w->fn &&
                           w->vcol[i + 1] ==
                           w->vcol[i] + 1 ? w->vx[i + 1] - w->vx[i]
                           : ca_col_width(s, w->vcol[i]));
    u16 x = w->vx[i], n, room, own = c->look;
    int num = c->v.type == FMV_INT || c->v.type == FMV_NUM;
    u8 align, *to;
    const char *from;

    if (own == 0 && s->cols)
        own = ca_look_at(s, w->vcol[i], 0);
    look = ca_look_get(b, own);
    if (num && look->general && look->bits == 0 && wide > 1 &&
        (!(c->flags & CE_FORMULA) || c->kind == FMK_PLAIN) &&
        x + wide <= w->width) {         /* most cells */
        room = (u16)(wide - 1);
        n = c->v.type == FMV_NUM ? fm_general(&c->v.u.n, room, buf)
            : (u16)(c->v.u.i >= 0 ? fm_utext((u32)c->v.u.i, buf)
                                  : gus_itoa(c->v.u.i, buf));
        if (n && n <= room) {
            to = l->text + x + (room - n);
            from = buf;
            do
                *to++ = (u8)*from++;
            while (--n);
            *bits = 0;
            return 0;
        }
    }

    /* A number has a blank behind it, to stand off from a text. */
    room = (u16)(num && wide > 1 ? wide - 1 : wide);
    n = ca_show(b, s, w->vcol[i], c, room, buf, FM_TEXT_MAX + 1, &align);
    *bits = (u8)(look->bits & CL_BOLD ? CF_BOLD : 0);
    if (n > room) {
        l->info[i] |= CI_WANTS;
        put_chars(w, l, x, buf, GUS_MIN(n, wide), *bits);
        return n;
    }
    if (align == FM_ALIGN_RIGHT)
        x = (u16)(x + room - n);
    else if (align == FM_ALIGN_CENTER)
        x = (u16)(x + (wide - n) / 2);
    put_chars(w, l, x, buf, n, *bits);
    if ((c->flags & CE_CODE) && c->v.type == FMV_TEXT && n > 0 &&
        look->general && (u8)c->v.u.t[0] <= CA_SPARK_NONE)
        put_bars(w, l, x, c->v.u.t, n);
    return 0;
}

/* Puts flags on the characters x0..x1-1; of two colours the first stays. */
static void put_flags(CaWin *w, CaLine *l, u16 x0, u16 x1, u8 flags)
{
    u8 *f = l->text + w->width + x0;

    l->marked = 1;
    for (; x0 < x1; x0++, f++)
        *f = (u8)(*f | (*f & CF_COLOR ? flags & ~CF_COLOR : flags));
}

/* 1 if a rule of this kind is about cells of the row. */
static int in_row(CaBook *b, int kind, u8 sheet, u16 row)
{
    const CaRule *q = NULL;

    while ((q = ca_rule_next(b, kind, sheet, q)) != NULL)
        if (row >= q->r.r0 && row <= q->r.r1)
            return 1;
    return 0;
}

/* What notes, conditional formats and checks add to a line: the shown columns
 * i0..i1. */
static void decorate(CaWin *w, CaLine *l, u16 row, u16 i0, u16 i1)
{
    CaBook *b = w->d->b;
    CaRule *q;
    FmCell at;
    u16 i, x, end;
    u8 f;
    int cond, note, valid;

    if (ca_rules(b) == NULL)
        return;
    cond = in_row(b, CR_COND, w->sheet, row);
    note = in_row(b, CR_NOTE, w->sheet, row);
    valid = w->marks && in_row(b, CR_VALID, w->sheet, row);
    if (!cond && !note && !valid)
        return;
    at.sheet = w->sheet;
    at.row = row;
    for (i = i0; i <= i1; i++) {
        at.col = w->vcol[i];
        x = w->vx[i];
        end = end_of(w, (u16)(i + 1));
        f = (u8)(cond ? ca_cond_flags(b, &at) : 0);
        if (valid && (q = ca_rule_at(b, CR_VALID, &at)) != NULL &&
            !ca_valid_cell(b, q, &at))
            f = (u8)((f & ~CF_COLOR) | CF_REVERSE | 8 << CF_COLOR_AT);
        if (f)
            put_flags(w, l, x, end, f);
        if (note && ca_rule_at(b, CR_NOTE, &at) != NULL && end > x) {
            if (l->text[end - 1] == ' ')
                l->text[end - 1] = SG_BULLET;
            else
                put_flags(w, l, (u16)(end - 1), end, CF_UNDER);
        }
    }
}

/* Makes the text of the shown columns i0..i1 of a line. */
static void make_part(CaWin *w, CaLine *l, u16 row, u16 i0, u16 i1)
{
    CaSheet *s = sheet_of(w);
    CaWalk walk;
    CaCell c;
    u16 i = i0, x = w->vx[i0], n = (u16)(w->vx[i1 + 1] - x);
    u16 over = 0, was = 0, r, col;      /* a longer text, in column `was` */
    u8 bits = 0;
    FmCell at;

    if (!l->bad) {
        memset(l->text + x, ' ', n);
        if (l->marked)
            memset(l->text + w->width + x, 0, n);
    }
    memset(l->info + i0, 0, (u16)(i1 - i0 + 1));
    if (s == NULL || s->st.cells == 0)
        return;
    ca_walk_at(&walk, &s->st, row, w->vcol[i0]);
    while (ca_walk(&walk, &r, &col, &c) && r == row) {
        while (i <= i1 && w->vcol[i] < col)
            i++;
        if (i > i1)
            break;
        if (w->vcol[i] != col ||
            (c.v.type == FMV_EMPTY && !(c.flags & CE_CODE)))
            continue;
        l->info[i] = CI_FILLED;
        if (over)
            put_over(w, l, was, over, bits);
        if (c.kind == FMK_UNKNOWN && (c.flags & CE_FORMULA) &&
            (c.v.type == FMV_INT || c.v.type == FMV_NUM)) {
            /* The first time. Nothing may be locked meanwhile. */
            ca_walk_end(&walk);
            at.sheet = w->sheet;
            at.row = row;
            at.col = (u8)col;
            c.kind = (u8)GUS_MAX(ca_kind_find(w->d->b, &at), FMK_PLAIN);
            ca_walk_at(&walk, &s->st, row, (u16)(col + 1));
        }
        c.code = NULL;
        over = put_cell(w, s, l, i, &c, &bits);
        was = i;
    }
    ca_walk_end(&walk);
    if (over)
        put_over(w, l, was, over, bits);
}

static void make_line(CaWin *w, CaLine *l, u16 row, u16 i0, u16 i1)
{
    /* The parts of a split window may have the same columns twice. */
    if (i0 < w->fn && i1 >= w->fn) {
        make_part(w, l, row, i0, (u16)(w->fn - 1));
        make_part(w, l, row, w->fn, i1);
    } else {
        make_part(w, l, row, i0, i1);
    }
    if (w->d->b->rules != NULL)
        decorate(w, l, row, i0, i1);
}

static void renew(CaWin *w, u16 i)
{
    CaLine *l = w->line[i];
    const u16 row = w->rowno[i];

    if (w->ncols == 0)
        return;
    if (l->bad) {
        memset(l->text, ' ', w->width);
        memset(l->text + w->width, 0, w->width);
        l->marked = 0;
        make_line(w, l, row, 0, (u16)(w->ncols - 1));
    } else if (l->d0 <= l->d1) {
        make_line(w, l, row, l->d0, l->d1);
    }
    l->bad = 0;
    l->d0 = 1;
    l->d1 = 0;
}

/* Cells of row line i, shown columns i0..i1, have changed: takes in what a
 * longer text may cover or uncover, and asks for painting. */
static void line_bad(CaWin *w, u16 i, u16 i0, u16 i1)
{
    CaLine *l = w->line[i];
    const u16 end = (u16)(i1 < w->fn ? w->fn : w->ncols);

    if (!l->bad) {
        if (i0 > 0 && (l->info[i0 - 1] & (CI_WANTS | CI_COVER)))
            i0--;
        while (i0 > 0 && (l->info[i0] & CI_COVER))
            i0--;
        while (i1 + 1U < end && !(l->info[i1 + 1] & CI_FILLED))
            i1++;
        if (l->d0 <= l->d1) {
            i0 = GUS_MIN(i0, l->d0);
            i1 = GUS_MAX(i1, l->d1);
        }
        l->d0 = (u8)i0;
        l->d1 = (u8)i1;
    }
    tui_win_invalidate(w->win, w->vx[i0], CA_HEAD + i,
                       w->vx[i1 + 1] - w->vx[i0], 1);
}

/* ================= painting ================= */

/* The cells of r in a part of the window: lines y0..y1-1, shown columns
 * i0..i1-1. */
static int area(const CaWin *w, const FmRange *r, int part, u16 *y0, u16 *y1,
                u16 *i0, u16 *i1)
{
    u16 y, end;

    if (!part_rows(w, part, &y, &end) || !part_cols(w, part, i0, i1))
        return 0;
    while (y < end && w->rowno[y] < r->r0)
        y++;
    *y0 = y;
    while (y < end && w->rowno[y] <= r->r1)
        y++;
    *y1 = y;
    *i0 = index_in(w, r->c0, part);
    *i1 = index_in(w, (u16)(r->c1 + 1), part);
    return *y0 < *y1 && *i0 < *i1;
}

void ca_paint_cells(CaWin *w, const FmRange *r)
{
    u16 y0, y1, i0, i1;
    int part;

    for (part = 0; part <= w->split; part++)
        if (area(w, r, part, &y0, &y1, &i0, &i1))
            tui_win_invalidate(w->win, w->vx[i0], CA_HEAD + y0,
                               end_of(w, i1) - w->vx[i0], y1 - y0);
}

/* The cells of r are made again. */
static void cells_bad(CaWin *w, const FmRange *r)
{
    u16 y0, y1, i0, i1;
    int part;

    for (part = 0; part <= w->split; part++)
        if (area(w, r, part, &y0, &y1, &i0, &i1))
            for (; y0 < y1; y0++)
                line_bad(w, y0, i0, (u16)(i1 - 1));
}

void ca_touched(void *ctx, const FmRange *r, int layout)
{
    CaDoc *d = ctx;
    CaWin *w;

    d->last = *r;
    if (ca_chart_windows)
        ca_chart_touched(d, r, layout);
    if (layout == CA_PROPERTY)
        return;
    for (w = ca_wins; w != NULL; w = w->next) {
        if (w->d != d)
            continue;
        if (layout)
            w->due = 2;                 /* and look at the sheet again */
        if (d->b->rules != NULL && (d->b->rules->wide || w->marks))
            w->cond_due = 1;
        if (r->sheet != w->sheet)
            continue;
        if (layout)
            all_bad(w);
        else
            cells_bad(w, r);
        if (w->row >= r->r0 && w->row <= r->r1 && w->col >= r->c0 &&
            w->col <= r->c1)
            w->line_due = 1;
    }
}

/* Formats that depend on other cells, and marks, after calculating. */
static void rules_due(CaWin *w)
{
    CaRule *q = NULL;

    w->cond_due = 0;
    while ((q = ca_rule_next(w->d->b, CR_COND, w->sheet, q)) != NULL)
        cells_bad(w, &q->r);
    while (w->marks &&
           (q = ca_rule_next(w->d->b, CR_VALID, w->sheet, q)) != NULL)
        cells_bad(w, &q->r);
}

void ca_marks(CaWin *w)
{
    w->marks = !w->marks;
    all_bad(w);
}

/* How characters with these CF_* look. Without colours a colour of the text
 * is bold, and one behind it is reverse. */
ScrAttr ca_flags_attr(u8 f, int sel)
{
    static const u8 colors[] = {
        SC_RED, SC_GREEN, SC_BROWN, SC_BLUE, SC_MAGENTA, SC_CYAN, SC_WHITE
    };
    const int c = f >> CF_COLOR_AT;
    const ScrAttr a = tui_text_attr((f & CF_BOLD ? TUI_TA_BOLD : 0) |
                                    (f & CF_UNDER ? TUI_TA_UNDER : 0) |
                                    (f & CF_DIM ? TUI_TA_DIM : 0) |
                                    (sel ? TUI_TA_SEL : 0));
    u8 color = SCR_ATTR_COLOR(a), mono = SCR_ATTR_MONO(a), k;

    if (c > 0 && c < 15) {
        mono |= c < 8 ? SCR_BOLD : SCR_REVERSE;
        k = colors[(c - 1) % 7];
        if (!sel && (c >= 8) != ((f & CF_REVERSE) != 0))
            color = SC_PAIR(k == SC_BLUE || k == SC_RED || k == SC_MAGENTA
                            ? SC_WHITE : SC_BLACK, k & 7);
        else if (!sel)              /* not every colour can be read on blue */
            color = SC_PAIR(k | 8, SC_BLACK);
    }
    if (f & CF_REVERSE) {
        if (sel)
            mono &= (u8)~SCR_REVERSE;
        else
            mono |= SCR_REVERSE;
        if (sel || c == 0)          /* turned round, dim would be unseen */
            color = SCR_ATTR_COLOR(tui_attr(sel ? TR_TEXT : TR_TEXT_SEL));
    }
    return SCR_ATTR(color, mono);
}

/* Characters x0..x1-1 of a line in one state of selection; 2: the cell of the
 * cursor in what is selected. */
static void put_part(CaWin *w, const CaLine *l, int y, u16 x0, u16 x1,
                     int sel)
{
    const u8 *t = l->text, *fl = l->text + w->width;
    u16 x;
    ScrAttr a;

    if ((!l->marked || sel == 2) && x0 < x1) {
        tw_putn(w->win, x0, y, t + x0, x1 - x0,
                sel == 2 ? tui_attr(TR_TEXT_HEAD)
                : sel ? tui_text_attr(TUI_TA_SEL) : tui_attr(TR_TEXT));
        return;
    }
    while (x0 < x1) {
        for (x = (u16)(x0 + 1); x < x1 && fl[x] == fl[x0]; x++)
            ;
        a = fl[x0] ? ca_flags_attr(fl[x0], sel) : sel ? tui_text_attr(TUI_TA_SEL)
                                             : tui_attr(TR_TEXT);
        tw_putn(w->win, x0, y, t + x0, x - x0, a);
        x0 = x;
    }
}

static void paint_line(CaWin *w, u16 i, int x0, int x1, const FmRange *sel,
                       const u16 *at)
{
    const u16 row = w->rowno[i];
    const int y = CA_HEAD + i;
    CaLine *l = w->line[i];
    char no[CA_LABEL + 1], num[6];
    int n;
    u16 a = (u16)GUS_MAX(x0, CA_LABEL), b = (u16)GUS_MIN(x1, w->width);
    u16 s0, s1, h0, h1, k;

    if (row == CA_DIVIDER) {
        tw_fill(w->win, 0, y, w->width, 1, SG_HLINE, tui_attr(TR_STATUS));
        return;
    }
    if (l->bad || l->d0 <= l->d1)
        renew(w, i);
    if (x0 < CA_LABEL) {
        memset(no, ' ', CA_LABEL);
        no[CA_LABEL] = 0;
        if (row < FM_ROWS) {
            n = fm_utext((u32)row + 1, num);
            memcpy(no + CA_LABEL - 1 - n, num, (u16)n);
        }
        if (row < FM_ROWS && w->d->b->rules != NULL)
            no[CA_LABEL - 1] = ca_fold_mark(w->d->b, w->sheet, row);
        if (no[CA_LABEL - 1] == 0)
            no[CA_LABEL - 1] = ' ';
        tw_puts(w->win, 0, y, no, tui_attr(TR_STATUS));
    }
    /* What is selected: at[0]..at[1] at the left of a divider, and
     * at[2]..at[3]. */
    for (k = 0; k < 4 && row >= sel->r0 && row <= sel->r1; k = (u16)(k + 2)) {
        s0 = GUS_MAX(at[k], a);
        s1 = GUS_MIN(at[k + 1], b);
        if (s0 >= s1)
            continue;
        put_part(w, l, y, a, s0, 0);
        h0 = h1 = s1;
        if (w->sel && row == w->row && w->mode == CM_READY) {
            n = (int)index_in(w, w->col, k ? 0 : CP_LEFT);
            if (n < (int)w->ncols && w->vcol[n] == w->col) {
                h0 = GUS_MIN(GUS_MAX(w->vx[n], s0), s1);
                h1 = GUS_MIN(GUS_MAX(w->vx[n + 1], h0), s1);
            }
        }
        put_part(w, l, y, s0, h0, 1);
        put_part(w, l, y, h0, h1, 2);
        put_part(w, l, y, h1, s1, 1);
        a = s1;
    }
    put_part(w, l, y, a, b, 0);
    if (w->fn > 0)
        tw_fill(w->win, w->vx[w->fn] - 1, y, 1, 1, SG_VLINE,
                tui_attr(TR_STATUS));
}

static void paint_heads(CaWin *w)
{
    const ScrAttr a = tui_attr(TR_STATUS);
    char name[4];
    u16 i, x, wide, n;

    tw_fill(w->win, 0, 1, w->width, 1, ' ', a);
    for (i = 0; i < w->ncols; i++) {
        x = w->vx[i];
        wide = (u16)GUS_MIN(ca_col_width(sheet_of(w), w->vcol[i]),
                            i < w->fn ? end_of(w, (u16)(i + 1)) - x
                                      : CA_WIDTH_MAX);
        n = (u16)fm_col_name(w->vcol[i], name);
        tw_puts(w->win, x + (wide > n ? (wide - n) / 2 : 0), 1, name, a);
    }
}

static void paint(TuiWin *win)
{
    CaWin *w = tui_win_data(win);
    FmRange sel;
    u16 at[4];
    int y0, y1, x0, x1, y;

    tw_dirty_rows(win, &y0, &y1);
    tw_dirty_cols(win, &x0, &x1);
    if (y0 == 0)
        ca_line_paint(w);
    if (y0 <= 1 && y1 > 1)
        paint_heads(w);
    marked(w, &sel);
    at[0] = at[1] = 0;
    if (w->split & CP_LEFT) {
        at[0] = w->vx[index_in(w, sel.c0, CP_LEFT)];
        at[1] = end_of(w, index_in(w, (u16)(sel.c1 + 1), CP_LEFT));
    }
    at[2] = w->vx[index_in(w, sel.c0, 0)];
    at[3] = w->vx[index_in(w, (u16)(sel.c1 + 1), 0)];
    for (y = GUS_MAX(y0, CA_HEAD); y < y1; y++)
        if (y - CA_HEAD < (int)w->rows)
            paint_line(w, (u16)(y - CA_HEAD), x0, x1, &sel, at);
        else
            tw_fill(win, 0, y, tui_win_width(win), 1, ' ',
                    tui_attr(TR_TEXT));
    if (w->peers)
        ca_peers_paint(w);
}

/* The terminal's cursor stands in the cell. */
void ca_cursor(CaWin *w)
{
    u16 row = w->row, col = w->col, i, end;
    int y;

    if (w->mode != CM_READY) {
        ca_line_cursor(w);
        return;
    }
    y = line_of(w, row);
    (void)part_cols(w, w->pane, &i, &end);
    i = index_in(w, col, w->pane);
    if (y < 0 || i >= end || w->vcol[i] != col)
        tui_win_cursor(w->win, 0, 0, 0);
    else
        tui_win_cursor(w->win, w->vx[i], CA_HEAD + y, 1);
}

/* ================= scrolling ================= */

static void reverse(CaLine **l, u16 n)
{
    CaLine *t;
    u16 i;

    for (i = 0; i < n / 2; i++) {
        t = l[i];
        l[i] = l[n - 1U - i];
        l[n - 1U - i] = t;
    }
}

/* The part of the cursor begins with row top. */
static void scroll_to(CaWin *w, u16 top)
{
    const CaSheet *s = sheet_of(w);
    const int upper = w->pane & CP_UP;
    const u16 was = upper ? w->ftop : w->top;
    const int down = top > was;
    CaLine **l;
    u16 i, n, by, a = 0, end, row;

    if (top == was)
        return;
    if (upper)
        w->ftop = top;
    else
        w->top = top;
    (void)part_rows(w, w->pane, &a, &end);
    if (!upper)
        a = w->up;
    /* How many lines it goes on, if a part stays. */
    row = down ? was : top;
    for (by = 0; by < end - a && row != (down ? top : was) && row < FM_ROWS;
         by++)
        row = ca_row_shown(s, (u16)(row + 1), 0);
    rows_of(w);
    n = (u16)(end - a);
    l = w->line + a;
    if (by >= n) {
        for (i = 0; i < n; i++)
            l[i]->bad = 1;
        tui_win_invalidate(w->win, 0, CA_HEAD + a, w->width, n);
        return;
    }
    i = (u16)(down ? by : n - by);
    reverse(l, i);
    reverse(l + i, (u16)(n - i));
    reverse(l, n);
    for (i = 0; i < by; i++)
        l[down ? n - 1U - i : i]->bad = 1;
    tui_win_scroll(w->win, CA_HEAD + a, CA_HEAD + end,
                   down ? (int)by : -(int)by);
}

static void bars(CaWin *w)
{
    CaSheet *s = sheet_of(w);
    u16 last = 0;

    /* The thumb stands for the rows used, or gone to. */
    if (s != NULL && s->st.n)
        last = (u16)GUS_MAX(100, w->row);
    tui_win_vscroll(w->win, w->top, last);
}

/* Another first column. What stays on the screen moves, in the lines as well;
 * the columns that come in are made, and those that a longer text covered
 * which has gone, or covers now. */
static void scroll_cols(CaWin *w, u16 left)
{
    const u16 f = index_in(w, w->fcol, 0), was = w->left, right = w->vx[w->ncols];
    const u16 x = w->fcol ? w->vx[f] : CA_LABEL, n = w->ncols;
    const int on = left > was;
    const CaSheet *s = sheet_of(w);
    CaLine *l;
    u16 i, k, by = 0, c, keep, to, from, d0, d1;

    for (c = GUS_MIN(left, was); c < GUS_MAX(left, was) && by < w->width; c++)
        by = (u16)(by + ca_col_width(s, c));
    k = (u16)(on ? left - was : was - left);
    w->left = left;
    if (w->split || x + by >= w->width || right < w->width || f + k >= n) {
        all_bad(w);
        return;
    }
    columns(w);
    if (f + k >= w->ncols || w->vx[w->ncols] < w->width) {
        all_bad(w);
        return;
    }
    keep = (u16)(w->width - x - by);
    from = (u16)(on ? x + by : x);
    to = (u16)(on ? x : x + by);
    tui_win_move(w->win, x, CA_HEAD - 1, w->width - x, w->rows + 1,
                 on ? (int)by : -(int)by, 0);
    /* The columns that come in, also those that were cut. */
    d0 = f;
    d1 = (u16)(f + k - 1);
    if (on) {
        d1 = (u16)(w->ncols - 1);
        for (d0 = d1; d0 > f && w->vx[d0] > x + keep; d0--)
            ;
    }
    for (i = 0; i < w->rows; i++) {
        l = w->line[i];
        if (l->bad)
            continue;
        if (l->d0 <= l->d1) {           /* it waits to be painted */
            l->bad = 1;
            tui_win_invalidate(w->win, 0, CA_HEAD + i, 0, 1);
            continue;
        }
        memmove(l->text + to, l->text + from, keep);
        memset(l->text + (on ? x + keep : x), ' ', by);
        if (l->marked) {
            memmove(l->text + w->width + to, l->text + w->width + from, keep);
            memset(l->text + w->width + (on ? x + keep : x), 0, by);
        }
        c = (u16)(GUS_MIN(n, w->ncols + (on ? k : 0)) - f - (on ? k : 0));
        c = (u16)GUS_MIN(c, w->ncols - f - (on ? 0 : k));
        memmove(l->info + f + (on ? 0 : k), l->info + f + (on ? k : 0), c);
        if (on && (l->info[f] & CI_COVER))
            line_bad(w, i, f, f);
        line_bad(w, i, d0, d1);
    }
}

/* The rows of the cursor's part that show row. */
static void show_row(CaWin *w, u16 row)
{
    const CaSheet *s = sheet_of(w);
    u16 a, end, n, off, top = w->pane & CP_UP ? w->ftop : w->top;

    (void)part_rows(w, w->pane, &a, &end);
    if (!(w->pane & CP_UP))
        a = w->up;
    n = (u16)(end - a);
    if ((!w->split && row < w->frow) || n == 0)
        return;
    if (row < top) {
        top = row;
    } else {
        off = (u16)(s->hide == NULL || row - top > 1000 ? row - top
                    : ca_rows_shown(s, top, row) - 1);
        /* A step scrolls by one row, a jump puts it in the middle. */
        if (off >= n)
            top = ca_row_step(s, row, (i16)(off < n + n / 2 ? 1 - (int)n
                                                            : -(int)(n / 2)));
    }
    scroll_to(w, top);
}

void ca_show_cell(CaWin *w, u16 row, u16 col)
{
    const int at_left = w->pane & CP_LEFT;
    u16 left = at_left ? w->fleft : w->left, i, end, wide;
    const CaSheet *s = sheet_of(w);

    show_row(w, row);
    if (col < w->fcol || w->ncols == 0)
        return;
    if (col < left) {
        left = col;
    } else {
        /* As far to the left as it goes with this column whole. */
        (void)part_cols(w, w->pane, &i, &end);
        i = index_in(w, col, w->pane);
        if (i >= (at_left ? end : w->full) || w->vcol[i] != col) {
            wide = (u16)(at_left ? w->swide - 1 - CA_LABEL
                         : w->split & CP_LEFT ? w->width - w->vx[w->fn]
                         : w->width - CA_LABEL);
            for (i = 0; i < w->fcol; i++)
                wide = (u16)(wide - GUS_MIN(wide, ca_col_width(s, i)));
            end = left;
            left = col;
            wide = (u16)(wide - GUS_MIN(wide, ca_col_width(s, col)));
            while (left > end && left > w->fcol &&
                   ca_col_width(s, (u16)(left - 1)) <= wide) {
                left--;
                wide = (u16)(wide - ca_col_width(s, left));
            }
        }
    }
    if (at_left) {
        if (left != w->fleft) {
            w->fleft = left;
            all_bad(w);
        }
    } else if (left != w->left) {
        scroll_cols(w, left);
    }
}

/* ================= the cursor ================= */

/* The cursor leaves a cell, or comes to it: only the colour is another one. */
static void recolor(CaWin *w, const FmRange *r, int sel)
{
    u16 y0, y1, i0, i1;
    const CaLine *l;

    if (w->split || !area(w, r, 0, &y0, &y1, &i0, &i1)) {
        ca_paint_cells(w, r);
        return;
    }
    l = w->line[y0];
    if (l->bad || l->marked || l->d0 <= l->d1)
        ca_paint_cells(w, r);
    else
        tui_win_recolor(w->win, w->vx[i0], CA_HEAD + y0,
                        w->vx[i1] - w->vx[i0], 1,
                        sel ? tui_text_attr(TUI_TA_SEL) : tui_attr(TR_TEXT));
}

/* The part of repaint_sel() for more than one cell. */
static void repaint_area(CaWin *w, const FmRange *was, const FmRange *now)
{
    FmRange r;

    if (now->c0 == was->c0 && now->c1 == was->c1 &&
        (now->r0 == was->r0 || now->r1 == was->r1)) {
        /* only rows differ, at one end */
        if (now->r0 == was->r0 && now->r1 == was->r1)
            return;
        r = *now;
        if (now->r0 == was->r0) {
            r.r0 = (u16)(GUS_MIN(now->r1, was->r1) + 1);
            r.r1 = GUS_MAX(now->r1, was->r1);
        } else {
            r.r0 = GUS_MIN(now->r0, was->r0);
            r.r1 = (u16)(GUS_MAX(now->r0, was->r0) - 1);
        }
        ca_paint_cells(w, &r);
        return;
    }
    ca_paint_cells(w, was);
    ca_paint_cells(w, now);
}

/* The cursor goes to this cell: it has a look of its own in a selection. */
static void paint_ends(CaWin *w, const FmRange *old, u16 row, u16 col)
{
    FmRange r;

    ca_paint_cells(w, old);
    ca_range_set(&r, w->sheet, row, col, row, col);
    ca_paint_cells(w, &r);
}

/* Paints what is selected now and was not, or the other way round. */
static void repaint_sel(CaWin *w, const FmRange *was)
{
    FmRange now;

    marked(w, &now);
    if (now.r0 == now.r1 && now.c0 == now.c1 && was->r0 == was->r1 &&
        was->c0 == was->c1) {
        if (now.r0 != was->r0 || now.c0 != was->c0) {
            recolor(w, was, 0);
            recolor(w, &now, 1);
        }
        return;
    }
    repaint_area(w, was, &now);
}

/* The row, or if it is hidden the next one that shows. */
static u16 row_near(const CaWin *w, u16 row, int up)
{
    const CaSheet *s = sheet_of(w);
    u16 k = ca_row_shown(s, row, up);

    if (k >= FM_ROWS)
        k = ca_row_shown(s, row, !up);
    return k < FM_ROWS ? k : row;
}

void ca_goto(CaWin *w, u16 row, u16 col, int extend)
{
    FmRange was, old;
    const int had = w->sel;

    ca_range_set(&old, w->sheet, w->row, w->col, w->row, w->col);
    row = GUS_MIN(row, FM_ROWS - 1);
    row = row_near(w, row, row < w->row);
    col = GUS_MIN(col, FM_COLS - 1);
    marked(w, &was);
    if (!extend) {
        w->sel = w->whole = w->extend = 0;
    } else if (!w->sel) {
        w->sel = 1;
        w->arow = w->row;
        w->acol = w->col;
    }
    w->row = row;
    w->col = col;
    if (w->sel && row == w->arow && col == w->acol)
        w->sel = 0;
    repaint_sel(w, &was);
    if (had || w->sel)
        paint_ends(w, &old, row, col);
    ca_show_cell(w, row, col);
    w->line_due = w->due = 1;
    ca_cursor(w);
}

void ca_select(CaWin *w, const FmRange *r)
{
    FmRange was;

    if (r->sheet != w->sheet)
        ca_sheet_to(w, r->sheet);
    marked(w, &was);
    w->row = row_near(w, r->r0, 0);
    w->col = r->c0;
    w->arow = GUS_MAX(r->r1, w->row);
    w->acol = r->c1;
    w->sel = w->row != w->arow || r->c0 != r->c1;
    w->whole = 0;
    if (w->sel && r->c0 == 0 && r->c1 == FM_COLS - 1)
        w->whole |= CW_ROWS;
    if (w->sel && r->r0 == 0 && r->r1 == FM_ROWS - 1)
        w->whole |= CW_COLS;
    w->extend = 0;
    repaint_sel(w, &was);
    ca_show_cell(w, w->row, w->col);
    w->line_due = w->due = 1;
    ca_cursor(w);
}

/* Frozen rows and columns are a property of the sheet: "rows columns". */
static void read_freeze(CaWin *w)
{
    const char *s = ca_prop(w->d->b, w->sheet, "freeze");
    i32 rows = 0, cols = 0;
    int n;

    if (s != NULL) {
        n = gus_atoi(s, &rows);
        if (n > 0 && s[n] == ' ')
            (void)gus_atoi(s + n + 1, &cols);
    }
    if (w->split)
        rows = cols = 0;
    /* Something must be left to move. */
    w->frow = (u16)(rows < 0 || rows + 3 > (i32)w->rows ? 0 : rows);
    w->fcol = (u16)(cols < 0 || cols > 20 ? 0 : cols);
    w->top = GUS_MAX(w->top, w->frow);
    w->left = GUS_MAX(w->left, w->fcol);
}

void ca_sheet_to(CaWin *w, u8 sheet)
{
    if (ca_sheet(w->d->b, sheet) == NULL)
        return;
    w->sheet = sheet;
    w->row = w->col = w->top = w->left = 0;
    w->sel = w->whole = w->extend = 0;
    w->ftop = w->fleft = 0;
    read_freeze(w);
    all_bad(w);
    w->line_due = w->due = 1;
    bars(w);
    ca_cursor(w);
}

/* ---- a split window ---- */

int ca_split(CaWin *w)
{
    u16 i, end;
    int y;

    w->due |= 1;
    if (w->split) {
        /* The part with the cursor stays. */
        if (w->pane & CP_UP)
            w->top = w->ftop;
        if (w->pane & CP_LEFT)
            w->left = w->fleft;
        w->split = w->pane = 0;
        read_freeze(w);
        all_bad(w);
        ca_show_cell(w, w->row, w->col);
        ca_cursor(w);
        return GE_OK;
    }
    y = line_of(w, w->row);
    i = index_in(w, w->col, 0);
    end = i < w->ncols ? w->vx[i] : 0;
    if (w->frow || w->fcol)             /* the titles go on as the first part */
        w->ftop = w->fleft = 0;
    else {
        w->ftop = w->top;
        w->fleft = w->left;
    }
    if (y > 0 && y + 3 <= (int)w->rows) {
        w->split |= CP_UP;
        w->srow = (u16)(y + 1);
    }
    if (end > CA_LABEL && end + 8 < w->width) {
        w->split |= CP_LEFT;
        w->swide = (u16)(end + 1);
    }
    if (w->split == 0 && w->rows >= 7) {        /* no place given: in half */
        w->split = CP_UP;
        w->srow = (u16)(w->rows / 2);
    }
    if (w->split == 0) {
        tui_status_msg(tui_str(STR_CA_NO_SPLIT));
        return GE_RANGE;
    }
    w->pane = 0;
    if (w->split & CP_UP)
        w->top = w->row;
    if (w->split & CP_LEFT)
        w->left = w->col;
    read_freeze(w);
    all_bad(w);
    ca_show_cell(w, w->row, w->col);
    ca_cursor(w);
    return GE_OK;
}

int ca_pane_next(CaWin *w)
{
    static const u8 order[4] = { CP_UP | CP_LEFT, CP_UP, CP_LEFT, 0 };
    u16 a, b, i, j;
    int k;

    if (w->split == 0) {
        tui_status_msg(tui_str(STR_CA_NOT_SPLIT));
        return GE_NOTFOUND;
    }
    for (k = 0; order[k] != w->pane; k++)
        ;
    do
        k = (k + 1) & 3;
    while (order[k] & ~w->split);
    w->pane = order[k];
    /* To a cell that is there. */
    (void)part_rows(w, w->pane, &a, &b);
    (void)part_cols(w, w->pane, &i, &j);
    if (line_of(w, w->row) >= 0 && w->col >= w->vcol[i] &&
        w->col <= w->vcol[j - 1])
        ca_goto(w, w->row, w->col, 0);
    else
        ca_goto(w, w->rowno[a], w->vcol[i], 0);
    return GE_OK;
}

/* ---- jumps ---- */

static int filled(CaWin *w, u16 row, u16 col)
{
    FmRange r;
    FmCell at;
    u8 flags;

    ca_range_set(&r, w->sheet, row, col, row, col);
    at.sheet = w->sheet;
    at.row = row;
    at.col = (u8)col;
    return ca_st_next(&sheet_of(w)->st, &r, &at, CA_FILLED, &flags);
}

/* The last filled cell above a row in a column, or the first row. */
static u16 filled_above(CaWin *w, u16 row, u16 col)
{
    FmRange r;
    FmCell at;
    u32 step = 32;
    u16 end = row, found = 0;
    int any;
    u8 flags;

    while (end > 0) {
        ca_range_set(&r, w->sheet, (u16)(end > step ? end - step : 0), col,
                     (u16)(end - 1), col);
        at.sheet = w->sheet;
        at.row = r.r0;
        at.col = (u8)col;
        for (any = 0; at.row <= r.r1 &&
                 ca_st_next(&sheet_of(w)->st, &r, &at, CA_FILLED, &flags);
             at.row++) {
            any = 1;
            found = at.row;
        }
        if (any)
            return found;
        end = r.r0;
        step <<= 3;
    }
    return 0;
}

/* To the end of a block of filled cells, or to the next one. */
static void jump(CaWin *w, int dr, int dc, int extend)
{
    const u16 last = (u16)(dr ? FM_ROWS - 1 : FM_COLS - 1);
    FmRange r;
    FmCell at;
    u16 row = w->row, col = w->col, p = dr ? row : col;
    int on;
    u8 flags;

#define AT(p) filled(w, dr ? (p) : row, dr ? col : (p))
    if (dr + dc > 0) {
        if (p == last)
            return;
        on = AT(p) && AT((u16)(p + 1));
        if (on) {
            while (p < last && AT((u16)(p + 1)))
                p++;
        } else {
            ca_range_set(&r, w->sheet, dr ? (u16)(p + 1) : row,
                         dr ? col : (u16)(p + 1), dr ? last : row,
                         dr ? col : last);
            at.sheet = w->sheet;
            at.row = r.r0;
            at.col = r.c0;
            p = ca_st_next(&sheet_of(w)->st, &r, &at, CA_FILLED, &flags)
                ? dr ? at.row : at.col : last;
        }
    } else {
        if (p == 0)
            return;
        on = AT(p) && AT((u16)(p - 1));
        if (on)
            while (p > 0 && AT((u16)(p - 1)))
                p--;
        else if (dr)
            p = filled_above(w, p, col);
        else
            for (p--; p > 0 && !AT(p); p--)
                ;
    }
#undef AT
    ca_goto(w, dr ? p : row, dr ? col : p, extend);
}

int ca_move_command(CaWin *w, u16 cmd)
{
    static const u16 cmds[][2] = {
        { CMD_EDIT_LEFT, CMD_EDIT_SELECT_LEFT },
        { CMD_EDIT_RIGHT, CMD_EDIT_SELECT_RIGHT },
        { CMD_EDIT_UP, CMD_EDIT_SELECT_UP },
        { CMD_EDIT_DOWN, CMD_EDIT_SELECT_DOWN },
        { CMD_EDIT_WORDLEFT, CMD_EDIT_SELECT_WORDLEFT },
        { CMD_EDIT_WORDRIGHT, CMD_EDIT_SELECT_WORDRIGHT },
        { CMD_EDIT_PARAUP, CMD_EDIT_SELECT_PARAUP },
        { CMD_EDIT_PARADOWN, CMD_EDIT_SELECT_PARADOWN },
        { CMD_EDIT_PAGEUP, CMD_EDIT_SELECT_PAGEUP },
        { CMD_EDIT_PAGEDOWN, CMD_EDIT_SELECT_PAGEDOWN },
        { CMD_EDIT_HOME, CMD_EDIT_SELECT_HOME },
        { CMD_EDIT_END, CMD_EDIT_SELECT_END },
        { CMD_EDIT_TOP, CMD_EDIT_SELECT_TOP },
        { CMD_EDIT_BOTTOM, CMD_EDIT_SELECT_BOTTOM }
    };
    const CaSheet *s = sheet_of(w);
    u16 page, row = w->row, col = w->col, i, top, a;
    FmRange r;
    FmCell at;
    int ext;
    u8 flags;

    for (i = 0; i < GUS_COUNT(cmds); i++)
        if (cmd == cmds[i][0] || cmd == cmds[i][1])
            break;
    if (i == GUS_COUNT(cmds))
        return 0;
    ext = cmd == cmds[i][1] || w->extend;
    (void)part_rows(w, w->pane, &a, &page);
    page = (u16)GUS_MAX(page - (w->pane & CP_UP ? 0 : w->up) - 1, 1);
    top = w->pane & CP_UP ? w->ftop : w->top;
    switch (cmds[i][0]) {
    case CMD_EDIT_LEFT:
        col = (u16)(col ? col - 1 : 0);
        break;
    case CMD_EDIT_RIGHT:
        col++;
        break;
    case CMD_EDIT_UP:
        row = ca_row_step(s, row, -1);
        break;
    case CMD_EDIT_DOWN:
        row = ca_row_step(s, row, 1);
        break;
    case CMD_EDIT_WORDLEFT:
        jump(w, 0, -1, ext);
        return 1;
    case CMD_EDIT_WORDRIGHT:
        jump(w, 0, 1, ext);
        return 1;
    case CMD_EDIT_PARAUP:
        jump(w, -1, 0, ext);
        return 1;
    case CMD_EDIT_PARADOWN:
        jump(w, 1, 0, ext);
        return 1;
    case CMD_EDIT_PAGEUP:
        /* The rows shown and the cursor move together. */
        if (row >= w->frow)
            scroll_to(w, GUS_MAX(ca_row_step(s, top, (i16)-(int)page),
                                 w->frow));
        row = ca_row_step(s, row, (i16)-(int)page);
        break;
    case CMD_EDIT_PAGEDOWN:
        if (row >= w->frow && top + 2UL * page < FM_ROWS)
            scroll_to(w, ca_row_step(s, top, (i16)page));
        row = ca_row_step(s, row, (i16)page);
        break;
    case CMD_EDIT_HOME:
        col = w->fcol <= col ? w->fcol : 0;
        break;
    case CMD_EDIT_END:
        ca_range_set(&r, w->sheet, row, 0, row, FM_COLS - 1);
        at.sheet = w->sheet;
        at.row = row;
        at.col = 0;
        col = 0;
        while (ca_st_next(&sheet_of(w)->st, &r, &at, CA_FILLED, &flags)) {
            col = at.col;
            if (at.col == FM_COLS - 1)
                break;
            at.col++;
        }
        break;
    case CMD_EDIT_TOP:
        row = w->frow;
        col = w->fcol;
        break;
    case CMD_EDIT_BOTTOM:
        if (ca_st_used(&sheet_of(w)->st, CA_FILLED, &r)) {
            row = r.r1;
            col = r.c1;
        } else {
            row = col = 0;
        }
        break;
    }
    ca_goto(w, row, col, ext);
    return 1;
}

/* ================= title and status line ================= */

void ca_titles(const CaDoc *d)
{
    char name[OS_NAME_MAX], own[APP_TITLE_MAX];
    CaWin *w;

    if (ca_chart_windows)
        ca_chart_titles(d);
    for (w = ca_wins; w != NULL && w->d != d; w = w->next)
        ;
    if (w == NULL)
        return;
    ca_doc_name(d, name, sizeof name);
    app_doc_title(d->doc, own, sizeof own);
    tui_win_caption(w->win, d, name, doc_read_only(d->doc), own);
}

void ca_status_due(const CaDoc *d)
{
    CaWin *w;

    for (w = ca_wins; w != NULL; w = w->next)
        if (w->d == d && w->due == 0)
            w->due = 1;
}

static void hint(void)
{
    static const u16 cmds[] = {
        CMD_APP_HELP, CMD_CALC_EDIT, CMD_EDIT_GOTO, 0
    };

    app_hint(STR_CA_HINT, KC_CALC, cmds);
}

u16 ca_fhelp_ms = CA_FHELP_MS;

/* 1 if the helper may have something to show: the cursor is behind a word or
 * between parentheses. Behind a whole formula it has not. */
static int helper_has(const CaWin *w)
{
    u16 i;
    int deep = 0;

    for (i = 0; i < w->cur; i++) {
        if (w->text[i] == '"' || w->text[i] == '\'')
            return 1;                   /* it looks itself */
        deep += (w->text[i] == '(') - (w->text[i] == ')');
    }
    return deep > 0 || gus_isalnum((u8)w->text[w->cur - 1]) ||
           w->text[w->cur - 1] == '_' || w->text[w->cur - 1] == '.';
}

/* The text has changed: is the helper to be asked now? Its code is in an overlay:
 * only for a formula, or to close it, and not before a pause in typing unless it
 * is there already. */
static int helper_now(CaWin *w)
{
    u32 t;

    if (w->fhelp == NULL && ((w->mode != CM_ENTER && w->mode != CM_EDIT) ||
                             w->same || w->text[0] != '=')) {
        w->fh_due = 0;
        return 0;
    }
    if (w->fhelp == NULL && !w->fh_on) {
        if (!tui_quiet())               /* asked again then; no look at the clock */
            return 0;
        t = tui_still();
        if (t < ca_fhelp_ms) {
            tui_idle_in((u16)(ca_fhelp_ms - t));
            return 0;
        }
        if (w->cur == 0 || !helper_has(w)) {
            w->fh_due = 0;
            return 0;
        }
    }
    return 1;
}

static int idle(TuiWin *win)
{
    CaWin *w = tui_win_data(win);
    CaBook *const b = w->d->b;

    if (!tui_background() && ca_calc_needed(b))
        tui_idle_in(0);             /* the user waits for the values */
    if (w->due == 2) {              /* sheets, rows or columns differ */
        w->due = 1;
        if (sheet_of(w) == NULL) {
            if (w->mode != CM_READY)
                ca_line_cancel(w);
            ca_sheet_to(w, b->order[0]);
        } else {
            read_freeze(w);
            all_bad(w);
            ca_cursor(w);
        }
    }
    if (w->line_due && w->mode == CM_READY) {
        w->line_due = 0;
        ca_line_fill(w);
        ca_paint_line(w, 0);
        bars(w);
        if ((b->rules != NULL || b->lite) && tui_win_active() == win)
            ca_hint(w);
    }
    if (w->cond_due && !ca_calc_needed(b))
        rules_due(w);
    if ((w->due | w->fh_due) && tui_win_active() == win) {
        if (w->fh_due && helper_now(w))
            ca_fhelp_idle(w);
        if (w->due) {
            ca_stat_show(w, 0);
            w->sum_due = w->sel;
        }
        w->due = 0;
    }
    if (w->sum_due && tui_quiet() && !ca_calc_needed(b)) {
        w->sum_due = 0;
        if (tui_win_active() == win)
            ca_stat_show(w, 1);
    }
    return 0;
}

/* ================= the window class ================= */

int ca_can_edit(CaWin *w)
{
    if (!doc_read_only(w->d->doc))
        return 1;
    tui_status_msg(tui_str(STR_ED_READONLY));
    return 0;
}

static int place(CaWin *w)
{
    int h = tui_win_height(w->win) - CA_HEAD, wide = tui_win_width(w->win);
    int rc;

    lines_free(w);
    w->width = (u16)GUS_MAX(GUS_MIN(wide, 250), CA_LABEL + 1);
    w->rows = (u16)GUS_MAX(GUS_MIN(h, CA_VROWS), 1);
    rc = lines_make(w);
    if (rc != GE_OK) {
        lines_free(w);
        w->rows = 0;
    }
    if (w->split & CP_UP && w->srow + 2U > w->rows)
        w->split &= (u8)~CP_UP;
    if (w->split & CP_LEFT && w->swide + 8U > w->width)
        w->split &= (u8)~CP_LEFT;
    w->pane &= w->split;
    read_freeze(w);
    all_bad(w);
    if (w->rows > 0)
        ca_show_cell(w, w->row, w->col);
    ca_paint_line(w, 0);
    ca_cursor(w);
    return rc;
}

/* The status line belongs to the active document window; a dialog leaves it
 * as it is. */
static void leave_status(CaWin *w)
{
    TuiWin *now = tui_win_active(), *u;

    for (u = tui_win_first(); u != NULL && u != now; u = tui_win_next(u))
        ;
    if (now == NULL || u != NULL)
        tui_status_info("");
    tui_status_hint("");
    w->seen = 0;
    tui_status_note(NULL);
}

/* The part of the window with line y goes n rows on, and the cursor stays in its
 * cell: that may leave the screen until a key comes. */
static void wheel(CaWin *w, int y, int n)
{
    const u8 pane = w->pane;
    u16 top, least;

    w->pane = (u8)((pane & CP_LEFT) |
                   (w->split & CP_UP && y - CA_HEAD < (int)w->up ? CP_UP : 0));
    least = (u16)(w->pane & CP_UP ? 0 : w->frow);
    top = ca_row_step(sheet_of(w), w->pane & CP_UP ? w->ftop : w->top, (i16)n);
    top = GUS_MIN(top, (u16)(FM_ROWS - w->rows));
    scroll_to(w, GUS_MAX(top, least));
    w->pane = pane;
    bars(w);
    ca_cursor(w);
}

static void mouse(CaWin *w, const TuiEvent *ev)
{
    FmRange r;
    u16 i, y;

    if ((ev->mouse != SM_PRESS && ev->mouse != SM_MOVE) ||
        ev->button != 1 || ev->x < 0 || ev->y < 0)
        return;
    if (ev->y == 0) {
        if (w->mode == CM_READY && ev->mouse == SM_PRESS)
            ca_line_begin(w, CM_EDIT, 0);
        return;
    }
    if (w->mode != CM_READY && (ev->mouse == SM_MOVE || !ca_line_accept(w)))
        return;                     /* a double click that shakes, or refused */
    for (i = 0; i + 1 < w->ncols && w->vx[i + 1] <= ev->x; i++)
        ;
    y = (u16)GUS_MAX(ev->y - CA_HEAD, 0);
    if (y >= w->rows || w->ncols == 0 || w->rowno[y] >= FM_ROWS)
        return;
    if (ev->mouse == SM_PRESS && ev->y > 1 && ev->x == CA_LABEL - 1 &&
        ca_fold_mark(w->d->b, w->sheet, w->rowno[y])) {
        ca_goto(w, w->rowno[y], w->col, 0);
        (void)ca_command(w, CMD_CALC_FOLD, NULL);
        return;
    }
    if (ev->mouse == SM_PRESS)
        w->pane = (u8)((w->split & CP_UP && y < w->up ? CP_UP : 0) |
                       (i < w->fn ? CP_LEFT : 0));
    if (ev->y == 1 || ev->x < CA_LABEL) {
        ca_range_set(&r, w->sheet, ev->y == 1 ? 0 : w->rowno[y],
                     ev->x < CA_LABEL ? 0 : w->vcol[i],
                     ev->y == 1 ? FM_ROWS - 1 : w->rowno[y],
                     ev->x < CA_LABEL ? FM_COLS - 1 : w->vcol[i]);
        ca_select(w, &r);
        return;
    }
    if (ev->mouse == SM_PRESS && tui_twice && w->mode == CM_READY && !w->sel &&
        w->rowno[y] == w->row && w->vcol[i] == w->col) {
        ca_line_begin(w, CM_EDIT, 0);
        return;
    }
    ca_goto(w, w->rowno[y], w->vcol[i],
            ev->mouse == SM_MOVE || w->extend);
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    CaWin *w = tui_win_data(win);
    u16 key = ev->key;

    switch (ev->type) {
    case TUI_EV_PEERS:
        return ca_peers(w, key);
    case TUI_EV_RESIZE:
        if (w->fhelp != NULL)
            ca_fhelp_close(w);
        w->fh_due = 1;
        if (place(w) != GE_OK)
            tui_status_msg(tui_str(STR_ED_NOMEM));
        w->due = 1;
        return 1;
    case TUI_EV_FOCUS:
        hint();
        w->due = 1;
        return 1;
    case TUI_EV_BLUR:
        if (w->fhelp != NULL)
            ca_fhelp_close(w);
        leave_status(w);
        return 1;
    case TUI_EV_MOUSE:
        w->d->asked = 0;
        mouse(w, ev);
        return 1;
    case TUI_EV_SCROLL:
        wheel(w, ev->y, (i16)key);
        return 1;
    case TUI_EV_KEY:
        if (w->mode != CM_READY)
            return ca_line_key(w, key);
        if (key == SK_ESC && (w->sel || w->extend)) {
            ca_goto(w, w->row, w->col, 0);
            w->due = 1;
            return 1;
        }
        if (key == SK_ENTER || key == SK_KP_ENTER)
            ca_goto(w, ca_row_step(sheet_of(w), w->row, 1), w->col, 0);
        else if (key == (SK_ENTER | SK_SHIFT))
            ca_goto(w, ca_row_step(sheet_of(w), w->row, -1), w->col, 0);
        else if (key == SK_TAB)
            ca_goto(w, w->row, (u16)(w->col + 1), 0);
        else if (key == (SK_TAB | SK_SHIFT))
            ca_goto(w, w->row, (u16)(w->col ? w->col - 1 : 0), 0);
        else
            return 0;
        return 1;
    case TUI_EV_CHAR:
        w->d->asked = 0;
        if (w->mode != CM_READY)
            ca_line_char(w, key);
        else if (key >= ' ' && ca_can_edit(w))
            ca_line_begin(w, CM_ENTER, key);
        ca_cursor(w);
        return 1;
    case TUI_EV_TAG:
        w->d->asked = 0;
        tui_tag_did = ca_can_edit(w) ? ca_line_tag(w) : TUI_TAG_TOLD;
        ca_cursor(w);
        return 1;
    case TUI_EV_LINE:
        ca_ln(w, key);
    }
    return 0;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    CaWin *w = tui_win_data(win);
    int rc;

    w->d->asked = 0;            /* the user goes on working */
    if (w->mode == CM_READY && ca_move_command(w, cmd))
        return GE_OK;
    rc = ca_command(w, cmd, arg);
    /* The window may be gone. */
    for (w = ca_wins; w != NULL; w = w->next)
        if (w->win == win)
            ca_cursor(w);
    return rc;
}

static u8 cmd_state(TuiWin *win, u16 cmd)
{
    return ca_cmd_state(tui_win_data(win), cmd);
}

/* Leaving GUS asks about every workbook itself (camain.c). */
static int can_close(TuiWin *win)
{
    CaWin *w = tui_win_data(win);

    if (w->mode != CM_READY && !ca_line_accept(w))
        return 0;
    return w->d->views > 1 || ca_doc_ask(w->d);
}

static void destroy(TuiWin *win)
{
    CaWin *w = tui_win_data(win), **p;
    CaDoc *d = w->d;

    if (d->views == 1)
        ca_charts_close(d);
    if (tui_win_active() == win)
        tui_status_info("");
    for (p = &ca_wins; *p != NULL; p = &(*p)->next)
        if (*p == w) {
            *p = w->next;
            break;
        }
    if (w->fhelp != NULL)
        ca_fhelp_close(w);
    lines_free(w);
    mem_pfree(w);
    d->views--;
    ca_doc_release(d);
}

static const TuiWinClass calc_class = {
    "calc", KC_CALC, MENU_CALC, paint, event, command, cmd_state,
    can_close, destroy, idle
};

int ca_win_open(CaDoc *d, CaWin **out)
{
    CaWin *w = mem_pcalloc(sizeof *w);
    int rc;

    *out = NULL;
    if (w == NULL)
        return GE_NOMEM;
    w->d = d;
    w->sheet = d->b->order[0];
    w->due = w->line_due = 1;
    w->win = tui_win_open(&calc_class, "", 0, 0, 0, 0, TW_DOC, w);
    if (w->win == NULL) {
        mem_pfree(w);
        return GE_NOMEM;
    }
    d->views++;
    w->next = ca_wins;
    ca_wins = w;
    rc = place(w);
    if (rc != GE_OK) {
        d->views++;             /* the caller releases the document */
        (void)tui_win_close(w->win);
        d->views--;
        return rc;
    }
    ca_titles(d);
    *out = w;
    return GE_OK;
}

void ca_paint_line(CaWin *w, int from)
{
    tui_win_invalidate(w->win, from, 0, tui_win_width(w->win) - from, 1);
}
