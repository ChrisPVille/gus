/* wrmain.c -- Write as a module of the session: opening documents, work in
 * idle time (WR-10), leaving. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define TICK_MS 240             /* between looks at a document's journal */
#define PAGES_MS 2000           /* without a change, before pages are made */

/* ================= opening ================= */

/* What the user should know about how a document was opened. */
static void tell(const WrDoc *d, const DocOpenInfo *info)
{
    char name[OS_NAME_MAX], day[12], hm[8];
    GusDate t;

    wr_doc_name(d, name, sizeof name);
    tui_update();               /* the document behind the message */
    if (info->locked_by_other) {
        gus_date_from_time(info->lock.time +
                           (u32)os_tz_offset(info->lock.time), &t);
        gus_fmt_date(day, &t);
        gus_fmt_hm(hm, &t);
        tui_msgboxf(tui_str(STR_WR_LOCK_TITLE), TUI_MB_OK,
                    tui_str(STR_WR_LOCKED), name, info->lock.user,
                    info->lock.host, day, hm);
    }
    if (info->no_journal)
        tui_msgboxf(tui_str(STR_WR_OPEN), TUI_MB_OK,
                    tui_str(STR_WR_NO_JOURNAL), name);
    if (info->recovered)
        tui_msgboxf(tui_str(STR_WR_RECOVER_TITLE), TUI_MB_OK,
                    tui_str(STR_WR_RECOVERED), name,
                    (unsigned long)info->recovered_ops);
    if (info->journal_dropped)
        tui_msgboxf(tui_str(STR_WR_RECOVER_TITLE), TUI_MB_OK,
                    tui_str(STR_WR_DROPPED), name);
}

int wr_show(WrDoc *d, int rc, const char *name, const DocOpenInfo *info)
{
    WrWin *w;

    if (rc == GE_OK) {
        rc = wr_win_open(d, &w);
        if (rc != GE_OK)
            wr_doc_release(d);
    }
    if (rc != GE_OK)
        wr_error(rc == GE_NOMEM ? STR_WR_CANNOT_FIT : STR_CANNOT_OPEN, name,
                 rc);
    else if (info != NULL)
        tell(d, info);
    return rc;
}

int wr_import(const char *path, int reflow)
{
    static char abs[GUS_PATH_MAX];
    WrDoc *d = NULL;
    TxDoc *tx;
    int rc = os_path_abs(abs, sizeof abs, path);
    int fmt = wr_format_of(path) == WF_MD ? WF_MD : WF_TXT;

    if (rc == GE_OK)
        rc = wr_read_file(&tx, abs, fmt, reflow);
    if (rc == GE_OK)
        rc = wr_doc_adopt(&d, tx, abs, 0);
    rc = wr_show(d, rc, os_path_base(path), NULL);
    if (rc == GE_OK)
        tui_status_msgf(tui_str(STR_WR_IMPORTED), os_path_base(path));
    return rc;
}

/* The paper of a new document is the one of the settings. */
static int open_new(void)
{
    const char *paper = app_setting("paper", "a4");
    WrDoc *d = NULL;
    int rc = wr_doc_open(&d, NULL, 0, NULL);

    if (rc == GE_OK && gus_stricmp(paper, "a4") != 0)
        rc = tx_prop_set(d->tx, "page", paper);
    return wr_show(d, rc, tui_str(STR_WR_NEW), NULL);
}

int wr_open(const char *path)
{
    static DocOpenInfo info;
    const char *name;
    OsStat st;
    WrDoc *d = NULL;
    int rc;

    if (path == NULL)
        return open_new();
    name = os_path_base(path);
    d = wr_doc_find(path);
    if (d != NULL) {
        tui_win_activate(wr_win_of(d)->win);
        return GE_OK;
    }
    if (wr_format_of(path) != WF_MD && wr_format_of(path) != WF_TXT)
        rc = wr_doc_open(&d, path, 0, &info);
    else if ((rc = os_stat(path, &st)) != GE_NOTFOUND)
        return wr_import(path, 1);
    if (rc == GE_NOTFOUND) {
        if (tui_msgboxf(tui_str(STR_WR_OPEN), TUI_MB_YESNO,
                        tui_str(STR_WR_CREATE), name) != IDYES)
            return GE_CANCEL;
        rc = wr_doc_open(&d, path, DOC_CREATE, &info);
    }
    return wr_show(d, rc, name, &info);
}

/* ================= idle work ================= */

/* Design rule 8: at most one slice. Between ticks of the kit's clock, which
 * come once a second, it is called when a key was handled, so a pause in
 * the typing never leaves the journal waiting for longer than that. */
/* Tells the user how a save goes on: the file is written in idle time. */
static void show_saving(WrDoc *d)
{
    const int now = doc_saving(d->doc), err = doc_save_error(d->doc);
    char name[OS_NAME_MAX];

    if (now != d->saving)
        wr_status_due(d);
    d->saving = (u8)now;
    if (err != GE_OK && err != d->save_err) {
        wr_doc_name(d, name, sizeof name);
        tui_status_msgf(tui_str(err == GE_LOCKED ? STR_WR_TAKEN
                                                 : STR_WR_LATER),
                        name, wr_reason(err));
        scr_bell();
        wr_status_due(d);
    }
    d->save_err = (i8)err;
}

int wr_idle(void *ctx)
{
    WrDoc *d;
    u32 now;
    int rc;

    (void)ctx;
    if (wr_docs == NULL)
        return wr_print_slice();
    now = os_ticks();
    for (d = wr_docs; d != NULL; d = d->next) {
        if (now - d->tick_at >= TICK_MS) {
            d->tick_at = now;
            doc_tick(d->doc, now);
        }
        if (d->edited) {
            d->edited = 0;
            d->edit_at = now;
        }
    }
    for (d = wr_docs; d != NULL; d = d->next) {
        rc = doc_idle(d->doc);
        if (d->saving != doc_saving(d->doc) ||
            d->save_err != doc_save_error(d->doc))
            show_saving(d);
        if (rc)
            return 1;
    }
    if (wr_print_slice())
        return 1;
    for (d = wr_docs; d != NULL; d = d->next)
        if (d->kind->pages && now - d->edit_at >= PAGES_MS &&
            wr_pages_slice(d))
            return 1;
    return 0;
}

/* ================= commands that work everywhere ================= */

/* Before leaving: asks about each document once, though it may have several
 * windows, and about a job that is not finished. 0: stay. */
static int may_quit(void)
{
    WrDoc *d;
    int id;

    for (d = wr_docs; d != NULL; d = d->next)
        d->asked = 0;
    for (d = wr_docs; d != NULL; d = d->next)
        if (!wr_doc_ask(d))
            return 0;
    if (wr_printing()) {
        id = tui_msgbox(tui_str(STR_WR_PRINT_TITLE),
                        tui_str(STR_WR_PR_QUIT), TUI_MB_YESNOCANCEL);
        if (id == IDCANCEL || (id == IDYES && wr_print_wait() != GE_OK))
            return 0;
        wr_print_cancel();
    }
    return 1;
}

static int command(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    (void)arg;
    switch (cmd) {
    case CMD_APP_QUIT:
        return may_quit() ? GE_UNSUPPORTED : GE_OK;
    case CMD_FILE_CANCELPRINT:
        wr_print_cancel();
        return GE_OK;
    case CMD_VIEW_SPELLING:
        wr_spell_toggle();
        return GE_OK;
    }
    return GE_UNSUPPORTED;
}

static u8 cmd_state(void *ctx, u16 cmd)
{
    (void)ctx;
    switch (cmd) {
    case CMD_FILE_CANCELPRINT:
        return (u8)(wr_printing() ? TUI_CS_ENABLED : 0);
    case CMD_VIEW_SPELLING:
        return (u8)(TUI_CS_ENABLED |
                    (wr_spell_marks_on() ? TUI_CS_CHECKED : 0));
    }
    return TUI_CS_UNKNOWN;
}

/* ================= the module ================= */

static int init(void)
{
    int rc;

    wr_spell_reset();
    wr_find_reset();
    rc = tui_cmd_handler(command, cmd_state, NULL);
    return rc != GE_OK ? rc : tui_idle_add(wr_idle, NULL);
}

/* The title a .gw file has in its header lines, or "". */
static void read_title(const char *path, char *buf, u16 size)
{
    static u8 b[256];
    static char line[100];
    OsFile f = os_open(path, OS_RD);
    IoRd r;
    int more;

    buf[0] = 0;
    if (f < 0)
        return;
    io_rd_file(&r, f, b, sizeof b);
    do {
        if (io_get_line(&r, line, sizeof line, &more) < 0 || line[0] != '%')
            break;
        if (strncmp(line, "%title ", 7) == 0)
            gus_strlcpy(buf, line + 7, size);
    } while (buf[0] == 0);
    os_close(f);
}

static int describe(const char *path, char *buf, u16 size)
{
    char title[64];
    OsStat st;
    int fmt = wr_format_of(path), rc = os_stat(path, &st), large;

    if (rc != GE_OK)
        return rc;
    large = st.size >= 10240;
    title[0] = 0;
    if (fmt == WF_GW)
        read_title(path, title, sizeof title);
    gus_fmt(buf, size, tui_str(title[0] ? STR_WR_DESCRIBE_T
                                        : STR_WR_DESCRIBE),
            tui_str(fmt == WF_MD ? STR_WR_KIND_MD : fmt == WF_TXT ?
                    STR_WR_KIND_TXT : STR_WR_KIND_GW),
            (unsigned long)(large ? (st.size + 1023) / 1024 : st.size),
            tui_str(large ? STR_WR_KB : STR_WR_BYTES), title);
    return GE_OK;
}

const GusModule write_module = {
    "write", "Write", "gw;txt;md", init, wr_open, wr_batch, describe
};
