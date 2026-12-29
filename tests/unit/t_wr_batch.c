/* t_wr_batch.c -- Write on the command line: conversions through
 * write_module.batch, and what is refused. */
#include "gus.h"
#include "gtest.h"
#include "t_wr.h"

static char name[] = "write";

/* Runs a command line without the module's name; words are separated by one
 * blank. */
static int batch(const char *line)
{
    static char buf[200];
    char *argv[16], *p = buf;
    int argc = 1;

    argv[0] = name;
    gus_strlcpy(buf, line, sizeof buf);
    while (*p) {
        argv[argc++] = p;
        while (*p && *p != ' ')
            p++;
        if (*p)
            *p++ = 0;
    }
    argv[argc] = NULL;
    return write_module.batch(argc, argv);
}

static const char sample[] =
    "%gus write 1\n%title Sample\n%footer |&p of &P, &d|\n"
    "@h1 Heading\n@p Some \\b{bold} text.\n@li One\n@li Two\n";

/* Prints a file directly with the libraries. */
static void direct(const char *path, const PrDriver *drv, const char *out)
{
    static u8 buf[512];
    TxDoc *tx;
    GssSheet *sheet;
    WrLayout l;
    IoWr w;
    OsFile f = os_open(out, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK_EQ(wr_read_file(&tx, path, WF_GW, 0), GE_OK);
    CHECK_EQ(gss_new(&sheet), GE_OK);
    io_wr_file(&w, f, buf, sizeof buf);
    CHECK_EQ(wr_layout_begin(&l, tx, sheet, "2026-01-02"), GE_OK);
    CHECK_EQ(pr_print(&l.src, &l.page, drv, &w, NULL, PR_JOB_TWO_PASS,
                      NULL), GE_OK);
    CHECK_EQ(io_flush(&w), GE_OK);
    wr_layout_end(&l);
    os_close(f);
    gss_free(sheet);
    tx_doc_free(tx);
}

static void test_export(void)
{
    wt_write("s.gw", sample);
    CHECK_EQ(batch("--export ps --date 2026-01-02 -o a.ps s.gw"), 0);
    direct("s.gw", &pr_drv_ps, "b.ps");
    CHECK(wt_same("a.ps", "b.ps"));
    CHECK_EQ(batch("--export pdf --date 2026-01-02 -o a.pdf s.gw"), 0);
    direct("s.gw", &pr_drv_pdf, "b.pdf");
    CHECK(wt_same("a.pdf", "b.pdf"));
    CHECK_EQ(batch("--export text --date 2026-01-02 -o a.prn s.gw"), 0);
    direct("s.gw", &pr_drv_text, "b.prn");
    CHECK(wt_same("a.prn", "b.prn"));
    CHECK_EQ(mem_used(), 0);
}

static void test_convert(void)
{
    char lock[GUS_PATH_MAX];

    /* The format of the output comes from its name if it is not given. */
    CHECK_EQ(batch("-o a.md s.gw"), 0);
    CHECK(gus_strstr(wt_read("a.md"), "# Heading", 0) != NULL);
    CHECK(gus_strstr(wt_read("a.md"), "**bold**", 0) != NULL);
    CHECK_EQ(batch("--export txt -o a.txt s.gw"), 0);
    CHECK(gus_strstr(wt_read("a.txt"), "Some bold text.", 0) != NULL);
    CHECK_EQ(batch("--export txt --width 20 -o w.txt s.gw"), 0);
    CHECK_EQ(batch("--import md --export gw -o m.gw a.md"), 0);
    CHECK(gus_strstr(wt_read("m.gw"), "@h1 Heading\n", 0) != NULL);
    CHECK(gus_strstr(wt_read("m.gw"), "\\b{bold}", 0) != NULL);
    /* No lock or journal stays behind. */
    CHECK_EQ(os_path_sidecar(lock, sizeof lock, "m.gw", 'l'), GE_OK);
    CHECK(!wt_exists(lock));
    CHECK_EQ(os_path_sidecar(lock, sizeof lock, "m.gw", 'j'), GE_OK);
    CHECK(!wt_exists(lock));
    /* Over an existing file. */
    CHECK_EQ(batch("--export gw -o m.gw a.txt"), 0);
    CHECK(gus_strstr(wt_read("m.gw"), "@p Heading\n", 0) != NULL);
    wt_write("lines.txt", "one\ntwo\n\nthree\n");
    CHECK_EQ(batch("-o l.gw lines.txt"), 0);
    CHECK(gus_strstr(wt_read("l.gw"), "@p one\n@p two\n", 0) != NULL);
    CHECK_EQ(batch("--reflow -o l.gw lines.txt"), 0);
    CHECK(gus_strstr(wt_read("l.gw"), "@p one two\n@p three\n", 0) != NULL);
    /* A sheet by its file; one that is not there. */
    wt_write("big.gss", "%gus style 1\n@p font=helv size=30\n");
    CHECK_EQ(batch("--export ps --style big.gss --date 2026-01-02 -o c.ps "
                   "s.gw"), 0);
    CHECK(wt_exists("c.ps") && !wt_same("c.ps", "a.ps"));
    CHECK_EQ(batch("--export ps --style no.gss -o d.ps s.gw"), 1);
    CHECK_EQ(mem_used(), 0);
}

static void test_refused(void)
{
    CHECK_EQ(batch("--export"), 1);
    CHECK_EQ(batch("--export doc s.gw"), 1);
    CHECK_EQ(batch("--import pdf --export txt s.gw"), 1);
    CHECK_EQ(batch("--frobnicate s.gw"), 1);
    CHECK_EQ(batch("--reflow s.gw"), 1);        /* no format */
    CHECK_EQ(batch("--export ps s.gw a.md"), 1);
    CHECK_EQ(batch("--width x --export txt s.gw"), 1);
    CHECK_EQ(batch("--print --export md s.gw"), 1);
    CHECK_EQ(batch("--export ps -o e.ps none.gw"), 1);
    CHECK(!wt_exists("e.ps"));
    CHECK_EQ(batch("--export ps -o nodir/e.ps s.gw"), 1);
    wt_write("bad.gw", "no document\n");
    CHECK_EQ(batch("--export ps -o e.ps bad.gw"), 1);
    CHECK(!wt_exists("e.ps"));
    CHECK_EQ(batch("--help"), 0);
    CHECK_EQ(mem_used(), 0);
}

static void test_print(void)
{
#ifdef GUS_UNIX
    static char env[] = "GUSLPR=cat > spooled.out";
    static char bad[] = "GUSLPR=exit 3";

    putenv(env);
#endif
    CHECK_EQ(batch("--print s.gw --date 2026-01-02 --printer spooled.out"),
             0);
    CHECK(wt_same("spooled.out", "a.ps"));
#ifdef GUS_UNIX
    putenv(bad);
    CHECK_EQ(batch("--print s.gw"), 1);
#endif
    app_reset();
    CHECK_EQ(mem_used(), 0);
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_export);
    GT_RUN(test_convert);
    GT_RUN(test_refused);
    GT_RUN(test_print);
    tk_end();
    return GT_END();
}
