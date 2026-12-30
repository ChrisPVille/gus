/* tui_lin.c -- linear mode (TK-15): what the user must know, as lines of text
 * that are added below each other and never painted over.
 *
 * One window at a time exists for the user: the one that has the keys. After
 * each update of the (virtual) screen it is asked with TUI_EV_LINE for the line
 * the user is on. If that is another line than before it is written below; if
 * it is the same one, changed, only what differs is sent, with backspaces, so
 * that a screen reader speaks what was typed and not the line again. The
 * cursor always ends where the user is. Windows that do not answer are read
 * off the virtual screen: the row of the cursor, or what is highlighted.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "scr_int.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define LINE 80                 /* with the NUL */

typedef struct Lin {
    TuiWin *win;                /* the one told of last, */
    u8 bar;                     /* or the menu bar */
    u8 on;                      /* text[] is on the last line, */
    u8 len, col;                /* so long, the cursor there */
    u8 answered;                /* tui_line() was called */
    u8 keep;                    /* it must not write now */
    u32 id;
    i16 row;                    /* read off the screen: this row; -1 */
    u32 fresh;                  /* numbers of lines read off the screen */
    char text[LINE];
} Lin;

u8 tui_linear;
static Lin *lin;

static int have(void)
{
    if (lin == NULL)
        lin = (Lin *)mem_pcalloc(sizeof *lin);
    return lin != NULL;
}

void tui_lin_end(void)
{
    mem_pfree(lin);
    lin = NULL;
}

/* ================= writing ================= */

static int width(void)
{
    return GUS_MIN(scr_cols(), LINE) - 1;
}

/* Leaves the line the user is on, which stays as it is. */
static void leave_line(void)
{
    if (lin->on && lin->len > 0)
        scr_lin_newline();
    lin->on = 0;
    lin->len = lin->col = 0;
}

void tui_say(const char *text)
{
    const char *next;
    int n;

    if (!tui_linear || !have() || *text == 0)
        return;
    leave_line();
    for (; text != NULL; text = next) {
        n = tui_wrap(text, width(), &next);
        scr_lin_text(text, n);
        scr_lin_newline();
    }
}

void tui_sayf(const char *fmt, ...)
{
    char buf[200];
    va_list ap;

    va_start(ap, fmt);
    gus_vfmt(buf, sizeof buf, fmt, ap);
    va_end(ap);
    tui_say(buf);
}

/* Puts the cursor before character `to` of the line. */
static void go(int to)
{
    if (to < lin->col)
        scr_lin_back(lin->col - to);
    else if (to > lin->col)
        scr_lin_text(lin->text + lin->col, to - lin->col);
    lin->col = (u8)to;
}

/* Makes the line on the screen this one: writes from where they differ. */
static void change(const char *s, int n)
{
    static const char blanks[] = "                    ";
    int i = 0, k, old = lin->len;

    while (i < n && i < old && s[i] == lin->text[i])
        i++;
    if (i < n || i < old)
        go(i);
    memcpy(lin->text, s, n);
    lin->text[n] = 0;
    lin->len = (u8)n;
    if (i < n) {
        scr_lin_text(s + i, n - i);
        lin->col = (u8)n;
    }
    for (i = GUS_MAX(old - n, 0); i > 0; i -= k) {
        k = GUS_MIN(i, (int)sizeof blanks - 1);
        scr_lin_text(blanks, k);
        lin->col = (u8)(lin->col + k);
    }
    if (lin->col > n) {
        scr_lin_back(lin->col - n);
        lin->col = (u8)n;
    }
}

void tui_line(const char *text, int cursor, u32 id)
{
    int n, from = 0;

    if (!have())
        return;
    lin->answered = 1;
    n = (int)strlen(text);
    /* Of a longer line, the part with the cursor. */
    if (cursor > width() - 1)
        from = (cursor - width() / 2) / 20 * 20;
    text += from;
    n = GUS_MIN(n - from, width());
    if (!lin->on || id != lin->id) {
        leave_line();
        if (n == 0)
            return;
        lin->on = 1;
        lin->id = id;
    }
    change(text, n);
    go(cursor < 0 ? n : GUS_MIN(cursor - from, n));
}

/* ================= reading off the screen ================= */

static char plain(u8 c)
{
    if (c >= SG_HLINE && c <= SG_DLRCORNER)
        return ' ';
    return (char)(c < 32 ? scr_sg_ascii[c] : c);
}

/* Copies cells x0 to x1 - 1 of a row without the blanks at its end. */
static int row_text(int y, int x0, int x1, char *buf)
{
    int n = 0, last = 0;

    for (; x0 < x1 && n < LINE - 1; x0++) {
        buf[n] = plain(scr_cell(x0, y)->ch);
        if (buf[n++] != ' ')
            last = n;
    }
    buf[last] = 0;
    return last;
}

/* Takes out what only lines up columns: more than two blanks in a row. */
static void squeeze(char *s)
{
    char *to = s;
    int blanks = 2;

    for (; *s; s++) {
        blanks = *s == ' ' ? blanks + 1 : 0;
        if (blanks <= 2)
            *to++ = *s;
    }
    *to = 0;
}

static int chosen(const ScrCell *c)
{
    static const u8 roles[] = { TR_LIST_SEL, TR_TEXT_SEL, TR_BUTTON_FOCUS };
    ScrAttr a;
    u16 i;

    for (i = 0; i < GUS_COUNT(roles); i++) {
        a = tui_attr(roles[i]);
        if (c->color == SCR_ATTR_COLOR(a) && c->mono == SCR_ATTR_MONO(a))
            return 1;
    }
    return 0;
}

/* What is highlighted in w, without a cursor. */
static void read_chosen(const TuiWin *w)
{
    char buf[LINE];
    ScrRect r;
    int x, y, x1;

    if (!tui_rect_cut(&r, &w->client, &w->vis))
        return;
    for (y = r.y0; y < r.y1; y++)
        for (x = r.x0; x < r.x1; x++) {
            if (!chosen(scr_cell(x, y)))
                continue;
            for (x1 = x; x1 < r.x1 && chosen(scr_cell(x1, y)); x1++)
                ;
            row_text(y, x, x1, buf);
            squeeze(buf);
            if (lin->on && strcmp(buf, lin->text) == 0 && lin->row == y)
                return;
            lin->row = (i16)y;
            tui_line(buf, -1, ++lin->fresh | 0x80000000UL);
            return;
        }
}

/* 1 if b can have come from a by typing something: then it is the same line,
 * else the window has scrolled or the cursor gone on. */
static int typed(const char *a, const char *b)
{
    int n = (int)strlen(a), m = (int)strlen(b), i = 0, k = 0;

    while (i < n && i < m && a[i] == b[i])
        i++;
    while (k < n - i && k < m - i && a[n - 1 - k] == b[m - 1 - k])
        k++;
    return i + k + 2 >= GUS_MIN(n, m);
}

/* The row with the cursor, between the lines that divide a window. */
static void read_cursor(const TuiWin *w, int x, int y)
{
    char buf[LINE];
    int x0 = x, x1 = x, n, blank = 0;

    while (x0 > w->client.x0 && x0 > 0 && scr_cell(x0 - 1, y)->ch != SG_VLINE)
        x0--;
    while (x1 < w->client.x1 && x1 < scr_cols() &&
           scr_cell(x1, y)->ch != SG_VLINE)
        x1++;
    n = row_text(y, x0, x1, buf);
    x -= x0;
    for (; n < x && n < LINE - 1; n++)
        buf[n] = ' ';
    buf[n] = 0;
    while (blank < x && buf[blank] == ' ')
        blank++;
    if (!lin->on || lin->row != y || !typed(lin->text, buf + blank))
        lin->fresh++;
    lin->row = (i16)y;
    tui_line(buf + blank, x - blank, lin->fresh | 0x80000000UL);
}

static void read_line(const TuiWin *w)
{
    const int x = w->client.x0 + w->cx, y = w->client.y0 + w->cy;

    if (tui_nlaters)
        return;                 /* it is not painted yet */
    if (w->cshape && x >= w->vis.x0 && x < w->vis.x1 && y >= w->vis.y0 &&
        y < w->vis.y1)
        read_cursor(w, x, y);
    else
        read_chosen(w);
}

void tui_say_rows(const TuiWin *w, int y0, int y1)
{
    char buf[LINE];
    ScrRect r;
    int y;

    if (!have() || !tui_rect_cut(&r, &w->client, &w->vis))
        return;
    y1 = GUS_MIN(y1 + w->client.y0, r.y1);
    for (y = GUS_MAX(y0 + w->client.y0, r.y0); y < y1; y++) {
        row_text(y, r.x0, r.x1, buf);
        squeeze(buf);
        tui_say(buf);
    }
}

/* ================= telling ================= */

/* Asks w for something. Returns 1 if it said it. */
static int ask(TuiWin *w, u16 what)
{
    lin->answered = 0;
    if (w == NULL)
        return tui_menu_line(what);
    tui_win_send(w, TUI_EV_LINE, what);
    return lin->answered;
}

void tui_said(void)
{
    if (lin != NULL)
        lin->answered = 1;
}

static void say_title(const TuiWin *w)
{
    if (w->title[0])
        tui_sayf(tui_str(w->flags & TW_POPUP ? STR_LN_DIALOG : STR_LN_WINDOW),
                 w->title);
}

void tui_lin_update(void)
{
    const int bar = tui_menu_line(TUI_LN_NONE);
    TuiWin *w = bar ? NULL : tui_win_keys();

    if (!have() || (w == NULL && !bar))
        return;
    if (bar != lin->bar || w != lin->win ||
        (w != NULL && !(w->flags & TWI_SAID))) {
        leave_line();
        lin->bar = (u8)bar;
        lin->win = w;
        lin->row = -1;
        if (w != NULL)
            say_title(w);
        if (w == NULL || !(w->flags & TWI_SAID))
            ask(w, TUI_LN_OPEN);
        if (w != NULL)
            w->flags |= TWI_SAID;
    }
    if (!ask(w, TUI_LN_HERE) && w != NULL)
        read_line(w);
}

/* ---- the commands ---- */

void tui_lin_where(void)
{
    TuiWin *w = tui_menu_line(TUI_LN_NONE) ? NULL : tui_win_keys();
    char buf[LINE];

    if (!have())
        return;
    leave_line();
    if (w != NULL)
        say_title(w);
    row_text(scr_rows() - 1, 0, scr_cols(), buf);
    squeeze(buf);
    tui_say(buf);
    tui_stale = 1;              /* and the line is written again */
}

void tui_lin_read(void)
{
    TuiWin *w = tui_menu_line(TUI_LN_NONE) ? NULL : tui_win_keys();

    if (!have())
        return;
    leave_line();
    if (w != NULL)
        say_title(w);
    if (!ask(w, TUI_LN_ALL) && w != NULL)
        tui_say_rows(w, 0, 0x4000);
    leave_line();
    tui_stale = 1;
}

int tui_lin_key(u16 key)
{
    static u8 again;            /* the key before was app.where, too */
    const u16 cmd = key >= ' ' && key <= 0xFF ? 0
        : tui_key_cmd(KC_GLOBAL, key);

    if (cmd != CMD_APP_WHERE && cmd != CMD_APP_READ) {
        again = 0;
        return 0;
    }
    if (cmd == CMD_APP_READ || again)
        tui_lin_read();
    else
        tui_lin_where();
    again = (u8)!again;
    return 1;
}
