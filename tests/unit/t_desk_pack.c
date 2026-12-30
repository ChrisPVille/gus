/* t_desk_pack.c -- archives and DOS floppies in the file manager (DK-16). The
 * floppy is a directory here, and the mtools are two small scripts. */
#include "gus.h"
#include "gtest.h"
#include "gusedit.h"
#include "doc_int.h"
#include "t_desk.h"

static void begin(void)
{
    td_mem();
    td_cmd(CMD_DESK_FILES, NULL);
    td_cmd(CMD_FILES_GOTO, td_abs("work"));
}

/* 0 "..", then letters, plans, alpha.txt, beta.toy, gamma.c, zeta. */
static void pick(int n)
{
    td_cmd(CMD_EDIT_TOP, NULL);
    while (n-- > 0)
        td_cmd(CMD_EDIT_DOWN, NULL);
}

#define KEYS(steps, call) \
    do { SCRIPT(steps); call; CHECK_EQ(tk_left, 0); td_settle(); } while (0)

/* DOS has no such programs: it is said, and nothing else happens. */
static void test_dos(void)
{
    static const Step ok[] = { { SK_ENTER, NULL, 0 } };

    if (!os_names_83())
        return;
    begin();
    pick(3);
    KEYS(ok, tui_cmd(CMD_PACK_ARCHIVE, NULL));
    KEYS(ok, tui_cmd(CMD_PACK_FLOPPY, NULL));
    CHECK(!td_exists("work/alpha.txt.tar"));
    td_end();
}

static void keys(const char *t)
{
    for (; *t; t++)
        tk_key((u8)*t);
}

#ifdef GUS_UNIX
#include <stdlib.h>

static const char *name;        /* of the archive */
static int seen;

static void type_name(void)
{
    keys(name);
}

static void type_out(void)
{
    os_mkdir("out");
    keys("../out");
}

static void see_names(void)
{
    seen = sees("alpha.txt") && sees("letters/mum.txt") && !sees("gamma.c");
}

static void see_failure(void)
{
    seen = sees("The program ended with status");
}

/* Packs a file and a directory, reads the archive and takes them out. */
static void archive(const char *what)
{
    static const Step make[] = { { 0, 0, type_name }, { SK_ENTER, 0, 0 } };
    static const Step all[] = {
        { 0, 0, see_names }, { SK_ALT | 't', 0, 0 }, { 0, 0, type_out },
        { SK_ALT | 'a', 0, 0 }, { SK_ESC, 0, 0 }
    };
    /* The files are there: they stay, or are replaced. */
    static const Step keep[] = {
        { SK_ALT | 't', 0, 0 }, { 0, 0, type_out }, { SK_ALT | 'a', 0, 0 },
        { SK_ENTER, 0, 0 }, { SK_ESC, 0, 0 }
    };
    static const Step replace[] = {
        { SK_ALT | 't', 0, 0 }, { 0, 0, type_out }, { SK_ALT | 'r', 0, 0 },
        { SK_ALT | 'a', 0, 0 }, { SK_ESC, 0, 0 }
    };
    char path[60];

    name = what;
    begin();
    pick(1);
    td_cmd(CMD_FILES_TAG, NULL);
    pick(3);
    td_cmd(CMD_FILES_TAG, NULL);
    KEYS(make, tui_cmd(CMD_PACK_ARCHIVE, NULL));
    gus_fmt(path, sizeof path, "work/%s", name);
    CHECK(td_exists(path));
    CHECK(sees(name));
    KEYS(all, app_open(td_abs(path)));
    CHECK_EQ(seen, 1);
    CHECK(td_has("out/alpha.txt", "alpha text"));
    CHECK(td_has("out/letters/mum.txt", "Dear Mum"));
    CHECK(!td_exists("out/gamma.c"));
    td_write("out/alpha.txt", "mine");
    KEYS(keep, app_open(td_abs(path)));
    CHECK(td_has("out/alpha.txt", "mine"));
    KEYS(replace, app_open(td_abs(path)));
    CHECK(td_has("out/alpha.txt", "alpha text"));
    os_remove("out/alpha.txt");
    os_remove("out/letters/mum.txt");
    td_end();
}

static void test_tar(void)
{
    static const Step bad[] = { { 0, 0, see_failure }, { SK_ENTER, 0, 0 } };

    archive("it.tar");
    if (os_run("gzip -c work/zeta >/dev/null 2>&1", NULL, NULL) == 0)
        archive("it's.tgz");
    begin();
    td_write("work/no.tar", "This is no archive, as anybody can see.");
    KEYS(bad, app_open(td_abs("work/no.tar")));
    CHECK_EQ(seen, 1);
    os_remove("work/no.tar");
    td_end();
}

static void see_gzip(void)
{
    seen = sees("gzip has a cold");
}

/* What any of the programs says is in the message, not on the screen. */
static void test_says(void)
{
    static const Step made[] = {
        { 0, 0, type_name }, { SK_ENTER, 0, 0 }, { 0, 0, see_gzip },
        { SK_ENTER, 0, 0 }
    };
    static char path[GUS_PATH_MAX + 80];

    begin();
    os_mkdir("bin");
    td_write("bin/gzip", "#!/bin/sh\necho gzip has a cold >&2\nexit 1\n");
    CHECK_EQ(os_run("chmod +x bin/gzip", NULL, NULL), 0);
    gus_fmt(path, sizeof path, "PATH=%s:/bin:/usr/bin", td_abs("bin"));
    putenv(path);
    pick(3);
    name = "cold.tgz";
    KEYS(made, tui_cmd(CMD_PACK_ARCHIVE, NULL));
    CHECK_EQ(seen, 1);
    CHECK(!td_exists("work/cold.tgz"));
    os_remove("bin/gzip");
    td_end();
}

static void see_floppy(void)
{
    seen = sees("a:/READ.ME") && sees("a:/two words");
}

static void test_floppy(void)
{
    static const Step get[] = {
        { 0, 0, see_floppy }, { SK_ALT | 'c', 0, 0 }, { SK_ESC, 0, 0 }
    };
    static const Step put[] = { { SK_ALT | 'f', 0, 0 }, { SK_ESC, 0, 0 } };
    static const Step sorry[] = { { SK_ENTER, 0, 0 } };
    static char path[GUS_PATH_MAX + 80], floppy[GUS_PATH_MAX + 10];

    begin();
    gus_fmt(path, sizeof path, "PATH=/bin:/usr/bin");
    putenv(path);
    if (os_run("mdir -V >/dev/null 2>&1", NULL, NULL) == 127)
        KEYS(sorry, tui_cmd(CMD_PACK_FLOPPY, NULL));
    os_mkdir("bin");
    os_mkdir("floppy");
    td_write("floppy/READ.ME", "from the floppy");
    td_write("floppy/two words", "x");
    td_write("bin/mdir", "#!/bin/sh\ncd \"$FLOPPY\" && for f in *; do "
             "echo \"a:/$f\"; done\n");
    /* mcopy [-options] from... to */
    td_write("bin/mcopy", "#!/bin/sh\nshift\nfor f; do to=$f; done\n"
             "case $to in a:) to=$FLOPPY;; esac\n"
             "for f; do case $f in a:/*) cp \"$FLOPPY/${f#a:/}\" $to;; a:);; "
             ".);; *) cp \"$f\" \"$to\";; esac; done\n");
    CHECK_EQ(os_run("chmod +x bin/mdir bin/mcopy", NULL, NULL), 0);
    gus_fmt(floppy, sizeof floppy, "FLOPPY=%s", td_abs("floppy"));
    putenv(floppy);
    gus_fmt(path, sizeof path, "PATH=%s:/bin:/usr/bin", td_abs("bin"));
    putenv(path);
    pick(3);
    KEYS(get, tui_cmd(CMD_PACK_FLOPPY, NULL));
    CHECK_EQ(seen, 1);
    CHECK(td_has("work/READ.ME", "from the floppy"));
    pick(4);                            /* one of those that were there */
    KEYS(put, tui_cmd(CMD_PACK_FLOPPY, NULL));
    CHECK(td_has("floppy/alpha.txt", "alpha text") ||
          td_has("floppy/beta.toy", "beta"));
    td_end();
}
#endif

int main(int argc, char **argv)
{
    td_main(argc, argv);
    td_tree();
    GT_RUN(test_dos);
#ifdef GUS_UNIX
    GT_RUN(test_tar);
    GT_RUN(test_says);
    GT_RUN(test_floppy);
#endif
    (void)keys;
    (void)td_tty;
    tk_end();
    return GT_END();
}
