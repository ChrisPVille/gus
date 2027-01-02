/* reclist.c -- the list widget, and the fields of one record as text. */
#include "rec_int.h"
#include "gusos.h"
#include "tui_dlg.h"
#include "gusres.h"
#include "docpres.h"
#include <string.h>

#define TYPE_MS 1500            /* letters typed faster form one word */
#define DOUBLE_MS 500
/* With what the main loop does a slice shall take less than 20 ms on the
 * 68010, even if the work is harder than thought. Painting a row takes as
 * long. */
#define SLICE_MS 12
#define NARROW 30               /* two rows of such a list are one slice */
#define FIRST 5                 /* slices for a page before the first paint */
#define HOLD 8                  /* slices until rows found are shown */
#define LABEL_W 13              /* of the labels of details */

/* ================= places ================= */

static int rows_of(const RecList *l)
{
    return GUS_MAX((int)l->h - 1, 1);
}

static void damage_row(RecList *l, u16 row)
{
    if (row >= l->top && row - l->top < (u16)rows_of(l) && l->w > 0)
        tui_win_invalidate(l->win, l->x - l->lead, l->y + 1 + (int)(row - l->top),
                           l->w + l->lead, 1);
}

/* Width of column i. */
static int col_width(const RecList *l, int i)
{
    int left = l->w - (l->ncols - 1), n = 0, k;

    if (l->col[i].width)
        return l->col[i].width;
    for (k = 0; k < l->ncols; k++) {
        left -= l->col[k].width;
        n += l->col[k].width == 0;
    }
    /* The last of them takes what does not divide. */
    for (k = i + 1; k < l->ncols && l->col[k].width; k++)
        ;
    return GUS_MAX(k == l->ncols ? left - left / n * (n - 1) : left / n, 1);
}

/* The highlight comes or goes: without colours that shows in the first column
 * only. */
static void damage_mark(RecList *l, u16 row)
{
    i16 w = l->w;

    if (!scr_caps()->colors)
        l->w = (i16)GUS_MIN(col_width(l, 0), (int)w);
    damage_row(l, row);
    l->w = w;
}

void rec_list_damage(RecList *l)
{
    l->drawn = (u8)rows_of(l);
    if (l->w > 0 && l->h > 0)
        tui_win_invalidate(l->win, l->x - l->lead, l->y, l->w + l->lead, l->h);
}

void rec_list_cursor(RecList *l)
{
    int row = (int)(l->cur - l->top);

    if (row >= 0 && row < rows_of(l))
        tui_win_cursor(l->win, l->x, l->y + 1 + row,
                       !scr_caps()->hide_cursor);
}

/* Puts the first row where the highlighted one shows. Returns 1 if it
 * moved. */
static int fit(RecList *l, u16 count)
{
    u16 rows = (u16)rows_of(l), top = l->top;

    if (l->cur < l->top)
        l->top = l->cur;
    else if (l->cur - l->top >= rows)
        l->top = (u16)(l->cur - rows + 1);
    if (l->top > 0 && count - l->top < rows)
        l->top = (u16)(count > rows ? count - rows : 0);
    return l->top != top;
}

static void scroll_bar(RecList *l, u16 count)
{
    u16 rows = (u16)rows_of(l);

    tui_win_vscroll(l->win, l->top, count > rows ? count - rows : 0);
}

/* ================= following the view ================= */

static void on_view(void *ctx, RecView *v, int what, u16 row)
{
    RecList *l = (RecList *)ctx;

    (void)v;
    if (what == REC_CH_ROW) {
        damage_row(l, row);
        if (row == l->cur && l->moved != NULL)
            l->moved(l->ctx);
        return;
    }
    if (what == REC_CH_ALL)
        row = 0;
    if (!l->stale || row < l->shown)
        l->shown = row;                 /* the first that may differ */
    l->stale = 1;
}

/* The row of a record, REC_NONE if the view does not show it. */
static u16 row_of(const RecList *l, u32 id)
{
    const RecSet *s = rec_view_set(l->view);

    if (id == 0)
        return REC_NONE;
    if (rec_id(s, rec_list_at(l)) == id)
        return l->cur;                  /* as mostly */
    return rec_view_row(l->view, rec_find(s, id));
}

static void damage_lines(RecList *l, int from, int to)
{
    if (from < to && l->w > 0)
        tui_win_invalidate(l->win, l->x - l->lead, l->y + 1 + from, l->w + l->lead,
                           to - from);
}

/* Lines that have a row. */
static int lines_used(const RecList *l)
{
    u16 count = rec_view_count(l->view);

    return count > l->top ? GUS_MIN((int)(count - l->top), rows_of(l)) : 0;
}

/* Paints up to n lines of those that were left for idle time. */
static void paint_some(RecList *l, int n)
{
    int to = GUS_MIN((int)l->to, rows_of(l));

    if (l->from >= l->to)
        return;
    to = GUS_MIN(to, l->from + n);
    damage_lines(l, l->from, to);
    l->from = (u8)to;
    if (to < GUS_MIN((int)l->to, rows_of(l)))
        return;
    l->from = l->to = 0;
    l->drawn = (u8)lines_used(l);
}

/* Finds the highlighted record again after rows changed. The rows are painted
 * at once or, line by line, in idle time. */
static void follow(RecList *l, int idle)
{
    u16 count, row, top = l->top;
    u32 id = l->cur_id;
    int k;

    if (!l->stale)
        return;
    l->stale = 0;
    count = rec_view_count(l->view);
    row = row_of(l, id);
    if (row != REC_NONE) {
        l->cur = row;
    } else {
        l->cur = count > 0 ? GUS_MIN(l->cur, (u16)(count - 1)) : 0;
        /* A search may find the record yet. */
        if (!rec_view_busy(l->view) || id == 0)
            l->cur_id = rec_id(rec_view_set(l->view), rec_list_at(l));
    }
    if (fit(l, count) || l->shown < l->top)
        l->shown = l->top;
    k = (int)(l->shown - l->top);
    if (top != l->top)
        k = 0;
    if (k < rows_of(l)) {
        l->from = (u8)(l->from < l->to ? GUS_MIN((int)l->from, k) : k);
        l->to = (u8)GUS_MAX(lines_used(l), (int)l->drawn);
        if (!idle)
            paint_some(l, 255);
    }
    if (!idle || !rec_view_busy(l->view))
        scroll_bar(l, count);
    rec_list_cursor(l);
    if (l->moved != NULL)
        l->moved(l->ctx);
}

static void sync(RecList *l)
{
    follow(l, 0);
    paint_some(l, 255);
}

/* The rows of a file that is being looked through: makes sure that there are
 * `row` + 1, if there will be. */
static void known(RecList *l, i32 row)
{
    RecSet *s = rec_view_set(l->view);

    while (row >= (i32)rec_view_count(l->view) && rec_scan(s, 32))
        ;
    follow(l, 1);
}

void rec_list_init(RecList *l, TuiWin *w, RecView *v)
{
    memset(l, 0, sizeof *l);
    l->win = w;
    l->view = v;
    l->stale = 1;
    rec_view_notify(v, on_view, l);
}

void rec_list_place(RecList *l, int x, int y, int w, int h)
{
    l->lead = (u8)(l->doc != NULL && doc_peers(l->doc) != NULL && w > 1);
    l->x = (i16)(x + l->lead);
    l->y = (i16)y;
    l->w = (i16)(w - l->lead);
    l->h = (i16)h;
    fit(l, rec_view_count(l->view));
    rec_list_damage(l);
    scroll_bar(l, rec_view_count(l->view));
    rec_list_cursor(l);
}

void rec_list_begin(RecList *l)
{
    int n;

    for (n = 0; n < FIRST && rec_view_busy(l->view) &&
         rec_view_count(l->view) < (u16)rows_of(l); n++)
        (void)rec_view_slice(l->view, SLICE_MS);
    follow(l, 1);
    l->from = l->to = 0;
    l->drawn = (u8)lines_used(l);
}

RecNo rec_list_at(const RecList *l)
{
    return rec_view_at(l->view, l->cur);
}

/* ================= painting ================= */

/* Makes one line of a value, without the id of a reference. */
static void one_line(int type, char *buf, u16 size)
{
    char *p;
    const char *q;

    for (p = buf; *p; p++)
        if (*p == '\n' || *p == '\t')
            *p = ' ';
    if (type == REC_T_BOOL && buf[0])
        gus_strlcpy(buf, tui_str(STR_REC_YES), size);
    if (type == REC_T_REF) {
        q = strchr(buf, ' ');
        q = q != NULL ? q + 1 : buf;
        memmove(buf, q, strlen(q) + 1);
    }
}

/* What a list shows of a field. */
static void cell_text(const RecSet *s, RecNo no, int f, char *buf, u16 size)
{
    rec_get(s, no, f, buf, size);
    one_line(rec_field_info(s, f)->type, buf, size);
}

/* Draws s in width cells; the text in one attribute, the rest in another. */
static void put_cell(TuiWin *w, int x, int y, int width, const char *s,
                     ScrAttr text, ScrAttr rest)
{
    int n = (int)strlen(s);

    if (n > width) {
        tw_putn(w, x, y, (const u8 *)s, width - 1, text);
        tw_put(w, x + width - 1, y, SG_ELLIPSIS, text);
        return;
    }
    tw_putn(w, x, y, (const u8 *)s, n, text);
    tw_fill(w, x + n, y, width - n, 1, ' ', rest);
}

static void paint_row(RecList *l, int y, u16 row, int x0, int x1)
{
    const RecSet *s = rec_view_set(l->view);
    RecNo no = rec_view_at(l->view, row);
    int i, x = l->x, end = l->x + l->w, wide, role, on = row == l->cur;
    ScrAttr a, sel, rest;
    char buf[100];

    if (no == REC_NONE) {
        tw_fill(l->win, x, y, l->w, 1, ' ', tui_attr(TR_TEXT));
        return;
    }
    role = l->role != NULL ? l->role(l->ctx, no) : TR_TEXT;
    a = rest = tui_attr(role);
    sel = tui_attr(TR_TEXT_SEL);
    if (on)     /* in colour the whole row, else the text of one column */
        a = rest = SCR_ATTR(SCR_ATTR_COLOR(sel), SCR_ATTR_MONO(a));
    for (i = 0; i < l->ncols && x < end; i++) {
        wide = GUS_MIN(col_width(l, i), end - x);
        if (x >= x1 || x + wide < x0) {
            x += wide + 1;              /* nothing to do there */
            continue;
        }
        if (l->cell != NULL)
            l->cell(l->ctx, no, i, buf, sizeof buf);
        else
            cell_text(s, no, l->col[i].field, buf, sizeof buf);
        if (on && i == 0 && buf[0] == 0)
            gus_strlcpy(buf, tui_str(STR_REC_BLANK), sizeof buf);
        put_cell(l->win, x, y, wide, buf, on && i == 0 ? sel : a, rest);
        x += wide;
        if (x < end)
            tw_put(l->win, x++, y, ' ', rest);
    }
    if (x < end)
        tw_fill(l->win, x, y, end - x, 1, ' ', rest);
}

static void paint_titles(RecList *l)
{
    const RecSet *s = rec_view_set(l->view);
    ScrAttr a = tui_attr(TR_HEADING);
    int i, x = l->x, end = l->x + l->w, wide;

    for (i = 0; i < l->ncols && x < end; i++) {
        wide = GUS_MIN(col_width(l, i), end - x);
        put_cell(l->win, x, l->y, wide,
                 rec_field_info(s, l->col[i].field)->label, a, a);
        x += wide;
        if (x < end)
            tw_put(l->win, x++, l->y, ' ', a);
    }
    if (x < end)
        tw_fill(l->win, x, l->y, end - x, 1, ' ', a);
}

void rec_list_paint(RecList *l)
{
    int x0, x1, y0, y1, y;

    if (l->w <= 0 || l->h <= 0)
        return;
    tw_dirty_cols(l->win, &x0, &x1);
    if (x0 >= l->x + l->w || x1 <= l->x - l->lead)
        return;
    tw_dirty_rows(l->win, &y0, &y1);
    y0 = GUS_MAX(y0, (int)l->y);
    y1 = GUS_MIN(y1, l->y + l->h);
    if (x0 < l->x && l->lead)
        rec_peers_paint(l, y0, y1);
    rec_text_hold(1);
    for (y = y0; y < y1; y++) {
        if (y == l->y) {
            paint_titles(l);
            continue;
        }
        if ((u16)(l->top + (y - l->y - 1)) >= rec_view_count(l->view)) {
            tw_fill(l->win, l->x, y, l->w, y1 - y, ' ', tui_attr(TR_TEXT));
            break;                      /* no more rows */
        }
        if (y > l->y)
            paint_row(l, y, (u16)(l->top + (y - l->y - 1)), x0, x1);
    }
    rec_text_hold(-1);
}

/* ================= moving about ================= */

/* The highlight went over the edge by one row, and other rows are in all
 * lines: its line is painted at once, and what it left behind; the others
 * follow in idle time, unless the next key comes first. */
static void leave_lines(RecList *l, int left)
{
    l->from = 0;
    l->to = (u8)GUS_MAX(lines_used(l), (int)l->drawn);
    damage_mark(l, (u16)(l->top + left));
    damage_row(l, l->cur);
}

void rec_list_go(RecList *l, i32 row)
{
    u16 count, old, top, rows = (u16)rows_of(l);

    if (row - (i32)l->cur > 1 || (i32)l->cur - row > 1)
        sync(l);
    known(l, row);
    count = rec_view_count(l->view);
    if (count == 0)
        return;
    old = l->cur;
    top = l->top;
    l->cur = (u16)(row < 0 ? 0 : row >= (i32)count ? count - 1 : row);
    fit(l, count);
    /* On a serial line the list is slow to repaint: go on by half of it. */
    if (scr_caps()->baud && l->top != top) {
        if (l->top == top + 1)
            l->top = (u16)(l->top + rows / 2);
        else if (l->top + 1U == top)
            l->top = (u16)GUS_MAX((int)l->top - (int)(rows / 2), 0);
        fit(l, count);
    }
    if (l->top != top && (l->cur == old + 1 || l->cur + 1 == old)) {
        leave_lines(l, (int)(old - top));
        scroll_bar(l, count);
    } else if (l->top != top) {
        l->from = l->to = 0;
        rec_list_damage(l);
        scroll_bar(l, count);
    } else if (l->cur != old) {
        damage_mark(l, old);
        damage_mark(l, l->cur);
    }
    rec_list_cursor(l);
    if (l->cur != old || l->cur_id == 0) {
        l->cur_id = rec_id(rec_view_set(l->view), rec_list_at(l));
        if (l->moved != NULL)
            l->moved(l->ctx);
    }
}

int rec_list_show(RecList *l, u32 id)
{
    u16 row;

    (void)rec_find(rec_view_set(l->view), id);  /* may look for more rows */
    sync(l);
    row = row_of(l, id);
    if (row == REC_NONE)
        return 0;
    rec_list_go(l, row);
    return 1;
}

int rec_list_command(RecList *l, u16 cmd)
{
    i32 to;

    follow(l, 1);
    to = l->cur;
    switch (cmd) {
    case CMD_EDIT_UP:
        to--;
        break;
    case CMD_EDIT_DOWN:
        to++;
        break;
    case CMD_EDIT_PAGEUP:
        to -= rows_of(l);
        break;
    case CMD_EDIT_PAGEDOWN:
        to += rows_of(l);
        break;
    case CMD_EDIT_TOP:
        to = 0;
        break;
    case CMD_EDIT_BOTTOM:
        to = 0xFFFF;
        break;
    default:
        return GE_UNSUPPORTED;
    }
    l->ntyped = 0;
    rec_list_go(l, to);
    return GE_OK;
}

/* A letter: goes to the next record that begins with what was typed. */
static void type_letter(RecList *l, int c)
{
    u32 now = os_ticks();
    u16 row, next;

    if (now - l->typed_at > TYPE_MS || l->ntyped >= sizeof l->typed - 1)
        l->ntyped = 0;
    l->typed_at = now;
    l->typed[l->ntyped++] = (char)c;
    l->typed[l->ntyped] = 0;
    row = rec_view_seek(l->view, l->typed);
    if (row == REC_NONE) {
        l->ntyped--;
        scr_bell();
        return;
    }
    /* The first letter again goes on to the next such record. */
    next = (u16)(l->cur + 1);
    if (l->ntyped == 1 && row <= l->cur &&
        rec_view_begins(l->view, next, l->typed))
        row = next;
    rec_list_go(l, row);
}

int rec_list_event(RecList *l, const TuiEvent *ev)
{
    u32 now;
    i32 row;

    if (ev->type == TUI_EV_CHAR) {
        if (ev->key < ' ' || (ev->key == ' ' && l->ntyped == 0))
            return 0;
        sync(l);
        type_letter(l, (int)ev->key);
        return REC_L_USED;
    }
    if (ev->type != TUI_EV_MOUSE)
        return 0;
    if (ev->mouse == SM_WHEEL_UP || ev->mouse == SM_WHEEL_DOWN) {
        rec_list_go(l, (i32)l->cur + (ev->mouse == SM_WHEEL_UP ? -3 : 3));
        return REC_L_USED;
    }
    if (ev->mouse != SM_PRESS || ev->button != 1 || ev->x < l->x ||
        ev->x >= l->x + l->w || ev->y <= l->y || ev->y >= l->y + l->h)
        return 0;
    sync(l);
    now = os_ticks();
    row = (i32)l->top + (ev->y - l->y - 1);
    if (row >= (i32)rec_view_count(l->view))
        return REC_L_USED;
    if (row == (i32)l->cur && now - l->click_at < DOUBLE_MS) {
        l->click_at = now - DOUBLE_MS;
        return REC_L_OPEN;
    }
    l->click_at = now;
    rec_list_go(l, row);
    return REC_L_USED;
}

RecNo rec_list_wait(RecList *l)
{
    if (rec_view_count(l->view) == 0 && rec_view_wait(l->view, 0))
        l->stale = 1;
    follow(l, 1);
    return rec_list_at(l);
}

int rec_list_idle(RecList *l)
{
    int more = rec_view_busy(l->view);

    if (!l->stale && !more && l->from >= l->to) {
        l->held = 0;
        return 0;               /* on DOS without loading anything */
    }
    if (l->from < l->to && (!more || (l->turn ^= 1) != 0)) {
        paint_some(l, l->w < NARROW ? 2 : 1);
        return 1;
    }
    more = more && rec_view_slice(l->view, SLICE_MS);

    /* A filter finds rows a few at a time: a page of them is painted once,
     * unless they are slow to come. */
    if (more && l->stale && l->held < HOLD &&
        rec_view_count(l->view) < (u16)rows_of(l)) {
        l->held++;
        return 1;
    }
    l->held = 0;
    follow(l, 1);
    return more || l->from < l->to;
}

/* ================= the details of a record ================= */

void rec_detail_paint(TuiWin *w, const RecSet *s, RecNo no, int x, int y,
                      int width, int height)
{
    int f, n, y0, y1, end = y + height, first, at = x + LABEL_W;
    char *buf = NULL;
    const char *p, *next;
    const u8 *v = NULL, *last = NULL;
    u16 len;
    MemH h = 0;

    tw_dirty_rows(w, &y0, &y1);
    if (no != REC_NONE)
        buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (buf != NULL) {
        v = rec_lock(s, no, &len, &h);
        last = v + len;
    }
    /* Column by column: no look-up for each field. */
    for (f = 0; buf != NULL && f < rec_field_count(s) && y < end; f++) {
        v = rec_col(v, last, f > 0, &len);
        if (len == 0 || rec_hidden(rec_field_info(s, f)))
            continue;
        rec_decode(v, len, buf, REC_TEXT_MAX + 1);
        if (rec_field_info(s, f)->type != REC_T_MEMO)
            one_line(rec_field_info(s, f)->type, buf, REC_TEXT_MAX + 1);
        first = 1;
        for (p = buf; p != NULL && y < end; p = next, y++) {
            n = tui_wrap(p, GUS_MAX(width - LABEL_W, 1), &next);
            if (y >= y0 && y < y1) {
                put_cell(w, x, y, LABEL_W - 1,
                         first ? rec_field_info(s, f)->label : "",
                         tui_attr(TR_TEXT_DIM), tui_attr(TR_TEXT));
                tw_put(w, at - 1, y, ' ', tui_attr(TR_TEXT));
                tw_putn(w, at, y, (const u8 *)p, n, tui_attr(TR_TEXT));
                tw_fill(w, at + n, y, width - LABEL_W - n, 1, ' ',
                        tui_attr(TR_TEXT));
            }
            first = 0;
        }
    }
    if (buf != NULL)
        mem_unlock(h);
    mem_pfree(buf);
    if (y < end)
        tw_fill(w, x, y, width, end - y, ' ', tui_attr(TR_TEXT));
}
