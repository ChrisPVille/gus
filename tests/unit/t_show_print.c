/* t_show_print.c -- Show on paper and on the command line: slides, handouts,
 * notes pages, the text fitted to the slide, objects of other modules, and
 * what is refused. */
#include "gus.h"
#include "gtest.h"
#include "t_show.h"

static char name[] = "show";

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
    return show_module.batch(argc, argv);
}

/* How often a text is in a file. */
static int count(const char *path, const char *text)
{
    static char buf[1025];
    const u16 len = (u16)strlen(text);
    OsFile f = os_open(path, OS_RD);
    const char *p;
    int found = 0;
    u16 have = 0;
    i16 n;

    CHECK(f >= 0);
    while ((n = os_read(f, buf + have, (u16)(sizeof buf - 1 - have))) > 0) {
        have = (u16)(have + n);
        buf[have] = 0;
        for (p = buf; (p = gus_strstr(p, text, 0)) != NULL; p++)
            found++;
        /* What may be the beginning of one stays. */
        if (have >= len) {
            memmove(buf, buf + have - (len - 1), (u16)(len - 1));
            have = (u16)(len - 1);
        }
    }
    os_close(f);
    return found;
}

/* ---- the command line ---- */

static void test_forms(void)
{
    wt_write("p.gs", st_deck);
    CHECK_EQ(batch("--export ps -o a.ps p.gs"), 0);
    CHECK_EQ(count("a.ps", "%%Page: "), 6);
    CHECK_EQ(count("a.ps", "%%Orientation: Landscape"), 1);
    CHECK_EQ(count("a.ps", "(Sales are up)"), 1);
    CHECK_EQ(count("a.ps", "(3400)"), 1);
    CHECK_EQ(count("a.ps", "Mention"), 0);
    CHECK_EQ(batch("--export ps --pages handout4 --copies 2 -o h.ps p.gs"),
             0);
    CHECK_EQ(count("h.ps", "%%Page: "), 2);
    CHECK_EQ(count("h.ps", "(Sales are up)"), 1);
    CHECK_EQ(batch("--export ps --pages handout6 -o h.ps p.gs"), 0);
    CHECK_EQ(count("h.ps", "%%Page: "), 1);
    CHECK_EQ(batch("--export ps --pages handout2 -o h.ps p.gs"), 0);
    CHECK_EQ(count("h.ps", "%%Page: "), 3);
    CHECK_EQ(batch("--export ps --pages notes -o n.ps p.gs"), 0);
    CHECK_EQ(count("n.ps", "%%Page: "), 6);
    CHECK_EQ(count("n.ps", "(Mention the customer.)"), 1);
    CHECK_EQ(batch("--export pdf -o a.pdf p.gs"), 0);
    CHECK_EQ(count("a.pdf", "%%EOF"), 1);
    CHECK_EQ(batch("--export pcl --theme paper -o a.pcl p.gs"), 0);
    CHECK_EQ(batch("--export text --pages notes -o a.prn p.gs"), 0);
    CHECK_EQ(count("a.prn", "\f"), 5);
    CHECK_EQ(count("a.prn", "North     120    3400"), 1);
    CHECK_EQ(count("a.prn", "Mention the customer."), 1);
    CHECK_EQ(mem_used(), 0);
}

static void test_convert(void)
{
    char lock[GUS_PATH_MAX];

    CHECK_EQ(batch("--export md -o a.md p.gs"), 0);
    CHECK_EQ(count("a.md", "## Sales are up"), 1);
    CHECK_EQ(batch("--export txt -o a.txt p.gs"), 0);
    CHECK_EQ(count("a.txt", "valves, of all sizes"), 1);
    CHECK_EQ(batch("--export gs --theme board -o b.gs a.md"), 0);
    CHECK_EQ(count("b.gs", "%theme board"), 1);
    CHECK_EQ(count("b.gs", "@slide-quote What they say"), 1);
    CHECK_EQ(os_path_sidecar(lock, sizeof lock, "b.gs", 'l'), GE_OK);
    CHECK(!wt_exists(lock));
    CHECK_EQ(os_path_sidecar(lock, sizeof lock, "b.gs", 'j'), GE_OK);
    CHECK(!wt_exists(lock));
    wt_write("w.gw", "%gus write 1\n@h1 One\n@p two\n");
    CHECK_EQ(batch("--export gs -o w.gs w.gw"), 0);
    CHECK_EQ(count("w.gs", "@slide One"), 1);
    CHECK_EQ(mem_used(), 0);
}

static void test_refused(void)
{
    CHECK_EQ(batch("--frob"), 1);
    CHECK_EQ(batch("--export"), 1);
    CHECK_EQ(batch("--export gw p.gs"), 1);
    CHECK_EQ(batch("--export ps --pages poster p.gs"), 1);
    CHECK_EQ(batch("--export ps --theme pink p.gs"), 1);
    CHECK_EQ(batch("--export ps none.gs"), 1);
    CHECK_EQ(batch("--print -o x p.gs"), 1);
    CHECK_EQ(batch("a.gs b.gs"), 1);
    CHECK_EQ(batch("--export ps -o none/x.ps p.gs"), 1);
    CHECK_EQ(mem_used(), 0);
}

/* ---- fitting ---- */

static void add(char *buf, u16 size, const char *line, int times)
{
    while (times-- > 0)
        gus_strlcat(buf, line, size);
}

/* A slide with 40 items is one page still, all of them on it; notes go on
 * over as many pages as they need. */
static void test_fit(void)
{
    static char text[6000];

    gus_strlcpy(text, "%gus show 1\n@slide Many\n", sizeof text);
    add(text, sizeof text, "@li an item\n", 40);
    wt_write("m.gs", text);
    CHECK_EQ(batch("--export ps -o m.ps m.gs"), 0);
    CHECK_EQ(count("m.ps", "%%Page: "), 1);
    CHECK_EQ(count("m.ps", "(an item)"), 40);

    gus_strlcpy(text, "%gus show 1\n@slide A\n", sizeof text);
    add(text, sizeof text, "@note a note of the speaker\n", 60);
    add(text, sizeof text, "@slide B\n@note last\n", 1);
    wt_write("l.gs", text);
    CHECK_EQ(batch("--export ps --pages notes -o l.ps l.gs"), 0);
    CHECK_EQ(count("l.ps", "(a note of the speaker)"), 60);
    CHECK_EQ(count("l.ps", "%%Page: "), 4);
    CHECK_EQ(batch("--export text --pages notes -o l.prn l.gs"), 0);
    CHECK_EQ(count("l.prn", "a note of the speaker"), 60);
    CHECK_EQ(mem_used(), 0);
}

/* What finds no room even in the smallest size is left out, and counted:
 * slides 2 and 3 of these. */
static void test_lost(void)
{
    static char text[4000];
    static const char *const out[] = { "x.ps", "x.prn" };
    u16 first, i;

    gus_strlcpy(text, "%gus show 1\n@slide A\n@li fits\n@slide B\n",
                sizeof text);
    add(text, sizeof text, "@li an item\n", 150);
    gus_strlcat(text, "@slide C\n", sizeof text);
    add(text, sizeof text, "@li an item\n", 150);
    gus_strlcat(text, "@slide D\n@li fits\n", sizeof text);
    wt_write("x.gs", text);
    /* that is no failure */
    CHECK_EQ(batch("--export ps -o x.ps x.gs"), 0);
    CHECK_EQ(count("x.ps", "%%Page: "), 4);
    CHECK(count("x.ps", "(an item)") < 300);
    CHECK_EQ(count("x.ps", "(fits)"), 2);
    CHECK_EQ(sh_print_lost(&first), 0);         /* it has been told */
    st_open_mem();
    st_open("x.gs", NULL);
    for (i = 0; i < 2; i++) {
        CHECK_EQ(sh_export(st_win(), out[i]), GE_OK);
        CHECK_EQ(app_print_wait(), GE_OK);
        first = 0;
        CHECK_EQ(sh_print_lost(&first), 2);
        CHECK_EQ(first, 2);
    }
    /* The window says it. */
    CHECK_EQ(sh_export(st_win(), "x.ps"), GE_OK);
    wt_drain();
    CHECK_EQ(sh_print_lost(&first), 0);
    CHECK(tk_shows(24, "text was left out"));
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    wt_close();
}

/* ---- jobs of a window ---- */

static void test_job(void)
{
    static const Step no[] = { { 'n', 0, 0 } };

    st_open_mem();
    st_open("p.gs", NULL);
    CHECK_EQ(wt_cmd(CMD_FILE_EXPORT, "j.ps"), GE_OK);
    CHECK_EQ(app_printing(), 0);
    CHECK_EQ(batch("--export ps -o a.ps p.gs"), 0);
    CHECK(wt_same("a.ps", "j.ps"));
    /* It prints the deck as it was when the job began. */
    CHECK_EQ(sh_export(st_win(), "k.ps"), GE_OK);
    CHECK_EQ(app_printing(), 1);
    CHECK_EQ(wt_cmd(CMD_SHOW_DELETE, NULL), GE_OK);
    CHECK(wt_same("a.ps", "k.ps"));
    /* Leaving while a short job waits for its turn: it is finished, and the
     * only question is the one about the deck. */
    CHECK_EQ(sh_export(st_win(), "l.ps"), GE_OK);
    CHECK_EQ(app_printing(), 1);
    ASKING(no, tui_cmd(CMD_APP_QUIT, NULL));
    CHECK(tui_quitting());
    CHECK_EQ(app_printing(), 0);
    CHECK(wt_exists("l.ps"));
    wt_close();
}

/* ---- objects ---- */

static char got[40];
static PrLen got_h;

static int box_cells(const ShObject *ob, ShCanvas *c, int x, int y, int w,
                     int h)
{
    CHECK(w > 20 && h >= 3);
    gus_strlcpy(got, ob->args, sizeof got);
    sh_putn(c, x, y + h - 1, (const u8 *)"drawn", 5, SHL_BOLD);
    return GE_OK;
}

static int box_print(const ShObject *ob, PrOut *o, PrLen x, PrLen y, PrLen w,
                     PrLen h)
{
    if (strcmp(ob->args, "bad") == 0)
        return GE_IO;
    got_h = h;
    return o->drv->text(o, x + w / 2, y + h, PR_HELV, PR_PT(10),
                        (const u8 *)"printed", 7);
}

static const ShObjType box_type = { "box", box_cells, box_print, NULL, NULL };

static void test_object(void)
{
    static const Step no[] = { { 'n', 0, 0 } };

    CHECK_EQ(show_object_type(&box_type), GE_OK);
    CHECK_EQ(show_object_type(&box_type), GE_EXISTS);
    st_open_mem();
    st_open("o.gs", "%gus show 1\n@slide-chart A\n@object box a=1 b=2\n"
            "@slide-chart B\n@object chart file=x.gc\n"
            "@slide-chart C\n@object box bad\n");
    sh_view(st_win(), SV_SLIDE);
    wt_drain();
    CHECK(dt_sees("drawn"));
    CHECK_STR(got, "a=1 b=2");
    /* Without the module there is a frame with the text. */
    sh_go(st_win(), 1);
    wt_drain();
    CHECK(dt_sees("chart file=x.gc"));
    CHECK_EQ(batch("--export ps -o o.ps o.gs"), 0);
    CHECK_EQ(count("o.ps", "(printed)"), 1);
    CHECK_EQ(count("o.ps", "(chart file=x.gc)"), 1);
    CHECK_EQ(count("o.ps", "(box bad)"), 1);
    CHECK(got_h > PR_PT(200));
    /* The layout makes one. */
    sh_view(st_win(), SV_OUTLINE);
    st_at("C");
    CHECK_EQ(wt_cmd(CMD_EDIT_END, NULL), GE_OK);
    wt_type("\n");
    CHECK(gus_strstr(st_styles(), "slide-chart object object ", 0) != NULL);
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

int main(int argc, char **argv)
{
    st_main(argc, argv);
    GT_RUN(test_forms);
    GT_RUN(test_convert);
    GT_RUN(test_refused);
    GT_RUN(test_fit);
    GT_RUN(test_lost);
    GT_RUN(test_job);
    GT_RUN(test_object);
    tk_end();
    return GT_END();
}
