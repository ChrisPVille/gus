/* dkfiles.c -- the file manager window (DK-3): two panes side by side, each
 * a listing or a tree.
 *
 * Row 0 shows the directories, row 1 the column titles, the last row counts;
 * the entries lie between. On a monochrome terminal the highlight covers
 * only the name, so that moving it sends few bytes.
 */
#include "gus.h"
#include "guscore.h"
#include "gusdoc.h"
#include "tui_int.h"            /* tui_cmd_now */
#include "app_int.h"
#include "desk_int.h"
#include "gusres.h"
#include <string.h>

#define HEAD 2                  /* rows above the entries */
#define SIZE_W 8
#define DATE_W 10
#define SLICE_MS 30
#define TYPE_MS 1500            /* letters typed faster form one word */
#define DOUBLE_MS 500

typedef struct Files {
    TuiWin *win;
    DkPane pane[2];
    u16 painted[2];             /* entries when a pane was last painted */
    u8 act;                     /* the pane worked in */
    char typed[16];
    u8 ntyped;
    u32 typed_at;
    u32 click_at;
    char mending[OS_NAME_MAX];  /* being completed, or "" */
    char of[OS_NAME_MAX];       /* the entry that title is of */
    char title[APP_TITLE_MAX];
    u32 told;                   /* linear mode: the directory it was told */
} Files;

/* ================= places and painting ================= */

/* Column and width of a pane. */
static int pane_x(const Files *f, int k, int *width)
{
    int w = tui_win_width(f->win), left = (w - 1) / 2;

    *width = k ? GUS_MAX(w - left - 1, 0) : left;
    return k ? left + 1 : 0;
}

static void damage(Files *f, int k, int y, int rows)
{
    int w, x = pane_x(f, k, &w);

    if (rows > 0)
        tui_win_invalidate(f->win, x, y, w, rows);
}

static void damage_pane(Files *f, int k)
{
    f->painted[k] = f->pane[k].count;
    f->pane[k].low = 0xFFFF;
    damage(f, k, 0, tui_win_height(f->win));
}

static void damage_entry(Files *f, int k, u16 i)
{
    const DkPane *p = &f->pane[k];

    if (i >= p->top && i < p->top + p->rows)
        damage(f, k, HEAD + i - p->top, 1);
}

static void damage_foot(Files *f, int k)
{
    damage(f, k, tui_win_height(f->win) - 1, 1);
}

/* The entries that were read since the pane was painted, and what they have
 * moved. */
static void damage_new(Files *f, int k)
{
    DkPane *p = &f->pane[k];
    const u16 y = (u16)(p->low > p->top ? p->low - p->top : 0);

    f->painted[k] = p->count;
    p->low = 0xFFFF;
    if (y < p->rows)
        damage(f, k, HEAD + (int)y, (int)(p->rows - y));
    damage_foot(f, k);
}

static void put_cursor(Files *f)
{
    const DkPane *p = &f->pane[f->act];
    int w, x = pane_x(f, f->act, &w);

    tui_win_cursor(f->win, x + 1, HEAD + p->cur - p->top,
                   !scr_caps()->hide_cursor);
}

/* Size in at most 8 characters. */
static void size_text(const DkEnt *e, char *buf, u16 size)
{
    if (e->flags & DKF_DIR)
        gus_strlcpy(buf, tui_str(STR_COL_DIR), size);
    else if (e->flags & DKF_PART)
        *buf = 0;
    else if (e->size > 99999999UL)
        gus_fmt(buf, size, "%luK", (unsigned long)(e->size >> 10));
    else
        gus_fmt(buf, size, "%lu", (unsigned long)e->size);
}

static void paint_entry(Files *f, int k, int x, int y, int width, u16 i)
{
    DkPane *p = &f->pane[k];
    int on = k == f->act && i == p->cur, role = TR_TEXT, end = x + width;
    int name_w = width - 1, col;
    char num[12], date[11];
    ScrAttr a, rest;
    GusDate d;
    DkEnt e;

    if (i >= p->count) {
        tw_fill(f->win, x, y, width, 1, ' ', tui_attr(TR_TEXT));
        return;
    }
    dk_pane_get(p, i, &e);
    if (e.flags & DKF_TAG)
        role = TR_HEADING;
    a = tui_attr(on ? TR_TEXT_SEL : role);
    rest = dk_attr(on ? TR_TEXT_SEL : role, TR_TEXT);
    if (p->tree) {
        col = GUS_MIN(2 * e.depth, width - 4);
        tw_fill(f->win, x, y, width, 1, ' ', rest);
        tw_put(f->win, x + 1 + col, y, (u8)(e.flags & DKF_OPEN ? '-' : '+'),
               rest);
        dk_cell(f->win, x + 3 + col, y, width - 3 - col, e.name, a, rest);
        return;
    }
    tw_put(f->win, x, y, (u8)(e.flags & DKF_TAG ? '*' : ' '), rest);
    if (width >= 12 + 1 + SIZE_W + 1 + DATE_W) {
        name_w -= DATE_W + 1;
        end -= DATE_W + 1;
        date[0] = 0;
        if (!(e.flags & (DKF_UP | DKF_PART))) {
            dk_pane_date(p, i, &d);
            gus_fmt_date(date, &d);
        }
        tw_put(f->win, end, y, ' ', rest);
        dk_cell(f->win, end + 1, y, DATE_W, date, rest, rest);
    }
    if (width >= 12 + 1 + SIZE_W) {
        name_w -= SIZE_W + 1;
        end -= SIZE_W;
        size_text(&e, num, sizeof num);
        col = GUS_MAX(SIZE_W - (int)strlen(num), 0);
        tw_fill(f->win, end - 1, y, col + 1, 1, ' ', rest);
        tw_puts(f->win, end + col, y, num, rest);
    }
    dk_cell(f->win, x + 1, y, name_w, e.name, a, rest);
}

/* The directory; of a long one the end. */
static void paint_dir(Files *f, int k, int x, int width)
{
    char s[GUS_PATH_MAX];
    int n = (int)strlen(f->pane[k].dir);
    ScrAttr a = dk_attr(k == f->act ? TR_TITLE_ACTIVE : TR_TITLE, TR_TITLE);

    gus_strlcpy(s, f->pane[k].dir, sizeof s);
    (void)os_path_show(s);
    tw_put(f->win, x, 0, ' ', a);
    if (n > width - 2 && width > 3) {
        tw_put(f->win, x + 1, 0, SG_ELLIPSIS, a);
        tw_puts(f->win, x + 2, 0, s + n - (width - 3), a);
        tw_put(f->win, x + width - 1, 0, ' ', a);
    } else {
        dk_cell(f->win, x + 1, 0, width - 1, s, a, a);
    }
}

/* Column titles. "Name" is what marks the active pane on a terminal without
 * colours. */
static void paint_titles(Files *f, int k, int x, int width)
{
    ScrAttr a = tui_attr(TR_TEXT_DIM);
    ScrAttr on = tui_attr(k == f->act ? TR_TITLE_ACTIVE : TR_TEXT_DIM);
    int end = x + width;

    tw_fill(f->win, x, 1, width, 1, ' ', a);
    tw_puts(f->win, x + 1, 1, tui_str(f->pane[k].tree ? STR_COL_DIR :
                                      STR_COL_NAME), on);
    if (f->pane[k].tree)
        return;
    if (width >= 12 + 1 + SIZE_W + 1 + DATE_W) {
        end -= DATE_W + 1;
        tw_puts(f->win, end + 1, 1, tui_str(STR_COL_DATE), a);
    }
    if (width >= 12 + 1 + SIZE_W)
        tw_puts(f->win, end - 4, 1, tui_str(STR_COL_SIZE), a);
}

/* In idle time: the title of the document that is highlighted, for the last
 * row. Going through a directory does not wait for it. */
static void look_for_title(Files *f)
{
    DkEnt e;
    const DkPane *p = &f->pane[f->act];
    char path[GUS_PATH_MAX];
    int had = f->title[0];

    dk_pane_get(p, p->cur, &e);
    if (p->tree || strcmp(e.name, f->of) == 0)
        return;
    gus_strlcpy(f->of, e.name, sizeof f->of);
    f->title[0] = 0;
    if (p->count > 0 && !(e.flags & (DKF_DIR | DKF_UP)) &&
        dk_pane_path(p, p->cur, path, sizeof path) == GE_OK)
        (void)app_title(path, f->title, sizeof f->title);
    if (had || f->title[0])
        damage(f, f->act, tui_win_height(f->win) - 1, 1);
}

static void paint_foot(Files *f, int k, int x, int y, int width)
{
    const DkPane *p = &f->pane[k];
    char buf[60];
    DkEnt e;
    u16 n = p->count, id = STR_ENTRIES;
    ScrAttr a = tui_attr(TR_TEXT_DIM);

    if (!p->tree && !dk_is_root(p->dir) && n > 0)
        n--;                    /* without ".." */
    if (p->reading || p->resort) {
        id = STR_READING;
    } else if (p->ntag) {
        id = STR_TAGGED;
        n = p->ntag;
    } else if (p->more) {
        id = STR_MORE;
    }
    gus_fmt(buf, sizeof buf, tui_str(id), (unsigned)n);
    if (k == f->act && f->title[0] && id != STR_READING) {
        dk_pane_get(p, p->cur, &e);
        if (strcmp(e.name, f->of) == 0) {
            gus_strlcat(buf, "  ", sizeof buf);
            gus_strlcat(buf, f->title, sizeof buf);
        }
    }
    tw_put(f->win, x, y, ' ', a);
    dk_cell(f->win, x + 1, y, width - 1, buf, a, a);
}

static void files_paint(TuiWin *w)
{
    Files *f = (Files *)tui_win_data(w);
    int y, y1, k, x, width, last = tui_win_height(w) - 1, x0, x1;

    tw_dirty_cols(w, &x0, &x1);
    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        for (k = 0; k < 2; k++) {
            x = pane_x(f, k, &width);
            if (k == 1)
                tw_put(w, x - 1, y, SG_VLINE, tui_attr(TR_TEXT_DIM));
            if (x0 >= x + width || x1 <= x)
                continue;
            if (y == 0)
                paint_dir(f, k, x, width);
            else if (y == last)
                paint_foot(f, k, x, y, width);
            else if (y == 1)
                paint_titles(f, k, x, width);
            else
                paint_entry(f, k, x, y, width,
                            (u16)(f->pane[k].top + y - HEAD));
        }
    }
}

/* ================= linear mode ================= */

/* "alpha.txt, 10 bytes, 2026-03-05, tagged"; the tree: "plans, level 2,
 * open". */
static void entry_text(DkPane *p, u16 i, char *buf, u16 size)
{
    DkEnt e;
    char part[30], date[11];
    GusDate d;

    dk_pane_get(p, i, &e);
    gus_strlcpy(buf, e.name, size);
    if (p->tree) {
        gus_fmt(part, sizeof part, tui_str(STR_LN_LEVEL), (int)e.depth + 1);
        gus_strlcat(buf, part, size);
        gus_strlcat(buf, tui_str(e.flags & DKF_OPEN ? STR_LN_OPEN
                                                    : STR_LN_CLOSED), size);
        return;
    }
    if (e.flags & DKF_DIR) {
        gus_strlcat(buf, tui_str(STR_FILES_LN_DIR), size);
    } else if (!(e.flags & DKF_PART)) {
        gus_fmt(part, sizeof part, tui_str(STR_FILES_LN_SIZE),
                (unsigned long)e.size);
        gus_strlcat(buf, part, size);
    }
    if (!(e.flags & (DKF_UP | DKF_PART))) {
        dk_pane_date(p, i, &d);
        gus_fmt_date(date, &d);
        gus_strlcat(buf, ", ", size);
        gus_strlcat(buf, date, size);
    }
    if (e.flags & DKF_TAG)
        gus_strlcat(buf, tui_str(STR_FILES_LN_TAG), size);
}

/* The directory when it or the pane is another, then the entry; or all that
 * the pane shows. */
static void files_line(Files *f, u16 what)
{
    DkPane *p = &f->pane[f->act];
    const u32 dir = gus_crc32(f->act, (const u8 *)p->dir,
                              (u16)strlen(p->dir));
    char buf[GUS_MAX(OS_NAME_MAX + 60 + APP_TITLE_MAX, GUS_PATH_MAX)];
    u16 i, n;

    if (what == TUI_LN_OPEN)
        return;
    if (what != TUI_LN_HERE || f->told != dir) {
        gus_strlcpy(buf, p->dir, sizeof buf);
        tui_say(os_path_show(buf));
    }
    f->told = dir;
    if (what == TUI_LN_WHERE)
        return;
    if (what == TUI_LN_ALL) {
        for (i = p->top; i < p->count && i < p->top + p->rows; i++) {
            entry_text(p, i, buf, sizeof buf);
            tui_say(buf);
        }
        tui_said();
        return;
    }
    if (p->cur >= p->count) {
        if (p->reading)
            tui_said();
        else
            tui_line(tui_str(STR_LN_EMPTY), -1, dir);
        return;
    }
    entry_text(p, p->cur, buf, sizeof buf);
    n = (u16)strlen(buf);
    gus_fmt(buf + n, (u16)(sizeof buf - n), tui_str(STR_LN_OF),
            (unsigned)p->cur + 1, (unsigned)p->count);
    if (f->title[0] && !p->tree &&
        strncmp(buf, f->of, strlen(f->of)) == 0) {
        gus_strlcat(buf, ", ", sizeof buf);
        gus_strlcat(buf, f->title, sizeof buf);
    }
    tui_line(buf, -1, dir + p->cur);
}

/* ================= moving about ================= */

/* Moves the highlight and repaints as little as that needs. */
static void go(Files *f, i32 row)
{
    DkPane *p = &f->pane[f->act];
    u16 old = p->cur, top = p->top;

    dk_pane_go(p, row);
    /* On a serial line a pane is slow to repaint: go on by half of it. */
    if (scr_caps()->baud && p->top != top && row >= 0) {
        if (p->top == top + 1)
            p->top = (u16)(p->top + p->rows / 2);
        else if (p->top + 1 == top)
            p->top = (u16)GUS_MAX((int)p->top - p->rows / 2, 0);
        dk_pane_fit(p);
    }
    if (p->top != top || p->count != f->painted[f->act]) {
        damage_pane(f, f->act);
    } else if (p->cur != old) {
        damage_entry(f, f->act, old);
        damage_entry(f, f->act, p->cur);
    }
    put_cursor(f);
}

static void activate(Files *f, int k)
{
    if (k == f->act)
        return;
    damage_entry(f, f->act, f->pane[f->act].cur);
    f->act = (u8)k;
    damage_entry(f, k, f->pane[k].cur);
    damage(f, 0, 0, HEAD);
    damage(f, 1, 0, HEAD);
    f->ntyped = 0;
    put_cursor(f);
}

/* A pane shows something else. */
static void changed(Files *f, int k)
{
    damage_pane(f, k);
    put_cursor(f);
}

/* Shows a directory in the active pane. Returns 0 after telling the user
 * that it cannot be read. */
static int enter(Files *f, const char *dir, const char *want)
{
    int r = dk_pane_list(&f->pane[f->act], dir, want);

    if (r != GE_OK) {
        tui_error(tui_str(STR_CANNOT_DIR), r);
        return 0;
    }
    f->ntyped = 0;
    changed(f, f->act);
    return 1;
}

static void go_up(Files *f)
{
    DkPane *p = &f->pane[f->act];
    char dir[GUS_PATH_MAX], name[OS_NAME_MAX];
    const char *last;

    if (p->tree) {
        go(f, dk_pane_parent(p, p->cur));
        return;
    }
    gus_strlcpy(dir, p->dir, sizeof dir);
    last = dk_cut_last(dir);
    if (last == NULL)
        return;
    gus_strlcpy(name, last, sizeof name);
    enter(f, dir, name);
}

static void open_entry(Files *f)
{
    DkPane *p = &f->pane[f->act];
    char path[GUS_PATH_MAX];
    DkEnt e;
    int r;

    dk_pane_get(p, p->cur, &e);
    if (e.name[0] == 0)
        return;
    if (e.flags & DKF_UP) {
        go_up(f);
        return;
    }
    r = dk_pane_path(p, p->cur, path, sizeof path);
    if (r != GE_OK)
        tui_error(e.name, r);
    else if (e.flags & DKF_DIR)
        enter(f, path, NULL);
    else
        app_open(path);
}

static void view_entry(Files *f)
{
    DkPane *p = &f->pane[f->act];
    char path[GUS_PATH_MAX];
    DkEnt e;

    dk_pane_get(p, p->cur, &e);
    if (e.name[0] == 0 || (e.flags & DKF_DIR) ||
        dk_pane_path(p, p->cur, path, sizeof path) != GE_OK)
        scr_bell();
    else
        desk_view(path);
}

/* Right and left: branches of the tree, else the panes. */
static void sideways(Files *f, int right)
{
    DkPane *p = &f->pane[f->act];
    DkEnt e;
    int r;

    if (!p->tree) {
        activate(f, right);
        return;
    }
    dk_pane_get(p, p->cur, &e);
    if (right && !(e.flags & DKF_OPEN)) {
        r = dk_pane_expand(p, p->cur);
        if (r != GE_OK)
            tui_error(tui_str(STR_CANNOT_DIR), r);
    } else if (!right && (e.flags & DKF_OPEN)) {
        dk_pane_collapse(p, p->cur);
    } else {
        go(f, right ? (i32)p->cur + 1 : (i32)dk_pane_parent(p, p->cur));
        return;
    }
    changed(f, f->act);
}

static void toggle_tree(Files *f)
{
    DkPane *p = &f->pane[f->act];
    char dir[GUS_PATH_MAX];
    int r;

    if (dk_pane_dir(p, dir, sizeof dir) != GE_OK)
        return;
    if (p->tree) {
        enter(f, dir, NULL);
        return;
    }
    r = dk_pane_tree(p, dir);
    if (r != GE_OK)
        tui_error(tui_str(STR_CANNOT_DIR), r);
    changed(f, f->act);
}

static void go_to(Files *f, const char *typed)
{
    char dir[GUS_PATH_MAX], buf[GUS_PATH_MAX];
    int r;

    r = dk_pane_dir(&f->pane[f->act], dir, sizeof dir);
    if (typed == NULL) {
        gus_strlcpy(buf, dir, sizeof buf);
        (void)os_path_show(buf);
        if (tui_prompt_file(tui_str(STR_GOTO_TITLE), tui_str(STR_GOTO_LABEL),
                            buf, sizeof buf) != IDOK || buf[0] == 0)
            return;
        typed = buf;
    }
    if (r == GE_OK)
        r = dk_resolve(dir, sizeof dir, dir, typed);
    if (r == GE_OK)
        enter(f, dir, NULL);
    else
        tui_error(tui_str(STR_CANNOT_DIR), r);
}

/* The next name that starts with what was typed, -1 if there is none. The first
 * letter again goes on to the next such name. */
static int find_typed(Files *f)
{
    const DkPane *p = &f->pane[f->act];

    f->typed[f->ntyped] = 0;
    return dk_pane_find(p, f->typed, (u16)(p->cur + (f->ntyped == 1)));
}

/* A letter: jumps to that name. A letter that does not go on with the word
 * begins another one; only if no name starts with it, either, it is refused. */
static void type_letter(Files *f, int c)
{
    const u32 now = os_ticks();
    int i;

    if (now - f->typed_at > TYPE_MS || f->ntyped == sizeof f->typed - 1)
        f->ntyped = 0;
    f->typed[f->ntyped++] = (char)c;
    i = find_typed(f);
    if (i < 0 && f->ntyped > 1) {
        f->typed[0] = (char)c;
        f->ntyped = 1;
        i = find_typed(f);
    }
    if (i < 0) {
        f->ntyped = 0;
        scr_bell();
        return;
    }
    f->typed_at = now;
    go(f, i);
}

/* ================= tags and operations ================= */

static void tag(Files *f)
{
    DkPane *p = &f->pane[f->act];
    DkEnt e;

    dk_pane_get(p, p->cur, &e);
    dk_pane_tag(p, p->cur, !(e.flags & DKF_TAG));
    damage_entry(f, f->act, p->cur);
    damage_foot(f, f->act);
    go(f, (i32)p->cur + 1);
}

/* Tags the files that are not, and the other way round. */
static void tag_all(Files *f)
{
    DkPane *p = &f->pane[f->act];
    DkEnt e;
    u16 i;

    dk_pane_finish(p);
    for (i = 0; i < p->count; i++) {
        dk_pane_get(p, i, &e);
        if (!(e.flags & DKF_DIR))
            dk_pane_tag(p, i, !(e.flags & DKF_TAG));
    }
    changed(f, f->act);
}

/* Reads both panes again; the active one highlights `want`. If a directory
 * is gone, goes up to one that is left. */
static void reread(Files *f, const char *want)
{
    char dir[GUS_PATH_MAX];
    DkPane *p;
    int k;

    for (k = 0; k < 2; k++) {
        p = &f->pane[k];
        gus_strlcpy(dir, p->dir, sizeof dir);
        if (dk_pane_refresh(p, k == f->act ? want : NULL) != GE_OK)
            while (dk_cut_last(dir) != NULL &&
                   dk_pane_list(p, dir, NULL) != GE_OK)
                ;
        changed(f, k);
    }
}

/* Desk's own way to a title: the document is not open. */
static void retitle(Files *f)
{
    DkEnt e;
    DkPane *p = &f->pane[f->act];
    char path[GUS_PATH_MAX], title[APP_TITLE_MAX], label[100];
    int r;

    dk_pane_finish(p);
    dk_pane_get(p, p->cur, &e);
    if (p->count == 0 || (e.flags & (DKF_DIR | DKF_UP)) ||
        dk_pane_path(p, p->cur, path, sizeof path) != GE_OK) {
        scr_bell();
        return;
    }
    (void)app_title(path, title, sizeof title);
    gus_fmt(label, sizeof label, tui_str(STR_RETITLE_LABEL), e.name);
    if (tui_prompt(tui_str(STR_TITLE_TITLE), label, title, sizeof title) !=
        IDOK)
        return;
    doc_settle_stop();
    r = app_title_set(path, title);
    if (r != GE_OK)
        tui_error(tui_str(STR_TITLE_CANNOT), r);
    f->of[0] = 0;
    reread(f, e.name);
}

static void operate(Files *f, u16 cmd)
{
    DkPane *p = &f->pane[f->act];
    char name[OS_NAME_MAX];
    const char *want = NULL;
    int r = 0;

    switch (cmd) {
    case CMD_FILES_COPY:
    case CMD_FILES_MOVE:
        r = dk_op_copy(p, &f->pane[!f->act], cmd == CMD_FILES_MOVE);
        break;
    case CMD_FILES_DELETE:
        r = dk_op_delete(p);
        break;
    case CMD_FILES_RENAME:
        r = dk_op_rename(p, name, sizeof name);
        want = name;
        break;
    case CMD_FILES_MKDIR:
        r = dk_op_mkdir(p, name, sizeof name);
        want = name;
        break;
    }
    if (r)
        reread(f, want);
    else
        changed(f, f->act);     /* the listing may have been completed */
}

/* ================= commands ================= */

static int files_command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    Files *f = (Files *)tui_win_data(w);
    DkPane *p = &f->pane[f->act];
    int k, rc;

    if (cmd >= CMD_FILES_SORT_NAME && cmd <= CMD_FILES_SORT_DATE) {
        dk_pane_sort(p, cmd - CMD_FILES_SORT_NAME);
        changed(f, f->act);
        return GE_OK;
    }
    switch (cmd) {
    case CMD_FILES_TITLE:
        retitle(f);
        break;
    case CMD_EDIT_UP:
        go(f, (i32)p->cur - 1);
        break;
    case CMD_EDIT_DOWN:
        go(f, (i32)p->cur + 1);
        break;
    case CMD_EDIT_PAGEUP:
        go(f, (i32)p->cur - p->rows);
        break;
    case CMD_EDIT_PAGEDOWN:
        go(f, (i32)p->cur + p->rows);
        break;
    case CMD_EDIT_TOP:
        go(f, 0);
        break;
    case CMD_EDIT_BOTTOM:
        go(f, p->count);
        break;
    case CMD_EDIT_LEFT:
    case CMD_EDIT_RIGHT:
        sideways(f, cmd == CMD_EDIT_RIGHT);
        break;
    case CMD_FILES_OPEN:
        open_entry(f);
        break;
    case CMD_FILES_UP:
        go_up(f);
        break;
    case CMD_FILES_OTHER:
        activate(f, !f->act);
        break;
    case CMD_FILES_VIEW:
        view_entry(f);
        break;
    case CMD_FILES_COPY:
    case CMD_FILES_MOVE:
    case CMD_FILES_RENAME:
    case CMD_FILES_MKDIR:
    case CMD_FILES_DELETE:
        operate(f, cmd);
        break;
    case CMD_FILES_INFO:
        dk_op_info(p);
        break;
    case CMD_FILES_TAG:
        tag(f);
        break;
    case CMD_FILES_TAGALL:
        tag_all(f);
        break;
    case CMD_FILES_GOTO:
        go_to(f, arg->str);
        break;
    case CMD_FILES_REFRESH:
        reread(f, NULL);
        break;
    case CMD_FILES_TREE:
        toggle_tree(f);
        break;
    case CMD_FILES_HIDDEN:
        p->hidden = !p->hidden;
        reread(f, NULL);
        break;
    case CMD_PACK_ARCHIVE:
    case CMD_PACK_FLOPPY:
    case CMD_SYNC_EXPORT:
        if (dk_pack_command(cmd, p))
            reread(f, NULL);
        break;
    default:
        k = 0;
        rc = dk_more_command(cmd, arg->str, p, &k);
        if (k)
            reread(f, NULL);
        return rc;
    }
    return GE_OK;
}

static u8 files_state(TuiWin *w, u16 cmd)
{
    const Files *f = (const Files *)tui_win_data(w);
    const DkPane *p = &f->pane[f->act];
    int on = 0;

    if (cmd == CMD_PACK_ARCHIVE || cmd == CMD_PACK_FLOPPY ||
        cmd == CMD_SYNC_EXPORT)
        return (u8)(p->tree ? 0 : TUI_CS_ENABLED);
    if (cmd < CMD_FILES_OPEN || cmd > CMD_FILES_SORT_DATE)
        return dk_more_state(cmd, p);
    if (cmd >= CMD_FILES_SORT_NAME) {
        if (p->tree)
            return 0;
        on = p->sort == cmd - CMD_FILES_SORT_NAME;
    }
    if (p->tree && (cmd == CMD_FILES_TAG || cmd == CMD_FILES_TAGALL))
        return 0;
    if ((cmd == CMD_FILES_TREE && p->tree) ||
        (cmd == CMD_FILES_HIDDEN && p->hidden))
        on = 1;
    return (u8)(TUI_CS_ENABLED | (on ? TUI_CS_CHECKED : 0));
}

/* ================= events ================= */

static void layout(Files *f)
{
    int rows = GUS_MAX(tui_win_height(f->win) - HEAD - 1, 1), k;

    for (k = 0; k < 2; k++) {
        f->pane[k].rows = (u16)rows;
        dk_pane_fit(&f->pane[k]);
    }
    tui_win_invalidate(f->win, 0, 0, 0, 0);
    put_cursor(f);
}

static void mouse(Files *f, const TuiEvent *ev)
{
    DkPane *p;
    u32 now = os_ticks();
    int w, k = ev->x >= pane_x(f, 1, &w), row;

    if (ev->mouse == SM_WHEEL_UP || ev->mouse == SM_WHEEL_DOWN) {
        go(f, (i32)f->pane[f->act].cur + (ev->mouse == SM_WHEEL_UP ? -3 :
                                          3));
        return;
    }
    if (ev->mouse != SM_PRESS || ev->button != 1)
        return;
    activate(f, k);
    p = &f->pane[k];
    row = p->top + ev->y - HEAD;
    if (ev->y < HEAD || ev->y >= HEAD + (int)p->rows ||
        row >= (int)p->count)
        return;
    if (row == (int)p->cur && now - f->click_at < DOUBLE_MS) {
        f->click_at = now - DOUBLE_MS;
        open_entry(f);
        return;
    }
    f->click_at = now;
    go(f, row);
}

static int files_event(TuiWin *w, const TuiEvent *ev)
{
    static const u16 hints[] = {
        CMD_FILES_VIEW, CMD_FILES_COPY, CMD_FILES_MOVE, CMD_FILES_MKDIR,
        CMD_FILES_DELETE, CMD_FILES_TREE
    };
    Files *f = (Files *)tui_win_data(w);
    int k;

    switch (ev->type) {
    case TUI_EV_FOCUS:
        dk_hint(STR_FILES_HINT, KC_FILES, hints);
        break;
    case TUI_EV_BLUR:
        tui_status_hint("");
        break;
    case TUI_EV_RESIZE:
        if (f->win != NULL)
            layout(f);
        break;
    case TUI_EV_TICK:
        /* While a big directory is read, show it once a second. */
        for (k = 0; k < 2; k++)
            if (f->pane[k].reading) {
                damage_new(f, k);
                put_cursor(f);
            }
        break;
    case TUI_EV_CHAR:
        if (ev->key > ' ')
            type_letter(f, ev->key);
        return 1;
    case TUI_EV_MOUSE:
        mouse(f, ev);
        return 1;
    case TUI_EV_LINE:
        files_line(f, ev->key);
    }
    return 0;
}

/* At last, documents whose files a crash left behind what was saved: those
 * shown are looked at one by one, and completed. */
static int look_at_files(Files *f)
{
    DkEnt e;
    char path[GUS_PATH_MAX];
    const GusModule *m;
    DkPane *p;
    int k, i;

    if (app_doc_complete(NULL) != GE_OK)
        return 0;
    if (f->mending[0]) {                /* that is done */
        for (k = 0; k < 2; k++)
            if ((i = dk_pane_again(&f->pane[k], f->mending)) >= 0)
                damage(f, k, HEAD + i, 1);
        f->mending[0] = 0;
    }
    for (k = 0; k < 2; k++) {
        p = &f->pane[k ^ f->act];
        i = dk_pane_unseen(p);
        if (i < 0)
            continue;
        dk_pane_get(p, (u16)i, &e);
        if (dk_pane_path(p, (u16)i, path, sizeof path) != GE_OK)
            return 1;
        m = app_module_for(e.name);
        if (m == NULL || !app_module_creates(m)) {
            if (doc_mend_beside(path))
                reread(f, NULL);
        } else if (doc_check(path) == GE_BUSY &&
                   app_doc_complete(path) == GE_OK) {
            gus_strlcpy(f->mending, e.name, sizeof f->mending);
        }
        return 1;
    }
    return 0;
}

static int files_idle(TuiWin *w)
{
    Files *f = (Files *)tui_win_data(w);
    DkPane *p;
    int k, n;
    u16 row;

    for (k = 0; k < 2; k++)
        if (f->pane[k].reading) {
            if (!dk_pane_slice(&f->pane[k], SLICE_MS)) {
                dk_pane_fit(&f->pane[k]);
                changed(f, k);
            }
            return 1;
        }
    /* Then the sizes and dates, of the pane worked in first. */
    for (k = 0; k < 2; k++) {
        p = &f->pane[k ^ f->act];
        if (p->parts == 0)
            continue;
        n = p->resort;
        if (n && (dk_pane_details(p, SLICE_MS, &row), !p->resort))
            changed(f, k ^ f->act);         /* sorted */
        else if (!n && (n = dk_pane_details(p, SLICE_MS, &row)) > 0)
            damage(f, k ^ f->act, HEAD + (int)row, n);
        return 1;
    }
    look_for_title(f);
    return look_at_files(f);
}

static void files_destroy(TuiWin *w)
{
    Files *f = (Files *)tui_win_data(w);

    dk_pane_free(&f->pane[0]);
    dk_pane_free(&f->pane[1]);
    mem_pfree(f);
}

static const TuiWinClass files_class = {
    "fileman", KC_FILES, MENU_FILES, files_paint, files_event, files_command,
    files_state, NULL, files_destroy, files_idle
};

/* ================= opening ================= */

static TuiWin *find_window(void)
{
    TuiWin *w;

    for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
        if (tui_win_class(w) == &files_class)
            break;
    return w;
}

int dk_files_busy(void)
{
    TuiWin *w = find_window();
    const Files *f;

    if (w == NULL)
        return 0;
    f = (const Files *)tui_win_data(w);
    return f->pane[0].reading || f->pane[1].reading || f->pane[0].parts ||
           f->pane[1].parts;
}

/* First directory of a new window: the one asked for, the setting home.dir
 * or the current one. Both panes start at the best of these that can be
 * read, the right one at the user's home. */
static int fill_panes(Files *f, const char *dir)
{
    char path[GUS_PATH_MAX], cwd[GUS_PATH_MAX];
    int r = os_getcwd(cwd, sizeof cwd);

    if (r != GE_OK)
        os_dir_home(cwd, sizeof cwd);
    if (dir == NULL)
        dir = app_setting("home.dir", cwd);
    r = dk_resolve(path, sizeof path, cwd, dir);
    if (r == GE_OK)
        r = dk_pane_list(&f->pane[0], path, NULL);
    if (r != GE_OK) {
        tui_error(tui_str(STR_CANNOT_DIR), r);
        r = dk_pane_list(&f->pane[0], cwd, NULL);
    }
    if (r != GE_OK)
        return r;
    if (os_dir_home(path, sizeof path) != GE_OK ||
        dk_resolve(path, sizeof path, cwd, path) != GE_OK)
        gus_strlcpy(path, f->pane[0].dir, sizeof path);
    if (strcmp(path, f->pane[0].dir) == 0 &&
        dk_pane_copy(&f->pane[1], &f->pane[0]))
        return GE_OK;
    if (dk_pane_list(&f->pane[1], path, NULL) != GE_OK)
        r = dk_pane_list(&f->pane[1], f->pane[0].dir, NULL);
    return r;
}

/* There is one file manager; asked for again it comes to the front, and
 * shows a directory if one was given. */
int dk_files_open(const char *dir)
{
    TuiWin *w = find_window();
    char trash[GUS_PATH_MAX], path[GUS_PATH_MAX];
    Files *f;
    int r;

    if (tui_cmd_now == CMD_DESK_TRASH && dir == NULL &&
        app_trash_dir(trash, sizeof trash) == GE_OK &&
        os_path_abs(path, sizeof path, trash) == GE_OK)
        dir = path;
    if (w != NULL) {
        tui_win_activate(w);
        if (dir != NULL)
            go_to((Files *)tui_win_data(w), dir);
        return GE_OK;
    }
    f = (Files *)mem_pcalloc(sizeof *f);
    r = f != NULL ? dk_pane_init(&f->pane[0]) : GE_NOMEM;
    if (r == GE_OK)
        r = dk_pane_init(&f->pane[1]);
    if (r == GE_OK)
        r = fill_panes(f, dir);
    if (r == GE_OK) {
        f->win = tui_win_open(&files_class, tui_str(STR_FILES_TITLE), 0, 0,
                              0, 0, TW_FRAME | TW_MOVABLE | TW_SIZABLE | TW_TICK, f);
        if (f->win == NULL)
            r = GE_NOMEM;
        else
            layout(f);
    }
    if (r != GE_OK) {
        if (f != NULL) {
            dk_pane_free(&f->pane[0]);
            dk_pane_free(&f->pane[1]);
            mem_pfree(f);
        }
        tui_error(tui_str(STR_CANNOT_DIR), r);
    }
    return r;
}
