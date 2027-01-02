/* edtext.c -- changing the text. Every change is an operation given to
 * doc_apply(); the view follows in its listener (edview.c). */
#include "ed_int.h"
#include "guscore.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define RUN_SPAN 700U           /* runs one attribute change covers: its
                                 * inverse takes up to 10 bytes for each and
                                 * must fit into TX_OP_MAX */
#define LONG_CHANGE 4096        /* characters worth holding the layout for */
#define BURST_WORDS 20          /* typed characters before a new word starts
                                 * an undo step */
#define BURST_DELETE 40
#define CLAIM 400               /* room what is put in needs to become part of
                                 * a suggestion */

u8 ed_op[ED_OP_BUF];

/* ================= the basics ================= */

int ed_error(int rc)
{
    u16 s = rc == GE_NOMEM ? STR_ED_NOMEM : rc == GE_PERM ? STR_ED_READONLY :
            STR_ED_FAILED;

    if (rc != GE_OK)
        tui_status_msgf(tui_str(s), tui_reason(rc));
    return rc;
}

int ed_can_edit(EdView *v)
{
    if (!v->read_only && !doc_read_only(v->doc))
        return 1;
    (void)ed_error(GE_PERM);
    return 0;
}

/* Applies the operation of len bytes in ed_op as part of the current step;
 * the cursor goes to target. */
int ed_apply(EdView *v, u16 len, u32 target)
{
    int rc;

    if (len == 0)
        return GE_TOOBIG;
    v->self = 1;
    v->target = target;
    rc = doc_apply(v->doc, ed_op, len, v->joined ? DOC_JOIN : 0);
    v->self = 0;
    if (rc == GE_OK)
        v->joined = 1;
    return rc;
}

/* The same for changes that move no text: the selection stays. */
static int apply_still(EdView *v, u16 len)
{
    int rc;

    if (len == 0)
        return GE_TOOBIG;
    rc = doc_apply(v->doc, ed_op, len, v->joined ? DOC_JOIN : 0);
    if (rc == GE_OK)
        v->joined = 1;
    return rc;
}

/* Shows the result of a change and tells the user of an error. */
int ed_finish(EdView *v, int rc)
{
    const int told = rc == GE_CANCEL;   /* by edsug.c */

    v->hold = 0;
    v->goal = -1;
    if (v->cy < 0 || v->stale)
        ed_reveal(v);
    else
        ed_put_cursor(v);
    return told ? rc : ed_error(rc);
}

static void step_begin(EdView *v, int goes_on)
{
    v->joined = (u8)(goes_on || v->join_next);
    v->join_next = 0;
    v->sug_link = v->sug_made = 0;
    if (v->extend) {
        v->extend = 0;
        ed_note(v, ED_CH_MODE);
    }
}

void ed_begin(EdView *v)
{
    step_begin(v, 0);
}

/* 1 if typing of this kind continues where it was. Moving the cursor ends a
 * burst, and so does any other change of the document. */
static int burst_on(const EdView *v, u8 kind)
{
    return v->burst == kind && v->burst_rev == doc_revision(v->doc) &&
           v->cur == v->anchor;
}

static void burst_note(EdView *v, u8 kind, int went_on)
{
    v->burst = kind;
    v->burst_n = (u8)(went_on ? GUS_MIN(v->burst_n + 1, 200) : 1);
    v->burst_rev = doc_revision(v->doc);
    v->quiet = 0;
}

void ed_join_next(EdView *v)
{
    v->join_next = 1;
}

/* Gives the mark of the paragraph that contains pos a new attribute. In
 * suggest mode that goes with what was put in before. */
int ed_set_mark(EdView *v, u32 pos, u16 attr)
{
    pos = tx_para_end(v->t, pos);
    if (v->suggest) {
        v->sug_link = v->sug_made;
        return ed_sug_format(v, pos, pos + 1, TXP_MASK, attr, 1);
    }
    return ed_apply(v, tx_op_pattr(ed_op, ED_OP_BUF, pos, 1, TXP_MASK, attr),
                 v->cur);
}

/* ================= deleting ================= */

/* Bits of TXA_FIRST for the character at `to` if from .. to-1 go: what is left
 * of a footnote or field is not to join the one before it. */
static u16 new_first(const TxStore *t, u32 from, u32 to)
{
    u16 attr = tx_attr(t, to), bits = 0;

    if (!(attr & (TXA_NOTE | TXA_FIELD)) || tx_char(t, to) == '\n')
        return 0;
    if ((attr & TXA_NOTE) && !(attr & TXA_NOTE_1) &&
        tx_part_start(t, to, TXA_NOTE) >= from)
        bits = TXA_NOTE_1;
    if ((attr & TXA_FIELD) && !(attr & TXA_FIELD_1) &&
        tx_part_start(t, to, TXA_FIELD) >= from)
        bits |= TXA_FIELD_1;
    return bits;
}

/* The operation that deletes n characters at pos. */
static u16 delete_op(EdView *v, u32 pos, u32 n, u16 bits)
{
    const u16 len = tx_op_delete(ed_op, ED_OP_BUF, pos, n);

    return bits == 0 ? len : tx_op_add_attr(ed_op, len, ED_OP_BUF, 1, bits, bits);
}

/* Removes from .. to-1 within the current step. A paragraph of which
 * something is left keeps its style when the next one joins it. */
int ed_remove_plain(EdView *v, u32 from, u32 to)
{
    u16 first = 0, last = 0, bits;
    u32 n;
    int rc = GE_OK;

    to = GUS_MIN(to, ed_last(v));
    if (from >= to)
        return GE_OK;
    if (to - from > LONG_CHANGE)
        v->hold = 1;
    if (v->suggest)
        return ed_sug_remove(v, from, to, 0);
    if (tx_para_end(v->t, from) < to && tx_para_start(v->t, from) < from) {
        first = tx_para_attr(v->t, from);
        last = tx_para_attr(v->t, to);
    }
    bits = new_first(v->t, from, to);
    /* From the end, so that undo ends with the cursor there. */
    while (rc == GE_OK && to > from) {
        n = GUS_MIN(to - from, TX_OP_SPAN);
        to -= n;
        rc = ed_apply(v, delete_op(v, to, n, (u16)(to == from ? bits : 0)), to);
    }
    if (rc == GE_OK && ((first ^ last) & TXP_MASK) != 0)
        rc = ed_set_mark(v, from, first);
    return rc;
}

int ed_delete_range(EdView *v, u32 from, u32 to)
{
    if (!ed_can_edit(v))
        return GE_PERM;
    step_begin(v, 0);
    return ed_finish(v, ed_remove_range(v, from, to));
}

int ed_step(EdView *v)
{
    u32 from, to;

    step_begin(v, 0);
    return ed_get_selection(v, &from, &to) ? ed_remove_range(v, from, to)
                                           : GE_OK;
}

/* Backspace and Delete without a selection. */
static int delete_char(EdView *v, u32 pos, u8 kind)
{
    int on = burst_on(v, kind) && v->burst_n < BURST_DELETE, rc;
    const u8 was = ed_tall(v, tx_para_attr(v->t, v->cur));
    u32 para, from = 0, to = 0;
    u8 ch;

    if (was)
        (void)ed_cell(v, v->cur, &from, &to);
    rc = ed_delete_edge(v, kind == BU_BACK, &para);
    if (rc == 2) {
        step_begin(v, 0);
        rc = ed_finish(v, ed_remove_para(v, para));
        if (kind == BU_BACK && rc == GE_OK && para > 0 && !v->suggest &&
            (was == 0 || was == ED_ROW))
            ed_move(v, ed_snap(v, para - 1, 0), 0);
        return rc;
    }
    if (rc == 1)
        return GE_OK;
    step_begin(v, on);
    if (v->suggest) {
        /* What is marked already is passed over. */
        pos = kind == BU_BACK ? ed_sug_skip(v, pos + 1, 1)
                              : ed_sug_skip(v, pos, 0);
        /* It ends at the edge of a cell. */
        if (was)
            pos = kind == BU_BACK ? GUS_MAX(pos, from) : GUS_MIN(pos, to);
        if (was ? pos == (kind == BU_BACK ? from : to)
                : kind == BU_BACK ? pos == 0 : pos >= ed_last(v)) {
            v->cur = v->anchor = pos;
            v->cy = -1;
            rc = GE_OK;
            burst_note(v, kind, on);
            return ed_finish(v, rc);
        }
        pos -= kind == BU_BACK;
    }
    /* A tag like {u+0141} goes as the one character that it is. */
    ch = tx_char(v->t, pos);
    to = pos + 1;
    if (ch == '{')
        to = tx_tag_edge(v->t, to, 1);
    if (ch == '}')
        pos = tx_tag_edge(v->t, pos, 0);
    if (v->suggest)
        rc = ed_sug_remove(v, pos, to, kind == BU_BACK);
    else if (ch == '\n')
        rc = ed_remove_range(v, pos, to);
    else
        rc = ed_apply(v, delete_op(v, pos, to - pos, new_first(v->t, pos, to)),
                      pos);
    burst_note(v, kind, on);
    return ed_finish(v, rc);
}

int ed_backspace(EdView *v)
{
    u32 from, to;

    if (ed_get_selection(v, &from, &to))
        return ed_delete_range(v, from, to);
    if (!ed_can_edit(v))
        return GE_PERM;
    return delete_char(v, v->cur - 1, BU_BACK);
}

int ed_delete(EdView *v)
{
    u32 from, to;

    if (ed_get_selection(v, &from, &to))
        return ed_delete_range(v, from, to);
    if (!ed_can_edit(v))
        return GE_PERM;
    return delete_char(v, v->cur, BU_DEL);
}

/* ================= typing ================= */

#define SPECIAL (TXA_NOTE | TXA_FIELD | TXA_FIRST | TXA_RAW | TXA_SUG)

/* Typing goes on with the attribute before the cursor. Footnotes, fields and
 * the like are only typed into from inside, suggested insertions, too. */
u16 ed_typing_attr(EdView *v)
{
    u16 before = 0, after = 0;
    u32 pos = GUS_MIN(v->cur, v->anchor);
    u8 a = '\n', b = '\n';

    if (v->tattr_ok)
        return v->tattr;
    if (pos != v->cur || v->anchor != v->cur) {
        /* What replaces a selection looks like its beginning. */
        (void)tx_run(v->t, pos, &b, 1, &after);
        v->tattr = (u16)(b == '\n' ? 0 : after & ~SPECIAL);
        /* In the middle of a footnote it does not part that in two. */
        if ((after & (TXA_NOTE | TXA_NOTE_1)) == TXA_NOTE && b != '\n' &&
            tx_part_end(v->t, pos, TXA_NOTE) > GUS_MAX(v->cur, v->anchor))
            v->tattr |= TXA_NOTE;
        return v->tattr;
    }
    if (pos > 0)
        (void)tx_run(v->t, pos - 1, &a, 1, &before);
    if (a == '\n' || (before & SPECIAL)) {
        (void)tx_run(v->t, pos, &b, 1, &after);
        if (b == '\n')
            after = 0;
        /* Where the next one begins is not inside. */
        if (after & TXA_NOTE_1)
            after &= (u16)~(TXA_NOTE | TXA_FIELD);
        if (after & TXA_FIELD_1)
            after &= (u16)~TXA_FIELD;
        if (a == '\n')
            before = (u16)(after & ~SPECIAL);
        else
            before = (u16)(before & (~SPECIAL | after));
    }
    v->tattr = before = (u16)(before & ~(TXA_SUG_DEL | TXA_FIRST));
    v->tattr_ok = 1;
    return before;
}

/* 1, telling the user, if the cursor is at an object. */
static int at_object(EdView *v)
{
    u8 kind;

    /* Objects have styles that are not built in. Most documents have none, and
     * looking for the end of the paragraph takes a tenth of what a key may. */
    if (tx_style_name(v->tx, TXS_USER) == NULL)
        return 0;
    kind = ed_tall(v, tx_para_attr(v->t, v->cur));
    if (kind != ED_OBJECT && kind != ED_DEF)
        return 0;
    /* An empty one may be a text from now on. */
    if (kind == ED_OBJECT && tx_char(v->t, v->cur) == '\n' &&
        v->hooks.object(v->hooks.ctx, v, tx_style_name(v->tx, (int)
                        (tx_para_attr(v->t, v->cur) & TXP_STYLE)), v->cur, -1,
                        NULL, 0) == 0)
        return 0;
    tui_status_msg(tui_str(STR_ED_OBJECT));
    return 1;
}

int ed_type(EdView *v, u8 ch)
{
    u32 from, to;
    u16 attr, n;
    int on, over = v->overtype, rc = GE_OK;

    if (!ed_can_edit(v))
        return GE_PERM;
    attr = ed_typing_attr(v);
    on = burst_on(v, BU_TYPE) &&
         !(v->burst_n >= BURST_WORDS && v->blank && ch != ' ');
    step_begin(v, on);
    if (ed_get_selection(v, &from, &to)) {
        rc = ed_remove_range(v, from, to);
        over = 0;
    }
    if (rc == GE_OK && at_object(v))
        return ed_finish(v, GE_CANCEL);
    if (over && (ed_cell(v, v->cur, &from, &to)
                             ? v->cur >= to : tx_char(v->t, v->cur) == '\n'))
        over = 0;               /* nothing to go over */
    if (over && v->suggest && rc == GE_OK)
        rc = ed_sug_over(v);
    if (rc == GE_OK && v->suggest) {
        n = tx_op_insert(ed_op, ED_OP_BUF, v->cur, &ch, 1,
                         (u16)((attr & ~TXA_SUG) | TXA_SUG_INS));
        n = ed_sug_claim(v, ed_op, n, ED_OP_BUF, v->cur, 1);
        rc = n > 0 ? ed_apply(v, n, v->cur + 1) : GE_CANCEL;
    } else if (rc == GE_OK) {
        if (over) {             /* the character here goes */
            n = tx_op_delete(ed_op, ED_OP_BUF, v->cur,
                             tx_tag_edge(v->t, v->cur + 1, 1) - v->cur);
            n = tx_op_add_insert(ed_op, n, ED_OP_BUF, &ch, 1, attr);
        } else {
            n = tx_op_insert(ed_op, ED_OP_BUF, v->cur, &ch, 1, attr);
        }
        rc = ed_apply(v, n, v->cur + 1);
    }
    if (rc == GE_OK) {
        v->tattr = attr;
        v->tattr_ok = 1;
        burst_note(v, BU_TYPE, on);
        v->blank = (u8)(ch == ' ');
    }
    return ed_finish(v, rc);
}

static int is_heading(u16 style)
{
    return (style >= TXS_H1 && style <= TXS_H4) || style == TXS_TITLE ||
           style == TXS_CAPTION;
}

#define WITH_STYLE(a, s) ((u16)(((a) & ~TXP_STYLE) | (s)))

static int is_inserted(const EdView *v, u32 pos)
{
    return (tx_attr(v->t, pos) & (tx_char(v->t, pos) == '\n'
                                  ? TXP_SUG_INS : TXA_SUG_INS)) != 0;
}

/* The part before the cursor gets the new mark, the rest keeps the old one:
 * each may have to change its style. */
int ed_newline(EdView *v)
{
    u32 pos;
    u16 old, first, rest, attr, len;
    int rc, start, end, keep;

    if (!ed_can_edit(v))
        return GE_PERM;
    /* In a table it only goes on, also from a cell that Tab has selected. */
    if (ed_tall(v, tx_para_attr(v->t, v->cur)) == ED_ROW &&
        tx_para_start(v->t, v->cur) == tx_para_start(v->t, v->anchor)) {
        ed_begin(v);
        ed_put_at(v, v->cur);
        return ed_row_enter(v);
    }
    keep = v->tattr_ok && v->cur == v->anchor;
    attr = v->tattr;
    rc = ed_step(v);
    if (rc == GE_OK && at_object(v))
        rc = GE_CANCEL;
    if (rc != GE_OK)
        return ed_finish(v, rc);
    if (ed_tall(v, tx_para_attr(v->t, v->cur)) == ED_ROW)
        return ed_row_enter(v);
    pos = v->cur;
    old = (u16)(tx_para_attr(v->t, pos) & TXP_MASK);
    start = pos == tx_para_start(v->t, pos);
    end = pos == tx_para_end(v->t, pos);
    if (start && end && ed_list_kind(v, old) != 0)
        return ed_finish(v, ed_set_mark(v, pos, WITH_STYLE(old, TXS_P)));
    first = old;
    rest = (u16)(old & ~TXP_BREAK);
    if (is_heading((u16)(old & TXP_STYLE))) {
        if (end)
            rest = TXS_P;
        else if (start)
            first = (u16)((old & TXP_BREAK) | TXS_P);
    } else if (end && (old & TXP_STYLE) == TXS_TH) {
        rest = WITH_STYLE(rest, TXS_TR);
    }
    /* Within what someone suggested to insert it is part of that. */
    if (v->suggest || (pos > 0 && is_inserted(v, pos - 1) &&
                       is_inserted(v, pos)))
        first |= TXP_SUG_INS;
    len = tx_op_insert(ed_op, ED_OP_BUF, pos, (const u8 *)"\n", 1, first);
    if (v->suggest)
        len = ed_sug_claim(v, ed_op, len, ED_OP_BUF, pos, 1);
    rc = len > 0 ? ed_apply(v, len, pos + 1) : GE_CANCEL;
    if (rc == GE_OK && rest != old)
        rc = ed_set_mark(v, pos + 1, rest);
    if (keep) {
        v->tattr = attr;
        v->tattr_ok = 1;
    } else {
        v->tattr_ok = 0;
    }
    return ed_finish(v, rc);
}

/* ================= putting in text ================= */

void ed_ins_begin(EdIns *in, EdView *v)
{
    in->v = v;
    in->pos = v->cur;
    in->added = in->len = 0;
    in->brk = (u8)((tx_para_attr(v->t, v->cur) & TXP_BREAK) != 0);
    in->marks = in->below = 0;
    in->cells = (u8)(ed_tall(v, tx_para_attr(v->t, v->cur)) == ED_ROW);
    if (in->cells)
        (void)tx_cell_at(v->t, v->cur, &in->col);
    in->rc = at_object(v) ? GE_CANCEL : GE_OK;
}

static void ins_flush(EdIns *in)
{
    if (in->rc != GE_OK || in->added == 0)
        return;
    if (in->v->suggest) {
        in->len = ed_sug_claim(in->v, ed_op, in->len, ED_OP_BUF, in->pos,
                               in->added);
        if (in->len == 0) {
            in->rc = GE_CANCEL;
            return;
        }
    }
    in->rc = ed_apply(in->v, in->len, in->pos + in->added);
    in->pos += in->added;
    in->added = in->len = 0;
}

/* The same into cells: the text goes in as it comes, between TABs. */
static void add_cells(EdIns *in, const u8 *text, u16 n, u16 attr)
{
    const u8 *tab;
    u16 k;

    while (n > 0 && in->rc == GE_OK) {
        if (in->below || *text == '\t') {
            ins_flush(in);
            if (in->rc == GE_OK)
                ed_ins_cell(in, (u8)(in->below ? '\n' : '\t'));
            if (in->below) {
                in->below = 0;
                continue;
            }
            text++;
            n--;
            continue;
        }
        if (*text == '\n') {
            in->below = 1;      /* if something follows */
            return;
        }
        tab = (const u8 *)memchr(text, '\t', n);
        k = tab != NULL ? (u16)(tab - text) : n;
        in->cells = 0;
        ed_ins_add(in, text, k, attr);
        in->cells = 1;
        text += k;
        n = (u16)(n - k);
    }
}

void ed_ins_add(EdIns *in, const u8 *text, u16 n, u16 attr)
{
    const u16 cap = (u16)(in->v->suggest ? ED_OP_BUF - CLAIM : ED_OP_BUF);
    u16 k, len;

    if (in->cells) {
        add_cells(in, text, n, attr);
        return;
    }
    if (in->v->suggest)
        attr = *text == '\n' ? (u16)((attr & TXP_MASK) | TXP_SUG_INS)
                             : (u16)((attr & ~TXA_SUG) | TXA_SUG_INS);
    if (n > 0 && *text == '\n') {
        if (in->brk && !in->marks)
            attr |= TXP_BREAK;
        in->marks = 1;
    }
    while (n > 0 && in->rc == GE_OK) {
        k = (u16)GUS_MIN(n, TX_OP_SPAN);
        len = in->len;
        if (in->added == 0 && in->pos > 0)
            len = tx_op_add_retain(ed_op, 0, cap, in->pos);
        len = tx_op_add_insert(ed_op, len, cap, text, k, attr);
        if (len == 0) {
            ins_flush(in);      /* full: again in the next operation */
            continue;
        }
        in->len = len;
        in->added = (u16)(in->added + k);
        text += k;
        n = (u16)(n - k);
    }
}

int ed_ins_end(EdIns *in)
{
    EdView *v = in->v;

    ins_flush(in);
    if (in->rc == GE_OK && in->brk && in->marks)
        in->rc = ed_set_mark(v, v->cur, (u16)(tx_para_attr(v->t, v->cur) &
                                           ~TXP_BREAK));
    v->tattr_ok = 0;
    return ed_finish(v, in->rc);
}

/* 1 if from .. to-1 is text of one cell, or of a part of it, that looks the
 * same: none of it in a field or an unknown mark, and all or none in one footnote
 * and in a suggested insertion. */
static int is_even(EdView *v, u32 from, u32 to)
{
    const u32 begin = from;
    u16 a = 0, was = 0, n;
    u32 x, end;

    if (ed_tall(v, tx_para_attr(v->t, from)) == ED_ROW) {
        if (ed_cell(v, from, &x, &end) == 0)
            return 0;
    } else {
        end = tx_para_end(v->t, from);
    }
    if (to > end)
        return 0;
    for (; from < to; from += n, was = a) {
        n = tx_run(v->t, from, NULL, (u16)GUS_MIN(to - from, 1000), &a);
        if ((a & (TXA_FIELD | TXA_RAW | TXA_SUG_DEL)) ||
            (from > begin && (((a ^ was) & (TXA_NOTE | TXA_SUG_INS)) ||
                              (a & TXA_NOTE_1))))
            return 0;
    }
    return 1;
}

/* Puts text in place of from .. to-1 so that it is where that was: in the same
 * footnote, suggestion and comment, be it all there is of it. For this only what
 * differs is changed, and something that was there goes last. */
static int put_within(EdView *v, u32 from, u32 to, const u8 *text, u16 n)
{
    const u32 end = from + n;
    u16 behind = 1, attr;
    int rc = GE_OK;

    /* No part of a tag like {u+0141}: somebody else may be changing it too. */
    while (to - from > 1 && n > 0 && *text != '{' &&
           tx_char(v->t, from) == *text) {
        from++;
        text++;
        n--;
        behind = 0;             /* there is text of it in front */
    }
    while (to - from > 1 && n > 0 && text[n - 1] != '}' &&
           tx_char(v->t, to - 1) == text[n - 1]) {
        to--;
        n--;
    }
    attr = (u16)(tx_attr(v->t, from) & ~TXA_FIRST);
    step_begin(v, 0);
    if (n > 0)
        rc = ed_apply(v, tx_op_insert(ed_op, ED_OP_BUF, from + behind, text, n,
                                      attr), from + behind + n);
    if (rc == GE_OK)
        rc = ed_remove_plain(v, from + behind + n, to + n);
    if (rc == GE_OK && behind)
        rc = ed_remove_plain(v, from, from + 1);
    if (rc == GE_OK)
        v->cur = v->anchor = end;
    v->cy = -1;
    v->tattr_ok = 0;
    return ed_finish(v, rc);
}

int ed_replace_selection(EdView *v, const u8 *text, u16 n, u16 attr)
{
    EdIns in;
    const u8 *p;
    u16 pattr, k;
    u32 from, to;
    int rc;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (attr == ED_ATTR_KEEP) {
        attr = ed_typing_attr(v);
        if (n > 0 && n < ED_OP_BUF / 2 && ed_get_selection(v, &from, &to) &&
            memchr(text, '\n', n) == NULL && memchr(text, '\t', n) == NULL &&
            is_even(v, from, to)) {
            if (!v->suggest)
                return at_object(v) ? GE_CANCEL
                                    : put_within(v, from, to, text, n);
            attr |= tx_attr(v->t, from) & TXA_NOTE;
        }
    }
    if (n > LONG_CHANGE)
        v->hold = 1;
    rc = ed_step(v);
    if (rc != GE_OK)
        return ed_finish(v, rc);
    pattr = (u16)(tx_para_attr(v->t, v->cur) & TXP_MASK & ~TXP_BREAK);
    ed_ins_begin(&in, v);
    while (n > 0) {
        if (*text == '\n') {
            k = 1;
        } else {
            p = (const u8 *)memchr(text, '\n', n);
            k = p != NULL ? (u16)(p - text) : n;
        }
        ed_ins_add(&in, text, k, *text == '\n' ? pattr : attr);
        text += k;
        n = (u16)(n - k);
    }
    return ed_ins_end(&in);
}

int ed_type_tag(EdView *v, const char *tag)
{
    const u16 n = (u16)strlen(tag);
    const int on = burst_on(v, BU_TYPE);
    u32 from, to;
    u16 attr;
    EdIns in;
    int rc, over;

    if (!ed_can_edit(v))
        return GE_PERM;
    attr = ed_typing_attr(v);
    over = v->overtype && !ed_get_selection(v, &from, &to) &&
           !(ed_cell(v, v->cur, &from, &to) ? v->cur >= to
             : tx_char(v->t, v->cur) == '\n');
    step_begin(v, on);
    rc = ed_get_selection(v, &from, &to) ? ed_remove_range(v, from, to) : GE_OK;
    if (rc != GE_OK)
        return ed_finish(v, rc);
    ed_ins_begin(&in, v);
    if (in.rc == GE_OK && over)
        in.rc = v->suggest ? ed_sug_over(v)
            : ed_remove_range(v, v->cur, tx_tag_edge(v->t, v->cur + 1, 1));
    ed_ins_add(&in, (const u8 *)tag, n, attr);      /* one insertion: whole */
    rc = ed_ins_end(&in);
    if (rc == GE_OK) {
        v->tattr = attr;
        v->tattr_ok = 1;
        burst_note(v, BU_TYPE, on);
        v->blank = 0;
    }
    return rc;
}

/* ================= attributes ================= */

/* Changes attributes of from .. to-1, on the paragraph marks or on the other
 * characters, in as many operations as it takes. Stretches that are as
 * wanted are left alone. */
static int change_attr(EdView *v, u32 from, u32 to, u16 mask, u16 value,
                       int on_marks)
{
    u32 pos, end, len;
    u16 n, runs, a;
    int rc = GE_OK, differs;
    u8 ch;

    if (to - from > LONG_CHANGE)
        v->hold = 1;
    if (v->suggest)
        return ed_sug_format(v, from, to, mask, value, on_marks);
    while (from < to && rc == GE_OK) {
        end = GUS_MIN(to, from + TX_OP_SPAN);
        differs = 0;
        for (pos = from, runs = 0; pos < end && runs < RUN_SPAN; runs++) {
            n = tx_run(v->t, pos, &ch, 1, &a);
            if (n == 0)
                break;
            if ((ch == '\n') == on_marks && (a & mask) != value)
                differs = 1;
            if (ch != '\n')
                n = tx_run(v->t, pos, NULL, (u16)(end - pos), &a);
            pos += n;
        }
        len = pos - from;
        if (len == 0)
            break;
        if (differs)
            rc = apply_still(v, on_marks ?
                tx_op_pattr(ed_op, ED_OP_BUF, from, len, mask, value) :
                tx_op_attr(ed_op, ED_OP_BUF, from, len, mask, value));
        from = pos;
    }
    return rc;
}

/* 1 if every character of the range has the bit (and there is one). */
static int all_have(EdView *v, u32 from, u32 to, u16 bit)
{
    u16 n, a;
    u8 ch;
    int any = 0;

    while (from < to) {
        (void)tx_run(v->t, from, &ch, 1, &a);
        n = 1;
        if (ch != '\n') {
            if (!(a & bit))
                return 0;
            any = 1;
            n = tx_run(v->t, from, NULL, (u16)GUS_MIN(to - from, 0x7FFF), &a);
        }
        from += n;
    }
    return any;
}

int ed_toggle_attr(EdView *v, u16 bit)
{
    u32 from, to;
    u16 mask = bit, value;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (bit & (TXA_SUPER | TXA_SUB))
        mask = TXA_SUPER | TXA_SUB;     /* one or the other */
    if (!ed_get_selection(v, &from, &to)) {
        value = (u16)(ed_typing_attr(v) & bit ? 0 : bit);
        v->tattr = (u16)((v->tattr & ~mask) | value);
        v->tattr_ok = 1;
        ed_note(v, ED_CH_MODE);
        return GE_OK;
    }
    value = (u16)(all_have(v, from, to, bit) ? 0 : bit);
    step_begin(v, 0);
    return ed_finish(v, change_attr(v, from, to, mask, value, 0));
}

int ed_plain(EdView *v)
{
    u16 mask = TXA_BOLD | TXA_ITALIC | TXA_UNDER | TXA_SUPER | TXA_SUB |
               TXA_MONO | TXA_STRIKE;
    u32 from, to;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (!ed_get_selection(v, &from, &to)) {
        v->tattr = (u16)(ed_typing_attr(v) & ~mask);
        v->tattr_ok = 1;
        ed_note(v, ED_CH_MODE);
        return GE_OK;
    }
    step_begin(v, 0);
    return ed_finish(v, change_attr(v, from, to, mask, 0, 0));
}

/* ED_OBJECT or ED_ROW if a paragraph is one, which another style would make
 * visible code of; else 0. */
static int no_style(EdView *v, u32 from, u32 to, u16 style)
{
    int i;
    u16 a;

    for (i = 0; i < 500 && from <= to; i++) {
        from = tx_para_end(v->t, from);
        a = tx_attr(v->t, from++);
        if (ed_tall(v, a) && !(tx_is_row(a) && tx_is_row(style)))
            return ed_tall(v, a);
    }
    return 0;
}

int ed_set_para(EdView *v, u16 mask, u16 value)
{
    u32 from, to;
    int no;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (v->cur == v->anchor && (mask == TXP_ALIGN) &&
        ed_tall(v, tx_para_attr(v->t, v->cur)) == ED_ROW)
        return ed_table_command(v, value == TXP_ALIGN_LEFT ? CMD_PARA_LEFT
                                : value == TXP_ALIGN_CENTER ? CMD_PARA_CENTER
                                : value == TXP_ALIGN_RIGHT ? CMD_PARA_RIGHT
                                : CMD_PARA_ALIGN);
    if (ed_get_selection(v, &from, &to))
        to--;                   /* one that only begins there is not meant */
    no = mask & TXP_STYLE ? no_style(v, from, to, (u16)(value & mask)) : 0;
    if (no) {
        tui_status_msg(tui_str(no == ED_ROW ? STR_ED_ROW_STYLE
                                            : STR_ED_NOT_HERE));
        return GE_UNSUPPORTED;
    }
    step_begin(v, 0);
    return ed_finish(v, change_attr(v, tx_para_end(v->t, from),
                                 tx_para_end(v->t, to) + 1, mask,
                                 (u16)(value & mask), 1));
}

int ed_set_style(EdView *v, int style_id)
{
    if (tx_style_name(v->tx, style_id) == NULL)
        return GE_NOTFOUND;
    return ed_set_para(v, TXP_STYLE, (u16)style_id);
}

/* ================= undo ================= */

/* The cursor goes to where text changed (edview.c). If only attributes did,
 * it stays as long as the change can be seen. */
static int undo_redo(EdView *v, int (*fn)(Doc *d), u16 none)
{
    int rc, kind;

    if (!ed_can_edit(v))
        return GE_PERM;
    v->burst = BU_NONE;
    v->undoing = 1;
    v->undo_at = v->cur;        /* the step may change nothing we see */
    rc = fn(v->doc);
    kind = v->undoing;
    v->undoing = 0;
    if (rc == GE_NOTFOUND) {
        tui_status_msg(tui_str(none));
        return rc;
    }
    if (rc == GE_OK && kind == 1 && v->row != NULL) {
        ed_fix(v);
        if (ed_row_at(v, v->undo_at) < 0)
            v->cur = v->anchor = v->undo_at;
    }
    v->cy = -1;
    rc = ed_finish(v, rc);
    ed_note(v, ED_CH_UNDO);
    return rc;
}

int ed_undo(EdView *v)
{
    return undo_redo(v, doc_undo, STR_ED_NO_UNDO);
}

int ed_redo(EdView *v)
{
    return undo_redo(v, doc_redo, STR_ED_NO_REDO);
}
