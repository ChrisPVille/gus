/* t_notes_batch.c -- Notes on the command line: list, show, add, export. */
#include "gus.h"
#include "gtest.h"
#include "t_notes.h"

static char name[] = "notes";

/* Runs a command line without the module's name; words are separated by one
 * blank, '_' in them stands for one. */
static int batch(const char *line)
{
    static char buf[200];
    char *argv[16], *p = buf;
    int argc = 1;

    argv[0] = name;
    gus_strlcpy(buf, line, sizeof buf);
    while (*p) {
        argv[argc++] = p;
        for (; *p && *p != ' '; p++)
            if (*p == '_')
                *p = ' ';
        if (*p)
            *p++ = 0;
    }
    argv[argc] = NULL;
    return notes_module.batch(argc, argv);
}

static void test_batch(void)
{
#ifdef GUS_FULL
    const char *page;
#endif

    tn_clear();
    CHECK_EQ(batch("--add Milk_and_more --tags home"), 0);
    CHECK(tn_has("milkandm.gw", "@h1 Milk and more"));
    CHECK(tn_has("milkandm.gw", "%tags home"));
    CHECK_EQ(batch("--add text_of_it --title Second"), 0);
    CHECK(tn_has("second.gw", "text of it"));
    CHECK_EQ(batch("--list"), 0);
    CHECK_EQ(batch("--list milk"), 0);
    CHECK_EQ(batch("--cat second -o cat.txt"), 0);
    CHECK(strstr(tn_read("cat.txt"), "text of it") != NULL);
    CHECK_EQ(batch("--cat Second --format md -o cat.md"), 0);
    CHECK(strstr(tn_read("cat.md"), "# Second") != NULL);
    CHECK_EQ(batch("--export md -o all.md"), 0);
    CHECK(strstr(tn_read("all.md"), "# Second") != NULL);
    CHECK(strstr(tn_read("all.md"), "# Milk and more") != NULL);
    /* A character that GUS has not: a name for the file, and itself in HTML. */
    CHECK_EQ(batch("--add {u+0142}{u+1f600} --title {u+0141}\363d{u+017a}"), 0);
    CHECK(tn_has("lodz.gw", "@h1"));
#ifdef GUS_FULL
    CHECK_EQ(batch("--publish pub"), 0);
    page = tn_read(os_names_83() ? "pub/lodz.htm" : "pub/lodz.html");
    CHECK(strstr(page, "<h1>&#321;&#243;d&#378;</h1>") != NULL);
    CHECK(strstr(page, "&#322;&#128512;") != NULL);
    CHECK(strstr(page, "<title>&#321;&#243;d&#378;</title>") != NULL);
#endif
    CHECK_EQ(batch("--book work --add Job"), 0);
    CHECK_EQ(batch("--book work --cat Job -o cat.txt"), 0);
    CHECK_EQ(batch("--help"), 0);
}

static void test_errors(void)
{
    CHECK_EQ(batch(""), 1);
    CHECK_EQ(batch("--cat"), 1);
    CHECK_EQ(batch("--cat Nothing"), 1);
    CHECK_EQ(batch("--cat Second --format pdf"), 1);
    CHECK_EQ(batch("--frob"), 1);
    CHECK_EQ(batch("--list --book"), 1);
    CHECK_EQ(batch("--book ../x --list"), 1);
    CHECK_EQ(batch("--book none --list"), 1);
    CHECK_EQ(batch("--add a b"), 1);
    CHECK_EQ(batch("--export md -o nodir/x.md"), 1);
}

int main(int argc, char **argv)
{
    tn_main(argc, argv);
    CHECK_EQ(app_module_use(&notes_module), GE_OK);
    GT_RUN(test_batch);
    GT_RUN(test_errors);
    app_reset();
    tk_end();
    return GT_END();
}
