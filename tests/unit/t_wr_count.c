/* t_wr_count.c -- Write: a page table that is made after changes takes over
 * what they did not touch, and is the same as one made from the start. */
#include "gus.h"
#include "gtest.h"
#include "t_wr.h"

#ifdef GUS_HOST
#define ROUNDS 60
#define SERIES 20
#define SWEEP 120
#define REFS 150
#else
#define ROUNDS 12
#define SERIES 1
#define SWEEP 5
#define REFS 40
#endif
#define PARAS 90

static u16 rnd(u16 n)
{
    static u32 seed = 20270101UL;

    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

static void apply(WrDoc *d, const u8 *op, u16 n)
{
    int rc;

    CHECK(n > 0);
    rc = doc_apply(d->doc, op, n, 0);
    CHECK(rc == GE_OK || rc == GE_TOOBIG);      /* then nothing has changed */
}

static void insert(WrDoc *d, u32 pos, const char *s, u16 attr)
{
    u8 op[120];
    u16 n;

    while (*s) {                /* a paragraph mark is alone in its run */
        for (n = 1; s[0] != '\n' && s[n] && s[n] != '\n'; n++)
            ;
        apply(d, op, tx_op_insert(op, sizeof op, pos, (const u8 *)s, n, attr));
        pos += n;
        s += n;
    }
}

/* For the paragraphs that pos .. pos + n touches: it is their marks that have
 * the attributes. */
static void para_attr(WrDoc *d, u32 pos, u32 n, u16 mask, u16 value)
{
    u8 op[60];
    const TxStore *t = d->tx->text;
    u32 end = pos + n, last = tx_len(t) - 1;

    end = tx_para_end(t, GUS_MIN(end, last));
    end = GUS_MIN(end, last);
    apply(d, op, tx_op_pattr(op, sizeof op, pos, end + 1 - pos, mask, value));
}

/* Steps until the table is there; returns how many. */
static u16 count(WrDoc *d)
{
    u16 n = 0;

    while (!wr_pages_valid(d) && !d->map_failed && n < 20000) {
        (void)wr_pages_slice(d);
        n++;
    }
    CHECK(wr_pages_valid(d));
    return n;
}

/* The table as it is against one made from the start. Returns how many steps
 * that took. */
static u16 same_as_new(WrDoc *d)
{
    static WrPage was[200];
    const u16 n = d->entries, pages = d->npages;
    const i16 first = d->first_page;
    u16 steps;

    CHECK(n <= GUS_COUNT(was));
    memcpy(was, mem_lock(d->pages), n * sizeof *was);
    mem_unlock(d->pages);
    d->changes++;               /* without an operation: nothing holds */
    steps = count(d);
    CHECK_EQ(d->entries, n);
    CHECK_EQ(d->npages, pages);
    CHECK_EQ(d->first_page, first);
    CHECK(memcmp(was, mem_lock(d->pages), n * sizeof *was) == 0);
    mem_unlock(d->pages);
    return steps;
}

static WrDoc *open_filled(void)
{
    wt_open_mem();
    CHECK_EQ(app_new("write"), GE_OK);
    wt_fill(wt_win()->d, PARAS);
    return wt_win()->d;
}

/* A letter in the middle, at the end and at the start costs some pages. */
static void test_short(void)
{
    WrDoc *d = open_filled();
    u16 all, n;
    u32 len;

    (void)count(d);
    len = tx_len(d->tx->text);
    insert(d, len / 2, "a", 0);
    n = count(d);
    all = same_as_new(d);
    CHECK(n * 2 < all);
    insert(d, len - 2, "b", 0);
    CHECK(count(d) * 2 < all);
    insert(d, 3, "c", 0);
    CHECK(count(d) * 2 < all);
    (void)same_as_new(d);
    /* A paragraph more: what follows has to be laid out. */
    insert(d, len / 2, "\n", 0);
    CHECK(count(d) * 4 < all * 3);
    (void)same_as_new(d);
    /* The page setup is about all of them. */
    {
        u8 op[60];

        apply(d, op, tx_op_prop(op, sizeof op, "page", "a5 first=7"));
    }
    (void)count(d);
    CHECK_EQ(d->first_page, 7);
    (void)same_as_new(d);
    insert(d, len / 2, "x", 0);
    (void)count(d);
    CHECK_EQ(d->first_page, 7);
    (void)same_as_new(d);
    /* A comment is not printed. */
    {
        u8 op[200];
        TxComment c;

        memset(&c, 0, sizeof c);
        c.id = 1;
        c.author = "ann";
        c.from = 10;
        c.to = 20;
        apply(d, op, tx_op_cmt(op, sizeof op, &c));
    }
    CHECK(!wr_pages_valid(d));
    CHECK_EQ(count(d), 1);
    (void)same_as_new(d);
    wt_close();
}

/* A count that is broken off by typing, before there is any table, goes on
 * where it was. */
static void test_broken_off(void)
{
    WrDoc *d = open_filled();
    u16 all, n = 0, i;

    CHECK(d->pages == 0);
    d->changes++;
    all = count(d);
    wr_pages_free(d);
    for (i = 0; i < 4; i++) {
        for (n = 0; n < all / 3 && !wr_pages_valid(d); n++)
            (void)wr_pages_slice(d);
        CHECK(!wr_pages_valid(d) || i > 1);
        insert(d, tx_len(d->tx->text) - 1, "a", 0);
    }
    /* More was done than one of them could. */
    CHECK(count(d) * 2 < all);
    (void)same_as_new(d);
    /* What was typed in front of it makes it useless. */
    wr_pages_free(d);
    for (i = 0; i < all / 2; i++)
        (void)wr_pages_slice(d);
    insert(d, 0, "A whole new paragraph.\n", 0);
    (void)count(d);
    (void)same_as_new(d);
    wt_close();
}

/* ---- what makes one page depend on others ---- */

/* A change at many places from a to b, one after another; each time the table is
 * the same as a new one. */
static void sweep(WrDoc *d, const char *what, u32 a, u32 b)
{
    u32 pos;

    b = GUS_MIN(b, tx_len(d->tx->text));
    (void)count(d);
    for (pos = a; pos < b; pos += (b - a) / SWEEP + 1) {
        insert(d, pos, what, 0);
        (void)count(d);
        (void)same_as_new(d);
    }
}

static WrDoc *open_small(void)
{
    WrDoc *d = open_filled();
    u8 op[60];

    apply(d, op, tx_op_prop(op, sizeof op, "page", "a5 margins=35mm first=995"));
    return d;
}

static void styled(WrDoc *d, u16 mask, u16 value)
{
    u8 op[60];
    u32 pos, n;

    for (pos = 0; pos < tx_len(d->tx->text); pos += n) {
        n = tx_len(d->tx->text) - pos;
        n = GUS_MIN(n, 500UL);
        apply(d, op, tx_op_pattr(op, sizeof op, pos, n, mask, value));
    }
}

/* Footnotes that fill several pages, and their numbers. */
static void test_notes(void)
{
    WrDoc *d = open_small();
    int i;

    (void)count(d);
    for (i = 0; i < 100; i++)
        insert(d, 1500, "A note that is so long that there is not room for "
               "all of it at the foot of a page. ", TXA_NOTE);
    sweep(d, "a ", 9700, 13000);
    sweep(d, "a few words ", 7, 99999UL);
    wt_close();
}

/* References behind the page they lead to, which has a number of three digits.
 * A mark alone changes nothing on any page; the count after the first reference
 * could begin behind it. */
static void test_refs(void)
{
    WrDoc *d = open_small();
    u32 at;
    int i;

    insert(d, 300, "bm x", TXA_FIELD);
    (void)count(d);
    CHECK(d->npages > 9);
    CHECK(d->known.plain);
    at = tx_len(d->tx->text) * 2 / 3;
    for (i = 0; i < REFS; i++) {
        insert(d, at, " ", 0);
        insert(d, at, "pageref x", TXA_FIELD);
        if (i % 7 == 0) {
            (void)count(d);
            (void)same_as_new(d);
            CHECK(!d->known.plain);
        }
    }
    sweep(d, "b", 7, 99999UL);
    wt_close();

    /* All at once. */
    d = open_small();
    insert(d, 300, "bm x", TXA_FIELD);
    (void)count(d);
    for (i = 0; i < REFS; i++) {
        insert(d, at, " ", 0);
        insert(d, at, "pageref x", TXA_FIELD);
    }
    (void)count(d);
    (void)same_as_new(d);
    wt_close();
}

/* A list whose numbers get wider than their room. */
static void test_list(void)
{
    WrDoc *d = open_small();

    styled(d, TXP_STYLE, TXS_OL3);
    sweep(d, "\n", 7, 3000);
    sweep(d, "\n\n\n\n\n\n\n\n\n\n\n\n\n\n", 7, 99999UL);
    wt_close();
}

/* A table over many pages, which has its header row on each. That gets higher:
 * the next page may begin with the same row as before, those behind it not. */
static void test_table(void)
{
    WrDoc *d = open_small();
    int i;

    insert(d, 0, "Name\n", 0);
    styled(d, TXP_STYLE, TXS_TR);
    para_attr(d, 0, 0, TXP_STYLE, TXS_TH);
    sweep(d, "a few words", 7, 99999UL);
    sweep(d, "\n", 7, 99999UL);
    for (i = 0; i < SWEEP / 2; i++) {
        insert(d, 1, "more of a header ", 0);
        (void)count(d);
        (void)same_as_new(d);
    }
    /* Text before it, so that it begins further down. */
    for (i = 0; i < SWEEP / 2; i++) {
        insert(d, 0, "\n", 0);
        para_attr(d, 0, 0, TXP_STYLE, TXS_P);
        (void)count(d);
        (void)same_as_new(d);
    }
    wt_close();
}

/* All is to be kept on one page, which cannot be. */
static void test_kept(void)
{
    WrDoc *d = open_small();

    styled(d, TXP_KEEP, TXP_KEEP);
    sweep(d, "a few words ", 7, 99999UL);
    wt_close();
}

/* What takes a page or more: a table whose header rows come again, lines that
 * are all kept together, a long list; and, if `more`, what makes one page depend
 * on others. */
static void big_change(WrDoc *d, u32 pos, u32 rest, int more)
{
    static const u16 style[] = { TXS_TR, TXS_OL, TXS_P, TXS_LI, TXS_P };
    const u32 n = GUS_MIN(rest, 3000UL);
    int i;

    switch (rnd((u16)(more ? 7 : 3))) {
    case 0:
        para_attr(d, pos, n, TXP_STYLE, style[rnd(GUS_COUNT(style))]);
        para_attr(d, pos, 0, TXP_STYLE, rnd(2) ? TXS_TH : TXS_P);
        break;
    case 1:
        para_attr(d, pos, n, TXP_KEEP, rnd(3) ? TXP_KEEP : 0);
        break;
    case 2:
        for (i = 0; i < 12; i++)
            insert(d, pos, rnd(4) ? "Short.\n" : "\n", 0);
        break;
    case 3:
        for (i = 0; i < 9; i++)
            insert(d, pos, "A note that is so long that not all of it has room "
                   "at the foot of a page that is small. ", TXA_NOTE);
        break;
    case 4:
        insert(d, pos, "bm x", TXA_FIELD);
        break;
    case 5:
        insert(d, pos, rnd(2) ? "pageref x" : "ref x", TXA_FIELD);
        break;
    default:
        insert(d, pos, "page", TXA_FIELD);
        break;
    }
}

static void change(WrDoc *d, int more)
{
    static const u16 style[] = {
        TXS_P, TXS_P, TXS_P, TXS_H1, TXS_H2, TXS_LI, TXS_OL, TXS_OL2,
        TXS_CODE, TXS_TR, TXS_TH, TXS_P
    };
    u8 op[120];
    const TxStore *t = d->tx->text;
    const u32 len = tx_len(t) - 1;
    const u32 pos = (u32)rnd(1000) * len / 1000;
    const u32 rest = len - pos;
    u32 n;

    switch (rnd(15)) {
    case 0:
    case 1:
    case 2:
        insert(d, pos, "x", 0);
        break;
    case 3:
        insert(d, pos, "\n", 0);
        break;
    case 4:
        insert(d, pos, "some more words, and then a few", rnd(2) ? TXA_BOLD
                                                                 : 0);
        break;
    case 5:
    case 6:
        n = 1UL + rnd(rnd(3) ? 20 : 900);
        n = GUS_MIN(rest, n);
        if (n > 0)
            apply(d, op, tx_op_delete(op, sizeof op, pos, n));
        break;
    case 7:
        n = rnd(3) ? 0 : GUS_MIN(rest, 800UL);
        para_attr(d, pos, n, TXP_STYLE, style[rnd(GUS_COUNT(style))]);
        break;
    case 8:
        n = rnd(3) ? 0 : GUS_MIN(rest, 2000UL);
        para_attr(d, pos, n, TXP_KEEP, rnd(2) ? TXP_KEEP : 0);
        break;
    case 9:
        para_attr(d, pos, 0, TXP_BREAK, rnd(2) ? TXP_BREAK : 0);
        break;
    case 10:
        (void)doc_undo(d->doc);
        break;
    case 11:
    case 12:
        big_change(d, pos, rest, more);
        break;
    default:
        insert(d, pos, "Another paragraph of the text, which is long enough "
               "for more than one line of it.\n", 0);
        break;
    }
}

/* Changes of all kinds, in the middle of a count, too. */
static void rounds(int n, int more)
{
    WrDoc *d = open_filled();
    u8 op[60];
    const long fails = gt_fails;
    u16 i, k;

    /* Small pages: many of them, and little room on each. */
    apply(d, op, tx_op_prop(op, sizeof op, "page", "a5 margins=35mm"));
    for (i = 0; i < n; i++) {
        for (k = rnd(4); k > 0; k--)
            change(d, more);
        while (tx_len(d->tx->text) < 7000)
            wt_fill(d, 20);
        /* A text that grows gets smaller. */
        while (tx_len(d->tx->text) > 20000UL)
            apply(d, op, tx_op_delete(op, sizeof op, 300, 900));
        if (rnd(20) == 0)
            wr_pages_free(d);
        if (rnd(3) == 0) {
            for (k = rnd(150); k > 0 && !wr_pages_valid(d); k--)
                (void)wr_pages_slice(d);
            change(d, more);
        }
        (void)count(d);
        (void)same_as_new(d);
        if (gt_fails > fails) {
            CHECK_EQ(i, 0xFFFF);        /* which round */
            break;
        }
    }
    CHECK_EQ(mem_locks(), 0);
    wt_close();
}

static void test_random(void)
{
    int i;

    for (i = 0; i < SERIES; i++) {
        rounds(ROUNDS, 0);
        rounds(ROUNDS, 1);
    }
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_short);
    GT_RUN(test_broken_off);
    GT_RUN(test_notes);
    GT_RUN(test_refs);
    GT_RUN(test_list);
    GT_RUN(test_table);
    GT_RUN(test_kept);
    GT_RUN(test_random);
    tk_end();
    return GT_END();
}
