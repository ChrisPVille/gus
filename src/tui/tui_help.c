/* tui_help.c -- the help viewer (TK-10).
 *
 * One window shows help beside the user's documents and is used again for
 * every topic. While a menu or dialog is open, help comes in a popup window
 * with a loop of its own instead, which must be closed first.
 *
 * The topic lies in one gusmem block; a second one holds, for every line on
 * the screen, where it starts in the text and how many links begin before
 * it. Lines are made anew when the width changes.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define HISTORY 16
#define LINES_MAX 4000          /* of a topic when wrapped */
#define BAR 1                   /* rows above the text */
#define IN_LINK 0x8000          /* in Line.link: starts inside a link */
#define NO_LINK 0xFFFF

typedef struct Line {
    u16 at;
    u16 link;
} Line;

typedef struct Place {          /* where the user has been */
    char topic[HLP_NAME];
    u16 top, sel;
} Place;

typedef struct Help {
    TuiWin *win;
    TuiModal *modal;            /* of the popup, NULL for the window */
    MemH text, lines;
    u16 len;                    /* bytes of text */
    u16 start;                  /* of the body, after the title */
    u16 nlines, nlinks;
    Place here;                 /* sel: link chosen or NO_LINK */
    MemH told;                  /* linear mode: this text, */
    u16 told_top;               /* from here on, was told */
    u8 nback;
    Place back[HISTORY];
} Help;

static Help *viewer;            /* the window, NULL if not open */
static const char *context;     /* set by tui_help_context */

/* ================= lines ================= */

/* The shown text of the link that begins at `at`. */
static u16 skip_name(const u8 *t, u16 at, u16 len)
{
    while (at < len && t[at] != HLP_SHOWN)
        at++;
    return (u16)(at + 1);
}

/* Finds the end of the line that starts at `at`: up to `width` cells of a
 * paragraph, or all of a line shown as it is. *link is the state at the
 * start and becomes that of the next line, whose place is returned. */
static u16 break_line(const u8 *t, u16 at, u16 len, int width, u16 *link)
{
    int asis = t[at] == ' ' && (at == 0 || t[at - 1] == '\n');
    int x = 0;
    u16 space = 0, space_link = 0, l = *link;

    while (at < len && t[at] != '\n') {
        if (t[at] == HLP_LINK) {
            l = (u16)(((l & ~IN_LINK) + 1) | IN_LINK);
            at = skip_name(t, at, len);
            continue;
        }
        if (t[at] == HLP_ENDLINK) {
            l &= (u16)~IN_LINK;
            at++;
            continue;
        }
        if (t[at] == ' ' && !asis) {
            space = at;
            space_link = l;
        }
        if (x == width && !asis) {
            if (space == 0) {   /* a word longer than the line */
                *link = l;
                return at;
            }
            *link = space_link;
            while (space < len && t[space] == ' ')
                space++;
            return (u16)(space < len && t[space] == '\n' ? space + 1 :
                         space);
        }
        x++;
        at++;
    }
    *link = l;
    return (u16)(at + 1);       /* after the '\n' */
}

/* Puts the lines into a[], or only counts them if a is NULL. */
static u16 make_lines(Help *h, const u8 *t, Line *a, int width)
{
    u16 at = h->start, link = 0, n = 0;

    while (at < h->len && n < LINES_MAX) {
        if (a != NULL) {
            a[n].at = at;
            a[n].link = link;
        }
        n++;
        at = break_line(t, at, h->len, width, &link);
    }
    h->nlinks = (u16)(link & ~IN_LINK);
    return n;
}

static int text_width(const Help *h)
{
    return GUS_MAX(tui_win_width(h->win) - 2, 8);
}

static int text_height(const Help *h)
{
    return GUS_MAX(tui_win_height(h->win) - BAR, 1);
}

static u16 last_top(const Help *h)
{
    int n = h->nlines - text_height(h);

    return (u16)GUS_MAX(n, 0);
}

static void show_bar(Help *h)
{
    tui_win_vscroll(h->win, h->here.top, last_top(h));
}

/* Wraps the text to the window. Without memory no text is shown. */
static int layout(Help *h)
{
    const u8 *t = (const u8 *)mem_lock(h->text);
    int width = text_width(h);
    u16 n = make_lines(h, t, NULL, width);

    mem_free(h->lines);
    h->nlines = 0;
    h->lines = mem_alloc((u16)(GUS_MAX(n, 1) * sizeof(Line)));
    if (h->lines != 0) {
        h->nlines = make_lines(h, t, (Line *)mem_lock(h->lines), width);
        mem_unlock(h->lines);
    } else {
        h->nlinks = 0;
    }
    mem_unlock(h->text);
    h->here.top = (u16)GUS_MIN(h->here.top, last_top(h));
    if (h->here.sel != NO_LINK && h->here.sel >= h->nlinks)
        h->here.sel = NO_LINK;
    show_bar(h);
    tui_win_invalidate(h->win, 0, 0, 0, 0);
    return h->lines != 0 ? GE_OK : GE_NOMEM;
}

/* ================= painting ================= */

/* Paints the text line at row y of the window. t and a are the text and
 * the lines. */
static void paint_line(const Help *h, const u8 *t, const Line *a, u16 i,
                       int y)
{
    ScrAttr plain = tui_attr(TR_HELP), use;
    int x = 1, n, width = tui_win_width(h->win);
    u16 at = a[i].at, link = a[i].link, no;
    u16 end = (u16)(i + 1 < h->nlines ? a[i + 1].at : h->len);

    tw_put(h->win, 0, y, ' ', plain);
    while (at < end && t[at] != '\n') {
        if (t[at] == HLP_LINK) {
            link = (u16)(((link & ~IN_LINK) + 1) | IN_LINK);
            at = skip_name(t, at, end);
            continue;
        }
        if (t[at] == HLP_ENDLINK) {
            link &= (u16)~IN_LINK;
            at++;
            continue;
        }
        for (n = 1; at + n < end && t[at + n] >= ' '; n++)
            ;
        no = (u16)((link & ~IN_LINK) - 1);
        use = !(link & IN_LINK) ? plain :
            tui_attr(no == h->here.sel ? TR_HELP_LINK_SEL : TR_HELP_LINK);
        tw_putn(h->win, x, y, t + at, n, use);
        x += n;
        at = (u16)(at + n);
    }
    if (x < width)
        tw_fill(h->win, x, y, width - x, 1, ' ', plain);
}

static void help_paint(TuiWin *w)
{
    const Help *h = (const Help *)tui_win_data(w);
    ScrAttr a = tui_attr(TR_MENUBAR);
    const u8 *t = NULL;
    const Line *lines = NULL;
    int y, y1, x, width = tui_win_width(w);
    u16 i;

    if (h->nlines > 0) {
        t = (const u8 *)mem_lock(h->text);
        lines = (const Line *)mem_lock(h->lines);
    }
    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        i = (u16)(h->here.top + y - BAR);
        if (y < BAR) {
            tw_put(w, 0, y, ' ', a);
            x = 1 + tui_label_draw(w, 1, y, tui_str(STR_HELP_BAR), a,
                                   tui_attr(TR_MENUBAR_HOT));
            if (x < width)
                tw_fill(w, x, y, width - x, 1, ' ', a);
        } else if (i < h->nlines) {
            paint_line(h, t, lines, i, y);
        } else {
            tw_fill(w, 0, y, width, 1, ' ', tui_attr(TR_HELP));
        }
    }
    if (h->nlines > 0) {
        mem_unlock(h->lines);
        mem_unlock(h->text);
    }
}

/* ================= links ================= */

/* Line on which a link starts. */
static u16 link_line(const Help *h, u16 link)
{
    const Line *a = (const Line *)mem_lock(h->lines);
    u16 lo = 0, hi = h->nlines, mid;

    /* The last line with no more than `link` links before it. */
    while (hi - lo > 1) {
        mid = (u16)((lo + hi) >> 1);
        if ((a[mid].link & ~IN_LINK) <= link)
            lo = mid;
        else
            hi = mid;
    }
    mem_unlock(h->lines);
    return lo;
}

static void damage_link(Help *h, u16 link)
{
    int y;

    if (link == NO_LINK)
        return;
    y = (int)link_line(h, link) - h->here.top;
    /* A link may go on in the next line. */
    if (y >= -1 && y < text_height(h))
        tui_win_invalidate(h->win, 0, BAR + GUS_MAX(y, 0), 0, 2);
}

static void scroll_to(Help *h, int top)
{
    int old = h->here.top;

    top = GUS_MAX(0, GUS_MIN(top, (int)last_top(h)));
    if (top == old)
        return;
    h->here.top = (u16)top;
    tui_win_scroll(h->win, BAR, BAR + text_height(h), top - old);
    show_bar(h);
}

/* Where the terminal cannot hide the cursor it stands on the link. */
static void put_cursor(Help *h)
{
    int y = 0;

    if (h->here.sel != NO_LINK)
        y = BAR + link_line(h, h->here.sel) - h->here.top;
    if (y < 0 || y >= tui_win_height(h->win))
        y = 0;
    tui_win_cursor(h->win, 0, y, !scr_caps()->hide_cursor);
}

/* Chooses a link and scrolls to where it can be seen. */
static void choose(Help *h, u16 link)
{
    int line = link_line(h, link), height = text_height(h);

    damage_link(h, h->here.sel);
    h->here.sel = link;
    if (line < h->here.top)
        scroll_to(h, line);
    else if (line >= h->here.top + height)
        scroll_to(h, line - height + 1);
    damage_link(h, link);
}

/* Tab: the next link in steps of d, around the end. */
static void next_link(Help *h, int d)
{
    u16 s = h->here.sel;

    if (h->nlinks == 0)
        return;
    if (s == NO_LINK)
        s = (u16)(d > 0 ? 0 : h->nlinks - 1);
    else if (d > 0)
        s = (u16)(s + 1 < h->nlinks ? s + 1 : 0);
    else
        s = (u16)(s ? s - 1 : h->nlinks - 1);
    choose(h, s);
}

/* Up and Down: the next link if it can be seen, else one line. */
static void step(Help *h, int d)
{
    int top = h->here.top, bottom = top + text_height(h), i, line;

    i = h->here.sel == NO_LINK ? (d > 0 ? -1 : (int)h->nlinks) :
        (int)h->here.sel;
    for (i += d; i >= 0 && i < (int)h->nlinks; i += d) {
        line = link_line(h, (u16)i);
        if (line >= top && line < bottom) {
            choose(h, (u16)i);
            return;
        }
        if (d > 0 ? line >= bottom : line < top)
            break;
    }
    scroll_to(h, top + d);
}

/* ================= topics ================= */

int tui_help_has(const char *topic)
{
    OsFile f = tui_hlp_open();
    u32 at;
    u16 len;
    int r;

    if (f < 0)
        return 0;
    r = tui_hlp_find(f, topic, &at, &len);
    os_close(f);
    return r == GE_OK;
}

/* Reads a topic into a new block. */
static int load(const char *name, MemH *m, u16 *len)
{
    OsFile f = tui_hlp_open();
    u32 at;
    int r;

    if (f < 0)
        return f;
    r = tui_hlp_find(f, name, &at, len);
    if (r == GE_OK && *len == 0)
        r = GE_FORMAT;
    if (r == GE_OK && (*m = mem_alloc(*len)) == 0)
        r = GE_NOMEM;
    if (r == GE_OK) {
        if (os_seek(f, (i32)at, OS_SEEK_SET) != (i32)at ||
            os_read(f, mem_lock(*m), *len) != (i16)*len)
            r = GE_IO;
        mem_unlock(*m);
        if (r != GE_OK)
            mem_free(*m);
    }
    os_close(f);
    return r;
}

/* Puts the topic loaded into the window. */
static int present(Help *h)
{
    char title[TW_TITLE_MAX], head[TW_TITLE_MAX];
    const u8 *t = (const u8 *)mem_lock(h->text);
    u16 n;

    n = (u16)GUS_MIN(h->start - 1, TW_TITLE_MAX - 1);
    memcpy(head, t, n);
    head[n] = 0;
    mem_unlock(h->text);
    gus_fmt(title, sizeof title, tui_str(STR_HELP_TITLE), head);
    tui_win_set_title(h->win, title);
    return layout(h);
}

/* Changes to a topic; an unknown one leads to the contents. The caller has
 * kept the old place if it wants it. */
static int show(Help *h, const char *name)
{
    const u8 *t;
    MemH m = 0;
    u16 len = 0, n;
    int r = load(name, &m, &len);

    if (r == GE_NOTFOUND && name != NULL) {
        name = NULL;
        r = load(NULL, &m, &len);
    }
    if (r != GE_OK)
        return r;
    mem_free(h->text);
    h->text = m;
    h->len = len;
    t = (const u8 *)mem_lock(m);
    for (n = 0; n < len - 1 && t[n] != '\n'; n++)
        ;
    mem_unlock(m);
    h->start = (u16)(n + 1);
    gus_strlcpy(h->here.topic, name != NULL ? name : "contents", HLP_NAME);
    h->here.top = 0;
    h->here.sel = NO_LINK;
    return h->win != NULL ? present(h) : GE_OK;
}

/* Goes to another topic and remembers this one. */
static void visit(Help *h, const char *name)
{
    Place old = h->here;
    int r;

    if (strcmp(name, old.topic) == 0)
        return;
    r = show(h, name);
    if (r != GE_OK) {
        tui_error(tui_str(STR_CANNOT_HELP), r);
        return;
    }
    if (h->nback == HISTORY) {
        memmove(h->back, h->back + 1, (HISTORY - 1) * sizeof(Place));
        h->nback--;
    }
    h->back[h->nback++] = old;
}

static void go_back(Help *h)
{
    Place p;

    if (h->nback == 0) {
        scr_bell();
        return;
    }
    p = h->back[--h->nback];
    if (show(h, p.topic) != GE_OK)
        return;
    h->here.sel = p.sel;
    h->here.top = 0;
    scroll_to(h, p.top);
    tui_win_invalidate(h->win, 0, 0, 0, 0);
}

/* Goes where the chosen link leads. */
static void follow(Help *h)
{
    char name[HLP_NAME];
    const u8 *t;
    u16 at, n = 0, left = h->here.sel;

    if (left == NO_LINK)
        return;
    t = (const u8 *)mem_lock(h->text);
    for (at = h->start; at < h->len; at++)
        if (t[at] == HLP_LINK && left-- == 0)
            break;
    for (at++; at < h->len && t[at] != HLP_SHOWN && n < HLP_NAME - 1; at++)
        name[n++] = (char)t[at];
    name[n] = 0;
    mem_unlock(h->text);
    visit(h, name);
}

/* ================= input ================= */

static void close_help(Help *h)
{
    if (h->modal != NULL)
        h->modal->done = 1;
    else
        tui_win_close(h->win);
}

/* A letter of the bar. Returns 0 for others. */
static int letter(Help *h, int c)
{
    switch (gus_tolower(c)) {
    case 'c':
        visit(h, "contents");
        return 1;
    case 'i':
        visit(h, "index");
        return 1;
    case 'b':
        go_back(h);
        return 1;
    case 'l':
        close_help(h);
        return 1;
    }
    return 0;
}

/* Moves through the text. Returns 0 if the key means nothing here. */
static int move_key(Help *h, u16 key)
{
    int page = GUS_MAX(text_height(h) - 1, 1);

    switch (key) {
    case SK_TAB:
    case SK_RIGHT:
        next_link(h, 1);
        return 1;
    case SK_SHIFT | SK_TAB:
    case SK_LEFT:
        next_link(h, -1);
        return 1;
    case SK_UP:
        step(h, -1);
        return 1;
    case SK_DOWN:
        step(h, 1);
        return 1;
    case SK_PGUP:
    case '-':
        scroll_to(h, h->here.top - page);
        return 1;
    case SK_PGDN:
    case ' ':
        scroll_to(h, h->here.top + page);
        return 1;
    case SK_HOME:
        scroll_to(h, 0);
        return 1;
    case SK_END:
        scroll_to(h, h->nlines);
        return 1;
    case SK_ENTER:
        follow(h);
        return 1;
    case SK_BKSP:
        go_back(h);
        return 1;
    }
    return 0;
}

/* Hot letter of the word in the bar at a column, 0 if there is none. */
static int bar_letter(int x)
{
    const char *s = tui_str(STR_HELP_BAR);
    int at = 1, from, hot;

    while (*s) {
        for (; *s == ' '; s++)
            at++;
        from = at;
        for (hot = 0; *s && *s != ' '; s++, at++)
            if (*s == '&' && s[1])
                hot = *++s;
        if (x >= from && x < at)
            return hot;
    }
    return 0;
}

/* Link shown at a place in the text, NO_LINK if none. */
static u16 link_at(const Help *h, int x, int y)
{
    const u8 *t;
    const Line *a;
    u16 i = (u16)(h->here.top + y), at, end, link, hit = 0;
    int col = 1;

    if (y < 0 || i >= h->nlines)
        return NO_LINK;
    t = (const u8 *)mem_lock(h->text);
    a = (const Line *)mem_lock(h->lines);
    at = a[i].at;
    link = a[i].link;
    end = (u16)(i + 1 < h->nlines ? a[i + 1].at : h->len);
    while (at < end) {
        if (t[at] == HLP_LINK) {
            link = (u16)(((link & ~IN_LINK) + 1) | IN_LINK);
            at = skip_name(t, at, end);
            continue;
        }
        if (t[at] == HLP_ENDLINK) {
            link &= (u16)~IN_LINK;
        } else if (col++ == x) {
            hit = link;
            break;
        }
        at++;
    }
    mem_unlock(h->lines);
    mem_unlock(h->text);
    return (u16)(hit & IN_LINK ? (hit & ~IN_LINK) - 1 : NO_LINK);
}

static int mouse(Help *h, const TuiEvent *ev)
{
    u16 link;

    if (ev->mouse == SM_WHEEL_UP || ev->mouse == SM_WHEEL_DOWN) {
        scroll_to(h, h->here.top + (ev->mouse == SM_WHEEL_UP ? -3 : 3));
        return 1;
    }
    if (ev->mouse != SM_PRESS || ev->button != 1)
        return 0;
    if (ev->y < BAR) {
        letter(h, bar_letter(ev->x));
        return 1;
    }
    link = link_at(h, ev->x, ev->y - BAR);
    if (link != NO_LINK) {
        choose(h, link);
        follow(h);
    }
    return 1;
}

/* The shown text of a link. */
static void link_name(const Help *h, u16 link, char *buf, u16 size)
{
    const u8 *t = (const u8 *)mem_lock(h->text);
    u16 at, n = 0;

    for (at = h->start; at < h->len; at++)
        if (t[at] == HLP_LINK && link-- == 0)
            break;
    for (at = skip_name(t, at, h->len);
         at < h->len && t[at] != HLP_ENDLINK && n + 1 < size; at++)
        buf[n++] = (char)(t[at] == '\n' ? ' ' : t[at]);
    buf[n] = 0;
    mem_unlock(h->text);
}

/* Linear mode: a page of a new topic, the rows that scrolling brings, and the
 * link that is chosen. */
static void help_line(Help *h, u16 what)
{
    const int height = text_height(h);
    char buf[80];
    int from = 0, to = height, by;

    if (what != TUI_LN_HERE || tui_nlaters)
        return;
    if (h->told == h->text) {
        by = (int)h->here.top - (int)h->told_top;
        if (by > 0 && by < height)
            from = height - by;
        else if (by <= 0 && -by < height)
            to = -by;
    } else if (h->told != 0) {
        tui_sayf(tui_str(STR_LN_WINDOW), h->win->title);
    }
    if (from < to)
        tui_say_rows(h->win, BAR + from, BAR + to);
    h->told = h->text;
    h->told_top = h->here.top;
    if (h->here.sel != NO_LINK) {
        gus_strlcpy(buf, tui_str(STR_LN_LINK), sizeof buf);
        buf[strlen(buf) - 2] = 0;       /* its "%s" */
        link_name(h, h->here.sel, buf + strlen(buf),
                  (u16)(sizeof buf - strlen(buf)));
        tui_line(buf, -1, h->here.sel);
    }
    tui_said();
}

static int help_event(TuiWin *w, const TuiEvent *ev)
{
    Help *h = (Help *)tui_win_data(w);
    u16 gen = tui_win_gen;
    int r = 0;

    if (ev->type == TUI_EV_LINE) {
        help_line(h, ev->key);
        return 0;
    }
    if (ev->type == TUI_EV_KEY && ev->key == SK_ESC) {
        close_help(h);
        return 1;
    }
    if (ev->type == TUI_EV_KEY)
        r = move_key(h, ev->key);
    else if (ev->type == TUI_EV_CHAR)
        r = letter(h, ev->key);
    else if (ev->type == TUI_EV_MOUSE)
        r = mouse(h, ev);
    else if (ev->type == TUI_EV_RESIZE)
        layout(h);
    else
        return 0;
    if (gen == tui_win_gen)     /* else h may be gone */
        put_cursor(h);
    return r;
}

/* The keys that move in documents work here too, whatever the key map. */
static int help_command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    static const u16 moves[][2] = {
        { CMD_EDIT_PAGEUP, SK_PGUP }, { CMD_EDIT_PAGEDOWN, SK_PGDN },
        { CMD_EDIT_UP, SK_UP }, { CMD_EDIT_DOWN, SK_DOWN },
        { CMD_EDIT_TOP, SK_HOME }, { CMD_EDIT_BOTTOM, SK_END }
    };
    u16 i;

    (void)arg;
    for (i = 0; i < GUS_COUNT(moves); i++)
        if (moves[i][0] == cmd) {
            move_key((Help *)tui_win_data(w), moves[i][1]);
            put_cursor((Help *)tui_win_data(w));
            return GE_OK;
        }
    return GE_UNSUPPORTED;
}

static void help_destroy(TuiWin *w)
{
    Help *h = (Help *)tui_win_data(w);

    if (h == viewer)
        viewer = NULL;
    mem_free(h->text);
    mem_free(h->lines);
    mem_pfree(h);
}

static const TuiWinClass help_class = {
    "help", KC_EDIT, 0, help_paint, help_event, help_command, NULL, NULL,
    help_destroy, NULL
};

/* ================= opening ================= */

typedef struct Popup {
    TuiModal m;                 /* must be first */
    Help *h;
} Popup;

/* Keys and mouse of the popup. Everything ends here but the mouse on its
 * own window. */
static int popup_event(TuiModal *m, const ScrEvent *ev)
{
    Help *h = ((Popup *)m)->h;
    u16 key = ev->key, cmd;

    if (ev->type == SCR_EV_MOUSE)
        return ev->mouse == SM_PRESS && tui_win_at(ev->x, ev->y) != h->win;
    if (ev->type != SCR_EV_KEY)
        return 0;
    if (key == SK_ESC) {
        m->done = 1;
        return 1;
    }
    if (key == SK_KP_ENTER)
        key = SK_ENTER;
    if (!tui_win_send(h->win, TUI_EV_KEY, key)) {
        cmd = tui_key_cmd(KC_EDIT, key);
        if (cmd)
            help_command(h->win, cmd, NULL);
        else if (key > ' ' && key < 0x100)
            tui_win_send(h->win, TUI_EV_CHAR, key);
    }
    return 1;
}

/* Opens a window for h, which has its text: over a menu or dialog a popup,
 * else a window like a document's. */
static int open_win(Help *h, int popup)
{
    int w = GUS_MIN(scr_cols() - 4, 72), rows = GUS_MIN(scr_rows() - 4, 20);

    if (popup)
        h->win = tui_win_open(&help_class, "", (scr_cols() - w) / 2,
                              (scr_rows() - rows) / 2, w, rows,
                              TW_POPUP | TW_FRAME | TW_VSCROLL | TW_MOVABLE,
                              h);
    else
        h->win = tui_win_open(&help_class, "", 0, 0, 0, 0, TW_DOC, h);
    if (h->win == NULL)
        return GE_NOMEM;
    put_cursor(h);
    return present(h);
}

/* Shows a topic in a new window; a popup until the user closes it. */
static int open_help(const char *topic, int popup)
{
    Help *h = (Help *)mem_pcalloc(sizeof *h);
    Popup p;
    int r;

    if (h == NULL)
        return GE_NOMEM;
    r = show(h, topic);
    if (r == GE_OK)
        r = open_win(h, popup);
    if (h->win == NULL) {
        mem_free(h->text);
        mem_pfree(h);
        return r;
    }
    if (r == GE_OK && popup) {
        memset(&p, 0, sizeof p);
        p.m.event = popup_event;
        p.h = h;
        h->modal = &p.m;
        tui_modal_run(&p.m);
    }
    if (r != GE_OK || popup)
        tui_win_destroy(h->win);        /* frees h */
    else
        viewer = h;
    return r;
}

void tui_help(const char *topic)
{
    int popup = tui_modal() != NULL, r = GE_OK;

    if (topic == NULL)
        topic = "contents";
    if (viewer != NULL && !popup) {
        tui_win_activate(viewer->win);
        visit(viewer, topic);
        put_cursor(viewer);
    } else {
        r = open_help(topic, popup);
    }
    if (r != GE_OK)
        tui_error(tui_str(STR_CANNOT_HELP), r);
}

const char *tui_help_context(const char *topic)
{
    const char *old = context;

    context = topic;
    return old;
}

void tui_help_here(const char *dflt)
{
    TuiWin *w = tui_win_active();

    if (context != NULL)
        dflt = context;
    else if (dflt == NULL && w != NULL)
        dflt = w->cls->name;
    tui_help(dflt);
}
