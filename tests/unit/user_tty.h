/* user_tty.h -- for tests on Unix: a pseudo-terminal in the place of the
 * user's, so that the event loop waits as it does in a session. Include it
 * before everything else. */
#ifndef USER_TTY_H
#define USER_TTY_H

#ifdef GUS_UNIX
#define _GNU_SOURCE             /* posix_openpt */
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "gusos.h"

static int ut_user = -1;        /* the user's side */
static int ut_stdin;

/* Both ends, or -1. The CMMC-68 has only the old kind, with names. */
static int ut_pair(int *tty)
{
    char name[] = "/dev/ptypX";
    const char *s;
    int i, fd = posix_openpt(O_RDWR | O_NOCTTY);

    if (fd >= 0) {
        if (grantpt(fd) == 0 && unlockpt(fd) == 0 &&
            (s = ptsname(fd)) != NULL &&
            (*tty = open(s, O_RDWR | O_NOCTTY)) >= 0)
            return fd;
        close(fd);
    }
    for (i = 0; i < 16; i++) {
        name[5] = 'p';
        name[9] = "0123456789abcdef"[i];
        fd = open(name, O_RDWR | O_NOCTTY);
        if (fd < 0)
            continue;
        name[5] = 't';
        *tty = open(name, O_RDWR | O_NOCTTY);
        if (*tty >= 0)
            return fd;
        close(fd);
    }
    return -1;
}

/* os_tty_read() reads from it now. What the program writes goes elsewhere. */
static int ut_open(void)
{
    int tty, out, r;

    ut_user = ut_pair(&tty);
    if (ut_user < 0)
        return GE_IO;
    fcntl(ut_user, F_SETFD, FD_CLOEXEC);
    ut_stdin = dup(0);
    out = dup(1);
    dup2(tty, 0);
    dup2(tty, 1);
    close(tty);
    r = os_tty_open();
    dup2(out, 1);               /* the results of the test */
    close(out);
    return r;
}

static void ut_close(void)
{
    os_tty_close();
    dup2(ut_stdin, 0);
    close(ut_stdin);
    close(ut_user);
    ut_user = -1;
}

static int ut_type(const char *s)
{
    return write(ut_user, s, strlen(s)) == (ssize_t)strlen(s);
}
#endif

#endif
