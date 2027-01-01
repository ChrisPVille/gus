/* t_app.c -- the session without a screen: settings, recent documents,
 * copying, trash, modules, the command line. */
#include "gus.h"
#include "gtest.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "app_int.h"
#include "tui_dlg.h"
#include <stdlib.h>

#ifdef GUS_UNIX
extern int putenv(char *);
#endif

static int inits, opens, batches;
static char opened[GUS_PATH_MAX];

static int toy_init(void)
{
    inits++;
    return GE_OK;
}

static int toy_open(const char *path)
{
    opens++;
    gus_strlcpy(opened, path != NULL ? path : "(new)", sizeof opened);
    return GE_OK;
}

static int toy_batch(int argc, char **argv)
{
    batches++;
    CHECK_STR(argv[0], "toy");
    return argc;
}

static const GusModule toy = {
    "toy", "Toy", "toy;txt;md", toy_init, toy_open, toy_batch, NULL
};
static const GusModule plain = {
    "plain", "Plain", "pl", NULL, toy_open, NULL, NULL
};
static const GusModule all = {
    "all", "All", "*", NULL, toy_open, NULL, NULL
};
static const GusModule none = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const GusModule *const gus_modules[] = { &toy, &plain, &all, &none };

/* ---- files ---- */

static void write_file(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, (u16)strlen(text)), (long)strlen(text));
    CHECK_EQ(os_close(f), GE_OK);
}

/* Contents without CR. */
static const char *read_file(const char *path)
{
    static char buf[4000];
    OsFile f = os_open(path, OS_RD);
    i16 n;
    int i, k = 0;

    if (f < 0)
        return "(none)";
    n = os_read(f, buf, sizeof buf - 1);
    os_close(f);
    for (i = 0; i < n; i++)
        if (buf[i] != '\r')
            buf[k++] = buf[i];
    buf[k] = 0;
    return buf;
}

static const char *config(const char *name)
{
    static char path[GUS_PATH_MAX];

    CHECK_EQ(app_config_path(path, sizeof path, name), GE_OK);
    return path;
}

static int exists(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK;
}

/* ---- settings ---- */

static void test_settings(void)
{
    char name[32];

    CHECK_STR(app_setting("theme", "auto"), "auto");
    CHECK_EQ(app_setting_num("autosave", 30), 30);
    CHECK_EQ(app_setting_set("theme", "mono"), GE_OK);
    CHECK_EQ(app_setting_set("autosave", "60"), GE_OK);
    CHECK_STR(app_setting("THEME", ""), "mono");
    CHECK_EQ(app_setting_num("autosave", 30), 60);
    CHECK_STR(read_file(config("gus.ini")), "theme=mono\nautosave=60\n");
    app_reset();
    CHECK_STR(app_setting("theme", ""), "mono");
    /* An empty value is as good as none. */
    CHECK_EQ(app_setting_set("theme", NULL), GE_OK);
    CHECK_STR(app_setting("theme", "auto"), "auto");
    CHECK_EQ(app_setting_set("bad key", "x"), GE_RANGE);
    /* On DOS that is the user's name everywhere: versions, locks. */
    CHECK_EQ(app_setting_set("user.name", "Ann Miller"), GE_OK);
    CHECK_EQ(os_user_name(name, sizeof name), GE_OK);
    CHECK(!os_names_83() || strcmp(name, "Ann Miller") == 0);
    CHECK_EQ(app_setting_set("user.name", ""), GE_OK);
    CHECK_EQ(os_user_name(name, sizeof name), GE_OK);
    CHECK(!os_names_83() || strcmp(name, "user") == 0);
    CHECK_EQ(app_setting_set("a=b", "x"), GE_RANGE);
    CHECK_EQ(app_setting_set("k", "two\nlines"), GE_RANGE);
    CHECK(!exists(config("gus.tmp")));
    app_reset();
}

static void test_settings_kept(void)
{
    write_file(config("gus.ini"), "# mine\n\nfuture.key = some thing \n"
               "theme=dark\nnot a setting\nlast=1");
    CHECK_STR(app_setting("future.key", ""), "some thing");
    CHECK_STR(app_setting("last", ""), "1");
    CHECK_EQ(app_setting_set("theme", "blue"), GE_OK);
    CHECK_EQ(app_setting_set("new", "2"), GE_OK);
    CHECK_STR(read_file(config("gus.ini")), "# mine\n\n"
              "future.key=some thing\ntheme=blue\nnot a setting\nlast=1\n"
              "new=2\n");
    app_reset();
}

static void test_settings_limits(void)
{
    static char text[3000];
    char line[160];
    int i;

    text[0] = 0;
    for (i = 0; i < 70; i++) {
        gus_fmt(line, sizeof line, "key%d=%d\n", i, i);
        gus_strlcat(text, line, sizeof text);
    }
    write_file(config("gus.ini"), text);
    CHECK_EQ(app_setting_num("key63", -1), 63);
    CHECK_EQ(app_setting_num("key64", -1), -1);
    CHECK_EQ(app_setting_set("more", "1"), GE_TOOBIG);
    CHECK_EQ(app_setting_set("key5", "x"), GE_OK);
    memset(line, 'v', 127);
    line[127] = 0;
    CHECK_EQ(app_setting_set("key0", line), GE_OK);
    app_reset();
    CHECK_STR(app_setting("key0", ""), line);
    line[127] = 'v';
    line[128] = 0;
    CHECK_EQ(app_setting_set("key0", line), GE_TOOBIG);
    /* A line that is far too long does no harm to the next. */
    memset(text, 'x', 1000);
    gus_strlcpy(text + 1000, "\nafter=1\n", 20);
    app_reset();
    write_file(config("gus.ini"), text);
    CHECK_EQ(app_setting_num("after", 0), 1);
    app_reset();
    os_remove(config("gus.ini"));
}

/* ---- recent documents ---- */

static void test_recent(void)
{
    char name[20], abs[GUS_PATH_MAX];
    int i;

    CHECK_EQ(app_recent_count(), 0);
    CHECK(app_recent(0) == NULL);
    for (i = 0; i < 18; i++) {
        gus_fmt(name, sizeof name, "f%d.txt", i);
        app_recent_add(name);
    }
    CHECK_EQ(app_recent_count(), APP_RECENT_MAX);
    CHECK_STR(os_path_base(app_recent(0)), "f17.txt");
    CHECK_STR(os_path_base(app_recent(15)), "f2.txt");
    CHECK(app_recent(16) == NULL);
    app_recent_add("f9.txt");           /* comes to the top, once */
    app_recent_add("f9.txt");
    CHECK_EQ(app_recent_count(), APP_RECENT_MAX);
    CHECK_STR(os_path_base(app_recent(0)), "f9.txt");
    CHECK_STR(os_path_base(app_recent(1)), "f17.txt");
    CHECK_STR(os_path_base(app_recent(15)), "f2.txt");
    app_reset();
    CHECK_EQ(app_recent_count(), APP_RECENT_MAX);
    os_path_abs(abs, sizeof abs, "f9.txt");
    CHECK_STR(app_recent(0), abs);
    /* Another session adds one before ours is written. */
    app_recent_add("mine1.txt");
    app_recent_add("mine2.txt");
    app_recent_add("mine1.txt");
    write_file(config("recent"), "/x/theirs.toy\n/x/older.toy\n");
    app_recent_flush();
    CHECK_EQ(app_recent_count(), 4);
    app_reset();
    CHECK_EQ(app_recent_count(), 4);
    CHECK_STR(os_path_base(app_recent(0)), "mine1.txt");
    CHECK_STR(os_path_base(app_recent(1)), "mine2.txt");
    CHECK_STR(app_recent(2), "/x/theirs.toy");
    CHECK_STR(app_recent(3), "/x/older.toy");
    app_reset();
    /* Added before the file was ever read: both are in the list. */
    app_recent_add("early.txt");
    CHECK_EQ(app_recent_count(), 5);
    CHECK_STR(os_path_base(app_recent(0)), "early.txt");
    CHECK_STR(os_path_base(app_recent(1)), "mine1.txt");
    app_reset();
    app_recent_add("late.txt");
    app_reset();                        /* writes it */
    CHECK_EQ(app_recent_count(), 6);
    CHECK_STR(os_path_base(app_recent(0)), "late.txt");
    CHECK_STR(os_path_base(app_recent(1)), "early.txt");
    app_reset();
}

/* ---- copying ---- */

static int calls;

static int count_calls(void *ctx, u16 permille)
{
    calls++;
    CHECK(permille <= 1000);
    return ctx != NULL && calls == 2 ? GE_CANCEL : GE_OK;
}

static void test_copy(void)
{
    static char big[3000];
    OsFile f;
    OsStat st;
    int i;

    memset(big, 'b', sizeof big);
    f = os_open("big.dat", OS_WR | OS_CREATE | OS_TRUNC);
    for (i = 0; i < 5; i++)
        os_write(f, big, sizeof big);
    os_close(f);
    CHECK_EQ(app_copy_file("big.dat", "copy.dat", count_calls, NULL), GE_OK);
    CHECK_EQ(calls, 4);
    CHECK_EQ(os_stat("copy.dat", &st), GE_OK);
    CHECK_EQ(st.size, 15000);
    /* Stopped: the old target is whole and nothing is left over. */
    write_file("copy.dat", "old");
    calls = 0;
    CHECK_EQ(app_copy_file("big.dat", "copy.dat", count_calls, &calls),
             GE_CANCEL);
    CHECK_STR(read_file("copy.dat"), "old");
    CHECK(!exists("guscopy.tmp"));
    CHECK_EQ(app_copy_file("nothere", "copy.dat", NULL, NULL), GE_NOTFOUND);
    CHECK_EQ(app_copy_file("copy.dat", "copy.dat", NULL, NULL), GE_OK);
    CHECK_STR(read_file("copy.dat"), "old");
}

/* ---- trash ---- */

static void test_trash(void)
{
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX], abs[GUS_PATH_MAX];
    const char *s;
    int i;

    CHECK_EQ(app_trash_dir(dir, sizeof dir), GE_OK);
    for (i = 0; i < 3; i++) {
        write_file("report.gw", i == 0 ? "a" : i == 1 ? "b" : "c");
        CHECK_EQ(app_trash("report.gw"), GE_OK);
        CHECK(!exists("report.gw"));
    }
    os_path_join(path, sizeof path, dir, "report.gw");
    CHECK_STR(read_file(path), "a");
    os_path_join(path, sizeof path, dir, "report~2.gw");
    CHECK_STR(read_file(path), "c");
    /* A file may not take the place of the index. */
    write_file("index", "x");
    CHECK_EQ(app_trash("index"), GE_OK);
    os_path_abs(abs, sizeof abs, "report.gw");
    os_path_join(path, sizeof path, dir, "index");
    s = read_file(path);
    CHECK(strncmp(s, "report.gw\t", 10) == 0);
    CHECK(strncmp(s + 10, abs, strlen(abs)) == 0);
    CHECK_EQ(s[10 + strlen(abs)], '\t');
    CHECK(strstr(s, "\nreport~2.gw\t") != NULL);
    CHECK(strstr(s, "\nindex~1\t") != NULL);
    /* Directories only if they are empty. */
    CHECK_EQ(os_mkdir("sub"), GE_OK);
    write_file("sub/x", "x");
    CHECK_EQ(app_trash("sub"), GE_EXISTS);
    os_remove("sub/x");
    CHECK_EQ(app_trash("sub"), GE_OK);
    CHECK(!exists("sub"));
    CHECK_EQ(app_trash("nothere"), GE_NOTFOUND);
}

/* ---- where a file dialog begins ---- */

static void test_start_dir(void)
{
    char data[GUS_PATH_MAX];

    char cwd[GUS_PATH_MAX], home[GUS_PATH_MAX];
#ifndef GUS_DOS
    static char var[GUS_PATH_MAX + 8], back[] = "HOME=.";

    CHECK_EQ(os_getcwd(cwd, sizeof cwd), GE_OK);
    gus_fmt(var, sizeof var, "HOME=%s", cwd);
    putenv(var);                        /* it is "." here */
#endif
    CHECK_EQ(os_getcwd(cwd, sizeof cwd), GE_OK);
    CHECK_EQ(os_dir_home(home, sizeof home), GE_OK);
    CHECK_EQ(os_mkdir("elsewher"), GE_OK);
    CHECK_EQ(os_chdir(home), GE_OK);
    app_reset();
    CHECK_STR(app_start_dir(), ".");    /* started with a file */
    app_no_file = 1;
    CHECK_EQ(os_chdir(cwd), GE_OK);
    CHECK_EQ(os_chdir("elsewher"), GE_OK);
    CHECK_STR(app_start_dir(), ".");    /* from a shell, in another directory */
    CHECK_EQ(app_setting_set("home.dir", "/my/letters"), GE_OK);
    CHECK_STR(app_start_dir(), "/my/letters");
    CHECK_EQ(app_setting_set("home.dir", ""), GE_OK);
#ifndef GUS_DOS
    CHECK_EQ(os_rmdir("../elsewher"), GE_OK);
    CHECK_EQ(os_dir_data(data, sizeof data), GE_OK);
    CHECK_STR(app_start_dir(), data);   /* the directory has gone */
    app_reset();
    app_no_file = 1;
#endif
    CHECK_EQ(os_chdir(home), GE_OK);
    CHECK_EQ(os_dir_data(data, sizeof data), GE_OK);
    CHECK_STR(app_start_dir(), data);
    CHECK_STR(app_start_dir(), data);
    app_reset();
    app_no_file = 1;
    CHECK_EQ(app_setting_set("home.dir", "/my/letters"), GE_OK);
    CHECK_STR(app_start_dir(), "/my/letters");
    tui_file_at("/used/last");          /* what a file dialog does */
    CHECK_STR(app_start_dir(), "/used/last");
    CHECK_EQ(app_setting_set("home.dir", ""), GE_OK);
    CHECK_STR(app_start_dir(), "/used/last");
    app_reset();
    CHECK_STR(app_start_dir(), ".");
    CHECK_EQ(os_chdir(cwd), GE_OK);
#ifndef GUS_DOS
    putenv(back);
#endif
}

/* ---- modules ---- */

static void test_modules(void)
{
    CHECK(app_module("TOY") == &toy);
    CHECK(app_module("to") == NULL);
    CHECK(app_module_for("/a/b.txt") == &toy);
    CHECK(app_module_for("B.MD") == &toy);
    CHECK(app_module_for("x.p") == &all);
    CHECK(app_module_for("x.pl") == &plain);
    CHECK(app_module_for("Makefile") == &all);
    CHECK(app_module_creates(&toy));
    CHECK(!app_module_creates(&all));
    write_file("a.txt", "x");
    CHECK_EQ(inits, 0);
    CHECK_EQ(app_open("a.txt"), GE_OK);
    CHECK_EQ(app_new("toy"), GE_OK);
    CHECK_EQ(inits, 1);
    CHECK_EQ(opens, 2);
    CHECK_STR(opened, "(new)");
    CHECK_STR(os_path_base(app_recent(0)), "a.txt");
    /* A file that has no module of its own, opened in this one on purpose: the
     * list remembers in which, here and in the next session. */
    write_file("README", "x");
    CHECK_EQ(app_open("README"), GE_OK);        /* only looked at */
    CHECK_STR(os_path_base(app_recent(0)), "a.txt");
    CHECK_EQ(app_open_in(&toy, "README"), GE_OK);
    CHECK_STR(os_path_base(app_recent(0)), "README");
    opened[0] = 0;
    opens = 0;
    CHECK_EQ(app_recent_open(0), GE_OK);
    CHECK_EQ(opens, 1);
    app_reset();
    CHECK(strstr(read_file(config("recent")), "README\t\ttoy") != NULL);
    opens = 0;
    CHECK_EQ(app_recent_count() > 1, 1);
    CHECK_STR(os_path_base(app_recent(0)), "README");
    CHECK_STR(app_recent_title(0), "");
    CHECK_EQ(app_recent_open(0), GE_OK);
    CHECK_EQ(opens, 1);
    CHECK_STR(os_path_base(opened), "README");
    CHECK_EQ(app_recent_open(99), GE_NOTFOUND);
    app_reset();
}

/* ---- the command line ---- */

static AppArgs parse(const char *a0, const char *a1, const char *a2)
{
    static char text[3][40];
    char *argv[4];
    int argc = a1 == NULL ? 1 : a2 == NULL ? 2 : 3;
    AppArgs a;

    gus_strlcpy(text[0], a0, sizeof text[0]);
    gus_strlcpy(text[1], a1 != NULL ? a1 : "", sizeof text[1]);
    gus_strlcpy(text[2], a2 != NULL ? a2 : "", sizeof text[2]);
    argv[0] = text[0];
    argv[1] = text[1];
    argv[2] = text[2];
    argv[argc] = NULL;
    app_parse(&a, argc, argv);
    return a;
}

static void test_parse(void)
{
    static const struct {
        const char *a0, *a1, *a2;
        int mode;
        const GusModule *mod;
        int first;
    } t[] = {
        { "gus", NULL, NULL, APP_RUN, NULL, 1 },
        { "/usr/bin/gus", "a.txt", "b.txt", APP_RUN, NULL, 1 },
        { "gus", "--help", NULL, APP_HELP, NULL, 1 },
        { "gus", "-h", NULL, APP_HELP, NULL, 1 },
        { "gus", "--version", NULL, APP_VERSION, NULL, 1 },
        { "gus", "--what", NULL, APP_BAD, NULL, 1 },
        { "gus", "a.txt", "--what", APP_BAD, NULL, 1 },
        { "gus", "toy", NULL, APP_RUN, &toy, 2 },
        { "gus", "toy", "a.txt", APP_RUN, &toy, 2 },
        { "gus", "toy", "--export", APP_BATCH, &toy, 2 },
        { "gus", "plain", "--export", APP_NOBATCH, &plain, 2 },
        { "/bin/gustoy", NULL, NULL, APP_RUN, &toy, 1 },
        { "/bin/gustoy", "a.txt", NULL, APP_RUN, &toy, 1 },
        { "/bin/gustoy", "--export", NULL, APP_BATCH, &toy, 1 },
        { "gustoy", "plain", NULL, APP_RUN, &toy, 1 },
        { "gusxyz", "a.txt", NULL, APP_RUN, NULL, 1 },
        { "GUS.EXE", "toy", NULL, APP_RUN, &toy, 2 }
    };
    AppArgs a;
    u16 i;

    for (i = 0; i < GUS_COUNT(t); i++) {
        a = parse(t[i].a0, t[i].a1, t[i].a2);
        CHECK_EQ(a.mode, t[i].mode);
        CHECK(a.mod == t[i].mod);
        CHECK_EQ(a.first, t[i].first);
    }
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char env[] = "HOME=.";

    putenv(env);
#endif
    CHECK_EQ(os_init(argc, argv), GE_OK);
    CHECK_EQ(mem_init(100000UL, 50000UL, 0), GE_OK);
    GT_RUN(test_settings);
    GT_RUN(test_settings_kept);
    GT_RUN(test_settings_limits);
    GT_RUN(test_recent);
    GT_RUN(test_copy);
    GT_RUN(test_trash);
    GT_RUN(test_start_dir);
    GT_RUN(test_modules);
    GT_RUN(test_parse);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    /* The whole way through app_main, which starts the heap itself. */
    {
        static char a0[] = "gus", a1[] = "toy", a2[] = "--x";
        char *av[4];

        av[0] = a0;
        av[1] = a1;
        av[2] = a2;
        av[3] = NULL;
        CHECK_EQ(app_main(3, av), 2);
        CHECK_EQ(batches, 1);
    }
    os_shutdown();
    return GT_END();
}
