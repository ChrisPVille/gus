/* appmanb.c -- the manual on the command line, "gus help", and as commands of
 * the session. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusio.h"
#include "tui_int.h"            /* the help file */
#include "tui_dlg.h"            /* tui_reason() */
#include "appman.h"
#include "appprint.h"
#include "gusres.h"
#include <string.h>

#define BUF 2048U

/* ================= from the command line ================= */

static void put(IoWr *w, const char *s)
{
    for (; *s; s++) {
        if (*s == '\n' && os_names_83())
            io_putc(w, '\r');
        io_putc(w, (u8)*s);
    }
}

static int complain(const char *what, const char *why)
{
    char buf[200];

    gus_fmt(buf, sizeof buf, tui_str(STR_MN_BAD), what, why);
    (void)os_write(OS_STDERR, buf, (u16)strlen(buf));
    return 1;
}

/* A topic as text; all names with NULL. */
static int show_topics(IoWr *w, const char *name)
{
    OsFile f = tui_hlp_open();
    char have[HLP_NAME], *s = NULL;
    u32 at;
    u16 len = 0, i, n;
    int r = f < 0 ? f : tui_hlp_count(f), on = 1;

    if (r > 0 && name == NULL) {
        n = (u16)r;
        for (i = 0, r = GE_OK; i < n && r == GE_OK; i++) {
            r = tui_hlp_entry(f, i, have, &at, &len);
            put(w, have);
            put(w, "\n");
        }
    } else if (r > 0) {
        r = tui_hlp_find(f, name, &at, &len);
        if (r == GE_OK && (s = (char *)mem_palloc((u16)(len + 1))) == NULL)
            r = GE_NOMEM;
        if (r == GE_OK && (os_seek(f, (i32)at, OS_SEEK_SET) != (i32)at ||
                           os_read(f, s, len) != (i16)len))
            r = GE_IO;
        for (i = 0; r == GE_OK && i < len; i++) {
            on = s[i] == HLP_LINK ? 0 : s[i] == HLP_SHOWN ? 1 : on;
            if (on && ((u8)s[i] >= ' ' || s[i] == '\n')) {
                have[0] = s[i];
                have[1] = 0;
                put(w, have);
            }
        }
        mem_pfree(s);
    }
    if (f >= 0)
        os_close(f);
    return r;
}

/* Writes the whole book. flags: PR_JOB_PLAIN for a text that is read and not
 * printed, or 0. */
static int write_book(IoWr *w, const PrDriver *drv, int flags)
{
    const PrPage *page;
    PrSource src;
    Manual *m;
    u16 pages;
    int r = app_man_new(&m, drv->fixed_pitch);

    if (r != GE_OK)
        return r;
    app_man_job(m, &src, &page);
    r = pr_print(&src, page, drv, w, NULL, PR_JOB_TWO_PASS | flags, &pages);
    app_man_free(m);
    return r;
}

typedef struct Args {
    const PrDriver *drv;        /* NULL: no book */
    const char *out, *printer, *topic;
    u8 print, topics;
} Args;

/* GE_FORMAT with *bad for what is not understood. */
static int parse(Args *a, int argc, char **argv, const char **bad)
{
    int i;

    memset(a, 0, sizeof *a);
    for (i = 1; i < argc; i++) {
        *bad = argv[i];
        if (strcmp(argv[i], "--print") == 0) {
            a->print = 1;
        } else if (strcmp(argv[i], "--topics") == 0) {
            a->topics = 1;
        } else if (argv[i][0] != '-' && a->topic == NULL) {
            a->topic = argv[i];
        } else if (i + 1 == argc) {
            return GE_FORMAT;
        } else if (strcmp(argv[i], "--export") == 0) {
            a->drv = pr_driver(argv[++i]);
            *bad = argv[i];
            if (a->drv == NULL)
                return GE_FORMAT;
        } else if (strcmp(argv[i], "--printer") == 0) {
            a->printer = argv[++i];
        } else if (strcmp(argv[i], "-o") == 0) {
            a->out = argv[++i];
        } else {
            return GE_FORMAT;
        }
    }
    if (a->print && a->drv == NULL)
        a->drv = pr_driver(app_setting("print.driver", "ps"));
    return GE_OK;
}

static OsFile open_out(const Args *a)
{
    const char *usual = app_setting("printer", "");

    if (a->print)
        return os_spool_open(a->printer != NULL ? a->printer
                             : *usual ? usual : NULL);
    if (a->out == NULL || strcmp(a->out, "-") == 0)
        return OS_STDOUT;
    return os_open(a->out, OS_WR | OS_CREATE | OS_TRUNC);
}

static int help_batch(int argc, char **argv)
{
    const char *bad = "";
    Args a;
    IoWr w;
    u8 *buf;
    OsFile f;
    int r, r2 = GE_OK;

    if (parse(&a, argc, argv, &bad) != GE_OK)
        return complain(bad, tui_str(STR_MN_OPTION));
    f = open_out(&a);
    if (f < 0)
        return complain(a.out != NULL ? a.out : "-", tui_reason(f));
    buf = (u8 *)mem_palloc(BUF);
    if (buf == NULL)
        return complain("-", tui_reason(GE_NOMEM));
    io_wr_file(&w, f, buf, BUF);
    if (a.drv != NULL)
        r = write_book(&w, a.drv, a.print ? 0 : PR_JOB_PLAIN);
    else if (a.topics || a.topic != NULL)
        r = show_topics(&w, a.topics ? NULL : a.topic);
    else
        r = (put(&w, tui_str(STR_MN_USAGE)), GE_OK);
    if (r == GE_OK)
        r = io_flush(&w);
    if (a.print)
        r2 = os_spool_close(f);
    else if (f != OS_STDOUT)
        r2 = os_close_sync(f);
    mem_pfree(buf);
    if (r == GE_OK)
        r = r2;
    if (r == GE_OK)
        return 0;
    if (f != OS_STDOUT && !a.print)
        os_remove(a.out);
    if (r == GE_NOTFOUND && a.topic != NULL)
        return complain(a.topic, tui_str(STR_MN_NOTOPIC));
    return complain(a.drv != NULL ? "gus.hlp" : "-", tui_reason(r));
}

const GusModule help_module = {
    "help", "Help and manual", NULL, NULL, NULL, help_batch, NULL
};

/* ================= from the session ================= */

static void release(void *ctx)
{
    app_man_free((Manual *)ctx);
}

/* Queues the book: to a file, or with path NULL to the printer. */
static int start(const char *path)
{
    const PrDriver *drv = path == NULL
        ? pr_driver(app_setting("print.driver", "ps")) : NULL;
    const char *ext = path != NULL ? os_path_ext(path) : "";
    AppPrint a;
    Manual *m;
    int r;

    if (path != NULL)
        drv = gus_stricmp(ext, "pdf") == 0 ? &pr_drv_pdf
            : gus_stricmp(ext, "ps") == 0 ? &pr_drv_ps
            : gus_stricmp(ext, "pcl") == 0 ? &pr_drv_pcl : &pr_drv_text;
    if (drv == NULL)
        drv = &pr_drv_ps;
    tui_progress_begin(tui_str(STR_PRINT_TITLE), tui_str(STR_MN_MAKING));
    r = app_man_new(&m, drv->fixed_pitch);
    tui_progress_end();
    if (r != GE_OK)
        return r;
    memset(&a, 0, sizeof a);
    a.name = "GUS";
    a.path = path;
    a.drv = drv;
    a.flags = PR_JOB_TWO_PASS | (path != NULL ? PR_JOB_PLAIN : 0);
    a.release = release;
    a.ctx = m;
    app_man_job(m, &a.src, &a.page);
    return app_print_start(&a);
}

int app_man_command(u16 cmd, const TuiArg *arg)
{
    char path[GUS_PATH_MAX];
    int r;

    if (cmd == CMD_HELP_PRINT) {
        r = start(NULL);
    } else {
        gus_strlcpy(path, arg->str != NULL ? arg->str : "gus.pdf",
                    sizeof path);
        if (arg->str == NULL &&
            tui_prompt_file(tui_cmd_title(CMD_HELP_EXPORT), tui_str(STR_MN_ASK),
                       path, sizeof path) != IDOK)
            return GE_CANCEL;
        r = os_path_abs(path, sizeof path, path);
        if (r == GE_OK)
            r = start(path);
    }
    if (r != GE_OK && r != GE_CANCEL)
        tui_error(tui_str(STR_MN_CANNOT), r);
    return r;
}
