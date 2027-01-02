/* txsug.c -- suggestions (WR-14): making them, and accepting or rejecting
 * them. What a suggestion is stands in gustext.h, where it is kept in
 * txcmt.c. */
#include "tx_int.h"
#include "guscore.h"
#include <string.h>

#define OP_CAP 1400U            /* of one operation made here, bare */
#define OP_FULL 1000U           /* when it is time for the next: a component
                                 * and a comment without text fit behind it */
#define SPAN 512U               /* characters one of them walks over: its full
                                 * form must not exceed TX_OP_MAX */
#define NONE 0xFFFFFFFFUL
#define LINKED 8                /* suggestions settled in one go */
#define BATCH 16               /* and by tx_sug_settle_some in one step */
#define BATCH_TEXT 256U         /* characters of one of those at most */
#define OWN_MAX 32              /* own format suggestions taken together */

/* An operation being made. The positions are those of the text before it. */
typedef struct Job {
    TxSug *s;
    u32 at;                     /* it has walked up to here */
    u32 gone;                   /* characters it deletes */
    u16 len;
    u8 more;                    /* others follow in the same operation */
    u8 sent;                    /* there have been operations */
    u8 op[OP_CAP];
} Job;

static const TxCmts *table(const TxDoc *d)
{
    return TX_IMPL(d)->cmts;
}

/* ================= operations ================= */

static Job *job_new(TxSug *s)
{
    Job *j = (Job *)mem_palloc(sizeof *j);

    if (j != NULL) {
        j->s = s;
        j->at = j->gone = 0;
        j->len = 0;
        j->more = j->sent = 0;
    }
    return j;
}

/* Has the operation applied, if there is one. */
static int job_emit(Job *j)
{
    int rc = GE_OK;

    if (j->len > 0) {
        rc = j->s->emit(j->s->ctx, j->op, j->len);
        j->sent = 1;
    }

    j->at = j->gone = 0;
    j->len = 0;
    return rc;
}

static void job_to(Job *j, u32 pos)
{
    if (pos > j->at)
        j->len = tx_op_add_retain(j->op, j->len, OP_CAP, pos - j->at);
    j->at = pos;
}

static void job_delete(Job *j, u32 pos, u32 n)
{
    job_to(j, pos);
    j->len = tx_op_add_delete(j->op, j->len, OP_CAP, n);
    j->at += n;
    j->gone += n;
}

static void job_attr(Job *j, u32 pos, u32 n, u16 mask, u16 value,
                     int on_marks)
{
    job_to(j, pos);
    j->len = on_marks
        ? tx_op_add_pattr(j->op, j->len, OP_CAP, n, mask, value)
        : tx_op_add_attr(j->op, j->len, OP_CAP, n, mask, value);
    j->at += n;
}

/* Changes the attributes of a range, in as many operations as it takes. */
static int attr_range(Job *j, u32 from, u32 to, u16 mask, u16 value,
                      int on_marks)
{
    u32 n;
    int rc = GE_OK;

    for (; from < to && rc == GE_OK; from += n) {
        n = GUS_MIN(to - from, SPAN);
        job_attr(j, from, n, mask, value, on_marks);
        rc = job_emit(j);
    }
    return rc;
}

/* ================= finding ================= */

static int mine(const TxSug *s, const TxCmt *x)
{
    return strcmp(x->body->s, s->author) == 0;
}

/* Whether what is suggested now can become part of x. */
static int recent(const TxSug *s, const TxCmt *x)
{
    const u32 gap = s->time > x->time ? s->time - x->time
                                      : x->time - s->time;

    return gap <= TXC_JOIN_SECS;
}

/* The shortest range of this kind around pos; *stop, if not NULL, becomes the
 * first place behind pos where that can change, if it is before it. */
static int owner(const TxDoc *d, u32 pos, u8 kind, u32 *stop)
{
    const TxCmts *t = table(d);
    u32 a, b, best = NONE, to = stop != NULL ? *stop : pos + 1;
    int i = 0, k, found = -1;

    while ((k = tx_sug_near(d, pos, to, &i, &a, &b)) >= 0) {
        if (!(t->c[k].flags & kind))
            continue;
        if (a > pos) {
            to = GUS_MIN(to, a);
            continue;
        }
        if (b - a < best || (b - a == best && k > found)) {
            best = b - a;
            found = k;
        }
        to = GUS_MIN(to, b);
    }
    if (stop != NULL)
        *stop = to;
    return found;
}

int tx_sug_at(const TxDoc *d, u32 pos, u8 kind)
{
    return owner(d, pos, kind, NULL);
}

/* The run at pos, up to `to`: its length; whether it is a paragraph mark and
 * whether its insertion or deletion is suggested. */
static u16 run_at(const TxDoc *d, u32 pos, u32 to, u16 *attr, int *mark,
                  u8 *kinds)
{
    u16 n = tx_run(d->text, pos, NULL, (u16)GUS_MIN(to - pos, SPAN), attr);

    *mark = n == 1 && tx_char(d->text, pos) == '\n';
    *kinds = (u8)((*attr & (*mark ? TXP_SUG_INS : TXA_SUG_INS) ? TXC_INS : 0) |
                  (*attr & (*mark ? TXP_SUG_DEL : TXA_SUG_DEL) ? TXC_DEL : 0));
    return n;
}

/* ================= making ================= */

/* A number for a new suggestion: 0 if there can be no more. */
static u16 free_id(const TxDoc *d)
{
    const TxCmts *t = table(d);
    u16 i;

    /* In a shared document a colleague may be changing the one that is void. */
    if (tx_cmt_count(d) < TXC_MAX || TX_IMPL(d)->granted)
        return tx_cmt_count(d) < TXC_MAX ? tx_cmt_new_id(d) : 0;
    for (i = 0; i < t->n; i++)
        if ((t->c[i].flags & TXC_SUG) && t->c[i].from == t->c[i].to)
            return t->c[i].id;
    return 0;
}

/* Adds a new suggestion to an operation. */
static u16 add_new(TxSug *s, u8 *buf, u16 len, u16 cap, u8 kind, u32 from,
                   u32 to, const char *text)
{
    TxComment c;

    c.id = free_id(s->d);
    if (c.id == 0)
        return 0;
    c.parent = s->link;
    c.flags = kind;
    c.time = s->time;
    c.from = from;
    c.to = to;
    c.author = s->author;
    c.text = text;
    s->made = c.id;
    return tx_op_add_cmt(buf, len, cap, &c);
}

/* Which of the insertions that touch a place text put in there joins. */
typedef struct Touch {
    int in, end, start;         /* inside; at the end; at the start: number
                                 * of it or -1 */
    int others;                 /* some end there */
    u32 to;                     /* where `start` ends */
    u32 from;                   /* where `end` starts */
} Touch;

static void touching(const TxSug *s, u32 pos, Touch *h)
{
    const TxCmts *t = table(s->d);
    const TxCmt *x;
    u32 a, b, best = NONE;
    int i = 0, k, own;

    h->in = h->end = h->start = -1;
    h->others = 0;
    while ((k = tx_sug_near(s->d, pos > 0 ? pos - 1 : 0, pos + 1, &i, &a,
                            &b)) >= 0) {
        x = &t->c[k];
        if (!(x->flags & TXC_INS))
            continue;
        own = mine(s, x);
        if (b == pos) {
            h->others++;
            if (own && recent(s, x) && (h->end < 0 || a >= h->from)) {
                h->end = k;
                h->from = a;
            }
        } else if (a == pos) {
            if (own && recent(s, x)) {
                h->start = k;
                h->to = b;
            }
        } else if (b - a <= best) {
            best = b - a;
            h->in = own ? k : -1;
        }
    }
}

u16 tx_sug_claim(TxSug *s, u8 *buf, u16 len, u16 cap, u32 pos, u32 n)
{
    const TxCmts *t = table(s->d);
    Touch h;
    u32 a, b;
    int i = 0, k;

    if (len == 0)
        return 0;
    if (t == NULL || t->nsug == 0)
        return add_new(s, buf, len, cap, TXC_INS, pos, pos + n, "");
    touching(s, pos, &h);
    if (h.others == 1 && h.end >= 0) {      /* typing goes on */
        s->made = t->c[h.end].id;
        return len;
    }
    /* All that end here would grow. Those of others must not, unless they
     * are around the one that does. */
    while (h.others > 0 && len > 0 &&
           (k = tx_sug_near(s->d, pos > 0 ? pos - 1 : 0, pos + 1, &i, &a,
                            &b)) >= 0) {
        if (b != pos || !(t->c[k].flags & TXC_INS) || k == h.end)
            continue;
        if (h.end >= 0 ? a > h.from
                       : h.in < 0 || !mine(s, &t->c[k]))
            len = tx_op_add_anchor(buf, len, cap, t->c[k].id, a, pos);
    }
    if (len == 0)
        return 0;
    if (h.end >= 0 || h.in >= 0) {
        s->made = t->c[h.end >= 0 ? h.end : h.in].id;
        return len;
    }
    if (h.start >= 0) {
        s->made = t->c[h.start].id;
        return tx_op_add_anchor(buf, len, cap, s->made, pos, h.to + n);
    }
    return add_new(s, buf, len, cap, TXC_INS, pos, pos + n, "");
}

/* Adds to the operation that suggestion id goes, and the comments that answer
 * it; a suggestion that went with it stands alone. */
static int remove_record(Job *j, u16 id)
{
    const TxCmts *t = table(j->s->d);
    TxComment c;
    u16 i;
    int rc = GE_OK;

    for (i = t->n; i-- > 0 && rc == GE_OK; ) {
        if (t->c[i].parent != id && t->c[i].id != id)
            continue;
        (void)tx_cmt_get(j->s->d, (int)i, &c);
        if (c.id != id && (c.flags & TXC_SUG)) {
            /* Its range is that before the operation, so it is one of its
             * own. */
            rc = job_emit(j);
            if (rc != GE_OK)
                break;
            t = table(j->s->d);
            (void)tx_cmt_get(j->s->d, (int)i, &c);
            c.parent = 0;
        } else {
            c.text = NULL;
        }
        j->len = tx_op_add_cmt(j->op, j->len, OP_CAP, &c);
        if (j->len > OP_FULL || c.text != NULL) {
            rc = job_emit(j);
            t = table(j->s->d);
        }
    }
    return rc;
}

/* Takes out suggestions about nothing. */
static int remove_void(Job *j)
{
    const TxCmts *t = table(j->s->d);
    u16 i;
    int rc = GE_OK;

    for (i = t->n; i-- > 0 && rc == GE_OK; ) {
        if (i >= t->n || !(t->c[i].flags & TXC_SUG) ||
            t->c[i].from != t->c[i].to)
            continue;
        rc = remove_record(j, t->c[i].id);
        if (rc == GE_OK)
            rc = job_emit(j);
        t = table(j->s->d);
    }
    return rc;
}

/* Adds that from .. to-1, positions after the operation, are part of a
 * suggested deletion: the one made last if `on`, or one of the author's that
 * they touch, or a new one. */
static void claim_delete(Job *j, u32 from, u32 to, u32 old_from, u32 old_to,
                         int on)
{
    TxSug *s = j->s;
    const TxCmts *t = table(s->d);
    const TxCmt *x = NULL;
    u32 a, b, a0 = 0, b0 = 0;
    int i = 0, k = -1;

    if (on) {
        k = tx_cmt_find(s->d, s->made);
        if (k >= 0) {
            x = &t->c[k];
            (void)tx_cmt_range(s->d, k, &a0, &b0);
        }
    } else if (s->link == 0) {
        while ((k = tx_sug_near(s->d, old_from > 0 ? old_from - 1 : 0,
                                old_to + 1, &i, &a, &b)) >= 0) {
            if (!(t->c[k].flags & TXC_DEL) || !mine(s, &t->c[k]) ||
                !recent(s, &t->c[k]))
                continue;
            x = &t->c[k];
            a0 = a;
            b0 = b;
        }
    }
    if (x == NULL) {
        j->len = add_new(s, j->op, j->len, OP_CAP, TXC_DEL, from, to, "");
        return;
    }
    s->made = x->id;
    tx_cmt_map(j->op, j->len, x, &a0, &b0);
    if (from < a0 || to > b0)
        j->len = tx_op_add_anchor(j->op, j->len, OP_CAP, x->id,
                                  GUS_MIN(from, a0), GUS_MAX(to, b0));
}

int tx_sug_delete(TxSug *s, u32 from, u32 to, u32 *end)
{
    TxDoc *const d = s->d;
    Job *j = job_new(s);
    u32 pos, stop, last, a, b, first, old_first, old_last;
    u16 n, attr, bit;
    u8 kinds;
    int rc = GE_OK, on = 0, mark, k, empty = 0;

    to = GUS_MIN(to, tx_len(d->text) - 1);
    *end = to;
    if (j == NULL)
        return GE_NOMEM;
    while (from < to && rc == GE_OK) {
        first = NONE;
        old_first = old_last = last = 0;
        stop = GUS_MIN(to, from + SPAN);
        for (pos = from; pos < stop && j->len < OP_FULL; pos += n) {
            n = run_at(d, pos, stop, &attr, &mark, &kinds);
            if (n == 0)
                break;
            if (kinds & TXC_INS) {
                a = pos + n;
                k = owner(d, pos, TXC_INS, &a);
                n = (u16)(a - pos);
                if (k >= 0 && mine(s, &table(d)->c[k])) {
                    (void)tx_cmt_range(d, k, &a, &b);
                    if (a >= from && b <= to)
                        empty = 1;
                    job_delete(j, pos, n);
                    continue;
                }
            }
            if (kinds & TXC_DEL)
                continue;
            bit = mark ? TXP_SUG_DEL : TXA_SUG_DEL;
            job_attr(j, pos, n, bit, bit, mark);
            if (first == NONE) {
                first = pos - j->gone;
                old_first = pos;
            }
            old_last = pos + n;
            last = old_last - j->gone;
        }
        if (pos == from)
            break;
        if (first != NONE) {
            claim_delete(j, first, last, old_first, old_last, on);
            on = 1;
            if (j->len == 0) {
                rc = GE_TOOBIG;
                break;
            }
        }
        a = j->gone;
        rc = job_emit(j);
        from = pos - a;
        to -= a;
    }
    if (rc == GE_OK && empty)
        rc = remove_void(j);
    *end = to;
    mem_pfree(j);
    return rc;
}

/* ================= formats ================= */

/* Attributes a suggestion can be about, and their names in a .gw file. */
#define NATTR 7
static const char attr_name[NATTR][4] = {
    "b", "i", "u", "sup", "sub", "m", "s"
};
#define ATTRS 0x007F

/* Writes what gives characters or marks the attributes `old` back where they
 * differ from `now`, as far as mask goes. */
static void format_text(const TxDoc *d, char *buf, u16 size, u16 mask,
                        u16 old, u16 now, int on_marks)
{
    static const char align[4][2] = { "n", "l", "c", "r" };
    const u16 diff = (u16)((old ^ now) & mask);
    const char *name;
    int i, any = 0;

    buf[0] = '\0';
    if (!on_marks) {
        for (i = 0; i < NATTR; i++)
            if (diff & (1U << i)) {
                gus_strlcat(buf, old & (1U << i) ? "+" : "-", size);
                gus_strlcat(buf, attr_name[i], size);
            }
        return;
    }
    gus_strlcat(buf, "@", size);
    if (diff & TXP_STYLE) {
        name = tx_style_name(d, old & TXP_STYLE);
        gus_strlcat(buf, name != NULL ? name : "p", size);
    }
    if (diff & TXP_ALIGN) {
        gus_strlcat(buf, ":", size);
        gus_strlcat(buf, align[(old & TXP_ALIGN) >> 8], size);
        any = 1;
    }
    for (i = 0; i < 2; i++) {
        const u16 bit = i == 0 ? TXP_BREAK : TXP_KEEP;

        if (!(diff & bit))
            continue;
        gus_strlcat(buf, any ? "," : ":", size);
        gus_strlcat(buf, old & bit ? "" : "-", size);
        gus_strlcat(buf, i == 0 ? "pb" : "kn", size);
        any = 1;
    }
}

int tx_sug_format_of(TxDoc *d, const char *text, u16 *mask, u16 *value,
                     int *marks)
{
    char name[TXS_NAME_MAX];
    const char *p = text;
    u16 n, m, v;
    int i, id, minus;

    *mask = *value = 0;
    *marks = *p == '@';
    if (!*marks) {
        while (*p == '+' || *p == '-') {
            minus = *p++ == '-';
            for (n = 0; gus_isalpha((u8)p[n]); n++)
                ;
            for (i = 0; i < NATTR; i++)
                if (strlen(attr_name[i]) == n &&
                    memcmp(attr_name[i], p, n) == 0) {
                    *mask |= (u16)(1U << i);
                    if (!minus)
                        *value |= (u16)(1U << i);
                }
            p += n;
        }
        return *mask != 0;
    }
    for (p++, n = 0; p[n] != '\0' && p[n] != ':'; n++)
        ;
    if (n > 0 && n < sizeof name && tx_name_ok((const u8 *)p, n)) {
        memcpy(name, p, n);
        name[n] = '\0';
        id = tx_style_id(d, name, 1);
        if (id >= 0) {
            *mask = TXP_STYLE;
            *value = (u16)id;
        }
    }
    for (p += n; *p != '\0'; p += n) {
        p++;                            /* the colon or comma */
        minus = *p == '-';
        p += minus;
        for (n = 0; p[n] != '\0' && p[n] != ','; n++)
            ;
        m = v = 0;
        if (n == 1) {
            m = TXP_ALIGN;
            v = (u16)(*p == 'l' ? TXP_ALIGN_LEFT : *p == 'c'
                      ? TXP_ALIGN_CENTER : *p == 'r' ? TXP_ALIGN_RIGHT : 0);
        } else if (n == 2) {
            m = (u16)(memcmp(p, "pb", 2) == 0 ? TXP_BREAK :
                      memcmp(p, "kn", 2) == 0 ? TXP_KEEP : 0);
            v = (u16)(minus ? 0 : m);
        }
        *mask |= m;
        *value = (u16)((*value & ~m) | v);
    }
    return *mask != 0;
}

/* A format suggestion of the author's own that the new one comes to cover. */
typedef struct Own {
    u32 from, to;
    u16 id, mask, value;
} Own;

typedef struct Fmt {
    TxSug *s;
    Job *j;
    u16 mask, value;
    int on_marks;
    u32 from, to;               /* characters that will be one suggestion, */
    u16 old;                    /* and what they have now */
    int open;
    u16 nown;
    Own own[OWN_MAX];           /* the oldest first */
} Fmt;

/* The attributes at pos before any suggestion of the author's that is covered;
 * *stop: where that may change. */
static u16 before(const Fmt *f, u32 pos, u16 attr, u32 *stop)
{
    const Own *o;
    u16 i, bits;

    attr &= f->mask;
    for (i = f->nown; i-- > 0; ) {
        o = &f->own[i];
        if (o->to <= pos)
            continue;
        if (o->from > pos) {
            *stop = GUS_MIN(*stop, o->from);
            continue;
        }
        *stop = GUS_MIN(*stop, o->to);
        bits = (u16)(o->mask & f->mask);
        attr = (u16)((attr & ~bits) | (o->value & bits));
    }
    return attr;
}

/* Makes the suggestion for the characters gathered. */
static int fmt_close(Fmt *f)
{
    char text[48];

    if (!f->open)
        return GE_OK;
    f->open = 0;
    format_text(f->s->d, text, sizeof text, f->mask, f->old, f->value,
                f->on_marks);
    f->j->len = add_new(f->s, f->j->op, 0, OP_CAP, TXC_FMT,
                        f->on_marks ? tx_para_start(f->s->d->text, f->from)
                                    : f->from, f->to, text);
    return f->j->len > 0 ? job_emit(f->j) : GE_TOOBIG;
}

/* Lists those of the author's own suggestions that lie in the range; none
 * that is older than another one that reaches into it. */
static void fmt_own(Fmt *f, u32 from, u32 to)
{
    const TxDoc *d = f->s->d;
    const TxCmts *t = table(d);
    const TxCmt *x;
    Own *o;
    u16 i;
    int marks;

    for (i = 0; t != NULL && i < t->n && f->nown < OWN_MAX; i++) {
        x = &t->c[i];
        o = &f->own[f->nown];
        if (!(x->flags & TXC_FMT))
            continue;
        (void)tx_cmt_range(d, (int)i, &o->from, &o->to);
        if (o->from == o->to || o->from >= to || o->to <= from ||
            !tx_sug_format_of(f->s->d, x->body->s + strlen(x->body->s) + 1,
                              &o->mask, &o->value, &marks) ||
            marks != f->on_marks || !(o->mask & f->mask))
            continue;
        o->id = x->id;
        if (mine(f->s, x) && o->from >= from && o->to <= to)
            f->nown++;
        else
            f->nown = 0;
    }
}

/* What the new suggestions say about these attributes the old ones need not
 * say any longer. */
static int fmt_replace(Fmt *f)
{
    char text[48];
    TxComment c;
    const Own *o;
    u16 i, mask;
    int k, rc = GE_OK;

    for (i = 0; i < f->nown && rc == GE_OK; i++) {
        o = &f->own[i];
        mask = (u16)(o->mask & ~f->mask);
        k = tx_cmt_find(f->s->d, o->id);
        if (k < 0)
            continue;
        if (mask == 0) {
            rc = remove_record(f->j, o->id);
        } else {
            (void)tx_cmt_get(f->s->d, k, &c);
            format_text(f->s->d, text, sizeof text, mask, o->value,
                        (u16)~o->value, f->on_marks);
            c.text = text;
            f->j->len = tx_op_add_cmt(f->j->op, 0, OP_CAP, &c);
        }
        if (rc == GE_OK)
            rc = job_emit(f->j);
    }
    return rc;
}

/* Makes the suggestions; the text is not changed yet. */
static int fmt_records(Fmt *f, u32 from, u32 to)
{
    TxDoc *const d = f->s->d;
    u32 pos, stop;
    u16 n, attr, old;
    u8 kinds;
    int mark, k, own, rc = GE_OK;

    for (pos = from; pos < to && rc == GE_OK; pos += n) {
        n = run_at(d, pos, to, &attr, &mark, &kinds);
        if (n == 0)
            break;
        if (mark != f->on_marks)
            continue;
        stop = pos + n;
        old = before(f, pos, attr, &stop);
        own = 0;
        if (kinds & TXC_INS) {
            k = owner(d, pos, TXC_INS, &stop);
            own = k >= 0 && mine(f->s, &table(d)->c[k]);
        }
        n = (u16)(stop - pos);
        if (own || old == f->value || (f->open && old != f->old))
            rc = fmt_close(f);
        if (own || old == f->value)
            continue;
        if (!f->open) {
            f->open = 1;
            f->from = pos;
            f->old = old;
        }
        f->to = pos + n;
    }
    return rc == GE_OK ? fmt_close(f) : rc;
}

int tx_sug_format(TxSug *s, u32 from, u32 to, u16 mask, u16 value,
                  int on_marks)
{
    Fmt *f = (Fmt *)mem_pcalloc(sizeof *f);
    int rc = GE_NOMEM;

    if (f == NULL)
        return rc;
    f->s = s;
    f->mask = (u16)(mask & (on_marks ? TXP_MASK : ATTRS));
    f->value = (u16)(value & f->mask);
    f->on_marks = on_marks != 0;
    f->j = job_new(s);
    if (f->j != NULL) {
        fmt_own(f, on_marks ? tx_para_start(s->d->text, from) : from, to);
        rc = fmt_records(f, from, to);
        if (rc == GE_OK)
            rc = fmt_replace(f);
        if (rc == GE_OK)
            rc = attr_range(f->j, from, to, f->mask, f->value, on_marks);
    }
    mem_pfree(f->j);
    mem_pfree(f);
    return rc;
}

/* ================= settling ================= */

/* Deletes those characters of [from, to) that belong to suggestion id. When a
 * suggested deletion is made, a paragraph of which something is left keeps its
 * properties as the next one joins it, as in the editor. When an insertion is
 * taken back, they must be those of the mark that was there. */
static int take_text(Job *j, u16 id, u8 kind, u32 from, u32 to)
{
    TxDoc *const d = j->s->d;
    u32 pos, stop, gone, line;
    u16 n, attr, carry = 0;
    u8 kinds;
    int mark, k, carried = 0, rc = GE_OK;

    line = tx_para_start(d->text, from);    /* of what stays */
    while (rc == GE_OK && (from < to || carried) &&
           from < tx_len(d->text)) {
        stop = from < to ? GUS_MIN(to, from + SPAN) : from + SPAN;
        stop = GUS_MIN(stop, tx_len(d->text));
        for (pos = from; pos < stop && j->len < OP_FULL &&
             (pos < to || carried); pos += n) {
            n = run_at(d, pos, stop, &attr, &mark, &kinds);
            k = -1;
            if (pos < to && (kinds & kind)) {
                gone = pos + n;
                k = owner(d, pos, kind, &gone);
                n = (u16)(gone - pos);
            }
            if (k >= 0 && table(d)->c[k].id == id) {
                if (kind == TXC_DEL && mark && !carried &&
                    pos - j->gone > line) {
                    carried = 1;
                    carry = attr;
                }
                job_delete(j, pos, n);
            } else if (mark) {
                if (carried && ((attr ^ carry) & TXP_MASK) != 0)
                    job_attr(j, pos, 1, TXP_MASK, carry, 1);
                carried = 0;
                line = pos + 1 - j->gone;
            }
        }
        if (j->more && pos >= to && !carried)
            break;
        gone = j->gone;
        rc = job_emit(j);
        from = pos - gone;
        to = to > gone ? to - gone : 0;
    }
    return rc;
}

/* Clears the suggestion's attribute on its characters. */
static int clear_text(Job *j, u16 id, u8 kind, u32 from, u32 to)
{
    TxDoc *const d = j->s->d;
    u32 pos, stop, next, gone;
    u16 n, attr, bit;
    u8 kinds;
    int mark, k, rc = GE_OK;

    while (from < to && rc == GE_OK) {
        stop = GUS_MIN(to, from + SPAN);
        for (pos = from; pos < stop && j->len < OP_FULL; pos += n) {
            n = run_at(d, pos, stop, &attr, &mark, &kinds);
            if (n == 0)
                return GE_INTERNAL;
            if (!(kinds & kind))
                continue;
            next = pos + n;
            k = owner(d, pos, kind, &next);
            n = (u16)(next - pos);
            if (k < 0 || table(d)->c[k].id != id)
                continue;
            bit = mark ? (kind == TXC_INS ? TXP_SUG_INS : TXP_SUG_DEL)
                       : (kind == TXC_INS ? TXA_SUG_INS : TXA_SUG_DEL);
            job_attr(j, pos, n, bit, 0, mark);
        }
        if (j->more && pos >= to)
            break;
        gone = j->gone;         /* by those before it */
        rc = job_emit(j);
        from = pos - gone;
        to -= gone;
    }
    return rc;
}

static int settle_one(Job *j, u16 id, int accept)
{
    TxDoc *const d = j->s->d;
    const int k = tx_cmt_find(d, id);
    TxComment c;
    u16 mask, value;
    u8 kind;
    int marks, rc = GE_OK;

    if (k < 0 || tx_cmt_get(d, k, &c) != GE_OK || !(c.flags & TXC_SUG))
        return GE_NOTFOUND;
    kind = (u8)(c.flags & TXC_SUG);
    if (kind == TXC_FMT) {
        if (!accept && tx_sug_format_of(d, c.text, &mask, &value, &marks))
            rc = attr_range(j, c.from, c.to, mask, value, marks);
    } else if ((kind == TXC_INS) == (accept != 0)) {
        rc = clear_text(j, id, kind, c.from, c.to);
    } else {
        rc = take_text(j, id, kind, c.from, c.to);
    }
    if (rc == GE_OK)
        rc = remove_record(j, id);
    return rc == GE_OK ? job_emit(j) : rc;
}

int tx_sug_settle(TxSug *s, u16 id, int accept, int linked)
{
    const TxCmts *t = table(s->d);
    u16 ids[LINKED], n = 0, i;
    Job *j;
    int k = tx_cmt_find(s->d, id), rc = GE_OK;

    if (k < 0 || !(t->c[k].flags & TXC_SUG))
        return GE_NOTFOUND;
    ids[n++] = id;
    if (linked && t->c[k].parent != 0)
        ids[n++] = t->c[k].parent;
    for (i = 0; linked && i < t->n && n < LINKED; i++)
        if (t->c[i].parent == id && (t->c[i].flags & TXC_SUG))
            ids[n++] = t->c[i].id;
    j = job_new(s);
    if (j == NULL)
        return GE_NOMEM;
    for (i = 0; i < n && rc == GE_OK; i++) {
        rc = settle_one(j, ids[i], accept);
        if (rc == GE_NOTFOUND && i > 0)
            rc = GE_OK;
    }
    mem_pfree(j);
    return rc;
}

/* ================= many ================= */

/* One of those settled together. */
typedef struct Pick {
    u32 from, to;
    u16 id, parent;
    u8 kind;
    u8 done;
} Pick;

/* Collects the first suggestions of these kinds at or behind pos that are
 * meant, in the order of the text. *links: 0 if no record has a parent. */
static u16 collect(const TxDoc *d, const TxSugSel *sel, u8 kinds, u32 pos,
                   Pick *p, u16 *links)
{
    const TxCmts *t = table(d);
    const TxCmt *x = t->c, *end = x + t->n;
    u32 stop = NONE;            /* where the last of a full list begins */
    u16 n = 0, i;

    *links = 0;
    for (; x < end; x++) {
        *links |= x->parent;
        if (x->from >= stop || x->from < pos ||
            !(x->flags & kinds) || x->from == x->to ||
            x->from >= sel->to || x->to <= sel->from ||
            (sel->author != NULL && strcmp(sel->author, x->body->s) != 0))
            continue;
        if (n < BATCH)
            n++;
        for (i = (u16)(n - 1); i > 0 && p[i - 1].from > x->from; i--)
            p[i] = p[i - 1];
        p[i].from = x->from;
        p[i].to = x->to;
        p[i].id = x->id;
        p[i].parent = x->parent;
        p[i].kind = (u8)(x->flags & TXC_SUG);
        p[i].done = 0;
        if (n == BATCH)
            stop = p[n - 1].from;
    }
    return n;
}

static int picked(const Pick *p, u16 n, u16 id)
{
    u16 i;

    for (i = 0; i < n; i++)
        if (p[i].id == id)
            return (int)i;
    return -1;
}

/* Finds the first of them whose other half is not among them: n if there is
 * none. */
static u16 torn(const TxDoc *d, const Pick *p, u16 n)
{
    const TxCmts *t = table(d);
    const TxCmt *x = t->c, *end = x + t->n;
    u16 i, lo = 0xFFFF, hi = 0, first = n;
    int k;

    for (i = 0; i < n; i++) {
        lo = GUS_MIN(lo, p[i].id);
        hi = GUS_MAX(hi, p[i].id);
        if (p[i].parent != 0 && i < first && picked(p, n, p[i].parent) < 0 &&
            tx_cmt_find(d, p[i].parent) >= 0)
            first = i;
    }
    for (; x < end; x++) {
        if (x->parent < lo || x->parent > hi || !(x->flags & TXC_SUG))
            continue;
        k = picked(p, n, x->parent);
        if (k >= 0 && k < (int)first && picked(p, n, x->id) < 0)
            first = (u16)k;
    }
    return first;
}

/* Takes out the records of those that are done, and the comments that answer
 * them. */
static int remove_done(Job *j, const Pick *p, u16 n, u16 links)
{
    const TxCmts *t = table(j->s->d);
    TxComment c;
    u16 i;
    int k, rc = GE_OK;

    memset(&c, 0, sizeof c);
    for (i = links ? t->n : 0; i-- > 0 && rc == GE_OK; ) {
        if (!TX_REPLY(&t->c[i]))
            continue;
        k = picked(p, n, t->c[i].parent);
        if (k < 0 || !p[k].done)
            continue;
        c.id = t->c[i].id;
        j->len = tx_op_add_cmt(j->op, j->len, OP_CAP, &c);
        if (j->len > OP_FULL)
            rc = job_emit(j);
    }
    for (i = 0; i < n && rc == GE_OK; i++) {
        if (!p[i].done)
            continue;
        c.id = p[i].id;
        j->len = tx_op_add_cmt(j->op, j->len, OP_CAP, &c);
        if (j->len > OP_FULL)
            rc = job_emit(j);
    }
    return rc == GE_OK ? job_emit(j) : rc;
}

/* Does the text of the n in p, as far as one operation goes, and then their
 * records. *pos: behind the last. */
static int settle_batch(Job *j, Pick *p, u16 n, int accept, u32 *pos,
                        u16 *count, u16 links)
{
    u16 i;
    int k, rc = GE_OK;

    j->more = 1;
    for (i = 0; i < n && rc == GE_OK && !j->sent && j->len < OP_FULL / 2;
         i++) {
        if (p[i].kind == TXC_FMT) {
            p[i].done = 1;      /* accepted: the text is as it is to be */
            if (p[i].from >= j->at)
                *pos = p[i].from - j->gone;
            ++*count;
            continue;
        }
        if (p[i].from < j->at)
            break;              /* it overlaps the one before */
        rc = (p[i].kind == TXC_INS) == (accept != 0)
            ? clear_text(j, p[i].id, p[i].kind, p[i].from, p[i].to)
            : take_text(j, p[i].id, p[i].kind, p[i].from, p[i].to);
        p[i].done = 1;
        *pos = j->sent ? p[i].from : p[i].to - j->gone;
        if (p[i].parent == 0 || picked(p, n, p[i].parent) < 0)
            ++*count;
    }
    j->more = 0;
    if (rc == GE_OK)
        rc = remove_done(j, p, n, links);
    /* The other half of one that was done goes with it. */
    for (i = 0; i < n && rc == GE_OK; i++) {
        if (p[i].done)
            continue;
        k = p[i].parent != 0 ? picked(p, n, p[i].parent) : -1;
        if (k < 0 || !p[k].done)
            for (k = (int)n - 1; k >= 0; k--)
                if (p[k].done && p[k].parent == p[i].id)
                    break;
        if (k >= 0)
            rc = settle_one(j, p[i].id, accept);
    }
    return rc;
}

int tx_sug_settle_some(TxSug *s, const TxSugSel *sel, int accept, u32 *pos,
                       u16 *count)
{
    TxCmts *t = TX_IMPL(s->d)->cmts;
    Pick *p;
    Job *j;
    u32 a, b;
    u16 n, i, links;
    int rc = GE_NOTFOUND, k = 0;

    *count = 0;
    if (t == NULL || t->nsug == 0)
        return GE_NOTFOUND;
    tx_cmts_settle(t);
    j = job_new(s);
    p = (Pick *)mem_palloc(BATCH * sizeof *p);
    if (j == NULL || p == NULL) {
        mem_pfree(p);
        mem_pfree(j);
        return GE_NOMEM;
    }
    /* Formats that were changed twice are taken back in the right order. */
    while ((n = collect(s->d, sel, (u8)(accept ? TXC_SUG : TXC_INS | TXC_DEL),
                        *pos, p, &links)) > 0) {
        for (i = 0; i < n; i++)
            if (p[i].kind == TXC_FMT)
                continue;
            else if (p[i].to - p[i].from > BATCH_TEXT ||
                ((p[i].kind == TXC_INS) != (accept != 0) &&
                 tx_para_end(s->d->text, p[i].from) < p[i].to))
                break;          /* that is for tx_sug_settle */
        n = GUS_MIN(n, i);
        while (n > 0 && links != 0 && (i = torn(s->d, p, n)) < n)
            n = i;
        if (n > 0) {
            /* Lists what is around them all: each asks for a part of it. */
            (void)tx_sug_near(s->d, p[0].from, p[n - 1].to, &k, &a, &b);
            rc = settle_batch(j, p, n, accept, pos, count, links);
            break;
        }
        *pos = p[0].from + 1;
    }
    mem_pfree(p);
    mem_pfree(j);
    return rc;
}
