/* dksearch.c -- Find in Files (DK-7): the dialog and the window with what
 * the search (gusfind.h) has found. The search goes on in idle time, also
 * while the user works in another window.
 *
 * A hit is opened with the commands of the module: edit.goto "par N" and
 * edit.find TEXT. So nothing had to be added to the contract of modules. */
#include "gus.h"
#include "guscore.h"
#include "app_int.h"
#include "desk_int.h"
#include "gusdoc.h"
#include "gusfind.h"
#include "gusres.h"
#include <string.h>

#define HITS 500                /* kept */
#define PER_FILE 100
#define BLOCK 16384U            /* memory for them: */
#define BLOCKS 6
#define NAME_W 14               /* cells of the file's name */
#define PARA_W 6
#define TEXT_X (NAME_W + PARA_W + 3)
#define TOP 1                   /* row of the first hit */

/* A hit in a block; then its snippet. The path of a file precedes its first
 * hit. A place is block * 8192 + offset / 2. */
typedef struct Rec {
    u32 para;
    u16 path;                   /* place */
    u16 col, len;
    u8 exact, at, n, chars;     /* chars: of the snippet with its NUL */
} Rec;

typedef struct Found {
    TuiWin *win;
    Find *find;                 /* NULL: at its end */
    FindQuery q;
    FindStats st;
    u8 stopped, full;
    MemH block[BLOCKS];
    u8 nblock;
    u16 used;                   /* of the last block */
    u16 path;                   /* place of the path added last */
    u16 count, cur, top;
    u16 rec[HITS];              /* places */
    char of[GUS_PATH_MAX], title[APP_TITLE_MAX];    /* of the last row */
} Found;

static Found *found;            /* NULL if there is no window */

/* What the dialog was left with. */
typedef struct Form {
    char text[FIND_TEXT], name[40], exts[40], from[11], to[11];
    char dir[GUS_PATH_MAX];
    u16 flags;
} Form;
static Form *form;              /* from app_kept() while the dialog is in use */

/* ================= the hits ================= */

/* Copies n bytes from a place. */
static void fetch(const Found *f, u16 place, void *to, u16 n)
{
    const MemH h = f->block[place >> 13];

    memcpy(to, (const u8 *)mem_lock(h) + (u16)((place & 8191) << 1), n);
    mem_unlock(h);
}

/* Room for n bytes: a place, or -1. */
static i32 room(Found *f, u16 n)
{
    u16 at;

    n = (u16)((n + 3) & ~3);
    if (f->nblock == 0 || f->used + n > BLOCK) {
        if (f->nblock == BLOCKS)
            return -1;
        f->block[f->nblock] = mem_alloc(BLOCK);
        if (f->block[f->nblock] == 0)
            return -1;
        f->nblock++;
        f->used = 0;
    }
    at = f->used;
    f->used = (u16)(at + n);
    return ((i32)(f->nblock - 1) << 13) + (at >> 1);
}

static i32 store(Found *f, const void *head, u16 nhead, const char *s)
{
    const u16 n = (u16)(strlen(s) + 1);
    const i32 at = room(f, (u16)(nhead + n));
    u8 *p;

    if (at >= 0) {
        p = (u8 *)mem_lock(f->block[f->nblock - 1]) +
            (u16)(((u16)at & 8191) << 1);
        memcpy(p, head, nhead);
        memcpy(p + nhead, s, n);
        mem_unlock(f->block[f->nblock - 1]);
    }
    return at;
}

static void get_rec(const Found *f, u16 i, Rec *r)
{
    fetch(f, f->rec[i], r, sizeof *r);
}

static void get_snip(const Found *f, u16 i, const Rec *r, char *snip)
{
    char buf[sizeof(Rec) + FIND_SNIP];

    fetch(f, f->rec[i], buf, (u16)(sizeof *r + r->chars));
    memcpy(snip, buf + sizeof *r, r->chars);
}

/* The path at a place. It may be shorter than what is copied. */
static void get_path(const Found *f, u16 place, char *path)
{
    const u16 at = (u16)((place & 8191) << 1);

    fetch(f, place, path, (u16)GUS_MIN(BLOCK - at, GUS_PATH_MAX));
}

/* 0 if there is no room for another hit. */
static int add(Found *f, const FindHit *h)
{
    char path[GUS_PATH_MAX];
    Rec r;
    i32 at;

    if (f->count == HITS)
        return 0;
    if (f->count > 0)
        get_path(f, f->path, path);
    if (f->count == 0 || strcmp(path, find_path(f->find)) != 0) {
        at = store(f, "", 0, find_path(f->find));
        if (at < 0)
            return 0;
        f->path = (u16)at;
    }
    memset(&r, 0, sizeof r);
    r.para = h->para;
    r.path = f->path;
    r.col = h->col;
    r.len = h->len;
    r.exact = h->exact;
    r.at = h->at;
    r.n = h->n;
    r.chars = (u8)(strlen(h->snip) + 1);
    at = store(f, &r, sizeof r, h->snip);
    if (at < 0)
        return 0;
    f->rec[f->count++] = (u16)at;
    return 1;
}

static void clear(Found *f)
{
    find_end(f->find);
    f->find = NULL;
    while (f->nblock > 0)
        mem_free(f->block[--f->nblock]);
    f->count = f->cur = f->top = 0;
    f->stopped = f->full = 0;
}

/* ================= the window ================= */

static int list_rows(const Found *f)
{
    return GUS_MAX(tui_win_height(f->win) - TOP - 2, 1);
}

static void show_cursor(Found *f)
{
    tui_win_cursor(f->win, 0, TOP + f->cur - f->top,
                   !scr_caps()->hide_cursor);
    tui_win_vscroll(f->win, f->cur, f->count > 0 ? f->count - 1U : 0);
}

/* Highlights hit i. */
static void go(Found *f, i32 i)
{
    const int rows = list_rows(f);
    const u16 was = f->cur, top = f->top;
    Rec a, b;

    i = GUS_MIN(i, (i32)f->count - 1);
    f->cur = (u16)GUS_MAX(i, 0);
    if (f->cur < f->top)
        f->top = f->cur;
    else if (f->cur >= f->top + rows)
        f->top = (u16)(f->cur - rows + 1);
    if (f->top != top)
        tui_win_scroll(f->win, TOP, TOP + rows, (int)f->top - (int)top);
    if (f->cur != was) {
        tui_win_invalidate(f->win, 0, TOP + was - f->top, NAME_W, 1);
        tui_win_invalidate(f->win, 0, TOP + f->cur - f->top, NAME_W, 1);
        get_rec(f, was, &a);
        get_rec(f, f->cur, &b);
        if (a.path != b.path)
            tui_win_invalidate(f->win, 0, tui_win_height(f->win) - 1, 0, 1);
    }
    show_cursor(f);
}

static void paint_state(Found *f, int width)
{
    char buf[140];
    u16 n;

    n = gus_fmt(buf, sizeof buf,
                tui_str((u16)(f->full ? STR_FI_FULL :
                              f->find == NULL ? STR_FI_DONE :
                              f->stopped ? STR_FI_STOP : STR_FI_RUN)),
                f->count, (unsigned long)f->st.files);
    if (f->st.failed)
        n = (u16)(n + gus_fmt(buf + n, (u16)(sizeof buf - n),
                              tui_str(STR_FI_FAILED), f->st.failed));
    if (f->st.skipped)
        n = (u16)(n + gus_fmt(buf + n, (u16)(sizeof buf - n),
                              tui_str(STR_FI_SKIPPED), f->st.skipped));
    if (f->st.spared)
        gus_fmt(buf + n, (u16)(sizeof buf - n), tui_str(STR_FI_INDEX),
                (unsigned long)f->st.spared);
    dk_cell(f->win, 0, 0, width, buf, tui_attr(TR_HEADING),
            tui_attr(TR_TEXT));
}

static void paint_hit(Found *f, u16 i, int y, int width)
{
    char path[GUS_PATH_MAX], snip[FIND_SNIP], num[16];
    const ScrAttr text = tui_attr(TR_TEXT);
    int k, w = width - TEXT_X;
    Rec r;

    get_rec(f, i, &r);
    get_path(f, r.path, path);
    get_snip(f, i, &r, snip);
    dk_cell(f->win, 0, y, NAME_W, os_path_base(path),
            tui_attr(i == f->cur ? TR_TEXT_SEL : TR_TEXT),
            i == f->cur ? dk_attr(TR_TEXT_SEL, TR_TEXT) : text);
    tw_fill(f->win, NAME_W, y, TEXT_X - NAME_W, 1, ' ', text);
    if (r.para == 0) {          /* only the file: the rest of the path */
        k = (int)(os_path_base(path) - path);
        path[k > 1 ? k - 1 : k] = 0;
        dk_cell(f->win, TEXT_X, y, w, os_path_show(path), text, text);
        return;
    }
    gus_fmt(num, sizeof num, "%*lu", PARA_W, (unsigned long)r.para);
    tw_puts(f->win, NAME_W + 1, y, num, tui_attr(TR_TEXT_DIM));
    dk_cell(f->win, TEXT_X, y, w, snip, text, text);
    k = GUS_MIN((int)r.n, w - 1 - (int)r.at);
    if (k > 0)
        tw_putn(f->win, TEXT_X + r.at, y, (const u8 *)snip + r.at, k,
                tui_text_attr(TUI_TA_BOLD));
}

static void found_paint(TuiWin *w)
{
    Found *f = (Found *)tui_win_data(w);
    const int width = tui_win_width(w), last = tui_win_height(w) - 1;
    char path[GUS_PATH_MAX];
    int y, y1, i;
    Rec r;

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        i = f->top + y - TOP;
        if (y == 0) {
            paint_state(f, width);
        } else if (y == last - 1) {
            tw_fill(w, 0, y, width, 1, SG_HLINE, tui_attr(TR_TEXT_DIM));
        } else if (y < last && i < (int)f->count) {
            paint_hit(f, (u16)i, y, width);
        } else if (y == last && f->count > 0) {
            get_rec(f, f->cur, &r);
            get_path(f, r.path, path);
            if (strcmp(f->of, path) != 0) {     /* its title, read once */
                gus_strlcpy(f->of, path, sizeof f->of);
                (void)app_title(path, f->title, sizeof f->title);
            }
            (void)os_path_show(path);
            if (f->title[0]) {
                gus_strlcat(path, " - ", sizeof path);
                gus_strlcat(path, f->title, sizeof path);
            }
            dk_cell(w, 0, y, width, path, tui_attr(TR_TEXT),
                    tui_attr(TR_TEXT));
        } else {
            tw_fill(w, 0, y, width, 1, ' ', tui_attr(TR_TEXT));
        }
    }
}

static void state_changed(Found *f)
{
    if (f->find != NULL)
        find_stats(f->find, &f->st);
    tui_win_invalidate(f->win, 0, 0, 0, 1);
}

/* One slice of the search. */
static int work(Found *f)
{
    TuiWin *const w = f->win;
    char buf[160];
    FindHit hit;
    int rc, y;

    rc = find_next(f->find, FIND_SLICE_MS, &hit);
    if (rc == GE_BUSY)
        return 1;
    if (rc == GE_OK) {
        if (add(f, &hit)) {
            y = TOP + f->count - 1 - f->top;
            if (y < TOP + list_rows(f))
                tui_win_invalidate(w, 0, y, 0, 1);
            if (f->count == 1) {
                tui_win_invalidate(w, 0, tui_win_height(w) - 1, 0, 1);
                state_changed(f);
                show_cursor(f);
            }
            return 1;
        }
        f->full = 1;
    }
    state_changed(f);
    find_end(f->find);
    f->find = NULL;
    gus_fmt(buf, sizeof buf, tui_str(STR_FI_ENDED),
            f->q.text[0] ? f->q.text : f->q.name, f->count);
    if (w == tui_win_active())
        app_note_keep(buf);
    else
        app_notify(buf);
    show_cursor(f);
    return 0;
}

/* This and found_event stay resident (tools/mk/ovl.hot): they are called while
 * the window is open and nothing happens. */
static int found_idle(TuiWin *w)
{
    Found *f = (Found *)tui_win_data(w);

    return f->find != NULL && !f->stopped ? work(f) : 0;
}

/* ================= opening a hit ================= */

static void do_cmd(u16 cmd, const char *arg)
{
    TuiArg a;

    memset(&a, 0, sizeof a);
    a.str = arg;
    tui_cmd(cmd, &a);
}

/* A record file: the tool that shows it finds the text once more. */
static int show_record(const char *path, const FindHit *h)
{
    static const struct {
        const char *name;
        u16 cmd;
    } tools[] = {
        { "cards", CMD_CARDS_FIND }, { "cal", CMD_CAL_FIND },
        { "plan", CMD_PLAN_FIND }
    };
    const char *name = tui_win_class(tui_win_active())->name;
    char text[FIND_SNIP];
    u16 i;

    (void)path;
    memcpy(text, h->snip + h->at, h->n);
    text[h->n] = 0;
    for (i = 0; i < GUS_COUNT(tools); i++)
        if (strcmp(tools[i].name, name) == 0)
            do_cmd(tools[i].cmd, text);
    return GE_OK;
}

static const FindType records = { "grf", find_grf_line, show_record };

/* Goes to the hit in the document that was just opened. In a file that is
 * converted on opening the paragraphs are not those counted here, so there
 * it is the first occurrence of the text. */
static void go_to(const char *path, const FindHit *h)
{
    const FindType *t = find_type_of(path);
    char text[FIND_SNIP + 4];
    const int own = gus_stricmp(os_path_ext(path), "gw") == 0;

    if (h->para == 0)
        return;
    if (t != NULL && t->show != NULL) {
        t->show(path, h);
        return;
    }
    if (own || t != NULL) {
        gus_fmt(text, sizeof text, "par %lu", (unsigned long)h->para);
        do_cmd(CMD_EDIT_GOTO, text);
    } else {
        do_cmd(CMD_EDIT_TOP, NULL);
    }
    memcpy(text, h->snip + h->at, h->n);
    text[h->n] = 0;
    /* Not if it has marks of Markdown in it, or was cut. */
    if (h->n == h->len && (own ? h->exact : text[strcspn(text, "*_`\\")] == 0))
        do_cmd(CMD_EDIT_FIND, text);
}

static int open_hit(Found *f)
{
    char path[GUS_PATH_MAX];
    const GusModule *notes = app_module("notes");
    FindHit h;
    Rec r;
    int rc;

    if (f->count == 0)
        return GE_NOTFOUND;
    get_rec(f, f->cur, &r);
    get_path(f, r.path, path);
    get_snip(f, f->cur, &r, h.snip);
    h.para = r.para;
    h.col = r.col;
    h.len = r.len;
    h.exact = r.exact;
    h.at = r.at;
    h.n = r.n;
    rc = notes != NULL && app_is_note(path) ? app_open_in(notes, path)
                                        : app_open(path);
    if (rc == GE_OK && tui_win_active() != f->win)
        go_to(path, &h);
    return rc;
}

/* ================= input ================= */

static int found_command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    Found *f = (Found *)tui_win_data(w);
    char path[GUS_PATH_MAX];
    Rec r;

    (void)arg;
    switch (cmd) {
    case CMD_EDIT_UP:
        go(f, (i32)f->cur - 1);
        return GE_OK;
    case CMD_EDIT_DOWN:
        go(f, (i32)f->cur + 1);
        return GE_OK;
    case CMD_EDIT_PAGEUP:
        go(f, (i32)f->cur - list_rows(f));
        return GE_OK;
    case CMD_EDIT_PAGEDOWN:
        go(f, (i32)f->cur + list_rows(f));
        return GE_OK;
    case CMD_EDIT_TOP:
        go(f, 0);
        return GE_OK;
    case CMD_EDIT_BOTTOM:
        go(f, f->count);
        return GE_OK;
    case CMD_FOUND_OPEN:
        return open_hit(f);
    case CMD_FOUND_VIEW:
        if (f->count == 0)
            return GE_NOTFOUND;
        get_rec(f, f->cur, &r);
        get_path(f, r.path, path);
        return desk_view(path);
    case CMD_FOUND_STOP:
        f->stopped = (u8)(f->find != NULL && !f->stopped);
        state_changed(f);
        return GE_OK;
    }
    return GE_UNSUPPORTED;
}

static u8 found_state(TuiWin *w, u16 cmd)
{
    const Found *f = (const Found *)tui_win_data(w);

    switch (cmd) {
    case CMD_FOUND_OPEN:
    case CMD_FOUND_VIEW:
        return (u8)(f->count > 0 ? TUI_CS_ENABLED : 0);
    case CMD_FOUND_STOP:
        return (u8)(f->find != NULL ? TUI_CS_ENABLED : 0);
    case CMD_EDIT_TOP:
    case CMD_EDIT_BOTTOM:
        return TUI_CS_ENABLED;
    }
    return TUI_CS_UNKNOWN;
}

static int handle_event(Found *f, const TuiEvent *ev)
{
    static const u16 hints[] = {
        CMD_FOUND_VIEW, CMD_FOUND_STOP, CMD_DESK_SEARCH, 0
    };
    const int y = ev->y - TOP;

    switch (ev->type) {
    case TUI_EV_FOCUS:
        dk_hint(STR_FI_HINT, KC_FOUND, hints);
        break;
    case TUI_EV_BLUR:
        tui_status_hint("");
        break;
    case TUI_EV_RESIZE:
        go(f, f->cur);
        break;
    case TUI_EV_TICK:
        if (f->find != NULL && !f->stopped)
            state_changed(f);
        break;
    case TUI_EV_MOUSE:
        if (ev->mouse == SM_PRESS && ev->button == 1 && y >= 0 &&
            y < list_rows(f) && f->top + y < (int)f->count) {
            if (f->top + y == (int)f->cur && tui_twice)
                open_hit(f);
            else
                go(f, f->top + y);
        }
        return 1;
    }
    return 0;
}

static int found_event(TuiWin *w, const TuiEvent *ev)
{
    Found *f = (Found *)tui_win_data(w);

    if (ev->type == TUI_EV_TICK && (f->find == NULL || f->stopped))
        return 0;
    return handle_event(f, ev);
}

static void found_destroy(TuiWin *w)
{
    (void)w;
    clear(found);
    mem_pfree(found);
    found = NULL;
}

static const TuiWinClass found_class = {
    "search", KC_FOUND, MENU_DESK, found_paint, found_event, found_command,
    found_state, NULL, found_destroy, found_idle
};

int dk_search_busy(void)
{
    return found != NULL && found->find != NULL && !found->stopped;
}

/* ================= starting ================= */

/* "2026-12-31" as a time; days is added. 0: empty, GE_FORMAT: wrong. */
static int parse_date(const char *s, int days, u32 *t)
{
    i32 v[3];
    int i, n;

    *t = 0;
    if (*s == 0)
        return GE_OK;
    for (i = 0; i < 3; i++) {
        n = gus_atoi(s, &v[i]);
        if (n == 0 || v[i] <= 0 || s[n] != (i < 2 ? '-' : 0))
            return GE_FORMAT;
        s += n + 1;
    }
    if (v[0] < 1970 || v[0] > 2099 || v[1] > 12 ||
        v[2] > gus_days_in_month((int)v[0], (int)v[1]))
        return GE_FORMAT;
    *t = (u32)(gus_days_from_civil((int)v[0], (int)v[1], (int)v[2]) + days) *
         86400UL;
    *t -= (u32)os_tz_offset(*t);
    return GE_OK;
}

static void make_query(FindQuery *q)
{
    memset(q, 0, sizeof *q);
    gus_strlcpy(q->text, form->text, sizeof q->text);
    gus_strlcpy(q->name, form->name, sizeof q->name);
    gus_strlcpy(q->exts, form->exts, sizeof q->exts);
    q->flags = form->flags;
    q->per_file = PER_FILE;
    parse_date(form->from, 0, &q->from);
    parse_date(form->to, 1, &q->to);
}

/* The directories: the one asked for, or that of the setting home.dir (else
 * the user's own) and that of the suite. */
static int begin(Find **out, const FindQuery *q)
{
    char dir[2][GUS_PATH_MAX], cwd[GUS_PATH_MAX];
    const char *roots[2];
    int n = 1, rc = os_getcwd(cwd, sizeof cwd);

    if (rc != GE_OK)
        return rc;
    if (form->dir[0]) {
        rc = dk_resolve(dir[0], sizeof dir[0], cwd, form->dir);
    } else {
        rc = os_dir_home(dir[1], sizeof dir[1]);
        if (rc == GE_OK)
            rc = dk_resolve(dir[0], sizeof dir[0], cwd,
                            app_setting("home.dir", dir[1]));
        if (rc == GE_OK && os_dir_data(dir[1], sizeof dir[1]) == GE_OK &&
            dk_resolve(dir[1], sizeof dir[1], cwd, dir[1]) == GE_OK)
            n = 2;
    }
    roots[0] = dir[0];
    roots[1] = dir[1];
    if (rc != GE_OK)
        return rc;
    /* The search reads the files, and one saved just now may not be complete.
     * If the user does not want to wait, it finds what was there before. */
    (void)doc_finish_all();
    return find_begin(out, q, roots, n);
}

void dk_find_types(void)
{
    int i;

    (void)find_type_add(&records);
    for (i = 0; gus_modules[i]->name != NULL; i++)
        if (app_module_creates(gus_modules[i]))
            app_module_use(gus_modules[i]);
}

static int start(const FindQuery *q)
{
    Found *f = found;
    Find *find;
    char title[FIND_TEXT + 20];
    int rc;

    /* The modules teach the search their files when they are initialised. */
    dk_find_types();
#ifdef GUS_FULL
    dk_index_use();
#endif
    if (f != NULL)
        clear(f);               /* its memory may be needed */
    rc = begin(&find, q);
#ifdef GUS_FULL
    find_index_set(NULL, NULL); /* it has been opened */
#endif
    if (rc != GE_OK) {
        if (rc == GE_FORMAT)
            tui_msgbox(tui_str(STR_FI_TITLE), tui_str(STR_FI_BAD_RE),
                       TUI_MB_OK | TUI_MB_ERROR);
        else
            tui_error(tui_str(STR_FI_CANNOT), rc);
        if (f != NULL)
            tui_win_invalidate(f->win, 0, 0, 0, 0);
        return rc;
    }
    if (f == NULL) {
        f = (Found *)mem_pcalloc(sizeof *f);
        if (f != NULL)
            f->win = tui_win_open(&found_class, tui_str(STR_FI_TITLE), 0, 0,
                                  0, 0, TW_DOC | TW_TICK | TW_ZOOMED, f);
        if (f == NULL || f->win == NULL) {
            mem_pfree(f);
            find_end(find);
            tui_error(tui_str(STR_FI_CANNOT), GE_NOMEM);
            return GE_NOMEM;
        }
        found = f;
    }
    f->find = find;
    f->q = *q;
    memset(&f->st, 0, sizeof f->st);
    gus_fmt(title, sizeof title, "%s: %s",
            tui_str((u16)(q->text[0] ? STR_FI_TITLE : STR_FI_NAMES)),
            q->text[0] ? q->text : q->name);
    tui_win_set_title(f->win, title);
    tui_win_invalidate(f->win, 0, 0, 0, 0);
    tui_win_activate(f->win);
    show_cursor(f);
    return GE_OK;
}

static void read_form(TuiDlg *d)
{
    const int how = tui_dlg_get_radio(d, ID_FI_WORDS);

    tui_dlg_get_text(d, ID_FI_TEXT, form->text, sizeof form->text);
    tui_dlg_get_text(d, ID_FI_NAME, form->name, sizeof form->name);
    tui_dlg_get_text(d, ID_FI_EXTS, form->exts, sizeof form->exts);
    tui_dlg_get_text(d, ID_FI_FROM, form->from, sizeof form->from);
    tui_dlg_get_text(d, ID_FI_TO, form->to, sizeof form->to);
    tui_dlg_get_text(d, ID_FI_DIR, form->dir, sizeof form->dir);
    form->flags = (u16)((how == ID_FI_REGEX ? FQ_REGEX :
                        how == ID_FI_PHRASE ? FQ_PHRASE : 0) |
                       (tui_dlg_get_check(d, ID_FI_CASE) ? FQ_CASE : 0) |
                       (tui_dlg_get_check(d, ID_FI_WORD) ? FQ_WORD : 0));
}

static int dialog(TuiDlg *d, int msg, int id, void *ctx)
{
    FindQuery *q = (FindQuery *)ctx;
    char text[4], name[4], from[11], to[11];
    u16 wrong = 0;
    u32 t;

    if (msg == TUI_DM_INIT) {
        tui_dlg_set_text(d, ID_FI_TEXT, form->text);
        tui_dlg_set_text(d, ID_FI_NAME, form->name);
        tui_dlg_set_text(d, ID_FI_EXTS, form->exts);
        tui_dlg_set_text(d, ID_FI_FROM, form->from);
        tui_dlg_set_text(d, ID_FI_TO, form->to);
        tui_dlg_set_text(d, ID_FI_DIR, form->dir);
        tui_dlg_set_radio(d, form->flags & FQ_REGEX ? ID_FI_REGEX :
                          form->flags & FQ_PHRASE ? ID_FI_PHRASE
                                                 : ID_FI_WORDS);
        tui_dlg_set_check(d, ID_FI_CASE, form->flags & FQ_CASE);
        tui_dlg_set_check(d, ID_FI_WORD, form->flags & FQ_WORD);
        return 0;
    }
    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    /* What is wrong is not kept. */
    tui_dlg_get_text(d, ID_FI_TEXT, text, sizeof text);
    tui_dlg_get_text(d, ID_FI_NAME, name, sizeof name);
    tui_dlg_get_text(d, ID_FI_FROM, from, sizeof from);
    tui_dlg_get_text(d, ID_FI_TO, to, sizeof to);
    if (parse_date(from, 0, &t) != GE_OK || parse_date(to, 1, &t) != GE_OK)
        wrong = STR_FI_BAD_DATE;
    else if (!text[0] && !name[0] && !from[0] && !to[0])
        wrong = STR_FI_NOTHING;
    if (wrong != 0) {
        tui_msgbox(tui_str(STR_FI_TITLE), tui_str(wrong), TUI_MB_OK);
        return 1;
    }
    read_form(d);
    make_query(q);
    return 0;
}

int desk_search(const char *dir, const char *text)
{
    FindQuery *q;
    const char *topic;
    TuiDlg *d;
    int id, rc;

    form = (Form *)app_kept(KEPT_SEARCH, sizeof *form, tui_str(STR_FI_CANNOT));
    if (form == NULL)
        return GE_NOMEM;
    q = (FindQuery *)mem_palloc(sizeof *q);
    d = NULL;
    if (dir != NULL)
        gus_strlcpy(form->dir, dir, sizeof form->dir);
    if (q != NULL && text != NULL) {
        gus_strlcpy(form->text, text, sizeof form->text);
        form->name[0] = form->exts[0] = form->from[0] = form->to[0] = 0;
        form->flags = 0;
        make_query(q);
        rc = start(q);
        mem_pfree(q);
        return rc;
    }
    if (q != NULL)
        d = tui_dlg_create(DLG_SEARCH, dialog, q);
    if (d == NULL) {
        mem_pfree(q);
        tui_error(tui_str(STR_FI_CANNOT), GE_NOMEM);
        return GE_NOMEM;
    }
    topic = tui_help_context("search");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_free(d);
    rc = id == IDOK ? start(q) : GE_CANCEL;
    mem_pfree(q);
    return rc;
}
