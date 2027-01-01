/* ntlink.c -- links between notes (NT-2): [[title]] in the text. */
#include "nt_int.h"
#include "gusres.h"
#include <string.h>

#define AROUND 200              /* characters looked at before the cursor */
#define PICKS 60                /* notes offered in a list */

/* ================= links in the text ================= */

int nt_link_at(const TxStore *t, u32 pos, char *title, u16 size)
{
    char buf[AROUND + 250];
    u32 from = tx_para_start(t, pos);
    u16 at, n, i, k;

    if (pos - from > AROUND)
        from = pos - AROUND;
    at = (u16)(pos - from);
    n = tx_read(t, from, (u8 *)buf, sizeof buf - 1);
    buf[n] = 0;
    for (i = 0; i + 4 < n && buf[i] != '\n'; i++) {
        if (buf[i] != '[' || buf[i + 1] != '[')
            continue;
        for (k = (u16)(i + 2); k < n && buf[k] != ']' && buf[k] != '[' &&
             buf[k] != '\n'; k++)
            ;
        if (k > i + 2 && k + 1 < n && buf[k] == ']' && buf[k + 1] == ']' &&
            at < k + 2) {
            while (buf[i + 2] == ' ')
                i++;
            while (buf[k - 1] == ' ' && k > i + 2)
                k--;
            buf[k] = 0;
            gus_strlcpy(title, buf + i + 2, size);
            return title[0] != 0;
        }
    }
    return 0;
}

/* ================= following ================= */

int nt_go_titled(Notes *n, const char *title)
{
    const int edit = n->focus == NT_EDIT;
    char path[GUS_PATH_MAX], name[OS_NAME_MAX];
    int rc, known;
    u16 id;

    nt_book_finish(&n->book);
    id = nt_id_titled(&n->book, title);
    if (id != NT_NONE) {
        nt_str(&n->book, id, NT_S_NAME, name, sizeof name);
        rc = nt_select(n, name);
        if (rc == GE_OK && nt_show(n, edit) && edit)
            nt_focus(n, NT_EDIT);
        return rc;
    }
    if (tui_msgboxf(tui_str(STR_NT_TITLE), TUI_MB_YESNO,
                    tui_str(STR_NT_ASK_MAKE), title) != IDYES ||
        !nt_leave(n))
        return GE_CANCEL;
    known = nt_book_known(&n->book);
    rc = nt_create(n->book.dir, title, NULL, NULL, path, sizeof path);
    if (rc != GE_OK) {
        nt_error(STR_NT_CANNOT_MAKE, title, rc);
        n->behind = 1;
        return rc;
    }
    nt_written(n, path, known);
    return nt_show_new(n, path);
}

#ifdef GUS_FULL
/* A link to something else than a note by its title, at the cursor or behind
 * it. 1: it was followed. */
static int follow_gus(Notes *n)
{
    const TxStore *t = n->tx->text;
    const u32 pos = ed_pos(n->v);
    u32 from = tx_para_start(t, pos);
    const u16 room = APP_LINK_MAX * 2;
    char *buf = (char *)mem_palloc(room), title[NT_TITLE];
    AppLink *l = (AppLink *)mem_palloc(sizeof *l);
    u16 k, len, start, other;
    int ok = 0;

    if (buf != NULL && l != NULL) {
        if (pos - from > APP_LINK_MAX)
            from = pos - APP_LINK_MAX;
        len = tx_read(t, from, (u8 *)buf,
                      (u16)GUS_MIN((u32)room, tx_para_end(t, pos) - from));
        k = app_link_find(buf, len, (u16)(pos - from), &start);
        /* One with a title may come first. */
        if (k > 0 && from + start > pos &&
            nt_link_at(t, pos, title, sizeof title) &&
            gus_strnicmp(title, "gus:", 4) != 0) {
            for (other = (u16)(pos - from); other < start &&
                 buf[other] != '['; other++)
                ;
            if (other < start)
                k = 0;
        }
        ok = k > 0 && app_link_parse(l, buf + start, k);
    }
    mem_pfree(buf);
    if (ok)
        (void)app_link_go(l, doc_path(n->doc));
    mem_pfree(l);
    return ok;
}
#endif

int nt_follow(Notes *n)
{
    char title[NT_TITLE];

    if (n->sel == NT_NONE || !nt_show(n, 0))
        return GE_NOTFOUND;
#ifdef GUS_FULL
    if (follow_gus(n))
        return GE_OK;
#endif
    if (!nt_link_at(n->tx->text, ed_pos(n->v), title, sizeof title)) {
        tui_status_msg(tui_str(STR_NT_NO_LINK));
        return GE_NOTFOUND;
    }
    return nt_go_titled(n, title);
}

/* ================= positions ================= */

static int is_heading(u16 attr)
{
    const u16 style = attr & TXP_STYLE;

    return style == TXS_TITLE || (style >= TXS_H1 && style <= TXS_H4);
}

int nt_go_pos(const char *pos)
{
    Notes *n = nt_now;
    char buf[APP_POS_MAX + 1];
    const TxStore *t;
    u32 at, end;
    u16 k;
    i32 no;

    if (n == NULL || n->doc == NULL)
        return GE_NOTFOUND;
    t = n->tx->text;
    if (gus_strnicmp(pos, "par ", 4) == 0 && gus_atoi(pos + 4, &no) > 0 &&
        no > 0) {
        ed_goto(n->v, tx_para_pos(t, (u32)no - 1));
        return GE_OK;
    }
    for (at = 0; at < tx_len(t); at = end + 1) {
        end = tx_para_end(t, at);
        if (!is_heading(tx_attr(t, end)))
            continue;
        k = tx_read(t, at, (u8 *)buf, (u16)GUS_MIN(end - at, APP_POS_MAX - 1));
        buf[k] = 0;
        if (gus_stricmp(buf, pos) == 0) {
            ed_goto(n->v, at);
            return GE_OK;
        }
    }
    return GE_NOTFOUND;
}

#ifdef GUS_FULL
int nt_copy_link(Notes *n)
{
    char title[NT_TITLE], path[GUS_PATH_MAX], pos[APP_POS_MAX];
    const TxStore *t;
    u32 at, end;
    u16 k;
    int rc = nt_path(&n->book, n->sel, path, sizeof path);

    if (rc != GE_OK || nt_str(&n->book, n->sel, NT_S_TITLE, title,
                              sizeof title) != GE_OK) {
        tui_status_msg(tui_str(STR_NT_NO_NOTE));
        return GE_NOTFOUND;
    }
    pos[0] = 0;
    if (n->focus == NT_EDIT && n->doc != NULL) {
        t = n->tx->text;
        for (at = tx_para_start(t, ed_pos(n->v)); at > 0;
             at = tx_para_start(t, at - 1)) {
            end = tx_para_end(t, at);
            if (end > at && is_heading(tx_attr(t, end))) {
                k = tx_read(t, at, (u8 *)pos,
                            (u16)GUS_MIN(end - at, APP_POS_MAX - 1));
                pos[k] = 0;
                break;
            }
        }
    }
    return app_link_copy(path, pos, pos[0] ? pos : title);
}
#endif

/* ================= links to this note ================= */

/* What was typed may have made a link of what is before or behind it. */
static void show_links(Notes *n)
{
    const TxStore *t = n->tx->text;
    const u32 at = GUS_MIN(n->link_at, tx_len(t) - 1);

    ed_marks_changed(n->v, tx_para_start(t, at), tx_para_end(t, at));
}

void nt_find_back(Notes *n)
{
    const u8 due = n->back_due;
    char title[NT_TITLE];
    u32 hash;
    u16 row, id;

    n->back_due = 0;
    if (due & 2)
        show_links(n);
    if (!(due & 1))
        return;
    nt_damage_foot(n);
    n->back[0] = 0;
    if (nt_str(&n->book, n->id, NT_S_TITLE, title, sizeof title) != GE_OK)
        return;
    hash = nt_hash(title);
    for (row = 0; (row = nt_linking(&n->book, hash, row, &id)) != NT_NONE;
         row++) {
        if (id == n->id ||
            nt_str(&n->book, id, NT_S_TITLE, title, sizeof title) != GE_OK)
            continue;
        if (n->back[0])
            gus_strlcat(n->back, ", ", sizeof n->back);
        if (gus_strlcat(n->back, title, sizeof n->back) >= sizeof n->back)
            break;
    }
}

int nt_backlinks(Notes *n)
{
    char (*title)[NT_TITLE], name[OS_NAME_MAX];
    const char *item[PICKS];
    u16 row, id, ids[PICKS];
    u32 hash;
    int count = 0, i, rc;

    nt_book_finish(&n->book);
    nt_list_changed(n);
    if (n->sel == NT_NONE)
        return GE_NOTFOUND;
    title = (char (*)[NT_TITLE])mem_palloc(PICKS * NT_TITLE);
    if (title == NULL)
        return GE_NOMEM;
    nt_str(&n->book, n->sel, NT_S_TITLE, title[0], NT_TITLE);
    hash = nt_hash(title[0]);
    for (row = 0; count < PICKS &&
         (row = nt_linking(&n->book, hash, row, &id)) != NT_NONE; row++) {
        if (id == n->sel || nt_str(&n->book, id, NT_S_TITLE, title[count],
                                   NT_TITLE) != GE_OK)
            continue;
        item[count] = title[count];
        ids[count++] = id;
    }
    i = -1;
    if (count == 0)
        tui_status_msg(tui_str(STR_NT_NO_BACK));
    else
        i = tui_pick(tui_str(STR_NT_BACK_TITLE), item, count, 0);
    mem_pfree(title);
    if (i < 0)
        return GE_CANCEL;
    rc = nt_str(&n->book, ids[i], NT_S_NAME, name, sizeof name);
    return rc == GE_OK ? nt_select(n, name) : rc;
}

/* ================= a title was changed ================= */

/* Replaces the text of all links to a title in a document. */
static int relink_doc(Doc *d, TxFind *f, const char *from, const char *to)
{
    const TxStore *t = ((const TxDoc *)doc_model(d))->text;
    char pattern[NT_TITLE + 4];
    const u16 len = (u16)strlen(to);
    u16 attr, join = 0;
    u8 op[NT_TITLE + 40];
    int rc;

    gus_fmt(pattern, sizeof pattern, "[[%s]]", from);
    rc = tx_find_init(f, pattern, TXF_NOCASE);
    if (rc != GE_OK)
        return rc;
    tx_find_start(f, 0);
    while ((rc = tx_find_next(f, t, 100000UL)) != GE_NOTFOUND) {
        if (rc == GE_BUSY)
            continue;
        attr = tx_attr(t, f->pos + 2);
        rc = doc_apply(d, op, tx_op_delete(op, sizeof op, f->pos + 2,
                                           f->len - 4), join);
        join = DOC_JOIN;
        if (rc == GE_OK)
            rc = doc_apply(d, op, tx_op_insert(op, sizeof op, f->pos + 2,
                                               (const u8 *)to, len, attr),
                           join);
        if (rc != GE_OK)
            return rc;
        tx_find_start(f, f->pos + 4 + len);
    }
    doc_undo_break(d);
    return GE_OK;
}

/* In a note that is not shown. */
static int relink_file(Notes *n, const char *name, const char *from,
                       const char *to)
{
    char path[GUS_PATH_MAX];
    DocOpenInfo info;
    Doc *d;
    int rc = os_path_join(path, sizeof path, n->book.dir, name);

    if (rc == GE_OK)
        rc = nt_doc_open(&d, path, 0, &info);
    if (rc != GE_OK)
        return rc;
    rc = info.read_only ? GE_LOCKED : relink_doc(d, &n->find, from, to);
    if (rc == GE_OK && doc_modified(d))
        rc = doc_save(d);
    if (rc != GE_OK && !info.read_only)
        doc_discard(d);
    else
        doc_close(d);
    return rc;
}

int nt_relink(Notes *n, const char *from, const char *to)
{
    char name[OS_NAME_MAX];
    const u32 hash = nt_hash(from);
    const int known = nt_book_known(&n->book);
    u16 *ids = (u16 *)mem_palloc(NT_MAX * sizeof(u16)), row, id;
    int count = 0, i, done = 0, rc;

    if (ids == NULL)
        return 0;
    nt_keep_end(n);             /* the locks are needed */
    /* Their order changes when they are written. */
    for (row = 0; (row = nt_linking(&n->book, hash, row, &id)) != NT_NONE;
         row++)
        ids[count++] = id;
    tui_progress_begin(tui_str(STR_NT_RENAME), tui_str(STR_NT_RELINKING));
    for (i = 0; i < count; i++) {
        if (tui_progress_update((u16)((u32)i * 1000 / (u16)count)) !=
            GE_OK)
            break;
        if (nt_str(&n->book, ids[i], NT_S_NAME, name, sizeof name) != GE_OK)
            continue;
        if (ids[i] == n->id && n->write) {
            rc = relink_doc(n->doc, &n->find, from, to);
            if (rc == GE_OK)
                rc = nt_save(n);
        } else {
            rc = relink_file(n, name, from, to);
            if (rc == GE_OK)
                nt_reread(&n->book, name);
        }
        done += rc == GE_OK;
    }
    tui_progress_end();
    if (known)
        nt_book_know(&n->book);
    mem_pfree(ids);
    nt_list_changed(n);
    n->back_due |= 1;
    if (done < count)
        tui_msgboxf(tui_str(STR_NT_RENAME), TUI_MB_OK,
                    tui_str(STR_NT_NOT_RELINKED), count - done);
    return done;
}
