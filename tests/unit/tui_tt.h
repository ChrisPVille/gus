/* tui_tt.h -- for tests: the TUI kit on the memory driver or a virtual
 * terminal, scripted input, and a window class that records what happens to
 * it. Include after gtest.h. */
#ifndef TUI_TT_H
#define TUI_TT_H

#include <stdlib.h>
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "scr_tt.h"
#include "tui_int.h"
#include "gusres.h"

#ifdef GUS_UNIX
extern int putenv(char *);
#endif

static int tk_shows(int y, const char *text);
static int tk_consistent(void);
static TuiWin *tk_pane(int i, int x, int y, int w, int h, u16 flags);
static int tk_open_tty(const char *type, int cols, int rows, u32 baud);
static int tk_open_mem(int cols, int rows);

/* ---- scripted input ----
 * A step feeds a key (memory driver) or bytes (terminal), or calls a
 * function. Steps run as idle work, so they also reach menus, which are
 * loops of their own. */
typedef struct Step {
    u16 key;
    const char *bytes;
    void (*fn)(void);
} Step;

static const Step *tk_step;
static int tk_left;
static char tk_in[64];              /* bytes on their way to the terminal */
static u16 tk_nin;
static u32 tk_wait_from;
static u8 tk_wait;              /* 1: until it is read, 2: for its time, 3: until
                                 * the terminal was asked once more */

static void tk_key(u16 key)
{
    ScrEvent ev;

    memset(&ev, 0, sizeof ev);
    ev.type = SCR_EV_KEY;
    ev.key = key;
    scr_mem_feed(&ev);
}

static void tk_mouse(int what, int button, int x, int y)
{
    ScrEvent ev;

    memset(&ev, 0, sizeof ev);
    ev.type = SCR_EV_MOUSE;
    ev.mouse = (u8)what;
    ev.button = (u8)button;
    ev.x = (i16)x;
    ev.y = (i16)y;
    scr_mem_feed(&ev);
}

static void tk_resize(int cols, int rows)
{
    ScrEvent ev;

    memset(&ev, 0, sizeof ev);
    ev.type = SCR_EV_RESIZE;
    ev.x = (i16)cols;
    ev.y = (i16)rows;
    scr_mem_feed(&ev);
}

static i16 tk_source(u8 *buf, u16 n, u16 timeout_ms)
{
    (void)timeout_ms;
    n = GUS_MIN(n, tk_nin);
    memcpy(buf, tk_in, n);
    memmove(tk_in, tk_in + n, tk_nin - n);
    tk_nin = (u16)(tk_nin - n);
    return (i16)n;
}

static u8 tk_bored;             /* times it had nothing to do in a dialog */

static int tk_idle(void *ctx)
{
    const Step *s = tk_step;
    u16 n;

    (void)ctx;
    if (tk_wait) {                  /* for a lone Esc to be told apart */
        if (tk_wait == 1 && tk_nin == 0) {
            tk_wait = 2;
            tk_wait_from = os_ticks();
        } else if (tk_wait == 2 &&          /* ticks of DOS: 55 ms */
                   os_ticks() - tk_wait_from >= SCR_ESC_MS + 110) {
            tk_wait = 3;
        } else if (tk_wait == 3) {
            tk_wait = 0;
        }
        if (tk_wait)
            return 1;
    }
    if (tk_left == 0) {
        /* Idle work may be asked once before each event that waits, such as
         * those of a drag with the mouse. */
        if (tui_modal() != NULL && tk_bored++ < 40)
            return 1;
        CHECK(tui_modal() == NULL);
        if (tui_modal() != NULL)
            tui_quit(99);
        tk_bored = 0;
        return 0;
    }
    tk_bored = 0;
    tk_left--;
    tk_step++;
    if (s->key)
        tk_key(s->key);
    if (s->bytes != NULL) {
        n = (u16)strlen(s->bytes);
        memcpy(tk_in + tk_nin, s->bytes, n);
        tk_nin = (u16)(tk_nin + n);
        if (s->bytes[n - 1] == 27)
            tk_wait = 1;
    }
    if (s->fn != NULL)
        s->fn();
    return 1;
}

/* Runs a script to its end and handles the input it gave. */
static void tk_run(const Step *s, int n)
{
    int more;

    tk_step = s;
    tk_left = n;
    tui_idle_in(0);             /* or the script begins with the next tick */
    do {
        more = tk_left || tk_wait;
    } while ((tui_step(0) || more) && !tui_quitting());
}
#define RUN(steps) tk_run(steps, (int)GUS_COUNT(steps))

/* Handles all input waiting and does all idle work, so that what is on the
 * screen does not depend on the order or the length of its slices. This is the
 * only place that says when a test may look: the drains of the modules' tests
 * call it, and nobody calls the idle functions one by one. */
static void tk_drain(void)
{
    const u32 from = os_ticks();
    int late = 0;

    tk_left = 0;
    tui_idle_in(0);             /* a command without a key may have come */
    while (tui_step(0) || (!tui_settled() && !tui_quitting() && !late))
        late = os_ticks() - from > 300000UL;
    CHECK(!late);               /* idle work that never ends */
}

static void tk_type(u16 key)
{
    tk_key(key);
    tk_drain();
}

/* ---- starting ---- */

/* First call in main(). The user's settings are looked for in the scratch
 * directory, never in the real home. */
static void tk_main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char env[] = "HOME=.";

    putenv(env);
#endif
    os_init(argc, argv);
    tui_typing_ms = 0;              /* nobody types: the keys are for boxes */
    /* 25 KB of it are the buffers of gusdoc while a document is open, 12 KB
     * the dictionary, if there is one. */
    CHECK_EQ(mem_init(170000UL, 60000UL, 0), GE_OK);
    /* Not every test uses all of this file. */
    (void)tt_open;
    (void)tt_close;
    (void)tk_run;
    (void)tk_type;
    (void)tk_mouse;
    (void)tk_resize;
    (void)tk_shows;
    (void)tk_consistent;
    (void)tk_pane;
    (void)tk_open_tty;
    (void)tk_open_mem;
}

/* Before GT_END(). */
static void tk_end(void)
{
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    os_shutdown();
}

static int tk_open_mem(int cols, int rows)
{
    scr_mem_size(cols, rows);
    tk_wait = 0;
    CHECK_EQ(tui_init(&scr_drv_mem), GE_OK);
    return tui_idle_add(tk_idle, NULL) == GE_OK;
}

static int tk_open_tty(const char *type, int cols, int rows, u32 baud)
{
    ScrCaps caps;

    scr_tty_caps(type, &caps);
    caps.cols = (u8)cols;
    caps.rows = (u8)rows;
    caps.baud = baud;
    tk_nin = 0;
    tk_wait = 0;
    if (vterm_init(&tt_vt, cols, rows) != GE_OK)
        return 0;
    vterm_type(&tt_vt, type);
    if (tt_set != CH_AUTO)
        tt_vt.set = caps.charset = tt_set;
    scr_tty_redirect(tt_sink, tk_source, &caps);
    CHECK_EQ(tui_init(&scr_drv_tty), GE_OK);
    return tui_idle_add(tk_idle, NULL) == GE_OK;
}

static void tk_close(void)
{
    tui_shutdown();
    scr_tty_redirect(NULL, NULL, NULL);
    if (tt_vt.cells != NULL)
        vterm_free(&tt_vt);
    memset(&tt_vt, 0, sizeof tt_vt);
}

/* ---- looking at the screen ---- */

/* Text of a row of the virtual screen, semigraphics as ASCII. */
static const char *tk_row(int y)
{
    static char buf[260];
    int x;
    u8 c;

    for (x = 0; x < scr_cols(); x++) {
        c = scr_cell(x, y)->ch;
        buf[x] = (char)(c < 32 ? scr_sg_ascii[c] : c);
    }
    while (x > 0 && buf[x - 1] == ' ')
        x--;
    buf[x] = 0;
    return buf;
}

static int tk_shows(int y, const char *text)
{
    return gus_strstr(tk_row(y), text, 0) != NULL;
}

/* Checksum of the virtual screen as far as the terminal can show it. */
static u32 tk_hash(void)
{
    static ScrCell row[256];
    u32 crc = 0;
    int x, y;

    for (y = 0; y < scr_rows(); y++) {
        memcpy(row, scr_cell(0, y), scr_cols() * sizeof(ScrCell));
        for (x = 0; x < scr_cols() && !scr_caps()->colors; x++)
            row[x].color = 0;
        crc = gus_crc32(crc, (const u8 *)row,
                        (u16)(scr_cols() * sizeof(ScrCell)));
    }
    return crc;
}

/* The screen is what repainting everything would give, and the terminal
 * shows it. */
static int tk_consistent(void)
{
    u32 h;

    tui_update();
    h = tk_hash();
    if (tt_vt.cells != NULL && !vterm_matches_screen(&tt_vt)) {
        printf("terminal differs\n");
        return 0;
    }
    tui_damage_all();
    tui_update();
    return tk_hash() == h;
}

/* ---- a window that records ---- */

typedef struct Pane {
    char fill;
    u8 eat;                     /* event type its event() consumes */
    u8 refuse;                  /* can_close says no */
    u16 paints, rows;           /* paint calls, rows asked for */
    u16 keys, chars, ticks, focus, blur, sizes, mice;
    u16 last;                   /* last key or character */
    i16 mx, my;
    i16 lines;                  /* of TUI_EV_SCROLL, together */
    u16 cmd;                    /* last command run */
    TuiArg arg;
    char str[40];
    u8 destroyed;
    u8 idle;                    /* slices of idle work left */
    u8 state;                   /* what cmd_state says of edit.* */
    char line[80];              /* row 0 can be typed into */
    u8 len;
    u8 takes;                   /* what it does with TUI_EV_TAG: TUI_TAG_* */
    int x0, x1;                 /* columns to be painted the last time */
} Pane;

static void pane_paint(TuiWin *w)
{
    Pane *p = (Pane *)tui_win_data(w);
    int y, y1, width = tui_win_width(w);
    ScrAttr a = tui_attr(TR_TEXT);

    p->paints++;
    tw_dirty_cols(w, &p->x0, &p->x1);
    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        p->rows++;
        if (y == 0 && p->len) {
            tw_putn(w, 0, 0, (const u8 *)p->line, p->len, a);
            tw_fill(w, p->len, 0, width - p->len, 1, ' ', a);
            continue;
        }
        tw_fill(w, 0, y, width, 1, (u8)p->fill, a);
        tw_put(w, 0, y, (u8)('0' + y % 10), a);
    }
}

static int pane_event(TuiWin *w, const TuiEvent *ev)
{
    Pane *p = (Pane *)tui_win_data(w);

    switch (ev->type) {
    case TUI_EV_KEY:
        p->keys++;
        p->last = ev->key;
        break;
    case TUI_EV_CHAR:
        p->chars++;
        p->last = ev->key;
        if (p->len < sizeof p->line - 1) {
            p->line[p->len++] = (char)ev->key;
            tui_win_invalidate(w, 0, 0, 0, 1);
            tui_win_cursor(w, p->len, 0, 1);
        }
        break;
    case TUI_EV_TAG:
        tui_tag_did = p->takes;
        if (p->takes == TUI_TAG_IN && p->len < sizeof p->line - 10) {
            strcpy(p->line + p->len, tui_tag);
            p->len = (u8)strlen(p->line);
            tui_win_cursor(w, p->len, 0, 1);
        }
        return 1;
    case TUI_EV_MOUSE:
        p->mice++;
        p->mx = ev->x;
        p->my = ev->y;
        break;
    case TUI_EV_SCROLL:
        p->lines = (i16)(p->lines + (i16)ev->key);
        p->mx = ev->x;
        p->my = ev->y;
        break;
    case TUI_EV_TICK:
        p->ticks++;
        break;
    case TUI_EV_FOCUS:
        p->focus++;
        break;
    case TUI_EV_BLUR:
        p->blur++;
        break;
    case TUI_EV_RESIZE:
        p->sizes++;
        break;
    }
    return ev->type == p->eat;
}

static int pane_command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    Pane *p = (Pane *)tui_win_data(w);

    if (cmd < CMD_EDIT_UNDO || cmd > CMD_EDIT_PASTE)
        return GE_UNSUPPORTED;
    p->cmd = cmd;
    p->arg = *arg;
    if (arg->str != NULL)
        gus_strlcpy(p->str, arg->str, sizeof p->str);
    return GE_OK;
}

static u8 pane_state(TuiWin *w, u16 cmd)
{
    if (cmd < CMD_EDIT_UNDO || cmd > CMD_EDIT_PASTE)
        return TUI_CS_UNKNOWN;
    return ((Pane *)tui_win_data(w))->state;
}

static int pane_can_close(TuiWin *w)
{
    return !((Pane *)tui_win_data(w))->refuse;
}

static void pane_destroy(TuiWin *w)
{
    ((Pane *)tui_win_data(w))->destroyed++;
}

static int pane_idle(TuiWin *w)
{
    Pane *p = (Pane *)tui_win_data(w);

    if (p->idle == 0)
        return 0;
    p->idle--;
    return p->idle > 0;
}

static const TuiWinClass pane_class = {
    "pane", KC_EDIT, MENU_DEMO, pane_paint, pane_event, pane_command,
    pane_state, pane_can_close, pane_destroy, pane_idle
};

static Pane panes[12];

/* Opens pane i filled with the letter 'a' + i. */
static TuiWin *tk_pane(int i, int x, int y, int w, int h, u16 flags)
{
    char title[16];

    memset(&panes[i], 0, sizeof panes[i]);
    panes[i].fill = (char)('a' + i);
    panes[i].state = TUI_CS_ENABLED;
    gus_fmt(title, sizeof title, "PANE%d", i);
    return tui_win_open(&pane_class, title, x, y, w, h,
                        (u16)(flags | TW_TICK), &panes[i]);
}

#endif
