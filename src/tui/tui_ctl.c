/* tui_ctl.c -- the controls of dialogs: painting, fields, lists. */
#include "gus.h"
#include "guscore.h"
#include "tui_dlg.h"
#include "gusres.h"
#include "guschar.h"
#include <string.h>

#define ROW_MAX 160             /* longest row of a list */
#define DROP_ROWS 8             /* most rows a drop-down list shows */

int tui_ctl_is_field(const Ctl *c)
{
    return c->kind == RC_EDIT ||
        (c->kind == RC_COMBO && (c->flags & RCF_EDIT));
}

int tui_ctl_takes_letters(const Ctl *c)
{
    return c->kind == RC_EDIT || c->kind == RC_COMBO ||
        tui_ctl_is_list(c) || c->kind == RC_GRID;
}

int tui_ctl_is_list(const Ctl *c)
{
    return c->kind == RC_LIST || c->kind == RC_TREE;
}

TuiGrid *tui_ctl_grid(TuiDlg *d, int i)
{
    const Ctl *c = &d->ctl[i];
    TuiGrid *g = (TuiGrid *)c->ctx;

    if (c->kind != RC_GRID || g == NULL)
        return NULL;
    if (g->w != d->win || g->cw != c->w)
        tui_grid_place(g, d->win, c->x, c->y, c->w, c->h);
    return g;
}

const char *tui_ctl_row(const Ctl *c, u16 row)
{
    static char buf[ROW_MAX];

    buf[0] = 0;
    if (c->fn != NULL && row < c->lv.count)
        c->fn(c->ctx, row, buf, sizeof buf);
    return buf;
}

/* Cells for the text of a field or combo. */
static int field_width(const Ctl *c)
{
    return c->kind == RC_COMBO ? c->w - 1 : c->w;
}

/* ================= painting ================= */

/* Attribute for the dialog's background and texts. */
static ScrAttr base(const TuiDlg *d, int role)
{
    ScrAttr a = tui_attr(role);

    if (!d->error)
        return a;
    if (scr_caps()->colors)
        a = tui_attr(TR_ERROR);
    return SCR_ATTR(SCR_ATTR_COLOR(a), role == TR_DIALOG ? 0 : SCR_BOLD);
}

/* Attribute of a disabled control. */
static ScrAttr dim(void)
{
    const u8 back = (u8)(SCR_ATTR_COLOR(tui_attr(TR_DIALOG)) & 0x70);

    return SCR_ATTR(back == SC_PAIR(0, SC_BLUE)     /* no grey is read there */
                    ? SCR_ATTR_COLOR(tui_attr(TR_TEXT_DIM))
                    : back | SC_DGRAY, 0);
}

/* Draws n characters and blanks up to a width. */
static void put_padded(TuiWin *w, int x, int y, const char *s, int n,
                       int width, ScrAttr a, ScrAttr rest)
{
    n = GUS_MIN(n, width);
    tw_putn(w, x, y, (const u8 *)s, n, a);
    if (n < width)
        tw_fill(w, x + n, y, width - n, 1, ' ', rest);
}

static void paint_label(TuiDlg *d, const Ctl *c, int x, ScrAttr a)
{
    ScrAttr hot = c->st & CS_OFF ? a : base(d, TR_LABEL_HOT);

    tui_label_draw(d->win, x, c->y, c->text, a, hot);
}

static void paint_text(TuiDlg *d, const Ctl *c)
{
    const char *s = c->text, *next;
    int y, n;

    for (y = c->y; y < c->y + c->h && s != NULL; y++, s = next) {
        n = tui_wrap(s, c->w, &next);
        tw_putn(d->win, c->x, y, (const u8 *)s, n, base(d, TR_LABEL));
    }
}

static void paint_group(TuiDlg *d, const Ctl *c)
{
    ScrAttr a = tui_attr(TR_DIALOG_FRAME);
    int n = tui_label_len(c->text);

    scr_box(d->win->client.x0 + c->x, d->win->client.y0 + c->y, c->w, c->h,
            0, a);
    if (n == 0)
        return;
    tw_put(d->win, c->x + 1, c->y, ' ', a);
    paint_label(d, c, c->x + 2, tui_attr(TR_LABEL));
    tw_put(d->win, c->x + 2 + n, c->y, ' ', a);
}

static void paint_field(TuiDlg *d, const Ctl *c, int focus)
{
    ScrAttr a = tui_attr(focus ? TR_FIELD_FOCUS : TR_FIELD), t;
    int w = field_width(c), n;
    const char *s;

    if (c->st & CS_OFF)
        a = dim();
    t = a;
    if (tui_ctl_is_field(c)) {
        s = c->buf + c->left;
        n = GUS_MIN(c->len - c->left, w);
        if (focus && (c->st & CS_SELALL))
            t = tui_attr(TR_FIELD_SEL);
    } else {
        s = tui_ctl_row(c, c->lv.sel);
        n = (int)strlen(s);
        if (focus)
            t = tui_attr(TR_FIELD_SEL);
    }
    if (c->flags & RCF_PASSWORD) {
        tw_fill(d->win, c->x, c->y, n, 1, '*', t);
        tw_fill(d->win, c->x + n, c->y, w - n, 1, ' ', a);
    } else {
        put_padded(d->win, c->x, c->y, s, n, w, t, a);
    }
    if (c->kind == RC_COMBO)
        tw_put(d->win, c->x + w, c->y, SG_DOWN, a);
}

/* "[X] Label" and "(*) Label". */
static void paint_mark(TuiDlg *d, const Ctl *c)
{
    ScrAttr a = c->st & CS_OFF ? dim() : base(d, TR_LABEL);
    int radio = c->kind == RC_RADIO;
    char mark[4];

    mark[0] = (char)(radio ? '(' : '[');
    mark[1] = (char)(!(c->st & CS_ON) ? ' ' : radio ? '*' : 'X');
    mark[2] = (char)(radio ? ')' : ']');
    mark[3] = 0;
    tw_puts(d->win, c->x, c->y, mark, a);
    paint_label(d, c, c->x + 4, a);
}

static void paint_button(TuiDlg *d, const Ctl *c, int focus)
{
    ScrAttr a = tui_attr(focus ? TR_BUTTON_FOCUS :
                         c->flags & RCF_DEFAULT ? TR_BUTTON_DEFAULT :
                         TR_BUTTON);
    ScrAttr hot = a;
    int off = c->st & CS_OFF, len = tui_label_len(c->text);

    if (off)
        a = hot = dim();
    else if (!focus && (c->flags & RCF_DEFAULT))
        hot = SCR_ATTR((SCR_ATTR_COLOR(a) & 0x70) |
                       ((SCR_ATTR_COLOR(a) & 15) == SC_WHITE ? SC_YELLOW
                                                             : SC_WHITE),
                       SCR_ATTR_MONO(a));
    else if (!focus)
        hot = tui_attr(TR_LABEL_HOT);
    tw_fill(d->win, c->x, c->y, c->w, 1, ' ', a);
    if (!off) {
        tw_put(d->win, c->x, c->y, '<', a);
        tw_put(d->win, c->x + c->w - 1, c->y, '>', a);
        /* The button of Enter has two, for eyes and screens without colour. */
        if (c->w >= len + 4 && ((c->flags & RCF_DEFAULT) ||
                            (focus && d->no == DLG_MSGBOX))) {
            tw_put(d->win, c->x + 1, c->y, '<', a);
            tw_put(d->win, c->x + c->w - 2, c->y, '>', a);
        }
    }
    tui_label_draw(d->win, c->x + GUS_MAX(1, (c->w - len) / 2), c->y,
                   c->text, a, hot);
}

static void paint_progress(TuiDlg *d, const Ctl *c)
{
    ScrAttr a = base(d, TR_LABEL);
    int all = GUS_MAX(c->w - 5, 0);
    int n = (int)((u32)all * c->permille / 1000);
    char buf[8];

    tw_fill(d->win, c->x, c->y, n, 1, SG_BLOCK, a);
    tw_fill(d->win, c->x + n, c->y, all - n, 1, SG_LSHADE, a);
    gus_fmt(buf, sizeof buf, "%4u%%", (unsigned)(c->permille / 10));
    tw_puts(d->win, c->x + all, c->y, buf, a);
}

int tui_ctl_tab(const Ctl *c, int n, const char **at)
{
    const char *s = c->text, *e;

    for (; n > 0 && *s; s++)
        n -= *s == '|';
    for (e = s; *e && *e != '|'; e++)
        ;
    *at = s;
    return (int)(e - s);
}

/* Copies name n of tabs; returns the cells it takes. */
static int tab_name(const Ctl *c, int n, char *buf, u16 size)
{
    const char *s;
    int len = tui_ctl_tab(c, n, &s);

    gus_strlcpy(buf, s, (u16)GUS_MIN(len + 1, (int)size));
    return tui_label_len(buf);
}

int tui_ctl_tab_find(const Ctl *c, int x, int letter)
{
    char name[32];
    int i, at = 0, n;

    for (i = 0; i < (int)c->lv.count; i++) {
        n = tab_name(c, i, name, sizeof name) + 2;
        if (letter ? tui_label_hot(name) == letter : x >= at && x < at + n)
            return i;
        at += n + 1;
    }
    return -1;
}

/* " One | Two | Three ", the page that is shown highlighted. */
static void paint_tabs(TuiDlg *d, const Ctl *c, int focus)
{
    ScrAttr a = base(d, TR_LABEL), hot = base(d, TR_LABEL_HOT), use;
    char name[32];
    int i, n, x = c->x, on;

    for (i = 0; i < (int)c->lv.count; i++) {
        n = tab_name(c, i, name, sizeof name);
        on = i == (int)c->lv.sel;
        use = !on ? a : tui_attr(focus ? TR_LIST_SEL : TR_LIST_SEL_BLUR);
        tw_put(d->win, x, c->y, (u8)(on ? '[' : ' '), use);
        tui_label_draw(d->win, x + 1, c->y, name, use, on ? use : hot);
        tw_put(d->win, x + 1 + n, c->y, (u8)(on ? ']' : ' '), use);
        x += n + 2;
        if (i + 1 < (int)c->lv.count)
            tw_put(d->win, x++, c->y, SG_VLINE, a);
    }
}

/* What is before the text of a row of a tree: its depth, and + or -. */
static int tree_lead(const Ctl *c, u16 row, char *mark)
{
    const u8 node = c->node != NULL ? c->node(c->ctx, row) : 0;

    *mark = (char)(!(node & TUI_TREE_KIDS) ? ' ' :
                   node & TUI_TREE_OPEN ? '-' : '+');
    return 2 * (node & 31);
}

/* Rows of a list with its corner at (x, y) in w. */
static void paint_rows(TuiWin *w, const Ctl *c, const ListView *v, int x,
                       int y, int focus)
{
    ScrAttr a = tui_attr(TR_LIST), sel, use;
    int i, y0, y1, bar = v->count > v->h, width = v->w - 1, thumb = -1, in;
    const char *s;
    char mark;
    u16 row;

    if (bar)
        thumb = tui_bar_thumb(v->top, (u32)(v->count - v->h), v->h);
    if (c->st & CS_OFF)
        a = sel = dim();
    else
        sel = tui_attr(focus ? TR_LIST_SEL : TR_LIST_SEL_BLUR);
    tw_dirty_rows(w, &y0, &y1);
    for (i = GUS_MAX(0, y0 - y); i < v->h && y + i < y1; i++) {
        row = (u16)(v->top + i);
        if (row < v->count) {
            use = row == v->sel ? sel : a;
            s = tui_ctl_row(c, row);
            tw_put(w, x, y + i, ' ', use);
            in = 1;
            if (c->kind == RC_TREE) {
                in += GUS_MIN(tree_lead(c, row, &mark), width - 4);
                tw_fill(w, x + 1, y + i, in - 1, 1, ' ', use);
                tw_put(w, x + in++, y + i, (u8)mark, use);
                tw_put(w, x + in++, y + i, ' ', use);
            }
            put_padded(w, x + in, y + i, s, (int)strlen(s), width - in, use,
                       use);
        } else {
            tw_fill(w, x, y + i, width, 1, ' ', a);
        }
        if (bar)
            tui_bar_cell(w->client.x0 + x + width, w->client.y0 + y + i, i,
                         v->h, thumb, 1, tui_attr(TR_SCROLL));
        else
            tw_put(w, x + width, y + i, ' ', a);
    }
}

static void paint_ctl(TuiDlg *d, int i)
{
    const Ctl *c = &d->ctl[i];
    int focus = i == d->focus;

    switch (c->kind) {
    case RC_LABEL:
        paint_label(d, c, c->x, base(d, TR_LABEL));
        break;
    case RC_TEXT:
        paint_text(d, c);
        break;
    case RC_EDIT:
    case RC_COMBO:
        paint_field(d, c, focus);
        break;
    case RC_CHECK:
    case RC_RADIO:
        paint_mark(d, c);
        break;
    case RC_TABS:
        paint_tabs(d, c, focus);
        break;
    case RC_GRID:
        if (c->ctx != NULL)
            tui_grid_paint(tui_ctl_grid(d, i));
        break;
    case RC_LIST:
    case RC_TREE:
        paint_rows(d->win, c, &c->lv, c->x, c->y,
                   focus || (i == d->link && d->focus >= 0 &&
                             d->ctl[d->focus].kind == RC_EDIT));
        break;
    case RC_GROUP:
        paint_group(d, c);
        break;
    case RC_PROGRESS:
        paint_progress(d, c);
        break;
    case RC_BUTTON:
        paint_button(d, c, focus);
        break;
    }
}

/* 1 if the control draws every cell of its place. */
static int opaque(const Ctl *c)
{
    return c->kind == RC_EDIT || c->kind == RC_COMBO || tui_ctl_is_list(c) ||
        (c->kind == RC_GRID && c->ctx != NULL) || c->kind == RC_BUTTON || c->kind == RC_PROGRESS;
}

void tui_ctl_paint(TuiDlg *d)
{
    const Ctl *c;
    ScrRect r;
    int i, pass;

    scr_get_clip(&r);
    r.x0 = (i16)(r.x0 - d->win->client.x0);
    r.x1 = (i16)(r.x1 - d->win->client.x0);
    r.y0 = (i16)(r.y0 - d->win->client.y0);
    r.y1 = (i16)(r.y1 - d->win->client.y0);
    /* Typing changes a few cells of one control: look for that first. */
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1)
            tw_fill(d->win, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0, ' ',
                    base(d, TR_DIALOG));
        for (i = 0, c = d->ctl; i < d->n; i++, c++) {
            if ((c->st & CS_GONE) || c->y >= r.y1 || c->y + c->h <= r.y0 ||
                c->x >= r.x1 || c->x + c->w <= r.x0)
                continue;
            if (pass == 1) {
                paint_ctl(d, i);
            } else if (opaque(c) && r.x0 >= c->x && r.x1 <= c->x + c->w &&
                       r.y0 >= c->y && r.y1 <= c->y + c->h) {
                paint_ctl(d, i);
                return;
            }
        }
    }
}

void tui_ctl_damage(TuiDlg *d, int i)
{
    const Ctl *c;

    if (d->win == NULL || i < 0)
        return;
    c = &d->ctl[i];
    if (!(c->st & CS_GONE))
        tui_win_invalidate(d->win, c->x, c->y, c->w, c->h);
}

void tui_ctl_cursor(TuiDlg *d)
{
    const Ctl *c;
    char name[32];
    int x, y, shape = 1, i;

    if (d->win == NULL)
        return;
    if (d->focus < 0) {
        tui_win_cursor(d->win, 0, 0, 0);
        return;
    }
    c = &d->ctl[d->focus];
    x = c->x;
    y = c->y;
    if (c->kind == RC_GRID)
        return;                 /* it knows better */
    if (tui_ctl_is_field(c)) {
        x += c->cur - c->left;
    } else if (c->kind == RC_CHECK || c->kind == RC_RADIO) {
        x++;
    } else {
        /* These are highlighted: the cursor shows only where it must. */
        shape = !scr_caps()->hide_cursor;
        if (tui_ctl_is_list(c))
            y += c->lv.sel - c->lv.top;
        else if (c->kind == RC_TABS)
            for (x++, i = 0; i < (int)c->lv.sel; i++)
                x += tab_name(c, i, name, sizeof name) + 3;
        else if (c->kind == RC_BUTTON)
            x += GUS_MAX(1, (c->w - tui_label_len(c->text)) / 2);
    }
    tui_win_cursor(d->win, x, y, shape);
}

/* ================= fields ================= */

/* Marks the field from character `from` on, n characters (0 = to its
 * right end). */
static void field_damage(TuiDlg *d, const Ctl *c, int from, int n)
{
    int w = field_width(c), x = GUS_MAX(from - c->left, 0);

    if (d->win == NULL || x >= w)
        return;
    if (n == 0 || n > w - x)
        n = w - x;
    tui_win_invalidate(d->win, c->x + x, c->y, n, 1);
}

/* Shows the part of the text with the cursor. It moves on by a quarter of
 * the field, so that not every character typed repaints all of it. */
static void field_show(TuiDlg *d, Ctl *c)
{
    int w = field_width(c), left = c->left;

    if (c->cur < left)
        left = c->cur - w / 4;
    else if (c->cur >= left + w)
        left = c->cur - w + 1 + w / 4;
    left = GUS_MAX(left, 0);
    if (left != c->left) {
        c->left = (u16)left;
        field_damage(d, c, left, 0);
    }
    tui_ctl_cursor(d);
}

void tui_ctl_field_reset(TuiDlg *d, int i)
{
    Ctl *c = &d->ctl[i];

    c->len = c->cur = (u16)strlen(c->buf);
    c->left = 0;
    c->st &= (u8)~CS_SELALL;
    if (i == d->focus)
        c->st |= CS_SELALL;
    if (c->cur >= field_width(c))
        c->left = (u16)(c->cur - field_width(c) + 1);
    tui_ctl_damage(d, i);
    tui_ctl_cursor(d);
}

static void field_unselect(TuiDlg *d, Ctl *c)
{
    if (c->st & CS_SELALL) {
        c->st &= (u8)~CS_SELALL;
        field_damage(d, c, c->left, 0);
    }
}

/* Removes n characters at a place. */
static void field_cut(TuiDlg *d, int i, int at, int n)
{
    Ctl *c = &d->ctl[i];

    field_damage(d, c, at, c->len - at);
    memmove(c->buf + at, c->buf + at + n, (u16)(c->len - at - n + 1));
    c->len = (u16)(c->len - n);
    c->cur = (u16)at;
    field_show(d, c);
    tui_dlg_notify(d, TUI_DM_CHANGE, i);
}

/* Puts in n characters, or none of them. */
static void field_insert(TuiDlg *d, int i, const char *s, u16 n)
{
    Ctl *c = &d->ctl[i];

    if ((c->flags & RCF_NUM) && !gus_isdigit((u8)*s)) {
        scr_bell();
        return;
    }
    if (c->st & CS_SELALL) {
        c->left = 0;
        field_unselect(d, c);
        c->len = c->cur = 0;
        c->buf[0] = 0;
    }
    if (c->len + n > c->max) {
        scr_bell();
        return;
    }
    memmove(c->buf + c->cur + n, c->buf + c->cur,
            (u16)(c->len - c->cur + 1));
    memcpy(c->buf + c->cur, s, n);
    c->len = (u16)(c->len + n);
    field_damage(d, c, c->cur, c->len - c->cur);
    c->cur = (u16)(c->cur + n);
    field_show(d, c);
    tui_dlg_notify(d, TUI_DM_CHANGE, i);
}

void tui_ctl_field_tag(TuiDlg *d, int i)
{
    const Ctl *c = &d->ctl[i];
    const u16 n = (u16)strlen(tui_tag);

    tui_tag_did = (u8)(c->flags & RCF_PASSWORD ? TUI_TAG_SECRET
                       : c->flags & RCF_FILE ? TUI_TAG_FILE
                       : c->flags & RCF_NUM ? TUI_TAG_NOT
                       : (c->st & CS_SELALL ? 0 : c->len) + n > c->max
                       ? TUI_TAG_FULL : TUI_TAG_IN);
    if (tui_tag_did == TUI_TAG_IN)
        field_insert(d, i, tui_tag, n);
}

/* The place `to` in the text, not inside a tag like {u+0141}: then its end or its
 * beginning. */
static u16 place(const Ctl *c, int to, int right)
{
    u16 at = (u16)GUS_MAX(0, GUS_MIN(to, (int)c->len)), end;

    if (memchr(c->buf, '{', at) != NULL) {
        to = ch_tag_in((const u8 *)c->buf, c->len, at, &end);
        at = right ? end : (u16)to;
    }
    return at;
}

static void field_move(TuiDlg *d, Ctl *c, int to)
{
    field_unselect(d, c);
    c->cur = place(c, to, to > (int)c->cur);
    field_show(d, c);
}

/* Start of the word before or after the cursor. */
static int word_from(const Ctl *c, int dir)
{
    int at = c->cur;

    if (dir > 0) {
        while (at < c->len && c->buf[at] != ' ')
            at++;
        while (at < c->len && c->buf[at] == ' ')
            at++;
    } else {
        while (at > 0 && c->buf[at - 1] == ' ')
            at--;
        while (at > 0 && c->buf[at - 1] != ' ')
            at--;
    }
    return at;
}

/* Deletes backwards (dir < 0) or forwards. */
static void field_delete(TuiDlg *d, int i, int dir)
{
    Ctl *c = &d->ctl[i];
    u16 to;

    if (c->len > 0 && (c->st & CS_SELALL)) {
        c->left = 0;
        field_unselect(d, c);
        field_cut(d, i, 0, c->len);
    } else if (dir < 0 && c->cur > 0) {
        to = place(c, c->cur - 1, 0);
        field_cut(d, i, to, c->cur - to);
    } else if (dir > 0 && c->cur < c->len) {
        field_cut(d, i, c->cur, place(c, c->cur + 1, 1) - c->cur);
    }
}

int tui_ctl_field_key(TuiDlg *d, int i, u16 key)
{
    Ctl *c = &d->ctl[i];
    char ch;

    switch (key) {
    case SK_LEFT:
        field_move(d, c, c->cur - 1);
        return 1;
    case SK_RIGHT:
        field_move(d, c, c->cur + 1);
        return 1;
    case SK_CTRL | SK_LEFT:
        field_move(d, c, word_from(c, -1));
        return 1;
    case SK_CTRL | SK_RIGHT:
        field_move(d, c, word_from(c, 1));
        return 1;
    case SK_HOME:
        field_move(d, c, 0);
        return 1;
    case SK_END:
        field_move(d, c, c->len);
        return 1;
    case SK_BKSP:
        field_delete(d, i, -1);
        return 1;
    case SK_DEL:
        field_delete(d, i, 1);
        return 1;
    }
    if (key < ' ' || key >= 0x100 || key == 127)
        return 0;
    ch = (char)key;
    field_insert(d, i, &ch, 1);
    return 1;
}

static void (*clip_put)(const char *, u16);
static void (*clip_get)(char *, u16);

void tui_field_clip(void (*put)(const char *, u16),
                    void (*get)(char *, u16))
{
    clip_put = put;
    clip_get = get;
}

/* A field has no selection but all of it, which is what is cut and copied. */
int tui_ctl_field_clip(TuiDlg *d, int i, u16 key)
{
    Ctl *c = &d->ctl[i];
    char buf[ROW_MAX];
    u16 cmd, k, n;
    u32 u;

    if (clip_put == NULL || !(key & (u16)~SK_BASE))
        return 0;
    cmd = tui_key_cmd(KC_EDIT, key);
    if (cmd == CMD_EDIT_PASTE) {
        clip_get(buf, sizeof buf);
        for (k = 0; buf[k]; k = (u16)(k + GUS_MAX(n, 1))) {
            /* A tag like {u+0141} whole. */
            n = (u16)ch_tag((const u8 *)buf + k, (u16)strlen(buf + k), &u);
            if ((u8)buf[k] >= ' ')
                field_insert(d, i, buf + k, GUS_MAX(n, 1));
        }
        return 1;
    }
    if (cmd != CMD_EDIT_CUT && cmd != CMD_EDIT_COPY)
        return 0;
    if (c->len == 0 || (c->flags & RCF_PASSWORD)) {
        scr_bell();
        return 1;
    }
    clip_put(c->buf, c->len);
    if (cmd == CMD_EDIT_CUT) {
        c->left = 0;
        field_unselect(d, c);
        field_cut(d, i, 0, c->len);
    }
    return 1;
}

void tui_ctl_field_click(TuiDlg *d, int i, int x)
{
    field_move(d, &d->ctl[i], d->ctl[i].left + x);
}

/* ================= lists ================= */

int tui_ctl_list_fit(ListView *v)
{
    u16 top = v->top;

    if (v->sel < top)
        top = v->sel;
    else if (v->sel - top >= v->h)
        top = (u16)(v->sel - v->h + 1);
    /* No empty rows while there are others above. */
    if (v->count <= v->h)
        top = 0;
    else if (top > v->count - v->h)
        top = (u16)(v->count - v->h);
    if (top == v->top)
        return 0;
    v->top = top;
    return 1;
}

/* Selects a row and marks what changes; the list is at (x, y) in w. */
static void rows_select(TuiWin *w, ListView *v, int x, int y, u16 row)
{
    u16 old = v->sel;

    v->sel = row;
    if (tui_ctl_list_fit(v)) {
        if (w != NULL)
            tui_win_invalidate(w, x, y, v->w, v->h);
    } else if (w != NULL && row != old) {
        if (old >= v->top && old - v->top < v->h)
            tui_win_invalidate(w, x, y + (old - v->top), v->w - 1, 1);
        tui_win_invalidate(w, x, y + (row - v->top), v->w - 1, 1);
    }
}

/* Next row after the selected one that starts with a letter. */
static u16 rows_letter(const Ctl *c, const ListView *v, int letter)
{
    u16 n, row = v->sel;
    const char *s;

    letter = gus_tolower(letter);
    for (n = 0; n < v->count; n++) {
        row = (u16)(row + 1 < v->count ? row + 1 : 0);
        s = tui_ctl_row(c, row);
        while (*s == ' ')
            s++;
        if (gus_tolower((u8)*s) == letter)
            return row;
    }
    return v->sel;
}

static u16 rows_last(const ListView *v)
{
    return (u16)(v->count ? v->count - 1 : 0);
}

/* The row n rows below the selected one (above if n < 0), or the end. */
static u16 rows_by(const ListView *v, int n)
{
    u16 last = rows_last(v), k = (u16)(n < 0 ? -n : n);

    if (n < 0)
        return (u16)(v->sel > k ? v->sel - k : 0);
    return (u16)(last - v->sel > (int)k ? v->sel + k : last);
}

/* Row a key leads to; *used = 0 if the key is not for lists. */
static u16 rows_key(const Ctl *c, const ListView *v, u16 key, int *used)
{
    int page = GUS_MAX(v->h - 1, 1);

    *used = 1;
    switch (key) {
    case SK_UP:
        return rows_by(v, -1);
    case SK_DOWN:
        return rows_by(v, 1);
    case SK_LEFT:
    case SK_PGUP:
        return rows_by(v, -page);
    case SK_RIGHT:
    case SK_PGDN:
        return rows_by(v, page);
    case SK_HOME:
        return 0;
    case SK_END:
        return rows_last(v);
    }
    if (key > ' ' && key < 0x100 && key != 127)
        return rows_letter(c, v, key);
    *used = 0;
    return v->sel;
}

/* Row at a click, or a page up or down for one on the scroll bar.
 * *hit = 1 if it was on a row. */
static u16 rows_click(const ListView *v, int x, int y, int *hit)
{
    int thumb;
    u16 row;

    *hit = 0;
    y = GUS_MAX(0, GUS_MIN(y, v->h - 1));
    if (x == v->w - 1 && v->count > v->h) {
        thumb = 1 + tui_bar_thumb(v->top, (u32)(v->count - v->h), v->h);
        if (y == 0)
            return rows_by(v, -1);
        if (y == v->h - 1)
            return rows_by(v, 1);
        return y == thumb ? v->sel : rows_by(v, y < thumb ? -v->h : v->h);
    }
    row = (u16)(v->top + y);
    if (row >= v->count)
        return v->sel;
    *hit = 1;
    return row;
}

void tui_ctl_list_go(TuiDlg *d, int i, u16 row)
{
    Ctl *c = &d->ctl[i];

    /* A field may hold something else than the selected row. */
    if (row >= c->lv.count ||
        (row == c->lv.sel &&
         (c->buf == NULL || strcmp(c->buf, tui_ctl_row(c, row)) == 0)))
        return;
    if (tui_ctl_is_list(c)) {
        rows_select(d->win, &c->lv, c->x, c->y, row);
    } else {
        c->lv.sel = row;
        if (c->buf != NULL) {
            gus_strlcpy(c->buf, tui_ctl_row(c, row), (u16)(c->max + 1));
            tui_ctl_field_reset(d, i);
        }
        tui_ctl_damage(d, i);
    }
    tui_ctl_cursor(d);
    tui_dlg_notify(d, TUI_DM_CHANGE, i);
}

int tui_ctl_list_key(TuiDlg *d, int i, u16 key)
{
    int used;
    u16 row = rows_key(&d->ctl[i], &d->ctl[i].lv, key, &used);

    tui_ctl_list_go(d, i, row);
    return used;
}

/* Asks the dialog to open or close the selected row. */
static void tree_turn(TuiDlg *d, int i, int open)
{
    tui_dlg_notify(d, open ? TUI_DM_OPEN : TUI_DM_CLOSE, i);
}

int tui_ctl_tree_key(TuiDlg *d, int i, u16 key)
{
    const Ctl *c = &d->ctl[i];
    u16 row = c->lv.sel;
    u8 node;

    if (c->node == NULL || row >= c->lv.count)
        return 0;
    node = c->node(c->ctx, row);
    if (key == '+' || key == '-' || key == ' ') {
        if ((node & TUI_TREE_KIDS) &&
            (key == ' ' || (key == '-') == ((node & TUI_TREE_OPEN) != 0)))
            tree_turn(d, i, !(node & TUI_TREE_OPEN));
        return 1;
    }
    if (key == SK_RIGHT) {
        if (!(node & TUI_TREE_KIDS))
            return 1;
        if (!(node & TUI_TREE_OPEN))
            tree_turn(d, i, 1);
        else
            tui_ctl_list_go(d, i, (u16)(row + 1));
        return 1;
    }
    if (key != SK_LEFT)
        return 0;
    if (node & TUI_TREE_OPEN) {
        tree_turn(d, i, 0);
        return 1;
    }
    while (row > 0 && (c->node(c->ctx, row) & 31) >= (node & 31))
        row--;
    if ((c->node(c->ctx, row) & 31) < (node & 31))
        tui_ctl_list_go(d, i, row);
    return 1;
}

int tui_ctl_list_click(TuiDlg *d, int i, int x, int y)
{
    const Ctl *c = &d->ctl[i];
    int hit;
    char mark;
    u16 row = rows_click(&c->lv, x, y, &hit);

    tui_ctl_list_go(d, i, row);
    if (hit && c->kind == RC_TREE && x == 1 + tree_lead(c, row, &mark)) {
        (void)tui_ctl_tree_key(d, i, ' ');
        return 0;               /* not one half of a double click */
    }
    return hit;
}

/* ================= drop-down lists ================= */

static void drop_paint(TuiWin *w)
{
    TuiDlg *d = (TuiDlg *)tui_win_data(w);

    paint_rows(w, &d->ctl[d->focus], &d->dlv, 0, 0, 1);
}

static int drop_event(TuiWin *w, const TuiEvent *ev)
{
    if (ev->type == TUI_EV_LINE)
        tui_lin_drop((TuiDlg *)tui_win_data(w), ev->key);
    return 0;
}

static const TuiWinClass drop_class = {
    "list", KC_LIST, 0, drop_paint, drop_event, NULL, NULL, NULL, NULL, NULL
};

/* Selects a row of the open list. */
static void drop_select(TuiDlg *d, u16 row)
{
    rows_select(d->drop, &d->dlv, 0, 0, row);
    tui_win_cursor(d->drop, 0, d->dlv.sel - d->dlv.top,
                   !scr_caps()->hide_cursor);
}

void tui_ctl_drop_open(TuiDlg *d, int i)
{
    Ctl *c = &d->ctl[i];
    int x = d->win->client.x0 + c->x, y = d->win->client.y0 + c->y;
    int h = GUS_MIN(c->lv.count, DROP_ROWS), w = GUS_MAX(c->w, 8);

    if (d->drop != NULL || c->lv.count == 0)
        return;
    /* Above the field if there is more space. */
    if (y + h + 3 > scr_rows() && y > scr_rows() / 2) {
        h = GUS_MIN(h, GUS_MAX(y - 2, 1));
        y -= h + 2;
    } else {
        h = GUS_MIN(h, GUS_MAX(scr_rows() - y - 3, 1));
        y++;
    }
    d->drop = tui_win_create(&drop_class, NULL, x, y, w, h + 2,
                             TW_POPUP | TW_FRAME | TWI_PASSIVE, d);
    if (d->drop == NULL) {
        scr_bell();
        return;
    }
    d->dlv = c->lv;
    d->dlv.w = (u8)(w - 2);
    d->dlv.h = (u8)h;
    tui_win_cursor_from(d->drop);
    drop_select(d, d->dlv.sel);
}

void tui_ctl_drop_close(TuiDlg *d, int accept)
{
    if (d->drop == NULL)
        return;
    tui_win_destroy(d->drop);
    d->drop = NULL;
    tui_win_cursor_from(NULL);
    if (accept)
        tui_ctl_list_go(d, d->focus, d->dlv.sel);
}

void tui_ctl_drop_key(TuiDlg *d, u16 key)
{
    int used;
    u16 row;

    if (key == SK_ENTER || key == SK_ESC) {
        tui_ctl_drop_close(d, key == SK_ENTER);
        return;
    }
    row = rows_key(&d->ctl[d->focus], &d->dlv, key, &used);
    if (used)
        drop_select(d, row);
}

void tui_ctl_drop_mouse(TuiDlg *d, const ScrEvent *ev)
{
    int hit, x = ev->x - d->drop->client.x0, y = ev->y - d->drop->client.y0;

    if (ev->mouse == SM_WHEEL_UP || ev->mouse == SM_WHEEL_DOWN) {
        tui_ctl_drop_key(d, (u16)(ev->mouse == SM_WHEEL_UP ? SK_UP :
                                  SK_DOWN));
        return;
    }
    if (ev->mouse != SM_PRESS)
        return;
    if (tui_win_at(ev->x, ev->y) != d->drop) {
        tui_ctl_drop_close(d, 0);
        return;
    }
    if (x < 0 || x >= d->dlv.w || y < 0 || y >= d->dlv.h)
        return;
    drop_select(d, rows_click(&d->dlv, x, y, &hit));
    if (hit)
        tui_ctl_drop_close(d, 1);
}
