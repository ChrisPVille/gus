/* wrfind.c -- find, replace and go to (WR-4). Searching runs in slices with
 * a progress box that Esc cancels. */
#include "wr_int.h"
#include "wrstruc.h"
#include "gusapp.h"
#include "gusres.h"
#include <string.h>

#define SLICE 16384UL           /* characters between looks at the keyboard:
                                 * 70 ms for plain text on the 68010 */
#define TEXT_MAX 81

/* What the user looks for, kept for the next time. */
typedef struct Query {
    char text[TEXT_MAX];
    char with[TEXT_MAX];
    char style[TXS_NAME_MAX];   /* "": any */
    u8 attr;                    /* index into attrs, 0: any */
    u8 flags;                   /* TXF_NOCASE | TXF_WORD | TXF_REGEX */
    u8 back;
    u8 deleted;                 /* also what is suggested to be deleted */
    u8 set;                     /* there is something to look for */
} Query;
static Query *q;                /* NULL until something is looked for */

static const u16 attrs[] = {
    0, TXA_BOLD, TXA_ITALIC, TXA_UNDER, TXA_MONO, TXA_SUPER, TXA_SUB,
    TXA_STRIKE
};

static TxFind *find;            /* while a search or replacement runs */

/* To know when Find Next has come round: the first match of the search and the
 * last one, and whether the search has gone over the end since. */
static struct {
    const WrDoc *doc;
    u32 first, last;
    u8 over;
} trip;

/* A new session; what q had went with the memory of the last one. */
void wr_find_reset(void)
{
    q = NULL;
}

/* Makes q if it is not there; 0: there is no memory, and the user knows. */
static int have_query(void)
{
    if (q == NULL) {
        q = (Query *)app_kept(KEPT_WRITE_FIND, sizeof *q, tui_str(STR_WR_FIND));
        if (q == NULL)
            return 0;
        memset(q, 0, sizeof *q);
        q->flags = TXF_NOCASE;
    }
    return 1;
}

/* ================= searching ================= */

/* Compiles the query for a document; tells the user what is wrong. */
static int compile(const WrDoc *d)
{
    const char *text = q->text;
    u16 flags = q->flags;
    int rc, style = -1;

    if (q->style[0]) {
        style = tx_style_id(d->tx, q->style, 0);
        if (style < 0)
            return GE_NOTFOUND;     /* no paragraph can have it */
    }
    if (*text == 0) {
        /* Any text of the format, or a whole paragraph of the style. */
        flags = TXF_REGEX;
        text = q->attr ? "." : "^.+";
    }
    /* A paragraph is found with all that is in it. */
    if (!q->deleted && (q->text[0] || q->attr))
        flags |= TXF_NODEL;
    rc = tx_find_init(find, text, flags);
    if (rc != GE_OK) {
        tui_msgbox(tui_str(STR_WR_FIND), tui_str(rc == GE_TOOBIG ?
                   STR_WR_REGEX_BIG : STR_WR_REGEX_BAD), TUI_MB_OK);
        return GE_FORMAT;
    }
    find->style = style;
    find->attr_mask = find->attr_value = attrs[q->attr];
    return GE_OK;
}

/* Looks for the next match from `from`. GE_OK with find->pos and find->len,
 * GE_NOTFOUND or GE_CANCEL. Empty matches do not count. */
static int next_match(const TxStore *t, u32 from)
{
    const u32 per = tx_len(t) / 1000 + 1;
    int rc;

    tx_find_start(find, from);
    do {
        rc = tx_find_next(find, t, SLICE);
        if ((rc == GE_BUSY || (rc == GE_OK && find->len == 0)) &&
            tui_progress_update((u16)GUS_MIN(find->next / per, 1000)) != GE_OK)
            return GE_CANCEL;
    } while (rc == GE_BUSY || (rc == GE_OK && find->len == 0));
    return rc;
}

/* A search for a format alone finds one character: takes in all around it
 * that has the format too, up to the ends of the paragraph. */
static void widen(const TxStore *t)
{
    const u16 mask = attrs[q->attr];
    const u16 look = (u16)(mask | (q->deleted ? 0 : TXA_SUG_DEL));
    u32 end = find->pos + find->len;
    u16 n, a;
    u8 ch;

    if (q->text[0] || mask == 0)
        return;
    while (find->pos > 0 && tx_char(t, find->pos - 1) != '\n' &&
           (tx_attr(t, find->pos - 1) & look) == mask)
        find->pos--;
    while (tx_run(t, end, &ch, 1, &a) && ch != '\n' && (a & look) == mask) {
        n = tx_run(t, end, NULL, 0x4000, &a);
        end += n;
    }
    find->len = end - find->pos;
}

static int search(const TxStore *t, u32 from)
{
    int rc;

    tui_progress_begin(tui_str(STR_WR_FIND), tui_str(STR_WR_SEARCHING));
    rc = next_match(t, from);
    tui_progress_end();
    if (rc == GE_OK)
        widen(t);
    return rc;
}

static void not_found(void)
{
    if (q->text[0])
        tui_msgboxf(tui_str(STR_WR_FIND), TUI_MB_OK,
                    tui_str(STR_WR_NOT_FOUND), q->text);
    else
        tui_msgbox(tui_str(STR_WR_FIND), tui_str(STR_WR_NO_FORMAT),
                   TUI_MB_OK);
}

/* A match is shown; it replaces the selection a .. b. Says so if the search
 * is back at it. */
static void say_round(const WrDoc *d, u32 a, u32 b)
{
    if (a == find->pos && b == find->pos + find->len) {
        tui_msgbox(tui_str(STR_WR_FIND), tui_str(STR_WR_NO_OTHER), TUI_MB_OK);
        trip.first = find->pos;
    } else if (trip.doc != d || trip.last != a) {
        trip.first = find->pos;          /* a new search */
    } else if (trip.over && find->pos == trip.first) {
        tui_status_msg(tui_str(STR_WR_ROUND));
    } else {
        trip.last = find->pos;
        return;
    }
    trip.doc = d;
    trip.last = find->pos;
    trip.over = 0;
}

/* Shows the next match after the cursor or before it. At the end of the
 * document the user decides whether to go on from the other end. */
static int next_from(WrWin *w, int back)
{
    const TxStore *t = w->d->tx->text;
    u32 from, a, b, other = back ? tx_len(t) : 0;
    int rc, any = ed_get_selection(w->v, &a, &b);

    q->flags = (u8)(back ? q->flags | TXF_BACK : q->flags & ~TXF_BACK);
    rc = compile(w->d);
    if (rc == GE_FORMAT)
        return rc;
    from = back ? a : any ? b : a;
    if (rc == GE_OK)
        rc = search(t, from);
    if (rc == GE_NOTFOUND && from != other) {
        if (tui_msgbox(tui_str(STR_WR_FIND), tui_str(back ? STR_WR_WRAP_BACK
                       : STR_WR_WRAP), TUI_MB_YESNO) != IDYES)
            return GE_CANCEL;
        rc = search(t, other);
        trip.over = 1;
    }
    if (rc == GE_OK) {
        ed_select(w->v, find->pos, find->pos + find->len);
        say_round(w->d, a, b);
    }
    else if (rc == GE_NOTFOUND)
        not_found();
    else
        tui_status_msg(tui_str(STR_WR_CANCELLED));
    return rc;
}

#define DO_NEXT 0
#define DO_BACK 1
#define DO_SOME 2               /* replace, asking */
#define DO_ALL 3
static int replace_some(WrWin *w);
static int replace_all(WrWin *w);

/* Does one of DO_* for what is in q. */
static int run(WrWin *w, int what)
{
    int rc;

    find = (TxFind *)mem_palloc(sizeof *find);
    if (find == NULL) {
        tui_error(tui_str(STR_WR_FIND), GE_NOMEM);
        return GE_NOMEM;
    }
    rc = what == DO_SOME ? replace_some(w) : what == DO_ALL ? replace_all(w)
       : next_from(w, what == DO_BACK);
    mem_pfree(find);
    find = NULL;
    return rc;
}

int wr_find_text(WrWin *w, const char *text)
{
    if (!have_query())
        return GE_NOMEM;
    gus_strlcpy(q->text, text, sizeof q->text);
    q->flags = TXF_NOCASE;
    q->attr = 0;
    q->style[0] = 0;
    q->back = 0;
    q->deleted = 0;
    q->set = 1;
    return run(w, DO_NEXT);
}

int wr_find_again(WrWin *w, int back)
{
    if (q == NULL || !q->set) {
        wr_find_dialog(w);
        return GE_OK;
    }
    return run(w, back ? DO_BACK : DO_NEXT);
}

/* ================= replacing ================= */

/* Replaces the match in find by q->with, as part of one undo step. The new
 * text looks like the first character of the old. */
static int replace_match(WrWin *w, int *join, u32 *next)
{
    WrDoc *d = w->d;
    u8 op[256];
    const TxStore *t = d->tx->text;
    const u16 attr = (u16)(tx_attr(t, find->pos) & ~TXA_SUG_DEL);
    const u16 len = (u16)strlen(q->with);
    u32 left = find->len, k;
    u16 n;
    int rc = GE_OK;

    if (ed_suggesting(w->v)) {
        if (*join)
            ed_join_next(w->v);
        *join = 1;
        return ed_change_text(w->v, find->pos, find->pos + find->len,
                              (const u8 *)q->with, len, attr, next);
    }
    *next = find->pos + len;
    /* An operation carries what it deletes, so a long match takes some. */
    while (left > TX_OP_SPAN && rc == GE_OK) {
        k = GUS_MIN(left - TX_OP_SPAN, TX_OP_SPAN);
        left -= k;
        rc = wr_apply(d, op, tx_op_delete(op, sizeof op, find->pos + left, k),
                      join);
    }
    if (rc != GE_OK)
        return rc;
    n = tx_op_delete(op, sizeof op, find->pos, left);
    if (len > 0)
        n = tx_op_add_insert(op, n, sizeof op, (const u8 *)q->with, len, attr);
    return wr_apply(d, op, n, join);
}

/* In suggest mode, what is suggested to go is not replaced again. */
static int is_gone(const WrWin *w)
{
    return ed_suggesting(w->v) &&
           (tx_attr(w->d->tx->text, find->pos) & TXA_SUG_DEL) &&
           (tx_attr(w->d->tx->text, find->pos + find->len - 1) & TXA_SUG_DEL);
}

static void say_replaced(u32 count)
{
    tui_msgboxf(tui_str(STR_WR_REPLACE), TUI_MB_OK, tui_str(STR_WR_REPLACED),
                (unsigned long)count);
}

/* Replaces every match in the document as one undo step. When cancelled
 * what is done stays, and one Undo takes it back. */
static int replace_all(WrWin *w)
{
    WrDoc *d = w->d;
    const TxStore *t = d->tx->text;
    u32 from = 0, count = 0;
    int rc, join = 0;

    q->flags &= (u8)~TXF_BACK;
    rc = compile(d);
    if (rc == GE_FORMAT)
        return rc;
    tui_progress_begin(tui_str(STR_WR_REPLACE), tui_str(STR_WR_REPLACING));
    while (rc == GE_OK && (rc = next_match(t, from)) == GE_OK) {
        widen(t);
        from = find->pos + find->len;
        if (is_gone(w))
            continue;
        rc = replace_match(w, &join, &from);
        count++;
        if (rc == GE_OK && (count & 15) == 0 &&
            tui_progress_update((u16)GUS_MIN(from / (tx_len(t) / 1000 + 1),
                                             1000)) != GE_OK)
            rc = GE_CANCEL;
    }
    tui_progress_end();
    doc_undo_break(d->doc);
    if (rc != GE_NOTFOUND && rc != GE_CANCEL)
        wr_error(STR_WR_CANNOT_REPLACE, q->text, rc);
    if (count == 0 && rc == GE_NOTFOUND)
        not_found();
    else
        say_replaced(count);
    return rc == GE_NOTFOUND ? GE_OK : rc;
}

/* The match with some of the text around it. */
static void context(const TxStore *t, char *buf, u16 size)
{
    u32 a = tx_para_start(t, find->pos), end = tx_para_end(t, find->pos);
    u16 n, i;

    if (find->pos - a > 24)
        a = tx_word_start(t, find->pos - 20);
    n = (u16)GUS_MIN(end - a, (u32)size - 1);
    n = tx_read(t, a, (u8 *)buf, n);
    for (i = 0; i < n; i++)
        if (buf[i] == '\t')
            buf[i] = ' ';
    buf[n] = 0;
}

/* Asks at each match from the cursor on. */
static int replace_some(WrWin *w)
{
    char around[100];
    WrDoc *d = w->d;
    const TxStore *t = d->tx->text;
    u32 from, to, count = 0;
    int rc, id, join;

    q->flags &= (u8)~TXF_BACK;
    rc = compile(d);
    if (rc == GE_FORMAT)
        return rc;
    (void)ed_get_selection(w->v, &from, &to);
    while (rc == GE_OK && (rc = search(t, from)) == GE_OK) {
        from = find->pos + find->len;
        if (is_gone(w))
            continue;
        ed_select(w->v, find->pos, find->pos + find->len);
        context(t, around, sizeof around);
        id = tui_msgboxf(tui_str(STR_WR_REPLACE), TUI_MB_YESNOCANCEL,
                         tui_str(STR_WR_REPLACE_THIS), around);
        if (id == IDCANCEL) {
            rc = GE_CANCEL;
            break;
        }
        if (id == IDYES) {
            join = 0;
            rc = replace_match(w, &join, &from);
            count++;
        }
        ed_goto(w->v, from);
    }
    if (rc != GE_NOTFOUND && rc != GE_CANCEL && rc != GE_OK)
        wr_error(STR_WR_CANNOT_REPLACE, q->text, rc);
    if (count == 0 && rc == GE_NOTFOUND)
        not_found();
    else
        say_replaced(count);
    return GE_OK;
}

/* ================= the dialogs ================= */

/* Row 0 is "(any)"; the others are names of styles or lines of a string. */
static void style_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *s = row ? wr_style_name((const WrDoc *)ctx, row - 1)
                        : tui_str(STR_WR_ANY);

    gus_strlcpy(buf, s != NULL ? s : "", size);
}

static void attr_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *s = tui_str(STR_WR_ATTRS);
    u16 n = 0;

    (void)ctx;
    for (; row > 0 && *s; s++)
        if (*s == '\n')
            row--;
    for (; s[n] && s[n] != '\n' && n < size - 1; n++)
        buf[n] = s[n];
    buf[n] = 0;
}

/* Fills the controls both dialogs have. */
static void put_query(TuiDlg *d, WrWin *w)
{
    const TxStore *t = w->d->tx->text;
    const char *s;
    char buf[TEXT_MAX];
    u32 a, b;
    u16 n, i, sel = 0;

    gus_strlcpy(buf, q->text, sizeof buf);
    /* A word or phrase that is selected is what the user means. */
    if (ed_get_selection(w->v, &a, &b) && b - a < sizeof buf &&
        tx_para_end(t, a) >= b) {
        n = tx_read(t, a, (u8 *)buf, (u16)(b - a));
        buf[n] = 0;
    }
    tui_dlg_set_text(d, ID_WR_FIND, buf);
    for (i = 0; (s = wr_style_name(w->d, (int)i)) != NULL; i++)
        if (strcmp(s, q->style) == 0)
            sel = (u16)(i + 1);
    tui_dlg_list(d, ID_WR_STYLE, (u16)(i + 1), style_row, w->d);
    tui_dlg_set_sel(d, ID_WR_STYLE, sel);
    tui_dlg_list(d, ID_WR_ATTR, (u16)GUS_COUNT(attrs), attr_row, NULL);
    tui_dlg_set_sel(d, ID_WR_ATTR, q->attr);
    tui_dlg_set_check(d, ID_WR_CASE, !(q->flags & TXF_NOCASE));
    tui_dlg_set_check(d, ID_WR_WORD, q->flags & TXF_WORD);
    tui_dlg_set_check(d, ID_WR_REGEX, q->flags & TXF_REGEX);
    /* Only a document with suggestions has deleted text. */
    i = (u16)(tx_sug_count(w->d->tx) > 0);
    q->deleted = (u8)(q->deleted && i);
    tui_dlg_set_check(d, ID_WR_DELETED, q->deleted);
    tui_dlg_enable(d, ID_WR_DELETED, (int)i);
}

static void get_query(TuiDlg *d, const WrDoc *doc)
{
    u16 sel = tui_dlg_get_sel(d, ID_WR_STYLE);
    const char *s = sel ? wr_style_name(doc, sel - 1) : NULL;

    tui_dlg_get_text(d, ID_WR_FIND, q->text, sizeof q->text);
    gus_strlcpy(q->style, s != NULL ? s : "", sizeof q->style);
    q->attr = (u8)tui_dlg_get_sel(d, ID_WR_ATTR);
    q->flags = (u8)((tui_dlg_get_check(d, ID_WR_CASE) ? 0 : TXF_NOCASE) |
                   (tui_dlg_get_check(d, ID_WR_WORD) ? TXF_WORD : 0) |
                   (tui_dlg_get_check(d, ID_WR_REGEX) ? TXF_REGEX : 0));
    q->deleted = (u8)(tui_dlg_get_check(d, ID_WR_DELETED) != 0);
    q->set = 1;
}

/* Keeps the dialog open while there is nothing to look for. */
static int find_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    char buf[4];

    (void)ctx;
    if (msg != TUI_DM_BUTTON || (id != IDOK && id != ID_WR_ALLNOW))
        return 0;
    tui_dlg_get_text(d, ID_WR_FIND, buf, sizeof buf);
    if (buf[0] == 0 && tui_dlg_get_sel(d, ID_WR_STYLE) == 0 &&
        tui_dlg_get_sel(d, ID_WR_ATTR) == 0) {
        scr_bell();
        tui_dlg_focus(d, ID_WR_FIND);
        return 1;
    }
    if (id == ID_WR_ALLNOW)
        tui_dlg_end(d, id);
    return 0;
}

/* One of the two dialogs, filled. */
static TuiDlg *make(u16 res, WrWin *w)
{
    TuiDlg *d;

    if (!have_query())
        return NULL;
    d = tui_dlg_create(res, find_proc, NULL);
    if (d == NULL)
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
    else
        put_query(d, w);
    return d;
}

/* Runs it and keeps what was entered. */
static int ask(TuiDlg *d, const WrDoc *doc)
{
    const char *topic = tui_help_context("write.find");
    int id = tui_dlg_run(d);

    tui_help_context(topic);
    if (id != IDCANCEL)
        get_query(d, doc);
    return id;
}

void wr_find_dialog(WrWin *w)
{
    TuiDlg *d = make(DLG_WR_FIND, w);
    int id;

    if (d == NULL)
        return;
    tui_dlg_set_radio(d, q->back ? ID_WR_UP : ID_WR_DOWN);
    id = ask(d, w->d);
    if (id == IDOK)
        q->back = tui_dlg_get_radio(d, ID_WR_UP) == ID_WR_UP;
    tui_dlg_free(d);
    if (id == IDOK)
        (void)run(w, q->back ? DO_BACK : DO_NEXT);
}

void wr_replace_dialog(WrWin *w)
{
    TuiDlg *d;
    int id;

    if (!wr_can_edit(w))
        return;
    d = make(DLG_WR_REPLACE, w);
    if (d == NULL)
        return;
    tui_dlg_set_text(d, ID_WR_WITH, q->with);
    id = ask(d, w->d);
    if (id != IDCANCEL)
        tui_dlg_get_text(d, ID_WR_WITH, q->with, sizeof q->with);
    tui_dlg_free(d);
    if (id == IDOK)
        (void)run(w, DO_SOME);
    else if (id == ID_WR_ALLNOW)
        (void)run(w, DO_ALL);
}

/* ================= go to ================= */

static int go_page(WrWin *w, i32 no)
{
    u32 pos;
    int rc = wr_pages_wait(w->d);

    if (rc == GE_OK && (no < 0 || no > 0xFFFF ||
                        wr_page_start(w->d, (u16)no, &pos) != GE_OK))
        rc = GE_RANGE;
    if (rc == GE_OK)
        ed_goto(w->v, pos);
    else
        tui_status_msg(tui_str(rc == GE_CANCEL ? STR_WR_CANCELLED
                                               : STR_WR_NO_PAGE));
    return rc;
}

static int go_para(WrWin *w, i32 no)
{
    const TxStore *t = w->d->tx->text;

    if (no < 1 || (u32)no > tx_para_count(t)) {
        tui_status_msg(tui_str(STR_WR_NO_PARA));
        return GE_RANGE;
    }
    ed_goto(w->v, tx_para_pos(t, (u32)no - 1));
    return GE_OK;
}

static int goto_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    i32 n;
    int what;

    (void)ctx;
    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    what = tui_dlg_get_radio(d, ID_WR_TO_PAGE);
    if ((what == ID_WR_TO_PAGE || what == ID_WR_TO_PARA) &&
        !tui_dlg_get_num(d, ID_WR_NUMBER, &n)) {
        scr_bell();
        tui_dlg_focus(d, ID_WR_NUMBER);
        return 1;
    }
    return 0;
}

/* The argument is the number of a page, or "start" or "end", or "par N". */
int wr_goto(WrWin *w, const TuiArg *arg)
{
    TuiDlg *d;
    const char *topic;
    i32 n = 0;
    int id, what = ID_WR_TO_PAGE;

    if (arg->has_num)
        return go_page(w, arg->num);
    if (arg->str != NULL) {
        if (gus_strnicmp(arg->str, "par ", 4) == 0 &&
            gus_atoi(arg->str + 4, &n) > 0)
            return go_para(w, n);
        what = gus_stricmp(arg->str, "start") == 0 ? ID_WR_TO_START
            : gus_stricmp(arg->str, "end") == 0 ? ID_WR_TO_END : 0;
        if (what == 0) {
            tui_status_msg(tui_str(STR_WR_NO_PAGE));
            return GE_RANGE;
        }
    } else {
        d = tui_dlg_create(DLG_WR_GOTO, goto_proc, NULL);
        if (d == NULL) {
            tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
            return GE_NOMEM;
        }
        tui_dlg_set_radio(d, what);
        topic = tui_help_context("write.goto");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        what = tui_dlg_get_radio(d, ID_WR_TO_PAGE);
        (void)tui_dlg_get_num(d, ID_WR_NUMBER, &n);
        tui_dlg_free(d);
        if (id != IDOK)
            return GE_CANCEL;
    }
    if (what == ID_WR_TO_PAGE)
        return go_page(w, n);
    if (what == ID_WR_TO_PARA)
        return go_para(w, n);
    ed_goto(w->v, what == ID_WR_TO_START ? 0 : tx_len(w->d->tx->text) - 1);
    return GE_OK;
}

/* ================= links to a place in a document ================= */

#ifdef GUS_FULL
/* The name of a target: the text of a heading, or that of a bookmark. */
static void place_name(const TxDoc *tx, const WrTarget *t, char *buf)
{
    char code[FIELD_MAX];
    const char *arg;

    if (t->mark) {
        (void)wr_field_code(tx, t->pos, code, sizeof code);
        (void)wr_field_kind(code, &arg);
        gus_strlcpy(buf, arg, APP_POS_MAX);
    } else {
        (void)wr_plain_text(tx, t->pos, buf, APP_POS_MAX);
    }
}

/* The first heading with this text, else the bookmark of this name. */
static int find_place(const TxDoc *tx, const char *pos, u32 *at)
{
    char buf[APP_POS_MAX];
    WrTargets all;
    WrTarget t;
    int rc = wr_targets_find(&all, tx), mark;
    u16 i;

    if (rc < 0)
        return rc;
    rc = GE_NOTFOUND;
    for (mark = 0; mark < 2 && rc != GE_OK; mark++)
        for (i = 0; rc != GE_OK && wr_target_get(&all, i, &t); i++) {
            if (mark ? !t.mark : t.level == 0)
                continue;
            place_name(tx, &t, buf);
            if (gus_stricmp(buf, pos) == 0) {
                *at = t.pos;
                rc = GE_OK;
            }
        }
    wr_targets_free(&all);
    return rc;
}

int wr_go_pos(const char *pos)
{
    WrWin *w = (WrWin *)tui_win_data(tui_win_active());
    TuiArg a;
    i32 n = 0;
    u32 at;
    int rc;

    if (gus_strnicmp(pos, "par ", 4) == 0 && gus_atoi(pos + 4, &n) > 0 &&
        n > 0 && (u32)n <= tx_para_count(w->d->tx->text)) {
        at = tx_para_pos(w->d->tx->text, (u32)n - 1);
    } else {
        rc = find_place(w->d->tx, pos, &at);
        if (rc != GE_OK)
            return rc;
    }
    if (w->outl != NULL) {              /* the text, not the outline */
        memset(&a, 0, sizeof a);
        (void)wr_outline_command(w, CMD_VIEW_OUTLINE, &a);
    }
    ed_goto(w->v, at);
    return GE_OK;
}

/* A link to the bookmark in the paragraph of the cursor, else to the heading it
 * is under, else to the paragraph. */
int wr_copy_link(WrWin *w)
{
    const TxDoc *tx = w->d->tx;
    const u32 from = tx_para_start(tx->text, ed_pos(w->v)),
              end = tx_para_end(tx->text, from);
    char pos[APP_POS_MAX], label[APP_LABEL_MAX];
    WrTargets all;
    WrTarget t, best;
    u32 at;
    u16 i;
    int rc = wr_targets_find(&all, tx);

    if (rc < 0) {
        tui_error(tui_str(STR_LINK_CANNOT), rc);
        return rc;
    }
    memset(&best, 0, sizeof best);
    for (i = 0; wr_target_get(&all, i, &t); i++) {
        if (t.pos > end)
            continue;
        if (t.mark && t.pos >= from) {
            place_name(tx, &t, pos);
            if (pos[0] != '_') {        /* not one the program made */
                best = t;
                break;
            }
        } else if (t.level != 0 && (best.level == 0 || t.pos > best.pos)) {
            best = t;
        }
    }
    wr_targets_free(&all);
    pos[0] = 0;
    if (best.mark || best.level)
        place_name(tx, &best, pos);
    gus_strlcpy(label, pos, sizeof label);
    if (pos[0] ? find_place(tx, pos, &at) != GE_OK || at != best.pos
        : from > 0) {
        /* Another heading has the same text, or there is none. */
        at = pos[0] ? best.pos : from;
        gus_fmt(pos, sizeof pos, "par %lu",
                (unsigned long)tx_para_index(tx->text, at) + 1);
    }
    if (label[0] == 0)
        gus_strlcpy(label, os_path_base(doc_path(w->d->doc)), sizeof label);
    return app_link_copy(doc_path(w->d->doc), pos, label);
}
#endif
