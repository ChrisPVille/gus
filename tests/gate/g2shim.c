/* g2shim.c -- for gate G2: loaded (LD_PRELOAD) into the program that runs a
 * target, so that the gate has the time in its hand. The programs themselves
 * stay as they are.
 *
 * In all of them
 *   G2_TIME=N       the program is started at the Unix time N; its clock goes
 *                   on from there. Times of files are shifted by as much.
 *   Files are written through at once: when the gate kills an emulator, that
 *   is a power failure behind the disk, not one inside of the emulator.
 *
 *   G2_DIE=rename:NAME   the power fails just before a file gets this name,
 *   G2_DIE=renamed:NAME  just after it did, or
 *   G2_DIE=write:NAME:N  after N bytes were written to a file of this name.
 *
 * In the CMMC-68 emulator, with G2_SHM=FILE and G2_CYCLES=OFFSET (where its
 * counter of cycles lies in the program)
 *   - the serial lines are timed: the cycle of every byte in and out;
 *   - a key is handed over only "gap" cycles after the one before it, so a
 *     typist is as fast on a busy build host as on an idle one;
 *   - the machine stands still from the cycle "until" on: the gate lets it run
 *     in small steps and is never too late to look at the screen.
 * With that a session is the same, cycle for cycle, whenever it is repeated.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <pty.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define LINES 5                 /* the monitor's, then two cards of two */
#define RING 65536

/* All fields have 8 bytes: g2rig.py reads them as numbers. */
struct line {
    uint64_t fd;                /* of the master side, plus 1 */
    uint64_t gap, next;         /* cycles between keys; when the next may come */
    uint64_t in, out;           /* bytes so far */
    uint64_t intime[RING], outtime[RING];
};
struct shm {
    uint64_t now, until, lines;
    struct line line[LINES];
};

static struct shm *shm;
static volatile uint64_t *cycles;
static time_t shift;
static int ready;

#define REAL(name) ((__typeof__(&name))real(#name))

static void *real(const char *name)
{
    void *p = dlsym(RTLD_NEXT, name);

    if (p == NULL)
        _exit(99);
    return p;
}

static int first_module(struct dl_phdr_info *info, size_t size, void *arg)
{
    *(uintptr_t *)arg = info->dlpi_addr;
    return 1;
}

static void setup(void)
{
    const char *s;
    uintptr_t base = 0;
    int fd;

    if (ready)
        return;
    ready = 1;
    if ((s = getenv("G2_TIME")) != NULL && atol(s) != 0)
        shift = atol(s) - REAL(time)(NULL);
    if ((s = getenv("G2_SHM")) == NULL)
        return;
    fd = open(s, O_RDWR);
    if (fd < 0)
        _exit(98);
    shm = mmap(NULL, sizeof *shm, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    dl_iterate_phdr(first_module, &base);
    cycles = (volatile uint64_t *)(base + strtoul(getenv("G2_CYCLES"), NULL, 16));
}

/* ---- the clock ---- */
time_t time(time_t *t)
{
    static time_t (*f)(time_t *);
    time_t now;

    setup();
    if (f == NULL)
        f = REAL(time);
    now = f(NULL) + shift;
    if (t != NULL)
        *t = now;
    return now;
}

int gettimeofday(struct timeval *restrict tv, void *restrict tz)
{
    static int (*f)(struct timeval *, void *);
    int rc;

    setup();
    if (f == NULL)
        f = (int (*)(struct timeval *, void *))real("gettimeofday");
    rc = f(tv, tz);
    if (rc == 0)
        tv->tv_sec += shift;
    return rc;
}

int clock_gettime(clockid_t id, struct timespec *ts)
{
    static int (*f)(clockid_t, struct timespec *);
    int rc;

    setup();
    if (f == NULL)
        f = REAL(clock_gettime);
    rc = f(id, ts);
    if (rc == 0 && (id == CLOCK_REALTIME || id == CLOCK_REALTIME_COARSE))
        ts->tv_sec += shift;
    return rc;
}

#define STAT(name, first, type) \
    int name(type a, struct stat *restrict st) \
    { \
        static int (*f)(type, struct stat *); \
        int rc; \
        setup(); \
        if (f == NULL) \
            f = (int (*)(type, struct stat *))real(#name); \
        rc = f(a, st); \
        if (rc == 0) { \
            st->st_mtime += shift; \
            st->st_ctime += shift; \
            st->st_atime += shift; \
        } \
        return rc; \
    }
STAT(stat, path, const char *restrict)
STAT(lstat, path, const char *restrict)
STAT(fstat, fd, int)

int fstatat(int dir, const char *restrict name, struct stat *restrict st, int flags)
{
    static int (*f)(int, const char *, struct stat *, int);
    int rc;

    setup();
    if (f == NULL)
        f = (int (*)(int, const char *, struct stat *, int))real("fstatat");
    rc = f(dir, name, st, flags);
    if (rc == 0) {
        st->st_mtime += shift;
        st->st_ctime += shift;
        st->st_atime += shift;
    }
    return rc;
}

/* ---- files ---- */
static FILE *through(FILE *f)
{
    static int (*fs)(int, struct stat *);
    struct stat st;

    if (fs == NULL)
        fs = (int (*)(int, struct stat *))real("fstat");
    if (f != NULL && fs(fileno(f), &st) == 0 && S_ISREG(st.st_mode))
        setvbuf(f, NULL, _IONBF, 0);
    return f;
}

FILE *fopen(const char *restrict name, const char *restrict mode)
{
    setup();
    return through(REAL(fopen)(name, mode));
}

FILE *fdopen(int fd, const char *mode)
{
    setup();
    return through(REAL(fdopen)(fd, mode));
}

/* ---- a power failure at a given place ---- */
static int is_doomed(const char *what, const char *path, const char **rest)
{
    const char *s = getenv("G2_DIE"), *p = strrchr(path, '/');
    size_t n = strlen(what);

    p = p != NULL ? p + 1 : path;
    if (s == NULL || strncmp(s, what, n) != 0 || s[n] != ':')
        return 0;
    s += n + 1;
    n = strlen(p);
    if (strncasecmp(s, p, n) != 0 || (s[n] != '\0' && s[n] != ':'))
        return 0;
    if (rest != NULL)
        *rest = s + n;
    return 1;
}

static void die(void)
{
    raise(SIGKILL);
}

/* n bytes are about to be written to fd: returns how many still arrive. */
static size_t doomed_write(int fd, size_t n, int *last)
{
    static size_t done;
    char link[64], path[4096];
    const char *rest;
    ssize_t k;
    size_t max;

    *last = 0;
    if (getenv("G2_DIE") == NULL)
        return n;
    snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    k = readlink(link, path, sizeof path - 1);
    if (k <= 0)
        return n;
    path[k] = '\0';
    if (!is_doomed("write", path, &rest) || *rest != ':')
        return n;
    max = strtoul(rest + 1, NULL, 10);
    if (done + n >= max) {
        *last = 1;
        n = max - done;
    }
    done += n;
    return n;
}

int rename(const char *from, const char *to)
{
    int rc;

    if (is_doomed("rename", to, NULL))
        die();
    rc = REAL(rename)(from, to);
    if (is_doomed("renamed", to, NULL))
        die();
    return rc;
}

size_t fwrite(const void *restrict p, size_t size, size_t n, FILE *restrict f)
{
    static __typeof__(&fwrite) real_fwrite;
    int last;
    size_t k;

    if (real_fwrite == NULL)
        real_fwrite = REAL(fwrite);
    k = size == 1 ? doomed_write(fileno(f), n, &last) : n;
    if (size == 1 && last) {
        real_fwrite(p, 1, k, f);
        die();
    }
    return real_fwrite(p, size, n, f);
}

/* ---- the serial lines of the CMMC-68 ---- */
int openpty(int *master, int *slave, char *name, const struct termios *t,
            const struct winsize *w)
{
    int rc = REAL(openpty)(master, slave, name, t, w);

    setup();
    if (rc == 0 && shm != NULL && shm->lines < LINES)
        shm->line[shm->lines++].fd = (uint64_t)*master + 1;
    return rc;
}

static struct line *line_of(int fd)
{
    unsigned i;

    for (i = 0; shm != NULL && i < shm->lines; i++)
        if (shm->line[i].fd == (uint64_t)fd + 1)
            return &shm->line[i];
    return NULL;
}

ssize_t read(int fd, void *buf, size_t n)
{
    static ssize_t (*f)(int, void *, size_t);
    struct line *l;
    ssize_t rc;

    if (f == NULL)
        f = REAL(read);
    l = line_of(fd);
    if (l == NULL)
        return f(fd, buf, n);
    shm->now = *cycles;
    __sync_synchronize();
    while (shm->now >= shm->until) {
        struct timespec t = { 0, 20000 };
        nanosleep(&t, NULL);
        __sync_synchronize();
    }
    if (shm->now < l->next) {
        errno = EAGAIN;
        return -1;
    }
    rc = f(fd, buf, n);
    if (rc == 1) {
        l->next = shm->now + l->gap;
        l->intime[l->in % RING] = shm->now;
        l->in++;
    }
    return rc;
}

ssize_t write(int fd, const void *buf, size_t n)
{
    static ssize_t (*f)(int, const void *, size_t);
    struct line *l;
    ssize_t rc;

    if (f == NULL)
        f = REAL(write);
    l = line_of(fd);
    if (l == NULL) {
        int last;
        size_t k = doomed_write(fd, n, &last);

        if (last) {
            f(fd, buf, k);
            die();
        }
    }
    /* A full pty would lose the byte: the gate has to read first. */
    do
        rc = f(fd, buf, n);
    while (l != NULL && rc < 0 && errno == EAGAIN && usleep(50) == 0);
    if (l != NULL && rc == 1) {
        l->outtime[l->out % RING] = *cycles;
        __sync_synchronize();
        l->out++;
    }
    return rc;
}
