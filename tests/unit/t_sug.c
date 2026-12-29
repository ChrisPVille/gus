/* t_sug.c -- suggestions (WR-14) in the text model: making and settling them,
 * what joins what, undo, the .gw format, and the three views, checked by
 * random editing against a document that is edited directly. */
#include "gus.h"
#include "gtest.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "tx_int.h"

#define T0 1767000000UL
#define UNDO_CAP 24000U

static u8 op[TX_OP_MAX], full[TX_OP_MAX], inv[TX_OP_MAX];
static u32 seed = 11;

/* The inverses of what was done, one behind the other, to take it back. */
static u8 *undo;
static u16 nundo, undo_at[400];
static u16 undo_len;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16 & 0x7FFF) % n);
}

static int emit(void *ctx, const u8 *o, u16 n)
{
    TxDoc *d = (TxDoc *)ctx;
    u16 len = 0, k = 0;
    int rc = tx_op_complete(d, o, n, full, sizeof full, &len);

    CHECK_EQ(rc, GE_OK);
    if (rc != GE_OK)
        return rc;
    rc = tx_op_apply(d, full, len);
    CHECK_EQ(rc, GE_OK);
    CHECK_EQ(tx_op_invert(full, len, inv, sizeof inv, &k), GE_OK);
    if (undo != NULL && nundo < 400 && undo_len + (u32)k < UNDO_CAP) {
        undo_at[nundo++] = undo_len;
        memcpy(undo + undo_len, inv, k);
        undo_len = (u16)(undo_len + k);
    } else {
        nundo = 0xFFFF;                 /* too much to take back */
    }
    return rc;
}

static void undo_all(TxDoc *d)
{
    u16 end = undo_len;

    while (nundo > 0) {
        nundo--;
        CHECK_EQ(tx_op_apply(d, undo + undo_at[nundo],
                             (u16)(end - undo_at[nundo])), GE_OK);
        end = undo_at[nundo];
    }
    undo_len = 0;
}

static TxDoc *load(const char *s)
{
    TxDoc *d = NULL;
    IoRd r;

    io_rd_mem(&r, (const u8 *)s, (u16)strlen(s));
    CHECK_EQ(tx_gw_load(&d, &r), GE_OK);
    return d;
}

static const char *save(const TxDoc *d, int which)
{
    static char out[2][16000];
    TxGwStep st;
    u32 sum;
    IoWr w;
    int rc;

    /* A piece at a time it becomes the same. */
    memset(&st, 0, sizeof st);
    io_wr_mem(&w, (u8 *)out[which], sizeof out[0] - 1);
    while ((rc = tx_gw_step(d, &st, &w, 60, "write")) == GE_BUSY)
        ;
    CHECK_EQ(rc, GE_OK);
    sum = gus_crc32(0, (const u8 *)out[which], w.len);
    io_wr_mem(&w, (u8 *)out[which], sizeof out[0] - 1);
    CHECK_EQ(tx_gw_save(d, &w, 0), GE_OK);
    CHECK(gus_crc32(0, (const u8 *)out[which], w.len) == sum);
    out[which][w.len] = '\0';
    return out[which];
}

/* What stands behind the header. */
static const char *text_of(const TxDoc *d)
{
    return strchr(save(d, 0), '\n') + 1;
}

static void who(TxSug *s, TxDoc *d, const char *author, u32 time)
{
    s->d = d;
    s->emit = emit;
    s->ctx = d;
    s->author = author;
    s->time = time;
    s->link = s->made = 0;
}

static int type(TxSug *s, u32 pos, const char *text)
{
    const u16 n = (u16)strlen(text), at = *text == '\n' ? TXP_SUG_INS
                                                        : TXA_SUG_INS;
    u16 len = tx_op_insert(op, sizeof op, pos, (const u8 *)text, n, at);

    len = tx_sug_claim(s, op, len, sizeof op, pos, n);
    return len > 0 ? emit(s->ctx, op, len) : GE_TOOBIG;
}

static void del(TxSug *s, u32 from, u32 to)
{
    u32 end;

    CHECK_EQ(tx_sug_delete(s, from, to, &end), GE_OK);
}

/* ================= single cases ================= */

static void test_typing(void)
{
    TxDoc *d = load("%gus write 1\n@p The brown fox\n");
    TxSug ann, bob;

    who(&ann, d, "Ann", T0);
    who(&bob, d, "Bob", T0 + 5);
    CHECK_EQ(tx_sug_count(d), 0);
    (void)type(&ann, 4, "q");
    (void)type(&ann, 5, "uick ");
    CHECK_STR(text_of(d), "@p The \\si{1}\\ins{quick }\\se{1}brown fox\n"
              "@sg 1 0 1767000000 Ann\t\n");
    /* Within one's own it is only edited, in front of it as well. */
    (void)type(&ann, 6, "U");
    (void)type(&ann, 4, "a ");
    CHECK_STR(text_of(d), "@p The \\si{1}\\ins{a quUick }\\se{1}brown fox\n"
              "@sg 1 0 1767000000 Ann\t\n");
    del(&ann, 4, 6);
    del(&ann, 6, 7);
    CHECK_STR(text_of(d), "@p The \\si{1}\\ins{quick }\\se{1}brown fox\n"
              "@sg 1 0 1767000000 Ann\t\n");
    /* What another one types, at its end and in it, is his. */
    (void)type(&bob, 10, "red ");
    (void)type(&bob, 6, "--");
    CHECK_STR(text_of(d), "@p The \\si{1}\\ins{qu\\si{3}--\\se{3}"
              "ick \\se{1}\\si{2}red }\\se{2}brown fox\n"
              "@sg 1 0 1767000000 Ann\t\n@sg 2 0 1767000005 Bob\t\n"
              "@sg 3 0 1767000005 Bob\t\n");
    /* Later it is a new one. */
    ann.time += TXC_JOIN_SECS + 1;
    (void)type(&ann, 12, "x");
    CHECK_EQ(ann.made, 4);
    (void)type(&ann, 5, "y");
    CHECK_EQ(ann.made, 1);
    CHECK_EQ(tx_sug_count(d), 4);
    /* All of one's own taken away: nothing is left of it. */
    del(&ann, 13, 14);
    CHECK_EQ(tx_sug_count(d), 3);
    tx_doc_free(d);
}

static void test_delete(void)
{
    TxDoc *d = load("%gus write 1\n@h1 The brown fox\n@p Two\n@p Three\n");
    TxSug ann, bob;
    u32 end;

    who(&ann, d, "Ann", T0);
    who(&bob, d, "Bob", T0 + 5);
    del(&ann, 6, 7);
    del(&ann, 5, 6);
    del(&ann, 7, 9);
    CHECK_STR(text_of(d), "@h1 The b\\sd{1}\\del{rown}\\se{1} fox\n@p Two\n"
              "@p Three\n@sg 1 0 1767000000 Ann\t\n");
    del(&bob, 4, 12);               /* what is marked already stays Ann's */
    CHECK_STR(text_of(d), "@h1 The \\sd{2}\\del{b\\sd{1}rown\\se{1}"
              " fo}\\se{2}x\n@p Two\n@p Three\n"
              "@sg 1 0 1767000000 Ann\t\n@sg 2 0 1767000005 Bob\t\n");
    /* Rejecting the outer one leaves the inner one alone. */
    CHECK_EQ(tx_sug_settle(&ann, 2, 0, 1), GE_OK);
    CHECK_STR(text_of(d), "@h1 The b\\sd{1}\\del{rown}\\se{1} fox\n@p Two\n"
              "@p Three\n@sg 1 0 1767000000 Ann\t\n");
    CHECK_EQ(tx_sug_settle(&ann, 1, 1, 1), GE_OK);
    CHECK_STR(text_of(d), "@h1 The b fox\n@p Two\n@p Three\n");
    /* A paragraph mark: the first paragraph keeps its style. */
    del(&ann, 7, 11);
    CHECK_STR(text_of(d), "@h1 The b f\\sd{1}\\del{ox}\n@p \\del{T}\\se{1}wo\n"
              "@p Three\n@sg 1 0 1767000000 Ann\t\n");
    CHECK_EQ(tx_attr(d->text, 9), TXS_H1 | TXP_SUG_DEL);
    CHECK_EQ(tx_sug_settle(&ann, 1, 1, 1), GE_OK);
    CHECK_STR(text_of(d), "@h1 The b fwo\n@p Three\n");
    /* The final mark stays; what was suggested in between goes. */
    (void)type(&ann, 3, "xyz");
    CHECK_EQ(tx_sug_delete(&ann, 0, 99, &end), GE_OK);
    CHECK_EQ(end, tx_len(d->text) - 1);
    CHECK_STR(text_of(d), "@h1 \\sd{2}\\del{The b fwo}\n@p \\del{Three}\\se{2}"
              "\n@sg 2 0 1767000000 Ann\t\n");
    CHECK_EQ(tx_sug_settle(&ann, 2, 1, 1), GE_OK);
    CHECK_STR(text_of(d), "@p\n");
    tx_doc_free(d);
}

static void test_link(void)
{
    TxDoc *d = load("%gus write 1\n@p The brown fox\n@cm 7 0 open 5 Al\tHm\n");
    TxSug ann;
    TxComment c;
    int i;

    who(&ann, d, "Ann", T0);
    for (i = 0; i < 2; i++) {
        del(&ann, 4, 9);
        ann.link = ann.made;
        (void)type(&ann, 9, "red");
        ann.link = 0;
        CHECK_STR(text_of(d), "@p \\cs{7}\\ce{7}The \\sd{8}\\del{brown}"
                  "\\se{8}\\si{9}\\ins{red}\\se{9} fox\n"
                  "@cm 7 0 open 5 Al\tHm\n@sg 8 0 1767000000 Ann\t\n"
                  "@sg 9 8 1767000000 Ann\t\n");
        c.id = 10;                      /* an answer goes with it */
        c.parent = 9;
        c.flags = 0;
        c.time = 6;
        c.from = c.to = 0;
        c.author = "Bob";
        c.text = "Why?";
        (void)emit(d, op, tx_op_cmt(op, sizeof op, &c));
        CHECK_EQ(tx_cmt_get(d, 3, &c), GE_OK);
        CHECK_EQ(c.from, 9);
        CHECK_EQ(c.to, 12);
        CHECK_EQ(tx_sug_settle(&ann, (u16)(i == 0 ? 8 : 9), i, 1), GE_OK);
        CHECK_STR(text_of(d), i == 0
                  ? "@p \\cs{7}\\ce{7}The brown fox\n@cm 7 0 open 5 Al\tHm\n"
                  : "@p \\cs{7}\\ce{7}The red fox\n@cm 7 0 open 5 Al\tHm\n");
    }
    /* One of the two alone: the other is on its own then. */
    del(&ann, 4, 7);
    ann.link = ann.made;
    (void)type(&ann, 7, "blue");
    CHECK_EQ(tx_sug_settle(&ann, 8, 1, 0), GE_OK);
    CHECK_STR(text_of(d), "@p \\cs{7}\\ce{7}The \\si{9}\\ins{blue}\\se{9} fox\n"
              "@cm 7 0 open 5 Al\tHm\n@sg 9 0 1767000000 Ann\t\n");
    tx_doc_free(d);
}

static void test_format(void)
{
    TxDoc *d = load("%gus write 1\n@p One \\b{two} three\n@odd:c,pb Four\n");
    TxSug ann, bob;

    who(&ann, d, "Ann", T0);
    who(&bob, d, "Bob", T0 + 5);
    CHECK_EQ(tx_sug_format(&ann, 2, 9, TXA_BOLD, TXA_BOLD, 0), GE_OK);
    CHECK_STR(text_of(d), "@p On\\sf{1}\\b{e \\se{1}two\\sf{2} t}"
              "\\se{2}hree\n@odd:c,pb Four\n"
              "@sg 1 0 1767000000 Ann\t-b\n@sg 2 0 1767000000 Ann\t-b\n");
    CHECK_EQ(tx_sug_settle(&ann, 2, 1, 1), GE_OK);
    CHECK_EQ(tx_sug_settle(&ann, 1, 0, 1), GE_OK);
    CHECK_STR(text_of(d), "@p One \\b{two t}hree\n@odd:c,pb Four\n");
    /* There and back again is nothing. */
    CHECK_EQ(tx_sug_format(&ann, 0, 3, TXA_ITALIC, TXA_ITALIC, 0), GE_OK);
    CHECK_EQ(tx_sug_format(&ann, 0, 3, TXA_ITALIC | TXA_SUB, TXA_SUB, 0),
             GE_OK);
    CHECK_STR(text_of(d), "@p \\sf{2}\\sub{One}\\se{2} \\b{two t}hree\n"
              "@odd:c,pb Four\n@sg 2 0 1767000000 Ann\t-sub\n");
    CHECK_EQ(tx_sug_format(&ann, 0, 5, TXA_SUB, 0, 0), GE_OK);
    CHECK_STR(text_of(d), "@p One \\b{two t}hree\n@odd:c,pb Four\n");
    /* Paragraphs, the last one included. */
    CHECK_EQ(tx_sug_format(&ann, 13, 19, TXP_STYLE, TXS_H1, 1), GE_OK);
    CHECK_EQ(tx_sug_format(&bob, 18, 19, TXP_ALIGN | TXP_BREAK, 0, 1), GE_OK);
    CHECK_STR(text_of(d), "@h1 \\sf{1}One \\b{two t}hree\n"
              "@h1 \\se{1}\\sf{2}\\sf{3}Four\n"
              "@sg 1 0 1767000000 Ann\t@p\n@sg 2 0 1767000000 Ann\t@odd\n"
              "@sg 3 0 1767000005 Bob\t@:c,pb\n");
    CHECK_EQ(tx_sug_settle(&ann, 2, 0, 1), GE_OK);
    CHECK_EQ(tx_sug_settle(&ann, 1, 1, 1), GE_OK);
    CHECK_EQ(tx_sug_settle(&ann, 3, 0, 1), GE_OK);
    CHECK_STR(text_of(d), "@h1 One \\b{two t}hree\n@odd:c,pb Four\n");
    /* On what one has suggested oneself it is no suggestion. */
    (void)type(&ann, 3, "abc");
    CHECK_EQ(tx_sug_format(&ann, 4, 6, TXA_BOLD, TXA_BOLD, 0), GE_OK);
    CHECK_EQ(tx_sug_count(d), 1);
    tx_doc_free(d);
}

/* Files from elsewhere: marks without lines and lines without marks. */
static void test_files(void)
{
    static const char *const odd[][2] = {
        { "@p a\\si{3}\\ins{b}\\se{3}c\n", "@p a\\ins{b}c\n" },
        { "@p a\n@sg 3 0 5 Ann\t\n", "@p a\n" },
        { "@p a\\si{3}\\ins{b}\n@sg 3 0 5 Ann\t\n", "@p a\\ins{b}\n" },
        { "@p a\\si{x}b\\sd{}\n", "@p a\\si{x}b\\sd{}\n" },
        { "@p a\n@sg 3 0 x Ann\t\n", "@p a\n@sg 3 0 x Ann\t\n" },
        { "@p a\\si{3}\\ins{b}\\se{3}\\si{3}c\\se{3}\n@sg 3 0 5 Al\t\n"
          "@sg 3 0 5 Bo\t\n",
          "@p a\\si{3}\\ins{b}\\se{3}c\n@sg 3 0 5 Bo\t\n"
          "@sg 3 0 5 Al\t\n" },
        { "@p a\\si{3}\\ins{b}\n@h1:xi,c \\ins{c}\n@p d\\se{3}e\n"
          "@sg 3 0 5 Al\t\n",
          "@p a\\si{3}\\ins{b}\n@h1:c,xi \\ins{c}\n@p d\\se{3}e\n"
          "@sg 3 0 5 Al\t\n" },
        { "@p a\\si{12345}\\ins{b}\\se{12345}\r\n@sg 12345 0 5 Al\t\r\n",
          "@p a\\si{12345}\\ins{b}\\se{12345}\n@sg 12345 0 5 Al\t\n" }
    };
    char in[300];
    TxDoc *d;
    int i;

    for (i = 0; i < (int)(sizeof odd / sizeof odd[0]); i++) {
        gus_fmt(in, sizeof in, "%%gus write 1\n%s", odd[i][0]);
        d = load(in);
        CHECK_STR(text_of(d), odd[i][1]);
        tx_doc_free(d);
    }
    d = load("%gus write 1\n@p a\\si{3}\\ins{b}\n@h1:xi c\n@p d\\se{3}\n"
             "@sg 3 0 5 Al\t\n");
    CHECK_EQ(tx_attr(d->text, 2), TXP_SUG_INS);
    CHECK_EQ(tx_attr(d->text, 4), TXS_H1);
    CHECK_EQ(tx_attr(d->text, 6), 0);
    tx_doc_free(d);
}

/* ================= random editing ================= */

static const char start_text[] =
    "%gus write 1\n@h1 Results of the year\n"
    "@p Sales rose \\b{12 per cent} over the \\i{second} quarter.\n"
    "@li:kn Hardware grew in every region\n@li2:c,pb Fastest in the north\n"
    "@p\n@quote To be or not to be, that is the question.\n@p The end\n";

/* Characters of d in front of pos that are there if all is accepted. */
static u32 mapped(const TxDoc *d, u32 pos)
{
    u32 i, n = 0;
    u16 attr;

    for (i = 0; i < pos; i++) {
        attr = tx_attr(d->text, i);
        if (!(attr & (tx_char(d->text, i) == '\n' ? TXP_SUG_DEL
                                                  : TXA_SUG_DEL)))
            n++;
    }
    return n;
}

static TxDoc *copy(const TxDoc *d, int view)
{
    TxDoc *c = load(save(d, 1));

    CHECK_EQ(tx_sug_view(c, d, view), GE_OK);
    CHECK_EQ(tx_check(c->text), GE_OK);
    return c;
}

/* The same characters with the same attributes; marks only if marks is set. */
static int same(const TxDoc *a, const TxDoc *b, int marks)
{
    u32 i;

    if (tx_len(a->text) != tx_len(b->text))
        return 0;
    for (i = 0; i < tx_len(a->text); i++)
        if (tx_char(a->text, i) != tx_char(b->text, i) ||
            ((marks || tx_char(a->text, i) != '\n') &&
             tx_attr(a->text, i) != tx_attr(b->text, i)))
            return 0;
    return 1;
}

/* Every character with such an attribute belongs to a suggestion, and none is
 * void. */
static int owned(const TxDoc *d)
{
    u32 i;
    u16 attr;
    int mark;

    for (i = 0; i < tx_len(d->text); i++) {
        attr = tx_attr(d->text, i);
        mark = tx_char(d->text, i) == '\n';
        if ((attr & (mark ? TXP_SUG_INS : TXA_SUG_INS)) &&
            tx_sug_at(d, i, TXC_INS) < 0)
            return 0;
        if ((attr & (mark ? TXP_SUG_DEL : TXA_SUG_DEL)) &&
            tx_sug_at(d, i, TXC_DEL) < 0)
            return 0;
    }
    return 1;
}

static void random_edit(TxDoc *d, TxDoc *direct, TxSug *s)
{
    static const char *const words[] = { "a", "xy", "\n", " word", "0" };
    static const u16 styles[] = { TXS_P, TXS_H2, TXS_OL, TXS_CODE };
    const u32 len = tx_len(d->text);
    u32 pos = rnd((u16)len), n = 1U + rnd((u16)(rnd(4) == 0 ? 60 : 5)), end;
    u32 a, b;
    const char *w;
    u16 bit, mask;

    n = GUS_MIN(n, len - 1 - pos);
    switch (rnd(6)) {
    case 0:
    case 1:
        w = words[rnd(5)];
        if (direct != NULL)
            CHECK_EQ(tx_insert(direct->text, mapped(d, pos), (const u8 *)w,
                               (u16)strlen(w), 0), GE_OK);
        CHECK_EQ(type(s, pos, w), GE_OK);
        break;
    case 2:
    case 3:
        a = mapped(d, pos);
        b = mapped(d, pos + n);
        if (direct != NULL && b > a)
            CHECK_EQ(tx_delete(direct->text, a, b - a), GE_OK);
        CHECK_EQ(tx_sug_delete(s, pos, pos + n, &end), GE_OK);
        break;
    case 4:
        bit = (u16)(1U << rnd(7));
        mask = (u16)(bit | (rnd(3) == 0 ? TXA_BOLD : 0));
        if (rnd(2))
            bit = 0;
        a = mapped(d, pos);
        b = mapped(d, pos + n);
        if (direct != NULL && b > a)
            CHECK_EQ(tx_set_attr(direct->text, a, b - a, mask, bit), GE_OK);
        CHECK_EQ(tx_sug_format(s, pos, pos + n, mask, bit, 0), GE_OK);
        break;
    default:
        n = GUS_MAX(n, 1);
        if (rnd(2))
            CHECK_EQ(tx_sug_format(s, pos, pos + n, TXP_STYLE,
                                   styles[rnd(4)], 1), GE_OK);
        else
            CHECK_EQ(tx_sug_format(s, pos, pos + n, TXP_ALIGN | TXP_KEEP,
                                   (u16)(rnd(4) << 8), 1), GE_OK);
    }
}

/* Changes made without suggesting, around those that are there. */
static void direct_edit(TxDoc *d)
{
    const u32 len = tx_len(d->text);
    u32 pos = rnd((u16)len), n = 1U + rnd(5);
    u16 at;

    n = GUS_MIN(n, len - 1 - pos);
    if (rnd(2) || n == 0) {
        at = rnd(4) == 0;
        (void)emit(d, op, tx_op_insert(op, sizeof op, pos,
                                       (const u8 *)(at ? "\n" : "dir"),
                                       (u16)(at ? 1 : 3), 0));
    } else {
        (void)emit(d, op, tx_op_delete(op, sizeof op, pos, n));
    }
}

static void check_file(const TxDoc *d)
{
    TxDoc *e = load(save(d, 0));

    CHECK_STR(save(e, 1), save(d, 0));
    CHECK(tx_checksum(e->text) == tx_checksum(d->text));
    tx_doc_free(e);
}

#ifdef GUS_HOST
#define ROUNDS 400
#else
#define ROUNDS 6
#endif

/* Has all settled that can be together. */
static void settle_some(TxDoc *d, TxSug *s, int accept)
{
    TxSugSel sel;
    u32 pos = 0;
    u16 n, all = 0;
    const int before = tx_sug_count(d);
    int rc;

    sel.author = NULL;
    sel.from = 0;
    sel.to = tx_len(d->text);
    while ((rc = tx_sug_settle_some(s, &sel, accept, &pos, &n)) == GE_OK) {
        CHECK(n > 0);
        CHECK(owned(d));
        all = (u16)(all + n);
        if (gt_fails > 0)
            return;
    }
    CHECK_EQ(rc, GE_NOTFOUND);
    CHECK(tx_sug_count(d) <= before - (int)all);
}

static void test_random(void)
{
    static const char *const names[] = { "Ann", "Bob", "Cy" };
    static char was[4000];
    TxDoc *d, *direct, *orig, *v;
    TxComment c;
    TxSug s;
    int round, i, accept;

    undo = (u8 *)mem_palloc(UNDO_CAP);
    CHECK(undo != NULL);
    for (round = 0; round < ROUNDS; round++) {
        d = load(start_text);
        direct = load(start_text);
        orig = load(start_text);
        nundo = undo_len = 0;
        gus_strlcpy(was, save(d, 0), sizeof was);
        for (i = 0; i < 24; i++) {
            who(&s, d, names[rnd(3)], T0 + (u32)i * rnd(300));
            random_edit(d, direct, &s);
        }
        CHECK(owned(d));
        v = copy(d, TXV_ORIGINAL);
        CHECK(same(v, orig, 1));
        tx_doc_free(v);
        v = copy(d, TXV_ACCEPTED);
        CHECK(same(v, direct, 0));
        check_file(d);
        if (nundo != 0xFFFF && round % 3 == 0) {
            undo_all(d);
            CHECK_STR(save(d, 1), was);
        } else {
            /* Many at a time, or one after the other, the newest first. */
            accept = round % 3 == 1;
            if (round / 3 % 2 == 0)
                settle_some(d, &s, accept);
            while (tx_sug_count(d) > 0 && gt_fails < 20) {
                i = tx_cmt_count(d) - 1;
                CHECK_EQ(tx_cmt_get(d, i, &c), GE_OK);
                CHECK_EQ(tx_sug_settle(&s, c.id, accept, 0), GE_OK);
            }
            CHECK(same(d, accept ? v : orig, 1));
            CHECK_EQ(tx_cmt_count(d), 0);
        }
        CHECK_EQ(tx_check(d->text), GE_OK);
        tx_doc_free(v);
        tx_doc_free(orig);
        tx_doc_free(direct);
        tx_doc_free(d);
        if (gt_fails > 0) {
            printf("  round %d\n", round);
            break;
        }
    }
    /* Mixed with changes that are none, and settled in any order. */
    for (round = 0; round < ROUNDS; round++) {
        d = load(start_text);
        nundo = undo_len = 0;
        for (i = 0; i < 30; i++) {
            who(&s, d, names[rnd(3)], T0 + (u32)i * rnd(300));
            if (rnd(3) == 0)
                direct_edit(d);
            else
                random_edit(d, NULL, &s);
            if (rnd(4) == 0 && tx_sug_count(d) > 0) {
                CHECK_EQ(tx_cmt_get(d, (int)rnd((u16)tx_cmt_count(d)), &c),
                         GE_OK);
                CHECK_EQ(tx_sug_settle(&s, c.id, rnd(2), rnd(2)), GE_OK);
            }
        }
        CHECK(owned(d));
        check_file(d);
        if (nundo != 0xFFFF) {
            undo_all(d);
            CHECK_STR(save(d, 1), was);
        }
        tx_doc_free(d);
        if (gt_fails > 0) {
            printf("  mixed round %d\n", round);
            break;
        }
    }
    mem_pfree(undo);
    undo = NULL;
}

/* The operations that make a document like another one take suggestions along;
 * and comparing makes some. */
static void test_other(void)
{
    static const char *const marks[4] = { "{++", "++}", "{--", "--}" };
    static const char a[] = "%gus write 1\n@p One two three\n@p Four\n";
    static const char b[] = "%gus write 1\n@p One 2 three\n@p New\n@p Four\n";
    TxDoc *d = load(a), *e = load(b), *f;
    TxSug s;
    u16 n;

    CHECK_EQ(tx_diff_mark(d, e, &n), GE_OK);
    CHECK_EQ(tx_sug_adopt(d, "Ann", T0), GE_OK);
    CHECK_STR(text_of(d), "@p One \\sd{1}\\del{two}\\se{1}\\si{2}\\ins{2}"
              "\\se{2} three\\si{3}\n@p \\ins{New}\\se{3}\n@p Four\n"
              "@sg 1 0 1767000000 Ann\t\n@sg 2 1 1767000000 Ann\t\n"
              "@sg 3 0 1767000000 Ann\t\n");
    f = load(a);
    CHECK_EQ(tx_morph(f, d, emit, f), GE_OK);
    CHECK_STR(save(f, 1), save(d, 0));
    who(&s, f, "Ann", T0);
    while (tx_sug_count(f) > 0)
        CHECK_EQ(tx_sug_settle(&s, (u16)tx_cmt_count(f), 1, 1), GE_OK);
    CHECK_STR(save(f, 1), b);
    CHECK_EQ(tx_sug_spell(d, marks), GE_OK);
    CHECK(strncmp(text_of(d), "@p One ", 7) == 0);
    tx_doc_free(d);
    tx_doc_free(e);
    tx_doc_free(f);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(160000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_typing);
    GT_RUN(test_delete);
    GT_RUN(test_link);
    GT_RUN(test_format);
    GT_RUN(test_files);
    GT_RUN(test_random);
    GT_RUN(test_other);
    CHECK_EQ(mem_locks(), 0);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
