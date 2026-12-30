/* shedit.c -- commands that change slides (SH-1, SH-7): Enter and levels in
 * the outline; making, copying, moving and deleting slides; layouts; the
 * setup of the deck. Each is one undo step. */
#include "sh_int.h"
#include "gusres.h"
#include <string.h>

#define PIECE 128U              /* characters copied at a time */
/* The operation that moves a slide: the document service adds what it deletes,
 * which is as much again. */
#define MOVE_MAX (TX_OP_MAX / 2 - 64)

/* ================= operations ================= */

static u8 op[1024];             /* on DOS it always takes memory */

static int style_id(const WrDoc *d, const char *name)
{
    const int id = tx_style_id(d->tx, name, 1);

    return id < 0 ? TXS_P : id;
}

static int set_style(WrDoc *d, u32 mark, u16 style, int *join)
{
    return wr_apply(d, op, tx_op_pattr(op, sizeof op, mark, 1, TXP_STYLE,
                                       style), join);
}

/* Copies the characters from .. to-1 to `at`, which is not behind them. */
static int copy_before(WrDoc *d, u32 at, u32 from, u32 to, int *join)
{
    static u8 buf[PIECE];
    const TxStore *t = d->tx->text;
    u32 done = 0;
    u16 n, k, attr, len;
    int rc = GE_OK;

    while (from + done < to && rc == GE_OK) {
        len = tx_op_add_retain(op, 0, sizeof op, at + done);
        for (k = 0; ; k = (u16)(k + n)) {
            /* The original has moved by what was inserted. */
            n = (u16)GUS_MIN(to - from - done - k, (u32)PIECE);
            if (n == 0)
                break;
            n = tx_run(t, from + 2 * done + k, buf, n, &attr);
            if (len + n + 12 > (int)sizeof op)
                break;
            len = tx_op_add_insert(op, len, sizeof op, buf, n, attr);
        }
        rc = wr_apply(d, op, len, join);
        done += k;
    }
    return rc;
}

/* Deletes whole paragraphs from .. to-1. The final mark of the text cannot
 * go: at the end the mark in front of them goes, and the final one takes
 * its place. */
static int remove_paras(WrDoc *d, u32 from, u32 to, int *join)
{
    const TxStore *t = d->tx->text;
    u16 attr = 0, n;
    int last = to == tx_len(t), rc = GE_OK;

    if (last) {
        to--;
        if (from > 0)
            attr = tx_attr(t, --from);
        else
            attr = (u16)style_id(d, sh_layout_style(SL_TITLE));
    }
    while (to > from && rc == GE_OK) {
        n = (u16)GUS_MIN(to - from, TX_OP_SPAN);
        to -= n;
        rc = wr_apply(d, op, tx_op_delete(op, sizeof op, to, n), join);
    }
    if (rc == GE_OK && last)
        rc = wr_apply(d, op, tx_op_pattr(op, sizeof op, tx_len(t) - 1, 1,
                                         0xFFFF, attr), join);
    return rc;
}

int sh_append(WrDoc *d, const ShSlide *s, const char *name, u32 *at,
              int *join)
{
    const TxStore *t = d->tx->text;
    const u16 style = (u16)style_id(d, name);
    const u32 end = tx_len(t);
    int rc;

    if (s->to < end) {
        *at = s->to;
        return wr_apply(d, op, tx_op_insert(op, sizeof op, s->to,
                                            (const u8 *)"\n", 1, style),
                        join);
    }
    *at = end;
    rc = wr_apply(d, op, tx_op_insert(op, sizeof op, end - 1,
                                      (const u8 *)"\n", 1,
                                      tx_attr(t, end - 1)), join);
    if (rc == GE_OK)
        rc = wr_apply(d, op, tx_op_pattr(op, sizeof op, end, 1, 0xFFFF,
                                         style), join);
    return rc;
}

int sh_done(ShWin *w, int rc)
{
    doc_undo_break(w->w.d->doc);
    if (rc != GE_OK)
        tui_error(tui_str(STR_SH_CANNOT_EDIT), rc);
    return rc;
}

/* ================= Enter and levels ================= */

/* What follows the title of a slide with this layout. */
static u16 body_style(const WrDoc *d, int layout)
{
    static const u8 body[SL_COUNT] = {
        TXS_LI, TXS_P, TXS_LI, TXS_TH, 0, TXS_QUOTE, TXS_CODE
    };

    return (u16)(layout == SL_CHART ? style_id(d, "object") : body[layout]);
}

int sh_newline(ShWin *w)
{
    WrDoc *d = w->w.d;
    EdView *v = w->w.v;
    const TxStore *t = d->tx->text;
    u32 a, b, pos = ed_pos(v);
    u16 attr = tx_para_attr(t, pos), to, len;
    const u8 kind = sh_kind(sh_deck(w), attr);
    int rc, empty, join = 0;

    if (ed_get_selection(v, &a, &b) || doc_read_only(d->doc) ||
        pos != tx_para_end(t, pos))
        return GE_UNSUPPORTED;
    empty = pos == tx_para_start(t, pos);
    if ((kind & SK_SLIDE) && tx_sug_count(d->tx) == 0) {
        /* An empty title stays: the user goes on to the text. The new mark
         * and the style behind it are one operation. */
        to = body_style(d, SK_LAYOUT(kind));
        len = tx_op_insert(op, sizeof op, pos, (const u8 *)"\n", 1,
                           (u16)(attr & TXP_MASK));
        len = tx_op_add_pattr(op, len, sizeof op, 1, TXP_STYLE | TXP_BREAK,
                              to);
        rc = wr_apply(d, op, len, &join);
        if (rc == GE_OK)
            ed_goto(v, pos + 1);
        return sh_done(w, rc);
    }
    if (kind & SK_SLIDE) {
        rc = ed_command(v, CMD_EDIT_NEWLINE, NULL);
        if (rc != GE_OK)
            return rc;
        ed_join_next(v);
        return ed_set_style(v, (int)body_style(d, SK_LAYOUT(kind)));
    }
    if (!empty || pos == 0 || ((kind & SK_WHAT) != SK_LI &&
                               (kind & SK_WHAT) != SK_OL && kind != SK_NOTE))
        return GE_UNSUPPORTED;
    /* Out of the list a level at a time, and then to the next slide. */
    to = SK_LEVEL(kind) ? (u16)((attr & TXP_STYLE) - 1)
                        : (u16)style_id(d, sh_layout_style(SL_BULLETS));
    return ed_set_style(v, (int)to);
}

/* The style one level further in or out; the same if there is none. */
static u16 level_of(ShWin *w, u16 pattr, int in)
{
    const u16 style = pattr & TXP_STYLE;
    const u8 kind = sh_kind(sh_deck(w), pattr), what = kind & SK_WHAT;
    const int level = SK_LEVEL(kind);

    if (kind & SK_SLIDE)
        return in ? TXS_LI : style;
    if (what == SK_P)
        return in ? TXS_LI : (u16)style_id(w->w.d, sh_layout_style(0));
    if (what != SK_LI && what != SK_OL)
        return style;
    if (in)
        return (u16)((what == SK_LI ? TXS_LI : TXS_OL) +
                     GUS_MIN(level + 1, 2));
    return level ? (u16)((what == SK_LI ? TXS_LI : TXS_OL) + level - 1)
                 : (u16)style_id(w->w.d, sh_layout_style(0));
}

/* The level of all paragraphs the selection touches. */
int sh_level(ShWin *w, int in)
{
    WrDoc *d = w->w.d;
    const TxStore *t = d->tx->text;
    u32 pos, to;
    u16 attr, style;
    int join = 0, rc = GE_OK;

    if (!wr_can_edit(&w->w))
        return GE_PERM;
    if (ed_get_selection(w->w.v, &pos, &to))
        to--;
    for (pos = tx_para_end(t, pos); rc == GE_OK; ) {
        attr = tx_attr(t, pos);
        style = level_of(w, attr, in);
        if (style != (attr & TXP_STYLE))
            rc = set_style(d, pos, style, &join);
        if (pos >= to)
            break;
        pos = tx_para_end(t, pos + 1);
    }
    if (rc == GE_OK && !join)
        tui_status_msg(tui_str(STR_WR_NO_LEVEL));
    return sh_done(w, rc);
}

/* Tab goes a level in, but in tables and code it is a tab. */
int sh_tab(ShWin *w, int in)
{
    const u8 kind = sh_kind(sh_deck(w), tx_para_attr(w->w.d->tx->text,
                                                     ed_pos(w->w.v)));

    if (kind == SK_TR || kind == SK_TH || kind == SK_CODE)
        return in ? GE_UNSUPPORTED : GE_OK;
    return sh_level(w, in);
}

/* ================= slides ================= */

int sh_new_slide(ShWin *w)
{
    WrDoc *d = w->w.d;
    ShSlide s;
    u32 at;
    int rc, join = 0;

    if (!wr_can_edit(&w->w))
        return GE_PERM;
    sh_slide(sh_deck(w), sh_current(w), &s);
    rc = sh_append(d, &s, sh_layout_style(SL_BULLETS), &at, &join);
    if (rc == GE_OK) {
        sh_view(w, SV_OUTLINE);
        ed_goto(w->w.v, at);
    }
    return sh_done(w, rc);
}

int sh_notes(ShWin *w)
{
    ShDeck *k = sh_deck(w);
    ShSlide s;
    ShPara p;
    u32 pos;
    int rc = GE_OK, join = 0;

    sh_slide(k, sh_current(w), &s);
    for (pos = s.from; sh_para(k, &pos, s.to, &p); )
        if (p.kind == SK_NOTE)
            break;
    if (p.kind != SK_NOTE) {
        if (!wr_can_edit(&w->w))
            return GE_PERM;
        rc = sh_append(w->w.d, &s, "note", &p.end, &join);
    }
    if (rc == GE_OK) {
        sh_view(w, SV_OUTLINE);
        ed_goto(w->w.v, p.end);
    }
    return sh_done(w, rc);
}

int sh_delete_slide(ShWin *w)
{
    ShSlide s;
    int rc, join = 0;

    if (!wr_can_edit(&w->w))
        return GE_PERM;
    sh_slide(sh_deck(w), sh_current(w), &s);
    rc = remove_paras(w->w.d, s.from, s.to, &join);
    if (rc == GE_OK) {
        sh_go(w, s.no);
        tui_status_msgf(tui_str(STR_SH_DELETED), (unsigned)s.no + 1);
    }
    return sh_done(w, rc);
}

/* 1 if slides can be copied and moved: what a comparison suggests would be
 * left behind. */
static int can_move(ShWin *w)
{
    if (!wr_can_edit(&w->w))
        return 0;
    if (tx_sug_count(w->w.d->tx) == 0)
        return 1;
    tui_status_msg(tui_str(STR_NT_SUG_MOVE));
    return 0;
}

int sh_duplicate(ShWin *w)
{
    ShSlide s;
    int rc, join = 0;

    if (!can_move(w))
        return GE_PERM;
    sh_slide(sh_deck(w), sh_current(w), &s);
    rc = copy_before(w->w.d, s.from, s.from, s.to, &join);
    if (rc == GE_OK)
        sh_go(w, (u16)(s.no + 1));
    return sh_done(w, rc);
}

/* ---- moving ---- */

/* Adds the text from .. to-1 to an operation as an insertion. 0 if it does not
 * fit. */
static u16 add_copy(const TxDoc *tx, u8 *buf, u16 len, u32 from, u32 to)
{
    static u8 text[PIECE];
    u16 n, attr;

    for (; from < to; from += n) {
        n = tx_run(tx->text, from, text, (u16)GUS_MIN(to - from, PIECE),
                   &attr);
        if (n > 0)
            len = tx_op_add_insert(buf, len, MOVE_MAX, text, n, attr);
        if (n == 0 || len == 0)
            return 0;
    }
    return len;
}

/* The comments on the text from .. to-1 go with it: it is `by` characters
 * further on. */
static u16 add_comments(const TxDoc *tx, u8 *buf, u16 len, u32 from, u32 to,
                        i32 by)
{
    TxComment c;
    int i;

    for (i = tx_cmt_count(tx) - 1; i >= 0 && len > 0; i--)
        if (tx_cmt_get(tx, i, &c) == GE_OK && c.parent == 0 &&
            c.from >= from && c.to <= to && c.from < to)
            len = tx_op_add_anchor(buf, len, MOVE_MAX, c.id,
                                   (u32)((i32)c.from + by),
                                   (u32)((i32)c.to + by));
    return len;
}

/* Makes the operation by which the neighbours a and b change places: the
 * shorter one is put in on the other side and taken out where it was. The
 * final mark of the text stays: it ends another paragraph then. Returns its
 * length, 0 if it is too long. */
static u16 move_op(const TxDoc *tx, u8 *buf, const ShSlide *a,
                   const ShSlide *b)
{
    const u32 la = a->to - a->from, lb = b->to - b->from;
    const u16 last = tx_attr(tx->text, a->to - 1);
    const u16 mark = tx_attr(tx->text, b->to - 1);
    const u16 at_end = (u16)(b->to == tx_len(tx->text));
    u16 len = 0;

    if (a->from > 0)
        len = tx_op_add_retain(buf, 0, MOVE_MAX, a->from);
    if (lb <= la) {
        len = add_copy(tx, buf, len, b->from, b->to);
        if (len > 0 && la > at_end)
            len = tx_op_add_retain(buf, len, MOVE_MAX, la - at_end);
        if (len > 0)
            len = tx_op_add_delete(buf, len, MOVE_MAX, lb);
    } else {
        len = tx_op_add_delete(buf, len, MOVE_MAX, la);
        if (len > 0 && lb > at_end)
            len = tx_op_add_retain(buf, len, MOVE_MAX, lb - at_end);
        if (len > 0 && at_end)
            len = tx_op_add_insert(buf, len, MOVE_MAX, (const u8 *)"\n", 1,
                                   mark);
        if (len > 0 && la > at_end)
            len = add_copy(tx, buf, len, a->from, a->to - at_end);
    }
    if (len > 0 && at_end && last != mark)
        len = tx_op_add_pattr(buf, len, MOVE_MAX, 1, 0xFFFF, last);
    if (len > 0)
        len = lb <= la ? add_comments(tx, buf, len, b->from, b->to, -(i32)la)
                       : add_comments(tx, buf, len, a->from, a->to, (i32)lb);
    return len;
}

/* Changes places as one operation; GE_TOOBIG if that is not possible. */
static int swap(WrDoc *d, const ShSlide *a, const ShSlide *b, int *join)
{
    u8 *buf;
    u16 len = 0;
    int rc = GE_TOOBIG;

    if (GUS_MIN(a->to - a->from, b->to - b->from) >= MOVE_MAX)
        return GE_TOOBIG;
    buf = (u8 *)mem_palloc(MOVE_MAX);
    if (buf == NULL)
        return GE_TOOBIG;       /* pieces need less */
    len = move_op(d->tx, buf, a, b);
    if (len > 0)
        rc = wr_apply(d, buf, len, join);
    mem_pfree(buf);
    return rc;
}

/* Changes places with a neighbour. Slides too long for one operation: the
 * later one of both is copied in front of the other in pieces and then deleted
 * where it was. */
int sh_move_slide(ShWin *w, int down)
{
    WrDoc *d = w->w.d;
    ShDeck *k = sh_deck(w);
    const u16 no = sh_current(w);
    ShSlide a, b;
    u32 len;
    int rc, join = 0;

    if (!can_move(w))
        return GE_PERM;
    if (down ? no + 1 >= sh_count(k) : no == 0) {
        tui_status_msg(tui_str(down ? STR_SH_LAST : STR_SH_FIRST));
        return GE_RANGE;
    }
    sh_slide(k, (u16)(down ? no : no - 1), &a);
    sh_slide(k, (u16)(a.no + 1), &b);
    rc = swap(d, &a, &b, &join);
    if (rc == GE_TOOBIG) {
        len = b.to - b.from;
        rc = copy_before(d, a.from, b.from, b.to, &join);
        if (rc == GE_OK)
            rc = remove_paras(d, b.from + len, b.to + len, &join);
    }
    if (rc == GE_OK)
        sh_go(w, (u16)(down ? no + 1 : no - 1));
    return sh_done(w, rc);
}

/* ================= layouts ================= */

static void layout_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    sh_row(STR_SH_LAYOUTS, row, buf, size);
}

static int layout_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)id;
    (void)ctx;
    if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(d, IDOK);
    return 0;
}

/* SL_*, or -1. */
static int ask_layout(int now)
{
    TuiDlg *d = tui_dlg_create(DLG_SH_LAYOUT, layout_proc, NULL);
    const char *topic;
    int id;

    if (d == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return -1;
    }
    tui_dlg_list(d, ID_SH_LAYOUTS, SL_COUNT, layout_row, NULL);
    tui_dlg_set_sel(d, ID_SH_LAYOUTS, (u16)now);
    topic = tui_help_context("show.layouts");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    now = (int)tui_dlg_get_sel(d, ID_SH_LAYOUTS);
    tui_dlg_free(d);
    return id == IDOK ? now : -1;
}

int sh_layout(ShWin *w, const char *name)
{
    WrDoc *d = w->w.d;
    ShSlide s;
    int rc, join = 0, i;
    u16 style;

    if (!wr_can_edit(&w->w))
        return GE_PERM;
    sh_slide(sh_deck(w), sh_current(w), &s);
    if (name == NULL) {
        i = ask_layout(s.layout);
        if (i < 0)
            return GE_CANCEL;
    } else {
        /* "two" or "slide-two" */
        for (i = 0; i < SL_COUNT; i++)
            if (gus_stricmp(name, sh_layout_style(i)) == 0 ||
                (i > 0 && gus_stricmp(name, sh_layout_style(i) + 6) == 0))
                break;
        if (i == SL_COUNT) {
            tui_status_msgf(tui_str(STR_SH_NO_LAYOUT), name);
            return GE_NOTFOUND;
        }
    }
    style = (u16)style_id(d, sh_layout_style(i));
    if (s.titled)
        rc = set_style(d, s.body - 1, style, &join);
    else                        /* text before the first title gets one */
        rc = wr_apply(d, op, tx_op_insert(op, sizeof op, s.from,
                                          (const u8 *)"\n", 1, style), &join);
    if (rc == GE_OK)
        sh_changed(w, s.no);
    return sh_done(w, rc);
}

/* ================= the setup of the deck ================= */

static void theme_row(void *ctx, u16 row, char *buf, u16 size)
{
    const ShTheme *t = sh_theme_no(row);

    (void)ctx;
    gus_strlcpy(buf, t != NULL ? t->name : "", size);
}

static int set_prop(WrDoc *d, const char *key, const char *value, int *join)
{
    const char *old = tx_prop_get(d->tx, key);

    if (strcmp(old != NULL ? old : "", value) == 0)
        return GE_OK;
    return wr_apply(d, op, tx_op_prop(op, sizeof op, key, value), join);
}

void sh_setup(ShWin *w)
{
    static char title[101], style[61];
    WrDoc *d = w->w.d;
    const ShTheme *now = sh_theme(d->tx);
    const char *v, *topic, *theme;
    TuiDlg *dlg;
    u16 n, sel = 0;
    int id, steps, rc, join = 0;

    if (!wr_can_edit(&w->w))
        return;
    dlg = tui_dlg_create(DLG_SH_SETUP, NULL, NULL);
    if (dlg == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return;
    }
    v = tx_prop_get(d->tx, "title");
    tui_dlg_set_text(dlg, ID_SH_TITLE, v != NULL ? v : "");
    v = tx_prop_get(d->tx, "style");
    tui_dlg_set_text(dlg, ID_SH_STYLE, v != NULL ? v : "");
    for (n = 0; sh_theme_no(n) != NULL; n++)
        if (sh_theme_no(n) == now)
            sel = n;
    tui_dlg_list(dlg, ID_SH_THEME, n, theme_row, NULL);
    tui_dlg_set_sel(dlg, ID_SH_THEME, sel);
    v = tx_prop_get(d->tx, "reveal");
    tui_dlg_set_check(dlg, ID_SH_REVEAL, v == NULL || strcmp(v, "all") != 0);
    topic = tui_help_context("show.themes");
    id = tui_dlg_run(dlg);
    tui_help_context(topic);
    tui_dlg_get_text(dlg, ID_SH_TITLE, title, sizeof title);
    tui_dlg_get_text(dlg, ID_SH_STYLE, style, sizeof style);
    n = tui_dlg_get_sel(dlg, ID_SH_THEME);
    steps = tui_dlg_get_check(dlg, ID_SH_REVEAL);
    tui_dlg_free(dlg);
    if (id != IDOK)
        return;
    theme = n == 0 && tx_prop_get(d->tx, "theme") == NULL ? ""
                                                : sh_theme_no(n)->name;
    rc = set_prop(d, "title", title, &join);
    if (rc == GE_OK && (n != sel || *theme))
        rc = set_prop(d, "theme", theme, &join);
    if (rc == GE_OK)
        rc = set_prop(d, "style", style, &join);
    if (rc == GE_OK)
        rc = set_prop(d, "reveal", steps ? "" : "all", &join);
    sh_changed(w, sh_current(w));
    (void)sh_done(w, rc);
}
