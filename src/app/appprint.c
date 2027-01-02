/* appprint.c -- printing in the background (PR-14): the queue of the session.
 * One job is worked on at a time, a line in each idle slice. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "tui_dlg.h"
#include "app_int.h"
#include "appprint.h"
#include "gusres.h"
#include <string.h>

#define OUT_BUF 4096U
#define WAIT_LINES 20           /* in one step while the user waits */
#define QUIT_MS 1500U           /* a short rest is done without a question */

typedef struct Job {
    struct Job *next;
    AppPrint p;                 /* its strings and page are those below */
    PrPage page;
    PrJob *job;                 /* NULL: not begun, or it has its own steps */
    u8 begun;
    u8 on;                      /* the page at hand is wanted */
    u16 printed;                /* pages, if not all are wanted */
    u16 shown;                  /* page in the status line */
    OsFile f;
    IoWr w;
    u8 *buf;
    u8 *ring;                   /* DOS: what the printer has not taken yet */
    u8 done;                    /* all is made and waits in there */
    char path[GUS_PATH_MAX];
    char printer[64];
    char name[OS_NAME_MAX];
} Job;

static Job *queue;              /* the first one is being printed */
static Job *cur;                /* the one whose step runs */

/* ---- a driver that passes on some of the pages ---- */

static int some_begin_doc(PrOut *o)
{
    return cur->p.drv->begin_doc(o);
}

static int some_begin_page(PrOut *o, u16 number)
{
    cur->on = (u8)(number >= cur->p.from && number <= cur->p.to);
    if (!cur->on)
        return GE_OK;
    cur->printed++;
    return cur->p.drv->begin_page(o, number);
}

static int some_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                     const u8 *s, u16 n)
{
    return cur->on ? cur->p.drv->text(o, x, y, font, size, s, n) : GE_OK;
}

static int some_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                     PrLen w)
{
    return cur->on ? cur->p.drv->rule(o, x0, y0, x1, y1, w) : GE_OK;
}

static int some_end_page(PrOut *o)
{
    return cur->on ? cur->p.drv->end_page(o) : GE_OK;
}

static int some_end_doc(PrOut *o, u16 pages)
{
    (void)pages;
    return cur->p.drv->end_doc(o, cur->printed);
}

static int some_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen w)
{
    return cur->on && cur->p.drv->area != NULL
        ? cur->p.drv->area(o, xy, n, grey, w) : GE_OK;
}

static const PrDriver some_flow = {
    "some", 0, some_begin_doc, some_begin_page, some_text, some_rule,
    some_end_page, some_end_doc, some_area
};
static const PrDriver some_fixed = {
    "some", 1, some_begin_doc, some_begin_page, some_text, some_rule,
    some_end_page, some_end_doc, some_area
};

/* ---- one job ---- */

static u16 job_pages(const Job *j)
{
    if (!j->begun)
        return 0;
    if (j->p.step != NULL)
        return j->p.pages(j->p.ctx);
    return pr_job_pages(j->job);
}

/* The spooler is not started before it is the job's turn. */
static int begin(Job *j)
{
    const PrDriver *drv = j->p.drv;

    j->buf = (u8 *)mem_palloc(OUT_BUF);
    if (j->buf == NULL)
        return GE_NOMEM;
    j->f = j->p.path != NULL
        ? os_open(j->path, OS_WR | OS_CREATE | OS_TRUNC)
        : os_spool_open(j->p.printer);
    if (j->f < 0)
        return j->f;
    if (j->p.path == NULL && !j->p.now &&
        os_spool_idle(j->f) != GE_UNSUPPORTED) {
        j->ring = (u8 *)mem_palloc(OUT_BUF);
        if (j->ring == NULL)
            return GE_NOMEM;
        os_spool_buffer(j->f, j->ring, OUT_BUF);
    }
    io_wr_file(&j->w, j->f, j->buf, OUT_BUF);
    if (j->p.to != 0)
        drv = drv->fixed_pitch ? &some_fixed : &some_flow;
    pr_compress = (u8)(gus_stricmp(app_setting("print.compress", "on"),
                                   "off") != 0);
    j->begun = 1;
    if (j->p.step != NULL)
        return j->p.begin(j->p.ctx, drv, &j->w);
    return pr_job_begin(&j->job, &j->p.src, &j->page, drv, &j->w, j->p.user,
                        j->p.flags);
}

static int step(Job *j, u16 units)
{
    int rc;

    cur = j;
    if (!j->begun) {
        rc = begin(j);
        return rc == GE_OK ? GE_BUSY : rc;
    }
    return j->p.step != NULL ? j->p.step(j->p.ctx, units)
                             : pr_job_step(j->job, units);
}

/* Why not, and on which printer: its name may be the mistake. Of a spooler is only
 * known that it took no more or ended with an error. */
static void cannot(const Job *j, int rc, char *msg, u16 size)
{
    const char *why = tui_reason(rc);

#ifndef GUS_DOS
    if (rc == GE_IO && j->p.path == NULL)
        why = tui_str(STR_PRINT_REFUSED);
#endif
    if (j->p.path == NULL && j->printer[0])
        gus_fmt(msg, size, tui_str(STR_PRINT_NOT_ON), j->name, j->printer, why);
    else
        gus_fmt(msg, size, tui_str(STR_PRINT_FAILED), j->name, why);
}

/* Takes the job out of the queue, frees it and tells the user how it went. */
static int end(Job *j, int rc)
{
    char msg[160];
    Job **at;
    TuiWin *w;
    TuiEvent ev;
    int rc2 = GE_OK;

    for (at = &queue; *at != NULL; at = &(*at)->next)
        if (*at == j) {
            *at = j->next;
            break;
        }
    if (rc == GE_OK) {
        rc = io_flush(&j->w);
    }
    if (j->job != NULL)
        pr_job_end(j->job);
    if (j->p.release != NULL)
        j->p.release(j->p.ctx);
    if (rc != GE_OK && j->ring != NULL)
        os_spool_buffer(j->f, NULL, 0);
    if (j->f >= 0)
        rc2 = j->p.path != NULL ? os_close_sync(j->f) : os_spool_close(j->f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK && j->f >= 0 && j->p.path != NULL)
        os_remove(j->path);
    if (rc == GE_CANCEL)
        gus_fmt(msg, sizeof msg, tui_str(STR_PRINT_STOPPED), j->name);
    else if (rc != GE_OK)
        cannot(j, rc, msg, sizeof msg);
    else
        gus_fmt(msg, sizeof msg,
                tui_str(j->p.path != NULL ? STR_PRINT_WRITTEN : STR_PRINT_DONE),
                j->p.path != NULL ? os_path_base(j->path) : j->name);
    mem_pfree(j->ring);
    mem_pfree(j->buf);
    mem_pfree(j);
    cur = NULL;
    tui_status_hint("");
    w = tui_win_active();
    if (w != NULL) {            /* it shows its keys again */
        memset(&ev, 0, sizeof ev);
        ev.type = TUI_EV_FOCUS;
        (void)tui_win_class(w)->event(w, &ev);
    }
    app_notify(msg);
    return rc;
}

/* ---- the queue ---- */

int app_printing(void)
{
    const Job *j;
    int n = 0;

    for (j = queue; j != NULL; j = j->next)
        n++;
    return n;
}

static Job *job_at(int i)
{
    Job *j = queue;

    while (j != NULL && i-- > 0)
        j = j->next;
    return j;
}

const char *app_print_name(int i)
{
    const Job *j = job_at(i);

    return j != NULL ? j->name : "";
}

void app_print_cancel_at(int i)
{
    Job *j = job_at(i);

    if (j != NULL)
        (void)end(j, GE_CANCEL);
}

static void show_page(Job *j)
{
    char key[16], buf[100];
    u16 no = (u16)(job_pages(j) + 1);

    if (no == j->shown)
        return;
    j->shown = no;
    tui_key_label(CMD_FILE_CANCELPRINT, KC_EDIT, key, sizeof key);
    gus_fmt(buf, sizeof buf, tui_str(STR_PRINT_PAGE), (unsigned)no, key);
    tui_status_hint(buf);
}

static int print_idle(void *ctx)
{
    Job *j = queue;
    int rc;

    (void)ctx;
    if (j == NULL)
        return 0;
    /* First the printer gets what is made: so a step never waits for it. */
    rc = j->ring != NULL ? os_spool_idle(j->f) : 0;
    if (rc > 0)
        return 1;
    if (rc == 0 && !j->done)
        rc = step(j, 1);
    if (rc == GE_OK && j->ring != NULL && !j->done) {
        j->done = 1;
        rc = io_flush(&j->w);
        if (rc == GE_OK)
            return 1;
    }
    if (rc != GE_BUSY)
        (void)end(j, rc);
    else
        show_page(j);
    return queue != NULL;
}

/* Works on one job with a progress box. If the user stops that and `now` is not
 * set the job goes on in the background. */
static int wait_job(Job *j, int now)
{
    int rc = GE_BUSY;
    u16 all = (u16)(j->p.guess != 0 ? j->p.guess : 40), page;

    tui_progress_begin(tui_str(STR_PRINT_TITLE), j->name);
    while (rc == GE_BUSY) {
        rc = step(j, WAIT_LINES);
        page = GUS_MIN(job_pages(j), all);
        if (rc == GE_BUSY &&
            tui_progress_update((u16)((u32)page * 1000 / all)) != GE_OK) {
            if (!now) {
                tui_progress_end();
                return GE_CANCEL;
            }
            rc = GE_CANCEL;
        }
    }
    tui_progress_end();
    return end(j, rc);
}

int app_print_wait(void)
{
    int rc = GE_OK, r;

    while (queue != NULL) {
        r = wait_job(queue, 0);
        if (r == GE_CANCEL)
            return r;
        if (rc == GE_OK)
            rc = r;
    }
    return rc;
}

void app_print_cancel(void)
{
    if (queue != NULL)
        (void)end(queue, GE_CANCEL);
}

int app_print_start(const AppPrint *p)
{
    Job *j = (Job *)mem_pcalloc(sizeof *j), **at;

    if (j == NULL) {
        if (p->release != NULL)
            p->release(p->ctx);
        return GE_NOMEM;
    }
    j->p = *p;
    j->f = -1;
    gus_strlcpy(j->name, p->name, sizeof j->name);
    if (p->page != NULL)
        j->page = *p->page;
    if (p->path != NULL)
        gus_strlcpy(j->path, p->path, sizeof j->path);
    if (p->printer != NULL) {
        gus_strlcpy(j->printer, p->printer, sizeof j->printer);
        j->p.printer = j->printer;
    }
    if (p->now)
        return wait_job(j, 1);
    for (at = &queue; *at != NULL; at = &(*at)->next)
        ;
    *at = j;
    if (j != queue)
        tui_status_msgf(tui_str(STR_PRINT_QUEUED), j->name);
    return GE_OK;
}

/* ---- the session ---- */

/* 0: the user stays. */
static int may_quit(void)
{
    const u32 from = os_ticks();
    int id;

    while (queue != NULL && os_ticks() - from < QUIT_MS)
        (void)print_idle(NULL);
    if (queue == NULL)
        return 1;
    id = tui_msgbox(tui_str(STR_PRINT_TITLE), tui_str(STR_PRINT_QUIT),
                    TUI_MB_YESNOCANCEL);
    if (id == IDCANCEL || (id == IDYES && app_print_wait() != GE_OK))
        return 0;
    app_print_drop();
    return 1;
}

static int command(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    (void)arg;
    if (queue == NULL)
        return GE_UNSUPPORTED;
    if (cmd == CMD_APP_QUIT)
        return may_quit() ? GE_UNSUPPORTED : GE_OK;
    if (cmd != CMD_FILE_CANCELPRINT)
        return GE_UNSUPPORTED;
    app_print_cancel();
    return GE_OK;
}

static u8 cmd_state(void *ctx, u16 cmd)
{
    (void)ctx;
    return (u8)(cmd == CMD_FILE_CANCELPRINT && queue != NULL
                ? TUI_CS_ENABLED : TUI_CS_UNKNOWN);
}

void app_print_init(void)
{
    (void)tui_cmd_handler(command, cmd_state, NULL);
    (void)tui_idle_add(print_idle, NULL);
}

void app_print_drop(void)
{
    while (queue != NULL)
        (void)end(queue, GE_CANCEL);
}
