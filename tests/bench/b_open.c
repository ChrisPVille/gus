/* b_open.c -- where the time of opening, saving and recovering a document
 * goes, stage by stage, on the CMMC-68 (8 cycles per microsecond).
 *
 *     make build/cmmc/bench/b_open, then run it with tools/rig/simrun.py in
 *     a directory that can be written, with GUSLIB and a HOME of its own.
 *
 * The stages are the calls doc_open makes, made here one by one; the whole
 * is measured as well, so that what is missing shows. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "app_int.h"
#include "doc_int.h"
#include "wr_int.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &write_module, &last_module };

#define DOC "bench.gw"
#define BUF 32256U

static union {
    u32 align;
    u8 b[BUF];
} io;
static u8 line[400];

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    (void)n;
}

static ScrDriver drv;

static int no_key(ScrEvent *ev, u16 timeout_ms)
{
    (void)ev;
    (void)timeout_ms;
    return 0;
}

/* ---- measuring ---- */

static u32 since;

static void start(void)
{
    since = os_ticks();
}

static void stop(const char *what, u16 times)
{
    u32 us = (os_ticks() - since) * 1000 / times;

    printf("  %-44s %8lu us %9lu cycles\n", what, (unsigned long)us,
           (unsigned long)(us * 8));
    fflush(stdout);
}

static void must(int rc, const char *what)
{
    if (rc >= 0)
        return;
    printf("FAILED: %s: %d\n", what, rc);
    os_exit(1);
}

/* The document of b_txfmt.c: paragraphs of 400 characters, every fourth
 * short, with a bold word. */
static void make(u32 size)
{
    TxDoc *d;
    TxStore *t;
    IoWr w;
    OsFile f;
    u16 i, n, k;
    u32 pos;

    must(tx_doc_new(&d), "new");
    t = d->text;
    for (i = 0; i < sizeof line; i++)
        line[i] = (u8)(i % 7 == 6 ? ' ' : 'a' + i % 26);
    for (k = 0; (pos = tx_len(t) - 1) + sizeof line < size; k++) {
        n = (u16)(k % 4 == 3 ? 30 : 399);
        must(tx_insert(t, pos, line, n, 0), "insert");
        must(tx_insert(t, pos + n, (const u8 *)"\n", 1,
                       (u16)(n == 30 ? TXS_H2 : 0)), "insert");
        must(tx_set_attr(t, pos + 14, 6, TXA_BOLD, TXA_BOLD), "attr");
    }
    f = os_open(DOC, OS_WR | OS_CREATE | OS_TRUNC);
    must(f, "create");
    io_wr_file(&w, f, io.b, 8192);
    must(tx_gw_save(d, &w, 0), "save");
    os_close(f);
    tx_doc_free(d);
}

/* ---- the stages ---- */

static void read_file(u16 size, const char *what)
{
    OsFile f = os_open(DOC, OS_RD);

    start();
    while (os_read(f, io.b, size) > 0)
        ;
    stop(what, 1);
    os_close(f);
}

/* Writes n bytes as a program that does nothing else would. */
static void write_floor(u32 n, u16 size, const char *what)
{
    char name[64];
    OsFile f;

    start();
    f = os_open("floor", OS_WR | OS_CREATE | OS_TRUNC);
    must(f, "floor");
    for (; n > size; n -= size)
        (void)os_write(f, io.b, size);
    (void)os_write(f, io.b, (u16)n);
    stop(what, 1);
    start();
    os_sync(f);
    os_close(f);
    gus_fmt(name, sizeof name, "    its fsync and close");
    stop(name, 1);
    os_remove("floor");
}

/* Parses the file from memory-resident pages: read cost is subtracted by
 * the reader of the table. */
static void load(u16 size, int sum, const char *what)
{
    TxDoc *d;
    IoRd r;
    OsFile f = os_open(DOC, OS_RD);

    io_rd_file(&r, f, io.b, size);
    io_rd_sum(&r, sum);
    start();
    must(tx_gw_load(&d, &r), "load");
    stop(what, 1);
    os_close(f);
    start();
    tx_doc_free(d);
    stop("    freeing the text", 1);
}

/* Makes the file's bytes without writing them, then saves as doc_save does,
 * without a journal. */
static void save_stages(void)
{
    TxDoc *d;
    IoRd r;
    IoWr w;
    OsFile f = os_open(DOC, OS_RD);
    int i;

    io_rd_file(&r, f, io.b, 8192);
    must(tx_gw_load(&d, &r), "load");
    os_close(f);
    for (i = 0; i < 2; i++) {
        f = os_open("/dev/null", OS_WR);
        io_wr_file(&w, f, io.b, 8192);
        io_wr_sum(&w, i);
        start();
        must(tx_gw_save(d, &w, 0), "save");
        stop(i ? "    with the checksum" : "format only", 1);
        os_close(f);
    }
    start();
    f = os_open("t", OS_RDWR | OS_CREATE | OS_TRUNC);
    must(f, "create");
    stop("create the temporary file", 1);
    start();
    must(os_copy_mode(DOC, "t"), "mode");
    stop("copy the permissions", 1);
    io_wr_file(&w, f, io.b, 8192);
    start();
    must(tx_gw_save(d, &w, 0), "save");
    stop("format and write, 8 KB pieces", 1);
    start();
    must(os_sync(f), "sync");
    stop("fsync", 1);
    os_close(f);
    start();
    must(os_rename("t", DOC), "rename");
    stop("rename over the old file", 1);
    tx_doc_free(d);
}

static void small_stages(void)
{
    static Journal j;
    char jpath[GUS_PATH_MAX];
    LkGot got;
    OsStat st;
    OsFile f;
    MemH h;
    u8 b[JR_ID];

    start();
    must(os_stat(DOC, &st), "stat");
    stop("stat of the document", 1);
    start();
    must(os_path_sidecar(jpath, sizeof jpath, DOC, 'j'), "sidecar");
    start();
    must(lk_take(DOC, jpath, "write", &st, &got), "lock");
    stop("take the lock: create a journal", 1);
    start();
    lk_undo(DOC, jpath, &got);
    stop("release the lock and remove it", 1);
    f = os_open("plain", OS_WR | OS_CREATE | OS_EXCL);
    (void)os_write(f, line, 60);
    start();
    os_sync(f);
    stop("    fsync of a small new file", 1);
    os_close(f);
    os_remove("plain");
    must(os_path_sidecar(jpath, sizeof jpath, "other.gw", 'j'), "sidecar");
    memset(b, 0, sizeof b);
    start();
    must(jr_create(&j, jpath, "write", 0), "journal");
    stop("create a journal file", 1);
    start();
    must(jr_append(&j, JR_SNAPSHOT, 0, 0, 0, 1, b, JR_ID), "append");
    stop("    append an entry", 1);
    start();
    must(jr_sync(&j), "sync");
    stop("    write and fsync it", 1);
    jr_close(&j);
    os_remove(jpath);
    start();
    h = mem_alloc(UNDO_MIN * 4);
    stop("allocate the undo index", 1);
    mem_free(h);
}

static Doc *open_doc(const char *what, DocOpenInfo *info)
{
    Doc *d;

    start();
    must(doc_open(&d, &ed_doctype_write, DOC, 0, info), what);
    stop(what, 1);
    return d;
}

static void close_doc(Doc *d, const char *what)
{
    start();
    doc_close(d);
    stop(what, 1);
}

static void insert(Doc *d, u32 pos)
{
    u8 op[32];
    u16 n = tx_op_insert(op, sizeof op, pos, (const u8 *)"x", 1, 0);

    must(doc_apply(d, op, n, DOC_JOIN), "apply");
}

static void whole(void)
{
    Doc *d;
    int i;

    d = open_doc("doc_open, no journal yet", NULL);
    start();
    insert(d, 5);
    stop("    the first operation", 1);
    start();
    insert(d, 6);
    stop("    the second", 1);
    start();
    must(doc_undo(d), "undo");
    stop("    undo of both", 1);
    start();
    must(doc_save(d), "save");
    stop("doc_save", 1);
    close_doc(d, "doc_close");
    d = open_doc("doc_open, with its journal", NULL);
    /* The session calls it when nothing else is to do. */
    for (i = 0; i < 3; i++) {
        start();
        doc_tick(d, os_ticks() + (u32)i * 1000);
        stop("    a tick after it", 1);
    }
    close_doc(d, "doc_close");
}

static void recovery(void)
{
    DocOpenInfo info;
    Doc *d = open_doc("doc_open", NULL);
    u32 now = os_ticks();
    int i;

    start();
    for (i = 0; i < 1100; i++)
        insert(d, 5000);
    stop("1,100 operations, each", 1100);
    doc_tick(d, now);
    must(doc_flush(d), "flush");
    start();
    doc_tick(d, now + 6000);
    stop("recovery snapshot (one tick)", 1);
    for (i = 0; i < 100; i++)
        insert(d, 5000);
    must(doc_flush(d), "flush");
    doc_abandon(d);
    d = open_doc("doc_open, recovering with the snapshot", &info);
    printf("    %lu operations replayed\n", (unsigned long)info.recovered_ops);
    doc_abandon(d);
    os_remove(".bench.gw.gs");
    d = open_doc("doc_open, recovering without it", &info);
    printf("    %lu operations replayed\n", (unsigned long)info.recovered_ops);
    doc_discard(d);
}

static void in_write(void)
{
    WrDoc *d;
    int i;

    start();
    must(wr_doc_open(&d, DOC, 0, NULL), "wr_doc_open");
    stop("wr_doc_open: doc_open and the style sheet", 1);
    d->views = 0;
    wr_doc_release(d);
    app_recent_add("some.gw");
    start();
    app_recent_add(DOC);
    stop("app_recent_add", 1);
    app_recent_add("some.gw");
    for (i = 0; i < 2; i++) {
        start();
        must(app_open(DOC), "app_open");
        stop("app_open", 1);
        start();
        tui_update();
        stop("    painting it", 1);
        start();
        (void)tui_cmd(CMD_WINDOW_CLOSE, NULL);
        stop("    closing it", 1);
    }
}

static void all(u32 size)
{
    OsStat st;

    make(size);
    must(os_stat(DOC, &st), "stat");
    printf("A document of %lu bytes\n reading\n", (unsigned long)st.size);
    read_file(1024, "read only, 1 KB pieces");
    read_file(4096, "read only, 4 KB pieces");
    read_file(8192, "read only, 8 KB pieces");
    load(1024, 1, "read, checksum and parse, 1 KB buffer");
    load(1024, 0, "read and parse, 1 KB buffer");
    load(8192, 1, "read, checksum and parse, 8 KB buffer");
    load(8192, 0, "read and parse, 8 KB buffer");
    printf(" writing\n");
    write_floor(st.size, 4096, "write only, 4 KB pieces");
    write_floor(st.size, 8192, "write only, 8 KB pieces");
    write_floor(st.size, 16384, "write only, 16 KB pieces");
    write_floor(st.size, 32256, "write only, 31.5 KB pieces");
    save_stages();
    printf(" small stages\n");
    small_stages();
    printf(" the document service\n");
    whole();
    printf(" recovery\n");
    recovery();
    printf(" Write\n");
    in_write();
    os_remove(DOC);
    os_remove(".bench.gw.gj");
}

int main(int argc, char **argv)
{
    ScrCaps caps;

    os_init(argc, argv);
    must(mem_init(2500000UL, 1000000UL, 0), "memory");
    while (mem_warm())
        ;
    memset(&io, 1, sizeof io);
    scr_tty_caps("vt100", &caps);
    caps.baud = 19200;
    scr_tty_redirect(sink, NULL, &caps);
    drv = scr_drv_tty;
    drv.read = no_key;
    must(tui_init(&drv), "tui_init");
    app_apply_look();
    must(app_module_use(&write_module), "write");
    all(100000UL);
    all(250000UL);
    tui_shutdown();
    mem_shutdown();
    printf("done\n");
    return 0;
}
