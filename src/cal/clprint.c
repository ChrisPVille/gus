/* clprint.c -- days, weeks, months and the agenda on paper (CL-7).
 *
 * A page or table is given to the print core as rows of cells. The month has
 * a fixed number of lines for each day; week, day and agenda have all there
 * is. */
#include "cal_int.h"
#include "appprint.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define TEXT_MAX (REC_TEXT_MAX + 400U)
#define RUN_MAX 500
#define SIZE PR_PT(9)
#define SMALL PR_PT(8)
#define LEADING PR_PT(11)
#define HEAD_LEADING PR_PT(20)
#define DAY_FROM 8
#define DAY_TO 18

enum { S_TITLE, S_HEAD, S_ROWS };

typedef struct Printer {
    ClPrint p;
    ClGather g;
    PrLen width, height;        /* of the text on a page */
    u8 fixed;
    u8 state;
    u16 period;                 /* days, weeks ... done */
    u16 row;                    /* the next one of the page or table */
    u16 lines;                  /* month: for a week */
    i32 day;                    /* agenda, day: of the last row */
    i32 month;                  /* its first day */
    int hour;                   /* day: the next one without events */
    u16 at, len, bold;
    char text[TEXT_MAX];
} Printer;

/* ================= text ================= */

static void add_cell(Printer *r, int first, const char *s)
{
    u16 n = (u16)strlen(s);

    if (!first && r->len < TEXT_MAX)
        r->text[r->len++] = '\t';
    n = (u16)GUS_MIN(n, TEXT_MAX - r->len);
    memcpy(r->text + r->len, s, n);
    r->len = (u16)(r->len + n);
}

/* Cuts a text to a width on paper. */
static void cut(const Printer *r, char *s, PrLen width)
{
    u16 n = (u16)strlen(s);

    if (r->fixed)
        n = (u16)GUS_MIN((PrLen)n, width / 7200);
    else
        while (n > 0 && pr_text_width(PR_HELV, SMALL, (const u8 *)s, n) >
               width)
            n--;
    s[n] = 0;
}

/* Time and title, with the mark of the calendar if there are several. */
static void item_text(const Printer *r, const ClItem *t, int with_place,
                      char *buf, u16 size)
{
    const ClCal *c = r->p.cal[t->cal];
    char span[12];
    u16 n;

    cl_span(t, span, sizeof span);
    if (t->flags & CLI_ALL)
        span[0] = 0;
    else if (!(t->flags & (CLI_BEFORE | CLI_AFTER)))
        cl_time((int)t->from, span);    /* the columns are narrow */
    n = gus_fmt(buf, size, "%s%s%s%s", r->p.ncal > 1 ? c->mark : "",
                r->p.ncal > 1 ? " " : "", span, span[0] ? " " : "");
    if (n >= size)
        return;
    n = (u16)(n + cl_get(c, t->no, CF_TITLE, buf + n, (u16)(size - n)));
    if (with_place && n + 4U < size &&
        cl_get(c, t->no, CF_PLACE, buf + n + 2, (u16)(size - n - 2)) > 0) {
        buf[n] = ',';
        buf[n + 1] = ' ';
    }
}

/* ================= periods ================= */

static void collect(Printer *r)
{
    i32 day = r->p.day;
    int days = 1;

    switch (r->p.view) {
    case CL_MONTH:
        r->month = gus_date_add_months(gus_date_month(day),
                                       (i32)r->period);
        day = gus_date_week(r->month, tui_week_begin());
        days = (int)(gus_date_week(gus_date_add_months(r->month, 1) - 1,
                                   tui_week_begin()) - day) + 7;
        break;
    case CL_WEEK:
        day = gus_date_week(day, tui_week_begin()) + 7 * (i32)r->period;
        days = 7;
        break;
    case CL_AGENDA:
        day += 7 * (i32)r->period;
        days = 7;
        break;
    default:
        day += r->period;
        break;
    }
    cl_gather_begin(&r->g, r->p.cal, r->p.ncal, r->p.hidden, day, days);
    while (cl_gather_slice(&r->g, 1000))
        ;
    r->row = 0;
    r->hour = DAY_FROM;
}

static int rewind_source(void *ctx)
{
    Printer *r = (Printer *)ctx;

    r->period = 0;
    r->state = S_TITLE;
    r->at = r->len = 0;
    r->day = GUS_DAY_NONE;
    collect(r);
    return GE_OK;
}

/* Goes on to the next period, 0 after the last. */
static int next_period(Printer *r)
{
    if (++r->period >= r->p.count)
        return 0;
    collect(r);
    return 1;
}

/* ================= paragraphs ================= */

static void columns(PrPara *p, int n)
{
    p->kind = PR_PARA_ROW;
    p->ncols = (u8)n;
}

static int title(Printer *r, PrPara *p)
{
    char a[20], b[20], buf[80];
    i32 last;
    int y, m, d;

    r->bold = PR_R_BOLD;
    p->size = PR_PT(14);
    p->leading = HEAD_LEADING;
    p->space_after = PR_PT(4);
    p->keep_next = 1;
    p->break_before = (u8)(r->period > 0);
    switch (r->p.view) {
    case CL_MONTH:
        gus_civil_from_days(r->month, &y, &m, &d);
        tui_month_name(m, a, sizeof a);
        gus_fmt(buf, sizeof buf, "%s %d", a, y);
        break;
    case CL_WEEK:
    case CL_AGENDA:
        last = r->g.first + 6;
        if (r->p.view == CL_AGENDA)
            last = r->g.first + 7 * (i32)r->p.count - 1;
        gus_date_text(a, r->g.first);
        gus_date_text(b, last);
        if (r->p.view == CL_AGENDA)
            gus_fmt(buf, sizeof buf, tui_str(STR_CL_AGENDA_HEAD), a, b);
        else
            gus_fmt(buf, sizeof buf, tui_str(STR_CL_WEEK_HEAD),
                    gus_date_week_no(r->g.first + 3, NULL), a, b);
        break;
    default:
        cl_long_date(r->g.first, buf, sizeof buf);
        break;
    }
    add_cell(r, 1, buf);
    r->state = (u8)(r->p.view == CL_DAY || r->p.view == CL_AGENDA
                    ? S_ROWS : S_HEAD);
    return GE_OK;
}

/* The names of the days above a week or month. */
static int head(Printer *r, PrPara *p)
{
    char name[24], date[12];
    int i;

    columns(p, 7);
    p->rules = 7;
    p->header_row = 1;
    r->bold = PR_R_BOLD;
    for (i = 0; i < 7; i++) {
        tui_wday_name((tui_week_begin() + i) % 7, name, r->p.view == CL_WEEK
                      ? 4 : (u16)(r->fixed ? 4 : 16));
        if (r->p.view == CL_WEEK) {
            gus_date_text(date, r->g.first + i);
            gus_strlcat(name, " ", sizeof name);
            gus_strlcat(name, date + 5, sizeof name);
        }
        add_cell(r, i == 0, name);
    }
    r->state = S_ROWS;
    return GE_OK;
}

/* A line of all days of a week: its numbers, then an event of each. */
static int month_row(Printer *r, PrPara *p)
{
    int week = r->row / r->lines, line = r->row % r->lines, i, n, off, y, m,
        d;
    PrLen width = r->width / 7 - PR_PT(8);
    char buf[100];

    if (week * 7 >= (int)r->g.days)
        return GE_EOF;
    columns(p, 7);
    p->size = SMALL;
    p->leading = r->fixed ? PR_PT(12) : PR_PT(10);
    p->rules = (u8)(line == (int)r->lines - 1 ? 6 : 4);
    p->keep_next = (u8)(line < (int)r->lines - 1);
    r->bold = (u16)(line == 0 ? PR_R_BOLD : 0);
    for (i = 0; i < 7; i++) {
        off = week * 7 + i;
        buf[0] = 0;
        n = (int)cl_day_count(&r->g, off);
        if (line == 0) {
            gus_civil_from_days(r->g.first + off, &y, &m, &d);
            /* Those of other months in brackets. */
            if (gus_date_month(r->g.first + off) == r->month)
                gus_fmt(buf, sizeof buf, "%d", d);
            else
                gus_fmt(buf, sizeof buf, "(%d-%d)", m, d);
        } else if (line == (int)r->lines - 1 && n > line) {
            gus_fmt(buf, sizeof buf, tui_str(STR_CL_MORE), n - line + 1);
        } else if (line <= n) {
            item_text(r, &r->g.item[cl_day_item(&r->g, off, line - 1)], 0,
                      buf, sizeof buf);
        }
        cut(r, buf, width);
        add_cell(r, i == 0, buf);
    }
    r->row++;
    return GE_OK;
}

/* The n-th events of the days of a week, wrapped in their columns. */
static int week_row(Printer *r, PrPara *p)
{
    char buf[200];
    int i, most = 0, n;

    for (i = 0; i < 7; i++) {
        n = (int)cl_day_count(&r->g, i);
        most = GUS_MAX(most, n);
    }
    most = GUS_MAX(most, 1);
    if ((int)r->row >= most)
        return GE_EOF;
    columns(p, 7);
    p->rules = (u8)((int)r->row == most - 1 ? 6 : 4);
    p->space_after = PR_PT(4);
    for (i = 0; i < 7; i++) {
        buf[0] = 0;
        if ((int)r->row < (int)cl_day_count(&r->g, i))
            item_text(r, &r->g.item[cl_day_item(&r->g, i, (int)r->row)], 1,
                      buf, sizeof buf);
        add_cell(r, i == 0, buf);
    }
    r->row++;
    return GE_OK;
}

/* What there is to say about an event but for its time, in one cell. */
static void details(Printer *r, const ClItem *t)
{
    const ClCal *c = r->p.cal[t->cal];
    static const u8 fields[] = { CF_PLACE, CF_NOTE };
    u16 i;

    add_cell(r, 0, "");
    if (r->p.ncal > 1) {
        r->len = (u16)(r->len + gus_strlcpy(r->text + r->len, c->mark, 2));
        r->text[r->len++] = ' ';
    }
    r->len = (u16)(r->len + cl_get(c, t->no, CF_TITLE, r->text + r->len,
                                   200));
    for (i = 0; i < sizeof fields; i++)
        if (cl_get(c, t->no, fields[i], r->text + r->len + 2,
                   (u16)(TEXT_MAX - r->len - 2)) > 0) {
            r->text[r->len] = (char)(i ? '.' : ',');
            r->text[r->len + 1] = ' ';
            r->len = (u16)(r->len + 2 + strlen(r->text + r->len + 2));
        }
}

/* The events of a day; hours without any are left free for notes. */
static int day_row(Printer *r, PrPara *p)
{
    u16 i = cl_day_item(&r->g, 0, (int)r->row);
    const ClItem *t = i != CL_NONE ? &r->g.item[i] : NULL;
    int hour = t == NULL ? 99 : t->flags & (CLI_ALL | CLI_BEFORE) ? -1
        : (int)(t->from / 60);
    char buf[12];

    if (t == NULL && r->hour > DAY_TO)
        return GE_EOF;
    columns(p, 2);
    p->col_width[0] = r->fixed ? PR_PT(100) : PR_PT(80);
    p->rules = (u8)(r->row == 0 && r->hour == DAY_FROM ? 7 : 6);
    p->space_before = p->space_after = PR_PT(4);
    if (hour > r->hour && r->hour <= DAY_TO) {
        cl_time(r->hour++ * 60, buf);
        add_cell(r, 1, buf);
        add_cell(r, 0, "");
        return GE_OK;
    }
    cl_span(t, buf, sizeof buf);
    add_cell(r, 1, buf);
    details(r, t);
    r->row++;
    if (hour >= r->hour)
        r->hour = hour + 1;
    return GE_OK;
}

static int agenda_row(Printer *r, PrPara *p)
{
    int off, k = (int)r->row, n;
    const ClItem *t;
    char buf[30];

    for (off = 0; off < (int)r->g.days; off++, k -= n) {
        n = (int)cl_day_count(&r->g, off);
        if (k < n)
            break;
    }
    if (off == (int)r->g.days)
        return GE_EOF;
    t = &r->g.item[cl_day_item(&r->g, off, k)];
    columns(p, 3);
    p->col_width[0] = PR_PT(85);
    p->col_width[1] = r->fixed ? PR_PT(94) : PR_PT(75);
    buf[0] = 0;
    if (r->day != r->g.first + off) {
        r->day = r->g.first + off;
        p->rules = 1;
        tui_wday_name(gus_date_wday(r->day), buf, 4);
        buf[3] = ' ';
        gus_date_text(buf + 4, r->day);
    }
    add_cell(r, 1, buf);
    cl_span(t, buf, sizeof buf);
    add_cell(r, 0, buf);
    details(r, t);
    r->row++;
    return GE_OK;
}

static int next_para(void *ctx, PrPara *p)
{
    Printer *r = (Printer *)ctx;
    int rc;

    for (;;) {
        memset(p, 0, sizeof *p);
        p->kind = PR_PARA_TEXT;
        p->font = PR_HELV;
        p->size = SIZE;
        p->leading = LEADING;
        r->at = r->len = r->bold = 0;
        if (r->state == S_TITLE)
            return title(r, p);
        if (r->state == S_HEAD)
            return head(r, p);
        rc = r->p.view == CL_MONTH ? month_row(r, p)
            : r->p.view == CL_WEEK ? week_row(r, p)
            : r->p.view == CL_DAY ? day_row(r, p) : agenda_row(r, p);
        if (rc != GE_EOF)
            return rc;
        if (!next_period(r))
            return GE_EOF;
        /* The agenda is one table. */
        r->state = (u8)(r->p.view == CL_AGENDA ? S_ROWS : S_TITLE);
    }
}

static int next_run(void *ctx, PrRun *run)
{
    Printer *r = (Printer *)ctx;
    u16 n = (u16)GUS_MIN(r->len - r->at, RUN_MAX);

    if (n == 0)
        return GE_EOF;
    run->text = (const u8 *)r->text + r->at;
    run->len = n;
    run->flags = r->bold;
    r->at = (u16)(r->at + n);
    return GE_OK;
}

/* ================= jobs ================= */

/* Paper, margins and what depends on them. */
static void set_page(Printer *r, PrPage *page, const PrDriver *drv)
{
    PrLen t;
    GusDate d;
    u32 now = os_time();
    int weeks;

    (void)pr_page_default(page, app_setting("paper", "a4"));
    gus_date_from_time(now + (u32)os_tz_offset(now), &d);
    gus_fmt_date(page->date, &d);
    r->fixed = drv->fixed_pitch;
    if (r->p.view == CL_MONTH || r->p.view == CL_WEEK) {
        page->left = page->right = PR_MM(12);
        page->top = PR_MM(12);
        page->bottom = PR_MM(18);
        if (!r->fixed) {
            t = page->width;
            page->width = page->height;
            page->height = t;
            page->landscape = 1;
        }
    }
    page->footer_y = GUS_MIN(page->footer_y, PR_MM(10));
    r->width = page->width - page->left - page->right;
    r->height = page->height - page->top - page->bottom;
    if (r->p.view != CL_MONTH)
        return;
    /* Room for six weeks, so that all months look the same. A rule between
     * weeks takes a line of a line printer. */
    weeks = 6;
    t = r->fixed ? PR_PT(12) : PR_PT(10);
    r->lines = (u16)((r->height - 2 * HEAD_LEADING - PR_PT(24)) / weeks / t);
    r->lines = (u16)(r->fixed ? r->lines - 1 : r->lines);
    r->lines = GUS_MAX(r->lines, 2);
}

static int set_up(Printer **out, const ClPrint *p, PrPage *page,
                  const PrDriver *drv, PrSource *src)
{
    Printer *r = (Printer *)mem_pcalloc(sizeof *r);

    *out = r;
    if (r == NULL)
        return GE_NOMEM;
    r->p = *p;
    r->p.count = GUS_MAX(p->count, 1);
    set_page(r, page, drv);
    src->ctx = r;
    src->rewind = rewind_source;
    src->next_para = next_para;
    src->next_run = next_run;
    return rewind_source(r);
}

static void release(void *ctx)
{
    if (ctx != NULL)
        cl_gather_free(&((Printer *)ctx)->g);
    mem_pfree(ctx);
}

int cl_print_run(const ClPrint *p, const PrDriver *drv, IoWr *w, int ui,
                 u16 *pages)
{
    PrPage *page = (PrPage *)mem_palloc(sizeof *page);
    Printer *r = NULL;
    PrJob *job = NULL;
    PrSource src;
    int rc = GE_NOMEM;

    *pages = 0;
    if (page != NULL)
        rc = set_up(&r, p, page, drv, &src);
    if (rc == GE_OK)
        rc = pr_job_begin(&job, &src, page, drv, w, NULL, 0);
    if (rc == GE_OK) {
        if (ui)
            tui_progress_begin(tui_str(STR_REC_PRINT),
                               tui_str(STR_REC_PRINTING));
        do {
            rc = pr_job_step(job, 20);
            if (rc == GE_BUSY && ui &&
                tui_progress_update((u16)((u32)r->period * 1000 /
                                          r->p.count)) != GE_OK)
                rc = GE_CANCEL;
        } while (rc == GE_BUSY);
        if (ui)
            tui_progress_end();
        *pages = pr_job_pages(job);
    }
    if (rc == GE_OK)
        rc = io_flush(w);
    pr_job_end(job);
    release(r);
    mem_pfree(page);
    return rc;
}

/* To a file, or with path "" to a printer, in the background. */
static void print_to(const ClPrint *p, const PrDriver *drv, const char *path,
                     const char *printer)
{
    PrPage *page = (PrPage *)mem_palloc(sizeof *page);
    char name[60];
    Printer *r = NULL;
    AppPrint a;
    int rc = GE_NOMEM;

    memset(&a, 0, sizeof a);
    if (page != NULL)
        rc = set_up(&r, p, page, drv, &a.src);
    if (rc == GE_OK) {
        gus_strlcpy(name, tui_str(STR_CL_TITLE), sizeof name);
        a.name = name;
        a.drv = drv;
        a.page = page;
        a.release = release;
        a.ctx = r;
        (void)rec_print_queue(&a, path, printer);
    } else {
        release(r);
        tui_error(tui_str(STR_REC_CANNOT_PRINT), rc);
    }
    mem_pfree(page);
}

/* What a window shows: its view, and as many of these as Print offers. */
static void of_window(ClPrint *p, const ClWin *w)
{
    memset(p, 0, sizeof *p);
    p->cal = w->cal;
    p->ncal = w->ncal;
    p->hidden = w->hidden;
    p->day = w->day;
    p->view = w->view;
    p->count = (u16)(w->view == CL_AGENDA ? 4 : 1);
}

void cl_export_pages(ClWin *w, const char *ext, const char *path)
{
    ClPrint p;

    of_window(&p, w);
    print_to(&p, rec_print_driver(ext), path, "");
}

void cl_print_dialog(ClWin *w)
{
    static const u16 view_id[] = {
        ID_CL_P_DAY, ID_CL_P_WEEK, ID_CL_P_MONTH, ID_CL_P_AGENDA
    };
    const char *s = app_setting("print.driver", "ps"), *topic;
    TuiDlg *d = tui_dlg_create(DLG_CL_PRINT, NULL, NULL);
    const PrDriver *drv, *by_name;
    char printer[62], path[82];
    ClPrint p;
    i32 count = 1;
    int i, id;

    if (d == NULL) {
        tui_error(tui_str(STR_REC_CANNOT_PRINT), GE_NOMEM);
        return;
    }
    tui_dlg_set_radio(d, view_id[w->view]);
    tui_dlg_set_num(d, ID_CL_P_COUNT, w->view == CL_AGENDA ? 4 : 1);
    tui_dlg_set_radio(d, gus_stricmp(s, "text") == 0 ? ID_CL_P_TEXT
                      : gus_stricmp(s, "pcl") == 0 ? ID_CL_P_PCL
                      : ID_CL_P_PS);
    tui_dlg_set_text(d, ID_CL_P_PRINTER, app_setting("printer", ""));
    topic = tui_help_context("cal.print");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    of_window(&p, w);
    for (i = 0; i < CL_VIEWS; i++)
        if (tui_dlg_get_radio(d, ID_CL_P_DAY) == (int)view_id[i])
            p.view = (u8)i;
    (void)tui_dlg_get_num(d, ID_CL_P_COUNT, &count);
    p.count = (u16)GUS_MAX(GUS_MIN(count, 99), 1);
    i = tui_dlg_get_radio(d, ID_CL_P_PS);
    drv = i == ID_CL_P_TEXT ? &pr_drv_text : i == ID_CL_P_PCL ? &pr_drv_pcl
        : &pr_drv_ps;
    tui_dlg_get_text(d, ID_CL_P_PRINTER, printer, sizeof printer);
    tui_dlg_get_text(d, ID_CL_P_FILE, path, sizeof path);
    tui_dlg_free(d);
    if (id != IDOK)
        return;
    by_name = rec_print_driver(os_path_ext(path));
    print_to(&p, by_name != NULL ? by_name : drv, path, printer);
}
