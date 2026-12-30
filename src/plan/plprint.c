/* plprint.c -- lists, boards and time charts on paper (PL-12). What is
 * printed is what the view shows; a chart has the time of all its tasks. */
#include "pl_int.h"
#include "gusdate.h"
#include "appprint.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define TEXT_MAX 900            /* of a paragraph */
#define RUN_MAX 500
#define SIZE PR_PT(9)
#define LEADING PR_PT(12)
#define SMALL PR_PT(8)          /* the letters of a chart */

enum { S_TITLE, S_HEAD, S_ROWS };

typedef struct Print {
    RecSet *s;
    PlMap m;
    PlShow show;
    RecView *v[PL_STATES];
    PrLen width;                /* of the text on a page */
    PlScale scale;
    u8 head;                    /* characters of the titles in a chart */
    u8 lines;                   /* for a line printer */
    u8 state;
    u8 bold;
    u16 row, rows;
    u16 at, len;
    char text[TEXT_MAX];
} Print;

static int rewind_source(void *ctx)
{
    Print *p = (Print *)ctx;

    p->row = 0;
    p->state = S_TITLE;
    p->at = p->len = 0;
    return GE_OK;
}

/* Adds a cell of a table, with a tab before all but the first. */
static void add_cell(Print *p, const char *s)
{
    if (p->len > 0 && p->len + 1U < TEXT_MAX)
        p->text[p->len++] = '\t';
    for (; *s && p->len + 1U < TEXT_MAX; s++)
        p->text[p->len++] = *s == '\t' || *s == '\n' ? ' ' : *s;
}

/* Line i of a string of the resources. */
static void add_line(Print *p, u16 str, int i)
{
    char buf[60];
    const char *s = tui_str(str);
    u16 n;

    for (; i > 0 && s != NULL; i--) {
        s = strchr(s, '\n');
        s = s != NULL ? s + 1 : NULL;
    }
    n = (u16)(s != NULL ? strcspn(s, "\n") : 0);
    n = (u16)GUS_MIN(n, sizeof buf - 1);
    if (n > 0)
        memcpy(buf, s, n);
    buf[n] = 0;
    add_cell(p, buf);
}

/* ================= paragraphs ================= */

/* The columns of a list and their widths in percent; the last two are those
 * on a line printer, where a line has some 60 characters. */
static const u8 list_f[] = { PF_TITLE, PF_LIST, PF_STATUS, PF_DUE, PF_START };
static const u8 list_w[] = { 46, 16, 12, 13, 13 };
static const u8 line_w[] = { 48, 18, 15, 19 };

static void list_row(Print *p, PrPara *q, RecNo no)
{
    char buf[PL_TITLE + 24];
    int i;

    q->kind = PR_PARA_ROW;
    q->ncols = (u8)(p->lines ? sizeof line_w : sizeof list_f);
    for (i = 0; i < (int)q->ncols; i++) {
        q->col_width[i] = p->width / 100 * (p->lines ? line_w : list_w)[i];
        if (no == REC_NONE)
            gus_strlcpy(buf, rec_field_info(p->s, p->m.f[list_f[i]])->label,
                        sizeof buf);
        else if (i == 0)
            (void)pl_head(p->s, &p->m, no, p->show.mode == PL_OUTLINE, buf,
                          sizeof buf);
        else
            rec_get(p->s, no, p->m.f[list_f[i]], buf, sizeof buf);
        /* An empty first cell would put the next one in its place. */
        add_cell(p, i == 0 && buf[0] == 0 ? " " : buf);
    }
}

static void board_row(Print *p, PrPara *q, int head)
{
    char buf[PL_TITLE + 24], day[12];
    int i;
    RecNo no;

    q->kind = PR_PARA_ROW;
    q->ncols = PL_STATES;
    q->rules = 4 | 2;
    for (i = 0; i < PL_STATES; i++) {
        q->col_width[i] = p->width / PL_STATES;
        if (head) {
            add_line(p, STR_PL_STATES, i);
            continue;
        }
        no = rec_view_at(p->v[i], p->row);
        buf[0] = ' ';
        buf[1] = 0;
        if (no != REC_NONE) {
            rec_get(p->s, no, p->m.f[PF_TITLE], buf, PL_TITLE);
            pl_short_date(pl_date(p->s, &p->m, no, PF_DUE), p->show.today,
                          day);
            if (day[0]) {
                gus_strlcat(buf, ", ", sizeof buf);
                gus_strlcat(buf, day, sizeof buf);
            }
            if (pl_prio(p->s, &p->m, no) == PL_HIGH)
                gus_strlcat(buf, " (!)", sizeof buf);
        }
        add_cell(p, buf);
    }
}

static void chart_row(Print *p, PrPara *q, RecNo no)
{
    char bar[PL_CELLS + 1];
    u16 n = 0;

    q->font = PR_COURIER;
    q->size = SMALL;
    q->leading = PR_PT(10);
    memset(p->text, ' ', p->head);
    if (no != REC_NONE)
        n = pl_head(p->s, &p->m, no, 1, p->text, p->head);
    if (n < p->head)
        p->text[n] = ' ';               /* the NUL */
    else
        p->text[p->head - 1] = ' ';
    if (no == REC_NONE)
        pl_scale(&p->scale, bar);
    else
        pl_bar(p->s, &p->m, no, &p->scale, p->show.today, 1, bar);
    memcpy(p->text + p->head, bar, p->scale.cells);
    p->len = (u16)(p->head + p->scale.cells);
    /* Lines are not justified, but blanks at the end say nothing. */
    while (p->len > 1 && p->text[p->len - 1] == ' ')
        p->len--;
}

static int next_para(void *ctx, PrPara *q)
{
    Print *p = (Print *)ctx;
    int head = p->state == S_HEAD;
    RecNo no;

    memset(q, 0, sizeof *q);
    q->kind = PR_PARA_TEXT;
    q->font = PR_HELV;
    q->size = SIZE;
    q->leading = LEADING;
    p->at = p->len = 0;
    p->bold = (u8)(p->state != S_ROWS);
    if (p->state == S_TITLE) {
        p->state = S_HEAD;
        gus_strlcpy(p->text, p->show.list[0] ? p->show.list
                    : tui_str(STR_PL_PRINT_TITLE), TEXT_MAX);
        p->len = (u16)strlen(p->text);
        q->size = PR_PT(14);
        q->leading = PR_PT(18);
        q->space_after = PR_PT(8);
        q->keep_next = 1;
        return GE_OK;
    }
    if (!head && p->row >= p->rows)
        return GE_EOF;
    no = head ? REC_NONE : rec_view_at(p->v[0], p->row);
    if (p->show.mode == PL_BOARD)
        board_row(p, q, head);
    else if (p->show.mode == PL_CHART)
        chart_row(p, q, no);
    else
        list_row(p, q, no);
    if (head) {
        q->header_row = q->kind == PR_PARA_ROW;
        q->rules |= 2;
        q->keep_next = 1;
        p->state = S_ROWS;
    } else {
        p->row++;
    }
    return GE_OK;
}

static int next_run(void *ctx, PrRun *run)
{
    Print *p = (Print *)ctx;

    if (p->at >= p->len)
        return GE_EOF;
    run->text = (const u8 *)p->text + p->at;
    run->len = (u16)GUS_MIN(p->len - p->at, RUN_MAX);
    run->flags = p->bold ? PR_R_BOLD : 0;
    p->at = (u16)(p->at + run->len);
    return GE_OK;
}

/* ================= the job ================= */

/* A scale with the time of all tasks shown, if it is not too long. */
static void fit_scale(Print *p)
{
    i32 a, b, first = p->show.today, last = p->show.today;
    int some = 0, i;
    u16 row;

    for (row = 0; row < p->rows; row++) {
        if (!pl_span(p->s, &p->m, rec_view_at(p->v[0], row), &a, &b))
            continue;
        first = some ? GUS_MIN(first, a) : a;
        last = some ? GUS_MAX(last, b) : b;
        some = 1;
    }
    p->scale.from = gus_date_week(first, 1);
    for (i = 0; i < (int)GUS_COUNT(pl_units) - 1 &&
         p->scale.from + (i32)pl_units[i] * p->scale.cells <= last; i++)
        ;
    p->scale.unit = pl_units[i];
}

static void set_page(Print *p, PrPage *page, const PrDriver *drv)
{
    PrLen swap;
    u32 t = pl_clock();
    int i, chars;
    GusDate d;

    (void)pr_page_default(page, app_setting("paper", "a4"));
    gus_date_from_time(t + (u32)os_tz_offset(t), &d);
    gus_fmt_date(page->date, &d);
    if (p->show.mode >= PL_BOARD) {
        swap = page->width;
        page->width = page->height;
        page->height = swap;
        page->landscape = 1;
    }
    p->lines = drv->fixed_pitch;
    p->width = page->width - page->left - page->right;
    for (i = 0; i < PL_VIEWS(p->show.mode); i++)
        p->rows = GUS_MAX(p->rows, rec_view_count(p->v[i]));
    if (p->show.mode == PL_CHART) {
        /* Letters of Courier are 0.6 of their size wide. */
        chars = (int)(p->width / (drv->fixed_pitch ? PR_PT(72) / 10
                                  : SMALL / 10 * 6));
        chars = GUS_MIN(chars, 140);
        p->head = (u8)(chars / 3);
        p->scale.cells = (u8)GUS_MIN(chars - p->head, PL_CELLS);
        fit_scale(p);
    }
}

static int set_up(Print **out, RecSet *s, const PlShow *w, PrPage *page,
                  const PrDriver *drv, PrSource *src)
{
    Print *p = (Print *)mem_pcalloc(sizeof *p);
    int rc;

    *out = p;
    if (p == NULL)
        return GE_NOMEM;
    p->s = s;
    p->show = *w;
    pl_map(&p->m, s);
    rc = pl_views_new(p->v, s, &p->m, w);
    if (rc != GE_OK)
        return rc;
    set_page(p, page, drv);
    src->ctx = p;
    src->rewind = rewind_source;
    src->next_para = next_para;
    src->next_run = next_run;
    return rewind_source(p);
}

static void release(void *ctx)
{
    if (ctx != NULL)
        pl_views_free(((Print *)ctx)->v);
    mem_pfree(ctx);
}

int pl_print_run(RecSet *s, const PlShow *w, const PrDriver *drv, IoWr *out,
                 int ui, u16 *pages)
{
    PrPage *page = (PrPage *)mem_palloc(sizeof *page);
    Print *p = NULL;
    PrJob *job = NULL;
    PrSource src;
    int rc = GE_NOMEM;

    *pages = 0;
    if (page != NULL)
        rc = set_up(&p, s, w, page, drv, &src);
    if (rc == GE_OK)
        rc = pr_job_begin(&job, &src, page, drv, out, NULL, 0);
    if (rc == GE_OK) {
        if (ui)
            tui_progress_begin(tui_str(STR_PL_PRINT),
                               tui_str(STR_PL_PRINTING));
        do {
            rc = pr_job_step(job, 20);
            if (rc == GE_BUSY && ui &&
                tui_progress_update((u16)((u32)p->row * 1000 /
                                          (p->rows + 1U))) != GE_OK)
                rc = GE_CANCEL;
        } while (rc == GE_BUSY);
        if (ui)
            tui_progress_end();
        *pages = pr_job_pages(job);
    }
    if (rc == GE_OK)
        rc = io_flush(out);
    pr_job_end(job);
    release(p);
    mem_pfree(page);
    return rc;
}

/* To a file, or with path "" to a printer, in the background. */
static void print_to(RecSet *s, const PlShow *w, const PrDriver *drv,
                     const char *path, const char *printer)
{
    PrPage *page = (PrPage *)mem_palloc(sizeof *page);
    char name[60];
    Print *p = NULL;
    AppPrint a;
    int rc = GE_NOMEM;

    memset(&a, 0, sizeof a);
    if (page != NULL)
        rc = set_up(&p, s, w, page, drv, &a.src);
    if (rc == GE_OK) {
        gus_strlcpy(name, tui_str(STR_PL_PRINT_TITLE), sizeof name);
        a.name = name;
        a.drv = drv;
        a.page = page;
        a.release = release;
        a.ctx = p;
        (void)rec_print_queue(&a, path, printer);
    } else {
        release(p);
        tui_error(tui_str(STR_PL_CANNOT_PRINT), rc);
    }
    mem_pfree(page);
}

void pl_print_dialog(RecSet *s, const PlShow *w)
{
    static const u16 mode_id[] = {
        ID_PL_P_LIST, ID_PL_P_OUTLINE, ID_PL_P_BOARD, ID_PL_P_CHART
    };
    const char *set = app_setting("print.driver", "ps"), *topic;
    TuiDlg *d = tui_dlg_create(DLG_PL_PRINT, NULL, NULL);
    const PrDriver *drv, *by_name;
    char printer[62], path[82];
    PlShow show = *w;
    int i, id;

    if (d == NULL) {
        tui_error(tui_str(STR_PL_CANNOT_PRINT), GE_NOMEM);
        return;
    }
    tui_dlg_set_radio(d, mode_id[w->mode]);
    tui_dlg_set_radio(d, gus_stricmp(set, "text") == 0 ? ID_PL_P_TEXT
                      : gus_stricmp(set, "pcl") == 0 ? ID_PL_P_PCL
                      : ID_PL_P_PS);
    tui_dlg_set_text(d, ID_PL_P_PRINTER, app_setting("printer", ""));
    topic = tui_help_context("plan.print");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    for (i = 0; i < PL_MODES; i++)
        if (tui_dlg_get_radio(d, ID_PL_P_LIST) == (int)mode_id[i])
            show.mode = (u8)i;
    i = tui_dlg_get_radio(d, ID_PL_P_PS);
    drv = i == ID_PL_P_TEXT ? &pr_drv_text : i == ID_PL_P_PCL ? &pr_drv_pcl
        : &pr_drv_ps;
    tui_dlg_get_text(d, ID_PL_P_PRINTER, printer, sizeof printer);
    tui_dlg_get_text(d, ID_PL_P_FILE, path, sizeof path);
    tui_dlg_free(d);
    if (id != IDOK)
        return;
    by_name = rec_print_driver(os_path_ext(path));
    print_to(s, &show, by_name != NULL ? by_name : drv, path, printer);
}
