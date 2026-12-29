/* edrev.c -- going through comments and suggestions, and settling
 * suggestions (WR-13, WR-14): the commands Write and Notes share. */
#include "ed_int.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

#define NAMES 32                /* authors to choose from */

/* ================= from one to the next ================= */

/* Finds where runs of changed characters begin that no record is about, as a
 * comparison with very many has them: the first place behind pos, or the last
 * before it. */
static int next_run(const TxStore *t, u32 pos, int back, u32 *at)
{
    u32 i, end = back ? pos : tx_len(t);
    u16 k, attr;
    int in = 0, now, found = 0;

    for (i = back ? 0 : pos; i < end; i += k) {
        k = tx_run(t, i, NULL, 0x7FFF, &attr);
        if (k == 1 && tx_char(t, i) == '\n')
            continue;           /* a change can go on in the next one */
        now = (attr & TXA_SUG) != 0;
        if (now && !in && (back || i > pos)) {
            *at = i;
            found = 1;
            if (!back)
                break;
        }
        in = now;
    }
    return found;
}

static int next_one(const TxDoc *tx, u32 pos, int back, u32 *at)
{
    u32 a;
    int found = tx_cmt_next(tx, pos, back, at);

    if (tx_cmt_count(tx) >= TXC_MAX || tx_sug_count(tx) == 0)
        if (next_run(tx->text, pos, back, &a) &&
            (!found || (back ? a > *at : a < *at))) {
            *at = a;
            found = 1;
        }
    return found;
}

int ed_review_step(EdView *v, int back)
{
    const TxDoc *tx = v->tx;
    u32 pos = v->cur, at;
    int i;

    /* Once around, if there is no more in this direction. */
    for (i = 0; i < 2; i++) {
        if (next_one(tx, pos, back, &at)) {
            ed_goto(v, at);
            return GE_OK;
        }
        pos = back ? tx_len(tx->text) : 0;
        /* One at the very beginning is not behind 0. */
        if (!back && ((tx_attr(tx->text, 0) & TXA_SUG) != 0 ||
                      tx_cmt_next(tx, 1, 1, &at))) {
            ed_goto(v, 0);
            return GE_OK;
        }
    }
    tui_status_msg(tui_str(STR_ED_NO_REVIEW));
    return GE_NOTFOUND;
}

/* ================= settling ================= */

/* Whether suggestion c is one of those meant. */
static int meant(const EdView *v, const TxComment *c, const char *author,
                 int selected)
{
    u32 from, to;

    if (!(c->flags & TXC_SUG) || c->from == c->to ||
        (author != NULL && strcmp(author, c->author) != 0))
        return 0;
    return !selected || (ed_get_selection(v, &from, &to) && c->from < to &&
                         c->to > from);
}

/* Settles what gustext can do many at a time. */
static int settle_quick(EdView *v, const char *author, int selected,
                        int accept, int (*fn)(u16 permille), u16 *count)
{
    const int all = tx_cmt_count(v->tx);
    TxSugSel sel;
    TxSug s;
    u32 pos = 0;
    u16 n;
    int rc;

    sel.author = author;
    for (;;) {
        sel.from = 0;
        sel.to = tx_len(v->t);
        if (selected && !ed_get_selection(v, &sel.from, &sel.to))
            return GE_OK;
        v->joined = (u8)(*count > 0 || v->join_next);
        v->join_next = 0;
        ed_sug_begin(v, &s);
        rc = tx_sug_settle_some(&s, &sel, accept, &pos, &n);
        *count = (u16)(*count + n);
        if (rc != GE_OK)
            return rc == GE_NOTFOUND ? GE_OK : rc;
        if (fn != NULL) {
            rc = fn((u16)((u32)(all - tx_cmt_count(v->tx)) * 1000 / all));
            if (rc != GE_OK)
                return rc;
        }
    }
}

/* What is left goes from the newest to the oldest, so that a format that was
 * changed twice gets back what it was. */
int ed_settle_all(EdView *v, const char *author, int selected, int accept,
                  int (*fn)(u16 permille), u16 *count)
{
    TxComment c;
    const int all = tx_cmt_count(v->tx);
    int i, rc;
    u16 id = 0xFFFF;

    *count = 0;
    if (!ed_can_edit(v))
        return GE_PERM;
    v->hold = 1;
    rc = settle_quick(v, author, selected, accept, fn, count);
    v->burst = BU_NONE;
    for (i = tx_cmt_count(v->tx) - 1; i >= 0 && rc == GE_OK; i--) {
        /* What went with the last one is gone, too. */
        i = GUS_MIN(i, tx_cmt_count(v->tx) - 1);
        while (i >= 0 && tx_cmt_get(v->tx, i, &c) == GE_OK && c.id >= id)
            i--;
        if (i < 0)
            break;
        id = c.id;
        if (!meant(v, &c, author, selected))
            continue;
        if (*count > 0)
            ed_join_next(v);
        rc = ed_settle(v, id, accept);
        if (rc == GE_OK)
            ++*count;
        if (rc == GE_OK && fn != NULL)
            rc = fn((u16)((u32)(all - i) * 1000 / all));
    }
    v->hold = 0;
    if (v->stale)
        ed_inval_rows(v, 0, v->h);
    v->join_next = 0;
    doc_undo_break(v->doc);
    ed_reveal(v);
    return rc;
}

static int tell(int rc)
{
    if (rc != GE_OK && rc != GE_CANCEL && rc != GE_PERM)
        tui_status_msg(tui_str(rc == GE_NOMEM ? STR_ED_NOMEM
                                              : STR_ED_FAILED));
    return rc;
}

static int settle_many(EdView *v, const char *author, int selected,
                       int accept)
{
    u16 n;
    int rc;

    tui_progress_begin(tui_str(STR_ED_REVIEW),
                       tui_str(accept ? STR_ED_ACCEPTING : STR_ED_REJECTING));
    rc = ed_settle_all(v, author, selected, accept, tui_progress_update, &n);
    tui_progress_end();
    if (rc == GE_OK && n == 0) {
        tui_status_msg(tui_str(STR_ED_NO_SUG));
        return GE_NOTFOUND;
    }
    if (rc == GE_OK || rc == GE_CANCEL)
        tui_status_msgf(tui_str(accept ? STR_ED_ACCEPTED : STR_ED_REJECTED),
                        (unsigned)n);
    return tell(rc);
}

/* The suggestion at the cursor, or right in front of it: that with the
 * shortest range. 0: none. */
u16 ed_sug_here(EdView *v)
{
    TxComment c;
    u32 a, b, best = 0, pos = v->cur;
    int i, k, at = -1;

    for (;;) {
        i = 0;
        while ((k = tx_sug_near(v->tx, pos, pos + 1, &i, &a, &b)) >= 0)
            if (at < 0 || b - a < best) {
                at = k;
                best = b - a;
            }
        if (at >= 0 || pos == 0 || pos != v->cur)
            break;
        pos--;
    }
    return (u16)(at >= 0 && tx_cmt_get(v->tx, at, &c) == GE_OK ? c.id : 0);
}

/* Those that the selection touches, or the one at the cursor. */
static int settle_here(EdView *v, int accept)
{
    u32 a, b;
    u16 id;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (ed_get_selection(v, &a, &b))
        return settle_many(v, NULL, 1, accept);
    id = ed_sug_here(v);
    if (id == 0) {
        tui_status_msg(tui_str(STR_ED_NO_SUG));
        return GE_NOTFOUND;
    }
    a = ed_settle(v, id, accept) == GE_OK;
    doc_undo_break(v->doc);
    return tell(a ? GE_OK : GE_NOMEM);
}

/* ================= whose ================= */

typedef struct Names {
    const TxDoc *tx;
    u16 n;
    u16 id[NAMES];              /* a suggestion of each */
} Names;

static const char *name_of(const Names *l, u16 i)
{
    TxComment c;

    return tx_cmt_get(l->tx, tx_cmt_find(l->tx, l->id[i]), &c) == GE_OK
        ? c.author : "";
}

static void collect(Names *l, const TxDoc *tx)
{
    char who[TXC_AUTHOR_MAX + 1];
    TxComment c;
    int i;
    u16 k;

    l->tx = tx;
    l->n = 0;
    for (i = 0; l->n < NAMES && tx_cmt_get(tx, i, &c) == GE_OK; i++) {
        if (!(c.flags & TXC_SUG) || c.from == c.to)
            continue;
        gus_strlcpy(who, c.author, sizeof who);
        for (k = 0; k < l->n && strcmp(name_of(l, k), who) != 0; k++)
            ;
        if (k == l->n)
            l->id[l->n++] = c.id;
    }
}

static void name_row(void *ctx, u16 row, char *buf, u16 size)
{
    gus_strlcpy(buf, row == 0 ? tui_str(STR_ED_EVERYONE)
                              : name_of((const Names *)ctx, (u16)(row - 1)),
                size);
}

/* Asks whose suggestions are meant. 0: none. */
static int ask_whose(EdView *v, int accept, char *who, u16 size)
{
    static Names l;
    TuiDlg *d;
    u16 sel;
    int id;

    collect(&l, v->tx);
    if (l.n == 0) {
        tui_status_msg(tui_str(STR_ED_NO_SUG));
        return 0;
    }
    d = tui_dlg_create(DLG_ED_WHOSE, NULL, NULL);
    if (d == NULL) {
        tui_status_msg(tui_str(STR_ED_NOMEM));
        return 0;
    }
    tui_dlg_set_text(d, ID_ED_WHAT, tui_str(accept ? STR_ED_ACCEPT_ALL
                                                   : STR_ED_REJECT_ALL));
    tui_dlg_list(d, ID_ED_WHOSE, (u16)(l.n + 1), name_row, &l);
    id = tui_dlg_run(d);
    sel = tui_dlg_get_sel(d, ID_ED_WHOSE);
    tui_dlg_free(d);
    who[0] = 0;
    if (sel > 0)
        gus_strlcpy(who, name_of(&l, (u16)(sel - 1)), size);
    return id == IDOK;
}

/* The argument, for macros, is an author or "*" for everyone. */
static int settle_whose(EdView *v, const char *arg, int accept)
{
    char who[TXC_AUTHOR_MAX + 1];

    if (!ed_can_edit(v))
        return GE_PERM;
    if (arg != NULL)
        gus_strlcpy(who, strcmp(arg, "*") == 0 ? "" : arg, sizeof who);
    else if (!ask_whose(v, accept, who, sizeof who))
        return GE_CANCEL;
    return settle_many(v, who[0] ? who : NULL, 0, accept);
}

int ed_review(EdView *v, u16 cmd, const char *arg)
{
    switch (cmd) {
    case CMD_SUG_ACCEPT:
    case CMD_SUG_REJECT:
        return settle_here(v, cmd == CMD_SUG_ACCEPT);
    }
    return settle_whose(v, arg, cmd == CMD_SUG_ACCEPTALL);
}
