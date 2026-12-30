/* tui_hmenu.c -- a menu in one line, as 1-2-3 has it (tui_hmenu()): the names
 * side by side, and under them what the highlighted one does. */
#include "gus.h"
#include "guscore.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define NAME 16
#define HELP 80

typedef struct HMenu {
    TuiModal m;                 /* first */
    TuiHItemFn item;
    void *ctx;
    TuiWin *win;
    i16 n, sel, left;           /* items; highlighted; first one shown */
    i16 result;
} HMenu;

/* Name of item i; returns its length. */
static int name_of(const HMenu *h, int i, char *name)
{
    char help[HELP];

    name[0] = 0;
    (void)h->item(h->ctx, i, name, NAME, help, HELP);
    return (int)strlen(name);
}

/* Column of item i, which is not left of the first one shown. */
static int item_x(const HMenu *h, int i)
{
    char name[NAME];
    int x = 1, k;

    for (k = h->left; k < i; k++)
        x += name_of(h, k, name) + 2;
    return x;
}

static void paint(TuiWin *w)
{
    const HMenu *h = (const HMenu *)tui_win_data(w);
    const ScrAttr a = tui_attr(TR_MENU), sel = tui_attr(TR_MENU_SEL);
    char name[NAME], help[HELP];
    int i, n, x = 1, width = tui_win_width(w);

    tw_fill(w, 0, 0, width, 2, ' ', a);
    for (i = h->left; i < h->n && x < width; i++) {
        n = name_of(h, i, name);
        if (i == h->sel)
            tw_fill(w, x - 1, 0, n + 2, 1, ' ', sel);
        tw_putn(w, x, 0, (const u8 *)name, n, i == h->sel ? sel : a);
        x += n + 2;
    }
    help[0] = 0;
    (void)h->item(h->ctx, h->sel, name, NAME, help, HELP);
    tw_puts(w, 1, 1, help, a);
}

/* Linear mode: "2 Range: what it does". */
static int line(TuiWin *w, const TuiEvent *ev)
{
    const HMenu *h = (const HMenu *)tui_win_data(w);
    char name[NAME], help[HELP], buf[NAME + HELP + 8];
    int i;

    for (i = 0; ev->type == TUI_EV_LINE && i < h->n; i++) {
        if (ev->key == TUI_LN_HERE && i != h->sel)
            continue;
        help[0] = 0;
        (void)h->item(h->ctx, i, name, NAME, help, HELP);
        gus_fmt(buf, sizeof buf, "%d %s%s%s", i + 1, name,
                help[0] ? ": " : "", help);
        if (ev->key == TUI_LN_HERE)
            tui_line(buf, -1, (u32)i);
        else
            tui_say(buf);
        tui_said();
    }
    return 0;
}

static const TuiWinClass hmenu_class = {
    "menu", KC_MENU, 0, paint, line, NULL, NULL, NULL, NULL, NULL
};

/* Highlights an item. */
static void go(HMenu *h, int i)
{
    char name[NAME];
    const int width = tui_win_width(h->win);

    h->sel = (i16)(i < 0 ? h->n - 1 : i >= h->n ? 0 : i);
    h->left = GUS_MIN(h->left, h->sel);
    while (h->left < h->sel &&
           item_x(h, h->sel) + name_of(h, h->sel, name) + 1 > width)
        h->left++;
    tui_win_invalidate(h->win, 0, 0, 0, 0);
    tui_win_cursor(h->win, item_x(h, h->sel), 0, !scr_caps()->hide_cursor);
}

static void leave(HMenu *h, int result)
{
    h->result = (i16)result;
    h->m.done = 1;
}

/* Chooses the item whose name begins with the letter; of several the next is
 * only highlighted. */
static void letter(HMenu *h, int c)
{
    char name[NAME];
    int i, k, first = -1, more = 0;

    for (k = 1; k <= h->n; k++) {
        i = (h->sel + k) % h->n;
        if (name_of(h, i, name) == 0 ||
            gus_tolower((u8)name[0]) != gus_tolower(c))
            continue;
        if (first < 0)
            first = i;
        else
            more = 1;
    }
    if (first < 0) {
        scr_bell();
        return;
    }
    go(h, first);
    if (!more)
        leave(h, first);
}

static void menu_key(HMenu *h, u16 key)
{
    if (tui_key_cmd(KC_MENU, key) == CMD_APP_MENU) {
        leave(h, TUI_HM_LEAVE);
        return;
    }
    switch (key) {
    case SK_LEFT:
        go(h, h->sel - 1);
        break;
    case SK_RIGHT:
    case ' ':
        go(h, h->sel + 1);
        break;
    case SK_HOME:
        go(h, 0);
        break;
    case SK_END:
        go(h, h->n - 1);
        break;
    case SK_ENTER:
    case SK_KP_ENTER:
        leave(h, h->sel);
        break;
    case SK_ESC:
        leave(h, TUI_HM_BACK);
        break;
    default:
        if (tui_linear && key > '0' && key <= '9' && key - '0' <= h->n)
            go(h, key - '1');
        else if (key > ' ' && key < 0x100)
            letter(h, key);
        break;
    }
}

static void menu_mouse(HMenu *h, const ScrEvent *ev)
{
    int i;

    if (ev->mouse != SM_PRESS)
        return;
    if (tui_win_at(ev->x, ev->y) != h->win) {
        leave(h, TUI_HM_LEAVE);
        return;
    }
    for (i = h->left; ev->y == h->win->y && i < h->n; i++)
        if (ev->x >= item_x(h, i) - 1 && ev->x < item_x(h, i + 1) - 1) {
            go(h, i);
            leave(h, i);
            return;
        }
}

static int hmenu_event(TuiModal *m, const ScrEvent *ev)
{
    HMenu *h = (HMenu *)m;

    if (ev->type == SCR_EV_KEY)
        menu_key(h, ev->key);
    else if (ev->type == SCR_EV_MOUSE)
        menu_mouse(h, ev);
    else
        leave(h, TUI_HM_LEAVE);         /* the screen was resized */
    return 1;
}

int tui_hmenu(int y, TuiHItemFn item, void *ctx, int sel)
{
    char name[NAME], help[HELP];
    HMenu h;

    memset(&h, 0, sizeof h);
    h.m.event = hmenu_event;
    h.item = item;
    h.ctx = ctx;
    h.result = TUI_HM_LEAVE;
    while (item(ctx, h.n, name, NAME, help, HELP))
        h.n++;
    if (h.n == 0)
        return TUI_HM_LEAVE;
    h.win = tui_win_create(&hmenu_class, NULL, 0, y, scr_cols(), 2,
                           TW_POPUP | TWI_PASSIVE | TWI_FLAT, &h);
    if (h.win == NULL) {
        scr_bell();
        return TUI_HM_LEAVE;
    }
    tui_win_cursor_from(h.win);
    go(&h, sel);
    gus_strlcpy(help, tui_str(STR_HMENU_HINT), sizeof help);
    tui_status_over(help);
    tui_modal_run(&h.m);
    tui_status_over(NULL);
    tui_win_cursor_from(NULL);
    tui_win_destroy(h.win);
    return h.result;
}
