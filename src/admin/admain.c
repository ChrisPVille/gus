/* admain.c -- gus admin check and gus admin stats, and the dialog of the
 * statistics. */
#include "gusadmin.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define REPORT 12000U

/* ================= the dialog ================= */

typedef struct Report {
    char *text;
    u16 rows;
} Report;

static void report_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *p = ((const Report *)ctx)->text, *e;

    for (; row > 0 && *p; p++)
        row = (u16)(row - (*p == '\n'));
    e = strchr(p, '\n');
    gus_strlcpy(buf, p, e != NULL ? (u16)GUS_MIN((u16)(e - p + 1), size)
                                  : size);
}

static void make_report(Report *r)
{
    IoWr w;
    u16 i;

    io_wr_mem(&w, (u8 *)r->text, REPORT - 1);
    (void)ad_stats_print(&w);           /* what is too much is left out */
    r->text[GUS_MIN(w.len, REPORT - 1)] = 0;
    for (r->rows = i = 0; r->text[i]; i++)
        r->rows = (u16)(r->rows + (r->text[i] == '\n'));
}

static int stats_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Report *r = (Report *)ctx;
    int on, rc;

    if (msg == TUI_DM_INIT) {
        tui_dlg_list(d, ID_AD_LIST, r->rows, report_row, r);
        tui_dlg_set_check(d, ID_AD_ON, ad_stats_on());
    } else if (msg == TUI_DM_BUTTON && id == ID_AD_RESET) {
        if (tui_msgbox(tui_str(STR_AD_TITLE), tui_str(STR_AD_ASK),
                       TUI_MB_YESNO) == IDYES) {
            rc = ad_stats_reset();
            if (rc != GE_OK)
                tui_error(tui_str(STR_AD_TITLE), rc);
            make_report(r);
            tui_dlg_list(d, ID_AD_LIST, r->rows, report_row, r);
        }
        return 1;
    } else if (msg == TUI_DM_BUTTON && id == IDOK) {
        on = tui_dlg_get_check(d, ID_AD_ON);
        rc = on != ad_stats_on() ? ad_stats_set(on) : GE_OK;
        if (rc != GE_OK)
            tui_error(tui_str(STR_AD_TITLE), rc);
    }
    return 0;
}

static void stats_show(void)
{
    const char *topic = tui_help_context("stats");
    Report r;
    TuiDlg *d;

    r.text = (char *)mem_palloc(REPORT);
    if (r.text == NULL) {
        tui_error(tui_str(STR_AD_TITLE), GE_NOMEM);
    } else {
        make_report(&r);
        d = tui_dlg_create(DLG_AD_STATS, stats_proc, &r);
        if (d != NULL) {
            tui_dlg_run(d);
            tui_dlg_free(d);
        }
        mem_pfree(r.text);
    }
    tui_help_context(topic);
}

static int command(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    (void)arg;
    if (cmd != CMD_STATS_SHOW)
        return GE_UNSUPPORTED;
    stats_show();
    return GE_OK;
}

static int admin_init(void)
{
    if (ad_stats_on())
        (void)ad_stats_start();
    if (tui_idle_add(ad_stats_idle, NULL) != GE_OK)
        return GE_TOOBIG;
    return tui_cmd_handler(command, NULL, NULL);
}

/* ================= without a screen ================= */

static int usage(int asked)
{
    const char *s = tui_str(STR_AD_USAGE);

    os_write(asked ? OS_STDOUT : OS_STDERR, s, (u16)strlen(s));
    return asked ? 0 : 2;
}

static int option_number(const char *s, u32 most, u32 *n)
{
    i32 v;
    const int len = gus_atoi(s, &v);

    if (len == 0 || s[len] != 0 || v < 0 || (u32)v > most)
        return 0;
    *n = (u32)v;
    return 1;
}

/* 0: all is well; 1: something was found that is still so; 2: something could
 * not be looked at, or the command was wrong. */
static int check(int argc, char **argv, IoWr *w)
{
    char dir[GUS_PATH_MAX];
    AdCheck k;
    int i, all = 0, paths = 0;
    u32 n;

    memset(&k, 0, sizeof k);
    k.w = w;
    k.percent = 5;
    for (i = 2; i < argc; i++) {
        if (strncmp(argv[i], "--", 2) != 0) {
            paths++;
        } else if (strcmp(argv[i], "--repair") == 0) {
            k.repair = 1;
        } else if (strcmp(argv[i], "--all") == 0) {
            all = 1;
        } else if (strcmp(argv[i], "--percent") == 0 && i + 1 < argc &&
                   option_number(argv[i + 1], 100, &n)) {
            k.percent = (u16)n;
            argv[++i] = NULL;
        } else if (strcmp(argv[i], "--room") == 0 && i + 1 < argc &&
                   option_number(argv[i + 1], 2000000000UL, &n)) {
            k.min_kb = n;
            argv[++i] = NULL;
        } else {
            return usage(strcmp(argv[i], "--help") == 0);
        }
    }
    for (i = 2; i < argc; i++)
        if (argv[i] != NULL && strncmp(argv[i], "--", 2) != 0)
            (void)ad_check(&k, argv[i]);
    if (paths == 0) {
        i = os_dir_data(dir, sizeof dir);
        if (i != GE_OK) {
            k.failed++;
            io_printf(w, "%s\n", tui_reason(i));
        } else {
            (void)ad_check(&k, dir);
        }
    }
    /* With nothing to say cron sends no mail. */
    if (all || k.found > 0 || k.failed > 0)
        io_printf(w, tui_str(STR_AD_SUM), (unsigned)k.files,
                  (unsigned)k.found, (unsigned)k.fixed, (unsigned)k.failed);
    return k.failed > 0 ? 2 : k.found > k.fixed;
}

static int admin_batch(int argc, char **argv)
{
    u8 buf[256];
    IoWr w;
    int r;

    ad_stats_drop();                    /* this is no session of a user */
    io_wr_file(&w, OS_STDOUT, buf, sizeof buf);
    if (argc >= 2 && strcmp(argv[1], "check") == 0) {
        r = check(argc, argv, &w);
    } else if (argc == 2 && strcmp(argv[1], "stats") == 0) {
        r = ad_stats_print(&w) != GE_OK;
    } else if (argc == 3 && strcmp(argv[1], "stats") == 0 &&
               strcmp(argv[2], "--reset") == 0) {
        r = ad_stats_reset() != GE_OK;
    } else if (argc == 3 && strcmp(argv[1], "stats") == 0 &&
               (strcmp(argv[2], "--on") == 0 ||
                strcmp(argv[2], "--off") == 0)) {
        r = app_setting_set("stats", strcmp(argv[2], "--on") == 0
                            ? "on" : "off") != GE_OK;
    } else {
        return usage(argc == 2 && strcmp(argv[1], "--help") == 0);
    }
    if (io_flush(&w) != GE_OK && r == 0)
        r = 2;
    return r;
}

const GusModule admin_module = {
    "admin", "Health checks and usage statistics", NULL, admin_init, NULL,
    admin_batch, NULL
};
