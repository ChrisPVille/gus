/* shpres.c -- presenting (SH-3): slides on the whole screen, step by step.
 * Digits and Enter go to a slide by its number. */
#include "sh_int.h"
#include "gusres.h"
#include <string.h>

/* Rows shown at once: they have what the audience looks at first, and the line
 * to a terminal is not faster. The others follow in idle time. */
#define NOW_ROWS 10

typedef struct Pres {
    TuiWin *win;
    ShDoc *d;
    ShWin *from;                /* where it was started */
    ShCanvas c;
    ShSlide s;
    u16 shown;                  /* units shown, 0 to s's units */
    u16 units;                  /* of the slide */
    u16 typed;                  /* the number typed so far */
    u8 cut;                     /* the text needs more than the screen */
    u8 blank;
    u8 over;                    /* behind the last slide */
    u8 fresh;                   /* the canvas has the slide as it is */
    u8 dark;                    /* the last thing shown was no slide */
    u8 moving;                  /* closed only to be opened again */
    u8 hint;                    /* the keys are shown, as at the start */
    u32 begun;                  /* tui_clock() */
    u32 start;                  /* os_time() */
    ShTold told;                /* linear mode */
} Pres;

static Pres *pres;

int sh_presenting(void)
{
    return pres != NULL;
}

/* ================= the slide ================= */

#define HINT_MS 2000            /* the keys are shown at the start */

/* "Space next  PgDn next slide  Esc end" */
static void keys_text(char *buf, u16 size)
{
    char next[20], slide[20], end[20];

    tui_key_label(CMD_SHOW_NEXT, KC_SHOWING, next, sizeof next);
    tui_key_label(CMD_SHOW_NEXTSLIDE, KC_SHOWING, slide, sizeof slide);
    tui_key_label(CMD_SHOW_END, KC_SHOWING, end, sizeof end);
    gus_fmt(buf, size, tui_str(STR_SH_KEYS), next, slide, end);
}

/* Draws the slide with the units shown. */
static void draw(Pres *p)
{
    char buf[80];
    int cut;

    p->fresh = 1;
    sh_canvas_clear(&p->c);
    if (p->over || p->blank) {
        if (p->over)
            sh_putn(&p->c, 1, p->c.rows - 1, (const u8 *)tui_str(STR_SH_END),
                    (int)strlen(tui_str(STR_SH_END)), SHL_DIM);
        return;
    }
    p->units = sh_draw(&p->c, 0, 0, p->c.cols, p->c.rows, &p->d->k, &p->s,
                       doc_path(p->d->w.doc), p->shown, &cut);
    p->cut = (u8)cut;
    if (p->typed) {
        gus_fmt(buf, sizeof buf, "%u_", (unsigned)p->typed);
        sh_putn(&p->c, 0, p->c.rows - 1, (const u8 *)buf, (int)strlen(buf),
                SHL_BOLD);
    } else if (p->hint) {
        keys_text(buf, sizeof buf);
        sh_putn(&p->c, 1, p->c.rows - 1, (const u8 *)buf, (int)strlen(buf),
                SHL_DIM);
    }
}

/* Brings what changed in the slide to the screen. */
static void refresh(Pres *p)
{
    if (!p->fresh)
        draw(p);
    (void)sh_canvas_show(p->win, &p->c, 0, NOW_ROWS);
}

static void show(Pres *p)
{
    const u8 dark = (u8)(p->over || p->blank);

    if (p->typed)
        p->fresh = 0;
    p->typed = 0;
    if (dark != p->dark)
        p->c.shown = 0;         /* other colours */
    p->dark = dark;
    refresh(p);
    sh_tell(&p->d->k, &p->s, p->shown, p->units, p->start);
}

#define STEPS 0
#define ALL 1                   /* the end of it if it is too long */
#define WHOLE 2                 /* the same, but a long one from its start */

/* Finds out how many units the slide has, and shows the first or all. A
 * slide too long for the screen is always shown step by step. */
static void enter(Pres *p, u16 no, int all)
{
    p->over = p->blank = 0;
    sh_slide(&p->d->k, no, &p->s);
    p->shown = (u16)(all || !sh_stepwise(&p->d->k, &p->s) ? SH_ALL : 0);
    draw(p);
    if (p->shown == SH_ALL && p->cut && all != ALL) {
        p->shown = 1;
        p->fresh = 0;
    }
    if (p->shown > p->units)
        p->shown = p->units;
    show(p);
}

/* ================= moving ================= */

/* Behind the last slide. */
static void leave(Pres *p)
{
    p->over = 1;
    p->fresh = 0;
    show(p);
}

static void next(Pres *p)
{
    if (p->shown < p->units) {
        p->shown++;
        p->fresh = 0;
        show(p);
    } else if (p->s.no + 1 < sh_count(&p->d->k)) {
        enter(p, (u16)(p->s.no + 1), STEPS);
    } else {
        leave(p);
    }
}

static void prev(Pres *p)
{
    if (p->over) {
        p->over = p->fresh = 0;
        show(p);
    } else if (p->shown > 0 &&
               (p->cut || sh_stepwise(&p->d->k, &p->s))) {
        p->shown--;
        p->fresh = 0;
        show(p);
    } else if (p->s.no > 0) {
        enter(p, (u16)(p->s.no - 1), ALL);
    }
}

static int go_to(Pres *p, const TuiArg *arg)
{
    const u32 no = arg->has_num ? (u32)arg->num : p->typed;

    if (no == 0 && !arg->has_num) {
        next(p);                /* Enter alone goes on */
        return GE_OK;
    }
    if (no < 1 || no > sh_count(&p->d->k)) {
        show(p);                /* forgets the number */
        return GE_RANGE;
    }
    enter(p, (u16)(no - 1), STEPS);
    return GE_OK;
}

/* The keys go; the caller shows the slide. */
static int drop_hint(Pres *p)
{
    const int was = p->hint;

    if (was)
        p->hint = p->fresh = 0;
    return was;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    Pres *p = (Pres *)tui_win_data(win);
    const u16 last = (u16)(sh_count(&p->d->k) - 1);

    drop_hint(p);
    if (p->blank && cmd >= CMD_SHOW_NEXT && cmd <= CMD_SHOW_BLANK) {
        p->blank = p->fresh = 0;        /* any key shows the slide again */
        show(p);
        return GE_OK;
    }
    switch (cmd) {
    case CMD_SHOW_NEXT:
        if (p->over)
            (void)tui_win_close(win);
        else
            next(p);
        break;
    case CMD_SHOW_PREV:
        if (p->typed) {
            p->typed /= 10;
            p->fresh = 0;
            refresh(p);
        } else {
            prev(p);
        }
        break;
    case CMD_SHOW_NEXTSLIDE:
        if (p->s.no < last)
            enter(p, (u16)(p->s.no + 1), WHOLE);
        else if (!p->over)
            leave(p);
        break;
    case CMD_SHOW_PREVSLIDE:
        enter(p, (u16)(p->s.no ? p->s.no - !p->over : 0), WHOLE);
        break;
    case CMD_SHOW_FIRST:
        enter(p, 0, STEPS);
        break;
    case CMD_SHOW_LAST:
        enter(p, last, STEPS);
        break;
    case CMD_SHOW_GOTO:
        return go_to(p, arg);
    case CMD_SHOW_BLANK:
        p->blank = 1;
        p->fresh = 0;
        show(p);
        break;
    case CMD_SHOW_END:
        (void)tui_win_close(win);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

static u8 cmd_state(TuiWin *win, u16 cmd)
{
    (void)win;
    return (u8)(cmd >= CMD_SHOW_NEXT && cmd <= CMD_SHOW_END
                ? TUI_CS_ENABLED : TUI_CS_UNKNOWN);
}

/* ================= the window ================= */

static void paint(TuiWin *win)
{
    Pres *p = (Pres *)tui_win_data(win);
    /* Blank is dark on every terminal. */
    const ShTheme *t = p->over || p->blank ? sh_theme_no(1)
                                           : sh_theme(p->d->w.tx);

    tui_win_cursor(win, 0, 0, 0);
    sh_canvas_paint(win, &p->c, t, 0);
}

static int open_window(Pres *p);

/* Linear mode. */
static void line(Pres *p, u16 what)
{
    const char *deck = doc_path(p->d->w.doc);
    char no[8];

    if (p->over || p->blank || p->typed) {
        gus_utoa(p->typed, no);
        if (what == TUI_LN_HERE)
            tui_line(p->over ? tui_str(STR_SH_END) : p->typed ? no : "", -1,
                     0xFFFFFFUL);
        return;
    }
    sh_ln_shown(&p->d->k, &p->s, deck != NULL ? deck : "", p->shown, p->units,
                &p->told, what);
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    Pres *p = (Pres *)tui_win_data(win);

    switch (ev->type) {
    case TUI_EV_LINE:
        line(p, ev->key);
        return 0;
    case TUI_EV_CHAR:
        if (gus_isdigit(ev->key) && p->typed < 1000 && !p->blank) {
            p->typed = (u16)(p->typed * 10 + (ev->key - '0'));
            p->fresh = 0;
            refresh(p);
        }
        return 1;
    case TUI_EV_MOUSE:
        if (ev->mouse == SM_PRESS)
            tui_cmd(ev->button == 1 ? CMD_SHOW_NEXT : CMD_SHOW_PREV, NULL);
        return 1;
    case TUI_EV_TICK:
        if (p->hint && tui_clock() - p->begun >= HINT_MS && drop_hint(p))
            refresh(p);
        if (tui_win_width(win) == scr_cols() &&
            tui_win_height(win) == scr_rows())
            return 1;
        /* The terminal has another size: the kit does not size popups. */
        p->moving = 1;
        (void)tui_win_close(win);
        if (open_window(p) == GE_OK)
            enter(p, p->s.no, STEPS);
        else
            sh_present_close(&p->d->w);
        return 1;
    }
    return 0;
}

static int idle(TuiWin *win)
{
    Pres *p = (Pres *)tui_win_data(win);

    if (sh_canvas_show(win, &p->c, 0, 1))
        return 1;
    return sh_deck_slice(&p->d->k, 20) || sh_tell_slice();
}

/* Frees all; the window it was started from shows the last slide. */
static void finish(Pres *p)
{
    WrWin *w;

    pres = NULL;
    sh_tell_end();
    for (w = wr_wins; w != NULL && w != &p->from->w; w = w->next)
        ;
    if (w != NULL && sh_current(p->from) != p->s.no)
        sh_go(p->from, p->s.no);
    mem_pfree(p);
}

static void destroy(TuiWin *win)
{
    Pres *p = (Pres *)tui_win_data(win);

    sh_canvas_free(&p->c);
    p->win = NULL;
    if (p->moving)
        p->moving = 0;
    else
        finish(p);
}

static const TuiWinClass showing_class = {
    "showing", KC_SHOWING, 0, paint, event, command, cmd_state, NULL,
    destroy, idle
};

static int open_window(Pres *p)
{
    int rc = sh_canvas_new(&p->c, scr_cols(), scr_rows());

    if (rc != GE_OK)
        return rc;
    p->win = tui_win_open(&showing_class, "", 0, 0, scr_cols(), scr_rows(),
                          TW_POPUP | TW_TICK, p);
    if (p->win == NULL) {
        sh_canvas_free(&p->c);
        return GE_NOMEM;
    }
    return GE_OK;
}

int sh_present(ShWin *w, u16 first)
{
    Pres *p;
    char buf[80];
    int rc;

    if (pres != NULL)
        return GE_BUSY;
    p = (Pres *)mem_pcalloc(sizeof *p);
    if (p == NULL) {
        tui_error(tui_str(STR_SH_CANNOT_PRESENT), GE_NOMEM);
        return GE_NOMEM;
    }
    p->d = SH_DOC(w);
    p->from = w;
    p->start = os_time();
    rc = open_window(p);
    if (rc != GE_OK) {
        mem_pfree(p);
        tui_error(tui_str(STR_SH_CANNOT_PRESENT), rc);
        return rc;
    }
    pres = p;
    if (tui_linear) {
        keys_text(buf, sizeof buf);
        tui_say(buf);
    } else {
        p->hint = 1;
        p->begun = tui_clock();
    }
    enter(p, first, STEPS);
    return GE_OK;
}

void sh_present_close(const WrDoc *d)
{
    Pres *p = pres;

    if (p == NULL || &p->d->w != d)
        return;
    if (p->win != NULL)
        (void)tui_win_close(p->win);
    else
        finish(p);
}
