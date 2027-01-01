/* wrmain.c -- Write as a module of the session: opening documents, work in
 * idle time (WR-10), leaving. */
#include "wr_int.h"
#include "app_int.h"
#include "appprint.h"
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
    if (info->locked_by_other && info->lock.mine) {
        if (app_doc_mine(name, doc_path(d->doc), 0))
            return;
    } else if (info->locked_by_other) {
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
    if (!app_doc_completed(name, info) && info->recovered)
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
    char abs[GUS_PATH_MAX];
    WrDoc *d = NULL;
    TxDoc *tx;
    int rc = os_path_abs(abs, sizeof abs, path);
    int fmt = wr_format_of(path);

    if (fmt != WF_MD && fmt != WF_RTF)
        fmt = WF_TXT;

    if (rc == GE_OK) {
        app_tell_begin(tui_str(STR_DOC_OPEN), tui_str(STR_DOC_READING),
                       app_file_size(abs));
        rc = wr_read_file(&tx, abs, fmt, reflow);
        app_tell_end();
    }
    if (rc == GE_OK)
        rc = wr_doc_adopt(&d, tx, abs, 0);
    rc = wr_show(d, rc, os_path_base(path), NULL);
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_WR_IMPORTED), os_path_base(path));
    app_import_tags();
    return rc;
}

/* The paper of a new document is the one of the settings; its journal does not
 * know of it, hence DOC_MADE. */
static int open_new(void)
{
    const char *paper = app_setting("paper", "a4");
    WrDoc *d = NULL;
    const int other = gus_stricmp(paper, "a4") != 0;
    int rc = wr_doc_open(&d, NULL, other ? DOC_MADE : 0, NULL);

    if (rc == GE_OK && other)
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
    if (wr_format_of(path) < WF_TXT || wr_format_of(path) > WF_RTF)
        rc = wr_doc_open(&d, path, 0, &info);
    else if ((rc = os_stat(path, &st)) != GE_NOTFOUND)
        return wr_import(path, 1);
    if (rc == GE_NOTFOUND) {
        if (tui_msgboxf(tui_str(STR_WR_OPEN), TUI_MB_YESNO,
                        tui_str(STR_WR_CREATE), name) != IDYES)
            return GE_CANCEL;
        rc = wr_doc_open(&d, path, DOC_CREATE, &info);
    }
    rc = wr_show(d, rc, name, &info);
    if (rc == GE_OK)
        wr_links_opened(d);
    return rc;
}

/* ================= idle work ================= */

/* The sign in the status line shows how a save goes on: the file is written in
 * idle time. The session tells the user if that fails. */
static void show_saving(WrDoc *d)
{
    d->saving = (u8)doc_saving(d->doc);
    d->save_err = (i8)doc_save_error(d->doc);
    wr_status_due(d);
}

/* 1 if the active window shows the document: an editor window or the preview.
 * Pages are counted for this one only. While the user is somewhere else the
 * count would load overlays that the work there has to load again. */
static int in_front(const WrDoc *d)
{
    const TuiWin *a = tui_win_active();
    const WrWin *w;

    if (a == NULL || a == d->preview)
        return a != NULL;
    for (w = wr_wins; w != NULL; w = w->next)
        if (w->win == a)
            return w->d == d;
    return 0;
}

/* Design rule 8: at most one slice. Between ticks of the kit's clock, which
 * come once a second, it is called when a key was handled, so a pause in
 * the typing never leaves the journal waiting for longer than that. */
int wr_idle(void *ctx)
{
    WrDoc *d;
    u32 now;
    int rc;

    (void)ctx;
    if (wr_docs == NULL)
        return 0;
    now = tui_clock();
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
    if (app_printing())         /* it counts pages, too, and somebody waits */
        return 0;
    for (d = wr_docs; d != NULL; d = d->next)
        if (d->kind->pages && now - d->edit_at >= PAGES_MS &&
            in_front(d) && !wr_pages_valid(d) &&
            !d->map_failed && tui_resting() &&
            wr_pages_slice(d))
            return 1;
    return 0;
}

/* ================= commands that work everywhere ================= */

/* Before leaving: asks about each document once, though it may have several
 * windows. 0: stay. */
static int may_quit(void)
{
    WrDoc *d;

    for (d = wr_docs; d != NULL; d = d->next)
        d->asked = 0;
    for (d = wr_docs; d != NULL; d = d->next)
        if (!wr_doc_ask(d))
            return 0;
    return 1;
}

static int command(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    switch (cmd) {
    case CMD_APP_QUIT:
        return may_quit() ? GE_UNSUPPORTED : GE_OK;
    case CMD_VIEW_SPELLING:
        wr_spell_toggle();
        return GE_OK;
    case CMD_FILE_TEMPLATE:
        return wr_template(arg->str);
    }
    return GE_UNSUPPORTED;
}

static u8 cmd_state(void *ctx, u16 cmd)
{
    (void)ctx;
    if (cmd == CMD_VIEW_SPELLING)
        return (u8)(TUI_CS_ENABLED |
                    (wr_spell_marks_on() ? TUI_CS_CHECKED : 0));
    if (cmd == CMD_FILE_TEMPLATE)
        return TUI_CS_ENABLED;
    return TUI_CS_UNKNOWN;
}

/* ================= the module ================= */

static int init(void)
{
    int rc;

    doc_type_add(&ed_doctype_write);
#ifdef GUS_FULL
    (void)app_go_set("write", wr_go_pos);
#endif
    wr_spell_reset();
    wr_find_reset();
    rc = tui_cmd_handler(command, cmd_state, NULL);
    return rc != GE_OK ? rc : tui_idle_add(wr_idle, NULL);
}

void wr_file_prop(const char *path, const char *key, char *buf, u16 size)
{
    u8 b[256];
    char line[100];
    const u16 n = (u16)strlen(key);
    OsFile f = os_open(path, OS_RD);
    IoRd r;
    int more;

    buf[0] = 0;
    if (f < 0)
        return;
    io_rd_file(&r, f, b, sizeof b);
    io_rd_chars(&r, IO_CH_KEEP, 0);
    do {
        if (io_get_line(&r, line, sizeof line, &more) < 0 || line[0] != '%')
            break;
        if (strncmp(line, key, n) == 0)
            gus_strlcpy(buf, line + n, size);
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
        wr_file_prop(path, "%title ", title, sizeof title);
    gus_fmt(buf, size, tui_str(title[0] ? STR_WR_DESCRIBE_T
                                        : STR_WR_DESCRIBE),
            tui_str(fmt == WF_MD ? STR_WR_KIND_MD :
                    fmt == WF_RTF ? STR_WR_KIND_RTF :
                    fmt == WF_TXT ? STR_WR_KIND_TXT : STR_WR_KIND_GW),
            (unsigned long)(large ? (st.size + 1023) / 1024 : st.size),
            tui_str(large ? STR_WR_KB : STR_WR_BYTES), title);
    return GE_OK;
}

const GusModule write_module = {
    "write", "Write", "gw;txt;md;rtf", init, wr_open, wr_batch, describe
};
