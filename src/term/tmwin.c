/* tmwin.c -- Term's window: what the other side sends goes through the
 * terminal (teemu.c) to the screen, keys go to the other side.
 *
 * What pours in is shown at most every TM_SHOW_MS: at 9,600 bits/s a line of
 * text takes less time to come than to paint, and what has scrolled off by
 * then was not worth painting. What comes after a pause is shown at once, and
 * so is the end of it, as soon as nothing more is there.
 *
 * On Unix the line wakes the event loop (os_ser_wakes()); on DOS the loop does
 * not sleep, and Term looks by itself. */
#include "term_int.h"
#include "gusres.h"
#include <string.h>

#define POLL_MS 20              /* while something comes or is typed */
#define REST_MS 150             /* later */
#define LIVELY_MS 3000
#define LOOK_MS 1000            /* for a device that wakes the loop */

Term *tm;

/* ================= painting ================= */

static TuiWin *shown(void)
{
    return tm->full != NULL ? tm->full : tm->win;
}

/* A colour screen shows bold as bright and reverse as such; a terminal
 * without colours gets the rendition itself. */
static ScrAttr attr_of(const ScrCell *c)
{
    u8 color = c->color, mono = c->mono;

    if (tm->emu.inverse)
        mono ^= SCR_REVERSE;
    if (mono & SCR_BOLD)
        color |= 8;
    if (mono & SCR_REVERSE)
        color = (u8)((color & 0x80) | ((color & 7) << 4) |
                     ((color >> 4) & 7));
    return SCR_ATTR(color, mono);
}

static void paint_cells(TuiWin *w, int y, const ScrCell *c, int x0, int x1)
{
    u8 text[TE_COLS];
    int x, k;

    for (x = x0; x < x1; x = k) {
        for (k = x; k < x1 && c[k].mono == c[x].mono &&
             c[k].color == c[x].color; k++)
            text[k - x] = c[k].ch;
        tw_putn(w, x, y, text, k - x, attr_of(c + x));
    }
}

static void paint(TuiWin *w)
{
    const int cols = tm->emu.cols, width = tui_win_width(w);
    const ScrAttr blank = SCR_ATTR(0x07, 0);
    const u16 total = tm->back.total;
    ScrCell *old = NULL;
    int y, y1, x0, x1, row, i;

    if (w != shown())
        return;
    tw_dirty_rows(w, &y, &y1);
    tw_dirty_cols(w, &x0, &x1);
    x1 = GUS_MIN(x1, cols);
    for (; y < y1; y++) {
        row = y + tm->voff - (int)tm->sb;
        if (row >= tm->emu.rows) {
            tw_fill(w, 0, y, width, 1, ' ', blank);
            continue;
        }
        if (row >= 0) {
            paint_cells(w, y, te_emu_row(&tm->emu, row), x0, x1);
        } else {
            i = (int)total + row;
            if (old == NULL)
                old = (ScrCell *)mem_palloc((u16)(cols *
                                                  (int)sizeof(ScrCell)));
            if (old == NULL || i < 0) {
                tw_fill(w, 0, y, cols, 1, ' ', blank);
            } else {
                tm_back_get(&tm->back, (u16)i, old, (u16)cols);
                paint_cells(w, y, old, x0, x1);
            }
        }
        if (width > cols)
            tw_fill(w, cols, y, width - cols, 1, ' ', blank);
    }
    mem_pfree(old);
}

/* The window shows the row of the cursor and, if it can, the last one. */
static int place(int h)
{
    const int rows = tm->emu.rows;
    int v = tm->voff;

    if (h >= rows)
        return 0;
    if (tm->emu.cy < v)
        v = tm->emu.cy;
    if (tm->emu.cy >= v + h)
        v = tm->emu.cy - h + 1;
    return GUS_MIN(v, rows - h);
}

void tm_show(void)
{
    TuiWin *w = shown();
    TeEmu *e = &tm->emu;
    const int h = tui_win_height(w);
    int y, v, top, bot;

    tm->dirty = 0;
    if (e->rang) {
        scr_bell();
        e->rang = 0;
    }
    v = place(h);
    if (tm->sb > 0) {
        tui_win_invalidate(w, 0, 0, 0, 0);
        tm->voff = (u8)v;
        tui_win_cursor(w, 0, 0, 0);
        te_emu_clean(e);
        return;
    }
    if (v != tm->voff) {
        tm->voff = (u8)v;
        tui_win_invalidate(w, 0, 0, 0, 0);
    } else {
        if (e->up > 0) {
            top = GUS_MAX(e->up_top - v, 0);
            bot = GUS_MIN(e->up_bot + 1 - v, h);
            if (top < bot && (int)e->up < bot - top)
                tui_win_scroll(w, top, bot, (int)e->up);
            else if (top < bot)
                tui_win_invalidate(w, 0, top, 0, bot - top);
        }
        for (y = 0; y < e->rows; y++)
            if (e->lo[y] < e->hi[y] && y >= v && y - v < h)
                tui_win_invalidate(w, e->lo[y], y - v, e->hi[y] - e->lo[y],
                                   1);
    }
    te_emu_clean(e);
    tui_win_cursor(w, e->cx, e->cy - v, e->cursor_on);
}

void tm_say(u16 text)
{
    tui_status_msg(tui_str(text));
}

void tm_status(void)
{
    char what[40], buf[100], key[12], more[24];
    u16 n = 0;
    int state = STR_TM_OFFLINE;

    if (tui_win_active() != tm->win)
        return;
    what[0] = more[0] = 0;
    if (tm->online != TM_OFF) {
        if (tm->conn.line[0] != '!') {
            n = gus_fmt(what, 20, "%s ", os_path_base(tm->conn.line));
            tm_conn_text(&tm->conn, what + n, (u16)(sizeof what - n));
            what[18] = 0;
        }
        n = 0;
        if (tm->online != TM_ENDED)
            state = tm->carrier ? STR_TM_ONLINE : STR_TM_NOCARR;
        if (tm->text >= 0)
            n = gus_fmt(more, sizeof more, "  %lu%%",
                        (unsigned long)(tm->text_at / (tm->text_size / 100 +
                                                       1)));
        if (tm->lost > 0)
            gus_fmt(more + n, (u16)(sizeof more - n), tui_str(STR_TM_LOST),
                    (unsigned long)tm->lost);
    }
    gus_fmt(buf, sizeof buf, tui_str(STR_TM_FIELDS), what,
            tui_str((u16)state),
            tm->online != TM_OFF && tm->log >= 0 ? tui_str(STR_TM_LOGGED) : "",
            more);
    tui_status_info(buf);
    if (tm->sb > 0) {
        tui_status_hint(tui_str(STR_TM_BACK_HINT));
        return;
    }
    tui_key_label(CMD_APP_MENU, KC_TERM, key, sizeof key);
    gus_fmt(buf, sizeof buf, tui_str(tm->online == TM_ON ? STR_TM_HINT
                                                         : STR_TM_OFF_HINT),
            key);
    tui_status_hint(buf);
}

/* ================= the line ================= */

static void off(void *ctx, const ScrCell *row, u16 cols)
{
    (void)ctx;
    tm->gone++;
    tm_back_add(&tm->back, row, cols);
    /* Who looks at old lines goes on seeing the same. */
    if (tm->sb > 0)
        tm->sb = (u16)GUS_MIN(tm->sb + 1, tm->back.total);
}

static void reply(void *ctx, const u8 *s, u16 n)
{
    (void)ctx;
    tm_send(s, n);
}

static void print(void *ctx, const u8 *s, u16 n)
{
    (void)ctx;
    tm_print(s, n);
}

static void mark(void)
{
    if (!tm->dirty) {
        tm->dirty = 1;
        tm->dirty_at = tui_clock();
    }
}

void tm_take(const u8 *s, u16 n)
{
    te_emu_feed(&tm->emu, s, n);
    if (tm->log >= 0)
        tm_log_put(s, n);
    mark();
}

static void flush_out(void)
{
    i16 n;

    if (tm->nout == 0)
        return;
    n = os_ser_write(tm->out, tm->nout);
    if (n > 0) {
        tm->nout = (u8)(tm->nout - n);
        memmove(tm->out, tm->out + n, tm->nout);
    }
}

void tm_send(const u8 *s, u16 n)
{
    if (tm->online != TM_ON)
        return;
    flush_out();
    if (n > sizeof tm->out - tm->nout) {
        scr_bell();                     /* the other side does not listen */
        return;
    }
    memcpy(tm->out + tm->nout, s, n);
    tm->nout = (u8)(tm->nout + n);
    flush_out();
}

void tm_disconnect(void)
{
    if (tm->online == TM_OFF)
        return;
    tm_text_end();
    tm_print(NULL, 0);
    os_ser_close();
    mem_pfree(tm->ring);
    tm->ring = NULL;
    tm->online = TM_OFF;
    tm->nout = 0;
    tm_status();
}

static void ended(void)
{
    tm_disconnect();
    tm->online = TM_ENDED;
    if (tm->full != NULL)
        tm_full(0);
    tm_status();
    tm_say(STR_TM_GONE);
}

/* The size of the terminal: a command on this machine is told the one of the
 * window; who sits at the other end of a line takes it for a VT100. */
static int fit(void)
{
    TuiWin *w = shown();
    int cols = 80, rows = 24;

    if (tm->conn.line[0] == '!' && tm->online != TM_OFF) {
        cols = GUS_MIN(GUS_MAX(tui_win_width(w), 20), TE_COLS);
        rows = GUS_MIN(GUS_MAX(tui_win_height(w), 4), TE_ROWS);
    }
    if (cols == tm->emu.cols && rows == tm->emu.rows)
        return GE_OK;
    if (te_emu_size(&tm->emu, cols, rows) != GE_OK)
        return GE_NOMEM;
    os_ser_size(cols, rows);
    tm->voff = 0;
    tm->sb = 0;
    return GE_OK;
}

int tm_connect(const TmConn *c, int ask)
{
    char what[80];
    int r;

    if (tm->online == TM_ON) {
        if (ask && tui_msgboxf(tui_str(STR_TM_TITLE), TUI_MB_YESNO,
                               tui_str(STR_TM_LEAVE), tm->conn.name) != IDYES)
            return GE_CANCEL;
    }
    tm_disconnect();
    tm->online = TM_OFF;
    tm->conn = *c;
    tm->echo = c->echo;
    tm->lost = 0;
    tm->carrier = 1;
    if (c->line[0] == '!') {
        tm->online = TM_ON;
        fit();
        r = os_ser_run(c->line + 1, tm->emu.cols, tm->emu.rows);
    } else {
        if (os_names_83())
            tm->ring = (u8 *)mem_palloc(TM_RING);
        r = os_names_83() && tm->ring == NULL ? GE_NOMEM
            : os_ser_open(c->line, &c->set, tm->ring, TM_RING);
        tm->online = TM_ON;
        fit();
    }
    if (r != GE_OK) {
        mem_pfree(tm->ring);
        tm->ring = NULL;
        tm->online = TM_OFF;
        gus_fmt(what, sizeof what, tui_str(STR_TM_OPEN), c->line[0] == '!' ?
                c->name : c->line);
        tui_error(what, r);
        tm_status();
        return r;
    }
    gus_fmt(what, sizeof what, tui_str(STR_TM_WIN), c->name);
    tui_win_set_title(tm->win, what);
    te_emu_reset(&tm->emu);
    tm->in_at = tui_clock();
    tm->wakes = (u8)os_ser_wakes();
    tm_show();
    tm_status();
    tui_idle_in(0);
    return GE_OK;
}

i16 tm_fetch(void)
{
    u8 buf[TM_SLICE];
    i16 n;

    if (tm->online != TM_ON)
        return 0;
    flush_out();
    n = os_ser_read(buf, sizeof buf);
    if (n > 0)
        tm_take(buf, (u16)n);
    else if (n < 0)
        ended();
    return n;
}

/* The state of the line, once a second. */
static void look(void)
{
    OsSerInfo i;

    if (tm->online != TM_ON)
        return;
    os_ser_info(&i);
    if (i.carrier != tm->carrier || i.lost != tm->lost) {
        tm->carrier = i.carrier;
        tm->lost = i.lost;
        tm_status();
    }
}

int tm_show_due(i16 n, u32 now)
{
    const u8 poured = tm->pours;

    tm->pours = (u8)(n > 0);
    if (!tm->dirty)
        return 0;
    return n == 0 || (n < 16 && !poured) || now - tm->dirty_at >= TM_SHOW_MS;
}

/* Nothing to do for now: when the next look at the line is due. */
static void look_later(u32 now)
{
    if (!tm->wakes)
        tui_idle_in(now - tm->in_at < LIVELY_MS ? POLL_MS : REST_MS);
    else if (tm->nout > 0 || tm->text >= 0)
        tui_idle_in(POLL_MS);
    else if (tm->log_dirty)
        tui_idle_in(REST_MS);
    else if (tm->conn.line[0] != '!')
        tui_idle_in(LOOK_MS);           /* the tick looks at the carrier */
}

static int idle(TuiWin *w)
{
    const u32 now = tui_clock();
    int more = 0, showed = 0;
    i16 n;

    if (w != shown() || tm->online != TM_ON)
        return 0;
    n = tm_fetch();
    if (n < 0)
        return 0;
    if (n > 0)
        tm->in_at = now;
    if (tm_show_due(n, now)) {
        tm_show();
        showed = 1;
    }
    if (n > 0) {
        more = 1;
    } else if (tm->log_dirty && now - tm->in_at > REST_MS) {
        tm_log_flush();
    }
    if (tm->text >= 0)
        more |= tm_text_slice();
    if (more || showed)
        return 1;                       /* what is shown is painted first */
    look_later(now);
    return 0;
}

/* ================= keys and commands ================= */

static void scroll_back(int lines)
{
    const i32 most = (i32)tm->back.total + tm->voff;
    i32 n = (i32)tm->sb + lines;

    n = GUS_MIN(GUS_MAX(n, 0), most);
    if (n == (i32)tm->sb)
        return;
    tm->sb = (u16)n;
    tui_win_invalidate(shown(), 0, 0, 0, 0);
    if (n == 0)
        tm_show();
    else
        tui_win_cursor(shown(), 0, 0, 0);
    tm_status();
}

/* Returns 1 if the key was for looking back. */
static int back_key(u16 key)
{
    const int page = tui_win_height(shown()) - 1;

    switch (key & SK_BASE) {
    case SK_UP:
        scroll_back(1);
        return 1;
    case SK_DOWN:
        scroll_back(-1);
        return 1;
    case SK_PGUP:
    case 'b':
        scroll_back(page);
        return 1;
    case SK_PGDN:
    case ' ':
        scroll_back(-page);
        return 1;
    case SK_HOME:
        scroll_back(30000);
        return 1;
    }
    scroll_back(-30000);
    return 1;
}

static int on_key(u16 key)
{
    u8 s[8];
    int n;

    if (tui_key_cmd(KC_GLOBAL, key) == CMD_APP_MENU) {
        if (tm->full == NULL)
            return 0;
        tm_full(0);
        return 1;
    }
    if (tm->sb > 0)
        return back_key(key);
    if (key == (SK_SHIFT | SK_PGUP)) {
        scroll_back(tui_win_height(shown()) - 1);
        return 1;
    }
    if (tm->online != TM_ON)
        return 0;
    n = te_emu_key(&tm->emu, key, tm->conn.back, s);
    if (n > 0) {
        tm_send(s, (u16)n);
        if (tm->echo) {
            te_emu_feed(&tm->emu, s, (u16)n);
            if (s[0] == 13)
                te_emu_feed(&tm->emu, (const u8 *)"\n", 1);
            tm_show();
        }
        tm->in_at = tui_clock();
        if (!tm->wakes)
            tui_idle_in(POLL_MS);
    }
    return 1;
}

/* Line `no` of all that came, as text; buf has TE_COLS + 1 bytes. */
static int line_text(u32 no, ScrCell *old, char *buf)
{
    const int cols = tm->emu.cols;
    const u32 back = tm->gone - no;     /* above the screen */

    buf[0] = 0;
    if (no >= tm->gone)
        return tui_ln_cells(te_emu_row(&tm->emu, (int)(no - tm->gone)), cols,
                            buf);
    if (back > tm->back.total)
        return 0;
    tm_back_get(&tm->back, (u16)(tm->back.total - back), old, (u16)cols);
    return tui_ln_cells(old, cols, buf);
}

/* Linear mode: what the other side writes goes through, line by line; of a
 * program that draws on the screen the line with the cursor is told. */
static void pass_on(void)
{
    const u32 now = tm->gone + tm->emu.cy;
    ScrCell *old = (ScrCell *)mem_palloc(TE_COLS * sizeof *old);
    char buf[TE_COLS + 1];
    int n;
    u32 no;

    if (old == NULL)
        return;
    if (tm->told != 0 && now > tm->told - 1) {
        no = tm->told - 1;
        (void)line_text(no, old, buf);
        tui_line(buf, -1, no);          /* the rest of it */
        if (now - no > (u32)tm->back.total + tm->emu.cy)
            no = now - tm->back.total - tm->emu.cy;
        while (++no < now) {
            (void)line_text(no, old, buf);
            tui_say(buf);
        }
    }
    n = line_text(now, old, buf);
    for (; n < (int)tm->emu.cx && n < TE_COLS; n++)
        buf[n] = ' ';
    buf[n] = 0;
    tui_line(buf, tm->emu.cx, now);
    tm->told = now + 1;
    mem_pfree(old);
}

static void line(TuiWin *w)
{
    const int h = tui_win_height(w), up = (int)tm->sb - (int)tm->told_sb;

    if (tm->sb == 0 && !tm->dirty)
        pass_on();
    else if (tm->sb == 0)
        ;                               /* when it is shown */
    else if (up > 0)                    /* looking back: what appears */
        tui_say_rows(w, 0, GUS_MIN(up, h));
    else if (up < 0)
        tui_say_rows(w, GUS_MAX(h + up, 0), h);
    tm->told_sb = tm->sb;
    tui_said();
}

static int event(TuiWin *w, const TuiEvent *ev)
{
    switch (ev->type) {
    case TUI_EV_LINE:
        if (ev->key == TUI_LN_HERE)
            line(w);
        break;
    case TUI_EV_KEY:
        return on_key(ev->key);
    case TUI_EV_ESC:
        return tm->online == TM_ON && tm->sb == 0;
    case TUI_EV_FOCUS:
        tm_status();
        break;
    case TUI_EV_BLUR:
        tui_status_info("");
        tui_status_hint("");
        break;
    case TUI_EV_TICK:
        look();
        break;
    case TUI_EV_RESIZE:
        if (w == shown()) {
            fit();
            tui_win_invalidate(w, 0, 0, 0, 0);
            tm_show();
        }
        break;
    }
    return 0;
}

static int command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    static const u8 f10[5] = { 27, '[', '2', '1', '~' };
    static const u8 pf1[3] = { 27, 'O', 'P' };
    TmConn c;

    (void)arg;
    switch (cmd) {
    case CMD_TERM_CONNECT:
        if (tm_choose(&c))
            tm_connect(&c, 1);
        break;
    case CMD_TERM_DISCONNECT:
        tm_disconnect();
        break;
    case CMD_TERM_BREAK:
        os_ser_break();
        break;
    case CMD_TERM_HANGUP:
        tm_hangup();
        break;
    case CMD_TERM_DIAL:
        tm_dial_connection();
        break;
    case CMD_TERM_CAPTURE:
        if (tm->log >= 0)
            tm_log_end();
        else
            tm_log_begin();
        break;
    case CMD_TERM_TEXT:
        if (tm->text >= 0)
            tm_text_end();
        else
            tm_text_begin();
        tui_idle_in(0);
        break;
    case CMD_TERM_SENDFILE:
    case CMD_TERM_RECEIVE:
        tm_xfer(cmd == CMD_TERM_SENDFILE);
        break;
    case CMD_TERM_ECHO:
        tm->echo = (u8)!tm->echo;
        break;
    case CMD_TERM_BACK:
        scroll_back(tui_win_height(w) - 1);
        break;
    case CMD_TERM_FULL:
        return tm_full(1);
    case CMD_TERM_RESET:
        te_emu_reset(&tm->emu);
        tm_show();
        break;
    case CMD_TERM_MENUKEY:
        if (tui_key_cmd(KC_GLOBAL, SK_PF1) == CMD_APP_MENU)
            tm_send(pf1, sizeof pf1);
        else
            tm_send(f10, sizeof f10);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    tm_status();
    return GE_OK;
}

static u8 cmd_state(TuiWin *w, u16 cmd)
{
    const u8 on = (u8)(tm->online == TM_ON ? TUI_CS_ENABLED : 0);
    const u8 line = (u8)(tm->conn.line[0] == '!' ? 0 : on);

    (void)w;
    switch (cmd) {
    case CMD_TERM_CONNECT:
    case CMD_TERM_RESET:
    case CMD_TERM_FULL:
        return TUI_CS_ENABLED;
    case CMD_TERM_BREAK:
    case CMD_TERM_HANGUP:
        return line;
    case CMD_TERM_DIAL:
        return (u8)(tm->conn.phone[0] ? line : 0);
    case CMD_TERM_DISCONNECT:
    case CMD_TERM_SENDFILE:
    case CMD_TERM_RECEIVE:
    case CMD_TERM_MENUKEY:
        return on;
    case CMD_TERM_TEXT:
        return (u8)(on | (tm->text >= 0 ? TUI_CS_CHECKED : 0));
    case CMD_TERM_CAPTURE:
        return (u8)((tm->log >= 0 ? TUI_CS_ENABLED | TUI_CS_CHECKED : on));
    case CMD_TERM_ECHO:
        return (u8)(TUI_CS_ENABLED | (tm->echo ? TUI_CS_CHECKED : 0));
    case CMD_TERM_BACK:
        return (u8)(tm->back.total > 0 ? TUI_CS_ENABLED : 0);
    }
    return TUI_CS_UNKNOWN;
}

/* ================= the window ================= */

static int can_close(TuiWin *w)
{
    (void)w;
    if (tm->online != TM_ON)
        return 1;
    if (tui_msgboxf(tui_str(STR_TM_TITLE), TUI_MB_YESNO,
                    tui_str(STR_TM_LEAVE), tm->conn.name) != IDYES)
        return 0;
    /* At once: who leaves GUS is asked again after every question. */
    tm_disconnect();
    return 1;
}

static void destroy(TuiWin *w)
{
    (void)w;
    if (tm->full != NULL)
        tm_full(0);
    tm_disconnect();
    tm_log_end();
    tm_back_free(&tm->back);
    te_emu_free(&tm->emu);
    mem_pfree(tm);
    tm = NULL;
    tui_status_info("");
    tui_status_hint("");
}

static int full_event(TuiWin *w, const TuiEvent *ev)
{
    return event(w, ev);
}

static void full_destroy(TuiWin *w)
{
    (void)w;
    tm->full = NULL;
}

static const TuiWinClass term_class = {
    "term", KC_TERM, MENU_TERM, paint, event, command, cmd_state, can_close,
    destroy, idle
};

static const TuiWinClass full_class = {
    "term", KC_TERM, MENU_TERM, paint, full_event, NULL, NULL, NULL,
    full_destroy, idle
};

/* All of the screen: a VT100 at the other end of a VT100. The menu key leads
 * back. */
int tm_full(int on)
{
    if (on == (tm->full != NULL))
        return GE_OK;
    if (on) {
        tm->full = tui_win_open(&full_class, "", 0, 0, scr_cols(), scr_rows(),
                                TW_POPUP | TW_TICK, NULL);
        if (tm->full == NULL)
            return GE_NOMEM;
    } else {
        tui_win_close(tm->full);
        tm->full = NULL;
        tui_win_activate(tm->win);
    }
    tm->sb = 0;
    tm->voff = 0;
    fit();
    tui_win_invalidate(shown(), 0, 0, 0, 0);
    tm_show();
    return GE_OK;
}

int tm_show_window(void)
{
    if (tm != NULL) {
        tui_win_activate(tm->win);
        return GE_OK;
    }
    tm = (Term *)mem_pcalloc(sizeof *tm);
    if (tm == NULL)
        return GE_NOMEM;
    tm->log = tm->text = tm->printer = -1;
    tm_back_init(&tm->back);
    tm_conn_default(&tm->conn);
    if (te_emu_init(&tm->emu, 80, 24) != GE_OK) {
        mem_pfree(tm);
        tm = NULL;
        return GE_NOMEM;
    }
    tm->emu.off = off;
    tm->emu.reply = reply;
    tm->emu.print = print;
    tm->win = tui_win_open(&term_class, tui_str(STR_TM_TITLE), 0, 0, 0, 0,
                           (TW_DOC & ~TW_VSCROLL) | TW_ZOOMED | TW_TICK,
                           NULL);
    if (tm->win == NULL) {
        te_emu_free(&tm->emu);
        mem_pfree(tm);
        tm = NULL;
        return GE_NOMEM;
    }
    tm_show();
    tm_status();
    return GE_OK;
}

/* ================= the module ================= */

static int term_open(const char *path)
{
    const int fresh = tm == NULL;
    TmConn c;
    int r = tm_show_window();

    if (r != GE_OK) {
        tui_error(tui_str(STR_TM_CONNECT), r);
        return r;
    }
    if (path == NULL) {
        if (fresh && tm_choose(&c))
            tm_connect(&c, 0);
        return GE_OK;
    }
    r = tm_find(os_path_base(path), &c);
    if (r != GE_OK) {
        tui_msgboxf(tui_str(STR_TM_TITLE), TUI_MB_OK, tui_str(STR_TM_UNKNOWN),
                    os_path_base(path));
        return GE_CANCEL;
    }
    tm_connect(&c, 1);
    return GE_CANCEL;                   /* not a recent document */
}

static int global(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    if (cmd == CMD_TERM_OPEN)
        return app_new("term");
    if (cmd == CMD_TERM_CALL) {
        if (arg != NULL && arg->str != NULL)
            term_dial(arg->str);
        return GE_OK;
    }
    return GE_UNSUPPORTED;
}

static u8 global_state(void *ctx, u16 cmd)
{
    (void)ctx;
    return cmd == CMD_TERM_OPEN || cmd == CMD_TERM_CALL ? TUI_CS_ENABLED
                                                       : TUI_CS_UNKNOWN;
}

static int term_init(void)
{
    return tui_cmd_handler(global, global_state, NULL);
}

const GusModule term_module = {
    "term", "Term", NULL, term_init, term_open, NULL, NULL
};
