/* t_child.h -- a second process for tests (Unix): the test program itself,
 * started with an argument, which gets killed. */
#ifndef T_CHILD_H
#define T_CHILD_H

#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "gtest.h"

/* Starts "<prog> hold" in the background and waits until it says that it is
 * ready. */
static void child_start(const char *prog)
{
    static char cmd[GUS_PATH_MAX + 60];
    OsStat st;
    int i;

    os_remove("ready");
    gus_fmt(cmd, sizeof cmd,
            "'%s' hold > child.txt 2>&1 & echo $! > child.pid", prog);
    CHECK_EQ(os_run(cmd, NULL, NULL), 0);
    for (i = 0; i < 600 && os_stat("ready", &st) != GE_OK; i++)
        os_sleep(50);
    CHECK_EQ(os_stat("ready", &st), GE_OK);
}

/* In the child: says so, and waits to be killed (a minute at most). */
static void child_ready(void)
{
    int i;

    os_close(os_open("ready", OS_WR | OS_CREATE));
    for (i = 0; i < 60; i++)
        os_sleep(1000);
}

/* Ends it as a crash does, and waits until it is gone. */
static void child_kill(void)
{
    CHECK_EQ(os_run("kill -9 `cat child.pid`; "
                    "while kill -0 `cat child.pid` 2> /dev/null; do :; done",
                    NULL, NULL), 0);
    os_remove("ready");
    os_remove("child.pid");
    os_remove("child.txt");
}

#endif
