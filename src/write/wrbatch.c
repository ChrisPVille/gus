/* wrbatch.c -- Write on the command line (design rule 12, FF-7): converts,
 * exports and prints without a screen.
 *
 * Exit status 0, or 1 after a line on standard error. */
#include "wr_int.h"
#include "gusrec.h"             /* envelopes */
#include "gusres.h"
#include <string.h>

#define BUF 4096U
#define STEP_LINES 1000U

typedef struct Args {
    const char *in;             /* NULL or "-": standard input */
    const char *out;            /* NULL or "-": standard output */
    const char *style, *date, *printer;
    int from, to;               /* WF_* */
    int width, copies;
    int view;                   /* TXV_* */
    const char *data, *where;   /* mail merge: a file, "field=text" */
    WrMergeOut how;
    u8 reflow, print, help;
} Args;

/* ================= messages ================= */

/* One line on standard error; returns the exit status. */
static int complain(u16 fmt, const char *what, int status)
{
    static char buf[GUS_PATH_MAX + 100];

    gus_fmt(buf, sizeof buf, tui_str(fmt), what, wr_reason(status));
    gus_strlcat(buf, os_names_83() ? "\r\n" : "\n", sizeof buf);
    (void)os_write(OS_STDERR, buf, (u16)strlen(buf));
    return 1;
}

static void put_help(IoWr *w, const char *s)
{
    for (; *s; s++) {
        if (*s == '\n' && os_names_83())
            io_putc(w, '\r');
        io_putc(w, (u8)*s);
    }
}

static int show_help(void)
{
    u8 buf[128];
    IoWr w;

    io_wr_file(&w, OS_STDOUT, buf, sizeof buf);
    put_help(&w, tui_str(STR_WR_USAGE));
#ifdef GUS_FULL
    put_help(&w, tui_str(STR_WR_USAGE_X));
#endif
    return io_flush(&w) == GE_OK ? 0 : 1;
}

static int is_std(const char *path)
{
    return path == NULL || strcmp(path, "-") == 0;
}

/* ================= the command line ================= */

#ifdef GUS_FULL
/* "3x8": labels across and down. */
static int set_labels(Args *a, const char *v)
{
    i32 across, down;
    const int n = gus_atoi(v, &across);

    if (n == 0 || v[n] != 'x' || gus_atoi(v + n + 1, &down) == 0 ||
        across < 1 || across > 9 || down < 1 || down > 30)
        return 0;
    a->how.kind = WR_MP_LABELS;
    a->how.across = (u8)across;
    a->how.down = (u8)down;
    return 1;
}
#endif

/* Stores the value of an option. Returns 0 if it makes no sense. */
static int set_option(Args *a, const char *opt, const char *v)
{
    i32 n;

    if (strcmp(opt, "--import") == 0) {
        a->from = wr_format(v);
        return a->from != WF_NONE && a->from <= WF_RTF;
    }
    if (strcmp(opt, "--export") == 0) {
        a->to = wr_format(v);
        return a->to != WF_NONE;
    }
    if (strcmp(opt, "--width") == 0) {
        if (gus_atoi(v, &n) != (int)strlen(v) || n < 0 || n > 250)
            return 0;
        a->width = (int)n;
    } else if (strcmp(opt, "--copies") == 0) {
        if (gus_atoi(v, &n) != (int)strlen(v) || n < 1 || n > 99)
            return 0;
        a->copies = (int)n;
    } else if (strcmp(opt, "--suggestions") == 0) {
        a->view = strcmp(v, "shown") == 0 ? TXV_SHOWN
                  : strcmp(v, "accepted") == 0 ? TXV_ACCEPTED
                  : strcmp(v, "original") == 0 ? TXV_ORIGINAL : -1;
        return a->view >= 0;
#ifdef GUS_FULL
    } else if (strcmp(opt, "--data") == 0) {
        a->data = v;
    } else if (strcmp(opt, "--where") == 0) {
        a->where = v;
        return strchr(v, '=') != NULL;
    } else if (strcmp(opt, "--labels") == 0) {
        return set_labels(a, v);
    } else if (strcmp(opt, "--envelopes") == 0) {
        a->how.kind = WR_MP_ENVELOPES;
        a->how.envelope = (u8)rec_envelope_named(v);
        return rec_envelope_named(v) >= 0;
#endif
    } else if (strcmp(opt, "--style") == 0) {
        a->style = v;
    } else if (strcmp(opt, "--date") == 0) {
        a->date = v;
    } else if (strcmp(opt, "--printer") == 0) {
        a->printer = v;
    } else {
        a->out = v;             /* -o */
    }
    return 1;
}

static const char *const valued[] = {
    "--import", "--export", "--width", "--style", "--date", "--printer",
    "--copies", "--suggestions",
#ifdef GUS_FULL
    "--data", "--where", "--labels", "--envelopes",
#endif
    "--out", "-o"
};

/* Returns 0, or 1 after a message. */
static int parse(Args *a, int argc, char **argv)
{
    int i;
    u16 k;

    memset(a, 0, sizeof *a);
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0) {
            a->help = 1;
            return 0;
        }
        if (strcmp(argv[i], "--reflow") == 0) {
            a->reflow = 1;
            continue;
        }
#ifdef GUS_FULL
        if (strcmp(argv[i], "--merge") == 0)
            continue;           /* --data says it */
#endif
        if (strcmp(argv[i], "--print") == 0) {
            a->print = 1;
            continue;
        }
        if (argv[i][0] != '-' || argv[i][1] == 0) {
            if (a->in != NULL)
                return complain(STR_WR_B_FILES, argv[i], 0);
            a->in = argv[i];
            continue;
        }
        for (k = 0; k < GUS_COUNT(valued); k++)
            if (strcmp(argv[i], valued[k]) == 0)
                break;
        if (k == GUS_COUNT(valued))
            return complain(STR_WR_B_OPTION, argv[i], 0);
        if (i + 1 >= argc)
            return complain(STR_WR_B_NOVALUE, argv[i], 0);
        if (!set_option(a, valued[k], argv[i + 1]))
            return complain(STR_WR_B_VALUE, argv[i + 1], 0);
        i++;
    }
    return 0;
}

/* Fills in what was not said. */
static int complete(Args *a)
{
    if (a->from == WF_NONE)
        a->from = is_std(a->in) ? WF_GW : wr_format_of(a->in);
    if (a->from > WF_RTF)
        return complain(STR_WR_B_VALUE, a->in, 0);
    if (a->print) {
        if (a->to == WF_NONE)
            a->to = wr_print_format();
        if (a->to < WF_PS || a->out != NULL)
            return complain(STR_WR_B_PRINT, "", 0);
    } else if (a->to == WF_NONE) {
        if (is_std(a->out))
            return complain(STR_WR_B_NOFORMAT, "", 0);
        a->to = wr_format_of(a->out);
    }
    return 0;
}

/* ================= output ================= */

#ifdef GUS_FULL
/* The data of a mail merge with the records that are wanted. */
static int open_data(const Args *a, WrSource **s)
{
    char field[64];
    const char *text;
    int rc = wr_src_open(s, a->data);

    if (rc != GE_OK || a->where == NULL)
        return rc;
    text = strchr(a->where, '=') + 1;
    gus_strlcpy(field, a->where, (u16)GUS_MIN(sizeof field,
                                              (u16)(text - a->where)));
    rc = wr_src_where(*s, field, text);
    if (rc != GE_OK) {
        wr_src_close(*s);
        *s = NULL;
    }
    return rc;
}

/* The chapters of a book in place of their names. */
static int put_together(const Args *a, TxDoc **tx, char *bad, u16 size)
{
    TxDoc *all;
    int rc;

    if ((a->to == WF_GW && a->data == NULL) || !wr_is_book(*tx))
        return GE_OK;
    rc = wr_book_build(&all, *tx, is_std(a->in) ? "" : a->in, TXV_SHOWN, bad,
                       size);
    if (rc == GE_OK) {
        tx_doc_free(*tx);
        *tx = all;
    }
    return rc;
}

/* A mail merge as pages: a text for each record. */
static int write_merged(const Args *a, const TxDoc *tx, IoWr *w)
{
    WrSource *s;
    void *job;
    int rc = open_data(a, &s);

    if (rc == GE_OK)
        rc = wr_mjob_new(&job, tx, is_std(a->in) ? "" : a->in, s, &a->how);
    if (rc != GE_OK)
        return rc;
    rc = wr_mjob_begin(job, wr_driver(a->to), w);
    if (rc == GE_OK)
        do
            rc = wr_mjob_step(job, STEP_LINES);
        while (rc == GE_BUSY);
    wr_mjob_free(job);
    return rc != GE_OK ? rc : io_flush(w);
}

/* A mail merge as one document in place of the form. */
static int merge(const Args *a, TxDoc **tx)
{
    WrSource *s;
    TxDoc *all;
    int rc = open_data(a, &s);

    if (rc != GE_OK)
        return rc;
    rc = s->rows == 0 ? GE_NOTFOUND : wr_merge_all(&all, *tx, s, NULL);
    wr_src_close(s);
    if (rc == GE_OK) {
        tx_doc_free(*tx);
        *tx = all;
    }
    return rc;
}
#endif

/* Lays out and writes all pages. */
static int write_pages(const Args *a, TxDoc *tx, const GssSheet *sheet,
                       IoWr *w)
{
    WrLayout l;
    int rc = wr_generate_at(tx, sheet, is_std(a->in) ? "" : a->in);

    if (rc != GE_OK)
        return rc;
    rc = wr_layout_begin(&l, tx, sheet, a->date);

    if (rc == GE_OK)
        wr_layout_path(&l, is_std(a->in) ? "" : a->in);
    l.page.copies = (u16)a->copies;
    if (rc == GE_OK)
        rc = pr_job_begin(&l.job, &l.src, &l.page, wr_driver(a->to), w, NULL,
                          wr_layout_flags(&l, tx, NULL));
    if (rc == GE_OK)
        do
            rc = pr_job_step(l.job, STEP_LINES);
        while (rc == GE_BUSY);
    wr_layout_end(&l);
    return rc != GE_OK ? rc : io_flush(w);
}

/* The sheet: a file named with --style, or the one a document of that name
 * would have. */
static int load_sheet(const Args *a, TxDoc *tx, GssSheet *sheet)
{
    static u8 buf[512];
    const char *path = is_std(a->in) ? "" : a->in;
    OsFile f = a->style != NULL ? os_open(a->style, OS_RD) : -1;
    IoRd r;
    int rc;

    rc = gss_set_defaults(sheet, tui_str(STR_WR_SHEET));
    if (rc == GE_NOMEM)
        return rc;
    if (f >= 0) {
        io_rd_file(&r, f, buf, sizeof buf);
        rc = gss_load(sheet, &r, NULL);
        os_close(f);
        return rc;
    }
    if (a->style != NULL) {
        rc = tx_prop_set(tx, "style", a->style);
        return rc != GE_OK ? rc : gss_load_for(sheet, tx, path);
    }
    rc = gss_load_for(sheet, tx, path);
    return rc == GE_NOMEM ? rc : GE_OK;
}

/* .gw files are written by the document service, which never leaves half a
 * file. */
static int save_gw(TxDoc *tx, const char *path)
{
    static char abs[GUS_PATH_MAX];
    WrDoc *d;
    int rc = os_path_abs(abs, sizeof abs, path);

    if (rc != GE_OK) {
        tx_doc_free(tx);
        return rc;
    }
    rc = wr_doc_adopt(&d, tx, "", DOC_NOJOURNAL);
    if (rc != GE_OK)
        return rc;
    rc = doc_save_as(d->doc, abs);
    wr_doc_release(d);
    return rc;
}

/* Writes the document to where it should go. */
static int put_out(const Args *a, TxDoc *tx, const GssSheet *sheet)
{
    const int file = !a->print && !is_std(a->out);
    OsFile f = OS_STDOUT;
    IoWr w;
    u8 *buf = (u8 *)mem_palloc(BUF);
    int rc, rc2 = GE_OK;

    if (buf == NULL)
        return GE_NOMEM;
    if (a->print)
        f = os_spool_open(a->printer != NULL ? a->printer
                          : *app_setting("printer", "") ?
                            app_setting("printer", "") : NULL);
    else if (file)
        f = os_open(a->out, OS_WR | OS_CREATE | OS_TRUNC);
    if (f < 0) {
        mem_pfree(buf);
        return f;
    }
    io_wr_file(&w, f, buf, BUF);
#ifdef GUS_FULL
    if (a->to >= WF_PS && a->data != NULL)
        rc = write_merged(a, tx, &w);
    else
#endif
    rc = a->to >= WF_PS ? write_pages(a, tx, sheet, &w)
                        : wr_write(tx, &w, a->to, a->width);
    if (a->print)
        rc2 = os_spool_close(f);
    else if (file)
        rc2 = os_close_sync(f);
    mem_pfree(buf);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK && file)
        os_remove(a->out);
    return rc;
}

static int read_in(const Args *a, TxDoc **tx)
{
    u8 *buf;
    IoRd r;
    int rc;

    if (!is_std(a->in))
        return wr_read_file(tx, a->in, a->from, a->reflow);
    buf = (u8 *)mem_palloc(BUF);
    if (buf == NULL)
        return GE_NOMEM;
    io_rd_file(&r, OS_STDIN, buf, BUF);
    rc = wr_read(tx, &r, a->from, a->reflow);
    mem_pfree(buf);
    return rc;
}

/* The document as it is to be written; to .gw with its suggestions unless
 * the user wants another view. */
static int take_view(const Args *a, TxDoc **tx)
{
    TxDoc *copy;
    int rc;

    if (tx_sug_count(*tx) == 0 ||
        (a->view == TXV_SHOWN && (a->to == WF_GW || a->to >= WF_PS)))
        return GE_OK;
    rc = wr_viewed(&copy, *tx, a->view, 1, NULL);
    if (rc != GE_OK)
        return rc;
    tx_doc_free(*tx);
    *tx = copy;
    return GE_OK;
}

int wr_batch(int argc, char **argv)
{
    static Args a;
    TxDoc *tx;
    GssSheet *sheet = NULL;
    const char *name;
    char bad[OS_NAME_MAX];
#ifdef GUS_FULL
    WrLinkInfo links;
#endif
    int rc;

    if (parse(&a, argc, argv))
        return 1;
    if (a.help)
        return show_help();
    if (complete(&a))
        return 1;
    rc = read_in(&a, &tx);
    if (rc != GE_OK)
        return complain(STR_WR_B_READ, is_std(a.in) ? "-" : a.in, rc);
    bad[0] = 0;
#ifdef GUS_FULL
    rc = wr_links_update(NULL, tx, is_std(a.in) ? "" : a.in, &links);
    if (rc == GE_OK && links.failed)
        (void)complain(STR_WR_B_READ, links.bad, links.rc);
    if (rc == GE_OK)
        rc = put_together(&a, &tx, bad, sizeof bad);
#endif
    if (rc == GE_OK)
        rc = take_view(&a, &tx);
    if (rc != GE_OK) {
        tx_doc_free(tx);
        return complain(STR_WR_B_READ, bad[0] ? bad
                                       : is_std(a.in) ? "-" : a.in, rc);
    }
#ifdef GUS_FULL
    if (a.data != NULL && a.to < WF_PS && (rc = merge(&a, &tx)) != GE_OK) {
        tx_doc_free(tx);
        return complain(STR_WR_B_READ, a.data, rc);
    }
#endif
    if (a.to >= WF_PS) {
        rc = gss_new(&sheet);
        if (rc == GE_OK)
            rc = load_sheet(&a, tx, sheet);
        if (rc != GE_OK) {
            gss_free(sheet);
            tx_doc_free(tx);
            return complain(STR_WR_B_READ, a.style != NULL ? a.style : "-",
                            rc);
        }
    } else if (a.style != NULL) {
        rc = tx_prop_set(tx, "style", a.style);
    }
    if (rc == GE_OK && a.to == WF_GW && !is_std(a.out)) {
        rc = save_gw(tx, a.out);        /* takes the document over */
    } else {
        if (rc == GE_OK)
            rc = put_out(&a, tx, sheet);
        tx_doc_free(tx);
    }
    gss_free(sheet);
    if (rc == GE_OK)
        return 0;
    name = a.print ? (a.printer != NULL ? a.printer : "printer")
                   : is_std(a.out) ? "-" : a.out;
    return complain(STR_WR_B_WRITE, name, rc);
}
