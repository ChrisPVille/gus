/* shbatch.c -- Show on the command line (design rule 12, FF-7): converts,
 * exports and prints without a screen.
 *
 * Exit status 0, or 1 after a line on standard error. A warning that text did
 * not fit on the pages is such a line, too, with status 0. */
#include "sh_int.h"
#include "gusres.h"
#include <string.h>

#define BUF 4096U
#define STEP 1000U

typedef struct Args {
    const char *in;             /* NULL or "-": standard input */
    const char *out;            /* NULL or "-": standard output */
    const char *theme;
    int from, to;               /* WF_*; 0: not said */
    u8 print, help;
    WrOutput o;
} Args;

/* ================= messages ================= */

static int complain(u16 fmt, const char *what, int status)
{
    static char buf[GUS_PATH_MAX + 100];

    gus_fmt(buf, sizeof buf, tui_str(fmt), what, wr_reason(status));
    gus_strlcat(buf, os_names_83() ? "\r\n" : "\n", sizeof buf);
    (void)os_write(OS_STDERR, buf, (u16)strlen(buf));
    return 1;
}

static int show_help(void)
{
    const char *s = tui_str(STR_SH_USAGE);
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

/* ================= the command line ================= */

static int format(const char *name)
{
    return gus_stricmp(name, "gs") == 0 ? WF_DECK : wr_format(name);
}

static int known_theme(const char *name)
{
    u16 i;

    for (i = 0; sh_theme_no(i) != NULL; i++)
        if (gus_stricmp(name, sh_theme_no(i)->name) == 0)
            return 1;
    return 0;
}

/* Stores the value of an option. Returns 0 if it makes no sense. */
static int set_option(Args *a, const char *opt, const char *v)
{
    i32 n;

    if (strcmp(opt, "--import") == 0) {
        a->from = format(v);
        return a->from == WF_DECK || a->from == WF_GW || a->from == WF_MD;
    }
    if (strcmp(opt, "--export") == 0) {
        a->to = format(v);
        return a->to != WF_NONE && a->to != WF_GW;
    }
    if (strcmp(opt, "--pages") == 0) {
        n = sh_form(v);
        a->o.form = (u8)n;
        return n >= 0;
    }
    if (strcmp(opt, "--copies") == 0) {
        if (gus_atoi(v, &n) != (int)strlen(v) || n < 1 || n > 99)
            return 0;
        a->o.copies = (u16)n;
    } else if (strcmp(opt, "--theme") == 0) {
        a->theme = v;
        return known_theme(v);
    } else if (strcmp(opt, "--printer") == 0) {
        a->o.printer = v;
    } else {
        a->out = v;             /* -o */
    }
    return 1;
}

static const char *const valued[] = {
    "--import", "--export", "--pages", "--theme", "--printer", "--copies",
    "-o"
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
        if (strcmp(argv[i], "--print") == 0) {
            a->print = 1;
            continue;
        }
        if (argv[i][0] != '-' || argv[i][1] == 0) {
            if (a->in != NULL)
                return complain(STR_SH_B_FILES, argv[i], 0);
            a->in = argv[i];
            continue;
        }
        for (k = 0; k < GUS_COUNT(valued); k++)
            if (strcmp(argv[i], valued[k]) == 0)
                break;
        if (k == GUS_COUNT(valued))
            return complain(STR_SH_B_OPTION, argv[i], 0);
        if (i + 1 >= argc)
            return complain(STR_SH_B_NOVALUE, argv[i], 0);
        if (!set_option(a, valued[k], argv[i + 1]))
            return complain(STR_SH_B_VALUE, argv[i + 1], 0);
        i++;
    }
    return 0;
}

/* Fills in what was not said. */
static int complete(Args *a)
{
    if (a->from == 0)
        a->from = is_std(a->in) ? WF_DECK : sh_format_of(a->in);
    if (a->print) {
        if (a->to == 0)
            a->to = wr_print_format();
        if (a->to < WF_PS || a->to == WF_DECK || a->out != NULL)
            return complain(STR_SH_B_PRINT, "", 0);
    } else if (a->to == 0) {
        if (is_std(a->out))
            return complain(STR_SH_B_NOFORMAT, "", 0);
        a->to = sh_format_of(a->out) == WF_DECK ? WF_DECK
                                                : wr_format_of(a->out);
        if (a->to == WF_GW)
            return complain(STR_SH_B_VALUE, a->out, 0);
    }
    a->o.fmt = a->to;
    return 0;
}

/* ================= output ================= */

/* Text that is missing is worth a line, but the file is there: that is no
 * failure. */
static void warn_lost(void)
{
    char buf[160];
    u16 first;
    const u16 n = sh_print_lost(&first);

    if (n == 0)
        return;
    gus_fmt(buf, sizeof buf, tui_str(STR_SH_B_LOST), (unsigned)first,
            (unsigned)n);
    gus_strlcat(buf, os_names_83() ? "\r\n" : "\n", sizeof buf);
    (void)os_write(OS_STDERR, buf, (u16)strlen(buf));
}

static int write_pages(const Args *a, TxDoc *tx, IoWr *w)
{
    const char *path = is_std(a->in) || a->from != WF_DECK ? "" : a->in;
    GssSheet *sheet;
    void *job = NULL;
    int rc = wr_sheet_new(&sheet, &sh_kind_deck, tx, path);

    if (rc != GE_OK)
        return rc;
    rc = sh_printer.begin(&job, tx, sheet, path, &a->o, wr_driver(a->to), w);
    if (rc == GE_OK) {
        do
            rc = sh_printer.step(job, STEP);
        while (rc == GE_BUSY);
        sh_printer.end(job);
        if (rc == GE_OK)
            warn_lost();
    }
    gss_free(sheet);
    return rc;
}

static int write_text(const Args *a, TxDoc *tx, IoWr *w)
{
    TxDoc *text;
    int rc = sh_to_text(&text, tx);

    if (rc != GE_OK)
        return rc;
    rc = wr_write(text, w, a->to, 72);
    tx_doc_free(text);
    return rc;
}

/* Writes the deck to where it should go. */
static int put_out(const Args *a, TxDoc *tx)
{
    const int file = !a->print && !is_std(a->out);
    const char *spool = app_setting("printer", "");
    OsFile f = OS_STDOUT;
    IoWr w;
    u8 *buf = (u8 *)mem_palloc(BUF);
    int rc, rc2 = GE_OK;

    if (buf == NULL)
        return GE_NOMEM;
    if (a->print)
        f = os_spool_open(a->o.printer != NULL ? a->o.printer
                          : *spool ? spool : NULL);
    else if (file)
        f = os_open(a->out, OS_WR | OS_CREATE | OS_TRUNC);
    if (f < 0) {
        mem_pfree(buf);
        return f;
    }
    io_wr_file(&w, f, buf, BUF);
    rc = a->to == WF_DECK ? tx_gw_save_as(tx, &w, os_names_83(), "show")
         : a->to >= WF_PS ? write_pages(a, tx, &w) : write_text(a, tx, &w);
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

/* Decks are written by the document service, which never leaves half a file.
 * Takes the deck over. */
static int save_deck(TxDoc *tx, const char *path)
{
    static char abs[GUS_PATH_MAX];
    WrDoc *d;
    int rc = os_path_abs(abs, sizeof abs, path);

    if (rc != GE_OK) {
        tx_doc_free(tx);
        return rc;
    }
    rc = wr_doc_adopt_as(&d, &sh_kind_deck, tx, "", DOC_NOJOURNAL);
    if (rc != GE_OK)
        return rc;
    rc = doc_save_as(d->doc, abs);
    wr_doc_release(d);
    return rc;
}

static int read_in(const Args *a, TxDoc **tx)
{
    u8 *buf;
    IoRd r;
    int rc;

    if (!is_std(a->in))
        return sh_read_file(tx, a->in, a->from);
    buf = (u8 *)mem_palloc(BUF);
    if (buf == NULL)
        return GE_NOMEM;
    io_rd_file(&r, OS_STDIN, buf, BUF);
    rc = sh_read(tx, &r, a->from);
    mem_pfree(buf);
    return rc;
}

int sh_batch(int argc, char **argv)
{
    static Args a;
    TxDoc *tx;
    const char *name;
    int rc;

    if (parse(&a, argc, argv))
        return 1;
    if (a.help)
        return show_help();
    if (complete(&a))
        return 1;
    rc = read_in(&a, &tx);
    if (rc != GE_OK)
        return complain(STR_SH_B_READ, is_std(a.in) ? "-" : a.in, rc);
    if (a.theme != NULL)
        rc = tx_prop_set(tx, "theme", a.theme);
    if (rc == GE_OK && a.to == WF_DECK && !is_std(a.out)) {
        rc = save_deck(tx, a.out);
    } else {
        if (rc == GE_OK)
            rc = put_out(&a, tx);
        tx_doc_free(tx);
    }
    if (rc == GE_OK)
        return 0;
    name = a.print ? (a.o.printer != NULL ? a.o.printer : "printer")
                   : is_std(a.out) ? "-" : a.out;
    return complain(STR_SH_B_WRITE, name, rc);
}
