/* g2pty.c -- for gate G2, on the CMMC-68: a user for whom there is no serial
 * line. Starts a command on a pty as this user and types what a script says:
 *     g2pty UID NAME SCRIPT LOG COMMAND [ARGUMENT]...
 * Lines of the script:
 *     at N       wait until N (seconds since 1970)
 *     rest N     wait N milliseconds
 *     type TEXT  as a typist does; \r \e \n and \cX as usual
 *     gap N      from here on N milliseconds between two characters
 *     seed N     from here on each gap has between half and one and a half times
 *                that length; the same N gives the same gaps
 *     end        end the program and write the log
 * What the command writes is read and thrown away but for the last 16 KB. The
 * log has "key N": microseconds from a typed character to the first output
 * after it, for every eighth: a system call costs this machine 0.3 to 1 ms, and
 * a helper that watched every key took a sixth of the processor. Then "bytes N",
 * then the output. The log is written at the end, so that it costs nothing
 * while the times are taken. */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define KEEP 16384
#define KEYS 4000

static char keep[KEEP], line[2048];
static long took[KEYS];
static long nout, gapus = 90000L;
static unsigned long seed;      /* 0: types like a clock */
static int ntook, nkeys, fd, ended;

static long since(const struct timeval *t)
{
    struct timeval now;

    gettimeofday(&now, NULL);
    return (now.tv_sec - t->tv_sec) * 1000000L + now.tv_usec - t->tv_usec;
}

/* Reads for so many microseconds. After a key: keeps when output came. */
static void drain(long usec, int key)
{
    struct timeval start;
    struct pollfd p;
    static char buf[1024];
    long left, i;
    int first = key, n;

    gettimeofday(&start, NULL);
    p.fd = fd;
    p.events = POLLIN;
    while ((left = usec - since(&start)) > 0) {
        if (poll(&p, 1, (int)(left / 1000) + 1) <= 0)
            continue;
        n = (int)read(fd, buf, sizeof buf);
        if (n <= 0) {           /* the command has ended */
            ended = 1;
            return;
        }
        if (first && ntook < KEYS)
            took[ntook++] = since(&start);
        first = 0;
        for (i = 0; i < n; i++)
            keep[(nout + i) % KEEP] = buf[i];
        nout += n;
    }
}

/* Microseconds to the next key. */
static long next_gap(void)
{
    if (seed == 0)
        return gapus;
    seed ^= seed << 13 & 0xffffffffUL;
    seed ^= seed >> 17;
    seed ^= seed << 5 & 0xffffffffUL;
    return gapus / 2 + (long)(seed % (unsigned long)gapus);
}

static void type(const char *s)
{
    struct timespec gap;
    long us;
    char c;

    gap.tv_sec = 0;
    while (!ended && (c = *s++) != '\0' && c != '\n') {
        if (c == '\\') {
            c = *s++;
            c = c == 'r' ? '\r' : c == 'n' ? '\n' : c == 'e' ? '\033' :
                c == 'c' ? (char)(*s++ & 31) : c;
        }
        us = next_gap();
        if ((++nkeys & 7) == 0) {
            drain(1, 0);                /* what is there from the last ones */
            write(fd, &c, 1);
            drain(us, 1);
        } else {
            write(fd, &c, 1);
            gap.tv_nsec = us * 1000L;
            nanosleep(&gap, NULL);
        }
    }
}

int main(int argc, char **argv)
{
    static const char *const names[2] = { "p0", "p1" };
    struct winsize w;
    struct termios t;
    char path[20];
    FILE *in, *out;
    pid_t pid;
    long i;
    int slave;

    if (argc < 6 || (in = fopen(argv[3], "r")) == NULL)
        return 2;
    fd = -1;
    for (i = 0; i < 2 && fd < 0; i++) {
        sprintf(path, "/dev/pty%s", names[i]);
        fd = open(path, O_RDWR);
    }
    if (fd < 0) {
        perror("pty");
        return 1;
    }
    path[5] = 't';
    pid = fork();
    if (pid == 0) {
        setsid();
        slave = open(path, O_RDWR);
        if (slave < 0 || ioctl(slave, TIOCSCTTY, NULL) != 0)
            _exit(1);
        memset(&w, 0, sizeof w);
        w.ws_row = 24;
        w.ws_col = 80;
        ioctl(slave, TIOCSWINSZ, &w);
        tcgetattr(slave, &t);
        t.c_iflag = ICRNL | IXON | BRKINT;
        t.c_oflag = OPOST | ONLCR;
        t.c_cflag = CS8 | CREAD | CLOCAL;
        t.c_lflag = ECHO | ECHOE | ICANON | ISIG | IEXTEN;
        cfsetspeed(&t, B38400);
        tcsetattr(slave, TCSANOW, &t);
        if (setlogin(argv[2]) != 0 || setgid(100) != 0 ||
            setuid((uid_t)atoi(argv[1])) != 0)
            _exit(1);
        setenv("LOGNAME", argv[2], 1);
        setenv("USER", argv[2], 1);
        dup2(slave, 0);
        dup2(slave, 1);
        dup2(slave, 2);
        close(slave);
        close(fd);
        execv(argv[5], argv + 5);
        _exit(1);
    }
    while (!ended && fgets(line, sizeof line, in) != NULL) {
        if (strncmp(line, "at ", 3) == 0) {
            while (!ended && (i = atol(line + 3) - (long)time(NULL)) > 0)
                drain(i > 2 ? 1000000L : 100000L, 0);
        } else if (strncmp(line, "rest ", 5) == 0)
            drain(atol(line + 5) * 1000L, 0);
        else if (strncmp(line, "gap ", 4) == 0)
            gapus = atol(line + 4) * 1000L;
        else if (strncmp(line, "seed ", 5) == 0) {
            seed = (unsigned long)atol(line + 5) * 2654435761UL & 0xffffffffUL;
            for (i = 0; i < 16; i++)    /* small numbers begin alike */
                next_gap();
        } else if (strncmp(line, "type ", 5) == 0)
            type(line + 5);
    }
    out = fopen(argv[4], "w");
    if (out == NULL)
        return 1;
    for (i = 0; i < ntook; i++)
        fprintf(out, "key %ld\n", took[i]);
    fprintf(out, "bytes %ld\n", nout);
    for (i = nout > KEEP ? nout - KEEP : 0; i < nout; i++)
        putc(keep[i % KEEP], out);
    fclose(out);
    sync();
    kill(pid, SIGHUP);
    return 0;
}
