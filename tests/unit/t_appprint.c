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

/* ---- a source that is changed while the job waits ---- */

static int drawn;

static int c_draw(void *ctx, u16 arg, PrOut *o, PrLen x, PrLen y, PrLen w,
                  PrLen h)
{
    PrLen xy[6];
    char t[12];
    int rc;

    (void)ctx;
    drawn++;
    gus_fmt(t, sizeof t, "Drawing%u", (unsigned)arg);
    rc = o->drv->text(o, x, y + PR_PT(12), PR_HELV, PR_PT(10), (u8 *)t,
                      (u16)strlen(t));
    xy[0] = x;
    xy[1] = y;
    xy[2] = x + w;
    xy[3] = y;
    xy[4] = x;
    xy[5] = y + h;
    if (rc == GE_OK && o->drv->area != NULL)
        rc = o->drv->area(o, xy, 3, 40, PR_PT(1));
    return rc != GE_OK ? rc : o->drv->rule(o, x, y, x + w, y + h, PR_PT(1));
}

/* Every fifth paragraph is a drawing, every seventh a page break. */
static int m_para(void *ctx, PrPara *p)
{
    Copy *c = (Copy *)ctx;
    int rc = c_para(ctx, p);

    if (rc == GE_OK && c->at % 5 == 0) {
        p->kind = PR_PARA_DRAW;
        p->height = PR_PT(60);
        p->draw = c_draw;
        p->draw_ctx = c;
        p->draw_arg = c->at;
    } else if (rc == GE_OK && c->at % 7 == 0) {
        p->kind = PR_PARA_BREAK;
    } else if (rc == GE_OK) {
        p->outline = 1;
        p->space_after = PR_PT(c->at % 3);
    }
    return rc;
}

static int same_files(const char *a, const char *b)
{
    static u8 x[256], y[256];
    OsFile f = os_open(a, OS_RD), g = os_open(b, OS_RD);
    i16 n = 0, k = 0;
    u32 all = 0;

    if (f >= 0 && g >= 0)
        do {
            n = os_read(f, x, sizeof x);
            k = os_read(g, y, sizeof y);
            all += (u32)GUS_MAX(n, 0);
        } while (n > 0 && n == k && memcmp(x, y, (size_t)n) == 0);
    if (f >= 0)
        os_close(f);
    if (g >= 0)
        os_close(g);
    return n == 0 && k == 0 && all > 0;
}

/* The pages are those of the source as it was, whatever happens to it. */
static void one_copy(const PrDriver *drv, u16 paras)
{
    AppPrint p;

    begin();
    fill(&p, "live", "live.out", paras);
    p.src.next_para = m_para;
    p.drv = drv;
    p.flags = PR_JOB_TWO_PASS;
    CHECK_EQ(app_print_start(&p), GE_OK);
    tk_drain();
    fill(&p, "copy", "copy.out", paras);
    p.src.next_para = m_para;
    p.drv = drv;
    p.flags = PR_JOB_TWO_PASS;
    drawn = 0;
    CHECK_EQ(app_print_copy(&p), GE_OK);
    CHECK_EQ(released, made);           /* before a page is made */
    CHECK_EQ(drawn, paras / 5);
    CHECK_EQ(app_printing(), 1);
    tk_drain();
    CHECK_EQ(drawn, paras / 5);
    CHECK(noted(0, "Exported copy.out"));
    CHECK(same_files("live.out", "copy.out"));
    end();
    os_remove("live.out");
    os_remove("copy.out");
}

static void test_copy(void)
{
    AppPrint p;

    pr_compress = 0;
    one_copy(&pr_drv_text, 90);
    one_copy(&pr_drv_ps, 90);
    one_copy(&pr_drv_pcl, 30);
    /* More drawings than it takes: at once, and none is missing. */
    begin();
    fill(&p, "many", "many.txt", 300);
    p.src.next_para = m_para;
    CHECK_EQ(app_print_copy(&p), GE_OK);
    CHECK_EQ(app_printing(), 0);
    CHECK_EQ(released, made);
    CHECK(noted(0, "Exported many.txt"));
    CHECK(lines_of("many.txt") > 200);
    /* A source that fails. */
    fill(&p, "bad", "bad.txt", 20);
    ((Copy *)p.ctx)->fail_at = 10;
    CHECK_EQ(app_print_copy(&p), GE_IO);
    CHECK(noted(0, "Cannot print bad: "));
    CHECK_EQ(lines_of("bad.txt"), -1);
    end();
    os_remove("many.txt");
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
    CHECK(noted(0, "Exported three.txt"));
    CHECK(noted(1, "Exported two.txt"));
    CHECK(noted(2, "Exported one.txt"));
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
    CHECK(noted(0, "Exported some.txt"));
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
    CHECK(noted(2, "Cannot print bad.gw: "));
    CHECK(noted(1, "Cannot print dir.gw: "));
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
    CHECK(noted(0, "Cancelled"));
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
    CHECK(noted(0, "Exported s1.txt"));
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
    CHECK(noted(0, "Printed one.gw"));
    CHECK_EQ(lines_of("spooled.txt"), 120);
    f = os_open("queue.txt", OS_RD);
    CHECK_EQ(os_read(f, queue, sizeof queue), (i16)sizeof to - 1);
    CHECK(memcmp(queue, to, sizeof to - 1) == 0);
    os_close(f);
    putenv(bad);
    fill(&p, "two.gw", NULL, 3);
    CHECK_EQ(app_print_start(&p), GE_OK);
    tk_drain();
    CHECK(noted(0, "Cannot print two.gw: the spooler refused"));
    fill(&p, "two.gw", NULL, 3);
    p.printer = "laser two";                    /* which one (UX2-052) */
    CHECK_EQ(app_print_start(&p), GE_OK);
    tk_drain();
    CHECK(noted(0, "Cannot print two.gw on laser two: the spooler refused"));
    CHECK_EQ(released, 3);
    end();
}
#endif

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_queue);
    GT_RUN(test_range);
    GT_RUN(test_copy);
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
