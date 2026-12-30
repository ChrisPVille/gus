/* b_hist.c -- cost of history on the CMMC-68 (8 cycles per microsecond): a
 * document of 100 KB, saved ten times with 200 typed characters and some
 * other changes between.
 *
 *     make build/cmmc/bench/b_hist, then run it with tools/rig/simrun.py in
 *     a directory that can be written.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusedit.h"
#include "doc_int.h"
#include <stdio.h>
#include <string.h>

/* A profiling emulator starts and stops at these two addresses: around what
 * has $BENCH_PROF in the name it is started with. */
volatile int prof_marks;
#ifdef __GNUC__
__attribute__((noinline))
#endif
void sim_on(void)
{
    prof_marks++;
}

#ifdef __GNUC__
__attribute__((noinline))
#endif
void sim_off(void)
{
    prof_marks += 2;
}

static int profiled;

static void profile(const char *what)
{
    const char *want = os_getenv("BENCH_PROF");

    profiled = want != NULL && strstr(what, want) != NULL;
    if (profiled)
        sim_on();
}

static void profile_end(void)
{
    if (profiled)
        sim_off();
    profiled = 0;
}

static u32 since;

static void start(const char *what)
{
    profile(what);
    since = os_ticks();
}

static void stop(const char *what)
{
    const u32 t = os_ticks() - since;

    profile_end();
    printf("  %-46s %10lu cycles\n", what,
           (unsigned long)(t * 8000UL));
    fflush(stdout);
}

static TxDoc *tx(Doc *d)
{
    return (TxDoc *)doc_model(d);
}

static int insert(Doc *d, u32 pos, const char *s, u16 n)
{
    static u8 op[300];

    return doc_apply(d, op, tx_op_insert(op, sizeof op, pos, (const u8 *)s,
                                         n, 0), 0);
}

static int fill(Doc *d, u32 size)
{
    static const char words[] =
        "The office suite keeps its documents in plain text files that any "
        "editor can read and that survive the program which wrote them. ";
    u32 pos = 0;
    int i, rc = GE_OK;

    for (i = 1; rc == GE_OK && pos < size; i++) {
        rc = insert(d, pos, words, sizeof words - 1);
        pos += sizeof words - 1;
        if (rc == GE_OK && i % 2 == 0) {
            /* No two paragraphs are the same. */
            char no[12];
            u16 n = (u16)gus_fmt(no, sizeof no, "No %d\n", i);

            rc = insert(d, pos, no, (u16)(n - 1));
            if (rc == GE_OK)
                rc = insert(d, pos + n - 1, "\n", 1);
            pos += n;
        }
    }
    return rc;
}

/* What a user does between two saves: types a line, takes a word out. */
static void work(Doc *d, int round)
{
    static const char line[] = "a line that was typed in this session ";
    static u8 op[20];
    u32 pos = tx_para_pos(tx(d)->text, 30U + 35U * (u16)round) + 10;
    u16 i;

    for (i = 0; i < 200; i++)
        (void)insert(d, pos + i, line + i % (sizeof line - 1), 1);
    (void)doc_apply(d, op, tx_op_delete(op, sizeof op, pos + 900, 12), 0);
}

/* The idle work of the document after the user has paused, until there is
 * none: number, longest and sum of the slices. keys: a character is typed
 * between the slices, 10 a second; what it waits for is the slice before it
 * and its own operation. */
static void in_idle(Doc *d, const char *what, int keys)
{
    u32 t0, t, began = os_ticks(), most = 0, all = 0, n = 0, over = 0;
    u32 key = 0, typed = 0, wait = 0;
    int more = 1, quiet = 0;

    /* 600 ms without work: nothing is left. */
    while (quiet < 60) {
        t0 = os_ticks();
        doc_tick(d, t0);
        more = doc_idle(d);
        t = os_ticks() - t0;
        if (t > 1) {
            n++;
            all += t;
            most = GUS_MAX(most, t);
            over += t > 20;
        }
        quiet = more || doc_saving(d) ? 0 : quiet + 1;
        if (keys && doc_saving(d) && os_ticks() - wait >= 100 &&
            typed < 200) {
            wait = t0 = os_ticks();
            (void)insert(d, 500 + typed++, "k", 1);
            t0 = os_ticks() - t0;
            key = GUS_MAX(key, t0 + t);
        }
        if (!more)
            os_sleep(10);
        if (os_ticks() - began > 120000UL)
            break;
    }
    printf("  %-38s %4lu slices, longest %8lu, %lu over 20 ms, all %9lu "
           "cycles, %lu ms\n", what, (unsigned long)n,
           (unsigned long)(most * 8000UL), (unsigned long)over,
           (unsigned long)(all * 8000UL),
           (unsigned long)(os_ticks() - began - 600));
    if (keys)
        printf("    %lu keys typed, the longest wait %lu cycles\n",
               (unsigned long)typed, (unsigned long)(key * 8000UL));
    fflush(stdout);
}

/* A save in two stages, and typing while the file is being written. */
static void staged(Doc *d)
{
    int i;

    for (i = 0; i < 2; i++) {
        work(d, i);
        (void)doc_flush(d);
        start("save in stages");
        (void)doc_save_begin(d);
        stop("save in stages: until \"Saved\" is shown");
        in_idle(d, i ? "the file, with typing" : "the file, no key pressed",
                i);
    }
    in_idle(d, "after the typing", 0);
    printf("  status %d, saving %d\n", doc_save_error(d), doc_saving(d));
}

static int emit(void *ctx, const u8 *op, u16 n)
{
    return n ? doc_apply((Doc *)ctx, op, n, DOC_JOIN) : GE_TOOBIG;
}

static int morph(Doc *live, Doc *old)
{
    return tx_morph(tx(live), tx(old), emit, live);
}

static u32 size_of(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK ? st.size : 0;
}

static void go_back(Doc *d)
{
    DocHist *h;
    DocVersion ver;
    Doc *v = NULL;
    TxHunk *hunks;
    u16 i, n;
    int rc;

    start("list the versions");
    rc = doc_hist_open(&h, d);
    stop("list the versions");
    if (rc != GE_OK)
        return;
    start("read the rows of the list");
    for (i = 0; i < doc_hist_count(h); i++)
        (void)doc_hist_get(h, i, &ver);
    stop("read the rows of the list");
    printf("  %u versions\n", (unsigned)i);
    start("open the version last saved");
    rc = doc_hist_load(h, 0, &v);
    stop("open the version last saved");
    doc_close(v);
    start("open the version 10 saves back");
    rc = doc_hist_load(h, 10, &v);
    stop("open the version 10 saves back");
    doc_hist_close(h);
    if (rc != GE_OK) {
        printf("  error %d\n", rc);
        return;
    }
    start("restore it");
    rc = doc_restore(d, v, morph);
    stop("restore it");
    start("undo that");
    (void)doc_undo(d);
    stop("undo that");
    start("find the differences");
    rc = tx_diff(tx(v)->text, tx(d)->text, &hunks, &n);
    stop("find the differences");
    mem_pfree(hunks);
    start("compare it with the document");
    rc = tx_diff_mark(tx(v), tx(d), &n);
    stop("compare it with the document");
    printf("  %u differences, status %d\n", (unsigned)n, rc);
    doc_close(v);
}

int main(int argc, char **argv)
{
    char side[GUS_PATH_MAX];
    Doc *d;
    int i;

    os_init(argc, argv);
    if (mem_init(2500000UL, 300000UL, 0) != GE_OK)
        return 1;
    while (mem_warm())
        ;
    (void)os_path_sidecar(side, sizeof side, "h.gw", 'j');
    os_remove("h.gw");
    os_remove(side);
    if (doc_open(&d, &ed_doctype_write, "h.gw", DOC_CREATE | DOC_NOJOURNAL,
                 NULL) != GE_OK || fill(d, 100000UL) != GE_OK)
        return 1;
    printf("A document of 100 KB:\n");
    (void)doc_save(d);
    (void)insert(d, 0, "x", 1);
    start("save without a journal");
    (void)doc_save(d);
    stop("save without a journal");
    doc_close(d);
    if (doc_open(&d, &ed_doctype_write, "h.gw", 0, NULL) != GE_OK)
        return 1;
    for (i = 0; i < 10; i++) {
        work(d, i);
        (void)doc_flush(d);
        start("save");
        if (i == 9)
            (void)doc_save_version(d, "the tenth one");
        else
            (void)doc_save(d);
        if (i > 7)
            stop(i == 9 ? "save a version with a comment" : "save");
    }
    printf("  the journal has %lu bytes\n", (unsigned long)size_of(side));
    go_back(d);
    staged(d);
    (void)doc_save(d);
    doc_close(d);
    if (doc_open(&d, &ed_doctype_write, "h.gw", 0, NULL) != GE_OK)
        return 1;
    doc_history_limit(d, size_of(side) - 1);
    in_idle(d, "making the journal smaller", 0);
    start("close");
    doc_close(d);
    stop("close");
    printf("  the journal has %lu bytes\n", (unsigned long)size_of(side));
    if (doc_open(&d, &ed_doctype_write, "h.gw", 0, NULL) != GE_OK)
        return 1;
    go_back(d);
    doc_close(d);
    mem_shutdown();
    return 0;
}
