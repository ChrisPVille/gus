/* dklist.c -- a window with a line of text on top and a list below it: for
 * what has more rows than a dialog, or is worked out in idle time. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "desk_int.h"
#include "gusres.h"
#include <string.h>

#define HEAD 1                  /* rows above the list */

static DkList *list_of(TuiWin *w)
{
    return (DkList *)tui_win_data(w);
}

static int rows_of(const DkList *l)
{
    return GUS_MAX(tui_win_height(l->win) - HEAD, 1);
}

static void show_cursor(DkList *l)
{
    tui_win_cursor(l->win, 0, HEAD + l->cur - l->top,
                   l->count > 0 && !scr_caps()->hide_cursor);
    tui_win_vscroll(l->win, l->cur, l->count > 0 ? l->count - 1U : 0);
}

void dk_list_go(DkList *l, i32 i)
{
    const int rows = rows_of(l);
    const u16 was = l->cur, top = l->top;

    i = GUS_MIN(i, (i32)l->count - 1);
    l->cur = (u16)GUS_MAX(i, 0);
    if (l->cur < l->top)
        l->top = l->cur;
    else if (l->cur >= l->top + rows)
        l->top = (u16)(l->cur - rows + 1);
    if (l->top != top)
        tui_win_scroll(l->win, HEAD, HEAD + rows, (int)l->top - (int)top);
    if (l->cur != was) {
        if (was >= l->top && was < l->top + rows)
            tui_win_invalidate(l->win, 0, HEAD + was - l->top, 0, 1);
        tui_win_invalidate(l->win, 0, HEAD + l->cur - l->top, 0, 1);
    }
    show_cursor(l);
}

void dk_list_count(DkList *l, u16 n)
{
    const int rows = rows_of(l), from = (int)l->count - (int)l->top;

    if (n < l->count) {
        l->count = n;
        tui_win_invalidate(l->win, 0, HEAD, 0, 0);
    } else if (n > l->count) {
        l->count = n;
        if (from < rows)
            tui_win_invalidate(l->win, 0, HEAD + GUS_MAX(from, 0), 0,
                               GUS_MIN(rows - GUS_MAX(from, 0),
                                       (int)GUS_MIN(n, 1000)));
    }
    dk_list_go(l, l->cur);
}

void dk_list_refresh(DkList *l)
{
    tui_win_invalidate(l->win, 0, 0, 0, 0);
}

void dk_list_head(DkList *l)
{
    tui_win_invalidate(l->win, 0, 0, 0, 1);
}

/* ================= the window class ================= */

void dk_list_paint(TuiWin *w)
{
    DkList *l = list_of(w);
    const int width = tui_win_width(w);
    char buf[200];
    int y, y1, i, role;

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        i = l->top + y - HEAD;
        buf[0] = 0;
        if (y == 0) {
            l->host->head(l, buf, sizeof buf);
            dk_cell(w, 0, 0, width, buf, tui_attr(TR_HEADING),
                    tui_attr(TR_TEXT));
        } else if (i >= (int)l->count) {
            tw_fill(w, 0, y, width, 1, ' ', tui_attr(TR_TEXT));
        } else if (l->host->paint != NULL) {
            l->host->paint(l, (u16)i, y, width);
        } else {
            role = l->host->row(l, (u16)i, buf, sizeof buf);
            if (i == (int)l->cur)
                role = TR_TEXT_SEL;
            dk_cell(w, 0, y, width, buf, tui_attr(role),
                    i == (int)l->cur ? dk_attr(TR_TEXT_SEL, TR_TEXT)
                                     : tui_attr(role));
        }
    }
}

int dk_list_event(TuiWin *w, const TuiEvent *ev)
{
    DkList *l = list_of(w);
    int y;

    if (l == NULL || l->win == NULL)
        return 0;
    switch (ev->type) {
    case TUI_EV_FOCUS:
        if (l->host->hint != 0)
            dk_hint(l->host->hint, KC_DKLIST, l->host->hint_keys);
        break;
    case TUI_EV_BLUR:
        tui_status_hint("");
        break;
    case TUI_EV_RESIZE:
        dk_list_go(l, l->cur);
        break;
    case TUI_EV_MOUSE:
        if (ev->mouse == SM_WHEEL_UP || ev->mouse == SM_WHEEL_DOWN) {
            dk_list_go(l, (i32)l->cur + (ev->mouse == SM_WHEEL_UP ? -3 : 3));
            return 1;
        }
        y = l->top + ev->y - HEAD;
        if (ev->mouse == SM_PRESS && ev->button == 1 && ev->y >= HEAD &&
            y < (int)l->count) {
            if (y == (int)l->cur && tui_twice)
                (void)l->host->command(l, CMD_DESK_SELECT);
            else
                dk_list_go(l, y);
        }
        return 1;
    }
    return 0;
}

int dk_list_command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    DkList *l = list_of(w);

    (void)arg;
    switch (cmd) {
    case CMD_EDIT_UP:
        dk_list_go(l, (i32)l->cur - 1);
        return GE_OK;
    case CMD_EDIT_DOWN:
        dk_list_go(l, (i32)l->cur + 1);
        return GE_OK;
    case CMD_EDIT_PAGEUP:
        dk_list_go(l, (i32)l->cur - rows_of(l));
        return GE_OK;
    case CMD_EDIT_PAGEDOWN:
        dk_list_go(l, (i32)l->cur + rows_of(l));
        return GE_OK;
    case CMD_EDIT_TOP:
        dk_list_go(l, 0);
        return GE_OK;
    case CMD_EDIT_BOTTOM:
        dk_list_go(l, l->count);
        return GE_OK;
    }
    return l->host->command(l, cmd);
}

u8 dk_list_state(TuiWin *w, u16 cmd)
{
    DkList *l = list_of(w);
    const u16 *c;

    if (cmd == CMD_EDIT_TOP || cmd == CMD_EDIT_BOTTOM)
        return TUI_CS_ENABLED;
    for (c = l->host->commands; *c; c++)
        if (*c == cmd)
            return (u8)(l->count > 0 ? TUI_CS_ENABLED : 0);
    return TUI_CS_UNKNOWN;
}

void dk_list_destroy(TuiWin *w)
{
    DkList *l = list_of(w);

    l->host->destroy(l);
    mem_pfree(l);
}

int dk_list_idle(TuiWin *w)
{
    DkList *l = list_of(w);

    return l->busy ? l->host->idle(l) : 0;
}

DkList *dk_list_open(const DkListHost *host, void *ctx, const char *title)
{
    DkList *l = (DkList *)mem_pcalloc(sizeof *l);

    if (l != NULL) {
        l->host = host;
        l->ctx = ctx;
        l->win = tui_win_open(host->cls, title, 0, 0, 0, 0,
                              TW_DOC | TW_ZOOMED, l);
        if (l->win == NULL) {
            mem_pfree(l);
            l = NULL;
        }
    }
    if (l == NULL) {
        tui_error(tui_str(STR_CANNOT_SHOW), GE_NOMEM);
        return NULL;
    }
    tui_win_invalidate(l->win, 0, 0, 0, 0);
    show_cursor(l);
    return l;
}
