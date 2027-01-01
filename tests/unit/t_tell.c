/* t_tell.c -- the progress box of everything that reads or writes a whole file
 * (UX-029): the box is told how far it is, and Esc there stops the work and
 * leaves nothing half done. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "app_int.h"
#include "sh_int.h"
#include "ca_ui.h"
#include "cd_int.h"
#include "gusplan.h"
#include "sy_int.h"
#include "appman.h"
#include "ca_more.h"

extern const DocType pl_type;          /* pl_int.h has names of others */
int pl_import(Doc *d, OsFile f, int fmt, int ui, u16 *added, u16 *unknown);
int pl_format(const char *name);

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &write_module, &calc_module, &cards_module, &plan_module, &show_module,
    &sync_module, &last_module
};

/* A file of `head`, and n times `line`, in which # is a number. */
static void put(const char *path, const char *head, const char *line, int n,
                const char *tail)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    static u8 buf[1024];
    const char *s;
    IoWr w;
    int i;

    CHECK(f >= 0);
    io_wr_file(&w, f, buf, sizeof buf);
    io_puts(&w, head);
    for (i = 1; i <= n; i++)
        for (s = line; *s; s++)
            if (*s == '#')
                io_put_u32(&w, (u32)i);
            else
                io_putc(&w, *s);
    io_puts(&w, tail);
    CHECK_EQ(io_flush(&w), GE_OK);
    os_close(f);
}

static int there(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK;
}

/* A box that is on the screen, as after some time of the task. */
static void box(void)
{
    tui_update();                       /* the last one may still be there */
    tui_progress_begin("Test", "Test");
    while (!dt_sees("Esc cancels"))
        CHECK_EQ(tui_progress_update(0), GE_OK);
}

static void box_esc(void)
{
    box();
    tk_key(SK_ESC);
}

static void start(void)
{
    CHECK(tk_open_mem(80, 25));
    doc_progress_set(app_doc_progress);
}

static void stop(void)
{
    tk_drain();
    doc_progress_set(NULL);
    tui_win_close_all();
    tk_close();
    app_reset();
}

/* ---- the streams ---- */

static u32 told;
static u16 calls;
static int stop_at;

static int tell(u32 at)
{
    told = at;
    return ++calls == stop_at;
}

static void test_streams(void)
{
    static u8 buf[64];
    IoRd r;
    IoWr w;
    OsFile f = os_open("s.txt", OS_WR | OS_CREATE | OS_TRUNC);
    int i;

    calls = 0;
    stop_at = 0;
    io_wr_file(&w, f, buf, sizeof buf);
    w.tell = tell;
    for (i = 0; i < 640; i++)
        io_putc(&w, 'x');
    CHECK_EQ(io_flush(&w), GE_OK);
    CHECK(calls == 10 && told == 640);
    calls = 0;
    stop_at = 2;
    for (i = 0; i < 640; i++)
        io_putc(&w, 'x');
    CHECK_EQ(io_flush(&w), GE_CANCEL);
    CHECK_EQ(calls, 2);
    os_close(f);

    f = os_open("s.txt", OS_RD);
    io_rd_file(&r, f, buf, sizeof buf);
    r.tell = tell;
    calls = 0;
    stop_at = 4;
    for (i = 0; io_getc(&r) >= 0; i++)
        ;
    CHECK_EQ(i, 3 * 64);                /* not a byte of the fourth piece */
    CHECK_EQ(io_rd_err(&r), GE_CANCEL);
    CHECK_EQ(calls, 4);
    os_close(f);
}

/* The same for a stream of characters, which has a loop of its own. */
static void test_chars(void)
{
    static u8 buf[1024];
    IoRd r;
    OsFile f;
    int i;

    put("u.txt", "", "caf\303\251 #\n", 400, "");
    f = os_open("u.txt", OS_RD);
    io_rd_file(&r, f, buf, 64);
    r.tell = tell;
    io_rd_import(&r);
    calls = 0;
    stop_at = 4;
    for (i = 0; io_getc(&r) >= 0; i++)
        CHECK(told < 3 * 64);
    CHECK(i > 64 && i < 3 * 64);
    CHECK_EQ(io_rd_err(&r), GE_CANCEL);
    CHECK_EQ(calls, 4);

    /* At the beginning of a big buffer: it is not nearly over. */
    os_seek(f, 0, OS_SEEK_SET);
    io_rd_file(&r, f, buf, sizeof buf);
    io_rd_import(&r);
    CHECK_EQ(io_getc(&r), 'c');
    start();
    box();
    app_tell_begin("x", "y", 4000);
    os_sleep(300);
    CHECK_EQ(app_tell_step(&r, 16), GE_OK);
    CHECK(!dt_sees(" 99%"));
    app_tell_end();
    tui_progress_end();
    stop();
    os_close(f);
}

static void test_tell(void)
{
    start();
    CHECK_EQ(app_tell(5), GE_OK);       /* nobody began */
    box();
    app_tell_begin("x", "y", 50000UL);
    os_sleep(300);
    CHECK_EQ(app_tell(25500UL), GE_OK);
    CHECK(dt_sees(" 50%"));
    os_sleep(300);
    app_tell_from(25500UL);
    CHECK_EQ(app_tell(12750UL), GE_OK);
    CHECK(dt_sees(" 75%"));
    os_sleep(300);
    CHECK_EQ(app_tell(900000UL), GE_OK);    /* the guess was wrong */
    CHECK(dt_sees(" 99%"));
    tk_key(SK_ESC);
    CHECK_EQ(app_tell_only(1), GE_OK);
    CHECK_EQ(app_tell(1), GE_CANCEL);
    app_tell_end();
    CHECK_EQ(app_tell(1), GE_OK);
    tui_progress_end();
    stop();
}

/* ---- documents ---- */

static void test_open(void)
{
    static const char *const name[] = { "big.gw", "big.gc", "big.gs" };
    int i;

    put("big.gw", "%gus write 1\n", "@p This is paragraph number #.\n", 1200,
        "");
    put("big.gc", "%gus calc 1\n%sheet 0 One\n", "A#\t\"a text in row #\n", 800, "");
    put("big.gs", "%gus show 1\n", "@slide Slide #\n@p Some text on it\n", 800,
        "");
    for (i = 0; i < 3; i++) {
        start();
        box_esc();
        CHECK_EQ(app_open(name[i]), GE_CANCEL);
        tui_progress_end();
        CHECK(tui_win_first() == NULL);
        CHECK(tui_modal() == NULL);
        /* It is not locked, and all there the next time. */
        box();
        CHECK_EQ(app_open(name[i]), GE_OK);
        tui_progress_end();
        CHECK(tui_win_first() != NULL);
        stop();
    }
}

static void test_write(void)
{
    put("in.txt", "", "This is line number # of a long text.\n\n", 1000, "");
    start();
    box_esc();
    CHECK_EQ(app_module_use(&write_module), GE_OK);
    CHECK_EQ(wr_import("in.txt", 1), GE_CANCEL);
    tui_progress_end();
    CHECK(wr_wins == NULL);
    CHECK_EQ(wr_import("in.txt", 1), GE_OK);
    if (wr_wins != NULL) {
        box_esc();
        CHECK_EQ(wr_export(wr_wins, "out.md"), GE_CANCEL);
        tui_progress_end();
        CHECK(!there("out.md"));
        CHECK_EQ(wr_export(wr_wins, "out.md"), GE_OK);
        CHECK(there("out.md"));
    }
    stop();
}

static void test_show(void)
{
    put("in.md", "", "# Slide #\n\nText of it, and more text of it.\n\n", 700,
        "");
    start();
    CHECK_EQ(app_module_use(&write_module), GE_OK);
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    box_esc();
    CHECK_EQ(sh_import("in.md"), GE_CANCEL);
    tui_progress_end();
    CHECK(tui_win_first() == NULL);
    CHECK_EQ(sh_import("in.md"), GE_OK);
    if (wr_wins != NULL) {
        box_esc();
        CHECK_EQ(sh_export((ShWin *)(void *)wr_wins, "deck.md"), GE_CANCEL);
        tui_progress_end();
        CHECK(!there("deck.md"));
        CHECK_EQ(sh_export((ShWin *)(void *)wr_wins, "deck.md"), GE_OK);
        CHECK(there("deck.md"));
    }
    stop();
}

static void test_calc(void)
{
    put("in.csv", "", "#,some text,#.5,more text\n", 700, "");
    start();
    CHECK_EQ(app_module_use(&calc_module), GE_OK);
    box_esc();
    CHECK_EQ(ca_import("in.csv"), GE_CANCEL);
    tui_progress_end();
    CHECK(ca_wins == NULL);
    CHECK_EQ(ca_import("in.csv"), GE_OK);
    if (ca_wins != NULL) {
        tk_drain();
        box_esc();
        CHECK_EQ(ca_export(ca_wins, "out.csv"), GE_CANCEL);
        tui_progress_end();
        CHECK(!there("out.csv"));
        CHECK_EQ(ca_export(ca_wins, "out.csv"), GE_OK);
        CHECK(there("out.csv"));
    }
    stop();
}

/* Links read other workbooks: stopped between two, nothing is changed. */
static void test_links(void)
{
    CaEdit e;
    FmCell at;
    u16 made, got, missing;

    put("other.gc", "%gus calc 1\n%sheet 0 One\n", "A#\t#\n", 5, "");
    put("links.gc", "%gus calc 1\n%sheet 0 One\n", "B#\t#\n", 2, "");
    start();
    CHECK_EQ(app_open("links.gc"), GE_OK);
    if (ca_wins != NULL) {
        memset(&at, 0, sizeof at);
        ca_begin(&e, ca_wins->d->doc);
        CHECK_EQ(ca_link_sheets(&e, "=[other.gc]One!A2", &made), GE_OK);
        CHECK_EQ(ca_type(&e, &at, "=[other.gc]One!A2", NULL), GE_OK);
        CHECK_EQ(ca_end(&e), GE_OK);
        box_esc();
        ca_begin(&e, ca_wins->d->doc);
        (void)ca_link_refresh(&e, "", &got, &missing);
        CHECK_EQ(ca_end(&e), GE_CANCEL);
        CHECK_EQ(got, 0);
        tui_progress_end();
        ca_begin(&e, ca_wins->d->doc);
        CHECK_EQ(ca_link_refresh(&e, "", &got, &missing), GE_OK);
        CHECK_EQ(ca_end(&e), GE_OK);
        CHECK_EQ(got, 1);
        CHECK_EQ(doc_save(ca_wins->d->doc), GE_OK);
    }
    stop();
}

/* ---- the manual ---- */

static void test_manual(void)
{
    Manual *m = NULL;

    start();
    box_esc();
    CHECK_EQ(app_man_new(&m, 0), GE_CANCEL);
    tui_progress_end();
    CHECK(m == NULL);
    CHECK_EQ(app_man_new(&m, 0), GE_OK);
    app_man_free(m);
    stop();
}

/* ---- records ---- */

static int copy_out(RecView *v, const char *fmt)
{
    OsFile f = os_open("x.out", OS_WR | OS_CREATE | OS_TRUNC);
    int rc = cd_export(v, f, fmt, 0, 1);

    os_close(f);
    return rc;
}

static void test_cards(void)
{
    static const char vcard[] = "BEGIN:VCARD\nVERSION:3.0\nFN:Ann Number#\n"
        "N:Number#;Ann;;;\nEMAIL:ann#@example.org\nEND:VCARD\n";
    Doc *d = NULL;
    RecView *v = NULL;
    u16 added, unknown;
    OsFile f;

    put("in.vcf", "", vcard, 300, "");
    start();
    CHECK_EQ(doc_open(&d, &cd_type, "c.grf", DOC_CREATE, NULL), GE_OK);
    f = os_open("in.vcf", OS_RD);
    box_esc();
    CHECK_EQ(cd_import(d, f, CD_VCF, 1, &added, &unknown), GE_CANCEL);
    tui_progress_end();
    CHECK(added < 300);
    CHECK_EQ(rec_count(rec_of(d)), added);      /* whole ones, one undo step */
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(rec_count(rec_of(d)), 0);
    os_seek(f, 0, OS_SEEK_SET);
    CHECK_EQ(cd_import(d, f, CD_VCF, 1, &added, &unknown), GE_OK);
    CHECK_EQ(added, 300);
    os_close(f);
    CHECK_EQ(rec_view_new(&v, rec_of(d), NULL), GE_OK);
    rec_view_finish(v);
    box_esc();
    CHECK_EQ(copy_out(v, "csv"), GE_CANCEL);
    CHECK_EQ(copy_out(v, "vcf"), GE_CANCEL);
    tui_progress_end();
    CHECK_EQ(copy_out(v, "vcf"), GE_OK);
    rec_view_free(v);
    doc_discard(d);
    stop();
}

static void test_plan(void)
{
    Doc *d = NULL;
    u16 added, unknown;
    OsFile f;

    put("in.ics", "BEGIN:VCALENDAR\nVERSION:2.0\n",
        "BEGIN:VTODO\nUID:t#@x\nSUMMARY:Task number #\nEND:VTODO\n", 200,
        "END:VCALENDAR\n");
    start();
    CHECK_EQ(doc_open(&d, &pl_type, "p.grf", DOC_CREATE, NULL), GE_OK);
    f = os_open("in.ics", OS_RD);
    box_esc();
    CHECK_EQ(pl_import(d, f, pl_format("ics"), 1, &added, &unknown),
             GE_CANCEL);
    tui_progress_end();
    CHECK(added < 200);
    os_seek(f, 0, OS_SEEK_SET);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(pl_import(d, f, pl_format("ics"), 1, &added, &unknown), GE_OK);
    CHECK_EQ(added, 200);
    os_close(f);
    doc_discard(d);
    stop();
}

/* ---- packets ---- */

static void test_packet(void)
{
    static char said[1000];
    static const char *const doc[] = { "a.gw", "b.gw" };
    static const char text[] = "@p This is paragraph number #.\n";
    IoWr w;

    put("a.gw", "%gus write 1\n", text, 400, "");
    put("b.gw", "%gus write 1\n", text, 401, "");
    os_mkdir("to");
    start();
    io_wr_mem(&w, (u8 *)said, sizeof said);
    calls = 0;
    stop_at = 0;
    sy_tell = tell;
    CHECK_EQ(sync_export("p.gsp", "peer", doc, 2, 0, &w), GE_OK);
    CHECK(calls > 8);
    CHECK_EQ(os_remove("p.gsp"), GE_OK);
    calls = 0;
    stop_at = 5;
    CHECK_EQ(sync_export("p.gsp", "peer", doc, 2, 1, &w), GE_CANCEL);
    CHECK(!there("p.gsp") && !there("p-1.gsp"));
    sy_tell = NULL;
    CHECK_EQ(sync_export("p.gsp", "peer", doc, 2, 1, &w), GE_OK);
    /* Merging stops between two documents. */
    box_esc();
    app_tell_begin("x", "y", 1000);
    CHECK_EQ(sync_import("p.gsp", "to", &w), GE_CANCEL);
    app_tell_end();
    tui_progress_end();
    CHECK(!there("to/a.gw") && !there("to/b.gw"));
    CHECK_EQ(sync_import("p.gsp", "to", &w), GE_OK);
    CHECK(there("to/a.gw") && there("to/b.gw"));
    stop();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_streams);
    GT_RUN(test_chars);
    GT_RUN(test_tell);
    GT_RUN(test_open);
    GT_RUN(test_write);
    GT_RUN(test_show);
    GT_RUN(test_calc);
    GT_RUN(test_links);
    GT_RUN(test_manual);
    GT_RUN(test_cards);
    GT_RUN(test_plan);
    GT_RUN(test_packet);
    tk_end();
    return GT_END();
}
