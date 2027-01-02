/* tui_menu.c -- the menu bar, pull-down menus and context menus.
 *
 * Open menus are popup windows that never become active, so the window
 * layer paints them, their shadows and what reappears when they close, and
 * commands keep seeing the user's window.
 */
#include "gus.h"
#include "guscore.h"
#include "tui_int.h"
#include "gusres.h"
#include "gusmem.h"
#include <string.h>

#define KEY_MAX 20
#define MENU_ARG 40             /* argument of an item */
#define KEYS 20                 /* items of a popup whose keys are kept */
#define LINE 80                 /* cells of an item that are drawn at once */

/* An open popup. */
typedef struct Level {
    TuiWin *win;
    u16 popup;                  /* resource; not used for a window list */
    i16 count, top;             /* items; first one shown */
    i16 sel;                    /* -1 = none */
    u8 marks;                   /* 1: an item is ticked, and there is a column
                                 * for that */
} Level;

/* Keys of the open popups' items: looking one up takes 7,000 cycles, and
 * they are needed for the width and whenever an item is painted. While a menu is
 * open; NULL: there was no memory, and each is looked up again. */
typedef char Keys[KEYS][KEY_MAX];
static Keys *keys;

static void seek(struct Level *lv, int i, int d);
static void go_title(int i, int open);

static u16 app_menu;            /* the application's default */
static u16 bar_menu;            /* shown in the bar */

/* The menu in use. */
static struct {
    TuiModal m;
    u8 open;
    u8 bar;                     /* belongs to the menu bar */
    u8 list;                    /* shows the windows */
    u8 armed;                   /* the mouse button chooses when released */
    u16 menu;                   /* its resource, unless list */
    i8 title;                   /* highlighted in the bar, -1 = none */
    i8 depth;                   /* open levels */
    Level lv[2];
    ResItem chosen;             /* cmd = 0: none */
    TuiWin *chosen_win;
} mn;

/* ---- the menu bar ---- */

/* The menu of the active window; a dialog keeps that of the window below. */
static u16 current_menu(void)
{
    TuiWin *w = tui_win_active();

    if (w != NULL && w->cls->menu)
        return w->cls->menu;
    if (w != NULL && (w->flags & TW_POPUP) &&
        (w = tui_win_first()) != NULL && w->cls->menu)
        return w->cls->menu;
    return app_menu;
}

static void damage_bar(void)
{
    ScrRect r;

    r.x0 = r.y0 = 0;
    r.x1 = (i16)scr_cols();
    r.y1 = 1;
    tui_damage_win(NULL, &r);
}

void tui_menu_sync(void)
{
    u16 menu = current_menu();

    if (menu != bar_menu) {
        bar_menu = menu;
        damage_bar();
    }
}

void tui_set_menu(u16 menu)
{
    app_menu = menu;
    tui_menu_sync();
}

void tui_menu_reset(void)
{
    app_menu = bar_menu = 0;
    mn.open = 0;
    mn.title = -1;
}

/* Column of a title in the bar (its leading blank), or of the end. */
static int title_x(int title)
{
    const char *s;
    int x = 1, i;

    for (i = 0; i < title; i++) {
        tui_res_menu_popup(bar_menu, i, &s);
        x += tui_label_len(s) + 2;
    }
    return x;
}

static int title_at(int x)
{
    int i, n = tui_res_menu_count(bar_menu);

    for (i = 0; i < n; i++)
        if (x >= title_x(i) && x < title_x(i + 1))
            return i;
    return -1;
}

static int title_hot(int letter)
{
    const char *s;
    int i, n = tui_res_menu_count(bar_menu);

    letter = gus_tolower(letter);
    for (i = 0; i < n; i++) {
        tui_res_menu_popup(bar_menu, i, &s);
        if (tui_label_hot(s) == letter)
            return i;
    }
    return -1;
}

int tui_menu_has_hot(int letter)
{
    return title_hot(letter) >= 0;
}

void tui_menu_paint_bar(void)
{
    ScrAttr a = tui_attr(TR_MENUBAR), hot = tui_attr(TR_MENUBAR_HOT);
    ScrAttr sel = tui_attr(TR_MENUBAR_SEL);
    const char *s;
    int i, x = 1, n = tui_res_menu_count(bar_menu), on;

    scr_put(0, 0, ' ', a);
    for (i = 0; i < n; i++) {
        on = mn.open && mn.bar && i == mn.title;
        tui_res_menu_popup(bar_menu, i, &s);
        scr_put(x, 0, ' ', on ? sel : a);
        x += 1 + tui_label_draw(NULL, x + 1, 0, s, on ? sel : a,
                                on ? sel : hot);
        scr_put(x, 0, ' ', on ? sel : a);
        x++;
    }
    scr_fill(x, 0, scr_cols() - x, 1, ' ', a);
}

/* ---- items ---- */

/* Item i; in a window list it is a window, returned as well. */
static TuiWin *get_item(const Level *lv, int i, ResItem *it)
{
    TuiWin *w;

    if (!mn.list) {
        tui_res_popup_item(mn.menu, lv->popup, i, it);
        return NULL;
    }
    memset(it, 0, sizeof *it);
    for (w = tui_win_first(); w != NULL && i > 0; i--)
        w = tui_win_next(w);
    it->label = w != NULL ? w->title : "";
    it->arg = "";
    return w;
}

static u8 item_state(const ResItem *it)
{
    if (mn.list || it->is_sub)
        return TUI_CS_ENABLED;
    return (u8)(it->cmd ? tui_cmd_state(it->cmd) : 0);
}

static int key_context(void)
{
    TuiWin *w = tui_win_active();

    return w != NULL ? w->cls->key_context : KC_GLOBAL;
}

static void item_key(const ResItem *it, char *buf)
{
    buf[0] = 0;
    if (it->cmd)
        tui_key_label_arg(it->cmd, it->arg, key_context(),
                          buf, KEY_MAX);
}

/* ---- painting ---- */

/* The cells of an item with the frame: as a menu has many lines, each is put
 * together here and drawn in one go, then what looks different. */
static void paint_line(TuiWin *w, int y, const char *label, const char *key,
                       int gap, int from, int checked, ScrAttr a, ScrAttr hot)
{
    const ScrAttr f = tui_attr(TR_MENU_FRAME);
    const int k = (int)strlen(key), n = GUS_MIN(tui_win_width(w), LINE);
    const int side = f == a ? 0 : 1;
    u8 line[LINE];
    int i, at = 0;

    memset(line, ' ', n);
    line[0] = line[n - 1] = SG_VLINE;
    if (checked)
        line[1] = SG_DIAMOND;
    for (i = from; *label && i < n - 1; label++) {
        if (*label == '&' && label[1] && *++label != '&' && at == 0)
            at = i;
        line[i++] = (u8)*label;
    }
    i = n - 1 - gap - k;
    if (i > 0)
        memcpy(line + i, key, k);
    if (side) {
        tw_put(w, 0, y, SG_VLINE, f);
        tw_put(w, n - 1, y, SG_VLINE, f);
    }
    tw_putn(w, side, y, line + side, n - 2 * side, a);
    if (at > 0 && hot != a)
        tw_put(w, at, y, line[at], hot);
}

/* Row y of the popup: | tick if there is any, label, key | */
static void paint_item(TuiWin *w, const Level *lv, int i, int y)
{
    int width = tui_win_width(w), len;
    int on = i == lv->sel;
    ScrAttr f = tui_attr(TR_MENU_FRAME), a = tui_attr(TR_MENU), hot;
    char key[KEY_MAX];
    char title[TW_CAPTION_MAX];
    const char *k;
    const TuiWin *of;
    ResItem it;
    u8 st;

    of = get_item(lv, i, &it);
    if (!mn.list && it.label[0] == 0) {
        tw_put(w, 0, y, SG_LTEE, f);
        tw_fill(w, 1, y, width - 2, 1, SG_HLINE, f);
        tw_put(w, width - 1, y, SG_RTEE, f);
        return;
    }
    st = item_state(&it);
    hot = tui_attr(TR_MENU_HOT);
    if (!(st & TUI_CS_ENABLED))
        a = hot = tui_attr(TR_MENU_OFF);
    else if (on)
        a = hot = tui_attr(TR_MENU_SEL);
    if (mn.list) {
        tw_put(w, 0, y, SG_VLINE, f);
        tw_put(w, width - 1, y, SG_VLINE, f);
        tw_put(w, 1, y, (u8)(i < 9 ? '1' + i : ' '), i < 9 ? hot : a);
        tw_put(w, 2, y, ' ', a);
        title[0] = 0;
        if (of != NULL)
            tui_title_fit(of, width - 5, title);
        len = 3 + tw_puts(w, 3, y, title, a);
        tw_fill(w, len, y, width - 1 - len, 1, ' ', a);
        return;
    }
    k = key;
    if (it.is_sub) {
        key[0] = SG_RIGHT;
        key[1] = 0;
    } else if (keys != NULL && i < KEYS) {
        k = keys[lv - mn.lv][i];
    } else {
        item_key(&it, key);
    }
    paint_line(w, y, it.label, k, it.is_sub ? 0 : 1, 2 + lv->marks,
               st & TUI_CS_CHECKED, a, hot);
}

static void menu_paint(TuiWin *w)
{
    const Level *lv = (const Level *)tui_win_data(w);
    int y, y1, last = tui_win_height(w) - 1, width = tui_win_width(w);
    ScrAttr f = tui_attr(TR_MENU_FRAME);

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        if (y > 0 && y < last) {
            paint_item(w, lv, lv->top + y - 1, y);
            continue;
        }
        tw_put(w, 0, y, (u8)(y ? SG_LLCORNER : SG_ULCORNER), f);
        tw_fill(w, 1, y, width - 2, 1, SG_HLINE, f);
        tw_put(w, width - 1, y, (u8)(y ? SG_LRCORNER : SG_URCORNER), f);
    }
}

/* ---- linear mode ---- */

/* "3 Copy  Ctrl+C" for item i, "" for a separator. */
static void item_line(const Level *lv, int i, char *buf, u16 size)
{
    char key[KEY_MAX], name[48];
    ResItem it;
    u8 st;
    int n = 0;
    const char *s;

    get_item(lv, i, &it);
    buf[0] = 0;
    if (it.label[0] == 0 && !mn.list)
        return;
    st = item_state(&it);
    for (s = it.label; *s && n < (int)sizeof name - 1; s++)
        if (*s != '&' || mn.list || *++s)
            name[n++] = *s;
    name[n] = 0;
    item_key(&it, key);
    gus_fmt(buf, size, "%d %s%s%s%s%s", i + 1, name, key[0] ? "  " : "", key,
            it.is_sub ? tui_str(STR_LN_MENU_MORE) : "",
            !(st & TUI_CS_ENABLED) ? tui_str(STR_LN_OFF)
            : st & TUI_CS_CHECKED ? tui_str(STR_LN_ON) : "");
}

/* Numbered lines, then the item that is highlighted. */
static int popup_line(TuiWin *w, const TuiEvent *ev)
{
    const Level *lv = (const Level *)tui_win_data(w);
    char buf[80];
    int i;

    if (ev->type != TUI_EV_LINE)
        return 0;
    if (ev->key == TUI_LN_HERE) {
        buf[0] = 0;
        if (lv->sel >= 0)
            item_line(lv, lv->sel, buf, sizeof buf);
        tui_line(buf, -1, (u32)lv->sel);
        return 0;
    }
    for (i = 0; i < lv->count; i++) {
        item_line(lv, i, buf, sizeof buf);
        tui_say(buf);
    }
    tui_say(tui_str(STR_LN_MENU_HINT));
    tui_said();
    return 0;
}

int tui_menu_line(u16 what)
{
    char buf[60], name[40];
    const char *s;
    int i, n, k;

    if (!mn.open || !mn.bar || mn.depth > 0)
        return 0;
    n = tui_res_menu_count(bar_menu);
    for (i = 0; i < n && what != TUI_LN_NONE; i++) {
        if (what == TUI_LN_HERE && i != mn.title)
            continue;
        tui_res_menu_popup(bar_menu, i, &s);
        for (k = 0; *s && k < (int)sizeof name - 1; s++)
            if (*s != '&' || *++s)
                name[k++] = *s;
        name[k] = 0;
        if (what == TUI_LN_HERE) {
            gus_fmt(buf, sizeof buf, tui_str(STR_LN_MENU), i + 1, name);
            tui_line(buf, -1, (u32)i);
        } else {
            tui_sayf("%d %s", i + 1, name);
        }
    }
    if (what != TUI_LN_NONE)
        tui_said();
    return 1;
}

/* A digit: the number of an item, of two digits if there are so many. */
static int number_key(u16 key)
{
    static u8 before;
    const int n = mn.depth > 0 ? mn.lv[mn.depth - 1].count
        : tui_res_menu_count(bar_menu);
    int v;

    if (!tui_linear || key < '0' || key > '9') {
        before = 0;
        return 0;
    }
    v = before * 10 + key - '0';
    if (v > n)
        v = key - '0';
    before = (u8)v;
    if (v < 1 || v > n)
        scr_bell();
    else if (mn.depth > 0)
        seek(&mn.lv[mn.depth - 1], v - 1, 1);
    else
        go_title(v - 1, 0);
    return 1;
}

static const TuiWinClass menu_class = {
    "menu", KC_MENU, 0, menu_paint, popup_line, NULL, NULL, NULL, NULL, NULL
};

/* ---- levels ---- */

static Level *cur(void)
{
    return mn.depth > 0 ? &mn.lv[mn.depth - 1] : NULL;
}

/* Shows the help line of the highlighted item. */
static void show_help(void)
{
    Level *lv = cur();
    const char *s = "";
    ResItem it;

    if (lv != NULL && lv->sel >= 0) {
        get_item(lv, lv->sel, &it);
        s = tui_cmd_help(it.cmd);
    }
    tui_status_menu(*s ? s : tui_str(STR_MENU_HINT));
}

static void damage_item(const Level *lv, int i)
{
    if (i >= 0)
        tui_win_invalidate(lv->win, 1, 1 + i - lv->top,
                           tui_win_width(lv->win) - 2, 1);
}

static void set_sel(Level *lv, int i)
{
    int shown = tui_win_height(lv->win) - 2, top = lv->top;

    if (i >= 0 && i < top)
        top = i;
    if (i >= top + shown)
        top = i - shown + 1;
    if (top != lv->top) {
        lv->top = (i16)top;
        tui_win_invalidate(lv->win, 0, 0, 0, 0);
    } else if (i != lv->sel) {
        damage_item(lv, lv->sel);
        damage_item(lv, i);
    }
    lv->sel = (i16)i;
    /* Where the cursor cannot be hidden it stands on the item. */
    tui_win_cursor(lv->win, 2 + lv->marks, 1 + GUS_MAX(i, 0) - top,
                   !scr_caps()->hide_cursor);
    show_help();
}

/* Highlights the next item from i on, in steps of d, that can be chosen. */
static void seek(Level *lv, int i, int d)
{
    ResItem it;
    int n;

    for (n = 0; n < lv->count; n++, i += d) {
        if (i < 0)
            i = lv->count - 1;
        else if (i >= lv->count)
            i = 0;
        get_item(lv, i, &it);
        if (item_state(&it) & TUI_CS_ENABLED) {
            set_sel(lv, i);
            return;
        }
    }
    set_sel(lv, -1);
}

/* Opens a popup at a screen position, moved to where it fits. */
static void open_level(u16 popup, int x, int y)
{
    Level *lv = &mn.lv[mn.depth];
    char last[KEY_MAX], *key;
    ResItem it;
    int i, w = 0, k, n;

    lv->popup = popup;
    lv->marks = 0;
    lv->count = (i16)(mn.list ? tui_win_count() :
                      tui_res_popup_count(mn.menu, popup));
    for (i = 0; i < lv->count; i++) {
        get_item(lv, i, &it);
        if (mn.list) {
            n = GUS_MIN((int)strlen(it.label) + 1, scr_cols() - 4);
        } else {
            key = keys != NULL && i < KEYS ? keys[mn.depth][i] : last;
            item_key(&it, key);
            k = (int)strlen(key);
            lv->marks |= (u8)((item_state(&it) & TUI_CS_CHECKED) != 0);
            n = tui_label_len(it.label) + (it.is_sub ? 2 : k ? k + 2 : 0);
        }
        w = GUS_MAX(w, n);
    }
    w += 4 + lv->marks;
    n = GUS_MIN(lv->count + 2, scr_rows() - 1);
    x = GUS_MAX(GUS_MIN(x, scr_cols() - w), 0);
    y = GUS_MAX(GUS_MIN(y, scr_rows() - 1 - n), mn.bar ? 1 : 0);
    lv->top = 0;
    lv->sel = -1;
    lv->win = tui_win_create(&menu_class, NULL, x, y, w, n,
                             TW_POPUP | TWI_PASSIVE, lv);
    if (lv->win == NULL) {
        scr_bell();
        return;
    }
    mn.depth++;
    tui_win_cursor_from(lv->win);
    seek(lv, 0, 1);
}

static void close_level(void)
{
    mn.depth--;
    tui_win_destroy(mn.lv[mn.depth].win);
    tui_win_cursor_from(mn.depth > 0 ? cur()->win : NULL);
    show_help();
}

/* Highlights a title and opens its popup if asked. */
static void go_title(int i, int open)
{
    int n = tui_res_menu_count(bar_menu);
    const char *s;

    while (mn.depth > 0)
        close_level();
    mn.title = (i8)(i < 0 ? n - 1 : i >= n ? 0 : i);
    damage_bar();
    show_help();
    if (open)
        /* The labels under that of the title. The frame of the first popup is
         * on that of a zoomed window then, which saves bytes, too. */
        open_level(tui_res_menu_popup(bar_menu, mn.title, &s),
                   title_x(mn.title) - 1, 1);
}

/* Takes the highlighted item. */
static void choose(void)
{
    Level *lv = cur();
    ResItem it;

    if (lv == NULL || lv->sel < 0)
        return;
    mn.chosen_win = get_item(lv, lv->sel, &it);
    if (it.is_sub) {
        open_level(it.sub, lv->win->x + lv->win->w - 1,
                   lv->win->y + 1 + lv->sel - lv->top);
        return;
    }
    mn.chosen = it;
    mn.m.done = 1;
}

/* ---- input ---- */

/* Chooses the item with a hot letter. Returns 1 if there is one. */
static int hot_item(int letter)
{
    Level *lv = cur();
    ResItem it;
    int i;

    for (i = 0; i < lv->count; i++) {
        get_item(lv, i, &it);
        if ((mn.list ? i < 9 && letter == '1' + i :
             tui_label_hot(it.label) == gus_tolower(letter)) &&
            (item_state(&it) & TUI_CS_ENABLED)) {
            set_sel(lv, i);
            choose();
            return 1;
        }
    }
    return 0;
}

static void letter_key(u16 key)
{
    int c = key & SK_BASE, i;

    if (c <= ' ' || c >= 0x100)
        return;
    if (mn.depth > 0 && !(key & SK_ALT)) {
        hot_item(c);
        return;
    }
    i = mn.bar ? title_hot(c) : -1;
    if (i >= 0)
        go_title(i, 1);
    else if (mn.depth > 0)
        hot_item(c);
}

/* Left and right: into and out of a nested popup, else along the bar. */
static void sideways(int d)
{
    Level *lv = cur();
    ResItem it;

    if (d < 0 && mn.depth == 2) {
        close_level();
        return;
    }
    if (d > 0 && lv != NULL && lv->sel >= 0) {
        get_item(lv, lv->sel, &it);
        if (it.is_sub) {
            choose();
            return;
        }
    }
    if (mn.bar)
        go_title(mn.title + d, mn.depth > 0);
}

/* Help over the menu: on the highlighted command, or on menus. */
static void menu_help(void)
{
    Level *lv = cur();
    ResItem it;

    it.cmd = 0;
    if (lv != NULL && lv->sel >= 0)
        get_item(lv, lv->sel, &it);
    tui_win_cursor_from(NULL);
    tui_help_command(it.cmd);
    tui_win_cursor_from(lv != NULL ? lv->win : NULL);
}

static void menu_key(u16 key)
{
    Level *lv = cur();

    if (number_key(key))
        return;
    if (tui_key_cmd(KC_MENU, key) == CMD_APP_HELP) {
        menu_help();
        return;
    }
    if (tui_key_cmd(KC_MENU, key) == CMD_APP_MENU) {
        mn.m.done = 1;
        return;
    }
    switch (key) {
    case SK_LEFT:
        sideways(-1);
        return;
    case SK_RIGHT:
        sideways(1);
        return;
    case SK_ESC:                /* all of it; Left closes one level */
        mn.m.done = 1;
        return;
    case SK_UP:
    case SK_DOWN:
    case SK_ENTER:
    case SK_KP_ENTER:
        if (lv == NULL)
            go_title(mn.title, 1);
        else if (key == SK_UP)
            seek(lv, lv->sel - 1, -1);
        else if (key == SK_DOWN)
            seek(lv, lv->sel + 1, 1);
        else
            choose();
        return;
    case SK_HOME:
    case SK_END:
        if (lv != NULL)
            seek(lv, key == SK_HOME ? 0 : -1, key == SK_HOME ? 1 : -1);
        return;
    }
    if (!(key & (SK_CTRL | SK_SHIFT)))
        letter_key(key);
}

/* Item of a popup at a screen position. Returns 0 outside, 1 inside with
 * *item = -1 where nothing can be chosen. */
static int item_at(const Level *lv, int x, int y, int *item)
{
    ResItem it;
    int i;

    *item = -1;
    if (lv == NULL || tui_win_at(x, y) != lv->win)
        return 0;
    i = y - lv->win->y - 1;
    if (i >= 0 && i < lv->win->h - 2 && x > lv->win->x &&
        x < lv->win->x + lv->win->w - 1) {
        i += lv->top;
        get_item(lv, i, &it);
        if (item_state(&it) & TUI_CS_ENABLED)
            *item = i;
    }
    return 1;
}

static void menu_mouse(const ScrEvent *ev)
{
    const int press = ev->mouse == SM_PRESS, armed = mn.armed;
    int item, title;

    if (!press && ev->mouse != SM_MOVE && ev->mouse != SM_RELEASE)
        return;
    mn.armed = 0;
    /* The line that a nested popup belongs to leaves it open. */
    if (press && mn.depth == 2 &&
        item_at(&mn.lv[0], ev->x, ev->y, &item)) {
        if (item == mn.lv[0].sel)
            return;
        close_level();
    }
    if (item_at(cur(), ev->x, ev->y, &item)) {
        if (item >= 0)
            set_sel(cur(), item);
        if (ev->mouse != SM_RELEASE)
            mn.armed = 1;
        else if (item >= 0 && armed)
            choose();
        return;
    }
    title = mn.bar && ev->y == 0 ? title_at(ev->x) : -1;
    if (title >= 0 && (title != mn.title || !mn.depth)) {
        if (ev->mouse != SM_RELEASE)
            go_title(title, 1);
    } else if (press) {
        mn.m.done = 1;          /* outside, or on the name of the open menu */
    }
}

static int menu_event(TuiModal *m, const ScrEvent *ev)
{
    if (ev->type == SCR_EV_KEY)
        menu_key(ev->key);
    else if (ev->type == SCR_EV_MOUSE)
        menu_mouse(ev);
    else
        m->done = 1;            /* the screen was resized */
    return 1;
}

/* ---- running a menu ---- */

/* Prepares a menu, 0 for the list of windows; the caller opens the first level and calls finish(). */
static int begin(int bar, u16 menu)
{
    if (mn.open)
        return 0;
    memset(&mn, 0, sizeof mn);
    mn.m.event = menu_event;
    mn.open = 1;
    mn.bar = (u8)bar;
    mn.menu = menu;
    mn.list = (u8)(menu == 0);
    mn.title = -1;
    if (!mn.list)
        keys = (Keys *)mem_palloc(2 * sizeof(Keys));
    return 1;
}

/* Runs the menu, removes it and carries out the choice. */
static u16 finish(void)
{
    u16 cmd = 0;
    char arg[MENU_ARG];
    TuiWin *w;

    if (mn.bar || mn.depth > 0)
        tui_modal_run(&mn.m);
    while (mn.depth > 0)
        close_level();
    mn.open = 0;
    mem_pfree(keys);
    keys = NULL;
    tui_status_over(NULL);
    if (mn.bar)
        damage_bar();
    tui_update();
    if (mn.list) {
        /* The window may have closed while the menu was open. */
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (w == mn.chosen_win) {
                tui_win_activate(w);
                break;
            }
    } else if ((cmd = mn.chosen.cmd) != 0) {
        /* The command may put another menu in the place of this one. */
        gus_strlcpy(arg, mn.chosen.arg, sizeof arg);
        tui_cmd_user(cmd, arg);
    }
    return cmd;
}

/* Opens the bar with a title highlighted, and its popup if asked. In linear
 * mode the key for the bar tells the titles first. */
static void run_bar(int title, int open)
{
    if (!begin(1, bar_menu))
        return;
    go_title(title, open);
    finish();
}

void tui_menu_bar(int hot_letter)
{
    int i = 0;

    if (tui_res_menu_count(bar_menu) == 0)
        return;
    if (hot_letter) {
        i = title_hot(hot_letter);
        if (i < 0)
            return;
    }
    run_bar(i, hot_letter != 0 || !tui_linear);
}

void tui_menu_click(const ScrEvent *ev)
{
    int i = title_at(ev->x);

    if (ev->mouse == SM_PRESS && ev->button == 1 && i >= 0)
        run_bar(i, 1);
}

/* Popup i of a menu at a place on the screen. */
static u16 run_popup(u16 menu, int i, int x, int y)
{
    const char *s;

    if (tui_res_menu_count(menu) <= i || !begin(0, menu))
        return 0;
    open_level(tui_res_menu_popup(menu, i, &s), x, y);
    return finish();
}

u16 tui_menu_popup(u16 menu, int x, int y)
{
    return run_popup(menu, 0, x, y);
}

static i16 mouse_x = -1, mouse_y;       /* while app.context is run for it */

void tui_menu_place(int *x, int *y)
{
    const TuiWin *w = tui_win_active();

    *x = mouse_x;
    *y = mouse_y;
    if (mouse_x >= 0)
        return;
    *x = *y = 1;
    if (w != NULL) {
        *x = w->client.x0 + w->cx + 1;
        *y = w->client.y0 + w->cy + 1;
    }
}

void tui_menu_context(int x, int y)
{
    mouse_x = (i16)x;
    mouse_y = (i16)y;
    tui_cmd_user(CMD_APP_CONTEXT, "");
    mouse_x = -1;
}

void tui_menu_here(void)
{
    char want[16];
    const char *s;
    const u16 menu = current_menu();
    int i, x, y;

    gus_strlcpy(want, tui_str(STR_MENU_HERE), sizeof want);
    for (i = tui_res_menu_count(menu) - 1; i > 0; i--) {
        tui_res_menu_popup(menu, i, &s);
        if (strcmp(s, want) == 0)
            break;
    }
    tui_menu_place(&x, &y);
    if (i < 0 || (run_popup(menu, i, x, y) == 0 && mn.open))
        scr_bell();
}

void tui_menu_windows(void)
{
    ScrRect a;

    if (tui_win_count() == 0 || !begin(0, 0))
        return;
    tui_work_area(&a);
    open_level(0, a.x1 / 4, a.y0 + 2);
    finish();
}
