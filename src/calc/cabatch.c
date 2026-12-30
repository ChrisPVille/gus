/* cabatch.c -- Calc on the command line (design rule 12, FF-7): converts,
 * exports and prints without a screen.
 *
 * Exit status 0, or 1 after a line on standard error. */
#include "ca_ui.h"
#include "ca_chart.h"
#include "ca_more.h"
#include "gusres.h"

#define BUF 4096U

typedef struct Args {
    const char *in;             /* NULL or "-": standard input */
    const char *out;            /* NULL or "-": standard output */
    const char *sheet, *range, *date, *printer;
    int from, to;               /* CF_* */
    int copies;
    u16 chart;                  /* only this one; 0: the sheet */
    u8 print, help, recalc, all_rows;
} Args;

/* One line on standard error; returns the exit status. */
static int complain(u16 fmt, const char *what, int status)
{
    static char buf[GUS_PATH_MAX + 100];

    gus_fmt(buf, sizeof buf, tui_str(fmt), what, ca_reason(status));
    gus_strlcat(buf, os_names_83() ? "\r\n" : "\n", sizeof buf);
    (void)os_write(OS_STDERR, buf, (u16)strlen(buf));
    return 1;
}

static int show_help(void)
{
    const char *s = tui_str(STR_CA_USAGE);
    u8 buf[128];
    IoWr w;

    io_wr_file(&w, OS_STDOUT, buf, sizeof buf);
    for (; *s; s++) {
        if (*s == '\n' && os_names_83())
            io_putc(&w, '\r');
        io_putc(&w, (u8)*s);
    }
    return io_flush(&w) == GE_OK ? 0 : 1;
}

static int is_std(const char *path)
{
    return path == NULL || strcmp(path, "-") == 0;
}

static const char *const valued[] = {
    "--import", "--export", "--sheet", "--range", "--date", "--printer",
    "--copies", "--chart", "-o"
};

/* Stores the value of an option. Returns 0 if it makes no sense. */
static int set_option(Args *a, u16 opt, const char *v)
{
    i32 n;

    switch (opt) {
    case 0:
        a->from = ca_format_name(v);
        return a->from != CF_NONE && a->from <= CF_SC;
    case 1:
        a->to = ca_format_name(v);
        return a->to != CF_NONE;
    case 2:
        a->sheet = v;
        break;
    case 3:
        a->range = v;
        break;
    case 4:
        a->date = v;
        break;
    case 5:
        a->printer = v;
        break;
    case 6:
        if (gus_atoi(v, &n) != (int)strlen(v) || n < 1 || n > 99)
            return 0;
        a->copies = (int)n;
        break;
    case 7:
        if (gus_atoi(v, &n) != (int)strlen(v) || n < 1 || n > 9999)
            return 0;
        a->chart = (u16)n;
        break;
    default:
        a->out = v;
    }
    return 1;
}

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
        if (strcmp(argv[i], "--print") == 0) {
            a->print = 1;
            continue;
        }
        if (strcmp(argv[i], "--recalc") == 0) {
            a->recalc = 1;
            continue;
        }
        if (strcmp(argv[i], "--all-rows") == 0) {
            a->all_rows = 1;
            continue;
        }
        if (argv[i][0] != '-' || argv[i][1] == 0) {
            if (a->in != NULL)
                return complain(STR_CA_B_FILES, argv[i], 0);
            a->in = argv[i];
            continue;
        }
        for (k = 0; k < GUS_COUNT(valued); k++)
            if (strcmp(argv[i], valued[k]) == 0)
                break;
        if (k == GUS_COUNT(valued))
            return complain(STR_CA_B_OPTION, argv[i], 0);
        if (i + 1 >= argc)
            return complain(STR_CA_B_NOVALUE, argv[i], 0);
        if (!set_option(a, k, argv[i + 1]))
            return complain(STR_CA_B_VALUE, argv[i + 1], 0);
        i++;
    }
    /* What was not said. */
    if (a->from == CF_NONE)
        a->from = is_std(a->in) ? CF_GC : ca_format_of(a->in);
    if (a->from > CF_SC || a->to == CF_SC)
        return complain(STR_CA_B_VALUE, a->in, 0);
    if (a->print) {
        if (a->to == CF_NONE)
            a->to = ca_print_format();
        if (a->to < CF_PS || a->out != NULL)
            return complain(STR_CA_B_PRINT, "", 0);
    } else if (a->to == CF_NONE) {
        if (is_std(a->out))
            return complain(STR_CA_B_NOFORMAT, "", 0);
        a->to = ca_format_of(a->out);
    }
    return 0;
}

static int read_in(const Args *a, CaBook **b)
{
    u8 *buf = mem_palloc(BUF);
    void *model = NULL;
    OsFile f = OS_STDIN;
    IoRd r;
    int rc;

    *b = NULL;
    if (a->from == CF_GC && !is_std(a->in)) {
        /* as it was saved last, though the file may not be complete yet */
        mem_pfree(buf);
        rc = doc_read(&model, &ca_doctype, a->in);
        *b = model;
        return rc;
    }
    if (buf == NULL)
        return GE_NOMEM;
    if (!is_std(a->in))
        f = os_open(a->in, OS_RD);
    if (f < 0) {
        mem_pfree(buf);
        return f;
    }
    io_rd_file(&r, f, buf, BUF);
    if (a->from == CF_GC) {
        rc = ca_gc_load(&model, &r);
        *b = model;
#ifndef GUS_DOS
    } else if (a->from > CF_TSV) {
        CaImp im;

        rc = ca_other_book(b, &r, a->from, &im);
        if (rc == GE_OK && im.valued) {
            char note[80];

            gus_fmt(note, sizeof note, "%lu (%s)", (unsigned long)im.valued,
                    im.first);
            (void)complain(STR_CX_B_VALUED, note, 0);
        }
#endif
    } else {
        rc = ca_import_book(b, &r, a->from == CF_TSV ? '\t' : 0);
    }
    if (!is_std(a->in))
        os_close(f);
    mem_pfree(buf);
    return rc;
}

/* .gc files are written by the document service, which never leaves half a
 * file. Takes the workbook over. */
static int save_gc(CaBook *b, const char *path)
{
    static char abs[GUS_PATH_MAX];
    CaDoc *d;
    int rc = os_path_abs(abs, sizeof abs, path);

    if (rc != GE_OK) {
        ca_book_free(b);
        return rc;
    }
    rc = ca_doc_adopt(&d, b, "", DOC_NOJOURNAL);
    if (rc != GE_OK)
        return rc;
    rc = doc_save_as(d->doc, abs);
    ca_doc_release(d);
    return rc;
}

static int put_out(const Args *a, CaBook *b, u8 sheet, const FmRange *r)
{
    CaPages *p;
    const int file = !a->print && !is_std(a->out);
    const PrDriver *drv = ca_driver(a->to);
    OsFile f = OS_STDOUT;
    IoWr w;
    u8 *buf = mem_palloc(BUF);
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
    if (a->to == CF_GC) {
        rc = ca_gc_save(b, &w, os_names_83());
#ifndef GUS_DOS
    } else if (a->to > CF_TSV && a->to < CF_PS) {
        rc = ca_other_save(b, sheet, r, &w, a->to);
#endif
    } else if (a->to < CF_PS) {
        rc = ca_csv_save(b, sheet, r, &w, a->to == CF_TSV ? '\t' : ',',
                         (os_names_83() ? CA_CSV_CRLF : 0) |
                         (a->all_rows ? 0 : CA_CSV_SHOWN));
    } else {
        p = mem_palloc(sizeof *p);
        rc = p != NULL ? ca_pages_begin(p, b, sheet, r, a->date,
                                        drv->fixed_pitch) : GE_NOMEM;
        if (rc == GE_OK) {
            p->page.copies = (u16)a->copies;
            if (a->chart)
                ca_pages_chart(p, a->chart);
            rc = pr_print(&p->src, &p->page, drv, &w, NULL,
                          ca_pages_flags(p), NULL);
        }
        if (p != NULL)
            ca_pages_end(p);
        mem_pfree(p);
    }
    if (rc == GE_OK)
        rc = io_flush(&w);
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

int ca_batch(int argc, char **argv)
{
    static Args a;
    const char *name;
    char no[8];
    CaBook *b;
    FmRange r;
    int rc, sheet;

    if (parse(&a, argc, argv))
        return 1;
    if (a.help)
        return show_help();
    rc = read_in(&a, &b);
    if (rc != GE_OK && !(rc == GE_TOOBIG && b != NULL))
        return complain(STR_CA_B_READ, is_std(a.in) ? "-" : a.in, rc);
    if (rc == GE_TOOBIG)                /* the rest is there */
        (void)complain(STR_CA_B_LEFT, a.in != NULL ? a.in : "-", rc);
    if (a.recalc)
        ca_calc_all(b);
    while (ca_calc_slice(b, 0, 0))
        ;
    sheet = a.sheet == NULL ? b->order[0]
        : ca_sheet_find(b, a.sheet, (u16)strlen(a.sheet));
    if (sheet < 0 || (a.range != NULL &&
                      ca_range_parse(b, a.range, (u8)sheet, &r) != GE_OK)) {
        ca_book_free(b);
        return complain(STR_CA_B_VALUE, sheet < 0 ? a.sheet : a.range, 0);
    }
    if (a.range != NULL)
        sheet = r.sheet;
    if (a.chart && a.to >= CF_PS) {
        gus_fmt(no, sizeof no, "%u", (unsigned)a.chart);
        if (ca_chart_next(b, (u8)sheet, (u16)(a.chart - 1)) != a.chart) {
            ca_book_free(b);
            return complain(STR_CA_B_VALUE, no, 0);
        }
    }
    if (a.to == CF_GC && !is_std(a.out) && !a.print) {
        rc = save_gc(b, a.out);
    } else {
        rc = put_out(&a, b, (u8)sheet, a.range != NULL ? &r : NULL);
        ca_book_free(b);
    }
    if (rc == GE_OK)
        return 0;
    name = a.print ? (a.printer != NULL ? a.printer : "printer")
                   : is_std(a.out) ? "-" : a.out;
    return complain(STR_CA_B_WRITE, name, rc);
}
