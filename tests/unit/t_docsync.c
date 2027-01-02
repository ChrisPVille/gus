/* t_docsync.c -- a client of a shared document that starts again after a crash,
 * and one that was away for long (docs/phase3/transform.md, 3.5 and 8.3 to 8.5;
 * src/doc/docmerge.c): by hand, with the journal cut at each byte of a merge,
 * with hundreds of changes on both sides, and in random sessions in which
 * everybody writes what can be found again: whatever is missing at the end its
 * owner has been told of.
 *
 * t_docsync marks <type: 0 to 2> <sessions> <first seed>: more of the last ones.
 * For Calc about one in some thousand fails: cells that the server had already, and
 * that a colleague's merge wrote over (transform.md, 8.4, not built). */
#include <stdlib.h>
#include "t_xftype.h"

#ifdef GUS_HOST
#define HEAP 3000000UL
#define FAR 500
#define MARKED 60                       /* sessions of each type */
#define CUT 1
#else
#define HEAP 330000UL
#define FAR 50
#define MARKED 2
#define CUT 23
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

/* A text without its last end of a paragraph. */
static const char *text_in(Doc *doc)
{
    static char said[300];
    const TxDoc *d = (const TxDoc *)doc_model(doc);
    u16 i, n = (u16)GUS_MIN(tx_len(d->text) - 1, sizeof said - 1);

    for (i = 0; i < n; i++)
        said[i] = (char)tx_char(d->text, i);
    said[n] = '\0';
    return said;
}

static const char *text(int c)
{
    return text_in(c < 0 ? xf_d : xf_c[c].d);
}

static void put(int c, u32 pos, const char *s)
{
    CHECK_EQ(doc_apply(xf_c[c].d, op, tx_op_insert(op, sizeof op, pos,
                       (const u8 *)s, (u16)strlen(s), 0), 0), GE_OK);
}

static void cut_out(int c, u32 pos, u32 n)
{
    CHECK_EQ(doc_apply(xf_c[c].d, op, tx_op_delete(op, sizeof op, pos, n), 0),
             GE_OK);
}

static u32 journal(int c)
{
    CHECK_EQ(jr_write(&xf_c[c].d->j), GE_OK);
    return xf_c[c].d->j.size;
}

static void server(void)
{
    while (xf_to != NULL && !xf_bad)
        xf_server_step();
}

static void client(int c)
{
    while (xf_c[c].in != NULL && !xf_bad)
        xf_client_step(c);
}

static void open_two(const XfType *t)
{
    char path[16];

    xf = t;
    xf_strict = 1;
    xf_state = 4711;
    xf_base = 815;
    CHECK(xf_open(2));
    gus_fmt(path, sizeof path, "n0.%s", xf->type->ext);
    CHECK_EQ(doc_save_as(xf_c[0].d, path), GE_OK);
}

static void settle(const char *want)
{
    xf_quiet();
    xf_same();
    CHECK_STR(text(-1), want);
}

/* ================= a new start ================= */

/* Whether the server has what was under way when the machine stopped, or not. */
static void t_flying(void)
{
    int taken, rest;

    for (taken = 0; taken < 2; taken++)
        for (rest = 0; rest < 2; rest++) {
            open_two(&plain);
            put(0, 0, "a");
            xf_send(0);
            server();
            client(0);
            client(1);
            put(0, 1, "b");
            xf_send(0);
            if (taken)
                server();
            else
                xf_drop(xf_take(&xf_to));
            if (rest)
                put(0, 2, "c");
            xf_crash(0, journal(0));
            CHECK_STR(text(0), rest ? "abc" : "ab");
            CHECK_EQ(doc_link(xf_c[0].d)->state, DOC_S_DETACHED);
            put(0, (u32)(2 + rest), "x");      /* work goes on without a line */
            put(1, 0, "1");
            settle(rest ? "1abcx" : "1abx");
            CHECK_EQ(xf_c[0].missed, 0);
            CHECK_EQ(doc_srv_seq(xf_s, xf_c[0].no), 3);
            xf_close();
        }
}

/* Nothing was sent at all; and all was. */
static void t_idle(void)
{
    open_two(&plain);
    put(0, 0, "local");
    xf_crash(0, journal(0));
    settle("local");
    xf_crash(0, journal(0));
    CHECK(!doc_unsettled(xf_c[0].d));
    settle("local");
    CHECK_EQ(xf_c[0].told[DOC_L_MERGED], 1);
    CHECK_EQ(doc_srv_rev(xf_s), 1);
    xf_close();
}

/* One that is not attached cannot go on, nor one whose link had ended. */
static void t_not_attached(void)
{
    Doc *d;

    CHECK_EQ(doc_open(&d, &ed_doctype_write, NULL, DOC_CREATE, NULL), GE_OK);
    CHECK_EQ(doc_link_resume(d, &xf_cl_host, NULL), GE_NOTFOUND);
    CHECK(!doc_unsettled(d));
    doc_discard(d);
    open_two(&plain);
    put(0, 0, "a");
    xf_expect = 1;
    doc_link_fail(xf_c[0].d, DOC_L_BROKEN);
    xf_expect = 0;
    d = xf_c[0].d = xf_again(xf_c[0].d, journal(0));
    CHECK_STR(text(0), "a");
    CHECK_EQ(doc_link_resume(d, &xf_cl_host, &xf_c[0]), GE_NOTFOUND);
    CHECK(!doc_unsettled(d));
    xf_forget(d);
    xf_c[0].d = xf_snapshot(0);
    xf_attach(0, doc_srv_rev(xf_s));
    settle("");
    xf_close();
}

/* The note that a batch was sent had not reached the disk, but the server has it:
 * with work after the new start nobody can say how the two go together. */
static void t_unknown(void)
{
    char copy[GUS_PATH_MAX];
    u32 end;
    Doc *d;
    int more;

    for (more = 0; more < 2; more++) {
        open_two(&plain);
        put(0, 0, "ab");
        end = journal(0);
        xf_send(0);
        server();
        client(1);
        put(1, 0, "1");
        xf_send(1);
        server();
        xf_keep_copies = 1;
        xf_crash(0, end);
        CHECK_STR(text(0), "ab");
        if (more)
            put(0, 2, "c");
        settle("1ab");
        CHECK_EQ(xf_c[0].missed, more);
        gus_strlcpy(copy, xf_c[0].copy, sizeof copy);
        CHECK_EQ(copy[0] != '\0', more);
        if (more) {
            CHECK_STR(os_path_base(copy), "n0-1.gw");
            CHECK_EQ(doc_open(&d, &ed_doctype_write, copy, DOC_READONLY, NULL),
                     GE_OK);
            CHECK_STR(text_in(d), "abc");
            doc_discard(d);
            os_remove(copy);
        }
        xf_keep_copies = 0;
        xf_close();
    }
}

/* Ids of a grant that the journal shows as used are not given out once more, also
 * if their records are gone. */
static void t_granted(void)
{
    Doc *d;
    u32 a, b, id;

    open_two(types[1]);
    d = xf_c[0].d;
    a = tr_add(d, "one", "x", 1, 0);
    b = tr_add(d, "two", "y", 2, 0);
    CHECK(b == a + 1);
    CHECK_EQ(rec_delete(d, b, 0), GE_OK);
    CHECK_EQ(rec_delete(d, a, 0), GE_OK);
    d = xf_c[0].d = xf_again(d, journal(0));
    CHECK_EQ(doc_link_resume(d, &xf_cl_host, &xf_c[0]), GE_OK);
    CHECK_EQ(rec_grant(rec_of(d), a & ~63UL, 128), GE_OK);
    CHECK_EQ(doc_link_granted(d), GE_OK);
    id = tr_add(d, "three", "z", 3, 0);
    CHECK(id > b);
    xf_quiet();
    xf_same();
    xf_close();
}

/* The server starts again: who was away gets revisions from its journal, and a
 * batch that it had taken is not taken twice, with a gap in the numbers. */
static void t_server(void)
{
    int i;

    open_two(&plain);
    put(0, 0, "no");
    xf_refuse = GE_PERM;
    xf_send(0);
    server();
    client(0);
    xf_quiet();
    put(0, 0, "a");
    xf_send(0);
    server();                           /* taken, and he does not hear of it */
    while (xf_c[0].in != NULL)
        xf_drop(xf_take(&xf_c[0].in));
    client(1);
    for (i = 0; i < 5; i++) {
        put(1, 0, "x");
        xf_send(1);
        server();
        client(1);
    }
    xf_restart();
    settle("xxxxxa");
    CHECK_EQ(xf_c[0].missed, 1);
    xf_close();
}

/* ================= cut at every byte ================= */

/* A copy of client 0 with `most` bytes of his journal: 0: as before the merge, 1:
 * as after it. */
static int cut(u32 most, const DocSince *was, u32 before, u32 after)
{
    char from[GUS_PATH_MAX], to[GUS_PATH_MAX], path[16];
    DocOpenInfo info;
    DocSince now;
    Doc *x;
    u32 sum;
    int merged;

    gus_fmt(path, sizeof path, "cut.%s", xf->type->ext);
    xf_copy(doc_path(xf_c[0].d), path, 0xFFFFFFFFUL);
    CHECK_EQ(os_path_sidecar(from, sizeof from, doc_path(xf_c[0].d), 'j'),
             GE_OK);
    CHECK_EQ(os_path_sidecar(to, sizeof to, path, 'j'), GE_OK);
    xf_copy(from, to, most);
    memset(&info, 0, sizeof info);
    CHECK_EQ(doc_open(&x, xf->type, path, 0, &info), GE_OK);
    CHECK(!info.journal_dropped);
    sum = doc_type(x)->checksum(doc_model(x));
    CHECK_EQ(doc_since(x, &now), GE_OK);
    merged = now.rev != was->rev;
    CHECK(sum == (merged ? after : before));
    if (!merged) {
        CHECK(now.at == was->at && now.srv == was->srv && now.seq == was->seq);
        CHECK_EQ(now.ops, was->ops);
    }
    CHECK_EQ(doc_link_resume(x, &xf_cl_host, &xf_c[0]), GE_OK);
    doc_discard(x);
    os_remove(path);
    os_remove(to);
    return merged;
}

static void t_cut(void)
{
    DocSince was;
    u32 from, end, before, after, most;
    int i, merged = 0;

    open_two(&plain);
    put(0, 0, "a");
    xf_send(0);
    server();
    client(0);
    client(1);
    xf_break(0);
    put(0, 1, "bcd");
    put(0, 0, "x");
    CHECK_EQ(doc_undo(xf_c[0].d), GE_OK);
    put(0, 4, "e");
    xf_crash(0, journal(0));            /* so that it is not done on the line */
    for (i = 0; i < 3; i++) {
        put(1, 0, "1");
        xf_send(1);
        server();
        client(1);
    }
    xf_mend(0);
    server();
    while (xf_c[0].in != NULL && xf_c[0].in->next != NULL)
        xf_client_step(0);
    CHECK(xf_c[0].in != NULL && xf_c[0].in->m.kind == DOC_M_JOINED);
    CHECK_EQ(doc_link(xf_c[0].d)->state, DOC_S_MERGE);
    from = journal(0);
    CHECK_EQ(doc_since(xf_c[0].d, &was), GE_OK);
    before = all_of(xf_c[0].d);
    xf_client_step(0);
    CHECK_EQ(xf_c[0].told[DOC_L_MERGED], 1);
    after = all_of(xf_c[0].d);
    end = journal(0);
    if (os_names_83())
        CHECK_EQ(os_truncate(xf_c[0].d->j.f, end), GE_OK);
    for (most = from; most <= end && gt_fails == 0; most += CUT) {
        i = cut(most, &was, before, after);
        CHECK(i >= merged);             /* there is one place where it turns */
        merged = i;
    }
    CHECK_EQ(cut(end, &was, before, after), 1);
    CHECK_EQ(cut(from, &was, before, after), 0);
    settle("111abcde");
    xf_close();
}

/* ================= he says no, or later ================= */

static int stop_at;                     /* the piece of work that is stopped */

static int pressed(int what, u16 permille)
{
    return what == stop_at && permille < 1000;
}

static u16 spools(void)
{
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX];
    OsDirEnt e;
    OsDir h;
    u16 n = 0;

    CHECK_EQ(os_dir_config(dir, sizeof dir), GE_OK);
    CHECK_EQ(os_path_join(path, sizeof path, dir, "sync"), GE_OK);
    if (os_opendir(&h, path) != GE_OK)
        return 0;
    while (os_readdir(&h, &e) == GE_OK)
        n = (u16)(n + !e.is_dir);
    os_closedir(&h);
    return n;
}

/* Esc while it is looked at leaves everything as it was, also on the disk; later
 * it goes as if nothing had been. */
static void t_escape(void)
{
    u32 sum;
    int i;

    open_two(&plain);
    xf_break(0);
    put(0, 0, "mine");
    xf_crash(0, journal(0));
    for (i = 0; i < 3; i++) {
        put(1, 0, "1");
        xf_send(1);
        server();
        client(1);
    }
    sum = all_of(xf_c[0].d);
    stop_at = DOC_P_MERGE;
    doc_progress_set(pressed);
    xf_mend(0);
    server();
    client(0);
    CHECK_EQ(xf_c[0].told[DOC_L_LATER], 1);
    CHECK_EQ(xf_c[0].why, -GE_CANCEL);
    CHECK_EQ(doc_link(xf_c[0].d)->state, DOC_S_DETACHED);
    CHECK_EQ(all_of(xf_c[0].d), sum);
    CHECK_EQ(spools(), 0);
    put(0, 4, "!");                     /* he can work on */
    /* Doing it cannot be stopped. */
    stop_at = DOC_P_JOIN;
    settle("111mine!");
    CHECK_EQ(xf_c[0].told[DOC_L_MERGED], 1);
    doc_progress_set(NULL);
    xf_close();
}

/* ================= what does not go together ================= */

static void type_in(int c, const char *at, const char *s)
{
    tc_doc = xf_c[c].d;
    tc_b = (CaBook *)doc_model(tc_doc);
    tc_type(at, s);
}

static const char *shows(Doc *d, const char *at)
{
    tc_doc = d;
    tc_b = (CaBook *)doc_model(d);
    return tc_src(at);
}

/* Five arrays of ours, and a colleague has written into each. */
static void arrays(int c, int n)
{
    FmRange r;
    FmCell at;
    char range[8], first[4];
    int i;

    for (i = 0; i < n; i++) {
        gus_fmt(first, sizeof first, "%c40", 'A' + i);
        gus_fmt(range, sizeof range, "%c42", 'A' + i);
        tc_doc = xf_c[c].d;
        tc_b = (CaBook *)doc_model(tc_doc);
        tc_at(first, &at);
        r.sheet = at.sheet;
        r.r0 = at.row;
        r.r1 = (u16)(at.row + 2);
        r.c0 = r.c1 = at.col;
        ca_begin(&ed, tc_doc);
        CHECK_EQ(ca_array_type(&ed, &at, &r, "=A1:A3*2", NULL), GE_OK);
        CHECK_EQ(ca_end(&ed), GE_OK);
    }
}

/* A suggestion of which no text is left: others can still have some of it, so a
 * shared document keeps it in its file, and it is there after a new start. */
static void t_void(void)
{
    TxComment c;

    open_two(&plain);
    put(0, 0, "abc");
    memset(&c, 0, sizeof c);
    c.id = 7;
    c.flags = TXC_INS;
    c.author = "ann";
    c.text = "";
    c.from = 1;
    c.to = 2;
    CHECK_EQ(doc_apply(xf_c[0].d, op, tx_op_cmt(op, sizeof op, &c), 0), GE_OK);
    settle("abc");
    CHECK_EQ(doc_apply(xf_c[0].d, op, tx_op_delete(op, sizeof op, 1, 1),
                       0), GE_OK);
    settle("ac");
    CHECK_EQ(doc_save(xf_c[0].d), GE_OK);
    put(0, 2, "d");
    xf_crash(0, journal(0));
    CHECK_EQ(tx_cmt_count((const TxDoc *)doc_model(xf_c[0].d)), 1);
    /* One who has it goes on with it. */
    CHECK_EQ(doc_apply(xf_c[1].d, op, tx_op_add_anchor(op, 0, sizeof op, 7, 0,
                       1), 0), GE_OK);
    settle("acd");
    CHECK_EQ(tx_cmt_count((const TxDoc *)doc_model(xf_c[0].d)), 1);
    CHECK_EQ(xf_c[0].missed, 0);
    xf_close();
}

/* What he has undone while he was away is not done again, nor counted. */
static void t_undone(void)
{
    int i;

    open_two(types[2]);
    xf_quiet();
    xf_break(0);
    type_in(0, "B2", "7");
    type_in(0, "B3", "8");
    CHECK_EQ(doc_undo(xf_c[0].d), GE_OK);
    type_in(0, "B4", "9");
    xf_crash(0, journal(0));
    for (i = 0; i < 3; i++) {
        type_in(1, "B3", i == 1 ? "1" : "2");
        xf_send(1);
        server();
        client(1);
    }
    xf_quiet();
    xf_same();
    CHECK_EQ(xf_c[0].told[DOC_L_MERGED], 1);
    CHECK_EQ(xf_c[0].steps, 2);
    CHECK_EQ(xf_c[0].lost, 0);
    CHECK_STR(shows(xf_d, "B2"), "7");
    CHECK_STR(shows(xf_d, "B3"), "2");
    CHECK_STR(shows(xf_d, "B4"), "9");
    xf_close();
    /* The same for a long text, which is not looked at step by step. */
    open_two(&plain);
    xf_break(0);
    for (i = 0; i < 20; i++) {
        put(0, 0, "a");
        doc_undo_break(xf_c[0].d);
    }
    for (i = 0; i < 3; i++)
        CHECK_EQ(doc_undo(xf_c[0].d), GE_OK);
    CHECK_EQ(doc_redo(xf_c[0].d), GE_OK);
    xf_crash(0, journal(0));
    put(1, 0, "1");
    settle("1aaaaaaaaaaaaaaaaaa");
    CHECK_EQ(xf_c[0].told[DOC_L_MERGED], 1);
    CHECK_EQ(xf_c[0].steps, 18);
    xf_close();
}

/* A lost cell had a formula in its place that means rows of another sheet, and he
 * has deleted these since: nobody has put down what the formula was. So that goes,
 * too, or it could not be taken back when the next merge comes. */
static void t_formula(void)
{
    FmRange r;
    FmCell at;
    int i, k;

    open_two(types[2]);
    xf_quiet();
    type_in(1, "E6", "=Two!E9");
    xf_send(1);
    xf_quiet();
    xf_break(0);
    tc_doc = xf_c[0].d;
    tc_b = (CaBook *)doc_model(tc_doc);
    tc_at("E6", &at);
    r.sheet = at.sheet;
    r.r0 = at.row;
    r.r1 = (u16)(at.row + 2);
    r.c0 = r.c1 = at.col;
    ca_begin(&ed, tc_doc);
    CHECK_EQ(ca_array_type(&ed, &at, &r, "=A1:A3*2", NULL), GE_OK);
    CHECK_EQ(ca_end(&ed), GE_OK);
    ca_begin(&ed, tc_doc);
    ca_shift(&ed, 1, 0, 1, 8, 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    type_in(0, "G50", "77");
    for (k = 0; k < 2; k++) {
        xf_crash(0, journal(0));
        for (i = 0; i < 3; i++) {
            type_in(1, "E7", i == 1 ? "1" : "2");
            xf_send(1);
            server();
            client(1);
        }
        xf_mend(0);
        server();
        client(0);
        CHECK_EQ(xf_c[0].told[DOC_L_MERGED], k + 1);
        CHECK_EQ(xf_c[0].lost, k == 0 ? 2 : 0);
        CHECK_STR(shows(xf_c[0].d, "E6"), "=Two!E9");
    }
    xf_quiet();
    xf_same();
    CHECK_STR(shows(xf_d, "E6"), "=Two!E9");
    CHECK_STR(shows(xf_d, "G50"), "77");
    xf_close();
}

/* He gets the document anew, and the server knows batches of his: the journal that
 * begins then has to say so, or a crash before the next one looks like one that was
 * lost. So it is after a merge, too. */
static void t_anew(void)
{
    int i;

    open_two(&plain);
    put(0, 0, "a");
    settle("a");
    xf_anew(0);
    CHECK_EQ(doc_link(xf_c[0].d)->seq, 1);
    for (i = 0; i < 2; i++) {
        xf_break(0);
        put(0, 0, "b");
        put(0, 0, "c");
        xf_crash(0, journal(0));
        CHECK_EQ(doc_link(xf_c[0].d)->seq, 1 + i);
        put(0, 0, "d");
        settle(i ? "dcbdcba" : "dcba");
        CHECK_EQ(xf_c[0].missed, 0);
        CHECK_EQ(xf_c[0].steps, 3);
    }
    xf_close();
}

static void name_it(int c, const char *name)
{
    FmRange r;
    u16 no;

    xf->grant(xf_c[c].d);
    tc_doc = xf_c[c].d;
    tc_b = (CaBook *)doc_model(tc_doc);
    no = ca_name_free_id(tc_b);
    CHECK(no != CA_NO_NUMBER);
    memset(&r, 0, sizeof r);
    r.sheet = tc_b->order[0];
    ca_begin(&ed, tc_doc);
    ca_set_name(&ed, no, name, &r);
    CHECK_EQ(ca_end(&ed), GE_OK);
}

/* Two have made the same name. The transform does not see that, only the model when
 * it is done: he is asked all the same, before anything of his goes. */
static void t_name(void)
{
    u32 sum;
    int i;

    open_two(types[2]);
    xf_quiet();
    xf_break(0);
    name_it(0, "rate");
    type_in(0, "G50", "77");
    xf_crash(0, journal(0));
    name_it(1, "rate");
    for (i = 0; i < 3; i++) {
        type_in(1, "H9", "1");
        xf_send(1);
        server();
        client(1);
    }
    sum = all_of(xf_c[0].d);
    xf_asks = 0;
    xf_answer = DOC_ASK_LATER;
    xf_mend(0);
    server();
    client(0);
    CHECK_EQ(xf_asks, 1);
    CHECK_EQ(xf_asked.steps, 1);
    CHECK_EQ(all_of(xf_c[0].d), sum);
    xf_answer = DOC_ASK_KEEP;
    xf_quiet();
    xf_same();
    CHECK_EQ(xf_c[0].told[DOC_L_MERGED], 1);
    CHECK_EQ(xf_c[0].lost, 1);
    CHECK_EQ(xf_c[0].steps, 1);
    CHECK_STR(shows(xf_d, "G50"), "77");
    xf_close();
}

/* What the map makes of many changes is more than one operation if it is longer
 * than one can be. They belong together. */
static void t_together(void)
{
    static char big[701];
    const DocLink *l;
    int i;

    memset(big, 'b', 700);
    open_two(&plain);
    xf_break(0);
    for (i = 0; i < 18; i++)
        put(0, 0, big);
    xf_crash(0, journal(0));
    put(1, 0, "1");
    xf_send(1);
    server();
    client(1);
    xf_mend(0);
    server();
    client(0);
    l = doc_link(xf_c[0].d);
    CHECK_EQ(xf_c[0].steps, 18);
    CHECK(l->buf.n > 1);
    CHECK_EQ(doc_ops_steps(&l->buf), 1);
    xf_quiet();
    xf_same();
    CHECK_EQ(tx_len(((const TxDoc *)doc_model(xf_d))->text), 12602);
    xf_close();
}

static void t_ask(void)
{
    static const int answer[3] = { DOC_ASK_KEEP, DOC_ASK_DROP, DOC_ASK_LATER };
    char at[4], copy[GUS_PATH_MAX];
    u32 sum;
    Doc *d;
    int i, k;

    for (k = 0; k < 3; k++) {
        open_two(types[2]);
        xf_quiet();
        xf_break(0);
        arrays(0, 5);
        type_in(0, "G50", "77");
        for (i = 0; i < 5; i++) {
            gus_fmt(at, sizeof at, "%c41", 'A' + i);
            type_in(1, at, "5");
            xf_send(1);
            server();
            client(1);
        }
        sum = all_of(xf_c[0].d);
        xf_keep_copies = 1;
        xf_asks = 0;
        xf_answer = answer[k];
        xf_mend(0);
        server();
        client(0);                      /* the first does not go together: */
        server();                       /* all of them once more */
        client(0);
        CHECK_EQ(xf_asks, 1);
        CHECK_EQ(xf_asked.steps, 5);
        CHECK_STR(xf_asked.of, "Sheet1");
        if (answer[k] == DOC_ASK_LATER) {
            CHECK_EQ(xf_c[0].told[DOC_L_LATER], 1);
            CHECK_EQ(all_of(xf_c[0].d), sum);
            xf_answer = DOC_ASK_KEEP;
        } else {
            CHECK_EQ(xf_c[0].told[DOC_L_MERGED], 1);
        }
        xf_quiet();
        xf_same();
        CHECK_EQ(xf_c[0].lost, 5);
        CHECK_EQ(xf_c[0].steps, 1);
        CHECK_STR(shows(xf_d, "G50"), "77");
        CHECK_STR(shows(xf_d, "A40"), "");
        CHECK_STR(shows(xf_d, "A41"), "5");
        gus_strlcpy(copy, xf_c[0].copy, sizeof copy);
        CHECK_EQ(copy[0] == '\0', answer[k] == DOC_ASK_DROP);
        if (copy[0] != '\0') {
            CHECK_EQ(doc_open(&d, &ca_doctype, copy, DOC_READONLY, NULL), GE_OK);
            CHECK(strstr(shows(d, "B40"), "=A1:A3*2") != NULL);
            CHECK_STR(shows(d, "G50"), "77");
            doc_discard(d);
            os_remove(copy);
        }
        xf_answer = DOC_ASK_KEEP;
        xf_keep_copies = 0;
        xf_close();
    }
}

/* ================= away for long ================= */

/* Both do n changes; then his machine stops at one of the stages: 1: before the
 * line is there, 2: half of the others' has come, 3: in the middle of the merge, 4:
 * after it, before the server has any of his. */
static void away(const XfType *t, int n, int stage)
{
    XfClient *k = &xf_c[0];
    u32 from;
    u16 i, half;
    XfMail *q;

    open_two(t);
    xf_state = (u32)(stage + 1) * 7777;
    xf_break(0);
    while (n-- > 0 && !xf_bad) {
        xf->grant(k->d);
        xf->change(k->d, 0);
        xf->grant(xf_c[1].d);
        xf->change(xf_c[1].d, 1);
        xf_send(1);
        server();
        client(1);
    }
    /* Without that a shorter absence can be made up for on the line. */
    if (stage > 0)
        xf_crash(0, journal(0));
    xf_mend(0);
    server();
    for (half = 0, q = k->in; q != NULL; q = q->next)
        half++;
    half /= 2;
    if (stage == 2) {
        for (i = 0; i < half && !xf_bad; i++)
            xf_client_step(0);
        CHECK_EQ(spools(), 1);
        xf_crash(0, journal(0));
        CHECK_EQ(spools(), 0);
        xf_mend(0);
        server();
    }
    from = 0;
    while (k->in != NULL && !xf_bad && k->told[DOC_L_MERGED] == 0) {
        from = journal(0);
        xf_client_step(0);
        if (k->in == NULL)
            server();
    }
    if (stage > 0 || FAR > 100)
        CHECK_EQ(k->told[DOC_L_MERGED], 1);
    CHECK_EQ(spools(), 0);
    if (stage == 3)
        xf_crash(0, from + (journal(0) - from) / 2);
    if (stage == 4)
        xf_crash(0, journal(0));
    if (!xf_bad)
        xf_quiet();
    if (!xf_bad)
        xf_same();
    printf("  %s, stage %d: %ld of his are in, %ld are not\n", t->name, stage,
           (long)k->own, (long)k->missed);
    /* Of random work on one grid it can be that nothing goes together. */
    CHECK(k->own > 0 || t == types[2] || FAR < 100);
    CHECK(k->own + k->missed > 0);
    xf_close();
}

static void t_away(void)
{
    int t, stage;

    for (t = 0; t < 3; t++)
        for (stage = 0; stage < 5 && !xf_bad; stage++)
            away(types[t], FAR, stage);
}

/* ================= nothing is lost in silence ================= */

#define MARKS 1500

static struct {
    u8 who[MARKS];                      /* whose, + 1; 0: not any more */
    u16 n;
    u16 fell[XF_CLIENTS];
    u32 looked, missing;
} mk;
static int mk_type;
static XfType mk_xf;

static void mk_name(u16 i, char *to)
{
    gus_fmt(to, 8, "q%04u;", i);
}

static int mk_has(Doc *d, u16 i)
{
    char name[8], got[12];
    u8 run[64];
    u16 attr, k, n, j, hit = 0;
    u32 pos;
    RecSet *s;
    RecNo no;
    CaBook *b;
    FmRange all;
    FmCell at;
    CaCell c;
    u8 flags;

    mk_name(i, name);
    if (mk_type == 0) {
        const TxStore *t = ((const TxDoc *)doc_model(d))->text;

        n = (u16)strlen(name);
        for (pos = 0; pos < tx_len(t); pos += k) {
            k = tx_run(t, pos, run, sizeof run, &attr);
            for (j = 0; j < k; j++) {
                hit = (u16)(run[j] == (u8)name[hit] ? hit + 1
                                                    : run[j] == 'q');
                if (hit == n)
                    return 1;
            }
        }
        return 0;
    }
    if (mk_type == 1) {
        s = rec_of(d);
        for (no = rec_next(s, REC_NONE); no != REC_NONE; no = rec_next(s, no)) {
            rec_get(s, no, F_NAME, got, sizeof got);
            if (strcmp(got, name) == 0)
                return 1;
        }
        return 0;
    }
    b = (CaBook *)doc_model(d);
    ca_range_set(&all, 0, 0, 0, FM_ROWS - 1, FM_COLS - 1);
    memset(&at, 0, sizeof at);
    while (ca_st_next(&ca_sheet(b, 0)->st, &all, &at, CA_FILLED, &flags)) {
        (void)ca_st_read(&ca_sheet(b, 0)->st, at.row, at.col, &c);
        if (c.v.type == FMV_INT && c.v.u.i == 70000L + i)
            return 1;
        if (++at.col == 0)
            at.row++;
    }
    return 0;
}

/* Something that can be found again; now and then a change of the structure, which
 * is what does not go together with that of others. */
static void mk_change(Doc *d, int who)
{
    const TxStore *t;
    char name[12];
    u32 pos;
    FmCell at;
    CaCell cell;
    int rc = GE_OK;

    if (mk.n == MARKS)
        return;
    mk_name(mk.n, name);
    if (mk_type == 0) {
        t = ((const TxDoc *)doc_model(d))->text;
        pos = xf_rnd32(tx_len(t));
        while (pos > 0 && tx_char(t, pos - 1) != ';' &&
               tx_char(t, pos - 1) != '\n')
            pos--;
        if (xf_rnd(6) == 0)
            rc = doc_apply(d, op, tx_op_insert(op, sizeof op, pos,
                           (const u8 *)"\n", 1, 0), 0);
        if (rc == GE_OK)
            rc = doc_apply(d, op, tx_op_insert(op, sizeof op, pos,
                           (const u8 *)name, (u16)strlen(name), 0), 0);
    } else if (mk_type == 1) {
        if (xf_rnd(15) == 0 && rec_field_count(rec_of(d)) < 14) {
            gus_fmt(name, sizeof name, "f%u text:9 N", rec_field_count(rec_of(d)));
            rc = rec_field_add(d, name, 0);
            mk_name(mk.n, name);
        }
        (void)tr_add(d, name, "", 0, 0);
    } else {
        calc_use(d);
        ca_begin(&ed, d);
        if (xf_rnd(12) == 0)
            ca_shift(&ed, 0, xf_rnd(2), 0, xf_rnd(9), 1);
        rc = ca_end(&ed);
        at.sheet = 0;
        at.row = (u16)(mk.n % 400);
        at.col = (u8)(10 + 9 * who);
        while (ca_st_read(&ca_sheet(tc_b, 0)->st, at.row, at.col, &cell))
            at.row++;
        gus_fmt(name, sizeof name, "%ld", 70000L + mk.n);
        ca_begin(&ed, d);
        if (rc == GE_OK || rc == GE_RANGE)
            rc = ca_type(&ed, &at, name, NULL);
        if (ca_end(&ed) != GE_OK)
            rc = GE_IO;
    }
    if (rc != GE_OK)
        xf_fail("a mark", who, rc);
    mk.who[mk.n++] = (u8)(who + 1);
}

/* What the power has taken nobody is told of. */
static void mk_fallen(void)
{
    int c;
    u16 i;

    for (c = 0; c < xf_n; c++) {
        if (xf_c[c].fell == mk.fell[c])
            continue;
        mk.fell[c] = xf_c[c].fell;
        for (i = 0; i < mk.n; i++)
            if (mk.who[i] == c + 1 && !mk_has(xf_c[c].d, i))
                mk.who[i] = 0;
    }
}

static void mk_count(void)
{
    u32 missing[XF_CLIENTS], most;
    const XfClient *k;
    u16 i;
    int c;

    memset(missing, 0, sizeof missing);
    for (i = 0; i < mk.n; i++)
        if (mk.who[i] != 0) {
            mk.looked++;
            missing[mk.who[i] - 1] += !mk_has(xf_d, i);
        }
    for (c = 0; c < xf_n; c++) {
        mk.missing += missing[c];
        gt_checks++;
        /* What an earlier merge has made short counts as one step if it is lost later
         * (transform.md, 8.3): he is told then, but of too few. */
        k = &xf_c[c];
        most = k->missed + k->told[DOC_L_NOTE];
        if (most > 0 && mk_type == 0 && k->before >= 16)
            most += k->before;
        if (missing[c] > most && k->told[DOC_L_STALE] == 0) {
            printf("%ld are gone, told of %ld\n", (long)missing[c],
                   (long)xf_c[c].missed);
            xf_fail("something is gone without a word", c, 0);
        }
    }
}

static void marked(int t, u32 seed)
{
    int i;

    mk_type = t;
    mk_xf = *types[t];
    mk_xf.change = mk_change;
    mk_xf.others = no_others;
    xf = &mk_xf;
    xf_strict = 0;
    xf_no_undo = 1;
    xf_state = seed * 7919 + 1;
    xf_base = xf_next();
    mk.n = 0;
    memset(mk.fell, 0, sizeof mk.fell);
    if (!xf_open(3))
        return;
    for (i = 0; i < 300 && !xf_bad; i++) {
        if (xf_rnd(20) == 0) {
            xf_away_step();
            mk_fallen();
        }
        if (!xf_bad)
            xf_step();
    }
    if (!xf_bad)
        xf_quiet();
    if (!xf_bad)
        xf_same();
    if (!xf_bad)
        mk_count();
    if (xf_bad)
        printf("marks: %s, seed %ld\n", types[t]->name, (long)seed);
    xf_close();
    xf_no_undo = 0;
}

static void marks(int t, u32 n, u32 seed)
{
    mk.looked = mk.missing = 0;
    for (; n > 0 && !xf_bad; n--)
        marked(t, seed++);
    printf("  %s: %ld marks, %ld gone and told\n", types[t]->name,
           (long)mk.looked, (long)mk.missing);
    CHECK(mk.looked > 0);
}

static void t_marks(void)
{
    int t;

    for (t = 0; t < 3; t++)
        marks(t, MARKED, 1);
#ifdef GUS_HOST
    /* What was made short is refused in the merge that made it so. */
    marks(0, 1, 100019UL);
#endif
}

/* ================= the same on all machines ================= */

static const u32 sums[3] = {
    0xE3FA763FUL, 0x5048DFADUL, 0xE57DF5E2UL
};

static void t_sums(void)
{
    u32 seed, crc;
    int t;

    xf_away = 1;
    for (t = 0; t < 3; t++) {
        for (crc = 0, seed = 1; seed <= 8 && !xf_bad; seed++)
            crc = crc_num(crc, xf_run(types[t], seed, 3, 60));
        if (crc != sums[t])
            printf("%s: %08lx\n", types[t]->name, (unsigned long)crc);
        CHECK_EQ(crc, sums[t]);
        xf_report(types[t]->name);
    }
    xf_away = 0;
}

/* ================= a character that GUS has not ================= */

/* {u+0141} is typed as one insertion, and the editor deletes it as one: whatever
 * comes at the same time, it is there whole or not at all, and everybody has the
 * same. An operation that is not made by the editor can cut one: then what is left
 * is text like any other, the same everywhere. */
static void t_tag(void)
{
    static const char tag[] = "{u+0141}";

    open_two(&plain);
    put(0, 0, "ab");
    settle("ab");
    put(0, 1, tag);             /* two at one place */
    put(1, 1, "{u+017a}");
    xf_quiet();
    xf_same();
    CHECK(strcmp(text(-1), "a{u+0141}{u+017a}b") == 0 ||
          strcmp(text(-1), "a{u+017a}{u+0141}b") == 0);
    cut_out(0, 1, 16);
    settle("ab");
    put(0, 1, tag);
    settle("a{u+0141}b");
    cut_out(0, 1, 8);           /* one deletes it, one types on both sides */
    put(1, 1, "x");
    put(1, 10, "y");
    settle("axyb");
    cut_out(0, 1, 2);
    put(0, 1, tag);
    settle("a{u+0141}b");
    cut_out(0, 1, 8);           /* both delete it */
    cut_out(1, 1, 8);
    settle("ab");
    put(0, 1, tag);
    settle("a{u+0141}b");
    put(1, 4, "?");             /* by something else, inside */
    cut_out(0, 1, 8);
    settle("a?b");
    CHECK_EQ(xf_bad, 0);
    xf_close();
}

int main(int argc, char **argv)
{
    xf_type_unused();
    CHECK_EQ(mem_init(HEAP, HEAP / 2, 0), GE_OK);
    if (argc == 5 && strcmp(argv[1], "marks") == 0) {
        marks(atoi(argv[2]) % 3, (u32)atol(argv[3]), (u32)atol(argv[4]));
        mem_shutdown();
        return GT_END();
    }
    GT_RUN(t_flying);
    GT_RUN(t_tag);
    GT_RUN(t_idle);
    GT_RUN(t_not_attached);
    GT_RUN(t_unknown);
    GT_RUN(t_granted);
    GT_RUN(t_server);
    GT_RUN(t_cut);
    GT_RUN(t_escape);
    GT_RUN(t_void);
    GT_RUN(t_undone);
    GT_RUN(t_formula);
    GT_RUN(t_anew);
    GT_RUN(t_name);
    GT_RUN(t_together);
    GT_RUN(t_ask);
    GT_RUN(t_away);
    GT_RUN(t_marks);
    GT_RUN(t_sums);
    mem_shutdown();
    return GT_END();
}
