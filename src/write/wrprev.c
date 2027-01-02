/* wrprev.c -- print preview (WR-6): one page at a time, drawn by the print
 * core into character cells.
 *
 * The layout is a job that stops when the page wanted is complete. Going to
 * the next page lets it go on, so pages come as fast as they are laid out;
 * an earlier page that is no longer kept needs a new job from the start.
 * After the page shown the job goes on to the next one, which is then ready
 * at once. The number of pages comes from the page table (wrpage.c). */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define KEPT 3                  /* pages kept, if there is memory */
#define LEAVE 49152UL           /* for the layout, if there is a third one */
#define ROW_H PR_PT(12)         /* height of a row of cells */
#define WIDE 116                /* columns that hold a line of small type */
#define MORE 24                 /* behind the page, for lines that do not fit */
#define SIDE 16                 /* columns to scroll sideways */
#define SLICE_LINES 3
#define QUIET_MS 1500           /* after a change of the text */
#define NO_PAGE 0xFFFFU

typedef struct Kept {
    u8 *ch;                     /* cells, then as many attributes */
    u16 page;                   /* index, NO_PAGE = empty */
    u16 no;                     /* its number, as printed */
    u8 used;                    /* columns up to its last character */
} Kept;

typedef struct Prev {
    struct Prev *next;
    TuiWin *win;
    WrDoc *d;
    WrLayout l;
    PrCells c;
    PrDriver drv;               /* pr_drv_cells, told which page is meant */
    u16 begun, no;              /* pages it began; number of the target */
    u32 of;                     /* `changes` of what is kept */
    u16 page;                   /* index of the page shown */
    u16 target;                 /* the one the job is drawing */
    u16 pages;                  /* 0: not known yet */
    i16 top, left;              /* first cell shown */
    u8 cols, rows;
    u8 page_cols;               /* of cols, the width of the page */
    u8 wide;
    u8 two_pass;
    u8 ready;                   /* the page shown is complete */
    u8 failed;
    Kept kept[KEPT];
} Prev;

static Prev *prevs;

static Kept *kept(Prev *p, u16 page)
{
    int i;

    for (i = 0; i < KEPT; i++)
        if (p->kept[i].page == page && p->kept[i].ch != NULL)
            return &p->kept[i];
    return NULL;
}

/* Number of the page shown; sections may count anew. */
static u16 number(Prev *p)
{
    const Kept *k = kept(p, p->page);

    return (u16)(k != NULL ? k->no : p->page + (u16)p->l.page.first_page);
}

/* The driver looks for a number, which several pages may have. */
static int begin_page(PrOut *o, u16 no)
{
    Prev *p;

    for (p = prevs; p != NULL && &p->c != (PrCells *)o->user; p = p->next)
        ;
    if (p != NULL) {
        p->c.want_page = (u16)(p->begun == p->target ? no : no + 1);
        if (p->begun == p->target)
            p->no = no;
        p->begun++;
    }
    return pr_drv_cells.begin_page(o, no);
}

static void show_title(Prev *p)
{
    char name[OS_NAME_MAX], title[90];

    wr_doc_name(p->d, name, sizeof name);
    if (p->pages)
        gus_fmt(title, sizeof title, tui_str(STR_WR_PREV_OF), name,
                (unsigned)number(p), (unsigned)p->pages);
    else
        gus_fmt(title, sizeof title, tui_str(STR_WR_PREV), name,
                (unsigned)number(p));
    tui_win_set_title(p->win, title);
}

static void show_all(Prev *p)
{
    int h = tui_win_height(p->win);

    show_title(p);
    tui_win_vscroll(p->win, (u32)p->top, (u32)GUS_MAX(p->rows - h, 0));
    tui_win_invalidate(p->win, 0, 0, 0, 0);
}

/* ================= the job ================= */

static void drop_pages(Prev *p)
{
    int i;

    for (i = 0; i < KEPT; i++)
        p->kept[i].page = NO_PAGE;
    p->ready = 0;
}

static void drop_job(Prev *p)
{
    wr_layout_end(&p->l);
    p->target = NO_PAGE;
}

/* Sizes the cells to paper and window. The cells of all pages go. */
static int set_cells(Prev *p)
{
    int w = GUS_MIN(tui_win_width(p->win), 160), i, cols;
    PrLen rows = p->l.page.height / ROW_H;
    u16 size;

    if (p->wide)
        w = GUS_MAX(w, WIDE);
    rows = GUS_MIN(GUS_MAX(rows, 10L), 100L);
    cols = GUS_MAX(w, GUS_MIN(w + MORE, WIDE + MORE));
    if (!p->wide)
        cols = GUS_MAX(w, WIDE);
    p->page_cols = (u8)w;
    if (cols == p->cols && (u8)rows == p->rows && p->kept[0].ch != NULL)
        return GE_OK;
    p->cols = (u8)cols;
    p->rows = (u8)rows;
    size = (u16)((u16)p->cols * p->rows * 2);
    for (i = 0; i < KEPT; i++) {
        mem_pfree(p->kept[i].ch);
        p->kept[i].ch = NULL;
    }
    drop_pages(p);
    for (i = 0; i < KEPT; i++)
        if (i < 2 || mem_avail() > size + LEAVE)
            p->kept[i].ch = (u8 *)mem_palloc(size);
    return p->kept[0].ch != NULL ? GE_OK : GE_NOMEM;
}

/* The place for a page to draw: an empty one, else the one farthest from
 * the page shown. */
static Kept *place_for(Prev *p, u16 page)
{
    Kept *best = NULL, *k;
    u16 away = 0, dist;
    int i;

    for (i = 0; i < KEPT; i++) {
        k = &p->kept[i];
        if (k->ch == NULL)
            continue;
        if (k->page == NO_PAGE)
            return k;
        dist = (u16)(k->page > p->page ? k->page - p->page
                                       : p->page - k->page);
        if (best == NULL || dist > away) {
            best = k;
            away = dist;
        }
    }
    return best != NULL && (page == p->page || best->page != p->page)
           ? best : NULL;
}

/* Gives the job a page to draw. */
static int aim(Prev *p, u16 page)
{
    Kept *k = place_for(p, page);
    u16 size = (u16)((u16)p->cols * p->rows);

    if (k == NULL)
        return GE_NOMEM;
    k->page = NO_PAGE;
    p->target = page;
    p->c.cols = p->cols;
    p->c.page = p->page_cols;
    p->c.rows = p->rows;
    p->c.ch = k->ch;
    p->c.attr = k->ch + size;
    memset(k->ch, ' ', size);
    memset(k->ch + size, 0, size);
    return GE_OK;
}

/* A job from the first page on that draws a page. */
static int begin(Prev *p, u16 page)
{
    WrDoc *d = p->d;
    int rc, flags;

    drop_job(p);
    p->drv = pr_drv_cells;
    p->drv.begin_page = begin_page;
    p->begun = 0;
    rc = wr_layout_begin(&p->l, d->tx, d->sheet, NULL);
    if (rc != GE_OK)
        return rc;
    wr_layout_path(&p->l, doc_path(d->doc));
    flags = wr_layout_flags(&p->l, d->tx, d);
    p->two_pass = (u8)(flags != 0);
    rc = set_cells(p);
    if (rc == GE_OK)
        rc = aim(p, page);
    if (rc == GE_OK)
        rc = pr_job_begin(&p->l.job, &p->l.src, &p->l.page, &p->drv,
                          NULL, &p->c, flags);
    return rc;
}

/* Pages the job has completed. */
static u16 done_pages(const Prev *p)
{
    if (p->l.job == NULL ||
        (p->two_pass && pr_job_pass(p->l.job) < 2))
        return 0;
    return pr_job_pages(p->l.job);
}

/* Columns of a page that hold something. */
static u8 used_cols(const Prev *p, const u8 *ch)
{
    const u16 size = (u16)((u16)p->cols * p->rows);
    u16 row, x, used = 0;

    for (row = 0; row < size; row += p->cols)
        for (x = p->cols; x > used; x--)
            if (ch[row + x - 1] != ' ') {
                used = x;
                break;
            }
    return (u8)used;
}

/* The page being drawn is complete. */
static void target_done(Prev *p)
{
    int i;

    for (i = 0; i < KEPT; i++)
        if (p->kept[i].ch == p->c.ch) {
            p->kept[i].page = p->target;
            p->kept[i].no = p->no;
            p->kept[i].used = used_cols(p, p->c.ch);
        }
    if (p->target == p->page) {
        p->ready = 1;
        show_all(p);
    }
    p->target = NO_PAGE;
}

/* Finds what is to be drawn next. Returns 0 if there is nothing to do. */
static int choose(Prev *p, int *rc)
{
    u16 next = (u16)(p->page + 1);

    *rc = GE_OK;
    /* A page that is begun must be finished: the driver goes on writing
     * into its cells. */
    if (p->target != NO_PAGE && (p->target == p->page || p->ready ||
                                 done_pages(p) == p->target))
        return 1;
    if (!p->ready) {
        if (p->l.job != NULL && done_pages(p) <= p->page)
            *rc = aim(p, p->page);
        else
            *rc = begin(p, p->page);
        return 1;
    }
    /* The next page, if the job has not passed it. */
    if (p->l.job == NULL || kept(p, next) != NULL || done_pages(p) > next ||
        (p->pages && next >= p->pages) || p->kept[1].ch == NULL)
        return 0;
    if (aim(p, next) != GE_OK)
        return 0;
    return 1;
}

/* The job has come to the end of the document. */
static void at_end(Prev *p)
{
    p->pages = pr_job_pages(p->l.job);
    if (p->target != NO_PAGE && p->target < p->pages)
        target_done(p);
    drop_job(p);
    if (p->page >= p->pages) {
        p->page = (u16)(p->pages - 1);
        p->ready = (u8)(kept(p, p->page) != NULL);
    }
    show_all(p);
}

static int work(Prev *p)
{
    int rc, i;

    if (p->failed || !choose(p, &rc))
        return 0;
    /* One line at a time: the job must stop between two pages. */
    for (i = 0; i < SLICE_LINES && rc >= GE_OK; i++) {
        rc = pr_job_step(p->l.job, 1);
        if (rc != GE_BUSY)
            break;
        if (p->target != NO_PAGE && done_pages(p) > p->target) {
            target_done(p);
            break;
        }
        rc = GE_OK;
    }
    if (rc == GE_BUSY || (rc == GE_OK && i == SLICE_LINES))
        return 1;
    if (rc == GE_OK) {
        at_end(p);
        return 1;
    }
    drop_job(p);
    p->failed = 1;
    show_all(p);
    return 0;
}

/* ================= moving about ================= */

static void go_page(Prev *p, u16 page)
{
    if (p->pages && page >= p->pages)
        page = (u16)(p->pages - 1);
    if (page == p->page)
        return;
    p->page = page;
    p->ready = (u8)(kept(p, page) != NULL);
    p->top = 0;
    show_all(p);
}

/* Shows the last page; its number must be found out first. */
static void go_last(Prev *p)
{
    if (!p->pages && wr_pages_wait(p->d) == GE_OK)
        p->pages = p->d->npages;
    if (p->pages)
        go_page(p, (u16)(p->pages - 1));
}

static void go_number(Prev *p, const TuiArg *arg)
{
    char buf[8];
    i32 no = arg->num;
    const i32 first = p->l.page.first_page;

    if (!arg->has_num) {
        gus_utoa(number(p), buf);
        if (tui_prompt(tui_str(STR_WR_GOTO), tui_str(STR_WR_GOTO_PAGE), buf,
                       sizeof buf) != IDOK)
            return;
        if (gus_atoi(buf, &no) == 0)
            no = -1;
    }
    no = no < 0 || no > 0x7FFF ? -1
         : wr_pages_valid(p->d) ? wr_page_numbered(p->d, (u16)no)
         : no - first;
    if (no < 0)
        tui_status_msg(tui_str(STR_WR_NO_PAGE));
    else
        go_page(p, (u16)no);
}

/* The farthest the page goes to the left: until its last column shows. */
static int most_left(Prev *p)
{
    const Kept *k = kept(p, p->page);

    return (k != NULL ? GUS_MAX(k->used, p->page_cols) : p->cols) -
           tui_win_width(p->win);
}

static void scroll(Prev *p, int dy, int dx)
{
    int h = tui_win_height(p->win);
    int top = GUS_MAX(GUS_MIN(p->top + dy, p->rows - h), 0);
    int left = GUS_MAX(GUS_MIN(p->left + dx, most_left(p)), 0);
    int was = p->top;

    if (left != p->left) {
        p->left = (i16)left;
        tui_win_invalidate(p->win, 0, 0, 0, 0);
    }
    if (top != was) {
        p->top = (i16)top;
        tui_win_scroll(p->win, 0, h, top - was);
        tui_win_vscroll(p->win, (u32)top, (u32)GUS_MAX(p->rows - h, 0));
    }
}

/* ================= the window class ================= */

/* Signs at the edges of a row where its text goes on. */
static void paint_cut(TuiWin *w, const Prev *p, const u8 *ch, int y)
{
    const int width = tui_win_width(w);
    int x;

    for (x = 0; x < p->left && ch[x] == ' '; x++)
        ;
    if (x < p->left)
        tw_put(w, 0, y, '<', tui_attr(TR_TEXT_MARK));
    for (x = p->left + width; x < p->cols && ch[x] == ' '; x++)
        ;
    if (x < p->cols)
        tw_put(w, width - 1, y, '>', tui_attr(TR_TEXT_MARK));
}

static void paint(TuiWin *w)
{
    Prev *p = (Prev *)tui_win_data(w);
    const Kept *k = p->ready ? kept(p, p->page) : NULL;
    int y, y1, x, n, width = tui_win_width(w), from;
    const u8 *ch, *at;
    u8 a;

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        x = 0;
        if (k == NULL && y == 1)
            x = tw_puts(w, 2, y, tui_str(p->failed ? STR_WR_PREV_FAILED
                                         : STR_WR_PREV_WAIT),
                        tui_attr(TR_TEXT)) + 2;
        if (x)
            tw_fill(w, 0, y, 2, 1, ' ', tui_attr(TR_TEXT));
        from = p->left;
        if (k != NULL && y + p->top < p->rows) {
            ch = k->ch + (u16)((u16)(y + p->top) * p->cols);
            at = ch + (u16)((u16)p->cols * p->rows);
            for (; x < width && from + x < p->cols; x += n) {
                a = at[from + x];
                for (n = 1; x + n < width && from + x + n < p->cols &&
                     at[from + x + n] == a; n++)
                    ;
                tw_putn(w, x, y, ch + from + x, n,
                        tui_text_attr((a & PR_R_BOLD ? TUI_TA_BOLD : 0) |
                                      (a & PR_R_ITALIC ? TUI_TA_ITALIC : 0) |
                                      (a & PR_R_UNDER ? TUI_TA_UNDER : 0) |
                                      (a & PR_R_STRIKE ? TUI_TA_DEL : 0)));
            }
        }
        if (x < width)
            tw_fill(w, x, y, width - x, 1, ' ', tui_attr(TR_TEXT));
        if (k != NULL && y + p->top < p->rows)
            paint_cut(w, p, k->ch + (u16)((u16)(y + p->top) * p->cols), y);
    }
}

/* Other cells: the page is drawn again. */
static void redraw(Prev *p)
{
    drop_job(p);
    drop_pages(p);
    p->failed = 0;
    show_all(p);
}

static int event(TuiWin *w, const TuiEvent *ev)
{
    static const u16 keys[] = { CMD_APP_HELP, CMD_PREVIEW_NEXT, CMD_PREVIEW_PREV, 0 };
    Prev *p = (Prev *)tui_win_data(w);

    if (ev->type == TUI_EV_FOCUS)
        app_hint(STR_WR_PREV_HINT, KC_PREVIEW, keys);
    if (ev->type == TUI_EV_BLUR)
        tui_status_hint("");
    if (ev->type == TUI_EV_RESIZE) {
        redraw(p);
        scroll(p, 0, 0);
        return 1;
    }
    if (ev->type == TUI_EV_KEY && ev->key == SK_ESC) {
        tui_cmd_post(CMD_WINDOW_CLOSE, 0);
        return 1;
    }
    return 0;
}

static int command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    Prev *p = (Prev *)tui_win_data(w);
    int h = tui_win_height(w);

    switch (cmd) {
    case CMD_PREVIEW_NEXT:
        if (p->pages && p->page + 1 >= p->pages)
            tui_status_msg(tui_str(STR_WR_LAST_PAGE));
        else
            go_page(p, (u16)(p->page + 1));
        return GE_OK;
    case CMD_PREVIEW_PREV:
        if (p->page > 0)
            go_page(p, (u16)(p->page - 1));
        return GE_OK;
    case CMD_PREVIEW_FIRST:
        go_page(p, 0);
        return GE_OK;
    case CMD_PREVIEW_LAST:
        go_last(p);
        return GE_OK;
    case CMD_PREVIEW_GOTO:
        go_number(p, arg);
        return GE_OK;
    case CMD_PREVIEW_WIDE:
        p->wide ^= 1;
        p->left = 0;
        redraw(p);
        return GE_OK;
    case CMD_EDIT_UP:
        scroll(p, -1, 0);
        return GE_OK;
    case CMD_EDIT_DOWN:
        scroll(p, 1, 0);
        return GE_OK;
    case CMD_EDIT_LEFT:
        scroll(p, 0, -SIDE);
        return GE_OK;
    case CMD_EDIT_RIGHT:
        scroll(p, 0, SIDE);
        return GE_OK;
    case CMD_EDIT_HOME:
        scroll(p, 0, -p->cols);
        return GE_OK;
    case CMD_EDIT_END:
        scroll(p, 0, p->cols);
        return GE_OK;
    case CMD_EDIT_PAGEDOWN:
        if (p->top + h < p->rows)
            scroll(p, h - 1, 0);
        else
            return command(w, CMD_PREVIEW_NEXT, arg);
        return GE_OK;
    case CMD_EDIT_PAGEUP:
        if (p->top > 0) {
            scroll(p, 1 - h, 0);
        } else if (p->page > 0) {
            go_page(p, (u16)(p->page - 1));
            scroll(p, p->rows, 0);
        }
        return GE_OK;
    case CMD_FILE_PRINT:
        if (wr_win_of(p->d) != NULL)
            wr_print_dialog(wr_win_of(p->d));
        return GE_OK;
    }
    return GE_UNSUPPORTED;
}

static u8 cmd_state(TuiWin *w, u16 cmd)
{
    const Prev *p = (const Prev *)tui_win_data(w);

    switch (cmd) {
    case CMD_PREVIEW_NEXT:
        return (u8)(!p->pages || p->page + 1 < p->pages ? TUI_CS_ENABLED : 0);
    case CMD_PREVIEW_PREV:
        return (u8)(p->page > 0 ? TUI_CS_ENABLED : 0);
    case CMD_PREVIEW_WIDE:
        return (u8)(TUI_CS_ENABLED | (p->wide ? TUI_CS_CHECKED : 0));
    case CMD_PREVIEW_FIRST:
    case CMD_PREVIEW_LAST:
    case CMD_PREVIEW_GOTO:
    case CMD_EDIT_UP:
    case CMD_EDIT_DOWN:
    case CMD_EDIT_LEFT:
    case CMD_EDIT_RIGHT:
    case CMD_EDIT_HOME:
    case CMD_EDIT_END:
    case CMD_EDIT_PAGEUP:
    case CMD_EDIT_PAGEDOWN:
    case CMD_FILE_PRINT:
        return TUI_CS_ENABLED;
    }
    return TUI_CS_UNKNOWN;
}

static int idle(TuiWin *w)
{
    Prev *p = (Prev *)tui_win_data(w);
    WrDoc *d = p->d;

    if (p->of != d->changes) {
        drop_job(p);            /* it must not touch the changed text */
        if (d->edited || tui_clock() - d->edit_at < QUIET_MS)
            return 0;
        p->of = d->changes;
        p->pages = 0;
        redraw(p);
    }
    if (!p->pages && wr_pages_valid(d)) {
        p->pages = d->npages;
        if (p->page >= p->pages)
            go_page(p, (u16)(p->pages - 1));
        show_title(p);
    }
    return work(p);
}

static void destroy(TuiWin *w)
{
    Prev *p = (Prev *)tui_win_data(w), **q;
    int i;

    for (q = &prevs; *q != p; q = &(*q)->next)
        ;
    *q = p->next;
    p->d->preview = NULL;
    drop_job(p);
    for (i = 0; i < KEPT; i++)
        mem_pfree(p->kept[i].ch);
    mem_pfree(p);
}

static const TuiWinClass preview_class = {
    "write.preview", KC_PREVIEW, MENU_PREVIEW, paint, event, command,
    cmd_state, NULL, destroy, idle
};

int wr_preview(WrDoc *d)
{
    Prev *p;
    WrWin *w = wr_win_of(d);
    ScrRect a;
    EdInfo in;

    for (p = prevs; p != NULL; p = p->next)
        if (p->d == d) {
            tui_win_activate(p->win);
            return GE_OK;
        }
    p = (Prev *)mem_pcalloc(sizeof *p);
    if (p == NULL)
        return GE_NOMEM;
    p->d = d;
    p->of = d->changes;
    (void)gss_page_setup(d->tx, &p->l.page, "");
    /* Starts with the page of the cursor. */
    if (w != NULL && wr_pages_valid(d)) {
        ed_info(w->v, &in);
        p->page = wr_page_index(d, in.para, in.pos - in.para_pos);
        p->pages = d->npages;
    }
    p->target = NO_PAGE;
    drop_pages(p);
    tui_work_area(&a);          /* a page needs all the room there is */
    p->win = tui_win_open(&preview_class, "", a.x0, a.y0, a.x1 - a.x0,
                          a.y1 - a.y0, TW_DOC, p);
    if (p->win == NULL) {
        mem_pfree(p);
        return GE_NOMEM;
    }
    p->next = prevs;
    prevs = p;
    d->preview = p->win;
    show_all(p);
    return GE_OK;
}

void wr_preview_close(const WrDoc *d)
{
    Prev *p, *next;

    for (p = prevs; p != NULL; p = next) {
        next = p->next;
        if (p->d == d)
            (void)tui_win_close(p->win);
    }
}
