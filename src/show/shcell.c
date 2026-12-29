/* shcell.c -- a slide in character cells (SH-2): on the screen and on
 * printers of fixed pitch.
 *
 * The text of a slide consists of UNITS, which appear one after the other
 * when it is presented: a paragraph with the list items below it, a line of a
 * table, a block of code, an object. A FLOW sets them into a rectangle, or
 * only counts the lines. Where things go depends on the whole slide, so
 * nothing moves when a unit appears. */
#include "sh_int.h"
#include <string.h>

#define TITLE_MAX 160
#define BIG_LINES 3             /* block letters: lines at most */
#define MAX_COLS 12
#define OBJ_LINES 5             /* an object should have so many */
#define NONE 0xFF

typedef struct Flow {
    ShCanvas *c;                /* NULL: counts only */
    ShDeck *k;
    const char *deck;
    int x, y, w, h;             /* the rectangle */
    int line;                   /* lines used */
    int skip;                   /* so many of them are above it */
    int gaps;                   /* lines that room between units would take */
    u16 unit, units;            /* begun, and how many to show */
    u32 to;                     /* end of the text */
    u16 num[3];                 /* of the last list items */
    u8 gap;                     /* leave room between units */
    u8 obj;                     /* lines for an object */
    u8 objects;                 /* met */
    u8 joined;                  /* the next paragraph belongs to the unit */
    u8 last;                    /* kind of the paragraph before */
    u8 layout;
    u8 ncols, col[MAX_COLS];    /* of the table */
} Flow;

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
    while (w-- > 0)
        sh_put(c, x++, y, ch, look);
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

void sh_canvas_show(TuiWin *w, ShCanvas *c, int x0)
{
    const u16 size = (u16)(c->cols * c->rows);
    u16 at;
    int y;

    if (c->was == NULL)
        c->was = (u8 *)mem_palloc((u16)(size * 2));
    if (c->was == NULL || !c->shown) {
        tui_win_invalidate(w, x0, 0, 0, 0);
    } else {
        for (y = 0; y < c->rows; y++) {
            at = (u16)(y * c->cols);
            if (memcmp(c->ch + at, c->was + at, c->cols) != 0 ||
                memcmp(c->look + at, c->was + size + at, c->cols) != 0)
                tui_win_invalidate(w, x0, y, 0, 1);
        }
    }
    if (c->was != NULL) {
        memcpy(c->was, c->ch, (u16)(size * 2));
        c->shown = 1;
    }
}

void sh_canvas_paint(TuiWin *w, const ShCanvas *c, const ShTheme *t, int x0)
{
    u8 solid[32];
    const u8 *ch, *look;
    int y, y1, x, x1, n;

    memset(solid, scr_caps()->tier < 2 ? ' ' : SG_BLOCK, sizeof solid);
    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        if (y >= c->rows) {
            if (x0 == 0)
                tw_fill(w, 0, y, tui_win_width(w), y1 - y, ' ',
                        sh_attr(t, 0));
            return;
        }
        ch = c->ch + (u16)(y * c->cols);
        look = c->look + (u16)(y * c->cols);
        for (x = 0; x < c->cols; x = x1) {
            for (x1 = x + 1; x1 < c->cols && look[x1] == look[x]; x1++)
                ;
            if (!(look[x] & SHL_SOLID)) {
                tw_putn(w, x0 + x, y, ch + x, x1 - x, sh_attr(t, look[x]));
                continue;
            }
            n = GUS_MIN(x1 - x, (int)sizeof solid);
            x1 = x + n;
            tw_putn(w, x0 + x, y, solid, n, sh_attr(t, look[x]));
        }
        if (tui_win_width(w) > x0 + c->cols)
            tw_fill(w, x0 + c->cols, y, tui_win_width(w) - x0 - c->cols, 1,
                    ' ', sh_attr(t, 0));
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

    if (y >= 0)
        put_chars(f, f->x, y, p->from, p->end, SHL_MONO);
}

/* ---- lists ---- */

/* Writes the number of the next item of this level, "3." or "c.". */
static u16 number(Flow *f, int level, char *buf)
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
        n = number(f, level, no);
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

static u8 rowbuf[256];

/* Widths of the columns of the table that starts here. */
static void columns(Flow *f, u32 pos)
{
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
static int begins(const Flow *f, const ShPara *p)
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
    if (begins(f, p)) {
        if (f->unit == f->units)
            return 0;
        /* The lines of a table stand together. */
        if (f->unit > 0 && !(what == SK_TR && f->last == SK_TR)) {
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

/* Sets the text from .. to-1, as far as it is to be shown. */
static void flow(Flow *f, u32 from, u32 to)
{
    ShPara p;

    f->to = to;
    f->last = NONE;
    f->joined = 0;
    memset(f->num, 0, sizeof f->num);
    while (sh_para(f->k, &from, to, &p) && flow_para(f, &p))
        ;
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
            if (begins(&f, &p) && ++f.unit > (all + 1) / 2 && pass)
                return p.from;
            f.joined = (u8)(SH_TOGETHER(p.attr) != 0);
            f.last = p.kind;
        }
        all = f.unit;
    }
    return s->to;
}

/* ================= titles ================= */

typedef struct Title {
    char s[TITLE_MAX];
    u16 n;
    u16 at[BIG_LINES + 1];      /* starts of its lines in block letters */
    u8 lines;                   /* 0: does not fit */
} Title;

/* Breaks the title into lines of w cells in block letters. */
static void break_big(Title *t, int w, u16 most)
{
    const u8 *s = (const u8 *)t->s;
    u16 from = 0, end, k;

    t->lines = 0;
    while (from < t->n) {
        if (t->lines == most) {
            t->lines = 0;
            return;
        }
        t->at[t->lines++] = from;
        for (end = 0, k = from; k <= t->n; k++)
            if (k == t->n || s[k] == ' ') {
                if (sh_big_width(s + from, (u16)(k - from)) > w + 1)
                    break;
                end = k;
            }
        if (end == 0) {         /* a word is too wide */
            t->lines = 0;
            return;
        }
        for (from = end; from < t->n && s[from] == ' '; from++)
            ;
    }
    t->at[t->lines] = t->n;
}

static void draw_big(ShCanvas *c, const Title *t, int x, int y, int w,
                     int center)
{
    const u8 *s = (const u8 *)t->s;
    u16 n;
    int i;

    for (i = 0; i < t->lines; i++, y += SH_BIG_ROWS + 1) {
        n = (u16)(t->at[i + 1] - t->at[i]);
        while (n > 0 && s[t->at[i] + n - 1] == ' ')
            n--;
        sh_big_draw(c, center ? x + (w - sh_big_width(s + t->at[i], n)) / 2
                              : x, y, s + t->at[i], n, SHL_TITLE);
    }
}

/* The title as text; returns its lines. c NULL: only counts them. */
static int draw_plain(ShCanvas *c, ShDeck *k, const ShSlide *s, int x, int y,
                      int w, int h, int align)
{
    Flow f;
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

/* ================= a slide ================= */

/* The title and the text of a title slide, in the middle. */
static void draw_title_slide(Flow *f, const ShSlide *s, const Title *t)
{
    const int rows = t->lines ? t->lines * (SH_BIG_ROWS + 1) - 1
                              : draw_plain(NULL, f->k, s, 0, 0, f->w, 99, 0);
    const int text = f->line;
    int top;

    f->gap = 0;
    top = GUS_MAX((f->h - rows - 2 - text) / 2, 0);
    if (t->lines)
        draw_big(f->c, t, f->x, f->y + top, f->w, 1);
    else
        (void)draw_plain(f->c, f->k, s, f->x, f->y + top, f->w, f->h - top,
                         0);
    top += rows + 2;
    f->y += top;
    f->h -= top;
    f->line = f->gaps = 0;
    f->unit = 0;
    flow(f, s->body, s->to);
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

/* Counts the lines of the text; in two columns those of the longer one.
 * f->unit is the number of units then. */
static int measure(Flow *f, const ShSlide *s, u32 split)
{
    ShCanvas *c = f->c;
    int lines, gaps;

    f->c = NULL;
    f->line = f->gaps = 0;
    f->unit = 0;
    f->objects = 0;
    flow(f, s->body, split);
    lines = f->line;
    gaps = f->gaps;
    if (split < s->to) {
        f->line = f->gaps = 0;
        flow(f, split, s->to);
        f->gaps = lines + gaps > f->line + f->gaps ? lines + gaps
                                                   : f->line + f->gaps;
        f->line = lines = GUS_MAX(lines, f->line);
        f->gaps -= lines;
    }
    f->c = c;
    return lines;
}

/* Draws title and text of a slide with one or two columns. */
static u16 draw_body(Flow *f, const ShSlide *s, Title *t, const ShTheme *th,
                     int *cut)
{
    const int x = f->x, w = f->w;
    const u16 units = f->units;
    u32 split = s->to;
    int lines, rows, room, all;
    u16 n;

    if (s->layout == SL_TWO) {
        f->w = (w - 3) / 2;
        split = sh_split(f->k, s);
    }
    f->units = SH_ALL;
    lines = measure(f, s, split);
    n = f->unit;
    all = lines + f->objects * OBJ_LINES;
    rows = t->lines ? t->lines * (SH_BIG_ROWS + 1) - 1 : 0;
    if (t->lines && rows + 2 + all > f->h) {
        break_big(t, w, 1);     /* one line may still do */
        rows = SH_BIG_ROWS;
        if (rows + 2 + all > f->h)
            t->lines = 0;
    }
    if (t->lines)
        draw_big(f->c, t, x, f->y, w, 0);
    else if (s->titled)
        rows = draw_plain(f->c, f->k, s, x, f->y, w, f->h, -1);
    if (s->titled) {
        if (th->rule)
            hline(f->c, x, f->y + rows, w, SG_HLINE, SHL_MARK);
        rows += rows + 2 + all <= f->h ? 2 : 1;
    }
    f->y += rows;
    f->h = room = f->h - rows;
    if (f->objects)
        f->obj = (u8)GUS_MAX((room - lines) / f->objects, 3);
    lines += f->objects * f->obj;
    f->gap = (u8)(lines + f->gaps <= room);
    *cut = lines > room;
    if (s->layout == SL_QUOTE && lines + f->gap * f->gaps < room)
        f->y += (room - lines - f->gap * f->gaps) / 2;
    f->units = units;
    if (*cut && units != SH_ALL) {
        lines = measure(f, s, split);
        f->skip = GUS_MAX(lines - room, 0);
    }
    f->line = 0;
    f->unit = 0;
    flow(f, s->body, split);
    if (split < s->to) {
        f->x = x + w - f->w;
        f->line = 0;
        flow(f, split, s->to);
    }
    return n;
}

u16 sh_draw(ShCanvas *c, int x, int y, int w, int h, ShDeck *k,
            const ShSlide *s, const char *deck, u16 units, int *cut)
{
    static Title t;
    const ShTheme *th = sh_theme(k->tx);
    const int side = w >= 60 ? 4 : w >= 30 ? 2 : 1;
    Flow f;
    int over = 0;

    if (cut != NULL)
        *cut = 0;
    if (th->frame && w > 20 && h > 8) {
        box(c, x, y, w, h, SHL_MARK);
        x++;
        y++;
        w -= 2;
        h -= 2;
    }
    memset(&f, 0, sizeof f);
    f.c = c;
    f.k = k;
    f.deck = deck;
    f.x = x + side;
    f.w = w - 2 * side;
    f.y = y + (h >= 12);
    f.h = h - (h >= 12);
    f.layout = s->layout;
    f.units = units;
    if (h >= 12 && s->layout != SL_TITLE) {
        f.h -= 2;
        draw_foot(c, f.x, y + h - 1, f.w, k, s->no);
    }
    t.n = sh_title(k, s, t.s, sizeof t.s);
    t.lines = 0;
    if ((th->big || s->layout == SL_TITLE) && w >= 40 && t.n < TITLE_MAX - 1)
        break_big(&t, f.w, (u16)(s->layout == SL_TITLE ? BIG_LINES : 2));
    if (s->layout == SL_TITLE) {
        f.units = SH_ALL;
        (void)measure(&f, s, s->to);
        if (t.lines && t.lines * (SH_BIG_ROWS + 1) + 1 + f.line > f.h)
            t.lines = 0;
        draw_title_slide(&f, s, &t);
        return 0;
    }
    units = draw_body(&f, s, &t, th, &over);
    if (cut != NULL)
        *cut = over;
    return units;
}
