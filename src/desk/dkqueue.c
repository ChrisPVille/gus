/* dkqueue.c -- the print queue (DK-9): what this session is printing, and the
 * jobs of the system's spooler as lpq lists them. And the notification centre
 * (DK-10): what app_notify() was told in this session.
 *
 * lpq of BSD and of CUPS prints
 *     Rank   Owner      Job  Files                Total Size
 *     active ann        12   report.ps            12345 bytes
 * and that of LPRng
 *     Rank   Owner/ID          Pr/Class Job Files  Size Time
 *     active ann@mill+12       A        12  report.ps 12345 12:00:01
 * so the column titles say which of the numbers in a line is the job. */
#include "gus.h"
#include "guscore.h"
#include "gusio.h"
#include "gusmem.h"
#include "app_int.h"
#include "appprint.h"
#include "desk_int.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define JOBS 60

typedef struct Queue {
    TuiDlg *dlg;
    DkJob *job;
    int n;                      /* of the spooler */
    int here;                   /* of this session, listed before them */
    char state[72];             /* what the spooler says of itself */
} Queue;

/* ================= the spooler's list ================= */

/* The next word of a line, or 0. */
static int word(const char **s, char *buf, u16 size)
{
    u16 n = 0;

    while (gus_isspace((u8)**s))
        ++*s;
    if (**s == 0)
        return 0;
    for (; **s && !gus_isspace((u8)**s); ++*s)
        if (n + 1 < size)
            buf[n++] = **s;
    buf[n] = 0;
    return 1;
}

static int all_digits(const char *s)
{
    if (*s == 0)
        return 0;
    while (gus_isdigit((u8)*s))
        s++;
    return *s == 0;
}

/* Takes the size, and a time behind it, off the end of a line. */
static u32 take_size(char *s)
{
    i32 v = 0;
    u16 n;
    int k;

    for (k = 0; k < 3; k++) {
        n = (u16)strlen(s);
        while (n > 0 && gus_isspace((u8)s[n - 1]))
            s[--n] = 0;
        while (n > 0 && !gus_isspace((u8)s[n - 1]))
            n--;
        if (n == 0)
            break;
        if (all_digits(s + n)) {
            (void)gus_atoi(s + n, &v);
            s[n] = 0;
            break;
        }
        if (strcmp(s + n, "bytes") != 0 && strchr(s + n, ':') == NULL)
            break;
        s[n] = 0;
    }
    n = (u16)strlen(s);
    while (n > 0 && gus_isspace((u8)s[n - 1]))
        s[--n] = 0;
    return (u32)v;
}

int dk_lpq_line(char *line, int *kind, DkJob *j)
{
    const char *s = line;
    char w[40];
    i32 number;
    u16 i;

    if (*kind == 0) {
        /* Before the titles: what the printer does. */
        if (strstr(line, "Rank") != NULL && strstr(line, "Job") != NULL)
            *kind = strstr(line, "Class") != NULL ? 2 : 1;
        return 0;
    }
    memset(j, 0, sizeof *j);
    if (!word(&s, j->rank, sizeof j->rank) ||
        !word(&s, j->owner, sizeof j->owner))
        return 0;
    for (i = 0; j->owner[i]; i++)       /* ann@mill+12 */
        if (j->owner[i] == '@' || j->owner[i] == '+')
            j->owner[i] = 0;
    if (*kind == 2 && !word(&s, w, sizeof w))
        return 0;
    if (!word(&s, w, sizeof w) || !all_digits(w))
        return 0;
    (void)gus_atoi(w, &number);
    j->number = (u32)number;
    while (gus_isspace((u8)*s))
        s++;
    j->size = take_size(line + (s - line));
    gus_strlcpy(j->file, s, sizeof j->file);
    return 1;
}

/* Puts %p (the queue) and %j (the job) into a command of the settings. Only
 * names that mean nothing to the shell are taken. */
static int make_command(char *buf, u16 size, const char *fmt, u32 number)
{
    const char *queue = app_setting("printer", ""), *p;
    char num[12];
    u16 n = 0, k;

    for (p = queue; *p; p++)
        if (!gus_isalnum((u8)*p) && strchr("._-@/", *p) == NULL)
            return GE_RANGE;
    if (*queue == '-')
        return GE_RANGE;
    gus_utoa(number, num);
    for (; *fmt; fmt++) {
        p = *fmt == '%' && fmt[1] == 'p' ? queue
            : *fmt == '%' && fmt[1] == 'j' ? num : NULL;
        k = p != NULL ? (u16)strlen(p) : (u16)1;
        if (n + k >= size)
            return GE_TOOBIG;
        memcpy(buf + n, p != NULL ? p : fmt, k);
        n = (u16)(n + k);
        fmt += p != NULL;
    }
    buf[n] = 0;
    return GE_OK;
}

/* Runs a command and gives its output line by line. Returns its exit status,
 * or an error. */
static int run(const char *cmd, void (*line)(Queue *q, char *s, int *kind),
               Queue *q)
{
    char tmp[GUS_PATH_MAX], buf[160], all[180];
    u8 io[256];
    OsFile f;
    IoRd r;
    int rc = os_tmp_name(tmp, sizeof tmp), status, more = 0, was, kind = 0;

    if (rc != GE_OK)
        return rc;
    f = os_open(tmp, OS_WR | OS_CREATE | OS_EXCL);
    if (f < 0)
        return f;
    os_close(f);
    gus_fmt(all, sizeof all, "( %s ) 2>&1", cmd);
    status = os_run(all, NULL, tmp);
    f = status >= 0 ? os_open(tmp, OS_RD) : -1;
    if (f >= 0) {
        io_rd_file(&r, f, io, sizeof io);
        for (was = 0; io_get_line(&r, buf, sizeof buf, &more) != GE_EOF &&
             io_rd_err(&r) == GE_OK; was = more)
            if (!was)
                line(q, buf, &kind);
        os_close(f);
    }
    os_remove(tmp);
    return status;
}

static void listed(Queue *q, char *s, int *kind)
{
    const int before = *kind == 0;
    DkJob j;

    if (dk_lpq_line(s, kind, &j)) {
        if (q->n < JOBS)
            q->job[q->n++] = j;
    } else if (before && *kind == 0 && q->state[0] == 0) {
        gus_strlcpy(q->state, s, sizeof q->state);
    }
}

static void answered(Queue *q, char *s, int *kind)
{
    (void)kind;
    if (q->state[0] == 0)
        gus_strlcpy(q->state, s, sizeof q->state);
}

/* Lists the jobs of the spooler. */
static void read_spooler(Queue *q)
{
    char cmd[160];
    const char *fmt = app_setting("print.list", "");
    int rc;

    q->n = 0;
    q->state[0] = 0;
    if (os_names_83()) {
        gus_strlcpy(q->state, tui_str(STR_PQ_DOS), sizeof q->state);
        return;
    }
    if (*fmt == 0)
        fmt = *app_setting("printer", "") ? "lpq -P %p" : "lpq";
    rc = make_command(cmd, sizeof cmd, fmt, 0);
    if (rc == GE_OK)
        rc = run(cmd, listed, q);
    if (rc == 127 || rc == 126)         /* the shell did not find it */
        gus_strlcpy(q->state, tui_str(STR_PQ_NONE), sizeof q->state);
    else if (rc < 0)
        gus_fmt(q->state, sizeof q->state, tui_str(STR_PQ_FAILED),
                tui_reason(rc));
    else if (q->state[0] == 0)
        gus_strlcpy(q->state, tui_str((u16)(q->n ? STR_PQ_SOME
                                            : STR_PQ_EMPTY)),
                    sizeof q->state);
}

/* ================= the dialog ================= */

static void job_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Queue *q = (const Queue *)ctx;
    const DkJob *j;

    if ((int)row < q->here) {
        gus_fmt(buf, size, "%-7s %-10s %6s %s",
                tui_str((u16)(row == 0 ? STR_PQ_NOW : STR_PQ_WAITS)),
                tui_str(STR_PQ_HERE), "", app_print_name((int)row));
        return;
    }
    j = &q->job[(int)row - q->here];
    gus_fmt(buf, size, "%-7s %-10s %6lu %-30s %8lu", j->rank, j->owner,
            (unsigned long)j->number, j->file, (unsigned long)j->size);
}

static void show(Queue *q)
{
    q->here = app_printing();
    tui_dlg_set_text(q->dlg, ID_PQ_STATE, q->state);
    tui_dlg_list(q->dlg, ID_PQ_LIST, (u16)(q->here + q->n), job_row, q);
    tui_dlg_enable(q->dlg, ID_PQ_CANCEL, q->here + q->n > 0);
}

static void cancel(Queue *q)
{
    const int i = (int)tui_dlg_get_sel(q->dlg, ID_PQ_LIST);
    const DkJob *j;
    char user[32], cmd[160];
    const char *fmt = app_setting("print.cancel", "");
    int rc;

    if (i >= q->here + q->n)
        return;
    if (i < q->here) {
        app_print_cancel_at(i);
        show(q);
        return;
    }
    j = &q->job[i - q->here];
    if (os_user_name(user, sizeof user) != GE_OK)
        user[0] = 0;
    if (strncmp(user, j->owner, sizeof j->owner - 1) != 0 &&
        strcmp(user, "root") != 0) {
        tui_msgboxf(tui_str(STR_PQ_TITLE), TUI_MB_OK, tui_str(STR_PQ_OTHER),
                    j->owner);
        return;
    }
    if (tui_msgboxf(tui_str(STR_PQ_TITLE), TUI_MB_YESNO, tui_str(STR_PQ_ASK),
                    (unsigned long)j->number, j->file) != IDYES)
        return;
    if (*fmt == 0)
        fmt = *app_setting("printer", "") ? "lprm -P %p %j"
                                          : "lprm %j";
    rc = make_command(cmd, sizeof cmd, fmt, j->number);
    q->state[0] = 0;
    if (rc == GE_OK)
        rc = run(cmd, answered, q);
    if (rc != 0)
        tui_msgboxf(tui_str(STR_PQ_TITLE), TUI_MB_OK | TUI_MB_ERROR,
                    tui_str(STR_PQ_KEPT),
                    rc < 0 ? tui_reason(rc) : q->state);
    read_spooler(q);
    show(q);
}

static int queue_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Queue *q = (Queue *)ctx;

    q->dlg = d;
    switch (msg) {
    case TUI_DM_INIT:
        show(q);
        break;
    case TUI_DM_TICK:
        if (app_printing() != q->here)
            show(q);
        break;
    case TUI_DM_ACTIVATE:
        cancel(q);
        return 1;
    case TUI_DM_BUTTON:
        if (id == ID_PQ_CANCEL)
            cancel(q);
        else if (id == ID_PQ_READ) {
            read_spooler(q);
            show(q);
        } else {
            return 0;
        }
        return 1;
    }
    return 0;
}

/* Runs a dialog with its own help. */
int dk_dialog(u16 res, TuiDlgProc proc, void *ctx, const char *topic)
{
    TuiDlg *d = tui_dlg_create(res, proc, ctx);
    const char *was;
    int id;

    if (d == NULL) {
        tui_error(tui_str(STR_CANNOT_SHOW), GE_NOMEM);
        return GE_NOMEM;
    }
    was = tui_help_context(topic);
    id = tui_dlg_run(d);
    tui_help_context(was);
    tui_dlg_free(d);
    return id;
}

int dk_queue(void)
{
    Queue q;

    memset(&q, 0, sizeof q);
    q.job = (DkJob *)mem_palloc((u16)(JOBS * sizeof *q.job));
    if (q.job == NULL) {
        tui_error(tui_str(STR_CANNOT_SHOW), GE_NOMEM);
        return GE_NOMEM;
    }
    read_spooler(&q);
    (void)dk_dialog(DLG_QUEUE, queue_proc, &q, "queue");
    mem_pfree(q.job);
    return GE_OK;
}

/* ================= notifications ================= */

static void note_row(void *ctx, u16 row, char *buf, u16 size)
{
    const u32 t = app_note_time((int)row);
    const char *s = app_note((int)row);
    char hm[6];
    GusDate d;

    (void)ctx;
    gus_date_from_time(t + (u32)os_tz_offset(t), &d);
    gus_fmt_hm(hm, &d);
    gus_fmt(buf, size, "%s  %s", hm, s != NULL ? s : "");
}

static void show_notes(TuiDlg *d)
{
    int n = 0;

    while (app_note(n) != NULL)
        n++;
    tui_dlg_list(d, ID_NC_LIST, (u16)n, note_row, NULL);
    tui_dlg_set_text(d, ID_NC_TEXT, n ? app_note((int)tui_dlg_get_sel(
                     d, ID_NC_LIST)) : tui_str(STR_NC_EMPTY));
    tui_dlg_enable(d, ID_NC_CLEAR, n > 0);
}

static int notes_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    u32 *newest = (u32 *)ctx;

    if (msg == TUI_DM_TICK && app_note_count() == *newest)
        return 0;
    if (msg == TUI_DM_BUTTON && id == ID_NC_CLEAR)
        app_notes_clear();
    else if (msg == TUI_DM_BUTTON && id == ID_NC_QUEUE)
        (void)dk_queue();
    else if (msg == TUI_DM_BUTTON)
        return 0;
    *newest = app_note_count();
    show_notes(d);
    return msg == TUI_DM_BUTTON;
}

int dk_notices(void)
{
    u32 newest = 0;

    (void)dk_dialog(DLG_NOTICES, notes_proc, &newest, "notices");
    return GE_OK;
}
