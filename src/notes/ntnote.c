/* ntnote.c -- the note shown beside the list.
 *
 * While the user goes through the list, notes are opened to be read only:
 * that takes no lock and writes nothing. When he goes into the text the note
 * is opened again to be changed. A note that was changed is saved when it is
 * left, and its file completed in idle time (ntkeep.c); what a crash leaves in
 * its journal comes back when it is shown. */
#include "nt_int.h"
#include "wr_int.h"             /* wr_me */
#include "gusres.h"
#include <string.h>

#define TICK_MS 240             /* between looks at the journal */

/* ================= status line ================= */

static void changed(void *ctx, EdView *v, int what)
{
    Notes *n = (Notes *)ctx;

    (void)v;
    n->due = 1;
    if (what & ED_CH_TEXT)
        n->typed = n->pause = 1;
    else if (!n->typed)
        n->pause = 0;           /* a movement shows at once */
}

static void show_status(Notes *n)
{
    char buf[50];
    const char *style;
    EdInfo in;

    if (n->focus != NT_EDIT || n->doc == NULL) {
        tui_status_info("");
        return;
    }
    ed_info(n->v, &in);
    style = tx_style_name(n->tx, in.pattr & TXP_STYLE);
    gus_fmt(buf, sizeof buf, tui_str(STR_NT_INFO), (unsigned long)in.para + 1,
            (unsigned)in.line + 1, (unsigned)in.col + 1,
            style != NULL ? style : "?",
            tui_str(in.read_only ? STR_WR_RO
                    : in.suggest ? (in.overtype ? STR_WR_SOV : STR_WR_SUG)
                    : in.overtype ? STR_WR_OVR : STR_WR_INS),
            doc_modified(n->doc) ? '*' : doc_saving(n->doc) ? '+' : ' ');
    tui_status_info(buf);
}

/* ================= links on the screen ================= */

#define LINK_LEN 68             /* characters of a link, of those that reach
                                 * over lines */

int nt_link_marks(void *ctx, EdView *v, u32 from, u32 to, EdMark *out,
                  int max)
{
    const TxStore *t = ((const Notes *)ctx)->tx->text;
    char s[256];
    const u32 pos = from - GUS_MIN(from, LINK_LEN);
    const u16 n = tx_read(t, pos, (u8 *)s, sizeof s);
    u16 i, k;
    int count = 0;

    (void)v;
    if (memchr(s, '[', n) == NULL)
        return 0;               /* as in most lines */
    for (i = 0; i + 4 < n && pos + i < to && count < max; i++) {
        if (s[i] != '[' || s[i + 1] != '[')
            continue;
        for (k = (u16)(i + 2); k < n && s[k] != '[' && s[k] != ']' &&
             s[k] != '\n'; k++)
            ;
        if (k > i + 2 && k + 1 < n && s[k] == ']' && s[k + 1] == ']') {
            if (pos + k + 2 > from) {
                out[count].from = pos + i;
                out[count].to = pos + k + 2;
                out[count++].note = ED_MARK_LINK;
            }
            i = (u16)(k + 1);
        }
    }
    return count;
}

/* ================= opening ================= */

/* 1 if a session may have ended with changes that are only in the journal:
 * it is newer than the note and nobody has it open. On DOS the lock of that
 * session is still there. */
static int may_recover(const char *path)
{
    char journal[GUS_PATH_MAX];
    DocLockInfo lock;
    OsStat a, b;
    int rc;

    if (os_path_sidecar(journal, sizeof journal, path, 'j') != GE_OK ||
        os_stat(journal, &b) != GE_OK || os_stat(path, &a) != GE_OK ||
        b.mtime <= a.mtime + 1)
        return 0;
    rc = doc_lock_query(path, &lock);
    return rc == GE_NOTFOUND || (rc == GE_OK && lock.stale);
}

/* Closes the note without a question; with keep the document service may go
 * on with its file. */
static void close_note(Notes *n, int keep)
{
    if (n->doc == NULL)
        return;
    nt_out_close(n);
    ed_free(n->v);
    if (keep && n->write)
        nt_keep(n, n->doc);
    else
        doc_close(n->doc);
    gss_free(n->own);
    n->v = NULL;
    n->doc = NULL;
    n->tx = NULL;
    n->own = NULL;
    n->id = NT_NONE;
    n->back[0] = 0;
    n->write = n->typed = n->pause = 0;
    n->save.on = 0;
    n->save.err = GE_OK;
}

/* What the user should know about how the note was opened. */
static void tell(Notes *n, const DocOpenInfo *info)
{
    char title[NT_TITLE];

    nt_str(&n->book, n->id, NT_S_TITLE, title, sizeof title);
    tui_update();
    if (info->locked_by_other && info->lock.mine)
        tui_msgboxf(tui_str(STR_NT_TITLE), TUI_MB_OK, tui_str(STR_NT_MINE),
                    title);
    else if (info->locked_by_other)
        tui_msgboxf(tui_str(STR_NT_TITLE), TUI_MB_OK, tui_str(STR_NT_LOCKED),
                    title, info->lock.user, info->lock.host);
    else if (info->read_only)
        tui_status_msg(tui_str(STR_NT_READONLY));
    if (!app_doc_completed(title, info) && info->recovered)
        tui_msgboxf(tui_str(STR_WR_RECOVER_TITLE), TUI_MB_OK,
                    tui_str(STR_NT_RECOVERED), title,
                    (unsigned long)info->recovered_ops);
    if (info->journal_dropped)
        tui_msgboxf(tui_str(STR_WR_RECOVER_TITLE), TUI_MB_OK,
                    tui_str(STR_WR_DROPPED), title);
}

static int make_view(Notes *n)
{
    char me[TXC_AUTHOR_MAX + 1];
    EdHooks hooks;
    int x, y, w, h, rc;

    n->tx = (TxDoc *)doc_model(n->doc);
    if (tx_prop_get(n->tx, "style") != NULL) {
        rc = gss_new(&n->own);
        /* A missing or damaged sheet leaves the defaults. */
        if (rc != GE_OK ||
            gss_load_for(n->own, n->tx, doc_path(n->doc)) == GE_NOMEM)
            return GE_NOMEM;
    }
    rc = ed_new(&n->v, n->doc, n->own != NULL ? n->own : n->sheet);
    if (rc != GE_OK)
        return rc;
    memset(&hooks, 0, sizeof hooks);
    hooks.ctx = n;
    hooks.changed = changed;
    hooks.marks = nt_link_marks;
    ed_set_hooks(n->v, &hooks);
    if (n->suggest) {
        wr_me(me, sizeof me);
        ed_set_suggest(n->v, me);
    }
    nt_text_rect(n, &x, &y, &w, &h);
    return ed_place(n->v, n->win, x, y, w, h);
}

/* Opens the note at path, which may be waiting for its file. */
static int open_note(Notes *n, const char *path, int write, DocOpenInfo *info)
{
    int rc;

    memset(info, 0, sizeof *info);
    n->doc = nt_keep_take(n, path, &n->save);
    if (n->doc != NULL)
        return GE_OK;
    rc = nt_doc_open(&n->doc, path, write ? 0 : DOC_READONLY, info);
    if (rc == GE_NOMEM && n->nkept > 0) {
        nt_keep_end(n);
        rc = nt_doc_open(&n->doc, path, write ? 0 : DOC_READONLY, info);
    }
    return rc;
}

int nt_show(Notes *n, int write)
{
    static DocOpenInfo info;
    char path[GUS_PATH_MAX];
    u32 pos = 0;
    MemH line = 0;
    int rc, again = n->doc != NULL && n->id == n->sel;

    n->behind = 0;
    if (again && (n->write || !write))
        return 1;
    if (again) {
        pos = ed_pos(n->v);
        line = n->line;         /* what is collapsed stays so */
        n->line = 0;
    } else if (!nt_leave(n))
        return 0;
    close_note(n, 0);
    n->line = line;
    nt_damage_note(n);
    if (n->sel == NT_NONE)
        return 0;
    rc = nt_path(&n->book, n->sel, path, sizeof path);
    if (rc == GE_OK) {
        if (!write)
            write = may_recover(path);
        rc = open_note(n, path, write, &info);
    }
    if (rc != GE_OK) {
        n->doc = NULL;
        n->bad = n->sel;
        tui_status_msgf(tui_str(STR_NT_CANNOT_SHOW), nt_reason(rc));
        if (rc == GE_NOTFOUND)
            nt_book_refresh(&n->book, 1);
        return 0;
    }
    n->id = n->sel;
    n->write = (u8)!info.read_only;
    rc = make_view(n);
    if (rc != GE_OK) {
        close_note(n, 0);
        n->bad = n->sel;
        tui_status_msgf(tui_str(STR_NT_CANNOT_SHOW), nt_reason(rc));
        return 0;
    }
    if (pos > 0)
        ed_goto(n->v, GUS_MIN(pos, tx_len(n->tx->text) - 1));
    n->due = 1;
    n->back_due = (u8)!again;
    n->check = 1;
    n->check_at = 0;
    n->ahead = (u8)(!write && !os_names_83());
    n->tick_at = tui_clock();
    if (n->outline && nt_out_open(n) != GE_OK) {
        n->outline = 0;
        if (n->focus == NT_OUTLINE)
            nt_focus(n, NT_LIST);
    }
    if (write)
        tell(n, &info);
    return 1;
}

int nt_need_write(Notes *n)
{
    if (n->sel == NT_NONE) {
        tui_status_msg(tui_str(STR_NT_NO_NOTE));
        return 0;
    }
    if (!nt_show(n, 1))
        return 0;
    if (!n->write)
        tui_status_msg(tui_str(STR_NT_READONLY));
    return n->write;
}

/* ================= saving and leaving ================= */

int nt_save(Notes *n)
{
    char title[NT_TITLE], name[OS_NAME_MAX];
    int rc, known;
    u16 id;

    /* The sign of an earlier save that has just ended. */
    if (n->doc != NULL && n->write)
        nt_save_watch(n, n->doc, &n->save);
    if (n->doc == NULL || !n->write || !doc_modified(n->doc))
        return GE_OK;
    known = nt_book_known(&n->book);
    rc = doc_save_begin(n->doc);
    if (rc != GE_OK) {
        nt_str(&n->book, n->id, NT_S_TITLE, title, sizeof title);
        nt_error(STR_WR_CANNOT_SAVE, title, rc);
        return rc;
    }
    gus_strlcpy(name, os_path_base(doc_path(n->doc)), sizeof name);
    n->save.on = (u8)doc_saving(n->doc);
    id = n->save.on ? nt_pending(&n->book, name, n->tx)
                    : nt_reread(&n->book, name);
    if (known)
        nt_book_know(&n->book);
    if (id != NT_NONE)
        n->id = id;
    n->due = n->back_due = 1;
    nt_list_changed(n);
    return GE_OK;
}

/* Saves the note and closes it. 0: the user wants to stay. If more is not
 * NULL a note that was saved stays open and *more is set. */
static int leave(Notes *n, int *more)
{
    char title[NT_TITLE];

    if (n->doc == NULL)
        return 1;
    if (nt_save(n) != GE_OK) {
        nt_str(&n->book, n->id, NT_S_TITLE, title, sizeof title);
        /* Closed as it is, its journal keeps the changes. */
        if (tui_msgboxf(tui_str(STR_NT_TITLE), TUI_MB_YESNO,
                        tui_str(STR_NT_LEAVE), title) != IDYES) {
            nt_go(n, nt_row_of(&n->book, n->id));
            n->behind = 0;
            return 0;
        }
        close_note(n, 0);
        return 1;
    }
    if (more == NULL) {
        nt_str(&n->book, n->id, NT_S_TITLE, title, sizeof title);
        if (!app_doc_leave(n->doc, title))
            return 0;
    }
    if (more != NULL)
        *more = 1;
    else
        close_note(n, 1);
    return 1;
}

int nt_leave(Notes *n)
{
    return leave(n, NULL);
}

void nt_catch_up(Notes *n)
{
    int more = 0;

    /* A changed note is saved in a slice of its own: that waits for the disk,
     * and what was typed meanwhile comes first. */
    if (n->doc != NULL && n->id != n->sel && n->write && doc_modified(n->doc)) {
        n->behind = 0;          /* idle work goes on behind a question */
        if (!leave(n, &more))
            return;
        n->behind = 1;
        if (more)
            return;
    }
    nt_show(n, 0);
}

/* ================= idle work ================= */

int nt_note_idle(Notes *n)
{
    u32 now;
    int rc;

    const int back = tui_background();

    if (back && n->nkept > 0 && nt_keep_idle(n))
        return 1;
    if (n->doc == NULL)
        return 0;
    (void)ed_idle(n->v);
    now = tui_clock();
    if (back && n->write && now - n->tick_at >= TICK_MS) {
        n->tick_at = now;
        doc_tick(n->doc, now);
    }
    if (back && n->write) {
        rc = doc_idle(n->doc);
        if (n->save.on != doc_saving(n->doc) ||
            n->save.err != doc_save_error(n->doc))
            nt_save_watch(n, n->doc, &n->save);
        if (rc)
            return 1;
    }
    if (n->typed) {
        n->typed = 0;
        n->link_at = ed_pos(n->v);
        n->back_due |= 2;
        return 0;
    }
    if (n->pause) {
        if (!tui_quiet())
            return 0;
        n->pause = 0;
    }
    if (n->back_due && !nt_book_loading(&n->book)) {
        nt_find_back(n);
        return 1;
    }
#ifdef GUS_FULL
    if (n->check && back && nt_check_slice(n))
        return 1;
#endif
    if (n->due && tui_win_active() == n->win) {
        n->due = 0;
        show_status(n);
    }
    return 0;
}
