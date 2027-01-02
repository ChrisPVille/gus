/* t_doclink.c -- a client and a server of a document that several people change
 * (src/doc/doclink.c, docsync.c, docserv.c): each event of
 * docs/phase3/transform.md, 3.3, by hand, undo, and what goes wrong. Random
 * sessions are in t_xffuzz.c. */
#include "gustext.h"
#include "gusedit.h"
#include "t_xf.h"
#ifndef GUS_DOS
#include "docserv.c"                  /* looks into it; on DOS t_xf.h has it */
#endif

static u8 op[DOC_OP_MAX];

/* ================= texts ================= */

static void none(Doc *d) { }
static void no_change(Doc *d, int who) { }
static int no_others(Doc *d, int who, int after) { return 1; }
static u32 all_of(Doc *d) { return doc_type(d)->checksum(doc_model(d)); }
static int fine(Doc *d)
{
    return tx_check(((const TxDoc *)doc_model(d))->text) == GE_OK;
}
static void took(int c) { }

static const XfType plain = {
    "write", &ed_doctype_write, none, none, no_change, no_others, all_of, fine,
    took, none
};

static Doc *doc(int c)
{
    return c < 0 ? xf_d : xf_c[c].d;
}

static const TxDoc *model(int c)
{
    return (const TxDoc *)doc_model(doc(c));
}

/* The text with '|' for the ends of paragraphs, without the last one. */
static const char *text(int c)
{
    static char buf[300];
    const TxDoc *d = model(c);
    u16 i, n = (u16)GUS_MIN(tx_len(d->text) - 1, sizeof buf - 1);
    u8 k;

    for (i = 0; i < n; i++) {
        k = tx_char(d->text, i);
        buf[i] = (char)(k == '\n' ? '|' : k);
    }
    buf[n] = '\0';
    return buf;
}

static void start(int clients)
{
    xf = &plain;
    xf_strict = 1;
    CHECK(xf_open(clients));
}

static int put(int c, u32 pos, const char *s, int flags)
{
    return doc_apply(doc(c), op, tx_op_insert(op, sizeof op, pos,
                     (const u8 *)s, (u16)strlen(s), 0), flags);
}

static int del(int c, u32 pos, u32 n, int flags)
{
    return doc_apply(doc(c), op, tx_op_delete(op, sizeof op, pos, n), flags);
}

static int prop(int c, const char *key, const char *value)
{
    return doc_apply(doc(c), op, tx_op_prop(op, sizeof op, key, value), 0);
}

static void server(void)
{
    while (xf_to != NULL)
        xf_server_step();
}

static void client(int c)
{
    while (xf_c[c].in != NULL)
        xf_client_step(c);
}

/* All is sent and has come, and everybody has `want`. */
static void settle(const char *want)
{
    int c;

    xf_quiet();
    xf_same();
    for (c = -1; c < xf_n; c++)
        CHECK_STR(text(c), want);
}

/* ================= the events ================= */

static void t_typing(void)
{
    DocLink *l;

    start(2);
    l = doc_link(doc(0));
    CHECK_EQ(l->state, DOC_S_SYNCED);
    CHECK_EQ(put(0, 0, "a", 0), GE_OK);
    CHECK_EQ(l->state, DOC_S_SYNCED);
    xf_send(0);
    CHECK_EQ(l->state, DOC_S_WAITING);
    /* One batch is under way; what is typed meanwhile is one operation. */
    doc_undo_break(doc(0));
    CHECK_EQ(put(0, 1, "b", DOC_JOIN), GE_OK);
    CHECK_EQ(put(0, 2, "c", DOC_JOIN), GE_OK);
    CHECK_EQ(put(0, 3, "d", DOC_JOIN), GE_OK);
    CHECK_EQ(l->fly.n, 1);
    CHECK_EQ(l->buf.n, 1);
    CHECK_EQ(l->undo.n, 2);
    xf_send(0);                         /* not yet */
    CHECK_EQ(l->buf.n, 1);
    CHECK_EQ(put(1, 0, "x", 0), GE_OK);
    xf_send(1);
    server();
    CHECK_STR(text(-1), "ax");
    client(0);
    CHECK_EQ(l->state, DOC_S_SYNCED);
    /* x came to the server before what he typed meanwhile. */
    CHECK_STR(text(0), "axbcd");
    settle("axbcd");
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    settle("ax");
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    settle("x");
    CHECK_EQ(doc_undo(doc(0)), GE_NOTFOUND);
    CHECK_EQ(doc_redo(doc(0)), GE_OK);
    CHECK_EQ(doc_redo(doc(0)), GE_OK);
    settle("axbcd");
    xf_close();
}

static void t_tick(void)
{
    u32 now = 10000;

    start(1);
    CHECK_EQ(doc_save_as(doc(0), "c0.gw"), GE_OK);
    CHECK_EQ(put(0, 0, "a", 0), GE_OK);
    doc_tick(doc(0), now);
    CHECK_EQ(doc_link(doc(0))->state, DOC_S_WAITING);
    server();
    client(0);
    CHECK_EQ(put(0, 1, "b", 0), GE_OK);
    doc_tick(doc(0), now + DOC_SEND_MS - 1);
    CHECK_EQ(doc_link(doc(0))->state, DOC_S_SYNCED);
    doc_tick(doc(0), now + DOC_SEND_MS);
    CHECK_EQ(doc_link(doc(0))->state, DOC_S_WAITING);
    settle("ab");
    xf_close();
}

/* A refusal: with what was done since. */
static void t_refused(void)
{
    start(2);
    CHECK_EQ(put(0, 0, "one ", 0), GE_OK);
    settle("one ");
    CHECK_EQ(put(0, 4, "two ", 0), GE_OK);
    xf_send(0);
    CHECK_EQ(put(0, 8, "three ", 0), GE_OK);
    CHECK_EQ(del(0, 0, 1, 0), GE_OK);
    CHECK_EQ(put(1, 4, "x", 0), GE_OK);
    xf_refuse = GE_PERM;
    server();
    xf_send(1);
    server();
    client(0);
    CHECK_STR(text(0), "one x");        /* only his own work is gone */
    CHECK_EQ(xf_c[0].told[DOC_L_BACK], 0);      /* told when all is there */
    /* He goes on. */
    CHECK_EQ(put(0, 0, "+", 0), GE_OK);
    CHECK_EQ(doc_link(doc(0))->state, DOC_S_RESYNC);
    settle("+one x");
    CHECK_EQ(xf_c[0].told[DOC_L_BACK], 1);
    CHECK_EQ(xf_c[0].steps, 3);
    CHECK_EQ(xf_c[0].why, -GE_PERM);
    CHECK_STR(xf_c[0].who, "");
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    CHECK_EQ(doc_undo(doc(0)), GE_NOTFOUND);
    settle("one x");
    xf_close();
}

static void t_breaks(void)
{
    start(2);
    /* The batch never arrives. */
    CHECK_EQ(put(0, 0, "a", 0), GE_OK);
    xf_send(0);
    xf_drop(xf_take(&xf_to));
    doc_link_down(doc(0));
    xf_c[0].up = 0;
    CHECK_EQ(doc_link(doc(0))->state, DOC_S_DETACHED);
    CHECK_EQ(put(1, 0, "x", 0), GE_OK);
    xf_send(1);
    server();
    CHECK_EQ(put(0, 1, "b", 0), GE_OK);
    settle("xab");
    CHECK_EQ(doc_srv_rev(xf_s), 3);
    /* It arrives, and the answer does not. */
    CHECK_EQ(put(0, 3, "c", 0), GE_OK);
    xf_send(0);
    server();
    xf_drop(xf_take(&xf_c[0].in));
    doc_link_down(doc(0));
    doc_srv_leave(xf_s, xf_c[0].no);
    xf_c[0].up = 0;
    CHECK_EQ(put(0, 4, "d", 0), GE_OK);
    CHECK_EQ(del(1, 0, 1, 0), GE_OK);
    settle("abcd");
    CHECK_EQ(doc_srv_rev(xf_s), 6);
    /* The user sees nothing of it. */
    CHECK_EQ(xf_c[0].told[DOC_L_BACK], 0);
    xf_close();
}

/* Messages that come twice, or from before. */
static void t_twice(void)
{
    DocMsg m;
    const DocLink *l;

    start(2);
    l = doc_link(doc(0));
    CHECK_EQ(put(0, 0, "a", 0), GE_OK);
    xf_send(0);
    memset(&m, 0, sizeof m);
    m.who = "";
    m.kind = DOC_M_OP;
    m.seq = 1;
    CHECK_EQ(doc_ops_append(&m.ops, &l->fly), GE_OK);
    server();
    CHECK_EQ(doc_srv_msg(xf_s, xf_c[0].no, &m), GE_OK);
    CHECK_EQ(doc_srv_rev(xf_s), 1);
    CHECK_STR(text(-1), "a");
    client(0);
    /* A REMOTE that he has had, one with a gap, answers to nothing. */
    m.kind = DOC_M_REMOTE;
    m.rev = 1;
    m.seq = 0;
    CHECK_EQ(doc_link_msg(doc(0), &m), GE_OK);
    CHECK_STR(text(0), "a");
    m.kind = DOC_M_ACK;
    m.seq = 9;
    CHECK_EQ(doc_link_msg(doc(0), &m), GE_OK);
    m.kind = DOC_M_NAK;
    CHECK_EQ(doc_link_msg(doc(0), &m), GE_OK);
    CHECK_STR(text(0), "a");
    CHECK_EQ(l->state, DOC_S_SYNCED);
    m.kind = DOC_M_REMOTE;
    m.rev = 5;
    m.seq = 0;
    CHECK_EQ(doc_link_msg(doc(0), &m), GE_OK);
    CHECK_EQ(l->state, DOC_S_RESYNC);
    m.kind = 77;
    CHECK_EQ(doc_link_msg(doc(0), &m), GE_UNSUPPORTED);
    doc_ops_free(&m.ops);
    settle("a");
    /* A list that is none. */
    m.kind = DOC_M_OP;
    m.seq = 2;
    m.rev = 1;
    CHECK_EQ(doc_ops_add(&m.ops, (const u8 *)"\1\377\377", 3, 0), GE_OK);
    CHECK_EQ(doc_srv_msg(xf_s, xf_c[1].no, &m), GE_OK);
    CHECK_EQ(xf_c[1].in != NULL && xf_c[1].in->m.kind == DOC_M_NAK, 1);
    doc_ops_free(&m.ops);
    settle("a");
    CHECK_EQ(doc_srv_msg(xf_s, 9, &m), GE_RANGE);
    xf_close();
}

static void t_behind(void)
{
    int i;

    start(2);
    doc_srv_limit(xf_s, 3, 10);
    /* On a live line: once more, and it goes. */
    CHECK_EQ(put(0, 0, "a", 0), GE_OK);
    xf_send(0);
    for (i = 0; i < 5; i++) {
        XfMail *q = xf_take(&xf_to);

        CHECK_EQ(put(1, 0, "x", 0), GE_OK);
        xf_send(1);
        server();
        client(1);
        q->next = xf_to;
        xf_to = q;
    }
    server();
    CHECK_EQ(doc_srv_rev(xf_s), 5);
    settle("xxxxxa");
    /* After a break, too: the older ones are in the journal. */
    doc_link_down(doc(0));
    doc_srv_leave(xf_s, xf_c[0].no);
    xf_c[0].up = 0;
    for (i = 0; i < 4; i++) {
        CHECK_EQ(del(1, 0, 1, 0), GE_OK);
        xf_send(1);
        server();
        client(1);
    }
    xf_mend(0);
    server();
    client(0);
    settle("xa");
    CHECK_EQ(xf_c[0].told[DOC_L_STALE], 0);
    xf_close();
}

/* All that a client gets who has seen nothing; the operations only. */
static u32 behind(int c)
{
    DocMsg m;
    XfMail *q;
    u32 crc = 0;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_CATCHUP;
    m.who = "";
    CHECK_EQ(doc_srv_msg(xf_s, xf_c[c].no, &m), GE_OK);
    while (xf_c[c].in != NULL) {
        q = xf_take(&xf_c[c].in);
        if (q->m.kind == DOC_M_REMOTE && q->m.ops.len > 0) {
            crc = gus_crc32(crc, (const u8 *)mem_lock(q->m.ops.h),
                            q->m.ops.len);
            mem_unlock(q->m.ops.h);
        }
        xf_drop(q);
    }
    return crc;
}

/* What the server has in its memory is what is in the journal, also when the
 * oldest was cut from it many times; and that is not done with every batch. */
static void t_memory(void)
{
    u32 crc, cut = 0;
    int i, cuts = 0;
    char s[24];

    start(2);
    doc_srv_limit(xf_s, DOC_SRV_BACK, 400);
    for (i = 0; i < 200; i++) {
        memset(s, 'a' + i % 26, sizeof s);
        s[1 + i * 7 % 20] = '\0';
        CHECK_EQ(put(0, (u32)i, s, 0), GE_OK);
        xf_send(0);
        server();
        client(0);
        client(1);
        cuts += xf_s->cut != cut;
        cut = xf_s->cut;
        CHECK(xf_s->mem.len <= 500);
        CHECK(xf_s->in_mem > 10 || i < 20);
    }
    CHECK(cuts > 5 && cuts < 50);
    crc = behind(1);
    i = (int)xf_s->in_mem;
    xf_s->in_mem = 0;                   /* all of it from the journal */
    CHECK_EQ(behind(1), crc);
    xf_s->in_mem = (u32)i;
    /* A batch that is longer than the memory. */
    memset(op + 3000, 'z', 500);
    op[3500] = '\0';
    CHECK_EQ(put(0, 0, (const char *)op + 3000, 0), GE_OK);
    xf_send(0);
    server();
    client(0);
    CHECK_EQ(xf_s->in_mem, 0);
    CHECK_EQ(put(1, 0, "b", 0), GE_OK); /* has not seen it */
    xf_send(1);
    server();
    CHECK_EQ(xf_s->in_mem, 1);
    xf_quiet();
    xf_same();
    xf_close();
}

/* The server reads once who is in the journal; who comes back has his number,
 * a new one gets the next. */
static void t_authors(void)
{
    u32 who[3];
    int i;

    start(3);
    for (i = 0; i < 3; i++) {
        CHECK_EQ(put(i, 0, "x", 0), GE_OK);
        xf_send(i);
        server();
        who[i] = xf_s->client[xf_c[i].no].who;
        CHECK(who[i] != 0);
        CHECK(i == 0 || who[i] == who[i - 1] + 1);
    }
    CHECK_EQ(xf_s->authors.n, xf_s->next_author - 1);
    /* As after doc_srv_join() for someone who was there before. */
    xf_s->client[xf_c[1].no].who = 0;
    CHECK_EQ(put(1, 0, "y", 0), GE_OK);
    xf_quiet();
    CHECK_EQ(xf_s->client[xf_c[1].no].who, who[1]);
    /* And as in a server that was started again. */
    doc_ops_free(&xf_s->authors);
    xf_s->next_author = 0;
    xf_s->client[xf_c[2].no].who = 0;
    CHECK_EQ(put(2, 0, "z", 0), GE_OK);
    xf_quiet();
    CHECK_EQ(xf_s->client[xf_c[2].no].who, who[2]);
    CHECK_EQ(xf_s->next_author, who[2] + 1);
    xf_same();
    xf_close();
}

/* Client c gives the first paragraph a style of his own; what the others get. */
static void style(int c, const char *name, int known)
{
    const int id = tx_style_id((TxDoc *)doc_model(doc(c)), name, 1);
    DocMsg m;

    CHECK(id >= TXS_USER);
    CHECK_EQ(doc_apply(doc(c), op, tx_op_pattr(op, sizeof op, 0, 1, TXP_STYLE,
                                               (u16)id), 0), GE_OK);
    xf_send(c);
    if (!known) {                       /* the same, but without its name */
        memset(&m, 0, sizeof m);
        m.kind = DOC_M_OP;
        m.who = "";
        m.rev = doc_link(doc(c))->srv_rev;
        m.seq = 99;
        m.ops = doc_link(doc(c))->fly;
        CHECK_EQ(doc_srv_msg(xf_s, xf_c[1 - c].no, &m), GE_OK);
        CHECK(xf_c[1 - c].in != NULL && xf_c[1 - c].in->m.kind == DOC_M_NAK);
        xf_drop(xf_take(&xf_c[1 - c].in));
    }
    server();
    CHECK(xf_c[1 - c].in != NULL);
    if (xf_c[1 - c].in != NULL) {
        CHECK_EQ(xf_c[1 - c].in->m.kind, DOC_M_REMOTE);
        CHECK_EQ(xf_c[1 - c].in->m.names.n, 1);
    }
    client(0);
    client(1);
}

/* The server's table of styles is empty again after each batch: a batch names
 * what is in it and no more, and a number without a name is refused. */
static void t_styles(void)
{
    start(2);
    style(0, "one", 1);
    style(0, "two", 1);
    style(0, "one", 0);
    style(1, "three", 1);
    xf_quiet();
    xf_same();
    xf_close();
}

static int clashes;

static int count_clash(void *m, const u8 *o, u16 n)
{
    clashes++;
    return ed_doctype_write.co->clash(m, o, n);
}

/* A deletion gets the range of a comment that it did not know of: what looks at
 * ranges is called for it, and for a letter it is not. */
static void t_looked(void)
{
    DocCo co;
    DocType type;
    XfType was;
    TxComment c;
    TxDoc *d;

    co = *ed_doctype_write.co;
    co.clash = count_clash;
    type = ed_doctype_write;
    type.co = &co;
    was = plain;
    was.type = &type;
    xf = &was;
    xf_strict = 1;
    CHECK(xf_open(2));
    CHECK_EQ(put(0, 0, "some words", 0), GE_OK);
    xf_quiet();
    clashes = 0;
    d = (TxDoc *)doc_model(doc(1));
    CHECK_EQ(tx_cmt_grant(d, 100, 32), GE_OK);
    memset(&c, 0, sizeof c);
    c.id = tx_cmt_new_id(d);
    c.author = "bob";
    c.text = "why";
    c.from = 2;
    c.to = 8;
    CHECK_EQ(doc_apply(doc(1), op, tx_op_cmt(op, sizeof op, &c), 0), GE_OK);
    CHECK_EQ(put(0, 0, "x", 0), GE_OK);
    xf_send(0);
    server();
    CHECK_EQ(clashes, 0);
    client(0);
    CHECK_EQ(del(0, 2, 4, 0), GE_OK);
    xf_send(1);
    server();
    clashes = 0;
    xf_send(0);
    server();
    CHECK(clashes > 0);
    xf_quiet();
    xf_same();
    xf_close();
    xf = &plain;
}

/* The checksum finds what nothing else would. */
static void t_check(void)
{
    start(2);
    CHECK_EQ(put(0, 0, "abc", 0), GE_OK);
    settle("abc");
    CHECK_EQ(tx_delete(((TxDoc *)doc_model(doc(1)))->text, 1, 1), GE_OK);
    /* Not while something of his is under way. */
    CHECK_EQ(put(1, 0, "x", 0), GE_OK);
    doc_srv_check(xf_s);
    client(0);
    client(1);
    CHECK_EQ(doc_link(doc(1))->state, DOC_S_SYNCED);
    CHECK_EQ(doc_undo(doc(1)), GE_OK);
    xf_send(1);
    server();
    client(1);
    client(0);
    doc_srv_check(xf_s);
    xf_expect = 1;
    client(0);
    client(1);
    xf_expect = 0;
    CHECK_EQ(doc_link(doc(0))->state, DOC_S_SYNCED);
    CHECK_EQ(doc_link(doc(1))->state, DOC_S_LOST);
    CHECK_EQ(xf_c[1].told[DOC_L_DIVERGED], 1);
    /* What he types now stays with him until he has the document anew. */
    CHECK_EQ(put(1, 0, "y", 0), GE_OK);
    CHECK(!doc_can_undo(doc(1)));
    settle("abc");
    xf_close();
}

#ifdef GUS_HOST
#define HEAP 1000000UL
#define FULL 40
#elif defined(GUS_UNIX)
#define HEAP 1000000UL
#define FULL 20
#else
#define HEAP 300000UL
#define FULL 12
#endif

/* More than there is room for: the journal has the rest. */
static void t_full(void)
{
    static char big[1001];
    int i;

    memset(big, 'b', 1000);
    start(1);
    doc_link_down(doc(0));
    doc_srv_leave(xf_s, xf_c[0].no);
    xf_c[0].up = 0;
    for (i = 0; i < FULL; i++)
        CHECK_EQ(put(0, 0, big, 0), GE_OK);
    CHECK(doc_link(doc(0))->rest_off != 0);
    CHECK_EQ(doc_link(doc(0))->state, DOC_S_DETACHED);
    CHECK(doc_link(doc(0))->buf.len <= DOC_OWN_MAX + 100);
    xf_quiet();
    xf_same();
    CHECK_EQ(xf_c[0].told[DOC_L_MERGED], 1);
    CHECK_EQ(xf_c[0].steps, FULL);
    CHECK_EQ(tx_len(((const TxDoc *)doc_model(xf_d))->text), FULL * 1000L + 1);
    xf_close();
}

/* He goes on alone. */
static void t_alone(void)
{
    u32 rev;

    start(1);
    CHECK_EQ(put(0, 0, "ab", 0), GE_OK);
    settle("ab");
    CHECK_EQ(doc_link_open(doc(0), &xf_cl_host, &xf_c[0], 1, 0), GE_BUSY);
    rev = doc_srv_rev(xf_s);
    doc_link_close(doc(0));
    CHECK(doc_link(doc(0)) == NULL);
    CHECK(!doc_can_undo(doc(0)));
    CHECK_EQ(put(0, 2, "c", 0), GE_OK);
    CHECK_EQ(put(0, 3, "d", DOC_JOIN), GE_OK);
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    CHECK_STR(text(0), "ab");
    CHECK_EQ(doc_redo(doc(0)), GE_OK);
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    /* And back: it is as the server has it. */
    xf_attach(0, rev);
    CHECK_EQ(put(0, 2, "e", 0), GE_OK);
    settle("abe");
    xf_close();
}

/* Who lost what, told to the one who lost it. */
static void t_notes(void)
{
    DocNote n;

    start(2);
    CHECK_EQ(prop(0, "title", "red"), GE_OK);
    CHECK_EQ(prop(1, "title", "blue"), GE_OK);
    xf_send(0);
    xf_send(1);
    settle("");
    CHECK_STR(tx_prop_get(model(0), "title"), "blue");
    CHECK_EQ(xf_c[0].told[DOC_L_NOTE], 1);
    CHECK_EQ(xf_c[1].told[DOC_L_NOTE], 0);
    CHECK_EQ(xf_c[0].note.what, DOC_LOST_SET);
    CHECK_STR(xf_c[0].note.who, "bob");
    CHECK_STR(xf_c[0].note.where, "title");
    CHECK_STR(xf_c[0].note.was, "red");
    CHECK_EQ(doc_link_note(doc(0), 0, &n), GE_OK);
    CHECK_STR(n.was, "red");
    CHECK_EQ(doc_link_note(doc(0), 1, &n), GE_NOTFOUND);
    CHECK_EQ(doc_link_note(doc(1), 0, &n), GE_NOTFOUND);
    xf_close();
}

/* ---- a batch that is too long for a message (server.md, 4.3, A10) ---- */

static u16 fit_ops;             /* so many bytes of operations fit */
static int fit_asked, fit_late; /* the fit_late'th question: it has grown */

static int fit_short(u16 ops, u16 names, u16 notes)
{
    fit_asked++;
    return ops > fit_ops || fit_asked == fit_late ? GE_TOOBIG : notes == 0;
}

static void t_fits(void)
{
    char big[101];

    memset(big, 'b', 100);
    big[100] = '\0';
    start(2);
    xf_fits = fit_short;
    fit_ops = 90;
    fit_asked = fit_late = 0;
    CHECK_EQ(put(0, 0, big, 0), GE_OK);
    xf_send(0);
    server();
    CHECK_EQ(fit_asked, 1);             /* nothing was applied */
    CHECK_EQ(doc_srv_rev(xf_s), 0);
    settle("");
    CHECK_EQ(xf_c[0].told[DOC_L_BACK], 1);
    CHECK_EQ(xf_c[0].why, -GE_TOOBIG);
    /* It fits, and does not any more when it is applied. */
    fit_ops = 1000;
    fit_asked = 0;
    fit_late = 2;
    CHECK_EQ(put(0, 0, "abc", 0), GE_OK);
    settle("");
    CHECK_EQ(doc_srv_rev(xf_s), 0);
    CHECK_EQ(xf_c[0].told[DOC_L_BACK], 2);
    CHECK_EQ(xf_c[0].why, -GE_TOOBIG);
    /* Without the notes it does. */
    fit_late = 0;
    CHECK_EQ(prop(0, "title", "red"), GE_OK);
    CHECK_EQ(prop(1, "title", "blue"), GE_OK);
    xf_send(0);
    xf_send(1);
    server();
    while (xf_c[0].in != NULL && xf_c[0].in->m.kind != DOC_M_REMOTE)
        client(0);
    CHECK(xf_c[0].in == NULL || xf_c[0].in->m.notes.len == 0);
    settle("");
    CHECK_STR(tx_prop_get(model(0), "title"), "blue");
    xf_fits = NULL;
    xf_close();
}

/* ---- a journal that somebody else writes (A3) ---- */

static u32 journal_size(int c)
{
    return doc(c)->j.size;
}

static void t_journal_mode(void)
{
    u32 was, now, syncs;

    start(1);
    CHECK_EQ(doc_flush(doc(-1)), GE_OK);
    doc_journal_mode(doc(-1), DOC_JOURNAL_ASKED);
    was = journal_size(-1);
    syncs = jr_syncs;
    CHECK_EQ(put(0, 0, "a", 0), GE_OK);
    xf_send(0);
    server();
    for (now = 1000; now < 60000UL; now += 250)
        doc_tick(doc(-1), now);
    CHECK_EQ(journal_size(-1), was);
    CHECK_EQ(jr_syncs, syncs);
    CHECK_EQ(doc_journal_write(doc(-1)), GE_OK);
    CHECK(journal_size(-1) > was);
    CHECK_EQ(journal_size(-1), doc_journal_end(doc(-1)));
    for (; now < 120000UL; now += 250)
        doc_tick(doc(-1), now);
    CHECK_EQ(jr_syncs, syncs);
    CHECK_EQ(doc_flush(doc(-1)), GE_OK);
    CHECK_EQ(jr_syncs, syncs + 1);
    CHECK_EQ(doc_flush(doc(-1)), GE_OK);
    CHECK_EQ(jr_syncs, syncs + 1);
    /* By itself again. */
    doc_journal_mode(doc(-1), DOC_JOURNAL_SELF);
    CHECK_EQ(put(0, 1, "b", 0), GE_OK);
    settle("ab");
    for (; now < 130000UL; now += 250)
        doc_tick(doc(-1), now);
    CHECK_EQ(jr_syncs, syncs + 2);
    xf_close();
}

/* A server that ends without saving: the batches since the last save are in the
 * journal. */
static void t_served_close(void)
{
    DocOpenInfo info;
    char path[16];

    start(1);
    gus_fmt(path, sizeof path, "server.%s", xf->type->ext);
    /* It has been saved since; the batch comes after that. */
    CHECK_EQ(doc_save(xf_d), GE_OK);
    CHECK_EQ(put(0, 0, "ab", 0), GE_OK);
    settle("ab");
    doc_srv_close(xf_s);
    doc_close(xf_d);
    CHECK_EQ(doc_open(&xf_d, xf->type, path, 0, &info), GE_OK);
    CHECK(info.recovered);
    CHECK_EQ(xf_resume(1), GE_OK);
    CHECK_EQ(doc_srv_rev(xf_s), 1);
    CHECK_EQ(put(0, 2, "c", 0), GE_OK);
    /* The server knows him from its journal. */
    CHECK_EQ(doc_srv_join(xf_s, 0, xf_name[0]), 0);
    settle("abc");
    xf_close();
}

/* ---- a server that goes on from its journal (A1); t_xfgo.c has random sessions ---- */

static DocSrvSlot slots[3];

static void srv_path(char *path, int journal)
{
    char s[16];

    gus_fmt(s, sizeof s, "server.%s", xf->type->ext);
    (void)gus_strlcpy(path, s, GUS_PATH_MAX);
    if (journal)
        CHECK_EQ(os_path_sidecar(path, GUS_PATH_MAX, s, 'j'), GE_OK);
}

/* The server ends; the clients keep what they have. */
static void srv_ends(void)
{
    int c;

    for (c = 0; c < 3; c++)
        doc_srv_slot(xf_s, c, &slots[c]);
    for (c = 0; c < 3; c++)
        slots[c].name = slots[c].name != NULL ? xf_name[c] : NULL;
    for (c = 0; c < xf_n; c++)
        if (xf_c[c].up)
            xf_break(c);
    doc_srv_close(xf_s);
    xf_s = NULL;
    doc_history_limit(xf_d, 0xFFFFFFFFUL);
    doc_close(xf_d);
}

static int srv_again(u32 rev, u32 off)
{
    char path[GUS_PATH_MAX];
    DocOpenInfo info;

    srv_path(path, 0);
    CHECK_EQ(doc_open(&xf_d, xf->type, path, 0, &info), GE_OK);
    CHECK(!info.journal_dropped);
    return doc_srv_resume(&xf_s, xf_d, &xf_sv_host, NULL, rev, off, slots, 3);
}

/* One batch of client c; then everybody has it. */
static void one(int c, const char *s)
{
    CHECK_EQ(put(c, 0, s, 0), GE_OK);
    xf_quiet();
}

static u32 told_rev[8], told_off[8];
static int ntold;

static int tell(void *ctx, u32 rev, u32 off)
{
    if (ntold < 8) {
        told_rev[ntold] = rev;
        told_off[ntold] = off;
    }
    ntold++;
    return GE_OK;
}

static void t_resume(void)
{
    u32 base, second, end, r;

    start(2);
    base = doc_srv_off(xf_s, 0);
    CHECK(base != 0);
    CHECK_EQ(doc_srv_filed(xf_s, &r), GE_OK);
    CHECK_EQ(r, 0);
    one(0, "a");
    one(1, "b");
    xf_break(1);
    CHECK_EQ(doc_save(xf_d), GE_OK);
    CHECK_EQ(doc_srv_filed(xf_s, &r), GE_OK);
    CHECK_EQ(r, 2);
    CHECK_EQ(put(1, 0, "x", 0), GE_OK);     /* while he is away */
    CHECK_EQ(put(0, 0, "c", 0), GE_OK);
    xf_send(0);
    server();
    CHECK_EQ(doc_srv_rev(xf_s), 3);
    second = doc_srv_off(xf_s, 2);
    CHECK(second > base && doc_srv_off(xf_s, 3) > second);
    CHECK_EQ(doc_srv_off(xf_s, 4), 0);
    ntold = 0;
    CHECK_EQ(doc_srv_places(xf_d, 2, tell, NULL), GE_OK);
    CHECK_EQ(ntold, 2);
    CHECK(told_rev[0] == 0 && told_off[0] == base);
    CHECK(told_rev[1] == 2 && told_off[1] == second);
    srv_ends();
    CHECK_EQ(srv_again(2, second), GE_OK);
    CHECK_EQ(doc_srv_rev(xf_s), 3);
    CHECK_EQ(doc_srv_oldest(xf_s), 1);
    CHECK_EQ(doc_srv_seq(xf_s, 0), 2);
    CHECK_EQ(doc_srv_seq(xf_s, 1), 1);
    CHECK_EQ(doc_srv_filed(xf_s, &r), GE_OK);
    CHECK_EQ(r, 2);
    /* Nobody is there before he comes, and the one who was away can catch up. */
    CHECK(!xf_s->client[0].here && xf_s->client[0].known);
    settle("cxba");
    end = doc_journal_end(xf_d);
    srv_ends();
    CHECK_EQ(srv_again(0, base), GE_OK);
    CHECK_EQ(doc_journal_end(xf_d), end);
    CHECK_EQ(doc_srv_oldest(xf_s), 0);
    one(1, "d");
    settle("dcxba");
    xf_close();
}

/* What is no place to go on from: nothing is changed, and it can begin anew. */
static void t_no_resume(void)
{
    u32 base, first, end;
    char path[GUS_PATH_MAX];
    DocSrv *was;

    start(2);
    base = doc_srv_off(xf_s, 0);
    one(0, "a");
    one(1, "b");
    first = doc_srv_off(xf_s, 1);
    srv_ends();
    CHECK_EQ(srv_again(1, base), GE_FORMAT);
    CHECK(xf_s == NULL);
    end = doc_journal_end(xf_d);
    was = xf_s;
#define TRY(rev, off) CHECK_EQ(doc_srv_resume(&xf_s, xf_d, &xf_sv_host, NULL, \
                                              rev, off, slots, 3), GE_FORMAT)
    TRY(0, first);
    TRY(2, first);
    TRY(1, first + 1);
    TRY(1, first - 1);
    TRY(0, 0);
    TRY(0, end);
    TRY(0, end + 100);
#undef TRY
    CHECK(xf_s == was && doc_journal_end(xf_d) == end);
    doc_close(xf_d);
    /* Somebody has changed it without a server. */
    srv_path(path, 0);
    CHECK_EQ(doc_open(&xf_d, xf->type, path, 0, NULL), GE_OK);
    CHECK_EQ(put(-1, 0, "z", 0), GE_OK);
    CHECK_EQ(doc_save(xf_d), GE_OK);
    doc_history_limit(xf_d, 0xFFFFFFFFUL);
    doc_close(xf_d);
    CHECK_EQ(srv_again(0, base), GE_FORMAT);
    CHECK_EQ(doc_srv_open(&xf_s, xf_d, &xf_sv_host, NULL, 0), GE_OK);
    /* The numbering that counts is the last one. */
    ntold = 0;
    CHECK_EQ(doc_srv_places(xf_d, 1, tell, NULL), GE_OK);
    CHECK_EQ(ntold, 4);
    CHECK(told_rev[3] == 0 && told_off[3] == doc_srv_off(xf_s, 0));
    xf_anew(0);
    xf_anew(1);
    settle("zba");
    xf_close();
}

/* The number of one who is forgotten: what he did is not his who has it now. */
static void t_given_up(void)
{
    u32 base;
    DocSrvSlot s;

    start(2);
    base = doc_srv_off(xf_s, 0);
    one(0, "a");
    one(0, "b");
    CHECK_EQ(xf_c[0].no, 0);
    xf_break(0);
    doc_srv_forget(xf_s, 0);
    CHECK_EQ(doc_srv_join(xf_s, -1, "new"), 0);
    CHECK_EQ(doc_srv_seq(xf_s, 0), 0);
    doc_srv_slot(xf_s, 0, &s);
    CHECK_EQ(s.since, 2);
    CHECK_EQ(from_of(xf_s, 2, past_of(xf_s, 2)), -1);
    srv_ends();
    slots[0].name = "new";
    CHECK_EQ(srv_again(0, base), GE_OK);
    CHECK_EQ(doc_srv_seq(xf_s, 0), 0);
    CHECK_EQ(from_of(xf_s, 1, past_of(xf_s, 1)), -1);
    /* One who catches up hears of them, but not as his own. */
    xf_forget(xf_c[0].d);
    xf_c[0].d = xf_snapshot(0);
    xf_attach(0, 2);
    one(0, "c");
    CHECK_EQ(doc_srv_seq(xf_s, 0), 1);
    settle("cba");
    srv_ends();
    CHECK_EQ(srv_again(0, base), GE_OK);
    CHECK_EQ(doc_srv_seq(xf_s, 0), 1);
    CHECK_EQ(from_of(xf_s, 3, past_of(xf_s, 3)), 0);
    settle("cba");
    xf_close();
}

/* The server dies at any byte of its last batch, or as that is taken back. */
static void t_half(void)
{
    static u8 j[6000];
    char path[GUS_PATH_MAX];
    u32 base, half, all, sum[2], k, n, again;
    OsFile f;
    int whole;

    start(1);
    base = doc_srv_off(xf_s, 0);
    one(0, "0123456789");
    CHECK_EQ(doc_save(xf_d), GE_OK);
    CHECK_EQ(del(0, 2, 3, 0), GE_OK);
    xf_quiet();
    sum[0] = xf->type->checksum(doc_model(xf_d));
    half = doc_journal_end(xf_d);
    CHECK_EQ(put(0, 1, "x", 0), GE_OK);
    doc_undo_break(doc(0));
    CHECK_EQ(del(0, 5, 2, 0), GE_OK);
    doc_undo_break(doc(0));
    CHECK_EQ(put(0, 3, "y", 0), GE_OK);
    xf_quiet();
    sum[1] = xf->type->checksum(doc_model(xf_d));
    CHECK_EQ(doc_srv_rev(xf_s), 3);
    srv_ends();
    srv_path(path, 1);
    f = os_open(path, OS_RD);
    all = (u32)os_read(f, j, sizeof j);
    os_close(f);
    CHECK(all > half + 30 && all < sizeof j);
    for (n = all; n >= half; n--) {
        f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
        CHECK_EQ(os_write(f, j, (u16)n), n);
        os_close(f);
        CHECK_EQ(srv_again(0, base), GE_OK);
        if (xf_s == NULL)
            break;
        whole = n == all;
        CHECK_EQ(doc_srv_rev(xf_s), whole ? 3 : 2);
        CHECK_EQ(doc_srv_seq(xf_s, 0), whole ? 3 : 2);
        CHECK_EQ(xf->type->checksum(doc_model(xf_d)), sum[whole]);
        /* Another start finds nothing to do. */
        again = doc_journal_end(xf_d);
        CHECK_EQ(doc_journal_write(xf_d), GE_OK);
        for (k = 0; k < 2; k++) {
            doc_srv_close(xf_s);
            doc_history_limit(xf_d, 0xFFFFFFFFUL);
            doc_close(xf_d);
            CHECK_EQ(srv_again(0, base), GE_OK);
            CHECK_EQ(doc_srv_rev(xf_s), whole ? 3 : 2);
            CHECK_EQ(xf->type->checksum(doc_model(xf_d)), sum[whole]);
            CHECK_EQ(doc_journal_end(xf_d), again);
        }
        if (n > half) {
            doc_srv_close(xf_s);
            xf_s = NULL;
            doc_close(xf_d);
        }
        if (os_names_83() && n > half + 9)
            n -= 4;                     /* not every one in the emulator */
    }
    /* The client was told of a batch that is gone: he gets the document anew. */
    xf_anew(0);
    one(0, "z");
    settle(text(-1));
    xf_close();
}

/* ================= undo ================= */

static void t_undo(void)
{
    start(2);
    CHECK_EQ(put(0, 0, "mine", 0), GE_OK);
    settle("mine");
    CHECK_EQ(put(1, 2, "HIS", 0), GE_OK);
    settle("miHISne");
    /* Only what is his own goes. */
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    settle("HIS");
    CHECK_EQ(doc_redo(doc(0)), GE_OK);
    settle("miHISne");
    /* All of it is gone already. */
    CHECK_EQ(del(1, 0, 2, 0), GE_OK);
    CHECK_EQ(del(1, 3, 2, 0), GE_OK);
    settle("HIS");
    CHECK_EQ(xf_c[0].told[DOC_L_GONE], 0);
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    CHECK_EQ(xf_c[0].told[DOC_L_GONE], 1);
    settle("HIS");
    /* A step of two whose first operation is gone does not take the step before
     * it along. */
    CHECK_EQ(put(0, 3, "a", 0), GE_OK);
    CHECK_EQ(put(0, 4, "b", 0), GE_OK);
    CHECK_EQ(put(0, 0, "c", DOC_JOIN), GE_OK);
    settle("cHISab");
    CHECK_EQ(del(1, 0, 1, 0), GE_OK);
    settle("HISab");
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    settle("HISa");
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    settle("HIS");
    /* A new change ends redo; one of somebody else does not. */
    CHECK_EQ(put(1, 0, "-", 0), GE_OK);
    settle("-HIS");
    CHECK(doc_can_redo(doc(0)));
    CHECK_EQ(doc_redo(doc(0)), GE_OK);
    settle("-HISa");
    CHECK_EQ(put(0, 0, "x", 0), GE_OK);
    CHECK(!doc_can_redo(doc(0)));
    settle("x-HISa");
    xf_close();
}

static void t_undo_bound(void)
{
    static char big[501];
    u16 i, n;
    DocLink *l;

    memset(big, 'b', 500);
    start(2);
    l = doc_link(doc(0));
    for (i = 0; i < 2 * (DOC_UNDO_MAX / 500); i++) {
        CHECK_EQ(put(0, 0, big, 0), GE_OK);
        CHECK_EQ(del(0, 0, 500, 0), GE_OK);     /* its undo has the text */
        xf_quiet();
        CHECK(l->undo.len + l->redo.len <= DOC_UNDO_MAX);
        if (gt_fails > 0)
            return;
    }
    n = l->undo.n;
    CHECK(n >= DOC_UNDO_MAX / 500 - 2);
    for (i = 0; doc_can_undo(doc(0)) && i < 1000; i++) {
        CHECK_EQ(doc_undo(doc(0)), GE_OK);
        CHECK(l->undo.len + l->redo.len <= DOC_UNDO_MAX);
        if (i % 4 == 3)
            xf_quiet();
    }
    CHECK_EQ(i, n);
    settle("");
    /* A long batch of somebody else: that is not kept either. */
    CHECK_EQ(put(0, 0, "a", 0), GE_OK);
    for (i = 0; i < DOC_UNDO_MAX / 500 + 1; i++) {
        CHECK_EQ(put(1, 0, big, 0), GE_OK);
        xf_quiet();
        CHECK(l->undo.len + l->redo.len <= DOC_UNDO_MAX);
    }
    CHECK(!doc_can_undo(doc(0)));
    xf_same();
    xf_close();
}

/* An editor that takes back what it has begun: nobody hears of it. */
static void t_cancel(void)
{
    DocLink *l;
    Doc *d;

    start(2);
    l = doc_link(doc(0));
    CHECK_EQ(put(0, 0, "ab", 0), GE_OK);
    CHECK_EQ(put(0, 0, "x", 0), GE_OK);
    CHECK_EQ(del(0, 1, 1, DOC_JOIN), GE_OK);
    CHECK_EQ(put(0, 1, "yyy", DOC_JOIN), GE_OK);
    CHECK_EQ(doc_cancel(doc(0)), GE_OK);
    CHECK_STR(text(0), "ab");
    CHECK(!doc_can_redo(doc(0)));
    CHECK_EQ(l->buf.n, 1);
    CHECK_EQ(l->undo.n, 1);
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    CHECK_STR(text(0), "");
    settle("");
    /* The first one has been sent. */
    CHECK_EQ(put(0, 0, "ab", 0), GE_OK);
    xf_send(0);
    CHECK_EQ(doc_cancel(doc(0)), GE_OK);
    CHECK(!doc_can_redo(doc(0)));
    settle("");
    xf_close();
    /* And alone. */
    CHECK_EQ(doc_open(&d, &ed_doctype_write, NULL, DOC_CREATE, NULL), GE_OK);
    xf_n = 1;
    xf_c[0].d = d;
    CHECK_EQ(put(0, 0, "ab", 0), GE_OK);
    CHECK_EQ(put(0, 0, "x", 0), GE_OK);
    CHECK_EQ(doc_cancel(d), GE_OK);
    CHECK_STR(text(0), "ab");
    CHECK(!doc_can_redo(d));
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(0), "");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_STR(text(0), "ab");
    doc_discard(d);
}

/* A replica asks its journal once what number somebody has in it, which reads all of
 * it, and not with each batch: however many they are. */
static void t_people(void)
{
    static const char *const who[] = {
        "Ann Lee", "Bob", "Cy", "Dee", "Eve", "Fay", "Guy", "Hal"
    };
    u32 index[7], again;
    DocMsg m;
    OsFile f;
    int i;

    start(1);
    memset(&m, 0, sizeof m);
    m.kind = DOC_M_REMOTE;
    for (i = 0; i < 14; i++) {
        m.rev = (u32)(i + 1);
        m.who = who[i % 7];
        CHECK_EQ(doc_ops_add(&m.ops, op, tx_op_insert(op, sizeof op, 0,
                             (const u8 *)"x", 1, 0), 0), GE_OK);
        CHECK_EQ(doc_link_msg(doc(0), &m), GE_OK);
        doc_ops_free(&m.ops);
        if (i < 7)
            CHECK_EQ(doc_author_of(doc(0), who[i], &index[i]), GE_OK);
    }
    CHECK_STR(text(0), "xxxxxxxxxxxxxx");
    /* Without the journal the seven are known, and no other. */
    f = doc(0)->j.f;
    doc(0)->j.f = -1;
    for (i = 0; i < 7; i++) {
        CHECK_EQ(doc_who(doc(0), &doc(0)->link->who, who[i], &again), GE_OK);
        CHECK_EQ(again, index[i]);
    }
    CHECK(doc_who(doc(0), &doc(0)->link->who, who[7], &again) < 0);
    doc(0)->j.f = f;
    xf_close();
}

/* ================= what the random sessions found ================= */

/* A suggestion without text is in the file of a shared document, so that who has
 * loaded that can take the deletion back. Whoever sets its range again tells
 * all of it, in case one does not know it. */
static void t_void(void)
{
    TxComment c;

    start(2);
    CHECK_EQ(put(0, 0, "abc", 0), GE_OK);
    memset(&c, 0, sizeof c);
    c.id = 7;
    c.flags = TXC_INS;
    c.author = "ann";
    c.text = "";
    c.from = 1;
    c.to = 2;
    CHECK_EQ(doc_apply(doc(0), op, tx_op_cmt(op, sizeof op, &c), 0), GE_OK);
    CHECK_EQ(del(0, 1, 1, 0), GE_OK);
    settle("ac");
    CHECK_EQ(tx_cmt_count(model(1)), 1);
    xf_anew(1);
    CHECK_EQ(tx_cmt_count(model(1)), 1);
    /* By undo, and by a range alone. */
    CHECK_EQ(doc_undo(doc(0)), GE_OK);
    settle("abc");
    CHECK_EQ(tx_cmt_count(model(1)), 1);
    CHECK_EQ(del(0, 1, 1, 0), GE_OK);
    settle("ac");
    xf_anew(1);
    CHECK_EQ(doc_apply(doc(0), op, tx_op_add_anchor(op, 0, sizeof op, 7, 0, 1),
                       0), GE_OK);
    settle("ac");
    CHECK_EQ(tx_cmt_count(model(1)), 1);
    /* The server has it from a file: refused. */
    CHECK_EQ(del(0, 0, 1, 0), GE_OK);
    settle("c");
    c.text = NULL;
    CHECK_EQ(tx_op_apply((TxDoc *)doc_model(xf_d), op,
                         tx_op_cmt(op, sizeof op, &c)), GE_OK);
    CHECK_EQ(tx_cmt_count(model(-1)), 0);
    CHECK_EQ(doc_apply(doc(0), op, tx_op_add_anchor(op, 0, sizeof op, 7, 0, 1),
                       0), GE_OK);
    settle("c");
    CHECK_EQ(xf_c[0].told[DOC_L_BACK], 1);
    xf_close();
}

/* The end of a paragraph that is suggested and in no suggestion: one settles it
 * while another one goes on with it. A file has to keep that. */
static void t_mark(void)
{
    start(2);
    CHECK_EQ(put(0, 0, "ab", 0), GE_OK);
    CHECK_EQ(doc_apply(doc(0), op, tx_op_insert(op, sizeof op, 1,
                       (const u8 *)"\n", 1, TXP_SUG_INS), 0), GE_OK);
    CHECK_EQ(doc_apply(doc(0), op, tx_op_insert(op, sizeof op, 3,
                       (const u8 *)"\n", 1, TXP_SUG_DEL), 0), GE_OK);
    settle("a|b|");
    xf_anew(1);
    CHECK_EQ(tx_attr(model(1)->text, 1) & TXP_SUG, TXP_SUG_INS);
    CHECK_EQ(tx_attr(model(1)->text, 3) & TXP_SUG, TXP_SUG_DEL);
    settle("a|b|");
    xf_close();
}

/* Saving, under another name too, and making the journal smaller move what is in
 * it; the clean point goes along. */
static void t_saved(void)
{
    Doc *d;
    int i;

    start(2);
    CHECK_EQ(put(0, 0, "abc", 0), GE_OK);
    settle("abc");
    CHECK_EQ(put(0, 3, "d", 0), GE_OK);
    doc_history_limit(doc(0), 200);
    CHECK_EQ(doc_save_as(doc(0), "a.gw"), GE_OK);
    xf_send(0);
    CHECK_EQ(doc_save_as(doc(0), "b.gw"), GE_OK);
    while (doc_idle(doc(0)))
        ;
    xf_refuse = GE_PERM;
    settle("abc");
    CHECK_EQ(xf_c[0].told[DOC_L_BACK], 1);
    CHECK_EQ(doc_save_as(xf_d, "x.gw"), GE_PERM);
    xf_close();
    os_remove("a.gw");
    os_remove(".a.gw.gj");
    /* Alone: undo after Save As from a document whose history is too long. */
    CHECK_EQ(doc_open(&d, &ed_doctype_write, NULL, DOC_CREATE, NULL), GE_OK);
    xf_n = 1;
    xf_c[0].d = d;
    doc_history_limit(d, 300);
    CHECK_EQ(doc_save_as(d, "a.gw"), GE_OK);
    for (i = 0; i < 30; i++)
        CHECK_EQ(put(0, 0, "0123456789", 0), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "a.gw", 0, NULL), GE_OK);
    xf_c[0].d = d;
    doc_history_limit(d, 300);
    CHECK_EQ(del(0, 0, 290, 0), GE_OK);
    CHECK_EQ(put(0, 0, "x", 0), GE_OK);
    CHECK_EQ(doc_save_as(d, "b.gw"), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(text(0), "0123456789");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(tx_len(model(0)->text), 301);
    xf_forget(d);
    os_remove("a.gw");
    os_remove(".a.gw.gj");
}

/* What cannot be attached. */
static void t_cannot(void)
{
    static const DocHost host = { xf_cl_send, xf_cl_tell };
    Doc *d;
    DocSrv *s;

    CHECK_EQ(doc_open(&d, &ed_doctype_write, NULL, DOC_CREATE, NULL), GE_OK);
    CHECK_EQ(doc_save_as(d, "a.gw"), GE_OK);
    doc_close(d);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "a.gw", DOC_READONLY, NULL),
             GE_OK);
    CHECK_EQ(doc_link_open(d, &host, &xf_c[0], 1, 0), GE_PERM);
    CHECK_EQ(doc_srv_open(&s, d, &xf_sv_host, NULL, 1), GE_PERM);
    doc_close(d);
    os_remove("a.gw");
    os_remove(".a.gw.gj");
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(HEAP, 120000UL, 0), GE_OK);
    GT_RUN(t_typing);
    GT_RUN(t_tick);
    GT_RUN(t_refused);
    GT_RUN(t_breaks);
    GT_RUN(t_twice);
    GT_RUN(t_behind);
    GT_RUN(t_memory);
    GT_RUN(t_authors);
    GT_RUN(t_styles);
    GT_RUN(t_looked);
    GT_RUN(t_check);
    GT_RUN(t_full);
    GT_RUN(t_alone);
    GT_RUN(t_notes);
    GT_RUN(t_fits);
    GT_RUN(t_journal_mode);
    GT_RUN(t_served_close);
    GT_RUN(t_resume);
    GT_RUN(t_no_resume);
    GT_RUN(t_given_up);
    GT_RUN(t_half);
    GT_RUN(t_undo);
    GT_RUN(t_undo_bound);
    GT_RUN(t_cancel);
    GT_RUN(t_people);
    GT_RUN(t_void);
    GT_RUN(t_mark);
    GT_RUN(t_saved);
    GT_RUN(t_cannot);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
