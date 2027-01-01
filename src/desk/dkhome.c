/* dkhome.c -- the home window (DK-1): date and user, recent documents, the
 * events of today, the tasks due and other sections that modules fill, a row of
 * things to start. */
#include "gus.h"
#include "guscore.h"
#include "gusdate.h"
#include "app_int.h"
#include "guscal.h"
#include "desk_int.h"
#include "gusres.h"
#include "appparts.h"
#include <string.h>

/* Groups of entries, in the order of Tab. */
enum { G_UNSAVED, G_RECENT, G_TODAY, G_TASKS, G_MAIL, G_START, GROUPS };

#define TOP 2                   /* row of the first titles; the one above is for
                                 * documents that were never saved */

typedef struct Group {
    i16 x, y, w;                /* title; the entries begin below */
    i16 rows;                   /* entries there is room for */
    i16 n;                      /* entries shown */
} Group;

/* A line of the agenda (app_agenda_set). */
#define ENTRIES 10              /* of a section */
typedef struct Entry {
    u32 id;
    i32 day;
    char text[60];
} Entry;

typedef struct Home {
    TuiWin *win;
    Group g[GROUPS];
    i16 group, item;            /* highlighted */
    u8 told;                    /* linear mode: 1 + the group it was told */
    i32 day;                    /* the date shown */
    Entry *entry;               /* ENTRIES of today, then so many tasks; NULL
                                 * if there are none */
    u8 entries[2];
    u8 unsaved;                 /* app_unsaved_n when that was shown */
    u16 seen;                   /* app_agenda_changes() of them */
} Home;

u32 (*dk_now)(void) = os_time;
static Home *home;              /* NULL if not open */
static const DeskHomeProvider *slots[DESK_HOME_SLOTS];

/* ================= the agenda ================= */

static const char *const sources[2] = { "cal", "plan" };

static void take_entry(void *ctx, int k, i32 day, u32 id, const char *text)
{
    Home *h = (Home *)ctx;
    Entry *e;

    /* Events are those of today, tasks also those that are late. */
    if (h->entries[k] == ENTRIES || (k == 0 && day != h->day) ||
        app_module(sources[k]) == NULL)
        return;
    if (h->entry == NULL)
        h->entry = (Entry *)mem_palloc(2 * ENTRIES * sizeof *h->entry);
    if (h->entry == NULL)
        return;
    e = h->entry + k * ENTRIES + h->entries[k]++;
    e->id = id;
    e->day = day;
    gus_strlcpy(e->text, text, sizeof e->text);
}

/* Reads what there is for the day. */
static void read_agenda(Home *h)
{
    mem_pfree(h->entry);
    h->entry = NULL;
    h->entries[0] = h->entries[1] = 0;
    h->seen = app_agenda_changes();
    (void)app_agenda_all(sources, 2, h->day, take_entry, h);
}

static void entry_text(const Home *h, int k, int i, char *buf, u16 size)
{
    const Entry *e = h->entry + k * ENTRIES + i;
    char day[12];

    if (k == 0) {
        gus_strlcpy(buf, e->text, size);
        return;
    }
    gus_date_text(day, e->day);
    gus_fmt(buf, size, tui_str(e->day < h->day ? STR_HOME_LATE
                               : STR_HOME_DUE),
            e->day > h->day - 90 ? day + 5 : day, e->text);
}

static void open_agenda(const Home *h, int k, int i)
{
    TuiArg arg;

    memset(&arg, 0, sizeof arg);
    if (k == 0) {
        if (app_new("cal") == GE_OK)
            (void)tui_cmd(CMD_CAL_TODAY, NULL);
        return;
    }
    arg.num = (i32)h->entry[ENTRIES + i].id;
    arg.has_num = 1;
    (void)tui_cmd(CMD_PLAN_OPEN, &arg);
}

/* ================= the entries ================= */

/* 1 if new documents are made in it, or it has a window of its own. */
static int starts(const GusModule *m)
{
    return app_module_creates(m) ||
           (m->exts == NULL && m->open != NULL && m != &desk_module &&
            app_module_there(m));
}

#define STARTS 16
static u8 started[STARTS];      /* indexes in gus_modules of such modules */
static u8 nstarted;

/* Looks through the table once: painting asks for each name several times. */
static void find_starts(void)
{
    u8 k;

    nstarted = 0;
    for (k = 0; gus_modules[k]->name != NULL && nstarted < STARTS; k++)
        if (starts(gus_modules[k]))
            started[nstarted++] = k;
}

/* Things to start: such modules, then two of Desk. */
static const GusModule *start_module(int i)
{
    return i < nstarted ? gus_modules[started[i]] : NULL;
}

static int count_of(int g)
{
    const DeskHomeProvider *p;

    if (g == G_UNSAVED)
        return app_unsaved_n > 0;       /* one line for all */
    if (g == G_RECENT)
        return app_recent_count();
    if (g == G_START)
        return nstarted + 2;
    p = slots[g - G_TODAY];
    if (p != NULL)
        return p->count(p->ctx);
    return g != G_MAIL && home != NULL ? home->entries[g - G_TODAY] : 0;
}

static void text_of(int g, int i, char *buf, u16 size)
{
    const DeskHomeProvider *p;
    const GusModule *m;
    const char *path, *base;
    u16 n;

    if (g == G_UNSAVED) {
        gus_fmt(buf, size, tui_str(STR_HOME_UNSAVED), (unsigned)app_unsaved_n);
    } else if (g == G_RECENT) {
        path = app_recent(i);
        base = os_path_base(path);
        n = gus_fmt(buf, size, "%-14s ", base);
        if (*app_recent_title(i))
            n = (u16)GUS_MIN(n + gus_fmt(buf + n, (u16)(size - n), "%s  ",
                                         app_recent_title(i)), size);
        if (n < size) {
            gus_strlcpy(buf + n, path, (u16)(size - n));
            /* Without the '/' at the end, unless it is the root. */
            i = (int)(base - path);
            i = i > 1 ? i - 1 : i;
            if (n + i < (int)size)
                buf[n + i] = 0;
        }
    } else if (g == G_START) {
        m = start_module(i);
        i -= nstarted;
        gus_strlcpy(buf, m != NULL ? m->title :
                    tui_str((u16)(i == 0 ? STR_HOME_FILES :
                                  STR_HOME_SETTINGS)), size);
    } else {
        p = slots[g - G_TODAY];
        if (p != NULL)
            p->row(p->ctx, i, buf, size);
        else
            entry_text(home, g - G_TODAY, i, buf, size);
    }
}

static void open_entry(int g, int i)
{
    const DeskHomeProvider *p;
    const GusModule *m;
    char path[GUS_PATH_MAX];

    if (g == G_UNSAVED) {
        (void)app_unsaved();
        desk_home_changed();
    } else if (g == G_RECENT) {
        /* The list changes while the file is opened. */
        gus_strlcpy(path, app_recent(i), sizeof path);
        app_open(path);
    } else if (g == G_START) {
        m = start_module(i);
        if (m != NULL)
            app_new(m->name);
        else if (i == nstarted)
            dk_files_open(NULL);
        else
            dk_settings();
    } else {
        p = slots[g - G_TODAY];
        if (p != NULL)
            p->open(p->ctx, i);
        else
            open_agenda(home, g - G_TODAY, i);
    }
}

/* ================= places ================= */

static void place(Group *g, int x, int y, int w, int rows, int n)
{
    g->x = (i16)x;
    g->y = (i16)y;
    g->w = (i16)GUS_MAX(w, 0);
    g->rows = (i16)GUS_MAX(rows, 0);
    g->n = (i16)GUS_MIN(n, g->rows);
}

/* "[ Write ]", or "[Write]" where the row would not hold them all. */
static u8 start_pad = 4;

static int start_x(const Home *h, int i, int *width);

/* Counts the entries and places them: recent documents on the left, three
 * sections on the right, the things to start in the last row. */
static void layout(Home *h)
{
    int w = tui_win_width(h->win), rows = tui_win_height(h->win) - 2 - TOP;
    int half = w / 2, third = GUS_MAX(rows / 3, 1), i;

    h->unsaved = app_unsaved_n;
    i = count_of(G_UNSAVED);
    place(&h->g[G_UNSAVED], 1, 0, w - 2, i, i);     /* under the date */
    place(&h->g[G_RECENT], 1, TOP, half - 2, rows - 1, count_of(G_RECENT));
    for (i = G_TODAY; i <= G_MAIL; i++)
        place(&h->g[i], half + 1, TOP + (i - G_TODAY) * third, w - half - 2,
              third - 2, count_of(i));
    place(&h->g[G_START], 1, tui_win_height(h->win) - 1, w - 2, 1, 1);
    h->g[G_START].n = (i16)count_of(G_START);
    start_pad = 4;
    i = start_x(h, h->g[G_START].n - 1, &third);
    start_pad = (u8)(i + third > w ? 2 : 4);
    if (h->item >= h->g[h->group].n) {
        if (h->g[h->group].n == 0)
            h->group = G_START;
        h->item = 0;
    }
}

/* Column and width of thing i in the last row. */
static int start_x(const Home *h, int i, int *width)
{
    char buf[24];
    int x = h->g[G_START].x, k;

    for (k = 0; ; k++) {
        text_of(G_START, k, buf, sizeof buf);
        *width = (int)strlen(buf) + start_pad;
        if (k == i)
            return x;
        x += *width + start_pad / 2;
    }
}

static void damage_entry(Home *h, int g, int i)
{
    int x = h->g[g].x, y = h->g[g].y + 1 + i, w = h->g[g].w;

    if (g == G_START) {
        x = start_x(h, i, &w);
        y = h->g[g].y;
    }
    tui_win_invalidate(h->win, x, y, w, 1);
}

static void put_cursor(Home *h)
{
    int x = h->g[h->group].x, y = h->g[h->group].y + 1 + h->item, w;

    if (h->group == G_START) {
        x = start_x(h, h->item, &w) + start_pad / 2;
        y--;
    }
    tui_win_cursor(h->win, x, y, !scr_caps()->hide_cursor);
}

static void go(Home *h, int g, int i)
{
    if (i < 0 || i >= h->g[g].n || (g == h->group && i == h->item))
        return;
    damage_entry(h, h->group, h->item);
    h->group = (i16)g;
    h->item = (i16)i;
    damage_entry(h, g, i);
    put_cursor(h);
}

/* ================= painting ================= */

/* The day of Cal: its events are written for the user's zone. */
static i32 today(void)
{
    const u32 now = dk_now();

    return cal_day_at(now);
}

/* "Tuesday, 2026-12-29" and the user's name at the right. */
static void paint_date(Home *h, int width)
{
    char name[41], day[12], date[11], buf[40];
    GusDate d;
    ScrAttr a = tui_attr(TR_HEADING);
    int n;

    gus_date_from_time((u32)h->day * 86400UL, &d);
    gus_fmt_date(date, &d);
    dk_line(tui_str(STR_WEEKDAYS), d.wday, day, sizeof day);
    gus_fmt(buf, sizeof buf, tui_str(STR_WELCOME), day, date);
    if (os_user_name(name, sizeof name) != GE_OK)
        name[0] = 0;
    gus_strlcpy(name, app_setting("user.name", name), sizeof name);
    n = 1 + tw_puts(h->win, 1, 0, buf, a);
    tw_puts(h->win, GUS_MAX(width - 1 - (int)strlen(name), n + 2), 0, name,
            tui_attr(TR_TEXT));
}

static void paint_start(Home *h, int y)
{
    char buf[24];
    ScrAttr a;
    int i, x, w;

    for (i = 0; i < h->g[G_START].n; i++) {
        text_of(G_START, i, buf, sizeof buf);
        x = start_x(h, i, &w);
        a = tui_attr(h->group == G_START && h->item == i ? TR_TEXT_SEL
                                                         : TR_TEXT);
        tw_fill(h->win, x, y, w, 1, ' ', a);
        tw_put(h->win, x, y, '[', a);
        tw_puts(h->win, x + start_pad / 2, y, buf, a);
        tw_put(h->win, x + w - 1, y, ']', a);
    }
}

static u16 title_of(int g)
{
    static const u16 titles[] = {
        STR_HOME_LN_UNSAVED, STR_HOME_RECENT, STR_HOME_TODAY, STR_HOME_TASKS,
        STR_HOME_MAIL, STR_HOME_LN_START
    };

    return titles[g];
}

/* Linear mode: "Today", when it is another section, and "9:00-10:00 Team
 * meeting, 1 of 4"; or all of them. */
static void home_line(Home *h, u16 what)
{
    char buf[140];
    u16 n;
    int g, i;

    if (what == TUI_LN_HERE) {
        if (h->g[h->group].n == 0)
            return;
        if (h->told != h->group + 1)
            tui_say(tui_str(title_of(h->group)));
        h->told = (u8)(h->group + 1);
        text_of(h->group, h->item, buf, 120);
        tui_ln_squeeze(buf);
        n = (u16)strlen(buf);
        gus_fmt(buf + n, (u16)(sizeof buf - n), tui_str(STR_LN_OF),
                (unsigned)h->item + 1, (unsigned)h->g[h->group].n);
        tui_line(buf, -1, (u32)h->group << 8 | (u16)h->item);
        return;
    }
    if (what == TUI_LN_OPEN)
        return;
    tui_say_rows(h->win, 0, 1);
    for (g = 0; g < GROUPS && what == TUI_LN_ALL; g++) {
        if (g == G_UNSAVED && h->g[g].n == 0)
            continue;
        tui_sayf("%s: %s", tui_str(title_of(g)),
                 h->g[g].n == 0 ? tui_str(STR_HOME_NONE) : "");
        for (i = 0; i < h->g[g].n; i++) {
            text_of(g, i, buf, 120);
            tui_ln_squeeze(buf);
            tui_say(buf);
        }
    }
    if (what == TUI_LN_ALL)
        tui_said();
}

/* The part of a group in row y. */
static void paint_group(Home *h, int k, int y)
{
    const Group *g = &h->g[k];
    int i = y - g->y - 1, on;
    char buf[120];

    if (i == -1) {
        dk_cell(h->win, g->x, y, g->w, tui_str(title_of(k)),
                tui_attr(TR_HEADING), tui_attr(TR_TEXT));
    } else if (i == 0 && g->n == 0 && g->rows > 0) {
        dk_cell(h->win, g->x, y, g->w, tui_str(STR_HOME_NONE),
                tui_attr(TR_TEXT_DIM), tui_attr(TR_TEXT));
    } else if (i >= 0 && i < g->n) {
        on = h->group == k && h->item == i;
        text_of(k, i, buf, sizeof buf);
        dk_cell(h->win, g->x, y, g->w, buf,
                tui_attr(on ? TR_TEXT_SEL : TR_TEXT),
                on ? dk_attr(TR_TEXT_SEL, TR_TEXT) : tui_attr(TR_TEXT));
    }
}

static void home_paint(TuiWin *w)
{
    Home *h = (Home *)tui_win_data(w);
    int width = tui_win_width(w), last = tui_win_height(w) - 1, y, y1, k;

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        if (y == last - 1) {
            tw_fill(w, 0, y, width, 1, SG_HLINE, tui_attr(TR_TEXT_DIM));
            continue;
        }
        tw_fill(w, 0, y, width, 1, ' ', tui_attr(TR_TEXT));
        if (y == last)
            paint_start(h, y);
        else if (y == 0)
            paint_date(h, width);
        else
            for (k = G_UNSAVED; k <= G_MAIL; k++)
                paint_group(h, k, y);
    }
}

/* ================= input ================= */

/* First entry of the next group in a direction that has any. */
static void next_group(Home *h, int step)
{
    int g = h->group, k;

    for (k = 0; k < GROUPS; k++) {
        g = (g + step + GROUPS) % GROUPS;
        if (h->g[g].n > 0)
            break;
    }
    go(h, g, 0);
}

static void up_down(Home *h, int step)
{
    int i = h->item + step, g = h->group;

    if (g != G_START && i >= 0 && i < h->g[g].n) {
        go(h, g, i);
        return;
    }
    for (g += step; g >= 0 && g < GROUPS; g += step)
        if (h->g[g].n > 0) {
            go(h, g, step < 0 && g != G_START ? h->g[g].n - 1 : 0);
            return;
        }
}

static void left_right(Home *h, int step)
{
    int g;

    if (h->group == G_START) {
        go(h, G_START, h->item + step);
    } else if (step < 0) {
        go(h, G_RECENT, 0);
    } else if (h->group == G_RECENT) {
        for (g = G_TODAY; g <= G_MAIL; g++)
            if (h->g[g].n > 0) {
                go(h, g, 0);
                return;
            }
    }
}

static int home_command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    Home *h = (Home *)tui_win_data(w);

    (void)arg;
    switch (cmd) {
    case CMD_EDIT_UP:
        up_down(h, -1);
        return GE_OK;
    case CMD_EDIT_DOWN:
        up_down(h, 1);
        return GE_OK;
    case CMD_EDIT_LEFT:
        left_right(h, -1);
        return GE_OK;
    case CMD_EDIT_RIGHT:
        left_right(h, 1);
        return GE_OK;
    case CMD_EDIT_TOP:
        go(h, h->group, 0);
        return GE_OK;
    case CMD_EDIT_BOTTOM:
        go(h, h->group, h->g[h->group].n - 1);
        return GE_OK;
    case CMD_DESK_GROUP:
        next_group(h, 1);
        return GE_OK;
    case CMD_DESK_SELECT:
        open_entry(h->group, h->item);
        return GE_OK;
    }
    return GE_UNSUPPORTED;
}

static u8 home_state(TuiWin *w, u16 cmd)
{
    (void)w;
    return (u8)(cmd == CMD_DESK_SELECT || cmd == CMD_DESK_GROUP ||
                cmd == CMD_EDIT_TOP || cmd == CMD_EDIT_BOTTOM ?
                TUI_CS_ENABLED : TUI_CS_UNKNOWN);
}

/* A letter goes to the next thing to start that begins with it. */
static void letter(Home *h, int c)
{
    const int n = h->g[G_START].n;
    char buf[24];
    int i = h->group == G_START ? h->item : n - 1, k;

    for (k = 0; k < n; k++) {
        i = i + 1 < n ? i + 1 : 0;
        text_of(G_START, i, buf, sizeof buf);
        if (gus_tolower((u8)buf[0]) == gus_tolower(c)) {
            go(h, G_START, i);
            return;
        }
    }
    scr_bell();
}

/* A click highlights an entry and a double click opens it; what stands in the
 * last row is started by one click. */
static void click(Home *h, int x, int y)
{
    int k, i, w, sx;
    const Group *g;

    for (k = 0; k < GROUPS; k++) {
        g = &h->g[k];
        for (i = 0; i < g->n; i++) {
            sx = k == G_START ? start_x(h, i, &w) : g->x;
            if (k != G_START)
                w = g->w;
            if (y == g->y + (k == G_START ? 0 : 1 + i) && x >= sx &&
                x < sx + w) {
                w = k == G_START ||
                    (tui_twice && k == h->group && i == h->item);
                go(h, k, i);
                if (w)
                    open_entry(k, i);
                return;
            }
        }
    }
}

void desk_home_changed(void)
{
    if (home == NULL)
        return;
    if (home->seen != app_agenda_changes())
        read_agenda(home);
    layout(home);
    put_cursor(home);
    tui_win_invalidate(home->win, 0, 0, 0, 0);
}

static int home_event(TuiWin *w, const TuiEvent *ev)
{
    static const u16 hints[] = { CMD_APP_MENU, CMD_APP_HELP, 0 };
    Home *h = (Home *)tui_win_data(w);

    switch (ev->type) {
    case TUI_EV_FOCUS:
        dk_hint(STR_HOME_HINT, KC_HOME, hints);
        if (h->win != NULL)
            desk_home_changed();        /* files were opened meanwhile */
        break;
    case TUI_EV_KEY:
        if (ev->key != (SK_SHIFT | SK_TAB))
            break;
        next_group(h, -1);
        return 1;
    case TUI_EV_CHAR:
        letter(h, ev->key);
        return 1;
    case TUI_EV_BLUR:
        tui_status_hint("");
        break;
    case TUI_EV_RESIZE:
        desk_home_changed();
        break;
    case TUI_EV_TICK:
        if (today() != h->day) {
            h->day = today();
            read_agenda(h);
            desk_home_changed();
        } else if (h->unsaved != app_unsaved_n) {
            desk_home_changed();
        }
        break;
    case TUI_EV_MOUSE:
        if (ev->mouse == SM_PRESS && ev->button == 1)
            click(h, ev->x, ev->y);
        return 1;
    case TUI_EV_LINE:
        home_line(h, ev->key);
    }
    return 0;
}

static void home_destroy(TuiWin *w)
{
    mem_pfree(((Home *)tui_win_data(w))->entry);
    mem_pfree(tui_win_data(w));
    home = NULL;
}

static const TuiWinClass home_class = {
    "desk", KC_HOME, MENU_DESK, home_paint, home_event, home_command,
    home_state, NULL, home_destroy, NULL
};

/* ================= opening ================= */

void desk_home_provider(int slot, const DeskHomeProvider *p)
{
    if (slot < 0 || slot >= DESK_HOME_SLOTS)
        return;
    slots[slot] = p;
    desk_home_changed();
}

int dk_home_open(void)
{
    Home *h = home;

    if (h != NULL) {
        tui_win_activate(h->win);
        return GE_OK;
    }
    h = (Home *)mem_pcalloc(sizeof *h);
    if (h == NULL)
        return GE_NOMEM;
    find_starts();
    h->group = G_RECENT;
    h->day = today();
    h->win = tui_win_open(&home_class, tui_str(STR_HOME_TITLE), 0, 0, 0, 0,
                          TW_FRAME | TW_MOVABLE | TW_SIZABLE | TW_ZOOMED |
                          TW_NOCLOSE | TW_TICK, h);
    if (h->win == NULL) {
        mem_pfree(h);
        return GE_NOMEM;
    }
    home = h;
    read_agenda(h);
    desk_home_changed();
    return GE_OK;
}
