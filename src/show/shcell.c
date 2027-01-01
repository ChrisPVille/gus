/* shcell.c -- a slide in character cells (SH-2): on the screen and on
 * printers of fixed pitch.
 *
 * The text of a slide consists of UNITS, which appear one after the other
 * when it is presented: a paragraph with the list items below it, a line of a
 * table, a block of code, an object. A FLOW sets them into a rectangle, or
 * only counts the lines. Where things go depends on the whole slide, so
 * nothing moves when a unit appears.
 *
 * Drawing runs in steps, a paragraph each (ShDraw), for idle time and print
 * jobs; an object is one step, however long its module takes. */
#include "sh_int.h"
#include <string.h>

#define BIG_LINES SH_BIG_LINES
#define MAX_COLS SH_CELL_COLS
#define OBJ_LINES 5             /* an object should have so many */
#define NONE 0xFF

typedef ShFlow Flow;

/* ================= the canvas ================= */

int sh_canvas_new(ShCanvas *c, int cols, int rows)
{
    const u32 size = (u32)cols * (u32)rows;

    c->ch = c->was = NULL;
    c->shown = 0;
    if (size * 2 > MEM_BLOCK_MAX || cols > 255 || rows > 255)
        return GE_TOOBIG;
    c->ch = (u8 *)mem_palloc((u16)(size * 2));
    if (c->ch == NULL)
        return GE_NOMEM;
    c->look = c->ch + (u16)size;
    c->cols = (u8)cols;
    c->rows = (u8)rows;
    sh_canvas_clear(c);
    return GE_OK;
}

void sh_canvas_free(ShCanvas *c)
{
    mem_pfree(c->ch);
    mem_pfree(c->was);
    c->ch = c->was = NULL;
    c->shown = 0;
}

void sh_canvas_clear(ShCanvas *c)
{
    const u16 n = (u16)(c->cols * c->rows);

    memset(c->ch, ' ', n);
    memset(c->look, 0, n);
    c->next = 0;
}

void sh_put(ShCanvas *c, int x, int y, u8 ch, u8 look)
{
    u16 at;

    if (x < 0 || y < 0 || x >= c->cols || y >= c->rows)
        return;
    at = (u16)(y * c->cols + x);
    c->ch[at] = ch;
    c->look[at] = look;
}

void sh_putn(ShCanvas *c, int x, int y, const u8 *s, int n, u8 look)
{
    u16 at;

    if (x < 0) {
        s -= x;
        n += x;
        x = 0;
    }
    n = GUS_MIN(n, c->cols - x);
    if (n <= 0 || y < 0 || y >= c->rows)
        return;
    at = (u16)(y * c->cols + x);
    memcpy(c->ch + at, s, (u16)n);
    memset(c->look + at, look, (u16)n);
}

static void hline(ShCanvas *c, int x, int y, int w, u8 ch, u8 look)
{
    const int x1 = GUS_MIN(x + w, (int)c->cols);
    u16 at;

    x = GUS_MAX(x, 0);
    if (x >= x1 || y < 0 || y >= c->rows)
        return;
    at = (u16)(y * c->cols + x);
    memset(c->ch + at, ch, (u16)(x1 - x));
    memset(c->look + at, look, (u16)(x1 - x));
}

static void box(ShCanvas *c, int x, int y, int w, int h, u8 look)
{
    int i;

    hline(c, x + 1, y, w - 2, SG_HLINE, look);
    hline(c, x + 1, y + h - 1, w - 2, SG_HLINE, look);
    for (i = y + 1; i < y + h - 1; i++) {
        sh_put(c, x, i, SG_VLINE, look);
        sh_put(c, x + w - 1, i, SG_VLINE, look);
    }
    sh_put(c, x, y, SG_ULCORNER, look);
    sh_put(c, x + w - 1, y, SG_URCORNER, look);
    sh_put(c, x, y + h - 1, SG_LLCORNER, look);
    sh_put(c, x + w - 1, y + h - 1, SG_LRCORNER, look);
}

/* 1 if row y is not on the screen as it is on the canvas. */
static int row_differs(const ShCanvas *c, int y)
{
    const u16 at = (u16)(y * c->cols), size = (u16)(c->cols * c->rows);

    return (c->old[y >> 3] & (1 << (y & 7))) ||
           memcmp(c->ch + at, c->was + at, c->cols) != 0 ||
           memcmp(c->look + at, c->was + size + at, c->cols) != 0;
}

int sh_canvas_show(TuiWin *w, ShCanvas *c, int x0, int rows)
{
    const u16 size = (u16)(c->cols * c->rows);
    u16 at;
    int y;

    if (c->was == NULL) {
        c->was = (u8 *)mem_palloc((u16)(size * 2));
        c->shown = 0;
        if (c->was == NULL) {   /* all at once, then */
            tui_win_invalidate(w, x0, 0, 0, c->rows);
            return 0;
        }
    }
    if (!c->shown) {
        memset(c->old, 0xFF, sizeof c->old);
        c->shown = 1;
        c->next = 0;
    }
    for (y = c->next; y < c->rows; y++) {
        if (!row_differs(c, y))
            continue;
        if (rows-- == 0) {
            c->next = (u8)y;
            return 1;
        }
        at = (u16)(y * c->cols);
        memcpy(c->was + at, c->ch + at, c->cols);
        memcpy(c->was + size + at, c->look + at, c->cols);
        c->old[y >> 3] &= (u8)~(1 << (y & 7));
        tui_win_invalidate(w, x0, y, 0, 1);
    }
    c->next = c->rows;
    return 0;
}

int sh_canvas_moved(ShCanvas *c)
{
    sh_canvas_keep(c);
    memset(c->old, 0xFF, sizeof c->old);
    c->next = 0;
    return c->was != NULL;
}

void sh_canvas_keep(ShCanvas *c)
{
    const u16 size = (u16)(c->cols * c->rows);

    if (c->was != NULL)
        return;
    c->was = (u8 *)mem_palloc((u16)(size * 2));
    if (c->was == NULL)
        return;
    memcpy(c->was, c->ch, (u16)(size * 2));
    memset(c->old, 0, sizeof c->old);
    c->shown = 1;
}

static u8 solid[32];             /* what full cells consist of */

static void paint_solid(TuiWin *w, int x, int y, int n, ScrAttr a)
{
    int k;

    for (; n > 0; n -= k, x += k) {
        k = GUS_MIN(n, (int)sizeof solid);
        tw_putn(w, x, y, solid, k, a);
    }
}

void sh_canvas_paint(TuiWin *w, const ShCanvas *c, const ShTheme *t, int x0)
{
    const int width = tui_win_width(w);
    const u8 *all = c->was != NULL && c->shown ? c->was : c->ch;
    const u8 *ch, *start, *from, *p, *end;
    /* Most cells are plain, and most others like those before them. */
    const ScrAttr text = sh_attr(t, 0);
    ScrAttr a = text;
    u8 last = 0, look;
    int y, y1, x;

    memset(solid, scr_caps()->tier < 2 ? ' ' : SG_BLOCK, sizeof solid);
    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        if (y >= c->rows) {
            if (x0 == 0)
                tw_fill(w, 0, y, width, y1 - y, ' ', text);
            return;
        }
        if (all != c->ch && (c->old[y >> 3] & (1 << (y & 7))))
            continue;           /* its turn comes (sh_canvas_show) */
        ch = all + (u16)(y * c->cols);
        p = start = ch + (u16)(c->cols * c->rows);
        end = p + c->cols;
        while (p < end) {
            from = p;
            look = *p;
            do
                p++;
            while (p < end && *p == look);
            if (look != last) {
                last = look;
                a = look ? sh_attr(t, look) : text;
            }
            x = (int)(from - start);
            if (look & SHL_SOLID)
                paint_solid(w, x0 + x, y, (int)(p - from), a);
            else
                tw_putn(w, x0 + x, y, ch + x, (int)(p - from), a);
        }
        if (width > x0 + c->cols)
            tw_fill(w, x0 + c->cols, y, width - x0 - c->cols, 1, ' ', text);
    }
}

/* ================= text ================= */

static u8 look_of(u16 attr)
{
    return (u8)((attr & TXA_BOLD ? SHL_BOLD : 0) |
                (attr & TXA_ITALIC ? SHL_ITALIC : 0) |
                (attr & (TXA_UNDER | TXA_SUG_INS) ? SHL_UNDER : 0) |
                (attr & TXA_MONO ? SHL_MONO : 0) |
                (attr & (TXA_NOTE | TXA_SUG_DEL | TXA_RAW | TXA_STRIKE)
                 ? SHL_DIM : 0));
}

/* Draws the characters from .. end-1 as one line. */
static void put_chars(const Flow *f, int x, int y, u32 from, u32 end,
                      u8 look)
{
    u8 buf[64], *p, *q;
    const int x0 = x, x1 = f->x + f->w;
    u16 n, attr;

    while (from < end && x < x1) {
        n = tx_run(f->k->tx->text, from, buf,
                   (u16)GUS_MIN(end - from, sizeof buf), &attr);
        if (n == 0)
            return;
        from += n;
        for (p = buf; n > 0; p = q) {
            for (q = p; n > 0 && *q != '\t'; q++)
                n--;
            sh_putn(f->c, x, y, p, (int)GUS_MIN(q - p, x1 - x),
                    (u8)(look | look_of(attr)));
            x += (int)(q - p);
            if (n > 0) {
                x += 8 - (x - x0) % 8;
                q++;
                n--;
            }
        }
    }
}

/* The row of the canvas for the next line, -1 if it is not shown. */
static int next_row(Flow *f)
{
    const int r = f->line++ - f->skip;

    return f->c != NULL && r >= 0 && r < f->h ? f->y + r : -1;
}

/* Sets a paragraph from cell `indent` on. align: -1, 0 centred, 1. */
static void put_para(Flow *f, const ShPara *p, int indent, int align,
                     u8 look)
{
    const u16 w = (u16)GUS_MAX(f->w - indent, 4);
    u32 pos = p->from, next;
    u16 cells;
    int y, x;

    do {
        next = tx_wrap_line(f->k->tx->text, pos, w, w, &cells);
        y = next_row(f);
        if (y >= 0) {
            x = f->x + indent;
            if (align >= 0)
                x += (w - (int)cells) / (align ? 1 : 2);
            put_chars(f, x, y, pos, GUS_MIN(next, p->end), look);
        }
        pos = next;
    } while (pos <= p->end);
}

/* Code keeps its lines; what is too long is cut. */
static void put_code(Flow *f, const ShPara *p)
{
    const int y = next_row(f);

    if (y < 0)
        return;
    put_chars(f, f->x, y, p->from, p->end, SHL_MONO);
    if (p->end - p->from > (u32)f->w)
        f->lost = 1;
}

/* ---- lists ---- */

/* Writes the number of the next item of this level, "3." or "c.". */
u16 sh_number(Flow *f, int level, char *buf)
{
    const u16 no = ++f->num[level];
    int i;

    for (i = level + 1; i < 3; i++)
        f->num[i] = 0;
    if (level == 1 && no <= 26)
        return gus_fmt(buf, 8, "%c.", 'a' + no - 1);
    return gus_fmt(buf, 8, "%u.", (unsigned)no);
}

static void put_item(Flow *f, const ShPara *p)
{
    static const u8 marks[3] = { SG_BULLET, '-', '.' };
    const int level = SK_LEVEL(p->kind), step = f->w < 40 ? 2 : 3;
    const int indent = 1 + (level + 1) * step;
    const int row = f->line - f->skip;
    char no[8];
    u16 n = 0;

    if ((p->kind & SK_WHAT) == SK_OL)
        n = sh_number(f, level, no);
    else
        f->num[level] = 0;
    if (f->c != NULL && row >= 0 && row < f->h) {
        if (n > 0)
            sh_putn(f->c, GUS_MAX(f->x + indent - 1 - n, f->x), f->y + row,
                    (const u8 *)no, n, SHL_MARK);
        else
            sh_put(f->c, f->x + indent - 2, f->y + row, marks[level],
                   SHL_MARK);
    }
    put_para(f, p, indent, -1, 0);
}

/* ---- tables ---- */

/* The next cell of a row of n bytes from *at; returns its length. */
static u16 cell(const u8 *s, u16 n, u16 *at)
{
    u16 k = 0;

    while (*at + k < n && s[*at + k] != '\t')
        k++;
    *at = (u16)(*at + k + 1);
    return k;
}

static int is_number(const u8 *s, u16 n)
{
    int digits = 0;

    for (; n > 0; n--, s++)
        if (gus_isdigit(*s))
            digits = 1;
        else if (*s >= 128 || strchr(" .,+-%$()", *s) == NULL)
            return 0;
    return digits;
}

#define ROW_MAX 256            /* bytes of a row that are looked at */

/* Widths of the columns of the table that starts here. */
static void columns(Flow *f, u32 pos)
{
    u8 rowbuf[ROW_MAX];
    ShPara p;
    u16 n, at, len, i;
    int all;

    memset(f->col, 0, sizeof f->col);
    f->ncols = 0;
    while (sh_para(f->k, &pos, f->to, &p) &&
           (p.kind == SK_TR || p.kind == SK_TH)) {
        n = tx_read(f->k->tx->text, p.from, rowbuf,
                    (u16)GUS_MIN(p.end - p.from, sizeof rowbuf));
        for (at = i = 0; at <= n && i < MAX_COLS; i++) {
            len = cell(rowbuf, n, &at);
            f->col[i] = (u8)GUS_MAX(f->col[i], GUS_MIN(len, 200));
        }
        f->ncols = (u8)GUS_MAX(f->ncols, i);
    }
    /* The widest give way until all fit, two cells between them. */
    for (all = 0, i = 0; i < f->ncols; i++)
        all += f->col[i] + 2;
    for (all -= 2 + f->w; all > 0; all--) {
        for (at = i = 0; i < f->ncols; i++)
            if (f->col[i] > f->col[at])
                at = i;
        if (f->col[at] <= 1)
            break;
        f->col[at]--;
    }
}

static void put_row(Flow *f, const ShPara *p)
{
    const u8 look = (u8)(p->kind == SK_TH ? SHL_BOLD : 0);
    u8 rowbuf[ROW_MAX];
    u16 n, at, from, len, i;
    int x, y, w;

    if (f->last != SK_TR && f->last != SK_TH)
        columns(f, p->from);
    if (p->kind == SK_TR && f->last == SK_TH) {
        y = next_row(f);
        for (w = -2, i = 0; i < f->ncols; i++)
            w += f->col[i] + 2;
        if (y >= 0)
            hline(f->c, f->x, y, w, SG_HLINE, SHL_MARK);
    }
    y = next_row(f);
    if (y < 0)
        return;
    n = tx_read(f->k->tx->text, p->from, rowbuf,
                (u16)GUS_MIN(p->end - p->from, sizeof rowbuf));
    for (x = f->x, at = i = 0; at <= n && i < f->ncols; i++) {
        from = at;
        len = cell(rowbuf, n, &at);
        w = f->col[i];
        if (len > (u16)w) {
            sh_putn(f->c, x, y, rowbuf + from, w - 1, look);
            sh_put(f->c, x + w - 1, y, SG_ELLIPSIS, SHL_DIM);
            f->lost = 1;
        } else {
            sh_putn(f->c, is_number(rowbuf + from, len) ? x + w - (int)len
                                                        : x,
                    y, rowbuf + from, (int)len, look);
        }
        x += w + 2;
    }
}

/* ---- objects ---- */

static void put_object(Flow *f, const ShPara *p)
{
    char *buf;
    const ShObjType *t;
    ShObject ob;
    const int row = f->y + f->line - f->skip, h = f->obj;
    u16 n;

    f->line += h;
    f->objects++;
    if (f->c == NULL || row < f->y || row + h > f->y + f->h || h < 3)
        return;
    ob.deck = f->deck;
    buf = mem_palloc(SH_OBJ_TEXT);
    if (buf == NULL)
        return;
    t = sh_object(f->k->tx, p, buf, SH_OBJ_TEXT, &ob);
    if (t == NULL || t->cells == NULL ||
        t->cells(&ob, f->c, f->x, row, f->w, h) != GE_OK) {
        box(f->c, f->x, row, f->w, h, SHL_MARK);
        n = tx_read(f->k->tx->text, p->from, (u8 *)buf,
                    (u16)GUS_MIN(p->end - p->from, SH_OBJ_TEXT));
        n = (u16)GUS_MIN((int)n, f->w - 4);
        sh_putn(f->c, f->x + (f->w - (int)n) / 2, row + (h - 1) / 2,
                (const u8 *)buf, (int)n, SHL_DIM);
    }
    mem_pfree(buf);
}

/* ================= units ================= */

/* Whether a paragraph begins a unit. */
int sh_begins(const Flow *f, const ShPara *p)
{
    const u8 what = (u8)(p->kind & SK_WHAT);

    if (f->unit == 0)
        return 1;
    if (f->joined || what == SK_CAPTION)
        return 0;
    if ((what == SK_LI || what == SK_OL) && SK_LEVEL(p->kind) > 0)
        return 0;
    if (what == SK_CODE)
        return f->last != SK_CODE;
    if (what == SK_TR || what == SK_TH)
        return f->last != SK_TH;
    return 1;
}

/* Sets the next paragraph. 0 if it is not to be shown any more. */
static int flow_para(Flow *f, const ShPara *p)
{
    const u8 what = (u8)(p->kind & SK_WHAT);

    if (p->kind == SK_NOTE)
        return 1;
    if (sh_begins(f, p)) {
        if (f->unit == f->units)
            return 0;
        /* The lines of a table stand together, and above the first unit of
         * a column there is no gap. */
        if (f->last != NONE && !(what == SK_TR && f->last == SK_TR)) {
            f->gaps++;
            f->line += f->gap;
        }
        f->unit++;
    }
    if (what != SK_LI && what != SK_OL)
        memset(f->num, 0, sizeof f->num);
    switch (what) {
    case SK_LI:
    case SK_OL:
        put_item(f, p);
        break;
    case SK_QUOTE:
        put_para(f, p, 4, -1, SHL_ITALIC);
        break;
    case SK_CODE:
        put_code(f, p);
        break;
    case SK_TR:
    case SK_TH:
        put_row(f, p);
        break;
    case SK_CAPTION:
        put_para(f, p, 0, 0, SHL_DIM);
        break;
    case SK_OBJECT:
        put_object(f, p);
        break;
    default:
        put_para(f, p, 0, f->layout == SL_TITLE ? 0
                 : f->layout == SL_QUOTE ? 1 : -1, 0);
    }
    f->joined = (u8)(SH_TOGETHER(p->attr) != 0);
    f->last = p->kind;
    return 1;
}

/* Begins to set the text from .. to-1. */
static void flow_begin(Flow *f, u32 from, u32 to)
{
    f->pos = from;
    f->to = to;
    f->last = NONE;
    f->joined = 0;
    memset(f->num, 0, sizeof f->num);
}

/* Sets its next paragraph: 0 if there is none that is to be shown. */
static int flow_step(Flow *f)
{
    ShPara p;

    return sh_para(f->k, &f->pos, f->to, &p) && flow_para(f, &p);
}

/* Where the second column starts: at a paragraph with a break before it,
 * else in the middle of the units. */
u32 sh_split(ShDeck *k, const ShSlide *s)
{
    Flow f;
    ShPara p;
    u32 pos = s->body;
    u16 all = 0, pass;

    for (pass = 0; pass < 2; pass++) {
        memset(&f, 0, sizeof f);
        f.last = NONE;
        for (pos = s->body; sh_para(k, &pos, s->to, &p); ) {
            if (p.kind == SK_NOTE)
                continue;
            if ((p.attr & TXP_BREAK) && f.unit > 0)
                return p.from;
            if (sh_begins(&f, &p) && ++f.unit > (all + 1) / 2 && pass)
                return p.from;
            f.joined = (u8)(SH_TOGETHER(p.attr) != 0);
            f.last = p.kind;
        }
        all = f.unit;
    }
    return s->to;
}

/* ================= titles ================= */

/* Breaks the title into lines of w cells in block letters. d->big is their
 * number, 0 if it does not fit. */
static void break_big(ShDraw *d, int w, u16 most)
{
    const u8 *s = (const u8 *)d->title;
    u16 from = 0, end, k;

    d->big = 0;
    while (from < d->tlen) {
        if (d->big == most) {
            d->big = 0;
            return;
        }
        d->at[d->big++] = from;
        for (end = 0, k = from; k <= d->tlen; k++)
            if (k == d->tlen || s[k] == ' ') {
                if (sh_big_width(s + from, (u16)(k - from)) > w + 1)
                    break;
                end = k;
            }
        if (end == 0) {         /* a word is too wide */
            d->big = 0;
            return;
        }
        for (from = end; from < d->tlen && s[from] == ' '; from++)
            ;
    }
    d->at[d->big] = d->tlen;
}

static void draw_big(const ShDraw *d, int x, int y, int w, int center)
{
    const u8 *s = (const u8 *)d->title;
    u16 n;
    int i;

    for (i = 0; i < d->big; i++, y += SH_BIG_ROWS + 1) {
        n = (u16)(d->at[i + 1] - d->at[i]);
        while (n > 0 && s[d->at[i] + n - 1] == ' ')
            n--;
        sh_big_draw(d->c, center ? x + (w - sh_big_width(s + d->at[i], n)) / 2
                                 : x, y, s + d->at[i], n, SHL_TITLE);
    }
}

/* Rows of the title in block letters. */
static int big_rows(const ShDraw *d)
{
    return d->big * (SH_BIG_ROWS + 1) - 1;
}

/* The title as text; returns its lines. c NULL: only counts them. */
static int draw_plain(ShCanvas *c, ShDeck *k, const ShSlide *s, int x, int y,
                      int w, int h, int align)
{
    static Flow f;
    ShPara p;
    u32 pos = s->from;

    memset(&f, 0, sizeof f);
    f.c = c;
    f.k = k;
    f.x = x;
    f.y = y;
    f.w = w;
    f.h = h;
    if (sh_para(k, &pos, s->to, &p))
        put_para(&f, &p, 0, align, SHL_TITLE | SHL_BOLD);
    return f.line;
}

/* The line at the foot: the title of the deck and the number. */
static void draw_foot(ShCanvas *c, int x, int y, int w, ShDeck *k, u16 no)
{
    const char *title = tx_prop_get(k->tx, "title");
    char buf[16];
    const int n = (int)gus_fmt(buf, sizeof buf, "%u/%u", (unsigned)no + 1,
                               (unsigned)sh_count(k));

    if (title != NULL)
        sh_putn(c, x, y, (const u8 *)title,
                (int)GUS_MIN(strlen(title), (u16)GUS_MAX(w - n - 2, 0)),
                SHL_DIM);
    sh_putn(c, x + w - n, y, (const u8 *)buf, n, SHL_DIM);
}

/* ================= a slide ================= */

#define D_HEAD 0                /* frame, foot, the title's letters */
#define D_COUNT 1               /* the lines of the whole text */
#define D_PLACE 2               /* where all goes; the title */
#define D_SKIP 3                /* the lines of what is to be shown */
#define D_TEXT 4
#define D_DONE 5

/* Begins to count lines, or to draw the text, from the first column on. */
static void first_column(ShDraw *d, ShCanvas *c)
{
    d->f.c = c;
    d->f.line = d->f.gaps = 0;
    d->f.unit = 0;
    d->f.objects = 0;
    d->col = 0;
    flow_begin(&d->f, d->s.body, d->split);
}

/* Counts a paragraph; 1 while there are more. In two columns the lines are
 * those of the longer one in the end. */
static int count_step(ShDraw *d)
{
    Flow *f = &d->f;
    int both;

    if (flow_step(f))
        return 1;
    if (d->split >= d->s.to)
        return 0;
    if (d->col == 0) {
        d->col = 1;
        d->lines = f->line;
        d->gaps = f->gaps;
        f->line = f->gaps = 0;
        flow_begin(f, d->split, d->s.to);
        return 1;
    }
    both = GUS_MAX(d->lines + d->gaps, f->line + f->gaps);
    f->line = GUS_MAX(d->lines, f->line);
    f->gaps = both - f->line;
    return 0;
}

static void head(ShDraw *d)
{
    ShCanvas *c = d->c;
    const ShSlide *s = &d->s;
    const int side = d->w >= 60 ? 4 : d->w >= 30 ? 2 : 1;
    Flow *f = &d->f;
    int x = d->x, y = d->y, w = d->w, h = d->h;

    if (d->theme->frame && w > 20 && h > 8) {
        box(c, x, y, w, h, SHL_MARK);
        x++;
        y++;
        w -= 2;
        h -= 2;
    }
    d->x = f->x = x + side;
    d->w = f->w = w - 2 * side;
    f->y = y + (h >= 12);
    f->h = h - (h >= 12);
    f->layout = s->layout;
    if (h >= 12 && s->layout != SL_TITLE) {
        f->h -= 2;
        draw_foot(c, f->x, y + h - 1, f->w, f->k, s->no);
    }
    d->tlen = sh_title(f->k, s, d->title, sizeof d->title);
    d->big = 0;
    if ((d->theme->big || s->layout == SL_TITLE) && w >= 40 &&
        d->tlen < SH_TITLE_MAX - 1)
        break_big(d, d->w, (u16)(s->layout == SL_TITLE ? BIG_LINES : 2));
    d->split = s->to;
    if (s->layout == SL_TWO) {
        f->w = (w - 2 * side - 3) / 2;
        d->split = sh_split(f->k, s);
    }
}

/* The title of a title slide, with the text below it in the middle. */
static void place_middle(ShDraw *d)
{
    Flow *f = &d->f;
    const int text = f->line;
    int rows, top;

    if (d->big && d->big * (SH_BIG_ROWS + 1) + 1 + text > f->h)
        d->big = 0;
    rows = d->big ? big_rows(d)
                  : draw_plain(NULL, f->k, &d->s, 0, 0, f->w, 99, 0);
    top = GUS_MAX((f->h - rows - 2 - text) / 2, 0);
    if (d->big)
        draw_big(d, f->x, f->y + top, f->w, 1);
    else
        (void)draw_plain(d->c, f->k, &d->s, f->x, f->y + top, f->w,
                         f->h - top, 0);
    top += rows + 2;
    f->gap = 0;
    f->y += top;
    f->h -= top;
    d->cut = (u8)(text > f->h);
}

/* The title, and the room below it for lines and objects. */
static void place_body(ShDraw *d)
{
    Flow *f = &d->f;
    int lines = f->line, room;
    const int all = lines + f->objects * OBJ_LINES;
    int rows = d->big ? big_rows(d) : 0;

    if (d->big && rows + 2 + all > f->h) {
        break_big(d, d->w, 1);  /* one line may still do */
        rows = SH_BIG_ROWS;
        if (rows + 2 + all > f->h)
            d->big = 0;
    }
    if (d->big)
        draw_big(d, d->x, f->y, d->w, 0);
    else if (d->s.titled)
        rows = draw_plain(d->c, f->k, &d->s, d->x, f->y, d->w, f->h, -1);
    if (d->s.titled) {
        if (d->theme->rule)
            hline(d->c, d->x, f->y + rows, d->w, SG_HLINE, SHL_MARK);
        rows += rows + 2 + all <= f->h ? 2 : 1;
    }
    f->y += rows;
    f->h = room = f->h - rows;
    if (f->objects)
        f->obj = (u8)GUS_MAX((room - lines) / f->objects, 3);
    lines += f->objects * f->obj;
    f->gap = (u8)(lines + f->gaps <= room);
    d->cut = (u8)(lines > room);
    if (d->s.layout == SL_QUOTE && lines + f->gap * f->gaps < room)
        f->y += (room - lines - f->gap * f->gaps) / 2;
}

void sh_draw_begin(ShDraw *d, ShCanvas *c, int x, int y, int w, int h,
                   ShDeck *k, const ShSlide *s, const char *deck, u16 units)
{
    memset(d, 0, sizeof *d);
    d->c = c;
    d->s = *s;
    d->theme = sh_theme(k->tx);
    d->x = x;
    d->y = y;
    d->w = w;
    d->h = h;
    d->units = units;
    d->f.k = k;
    d->f.deck = deck;
}

int sh_draw_step(ShDraw *d)
{
    Flow *f = &d->f;

    switch (d->phase) {
    case D_HEAD:
        head(d);
        f->units = SH_ALL;
        first_column(d, NULL);
        d->phase = D_COUNT;
        break;
    case D_COUNT:
        if (!count_step(d))
            d->phase = D_PLACE;
        break;
    case D_PLACE:
        d->phase = D_TEXT;
        if (d->s.layout == SL_TITLE) {
            place_middle(d);
            first_column(d, d->c);
            break;
        }
        d->has = f->unit;
        place_body(d);
        f->units = d->units;
        if (d->cut && d->units != SH_ALL)
            d->phase = D_SKIP;
        first_column(d, d->phase == D_SKIP ? NULL : d->c);
        break;
    case D_SKIP:
        if (count_step(d))
            break;
        /* The last units shown are visible. */
        f->skip = GUS_MAX(f->line - f->h, 0);
        first_column(d, d->c);
        d->phase = D_TEXT;
        break;
    case D_TEXT:
        if (flow_step(f))
            break;
        if (d->split < d->s.to && d->col == 0) {
            d->col = 1;
            f->x = d->x + d->w - f->w;
            f->line = 0;
            flow_begin(f, d->split, d->s.to);
            break;
        }
        d->phase = D_DONE;
        break;
    }
    return d->phase != D_DONE;
}

u16 sh_draw(ShCanvas *c, int x, int y, int w, int h, ShDeck *k,
            const ShSlide *s, const char *deck, u16 units, int *cut)
{
    static ShDraw d;

    sh_draw_begin(&d, c, x, y, w, h, k, s, deck, units);
    while (sh_draw_step(&d))
        ;
    /* A title slide is shown whole, whatever does not fit. */
    if (cut != NULL)
        *cut = d.cut && s->layout != SL_TITLE;
    return d.has;
}
