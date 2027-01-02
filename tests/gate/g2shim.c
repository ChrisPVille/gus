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
 *   G2_DISK=DIR:LOG      what the program does to the files below DIR is written to
 *                        LOG, but for those called gusd.* and its socket: tests/link/disk.py makes of
 *                        it what the disk has after a power failure
 *   G2_CUT=N             the power fails just before the Nth of these things
 *   G2_FULL=N:M          the disk is full from the Nth on, for M of them
 *   G2_SLOW=MS           with G2_VT: each read, write and fsync of these files takes so long
 *
 * On this host and in emu2, with G2_VT=NAME: time passes only as the rig lets it
 * (tools/rig/vpty.py). NAME is a file with struct vt; NAME.held and NAME.go are
 * two FIFOs. While the program computes its clock goes on as usual. When it waits
 * (poll, sleep, a read from the terminal) its clock jumps to the end of the wait,
 * but never beyond `until`: there the program stands still, and says so, until the
 * rig has looked at the screen and goes on. So a pause of two seconds costs
 * nothing, and all the timers of the program run as they do for a user.
 *   A child of the program lives in the time of this host, so while there is one
 *   (a shell in Term, a helper of a transfer) the waits are real.
 *   G2_HIST=FILE: what was added to this host's clock, and since when. The time of
 *   a file is found with it, as a file has the real one.
 *   G2_STEADY=1: the clock stands while the program computes, too, and begins at
 *   G2_TIME to the nanosecond. Then a session is the same, event for event, however
 *   busy this host is. For emu2, whose program waits in every loop that looks at the
 *   clock; if one does not, the clock goes on once it has computed for STUCK seconds.
 *   Without G2_VT there is no rig and nobody to hold the program (the unit tests of
 *   tools/rig/dosrun.sh): a wait is over at once, and the clock has moved by its length.
 *   Then it moves by nothing else, however long the program computes.
 *   G2_NET=1: for programs that talk to each other over sockets. One that stands still
 *   goes on when something comes, without its clock moving, and waiting for room in a
 *   socket takes its time, too. So the rig can let time pass when nobody has anything
 *   left to do at this moment (vpty.py, Clock.run_net).
 * All of this is for the leader of the session on the terminal; the processes it
 * starts live in the time of this host.
 *
 * In the CMMC-68 emulator, with G2_SHM=FILE and G2_CYCLES=OFFSET (where its
 * counter of cycles lies in the program)
 *   - the serial lines are timed: the cycle of every byte in and out;
 *   - a key is handed over only "gap" cycles after the one before it, so a
 *     typist is as fast on a busy build host as on an idle one;
 *   - with G2_TYPIST=SEED who types is no clock: where the gap is that of a
 *     typist (TYPED cycles or more) each one has between half and one and a half
 *     times its length. The same seed gives the same gaps;
 *   - the machine stands still from the cycle "until" on: the gate lets it run
 *     in small steps and is never too late to look at the screen.
 *   - a byte that the gate has sent is waited for: the system of a busy host
 *     brings it through a pty only some time after the write.
 * With that a session is the same, cycle for cycle, whenever it is repeated.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define LINES 5                 /* the monitor's, then two cards of two */
#define RING 65536
#define TYPED 400000            /* 50 ms */

/* All fields have 8 bytes: g2rig.py reads them as numbers. */
struct line {
    uint64_t fd;                /* of the master side, plus 1 */
    uint64_t gap, next;         /* cycles between keys; when the next may come */
    uint64_t in, out;           /* bytes so far */
    uint64_t sent;              /* bytes that the gate has written for `in` */
    uint64_t intime[RING], outtime[RING];
};
struct shm {
    uint64_t now, until, lines;
    struct line line[LINES];
};

static struct shm *shm;
static volatile uint64_t *cycles;
static uint64_t typist[LINES];  /* state of the irregular gaps; 0: regular */
static int ready;

/* ---- time that the rig lets pass ---- */
#define SEC 1000000000LL
struct vt {                     /* ns; vpty.py has the same */
    int64_t until;              /* of the program's clock */
    int64_t off;                /* program's clock - CLOCK_MONOTONIC */
    int64_t at;                 /* where it stands, if held */
    int64_t held;
    int64_t pid;                /* the process it is for */
    /* With G2_NET: */
    int64_t want;               /* when its wait ends, if nothing comes */
    int64_t turns;              /* waits that have ended */
    int64_t ask, said;          /* the rig asks it to look once more; it has */
};
#define HIST (1L << 21)
struct hist {
    int64_t n, pad;
    struct { int64_t from, add; } e[HIST];      /* CLOCK_REALTIME, ns */
};
static struct vt *vt;
static struct hist *hist;
static int keeps;               /* this process writes the history */
static int64_t add;             /* wall clock of the program - that of this host */
static int held_fd = -1, go_fd = -1;
#define CHILDREN 16
static pid_t child[CHILDREN];
static int64_t alarm_every, alarm_at;
#define TTYS 16
static int quiet[TTYS];         /* ms that read() waits, by descriptor */
static int steady;              /* G2_STEADY: vt->at is the time at any moment */
static int net;                 /* G2_NET */
static int alone;               /* steady, without a rig */
static int64_t wall;            /* wall clock of the program - its vt->at */
static volatile unsigned long waits;
#define STUCK 2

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

static int64_t real_ns(clockid_t id)
{
    static int (*f)(clockid_t, struct timespec *);
    struct timespec ts;

    if (f == NULL)
        f = REAL(clock_gettime);
    f(id, &ts);
    return ts.tv_sec * SEC + ts.tv_nsec;
}

static int64_t off(void)
{
    return vt != NULL ? vt->off : 0;
}

static int64_t vnow(void)
{
    if (steady)
        return vt->at;
    return real_ns(CLOCK_MONOTONIC) + off();
}

static void note_hist(void)
{
    int64_t i;

    if (hist == NULL || !keeps)
        return;
    i = hist->n < HIST ? hist->n : HIST - 1;
    hist->e[i].from = real_ns(CLOCK_REALTIME);
    hist->e[i].add = add;
    __sync_synchronize();
    hist->n = i + 1;
}

/* What to add to the time of a file. */
static int64_t added(int64_t t)
{
    int64_t lo = 0, hi, mid;

    if (hist == NULL || hist->n == 0)
        return add;
    hi = hist->n;
    /* Steady: a file has the time at which the clock stood. What the rig made before
     * the first session is some time old. */
    if (steady && t < hist->e[0].from)
        return hist->e[0].from + hist->e[0].add - 600 * SEC - t;
    while (hi - lo > 1) {
        mid = (lo + hi) / 2;
        if (hist->e[mid].from <= t)
            lo = mid;
        else
            hi = mid;
    }
    return hist->e[lo].add - (steady ? t - hist->e[lo].from : 0);
}

static int fifo(const char *name, const char *ext)
{
    char path[4096];
    int fd, up;

    snprintf(path, sizeof path, "%s.%s", name, ext);
    fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        _exit(97);
    up = fcntl(fd, F_DUPFD_CLOEXEC, 200);       /* out of the program's way */
    close(fd);
    return up;
}

static void jump(int64_t t);
static void raise_alarm(void);

/* After STUCK seconds of computing without a wait: the program may be looking at the
 * clock in a loop. */
static void look_stuck(int sig)
{
    static unsigned long was;
    static int stuck;
    struct itimerval v = { { STUCK, 0 }, { STUCK, 0 } };

    (void)sig;
    if (waits == was) {
        stuck = 1;
        jump(alarm_every != 0 ? alarm_at : vt->at + SEC / 20);
        raise_alarm();
    } else {
        stuck = 0;
    }
    was = waits;
    if (stuck) {
        v.it_value.tv_sec = 0;
        v.it_value.tv_usec = 1000;
    }
    ((int (*)(__itimer_which_t, const struct itimerval *, struct itimerval *))real("setitimer"))(ITIMER_VIRTUAL, &v, NULL);
}

static void setup_steady(void)
{
    const char *s = getenv("G2_TIME");
    struct itimerval v = { { STUCK, 0 }, { STUCK, 0 } };

    if (getenv("G2_STEADY") == NULL || s == NULL)
        return;
    steady = 1;
    wall = atol(s) * SEC - vt->at;
    add = atol(s) * SEC - real_ns(CLOCK_REALTIME);
    if (net || alone)
        return;                 /* they compute as long as they like */
    signal(SIGVTALRM, look_stuck);
    ((int (*)(__itimer_which_t, const struct itimerval *, struct itimerval *))real("setitimer"))(ITIMER_VIRTUAL, &v, NULL);
}

static void setup_vt(void)
{
    const char *s;
    struct vt *v;
    int fd;

    if ((s = getenv("G2_HIST")) != NULL) {
        fd = open(s, O_RDWR | O_CREAT, 0666);
        if (fd < 0 || ftruncate(fd, sizeof *hist) != 0)
            _exit(96);
        hist = mmap(NULL, sizeof *hist, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (hist == MAP_FAILED)
            _exit(96);
        keeps = getenv("G2_KEEPS") != NULL;
    }
    if ((s = getenv("G2_VT")) != NULL) {
        fd = open(s, O_RDWR);
        if (fd < 0)
            _exit(95);
        v = mmap(NULL, sizeof *v, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (v == MAP_FAILED)
            _exit(95);
        /* A script that execs the program has its process; its helpers do not. */
        if (getsid(0) == getpid()) {
            v->pid = getpid();
            held_fd = fifo(s, "held");
            go_fd = fifo(s, "go");
            vt = v;
            net = getenv("G2_NET") != NULL;
            setup_steady();
        } else {
            munmap(v, sizeof *v);
            keeps = 0;
        }
    } else if (getenv("G2_STEADY") != NULL && getenv("G2_TIME") != NULL) {
        static struct vt own;

        own.until = INT64_MAX;
        vt = &own;
        alone = 1;
        setup_steady();
    }
    note_hist();
}

/* Sets the program's clock, which has stood at t or jumps there. */
static void jump(int64_t t)
{
    const int64_t was = vt->off;

    if (steady) {
        vt->at = t;
        add = wall + t - real_ns(CLOCK_REALTIME);
        note_hist();
        return;
    }
    vt->off = t - real_ns(CLOCK_MONOTONIC);
    add += vt->off - was;
    note_hist();
}

static void raise_alarm(void)
{
    if (alarm_every == 0)
        return;
    alarm_at += alarm_every;
    raise(SIGALRM);
}

static int has_child(void)
{
    siginfo_t si;
    int i, n = 0;

    for (i = 0; i < CHILDREN; i++)
        if (child[i] != 0) {
            si.si_pid = 0;
            if (waitid(P_PID, (id_t)child[i], &si, WEXITED | WNOHANG | WNOWAIT) != 0 || si.si_pid != 0)
                child[i] = 0;
            else
                n++;
        }
    return n;
}

/* vpoll() for G2_NET. */
static int net_poll(struct pollfd *p, nfds_t n, int64_t ns)
{
    static int (*f)(struct pollfd *, nfds_t, int);
    static ssize_t (*w)(int, const void *, size_t);
    static ssize_t (*rd)(int, void *, size_t);
    const int64_t end = ns < 0 ? INT64_MAX : vnow() + ns;
    struct pollfd q[80];
    int64_t now, asked;
    char c[64];
    int r;

    if (f == NULL) {
        f = REAL(poll);
        w = REAL(write);
        rd = REAL(read);
    }
    waits++;
    if (n > 79)
        _exit(93);
    for (;;) {
        /* Read before the look: an answer is about everything sent before it. */
        asked = __atomic_load_n(&vt->ask, __ATOMIC_SEQ_CST);
        r = n > 0 ? f(p, n, 0) : 0;
        now = vnow();
        if (now < vt->until) {
            jump(vt->until);            /* the time of all others */
            continue;
        }
        if (r != 0 || now >= end)
            break;
        /* Here it stands until the rig lets time pass or something comes. */
        vt->at = now;
        vt->want = end;
        __atomic_store_n(&vt->said, asked, __ATOMIC_SEQ_CST);
        __atomic_store_n(&vt->held, 1, __ATOMIC_SEQ_CST);
        if (w(held_fd, "h", 1) < 0 && errno != EAGAIN)
            _exit(94);
        memcpy(q, p, n * sizeof *p);
        q[n].fd = go_fd;
        q[n].events = POLLIN;
        r = 0;
        if (vt->until <= now && vt->ask == asked)
            r = f(q, n + 1, -1);
        /* It may move from here on: the rig must not take it for one that stands. */
        __atomic_store_n(&vt->held, 0, __ATOMIC_SEQ_CST);
        if (!steady)
            jump(now);
        if (r < 0) {
            r = -1;
            errno = EINTR;
            break;
        }
        if (r > 0 && q[n].revents != 0)
            rd(go_fd, c, sizeof c);
    }
    __atomic_add_fetch(&vt->turns, 1, __ATOMIC_SEQ_CST);
    return r;
}

/* poll() in the program's time. ns < 0: without an end. With n = 0 it is a sleep. */
static int vpoll(struct pollfd *p, nfds_t n, int64_t ns)
{
    static int (*f)(struct pollfd *, nfds_t, int);
    const int64_t end = ns < 0 ? INT64_MAX : vnow() + ns;
    int64_t now, to;
    struct pollfd go;
    nfds_t i;
    char c[64];
    int r, out = 0;

    if (net && !has_child())
        return net_poll(p, n, ns);
    if (f == NULL)
        f = REAL(poll);
    waits++;
    for (i = 0; i < n; i++)
        out |= p[i].fd >= 0 && (p[i].events & POLLOUT);
    /* Who takes the output, or is a child, has the time of this host. */
    if (out || has_child()) {
        now = real_ns(CLOCK_MONOTONIC);
        r = f(p, n, ns < 0 ? -1 : (int)((ns + 999999) / 1000000));
        if (steady)
            jump(vt->at + real_ns(CLOCK_MONOTONIC) - now);
        return r;
    }
    for (;;) {
        r = n > 0 ? f(p, n, 0) : 0;
        if (r != 0)
            return r;
        now = vnow();
        if (now >= end)
            return 0;
        if (alarm_every != 0 && alarm_at <= now)        /* a real one came */
            alarm_at = now + alarm_every;
        to = end;
        if (alarm_every != 0 && alarm_at < to)
            to = alarm_at;
        if (now < vt->until) {
            jump(to < vt->until ? to : vt->until);
            if (alarm_every != 0 && to == alarm_at && vt->until >= to) {
                raise_alarm();
                errno = EINTR;
                return -1;
            }
            if (to < vt->until || to == end)
                continue;
            now = vt->until;
        }
        /* Here the program stands until the rig says go. */
        vt->at = now;
        __sync_synchronize();
        vt->held = 1;
        __sync_synchronize();
        go.fd = go_fd;
        go.events = POLLIN;
        r = 0;
        while (vt->until <= now && r >= 0) {
            static ssize_t (*w)(int, const void *, size_t);

            if (w == NULL)
                w = REAL(write);
            if (w(held_fd, "h", 1) < 0 && errno != EAGAIN)
                _exit(94);
            __sync_synchronize();
            if (vt->until > now)
                break;
            r = f(&go, 1, -1);
            if (r > 0) {
                static ssize_t (*rd)(int, void *, size_t);

                if (rd == NULL)
                    rd = REAL(read);
                rd(go_fd, c, sizeof c);
            }
        }
        vt->held = 0;
        __sync_synchronize();
        jump(now);
        if (r < 0) {
            errno = EINTR;
            return -1;
        }
    }
}

static int vsleep(int64_t ns)
{
    return vpoll(NULL, 0, ns);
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
        add = (atol(s) - REAL(time)(NULL)) * SEC;
    setup_vt();
    if ((s = getenv("G2_SHM")) == NULL)
        return;
    fd = open(s, O_RDWR);
    if (fd < 0)
        _exit(98);
    shm = mmap(NULL, sizeof *shm, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    dl_iterate_phdr(first_module, &base);
    cycles = (volatile uint64_t *)(base + strtoul(getenv("G2_CYCLES"), NULL, 16));
    if ((s = getenv("G2_TYPIST")) != NULL)
        for (fd = 0; fd < LINES; fd++)
            typist[fd] = strtoull(s, NULL, 10) * LINES + (uint64_t)fd + 1;
}

/* ---- the clock ---- */
time_t time(time_t *t)
{
    static time_t (*f)(time_t *);
    time_t now;

    setup();
    if (f == NULL)
        f = REAL(time);
    now = steady ? (time_t)((wall + vt->at) / SEC) : add == 0 ? f(NULL) : (time_t)((real_ns(CLOCK_REALTIME) + add) / SEC);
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
    if (rc == 0) {
        const int64_t t = steady ? wall + vt->at : tv->tv_sec * SEC + tv->tv_usec * 1000LL + add;

        tv->tv_sec = t / SEC;
        tv->tv_usec = t % SEC / 1000;
    }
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
    if (rc == 0 && (id == CLOCK_REALTIME || id == CLOCK_REALTIME_COARSE || id == CLOCK_MONOTONIC)) {
        const int64_t t = steady ? vt->at + (id == CLOCK_MONOTONIC ? 0 : wall) :
            ts->tv_sec * SEC + ts->tv_nsec + (id == CLOCK_MONOTONIC ? off() : add);

        ts->tv_sec = t / SEC;
        ts->tv_nsec = t % SEC;
    }
    return rc;
}

static void shift(struct timespec *ts)
{
    int64_t t = ts->tv_sec * SEC + ts->tv_nsec;

    t += added(t);
    ts->tv_sec = t / SEC;
    ts->tv_nsec = t % SEC;
}

static void shift_times(struct stat *st)
{
    shift(&st->st_mtim);
    shift(&st->st_ctim);
    shift(&st->st_atim);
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
        if (rc == 0) \
            shift_times(st); \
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
    if (rc == 0)
        shift_times(st);
    return rc;
}

/* ---- waiting ---- */
int poll(struct pollfd *p, nfds_t n, int ms)
{
    setup();
    if (vt == NULL || ms == 0)
        return REAL(poll)(p, n, ms);
    return vpoll(p, n, ms < 0 ? -1 : ms * 1000000LL);
}

int usleep(useconds_t us)
{
    setup();
    return vt == NULL ? REAL(usleep)(us) : vsleep(us * 1000LL);
}

unsigned sleep(unsigned s)
{
    setup();
    if (vt == NULL)
        return REAL(sleep)(s);
    vsleep(s * SEC);
    return 0;
}

int nanosleep(const struct timespec *t, struct timespec *rest)
{
    setup();
    if (vt == NULL)
        return REAL(nanosleep)(t, rest);
    if (rest != NULL)
        rest->tv_sec = rest->tv_nsec = 0;
    return vsleep(t->tv_sec * SEC + t->tv_nsec);
}

/* emu2 looks at the clock, the screen and the keyboard by this timer. It is there
 * in real time, too, for when the program computes, unless its clock is steady. */
int setitimer(__itimer_which_t which, const struct itimerval *restrict v, struct itimerval *restrict old)
{
    setup();
    if (vt != NULL && which == ITIMER_REAL) {
        alarm_every = v->it_interval.tv_sec * SEC + v->it_interval.tv_usec * 1000LL;
        alarm_at = vnow() + alarm_every;
        if (steady)
            return 0;
    }
    return ((int (*)(__itimer_which_t, const struct itimerval *, struct itimerval *))real("setitimer"))(which, v, old);
}

/* emu2 takes the signal of its timer without SA_RESTART. One that comes as a write to
 * the terminal begins ends that with EINTR, and stdio forgets what it had to write: a
 * piece of the screen was never drawn. Two of five runs of the gate failed by it. */
int sigaction(int sig, const struct sigaction *restrict a, struct sigaction *restrict old)
{
    struct sigaction b;

    if (a != NULL && sig == SIGALRM) {
        b = *a;
        b.sa_flags |= SA_RESTART;
        a = &b;
    }
    return ((int (*)(int, const struct sigaction *, struct sigaction *))real("sigaction"))(sig, a, old);
}

pid_t fork(void)
{
    pid_t pid = REAL(fork)();
    int i;

    if (pid == 0) {
        vt = NULL;
        keeps = 0;
    } else if (pid > 0 && vt != NULL) {
        for (i = 0; i < CHILDREN - 1 && child[i] != 0; i++)
            ;
        child[i] = pid;
    }
    return pid;
}

/* A read from the terminal that waits for VTIME. */
int tcsetattr(int fd, int how, const struct termios *t)
{
    if (fd >= 0 && fd < TTYS)
        quiet[fd] = !(t->c_lflag & ICANON) && t->c_cc[VMIN] == 0 ? t->c_cc[VTIME] * 100 : 0;
    return REAL(tcsetattr)(fd, how, t);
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

/* ---- a disk that is looked at ---- */
static const char *disk;        /* the directory */
static size_t ndisk;
static int disk_log = -1;
static long disk_n, disk_cut, full_at, full_n;
static char disk_fd[256];

static void disk_setup(void)
{
    static int done;
    const char *s = getenv("G2_DISK"), *p;
    int fd;

    if (done)
        return;
    done = 1;
    if (s == NULL || (p = strchr(s, ':')) == NULL)
        return;
    fd = ((int (*)(const char *, int, ...))real("open"))(p + 1, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
    disk_log = fcntl(fd, F_DUPFD_CLOEXEC, 220);
    close(fd);
    disk = s;
    ndisk = (size_t)(p - s);
    if ((s = getenv("G2_CUT")) != NULL)
        disk_cut = atol(s);
    if ((s = getenv("G2_FULL")) != NULL && (p = strchr(s, ':')) != NULL) {
        full_at = atol(s);
        full_n = atol(p + 1);
    }
}

/* Whether a path is on it. */
static int on_disk(const char *path)
{
    const char *p = strrchr(path, '/');

    disk_setup();
    return disk_log >= 0 && p != NULL && strncmp(path, disk, ndisk) == 0 && strncmp(p + 1, "gusd.", 5) != 0 &&
           strcmp(p + 1, "sock") != 0;
}

/* Something is about to be done to it. 1: there is no room for more. */
static int disk_next(void)
{
    if (++disk_n == disk_cut)
        die();
    return full_at != 0 && disk_n >= full_at && disk_n < full_at + full_n;
}

static void disk_note(const void *data, size_t n, const char *fmt, ...)
{
    static ssize_t (*w)(int, const void *, size_t);
    char s[9000];
    va_list ap;
    int k;

    if (w == NULL)
        w = REAL(write);
    va_start(ap, fmt);
    k = vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    if (w(disk_log, s, (size_t)k) != k || (n > 0 && w(disk_log, data, n) != (ssize_t)n))
        _exit(92);
}

static unsigned long file_no(int fd)
{
    static int (*f)(int, struct stat *);
    struct stat st;

    if (f == NULL)
        f = (int (*)(int, struct stat *))real("fstat");
    return f(fd, &st) == 0 ? (unsigned long)st.st_ino : 0;
}

int open(const char *path, int flags, ...)
{
    static int (*f)(const char *, int, ...);
    mode_t mode = 0;
    va_list ap;
    int fd, is, made;

    if (flags & O_CREAT) {
        va_start(ap, flags);
        mode = va_arg(ap, mode_t);
        va_end(ap);
    }
    if (f == NULL)
        f = (int (*)(const char *, int, ...))real("open");
    is = on_disk(path);
    made = is && (flags & O_CREAT) && access(path, F_OK) != 0;
    if (is && (made || (flags & O_TRUNC)) && disk_next() && made) {
        errno = ENOSPC;
        return -1;
    }
    fd = f(path, flags, mode);
    if (fd >= 0 && fd < 256)
        disk_fd[fd] = (char)is;
    if (is && fd >= 0)
        disk_note(NULL, 0, "O %d %d %lu %s\n", made, (flags & O_TRUNC) != 0, file_no(fd), path);
    return fd;
}

static int fd_on_disk(int fd)
{
    return fd >= 0 && fd < 256 && disk_fd[fd];
}

/* The same, and it takes its time. */
static int disk_turns(int fd)
{
    static int ms = -1;
    struct timespec t;

    if (!fd_on_disk(fd))
        return 0;
    if (ms < 0)
        ms = getenv("G2_SLOW") != NULL ? atoi(getenv("G2_SLOW")) : 0;
    t.tv_sec = ms / 1000;
    t.tv_nsec = ms % 1000 * 1000000L;
    if (ms > 0)
        nanosleep(&t, NULL);
    return 1;
}

int ftruncate(int fd, off_t size)
{
    int rc;

    if (fd_on_disk(fd))
        (void)disk_next();
    rc = REAL(ftruncate)(fd, size);
    if (rc == 0 && fd_on_disk(fd))
        disk_note(NULL, 0, "T %lu %ld\n", file_no(fd), (long)size);
    return rc;
}

int fsync(int fd)
{
    if (disk_turns(fd)) {
        (void)disk_next();
        disk_note(NULL, 0, "S %lu\n", file_no(fd));
        return 0;               /* this disk is a list; the real one need not turn */
    }
    return REAL(fsync)(fd);
}

/* G2_LOGIN=NAME: the account of this host that the program sees. */
char *getlogin(void)
{
    char *name = getenv("G2_LOGIN");

    return name != NULL ? name : REAL(getlogin)();
}

int unlink(const char *path)
{
    const int is = on_disk(path) && access(path, F_OK) == 0;
    int rc;

    if (is)
        (void)disk_next();
    rc = REAL(unlink)(path);
    if (is && rc == 0)
        disk_note(NULL, 0, "U %s\n", path);
    return rc;
}

int close(int fd)
{
    if (fd_on_disk(fd))
        disk_fd[fd] = 0;
    return REAL(close)(fd);
}

static ssize_t disk_write(int fd, const void *buf, size_t n)
{
    const int no_room = disk_next();
    const long at = (long)lseek(fd, 0, SEEK_CUR);
    ssize_t rc;

    if (no_room && (disk_n > full_at || n < 2)) {
        errno = ENOSPC;
        return -1;
    }
    /* What there is room for arrives. */
    rc = REAL(write)(fd, buf, no_room ? n / 2 : n);
    if (rc > 0)
        disk_note(buf, (size_t)rc, "W %lu %ld %ld\n", file_no(fd), at, (long)rc);
    return rc;
}

int rename(const char *from, const char *to)
{
    const int is = on_disk(to);
    int rc;

    if (is_doomed("rename", to, NULL))
        die();
    if (is)
        (void)disk_next();
    rc = REAL(rename)(from, to);
    if (is && rc == 0)
        disk_note(NULL, 0, "R %s\t%s\n", from, to);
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

/* Cycles to the next key of this line (splitmix64, so that seeds side by side
 * have nothing in common). */
static uint64_t gap_of(const struct line *l)
{
    uint64_t *s = &typist[l - shm->line], x;

    if (*s == 0 || l->gap < TYPED)
        return l->gap;
    x = *s += 0x9E3779B97F4A7C15ULL;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ x >> 27) * 0x94D049BB133111EBULL;
    return l->gap / 2 + (x ^ x >> 31) % l->gap;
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
    if (l == NULL) {
        if (vt != NULL && fd >= 0 && fd < TTYS && quiet[fd] != 0) {
            struct pollfd p = { fd, POLLIN, 0 };
            int r = vpoll(&p, 1, quiet[fd] * 1000000LL);

            if (r <= 0)
                return r;
        }
        (void)disk_turns(fd);
        return f(fd, buf, n);
    }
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
    while ((rc = f(fd, buf, n)) < 0 && errno == EAGAIN && l->in < l->sent) {
        struct timespec t = { 0, 20000 };
        nanosleep(&t, NULL);
        __sync_synchronize();
    }
    if (rc == 1) {
        l->next = shm->now + gap_of(l);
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
    if (disk_turns(fd))
        return disk_write(fd, buf, n);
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
