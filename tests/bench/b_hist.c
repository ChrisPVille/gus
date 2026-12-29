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

static u32 since;

static void start(void)
{
    since = os_ticks();
}

static void stop(const char *what)
{
    printf("  %-46s %10lu cycles\n", what,
           (unsigned long)((os_ticks() - since) * 8000UL));
    fflush(stdout);
}

static const char *style_get(void *model, int i)
{
    return tx_style_name((const TxDoc *)model, TXS_USER + i);
}

static int style_set(void *model, int i, const char *name)
{
    return tx_style_renumber((TxDoc *)model, TXS_USER + i, name);
}

static const DocNames names = { style_get, style_set };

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

    start();
    rc = doc_hist_open(&h, d);
    stop("list the versions");
    if (rc != GE_OK)
        return;
    start();
    for (i = 0; i < doc_hist_count(h); i++)
        (void)doc_hist_get(h, i, &ver);
    stop("read the rows of the list");
    printf("  %u versions\n", (unsigned)i);
    start();
    rc = doc_hist_load(h, 0, &v);
    stop("open the version last saved");
    doc_close(v);
    start();
    rc = doc_hist_load(h, 10, &v);
    stop("open the version 10 saves back");
    doc_hist_close(h);
    if (rc != GE_OK) {
        printf("  error %d\n", rc);
        return;
    }
    start();
    rc = doc_restore(d, v, morph);
    stop("restore it");
    start();
    (void)doc_undo(d);
    stop("undo that");
    start();
    rc = tx_diff(tx(v)->text, tx(d)->text, &hunks, &n);
    stop("find the differences");
    mem_pfree(hunks);
    start();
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
    doc_type_names("write", &names);
    doc_type_join("write", tx_op_join);
    (void)os_path_sidecar(side, sizeof side, "h.gw", 'j');
    os_remove("h.gw");
    os_remove(side);
    if (doc_open(&d, &ed_doctype_write, "h.gw", DOC_CREATE | DOC_NOJOURNAL,
                 NULL) != GE_OK || fill(d, 100000UL) != GE_OK)
        return 1;
    printf("A document of 100 KB:\n");
    (void)doc_save(d);
    (void)insert(d, 0, "x", 1);
    start();
    (void)doc_save(d);
    stop("save without a journal");
    doc_close(d);
    if (doc_open(&d, &ed_doctype_write, "h.gw", 0, NULL) != GE_OK)
        return 1;
    for (i = 0; i < 10; i++) {
        work(d, i);
        (void)doc_flush(d);
        start();
        if (i == 9)
            (void)doc_save_version(d, "the tenth one");
        else
            (void)doc_save(d);
        if (i > 7)
            stop(i == 9 ? "save a version with a comment" : "save");
    }
    printf("  the journal has %lu bytes\n", (unsigned long)size_of(side));
    go_back(d);
    (void)doc_save(d);
    doc_history_limit(d, size_of(side) - 1);
    start();
    doc_close(d);
    stop("close, making the journal smaller");
    printf("  the journal has %lu bytes\n", (unsigned long)size_of(side));
    if (doc_open(&d, &ed_doctype_write, "h.gw", 0, NULL) != GE_OK)
        return 1;
    go_back(d);
    doc_close(d);
    mem_shutdown();
    return 0;
}
