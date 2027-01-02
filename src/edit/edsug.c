/* edsug.c -- suggest mode (WR-14): what a change becomes there, and accepting
 * and rejecting. The work on the text is that of gustext's tx_sug_*(). */
#include "ed_int.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusres.h"
#include <string.h>

#define KEEP 8                  /* insertions that end at one place */

void ed_set_suggest(EdView *v, const char *author)
{
    v->suggest = (u8)(author != NULL);
    gus_strlcpy(v->author, author != NULL ? author : "", sizeof v->author);
    v->burst = BU_NONE;
    v->tattr_ok = 0;
    if (v->w != NULL)
        ed_put_cursor(v);
    ed_note(v, ED_CH_MODE);
}

void ed_no_suggestions(EdView *v)
{
    v->no_sug = 1;
}

int ed_suggesting(const EdView *v)
{
    return v->suggest;
}

/* ================= operations ================= */

/* Applies an operation of gustext's as part of the current step. */
static int emit(void *ctx, const u8 *op, u16 n)
{
    EdView *v = (EdView *)ctx;
    int rc = n == 0 ? GE_TOOBIG
                    : doc_apply(v->doc, op, n, v->joined ? DOC_JOIN : 0);

    if (rc == GE_OK)
        v->joined = 1;
    return rc;
}

void ed_sug_begin(EdView *v, TxSug *s)
{
    s->d = v->tx;
    s->emit = emit;
    s->ctx = v;
    s->author = v->author;
    s->time = os_time();
    s->link = v->sug_link;
    s->made = 0;
}

/* Says why nothing could be suggested if it is the number of them. */
static int check(EdView *v, int rc)
{
    if (rc == GE_TOOBIG && tx_cmt_count(v->tx) >= TXC_MAX) {
        tui_status_msg(tui_str(STR_ED_SUG_FULL));
        return GE_CANCEL;
    }
    return rc;
}

/* Puts the cursor somewhere after a change; what ends the change shows it. */
void ed_put_at(EdView *v, u32 pos)
{
    if (v->cur != v->anchor)
        ed_inval_range(v, GUS_MIN(v->cur, v->anchor),
                       GUS_MAX(v->cur, v->anchor) + 1);
    if (v->cur != pos || v->anchor != pos) {
        v->cur = v->anchor = pos;
        v->cy = -1;
    }
}

int ed_sug_remove(EdView *v, u32 from, u32 to, int front)
{
    TxSug s;
    u32 end;
    int rc;

    ed_sug_begin(v, &s);
    rc = tx_sug_delete(&s, from, to, &end);
    v->sug_link = s.made;
    ed_put_at(v, front ? GUS_MIN(from, end) : end);
    v->tattr_ok = 0;
    return check(v, rc);
}

u32 ed_sug_skip(const EdView *v, u32 pos, int back)
{
    const u32 last = ed_last(v);
    u32 at;

    for (; back ? pos > 0 : pos < last; pos = back ? pos - 1 : pos + 1) {
        at = back ? pos - 1 : pos;
        if (!(tx_attr(v->t, at) &
              (tx_char(v->t, at) == '\n' ? TXP_SUG_DEL : TXA_SUG_DEL)))
            break;
    }
    return pos;
}

int ed_sug_over(EdView *v)
{
    const u32 pos = v->cur, at = ed_sug_skip(v, pos, 0);
    int rc = GE_OK;

    if (tx_char(v->t, at) != '\n')
        rc = ed_sug_remove(v, at, tx_tag_edge(v->t, at + 1, 1), 1);
    v->cur = v->anchor = pos;
    v->cy = -1;
    return rc;
}

int ed_sug_format(EdView *v, u32 from, u32 to, u16 mask, u16 value,
                  int on_marks)
{
    TxSug s;

    ed_sug_begin(v, &s);
    return check(v, tx_sug_format(&s, from, to, mask, value, on_marks));
}

u16 ed_sug_claim(EdView *v, u8 *op, u16 len, u16 cap, u32 pos, u16 n)
{
    TxSug s;

    ed_sug_begin(v, &s);
    len = tx_sug_claim(&s, op, len, cap, pos, n);
    if (len == 0)
        (void)check(v, GE_TOOBIG);
    v->sug_link = 0;            /* it is with that now */
    v->sug_made = s.made;
    return len;
}

/* ================= changes by the host ================= */

int ed_settle(EdView *v, u16 id, int accept)
{
    TxSug s;
    int rc;

    if (!ed_can_edit(v))
        return GE_PERM;
    v->joined = v->join_next;
    v->join_next = 0;
    ed_sug_begin(v, &s);
    rc = tx_sug_settle(&s, id, accept, 1);
    v->burst = BU_NONE;
    if (!v->hold && v->cy < 0)
        ed_locate(v);
    return rc;
}

int ed_change_text(EdView *v, u32 from, u32 to, const u8 *text, u16 n,
                   u16 attr, u32 *end)
{
    TxSug s;
    u8 *op;
    u16 len;
    int rc;

    *end = to;
    if (!ed_can_edit(v))
        return GE_PERM;
    v->joined = v->join_next;
    v->join_next = 0;
    ed_sug_begin(v, &s);
    s.link = 0;
    rc = tx_sug_delete(&s, from, to, end);
    if (rc == GE_OK && n > 0) {
        op = (u8 *)mem_palloc((u16)(n + 200));
        if (op == NULL)
            return ed_error(GE_NOMEM);
        s.link = s.made;
        len = tx_op_insert(op, (u16)(n + 200), *end, text, n,
                           (u16)((attr & ~TXA_SUG) | TXA_SUG_INS));
        rc = emit(v, op, tx_sug_claim(&s, op, len, (u16)(n + 200), *end, n));
        mem_pfree(op);
        if (rc == GE_OK)
            *end += n;
    }
    return check(v, rc);
}

int ed_para_set(EdView *v, u32 pos, u16 mask, u16 value)
{
    u8 op[32];
    const u32 end = tx_para_end(v->t, pos);

    if (v->suggest) {
        v->sug_link = 0;
        return ed_sug_format(v, end, end + 1, mask, value, 1);
    }
    return emit(v, op, tx_op_pattr(op, sizeof op, end, 1, mask, value));
}

int ed_change_para(EdView *v, u32 pos, u16 mask, u16 value)
{
    if (!ed_can_edit(v))
        return GE_PERM;
    v->joined = v->join_next;
    v->join_next = 0;
    return ed_para_set(v, pos, mask, value);
}

/* ================= pasting what has suggestions ================= */

/* Lists the insertions that end at pos: text put in there directly is not to
 * become part of them, whatever it is. */
static int ends_at(const TxDoc *d, u32 pos, u16 *id, u32 *from)
{
    TxComment c;
    u32 a, b;
    int i = 0, k, n = 0;

    while (n < KEEP && (k = tx_sug_near(d, pos > 0 ? pos - 1 : 0, pos + 1, &i,
                                        &a, &b)) >= 0)
        if (b == pos && tx_cmt_get(d, k, &c) == GE_OK &&
            (c.flags & TXC_INS)) {
            id[n] = c.id;
            from[n++] = a;
        }
    return n;
}

void ed_sug_paste_begin(EdView *v, EdPaste *p)
{
    p->pos = v->cur;
    p->n = tx_sug_count(v->tx) > 0 ? ends_at(v->tx, v->cur, p->id, p->from)
                                   : 0;
}

/* The suggestions of src, whose characters from .. to-1 were put in, come
 * along under new numbers. */
int ed_sug_paste_end(EdView *v, const EdPaste *p, const TxDoc *src, u32 from,
                     u32 to)
{
    u8 op[160];
    TxComment c;
    u16 last = 0, last_new = 0;
    int i, rc = GE_OK;

    for (i = 0; i < p->n && rc == GE_OK; i++)
        rc = emit(v, op, tx_op_add_anchor(op, 0, sizeof op, p->id[i],
                                          p->from[i], p->pos));
    for (i = 0; rc == GE_OK && tx_cmt_get(src, i, &c) == GE_OK; i++) {
        if (!(c.flags & TXC_SUG) || c.from >= to || c.to <= from ||
            tx_cmt_count(v->tx) >= TXC_MAX)
            continue;
        c.from = p->pos + (c.from > from ? c.from - from : 0);
        c.to = p->pos + GUS_MIN(c.to, to) - from;
        /* A replacement stays one: its halves have successive numbers. */
        c.parent = c.parent != 0 && c.parent == last ? last_new : 0;
        last = c.id;
        c.id = last_new = tx_cmt_new_id(v->tx);
        rc = c.id == 0 ? GE_NOIDS : emit(v, op, tx_op_cmt(op, sizeof op, &c));
    }
    return rc;
}
