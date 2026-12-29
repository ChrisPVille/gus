/* wrprint.c -- printing and export (WR-7). One job at a time runs in idle
 * slices on a copy of the document, so that the user can go on writing. If
 * there is no memory for a copy it runs at once, with a progress box. */
#include "wr_int.h"
#include "app_int.h"            /* app_module_use */
#include "gusres.h"
#include <string.h>

#define OUT_BUF 4096U
#define SLICE_LINES 2           /* units of a job in one idle slice */
#define WAIT_LINES 20           /* and while the user waits */

const PrDriver *wr_driver(int fmt)
{
    return fmt == WF_PS ? &pr_drv_ps : fmt == WF_PDF ? &pr_drv_pdf
           : fmt == WF_PCL ? &pr_drv_pcl : &pr_drv_text;
}

int wr_print_format(void)
{
    const char *s = app_setting("print.driver", "ps");

    return gus_stricmp(s, "text") == 0 ? WF_TEXT
           : gus_stricmp(s, "pcl") == 0 ? WF_PCL : WF_PS;
}

/* ================= the job ================= */

typedef struct Print {
    WrLayout l;
    const WrPrinter *how;       /* NULL: l.job, else: */
    void *own;
    TxDoc *copy;                /* NULL: works on the document itself */
    GssSheet *sheet;            /* of the copy */
    const PrDriver *drv;
    u16 from, to;               /* pages, to = 0: all */
    u16 printed;
    u8 on;                      /* the page being laid out is wanted */
    u8 spool;
    OsFile f;
    IoWr w;
    u8 *buf;
    u16 shown;                  /* page in the status line */
    char path[GUS_PATH_MAX];    /* "" for the printer */
    char name[OS_NAME_MAX];     /* of the document */
} Print;

static Print *job;

int wr_printing(void)
{
    return job != NULL;
}

/* ---- a driver that passes on some of the pages ---- */

static int some_begin_doc(PrOut *o)
{
    return job->drv->begin_doc(o);
}

static int some_begin_page(PrOut *o, u16 number)
{
    job->on = (u8)(number >= job->from && number <= job->to);
    if (!job->on)
        return GE_OK;
    job->printed++;
    return job->drv->begin_page(o, number);
}

static int some_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                     const u8 *s, u16 n)
{
    return job->on ? job->drv->text(o, x, y, font, size, s, n) : GE_OK;
}

static int some_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                     PrLen w)
{
    return job->on ? job->drv->rule(o, x0, y0, x1, y1, w) : GE_OK;
}

static int some_end_page(PrOut *o)
{
    return job->on ? job->drv->end_page(o) : GE_OK;
}

static int some_end_doc(PrOut *o, u16 pages)
{
    (void)pages;
    return job->drv->end_doc(o, job->printed);
}

static int some_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen w)
{
    return job->on && job->drv->area != NULL
        ? job->drv->area(o, xy, n, grey, w) : GE_OK;
}

static const PrDriver some_flow = {
    "some", 0, some_begin_doc, some_begin_page, some_text, some_rule,
    some_end_page, some_end_doc, some_area
};
static const PrDriver some_fixed = {
    "some", 1, some_begin_doc, some_begin_page, some_text, some_rule,
    some_end_page, some_end_doc, some_area
};

/* ---- beginning and ending ---- */

static int copy_progress(u16 permille)
{
    return tui_progress_update(permille);
}

static u16 job_pages(void)
{
    return job->how != NULL ? job->how->pages(job->own)
                            : pr_job_pages(job->l.job);
}

static int job_step(u16 units)
{
    return job->how != NULL ? job->how->step(job->own, units)
                            : pr_job_step(job->l.job, units);
}

/* Closes the output and frees the job. */
static int close_job(void)
{
    Print *p = job;
    int rc = GE_OK;

    if (p->how == NULL)
        wr_layout_end(&p->l);
    else if (p->own != NULL)
        p->how->end(p->own);
    if (p->f >= 0)
        rc = p->spool ? os_spool_close(p->f) : os_close(p->f);
    gss_free(p->sheet);
    if (p->copy != NULL)
        tx_doc_free(p->copy);
    mem_pfree(p->buf);
    mem_pfree(p);
    job = NULL;
    return rc;
}

/* Ends the job and tells the user. rc is how it went. */
static int end_job(int rc)
{
    static char msg[120], path[GUS_PATH_MAX], name[OS_NAME_MAX];
    u16 pages = 0;
    int rc2;

    if (rc == GE_OK) {
        pages = job->to ? job->printed : job_pages();
        rc = io_flush(&job->w);
    }
    gus_strlcpy(path, job->path, sizeof path);
    gus_strlcpy(name, job->name, sizeof name);
    rc2 = close_job();
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK && path[0])
        os_remove(path);
    if (rc == GE_CANCEL)
        gus_fmt(msg, sizeof msg, tui_str(STR_WR_PR_STOPPED), name);
    else if (rc != GE_OK)
        gus_fmt(msg, sizeof msg, tui_str(STR_WR_PR_FAILED), name,
                wr_reason(rc));
    else if (path[0])
        gus_fmt(msg, sizeof msg, tui_str(STR_WR_PR_EXPORTED),
                os_path_base(path), (unsigned)pages);
    else
        gus_fmt(msg, sizeof msg, tui_str(STR_WR_PR_DONE), name,
                (unsigned)pages);
    tui_status_hint("");
    app_notify(msg);
    return rc;
}

/* What the job lays out: a copy with its own sheet if there is memory. */
static int make_copy(Print *p, const WrDoc *d, int view)
{
    int rc;

    tui_progress_begin(tui_str(STR_WR_PRINT_TITLE), tui_str(STR_WR_COPYING));
    rc = wr_viewed(&p->copy, d->tx, view, 0, copy_progress);
    tui_progress_end();
    if (rc != GE_OK)
        return rc;
    rc = wr_sheet_new(&p->sheet, d->kind, p->copy, doc_path(d->doc));
    if (rc == GE_OK)
        return GE_OK;
    tx_doc_free(p->copy);
    p->copy = NULL;
    return rc;
}

static int open_output(Print *p, const WrOutput *o)
{
    p->buf = (u8 *)mem_palloc(OUT_BUF);
    if (p->buf == NULL)
        return GE_NOMEM;
    if (o->path != NULL) {
        gus_strlcpy(p->path, o->path, sizeof p->path);
        p->f = os_open(o->path, OS_WR | OS_CREATE | OS_TRUNC);
    } else {
        p->spool = 1;
        p->f = os_spool_open(o->printer);
    }
    if (p->f < 0)
        return p->f;
    io_wr_file(&p->w, p->f, p->buf, OUT_BUF);
    return GE_OK;
}

static int start(WrDoc *d, const WrOutput *o)
{
    Print *p = job;
    const PrDriver *drv = p->drv = wr_driver(o->fmt);
    const TxDoc *tx;
    const GssSheet *sheet;
    int rc = make_copy(p, d, o->view);

    /* Another view takes a copy. */
    if (rc != GE_OK && (rc != GE_NOMEM || o->view != TXV_SHOWN))
        return rc;
    tx = p->copy != NULL ? p->copy : d->tx;
    sheet = p->copy != NULL ? p->sheet : d->sheet;
    p->how = d->kind->print;
    rc = p->how != NULL ? GE_OK : wr_layout_begin(&p->l, tx, sheet, NULL);
    if (rc != GE_OK)
        return rc;
    rc = open_output(p, o);
    if (rc != GE_OK)
        return rc;
    p->l.page.copies = o->copies;
    if (o->to) {
        p->from = o->from;
        p->to = o->to;
        drv = drv->fixed_pitch ? &some_fixed : &some_flow;
    }
    if (p->how != NULL)
        return p->how->begin(&p->own, tx, sheet, doc_path(d->doc), o, drv,
                             &p->w);
    /* The page table is right for drivers that use the printer's fonts. */
    return pr_job_begin(&p->l.job, &p->l.src, &p->l.page, drv, &p->w, NULL,
                        wr_layout_flags(&p->l, tx,
                                        drv->fixed_pitch || o->view != TXV_SHOWN
                                        ? NULL : d));
}

int wr_print_start(WrDoc *d, const WrOutput *o)
{
    char name[OS_NAME_MAX];
    int rc;

    wr_doc_name(d, name, sizeof name);
    if (job != NULL) {
        tui_msgbox(tui_str(STR_WR_PRINT_TITLE), tui_str(STR_WR_PR_BUSY),
                   TUI_MB_OK);
        return GE_BUSY;
    }
    job = (Print *)mem_pcalloc(sizeof *job);
    if (job == NULL) {
        rc = GE_NOMEM;
    } else {
        job->f = -1;
        gus_strlcpy(job->name, name, sizeof job->name);
        rc = start(d, o);
        if (rc != GE_OK) {
            (void)close_job();
            if (o->path != NULL)
                os_remove(o->path);
        }
    }
    if (rc != GE_OK) {
        if (rc != GE_CANCEL)
            wr_error(STR_WR_CANNOT_PRINT, name, rc);
        return rc;
    }
    /* Without a copy the text must not change under the job. */
    if (job->copy == NULL)
        return wr_print_wait();
    tui_status_hint(tui_str(STR_WR_PR_BEGUN));
    return GE_OK;
}

/* ---- running ---- */

/* Shows which page the job is at. */
static void show_page(void)
{
    char key[16], buf[100];
    u16 no = (u16)(job_pages() + 1);

    if (no == job->shown)
        return;
    job->shown = no;
    tui_key_label(CMD_FILE_CANCELPRINT, KC_EDIT, key, sizeof key);
    gus_fmt(buf, sizeof buf, tui_str(STR_WR_PR_PAGE), (unsigned)no, key);
    tui_status_hint(buf);
}

int wr_print_slice(void)
{
    int rc;

    if (job == NULL)
        return 0;
    rc = job_step(SLICE_LINES);
    if (rc != GE_BUSY) {
        (void)end_job(rc);
        return 0;
    }
    show_page();
    return 1;
}

int wr_print_wait(void)
{
    const TxDoc *tx;
    int rc = GE_BUSY;
    u16 page, all;

    if (job == NULL)
        return GE_OK;
    /* The end is not known: a guess from the length, 2,500 characters to a
     * page, is good enough for the bar. */
    tx = job->copy;
    all = (u16)(tx != NULL ? tx_len(tx->text) / 2500 + 2 : 40);
    tui_progress_begin(tui_str(STR_WR_PRINT_TITLE), tui_str(STR_WR_PRINTING));
    while (rc == GE_BUSY) {
        rc = job_step(WAIT_LINES);
        page = (u16)GUS_MIN(job_pages(), all);
        if (rc == GE_BUSY &&
            tui_progress_update((u16)((u32)page * 1000 / all)) != GE_OK)
            rc = GE_CANCEL;
    }
    tui_progress_end();
    return end_job(rc);
}

void wr_print_cancel(void)
{
    if (job != NULL)
        (void)end_job(GE_CANCEL);
}

/* ================= the print dialog ================= */

/* Reads a number from 1 to most; if it is none says why and returns 0. */
static int number_in(TuiDlg *d, int id, u16 why, i32 most, u16 *v)
{
    i32 n;

    if (!tui_dlg_get_num(d, id, &n) || n < 1 || n > most) {
        tui_msgbox(tui_str(STR_WR_PRINT_TITLE), tui_str(why), TUI_MB_OK);
        tui_dlg_focus(d, id);
        return 0;
    }
    *v = (u16)n;
    return 1;
}

static int print_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    WrOutput *o = (WrOutput *)ctx;

    if (msg == TUI_DM_CHANGE && (id == ID_WR_PAGE_FROM ||
                                 id == ID_WR_PAGE_TO))
        tui_dlg_set_radio(d, ID_WR_SOME);
    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    if (!number_in(d, ID_WR_COPIES, STR_WR_BAD_COPIES, 99, &o->copies))
        return 1;
    o->from = o->to = 0;
    if (tui_dlg_get_radio(d, ID_WR_SOME) != ID_WR_SOME)
        return 0;
    if (!number_in(d, ID_WR_PAGE_FROM, STR_WR_BAD_RANGE, 32767, &o->from) ||
        !number_in(d, ID_WR_PAGE_TO, STR_WR_BAD_RANGE, 32767, &o->to))
        return 1;
    if (o->to < o->from) {
        tui_msgbox(tui_str(STR_WR_PRINT_TITLE), tui_str(STR_WR_BAD_RANGE),
                   TUI_MB_OK);
        return 1;
    }
    return 0;
}

/* The rows of the list of views. */
static void view_row(void *ctx, u16 row, char *buf, u16 size)
{
    static const u16 name[] = {
        STR_WR_AS_SHOWN, STR_WR_AS_ACCEPTED, STR_WR_AS_ORIGINAL
    };

    (void)ctx;
    gus_strlcpy(buf, tui_str(name[row]), size);
}

/* The choice of TXV_*, which a document without suggestions does not have. */
static void put_views(TuiDlg *d, const WrDoc *doc)
{
    tui_dlg_list(d, ID_WR_VIEW, 3, view_row, NULL);
    tui_dlg_enable(d, ID_WR_VIEW, tx_sug_count(doc->tx) > 0);
}

/* Asks how to print a document, and prints it. */
static void print_doc(WrDoc *doc)
{
    static char printer[61];
    WrOutput o;
    TuiDlg *d;
    const char *topic;
    int id;

    memset(&o, 0, sizeof o);
    d = tui_dlg_create(DLG_WR_PRINT, print_proc, &o);
    if (d == NULL) {
        wr_error(STR_WR_CANNOT_PRINT, "", GE_NOMEM);
        return;
    }
    tui_dlg_set_text(d, ID_WR_PRINTER, app_setting("printer", ""));
    id = wr_print_format();
    tui_dlg_set_radio(d, id == WF_TEXT ? ID_WR_AS_TEXT
                         : id == WF_PCL ? ID_WR_AS_PCL : ID_WR_AS_PS);
    tui_dlg_set_num(d, ID_WR_COPIES, 1);
    tui_dlg_set_radio(d, ID_WR_ALL);
    put_views(d, doc);
    topic = tui_help_context("write.print");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_get_text(d, ID_WR_PRINTER, printer, sizeof printer);
    o.printer = printer[0] ? printer : NULL;
    o.view = (u8)tui_dlg_get_sel(d, ID_WR_VIEW);
    o.fmt = tui_dlg_get_radio(d, ID_WR_AS_PS);
    o.fmt = o.fmt == ID_WR_AS_TEXT ? WF_TEXT
            : o.fmt == ID_WR_AS_PCL ? WF_PCL : WF_PS;
    tui_dlg_free(d);
    if (id == IDOK)
        (void)wr_print_start(doc, &o);
}

void wr_print_dialog(WrWin *w)
{
    print_doc(w->d);
}

int wr_print_file(const char *path)
{
    WrDoc *d;
    int rc = app_module_use(&write_module);

    if (rc == GE_OK)
        rc = wr_doc_open(&d, path, DOC_READONLY, NULL);
    if (rc != GE_OK)
        return rc;
    print_doc(d);               /* the job works on a copy */
    wr_doc_release(d);
    return GE_OK;
}

/* ================= export ================= */

/* Writes a file in a format; the pages of a printed one in the
 * background. */
static int export_to(WrWin *w, const char *path, int fmt, int width, int view)
{
    TxDoc *copy = NULL;
    WrOutput o;
    int rc;

    if (fmt >= WF_PS) {
        memset(&o, 0, sizeof o);
        o.fmt = fmt;
        o.path = path;
        o.view = (u8)view;
        return wr_print_start(w->d, &o);
    }
    rc = tx_sug_count(w->d->tx) == 0 ? GE_OK
         : wr_viewed(&copy, w->d->tx, view, 1, NULL);
    if (rc == GE_OK)
        rc = wr_write_file(copy != NULL ? copy : w->d->tx, path, fmt, width);
    if (copy != NULL)
        tx_doc_free(copy);
    if (rc != GE_OK)
        wr_error(STR_WR_CANNOT_EXPORT, os_path_base(path), rc);
    else
        tui_status_msgf(tui_str(STR_WR_SAVED), os_path_base(path));
    return rc;
}

static int export_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    i32 v;

    (void)ctx;
    if (msg == TUI_DM_CHANGE && id == ID_WR_WIDTH)
        tui_dlg_set_radio(d, ID_WR_X_TXT);
    if (msg == TUI_DM_BUTTON && id == IDOK &&
        (!tui_dlg_get_num(d, ID_WR_WIDTH, &v) ||
         (v != 0 && (v < 20 || v > 250)))) {
        tui_msgbox(tui_str(STR_WR_EXPORT), tui_str(STR_WR_BAD_WIDTH),
                   TUI_MB_OK);
        tui_dlg_focus(d, ID_WR_WIDTH);
        return 1;
    }
    return 0;
}

int wr_export(WrWin *w, const char *path)
{
    static char buf[GUS_PATH_MAX];
    static int last = ID_WR_X_PDF;
    static i32 width = 72;
    TuiDlg *d;
    const char *topic;
    int id, fmt = WF_PDF, rc, view;

    if (path != NULL) {         /* from a macro: the extension decides */
        fmt = wr_format_of(path);
        rc = os_path_abs(buf, sizeof buf, path);
        if (fmt == WF_GW)       /* Save As writes these */
            rc = GE_UNSUPPORTED;
        if (rc != GE_OK) {
            wr_error(STR_WR_CANNOT_EXPORT, os_path_base(path), rc);
            return rc;
        }
        return export_to(w, buf, fmt, 0, TXV_SHOWN);
    }
    d = tui_dlg_create(DLG_WR_EXPORT, export_proc, NULL);
    if (d == NULL) {
        wr_error(STR_WR_CANNOT_EXPORT, "", GE_NOMEM);
        return GE_NOMEM;
    }
    tui_dlg_set_radio(d, last);
    tui_dlg_set_num(d, ID_WR_WIDTH, width);
    put_views(d, w->d);
    topic = tui_help_context("write.export");
    id = tui_dlg_run(d);
    view = (int)tui_dlg_get_sel(d, ID_WR_VIEW);
    if (id == IDOK) {
        last = tui_dlg_get_radio(d, ID_WR_X_PDF);
        (void)tui_dlg_get_num(d, ID_WR_WIDTH, &width);
    }
    tui_dlg_free(d);
    if (id == IDOK) {
        fmt = last == ID_WR_X_PDF ? WF_PDF : last == ID_WR_X_PS ? WF_PS
            : last == ID_WR_X_PCL ? WF_PCL
            : last == ID_WR_X_TEXT ? WF_TEXT : last == ID_WR_X_MD ? WF_MD
                                                                  : WF_TXT;
        wr_doc_path_for(w->d, buf, sizeof buf, wr_format_ext(fmt));
        id = tui_file_dialog(tui_str(STR_WR_EXPORT), buf, sizeof buf,
                             wr_format_ext(fmt), TUI_FD_SAVE);
    }
    tui_help_context(topic);
    return id == IDOK ? export_to(w, buf, fmt, (int)width, view) : GE_CANCEL;
}
