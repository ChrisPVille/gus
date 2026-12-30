/* recprint.c -- the rows of a view on paper: a table, cards one below the
 * other, or labels. */
#include "rec_int.h"
#include "gusapp.h"
#include "gusos.h"
#include "tui_dlg.h"
#include "appprint.h"
#include "gusres.h"
#include <string.h>

#define TEXT_MAX 1600           /* of a paragraph */
#define CELL_MAX 160            /* of a cell or line */
#define RUN_MAX 500
#define SIZE PR_PT(9)
#define LEADING PR_PT(12)
#define LABEL_PAD PR_MM(5)      /* free at each side of a label */
#define ENV_SIZE PR_PT(12)      /* of the address on an envelope */
#define ENV_LEADING PR_PT(15)

struct RecPrinter {
    RecPrint p;
    PrLen width;                /* of the text on a page */
    u16 row;                    /* next record, for labels the first of the
                                 * row of labels */
    u16 line;                   /* next line of it */
    u8 state;                   /* 0 title, 1 head of the table, 2 rows */
    u16 lines;                  /* on a label */
    u16 nsender;                /* lines of the sender on an envelope */
    PrLen top;                  /* margin of an envelope */
    u16 at, len;                /* the paragraph's text not yet given */
    u16 bold;                   /* its flags */
    char text[TEXT_MAX];
};

static int rewind_source(void *ctx)
{
    RecPrinter *r = (RecPrinter *)ctx;

    r->row = r->line = 0;
    r->state = (u8)(r->p.kind >= REC_P_LABELS || r->p.title == NULL ||
                    r->p.title[0] == 0);
    r->at = r->len = 0;
    return GE_OK;
}

/* ================= text ================= */

/* Adds a cell, with a tab before all but the first. */
static void add_cell(RecPrinter *r, int first, const char *s)
{
    u16 n = (u16)strlen(s);

    if (!first && r->len < TEXT_MAX)
        r->text[r->len++] = '\t';
    n = (u16)GUS_MIN(n, TEXT_MAX - r->len);
    memcpy(r->text + r->len, s, n);
    r->len = (u16)(r->len + n);
}

/* The text of a field on one line. */
static void field_text(const RecPrinter *r, RecNo no, int f, char *buf,
                       u16 size)
{
    const RecSet *s = rec_view_set(r->p.view);
    char *p;

    rec_get(s, no, f, buf, size);
    for (p = buf; *p; p++)
        if (*p == '\n' || *p == '\t')
            *p = ' ';
    if (rec_field_info(s, f)->type == REC_T_REF) {
        p = strchr(buf, ' ');
        if (p != NULL)
            memmove(buf, p + 1, strlen(p + 1) + 1);
    }
}

/* Line i of a record: that of the module, or else the i-th field that is
 * not empty. */
static int get_line(const RecPrinter *r, RecNo no, int i, char *buf, u16 size)
{
    const RecSet *s = rec_view_set(r->p.view);
    u16 n;
    int f;

    if (r->p.line != NULL)
        return r->p.line(r->p.ctx, no, i, buf, size);
    for (f = 0; f < rec_field_count(s); f++)
        if (!rec_hidden(rec_field_info(s, f)) &&
            rec_get(s, no, f, buf, size) > 0 && i-- == 0) {
            n = gus_fmt(buf, size, "%s: ", rec_field_info(s, f)->label);
            if (n + 1U < size)
                field_text(r, no, f, buf + n, (u16)(size - n));
            return 1;
        }
    return 0;
}

/* ================= paragraphs ================= */

static void plain(PrPara *p)
{
    memset(p, 0, sizeof *p);
    p->kind = PR_PARA_TEXT;
    p->font = PR_HELV;
    p->size = SIZE;
    p->leading = LEADING;
}

static void table_columns(const RecPrinter *r, PrPara *p)
{
    u16 all = 0;
    int i;

    p->kind = PR_PARA_ROW;
    p->ncols = r->p.ncols;
    for (i = 0; i < r->p.ncols; i++)
        all = (u16)(all + r->p.col[i].width);
    for (i = 0; i < r->p.ncols && all > 0; i++)
        p->col_width[i] = r->width / all * r->p.col[i].width;
}

static int table_row(RecPrinter *r, PrPara *p)
{
    const RecSet *s = rec_view_set(r->p.view);
    RecNo no = rec_view_at(r->p.view, r->row);
    char buf[CELL_MAX];
    int i, head = r->state == 1;

    if (head && r->p.ncols == 0)
        return GE_RANGE;
    if (!head && no == REC_NONE)
        return GE_EOF;
    table_columns(r, p);
    if (head) {
        p->header_row = 1;
        p->rules = 2;
        r->bold = PR_R_BOLD;
        r->state = 2;
    } else {
        r->row++;
    }
    for (i = 0; i < r->p.ncols; i++) {
        if (head)
            gus_strlcpy(buf, rec_field_info(s, r->p.col[i].field)->label,
                        sizeof buf);
        else
            field_text(r, no, r->p.col[i].field, buf, sizeof buf);
        add_cell(r, i == 0, buf);
    }
    return GE_OK;
}

static int card_line(RecPrinter *r, PrPara *p)
{
    char buf[CELL_MAX];
    RecNo no;

    for (;;) {
        no = rec_view_at(r->p.view, r->row);
        if (no == REC_NONE)
            return GE_EOF;
        if (get_line(r, no, (int)r->line, buf, sizeof buf))
            break;
        r->row++;
        r->line = 0;
    }
    add_cell(r, 1, buf);
    if (r->line == 0) {
        r->bold = PR_R_BOLD;
        p->space_before = r->row ? LEADING : 0;
    } else {
        p->indent_left = PR_PT(18);
    }
    r->line++;
    p->keep_next = (u8)get_line(r, no, (int)r->line, buf, sizeof buf);
    return GE_OK;
}

/* A line across a row of labels. The first is left blank. */
static int label_line(RecPrinter *r, PrPara *p)
{
    char buf[CELL_MAX];
    int i, k;
    u16 n;
    RecNo no;

    if (rec_view_at(r->p.view, r->row) == REC_NONE)
        return GE_EOF;
    p->kind = PR_PARA_ROW;
    p->ncols = r->p.across;
    p->leading = r->p.lh / r->lines;
    p->break_before = (u8)(r->line == 0 && r->row > 0 &&
                           r->row % (r->p.across * r->p.down) == 0);
    for (i = 0; i < r->p.across; i++) {
        p->col_width[i] = r->p.lw - (i == r->p.across - 1 ? LABEL_PAD : 0);
        no = rec_view_at(r->p.view, (u16)(r->row + i));
        buf[0] = 0;
        if (no != REC_NONE && r->line > 0)
            /* A line after the last is empty. */
            for (k = 0; k < (int)r->line; k++)
                if (!get_line(r, no, k, buf, sizeof buf)) {
                    buf[0] = 0;
                    break;
                }
        /* A line that does not fit would push the others off the label. */
        for (n = (u16)strlen(buf); n > 0 &&
             pr_text_width(PR_HELV, SIZE, (const u8 *)buf, n) >
             r->p.lw - 2 * LABEL_PAD; )
            buf[--n] = 0;
        add_cell(r, i == 0, buf);
    }
    if (++r->line == r->lines) {
        r->line = 0;
        r->row = (u16)(r->row + r->p.across);
    }
    return GE_OK;
}

/* ================= envelopes ================= */

static const struct {
    const char *name;
    PrLen w, h;
} envelopes[] = {
    { "DL", PR_MM(220), PR_MM(110) }, { "C6", PR_MM(162), PR_MM(114) },
    { "C5", PR_MM(229), PR_MM(162) }, { "C4", PR_MM(324), PR_MM(229) },
    { "B5", PR_MM(250), PR_MM(176) },
    { "No. 10", PR_INCH(1) * 19 / 2, PR_INCH(1) * 33 / 8 },
    { "No. 6 3/4", PR_INCH(1) * 13 / 2, PR_INCH(1) * 29 / 8 },
    { "Monarch", PR_INCH(1) * 15 / 2, PR_INCH(1) * 31 / 8 }
};

const char *rec_envelope(int i, PrLen *w, PrLen *h)
{
    if (i < 0 || i >= (int)GUS_COUNT(envelopes))
        return NULL;
    *w = envelopes[i].w;
    *h = envelopes[i].h;
    return envelopes[i].name;
}

int rec_envelope_named(const char *name)
{
    const char *a, *b;
    int i;

    for (i = 0; i < (int)GUS_COUNT(envelopes); i++)
        for (a = envelopes[i].name, b = name; ; a++, b++) {
            a += strspn(a, " ./");
            b += strspn(b, " ./");
            if (*a == 0 && *b == 0)
                return i;
            if (gus_tolower((u8)*a) != gus_tolower((u8)*b))
                break;
        }
    return -1;
}

/* Cuts a line that would go over the edge. */
static void cut(char *buf, PrLen size, PrLen room)
{
    u16 n = (u16)strlen(buf);

    while (n > 0 && pr_text_width(PR_HELV, size, (const u8 *)buf, n) > room)
        buf[--n] = 0;
}

/* The sender is small in the corner, the address in the part of the envelope
 * that the post office reads. r->state: 1 the sender, 2 the address. A line of
 * the sender, blank if there is none, is always there: what space comes before
 * the address counts only below something. */
static int envelope_line(RecPrinter *r, PrPara *p)
{
    PrLen w, h, above;
    char buf[CELL_MAX];
    const char *s = r->p.sender != NULL ? r->p.sender : "";
    u16 i, n;
    RecNo no;

    (void)rec_envelope(r->p.envelope, &w, &h);
    for (;;) {
        no = rec_view_at(r->p.view, r->row);
        if (no == REC_NONE)
            return GE_EOF;
        if (r->state == 2) {
            if (get_line(r, no, (int)r->line, buf, sizeof buf))
                break;
            r->row++;
            r->line = 0;
            r->state = 1;
            continue;
        }
        if (r->line == 0 && !get_line(r, no, 0, buf, sizeof buf)) {
            r->row++;                   /* nobody to send it to */
            continue;
        }
        for (i = r->line; i > 0 && *s; i--) {
            s += strcspn(s, "\n");
            s += *s != 0;
        }
        if (r->line > 0 && *s == 0) {
            r->state = 2;
            r->line = 0;
            continue;
        }
        n = (u16)GUS_MIN(strcspn(s, "\n"), sizeof buf - 1);
        memcpy(buf, s, n);
        buf[n] = 0;
        cut(buf, SIZE, w * 2 / 5);
        add_cell(r, 1, *buf ? buf : " ");
        p->break_before = (u8)(r->line == 0 && r->row > 0 ? PR_BREAK_PAGE : 0);
        r->line++;
        return GE_OK;
    }
    p->size = ENV_SIZE;
    p->leading = ENV_LEADING;
    p->indent_left = w * 9 / 20;
    if (r->line == 0) {
        above = h * 9 / 20 - r->top - (PrLen)r->nsender * LEADING;
        p->space_before = GUS_MAX(above, LEADING);
    }
    cut(buf, ENV_SIZE, w - r->top - p->indent_left - r->top);
    add_cell(r, 1, buf);
    r->line++;
    return GE_OK;
}

static int next_para(void *ctx, PrPara *p)
{
    RecPrinter *r = (RecPrinter *)ctx;

    plain(p);
    r->at = r->len = 0;
    r->bold = 0;
    if (r->state == 0) {
        r->state = 1;
        add_cell(r, 1, r->p.title);
        r->bold = PR_R_BOLD;
        p->size = PR_PT(14);
        p->leading = PR_PT(18);
        p->space_after = PR_PT(8);
        p->keep_next = 1;
        return GE_OK;
    }
    return r->p.kind == REC_P_LIST ? table_row(r, p)
        : r->p.kind == REC_P_CARDS ? card_line(r, p)
        : r->p.kind == REC_P_LABELS ? label_line(r, p) : envelope_line(r, p);
}

static int next_run(void *ctx, PrRun *run)
{
    RecPrinter *r = (RecPrinter *)ctx;

    if (r->at >= r->len)
        return GE_EOF;
    run->text = (const u8 *)r->text + r->at;
    run->len = (u16)GUS_MIN(r->len - r->at, RUN_MAX);
    run->flags = r->bold;
    r->at = (u16)(r->at + run->len);
    return GE_OK;
}

/* ================= the source ================= */

/* Three labels across fill the sheet, as most sheets of labels do: 24 of
 * 70 x 37 mm on A4 paper, 30 of 2 5/8 x 1 inch on letter. */
static void label_sheet(RecPrint *p, PrPage *page)
{
    int a4 = page->height > PR_MM(285);

    if (p->across == 0 || p->across > PR_MAX_COLS || p->down == 0 ||
        p->lw == 0 || p->lh == 0) {
        p->across = 3;
        p->down = (u8)(a4 ? 8 : 10);
        p->lw = a4 ? PR_MM(70) : PR_INCH(1) * 21 / 8;
        p->lh = a4 ? PR_MM(37) : PR_INCH(1);
    }
    page->left = page->right =
        GUS_MAX((page->width - p->lw * p->across) / 2, 0);
    page->top = page->bottom =
        GUS_MAX((page->height - p->lh * p->down) / 2, 0);
    page->left += LABEL_PAD;            /* so all columns are moved */
    memset(page->header, 0, sizeof page->header);
    memset(page->footer, 0, sizeof page->footer);
}

/* The page of an envelope: it lies crosswise. */
static void envelope_page(RecPrinter *r, PrPage *page)
{
    const char *s = r->p.sender;

    if (rec_envelope(r->p.envelope, &page->width, &page->height) == NULL) {
        r->p.envelope = 0;
        (void)rec_envelope(0, &page->width, &page->height);
    }
    page->landscape = 1;
    r->top = PR_MM(10);
    page->left = page->right = page->top = page->bottom = r->top;
    memset(page->header, 0, sizeof page->header);
    memset(page->footer, 0, sizeof page->footer);
    for (r->nsender = 1; s != NULL && *s; s++)
        r->nsender = (u16)(r->nsender + (*s == '\n' && s[1]));
}

int rec_print_new(RecPrinter **out, const RecPrint *p, PrPage *page,
                  PrSource *src)
{
    RecPrinter *r = (RecPrinter *)mem_pcalloc(sizeof *r);

    *out = r;
    if (r == NULL)
        return GE_NOMEM;
    r->p = *p;
    if (p->kind == REC_P_LABELS)
        label_sheet(&r->p, page);
    if (p->kind == REC_P_ENVELOPES)
        envelope_page(r, page);
    r->width = page->width - page->left - page->right;
    r->lines = (u16)GUS_MAX(r->p.lh / PR_PT(11), 1);
    src->ctx = r;
    src->rewind = rewind_source;
    src->next_para = next_para;
    src->next_run = next_run;
    return rewind_source(r);
}

void rec_print_free(RecPrinter *r)
{
    mem_pfree(r);
}

const PrDriver *rec_print_driver(const char *ext)
{
    return gus_stricmp(ext, "ps") == 0 ? &pr_drv_ps
        : gus_stricmp(ext, "pdf") == 0 ? &pr_drv_pdf
        : gus_stricmp(ext, "pcl") == 0 ? &pr_drv_pcl
        : gus_stricmp(ext, "prn") == 0 ? &pr_drv_text : NULL;
}

/* ================= jobs ================= */

/* The source and the page of a job; rec_print_free(), also after an error. */
static int set_up(RecPrinter **r, const RecPrint *p, PrPage *page,
                  PrSource *src)
{
    GusDate d;
    u32 t = os_time();

    (void)pr_page_default(page, app_setting("paper", "a4"));
    gus_date_from_time(t + (u32)os_tz_offset(t), &d);
    gus_fmt_date(page->date, &d);
    rec_view_finish(p->view);
    return rec_print_new(r, p, page, src);
}

int rec_print_run(const RecPrint *p, const PrDriver *drv, IoWr *w, int ui,
                  u16 *pages)
{
    PrPage *page = (PrPage *)mem_palloc(sizeof *page);
    RecPrinter *r = NULL;
    PrJob *job = NULL;
    PrSource src;
    int rc = GE_NOMEM;

    *pages = 0;
    if (page != NULL)
        rc = set_up(&r, p, page, &src);
    if (rc == GE_OK)
        rc = pr_job_begin(&job, &src, page, drv, w, NULL, 0);
    if (rc == GE_OK) {
        if (ui)
            tui_progress_begin(tui_str(STR_REC_PRINT),
                               tui_str(STR_REC_PRINTING));
        do {
            rc = pr_job_step(job, 20);
            if (rc == GE_BUSY && ui &&
                tui_progress_update((u16)((u32)r->row * 1000 /
                    GUS_MAX(rec_view_count(p->view), r->row + 1))) != GE_OK)
                rc = GE_CANCEL;
        } while (rc == GE_BUSY);
        if (ui)
            tui_progress_end();
        *pages = pr_job_pages(job);
    }
    if (rc == GE_OK)
        rc = io_flush(w);
    pr_job_end(job);
    rec_print_free(r);
    mem_pfree(page);
    return rc;
}

static void release(void *ctx)
{
    rec_print_free((RecPrinter *)ctx);
}

int rec_print_queue(AppPrint *a, const char *path, const char *printer)
{
    char full[GUS_PATH_MAX];

    a->path = a->printer = NULL;
    if (*path && os_path_abs(full, sizeof full, path) == GE_OK)
        a->path = full;
    else if (*path)
        a->path = path;
    if (*printer)
        a->printer = printer;
    return app_print_copy(a);
}

/* To a file, or with path "" to a printer, in the background. */
static void print_to(const RecPrint *p, const PrDriver *drv, const char *path,
                     const char *printer)
{
    PrPage *page = (PrPage *)mem_palloc(sizeof *page);
    RecPrinter *r = NULL;
    AppPrint a;
    int rc = GE_NOMEM;

    memset(&a, 0, sizeof a);
    if (page != NULL)
        rc = set_up(&r, p, page, &a.src);
    if (rc == GE_OK) {
        a.name = p->title != NULL ? p->title : "";
        a.drv = drv;
        a.page = page;
        a.release = release;
        a.ctx = r;
        (void)rec_print_queue(&a, path, printer);
    } else {
        rec_print_free(r);
        tui_error(tui_str(STR_REC_CANNOT_PRINT), rc);
    }
    mem_pfree(page);
}

static void size_row(void *ctx, u16 row, char *buf, u16 size)
{
    PrLen w, h;
    const char *name = rec_envelope((int)row, &w, &h);

    (void)ctx;
    gus_strlcpy(buf, name != NULL ? name : "", size);
}

void rec_print_dialog(RecPrint *p, int kinds)
{
    static const u16 kind_id[] = { ID_REC_LIST, ID_REC_CARDS, ID_REC_LABELS,
                                   ID_REC_ENVELOPES };
    const char *s = app_setting("print.driver", "ps");
    TuiDlg *d = tui_dlg_create(DLG_REC_PRINT, NULL, NULL);
    const PrDriver *drv, *by_name;
    char printer[62], path[82];
    int i, id;

    if (d == NULL) {
        tui_error(tui_str(STR_REC_CANNOT_PRINT), GE_NOMEM);
        return;
    }
    for (i = 0; i < (int)GUS_COUNT(kind_id); i++)
        tui_dlg_enable(d, kind_id[i], kinds >> i & 1);
    tui_dlg_set_radio(d, kind_id[p->kind]);
    tui_dlg_set_radio(d, gus_stricmp(s, "text") == 0 ? ID_REC_TEXT
                      : gus_stricmp(s, "pcl") == 0 ? ID_REC_PCL : ID_REC_PS);
    tui_dlg_set_text(d, ID_REC_PRINTER, app_setting("printer", ""));
    tui_dlg_enable(d, ID_REC_SIZE, kinds >> REC_P_ENVELOPES & 1);
    tui_dlg_list(d, ID_REC_SIZE, (u16)GUS_COUNT(envelopes), size_row, NULL);
    tui_dlg_set_sel(d, ID_REC_SIZE, p->envelope);
    id = tui_dlg_run(d);
    for (i = 0; i < (int)GUS_COUNT(kind_id); i++)
        if (tui_dlg_get_radio(d, ID_REC_LIST) == (int)kind_id[i])
            p->kind = (u8)i;
    p->envelope = (u8)tui_dlg_get_sel(d, ID_REC_SIZE);
    i = tui_dlg_get_radio(d, ID_REC_PS);
    drv = i == ID_REC_TEXT ? &pr_drv_text : i == ID_REC_PCL ? &pr_drv_pcl
        : &pr_drv_ps;
    tui_dlg_get_text(d, ID_REC_PRINTER, printer, sizeof printer);
    tui_dlg_get_text(d, ID_REC_FILE, path, sizeof path);
    tui_dlg_free(d);
    if (id != IDOK)
        return;
    by_name = rec_print_driver(os_path_ext(path));
    print_to(p, by_name != NULL ? by_name : drv, path, printer);
}
