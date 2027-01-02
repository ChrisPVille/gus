/* camain.c -- Calc as a module of the session: opening workbooks, work in
 * idle time, leaving. */
#include "ca_ui.h"
#include "gusfind.h"
#include "gusshow.h"
#include "ca_more.h"
#include "app_int.h"
#include "gusres.h"

#define TICK_MS 240             /* between looks at a document's journal */
#define BUSY_MS 300             /* a shorter calculation is not told of */
#define SLICE_MS 18             /* of recalculation between two keys */
#define BUF 4096U

/* ================= opening ================= */

/* What the user should know about how a document was opened. */
static void tell(const CaDoc *d, const DocOpenInfo *info)
{
    char name[OS_NAME_MAX], day[12], hm[8];
    GusDate t;

    ca_doc_name(d, name, sizeof name);
    tui_update();               /* the document behind the message */
    if (info->locked_by_other && info->lock.mine) {
        if (app_doc_mine(name, doc_path(d->doc), 0))
            return;
    } else if (info->locked_by_other) {
        gus_date_from_time(info->lock.time +
                           (u32)os_tz_offset(info->lock.time), &t);
        gus_fmt_date(day, &t);
        gus_fmt_hm(hm, &t);
        tui_msgboxf(tui_str(STR_CA_LOCK_TITLE), TUI_MB_OK,
                    tui_str(STR_CA_LOCKED), name, info->lock.user,
                    info->lock.host, day, hm);
    }
    if (info->no_journal)
        tui_msgboxf(tui_str(STR_CA_OPEN), TUI_MB_OK,
                    tui_str(STR_CA_NO_JOURNAL), name);
    if (!app_doc_completed(name, info) && info->recovered)
        tui_msgboxf(tui_str(STR_CA_RECOVER_TITLE), TUI_MB_OK,
                    tui_str(STR_CA_RECOVERED), name,
                    (unsigned long)info->recovered_ops);
    if (info->journal_dropped)
        tui_msgboxf(tui_str(STR_CA_RECOVER_TITLE), TUI_MB_OK,
                    tui_str(info->journal_dropped == DOC_DROPPED_OLD
                            ? STR_CA_DROPPED_OLD : STR_CA_DROPPED), name);
}

/* Opens the first window of a new document; rc is how making it went. */
static int show(CaDoc *d, int rc, const char *name)
{
    CaWin *w;

    if (rc == GE_OK) {
        rc = ca_win_open(d, &w);
        if (rc != GE_OK)
            ca_doc_release(d);
    }
    if (rc != GE_OK)
        ca_error(STR_CANNOT_OPEN, name, rc);
    return rc;
}

int ca_import(const char *path)
{
    char abs[GUS_PATH_MAX];
    const char *name = os_path_base(path);
    CaDoc *d = NULL;
    CaBook *b;
    IoRd r;
    OsFile f;
    u8 *buf;
    int rc = os_path_abs(abs, sizeof abs, path), left_out = 0;
    const int fmt = ca_format_of(path);
#ifndef GUS_DOS
    CaImp im;

    im.valued = 0;
#endif
    if (rc == GE_OK) {
        buf = mem_palloc(BUF);
        f = buf != NULL ? os_open(abs, OS_RD) : GE_NOMEM;
        rc = f < 0 ? f : GE_OK;
        if (rc == GE_OK) {
            io_rd_file(&r, f, buf, BUF);
            io_tags = 0;
            r.tell = app_tell;
            app_tell_begin(tui_str(STR_CA_IMPORT), tui_str(STR_DOC_READING),
                           app_open_size(f));
#ifndef GUS_DOS
            if (fmt >= CF_WK1 && fmt <= CF_SC)
                rc = ca_other_book(&b, &r, fmt, &im);
            else
#endif
            rc = ca_import_book(&b, &r, fmt == CF_TSV ? '\t' : 0);
            app_tell_end();
            if (io_rd_err(&r) == GE_CANCEL) {
                if (rc == GE_OK || rc == GE_TOOBIG)
                    ca_book_free(b);
                rc = GE_CANCEL;
            }
            os_close(f);
        }
        mem_pfree(buf);
    }
    if (rc == GE_TOOBIG) {
        left_out = 1;
        rc = GE_OK;
    }
    if (rc == GE_OK)
        rc = ca_doc_adopt(&d, b, abs, 0);
    rc = show(d, rc, name);
    if (rc == GE_OK && left_out)
        tui_msgboxf(tui_str(STR_CA_IMPORT), TUI_MB_OK,
                    tui_str(STR_CA_LEFT_OUT), name);
    else if (rc == GE_OK)
        app_notifyf(tui_str(STR_CA_IMPORTED), name);
    app_import_tags();
#ifndef GUS_DOS
    if (rc == GE_OK && im.valued)
        tui_msgboxf(tui_str(STR_CA_IMPORT), TUI_MB_OK, tui_str(STR_CX_LEFT),
                    name, (unsigned long)im.valued, im.first);
#endif
    return rc;
}

int ca_open(const char *path)
{
    DocOpenInfo info;
    const char *name;
    CaDoc *d = NULL;
    OsStat st;
    int rc;

    if (path == NULL)
        return show(d, ca_doc_open(&d, NULL, 0, NULL), "") == GE_OK
            ? GE_OK : GE_NOMEM;
    name = os_path_base(path);
    d = ca_doc_find(path);
    if (d != NULL) {
        tui_win_activate(ca_win_of(d)->win);
        return GE_OK;
    }
    if (ca_format_of(path) >= CF_CSV && ca_format_of(path) <= CF_SC) {
        rc = os_stat(path, &st);
        if (rc != GE_NOTFOUND)
            return ca_import(path);
    }
    rc = ca_doc_open(&d, path, 0, &info);
    if (rc == GE_NOTFOUND) {
        if (tui_msgboxf(tui_str(STR_CA_OPEN), TUI_MB_YESNO,
                        tui_str(STR_CA_CREATE), name) != IDYES)
            return GE_CANCEL;
        rc = ca_doc_open(&d, path, DOC_CREATE, &info);
    }
    rc = show(d, rc, name);
    if (rc == GE_OK) {
        tell(d, &info);
        ca_more_opened(d);
    }
    return rc;
}

/* ================= idle work ================= */

/* The sign in the status line shows how a save goes on: the file is written in
 * idle time. The session tells the user if that fails. */
static void show_saving(CaDoc *d)
{
    d->saving = (u8)doc_saving(d->doc);
    d->save_err = (i8)doc_save_error(d->doc);
    ca_status_due(d);
}

/* Design rule 8: at most one slice. What the user sees comes first, then
 * writing files. */
int ca_idle(void *ctx)
{
    CaDoc *d;
    u32 now;
    u8 busy, shown;
    int more = 0;

    (void)ctx;
    if (ca_docs == NULL)
        return 0;
    now = tui_clock();
    for (d = ca_docs; d != NULL; d = d->next) {
        if (now - d->tick_at >= TICK_MS) {
            d->tick_at = now;
            doc_tick(d->doc, now);
            if (d->busy)
                more = 1;               /* that was a slice */
        }
        if (more)
            continue;                   /* one after the other */
        busy = (u8)ca_calc_slice(d->b, now, SLICE_MS);
        if (busy && !d->busy)
            d->busy_at = now;
        d->busy = busy;
        shown = (u8)(busy && now - d->busy_at >= BUSY_MS);
        if (shown != d->busy_shown ||
            (d->stale_shown && !ca_calc_pending(d->b))) {
            d->busy_shown = shown;
            d->stale_shown = 0;
            ca_status_due(d);
            busy = 1;                   /* the window shows it at once */
        }
        more = busy;
        if (d->b->full && !d->told) {
            d->told = 1;
            tui_status_msg(tui_str(STR_CA_CALC_FULL));
        }
        if (!d->b->full)
            d->told = 0;
    }
    for (d = ca_docs; d != NULL; d = d->next) {
        if (!more)
            more = doc_idle(d->doc);
        if (doc_saving(d->doc) != d->saving ||
            doc_save_error(d->doc) != d->save_err)
            show_saving(d);
    }
    if (!more)
        more = ca_more_idle();
    return more;
}

/* ================= commands that work everywhere ================= */

/* Before leaving: asks about each workbook once. 0: stay. */
static int may_quit(void)
{
    CaDoc *d;
    CaWin *w;

    for (w = ca_wins; w != NULL; w = w->next)
        if (w->mode != CM_READY && !ca_line_accept(w)) {
            tui_win_activate(w->win);
            return 0;
        }
    for (d = ca_docs; d != NULL; d = d->next)
        d->asked = 0;
    for (d = ca_docs; d != NULL; d = d->next)
        if (!ca_doc_ask(d))
            return 0;
    return 1;
}

static int command(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    (void)arg;
    if (cmd == CMD_APP_QUIT && !may_quit())
        return GE_OK;
    return GE_UNSUPPORTED;
}

static u8 cmd_state(void *ctx, u16 cmd)
{
    (void)ctx;
    (void)cmd;
    return TUI_CS_UNKNOWN;
}

/* ================= finding files by what is in them ================= */

/* The content of a cell in a line "B7 TAB content TAB ..." of a .gc file: a
 * text without its escapes, a number, or the source of a formula. *para
 * becomes the number of its row. */
static u16 find_line(void *state, const u8 *line, u16 n, u8 *out, u32 *para)
{
    u16 i = 0, k = 0;
    u32 row = 0;

    (void)state;
    while (i < n && line[i] >= 'A' && line[i] <= 'Z')
        i++;
    if (i == 0 || i > 2)
        return 0;
    for (; i < n && gus_isdigit(line[i]); i++)
        row = row * 10 + line[i] - '0';
    if (row == 0 || i >= n || line[i] != '\t')
        return 0;
    i++;
    if (i < n && line[i] == '"')
        i++;
    for (; i < n && line[i] != '\t'; i++) {
        if (line[i] == '\\' && i + 1 < n) {
            i++;
            out[k++] = (u8)(line[i] == '\\' ? '\\' : ' ');
            if (line[i] == 'x')
                i = (u16)(i + 2);
        } else {
            out[k++] = line[i];
        }
    }
    *para = row;
    return k;
}

/* The cell is one of that row on one of the sheets. */
static int find_show(const char *path, const FindHit *hit)
{
    char *const buf = ca_room->find_text;
    char what[FIND_SNIP];
    CaDoc *d = ca_doc_find(path);
    CaWin *w = d != NULL ? ca_win_of(d) : NULL;
    FmRange r;
    FmCell at;
    CaCell c;
    CaSheet *s;
    int i;
    u8 flags;

    if (w == NULL || hit->para == 0 || hit->para > FM_ROWS)
        return GE_NOTFOUND;
    memcpy(what, hit->snip + hit->at, hit->n);
    what[hit->n] = 0;
    for (i = 0; i < d->b->nsheets; i++) {
        s = ca_sheet(d->b, d->b->order[i]);
        ca_range_set(&r, d->b->order[i], (u16)(hit->para - 1), 0,
                     (u16)(hit->para - 1), FM_COLS - 1);
        at.sheet = r.sheet;
        at.row = r.r0;
        at.col = 0;
        while (ca_st_next(&s->st, &r, &at, CA_FILLED, &flags)) {
            (void)ca_st_read(&s->st, at.row, at.col, &c);
            ca_edit_text(d->b, &at, &c, buf);
            if (gus_strstr(buf, what, 1) != NULL) {
                r.c0 = r.c1 = at.col;
                ca_select(w, &r);
                return GE_OK;
            }
            if (at.col == FM_COLS - 1)
                break;
            at.col++;
        }
    }
    return GE_NOTFOUND;
}

static const FindType find_type = { "gc", find_line, find_show };

/* ================= the module ================= */

static int init(void)
{
    int rc;

    ca_find_reset();
    ca_clip_free();
    (void)find_type_add(&find_type);
    doc_type_add(&ca_doctype);
#ifdef GUS_FULL
    (void)app_go_set("calc", ca_go_pos);
#endif
    if (app_module("show") != NULL)
        (void)show_object_type(&ca_show_type);
    rc = tui_cmd_handler(command, cmd_state, NULL);
    return rc != GE_OK ? rc : tui_idle_add(ca_idle, NULL);
}

static int describe(const char *path, char *buf, u16 size)
{
    OsStat st;
    int rc = os_stat(path, &st), large;

    if (rc != GE_OK)
        return rc;
    large = st.size >= 10240;
    gus_fmt(buf, size, tui_str(STR_CA_DESCRIBE),
            tui_str(ca_format_of(path) == CF_GC ? STR_CA_KIND_GC
                                                : STR_CA_KIND_CSV),
            (unsigned long)(large ? (st.size + 1023) / 1024 : st.size),
            large ? "KB" : "bytes");
    return GE_OK;
}

const GusModule calc_module = {
    "calc", "Calc", CA_OPENS, init, ca_open, ca_batch, describe
};
