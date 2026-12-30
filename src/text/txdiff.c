/* txdiff.c -- the differences of two texts, and what is made of them: a text
 * that shows them, and the operations that turn one document into another.
 *
 * What both texts have at their start and end is cut off first, which costs
 * little and is most of it. The rest is compared by paragraphs, each standing
 * for itself as a hash value, and every group of changed paragraphs once more
 * by words. Both times it is Myers' O(ND) method. The path it follows is
 * recorded, which takes N*D/2 of memory: so after CAP differences it settles
 * for the path that got furthest and starts again from there. The hashes may
 * be wrong: what is called equal is compared before the result is used. */
#include "tx_int.h"
#include "tx_fmt.h"
#include "guscore.h"
#include <string.h>

#define CAP 170             /* differences followed at most: 29 KB */
#define CAP_MIN 20
#define SEQ_MAX 4000        /* paragraphs or words of one comparison */
#define NEAR 2              /* characters that do not part two changes */
#define PIECE 256

typedef struct Seq {        /* paragraphs, or words, of a text */
    u32 *hash;
    u32 *pos;               /* where each begins; one more for the end */
    u8 *diff;               /* set where it is not in the other text */
    u16 n, cap;
} Seq;

typedef struct Diff {
    const TxStore *a, *b;
    Seq sa, sb;
    /* the search: v[k + mid] is how far diagonal k reaches in a */
    u16 *trace;             /* v after each step, d + 1 values each */
    u16 *v;
    u16 cap;
    TxHunk *h;              /* the result */
    u16 n, hcap;
    u8 buf[2][PIECE];
} Diff;

static int (*say)(u16 permille);

void tx_diff_progress(int (*fn)(u16 permille))
{
    say = fn;
}

/* ---- the texts ---- */

/* Whether n characters at pa of a and pb of b are the same. */
static int same(Diff *x, u32 pa, u32 pb, u32 n)
{
    u16 k;

    for (; n > 0; n -= k, pa += k, pb += k) {
        k = (u16)GUS_MIN(n, PIECE);
        (void)tx_read(x->a, pa, x->buf[0], k);
        (void)tx_read(x->b, pb, x->buf[1], k);
        if (memcmp(x->buf[0], x->buf[1], k) != 0)
            return 0;
    }
    return 1;
}

/* How many characters the texts have in common at their start. */
static u32 common_start(const TxStore *a, const TxStore *b)
{
    TxWalk p, q;
    u32 pos;
    u16 k, i;

    tx_walk_begin(&p, a);
    tx_walk_begin(&q, b);
    while (tx_walk_fill(&p) && tx_walk_fill(&q)) {
        k = GUS_MIN(p.n, q.n);
        if (memcmp(p.p, q.p, k) != 0) {
            for (i = 0; p.p[i] == q.p[i]; i++)
                ;
            tx_walk_take(&p, i);
            break;
        }
        tx_walk_take(&p, k);
        tx_walk_take(&q, k);
    }
    pos = p.pos;
    tx_walk_drop(&p);
    tx_walk_drop(&q);
    return pos;
}

/* The same at their end, but at most `most`. */
static u32 common_end(Diff *x, u32 most)
{
    u32 la = tx_len(x->a), lb = tx_len(x->b), n = 0;
    u16 k;

    while (n < most) {
        k = (u16)GUS_MIN(most - n, PIECE);
        (void)tx_read(x->a, la - n - k, x->buf[0], k);
        (void)tx_read(x->b, lb - n - k, x->buf[1], k);
        if (memcmp(x->buf[0], x->buf[1], k) != 0) {
            while (x->buf[0][k - 1] == x->buf[1][k - 1]) {
                k--;
                n++;
            }
            break;
        }
        n += k;
    }
    return n;
}

/* ---- cutting into pieces ---- */

static void seq_free(Seq *s)
{
    mem_pfree(s->hash);
    mem_pfree(s->pos);
    mem_pfree(s->diff);
    memset(s, 0, sizeof *s);
}

static int seq_new(Seq *s, u32 most)
{
    memset(s, 0, sizeof *s);
    s->cap = (u16)GUS_MIN(most, SEQ_MAX);
    s->hash = (u32 *)mem_palloc((u16)(s->cap * 4 + 4));
    s->pos = (u32 *)mem_palloc((u16)(s->cap * 4 + 4));
    s->diff = (u8 *)mem_pcalloc((u16)(s->cap + 1));
    return s->hash != NULL && s->pos != NULL && s->diff != NULL ? GE_OK
                                                                : GE_NOMEM;
}

/* Letters, digits and all bytes above ASCII make words. */
static int in_word(u8 c)
{
    return c >= 0x80 || gus_isalnum(c);
}

/* Cuts [from, to) into paragraphs, which the caller has counted. */
static void cut_paras(Seq *s, const TxStore *t, u32 from, u32 to)
{
    TxWalk w;
    GusSum sum;
    const u8 *end, *lf;

    tx_walk_begin(&w, t);
    w.pos = s->pos[0] = from;
    gus_sum_begin(&sum);
    while (w.pos < to && tx_walk_fill(&w)) {
        end = w.p + w.n;
        lf = tx_scan_byte(w.p, end, '\n');
        gus_sum_add(&sum, w.p, (u16)(lf - w.p));
        if (lf == end) {
            tx_walk_take(&w, w.n);
            continue;
        }
        gus_sum_end(&sum);
        tx_walk_take(&w, (u16)(lf - w.p + 1));
        /* Zeros at the end do not count in the sum, but the text has none. */
        s->hash[s->n++] = sum.a ^ sum.b << 5 ^ sum.b >> 27;
        s->pos[s->n] = w.pos;
        gus_sum_begin(&sum);
    }
    tx_walk_drop(&w);
}

/* Cuts [from, to) into words; any other character is a piece of its own.
 * GE_TOOBIG if there are too many. */
static int cut_words(Seq *s, const TxStore *t, u32 from, u32 to)
{
    TxWalk w;
    u32 h = 0, end;
    u16 i, k;
    u8 c;
    int open = 0, go, rc = GE_OK;

    tx_walk_begin(&w, t);
    w.pos = from;
    while (rc == GE_OK && w.pos < to && tx_walk_fill(&w)) {
        end = GUS_MIN(w.pos + w.n, to);
        k = (u16)(end - w.pos);
        for (i = 0; i < k; i++) {
            c = w.p[i];
            go = in_word(c);
            if (open && !go) {
                s->hash[s->n++] = h;
                open = 0;
            }
            if (!open) {
                if (s->n >= s->cap) {
                    rc = GE_TOOBIG;
                    break;
                }
                s->pos[s->n] = w.pos + i;
                h = 0;
                open = 1;
            }
            h = (h << 5) + h + c + 1;
            if (!go) {
                s->hash[s->n++] = h;
                open = 0;
            }
        }
        tx_walk_take(&w, k);
    }
    tx_walk_drop(&w);
    if (open && rc == GE_OK)
        s->hash[s->n++] = h;
    s->pos[s->n] = to;
    return rc;
}

/* ---- the search ---- */

/* Where the values of step d begin in the trace. */
static u16 trace_at(int d)
{
    return (u16)((u16)d * (u16)(d + 1) / 2);
}


/* Marks the differences on the way back from the end (x, y) that step d
 * reached; the values of step e are trace[trace_at(e)...]. */
static void go_home(Diff *x, u16 a0, u16 b0, int d, int px, int py)
{
    const int na = (int)(x->sa.n - a0), nb = (int)(x->sb.n - b0);
    const u16 *t;
    int k, down;

    for (; d > 0; d--) {
        k = px - py;
        t = x->trace + trace_at(d - 1) + (d - 1);
        /* The values of a step are those of every other diagonal: diagonal k
         * of step d - 1 is at t[(k - (d - 1)) / 2]. */
        down = k == -d || k == -nb ||
               (k != d && k != na &&
                t[(k - 1 - (d - 1)) / 2] < t[(k + 1 - (d - 1)) / 2]);
        k = down ? k + 1 : k - 1;
        px = t[(k - (d - 1)) / 2];
        py = px - k;
        if (down)
            x->sb.diff[b0 + py] = 1;
        else
            x->sa.diff[a0 + px] = 1;
    }
}

/* Follows the sequences from a0 and b0 on; returns with a0 and b0 at the
 * point reached, the end of both or that after `cap` differences. Diagonals
 * below -nb and above na lie outside of the sequences and are left out: that
 * is most of them when one side is short. */
static void search(Diff *x, u16 *a0, u16 *b0)
{
    const u32 *ha = x->sa.hash + *a0, *hb = x->sb.hash + *b0;
    int na = (int)(x->sa.n - *a0), nb = (int)(x->sb.n - *b0);
    int d, k, px, py, best = -1, bx = 0, by = 0;
    u16 *v = x->v + x->cap + 1, *t;

    v[1] = 0;
    for (d = 0; d <= (int)x->cap; d++) {
        t = x->trace + trace_at(d);
        k = d <= nb ? -d : -nb + ((d - nb) & 1);
        for (; k <= d && k <= na; k += 2) {
            /* v is centred. Going down keeps x, going right adds one. */
            if (k == -d || k == -nb ||
                (k != d && k != na && v[k - 1] < v[k + 1]))
                px = v[k + 1];
            else
                px = v[k - 1] + 1;
            py = px - k;
            while (px < na && py < nb && ha[px] == hb[py]) {
                px++;
                py++;
            }
            v[k] = (u16)px;
            t[(k + d) / 2] = (u16)px;
            if (px == na && py == nb) {
                go_home(x, *a0, *b0, d, na, nb);
                *a0 = x->sa.n;
                *b0 = x->sb.n;
                return;
            }
            if (d == (int)x->cap && px <= na && py <= nb && px + py > best) {
                best = px + py;
                bx = px;
                by = py;
            }
        }
    }
    if (best <= 0) {            /* cannot be; but it must end */
        memset(x->sa.diff + *a0, 1, (u16)na);
        memset(x->sb.diff + *b0, 1, (u16)nb);
        bx = na;
        by = nb;
    } else {
        go_home(x, *a0, *b0, (int)x->cap, bx, by);
    }
    *a0 = (u16)(*a0 + bx);
    *b0 = (u16)(*b0 + by);
}

/* Sets diff[] of both sequences. */
static void compare(Diff *x)
{
    u16 a = 0, b = 0, na = x->sa.n, nb = x->sb.n;

    /* What is the same at both ends costs nothing then, and of one insertion
     * or deletion nothing else is left. */
    while (a < na && a < nb && x->sa.hash[a] == x->sb.hash[a])
        a++;
    b = a;
    while (x->sa.n > a && x->sb.n > b &&
           x->sa.hash[x->sa.n - 1] == x->sb.hash[x->sb.n - 1]) {
        x->sa.n--;
        x->sb.n--;
    }
    while (a < x->sa.n && b < x->sb.n)
        search(x, &a, &b);
    if (a < x->sa.n)
        memset(x->sa.diff + a, 1, (u16)(x->sa.n - a));
    if (b < x->sb.n)
        memset(x->sb.diff + b, 1, (u16)(x->sb.n - b));
    x->sa.n = na;
    x->sb.n = nb;
}

/* ---- the result ---- */

/* Adds a difference behind the others; one that is less than `gap` characters
 * away from the last, or follows characters that only seemed equal, makes
 * that one longer. */
static int add(Diff *x, const TxHunk *h, u16 gap)
{
    TxHunk *last = x->n ? &x->h[x->n - 1] : NULL, *more;
    u32 end = last != NULL ? last->a + last->an : 0;

    if (last != NULL && (x->n == TX_HUNKS_MAX || h->a - end <= gap ||
                         !same(x, end, last->b + last->bn, h->a - end))) {
        last->an = h->a + h->an - last->a;
        last->bn = h->b + h->bn - last->b;
        return GE_OK;
    }
    if (x->n == x->hcap) {
        x->hcap = (u16)GUS_MIN(x->hcap ? x->hcap * 2 : 16, TX_HUNKS_MAX);
        more = (TxHunk *)mem_palloc((u16)(x->hcap * sizeof *more));
        if (more == NULL)
            return GE_NOMEM;
        if (x->n)
            memcpy(more, x->h, (u16)(x->n * sizeof *more));
        mem_pfree(x->h);
        x->h = more;
    }
    x->h[x->n++] = *h;
    return GE_OK;
}

/* Next group of pieces that differ, from pieces *i and *j on. */
static int next_group(const Seq *a, const Seq *b, u16 *i, u16 *j, TxHunk *h)
{
    while (*i < a->n && *j < b->n && !a->diff[*i] && !b->diff[*j]) {
        ++*i;
        ++*j;
    }
    if (*i >= a->n && *j >= b->n)
        return 0;
    h->a = a->pos[*i];
    h->b = b->pos[*j];
    while (*i < a->n && a->diff[*i])
        ++*i;
    while (*j < b->n && b->diff[*j])
        ++*j;
    h->an = a->pos[*i] - h->a;
    h->bn = b->pos[*j] - h->b;
    return 1;
}

/* Compares [a, an) with [b, bn) by words and adds what differs. */
static int by_words(Diff *x, const TxHunk *all)
{
    TxHunk h;
    u16 i = 0, j = 0, gap = 0;
    int rc = GE_OK;

    if (all->an > 0 && all->bn > 0 && x->n < TX_HUNKS_MAX) {
        rc = seq_new(&x->sa, all->an);
        if (rc == GE_OK)
            rc = seq_new(&x->sb, all->bn);
        if (rc == GE_OK)
            rc = cut_words(&x->sa, x->a, all->a, all->a + all->an);
        if (rc == GE_OK)
            rc = cut_words(&x->sb, x->b, all->b, all->b + all->bn);
        if (rc == GE_OK) {
            compare(x);
            while (rc == GE_OK && next_group(&x->sa, &x->sb, &i, &j, &h)) {
                rc = add(x, &h, gap);
                gap = NEAR;
            }
            seq_free(&x->sa);
            seq_free(&x->sb);
            return rc;
        }
        seq_free(&x->sa);
        seq_free(&x->sb);
    }
    /* All of it, if it is too long or there is no memory. */
    return add(x, all, 0);
}

/* Compares the paragraphs of the region `all`, then each group of changed
 * ones by words. */
static int by_paras(Diff *x, const TxHunk *all)
{
    u32 na = tx_para_index(x->a, all->a + all->an - 1) -
             tx_para_index(x->a, all->a) + 1;
    u32 nb = tx_para_index(x->b, all->b + all->bn - 1) -
             tx_para_index(x->b, all->b) + 1;
    Seq a, b;
    TxHunk h;
    u16 i = 0, j = 0;
    int rc;

    if (na > SEQ_MAX || nb > SEQ_MAX)
        return add(x, all, 0);
    rc = seq_new(&x->sa, na);
    if (rc == GE_OK)
        rc = seq_new(&x->sb, nb);
    if (rc == GE_OK) {
        cut_paras(&x->sa, x->a, all->a, all->a + all->an);
        cut_paras(&x->sb, x->b, all->b, all->b + all->bn);
        compare(x);
    }
    a = x->sa;
    b = x->sb;
    memset(&x->sa, 0, sizeof a);
    memset(&x->sb, 0, sizeof b);
    while (rc == GE_OK && next_group(&a, &b, &i, &j, &h)) {
        if (say != NULL && say((u16)(200 + (h.a - all->a) /
                                     (all->an / 800 + 1))) != 0)
            rc = GE_CANCEL;
        else
            rc = by_words(x, &h);
    }
    seq_free(&a);
    seq_free(&b);
    return rc;
}

/* A last difference that takes in the final marks gives them back. */
static void spare_mark(Diff *x)
{
    TxHunk *h = x->n ? &x->h[x->n - 1] : NULL;

    if (h == NULL || h->a + h->an < tx_len(x->a))
        return;
    if (h->an > 0 && h->bn > 0) {
        h->an--;
        h->bn--;
    } else {
        /* The mark before it is like the final one. */
        h->a--;
        h->b--;
    }
    if (h->an == 0 && h->bn == 0)
        x->n--;
}

/* Finds what to compare: everything between what is common, extended to
 * whole paragraphs. 0: the texts are the same. */
static int region(Diff *x, TxHunk *all)
{
    u32 la = tx_len(x->a), lb = tx_len(x->b), ea, eb, more;

    all->a = common_start(x->a, x->b);
    if (all->a == la && all->a == lb)
        return 0;
    ea = common_end(x, GUS_MIN(la, lb) - all->a);
    eb = lb - ea;
    ea = la - ea;
    if (all->a == la || all->a == lb)
        all->a--;               /* one text is the start of the other */
    all->a = all->b = tx_para_start(x->a, all->a);
    if (ea < all->a + 1 || eb < all->b + 1 || tx_char(x->a, ea - 1) != '\n' ||
        tx_char(x->b, eb - 1) != '\n') {
        more = tx_para_end(x->a, ea) + 1 - ea;
        ea += more;
        eb += more;
    }
    all->an = ea - all->a;
    all->bn = eb - all->b;
    return 1;
}

int tx_diff(const TxStore *a, const TxStore *b, TxHunk **out, u16 *n)
{
    Diff *x = (Diff *)mem_pcalloc(sizeof *x);
    TxHunk all;
    int rc = GE_OK;

    *out = NULL;
    *n = 0;
    if (x == NULL)
        return GE_NOMEM;
    x->a = a;
    x->b = b;
    if (region(x, &all)) {
        for (x->cap = CAP; x->cap >= CAP_MIN && x->trace == NULL; )
            if ((x->trace = (u16 *)mem_palloc((u16)(2 *
                                trace_at((int)x->cap + 1)))) == NULL)
                x->cap = (u16)(x->cap / 2);
        x->v = (u16 *)mem_pcalloc((u16)(2 * (2 * x->cap + 4)));
        rc = x->trace != NULL && x->v != NULL ? by_paras(x, &all) : GE_NOMEM;
        seq_free(&x->sa);
        seq_free(&x->sb);
        spare_mark(x);
    }
    mem_pfree(x->trace);
    mem_pfree(x->v);
    if (rc == GE_OK) {
        *out = x->h;
        *n = x->n;
    } else {
        mem_pfree(x->h);
    }
    mem_pfree(x);
    return rc;
}

/* ================= what is made of it ================= */

/* The numbers the styles of `from` have in d, which gets those it lacks. */
static int style_map(TxDoc *d, const TxDoc *from, u8 *map)
{
    int i, id, n = tx_style_count(from);

    for (i = 0; i < n; i++) {
        id = i < TXS_USER ? i : tx_style_id(d, tx_style_name(from, i), 1);
        if (id < 0)
            return id;
        map[i] = (u8)id;
    }
    return GE_OK;
}

static u16 mapped(const u8 *map, u16 pattr)
{
    return (u16)((pattr & ~TXP_STYLE) | map[pattr & TXP_STYLE]);
}

/* Inserts [from, from + n) of b into d at pos. */
static int insert_marked(TxDoc *d, u32 pos, const TxDoc *b, u32 from, u32 n,
                         const u8 *map)
{
    u8 buf[PIECE];
    u16 k, attr;
    int rc = GE_OK;

    for (; n > 0 && rc == GE_OK; n -= k, from += k, pos += k) {
        k = tx_run(b->text, from, buf, (u16)GUS_MIN(n, sizeof buf), &attr);
        rc = tx_insert(d->text, pos, buf, k,
                       (u16)(buf[0] == '\n'
                             ? mapped(map, attr) | TXP_SUG_INS
                             : attr | TXA_SUG_INS));
    }
    return rc;
}

int tx_diff_mark(TxDoc *d, const TxDoc *b, u16 *n)
{
    TxHunk *h;
    int rc = tx_diff_mark_all(d, b, &h, n);

    mem_pfree(h);
    return rc;
}

int tx_diff_mark_all(TxDoc *d, const TxDoc *b, TxHunk **out, u16 *n)
{
    u8 map[TXS_MAX];
    TxHunk *h = NULL;
    u16 i;
    int rc = style_map(d, b, map);

    *n = 0;
    *out = NULL;
    if (rc == GE_OK)
        rc = tx_diff(d->text, b->text, &h, n);
    if (rc != GE_OK)
        return rc;
    /* From the last to the first: the positions before stay right. */
    for (i = *n; i > 0 && rc == GE_OK; i--) {
        const TxHunk *x = &h[i - 1];

        if (x->an > 0)
            rc = tx_set_attr(d->text, x->a, x->an, TXA_SUG_DEL, TXA_SUG_DEL);
        if (x->an > 0 && rc == GE_OK)
            rc = tx_set_pattr(d->text, x->a, x->an, TXP_SUG_DEL, TXP_SUG_DEL);
        if (rc == GE_OK)
            rc = insert_marked(d, x->a + x->an, b, x->b, x->bn, map);
    }
    if (rc == GE_OK)
        *out = h;
    else
        mem_pfree(h);
    return rc;
}

/* ---- the operations from one document to another ---- */

typedef struct Morph {
    TxDoc *d;
    const TxDoc *old;
    TxEmit emit;
    void *ctx;
    u8 map[TXS_MAX];
    u16 len;                /* of the operation being made */
    u16 full;               /* what its full form will take, at most */
    u32 at;                 /* where it is in the text as it will be */
    i32 grown;              /* characters it adds so far */
    u8 text[PIECE];
    u8 op[TX_OP_MAX];
} Morph;

static int flush(Morph *m)
{
    int rc = m->len ? m->emit(m->ctx, m->op, m->len) : GE_OK;

    m->len = m->full = 0;
    m->at = 0;
    m->grown = 0;
    return rc;
}

/* Makes room for a component of k bytes in full and goes to position pos. */
static int go_to(Morph *m, u32 pos, u32 k)
{
    int rc = GE_OK;

    /* Room is left for the comments that a deletion touches. */
    if (m->len > 0 && m->full + k + 8 > TX_OP_MAX / 2)
        rc = flush(m);
    if (pos > m->at)
        m->len = tx_op_add_retain(m->op, m->len, TX_OP_MAX, pos - m->at);
    m->at = pos;
    m->full = (u16)(m->full + k + 8);
    return rc;
}

/* Deletes n characters at pos. */
static int morph_delete(Morph *m, u32 pos, u32 n)
{
    u32 now;
    u16 k, i, r, attr, bytes;
    int rc = GE_OK;

    for (; n > 0 && rc == GE_OK; n -= k) {
        /* Where they are in the text as it is. */
        now = (u32)((i32)pos - m->grown);
        k = (u16)GUS_MIN(n, TX_OP_SPAN);
        for (i = 0, bytes = 0; i < k; i = (u16)(i + r)) {
            r = tx_run(m->d->text, now + i, NULL, (u16)(k - i), &attr);
            bytes = (u16)(bytes + r + 5);
        }
        rc = go_to(m, pos, bytes);
        if (rc == GE_OK)
            m->len = tx_op_add_delete(m->op, m->len, TX_OP_MAX, k);
        m->grown -= (i32)k;
    }
    return rc;
}

static int morph_insert(Morph *m, u32 pos, u32 from, u32 n)
{
    u16 k, attr;
    int rc = GE_OK;

    for (; n > 0 && rc == GE_OK; n -= k, from += k, pos += k) {
        k = tx_run(m->old->text, from, m->text, (u16)GUS_MIN(n, PIECE),
                   &attr);
        if (m->text[0] == '\n')
            attr = mapped(m->map, attr);
        rc = go_to(m, pos, k + 6U);
        if (rc == GE_OK)
            m->len = tx_op_add_insert(m->op, m->len, TX_OP_MAX, m->text, k,
                                      attr);
        m->at += k;
        m->grown += (i32)k;
    }
    return rc;
}

static int morph_text(Morph *m)
{
    TxHunk *h;
    u16 n, i;
    int rc = tx_diff(m->d->text, m->old->text, &h, &n);

    /* First to last, so everything before a place is as in the old text: its
     * position is that of the old one. */
    for (i = 0; i < n && rc == GE_OK; i++) {
        rc = morph_delete(m, h[i].b, h[i].an);
        if (rc == GE_OK)
            rc = morph_insert(m, h[i].b, h[i].b, h[i].bn);
    }
    if (rc == GE_OK)
        rc = flush(m);
    mem_pfree(h);
    return rc;
}

/* The texts are the same now; the attributes follow. */
static int morph_attrs(Morph *m)
{
    const TxStore *t = m->d->text, *o = m->old->text;
    u32 pos, len = tx_len(o);
    u16 k, attr, want;
    int rc = GE_OK;

    for (pos = 0; pos < len && rc == GE_OK; pos += k) {
        k = tx_run(o, pos, NULL, TX_OP_SPAN, &want);
        k = tx_run(t, pos, NULL, k, &attr);
        if (tx_char(o, pos) == '\n') {
            want = mapped(m->map, want);
            if (want != attr)
                rc = m->emit(m->ctx, m->op,
                             tx_op_pattr(m->op, TX_OP_MAX, pos, 1, 0xFFFF,
                                         want));
        } else if (want != attr) {
            rc = m->emit(m->ctx, m->op, tx_op_attr(m->op, TX_OP_MAX, pos, k,
                                                   TXA_CHARMASK, want));
        }
    }
    return rc;
}

/* Properties that belong to the file and not to its text. */
static int kept_prop(const char *key)
{
    return strcmp(key, "rev") == 0 || strcmp(key, "history") == 0;
}

static int morph_props(Morph *m)
{
    const char *key, *v, *now;
    int i, rc = GE_OK;

    for (i = 0; rc == GE_OK && (key = tx_prop_key(m->old, i)) != NULL; i++) {
        v = tx_prop_value(m->old, i);
        now = tx_prop_get(m->d, key);
        if (!kept_prop(key) && (now == NULL || strcmp(now, v) != 0))
            rc = m->emit(m->ctx, m->op,
                         tx_op_prop(m->op, TX_OP_MAX, key, v));
    }
    for (i = 0; rc == GE_OK && (key = tx_prop_key(m->d, i)) != NULL; ) {
        if (kept_prop(key) || tx_prop_get(m->old, key) != NULL) {
            i++;
            continue;
        }
        rc = m->emit(m->ctx, m->op, tx_op_prop(m->op, TX_OP_MAX, key, ""));
    }
    return rc;
}

static int same_comment(const TxComment *x, const TxComment *y)
{
    return x->parent == y->parent && x->flags == y->flags &&
           x->time == y->time && x->from == y->from && x->to == y->to &&
           strcmp(x->author, y->author) == 0 && strcmp(x->text, y->text) == 0;
}

static int morph_comments(Morph *m)
{
    TxComment c, now;
    int i, k, rc = GE_OK;

    for (i = 0; rc == GE_OK && tx_cmt_get(m->d, i, &now) == GE_OK; ) {
        if (tx_cmt_find(m->old, now.id) >= 0) {
            i++;
            continue;
        }
        now.text = NULL;
        rc = m->emit(m->ctx, m->op, tx_op_cmt(m->op, TX_OP_MAX, &now));
    }
    for (i = 0; rc == GE_OK && tx_cmt_get(m->old, i, &c) == GE_OK; i++) {
        k = tx_cmt_find(m->d, c.id);
        if (k < 0 || tx_cmt_get(m->d, k, &now) != GE_OK ||
            !same_comment(&c, &now))
            rc = m->emit(m->ctx, m->op, tx_op_cmt(m->op, TX_OP_MAX, &c));
    }
    return rc;
}

int tx_morph(TxDoc *d, const TxDoc *old, TxEmit emit, void *ctx)
{
    Morph *m = (Morph *)mem_pcalloc(sizeof *m);
    int rc;

    if (m == NULL)
        return GE_NOMEM;
    m->d = d;
    m->old = old;
    m->emit = emit;
    m->ctx = ctx;
    rc = style_map(d, old, m->map);
    if (rc == GE_OK)
        rc = morph_text(m);
    if (rc == GE_OK)
        rc = morph_attrs(m);
    if (rc == GE_OK)
        rc = morph_props(m);
    if (rc == GE_OK)
        rc = morph_comments(m);
    mem_pfree(m);
    return rc;
}
