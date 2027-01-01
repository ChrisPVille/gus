/* edrows.c -- the visible lines of a view: wrapping, scrolling, following
 * changes of the document.
 *
 * UPDATING AFTER A CHANGE
 * tx_wrap_line() costs 12,000 to 16,000 cycles a line, so as few lines as
 * possible are wrapped again. A character typed that cannot move a line
 * break only shifts positions (ed_rows_insert). Any other change wraps from
 * the line it is in, or from the one before if the first word of the line
 * may now fit there, until a line starts where one started before and the
 * change lies behind; the lines from there on are moved, not wrapped. What
 * would take too many such updates, or concerns lines above the screen,
 * makes the rows stale: they are laid out anew once, when next needed. */
#include "ed_int.h"
#include "gss_int.h"
#include "guscore.h"
#include <string.h>

#define PIECE 64            /* characters read at a time */
#define SCAN_PARAS 200      /* paragraphs looked at for a list number */
#define FAR_BACK 8192       /* a paragraph is wrapped from its start, or if */
#define NEAR_BACK 4096      /* that is far, from a word this far back */

/* ================= styles ================= */

static u16 style_of(u16 pattr)
{
    u16 id = (u16)(pattr & TXP_STYLE);

    return (u16)(id < TXS_MAX ? id : TXS_P);
}

const GssScreen *ed_screen(EdView *v, u16 pattr)
{
    u16 id = style_of(pattr);
    const char *name;
    const GssStyle *d;

    if (v->screen[id] == NULL) {
        name = tx_style_name(v->tx, id);
        v->screen[id] = gss_screen(v->sheet, name);
        d = gss_resolve(v->sheet, name);
        v->list[id] = (u8)(d->print.marker == GSS_M_NONE ? 0 :
                           d->print.marker << 4 | d->level);
        v->tall[id] = ed_tall_kind(v, id, v->screen[id]);
    }
    return v->screen[id];
}

u8 ed_list_kind(EdView *v, u16 pattr)
{
    (void)ed_screen(v, pattr);
    return v->list[style_of(pattr)];
}

/* Cell where text starts, before alignment. A number ends in the two cells
 * before the text of all lines, so that lines need no wrapping when it
 * grows; other prefixes may push the first line to the right. */
int ed_text_left(EdView *v, u16 pattr, int first)
{
    const GssScreen *s = ed_screen(v, pattr);
    int left = s->indent, n;

    if (s->flags & (GSS_S_NUMBER | GSS_S_ALPHA)) {
        left = GUS_MAX(left + 2, 4);
    } else if (first && s->prefix[0]) {
        n = (int)strlen(s->prefix);
        left = GUS_MAX(left, n);
    }
    return GUS_MIN(left, v->width / 2);
}

int ed_align(EdView *v, u16 pattr)
{
    if (pattr & TXP_ALIGN)
        return pattr & TXP_ALIGN;
    return ed_screen(v, pattr)->flags & GSS_S_CENTER ? TXP_ALIGN_CENTER
                                                     : TXP_ALIGN_LEFT;
}

/* ================= building rows ================= */

/* The paragraph being laid out. */
typedef struct Para {
    u32 end;                /* its mark */
    u16 attr;
    u16 w1, w2;             /* cells for text in the first line, the others */
    u8 known;               /* the attributes of the next one are: */
    u16 next;
    u8 high;                /* lines of a tall one, 0: not known yet */
} Para;

static void para_set(EdView *v, Para *p, u32 end, u16 attr)
{
    p->end = end;
    p->attr = attr;
    p->known = p->high = 0;
    p->w1 = (u16)(v->width - ed_text_left(v, attr, 1));
    p->w2 = (u16)(v->width - ed_text_left(v, attr, 0));
}

static void para_load(EdView *v, Para *p, u32 pos)
{
    u32 end = tx_para_end(v->t, pos);

    para_set(v, p, end, tx_attr(v->t, end));
}

/* End of the line that starts at pos. */
static u32 wrap(const EdView *v, const Para *p, u32 pos, u16 *cells)
{
    if (v->show_marks)
        return ed_tag_wrap(v, pos, p->w1, p->w2, cells);
    return tx_wrap_line(v->t, pos, p->w1, p->w2, cells);
}

/* Sets cells and left of a line of text whose text has `room` cells. */
static void set_cells(EdView *v, EdRow *r, u16 cells, int room)
{
    int left = v->width - room, align;

    r->cells = (u8)cells;
    r->plain = 0;
    room -= (int)cells;
    if (room > 0) {
        align = ed_align(v, r->pattr);
        if (align == TXP_ALIGN_CENTER)
            left += room / 2;
        else if (align == TXP_ALIGN_RIGHT)
            left += room;
    }
    r->left = (u8)left;
}

/* The same for a line of a tall paragraph; returns 1 if it is the last. */
static int tall_line(EdView *v, Para *p, EdRow *r)
{
    if (p->high == 0)
        p->high = (u8)ed_tall_height(v, r->pos, p->end, p->attr);
    r->sub = (u8)GUS_MIN(r->sub, p->high - 1);
    r->high = p->high;
    r->flags = (u8)(ER_TALL | (r->sub == 0 ? ER_START : 0));
    r->cells = (u8)v->width;
    return r->sub + 1 == p->high;
}

/* Completes r, whose pos and kind are set and whose paragraph is p, and
 * sets pos, pattr and kind of the row after it. p follows, unless the next
 * paragraph is known: looking for its end is left to who needs it. */
static void build(EdView *v, Para *p, EdRow *r, EdRow *next)
{
    u16 cells;
    int first = r->flags & ER_START;

    r->num = 0;
    r->cells = 0;
    r->left = r->plain = 0;
    r->pattr = p->attr;
    next->pos = r->pos;
    next->pattr = p->attr;
    next->sub = 0;
    if (r->flags & ER_NONE) {
        next->flags = ER_NONE;
        return;
    }
    if (r->flags & ER_BREAK) {
        next->flags = ER_START;
        return;
    }
    if (ed_tall(v, p->attr)) {
        next->flags = 0;
        if (!tall_line(v, p, r)) {
            next->sub = (u8)(r->sub + 1);
            return;
        }
        next->pos = p->end + 1;
    } else {
        next->pos = wrap(v, p, r->pos, &cells);
        set_cells(v, r, cells, first ? p->w1 : p->w2);
        r->flags = (u8)first;
        r->sub = 0;
    }
    next->flags = 0;
    if (next->pos <= p->end)
        return;
    r->flags |= ER_END;
    if (next->pos >= tx_len(v->t)) {
        next->flags = ER_NONE;
        return;
    }
    if (p->known) {
        next->pattr = p->next;
    } else {
        para_load(v, p, next->pos);
        next->pattr = p->attr;
    }
    next->flags = next->pattr & TXP_BREAK ? ER_BREAK : ER_START;
}

/* Builds the rows from y on, of which pos and kind are set. */
static void build_from(EdView *v, int y)
{
    Para p;

    if (y >= v->h)
        return;
    para_load(v, &p, v->row[y].pos);
    for (; y < v->h; y++)
        build(v, &p, &v->row[y], &v->row[y + 1]);
}

/* ================= list numbers ================= */

/* Compares an earlier paragraph with one of list kind k: 0 to look further
 * back, 1 if it counts, 2 if the list starts after it. */
static int list_step(u8 k, u8 earlier)
{
    if (earlier == k)
        return 1;
    return earlier != 0 && (earlier & 15) > (k & 15) ? 0 : 2;
}

/* Number of a paragraph of list kind k that follows position pos, a start
 * of a paragraph, looking back from there. */
static u16 scan_number(EdView *v, u32 pos, u8 k)
{
    u16 n = 1;
    int left, s;

    for (left = SCAN_PARAS; pos > 0 && left > 0; left--) {
        s = list_step(k, ed_list_kind(v, tx_attr(v->t, pos - 1)));
        if (s == 2)
            break;
        n = (u16)(n + s);
        pos = tx_para_start(v->t, pos - 1);
    }
    return n;
}

static u16 number_of(EdView *v, int y)
{
    u8 k = ed_list_kind(v, v->row[y].pattr);
    const EdRow *r;
    int i, s;

    for (i = y - 1; i >= 0; i--) {
        r = &v->row[i];
        if (!(r->flags & ER_START))
            continue;
        s = list_step(k, ed_list_kind(v, r->pattr));
        if (s != 0)
            return (u16)(s == 1 ? r->num + 1 : 1);
    }
    r = v->row;
    if (y == 0 || (r->flags & ER_KIND))
        return scan_number(v, r->pos, k);
    /* The paragraph at the top begins above the screen. */
    s = list_step(k, ed_list_kind(v, r->pattr));
    if (s == 2)
        return 1;
    return (u16)(scan_number(v, tx_para_start(v->t, r->pos), k) + s);
}

static int is_numbered(EdView *v, const EdRow *r)
{
    return (r->flags & ER_START) &&
           (ed_screen(v, r->pattr)->flags & (GSS_S_NUMBER | GSS_S_ALPHA));
}

/* Computes the numbers of the rows from y on. */
static void renumber(EdView *v, int y)
{
    EdRow *r;
    u16 n;

    for (; y < v->h; y++) {
        r = &v->row[y];
        n = (u16)(is_numbered(v, r) ? number_of(v, y) : 0);
        if (n != r->num) {
            r->num = n;
            ed_inval_rows(v, y, y + 1);
        }
    }
}

/* ================= marking for repainting ================= */

void ed_inval_rows(EdView *v, int y0, int y1)
{
    y0 = GUS_MAX(y0, 0);
    y1 = GUS_MIN(y1, v->h);
    if (v->w != NULL && y0 < y1)
        tui_win_invalidate(v->w, v->x, v->y + y0, v->cw, y1 - y0);
}

/* Row y from column x on, n columns (0: to the end). */
static void inval_cells(EdView *v, int y, int x, int n)
{
    if (x >= v->cw)
        x = v->cw - 1;
    if (n == 0 || n > v->cw - x)
        n = v->cw - x;
    if (v->w != NULL)
        tui_win_invalidate(v->w, v->x + x, v->y + y, n, 1);
}

void ed_inval_range(EdView *v, u32 from, u32 to)
{
    int y, y0 = -1;

    if (v->stale || v->row == NULL || from >= to)
        return;
    for (y = 0; y < v->h && v->row[y].pos < to; y++)
        if (y0 < 0 && ed_reaches(v, y, from))
            y0 = y;
    if (y0 >= 0)
        ed_inval_rows(v, y0, y);
}

/* Moves rows y0 .. y1-1 of the screen up by n (down if n < 0). */
static void scroll_screen(EdView *v, int y0, int y1, int n)
{
    if (v->w == NULL || y0 >= y1)
        return;
    if (v->x == 0 && v->cw == tui_win_width(v->w))
        tui_win_scroll(v->w, v->y + y0, v->y + y1, n);
    else
        ed_inval_rows(v, y0, y1);
}

/* ================= positions and cells ================= */

int ed_reaches(const EdView *v, int y, u32 from)
{
    const EdRow *r = &v->row[y];

    return r[1].pos > from ||
           ((r->flags & ER_TALL) && tx_para_end(v->t, r->pos) >= from);
}

int ed_row_where(EdView *v, u32 pos)
{
    const EdRow *r = v->row;
    int y;

    if (v->stale || r == NULL || pos < r->pos)
        return ED_AWAY;
    for (y = 0; y < v->h; y++, r++) {
        if (pos < r[1].pos && !(r->flags & ER_TALL))
            return y;
        if ((r->flags & ER_TALL) && (y == 0 || r->sub == 0) &&
            pos <= tx_para_end(v->t, r->pos))
            return y + ed_tall_sub(v, r->pos, r->pattr, pos) - (int)r->sub;
    }
    return ED_AWAY;
}

int ed_row_at(EdView *v, u32 pos)
{
    const int y = ed_row_where(v, pos);

    return y >= 0 && y < v->h ? y : -1;
}

/* Cells before character `to` of a line starting at `from` in `room` cells,
 * counted like tx_wrap_line does. */
static int count_cells(const EdView *v, u32 from, u32 to, int room)
{
    u8 buf[PIECE];
    const u8 *p;
    u16 n;
    int col = 0;

    /* Blanks beyond the edge take no cells. */
    while (from < to && col < room) {
        n = tx_read(v->t, from, buf, (u16)GUS_MIN(to - from, PIECE));
        if (n == 0)
            break;
        from += n;
        if (memchr(buf, '\t', n) == NULL) {
            col += (int)n;
            continue;
        }
        for (p = buf; n > 0; n--)
            col = *p++ == '\t' ? (col | 7) + 1 : col + 1;
    }
    return GUS_MIN(col, room);
}

/* Cells there are for the text of a row. */
static int room_of(EdView *v, const EdRow *r)
{
    return v->width - ed_text_left(v, r->pattr, r->flags & ER_START);
}

int ed_col(EdView *v, int y, u32 pos)
{
    const EdRow *r = &v->row[y];

    if (r->flags & ER_TALL)
        return ed_tall_col(v, r, pos);
    return r->left + (v->show_marks
                      ? ed_tag_cells(v, r->pos, pos, room_of(v, r))
                      : count_cells(v, r->pos, pos, room_of(v, r)));
}

u16 ed_text_col(EdView *v, const EdRow *r, u32 pos)
{
    return (u16)((r->flags & ER_TALL) || ed_tall(v, r->pattr)
                 ? ed_tall_col(v, r, pos)
                 : count_cells(v, r->pos, pos, room_of(v, r)));
}

u32 ed_pos_at(EdView *v, int y, int x)
{
    const EdRow *r = &v->row[y];
    u8 buf[PIECE];
    u32 pos = r->pos, last;
    int col = 0, i;
    u16 n;

    if (r->flags & (ER_BREAK | ER_NONE))
        return GUS_MIN(pos, tx_len(v->t) - 1);
    if (r->flags & ER_TALL)
        return ed_tall_pos(v, r, x);
    x -= r->left;
    last = r[1].pos - 1;
    if (v->show_marks)
        return ed_tag_pos(v, pos, last, x);
    while (pos < last) {
        n = tx_read(v->t, pos, buf, (u16)GUS_MIN(last - pos, PIECE));
        for (i = 0; i < (int)n; i++) {
            col = buf[i] == '\t' ? (col | 7) + 1 : col + 1;
            if (col > x)
                return pos + (u32)i;
        }
        pos += n;
    }
    return last;
}

/* ================= lines above the screen ================= */

/* Start of the line that contains pos; *line is its number in the
 * paragraph (counted from where the wrapping began, if that is far). */
static u32 line_start(EdView *v, u32 pos, u16 *line)
{
    Para p;
    u32 at, next;
    u16 cells;

    pos = GUS_MIN(pos, ed_last(v));     /* or this would never end */
    at = tx_para_start(v->t, pos);
    if (pos - at > FAR_BACK)
        at = tx_word_start(v->t, pos - NEAR_BACK);
    para_load(v, &p, pos);
    if (ed_tall(v, p.attr)) {
        at = tx_para_start(v->t, pos);
        *line = (u16)ed_tall_sub(v, at, p.attr, pos);
        return at;
    }
    for (*line = 0; ; at = next) {
        next = wrap(v, &p, at, &cells);
        if (next > pos)
            return at;
        if (*line < NO_LINE - 1)
            ++*line;
    }
}

static u32 row_key(const EdRow *r)
{
    return r->pos | (r->flags & ER_START ? UP_START : 0) |
           (r->flags & ER_BREAK ? UP_BREAK : 0) |
           (r->flags & ER_TALL ? (u32)r->sub << 24 : 0);
}

static void set_key(EdRow *r, u32 key)
{
    r->pos = key & UP_POS;
    r->sub = UP_SUB(key);
    r->flags = (u8)(key & UP_START ? ER_START : key & UP_BREAK ? ER_BREAK : 0);
    if (r->sub != 0)
        r->flags |= ER_TALL;            /* row_key() is to give key again */
}

/* The lines 0 .. n-1 of a tall paragraph, as far as there is room. */
static void tall_above(EdView *v, u32 pos, int n)
{
    while (n-- > 0 && v->nup < UPS) {
        v->up_cells[v->nup] = (u8)v->width;
        v->up[v->nup++] = pos | (n == 0 ? UP_START : (u32)n << 24);
    }
}

/* Adds the lines of one more paragraph (or of the rest of one) to v->up, as
 * many as there is room for. Returns 0 at the beginning of the text. */
static int more_above(EdView *v)
{
    u32 ring[UPS], key, stop, at, next;
    u8 ring_cells[UPS];
    int n = 0, room = UPS - v->nup, k;
    Para p;
    u16 cells;

    key = v->nup ? v->up[v->nup - 1] : row_key(v->row);
    stop = key & UP_POS;
    if (key & UP_START) {
        if (tx_para_attr(v->t, stop) & TXP_BREAK) {
            v->up_cells[v->nup] = 0;
            v->up[v->nup++] = stop | UP_BREAK;
            return 1;
        }
    }
    if (key & (UP_START | UP_BREAK)) {
        if (stop == 0)
            return 0;
        at = tx_para_start(v->t, stop - 1);
        para_set(v, &p, stop - 1, tx_attr(v->t, stop - 1));
    } else {
        if (UP_SUB(key) != 0) {
            tall_above(v, stop, UP_SUB(key));
            return 1;
        }
        at = tx_para_start(v->t, stop);
        para_load(v, &p, stop);
    }
    if (ed_tall(v, p.attr)) {
        tall_above(v, at, ed_tall_height(v, at, p.end, p.attr));
        return 1;
    }
    next = at;
    if (stop - at > FAR_BACK)
        at = tx_word_start(v->t, stop - NEAR_BACK);
    key = at == next ? UP_START : 0;
    for (; at < stop; at = next) {
        ring[n % UPS] = at | key;
        key = 0;
        next = wrap(v, &p, at, &cells);
        ring_cells[n++ % UPS] = (u8)cells;
    }
    for (k = 0; k < n && k < room; k++) {
        v->up_cells[v->nup] = ring_cells[(n - 1 - k) % UPS];
        v->up[v->nup++] = ring[(n - 1 - k) % UPS];
    }
    return 1;
}

/* Makes sure v->up holds n lines if there are as many; returns how many of
 * them there are. */
static int above(EdView *v, int n)
{
    n = GUS_MIN(n, UPS);
    while ((int)v->nup < n && more_above(v))
        ;
    return GUS_MIN(n, (int)v->nup);
}

/* After scrolling back the lines above are often known, or the paragraph is
 * wrapped. */
static u16 top_line_find(EdView *v)
{
    u16 line;
    u8 i;

    for (i = 0; i < v->nup; i++)
        if (v->up[i] & UP_START)
            return (u16)(i + 1);
    (void)line_start(v, v->row[0].pos, &line);
    return line;
}

u16 ed_top_line(EdView *v)
{
    if (v->top_line == NO_LINE)
        v->top_line = v->row[0].flags & ER_KIND ? (u16)0 :
                      v->row[0].flags & ER_TALL ? (u16)v->row[0].sub :
                      top_line_find(v);
    return v->top_line;
}

/* Nothing is known of the top line's place any more. */
static void top_forget(EdView *v)
{
    v->top_line = NO_LINE;
    v->top_ok = 0;
}

/* How many paragraphs begin in the rows 1 .. n. */
static u16 starts(const EdView *v, int n)
{
    const EdRow *r = v->row;
    u16 k = 0;

    for (; n > 0; n--, r++)
        if ((r[1].flags & ER_BREAK) ||
            ((r[1].flags & ER_START) && !(r->flags & ER_BREAK)))
            k++;
    return k;
}

void ed_row_place(EdView *v, int y, EdPlace *p)
{
    const EdRow *r = &v->row[y];
    u16 line = 0;

    if (!v->top_ok) {
        v->top_para = tx_para_index(v->t, v->row[0].pos);
        v->top_ok = 1;
    }
    p->para = v->top_para + starts(v, y);
    while (y > 0 && !(r->flags & ER_START)) {
        y--;
        r--;
        line++;
    }
    p->para_pos = r->pos;
    if (!(r->flags & ER_START)) {
        line = (u16)(line + ed_top_line(v));
        p->para_pos = tx_para_start(v->t, r->pos);
    }
    p->line = line;
}

/* A place that is not on the screen. */
static void place_away(EdView *v, u32 pos, EdPlace *p)
{
    EdRow r;

    memset(&r, 0, sizeof r);
    r.pos = line_start(v, pos, &p->line);
    r.pattr = tx_para_attr(v->t, pos);
    p->para = tx_para_index(v->t, pos);
    p->para_pos = tx_para_start(v->t, pos);
    if (r.pos == p->para_pos)
        r.flags = ER_START;
    p->col = ed_text_col(v, &r, pos);
}

void ed_find_place(EdView *v, u32 pos, EdPlace *p)
{
    const int y = ed_row_at(v, pos);

    p->pos = pos;
    if (y < 0) {
        place_away(v, pos, p);
    } else {
        ed_row_place(v, y, p);
        p->col = ed_text_col(v, &v->row[y], pos);
    }
}

int ed_selection_ends(EdView *v, EdPlace *first, EdPlace *last)
{
    u32 from, to, other;

    if (!ed_get_selection(v, &from, &to))
        return 0;
    to--;
    ed_fix(v);
    other = v->cur == from ? to : from;
    if (!v->away_ok || v->away.pos != other) {
        ed_find_place(v, other, &v->away);
        v->away_ok = 1;
    }
    *first = *last = v->away;
    if (from != to)
        ed_find_place(v, v->cur == from ? from : to,
                   v->cur == from ? first : last);
    return 1;
}

/* ================= laying out ================= */

/* Lays everything out with the line `key` at the top. */
static void set_top(EdView *v, u32 key)
{
    Para p;

    if (key != row_key(v->row)) {
        v->nup = 0;
        top_forget(v);
    }
    set_key(v->row, key);
    para_load(v, &p, v->row[0].pos);
    v->row[0].pattr = p.attr;
    build_from(v, 0);
    renumber(v, 0);
    v->stale = 0;
    v->cy = -1;
    ed_inval_rows(v, 0, v->h);
}

/* Key of the line that contains pos. */
static u32 key_at(EdView *v, u32 pos)
{
    u32 at;
    u16 line;

    at = line_start(v, pos, &line);
    if (at != tx_para_start(v->t, pos))
        return at;
    return line > 0 && line <= ED_SUBS ? at | (u32)line << 24 : at | UP_START;
}

void ed_rebuild(EdView *v, u32 pos)
{
    if (v->row == NULL)
        return;
    v->nup = 0;
    top_forget(v);
    set_top(v, key_at(v, pos));
}

void ed_go_stale(EdView *v)
{
    if (v->stale || v->row == NULL)
        return;
    ed_inval_rows(v, 0, v->h);
    v->stale = 1;
    v->nup = 0;
    v->cy = -1;
    top_forget(v);
}

void ed_fix(EdView *v)
{
    u32 key;
    int brk;

    if (!v->stale || v->row == NULL)
        return;
    brk = v->row[0].flags & ER_BREAK;
    key = key_at(v, GUS_MIN(v->row[0].pos, ed_last(v)));
    if ((v->row[0].flags & ER_TALL) && v->row[0].sub > 0 &&
        (key & UP_START) && (key & UP_POS) == v->row[0].pos &&
        ed_tall(v, tx_para_attr(v->t, v->row[0].pos)))
        key = v->row[0].pos | (u32)v->row[0].sub << 24;
    if (brk && (key & UP_START) &&
        (tx_para_attr(v->t, key & UP_POS) & TXP_BREAK))
        key = (key & UP_POS) | UP_BREAK;
    set_top(v, key);
}

/* ================= scrolling ================= */

static int scroll_on(EdView *v, int n)
{
    int h = v->h, y;

    n = GUS_MIN(n, h);
    while (n > 0 && (v->row[n].flags & ER_NONE))
        n--;
    if (n == 0)
        return 0;
    for (y = 1; y <= n; y++) {
        if (v->row[y].flags & ER_KIND)
            v->top_line = 0;
        else if (v->top_line != NO_LINE)
            v->top_line++;
    }
    v->top_para += starts(v, n);
    v->nup = 0;
    memmove(v->row, v->row + n, (u16)((h + 1 - n) * (int)sizeof(EdRow)));
    build_from(v, h - n);
    scroll_screen(v, 0, h, n);
    renumber(v, h - n);
    if (n == h)
        ed_inval_rows(v, 0, h);
    return n;
}

/* Numbers a list item from the next one of its list, if that is visible:
 * looking back may be long. */
static void number_from_below(EdView *v, int y)
{
    u8 k = ed_list_kind(v, v->row[y].pattr);
    int i, s;

    for (i = y + 1; i < v->h; i++) {
        if (!(v->row[i].flags & ER_START))
            continue;
        s = list_step(k, ed_list_kind(v, v->row[i].pattr));
        if (s == 0)
            continue;
        if (s == 1 && v->row[i].num > 1)
            v->row[y].num = (u16)(v->row[i].num - 1);
        return;
    }
}

/* Makes the first n rows from the n nearest lines of v->up, which were
 * wrapped when they were put there. Row n is there. */
static void rows_from_above(EdView *v, int n)
{
    EdRow *r = v->row + n - 1;
    int k, kind;

    for (k = 0; k < n; k++, r--) {
        set_key(r, v->up[k]);
        r->num = 0;
        r->left = r->cells = r->plain = 0;
        r->pattr = r[1].pattr;
        if (r->flags & ER_BREAK)
            continue;
        kind = r[1].flags & (ER_START | ER_BREAK);
        if (kind)
            r->pattr = tx_attr(v->t, r[1].pos - 1);
        if (ed_tall(v, r->pattr)) {
            r->flags |= ER_TALL;
            r->cells = (u8)v->width;
            r->high = (u8)(kind ? r->sub + 1 : r[1].high);
            if (kind)
                r->flags |= ER_END;
            continue;
        }
        set_cells(v, r, v->up_cells[k], v->width -
                  ed_text_left(v, r->pattr, r->flags & ER_START));
        if (kind)
            r->flags |= ER_END;
    }
}

static int scroll_back(EdView *v, int n)
{
    int h = v->h, y;

    n = above(v, GUS_MIN(n, h));
    if (n == 0)
        return 0;
    memmove(v->row + n, v->row, (u16)((h + 1 - n) * (int)sizeof(EdRow)));
    rows_from_above(v, n);
    v->nup = (u8)(v->nup - n);
    memmove(v->up, v->up + n, v->nup * sizeof v->up[0]);
    memmove(v->up_cells, v->up_cells + n, v->nup);
    if (n >= h) {
        renumber(v, 0);
    } else {
        for (y = n - 1; y >= 0; y--)
            if (is_numbered(v, &v->row[y]))
                number_from_below(v, y);
        for (y = 0; y < n; y++)
            if (is_numbered(v, &v->row[y]) && v->row[y].num == 0)
                v->row[y].num = number_of(v, y);
    }
    v->top_para -= starts(v, n);
    v->top_line = NO_LINE;
    scroll_screen(v, 0, h, -n);
    ed_inval_rows(v, 0, n);
    return n;
}

int ed_scroll(EdView *v, int n)
{
    int done;

    if (v->row == NULL)
        return 0;
    ed_fix(v);
    if (n > 0) {
        done = scroll_on(v, n);
        v->cy = (i16)(v->cy - done);
    } else {
        done = scroll_back(v, -n);
        if (v->cy >= 0)
            v->cy = (i16)(v->cy + done);
        done = -done;
    }
    if (v->cy < 0 || v->cy >= v->h)
        v->cy = -1;
    return done;
}

/* ================= the cursor ================= */

void ed_put_cursor(EdView *v)
{
    if (v->w == NULL || v->hold)
        return;
    if (v->cy < 0)
        tui_win_cursor(v->w, 0, 0, 0);
    else
        tui_win_cursor(v->w, v->x + GUS_MIN(v->cx, v->cw - 1), v->y + v->cy,
                       v->overtype ? 2 : 1);
}

/* The cursor is in row y, or not on the screen (-1). */
static void cursor_at(EdView *v, int y)
{
    v->cy = (i16)y;
    if (y >= 0)
        v->cx = (i16)ed_col(v, y, v->cur);
    ed_put_cursor(v);
}

void ed_locate(EdView *v)
{
    if (v->stale || v->row == NULL)
        return;                 /* painting will do it */
    cursor_at(v, ed_row_at(v, v->cur));
}

/* Lays out with the cursor's line a third down the screen. */
static void jump(EdView *v)
{
    int n;

    v->nup = 0;
    top_forget(v);
    set_key(v->row, key_at(v, v->cur));
    n = above(v, v->h / 3);
    v->stale = 0;
    set_top(v, n > 0 ? v->up[n - 1] : row_key(v->row));
}

/* 1 if the cursor is so far from the top line that scrolling is no use. */
static int far_away(const EdView *v)
{
    u32 top = v->row[0].pos, span = (u32)v->h * (u32)v->width;

    return v->cur + span < top || v->cur > top + 2 * span;
}

void ed_reveal(EdView *v)
{
    int n, y;

    if (v->row == NULL || v->hold)
        return;
    if (v->stale) {
        if (far_away(v))
            jump(v);
        else
            ed_fix(v);
    }
    v->cy = -1;
    y = ed_row_at(v, v->cur);
    if (y >= 0) {
        cursor_at(v, y);
        return;
    }
    if (!far_away(v)) {
        if (v->cur < v->row[0].pos) {
            n = above(v, v->h / 2);
            for (y = 0; y < n && (v->up[y] & UP_POS) > v->cur; y++)
                ;
            if (y < n)
                (void)scroll_back(v, y + 1);
        } else {
            for (n = v->h / 2; n > 0 && v->cur >= v->row[v->h].pos; n--)
                if (scroll_on(v, 1) == 0)
                    break;
        }
    }
    y = ed_row_where(v, v->cur);    /* in a tall paragraph it may be near */
    if (y < 0)
        (void)scroll_back(v, -y);
    else if (y != ED_AWAY && y >= v->h)
        (void)scroll_on(v, y - v->h + 1);
    y = ed_row_at(v, v->cur);
    if (y < 0) {
        jump(v);
        y = ed_row_at(v, v->cur);
    }
    cursor_at(v, y);
}

/* ================= following changes ================= */

/* 1 if one of the characters from .. to-1 is ch, or for ch 0 a blank. */
static int contains(const EdView *v, u32 from, u32 to, u8 ch)
{
    u8 buf[PIECE];
    u16 n;

    while (from < to) {
        n = tx_read(v->t, from, buf, (u16)GUS_MIN(to - from, PIECE));
        if (n == 0)
            break;
        if (ch != 0 ? memchr(buf, ch, n) != NULL :
            memchr(buf, ' ', n) != NULL || memchr(buf, '\t', n) != NULL)
            return 1;
        from += n;
    }
    return 0;
}

/* 1 if the row is known to have no tabs: painting has found none, and
 * nothing but plain characters came since. */
static int no_tabs(const EdView *v, const EdRow *r)
{
    return r->plain && v->ops == 0;
}

/* The line breaks stay where they are if the line keeps room for the
 * character: the next word did not fit before it was put in, and the first
 * word of this line did not fit on the line before. Only a blank within the
 * first word could change that. */
int ed_rows_insert(EdView *v, u32 pos, u8 ch)
{
    EdRow *r;
    int y, c, room, n = 1, i;

    if (ch < ' ')
        return 0;
    y = pos == v->cur && v->cy >= 0 ? v->cy : ed_row_at(v, pos);
    if (y < 0)
        return 0;
    r = &v->row[y];
    if (v->show_marks && (pos == r->pos || !ed_tag_same(v, pos)))
        return 0;
    if ((r->flags & ER_TALL) || ed_align(v, r->pattr) != TXP_ALIGN_LEFT)
        return 0;
    c = y == v->cy && pos == v->cur ? v->cx - r->left
                                    : ed_col(v, y, pos) - r->left;
    room = room_of(v, r);
    if (c >= room)
        return 0;
    if (ch == ' ' && !(r->flags & ER_START) && !contains(v, r->pos, pos, 0))
        return 0;
    if (c < (int)r->cells) {
        if ((int)r->cells >= room ||
            (!no_tabs(v, r) && contains(v, pos + 1, r[1].pos + 1, '\t')))
            return 0;
        r->cells++;
    } else if (ch != ' ') {
        r->cells = (u8)(c + 1);
    }
    /* What follows moves. Blanks, too, can have a look. */
    if (!(r->flags & ER_END) || pos + 1 < r[1].pos || v->show_marks ||
        v->cur != v->anchor)
        n = 0;
    for (i = v->h - y; i > 0; i--)
        (++r)->pos++;
    inval_cells(v, y, v->row[y].left + c, n);
    return 1;
}

/* The same for a character taken out: in the last line of a paragraph
 * nothing can come up from below, and the line itself can only go up if its
 * first word got shorter. */
int ed_rows_delete(EdView *v, u32 pos, u8 ch)
{
    EdRow *r;
    int y, c, i;

    if (ch < ' ' || v->show_marks)
        return 0;
    y = ed_row_at(v, pos);
    if (y < 0)
        return 0;
    r = &v->row[y];
    if (r->flags & ER_TALL)
        return 0;
    /* Backspace: before the cursor, unless that stands at the edge because
     * blanks hang over it. */
    if (y == v->cy && pos + 1 == v->cur && v->cx - r->left < room_of(v, r))
        c = v->cx - 1 - r->left;
    else
        c = ed_col(v, y, pos) - r->left;
    if (!(r->flags & ER_END) || c >= (int)r->cells ||
        ed_align(v, r->pattr) != TXP_ALIGN_LEFT ||
        (!(r->flags & ER_START) && !contains(v, r->pos, pos, 0)) ||
        (!no_tabs(v, r) && contains(v, pos, r[1].pos - 1, '\t')))
        return 0;
    if (c == (int)r->cells - 1 && c > 0 && tx_char(v->t, pos - 1) <= ' ')
        return 0;               /* the line may end further left */
    r->cells--;
    for (i = v->h - y; i > 0; i--)
        (++r)->pos--;
    inval_cells(v, y, v->row[y].left + c, 0);
    return 1;
}

/* First row of the paragraph row y belongs to, its page break included; -1
 * if it starts above the screen. */
static int para_row(const EdView *v, int y)
{
    while (y >= 0 && !(v->row[y].flags & ER_START))
        y--;
    if (y > 0 && (v->row[y - 1].flags & ER_BREAK))
        y--;
    return y;
}

/* Finds the row from which to wrap again: a change begins at `from`, a
 * position valid before and after it. -1: above the screen. */
static int first_changed(EdView *v, u32 from, int marks)
{
    const EdRow *r = v->row;
    u16 attr;
    int y = v->h - 1;

    while (y > 0 && ((r[y].flags & (ER_NONE | ER_BREAK)) || r[y].pos > from))
        y--;
    if (r[y].flags & ER_BREAK)
        return y;
    if (marks) {
        attr = tx_para_attr(v->t, r[y].pos);
        if (attr != r[y].pattr)
            return para_row(v, y);
    }
    /* The first word may fit on the line before now, unless the change is
     * behind it, or below the last line. */
    if (!(r[y].flags & ER_START) && from < r[y + 1].pos &&
        !contains(v, r[y].pos, from, 0))
        y--;
    if (y > 0 && (r[y].flags & ER_START) && (r[y - 1].flags & ER_BREAK))
        y--;
    return y;
}

/* Loads the paragraph of row s. If no mark has changed, its end was on the
 * screen and the change does not go on behind it, the old rows know it, and
 * the next one's attributes. */
static void para_again(EdView *v, Para *p, const EdRow *old, int s,
                       u32 old_to, i32 delta, int marks)
{
    int y = s;

    if (!marks)
        while (y < v->h && !(old[y].flags & ER_END))
            y++;
    if (marks || y >= v->h || (old[y + 1].flags & ER_NONE) ||
        old[y + 1].pos <= old_to) {
        para_load(v, p, v->row[s].pos);
        return;
    }
    para_set(v, p, old[y + 1].pos - 1 + (u32)delta, old[s].pattr);
    p->known = 1;
    p->next = old[y + 1].pattr;
}

/* Wraps from row s, whose start is right, until the lines fit those of
 * `old` again. Returns the row reached and in *j the old row that has gone
 * there; h if there is none. */
static int rewrap(EdView *v, const EdRow *old, int s, u32 to, u32 old_to,
                  i32 delta, int marks, int *j)
{
    EdRow *r = v->row;
    const EdRow *o = old + s, *end = old + v->h;
    Para p;
    int y;

    para_again(v, &p, old, s, old_to, delta, marks);
    if (r[s].flags & (ER_START | ER_BREAK)) {
        /* A break line at the top of the screen may have been scrolled
         * off; and it may have come or gone. */
        if (!(p.attr & TXP_BREAK))
            r[s].flags = ER_START;
        else if (s > 0 || (r[s].flags & ER_BREAK))
            r[s].flags = ER_BREAK;
    }
    while (o <= end && o->pos < old_to)
        o++;
    for (y = s; y < v->h; y++) {
        if (y > s && r[y].pos >= to) {
            while (o <= end && (o->pos + (u32)delta < r[y].pos ||
                   (o->pos + (u32)delta == r[y].pos && o < end &&
                    (o->flags & ER_BREAK) && !(r[y].flags & ER_BREAK))))
                o++;
            if (o <= end && o->pos + (u32)delta == r[y].pos &&
                ((o->flags ^ r[y].flags) & ER_KIND) == 0 &&
                o->pattr == r[y].pattr && o->sub == r[y].sub) {
                *j = (int)(o - old);
                return y;
            }
        }
        if (r[y].pos > p.end)
            para_load(v, &p, r[y].pos);
        build(v, &p, &r[y], &r[y + 1]);
    }
    *j = v->h;
    return y;
}

/* 1 if a row ended with its paragraph at the change and does so now: its text
 * is what it was, as in a paragraph that Enter was pressed at the end of. */
static int same_end(const EdRow *r, const EdRow *old, u32 from)
{
    return (r->flags & old->flags & ER_END) && r[1].pos == from + 1 &&
           old[1].pos == from + 1;
}

/* Marks the rows s .. y-1 that were wrapped again, unless they are as
 * before; of a line that starts as before only what follows the change. */
static void inval_changed(EdView *v, int s, int y, u32 from)
{
    EdRow *r;
    const EdRow *old;

    for (; s < y; s++) {
        r = &v->row[s];
        old = v->spare + s;
        if (r->pos == old->pos && r->left == old->left &&
            r->flags == old->flags && r->pattr == old->pattr &&
            r[1].pos == old[1].pos && r->sub == old->sub &&
            r->high == old->high &&
            (r[1].pos <= from || same_end(r, old, from))) {
            r->num = old->num;
            r->plain = old->plain;
            continue;
        }
        if (!((r->flags | old->flags) & ER_TALL) &&
            v->edit_x >= (int)r->left && r->pos == old->pos &&
            r->left == old->left && r->pattr == old->pattr &&
            ((r->flags ^ old->flags) & ER_KIND) == 0 && r->pos <= from &&
            from < old[1].pos && r[1].pos >= from) {
            r->num = old->num;
            /* Of several changes one may have brought a tab. */
            r->plain = (u8)(v->ops <= 1 && old->plain);
            inval_cells(v, s, v->edit_x, 0);
            continue;
        }
        ed_inval_rows(v, s, s + 1);
    }
}

/* The lines at old rows j .. are now at y ..: moves them on the screen, or
 * has them painted if that is less than the 20 bytes scrolling takes. */
static void move_rows(EdView *v, const EdRow *old, int y, int j)
{
    int i, end = j, cells = 0;

    for (i = j; i < v->h && !(old[i].flags & ER_NONE); i++) {
        cells += old[i].cells;
        if (old[i].flags & ER_BREAK)
            cells = v->cw;
        end = i + 1;
    }
    if (cells > 8)
        scroll_screen(v, GUS_MIN(y, j), v->h, j - y);
    else
        ed_inval_rows(v, GUS_MIN(y, j), GUS_MAX(end, end + y - j));
}

int ed_tall_change(EdView *v, u32 pos, u32 to, i32 delta)
{
    EdRow *r = v->row;
    u32 end;
    int y, high;

    if (v->stale || r == NULL)
        return 0;
    for (y = 0; y < v->h; y++, r++) {
        if (!(r->flags & ER_TALL) || (y > 0 && r->sub != 0) || pos < r->pos ||
            pos > (end = tx_para_end(v->t, r->pos)))
            continue;
        high = ed_tall_height(v, r->pos, end, r->pattr);
        if (high != (int)r->high || to > end) {
            ed_go_stale(v);
            return 1;
        }
        v->cy = -1;
        ed_inval_range(v, r->pos, end + 1);
        for (pos = r->pos; y <= v->h; y++, r++)
            if (r->pos != pos)
                r->pos += (u32)delta;
        return 1;
    }
    return 0;
}

int ed_any_tall(EdView *v)
{
    int y;

    for (y = 0; y < v->h; y++)
        if (v->row[y].flags & ER_TALL)
            return 1;
    return !(v->row[y].flags & ER_NONE) && ed_tall(v, v->row[y].pattr);
}

void ed_rows_change(EdView *v, u32 from, u32 to, i32 delta, int marks)
{
    EdRow *r = v->row, *old = v->spare;
    u32 old_to = to - (u32)delta;
    int h = v->h, s, y, j, i, k;

    v->cy = -1;
    if (marks || from < r->pos)
        v->nup = 0;
    if (from >= r->pos && ed_any_tall(v) && ed_tall_change(v, from, to, delta))
        return;
    if (old_to < r->pos) {
        /* Above the screen: only the positions change, if the line at the
         * top still begins there. */
        if (!(r->flags & (ER_KIND | ER_TALL)) &&
            tx_para_start(v->t, r->pos + (u32)delta) <= to) {
            r->pos += (u32)delta;
            ed_go_stale(v);
            return;
        }
        for (i = 0; i <= h; i++)
            r[i].pos += (u32)delta;
        if (marks) {
            v->top_ok = 0;
            renumber(v, 0);
        }
        return;
    }
    if (from < r->pos)
        s = -1;
    else if (from > r[h].pos + (u32)v->width && !marks)
        return;
    else
        s = first_changed(v, from, marks);
    if (s < 0) {
        r->pos = GUS_MIN(from, r->pos);
        ed_go_stale(v);
        return;
    }
    memcpy(old, r, (u16)((h + 1) * (int)sizeof(EdRow)));
    y = rewrap(v, old, s, to, old_to, delta, marks, &j);
    k = j - y;
    if (y < h) {
        for (i = y; i <= h && i + k <= h; i++) {
            r[i] = old[i + k];
            r[i].pos += (u32)delta;
        }
        if (i <= h)
            build_from(v, i - 1);
        if (k != 0)
            move_rows(v, old, y, j);
    }
    inval_changed(v, s, y, from);
    renumber(v, s);
}

/* ================= for tests ================= */

int ed_rows_check(EdView *v)
{
    EdRow *r = v->row, *was = v->spare;
    u16 line;
    int y, ok;

    if (v->stale || r == NULL)
        return 1;
    if (r->flags & ER_TALL) {
        if (r->pos != tx_para_start(v->t, r->pos))
            return 0;
    } else if (!(r->flags & ER_KIND) &&
               (r->pos != line_start(v, r->pos, &line) ||
                r->pos == tx_para_start(v->t, r->pos))) {
        return 0;
    }
    memcpy(was, r, (u16)((v->h + 1) * (int)sizeof(EdRow)));
    r->pattr = tx_para_attr(v->t, r->pos);
    build_from(v, 0);
    for (y = 0; y < v->h; y++) {
        r = &v->row[y];
        if (is_numbered(v, r))
            r->num = number_of(v, y);
    }
    ok = 1;
    for (y = 0; y <= v->h && ok; y++) {
        r = &v->row[y];
        ok = r->pos == was[y].pos && r->pattr == was[y].pattr &&
             r->sub == was[y].sub &&
             ((r->flags ^ was[y].flags) & ER_KIND) == 0;
        if (y < v->h && ok)
            ok = r->num == was[y].num && r->left == was[y].left &&
                 r->cells == was[y].cells && r->flags == was[y].flags;
    }
    memcpy(v->row, was, (u16)((v->h + 1) * (int)sizeof(EdRow)));
    return ok;
}
