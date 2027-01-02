/* t_xfapart.c -- a document is read in steps while the server goes on with others of the
 * same type (doc_srv_load(), doc_apart(), docs/phase3/server.md, 4.1): neither may
 * notice. The sessions are those of t_xffuzz.c. */
#define main fuzz_main
int fuzz_main(int argc, char **argv);
#include "t_xffuzz.c"
#undef main

static int turns, budget, refused, steps;
static int inside;

static void work(void)
{
    const int c = xf_rnd((u16)xf_n);

    if (doc_link(xf_c[c].d)->state != DOC_S_LOST) {
        xf->grant(xf_c[c].d);
        xf->change(xf_c[c].d, c);
        xf_send(c);
    }
    xf_server_step();
    xf_client_step(c);
}

/* A turn for the others: whatever a server does with documents that are open. */
static int turn_for_all(int what, u16 part)
{
    int k;

    (void)what;
    (void)part;
    if (inside || budget == 0 || xf_bad)
        return 0;
    budget--;
    inside = 1;
    if (doc_apart(1) != GE_OK) {
        refused++;
    } else {
        turns++;
        for (k = 0; k < 3 && !xf_bad; k++)
            work();
        if (turns % 3 == 0 && doc_save(xf_d) != GE_OK)
            xf_fail("cannot save", -1, 0);
        if (turns % 3 == 1) {
            /* A checksum in steps; a batch comes between two of them. */
            if (doc_srv_check_some(xf_s) == GE_BUSY)
                work();
            while (doc_srv_check_some(xf_s) == GE_BUSY)
                steps++;
        }
        if (turns % 3 == 2 && doc_save_begin(xf_d) == GE_OK)
            while (doc_idle(xf_d))
                ;
        if (doc_apart(0) != GE_OK)
            xf_fail("no way back", -1, 0);
    }
    inside = 0;
    return 0;
}

static u32 sum_of_doc(Doc *d)
{
    return xf->type->checksum(doc_model(d));
}

static void loads(int type)
{
    char path[16], side[16], from[GUS_PATH_MAX];
    const DocSrvFrom at = { 0, 0 };
    DocOpenInfo info;
    Doc *d;
    u32 sum, whole, seed;
    int i, n, rc;

    xf = types[type];
    for (seed = 1; seed <= 6 && !xf_bad; seed++) {
        xf_state = seed * 7919 + (u32)type;
        for (i = 0; i < 4; i++)
            (void)xf_next();
        xf_base = xf_next();
        if (!xf_open(3))
            break;
        /* A file, and a journal with more. */
        for (i = 0; i < 200 && !xf_bad; i++)
            xf_step();
        if (!xf_bad)
            xf_quiet();
        if (doc_save(xf_d) != GE_OK)
            xf_fail("cannot save", -1, 0);
        for (i = 0; i < 60 && !xf_bad; i++)
            work();
        gus_fmt(path, sizeof path, "slow.%s", xf->type->ext);
        (void)os_path_sidecar(side, sizeof side, path, 'j');
        if (jr_write(&xf_d->j) != GE_OK)
            xf_fail("cannot write the journal", -1, 0);
        if (os_names_83())
            (void)os_truncate(xf_d->j.f, xf_d->j.size);
        xf_copy(doc_path(xf_d), path, 0xFFFFFFFFUL);
        (void)os_path_sidecar(from, sizeof from, doc_path(xf_d), 'j');
        xf_copy(from, side, 0xFFFFFFFFUL);
        sum = sum_of_doc(xf_d);
        whole = xf->whole(xf_d);
        n = turns;
        budget = 400;
        doc_progress_set(turn_for_all);
        rc = doc_srv_load(&d, xf->type, path, &at, &info);
        doc_progress_set(NULL);
        doc_apart_end();
        if (rc != GE_OK) {
            xf_fail("cannot load", -1, rc);
        } else {
            CHECK(!info.journal_dropped && info.recovered_ops > 0);
            CHECK_EQ(sum_of_doc(d), sum);
            CHECK_EQ(xf->whole(d), whole);
            CHECK(xf->sound(d));
            doc_close(d);
        }
        CHECK(turns - n > 5);
        if (!xf_bad)
            xf_quiet();
        if (!xf_bad)
            xf_same();
        if (xf_bad)
            printf("type %d, seed %ld\n", type, (long)seed);
        xf_close();
        os_remove(path);
        os_remove(side);
    }
    CHECK(!xf_bad);
}

static void t_text_apart(void) { loads(0); }
static void t_records_apart(void) { loads(1); }
static void t_cells_apart(void) { loads(2); }

int main(void)
{
    (void)fuzz_main;
    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(HEAP, HEAP / 2, 0), GE_OK);
    GT_RUN(t_text_apart);
    GT_RUN(t_records_apart);
    GT_RUN(t_cells_apart);
    printf("%d turns, %d times there was no memory for one\n", turns, refused);
    CHECK_EQ(refused, 0);
    CHECK(steps > 20);
    mem_shutdown();
    return GT_END();
}
