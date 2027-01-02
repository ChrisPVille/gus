/* os_srv_unix.c -- what a program without a terminal needs of the system: signals
 * that its one wait hears of, the background, and files that are nobody else's.
 * See gusos.h. Only gusd and the programs that test it use it. */
#include "gusos.h"
#include "guscore.h"

#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static int pipe_in = -1, pipe_out = -1;

static void caught(int sig)
{
    const int was = errno;
    const char c = sig == SIGHUP ? 'h' : 't';

    /* A pipe that is full has enough in it. */
    if (write(pipe_in, &c, 1) < 0)
        errno = was;
    errno = was;
}

static int once(int fd)
{
    return fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 &&
           fcntl(fd, F_SETFL, O_NONBLOCK) == 0;
}

OsNet os_srv_signals(void)
{
    static const int all[] = { SIGTERM, SIGINT, SIGHUP };
    struct sigaction a;
    int p[2];
    u16 i;

    if (pipe_out >= 0)
        return pipe_out;
    if (pipe(p) != 0)
        return GE_NOMEM;
    if (!once(p[0]) || !once(p[1])) {
        close(p[0]);
        close(p[1]);
        return GE_IO;
    }
    pipe_out = p[0];
    pipe_in = p[1];
    memset(&a, 0, sizeof a);
    sigemptyset(&a.sa_mask);
    a.sa_handler = caught;
    a.sa_flags = SA_RESTART;
    for (i = 0; i < GUS_COUNT(all); i++)
        sigaction(all[i], &a, NULL);
    /* A file that may not grow is an error of the write, not an end. */
    signal(SIGXFSZ, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    return pipe_out;
}

int os_srv_caught(void)
{
    char c[32];
    ssize_t n, i;
    int got = 0;

    while (pipe_out >= 0 && (n = read(pipe_out, c, sizeof c)) > 0)
        for (i = 0; i < n; i++)
            got |= c[i] == 'h' ? OS_SRV_AGAIN : OS_SRV_STOP;
    return got;
}

int os_srv_background(void)
{
    int fd;
    pid_t pid;

    pid = fork();
    if (pid < 0)
        return GE_NOMEM;
    if (pid > 0)
        return 1;
    (void)setsid();
    fd = open("/dev/null", O_RDWR);
    if (fd >= 0) {
        (void)dup2(fd, 0);
        (void)dup2(fd, 1);
        (void)dup2(fd, 2);
        if (fd > 2)
            close(fd);
    }
    return 0;
}

void os_srv_private(void)
{
    (void)umask(077);
}

int os_srv_searchable(const char *dir)
{
    return chmod(dir, 0711) == 0 ? GE_OK : errno == ENOENT ? GE_NOTFOUND : GE_PERM;
}

int os_srv_dir_sync(const char *dir)
{
    const int f = open(dir, O_RDONLY | O_CLOEXEC);
    int bad;

    if (f < 0)
        return GE_IO;
    /* EINVAL: a file system that has no such thing. */
    bad = fsync(f) != 0 && errno != EINVAL;
    close(f);
    return bad ? GE_IO : GE_OK;
}

u32 os_srv_uid(void)
{
    return (u32)geteuid();
}

int os_srv_secret(const char *prompt, char *buf, u16 size)
{
    struct termios was, t;
    const int tty = tcgetattr(0, &was) == 0;
    u16 n = 0;
    ssize_t r;
    char c = 0;

    if (tty) {
        if (write(2, prompt, strlen(prompt)) < 0)
            return GE_IO;
        t = was;
        t.c_lflag &= ~(tcflag_t)ECHO;
        (void)tcsetattr(0, TCSAFLUSH, &t);
    }
    for (;;) {
        r = read(0, &c, 1);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0 || c == '\n')
            break;
        if (n + 1 < size)
            buf[n] = c;
        n++;
    }
    if (tty) {
        (void)tcsetattr(0, TCSANOW, &was);
        if (write(2, "\n", 1) < 0)
            r = -1;
    }
    buf[GUS_MIN(n, size - 1)] = '\0';
    c = 0;
    if (r < 0)
        return GE_IO;
    if (r == 0 && n == 0)
        return GE_EOF;
    return n < size ? (int)n : GE_TOOBIG;
}
