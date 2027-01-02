/* txsugv.c -- documents that are only looked at, printed or exported, as they
 * are without suggestions or with all of them accepted; and suggestions for a
 * comparison. These work on the model directly. */
#include "tx_int.h"
#include "guscore.h"
#include <string.h>

#define PIECE 1024U

/* The run at pos and whether it has one of the attributes c on characters or
 * p on paragraph marks. */
static u16 run_with(const TxStore *t, u32 pos, u16 c, u16 p, int *mark,
                    int *has, u16 *attr)
{
    u16 n = tx_run(t, pos, NULL, PIECE, attr);

    *mark = tx_char(t, pos) == '\n';
    *has = (*attr & (*mark ? p : c)) != 0;
    return n;
}

/* Takes out what has the attributes; if `keep`, a paragraph of which something
 * is left keeps its properties (see take_text in txsug.c). */
static int take_marked(TxStore *t, u16 c, u16 p, int keep)
{
    u32 pos = 0, line = 0;
    u16 n, attr, carry = 0;
    int mark, has, carried = 0, rc = GE_OK;

    while (pos < tx_len(t) && rc == GE_OK) {
        n = run_with(t, pos, c, p, &mark, &has, &attr);
        if (has && pos + n < tx_len(t)) {
            if (keep && mark && !carried && pos > line) {
                carried = 1;
                carry = attr;
            }
            rc = tx_delete(t, pos, n);
            continue;
        }
        if (mark) {
            if (carried && ((attr ^ carry) & TXP_MASK) != 0)
                rc = tx_set_pattr(t, pos, 1, TXP_MASK, carry);
            carried = 0;
            line = pos + 1;
        }
        pos += n;
    }
    return rc;
}

/* Takes back what format suggestions of `from` did, the newest first. */
static int old_formats(TxDoc *d, const TxDoc *from)
{
    TxComment c;
    u16 mask, value;
    int i, marks, rc = GE_OK;

    for (i = tx_cmt_count(from); i-- > 0 && rc == GE_OK; ) {
        (void)tx_cmt_get(from, i, &c);
        if (!(c.flags & TXC_FMT) || c.from == c.to ||
            !tx_sug_format_of(d, c.text, &mask, &value, &marks))
            continue;
        rc = marks ? tx_set_pattr(d->text, c.from, c.to - c.from, mask, value)
                   : tx_set_attr(d->text, c.from, c.to - c.from, mask, value);
    }
    return rc;
}

int tx_sug_view(TxDoc *d, const TxDoc *from, int view)
{
    TxStore *const t = d->text;
    int rc = GE_OK;

    if (view == TXV_SHOWN)
        return GE_OK;
    if (view == TXV_ORIGINAL)
        rc = old_formats(d, from);
    if (rc == GE_OK)
        rc = view == TXV_ORIGINAL ? take_marked(t, TXA_SUG_INS, TXP_SUG_INS, 0)
                                  : take_marked(t, TXA_SUG_DEL, TXP_SUG_DEL, 1);
    if (rc == GE_OK)
        rc = tx_set_attr(t, 0, tx_len(t), TXA_SUG, 0);
    if (rc == GE_OK)
        rc = tx_set_pattr(t, 0, tx_len(t), TXP_SUG, 0);
    tx_cmts_free(d);
    return rc;
}

int tx_sug_spell(TxDoc *d, const char *const mark[4])
{
    static const u16 bits[2][2] = {
        { TXA_SUG_INS, TXP_SUG_INS }, { TXA_SUG_DEL, TXP_SUG_DEL }
    };
    TxStore *const t = d->text;
    const char *s;
    u32 pos = 0;
    u16 n, attr;
    int is_mark, has, on, k, open = -1, rc = GE_OK;

    while (pos < tx_len(t) && rc == GE_OK) {
        n = run_with(t, pos, 0, 0, &is_mark, &has, &attr);
        /* A deletion of what is itself suggested counts as a deletion. */
        for (on = 1; on >= 0; on--)
            if (attr & bits[on][is_mark])
                break;
        for (k = 0; k < 2 && open != on && rc == GE_OK; k++) {
            s = k == 0 ? (open >= 0 ? mark[2 * open + 1] : "")
                       : (on >= 0 ? mark[2 * on] : "");
            if (*s != '\0')
                rc = tx_insert(t, pos, (const u8 *)s, (u16)strlen(s),
                               TXA_RAW);
            pos += strlen(s);
        }
        open = on;
        pos += n;
    }
    /* No suggestion is left that an end of a paragraph could belong to. */
    if (rc == GE_OK)
        rc = tx_set_pattr(t, 0, tx_len(t), TXP_SUG, 0);
    return rc;
}

/* ================= suggestions for text that has only the attributes === */

typedef struct Adopt {
    TxDoc *d;
    TxWho who;
    u16 last;                   /* the deletion made last, */
    u32 end;                    /* and where it ends */
} Adopt;

static int adopt_one(Adopt *a, u8 kind, u32 from, u32 to)
{
    u8 op[80];
    TxComment c;
    int rc;

    if (tx_cmt_count(a->d) >= TXC_MAX)
        return GE_TOOBIG;
    c.id = tx_cmt_new_id(a->d);
    c.parent = kind == TXC_INS && a->last != 0 && a->end == from ? a->last : 0;
    c.flags = kind;
    c.time = a->who.time;
    c.from = from;
    c.to = to;
    c.author = a->who.author;
    c.text = "";
    rc = tx_op_apply(a->d, op, tx_op_cmt(op, sizeof op, &c));
    a->last = kind == TXC_DEL ? c.id : 0;
    a->end = to;
    return rc;
}

static u16 the_same(void *ctx, u32 pos, u16 n, const TxWho **who)
{
    (void)pos;
    *who = (const TxWho *)ctx;
    return n;
}

int tx_sug_adopt(TxDoc *d, const char *author, u32 time)
{
    TxWho who;

    who.author = author;
    who.time = time;
    return tx_sug_adopt_by(d, the_same, &who);
}

int tx_sug_adopt_by(TxDoc *d, TxWhoFn who, void *ctx)
{
    const TxWho *w = NULL;
    const TxStore *t = d->text;
    Adopt a;
    u32 pos = 0, from = 0;
    u16 n, attr;
    u8 kind, open = 0;
    int mark, has, rc = GE_OK;

    a.d = d;
    memset(&a.who, 0, sizeof a.who);
    a.last = 0;
    a.end = 0;
    for (; rc == GE_OK && pos <= tx_len(t); pos += n) {
        kind = 0;
        n = 1;
        if (pos < tx_len(t)) {
            n = run_with(t, pos, TXA_SUG, TXP_SUG, &mark, &has, &attr);
            if (has)
                kind = attr & (mark ? TXP_SUG_DEL : TXA_SUG_DEL) ? TXC_DEL
                                                                 : TXC_INS;
            if (kind != 0 && tx_sug_at(d, pos, kind) >= 0)
                kind = 0;
        }
        if (kind != 0)
            n = who(ctx, pos, n, &w);
        if (kind == open &&
            (kind == 0 || (w->time == a.who.time &&
                           strcmp(w->author, a.who.author) == 0)))
            continue;
        if (open != 0)
            rc = adopt_one(&a, open, from, pos);
        open = kind;
        from = pos;
        if (kind != 0)
            a.who = *w;
    }
    return rc;
}

/* ================= following operations ================= */

int tx_op_ranges(const u8 *op, u16 n, u16 *i, u32 *from, u32 *to)
{
    const u8 *a, *b;
    u16 k = 0, na, nb;
    TxScan s;
    TxComp c;
    TxCmt x;

    s.p = op;
    s.end = op + n;
    while (tx_comp_next(&s, &c) > 0) {
        if (c.kind != TXO_CMT && c.kind != TXO_ANCHOR)
            continue;
        k = (u16)(k + 2);               /* the new range and the old one */
        if (k <= *i)
            continue;
        if (*i + 2 == k) {
            ++*i;
            if (c.kind == TXO_ANCHOR) {
                *from = c.at[0];
                *to = c.at[1];
                return 1;
            }
            if (c.size > 0 &&
                tx_cmt_decode(c.data, c.size, &x, &a, &na, &b, &nb)) {
                *from = x.from;
                *to = x.to;
                return 1;
            }
        }
        ++*i;
        if (c.kind == TXO_ANCHOR && c.tag != c.kind) {
            *from = tx_op_map(op, n, c.at[2], 0);
            *to = tx_op_map(op, n, c.at[3], 1);
            return 1;
        }
        if (c.kind == TXO_CMT && c.olen > 0 &&
            tx_cmt_decode(c.old, c.olen, &x, &a, &na, &b, &nb)) {
            *from = tx_op_map(op, n, x.from, 0);
            *to = tx_op_map(op, n, x.to, 1);
            return 1;
        }
    }
    return 0;
}
