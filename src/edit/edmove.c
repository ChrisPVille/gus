/* edmove.c -- moving the cursor by keys and mouse. */
#include "ed_int.h"
#include "gusres.h"

/* A position to the left or right; with a selection that ends, its edge. */
static u32 beside(EdView *v, int right, int extend)
{
    u32 from, to;

    if (ed_get_selection(v, &from, &to) && !extend)
        return right ? to : from;
    if (right)
        return GUS_MIN(v->cur + 1, ed_last(v));
    return v->cur > 0 ? v->cur - 1 : 0;
}

static u32 line_edge(EdView *v, int end)
{
    const EdRow *r;
    u32 from, to;

    ed_reveal(v);
    if (v->cy < 0)
        return v->cur;
    r = &v->row[v->cy];
    if (r->flags & ER_TALL) {
        if (!ed_cell(v, v->cur, &from, &to))
            return r->pos;
        return end ? to : from;
    }
    return end ? r[1].pos - 1 : r->pos;
}

static u32 para_up(EdView *v)
{
    u32 at = tx_para_start(v->t, v->cur);

    return at == v->cur && at > 0 ? tx_para_start(v->t, at - 1) : at;
}

static u32 para_down(EdView *v)
{
    return GUS_MIN(tx_para_end(v->t, v->cur) + 1, ed_last(v));
}

/* Column vertical movement keeps to. */
static int goal(EdView *v)
{
    ed_reveal(v);
    if (v->goal < 0)
        v->goal = v->cx;
    return v->goal;
}

/* The place in row y that is below or above the cursor: not inside a tag. */
static u32 place_at(EdView *v, int y, int dir)
{
    return tx_tag_edge(v->t, ed_pos_at(v, y, v->goal), dir > 0);
}

/* Moves to row y, or the next one in direction dir that has text. */
static void to_row(EdView *v, int y, int dir, int extend)
{
    while (y >= 0 && y < v->h && (v->row[y].flags & (ER_BREAK | ER_NONE)))
        y += v->row[y].flags & ER_NONE ? -1 : dir;
    if (y < 0 || y >= v->h)
        return;
    ed_move(v, place_at(v, y, dir), extend);
}

static void by_line(EdView *v, int dir, int extend)
{
    u32 pos;
    int y;

    (void)goal(v);
    y = GUS_MAX(v->cy, 0) + dir;
    for (;;) {
        if (y < 0 || y >= v->h) {
            if (ed_scroll(v, dir) == 0)
                return;
            y -= dir;
        }
        if (v->row[y].flags & ER_NONE)
            return;
        if (!(v->row[y].flags & ER_BREAK)) {
            pos = place_at(v, y, dir);
            /* Several lines may be one place: of an object, beside a cell with
             * less text than its neighbour. */
            if (pos != v->cur || !(v->row[y].flags & ER_TALL))
                break;
        }
        y += dir;
    }
    ed_move(v, pos, extend);
}

/* One line stays in sight. At the edge of the document the cursor goes to
 * the first or last line. */
static void by_page(EdView *v, int dir, int extend)
{
    int n = GUS_MAX(v->h - 1, 1), y, done;

    (void)goal(v);
    y = GUS_MAX(v->cy, 0);
    if (dir > 0 && (v->row[v->h].flags & ER_NONE)) {
        y = v->h - 1;
        done = 0;
    } else {
        done = ed_scroll(v, dir * n);
        if (dir < 0)
            y = GUS_MAX(y - (n + done), 0);
    }
    to_row(v, y, done != 0 || dir < 0 ? 1 : -1, extend);
}

int ed_move_command(EdView *v, u16 cmd)
{
    static const u16 select[][2] = {
        { CMD_EDIT_SELECT_LEFT, CMD_EDIT_LEFT },
        { CMD_EDIT_SELECT_RIGHT, CMD_EDIT_RIGHT },
        { CMD_EDIT_SELECT_UP, CMD_EDIT_UP },
        { CMD_EDIT_SELECT_DOWN, CMD_EDIT_DOWN },
        { CMD_EDIT_SELECT_WORDLEFT, CMD_EDIT_WORDLEFT },
        { CMD_EDIT_SELECT_WORDRIGHT, CMD_EDIT_WORDRIGHT },
        { CMD_EDIT_SELECT_HOME, CMD_EDIT_HOME },
        { CMD_EDIT_SELECT_END, CMD_EDIT_END },
        { CMD_EDIT_SELECT_PAGEUP, CMD_EDIT_PAGEUP },
        { CMD_EDIT_SELECT_PAGEDOWN, CMD_EDIT_PAGEDOWN },
        { CMD_EDIT_SELECT_TOP, CMD_EDIT_TOP },
        { CMD_EDIT_SELECT_BOTTOM, CMD_EDIT_BOTTOM },
        { CMD_EDIT_SELECT_PARAUP, CMD_EDIT_PARAUP },
        { CMD_EDIT_SELECT_PARADOWN, CMD_EDIT_PARADOWN }
    };
    int extend = v->extend;
    u32 to;
    u16 i;

    if (v->row == NULL)
        return GE_UNSUPPORTED;
    for (i = 0; i < GUS_COUNT(select); i++)
        if (select[i][0] == cmd) {
            cmd = select[i][1];
            extend = 1;
            break;
        }
    switch (cmd) {
    case CMD_EDIT_UP:
        by_line(v, -1, extend);
        return GE_OK;
    case CMD_EDIT_DOWN:
        by_line(v, 1, extend);
        return GE_OK;
    case CMD_EDIT_PAGEUP:
        by_page(v, -1, extend);
        return GE_OK;
    case CMD_EDIT_PAGEDOWN:
        by_page(v, 1, extend);
        return GE_OK;
    case CMD_EDIT_LEFT:
        to = beside(v, 0, extend);
        break;
    case CMD_EDIT_RIGHT:
        to = beside(v, 1, extend);
        break;
    case CMD_EDIT_WORDLEFT:
        to = v->cur > 0 ? tx_word_start(v->t, v->cur - 1) : 0;
        break;
    case CMD_EDIT_WORDRIGHT:
        to = tx_word_next(v->t, v->cur);
        break;
    case CMD_EDIT_HOME:
        to = line_edge(v, 0);
        break;
    case CMD_EDIT_END:
        to = line_edge(v, 1);
        break;
    case CMD_EDIT_TOP:
        to = 0;
        break;
    case CMD_EDIT_BOTTOM:
        to = ed_last(v);
        break;
    case CMD_EDIT_PARAUP:
        to = para_up(v);
        break;
    case CMD_EDIT_PARADOWN:
        to = para_down(v);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    v->goal = -1;
    ed_move(v, ed_snap(v, to, to > v->cur && cmd != CMD_EDIT_END &&
                       cmd != CMD_EDIT_BOTTOM), extend);
    return GE_OK;
}

/* The view goes n lines on. The cursor stays in the text, and so may leave the
 * screen until it is moved or something is typed. The bar tells of the view then. */
static void wheel(EdView *v, int n)
{
    if (ed_scroll(v, n) == 0)
        return;
    ed_locate(v);
    tui_win_vscroll(v->w, v->cy >= 0 ? v->cur : v->row[v->h].flags & ER_NONE
                    ? ed_last(v) : v->row[0].pos, ed_last(v));
}

/* The word at pos, or in what stands for a word there: a cell, a line. 0: there
 * is none, but a blank or the text of an object. */
static int word_at(EdView *v, u32 pos, u32 *from, u32 *to)
{
    const u16 pattr = tx_para_attr(v->t, pos);
    u32 a = tx_para_start(v->t, pos), b = tx_para_end(v->t, pos);
    u8 ch = ' ';

    if (ed_tall(v, pattr) >= ED_DEF ||
        (ed_tall(v, pattr) == ED_ROW && !ed_cell(v, pos, &a, &b)) || pos >= b)
        return 0;
    (void)tx_read(v->t, pos, &ch, 1);
    if (ch <= ' ')
        return 0;
    *from = GUS_MAX(tx_word_start(v->t, pos), a);
    *to = GUS_MIN(tx_word_next(v->t, pos), b);
    for (; *to > pos + 1; --*to) {      /* without the blanks behind it */
        (void)tx_read(v->t, *to - 1, &ch, 1);
        if (ch > ' ')
            break;
    }
    return 1;
}

int ed_mouse(EdView *v, const TuiEvent *ev)
{
    int y = ev->y - v->y, x = ev->x - v->x;
    u32 from, to;

    if (v->row == NULL)
        return 1;
    if (ev->type == TUI_EV_SCROLL) {
        wheel(v, (i16)ev->key);
        return 1;
    }
    if (ev->mouse == SM_RELEASE)
        return 1;
    if ((ev->mouse != SM_PRESS && ev->mouse != SM_MOVE) || ev->button != 1)
        return 0;
    ed_fix(v);
    if (ev->mouse == SM_MOVE) {
        if (y < 0)
            (void)ed_scroll(v, -1);
        else if (y >= v->h)
            (void)ed_scroll(v, 1);
    }
    y = GUS_MAX(0, GUS_MIN(y, v->h - 1));
    v->goal = (i16)GUS_MAX(x, 0);
    if (ev->mouse == SM_PRESS)
        v->extend = 0;
    to_row(v, y, 1, ev->mouse == SM_MOVE || v->extend);
    v->goal = -1;
    /* A double click selects the word; dragged on, it is the least there is. */
    if (tui_twice == 2 &&
        word_at(v, ev->mouse == SM_PRESS ? v->cur : v->anchor, &from, &to) &&
        (ev->mouse == SM_PRESS || (v->cur >= from && v->cur < to)))
        ed_select(v, from, to);
    return 1;
}
