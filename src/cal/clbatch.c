/* clbatch.c -- Cal on the command line (design rule 12, CL-8). Without a file
 * it works on all calendars of the user but those that are hidden. */
#include "cal_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define BUF 4096U

typedef struct Args {
    const char *file;           /* NULL: the user's own */
    const char *in, *to;        /* formats */
    const char *out, *from, *days, *view, *printer;
    u8 list, print, help;
    i32 day;
    i32 count;                  /* of days, or periods on paper */
} Args;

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
        : strcmp(opt, "--from") == 0 ? &a->from
        : strcmp(opt, "--days") == 0 || strcmp(opt, "--count") == 0
        ? &a->days
        : strcmp(opt, "--view") == 0 ? &a->view
        : strcmp(opt, "--printer") == 0 ? &a->printer
        : strcmp(opt, "-o") == 0 ? &a->out : NULL;
}

/* today, tomorrow, week, agenda: a list for so many days. */
static int word(Args *a, const char *s)
{
    if (strcmp(s, "today") != 0 && strcmp(s, "tomorrow") != 0 &&
        strcmp(s, "week") != 0 && strcmp(s, "agenda") != 0)
        return 0;
    a->list = 1;
    a->day += *s == 't' && s[2] == 'm';
    a->count = *s == 'w' ? 7 : *s == 'a' ? 28 : 1;
    return 1;
}

static int view_of(const char *s)
{
    return s == NULL || strcmp(s, "month") == 0 ? CL_MONTH
        : strcmp(s, "week") == 0 ? CL_WEEK : strcmp(s, "day") == 0 ? CL_DAY
        : strcmp(s, "agenda") == 0 ? CL_AGENDA : -1;
}

/* Returns 0, or 1 after a message. */
static int parse(Args *a, int argc, char **argv)
{
    const char **v;
    int i, fmt;

    memset(a, 0, sizeof *a);
    a->day = tui_today();
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0) {
            a->help = 1;
        } else if (strcmp(argv[i], "--list") == 0) {
            a->list = 1;
#ifdef GUS_FULL
        } else if (strcmp(argv[i], "--print") == 0) {
            a->print = 1;
#endif
        } else if (argv[i][0] != '-') {
            if (i == 1 && word(a, argv[i]))
                continue;
            if (a->file != NULL)
                return complain(STR_CL_B_FILES, argv[i], 0);
            a->file = argv[i];
        } else {
            v = value_of(a, argv[i]);
            if (v == NULL)
                return complain(STR_CL_B_OPTION, argv[i], 0);
            if (i + 1 >= argc)
                return complain(STR_CL_B_NOVALUE, argv[i], 0);
            *v = argv[++i];
        }
    }
    if (a->help)
        return 0;
    if (a->list + a->print + (a->in != NULL) + (a->to != NULL) != 1)
        return complain(STR_CL_B_WHAT, "", 0);
    if (a->from != NULL && !cl_typed(REC_T_DATE, a->from, &a->day))
        return complain(STR_CL_B_VALUE, a->from, 0);
    if (a->days != NULL && (gus_atoi(a->days, &a->count) !=
                            (int)strlen(a->days) || a->count < 1 ||
                            a->count > 3660))
        return complain(STR_CL_B_VALUE, a->days, 0);
    if (view_of(a->view) < 0)
        return complain(STR_CL_B_VALUE, a->view, 0);
    fmt = a->in != NULL ? cl_format(a->in) : CL_F_ICS;
    if (fmt != CL_F_ICS && fmt != CL_F_CSV)
        return complain(STR_CL_B_VALUE, a->in, 0);
    if (a->to != NULL && cl_format(a->to) == CL_F_NONE)
        return complain(STR_CL_B_VALUE, a->to, 0);
    return 0;
}

static int show_help(void)
{
    static const u16 text[] = { STR_CL_USAGE, STR_CL_USAGE_2 };
    const char *s;
    u8 buf[128];
    IoWr w;
    u16 i;

    io_wr_file(&w, OS_STDOUT, buf, sizeof buf);
    for (i = 0; i < GUS_COUNT(text); i++)
        for (s = tui_str(text[i]); *s; s++) {
            if (*s == '\n' && os_names_83())
                io_putc(&w, '\r');
            io_putc(&w, (u8)*s);
        }
    return io_flush(&w) == GE_OK ? 0 : 1;
}

/* One line for each event of the days: date, time, title, place. */
static int write_list(const Args *a, ClCal *const *cal, int n, int hidden,
                      IoWr *w)
{
    char buf[200], date[20];
    const ClItem *t;
    ClGather g;
    i32 day = a->day, left = GUS_MAX(a->count, 1);
    int off;
    u16 i;

    memset(&g, 0, sizeof g);
    while (left > 0 && w->err == GE_OK) {
        cl_gather_begin(&g, cal, n, hidden, day,
                        (int)GUS_MIN(left, CL_DAYS));
        while (cl_gather_slice(&g, 1000))
            ;
        for (off = 0; off < (int)g.days; off++) {
            tui_wday_name(gus_date_wday(day + off), date, 4);
            date[3] = ' ';
            gus_date_text(date + 4, day + off);
            for (i = g.head[off]; i != CL_NONE; i = t->next) {
                t = &g.item[i];
                cl_span(t, buf, sizeof buf);
                io_printf(w, "%s  %-11s  ", date, buf);
                (void)cl_get(cal[t->cal], t->no, CF_TITLE, buf, sizeof buf);
                io_puts(w, buf);
                if (cl_get(cal[t->cal], t->no, CF_PLACE, buf, sizeof buf)) {
                    io_puts(w, ", ");
                    io_puts(w, buf);
                }
                io_puts(w, os_names_83() ? "\r\n" : "\n");
            }
        }
        day += g.days;
        left -= g.days;
    }
    cl_gather_free(&g);
    return io_wr_err(w);
}

/* Writes the output of any kind to f. */
static int write_to(const Args *a, ClCal *const *cal, int n, int hidden,
                    OsFile f, const char *to)
{
    u8 *io;
    IoWr w;
    int rc;
#ifdef GUS_FULL
    ClPrint p;
    u16 pages;
#endif

    if (!a->list && !a->print && cl_format(to) != CL_F_PAGES)
        return n > 0 ? cl_export_file(cal[0], f, cl_format(to))
            : GE_NOTFOUND;
    io = (u8 *)mem_palloc(BUF);
    if (io == NULL)
        return GE_NOMEM;
    io_wr_file(&w, f, io, BUF);
#ifdef GUS_FULL
    if (!a->list) {
        memset(&p, 0, sizeof p);
        p.cal = cal;
        p.ncal = (u8)n;
        p.hidden = (u8)hidden;
        p.view = (u8)view_of(a->view);
        p.day = a->day;
        p.count = (u16)GUS_MAX(a->count, 1);
        rc = cl_print_run(&p, rec_print_driver(to), &w, 0, &pages);
    } else
#endif
    rc = write_list(a, cal, n, hidden, &w);
    if (rc == GE_OK)
        rc = io_flush(&w);
    mem_pfree(io);
    return rc;
}

static int write_out(const Args *a, ClCal *const *cal, int n, int hidden)
{
    const char *set = app_setting("printer", ""), *to = a->to;
    const int file = a->out != NULL && strcmp(a->out, "-") != 0 && !a->print;
    OsFile f = OS_STDOUT;
    int rc, rc2 = GE_OK;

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
    rc = write_to(a, cal, n, hidden, f, to);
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

/* Adds what standard input has to a calendar. */
static int import(const Args *a)
{
    char path[GUS_PATH_MAX];
    ClImport res;
    ClCal *c;
    int rc = GE_OK;

    if (a->file != NULL)
        gus_strlcpy(path, a->file, sizeof path);
    else
        rc = rec_default_path(path, sizeof path, tui_str(STR_CL_FILE));
    if (rc == GE_OK)
        rc = cl_cal_open(&c, path, 0, 1);
    if (rc != GE_OK)
        return complain(STR_CL_B_OPEN, path, rc);
    rc = cl_import_file(c, OS_STDIN, cl_format(a->in), 0, &res);
    if (rc == GE_OK && doc_modified(c->doc))
        rc = rec_doc_save(c->doc, 1);
    c->drop = (u8)(rc != GE_OK);
    cl_cal_release(c);
    if (rc == GE_OK && cl_is_own(path))
        cl_watch_tell();
    return rc != GE_OK ? complain(STR_CL_B_IMPORT, path, rc) : 0;
}

int cl_batch(int argc, char **argv)
{
    ClCal *cal[CL_CALS];
    Args a;
    int n = 0, rc, i;

    if (parse(&a, argc, argv))
        return 1;
    if (a.help)
        return show_help();
    if (a.in != NULL)
        return import(&a);
    if (a.file != NULL) {
        rc = cl_cal_open(&cal[0], a.file, 0, 0);
        n = rc == GE_OK;
    } else {
        rc = cl_own_cals(cal, &n, 0);
    }
    if (rc != GE_OK)
        rc = complain(STR_CL_B_OPEN, a.file != NULL ? a.file : "", rc);
    if (rc == GE_OK) {
        rc = write_out(&a, cal, n, a.file != NULL ? 0
                       : (int)cl_hidden_get(cal, n));
        if (rc != GE_OK)
            rc = complain(STR_CL_B_WRITE, a.out != NULL ? a.out : "-", rc);
    }
    for (i = 0; i < n; i++)
        cl_cal_release(cal[i]);
    return rc;
}
