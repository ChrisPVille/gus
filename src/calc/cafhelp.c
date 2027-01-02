/* cafhelp.c -- the helper under the entry line while a formula is typed: the
 * functions, names and sheets that begin with the word at the cursor, or the
 * arguments of the function whose parentheses the cursor is in.
 *
 * The texts are the strings STR_FN_* of src/res/func.grc, one for each function
 * in the order of the alphabet: "NAME(first, [second])", what it does, a line for
 * each argument. Nothing is done for a key but to note that the text has changed
 * (caline.c); the work is for idle time, after the first pause in a formula
 * (CA_FHELP_MS) or the key, and the window is painted only if it
 * shows something else. What it holds is in a block of its own while it is open.
 *
 * The list opens at a moment that depends on time, so it takes nothing by itself: no
 * item is chosen until Down or a click, and until then Enter enters the formula as it
 * was typed. Only Tab, which asks for it, takes the first one. */
#include "ca_ui.h"
#include "gusres.h"

#define FIRST STR_FN_ABS
#define FUNCS (STR_FN_YEARFRAC - STR_FN_ABS + 1)
#define ROWS 6                  /* of the list */
#define WIDE 74                 /* the longest line of func.grc is shorter */
#define ITEMS 64
#define DEEP 16                 /* parentheses in each other */
#define NONE 255                /* no item is chosen */

/* Items of the list: a function, or one of these and its number. */
#define IS_NAME 0x4000
#define IS_SHEET 0x2000

typedef struct Place {
    u16 from;                   /* the word at the cursor begins here */
    u8 word;                    /* its length, 0: there is none */
    u8 arg;                     /* of the function, from 0 */
    int fn;                     /* around the cursor, or -1 */
} Place;

typedef struct CaFHelp {
    TuiWin *win;
    CaWin *w;
    u8 n;                       /* items, 0: it shows arguments */
    u8 sel;                     /* the item that is chosen, or NONE */
    u8 top, rows;
    u8 fn, arg;
    u16 m0, m1;                 /* the argument in line 0 */
    u16 from, word;
    u16 item[ITEMS];
    char line[ROWS + 1][WIDE + 1];
} CaFHelp;

/* ================= the texts ================= */

/* Line k of the text of function i, cut to WIDE characters. */
static char *line_of(int i, int k, char *to)
{
    const char *s = tui_str((u16)(FIRST + i));
    u16 n = 0;

    for (; k > 0 && *s; s++)
        k -= *s == '\n';
    while (s[n] && s[n] != '\n' && n < WIDE) {
        to[n] = s[n];
        n++;
    }
    to[n] = 0;
    return to;
}

/* < 0 if the name of function i comes before the word, 0 if it begins with it;
 * with all: if it is the word. */
static int compare(int i, const char *word, u16 n, int all)
{
    const char *s = tui_str((u16)(FIRST + i));
    u16 k;
    int c;

    for (k = 0; k < n; k++) {
        c = (u8)s[k] - gus_toupper((u8)word[k]);
        if (c)
            return s[k] == '(' ? -1 : c;
    }
    return all && s[n] != '(';
}

/* The first function that does not come before the word. */
static int search(const char *word, u16 n)
{
    int lo = 0, hi = FUNCS, mid;

    while (lo < hi) {
        mid = (lo + hi) >> 1;
        if (compare(mid, word, n, 0) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

/* A name may begin after one of =+- * /^&<>(,; or a space. */
static int after_sign(int c)
{
    return (c >= '(' && c <= '/' && c != ')' && c != '.') ||
           (c >= ';' && c <= '>') || c == '^' || c == '&' || c == ' ';
}

/* Line 0, marked with #LITE! if the function is not in this edition. */
static void head_of(int i, char *to)
{
    const u16 n = (u16)(strchr(line_of(i, 0, to), '(') - to);
    const u16 k = (u16)strlen(to);

    if (fm_func_lacks(to, n))
        gus_strlcpy(to + k, tui_str(STR_CA_LITE_MARK), (u16)(WIDE + 1 - k));
}

/* Line 1: what it does, or that this edition has not got it. */
static void does_of(int i, char *to)
{
    char name[WIDE + 1];
    const u16 n = (u16)(strchr(line_of(i, 0, name), '(') - name);

    if (fm_func_lacks(name, n)) {
        name[n] = 0;
        gus_fmt(to, WIDE + 1, tui_str(STR_CA_LITE), name);
    } else {
        (void)line_of(i, 1, to);
    }
}

static int function_of(const char *word, u16 n)
{
    const int i = search(word, n);

    return i < FUNCS && compare(i, word, n, 1) == 0 ? i : -1;
}

/* ================= where the cursor is ================= */

static int in_word(int c)
{
    return gus_isalnum(c) || c == '_' || c == '.';
}

static void find_place(const CaWin *w, Place *p)
{
    u16 at[DEEP], i, from = 0;  /* where the word before '(' begins */
    u8 len[DEEP], arg[DEEP];
    int deep = 0, k, brace = 0;
    char c, quote = 0, last = 0;

    memset(p, 0, sizeof *p);
    p->fn = -1;
    for (i = 0; i < w->cur; i++) {
        c = w->text[i];
        if (quote) {
            quote = (char)(c == quote ? 0 : quote);
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
        } else if (in_word((u8)c)) {
            if (i == 0 || !in_word((u8)w->text[i - 1])) {
                from = i;
                last = (char)(i ? w->text[i - 1] : 0);
            }
            continue;
        } else if (c == '{' || c == '}') {
            brace = c == '{';
        } else if (c == '(') {
            if (deep < DEEP) {
                at[deep] = from;
                len[deep] = (u8)(i && in_word((u8)w->text[i - 1]) && i - from < 20
                                 ? i - from : 0);
                arg[deep] = 0;
            }
            deep++;
        } else if (c == ')') {
            deep -= deep > 0;
        } else if (c == ',' && !brace && deep > 0 && deep <= DEEP) {
            arg[deep - 1]++;
        }
    }
    if (quote)
        return;
    if (w->cur > 0 && in_word((u8)w->text[w->cur - 1]) && last &&
        gus_isalpha((u8)w->text[from]) && w->cur - from < 32 &&
        after_sign(last) && !in_word((u8)w->text[w->cur])) {
        p->from = from;
        p->word = (u8)(w->cur - from);
    }
    /* Parentheses without a name belong to the function around them. */
    for (k = GUS_MIN(deep, DEEP) - 1; k >= 0 && p->fn < 0; k--)
        if (len[k]) {
            p->fn = function_of(w->text + at[k], len[k]);
            p->arg = arg[k];
            break;
        }
}

/* The argument in line 0 of a function that stands for number arg of the
 * formula, and where it is there (m0 to m1); -1: there are not so many. */
static int argument(int arg, const char *line, u16 *m0, u16 *m1)
{
    const char *s = strchr(line, '(') + 1, *from;
    const u16 name = (u16)(s - line - 1);
    int n = 0, more = 0, pair, k;

    for (from = s; *from && *from != ')'; from++)
        if (*from == '.' && from[1] == '.')
            more = 1;
        else if (*from == ',')
            n++;
    if (*s != ')')
        n++;
    n -= more;
    if (arg >= n && more) {             /* the last one again, or the last two */
        pair = line[name - 1] == 'S' && line[name - 2] == 'F' ? 2 : 1;
        arg = n - pair + (arg - n) % pair;
    }
    if (arg >= n)
        return -1;
    for (k = 0; k < arg; s++)
        k += *s == ',';
    while (*s == ' ')
        s++;
    for (from = s; *s != ',' && *s != ')'; s++)
        ;
    *m0 = (u16)(from - line);
    *m1 = (u16)(s - line);
    return arg;
}

/* "rate: the interest for one period", or what the function does. Line 0 is in
 * `line`. */
static void argument_text(int i, int arg, const char *line, u16 m0, u16 m1, char *to)
{
    char text[WIDE + 1];
    u16 n = (u16)(m1 - m0);

    if (arg < 0) {
        does_of(i, to);
        return;
    }
    memcpy(to, line + m0, n);
    to[n] = ':';
    to[n + 1] = ' ';
    (void)line_of(i, arg + 2, text);
    gus_strlcpy(to + n + 2, text, (u16)(WIDE + 1 - n - 2));
}

/* ================= the window ================= */

static void paint(TuiWin *win)
{
    const CaFHelp *h = tui_win_data(win);
    const int wide = tui_win_width(win), rows = tui_win_height(win);
    int y, y1, n;
    ScrAttr a;

    for (tw_dirty_rows(win, &y, &y1); y < GUS_MIN(y1, rows); y++) {
        a = tui_attr(h->n && h->sel != NONE && y == h->sel - h->top ? TR_LIST_SEL : TR_LIST);
        n = (int)strlen(h->line[y]);
        n = GUS_MIN(n, wide - 2);
        tw_fill(win, 0, y, wide, 1, ' ', a);
        tw_putn(win, 1, y, (const u8 *)h->line[y], n, a);
        if (!h->n && y == 0 && (int)h->m0 < n)
            tw_putn(win, 1 + h->m0, 0, (const u8 *)h->line[0] + h->m0,
                    GUS_MIN((int)h->m1, n) - h->m0, tui_attr(TR_LIST_SEL));
    }
}

static int event(TuiWin *win, const TuiEvent *ev);

/* All windows are closed at once when the line is cut: this one goes first. */
static void gone(TuiWin *win)
{
    CaFHelp *h = tui_win_data(win);

    h->win = NULL;
}

static const TuiWinClass help_class = {
    "calc.helper", KC_LIST, 0, paint, event, NULL, NULL, NULL, gone, NULL
};

/* The last line no longer says what the keys of the list do. What it said of the
 * cell before comes again. */
static void hint_off(CaWin *w)
{
    tui_status_note(NULL);
    w->seen = 0;
}

void ca_fhelp_close(CaWin *w)
{
    if (w->fhelp == NULL)
        return;
    if (w->fhelp->n)
        hint_off(w);
    if (w->fhelp->win != NULL)
        (void)tui_win_close(w->fhelp->win);
    mem_pfree(w->fhelp);
    w->fhelp = NULL;
}

/* The window for so many rows and columns of text, as it is or a new one. */
static void window(CaWin *w, u16 from, int rows, int wide)
{
    CaFHelp *h = w->fhelp;
    const int room = tui_win_width(w->win);
    int x = GUS_MAX((int)CA_TEXT_X + (int)from - (int)w->off - 2, 0);

    wide = GUS_MIN(wide + 4, room);
    x = GUS_MIN(x, room - wide);
    if (h->win != NULL && tui_win_height(h->win) == rows &&
        tui_win_width(h->win) == wide - 2) {
        tui_win_invalidate(h->win, 0, 0, 0, 0);
        return;
    }
    if (h->win != NULL)
        (void)tui_win_close(h->win);
    h->win = tui_win_hint(w->win, &help_class, x, 1, wide, rows + 2, h);
    if (h->win == NULL)
        ca_fhelp_close(w);
}

static void item_text(CaWin *w, u16 item, char *to, int line)
{
    FmRange r;
    char *end;
    u16 id = (u16)(item & 0x1FFF);

    *to = 0;
    if (!(item & (IS_NAME | IS_SHEET))) {
        if (line == 0)
            head_of(item, to);
        else
            does_of(item, to);
    } else if (item & IS_NAME) {
        if (line == 0)
            gus_strlcpy(to, ca_name(w->d->b, id)->name, WIDE + 1);
        else
            (void)ca_range_text(w->d->b, &ca_name(w->d->b, id)->r, 1, 0, to, WIDE + 1);
    } else if (line == 0) {
        ca_range_set(&r, (u8)id, 0, 0, 0, 0);
        (void)ca_range_text(w->d->b, &r, 1, 0, to, WIDE + 1);
        end = strrchr(to, '!');
        if (end != NULL)
            end[1] = 0;
    } else {
        gus_strlcpy(to, tui_str(STR_CA_FH_SHEET), WIDE + 1);
    }
}

/* Makes the lines of the list. */
static void list_lines(CaWin *w)
{
    CaFHelp *h = w->fhelp;
    const u8 first = (u8)(h->sel == NONE ? 0 : h->sel);     /* what Tab takes */
    int i;

    if (first < h->top)
        h->top = first;
    else if (first >= h->top + h->rows)
        h->top = (u8)(first - h->rows + 1);
    for (i = 0; i < h->rows; i++)
        item_text(w, h->item[h->top + i], h->line[i], 0);
    item_text(w, h->item[first], h->line[h->rows], 1);
}

static int begins(const char *name, const char *word, u16 n)
{
    return gus_strnicmp(name, word, n) == 0;
}

/* What the list offers for a word. */
static u8 offers(CaWin *w, const char *word, u16 n, u16 *item)
{
    const CaBook *b = w->d->b;
    const CaName *name;
    u8 k = 0;
    u16 i;

    for (i = (u16)search(word, n); i < FUNCS && k < ITEMS; i++) {
        if (compare(i, word, n, 0) != 0)
            break;
        item[k++] = i;
    }
    for (i = 0; i < b->nnames && k < ITEMS; i++) {
        name = ca_name(b, i);
        if (name != NULL && name->set && begins(name->name, word, n))
            item[k++] = (u16)(IS_NAME | i);
    }
    for (i = 0; b->nsheets > 1 && i < b->nsheets && k < ITEMS; i++)
        if (begins(ca_sheet(b, b->order[i])->name, word, n))
            item[k++] = (u16)(IS_SHEET | b->order[i]);
    return k;
}

static int opened(CaWin *w)
{
    if (w->fhelp == NULL) {
        w->fhelp = mem_pcalloc(sizeof *w->fhelp);
        if (w->fhelp != NULL)
            w->fhelp->w = w;
    }
    w->fh_on = 1;               /* from now on without a pause */
    return w->fhelp != NULL;
}

/* 1 if the word of the list is complete as it is: Tab ends the entry, too. Names are
 * looked for in the list: ca_name_find() is in a section that nothing else needs here. */
static int complete(CaWin *w)
{
    const CaFHelp *h = w->fhelp;
    const int f = function_of(w->text + h->from, h->word);
    const char *name;
    int i;

    if (f == STR_FN_TRUE - FIRST || f == STR_FN_FALSE - FIRST)
        return 1;
    for (i = 0; i < h->n; i++)
        if (h->item[i] & IS_NAME) {
            name = ca_name(w->d->b, (u16)(h->item[i] & 0x1FFF))->name;
            if (name[h->word] == 0)     /* it begins with the word */
                return 1;
        }
    return 0;
}

/* What the keys do now, in the last line. */
static void list_hint(CaWin *w)
{
    const CaFHelp *h = w->fhelp;
    char text[100], *s;

    gus_strlcpy(text, tui_str(h->sel != NONE ? STR_CA_FH_CHOSEN :
                              complete(w) ? STR_CA_FH_WHOLE :
                              STR_CA_FH_TYPED), sizeof text);
    for (s = text; *s; s++)
        if (*s == '~')
            *s = TUI_NOTE_KEY;
    tui_status_note(text);
}

static void show_list(CaWin *w, const Place *p)
{
    CaFHelp *h = w->fhelp;
    const int fresh = h->n == 0 || h->from != p->from || h->word != p->word;

    if (!fresh && h->win != NULL) {
        list_hint(w);               /* a message may have been there */
        return;
    }
    h->sel = NONE;
    h->top = 0;
    h->from = p->from;
    h->word = p->word;
    h->rows = (u8)GUS_MIN(h->n, ROWS);
    list_lines(w);
    window(w, p->from, h->rows + 1, WIDE - 10);
    if (w->fhelp != NULL)
        list_hint(w);
}

static void show_arguments(CaWin *w, const Place *p)
{
    CaFHelp *h = w->fhelp;
    char text[WIDE + 1];
    int i, k, n, wide;
    u16 a, z;

    if (h->win != NULL && h->n == 0 && h->fn == p->fn && h->arg == p->arg)
        return;
    if (h->n)
        hint_off(w);
    h->n = 0;
    h->fn = (u8)p->fn;
    h->arg = p->arg;
    head_of(p->fn, h->line[0]);
    h->m0 = h->m1 = 0;
    k = argument(p->arg, h->line[0], &h->m0, &h->m1);
    argument_text(p->fn, k, h->line[0], h->m0, h->m1, h->line[1]);
    /* As wide as for any of its arguments: it does not jump. */
    wide = (int)strlen(h->line[0]);
    n = (int)strlen(line_of(p->fn, 1, text));
    wide = GUS_MAX(wide, n);
    for (i = 0; i < 8 && argument(i, h->line[0], &a, &z) == i; i++) {
        argument_text(p->fn, i, h->line[0], a, z, text);
        n = (int)strlen(text);
        wide = GUS_MAX(wide, n);
    }
    window(w, w->cur, 2, wide);
}

static void look(CaWin *w)
{
    u16 item[ITEMS];
    Place p;
    u8 n = 0;

    w->fh_due = 0;
    if ((w->mode != CM_ENTER && w->mode != CM_EDIT) || w->same ||
        w->text[0] != '=' || tui_linear || !app_setting_num("calc.helper", 1)) {
        ca_fhelp_close(w);
        return;
    }
    find_place(w, &p);
    if (w->fh_shut != p.from + 1)
        w->fh_shut = 0;
    if (p.word && !w->fh_shut)
        n = offers(w, w->text + p.from, p.word, item);
    if ((n == 0 && p.fn < 0) || !opened(w)) {
        ca_fhelp_close(w);
        return;
    }
    if (n == 0) {
        show_arguments(w, &p);
        return;
    }
    /* From arguments to a list: what it knows is not that of a list. */
    if (w->fhelp->n == 0)
        w->fhelp->word = 0;
    w->fhelp->n = n;
    memcpy(w->fhelp->item, item, n * sizeof item[0]);
    show_list(w, &p);
}

void ca_fhelp_idle(CaWin *w)
{
    const CaBook *b = w->d->b;

    look(w);
    if (w->seen == 0 && (w->fhelp == NULL || w->fhelp->n == 0) &&
        w->mode != CM_READY && (b->rules != NULL || b->lite))
        ca_hint(w);                 /* what the hint of the list has covered */
}

/* ================= keys ================= */

static void take(CaWin *w)
{
    CaFHelp *h = w->fhelp;
    const u16 from = h->from, n = h->word;
    char text[WIDE + 1], *end;
    const u16 item = h->item[h->sel == NONE ? 0 : h->sel];

    item_text(w, item, text, 0);
    if (!(item & (IS_NAME | IS_SHEET))) {
        end = strchr(text, '(');
        end[w->text[w->cur] != '('] = 0;
    }
    ca_fhelp_close(w);
    ca_line_replace(w, from, (u16)(from + n), text);
}

static void choose(CaWin *w, u8 sel)
{
    w->fhelp->sel = sel;
    list_lines(w);
    tui_win_invalidate(w->fhelp->win, 0, 0, 0, 0);
    list_hint(w);
}

/* A click chooses an item and a double click takes it, as in other lists. */
static int event(TuiWin *win, const TuiEvent *ev)
{
    CaFHelp *h = tui_win_data(win);

    if (ev->type != TUI_EV_MOUSE || ev->mouse != SM_PRESS || ev->button != 1)
        return 0;
    /* While fh_due it shows what was typed before. */
    if (h->n && !h->w->fh_due && ev->y >= 0 && ev->y < h->rows) {
        choose(h->w, (u8)(h->top + ev->y));
        if (tui_twice)
            take(h->w);
    }
    return 1;
}

int ca_fhelp_key(CaWin *w, u16 key)
{
    CaFHelp *h;

    if (w->fh_due)                      /* it shows what was typed before */
        ca_fhelp_idle(w);
    h = w->fhelp;
    if (h == NULL || h->n == 0)
        return 0;
    switch (key) {
    case SK_UP:
    case SK_DOWN:
        /* Above the first item none is chosen. */
        if (key == SK_UP && h->sel != NONE)
            choose(w, (u8)(h->sel ? h->sel - 1 : NONE));
        else if (key == SK_DOWN && (h->sel == NONE || h->sel + 1 < h->n))
            choose(w, (u8)(h->sel == NONE ? 0 : h->sel + 1));
        return 1;
    case SK_ESC:
        w->fh_shut = (u16)(h->from + 1);
        ca_fhelp_idle(w);
        return 1;
    case SK_ENTER:
    case SK_KP_ENTER:
    case SK_TAB:
        if (h->sel == NONE && (key != SK_TAB || complete(w)))
            return 0;
        take(w);
        return 1;
    }
    return 0;
}

/* ================= linear mode ================= */

void ca_fhelp_say(CaWin *w)
{
    char line[WIDE + 1], text[WIDE + 1];
    Place p;
    u16 m0 = 0, m1 = 0;
    int k;

    if (w->text[0] != '=')
        return;
    find_place(w, &p);
    if (p.fn < 0)
        return;
    head_of(p.fn, line);
    k = argument(p.arg, line, &m0, &m1);
    argument_text(p.fn, k, line, m0, m1, text);
    tui_say(line);
    tui_say(text);
}
