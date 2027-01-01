/* cdconv.c -- import, export, and Cards on the command line (design rule 12,
 * FF-7). */
#include "cd_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define BUF 4096U
#define CARD_BYTES 200          /* of a contact in a file, about */

int cd_format(const char *name)
{
    return gus_stricmp(name, "csv") == 0 ? CD_CSV
        : gus_stricmp(name, "vcf") == 0 ? CD_VCF
        : rec_print_driver(name) != NULL ? CD_PAGES : CD_NONE;
}

int cd_import(Doc *d, OsFile f, int fmt, int ui, u16 *added, u16 *unknown)
{
    u8 *buf = (u8 *)mem_palloc(BUF);
    RecStepFn step = ui ? app_tell_step : (RecStepFn)0;
    IoRd r;
    int rc;

    *added = *unknown = 0;
    if (buf == NULL)
        return GE_NOMEM;
    io_rd_file(&r, f, buf, BUF);
    io_tags = 0;
    if (ui)
        app_tell_begin(tui_str(STR_CD_IMPORT), tui_str(STR_CD_IMPORTING),
                       app_open_size(f));
    doc_undo_break(d);
    rc = fmt == CD_CSV ? rec_csv_read(d, &r, added, unknown, step, &r)
        : cd_vcard_read(d, &r, added, step, &r);
    if (ui)
        app_tell_end();
    mem_pfree(buf);
    return rc;
}

int cd_export(RecView *v, OsFile f, const char *fmt, int kind, int ui)
{
    u8 *buf = (u8 *)mem_palloc(BUF);
    RecPrint p;
    CdPrint c;
    u16 pages;
    IoWr w;
    int rc;

    if (buf == NULL)
        return GE_NOMEM;
    io_wr_file(&w, f, buf, BUF);
    if (ui && cd_format(fmt) != CD_PAGES) {     /* those have their own */
        app_tell_begin(tui_str(STR_CD_EXPORT), tui_str(STR_DOC_WRITING),
                       (u32)rec_view_count(v) * CARD_BYTES);
        w.tell = app_tell;
    }
    switch (cd_format(fmt)) {
    case CD_CSV:
        rc = rec_csv_write(v, &w, os_names_83());
        break;
    case CD_VCF:
        rc = cd_vcard_write(v, &w);
        break;
    case CD_PAGES:
        cd_print_setup(&p, &c, v, kind & 15);
        p.envelope = (u8)(kind >> 4);
        rc = rec_print_run(&p, rec_print_driver(fmt), &w, ui, &pages);
        break;
    default:
        rc = GE_UNSUPPORTED;
        break;
    }
    if (rc == GE_OK)
        rc = io_flush(&w);
    app_tell_end();
    mem_pfree(buf);
    return rc;
}

/* ================= the command line ================= */

typedef struct Args {
    const char *book;           /* NULL: the user's own */
    const char *in, *to;        /* formats */
    const char *out, *find, *tag, *sort;
    const char *printer, *envelope;
    u8 list, print, help;
    u8 kind;                    /* REC_P_*, and the envelope << 4 */
} Args;

/* One line on standard error; returns the exit status. */
static int complain(u16 fmt, const char *what, int status)
{
    char buf[200];

    gus_fmt(buf, sizeof buf, tui_str(fmt), what, tui_reason(status));
    gus_strlcat(buf, os_names_83() ? "\r\n" : "\n", sizeof buf);
    (void)os_write(OS_STDERR, buf, (u16)strlen(buf));
    return 1;
}

/* Where the value of an option goes, NULL for an unknown one. */
static const char **value_of(Args *a, const char *opt)
{
    return strcmp(opt, "--import") == 0 ? &a->in
        : strcmp(opt, "--export") == 0 ? &a->to
        : strcmp(opt, "--find") == 0 ? &a->find
        : strcmp(opt, "--category") == 0 ? &a->tag
        : strcmp(opt, "--sort") == 0 ? &a->sort
        : strcmp(opt, "--printer") == 0 ? &a->printer
        : strcmp(opt, "--envelopes") == 0 ? &a->envelope
        : strcmp(opt, "-o") == 0 ? &a->out : NULL;
}

/* Returns 0, or 1 after a message. */
static int parse(Args *a, int argc, char **argv)
{
    const char **v;
    int i;

    memset(a, 0, sizeof *a);
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0) {
            a->help = 1;
        } else if (strcmp(argv[i], "--list") == 0) {
            a->list = 1;
        } else if (strcmp(argv[i], "--print") == 0) {
            a->print = 1;
        } else if (strcmp(argv[i], "--cards") == 0) {
            a->kind = REC_P_CARDS;
        } else if (strcmp(argv[i], "--labels") == 0) {
            a->kind = REC_P_LABELS;
        } else if (argv[i][0] != '-') {
            if (a->book != NULL)
                return complain(STR_CD_B_FILES, argv[i], 0);
            a->book = argv[i];
        } else {
            v = value_of(a, argv[i]);
            if (v == NULL)
                return complain(STR_CD_B_OPTION, argv[i], 0);
            if (i + 1 >= argc)
                return complain(STR_CD_B_NOVALUE, argv[i], 0);
            *v = argv[++i];
        }
    }
    if (a->help)
        return 0;
    if (a->list + a->print + (a->in != NULL) + (a->to != NULL) != 1)
        return complain(STR_CD_B_WHAT, "", 0);
    i = a->in != NULL ? cd_format(a->in) : CD_CSV;
    if (i != CD_CSV && i != CD_VCF)
        return complain(STR_CD_B_VALUE, a->in, 0);
    if (a->to != NULL && cd_format(a->to) == CD_NONE)
        return complain(STR_CD_B_VALUE, a->to, 0);
    if (a->envelope != NULL) {
        i = rec_envelope_named(a->envelope);
        if (i < 0)
            return complain(STR_CD_B_VALUE, a->envelope, 0);
        a->kind = (u8)(REC_P_ENVELOPES | i << 4);
    }
    return 0;
}

static int show_help(void)
{
    const char *s;
    u8 buf[128];
    IoWr w;
    int i;

    io_wr_file(&w, OS_STDOUT, buf, sizeof buf);
    for (i = 0; i < 2; i++)
        for (s = tui_str(i ? STR_CD_USAGE_2 : STR_CD_USAGE); *s; s++) {
            if (*s == '\n' && os_names_83())
                io_putc(&w, '\r');
            io_putc(&w, (u8)*s);
        }
    return io_flush(&w) == GE_OK ? 0 : 1;
}

/* A view with what --find, --category and --sort ask for. */
static int make_view(const Args *a, RecSet *s, RecView **v)
{
    RecFilter f;
    RecSort o;
    CdMap map;
    int k, rc;

    cd_map(&map, s);
    memset(&o, 0, sizeof o);
    if (a->sort != NULL) {
        k = rec_field(s, a->sort);
        if (k < 0)
            return GE_NOTFOUND;
        o.n = 3;
        o.field[0] = (u8)k;
        o.field[1] = map.f[CF_NAME];
        o.field[2] = map.f[CF_GIVEN];
    }
    rc = rec_view_new(v, s, a->sort != NULL ? &o : NULL);
    if (rc != GE_OK)
        return rc;
    memset(&f, 0, sizeof f);
    if (a->find != NULL)
        cd_find_test(&f, s, a->find);
    if (a->tag != NULL)
        rec_filter_add(&f, REC_TAGGED, map.f[CF_CAT], a->tag);
    rc = rec_view_filter(*v, &f);
    if (rc == GE_OK)
        rec_view_finish(*v);
    else
        rec_view_free(*v);
    return rc;
}

/* Name, company, telephone, address for mail, separated by tabs. */
static int write_list(RecView *v, OsFile f)
{
    static const u8 fields[] = { CF_ORG, CF_PHONE, CF_MOBILE, CF_EMAIL };
    const RecSet *s = rec_view_set(v);
    u8 *io = (u8 *)mem_palloc(BUF);
    char buf[200];
    CdMap map;
    IoWr w;
    u16 row, i;

    if (io == NULL)
        return GE_NOMEM;
    cd_map(&map, s);
    io_wr_file(&w, f, io, BUF);
    for (row = 0; row < rec_view_count(v); row++) {
        cd_sort_name(s, &map, rec_view_at(v, row), buf, sizeof buf);
        io_puts(&w, buf);
        for (i = 0; i < sizeof fields; i++) {
            rec_get(s, rec_view_at(v, row), map.f[fields[i]], buf,
                    sizeof buf);
            io_putc(&w, '\t');
            io_puts(&w, buf);
        }
        io_puts(&w, os_names_83() ? "\r\n" : "\n");
    }
    i = (u16)(io_flush(&w) != GE_OK);
    mem_pfree(io);
    return i ? io_wr_err(&w) : GE_OK;
}

static int write_out(const Args *a, RecSet *s)
{
    const char *set = app_setting("printer", ""), *to = a->to;
    const int file = a->out != NULL && strcmp(a->out, "-") != 0 && !a->print;
    OsFile f = OS_STDOUT;
    RecView *v;
    int rc = make_view(a, s, &v), rc2 = GE_OK;

    if (rc != GE_OK)
        return rc;
    if (a->print) {
        to = app_setting("print.driver", "ps");
        if (rec_print_driver(to) == NULL)
            to = "prn";
        f = os_spool_open(a->printer != NULL ? a->printer : *set ? set
                          : NULL);
    } else if (file) {
        f = os_open(a->out, OS_WR | OS_CREATE | OS_TRUNC);
    }
    if (f < 0) {
        rc = (int)f;
    } else {
        rc = a->list ? write_list(v, f) : cd_export(v, f, to, a->kind, 0);
        if (a->print)
            rc2 = os_spool_close(f);
        else if (file)
            rc2 = os_close_sync(f);
        if (rc == GE_OK)
            rc = rc2;
        if (rc != GE_OK && file)
            os_remove(a->out);
    }
    rec_view_free(v);
    return rc;
}

int cd_batch(int argc, char **argv)
{
    char path[GUS_PATH_MAX];
    DocOpenInfo info;
    Doc *d;
    Args a;
    u16 added, unknown;
    int rc, flags;

    if (parse(&a, argc, argv))
        return 1;
    if (a.help)
        return show_help();
    if (a.book != NULL)
        gus_strlcpy(path, a.book, sizeof path);
    else
        (void)rec_default_path(path, sizeof path, tui_str(STR_CD_FILE));
    flags = a.in != NULL || a.book == NULL ? DOC_CREATE : 0;
    if (a.in == NULL)
        flags |= DOC_READONLY;
    rc = rec_doc_open(&d, &cd_type, path, flags, &info);
    if (rc == GE_OK && a.in != NULL && info.read_only) {
        doc_close(d);
        rc = GE_LOCKED;
    }
    if (rc != GE_OK)
        return complain(STR_CD_B_OPEN, path, rc);
    if (a.in != NULL) {
        rc = cd_import(d, OS_STDIN, cd_format(a.in), 0, &added, &unknown);
        if (rc == GE_OK && added > 0)
            rc = rec_doc_save(d, 1);
        if (rc != GE_OK)
            doc_discard(d);
        else
            doc_close(d);
        return rc != GE_OK ? complain(STR_CD_B_IMPORT, path, rc) : 0;
    }
    rc = write_out(&a, rec_of(d));
    doc_close(d);
    return rc != GE_OK ? complain(STR_CD_B_WRITE, a.out != NULL ? a.out : "-",
                                  rc) : 0;
}
