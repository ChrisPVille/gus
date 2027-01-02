/* os_ser_unix.c -- a serial line, or a command on a pseudo-terminal, for Term
 * (NetBSD on the CMMC-68 and the Linux build host). See gusos.h.
 *
 * The device is opened without waiting for a carrier and used without blocking.
 * A helper (rz, sz) gets it as its standard input and output; it expects to be
 * able to wait for it, so it blocks while the helper runs. */
#define _GNU_SOURCE             /* posix_openpt */
#include "gusos.h"
#include "guscore.h"

#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static int line = -1;
static pid_t child;             /* what runs on the pseudo-terminal, 0: none */
static pid_t helper;
static struct termios saved;    /* of a device */
static int hung_up;
static int wakes;               /* it ends the wait for a key */

static const struct { u32 bps; speed_t code; } speeds[] = {
    { 300, B300 }, { 600, B600 }, { 1200, B1200 }, { 2400, B2400 },
    { 4800, B4800 }, { 9600, B9600 }, { 19200, B19200 }, { 38400, B38400 },
    { 57600, B57600 }, { 115200, B115200 }
};

static int open_error(int e)
{
    switch (e) {
    case ENOENT:
    case ENXIO:
    case ENODEV:
        return GE_NOTFOUND;
    case EACCES:
    case EPERM:
        return GE_PERM;
    case EBUSY:
        return GE_LOCKED;
    default:
        return GE_IO;
    }
}

static void blocking(int on)
{
    const int fl = fcntl(line, F_GETFL);

    if (fl >= 0)
        fcntl(line, F_SETFL, on ? fl & ~O_NONBLOCK : fl | O_NONBLOCK);
}

int os_ser_set(const OsSerSet *set)
{
    struct termios t;
    speed_t sp = B0;
    size_t i;

    if (line < 0)
        return GE_IO;
    if (child > 0)
        return GE_OK;
    for (i = 0; i < sizeof speeds / sizeof speeds[0]; i++)
        if (speeds[i].bps == set->baud)
            sp = speeds[i].code;
    if (sp == B0 || (set->bits != 7 && set->bits != 8) ||
        (set->stop != 1 && set->stop != 2))
        return GE_RANGE;
    if (tcgetattr(line, &t) != 0)
        return GE_IO;
    t.c_iflag = IGNBRK | (set->flow & OS_SER_XON ? IXON | IXOFF : 0);
    t.c_oflag = 0;
    t.c_lflag = 0;
    t.c_cflag &= ~(tcflag_t)(CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS);
    t.c_cflag |= CREAD | CLOCAL | (set->bits == 7 ? CS7 : CS8);
    if (set->stop == 2)
        t.c_cflag |= CSTOPB;
    if (set->parity != 'N')
        t.c_cflag |= PARENB | (set->parity == 'O' ? PARODD : 0);
    if (set->flow & OS_SER_RTS)
        t.c_cflag |= CRTSCTS;
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    cfsetispeed(&t, sp);
    cfsetospeed(&t, sp);
    return tcsetattr(line, TCSANOW, &t) == 0 ? GE_OK : GE_RANGE;
}

int os_ser_open(const char *name, const OsSerSet *set, u8 *buf, u16 size)
{
    int r;

    (void)buf;
    (void)size;
    if (line >= 0)
        return GE_BUSY;
    line = open(name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (line < 0)
        return open_error(errno);
    fcntl(line, F_SETFD, FD_CLOEXEC);
    if (tcgetattr(line, &saved) != 0) {
        close(line);            /* no terminal device */
        line = -1;
        return GE_NOTFOUND;
    }
    child = helper = 0;
    hung_up = 0;
    ioctl(line, TIOCEXCL);
    r = os_ser_set(set);
    if (r != GE_OK)
        os_ser_close();
    return r;
}

/* In a new process: runs cmd with the shell. Does not return. */
static void run_shell(const char *cmd)
{
    const char *sh = getenv("SHELL");

    signal(SIGPIPE, SIG_DFL);
    signal(SIGHUP, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    if (cmd != NULL && *cmd)
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
    else
        execl(sh != NULL && *sh ? sh : "/bin/sh", "sh", "-i", (char *)NULL);
    _exit(127);
}

/* Opens both ends of a pseudo-terminal: *own is that of the program. The small
 * system image of the CMMC-68 has only the old kind, with names. */
static int open_pty(int *own, int *tty)
{
    static const char digits[] = "0123456789abcdef";
    char name[] = "/dev/ptypX";
    const char *slave;
    int i;

    *own = posix_openpt(O_RDWR | O_NOCTTY);
    if (*own >= 0) {
        if (grantpt(*own) == 0 && unlockpt(*own) == 0 &&
            (slave = ptsname(*own)) != NULL &&
            (*tty = open(slave, O_RDWR | O_NOCTTY)) >= 0)
            return GE_OK;
        close(*own);
    }
    for (i = 0; i < 16; i++) {
        name[5] = 'p';
        name[9] = digits[i];
        *own = open(name, O_RDWR | O_NOCTTY);
        if (*own < 0)
            continue;
        name[5] = 't';
        *tty = open(name, O_RDWR | O_NOCTTY);
        if (*tty >= 0)
            return GE_OK;
        close(*own);
    }
    *own = -1;
    return GE_NOTFOUND;
}

int os_ser_run(const char *cmd, int cols, int rows)
{
    struct winsize ws;
    int tty;

    if (line >= 0)
        return GE_BUSY;
    if (open_pty(&line, &tty) != GE_OK)
        return GE_NOTFOUND;
    fcntl(line, F_SETFD, FD_CLOEXEC);
    memset(&ws, 0, sizeof ws);
    ws.ws_col = (unsigned short)cols;
    ws.ws_row = (unsigned short)rows;
    ioctl(tty, TIOCSWINSZ, &ws);
    helper = 0;
    hung_up = 0;
    child = fork();
    if (child == 0) {
        setsid();
        ioctl(tty, TIOCSCTTY, 0);
        dup2(tty, 0);
        dup2(tty, 1);
        dup2(tty, 2);
        if (tty > 2)
            close(tty);
        setenv("TERM", "vt102", 1);
        unsetenv("GUSTERM");
        unsetenv("COLUMNS");
        unsetenv("LINES");
        run_shell(cmd);
    }
    close(tty);
    if (child < 0) {
        child = 0;
        close(line);
        line = -1;
        return GE_NOMEM;
    }
    blocking(0);
    return GE_OK;
}

int os_ser_wakes(void)
{
    if (line >= 0 && !wakes && !hung_up)
        wakes = os_wake_add(line) == GE_OK;
    return wakes;
}

int os_ser_fd(void)
{
    return line;
}

static void wake_nobody(void)
{
    os_wake_remove(line);
    wakes = 0;
}

void os_ser_size(int cols, int rows)
{
    struct winsize ws;

    if (line < 0 || child <= 0)
        return;
    memset(&ws, 0, sizeof ws);
    ws.ws_col = (unsigned short)cols;
    ws.ws_row = (unsigned short)rows;
    ioctl(line, TIOCSWINSZ, &ws);
}

void os_ser_close(void)
{
    int k;

    if (line < 0)
        return;
    wake_nobody();
    if (helper > 0) {
        kill(helper, SIGTERM);
        waitpid(helper, NULL, 0);
        helper = 0;
    }
    if (child == 0) {
        tcflush(line, TCIOFLUSH);
        tcsetattr(line, TCSANOW, &saved);
        ioctl(line, TIOCNXCL);
    }
    close(line);
    line = -1;
    if (child > 0) {
        /* Its terminal is gone, which most take as the end. */
        kill(-child, SIGHUP);
        for (k = 0; k < 10 && waitpid(child, NULL, WNOHANG) == 0; k++)
            usleep(20000);
        if (k == 10) {
            kill(-child, SIGKILL);
            waitpid(child, NULL, 0);
        }
        child = 0;
    }
}

i16 os_ser_read(u8 *buf, u16 n)
{
    ssize_t r;

    if (line < 0 || hung_up)
        return GE_EOF;
    r = read(line, buf, n > 32767 ? 32767 : n);
    if (r > 0)
        return (i16)r;
    if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return 0;
    /* A pseudo-terminal whose command has ended gives EIO or nothing. */
    hung_up = 1;
    wake_nobody();              /* or it would do so for ever */
    return GE_EOF;
}

i16 os_ser_write(const u8 *buf, u16 n)
{
    ssize_t r;

    if (line < 0)
        return GE_EOF;
    r = write(line, buf, n > 32767 ? 32767 : n);
    if (r >= 0)
        return (i16)r;
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0
                                                                    : GE_EOF;
}

void os_ser_break(void)
{
    if (line >= 0)
        tcsendbreak(line, 0);
}

void os_ser_hangup(void)
{
    int dtr = TIOCM_DTR;

    if (line < 0 || child > 0)
        return;
    ioctl(line, TIOCMBIC, &dtr);
    sleep(1);
    ioctl(line, TIOCMBIS, &dtr);
}

void os_ser_info(OsSerInfo *i)
{
    int m, k;

    memset(i, 0, sizeof *i);
    if (line < 0)
        return;
    i->open = (u8)(child > 0 ? 2 : 1);
    i->carrier = i->cts = 1;
    if (child == 0 && ioctl(line, TIOCMGET, &m) == 0) {
        i->carrier = (m & TIOCM_CD) != 0;
        i->cts = (m & TIOCM_CTS) != 0;
    }
    if (ioctl(line, TIOCOUTQ, &k) == 0 && k > 0)
        i->waiting = (u16)(k > 65535 ? 65535 : k);
}

int os_ser_help(const char *cmd, const char *messages)
{
    int err;

    if (line < 0 || helper > 0)
        return GE_BUSY;
    err = open(messages != NULL ? messages : "/dev/null",
               O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (err < 0)
        return open_error(errno);
    blocking(1);
    helper = fork();
    if (helper == 0) {
        setpgid(0, 0);
        dup2(line, 0);
        dup2(line, 1);
        dup2(err, 2);
        run_shell(cmd);
    }
    close(err);
    if (helper < 0) {
        helper = 0;
        blocking(0);
        return GE_NOMEM;
    }
    setpgid(helper, helper);
    if (wakes)
        os_wake_remove(line);   /* what comes now is for the helper */
    return GE_OK;
}

int os_ser_helped(int *status, int stop)
{
    pid_t r;
    int st;

    if (helper <= 0)
        return GE_NOTFOUND;
    if (stop)
        kill(-helper, SIGTERM);
    do
        r = waitpid(helper, &st, WNOHANG);
    while (r < 0 && errno == EINTR);
    if (r == 0)
        return 0;
    helper = 0;
    if (line >= 0) {
        blocking(0);
        if (wakes)
            wakes = os_wake_add(line) == GE_OK;
    }
    if (r < 0)
        return GE_IO;
    *status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    return 1;
}
