/* t_xfgo.c -- the sessions of t_xffuzz.c with a server that ends again and again and
 * goes on from its journal (doc_srv_resume(), docs/phase3/server.md, 4.3 A1): nobody may
 * notice. What is given to it besides the journal is as old as what gusd keeps. */
#define main fuzz_main
int fuzz_main(int argc, char **argv);
#include "t_xffuzz.c"
#undef main
#ifndef GUS_DOS
#define buf its_buf                     /* t_xffuzz.c has one for all */
#include "docserv.c"                  /* looks into it; on DOS t_xf.h has it */
#undef buf
#endif

static DocSrvSlot noted[DOC_SRV_CLIENTS];
static char names[DOC_SRV_CLIENTS][32];
#define REVS 200
static u32 sum_at[REVS];                /* of the document at each revision; 0: not known */
static u32 noted_at;                    /* that is so old */
static long again, past_ones, files;

static void note(void)
{
    int i;

    noted_at = doc_srv_rev(xf_s);
    for (i = 0; i < DOC_SRV_CLIENTS; i++) {
        doc_srv_slot(xf_s, i, &noted[i]);
        if (noted[i].name != NULL) {
            (void)gus_strlcpy(names[i], noted[i].name, sizeof names[i]);
            noted[i].name = names[i];
        }
    }
}

typedef struct Mark {
    u32 want, rev, off;
} Mark;

static int mark(void *ctx, u32 rev, u32 off)
{
    Mark *p = (Mark *)ctx;

    if (rev <= p->want) {
        p->rev = rev;
        p->off = off;
    }
    return GE_OK;
}

static void known(void)
{
    const u32 rev = doc_srv_rev(xf_s);

    if (rev < REVS)
        sum_at[rev] = xf->type->checksum(doc_model(xf_d));
}

/* The file is the revision that doc_srv_filed() says. */
static void file_is(void)
{
    static u8 some[1024];
    char path[16];
    OsFile f, g;
    Doc *d;
    i16 n;
    u32 r;

    if (doc_srv_filed(xf_s, &r) != GE_OK || r >= REVS || sum_at[r] == 0)
        return;
    files++;
    /* As a first copy goes out: the file, and nothing of its journal. */
    gus_fmt(path, sizeof path, "copy.%s", xf->type->ext);
    f = os_open(doc_path(xf_d), OS_RD);
    g = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    while ((n = os_read(f, some, sizeof some)) > 0)
        (void)os_write(g, some, (u16)n);
    os_close(f);
    os_close(g);
    if (doc_open(&d, xf->type, path, DOC_NORECOVER, NULL) != GE_OK) {
        xf_fail("the file cannot be read", -1, 0);
        return;
    }
    if (xf->type->checksum(doc_model(d)) != sum_at[r])
        xf_fail("the file is not that", -1, (long)r);
    xf_forget(d);
}

static void restart(void)
{
    static Past was[DOC_SRV_BACK];
    static DocSrvSlot now[DOC_SRV_CLIENTS];
    DocSrvSlot s;
    DocOpenInfo info;
    Mark p;
    char path[16];
    u32 rev, end, seq[DOC_SRV_CLIENTS], sum = xf->type->checksum(doc_model(xf_d)),
        all = xf->whole(xf_d), oldest, r;
    int i, rc;

    for (i = 0; i < xf_n; i++)
        if (xf_c[i].up)
            xf_break(i);
    sum = xf->type->checksum(doc_model(xf_d));
    all = xf->whole(xf_d);
    rev = doc_srv_rev(xf_s);
    for (i = 0; i < DOC_SRV_CLIENTS; i++) {
        doc_srv_slot(xf_s, i, &now[i]);
        seq[i] = now[i].seq;
    }
    oldest = doc_srv_oldest(xf_s);
    memcpy(was, xf_s->past, sizeof was);
    p.want = noted_at == 0 ? 0 : xf_rnd((u16)(noted_at + 1));
    p.rev = p.off = 0;
    CHECK_EQ(doc_srv_places(xf_d, (u16)(1 + xf_rnd(9)), mark, &p), GE_OK);
    CHECK(p.off != 0);
    doc_srv_close(xf_s);
    doc_history_limit(xf_d, 0xFFFFFFFFUL);
    doc_close(xf_d);
    gus_fmt(path, sizeof path, "server.%s", xf->type->ext);
    rc = doc_open(&xf_d, xf->type, path, 0, &info);
    if (rc != GE_OK || info.journal_dropped) {
        xf_fail("cannot open it again", -1, rc);
        exit(1);
    }
    end = doc_journal_end(xf_d);
    rc = doc_srv_resume(&xf_s, xf_d, &xf_sv_host, NULL, p.rev, p.off, noted,
                        DOC_SRV_CLIENTS);
    if (rc != GE_OK) {
        xf_fail("cannot go on", -1, rc);
        exit(1);
    }
    again++;
    CHECK_EQ(doc_journal_end(xf_d), end);       /* there was nothing to do */
    if (doc_srv_rev(xf_s) != rev)
        xf_fail("another revision after a restart", -1, (long)doc_srv_rev(xf_s));
    if (xf->type->checksum(doc_model(xf_d)) != sum || xf->whole(xf_d) != all)
        xf_fail("another document after a restart", -1, 0);
    for (i = 0; i < DOC_SRV_CLIENTS; i++) {
        doc_srv_slot(xf_s, i, &s);
        if (noted[i].name != NULL && (s.seq != seq[i] || s.rev != now[i].rev))
            xf_fail("another batch", i, (long)s.seq);
    }
    for (r = GUS_MAX(doc_srv_oldest(xf_s), oldest) + 1; r <= rev; r++) {
        const Past *a = past_of(xf_s, r), *b = &was[r % DOC_SRV_BACK];

        past_ones++;
        if (a->off != b->off || a->seq != b->seq || a->from != b->from)
            xf_fail("another past", a->from, (long)r);
    }
    file_is();
    if (xf_rnd(2))
        doc_srv_limit(xf_s, (u16)(1 + xf_rnd(20)), xf_rnd(400));
}

static void sessions_again(int t)
{
    u32 seed;
    int i, k;

    xf = types[t];
    for (seed = 1; seed <= GUS_MIN(SESSIONS, 150) && !xf_bad; seed++) {
        xf_state = seed * 7919 + (u32)t;
        for (i = 0; i < 4; i++)
            (void)xf_next();
        xf_base = xf_next();
        if (!xf_open(3))
            break;
        memset(sum_at, 0, sizeof sum_at);
        known();
        note();
        for (i = 0; i < 60 && !xf_bad; i++) {
            xf_step();
            known();
            k = xf_rnd(60);
            if (k == 0 && !xf_bad) {
                if (doc_save(xf_d) != GE_OK)
                    xf_fail("cannot save", -1, 0);
                file_is();
            } else if (k == 1) {
                note();
            } else if (k < 5 && !xf_bad) {
                restart();
            }
        }
        if (!xf_bad)
            restart();
        if (!xf_bad)
            xf_quiet();
        if (!xf_bad)
            xf_same();
        if (xf_bad)
            printf("type %d, seed %ld\n", t, (long)seed);
        xf_close();
    }
    CHECK(!xf_bad);
}

static void t_text_again(void) { sessions_again(0); }
static void t_records_again(void) { sessions_again(1); }
static void t_cells_again(void) { sessions_again(2); }

int main(void)
{
    (void)tc_new;                       /* of the headers, not used here */
    (void)tc_close;
    (void)tc_type;
    (void)tc_src;
    (void)tc_val;
    (void)tc_copy;
    (void)fuzz_main;
    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(HEAP, HEAP / 2, 0), GE_OK);
    GT_RUN(t_text_again);
    GT_RUN(t_records_again);
    GT_RUN(t_cells_again);
    printf("%ld restarts, %ld batches and %ld files compared\n", again, past_ones,
           files);
    CHECK(again > 60);
    mem_shutdown();
    return GT_END();
}
