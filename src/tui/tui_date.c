/* tui_date.c -- choosing a date, and the names of months and weekdays. */
#include "gus.h"
#include "gusdate.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define PICK_W 24               /* outer size */
#define PICK_H 11
#define ROWS 6                  /* weeks shown */
#define TOP 2                   /* first of them in the client area */
#define DAY_MIN (-719162L)      /* 0001-01-01 */
#define DAY_MAX 2932896L        /* 9999-12-31 */

typedef struct Pick {
    TuiModal m;                 /* first */
    TuiWin *win;
    i32 day, today;
    i32 month, first;           /* first of the month, first day shown */
    u8 chosen;
} Pick;

static u8 week_begin = 1;
i32 tui_day_fixed = GUS_DAY_NONE;

void tui_week_set(int wday)
{
    week_begin = (u8)(wday >= 0 && wday < 7 ? wday : 1);
}

int tui_week_begin(void)
{
    return week_begin;
}

i32 tui_today(void)
{
    u32 t = os_time();

    if (tui_day_fixed != GUS_DAY_NONE)
        return tui_day_fixed;
    return (i32)((t + (u32)os_tz_offset(t)) / 86400UL);
}

/* Line i of a resource text. */
static void name(u16 id, int i, char *buf, u16 size)
{
    const char *s = tui_str(id);
    u16 n = 0;

    for (; i > 0 && *s; s++)
        i -= *s == '\n';
    for (; s[n] && s[n] != '\n' && n + 1U < size; n++)
        buf[n] = s[n];
    buf[n] = 0;
}

void tui_month_name(int month, char *buf, u16 size)
{
    name(STR_MONTH_NAMES, month - 1, buf, size);
}

void tui_wday_name(int wday, char *buf, u16 size)
{
    name(STR_WDAY_NAMES, wday, buf, size);
}

/* ================= the window ================= */

static int row_of(const Pick *p, i32 day)
{
    return TOP + (int)(day - p->first) / 7;
}

static void paint_week(const Pick *p, int y)
{
    char buf[8];
    int i, d, days = (int)(gus_date_add_months(p->month, 1) - p->month);
    i32 day = p->first + (i32)(y - TOP) * 7;

    tw_put(p->win, 0, y, ' ', tui_attr(TR_LIST));
    for (i = 0; i < 7; i++, day++) {
        d = (int)(day - p->month) + 1;
        if (d < 1 || d > days)
            gus_strlcpy(buf, "   ", sizeof buf);
        else
            gus_fmt(buf, sizeof buf, day == p->today ? "%2d*" : "%2d ", d);
        tw_putn(p->win, 1 + i * 3, y, (const u8 *)buf, 3,
                tui_attr(day == p->day ? TR_LIST_SEL : TR_LIST));
    }
}

static void paint(TuiWin *w)
{
    const Pick *p = (const Pick *)tui_win_data(w);
    char buf[24], month[16];
    int y, y1, i, year, m, d, width = tui_win_width(w);
    ScrAttr a = tui_attr(TR_LIST);

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        if (y >= TOP && y < TOP + ROWS) {
            paint_week(p, y);
            continue;
        }
        tw_fill(w, 0, y, width, 1, ' ', a);
        if (y == 0) {
            gus_civil_from_days(p->month, &year, &m, &d);
            tui_month_name(m, month, sizeof month);
            gus_fmt(buf, sizeof buf, "%s %d", month, year);
            tw_puts(w, (width - (int)strlen(buf)) / 2, 0, buf,
                    tui_attr(TR_DIALOG_TITLE));
        } else if (y == 1) {
            for (i = 0; i < 7; i++) {
                tui_wday_name((week_begin + i) % 7, buf, 3);
                tw_puts(w, 1 + i * 3, 1, buf, a);
            }
        }
    }
}

static void go(Pick *p, i32 day)
{
    i32 month;

    if (day < DAY_MIN || day > DAY_MAX)
        return;
    month = gus_date_month(day);
    if (month != p->month) {
        p->month = month;
        p->first = gus_date_week(month, week_begin);
        tui_win_invalidate(p->win, 0, 0, 0, 0);
    } else {
        tui_win_invalidate(p->win, 0, row_of(p, p->day), 0, 1);
        tui_win_invalidate(p->win, 0, row_of(p, day), 0, 1);
    }
    p->day = day;
    tui_win_cursor(p->win, 1 + (int)(day - p->first) % 7 * 3,
                   row_of(p, day), 1);
}

static void pick_key(Pick *p, u16 key)
{
    switch (key) {
    case SK_LEFT:
        go(p, p->day - 1);
        break;
    case SK_RIGHT:
        go(p, p->day + 1);
        break;
    case SK_UP:
        go(p, p->day - 7);
        break;
    case SK_DOWN:
        go(p, p->day + 7);
        break;
    case SK_PGUP:
    case SK_ALT | SK_UP:
    case '-':
        go(p, gus_date_add_months(p->day, -1));
        break;
    case SK_PGDN:
    case SK_ALT | SK_DOWN:
    case '+':
    case '=':
        go(p, gus_date_add_months(p->day, 1));
        break;
    case 't':
    case 'T':
    case SK_HOME:
        go(p, p->today);
        break;
    case SK_ENTER:
    case SK_KP_ENTER:
        p->chosen = 1;
        p->m.done = 1;
        break;
    case SK_ESC:
        p->m.done = 1;
        break;
    default:
        scr_bell();
        break;
    }
}

static void pick_mouse(Pick *p, const ScrEvent *ev)
{
    int x = ev->x - p->win->client.x0 - 1, y = ev->y - p->win->client.y0;
    i32 day;

    if (ev->mouse != SM_PRESS || ev->button != 1)
        return;
    if (x < 0 || x >= 21 || y < TOP || y >= TOP + ROWS)
        return;
    day = p->first + (i32)(y - TOP) * 7 + x / 3;
    if (gus_date_month(day) != p->month)
        return;
    if (day == p->day) {                /* the second click takes it */
        p->chosen = 1;
        p->m.done = 1;
    }
    go(p, day);
}

/* The window works alone: all input is its own. */
static int pick_modal(TuiModal *m, const ScrEvent *ev)
{
    Pick *p = (Pick *)m;

    if (ev->type == SCR_EV_KEY)
        pick_key(p, ev->key);
    else if (ev->type == SCR_EV_MOUSE)
        pick_mouse(p, ev);
    return 1;
}

/* Linear mode: "Friday 13 February 2026". */
static int line(TuiWin *w, const TuiEvent *ev)
{
    const Pick *p = (const Pick *)tui_win_data(w);
    char wday[16], month[16], buf[60];
    int year, m, d;

    if (ev->type != TUI_EV_LINE || ev->key == TUI_LN_OPEN)
        return 0;
    gus_civil_from_days(p->day, &year, &m, &d);
    tui_wday_name(gus_date_wday(p->day), wday, sizeof wday);
    tui_month_name(m, month, sizeof month);
    gus_fmt(buf, sizeof buf, "%s %d %s %d%s", wday, d, month, year,
            p->day == p->today ? tui_str(STR_LN_TODAY) : "");
    tui_line(buf, -1, (u32)p->day);
    return 0;
}

static const TuiWinClass pick_class = {
    "dialogs", KC_DIALOG, 0, paint, line, NULL, NULL, NULL, NULL, NULL
};

int tui_date_pick(const char *title, i32 *day)
{
    char head[TW_TITLE_MAX], hint[100];
    ScrRect a;
    Pick p;

    memset(&p, 0, sizeof p);
    p.m.event = pick_modal;
    p.today = tui_today();
    p.month = GUS_DAY_NONE;
    p.day = *day == GUS_DAY_NONE ? p.today
        : GUS_MAX(GUS_MIN(*day, DAY_MAX), DAY_MIN);
    gus_strlcpy(head, title != NULL ? title : tui_str(STR_DATE_TITLE),
                sizeof head);
    tui_work_area(&a);
    p.win = tui_win_open(&pick_class, head, a.x0 + (a.x1 - a.x0 - PICK_W) / 2,
                         a.y0 + (a.y1 - a.y0 - PICK_H) / 2, PICK_W, PICK_H,
                         TW_POPUP | TW_FRAME, &p);
    if (p.win == NULL) {
        tui_error(head, GE_NOMEM);
        return 0;
    }
    go(&p, p.day);
    gus_strlcpy(hint, tui_str(STR_DATE_HINT), sizeof hint);
    tui_status_over(hint);
    tui_modal_run(&p.m);
    tui_status_over(NULL);
    tui_win_destroy(p.win);
    if (p.chosen)
        *day = p.day;
    return p.chosen;
}
