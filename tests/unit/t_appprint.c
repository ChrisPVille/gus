/* t_appprint.c -- the print queue of the session (appprint.c). */
#include "gtest.h"
#include "tui_dt.h"
#include "guscore.h"
#include "app_int.h"
#include "appprint.h"
#include "desk_int.h"
#include "gusres.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &desk_module, &last_module };

/* ---- documents of n paragraphs ---- */

typedef struct Copy {
    u16 at, n;
    u16 fail_at;                /* paragraph with an error, 0: none */
    u8 told;                    /* its run is given */
} Copy;

static int released, made;

static int c_rewind(void *ctx)
{
    ((Copy *)ctx)->at = 0;
    return GE_OK;
}

static int c_para(void *ctx, PrPara *p)
{
    Copy *c = (Copy *)ctx;

    if (c->at >= c->n)
        return GE_EOF;
    if (++c->at == c->fail_at)
        return GE_IO;
    c->told = 0;
    p->kind = PR_PARA_TEXT;
    p->size = PR_PT(11);
    p->leading = PR_PT(13);
    return GE_OK;
}

static int c_run(void *ctx, PrRun *r)
{
    Copy *c = (Copy *)ctx;

    if (c->told)
        return GE_EOF;
    c->told = 1;
    r->text = (const u8 *)"A line of the document.";
    r->len = 23;
    r->flags = 0;
    return GE_OK;
}

static void c_free(void *ctx)
{
    released++;
    mem_pfree(ctx);
}

static PrPage page;

static void fill(AppPrint *p, const char *name, const char *path, u16 paras)
{
    Copy *c = (Copy *)mem_pcalloc(sizeof *c);

    CHECK(c != NULL);
    made++;
    c->n = paras;
    memset(p, 0, sizeof *p);
    p->name = name;
    p->path = path;
    p->drv = &pr_drv_text;
    p->src.ctx = p->ctx = c;
    p->src.rewind = c_rewind;
    p->src.next_para = c_para;
    p->src.next_run = c_run;
    p->page = &page;
    p->release = c_free;
}

static int add(const char *name, const char *path, u16 paras)
{
    AppPrint p;

    fill(&p, name, path, paras);
    return app_print_start(&p);
}

/* Lines with text in a file, -1 if there is none. */
static int lines_of(const char *path)
{
    static u8 buf[512];
    OsFile f = os_open(path, OS_RD);
    int k = 0;
    i16 n, i;

    if (f < 0)
        return -1;
    while ((n = os_read(f, buf, sizeof buf)) > 0)
        for (i = 0; i < n; i++)
            k += buf[i] == 'A';
    os_close(f);
    return k;
}

static void begin(void)
{
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    app_print_init();
    pr_page_default(&page, "a4");
    released = made = 0;
}

static void end(void)
{
    CHECK_EQ(app_printing(), 0);
    CHECK_EQ(released, made);
    tk_close();
    app_reset();
}

static int noted(int i, const char *text)
{
    return app_note(i) != NULL && strstr(app_note(i), text) != NULL;
}

/* ---- the tests ---- */

static void test_queue(void)
{
    begin();
    CHECK_EQ(add("one.gw", "one.txt", 120), GE_OK);
    CHECK_EQ(add("two.gw", "two.txt", 3), GE_OK);
    CHECK_EQ(add("three.gw", "three.txt", 5), GE_OK);
    CHECK_EQ(app_printing(), 3);
    CHECK_EQ(released, 0);
    tk_drain();
    CHECK_EQ(app_printing(), 0);
    CHECK_EQ(lines_of("one.txt"), 120);
    CHECK_EQ(lines_of("two.txt"), 3);
    CHECK_EQ(lines_of("three.txt"), 5);
    CHECK(noted(0, "Exported three.txt (pages: 1)"));
    CHECK(noted(1, "Exported two.txt"));
    CHECK(noted(2, "Exported one.txt (pages: 3)"));
    end();
}

static void test_range(void)
{
    AppPrint p;

    begin();
    fill(&p, "one.gw", "some.txt", 200);
    p.from = p.to = 2;
    CHECK_EQ(app_print_start(&p), GE_OK);
    tk_drain();
    CHECK(noted(0, "(pages: 1)"));
    CHECK(lines_of("some.txt") > 30 && lines_of("some.txt") < 70);
    end();
}

static void test_errors(void)
{
    AppPrint p;

    begin();
    fill(&p, "bad.gw", "bad.txt", 20);
    ((Copy *)p.ctx)->fail_at = 10;
    CHECK_EQ(app_print_start(&p), GE_OK);
    CHECK_EQ(add("dir.gw", "no/such/dir.txt", 3), GE_OK);
    CHECK_EQ(add("good.gw", "good.txt", 3), GE_OK);
    tk_drain();
    CHECK(noted(2, "Printing of bad.gw failed: "));
    CHECK(noted(1, "Printing of dir.gw failed: "));
    CHECK(noted(0, "Exported good.txt"));
    CHECK_EQ(lines_of("bad.txt"), -1);          /* no half file stays */
    CHECK_EQ(lines_of("good.txt"), 3);
    end();
}

static void test_cancel(void)
{
    begin();
    CHECK_EQ(add("one.gw", "c1.txt", 500), GE_OK);
    CHECK_EQ(add("two.gw", "c2.txt", 3), GE_OK);
    CHECK_EQ(tui_cmd(CMD_FILE_CANCELPRINT, NULL), GE_OK);
    CHECK_EQ(app_printing(), 1);
    CHECK_EQ(released, 1);
    CHECK(noted(0, "Printing of one.gw was cancelled"));
    CHECK_EQ(lines_of("c1.txt"), -1);
    tk_drain();
    CHECK_EQ(lines_of("c2.txt"), 3);
    CHECK_EQ(tui_cmd(CMD_FILE_CANCELPRINT, NULL), GE_UNSUPPORTED);
    end();
}

static void test_now(void)
{
    AppPrint p;

    begin();
    CHECK_EQ(add("later.gw", "later.txt", 3), GE_OK);
    fill(&p, "now.gw", "now.txt", 100);
    p.now = 1;
    CHECK_EQ(app_print_start(&p), GE_OK);
    CHECK_EQ(lines_of("now.txt"), 100);
    CHECK_EQ(app_printing(), 1);
    CHECK_EQ(app_print_wait(), GE_OK);
    CHECK_EQ(lines_of("later.txt"), 3);
    end();
}

/* A job with its own way of making pages, which ends when it is told to. */
static int slow_done;
static u32 slow_steps;

static int slow_begin(void *ctx, const PrDriver *drv, IoWr *w)
{
    CHECK(ctx != NULL && drv == &pr_drv_text);
    io_puts(w, "A page");
    return GE_OK;
}

static int slow_step(void *ctx, u16 units)
{
    (void)ctx;
    (void)units;
    slow_steps++;
    return slow_done ? GE_OK : GE_BUSY;
}

static u16 slow_pages(const void *ctx)
{
    (void)ctx;
    return 7;
}

static void add_slow(const char *path)
{
    AppPrint p;

    fill(&p, "slow.gw", path, 0);
    p.begin = slow_begin;
    p.step = slow_step;
    p.pages = slow_pages;
    slow_done = 0;
    slow_steps = 0;
    CHECK_EQ(app_print_start(&p), GE_OK);
}

static void finish(void)
{
    slow_done = 1;
}

static void test_quit(void)
{
    static const Step stay[] = { { SK_ESC, NULL, NULL } };
    static const Step leave[] = { { 'n', NULL, NULL } };
    static const Step wait[] = { { 0, NULL, finish }, { 'y', NULL, NULL } };

    begin();
    add_slow("s1.txt");
    SCRIPT(stay);
    CHECK_EQ(tui_cmd(CMD_APP_QUIT, NULL), GE_OK);
    CHECK(!tui_quitting());
    CHECK_EQ(app_printing(), 1);
    CHECK(slow_steps > 0);
    SCRIPT(wait);
    CHECK_EQ(tui_cmd(CMD_APP_QUIT, NULL), GE_OK);
    CHECK(tui_quitting());
    CHECK(noted(0, "Exported s1.txt (pages: 7)"));
    CHECK_EQ(lines_of("s1.txt"), 1);
    end();

    begin();
    add_slow("s2.txt");
    SCRIPT(leave);
    CHECK_EQ(tui_cmd(CMD_APP_QUIT, NULL), GE_OK);
    CHECK(tui_quitting());
    CHECK_EQ(lines_of("s2.txt"), -1);
    end();
}

#ifdef GUS_UNIX
extern int putenv(char *);

/* To the spooler: a command of the test that keeps what comes. */
static void test_spooler(void)
{
    static char lpr[] = "GUSLPR=cat > spooled.txt; echo \"to $1\" > queue.txt";
    static char bad[] = "GUSLPR=cat > /dev/null; exit 1";
    static const char to[] = "to laser two\n";
    char queue[40];
    AppPrint p;
    OsFile f;

    begin();
    putenv(lpr);
    fill(&p, "one.gw", NULL, 120);
    p.printer = "laser two";
    CHECK_EQ(app_print_start(&p), GE_OK);
    tk_drain();
    CHECK(noted(0, "Printed one.gw (pages: 3)"));
    CHECK_EQ(lines_of("spooled.txt"), 120);
    f = os_open("queue.txt", OS_RD);
    CHECK_EQ(os_read(f, queue, sizeof queue), (i16)sizeof to - 1);
    CHECK(memcmp(queue, to, sizeof to - 1) == 0);
    os_close(f);
    putenv(bad);
    fill(&p, "two.gw", NULL, 3);
    CHECK_EQ(app_print_start(&p), GE_OK);
    tk_drain();
    CHECK(app_note(0) != NULL && strstr(app_note(0), "two.gw failed") != NULL);
    CHECK_EQ(released, 2);
    end();
}
#endif

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_queue);
    GT_RUN(test_range);
    GT_RUN(test_errors);
    GT_RUN(test_cancel);
    GT_RUN(test_now);
    GT_RUN(test_quit);
#ifdef GUS_UNIX
    GT_RUN(test_spooler);
#endif
    tk_end();
    return GT_END();
}
