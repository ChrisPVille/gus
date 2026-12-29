/* edpaint.c -- painting the visible lines. */
#include "ed_int.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

#ifdef __GNUC__             /* as in src/text/txbuild.c */
#pragma GCC optimize ("no-ivopts", "no-tree-slsr", "no-tree-forwprop")
#endif

#define PIECE 128
#define MARKS 8                 /* marked ranges in one line */

/* What is needed while one line is painted. */
typedef struct Line {
    EdView *v;
    TuiWin *w;
    int y;                      /* in the client area */
    int x;                      /* cell reached, from the left of the view */
    int from, end;              /* cells that need painting */
    u8 tabs;                    /* a tab was met */
    int col;                    /* the same in the line's text */
    int style;                  /* TUI_TA_* of the paragraph style */
    u8 upper, table;
    u32 s0, s1;                 /* selection */
    EdMark mark[MARKS];
    const EdMark *next, *last;  /* marks not passed yet */
} Line;

/* TUI_TA_* flags for character attributes. Superscript, subscript and
 * strike-through have no look of their own on a character screen; the status
 * line can name them. */
static int look(u16 attr)
{
    int f = 0;

    if (attr & (TXA_BOLD | TXA_SUPER | TXA_SUB))
        f |= TUI_TA_BOLD;
    if (attr & (TXA_ITALIC | TXA_SUPER | TXA_SUB))
        f |= TUI_TA_ITALIC;
    if (attr & (TXA_UNDER | TXA_NOTE))
        f |= TUI_TA_UNDER;
    if (attr & TXA_MONO)
        f |= TUI_TA_MONO;
    if (attr & (TXA_STRIKE | TXA_NOTE | TXA_RAW))
        f |= TUI_TA_DIM;
    if (attr & TXA_FIELD)
        f |= TUI_TA_MARK;
    if (attr & TXA_SUG_DEL)
        f |= TUI_TA_DEL;
    else if (attr & TXA_SUG_INS)
        f |= TUI_TA_INS;
    return f;
}

/* Paints n cells of one attribute, as far as the view reaches. */
static void put(Line *l, const u8 *s, int n, ScrAttr a)
{
    int room = l->end - l->x;

    if (n > room)
        n = room;
    if (n > 0)
        tw_putn(l->w, l->v->x + l->x, l->y, s, n, a);
    l->x += n;
}

static void fill(Line *l, int n, u8 ch, ScrAttr a)
{
    int room = l->end - l->x;

    if (n > room)
        n = room;
    if (n > 0)
        tw_fill(l->w, l->v->x + l->x, l->y, n, 1, ch, a);
    l->x += n;
}

/* A tab up to the next stop. */
static void put_tab(Line *l, ScrAttr a, int flags)
{
    int n = (l->col | 7) + 1 - l->col;

    l->col += n;
    if (l->table) {
        fill(l, n - 1, ' ', a);
        fill(l, 1, SG_VLINE,
             tui_text_attr((flags & TUI_TA_SEL) | TUI_TA_DIM));
    } else {
        if (l->v->show_marks) {
            fill(l, 1, SG_RIGHT, tui_text_attr(flags | TUI_TA_DIM));
            n--;
        }
        fill(l, n, ' ', a);
    }
}

/* First character that is not simply shown as it is. There is one: a NUL
 * at the end. This loop runs over every character painted. */
static u8 *plain_end(u8 *p)
{
    u8 c;

    do
        c = (u8)(*p++ - ' ');
    while (c < 127 - ' ');
    return p - 1;
}

/* Paints characters that look alike. Changes buf, which has room for one
 * more. */
static void put_text(Line *l, u8 *buf, int n, int flags)
{
    ScrAttr a = tui_text_attr(flags);
    u8 *p = buf, *end = buf + n;
    int i;

    if (l->upper)
        for (i = 0; i < n; i++)
            buf[i] = (u8)gus_toupper(buf[i]);
    *end = 0;
    while (p < end) {
        p = plain_end(p);
        if (p < end && *p != '\t') {
            *p++ = '?';
            continue;
        }
        put(l, buf, (int)(p - buf), a);
        l->col += (int)(p - buf);
        if (p < end) {
            l->tabs = 1;
            put_tab(l, a, flags);
            p++;
        }
        buf = p;
    }
    if (p > buf) {
        put(l, buf, (int)(p - buf), a);
        l->col += (int)(p - buf);
    }
}

/* How far text from pos, at most to `to`, has the same selection and mark
 * state; *flags gets it. */
static u32 same_state(Line *l, u32 pos, u32 to, int *flags)
{
    const EdMark *m = l->next;

    if (pos < l->s0) {
        to = GUS_MIN(to, l->s0);
    } else if (pos < l->s1) {
        to = GUS_MIN(to, l->s1);
        *flags |= TUI_TA_SEL;
    }
    if (m < l->last) {
        while (m->to <= pos)
            if (++m == l->last)
                break;
        l->next = m;
    }
    if (m < l->last) {
        if (pos >= m->from) {
            to = GUS_MIN(to, m->to);
            *flags |= m->note ? TUI_TA_NOTE : TUI_TA_MARK;
        } else {
            to = GUS_MIN(to, m->from);
        }
    }
    return to;
}

/* Number n as "12. " or "c. ", right-aligned in four cells. */
static void number_text(char *buf, u16 n, int alpha)
{
    char d[8];
    int k = 0;

    if (alpha) {
        if (n > 26)
            d[k++] = (char)('a' + (n - 27) / 26 % 26);
        d[k++] = (char)('a' + (n - 1) % 26);
        d[k] = 0;
    } else if (n > 999) {
        gus_strlcpy(d, "***", sizeof d);    /* no room */
    } else {
        gus_utoa(n, d);
    }
    k = strlen(d) < 3;
    gus_fmt(buf, 8, "%*s.%s", k ? 2 : 3, d, k ? " " : "");
}

/* The cells before the text: blanks, and on a first line the prefix. */
static void paint_left(Line *l, const EdRow *r, const GssScreen *s)
{
    int left = ed_text_left(l->v, r->pattr, r->flags & ER_START), n;
    char num[8];
    const char *p = "";
    ScrAttr a = tui_attr(TR_TEXT);

    if (r->flags & ER_START) {
        p = s->prefix;
        if (s->flags & (GSS_S_NUMBER | GSS_S_ALPHA)) {
            number_text(num, r->num, s->flags & GSS_S_ALPHA);
            p = num;
        }
    }
    n = (int)strlen(p);
    n = GUS_MIN(n, left);
    fill(l, left - n, ' ', a);
    put(l, (const u8 *)p, n, s->flags & GSS_S_DIM ?
        tui_text_attr(TUI_TA_DIM) : a);
    fill(l, r->left - l->x, ' ', a);
}

/* Paints the text of a row. Of one without tabs what is left of the cells
 * to be painted is passed over. */
static void paint_text(Line *l, EdRow *r)
{
    EdView *v = l->v;
    u8 buf[PIECE + 1];
    u32 pos = r->pos, end = r[1].pos, to;
    u16 attr, n;
    int flags;

    if (r->flags & ER_END)
        end--;
    if (r->plain && l->from > l->x) {
        l->col = GUS_MIN(l->from - l->x, (int)r->cells);
        l->x += l->col;
        pos += (u32)l->col;
    }
    l->tabs = 0;
    while (pos < end && l->x < l->end) {
        flags = 0;
        to = same_state(l, pos, end, &flags);
        n = tx_run(v->t, pos, buf, (u16)GUS_MIN(to - pos, PIECE), &attr);
        if (n == 0)
            break;
        pos += n;
        flags |= l->style;
        if (attr)
            flags |= look(attr);
        put_text(l, buf, (int)n, flags);
    }
    if (l->tabs)
        r->plain = 0;
    else if (pos >= end && (r->plain || l->from <= (int)r->left))
        r->plain = 1;
    if (r->flags & ER_END) {
        flags = end >= l->s0 && end < l->s1 ? TUI_TA_SEL : 0;
        if (v->show_marks)
            fill(l, 1, SG_PARA, tui_text_attr(flags | TUI_TA_DIM));
        else if (flags)
            fill(l, 1, ' ', tui_text_attr(flags));
    }
}

static void paint_break(Line *l)
{
    const char *s = tui_str(STR_ED_BREAK);
    int n = (int)strlen(s), side = (l->v->cw - n) / 2;
    ScrAttr a = tui_text_attr(TUI_TA_DIM);

    fill(l, side, SG_HLINE, a);
    put(l, (const u8 *)s, n, a);
    fill(l, l->v->cw - l->x, SG_HLINE, a);
}

/* Whether something is suggested about the line. */
static int suggested(const EdView *v, const EdRow *r)
{
    u32 a, b;
    int i = 0;

    return tx_sug_near(v->tx, r->pos, r[1].pos, &i, &a, &b) >= 0;
}

static void paint_row(Line *l, EdRow *r)
{
    EdView *v = l->v;
    const GssScreen *s;

    l->x = l->col = 0;
    if (r->flags & ER_BREAK) {
        paint_break(l);
        return;
    }
    if (!(r->flags & ER_NONE)) {
        s = ed_screen(v, r->pattr);
        l->style = (s->flags & GSS_S_BOLD ? TUI_TA_BOLD : 0) |
                   (s->flags & GSS_S_UNDER ? TUI_TA_UNDER : 0) |
                   (s->flags & GSS_S_DIM ? TUI_TA_DIM : 0);
        l->upper = (u8)(s->flags & GSS_S_UPPER);
        l->table = (u8)(s->flags & GSS_S_ROW);
        l->next = l->last = l->mark;
        if (v->hooks.marks != NULL)
            l->last += v->hooks.marks(v->hooks.ctx, v, r->pos, r[1].pos,
                                      l->mark, MARKS);
        paint_left(l, r, s);
        paint_text(l, r);
        if (l->end == v->cw && tx_sug_count(v->tx) > 0 && l->x < v->cw &&
            suggested(v, r)) {
            fill(l, v->cw - 1 - l->x, ' ', tui_attr(TR_TEXT));
            fill(l, 1, SG_VLINE, tui_attr(TR_TEXT));
        }
    }
    fill(l, v->cw - l->x, ' ', tui_attr(TR_TEXT));
}

void ed_paint(EdView *v)
{
    Line l;
    int y, y1, x, x1;

    if (v->w == NULL || v->row == NULL)
        return;
    if (v->hold && v->stale)
        return;                 /* behind a progress box: as it was */
    ed_fix(v);
    if (v->cy < 0)
        ed_locate(v);
    v->ops = 0;
    l.v = v;
    l.w = v->w;
    (void)ed_get_selection(v, &l.s0, &l.s1);
    tw_dirty_cols(v->w, &x, &x1);
    l.from = GUS_MAX(x - v->x, 0);
    l.end = GUS_MIN(x1 - v->x, v->cw);
    tw_dirty_rows(v->w, &y, &y1);
    y = GUS_MAX(y - v->y, 0);
    y1 = GUS_MIN(y1 - v->y, v->h);
    for (; y < y1; y++) {
        l.y = v->y + y;
        paint_row(&l, &v->row[y]);
    }
}
