/* t_desk.h -- for the tests of Desk: a module table, files to work on, the
 * session started on a test screen. Include after gtest.h. */
#ifndef T_DESK_H
#define T_DESK_H

#include "tui_dt.h"
#include "app_int.h"
#include "desk_int.h"

/* ---- a module with documents of its own ---- */

static int toy_opens;
static char toy_path[GUS_PATH_MAX];

static int toy_open(const char *path)
{
    toy_opens++;
    gus_strlcpy(toy_path, path != NULL ? path : "(new)", sizeof toy_path);
    return GE_OK;
}

static int toy_describe(const char *path, char *buf, u16 size)
{
    gus_fmt(buf, size, "Toy document %s", os_path_base(path));
    return GE_OK;
}

static const GusModule toy_module = {
    "toy", "Toy", "toy;gc", NULL, toy_open, NULL, toy_describe
};
static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &toy_module, &view_module,
#ifdef GUS_FULL
    &archive_module,
#endif
    &last_module
};

/* ---- files ---- */

static void td_write(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    os_write(f, text, (u16)strlen(text));
    os_close(f);
}

static int td_exists(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK;
}

static int td_has(const char *path, const char *text)
{
    char buf[80];
    OsFile f = os_open(path, OS_RD);
    i16 n;

    if (f < 0)
        return 0;
    n = os_read(f, buf, sizeof buf - 1);
    os_close(f);
    buf[GUS_MAX(n, 0)] = 0;
    return strcmp(buf, text) == 0;
}

/* The tree the tests work on: work/ with two directories and files. */
static void td_tree(void)
{
    os_mkdir("work");
    os_mkdir("work/letters");
    os_mkdir("work/letters/old");
    os_mkdir("work/plans");
    os_mkdir("other");
    td_write("work/alpha.txt", "alpha text");
    td_write("work/beta.toy", "beta");
    td_write("work/gamma.c", "int x; /* the longest of them */");
    td_write("work/zeta", "z");
    td_write("work/letters/mum.txt", "Dear Mum");
}

static const char *td_abs(const char *path)
{
    static char buf[GUS_PATH_MAX];

    os_path_abs(buf, sizeof buf, path);
    return buf;
}

/* Whether a text can be seen, in capitals (as DOS has them) or not. */
static int sees(const char *text)
{
    int y;

    for (y = 0; y < scr_rows(); y++)
        if (gus_strstr(tk_row(y), text, 1) != NULL)
            return 1;
    return 0;
}

/* ---- the session ---- */

/* 2026-03-05 12:00, a Thursday. */
static u32 td_now(void)
{
    return 1772712000UL;
}

/* Waits until the panes have read their directories, handling all input. */
static void td_settle(void)
{
    tk_drain();
    while (sees("Reading..."))
        tk_drain();
    tui_update();
}

static void td_type(u16 key)
{
    tk_key(key);
    td_settle();
}

static void td_main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC", term[] = "GUSTERM=vt100";

    putenv(tz);
    putenv(term);
#endif
    dt_main(argc, argv);
    dk_now = td_now;
    dk_version = "1.0";
    (void)sees;
    (void)td_type;
    (void)td_exists;
    (void)td_has;
    (void)td_tree;
    (void)td_abs;
    (void)td_write;
}

static void td_begin(void)
{
    if (app_new("desk") != GE_OK)
        CHECK(!"no home window");
    tui_update();
}

static void td_mem(void)
{
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    td_begin();
}

static void td_tty(void)
{
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    app_apply_look();
    td_begin();
}

static void td_end(void)
{
    tk_close();
    app_reset();
}

/* Runs a command and all the work it leaves for later. */
static int td_cmd(u16 cmd, const char *arg)
{
    TuiArg a;
    int r;

    memset(&a, 0, sizeof a);
    a.str = arg;
    r = tui_cmd(cmd, arg != NULL ? &a : NULL);
    td_settle();
    return r;
}

/* A command that shows a dialog answered by a script. */
#define ASKING(steps, call) \
    do { SCRIPT(steps); call; CHECK_EQ(tk_left, 0); \
        td_settle(); } while (0)
/* The same for a key that runs the command. */
#define KEYED(steps, key) \
    do { tk_key(key); RUN(steps); td_settle(); } while (0)

#endif
