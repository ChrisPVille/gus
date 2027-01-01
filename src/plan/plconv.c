/* plconv.c -- import, export, and Plan on the command line (design rule 12,
 * FF-7). */
#include "pl_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define BUF 4096U
#define TASK_BYTES 150          /* of a task in a file, about */

int pl_format(const char *name)
{
    return gus_stricmp(name, "csv") == 0 ? PL_F_CSV
        : gus_stricmp(name, "log") == 0 ? PL_F_LOG
#ifdef GUS_FULL
        : gus_stricmp(name, "ics") == 0 ? PL_F_ICS
        : rec_print_driver(name) != NULL ? PL_F_PAGES
#endif
        : PL_F_NONE;
}

static int read_csv(Doc *d, IoRd *r, u16 *added, u16 *unknown, RecStepFn step)
{
    RecSet *s = rec_of(d);
    PlMap m;
    i32 last;
    int rc, rc2;

    pl_map(&m, s);
    last = pl_last_pos(s, &m);
    rc = rec_csv_read(d, r, added, unknown, step, r);
    rc2 = *added > 0 ? pl_settle(d, &m, *added, last, DOC_JOIN) : GE_OK;
    return rc == GE_OK ? rc2 : rc;
}

int pl_import(Doc *d, OsFile f, int fmt, int ui, u16 *added, u16 *unknown)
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
        app_tell_begin(tui_str(STR_PL_IMPORT), tui_str(STR_PL_IMPORTING),
                       app_open_size(f));
    doc_undo_break(d);
#ifdef GUS_FULL
    if (fmt != PL_F_CSV)
        rc = pl_ical_read(d, &r, added, step, &r);
    else
#endif
    rc = read_csv(d, &r, added, unknown, step);
    if (ui)
        app_tell_end();
    mem_pfree(buf);
    return rc;
}

/* The rows of all columns of a board, one after the other. */
static int write_csv(RecSet *s, const PlShow *w, IoWr *out)
{
    PlShow show = *w;
    RecView *v[PL_STATES];
    PlMap m;
    int rc;

    pl_map(&m, s);
    if (show.mode == PL_BOARD) {        /* a table has one order */
        show.mode = PL_LIST;
        show.sort = PL_BY_STATUS;
        show.scope = PL_ALL;
    }
    rc = pl_views_new(v, s, &m, &show);
    if (rc == GE_OK)
        rc = rec_csv_write(v[0], out, os_names_83());
    pl_views_free(v);
    return rc;
}

int pl_export(Doc *d, const PlShow *w, OsFile f, const char *fmt, int ui)
{
    u8 *buf = (u8 *)mem_palloc(BUF);
    RecSet *s = rec_of(d);
#ifdef GUS_FULL
    RecView *v[PL_STATES];
    PlMap m;
    u16 pages;
#endif
    IoWr out;
    int rc;

    if (buf == NULL)
        return GE_NOMEM;
    io_wr_file(&out, f, buf, BUF);
    if (ui && pl_format(fmt) != PL_F_PAGES) {   /* those have their own */
        app_tell_begin(tui_str(STR_PL_EXPORT), tui_str(STR_DOC_WRITING),
                       (u32)rec_count(s) * TASK_BYTES);
        out.tell = app_tell;
    }
    switch (pl_format(fmt)) {
    case PL_F_CSV:
        rc = write_csv(s, w, &out);
        break;
#ifdef GUS_FULL
    case PL_F_ICS:
        pl_map(&m, s);
        rc = pl_views_new(v, s, &m, w);
        if (rc == GE_OK)
            rc = pl_ical_write(d, v, PL_VIEWS(w->mode), &out);
        pl_views_free(v);
        break;
    case PL_F_PAGES:
        rc = pl_print_run(s, w, rec_print_driver(fmt), &out, ui, &pages);
        break;
#endif
    case PL_F_LOG:
        rc = pl_log_write(d, &out, os_names_83());
        break;
    default:
        rc = GE_UNSUPPORTED;
        break;
    }
    if (rc == GE_OK)
        rc = io_flush(&out);
    app_tell_end();
    mem_pfree(buf);
    return rc;
}

/* ================= the command line ================= */

typedef struct Args {
    const char *plan;           /* NULL: the user's own */
    const char *in, *to;        /* formats */
    const char *add;
    const char *out, *find, *tag, *list_name, *view;
    const char *printer;
    u8 list, print, help, due, all;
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
        : strcmp(opt, "--add") == 0 ? &a->add
        : strcmp(opt, "--find") == 0 ? &a->find
        : strcmp(opt, "--tag") == 0 ? &a->tag
        : strcmp(opt, "--in") == 0 ? &a->list_name
        : strcmp(opt, "--view") == 0 ? &a->view
        : strcmp(opt, "--printer") == 0 ? &a->printer
        : strcmp(opt, "-o") == 0 ? &a->out : NULL;
}

/* An option without a value, NULL for others. */
static u8 *flag_of(Args *a, const char *opt)
{
    return strcmp(opt, "--help") == 0 ? &a->help
        : strcmp(opt, "--list") == 0 ? &a->list
        : strcmp(opt, "--print") == 0 ? &a->print
        : strcmp(opt, "--due") == 0 ? &a->due
        : strcmp(opt, "--all") == 0 ? &a->all : NULL;
}

/* The view with a name, -1 if none. */
static int mode_named(const char *s)
{
    static const char *const names[] = { "list", "outline", "board",
                                         "chart" };
    int i;

    for (i = 0; i < PL_MODES; i++)
        if (gus_stricmp(s, names[i]) == 0)
            return i;
    return -1;
}

/* Returns 0, or 1 after a message. */
static int parse(Args *a, int argc, char **argv)
{
    const char **v;
    u8 *flag;
    int i;

    memset(a, 0, sizeof *a);
    for (i = 1; i < argc; i++) {
        flag = flag_of(a, argv[i]);
        v = value_of(a, argv[i]);
        if (flag != NULL) {
            *flag = 1;
        } else if (v != NULL) {
            if (i + 1 >= argc)
                return complain(STR_PL_B_NOVALUE, argv[i], 0);
            *v = argv[++i];
        } else if (argv[i][0] == '-') {
            return complain(STR_PL_B_OPTION, argv[i], 0);
        } else {
            if (a->plan != NULL)
                return complain(STR_PL_B_FILES, argv[i], 0);
            a->plan = argv[i];
        }
    }
    if (a->help)
        return 0;
    if (a->list + a->print + (a->add != NULL) + (a->in != NULL) +
        (a->to != NULL) != 1)
        return complain(STR_PL_B_WHAT, "", 0);
    i = a->in != NULL ? pl_format(a->in) : PL_F_CSV;
    if (i != PL_F_CSV && i != PL_F_ICS)
        return complain(STR_PL_B_VALUE, a->in, 0);
    if (a->to != NULL && pl_format(a->to) == PL_F_NONE)
        return complain(STR_PL_B_VALUE, a->to, 0);
    if (a->view != NULL && mode_named(a->view) < 0)
        return complain(STR_PL_B_VALUE, a->view, 0);
    return 0;
}

static int show_help(void)
{
    static const u16 parts[] = { STR_PL_USAGE, STR_PL_USAGE2, STR_PL_USAGE3 };
    const char *s;
    u8 buf[128];
    IoWr w;
    u16 i;

    io_wr_file(&w, OS_STDOUT, buf, sizeof buf);
    for (i = 0; i < GUS_COUNT(parts); i++)
        for (s = tui_str(parts[i]); *s; s++) {
            if (*s == '\n' && os_names_83())
                io_putc(&w, '\r');
            io_putc(&w, (u8)*s);
        }
    return io_flush(&w) == GE_OK ? 0 : 1;
}

static void show_of(const Args *a, PlShow *w)
{
    memset(w, 0, sizeof *w);
    if (a->view != NULL)
        w->mode = (u8)mode_named(a->view);
    w->scope = (u8)(a->all ? PL_ALL : a->due ? PL_DUE_TODAY : PL_OPEN);
    gus_strlcpy(w->list, a->list_name != NULL ? a->list_name : "", PL_NAME);
    gus_strlcpy(w->tag, a->tag != NULL ? a->tag : "", PL_NAME);
    gus_strlcpy(w->find, a->find != NULL ? a->find : "", PL_NAME);
    w->today = pl_today();
}

/* Status, due date, list, title, separated by tabs. */
static int write_list(RecSet *s, const PlShow *show, OsFile f)
{
    static const u8 fields[] = { PF_STATUS, PF_DUE, PF_LIST, PF_TITLE };
    u8 *io = (u8 *)mem_palloc(BUF);
    char buf[200];
    RecView *v[PL_STATES];
    PlMap m;
    IoWr w;
    u16 row, i;
    int k, rc;

    if (io == NULL)
        return GE_NOMEM;
    pl_map(&m, s);
    io_wr_file(&w, f, io, BUF);
    rc = pl_views_new(v, s, &m, show);
    for (k = 0; k < PL_VIEWS(show->mode) && rc == GE_OK; k++)
        for (row = 0; row < rec_view_count(v[k]); row++) {
            for (i = 0; i < sizeof fields; i++) {
                rec_get(s, rec_view_at(v[k], row), m.f[fields[i]], buf,
                        sizeof buf);
                if (i > 0)
                    io_putc(&w, '\t');
                io_puts(&w, i == 0 && buf[0] == 0 ? "todo" : buf);
            }
            io_puts(&w, os_names_83() ? "\r\n" : "\n");
        }
    pl_views_free(v);
    if (rc == GE_OK)
        rc = io_flush(&w);
    mem_pfree(io);
    return rc;
}

static int write_out(const Args *a, Doc *d)
{
    const char *set = app_setting("printer", ""), *to = a->to;
    const int file = a->out != NULL && strcmp(a->out, "-") != 0 && !a->print;
    OsFile f = OS_STDOUT;
    PlShow show;
    int rc, rc2 = GE_OK;

    show_of(a, &show);
    if (a->print) {
        to = app_setting("print.driver", "ps");
        if (rec_print_driver(to) == NULL)
            to = "prn";
        f = os_spool_open(a->printer != NULL ? a->printer : *set ? set
                          : NULL);
    } else if (file) {
        f = os_open(a->out, OS_WR | OS_CREATE | OS_TRUNC);
    }
    if (f < 0)
        return (int)f;
    rc = a->list ? write_list(rec_of(d), &show, f)
        : pl_export(d, &show, f, to, 0);
    if (a->print)
        rc2 = os_spool_close(f);
    else if (file)
        rc2 = os_close_sync(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK && file)
        os_remove(a->out);
    return rc;
}

/* --add and --import. */
static int change(const Args *a, Doc *d)
{
    PlQuick *q;
    PlanTask t;
    RecView *tree;
    PlMap m;
    u16 added, unknown;
    int rc;

    if (a->in != NULL)
        return pl_import(d, OS_STDIN, pl_format(a->in), 0, &added, &unknown);
    q = (PlQuick *)mem_palloc(sizeof *q);
    if (q == NULL)
        return GE_NOMEM;
    pl_quick(q, a->add, pl_today());
    memset(&t, 0, sizeof t);
    t.title = q->title;
    t.list = q->list;
    t.tags = q->tags;
    t.due = q->due;
    t.prio = q->prio;
    pl_map(&m, rec_of(d));
    rc = q->title[0] ? rec_view_new(&tree, rec_of(d), NULL) : GE_RANGE;
    if (rc == GE_OK) {
        rc = pl_add(d, tree, &m, &t, PL_LAST, 0, NULL);
        rec_view_free(tree);
    }
    mem_pfree(q);
    return rc;
}

/* Whether a path is that of the user's own plan. */
static int own(const char *path)
{
    char mine[GUS_PATH_MAX], abs[GUS_PATH_MAX];

    return pl_own_path(mine, sizeof mine) == GE_OK &&
        os_path_abs(abs, sizeof abs, path) == GE_OK &&
        (os_names_83() ? gus_stricmp(mine, abs) : strcmp(mine, abs)) == 0;
}

int pl_batch(int argc, char **argv)
{
    char path[GUS_PATH_MAX];
    DocOpenInfo info;
    Doc *d;
    Args a;
    int rc, flags, writes;

    if (parse(&a, argc, argv))
        return 1;
    if (a.help)
        return show_help();
    if (a.plan != NULL)
        gus_strlcpy(path, a.plan, sizeof path);
    else
        (void)pl_own_path(path, sizeof path);
    writes = a.in != NULL || a.add != NULL;
    flags = writes || a.plan == NULL ? DOC_CREATE : 0;
    if (!writes)
        flags |= DOC_READONLY;
    rc = rec_doc_open(&d, &pl_type, path, flags, &info);
    if (rc == GE_OK && writes && info.read_only) {
        doc_close(d);
        rc = GE_LOCKED;
    }
    if (rc != GE_OK)
        return complain(STR_PL_B_OPEN, path, rc);
    if (writes) {
        rc = change(&a, d);
        if (rc == GE_OK && doc_modified(d)) {
            rc = rec_doc_save(d, a.in != NULL);
            if (rc == GE_OK && own(path))
                pl_watch_tell(rec_of(d));
        }
        if (rc != GE_OK)
            doc_discard(d);
        else
            doc_close(d);
        return rc != GE_OK ? complain(STR_PL_B_CHANGE, path, rc) : 0;
    }
    rc = write_out(&a, d);
    doc_close(d);
    return rc != GE_OK ? complain(STR_PL_B_WRITE, a.out != NULL ? a.out : "-",
                                  rc) : 0;
}
