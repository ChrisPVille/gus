/* t_xfsrv.c -- a server that goes on from its journal (src/doc/docserv.c,
 * doc_srv_resume), by hand. Random sessions are in t_xfgo.c. */
#include "gustext.h"
#include "gusedit.h"
#include "t_xf.h"
#ifndef GUS_DOS
#include "docserv.c"                  /* looks into it; on DOS t_xf.h has it */
#endif
#include "t_xftext.h"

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
    TRY(3, first);
    TRY(2, first);
    TRY(1, first + 1);
    TRY(1, first - 1);
    TRY(0, 0);
    TRY(2, end + 100);
    CHECK(xf_s == was && doc_journal_end(xf_d) == end);
    /* Where the next one begins is a place, too, also if there is none. */
    CHECK_EQ(doc_srv_resume(&xf_s, xf_d, &xf_sv_host, NULL, 0, first, slots, 3),
             GE_OK);
    CHECK_EQ(doc_srv_rev(xf_s), 2);
    CHECK_EQ(doc_srv_oldest(xf_s), 0);
    doc_srv_close(xf_s);
    /* But not if the file lacks something: then there was one. */
    TRY(2, end);
    CHECK_EQ(doc_save(xf_d), GE_OK);
    end = doc_journal_end(xf_d);
    CHECK_EQ(doc_srv_resume(&xf_s, xf_d, &xf_sv_host, NULL, 2, end, slots, 3),
             GE_OK);
    CHECK_EQ(doc_srv_rev(xf_s), 2);
    CHECK_EQ(doc_srv_oldest(xf_s), 2);
    CHECK_EQ(doc_srv_seq(xf_s, 1), slots[1].seq);
    doc_srv_close(xf_s);
    xf_s = NULL;
#undef TRY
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

/* Memory is missing when a step of a save puts back what came since: what the clients
 * were told of is not taken back, and another start has it all. */
static DocType poor;
static int fails_after;                 /* so many go well yet; 0: all do */

static int poor_apply(void *m, const u8 *p, u16 n)
{
    if (fails_after == 1)
        return GE_NOMEM;
    fails_after -= fails_after > 1;
    return ed_doctype_write.apply(m, p, n);
}

static void t_lost(void)
{
    static XfType type;
    DocMsg m;
    u32 base, end;
    int i;

    poor = ed_doctype_write;
    poor.apply = poor_apply;
    type = plain;
    type.type = &poor;
    for (i = 0; i < 2; i++) {
        xf = &type;
        xf_strict = 1;
        CHECK(xf_open(2));
        base = doc_srv_off(xf_s, 0);
        one(0, "a");
        CHECK_EQ(doc_save_begin(xf_d), GE_OK);
        one(1, "b");
        end = doc_journal_end(xf_d);
        fails_after = 2;                /* "b" goes, and does not come back */
        if (i == 0)
            while (!doc_srv_lost(xf_s) && doc_idle(xf_d))
                ;
        else
            (void)doc_finish(xf_d);
        CHECK(doc_srv_lost(xf_s));
        CHECK_EQ(doc_journal_end(xf_d), end);
        fails_after = 0;
        memset(&m, 0, sizeof m);
        m.kind = DOC_M_OP;
        m.seq = 99;
        CHECK_EQ(doc_srv_msg(xf_s, 0, &m), GE_NOMEM);
        CHECK_EQ(doc_journal_end(xf_d), end);
        srv_ends();
        CHECK_EQ(srv_again(0, base), GE_OK);
        CHECK_EQ(doc_srv_rev(xf_s), 2);
        settle("ba");
        xf_close();
    }
}

/* A checksum that is worked out in steps, and a batch comes between two of them. */
static void t_sum(void)
{
    static char many[901];
    int i, steps = 0;

    memset(many, 'm', 900);
    xf = &plain;
    xf_strict = 1;
    CHECK(xf_open(2));
    for (i = 0; i < 4; i++)
        one(0, many);
    CHECK_EQ(doc_srv_check_some(xf_s), GE_BUSY);
    one(1, "z");
    while (doc_srv_check_some(xf_s) == GE_BUSY)
        steps++;
    CHECK(steps >= 2);                  /* from the beginning again */
    while (xf_c[0].in != NULL)
        xf_client_step(0);
    while (xf_c[1].in != NULL)
        xf_client_step(1);
    CHECK(!xf_bad);
    for (i = 0; i < 2; i++)
        CHECK_EQ(doc_link(xf_c[i].d)->state, DOC_S_SYNCED);
    xf_close();
}

#define HEAP 300000UL

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(HEAP, 120000UL, 0), GE_OK);
    GT_RUN(t_resume);
    GT_RUN(t_no_resume);
    GT_RUN(t_given_up);
    GT_RUN(t_half);
    GT_RUN(t_lost);
    GT_RUN(t_sum);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
