/* plsay.c -- linear mode (TK-15): a task as a line, "Paint the fence, Doing,
 * high, 2027-01-08 (in 10 days), Home, 1 of 8". In the chart the days it takes
 * and what it comes after are told in place of the bar. */
#include "pl_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define ROOM 500

static void add(char *buf, const char *text)
{
    if (text[0] == 0)
        return;
    gus_strlcat(buf, ", ", ROOM);
    gus_strlcat(buf, text, ROOM);
}

static void task(PlWin *w, RecNo no, char *buf)
{
    const RecSet *s = w->book->set;
    const PlMap *m = &w->map;
    char part[80];
    i32 a, b;
    int n;

    if (w->show.mode == PL_CHART)
        pl_foot(s, m, no, buf, ROOM);
    else
        rec_get(s, no, m->f[PF_TITLE], buf, ROOM);
    if (w->show.mode == PL_CHART && pl_span(s, m, no, &a, &b)) {
        gus_fmt(part, sizeof part, tui_str(b > a ? STR_PL_LN_DAYS
                                           : STR_PL_LN_DAY), (long)(b - a + 1));
        gus_strlcat(buf, part, ROOM);
    }
    pl_line_of(STR_PL_STATES, GUS_MIN(pl_status(s, m, no), PL_DONE), part,
               sizeof part);
    add(buf, part);
    if (pl_prio(s, m, no) != PL_NORMAL &&
        rec_get(s, no, m->f[PF_PRIO], part, sizeof part) > 0)
        add(buf, part);
    if (w->show.mode != PL_CHART) {
        pl_due_text(s, m, no, w->show.today, part, sizeof part);
        add(buf, part);
        rec_get(s, no, m->f[PF_LIST], part, sizeof part);
        add(buf, part);
    }
    n = pl_level(s, m, no);
    if (n > 0 && (w->show.mode == PL_OUTLINE || w->show.mode == PL_CHART)) {
        gus_fmt(part, sizeof part, tui_str(STR_LN_LEVEL), n + 1);
        gus_strlcat(buf, part, ROOM);
    }
}

static void say_view(PlWin *w)
{
    char mode[24];

    pl_line_of(STR_PL_MODES, w->show.mode, mode, sizeof mode);
    tui_say(mode + GUS_MIN(2, strlen(mode)));   /* without its number */
    w->told = (u8)(w->show.mode + 1);
}

static void here(PlWin *w, char *buf)
{
    const RecList *l = pl_list(w);
    const RecNo no = rec_list_at(l);
    char part[40];

    if (no == REC_NONE && rec_view_busy(l->view)) {
        tui_said();             /* when they are there */
        return;
    }
    if (w->told != w->show.mode + 1)
        say_view(w);
    if (no == REC_NONE) {
        buf[0] = 0;
        if (w->show.mode == PL_BOARD) {
            pl_line_of(STR_PL_STATES, w->col, buf, 40);
            gus_strlcat(buf, ": ", 60);
        }
        gus_strlcat(buf, tui_str(STR_LN_EMPTY), 80);
        tui_line(buf, -1, 0x80000000UL | w->col);
        return;
    }
    task(w, no, buf);
    gus_fmt(part, sizeof part, tui_str(STR_LN_OF), (unsigned)l->cur + 1,
            (unsigned)rec_view_count(l->view));
    gus_strlcat(buf, part, ROOM);
    tui_line(buf, -1, rec_id(w->book->set, no));
}

/* The view and what it shows. */
static void where(PlWin *w)
{
    say_view(w);
    tui_say_rows(w->win, 0, 1);
}

/* The tasks on the screen, and all there is to say about the highlighted
 * one. */
static void all(PlWin *w, char *buf)
{
    const RecList *l;
    char name[24];
    u16 i, n;
    int c;

    where(w);
    for (c = 0; c < (w->show.mode == PL_BOARD ? PL_STATES : 1); c++) {
        l = &w->list[c];
        if (w->show.mode == PL_BOARD) {
            pl_line_of(STR_PL_STATES, c, name, sizeof name);
            tui_sayf("%s: %u", name, (unsigned)rec_view_count(l->view));
        }
        n = rec_view_count(l->view);
        n = (u16)GUS_MIN((u32)n, (u32)l->top + (u16)GUS_MAX(l->h, 0));
        for (i = l->top; i < n; i++) {
            task(w, rec_view_at(l->view, i), buf);
            tui_say(buf);
        }
    }
    if (rec_list_at(pl_list(w)) != REC_NONE) {
        tui_say(tui_str(STR_PL_LN_CHOSEN));
        pl_details(NULL, w->book->set, &w->map, rec_list_at(pl_list(w)),
                   w->show.today, 0, 0, 0, 1);
    }
    tui_said();
}

void pl_ln(PlWin *w, u16 what)
{
    char *buf;

    if (what == TUI_LN_OPEN || (what == TUI_LN_HERE && w->finding))
        return;                 /* the cursor is in the text looked for */
    buf = (char *)mem_palloc(ROOM);
    if (buf == NULL)
        return;
    if (what == TUI_LN_HERE)
        here(w, buf);
    else if (what == TUI_LN_WHERE)
        where(w);
    else
        all(w, buf);
    mem_pfree(buf);
}
