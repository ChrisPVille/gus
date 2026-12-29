/* edtext.c -- changing the text. Every change is an operation given to
 * doc_apply(); the view follows in its listener (edview.c). */
#include "ed_int.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

#define OP_BUF 4096             /* bytes of one operation made here */
#define RUN_SPAN 700U           /* runs one attribute change covers: its
                                 * inverse takes up to 10 bytes for each and
                                 * must fit into TX_OP_MAX */
#define LONG_CHANGE 4096        /* characters worth holding the layout for */
#define BURST_WORDS 20          /* typed characters before a new word starts
                                 * an undo step */
#define BURST_DELETE 40
#define NO_CHAR 0xFFFFFFFFUL
#define CLAIM 400               /* room what is put in needs to become part of
                                 * a suggestion */

static u8 opbuf[OP_BUF];

/* ================= the basics ================= */

int ed_error(int rc)
{
    u16 s = rc == GE_NOMEM ? STR_ED_NOMEM : rc == GE_PERM ? STR_ED_READONLY :
            STR_ED_FAILED;

    if (rc != GE_OK)
        tui_status_msg(tui_str(s));
    return rc;
}

int ed_can_edit(EdView *v)
{
    if (!v->read_only && !doc_read_only(v->doc))
        return 1;
    (void)ed_error(GE_PERM);
    return 0;
}

/* Applies the operation of len bytes in opbuf as part of the current step;
 * the cursor goes to target. */
static int apply(EdView *v, u16 len, u32 target)
{
    int rc;

    if (len == 0)
        return GE_TOOBIG;
    v->self = 1;
    v->target = target;
    rc = doc_apply(v->doc, opbuf, len, v->joined ? DOC_JOIN : 0);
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
    rc = doc_apply(v->doc, opbuf, len, v->joined ? DOC_JOIN : 0);
    if (rc == GE_OK)
        v->joined = 1;
    return rc;
}

/* Shows the result of a change and tells the user of an error. */
static int finish(EdView *v, int rc)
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
static int set_mark(EdView *v, u32 pos, u16 attr)
{
    pos = tx_para_end(v->t, pos);
    if (v->suggest) {
        v->sug_link = v->sug_made;
        return ed_sug_format(v, pos, pos + 1, TXP_MASK, attr, 1);
    }
    return apply(v, tx_op_pattr(opbuf, OP_BUF, pos, 1, TXP_MASK, attr),
                 v->cur);
}

/* ================= deleting ================= */

/* Removes from .. to-1 within the current step. A paragraph of which
 * something is left keeps its style when the next one joins it. */
static int remove_range(EdView *v, u32 from, u32 to)
{
    u16 first = 0, last = 0;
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
    /* From the end, so that undo ends with the cursor there. */
    while (rc == GE_OK && to > from) {
        n = GUS_MIN(to - from, TX_OP_SPAN);
        to -= n;
        rc = apply(v, tx_op_delete(opbuf, OP_BUF, to, n), to);
    }
    if (rc == GE_OK && ((first ^ last) & TXP_MASK) != 0)
        rc = set_mark(v, from, first);
    return rc;
}

int ed_delete_range(EdView *v, u32 from, u32 to)
{
    if (!ed_can_edit(v))
        return GE_PERM;
    step_begin(v, 0);
    return finish(v, remove_range(v, from, to));
}

int ed_step(EdView *v)
{
    u32 from, to;

    step_begin(v, 0);
    return ed_get_selection(v, &from, &to) ? remove_range(v, from, to)
                                           : GE_OK;
}

/* Backspace and Delete without a selection. */
static int delete_char(EdView *v, u32 pos, u8 kind)
{
    int on = burst_on(v, kind) && v->burst_n < BURST_DELETE, rc;

    step_begin(v, on);
    if (v->suggest) {
        /* What is marked already is passed over. */
        pos = kind == BU_BACK ? ed_sug_skip(v, pos + 1, 1)
                              : ed_sug_skip(v, pos, 0);
        if (kind == BU_BACK ? pos == 0 : pos >= ed_last(v)) {
            v->cur = v->anchor = pos;
            v->cy = -1;
            rc = GE_OK;
        } else {
            pos -= kind == BU_BACK;
            rc = ed_sug_remove(v, pos, pos + 1, kind == BU_BACK);
        }
    } else if (tx_char(v->t, pos) == '\n')
        rc = remove_range(v, pos, pos + 1);
    else
        rc = apply(v, tx_op_delete(opbuf, OP_BUF, pos, 1), pos);
    burst_note(v, kind, on);
    return finish(v, rc);
}

int ed_backspace(EdView *v)
{
    u32 from, to;

    if (ed_get_selection(v, &from, &to))
        return ed_delete_range(v, from, to);
    if (!ed_can_edit(v))
        return GE_PERM;
    return v->cur > 0 ? delete_char(v, v->cur - 1, BU_BACK) : GE_OK;
}

int ed_delete(EdView *v)
{
    u32 from, to;

    if (ed_get_selection(v, &from, &to))
        return ed_delete_range(v, from, to);
    if (!ed_can_edit(v))
        return GE_PERM;
    return v->cur < ed_last(v) ? delete_char(v, v->cur, BU_DEL) : GE_OK;
}

/* ================= typing ================= */

#define SPECIAL (TXA_NOTE | TXA_FIELD | TXA_RAW | TXA_SUG)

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
        return v->tattr;
    }
    if (pos > 0)
        (void)tx_run(v->t, pos - 1, &a, 1, &before);
    if (a == '\n' || (before & SPECIAL)) {
        (void)tx_run(v->t, pos, &b, 1, &after);
        if (b == '\n')
            after = 0;
        if (a == '\n')
            before = (u16)(after & ~SPECIAL);
        else
            before = (u16)(before & (~SPECIAL | after));
    }
    v->tattr = before = (u16)(before & ~TXA_SUG_DEL);
    v->tattr_ok = 1;
    return before;
}

int ed_type(EdView *v, u8 ch)
{
    u32 from, to;
    u16 attr, n;
    int on, rc = GE_OK;

    if (!ed_can_edit(v))
        return GE_PERM;
    attr = ed_typing_attr(v);
    on = burst_on(v, BU_TYPE) &&
         !(v->burst_n >= BURST_WORDS && v->blank && ch != ' ');
    step_begin(v, on);
    if (ed_get_selection(v, &from, &to))
        rc = remove_range(v, from, to);
    else if (v->overtype && v->suggest)
        rc = ed_sug_over(v);
    else if (v->overtype && tx_char(v->t, v->cur) != '\n')
        from = to = NO_CHAR;    /* the character here goes */
    if (rc == GE_OK && v->suggest) {
        n = tx_op_insert(opbuf, OP_BUF, v->cur, &ch, 1,
                         (u16)((attr & ~TXA_SUG) | TXA_SUG_INS));
        n = ed_sug_claim(v, opbuf, n, OP_BUF, v->cur, 1);
        rc = n > 0 ? apply(v, n, v->cur + 1) : GE_CANCEL;
    } else if (rc == GE_OK) {
        if (to == NO_CHAR) {
            n = tx_op_delete(opbuf, OP_BUF, v->cur, 1);
            n = tx_op_add_insert(opbuf, n, OP_BUF, &ch, 1, attr);
        } else {
            n = tx_op_insert(opbuf, OP_BUF, v->cur, &ch, 1, attr);
        }
        rc = apply(v, n, v->cur + 1);
    }
    if (rc == GE_OK) {
        v->tattr = attr;
        v->tattr_ok = 1;
        burst_note(v, BU_TYPE, on);
        v->blank = (u8)(ch == ' ');
    }
    return finish(v, rc);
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
    keep = v->tattr_ok && v->cur == v->anchor;
    attr = v->tattr;
    rc = ed_step(v);
    if (rc != GE_OK)
        return finish(v, rc);
    pos = v->cur;
    old = (u16)(tx_para_attr(v->t, pos) & TXP_MASK);
    start = pos == tx_para_start(v->t, pos);
    end = pos == tx_para_end(v->t, pos);
    if (start && end && ed_list_kind(v, old) != 0)
        return finish(v, set_mark(v, pos, WITH_STYLE(old, TXS_P)));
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
    len = tx_op_insert(opbuf, OP_BUF, pos, (const u8 *)"\n", 1, first);
    if (v->suggest)
        len = ed_sug_claim(v, opbuf, len, OP_BUF, pos, 1);
    rc = len > 0 ? apply(v, len, pos + 1) : GE_CANCEL;
    if (rc == GE_OK && rest != old)
        rc = set_mark(v, pos + 1, rest);
    if (keep) {
        v->tattr = attr;
        v->tattr_ok = 1;
    } else {
        v->tattr_ok = 0;
    }
    return finish(v, rc);
}

/* ================= putting in text ================= */

void ed_ins_begin(EdIns *in, EdView *v)
{
    in->v = v;
    in->pos = v->cur;
    in->added = in->len = 0;
    in->brk = (u8)((tx_para_attr(v->t, v->cur) & TXP_BREAK) != 0);
    in->marks = 0;
    in->rc = GE_OK;
}

static void ins_flush(EdIns *in)
{
    if (in->rc != GE_OK || in->added == 0)
        return;
    if (in->v->suggest) {
        in->len = ed_sug_claim(in->v, opbuf, in->len, OP_BUF, in->pos,
                               in->added);
        if (in->len == 0) {
            in->rc = GE_CANCEL;
            return;
        }
    }
    in->rc = apply(in->v, in->len, in->pos + in->added);
    in->pos += in->added;
    in->added = in->len = 0;
}

void ed_ins_add(EdIns *in, const u8 *text, u16 n, u16 attr)
{
    const u16 cap = (u16)(in->v->suggest ? OP_BUF - CLAIM : OP_BUF);
    u16 k, len;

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
            len = tx_op_add_retain(opbuf, 0, cap, in->pos);
        len = tx_op_add_insert(opbuf, len, cap, text, k, attr);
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
        in->rc = set_mark(v, v->cur, (u16)(tx_para_attr(v->t, v->cur) &
                                           ~TXP_BREAK));
    v->tattr_ok = 0;
    return finish(v, in->rc);
}

int ed_replace_selection(EdView *v, const u8 *text, u16 n, u16 attr)
{
    EdIns in;
    const u8 *p;
    u16 pattr, k;
    int rc;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (attr == ED_ATTR_KEEP)
        attr = ed_typing_attr(v);
    if (n > LONG_CHANGE)
        v->hold = 1;
    rc = ed_step(v);
    if (rc != GE_OK)
        return finish(v, rc);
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
                tx_op_pattr(opbuf, OP_BUF, from, len, mask, value) :
                tx_op_attr(opbuf, OP_BUF, from, len, mask, value));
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
    return finish(v, change_attr(v, from, to, mask, value, 0));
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
    return finish(v, change_attr(v, from, to, mask, 0, 0));
}

int ed_set_para(EdView *v, u16 mask, u16 value)
{
    u32 from, to;

    if (!ed_can_edit(v))
        return GE_PERM;
    if (ed_get_selection(v, &from, &to))
        to--;                   /* one that only begins there is not meant */
    step_begin(v, 0);
    return finish(v, change_attr(v, tx_para_end(v->t, from),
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
    return finish(v, rc);
}

int ed_undo(EdView *v)
{
    return undo_redo(v, doc_undo, STR_ED_NO_UNDO);
}

int ed_redo(EdView *v)
{
    return undo_redo(v, doc_redo, STR_ED_NO_REDO);
}
