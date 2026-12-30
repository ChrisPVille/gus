/* t_diff.c -- differences of texts, what is made of them, and operations
 * joined for the history. */
#include "gus.h"
#include "gtest.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "tx_int.h"

#ifdef GUS_HOST
#define ROUNDS 400
#else
#define ROUNDS 15
#endif

static u8 opa[TX_OP_MAX], opb[TX_OP_MAX], tmp[TX_OP_MAX];
static u32 seed = 11;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16 & 0x7FFF) % n);
}

/* Puts plain text into a document; a letter after ^ is bold. */
static void put(TxDoc *d, const char *s)
{
    u32 pos = 0;
    u16 attr;

    for (; *s; s++) {
        attr = 0;
        if (*s == '^') {
            s++;
            attr = TXA_BOLD;
        }
        CHECK_EQ(tx_insert(d->text, pos++, (const u8 *)s, 1, attr), GE_OK);
    }
}

static TxDoc *text(const char *s)
{
    TxDoc *d;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    put(d, s);
    return d;
}

/* The hunks are in order, what is between them is the same, and no final
 * mark is in one. *changed: characters in them. */
static int good(const TxStore *a, const TxStore *b, const TxHunk *h, u16 n,
                u32 *changed)
{
    u32 pa = 0, pb = 0;
    u16 i;

    *changed = 0;
    for (i = 0; i <= n; i++) {
        u32 ea = i < n ? h[i].a : tx_len(a), eb = i < n ? h[i].b : tx_len(b);

        if (ea < pa || ea - pa != eb - pb)
            return 0;
        for (; pa < ea; pa++, pb++)
            if (tx_char(a, pa) != tx_char(b, pb))
                return 0;
        if (i == n)
            break;
        pa += h[i].an;
        pb += h[i].bn;
        if (pa >= tx_len(a) || pb >= tx_len(b) || h[i].an + h[i].bn == 0)
            return 0;
        *changed += h[i].an + h[i].bn;
    }
    return 1;
}

/* The differences as text: [-old-]{+new+}. */
static const char *shown(const char *was, const char *is)
{
    static char out[400];
    TxDoc *a = text(was), *b = text(is);
    u32 pos, len;
    u16 n, attr, k = 0, last = 0;

    CHECK_EQ(tx_diff_mark(a, b, &n), GE_OK);
    len = tx_len(a->text);
    for (pos = 0; pos < len && k < sizeof out - 8; pos++) {
        attr = (u16)(tx_char(a->text, pos) == '\n' ? 0 :
                     tx_attr(a->text, pos) & (TXA_SUG_INS | TXA_SUG_DEL));
        if (attr != last && last)
            out[k++] = last == TXA_SUG_INS ? '}' : ']';
        if (attr != last && attr)
            out[k++] = attr == TXA_SUG_INS ? '{' : '[';
        last = attr;
        if (pos + 1 < len)
            out[k++] = (char)tx_char(a->text, pos);
    }
    if (last)
        out[k++] = last == TXA_SUG_INS ? '}' : ']';
    out[k] = '\0';
    CHECK_EQ(tx_check(a->text), GE_OK);
    tx_doc_free(a);
    tx_doc_free(b);
    return out;
}

/* ---- who made the changes (SY-6) ---- */

#define BLAME_MAX 400
#define PEOPLE 5

/* Each change is by one of several; an array by characters is the reference. */
static void one_blame(void)
{
    static const char *const names[PEOPLE] = { "Ann", "Bob", "Cy", "Di", "Ed" };
    static u8 by[BLAME_MAX], gone[BLAME_MAX];   /* 0: nobody */
    static u16 from[BLAME_MAX];         /* 0xFFFF: not of the old text */
    TxDoc *old = text("one two three four five six seven eight nine ten"),
          *d = text("one two three four five six seven eight nine ten");
    TxWho who[PEOPLE], other;
    TxBlame *b;
    TxHunk *h;
    TxComment c;
    u32 pos, len = tx_len(d->text), p, q;
    u16 i, k, n, at, w, attr, kind, bad = 0;
    int s;

    for (i = 0; i < BLAME_MAX; i++) {
        from[i] = i;
        by[i] = gone[i] = 0;
    }
    for (i = 0; i < PEOPLE; i++) {
        who[i].author = names[i];
        who[i].time = 100UL + i;
    }
    other.author = "?";
    other.time = 7;
    CHECK_EQ(tx_blame_new(&b, len), GE_OK);
    for (k = rnd(25); k > 0; k--) {
        w = rnd(PEOPLE);
        n = (u16)(rnd(6) + 1);
        at = rnd((u16)len);             /* never behind the last mark */
        if (rnd(2) && len + n < BLAME_MAX) {
            n = tx_op_insert(opa, TX_OP_MAX, at, (const u8 *)"xy zyx", n, 0);
            CHECK_EQ(tx_op_apply(d, opa, n), GE_OK);
            CHECK_EQ(tx_blame_op(b, opa, n, w), GE_OK);
            n = (u16)(tx_len(d->text) - len);
            memmove(by + at + n, by + at, (u16)(len - at));
            memmove(from + at + n, from + at, (u16)((len - at) * 2));
            for (i = at; i < at + n; i++) {
                by[i] = (u8)(w + 1);
                from[i] = 0xFFFF;
            }
        } else if (at + n < len) {
            for (i = at; i < at + n; i++)
                if (from[i] != 0xFFFF)
                    gone[from[i]] = (u8)(w + 1);
            memmove(by + at, by + at + n, (u16)(len - at - n));
            memmove(from + at, from + at + n, (u16)((len - at - n) * 2));
            n = tx_op_delete(opa, TX_OP_MAX, at, n);
            CHECK_EQ(tx_op_apply(d, opa, n), GE_OK);
            CHECK_EQ(tx_blame_op(b, opa, n, w), GE_OK);
        }
        len = tx_len(d->text);
        CHECK_EQ(tx_blame_len(b), len);
    }
    CHECK_EQ(tx_diff_mark_all(old, d, &h, &n), GE_OK);
    CHECK_EQ(tx_blame_adopt(b, old, h, n, who, PEOPLE, &other), GE_OK);
    mem_pfree(h);
    for (pos = p = q = 0; pos < tx_len(old->text); pos++) {
        attr = tx_attr(old->text, pos);
        kind = attr & TXA_SUG_DEL ? TXC_DEL : attr & TXA_SUG_INS ? TXC_INS : 0;
        w = kind == TXC_DEL ? gone[p] : kind == TXC_INS ? by[q] : 0;
        s = kind ? tx_sug_at(old, pos, (u8)kind) : -1;
        if (kind) {
            /* What is a change by the comparison only is somebody's, too. */
            if (s < 0 || tx_cmt_get(old, s, &c) != GE_OK ||
                strcmp(c.author, "?") == 0 ||
                (w && (strcmp(c.author, names[w - 1]) != 0 ||
                       c.time != 99UL + w)))
                bad++;
        }
        p += kind != TXC_INS;
        q += kind != TXC_DEL;
    }
    CHECK_EQ(bad, 0);
    CHECK_EQ(q, len);
    CHECK_EQ(tx_check(old->text), GE_OK);
    tx_blame_free(b);
    tx_doc_free(old);
    tx_doc_free(d);
}

static void test_blame(void)
{
    TxBlame *b;
    u16 i;

    for (i = 0; i < ROUNDS; i++)
        one_blame();
    /* Operations of another text are refused, not followed. */
    CHECK_EQ(tx_blame_new(&b, 5), GE_OK);
    CHECK_EQ(tx_blame_op(b, opa, tx_op_delete(opa, TX_OP_MAX, 3, 9), 0),
             GE_RANGE);
    tx_blame_free(b);
    CHECK_EQ(tx_blame_new(&b, 5), GE_OK);
    CHECK_EQ(tx_blame_op(b, opa, tx_op_insert(opa, TX_OP_MAX, 9,
                                              (const u8 *)"x", 1, 0), 0),
             GE_RANGE);
    tx_blame_free(b);
}

static void test_shown(void)
{
    CHECK_STR(shown("same", "same"), "same");
    CHECK_STR(shown("", "new"), "{new}");
    CHECK_STR(shown("gone", ""), "[gone]");
    CHECK_STR(shown("the quick fox", "the slow fox"), "the [quick]{slow} fox");
    CHECK_STR(shown("one two three", "one three"), "one [two ]three");
    CHECK_STR(shown("a red fox ran", "a blue cat ran"),
              "a [red fox]{blue cat} ran");
    CHECK_STR(shown("first\nsecond", "first\nmiddle\nsecond"),
              "first\n{middle}\nsecond");
    CHECK_STR(shown("first", "first\nlast"), "first\n{last}");
    CHECK_STR(shown("first\nlast", "first"), "first\n[last]");
    CHECK_STR(shown("one\ntwo\nthree", "one\n2\nthree"),
              "one\n[two]{2}\nthree");
    CHECK_STR(shown("a b", "a, b"), "a{,} b");
    /* A mark cannot be marked: it stays. */
    CHECK_STR(shown("join\nthese", "join these"), "join\n{ }these");
}

/* ---- against the slow way ---- */

/* Length of the longest common subsequence of two texts of words. */
static u16 lcs(const u8 *a, u16 na, const u8 *b, u16 nb)
{
    static u16 row[2][81];
    u16 i, j;

    memset(row, 0, sizeof row);
    for (i = 1; i <= na; i++)
        for (j = 1; j <= nb; j++)
            row[i & 1][j] = a[i - 1] == b[j - 1]
                                ? (u16)(row[(i - 1) & 1][j - 1] + 1)
                                : GUS_MAX(row[(i - 1) & 1][j],
                                          row[i & 1][j - 1]);
    return row[na & 1][nb];
}

/* One paragraph, whose words are one character each and stand between
 * punctuation: then hunks are as few as can be. Points and dashes are pieces
 * of their own, so all characters count. */
static void test_fewest(void)
{
    static u8 s[2][81];
    TxDoc *d[2];
    TxHunk *h;
    u32 changed;
    u16 r, k, i, n, len[2];
    int bad = 0;

    for (r = 0; r < ROUNDS; r++) {
        for (k = 0; k < 2; k++) {
            len[k] = rnd(80);
            for (i = 0; i < len[k]; i++)
                s[k][i] = (u8)"+-*/=."[rnd((u16)(2 + r % 5))];
            CHECK_EQ(tx_doc_new(&d[k]), GE_OK);
            if (len[k])
                CHECK_EQ(tx_insert(d[k]->text, 0, s[k], len[k], 0), GE_OK);
        }
        CHECK_EQ(tx_diff(d[0]->text, d[1]->text, &h, &n), GE_OK);
        if (!good(d[0]->text, d[1]->text, h, n, &changed))
            bad++;
        /* Changes up to NEAR = 2 apart are one: at most 4 more for each. */
        i = (u16)(len[0] + len[1] -
                  2 * lcs(s[0], len[0], s[1], len[1]));
        if (changed < i || changed > i + 4UL * i)
            bad++;
        mem_pfree(h);
        tx_doc_free(d[0]);
        tx_doc_free(d[1]);
    }
    CHECK_EQ(bad, 0);
}

/* ---- random documents ---- */

static const char *const word[] = {
    "the ", "mill ", "stood ", "by ", "a ", "river", ", ", "\n", "and ",
    "wheel ", ". ", "\n", "turned ", "\t", "\344\366 ", "no 7 "
};

static int emit(void *ctx, const u8 *op, u16 n)
{
    static u8 full[TX_OP_MAX];
    TxDoc *d = (TxDoc *)ctx;
    u16 len;
    int rc = n ? tx_op_complete(d, op, n, full, sizeof full, &len)
               : GE_TOOBIG;

    return rc == GE_OK ? tx_op_apply(d, full, len) : rc;
}

static void random_edits(TxDoc *d, u16 n)
{
    static const char *const more[] = { "zeta", "alpha", "gamma" };
    const char *s;
    u16 len, k;
    u32 pos;

    for (; n > 0; n--) {
        len = (u16)(tx_len(d->text) - 1);
        pos = len ? rnd(len) : 0;
        k = rnd(60);
        k = (u16)GUS_MIN(k, len - pos);
        switch (rnd(5)) {
        case 0:
            if (k)
                CHECK_EQ(tx_delete(d->text, pos, k), GE_OK);
            break;
        case 1:
            CHECK_EQ(tx_set_attr(d->text, pos, k, 0xFFF, rnd(8)), GE_OK);
            break;
        case 2:
            CHECK_EQ(tx_set_pattr(d->text, pos, k, 0xFFFF,
                                  (u16)tx_style_id(d, more[rnd(3)], 1)),
                     GE_OK);
            break;
        default:
            s = word[rnd(GUS_COUNT(word))];
            CHECK_EQ(tx_insert(d->text, pos, (const u8 *)s, (u16)strlen(s),
                               (u16)(*s == '\n' ? rnd(17) : rnd(4))), GE_OK);
        }
    }
}

static TxDoc *random_text(u16 words)
{
    TxDoc *d;
    const char *s;
    u32 pos = 0;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    for (; words > 0; words--) {
        s = word[rnd(GUS_COUNT(word))];
        CHECK_EQ(tx_insert(d->text, pos, (const u8 *)s, (u16)strlen(s), 0),
                 GE_OK);
        pos += strlen(s);
    }
    return d;
}

static const char *saved(const TxDoc *d, int which)
{
    static char out[2][12000];
    IoWr w;

    io_wr_mem(&w, (u8 *)out[which], sizeof out[0] - 1);
    CHECK_EQ(tx_gw_save(d, &w, 0), GE_OK);
    out[which][w.len] = '\0';
    return out[which];
}

static TxDoc *copy(const TxDoc *d)
{
    TxDoc *c = NULL;
    const char *s = saved(d, 0);
    IoRd r;

    io_rd_mem(&r, (const u8 *)s, (u16)strlen(s));
    CHECK_EQ(tx_gw_load(&c, &r), GE_OK);
    return c;
}

static void comment(TxDoc *d, u16 id, u16 parent, const char *s)
{
    TxComment c;
    u16 len = (u16)tx_len(d->text);

    memset(&c, 0, sizeof c);
    c.id = id;
    c.parent = parent;
    c.from = rnd(len);
    c.to = c.from + rnd((u16)(len - c.from));
    c.author = "Ann";
    c.text = s;
    CHECK_EQ(emit(d, opa, tx_op_cmt(opa, sizeof opa, &c)), GE_OK);
}

/* The whole way: the two documents, unlike in every respect, become the
 * same file. */
static void test_morph(void)
{
    TxDoc *a, *b;
    TxHunk *h;
    u32 changed;
    u16 r, n;
    int bad = 0;

    for (r = 0; r < ROUNDS / 2; r++) {
        a = random_text(rnd(r % 7 ? 150 : 700));
        random_edits(a, 3);
        comment(a, 1, 0, "one");
        comment(a, 2, 1, "two");
        CHECK_EQ(tx_prop_set(a, "title", "A"), GE_OK);
        CHECK_EQ(tx_prop_set(a, "history", "64"), GE_OK);
        b = copy(a);
        random_edits(b, (u16)(1 + rnd(r % 3 ? 5 : 60)));
        comment(b, 1, 0, "changed");
        comment(b, 5, 0, "new");
        if (r % 2)
            CHECK_EQ(tx_prop_set(b, "lang", "de"), GE_OK);
        else
            CHECK_EQ(tx_prop_set(b, "title", ""), GE_OK);
        CHECK_EQ(tx_diff(a->text, b->text, &h, &n), GE_OK);
        if (!good(a->text, b->text, h, n, &changed))
            bad++;
        mem_pfree(h);
        CHECK_EQ(tx_morph(a, b, emit, a), GE_OK);
        CHECK_EQ(tx_check(a->text), GE_OK);
        /* The order of properties may differ: compare from the text on. */
        if (strcmp(strchr(saved(a, 0), '@'), strchr(saved(b, 1), '@')) != 0)
            bad++;
        tx_doc_free(a);
        tx_doc_free(b);
    }
    CHECK_EQ(bad, 0);
}

/* So much has changed that the search gives up its path now and then. */
static void test_large(void)
{
    TxDoc *a = random_text(3000), *b = random_text(3000);
    TxHunk *h;
    u32 changed;
    u16 n;

    CHECK_EQ(tx_diff(a->text, b->text, &h, &n), GE_OK);
    CHECK(good(a->text, b->text, h, n, &changed));
    CHECK(n > 0);
    mem_pfree(h);
    CHECK_EQ(tx_morph(a, b, emit, a), GE_OK);
    CHECK_EQ(tx_checksum(a->text), tx_checksum(b->text));
    tx_doc_free(a);
    tx_doc_free(b);
}

/* ---- joined operations ---- */

/* Any two operations: if they join, the one does what both do, and its
 * inverse takes both back. */
static void test_join(void)
{
    TxDoc *a, *b;
    u32 pos = 0, before;
    u16 r, i, n, na, nb, k, joined = 0;
    int bad = 0;

    for (r = 0; r < ROUNDS; r++) {
        a = random_text(30);
        put(a, "a^b^c");
        b = copy(a);
        CHECK_EQ(tx_checksum(a->text), tx_checksum(b->text));
        before = tx_checksum(a->text);
        na = 0;
        for (i = 0; i < 12; i++) {
            if (i == 0 || rnd(12) == 0)
                pos = rnd((u16)(tx_len(a->text) - 4));
            k = (u16)(1 + rnd(3));
            switch (rnd(r % 4 ? 4 : 2)) {
            case 0:
            case 1:
                n = rnd(6) ? tx_op_insert(tmp, sizeof tmp, pos,
                                          (const u8 *)"xyz", k, r % 3)
                           : tx_op_insert(tmp, sizeof tmp, pos,
                                          (const u8 *)"\n", k = 1, 0);
                pos += k;
                break;
            case 2:
                k = (u16)GUS_MIN(k, pos);
                pos -= k;
                n = k ? tx_op_delete(tmp, sizeof tmp, pos, k) : 0;
                break;
            default:
                n = pos + k < tx_len(a->text)
                        ? tx_op_delete(tmp, sizeof tmp, pos, k) : 0;
            }
            if (n == 0)
                continue;
            CHECK_EQ(tx_op_complete(a, tmp, n, opb, sizeof opb, &nb), GE_OK);
            CHECK_EQ(tx_op_apply(a, opb, nb), GE_OK);
            if (na == 0) {
                memcpy(opa, opb, na = nb);
            } else if (tx_op_join(opa, &na, sizeof opa, opb, nb)) {
                joined++;
            } else {
                CHECK_EQ(tx_op_apply(b, opa, na), GE_OK);
                before = tx_checksum(b->text);
                memcpy(opa, opb, na = nb);
            }
        }
        if (na == 0)
            opa[na++] = TXO_RETAIN, opa[na++] = 0;
        CHECK_EQ(tx_op_validate(opa, na, tx_len(b->text)), GE_OK);
        CHECK_EQ(tx_op_apply(b, opa, na), GE_OK);
        if (tx_checksum(a->text) != tx_checksum(b->text))
            bad++;
        CHECK_EQ(tx_op_invert(opa, na, opb, sizeof opb, &nb), GE_OK);
        CHECK_EQ(tx_op_apply(b, opb, nb), GE_OK);
        if (tx_checksum(b->text) != before)
            bad++;
        tx_doc_free(a);
        tx_doc_free(b);
    }
    CHECK_EQ(bad, 0);
    CHECK(joined > ROUNDS);
}

/* What it is for: 1,000 characters typed are one operation. */
static void test_join_typing(void)
{
    TxDoc *d = text("");
    u16 na = 0, nb, i;

    for (i = 0; i < 1000; i++) {
        nb = tx_op_insert(opb, sizeof opb, i, (const u8 *)"abc" + i % 3, 1,
                          0);
        CHECK_EQ(tx_op_apply(d, opb, nb), GE_OK);
        if (i == 0)
            memcpy(opa, opb, na = nb);
        else
            CHECK(tx_op_join(opa, &na, sizeof opa, opb, nb));
    }
    CHECK_EQ(na, 1000 + 4);
    tx_doc_free(d);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(260000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_shown);
    GT_RUN(test_blame);
    GT_RUN(test_fewest);
    GT_RUN(test_morph);
    GT_RUN(test_large);
    GT_RUN(test_join);
    GT_RUN(test_join_typing);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_locks(), 0);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
