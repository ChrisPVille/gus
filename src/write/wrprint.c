/* wrprint.c -- printing and export (WR-7): a copy of the document for the
 * print queue of the session (appprint.h), so that the user can go on writing.
 * If there is no memory for a copy it is printed at once, with a progress
 * box. */
#include "wr_int.h"
#include "app_int.h"            /* app_module_use */
#include "appprint.h"
#include "gusres.h"
#include <string.h>

const PrDriver *wr_driver(int fmt)
{
    return fmt == WF_PS ? &pr_drv_ps : fmt == WF_PDF ? &pr_drv_pdf
           : fmt == WF_PCL ? &pr_drv_pcl : fmt == WF_FX ? pr_driver("fx")
           : fmt == WF_LQ ? pr_driver("lq") : &pr_drv_text;
}

int wr_print_format(void)
{
    const int fmt = wr_format(app_setting("print.driver", "ps"));

    return fmt < WF_PS || fmt == WF_PDF ? WF_PS : fmt;
}

/* ================= the job ================= */

/* What the queue prints, until release(). */
typedef struct Print {
    WrLayout l;
    const WrPrinter *how;       /* NULL: the layout, else: */
    void *own;
    WrOutput o;                 /* path and printer are the queue's */
    const TxDoc *tx;
    const GssSheet *use;
    TxDoc *copy;                /* NULL: works on the document itself */
    GssSheet *sheet;            /* of the copy */
    char path[GUS_PATH_MAX];    /* of the document */
} Print;

static int own_begin(void *ctx, const PrDriver *drv, IoWr *w)
{
    Print *p = (Print *)ctx;

    return p->how->begin(&p->own, p->tx, p->use, p->path, &p->o, drv, w);
}

static int own_step(void *ctx, u16 units)
{
    Print *p = (Print *)ctx;

    return p->how->step(p->own, units);
}

static u16 own_pages(const void *ctx)
{
    const Print *p = (const Print *)ctx;

    return p->own != NULL ? p->how->pages(p->own) : (u16)0;
}

static void release(void *ctx)
{
    Print *p = (Print *)ctx;

    if (p->how == NULL)
        wr_layout_end(&p->l);
    else if (p->own != NULL)
        p->how->end(p->own);
    gss_free(p->sheet);
    if (p->copy != NULL)
        tx_doc_free(p->copy);
    mem_pfree(p);
}

static int copy_progress(u16 permille)
{
    return tui_progress_update(permille);
}

/* What the job lays out: a copy with its own sheet if there is memory. */
static int make_copy(Print *p, const WrDoc *d, int view)
{
    int rc;

    tui_progress_begin(tui_str(STR_WR_PRINT_TITLE), tui_str(STR_WR_COPYING));
    rc = wr_out_copy(&p->copy, d, view, 0, copy_progress);
    tui_progress_end();
    if (rc != GE_OK)
        return rc;
    rc = wr_sheet_new(&p->sheet, d->kind, p->copy, doc_path(d->doc));
    if (rc == GE_OK && d->kind == &wr_kind)
        rc = wr_generate_at(p->copy, p->sheet, doc_path(d->doc));
    if (rc == GE_OK)
        return GE_OK;
    gss_free(p->sheet);
    p->sheet = NULL;
    tx_doc_free(p->copy);
    p->copy = NULL;
    return rc;
}

/* Gets everything ready for the queue. */
static int prepare(Print *p, AppPrint *a, WrDoc *d, const WrOutput *o)
{
    const WrDoc *known = d;
    int rc = make_copy(p, d, o->view);

    const int book = d->kind == &wr_kind && wr_is_book(d->tx);

    /* Another view takes a copy, and so do the chapters of a book. */
    if (rc != GE_OK && (rc != GE_NOMEM || o->view != TXV_SHOWN || book))
        return rc;
    p->o = *o;
    p->o.path = p->o.printer = NULL;
    p->tx = p->copy != NULL ? p->copy : d->tx;
    p->use = p->copy != NULL ? p->sheet : d->sheet;
    gus_strlcpy(p->path, doc_path(d->doc), sizeof p->path);
    p->how = d->kind->print;
    if (p->how != NULL) {
        a->begin = own_begin;
        a->step = own_step;
        a->pages = own_pages;
        return GE_OK;
    }
    rc = wr_layout_begin(&p->l, p->tx, p->use, NULL);
    if (rc != GE_OK)
        return rc;
    wr_layout_path(&p->l, p->path);
    p->l.page.copies = o->copies;
    /* The page table is right for drivers that use the printer's fonts. */
    if (a->drv->fixed_pitch || o->view != TXV_SHOWN || book)
        known = NULL;
    if (o->type != 0 && p->l.page.type != (o->type & ~WR_TYPE_SET)) {
        p->l.page.type = (u8)(o->type & ~WR_TYPE_SET);
        known = NULL;
    }
    a->src = p->l.src;
    a->page = &p->l.page;
    a->flags = wr_layout_flags(&p->l, p->tx, known);
    return GE_OK;
}

int wr_print_start(WrDoc *d, const WrOutput *o)
{
    char name[OS_NAME_MAX];
    AppPrint a;
    Print *p = (Print *)mem_pcalloc(sizeof *p);
    int rc = GE_NOMEM;

    wr_doc_name(d, name, sizeof name);
    wr_links_opened(d);         /* they are read again before printing */
    if (p != NULL) {
        memset(&a, 0, sizeof a);
        a.name = name;
        a.path = o->path;
        a.printer = o->printer;
        a.drv = wr_driver(o->fmt);
        a.from = o->from;
        a.to = o->to;
        /* 2,500 characters to a page: good enough for a bar. */
        a.guess = (u16)(tx_len(d->tx->text) / 2500 + 2);
        a.release = release;
        a.ctx = p;
        rc = prepare(p, &a, d, o);
        if (rc == GE_OK) {
            /* Without a copy the text must not change under the job. */
            a.now = (u8)(p->copy == NULL);
            rc = app_print_start(&a);
            tui_idle_in(0);     /* the user has asked for it: no pause first */
            if (a.now)
                return rc;      /* he has been told */
        } else {
            release(p);
        }
    }
    if (rc != GE_OK && rc != GE_CANCEL)
        wr_error(STR_WR_CANNOT_PRINT, name, rc);
    return rc;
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
    const char *s = tui_str(STR_WR_VIEWS);
    u16 n;

    (void)ctx;
    while (row > 0 && *s)
        if (*s++ == '\n')
            row--;
    for (n = 0; s[n] && s[n] != '\n' && n < size - 1; n++)
        buf[n] = s[n];
    buf[n] = 0;
}

/* The choice of TXV_*, which a document without suggestions does not have. */
static void put_views(TuiDlg *d, const WrDoc *doc)
{
    tui_dlg_list(d, ID_WR_VIEW, 3, view_row, NULL);
    tui_dlg_enable(d, ID_WR_VIEW, tx_sug_count(doc->tx) > 0);
}

/* The formats in the order of their radio buttons. */
static const u8 print_as[] = { WF_PS, WF_PCL, WF_FX, WF_LQ, WF_TEXT };

/* Asks how to print a document, and prints it. */
static void print_doc(WrDoc *doc)
{
    char printer[61];
    WrOutput o;
    TuiDlg *d;
    const char *topic, *spec;
    int id;
    u16 i;

    memset(&o, 0, sizeof o);
    d = tui_dlg_create(DLG_WR_PRINT, print_proc, &o);
    if (d == NULL) {
        wr_error(STR_WR_CANNOT_PRINT, "", GE_NOMEM);
        return;
    }
    tui_dlg_set_text(d, ID_WR_PRINTER, app_setting("printer", ""));
    id = wr_print_format();
    for (i = 0; i < GUS_COUNT(print_as) - 1 && print_as[i] != id; i++)
        ;
    tui_dlg_set_radio(d, ID_WR_AS_PS + (int)i);
    spec = tx_prop_get(doc->tx, "page");
    tui_dlg_set_check(d, ID_WR_HYPHEN, wr_page_word(spec, "hyphen"));
    tui_dlg_set_check(d, ID_WR_KERN, wr_page_word(spec, "kern"));
    tui_dlg_set_num(d, ID_WR_COPIES, 1);
    tui_dlg_set_radio(d, ID_WR_ALL);
    put_views(d, doc);
    topic = tui_help_context("write.print");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_get_text(d, ID_WR_PRINTER, printer, sizeof printer);
    o.printer = printer[0] ? printer : NULL;
    o.view = (u8)tui_dlg_get_sel(d, ID_WR_VIEW);
    o.fmt = print_as[tui_dlg_get_radio(d, ID_WR_AS_PS) - ID_WR_AS_PS];
    o.type = (u8)(WR_TYPE_SET |
                  (tui_dlg_get_check(d, ID_WR_HYPHEN) ? PR_TYPE_HYPHEN : 0) |
                  (tui_dlg_get_check(d, ID_WR_KERN) ? PR_TYPE_KERN : 0));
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
    app_tell_begin(tui_str(STR_WR_EXPORT), tui_str(STR_DOC_WRITING),
                   tx_len(w->d->tx->text));
    rc = tx_sug_count(w->d->tx) == 0 && !wr_is_book(w->d->tx) ? GE_OK
         : wr_out_copy(&copy, w->d, view, 1, tui_progress_update);
    if (rc == GE_OK)
        rc = wr_write_file(copy != NULL ? copy : w->d->tx, path, fmt, width);
    app_tell_end();
    if (copy != NULL)
        tx_doc_free(copy);
    if (rc != GE_OK)
        wr_error(STR_WR_CANNOT_EXPORT, os_path_base(path), rc);
    else
        app_notifyf(tui_str(STR_WR_SAVED), os_path_base(path));
    return rc;
}

int wr_export(WrWin *w, const char *path)
{
    char buf[GUS_PATH_MAX];
    static u8 last, width = 72;
    TuiExport x;
    int fmt, rc, small;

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
    memset(&x, 0, sizeof x);
    x.title = STR_WR_EXPORT;
    x.types = STR_WR_X_TYPES;
    x.opts = TUI_XO_WIDTH | TUI_XO_SMALL;
    if (tx_sug_count(w->d->tx) > 0) {
        x.opts |= TUI_XO_VIEW;
        x.views = STR_WR_VIEWS;
    }
    small = gus_stricmp(app_setting("print.compress", "on"), "off") != 0;
    x.small = (u8)small;
    x.width = width;
    x.type = last;
    wr_doc_path_for(w->d, buf, sizeof buf, "pdf");
    if (tui_export_dialog(&x, buf, sizeof buf) != IDOK)
        return GE_CANCEL;
    last = (u8)x.type;
    width = x.width;
    if (x.small != small)
        (void)app_setting_set("print.compress", small ? "off" : "on");
    return export_to(w, buf, wr_format_by(x.ext), width, x.view);
}

int wr_export_file(const char *from, const char *to, int fmt)
{
    WrDoc *d;
    WrOutput o;
    int rc = app_module_use(&write_module);

    if (rc == GE_OK)
        rc = wr_doc_open(&d, from, DOC_READONLY, NULL);
    if (rc != GE_OK)
        return rc;
    memset(&o, 0, sizeof o);
    o.fmt = fmt;
    o.path = to;
    rc = wr_print_start(d, &o); /* works on a copy */
    wr_doc_release(d);
    return rc;
}
