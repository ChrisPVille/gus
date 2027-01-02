/* t_cmt.c -- comments on ranges of a text: operations, anchors under random
 * edits, undo, and the .gw format. */
#include "gus.h"
#include "gtest.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "tx_int.h"

static u8 op[TX_OP_MAX], full[TX_OP_MAX], inv[TX_OP_MAX];
static u32 seed = 7;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16 & 0x7FFF) % n);
}

/* Completes and applies op[0..n); returns the length of full[]. */
static u16 apply(TxDoc *d, u16 n)
{
    u16 len = 0;

    CHECK(n > 0);
    CHECK_EQ(tx_op_complete(d, op, n, full, sizeof full, &len), GE_OK);
    CHECK_EQ(tx_op_apply(d, full, len), GE_OK);
    return len;
}

static void invert(TxDoc *d, u16 n)
{
    u16 len = 0;

    CHECK_EQ(tx_op_invert(full, n, inv, sizeof inv, &len), GE_OK);
    CHECK_EQ(tx_op_apply(d, inv, len), GE_OK);
}

static u16 set(TxDoc *d, u16 id, u16 parent, u32 from, u32 to,
               const char *text)
{
    TxComment c;

    c.id = id;
    c.parent = parent;
    c.flags = 0;
    c.time = 1767000000UL;
    c.from = from;
    c.to = to;
    c.author = "Ann";
    c.text = text;
    return apply(d, tx_op_cmt(op, sizeof op, &c));
}

static TxDoc *load(const char *s)
{
    TxDoc *d = NULL;
    IoRd r;

    io_rd_mem(&r, (const u8 *)s, (u16)strlen(s));
    CHECK_EQ(tx_gw_load(&d, &r), GE_OK);
    return d;
}

static const char *save(const TxDoc *d)
{
    static char out[6000];
    IoWr w;

    io_wr_mem(&w, (u8 *)out, sizeof out - 1);
    CHECK_EQ(tx_gw_save(d, &w, 0), GE_OK);
    out[w.len] = '\0';
    return out;
}

/* "from-to:text" of comment id; "" if there is none. */
static const char *show(const TxDoc *d, u16 id)
{
    static char buf[80];
    TxComment c;

    if (tx_cmt_get(d, tx_cmt_find(d, id), &c) != GE_OK)
        return "";
    gus_fmt(buf, sizeof buf, "%lu-%lu:%s", (unsigned long)c.from,
            (unsigned long)c.to, c.text);
    return buf;
}

static void type(TxDoc *d, u32 pos, const char *s)
{
    (void)apply(d, tx_op_insert(op, sizeof op, pos, (const u8 *)s,
                                (u16)strlen(s), 0));
}

static void test_ops(void)
{
    TxDoc *d = load("%gus write 1\n@p The quick brown fox\n");
    TxComment c;
    u32 used;
    u16 n;

    CHECK_EQ(tx_cmt_count(d), 0);
    CHECK_EQ(tx_cmt_new_id(d), 1);
    CHECK_EQ(tx_cmt_get(d, 0, &c), GE_NOTFOUND);
    n = set(d, 1, 0, 4, 9, "Really?");
    CHECK_STR(show(d, 1), "4-9:Really?");
    invert(d, n);
    CHECK_STR(show(d, 1), "");
    CHECK_EQ(tx_op_apply(d, full, n), GE_OK);
    set(d, 3, 1, 0, 0, "Yes");
    CHECK_STR(show(d, 3), "4-9:Yes");           /* where its parent is */
    CHECK_EQ(tx_cmt_new_id(d), 4);

    type(d, 4, "very ");                        /* at the start: outside */
    CHECK_STR(show(d, 1), "9-14:Really?");
    type(d, 14, "er");                          /* at the end: outside */
    CHECK_STR(show(d, 1), "9-14:Really?");
    type(d, 10, "uu");                          /* inside */
    CHECK_STR(show(d, 1), "9-16:Really?");
    CHECK_STR(show(d, 3), "9-16:Yes");

    /* The deletion of all of it, and its undo. */
    n = apply(d, tx_op_delete(op, sizeof op, 7, 12));
    CHECK_STR(show(d, 1), "7-7:Really?");
    type(d, 7, "x");                            /* an empty range */
    CHECK_STR(show(d, 1), "7-7:Really?");
    n = apply(d, tx_op_delete(op, sizeof op, 7, 1));
    invert(d, n);
    invert(d, apply(d, tx_op_delete(op, sizeof op, 6, 2)));
    CHECK_STR(show(d, 1), "7-7:Really?");

    /* Changed text, and undo of that. */
    n = set(d, 1, 0, 2, 3, "Is it?");
    CHECK_STR(show(d, 1), "2-3:Is it?");
    invert(d, n);
    CHECK_STR(show(d, 1), "7-7:Really?");
    memset(&c, 0, sizeof c);
    c.id = 1;
    n = apply(d, tx_op_cmt(op, sizeof op, &c));
    CHECK_STR(show(d, 1), "");
    CHECK_EQ(tx_cmt_count(d), 1);
    invert(d, n);
    CHECK_STR(show(d, 1), "7-7:Really?");
    CHECK_EQ(tx_cmt_count(d), 2);

    /* What must not be taken. */
    c.text = "a\rb";
    c.author = "Ann";
    n = tx_op_cmt(op, sizeof op, &c);
    CHECK_EQ(tx_op_validate(op, n, 0), GE_FORMAT);
    c.text = "ok";
    c.from = 5;
    c.to = 4;
    n = tx_op_cmt(op, sizeof op, &c);
    CHECK_EQ(tx_op_apply(d, op, n), GE_FORMAT);
    c.to = 90000UL;                             /* beyond the end: cut */
    n = tx_op_cmt(op, sizeof op, &c);
    CHECK_EQ(tx_op_apply(d, op, n), GE_OK);
    CHECK_EQ(tx_cmt_get(d, 0, &c), GE_OK);
    CHECK_EQ(c.to, tx_len(d->text) - 1);
    CHECK_EQ(tx_op_cmt(op, 5, &c), 0);
    used = mem_used();
    c.text = "The same length!";
    apply(d, tx_op_cmt(op, sizeof op, &c));
    c.text = "The same length?";
    apply(d, tx_op_cmt(op, sizeof op, &c));
    CHECK(mem_used() < used + 40);
    tx_doc_free(d);
}

/* ---- random edits ----
 * The oracle marks every character that belongs to a comment. The marked ones
 * always lie together. A character typed between two of them is one too. */
#ifdef GUS_HOST
#define ROUNDS 400
#define LOGGED 2600
#else
#define ROUNDS 12
#define LOGGED 1000
#endif
#define TEXT 240
#define NCMT 6
#define STEPS 25

static u8 in[NCMT][2 * TEXT];
static u16 tlen;

static void o_insert(u16 pos, u16 n)
{
    u16 k;
    u8 mark;

    for (k = 0; k < NCMT; k++) {
        mark = (u8)(pos > 0 && in[k][pos - 1] && in[k][pos]);
        memmove(in[k] + pos + n, in[k] + pos, (size_t)(tlen - pos));
        memset(in[k] + pos, mark, n);
    }
    tlen = (u16)(tlen + n);
}

static void o_delete(u16 pos, u16 n)
{
    u16 k;

    for (k = 0; k < NCMT; k++)
        memmove(in[k] + pos, in[k] + pos + n, (size_t)(tlen - pos - n));
    tlen = (u16)(tlen - n);
}

static int o_same(const TxDoc *d)
{
    TxComment c;
    u16 k, i, n, from;

    if (tx_len(d->text) != tlen || tx_cmt_count(d) != NCMT)
        return 0;
    for (k = 0; k < NCMT; k++) {
        if (tx_cmt_get(d, (int)k, &c) != GE_OK || c.from > c.to ||
            c.to >= tlen)
            return 0;
        for (i = n = from = 0; i < tlen; i++)
            if (in[k][i] && n++ == 0)
                from = i;
        if (n == 0 ? c.from != c.to
                   : c.from != from || c.to != (u32)from + n)
            return 0;
    }
    return 1;
}

typedef struct State {
    u32 sum;
    u32 at[2 * NCMT];
} State;

static void state(const TxDoc *d, State *s)
{
    TxComment c;
    int i;

    memset(s, 0, sizeof *s);
    s->sum = tx_checksum(d->text);
    for (i = 0; tx_cmt_get(d, i, &c) == GE_OK; i++) {
        s->at[2 * i] = c.from;
        s->at[2 * i + 1] = c.to;
    }
}

/* One random operation of one to three changes, or of very many, for the
 * oracle too. */
static u16 random_op(void)
{
    const int many = rnd(8) == 0;
    u16 len = 0, pos = 0, sites = (u16)(many ? 20 + rnd(20) : 1 + rnd(3));
    u16 n, step;

    while (sites-- > 0) {
        if (len > sizeof op - 60)
            break;
        step = rnd((u16)(1 + (tlen - 1 - pos) / (many ? sites + 1 : 2)));
        if (step > 0)
            len = tx_op_add_retain(op, len, sizeof op, step);
        pos = (u16)(pos + step);
        if (rnd(2) && tlen < 2 * TEXT - 20) {
            n = (u16)(1 + rnd(5));
            len = tx_op_add_insert(op, len, sizeof op,
                                   (const u8 *)"abcdefgh", n, rnd(4));
            o_insert(pos, n);
            pos = (u16)(pos + n);
        }
        if (rnd(2) && pos + 1 < tlen) {
            n = (u16)(1 + rnd((u16)GUS_MIN(many ? 4 : 40, tlen - 1 - pos)));
            len = tx_op_add_delete(op, len, sizeof op, n);
            o_delete(pos, n);
        }
    }
    return len;
}

static void test_random(void)
{
    static State was[STEPS];
    static u8 log[STEPS][LOGGED];
    static u16 loglen[STEPS];
    State now;
    TxDoc *d;
    u16 r, i, k, n, a, b;
    int bad = 0;

    for (r = 0; r < ROUNDS && !bad; r++) {
        CHECK_EQ(tx_doc_new(&d), GE_OK);
        for (tlen = 1; tlen < TEXT; tlen = (u16)(tlen + 20))
            type(d, 0, "The text of a letter");
        memset(in, 0, sizeof in);
        for (k = 0; k < NCMT; k++) {
            a = rnd(tlen);
            b = rnd(tlen);
            set(d, (u16)(k + 1), 0, GUS_MIN(a, b), GUS_MAX(a, b), "x");
            memset(in[k] + GUS_MIN(a, b), 1, (u16)(GUS_MAX(a, b) -
                                                   GUS_MIN(a, b)));
        }
        for (i = 0; i < STEPS; i++) {
            state(d, &was[i]);
            n = random_op();
            loglen[i] = 0;
            if (n == 0)
                continue;
            n = apply(d, n);
            CHECK(n <= sizeof log[0]);
            memcpy(log[i], full, n);
            loglen[i] = n;
            if (!o_same(d))
                bad++;
        }
        while (i-- > 0) {
            if (loglen[i] == 0)
                continue;
            state(d, &now);
            memcpy(full, log[i], loglen[i]);
            invert(d, loglen[i]);
            /* Redo and undo once more. */
            CHECK_EQ(tx_op_apply(d, full, loglen[i]), GE_OK);
            if (r % 4 == 0) {
                State again;

                state(d, &again);
                CHECK_MEM(&again, &now, sizeof now);
            }
            invert(d, loglen[i]);
            state(d, &now);
            if (memcmp(&now, &was[i], sizeof now) != 0)
                bad++;
        }
        CHECK_EQ(tx_check(d->text), GE_OK);
        tx_doc_free(d);
    }
    CHECK_EQ(bad, 0);
}

/* ---- the file format ---- */

static const char file[] =
    "%gus write 1\n%title Mill\n"
    "@h1 \\cs{1}Its \\cs{4}Hist\\ce{1}ory\n"
    "@p A \\b{bo\\cs{2}ld} and \\xy{un{kno\\}w}n} mark\n"
    "@p \\cs{9}\\ce{9}\n"
    "@p:c end\\ce{2}\\cs{12}\n"
    "@p \\ce{12}Last\\ce{4}\n"
    "@cm 1 0 open 1767000000 Ann Lee\tWhich \\{year\\}?\\n{}Second line \\\\ x\n"
    "@cm 2 0 done 1767000001 Bob\tOver three paragraphs\n"
    "@cm 3 1 open 1767000002 Bob\t1742\n"
    "@cm 4 0 open 0 \t\n"
    "@cm 9 0 open 5 A\tan empty paragraph\n"
    "@cm 12 0 open 5 A\tjust a line end\n";

static void test_format(void)
{
    static char old[sizeof file];
    TxDoc *d = load(file), *e;
    TxComment c;
    char *p;

    CHECK_EQ(tx_cmt_count(d), 6);
    CHECK_EQ(tx_para_count(d->text), 5);
    CHECK_STR(show(d, 3), "0-8:1742");
    CHECK_STR(show(d, 12), "49-50:just a line end");
    CHECK_EQ(tx_cmt_get(d, 0, &c), GE_OK);
    CHECK_STR(c.text, "Which {year}?\nSecond line \\ x");
    CHECK_STR(c.author, "Ann Lee");
    CHECK_EQ(c.time, 1767000000UL);
    CHECK_STR(save(d), file);
    CHECK_EQ(tx_cmt_get(d, 1, &c), GE_OK);
    CHECK_EQ(c.flags, TXC_DONE);
    /* Inside of an unknown mark there is no place for an end. */
    set(d, 1, 0, 24, 28, "moved");
    e = load(save(d));
    CHECK_STR(show(e, 1), "39-39:moved");
    CHECK_STR(save(e), save(e));
    tx_doc_free(e);
    tx_doc_free(d);

    /* A program that does not know comments sees unknown marks and a style
     * it does not know, and must keep them: other names show that. */
    strcpy(old, file);
    for (p = old; *p; p++) {
        if (strncmp(p, "\\cs{", 4) == 0 || strncmp(p, "\\ce{", 4) == 0)
            p[1] = 'q';
        if (strncmp(p, "@cm ", 4) == 0)
            p[1] = 'q';
    }
    d = load(old);
    CHECK_EQ(tx_cmt_count(d), 0);
    CHECK_STR(save(d), old);
    tx_doc_free(d);
}

/* What is written when it is not what this program writes. */
static void again(const char *in_file, const char *want)
{
    TxDoc *d = load(in_file);

    CHECK_STR(save(d), want);
    tx_doc_free(d);
}

static void test_damaged(void)
{
    /* Lines that are no comments stay text; ends without a comment go. */
    again("%gus write 1\n@p a\\cs{7}b\\ce{7}c\n@cm hello \\b{you}\n@cm\n"
          "@cm 1 2 maybe 3 x\ty\n",
          "%gus write 1\n@p abc\n@cm hello \\b{you}\n@cm\n"
          "@cm 1 2 maybe 3 x\ty\n");
    /* Marks that only look like ours are unknown ones. */
    again("%gus write 1\n@p \\cs{x}\\cs{}\\ce{0}\\cs{70000}\\cs{12a}\\cs{3\n",
          "%gus write 1\n@p \\cs{x}\\cs{}\\ce{0}\\cs{70000}\\cs{12a}\\cs{3}\n");
    /* An end is missing, or there twice; a number is given twice. */
    again("%gus write 1\n@p a\\cs{1}bc\\ce{2}d\\cs{3}\\cs{3}e\\ce{3}\\ce{3}\n"
          "@cm 1 0 open 1 A\tone\n@cm 2 0 open 1 A\ttwo\n"
          "@cm 3 0 open 1 A\tthree\n@cm 3 0 open 1 A\tagain\n"
          "@cm 5 0 open 1 A\tno place\n",
          "%gus write 1\n@p \\cs{5}\\ce{5}a\\cs{1}\\ce{1}bc\\cs{2}\\ce{2}d"
          "\\cs{3}e\\ce{3}\n@cm 3 0 open 1 A\tagain\n"
          "@cm 1 0 open 1 A\tone\n@cm 2 0 open 1 A\ttwo\n"
          "@cm 3 0 open 1 A\tthree\n@cm 5 0 open 1 A\tno place\n");
    /* Nothing but a comment; no line end. */
    again("%gus write 1\n@cm 1 0 open 1 A\tone",
          "%gus write 1\n@p \\cs{1}\\ce{1}\n@cm 1 0 open 1 A\tone\n");
    again("%gus write 1\r\n@p a\\cs{1}b\\ce{1}\r\n@cm 1 0 open 1 A\tone\r\n",
          "%gus write 1\n@p a\\cs{1}b\\ce{1}\n@cm 1 0 open 1 A\tone\n");
}

/* Many comments, and no memory left behind. */
/* A reply whose comment has gone has no range. What was left of one went out of
 * step with the text, and then neither it nor the reply could be recorded. */
static void test_orphan(void)
{
    TxDoc *d = load("%gus write 1\n\n0123456789\n");
    TxComment c;
    u16 n;

    (void)set(d, 1, 0, 2, 3, "what");
    (void)set(d, 2, 1, 2, 3, "answer");
    (void)set(d, 3, 0, 9, 10, "other");
    memset(&c, 0, sizeof c);
    c.id = 1;
    (void)apply(d, tx_op_cmt(op, sizeof op, &c));
    type(d, 8, "x");
    (void)apply(d, tx_op_delete(op, sizeof op, 1, 7));
    CHECK_EQ(tx_cmt_get(d, tx_cmt_find(d, 2), &c), GE_OK);
    CHECK_EQ(c.from, 0);
    CHECK_EQ(c.to, 0);
    n = tx_op_add_anchor(op, 0, sizeof op, 2, 1, 2);
    (void)apply(d, n);
    c.text = NULL;
    (void)apply(d, tx_op_cmt(op, sizeof op, &c));
    CHECK_EQ(tx_cmt_find(d, 2), -1);
    tx_doc_free(d);
}

static void test_many(void)
{
    u32 used = mem_used();
    TxDoc *d;
    TxComment c;
    u16 i, n = 0;
    int rc = GE_OK;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    type(d, 0, "some text");
    for (i = 1; rc == GE_OK && i <= 300; i++) {
        memset(&c, 0, sizeof c);
        c.id = i;
        c.author = "A";
        c.text = "t";
        n = tx_op_cmt(op, sizeof op, &c);
        rc = tx_op_apply(d, op, n);
    }
    CHECK_EQ(rc, GE_OK);
    CHECK_EQ(tx_cmt_count(d), 300);
    CHECK_EQ(tx_cmt_new_id(d), 301);
    tx_doc_free(d);
    CHECK_EQ(mem_used(), used);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(160000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_ops);
    GT_RUN(test_random);
    GT_RUN(test_format);
    GT_RUN(test_damaged);
    GT_RUN(test_orphan);
    GT_RUN(test_many);
    CHECK_EQ(mem_locks(), 0);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
