/* tui_lindl.c -- dialogs in linear mode (TK-15): each control is a line, its
 * label before its value. */
#include "gus.h"
#include "guscore.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define LINE 160                /* tui_line() shows the part with the cursor */

/* A label without the mark of its hot letter and the colon. */
static void put_label(char *buf, u16 size, const char *s, int n)
{
    u16 k = 0;

    for (; n > 0 && *s && k + 1 < size; s++, n--) {
        if (*s == '&' && s[1] && n > 1) {
            s++;
            n--;
        }
        buf[k++] = *s;
    }
    while (k > 0 && (buf[k - 1] == ':' || buf[k - 1] == ' '))
        k--;
    buf[k] = 0;
}

static int gone(const Ctl *c)
{
    return (c->st & CS_GONE) != 0 || c->w == 0;
}

static int stands_alone(const Ctl *c)
{
    return c->kind == RC_LABEL || c->kind == RC_TEXT ||
        c->kind == RC_GROUP || c->kind == RC_PROGRESS;
}

/* The label that is shown for control i: its own, or the one before it. */
static void label_of(const TuiDlg *d, int i, char *buf, u16 size)
{
    const Ctl *c = &d->ctl[i];
    int k;

    buf[0] = 0;
    if (c->kind == RC_CHECK || c->kind == RC_RADIO || c->kind == RC_BUTTON) {
        put_label(buf, size, c->text, 0x7FFF);
        return;
    }
    if (i > 0 && d->ctl[i - 1].kind == RC_LABEL && !gone(&d->ctl[i - 1])) {
        put_label(buf, size, d->ctl[i - 1].text, 0x7FFF);
        return;
    }
    /* Else that of the frame it is in. */
    for (k = i - 1; k >= 0; k--)
        if (d->ctl[k].kind == RC_GROUP && !gone(&d->ctl[k]) &&
            c->y >= d->ctl[k].y && c->y < d->ctl[k].y + d->ctl[k].h &&
            c->x >= d->ctl[k].x && c->x < d->ctl[k].x + d->ctl[k].w) {
            put_label(buf, size, d->ctl[k].text, 0x7FFF);
            return;
        }
}

static void add(char *buf, const char *s)
{
    gus_strlcat(buf, s, LINE);
}

/* Row `row` of a list: "text, 2 of 7", for a tree with its state. */
static void add_row(char *buf, const Ctl *c, u16 row, u16 count)
{
    char of[40];
    u8 node;

    if (count == 0) {
        add(buf, tui_str(STR_LN_EMPTY));
        return;
    }
    add(buf, tui_ctl_row(c, row));
    if (c->kind == RC_TREE && c->node != NULL) {
        node = c->node(c->ctx, row);
        if (node & TUI_TREE_KIDS)
            add(buf, tui_str(node & TUI_TREE_OPEN ? STR_LN_OPEN
                             : STR_LN_CLOSED));
        gus_fmt(of, sizeof of, tui_str(STR_LN_LEVEL), (node & 31) + 1);
        add(buf, of);
    }
    gus_fmt(of, sizeof of, tui_str(STR_LN_OF), row + 1, count);
    add(buf, of);
}

/* The text of a field; returns where the cursor is in the line. */
static int add_field(char *buf, const Ctl *c)
{
    const int at = (int)strlen(buf);
    int n, from = 0;

    /* Of a long text the part with the cursor. */
    if (c->cur > 60)
        from = (c->cur - 40) / 20 * 20;
    n = GUS_MIN(c->len - from, LINE - 1 - at);
    memcpy(buf + at, c->buf + from, (u16)n);
    if (c->flags & RCF_PASSWORD)
        memset(buf + at, '*', (u16)n);
    buf[at + n] = 0;
    return at + c->cur - from;
}

/* The line of control i. Returns the cursor in it, -1 for none. */
static int describe(TuiDlg *d, int i, char *buf)
{
    const Ctl *c = &d->ctl[i];
    const char *s;
    char name[40];
    int cursor = -1, n;
    TuiGrid *g;

    label_of(d, i, buf, 60);
    if (buf[0] && c->kind != RC_BUTTON)
        add(buf, ": ");
    switch (c->kind) {
    case RC_EDIT:
        cursor = add_field(buf, c);
        break;
    case RC_COMBO:
        if (tui_ctl_is_field(c))
            cursor = add_field(buf, c);
        else
            add_row(buf, c, c->lv.sel, c->lv.count);
        break;
    case RC_CHECK:
        add(buf, tui_str(c->st & CS_ON ? STR_LN_YES : STR_LN_NO));
        break;
    case RC_RADIO:
        add(buf, tui_str(c->st & CS_ON ? STR_LN_CHOSEN : STR_LN_NOT));
        break;
    case RC_LIST:
    case RC_TREE:
        add_row(buf, c, c->lv.sel, c->lv.count);
        break;
    case RC_BUTTON:
        add(buf, tui_str(STR_LN_BUTTON));
        break;
    case RC_TABS:
        add(buf, tui_str(STR_LN_PAGE));
        n = tui_ctl_tab(c, c->lv.sel, &s);
        put_label(name, sizeof name, s, n);
        add(buf, name);
        gus_fmt(name, sizeof name, tui_str(STR_LN_OF), c->lv.sel + 1,
                c->lv.count);
        add(buf, name);
        break;
    case RC_GRID:
        g = tui_ctl_grid(d, i);
        if (g != NULL)
            cursor = tui_grid_line(g, buf, LINE);
        break;
    }
    if (c->st & CS_OFF)
        add(buf, tui_str(STR_LN_OFF));
    return cursor;
}

/* What tells one line from the next: a control, and the row of a list. */
static u32 line_id(TuiDlg *d, int i)
{
    const Ctl *c = &d->ctl[i];
    const TuiGrid *g;
    u32 sub = 0;

    if (c->kind == RC_LIST || c->kind == RC_TREE || c->kind == RC_TABS ||
        (c->kind == RC_COMBO && !tui_ctl_is_field(c)))
        sub = c->lv.sel;
    else if (c->kind == RC_GRID && (g = tui_ctl_grid(d, i)) != NULL)
        sub = (u32)g->row * 251 + g->col;
    return ((u32)(i + 1) << 24) ^ sub;
}

/* The texts of the dialog that belong to no control. */
static void say_texts(TuiDlg *d)
{
    char buf[80];
    const Ctl *c;
    int i;

    for (i = 0; i < d->n; i++) {
        c = &d->ctl[i];
        if (gone(c))
            continue;
        if (c->kind == RC_TEXT) {
            tui_say(c->text);
        } else if (c->kind == RC_LABEL &&
                   (i + 1 == d->n || stands_alone(&d->ctl[i + 1]))) {
            put_label(buf, sizeof buf, c->text, 0x7FFF);
            tui_say(buf);
        }
    }
}

/* Where the user is: at the control with the focus, or in the list that the
 * arrow keys of a field move in. */
static int here(TuiDlg *d)
{
    static u16 sel, cur, len;   /* of the list and the field, last time */
    static u8 in_list;
    const Ctl *f, *l;

    if (d->link < 0 || d->focus < 0 || d->focus == d->link)
        return d->focus;
    f = &d->ctl[d->focus];
    l = &d->ctl[d->link];
    if (f->cur != cur || f->len != len)
        in_list = 0;
    else if (l->lv.sel != sel)
        in_list = 1;
    sel = l->lv.sel;
    cur = f->cur;
    len = f->len;
    return in_list ? d->link : d->focus;
}

void tui_lin_dlg(TuiDlg *d, u16 what)
{
    char buf[LINE];
    int i, cursor;

    if (what == TUI_LN_OPEN) {
        say_texts(d);
        return;
    }
    if (what == TUI_LN_HERE) {
        i = here(d);
        if (i >= 0) {
            cursor = describe(d, i, buf);
            tui_line(buf, cursor, line_id(d, i));
        }
        return;
    }
    say_texts(d);
    for (i = 0; i < d->n; i++)
        if (!gone(&d->ctl[i]) && !stands_alone(&d->ctl[i])) {
            describe(d, i, buf);
            tui_say(buf);
        }
    tui_said();
}

/* The open drop-down list of a combo. */
void tui_lin_drop(TuiDlg *d, u16 what)
{
    const Ctl *c = &d->ctl[d->focus];
    char buf[LINE];
    u16 row;

    if (what == TUI_LN_HERE) {
        buf[0] = 0;
        add_row(buf, c, d->dlv.sel, d->dlv.count);
        tui_line(buf, -1, d->dlv.sel);
    } else if (what == TUI_LN_ALL) {
        for (row = 0; row < d->dlv.count; row++)
            tui_say(tui_ctl_row(c, row));
        tui_said();
    }
}
