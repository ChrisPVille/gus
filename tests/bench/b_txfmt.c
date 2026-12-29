/* b_txfmt.c -- cost of loading, saving and searching documents. Files are
 * read and written through the emulated disk; writing and reading
 * without doing anything with the bytes is reported too, for the difference. Prints
 * microseconds and cycles at 8 MHz. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "gustext.h"
#include <stdio.h>
#include <string.h>

#define FILE_NAME "bench.gw"

static u8 iobuf[4096];
static u8 line[400];
static TxFind find;
static u16 io_size = 512;

static void report(const char *what, u32 t0, u16 times)
{
    u32 us = (os_ticks() - t0) * 1000 / times;

    printf("  %-40s %8lu us %9lu cycles\n", what, (unsigned long)us,
           (unsigned long)(us * 8));
}

/* Paragraphs of 400 characters (every fourth is short) with a bold word. */
static int build(TxDoc *d, u32 size)
{
    TxStore *t = d->text;
    u16 i, n, k;
    u32 pos;

    for (i = 0; i < sizeof line; i++)
        line[i] = (u8)(i % 7 == 6 ? ' ' : 'a' + i % 26);
    for (k = 0; (pos = tx_len(t) - 1) + sizeof line < size; k++) {
        n = (u16)(k % 4 == 3 ? 30 : 399);
        if (tx_insert(t, pos, line, n, 0) != GE_OK ||
            tx_insert(t, pos + n, (const u8 *)"\n", 1,
                      (u16)(n == 30 ? TXS_H2 : 0)) != GE_OK ||
            tx_set_attr(t, pos + 14, 6, TXA_BOLD, TXA_BOLD) != GE_OK)
            return 0;
    }
    return 1;
}

static int save(const TxDoc *d)
{
    OsFile f = os_open(FILE_NAME, OS_WR | OS_CREATE | OS_TRUNC);
    IoWr w;
    int rc;

    if (f < 0)
        return f;
    io_wr_file(&w, f, iobuf, io_size);
    rc = tx_gw_save(d, &w, 0);
    os_close(f);
    return rc;
}

static int load(TxDoc **d)
{
    OsFile f = os_open(FILE_NAME, OS_RD);
    IoRd r;
    int rc;

    io_rd_file(&r, f, iobuf, io_size);
    rc = tx_gw_load(d, &r);
    os_close(f);
    return rc;
}

/* Writes as many bytes as a document's file has. */
static void write_only(u32 size)
{
    OsFile f = os_open(FILE_NAME, OS_WR | OS_CREATE | OS_TRUNC);

    for (; size > io_size; size -= io_size)
        (void)os_write(f, iobuf, (u16)io_size);
    (void)os_write(f, iobuf, (u16)size);
    os_close(f);
}

static void read_only(void)
{
    OsFile f = os_open(FILE_NAME, OS_RD);

    while (os_read(f, iobuf, io_size) > 0)
        ;
    os_close(f);
}

static int files(void)
{
    TxDoc *d;
    u32 t0, sum;
    int i, ok;

    if (tx_doc_new(&d) != GE_OK || !build(d, 100000UL))
        return 0;
    sum = tx_checksum(d->text);
    for (ok = 1; ok && io_size <= sizeof iobuf; io_size *= 8) {
        printf("%lu characters, file buffer %u\n",
               (unsigned long)tx_len(d->text), (unsigned)io_size);
        t0 = os_ticks();
        for (i = 0; i < 4; i++)
            write_only(tx_len(d->text));
        report("only writing a file", t0, 4);
        t0 = os_ticks();
        for (i = 0; i < 4 && ok; i++)
            ok = save(d) == GE_OK;
        report("saving, with file output", t0, 4);
        t0 = os_ticks();
        for (i = 0; i < 4; i++)
            read_only();
        report("only reading the file", t0, 4);
        t0 = os_ticks();
        for (i = 0; i < 4 && ok; i++) {
            tx_doc_free(d);
            ok = load(&d) == GE_OK;
        }
        report("loading, with file input", t0, 4);
        ok = ok && tx_checksum(d->text) == sum;
    }
    tx_doc_free(d);
    os_remove(FILE_NAME);
    return ok;
}

static int search(const TxDoc *d, const char *what, const char *pat,
                  u16 flags, u32 at)
{
    u32 t0 = os_ticks();
    int rc;

    if (tx_find_init(&find, pat, flags) != GE_OK)
        return 0;
    tx_find_start(&find, flags & TXF_BACK ? tx_len(d->text) : 0);
    while ((rc = tx_find_next(&find, d->text, 8000)) == GE_BUSY)
        ;
    report(what, t0, 1);
    return rc == GE_OK && find.pos == at;
}

static int searches(void)
{
    TxDoc *d;
    u32 end;
    int ok;

    if (tx_doc_new(&d) != GE_OK || !build(d, 250000UL))
        return 0;
    end = tx_len(d->text) - 1;
    ok = tx_insert(d->text, end, (const u8 *)"#the end 42", 11, 0) == GE_OK &&
         tx_insert(d->text, 0, (const u8 *)"#start", 6, 0) == GE_OK;
    end += 6;
    printf("%lu characters, slices of 8000\n",
           (unsigned long)tx_len(d->text));
    ok = ok && search(d, "\"#the end\"", "#the end", 0, end) &&
         search(d, "\"the end\"", "the end", 0, end + 1) &&
         search(d, "\"The End\", any case", "The End", TXF_NOCASE, end + 1) &&
         search(d, "\"#start\", backwards", "#start", TXF_BACK, 0) &&
         search(d, "/en. \\d+/", "en. \\d+", TXF_REGEX, end + 5) &&
         search(d, "/\\d+/", "\\d+", TXF_REGEX, end + 9);
    tx_doc_free(d);
    return ok;
}

int main(int argc, char **argv)
{
    int ok;

    os_init(argc, argv);
    ok = mem_init(400000UL, 350000UL, 512) == GE_OK && files() && searches();
    printf("%s\n", ok ? "done" : "FAILED");
    mem_shutdown();
    return ok ? 0 : 1;
}
