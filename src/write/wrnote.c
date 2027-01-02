/* wrnote.c -- comments (WR-13): their marks, what the status line shows of
 * them, and the dialogs. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define TEXT_MAX 240            /* characters the dialog takes */

/* ================= marks ================= */

/* Marks a range as commented where none of the n marks is: these stay
 * ascending and apart. Returns their new number. */
static int add_mark(EdMark *m, int n, int max, u32 from, u32 to)
{
    int i = 0;
    u32 stop;

    for (; from < to; from = m[i].to) {
        while (i < n && m[i].to <= from)
            i++;
        stop = i < n ? GUS_MIN(to, m[i].from) : to;
        if (stop <= from)
            continue;
        if (i > 0 && m[i - 1].note && m[i - 1].to == from) {
            m[--i].to = stop;
        } else if (n == max) {
            return n;
        } else {
            memmove(m + i + 1, m + i, (u16)((n++ - i) * sizeof *m));
            m[i].from = from;
            m[i].to = stop;
            m[i].note = 1;
        }
        if (i + 1 < n && m[i + 1].note && m[i + 1].from == stop) {
            m[i].to = m[i + 1].to;
            memmove(m + i + 1, m + i + 2, (u16)((--n - i - 1) * sizeof *m));
        }
    }
    return n;
}

static int with_notes(void *ctx, EdView *v, u32 from, u32 to, EdMark *out,
                      int max)
{
    const TxDoc *tx = ((WrWin *)ctx)->d->tx;
    int n = wr_spell_marks(ctx, v, from, to, out, max), i = 0;
    u32 a, b;

    while (tx_cmt_near(tx, from, to, &i, &a, &b) >= 0)
        n = add_mark(out, n, max, GUS_MAX(a, from), GUS_MIN(b, to));
    return n;
}

/* On the keystroke path of every document: most have no comments. */
int wr_marks(void *ctx, EdView *v, u32 from, u32 to, EdMark *out, int max)
{
    if (tx_cmt_count(((WrWin *)ctx)->d->tx) == 0)
        return wr_spell_marks(ctx, v, from, to, out, max);
    return with_notes(ctx, v, from, to, out, max);
}

/* ================= the comment at the cursor ================= */

/* One line of a comment's text. */
static void one_line(char *buf, u16 size, const char *s)
{
    gus_strlcpy(buf, s, size);
    for (; *buf; buf++)
        if (*buf == '\n' || *buf == '\t')
            *buf = ' ';
}

int wr_note_show(WrWin *w)
{
    const TxDoc *tx = w->d->tx;
    char text[60], who[TXC_AUTHOR_MAX + 24], when[20], all[120];
    TxComment c;
    u32 pos = ed_pos(w->v), a, b, best = 0;
    int i = 0, k, at = -1, more = 0;

    if (pos == w->note_at)
        return 1;               /* it is shown, and may cover nothing new */
    k = ed_sug_here(w->v);
    if (k != 0 && tx_cmt_near(tx, pos, pos + 1, &i, &a, &b) < 0) {
        (void)tx_cmt_get(tx, tx_cmt_find(tx, (u16)k), &c);
        gus_strlcpy(who, c.author, sizeof who);
        /* In a comparison with a version: also when that was saved. */
        if (w->d->of != NULL && w->d->of_time == 0) {
            wr_when(when, sizeof when, c.time);
            gus_strlcat(who, ", ", sizeof who);
            gus_strlcat(who, when, sizeof who);
        }
        wr_sug_words(text, sizeof text, w->d->tx, &c);
        gus_fmt(all, sizeof all, tui_str(STR_WR_NOTE_SHOW), who, text);
        goto show;
    }
    i = 0;
    while ((k = tx_cmt_near(tx, pos, pos + 1, &i, &a, &b)) >= 0) {
        more++;
        if (at < 0 || b - a < best) {
            at = k;             /* the one with the shortest range */
            best = b - a;
        }
    }
    if (at < 0 || tx_cmt_get(tx, at, &c) != GE_OK) {
        w->note_at = 0xFFFFFFFFUL;
        return tui_status_note(NULL);
    }
    one_line(text, sizeof text, c.text);
    a = c.id;
    for (i = 0; tx_cmt_get(tx, i, &c) == GE_OK; i++)
        more += c.parent == (u16)a;
    (void)tx_cmt_get(tx, at, &c);
    if (more > 1)
        gus_fmt(all, sizeof all, tui_str(STR_WR_NOTE_SHOW_N), c.author, text,
                        more - 1);
    else
        gus_fmt(all, sizeof all, tui_str(STR_WR_NOTE_SHOW), c.author, text);
show:
    if (!tui_status_note(all))
        return 0;
    w->note_at = pos;
    return 1;
}

/* ================= changing ================= */

/* Shows the marks as they are now. */
static void marks_changed(const WrDoc *d)
{
    WrWin *w;

    for (w = wr_wins; w != NULL; w = w->next) {
        if (w->d != d)
            continue;
        ed_marks_changed(w->v, 0, tx_len(d->tx->text));
        w->note_at = 0xFFFFFFFFUL;
        w->due = 1;
    }
}

/* Puts comment c in its place; text NULL removes it. */
static int apply(WrDoc *d, const TxComment *c, int *join)
{
    u8 *op = (u8 *)mem_palloc(TXC_TEXT_MAX + 100);
    int rc = GE_NOMEM;

    if (op != NULL)
        rc = wr_apply(d, op, tx_op_cmt(op, TXC_TEXT_MAX + 100, c), join);
    mem_pfree(op);
    return rc;
}

/* The end of a change, which is one undo step. */
static int done(WrDoc *d, int rc)
{
    doc_undo_break(d->doc);
    marks_changed(d);
    if (rc != GE_OK)
        tui_error(tui_str(STR_WR_CANNOT_NOTE), rc);
    return rc;
}

/* Asks for a text; 0: there is none. */
static int ask(u16 title, char *buf)
{
    return tui_prompt(tui_str(title), tui_str(STR_WR_NOTE_TEXT), buf,
                      TEXT_MAX) == IDOK && buf[0] != 0;
}

/* Adds a comment of this user. */
static int add(WrDoc *d, u16 parent, u32 from, u32 to, const char *text)
{
    char me[TXC_AUTHOR_MAX + 1];
    TxComment c;
    int join = 0;

    wr_me(me, sizeof me);
    memset(&c, 0, sizeof c);
    c.id = tx_cmt_count(d->tx) < TXC_MAX ? tx_cmt_new_id(d->tx) : 0;
    c.parent = parent;
    c.time = os_time();
    c.from = from;
    c.to = to;
    c.author = me;
    c.text = text;
    return done(d, c.id != 0 ? apply(d, &c, &join)
                   : tx_cmt_count(d->tx) < TXC_MAX ? GE_NOIDS : GE_TOOBIG);
}

static int in_word(const TxStore *t, u32 pos)
{
    u8 c = tx_char(t, pos);

    return c >= 0x80 || gus_isalnum(c);
}

/* A comment on the selection, or on the word at the cursor. */
static int add_here(WrWin *w, const char *text)
{
    const TxStore *t = w->d->tx->text;
    char buf[TEXT_MAX];
    u32 from, to;

    if (!wr_can_edit(w))
        return GE_PERM;
    if (!ed_get_selection(w->v, &from, &to)) {
        from = to = ed_pos(w->v);
        while (from > 0 && in_word(t, from - 1))
            from--;
        while (in_word(t, to))
            to++;
    }
    if (text == NULL) {
        buf[0] = 0;
        if (!ask(STR_WR_NOTE, buf))
            return GE_CANCEL;
        text = buf;
    }
    return add(w->d, 0, from, to, text);
}

/* ================= the list ================= */

typedef struct NoteRow {        /* in the order they are shown */
    u32 from;
    u16 top;                    /* the comment that a reply answers, */
    u16 id;                     /* or both the same */
} NoteRow;

typedef struct Notes {
    WrWin *w;
    NoteRow *row;
    u16 n;
} Notes;

static int by_place(const void *x, const void *y)
{
    const NoteRow *a = (const NoteRow *)x, *b = (const NoteRow *)y;

    if (a->from != b->from)
        return a->from < b->from ? -1 : 1;
    if (a->top != b->top)
        return a->top < b->top ? -1 : 1;
    if (a->id == b->id)
        return 0;
    if (a->id == a->top || b->id == b->top)
        return a->id == a->top ? -1 : 1;
    return a->id < b->id ? -1 : 1;
}

/* A void suggestion is not shown. */
static int is_shown(const TxComment *c)
{
    return !(c->flags & TXC_SUG) || c->from != c->to;
}

static int any_shown(const TxDoc *tx)
{
    TxComment c;
    int i;

    for (i = 0; tx_cmt_get(tx, i, &c) == GE_OK; i++)
        if (is_shown(&c))
            return 1;
    return 0;
}

/* Where the thread of c begins: a comment on the second half of a
 * replacement belongs to the first. */
static u16 top_of(const TxDoc *tx, const TxComment *c)
{
    u16 top = c->id, up = c->parent;
    TxComment p;
    int i, depth;

    for (depth = 0; depth < 4 && up != 0; depth++) {
        i = tx_cmt_find(tx, up);
        if (i < 0 || tx_cmt_get(tx, i, &p) != GE_OK || !is_shown(&p))
            break;
        top = p.id;
        up = p.parent;
    }
    return top;
}

/* A reply has no place of its own in the text: that of what it answers. */
static u32 place_of(const TxDoc *tx, u16 top)
{
    TxComment c;

    return tx_cmt_get(tx, tx_cmt_find(tx, top), &c) == GE_OK ? c.from : 0;
}

static int fill(Notes *l)
{
    NoteRow *r;
    const TxDoc *tx = l->w->d->tx;
    TxComment c;
    int i, n = tx_cmt_count(tx);

    mem_pfree(l->row);
    l->n = 0;
    l->row = (NoteRow *)mem_palloc((u16)((n + 1) * sizeof *l->row));
    if (l->row == NULL)
        return GE_NOMEM;
    for (i = 0; i < n && tx_cmt_get(tx, i, &c) == GE_OK; i++) {
        if (!is_shown(&c))
            continue;
        r = &l->row[l->n++];
        r->id = c.id;
        r->top = top_of(tx, &c);
        r->from = r->top == r->id ? c.from : place_of(tx, r->top);
    }
    gus_sort(l->row, l->n, sizeof *l->row, by_place);
    return GE_OK;
}

void wr_when(char *buf, u16 size, u32 time)
{
    char day[12], hm[8];
    GusDate t;

    gus_date_from_time(time + (u32)os_tz_offset(time), &t);
    gus_fmt_date(day, &t);
    gus_fmt_hm(hm, &t);
    gus_fmt(buf, size, "%s %s", day, hm);
}

static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    const Notes *l = (const Notes *)ctx;
    const TxDoc *tx = l->w->d->tx;
    char when[20], text[80], who[12];
    TxComment c;

    buf[0] = 0;
    if (row >= l->n ||
        tx_cmt_get(tx, tx_cmt_find(tx, l->row[row].id), &c) != GE_OK)
        return;
    wr_when(when, sizeof when, c.time);
    wr_initials(who, sizeof who, c.author);
    if (c.flags & TXC_SUG)
        wr_sug_words(text, sizeof text, l->w->d->tx, &c);
    else
        one_line(text, sizeof text, c.text);
    gus_fmt(buf, size, tui_str(STR_WR_NOTE_ROW),
            c.id != l->row[row].top ? "   " : c.flags & TXC_DONE ?
            tui_str(STR_WR_NOTE_DONE) : "", who, when, text);
}

/* Removes a comment and what answers it. */
static int remove_note(WrDoc *d, u16 id)
{
    TxComment c;
    int i, join = 0, rc;

    c.id = id;
    c.text = NULL;
    rc = apply(d, &c, &join);
    for (i = 0; rc == GE_OK && tx_cmt_get(d->tx, i, &c) == GE_OK; ) {
        if (c.parent != id) {
            i++;
            continue;
        }
        c.text = NULL;
        rc = apply(d, &c, &join);
    }
    return done(d, rc);
}

/* Lets the user write a comment anew. */
static int edit_note(WrDoc *d, u16 id)
{
    char buf[TEXT_MAX];
    TxComment c;
    int join = 0;

    if (tx_cmt_get(d->tx, tx_cmt_find(d->tx, id), &c) != GE_OK)
        return GE_NOTFOUND;
    one_line(buf, sizeof buf, c.text);
    if (!ask(STR_WR_NOTE_EDIT, buf))
        return GE_CANCEL;
    (void)tx_cmt_get(d->tx, tx_cmt_find(d->tx, id), &c);
    c.time = os_time();
    c.text = buf;
    return done(d, apply(d, &c, &join));
}

static int toggle_done(WrDoc *d, u16 id)
{
    char *text;
    TxComment c;
    int join = 0, rc;

    if (tx_cmt_get(d->tx, tx_cmt_find(d->tx, id), &c) != GE_OK)
        return GE_NOTFOUND;
    text = (char *)mem_palloc((u16)(strlen(c.text) + 1));
    if (text == NULL)
        return done(d, GE_NOMEM);
    strcpy(text, c.text);
    c.text = text;
    c.flags ^= TXC_DONE;
    rc = done(d, apply(d, &c, &join));
    mem_pfree(text);
    return rc;
}

/* A button for the comment of row r. */
static int act(Notes *l, int id, const NoteRow *r)
{
    char buf[TEXT_MAX];
    WrDoc *d = l->w->d;
    TxComment c;
    int i, rc;

    i = tx_cmt_find(d->tx, r->id);
    if (i < 0 || tx_cmt_get(d->tx, i, &c) != GE_OK)
        return GE_NOTFOUND;
    if (!(c.flags & TXC_SUG) != (id != ID_WR_N_ACCEPT &&
                                 id != ID_WR_N_REJECT) &&
        id != ID_WR_N_REPLY) {
        tui_msgbox(tui_str(STR_WR_NOTE), tui_str(c.flags & TXC_SUG ?
                   STR_WR_SUG_ONLY : STR_WR_NOTE_ONLY), TUI_MB_OK);
        return GE_CANCEL;
    }
    switch (id) {
    case ID_WR_N_ACCEPT:
    case ID_WR_N_REJECT:
        rc = ed_settle(l->w->v, r->id, id == ID_WR_N_ACCEPT);
        return done(d, rc);
    case ID_WR_N_REPLY:
        buf[0] = 0;
        return ask(STR_WR_NOTE_REPLY, buf) ? add(d, r->top, 0, 0, buf)
                                           : GE_CANCEL;
    case ID_WR_N_EDIT:
        return edit_note(d, r->id);
    case ID_WR_N_DONE:
        return toggle_done(d, r->top);
    case ID_WR_N_DELETE:
        if (tui_msgbox(tui_str(STR_WR_NOTE), tui_str(STR_WR_NOTE_ASK),
                       TUI_MB_YESNO) != IDYES)
            return GE_CANCEL;
        return remove_note(d, r->id);
    }
    return GE_UNSUPPORTED;
}

static int list_proc(TuiDlg *dlg, int msg, int id, void *ctx)
{
    Notes *l = (Notes *)ctx;
    NoteRow r;
    u16 sel;

    if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(dlg, IDOK);
    if (msg != TUI_DM_BUTTON || id == IDOK || id == IDCANCEL)
        return 0;
    sel = tui_dlg_get_sel(dlg, ID_WR_N_LIST);
    if (sel < l->n && wr_can_edit(l->w)) {
        r = l->row[sel];
        if (act(l, id, &r) == GE_OK) {
            if (fill(l) != GE_OK || l->n == 0)
                tui_dlg_end(dlg, IDCANCEL);
            /* The same comment, wherever it is now. */
            for (sel = 0; sel + 1 < l->n && l->row[sel].id != r.id; sel++)
                ;
            tui_dlg_list(dlg, ID_WR_N_LIST, l->n, row_text, l);
            tui_dlg_set_sel(dlg, ID_WR_N_LIST, sel);
        }
    }
    return 1;
}

static int list_notes(WrWin *w)
{
    Notes l;
    TuiDlg *dlg;
    const char *topic;
    u32 pos = ed_pos(w->v);
    u16 i;
    int id;

    memset(&l, 0, sizeof l);
    l.w = w;
    if (!any_shown(w->d->tx)) {
        tui_status_msg(tui_str(STR_ED_NO_REVIEW));
        return GE_NOTFOUND;
    }
    dlg = tui_dlg_create(DLG_WR_NOTES, list_proc, &l);
    if (dlg == NULL || fill(&l) != GE_OK) {
        if (dlg != NULL)
            tui_dlg_free(dlg);
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return GE_NOMEM;
    }
    tui_dlg_list(dlg, ID_WR_N_LIST, l.n, row_text, &l);
    /* The one at the cursor, or the first behind it. */
    for (i = 0; i + 1 < l.n && l.row[i + 1].from <= pos; i++)
        ;
    while (i > 0 && l.row[i].top != l.row[i].id)
        i--;
    tui_dlg_set_sel(dlg, ID_WR_N_LIST, i);
    topic = tui_help_context("write.comments");
    id = tui_dlg_run(dlg);
    tui_help_context(topic);
    i = tui_dlg_get_sel(dlg, ID_WR_N_LIST);
    tui_dlg_free(dlg);
    if (id == IDOK && i < l.n)
        ed_goto(w->v, l.row[i].from);
    mem_pfree(l.row);
    return GE_OK;
}

int wr_note_command(WrWin *w, u16 cmd, const TuiArg *arg)
{
    switch (cmd) {
    case CMD_NOTE_ADD:
        return add_here(w, arg->str);
    case CMD_NOTE_NEXT:
        return ed_review_step(w->v, 0);
    case CMD_NOTE_PREV:
        return ed_review_step(w->v, 1);
    case CMD_NOTE_LIST:
        return list_notes(w);
    }
    return GE_UNSUPPORTED;
}
