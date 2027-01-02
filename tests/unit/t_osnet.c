/* t_osnet.c -- the connections of gusos (os_net_*): both ends in this process,
 * over Unix sockets in the current directory, over the loopback address and
 * over a pseudo-terminal in the place of a serial line. On DOS: that there are
 * none. */
#include "user_tty.h"
#include "gus.h"
#include "gusos.h"
#include "guscore.h"
#include "gtest.h"

#ifdef GUS_UNIX
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <pwd.h>
#include <sys/time.h>

#define LONG_MS 30000UL         /* never waited for if all is well */
#define WAIT_MS 300             /* on the CMMC-68 poll() ends up to 120 ms early */

static u8 in[4096];
static char tcp[40];            /* an address of this machine nobody has */

static int wait_for(OsNet net, u8 want, u32 ms)
{
    OsNetWait w;

    w.net = net;
    w.want = want;
    w.got = 0xFF;
    if (os_net_wait(&w, 1, ms) != 1)
        return 0;
    return w.got;
}

/* Listens on a free port of the loopback address. The CMMC-68 gives itself that
 * address in the background after its start. */
static OsNet listen_tcp(void)
{
    static u16 port = 21000;
    const u32 t0 = os_ticks();
    OsNet at;
    int i;

    for (i = 0; i < 500; i++) {
        gus_fmt(tcp, sizeof tcp, "tcp:127.0.0.1:%u", port++);
        while ((at = os_net_listen(tcp)) == GE_NOTFOUND &&
               os_ticks() - t0 < 120000UL)
            os_sleep(200);
        if (at != GE_LOCKED)
            return at;
    }
    return GE_LOCKED;
}

/* Both ends of a connection: [0] has connected, [1] was accepted. */
static int two(OsNet at, const char *addr, OsNet *end)
{
    CHECK_EQ(os_net_accept(at), GE_NOTFOUND);
    CHECK_EQ(wait_for(at, OS_NET_READ, 0), 0);
    end[0] = os_net_connect(addr);
    CHECK(end[0] >= 0);
    CHECK_EQ(wait_for(at, OS_NET_READ, LONG_MS), OS_NET_READ);
    end[1] = os_net_accept(at);
    CHECK(end[1] >= 0);
    CHECK_EQ(os_net_accept(at), GE_NOTFOUND);
    CHECK_EQ(wait_for(end[0], OS_NET_WRITE, LONG_MS), OS_NET_WRITE);
    return end[0] >= 0 && end[1] >= 0;
}

static int says(OsNet net, const char *s)
{
    return os_net_write(net, (const u8 *)s, (u16)strlen(s)) == (i16)strlen(s);
}

/* The next bytes are s, in whatever pieces they come. */
static int hears(OsNet net, const char *s)
{
    const u16 n = (u16)strlen(s);
    u16 have = 0;
    i16 r;

    while (have < n) {
        if (!wait_for(net, OS_NET_READ, LONG_MS))
            return 0;
        r = os_net_read(net, in + have, (u16)(n - have));
        if (r < 0)
            return 0;
        have = (u16)(have + r);
    }
    return memcmp(in, s, n) == 0;
}

/* What read gives when something or the end has come. */
static i16 next(OsNet net)
{
    CHECK_EQ(wait_for(net, OS_NET_READ, LONG_MS), OS_NET_READ);
    return os_net_read(net, in, sizeof in);
}

/* Writes to somebody who has gone, until it is told. */
static i16 write_gone(OsNet net)
{
    const u32 t0 = os_ticks();
    i16 r;

    while ((r = os_net_write(net, (const u8 *)"x", 1)) >= 0 &&
           os_ticks() - t0 < LONG_MS)
        os_sleep(10);
    return r;
}

static void test_addresses(void)
{
    static const struct { const char *addr; int r; } bad[] = {
        { "", GE_UNSUPPORTED }, { "udp:127.0.0.1", GE_UNSUPPORTED },
        { "/var/gus/sock", GE_UNSUPPORTED }, { "unix:", GE_RANGE },
        { "unix:nosuch/sock", GE_NOTFOUND }, { "tcp:", GE_RANGE },
        { "tcp::4870", GE_RANGE }, { "tcp:127.0.0.1:", GE_RANGE },
        { "tcp:127.0.0.1:0", GE_RANGE }, { "tcp:127.0.0.1:65536", GE_RANGE },
        { "tcp:127.0.0.1:4294967297", GE_RANGE },
        { "tcp:127.0.0.1:21x", GE_RANGE }, { "tcp:127.0.0", GE_RANGE },
        { "tcp:127.0.0.256:21", GE_RANGE }, { "tcp:mill:21", GE_RANGE },
        { "tcp:127.000.000.000.000.001:21", GE_RANGE },
        { "tty:/dev/null", GE_RANGE }, { "tty::9600", GE_RANGE },
        { "tty:/dev/null:", GE_RANGE }, { "tty:/dev/null:fast", GE_RANGE },
        { "tty:nosuch:9600", GE_NOTFOUND },
        { "tty:/dev/null:9600", GE_NOTFOUND }
    };
    char lengthy[300];
    size_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        if (os_net_listen(bad[i].addr) != bad[i].r ||
            os_net_connect(bad[i].addr) != bad[i].r)
            printf("address \"%s\"\n", bad[i].addr);
        CHECK_EQ(os_net_listen(bad[i].addr), bad[i].r);
        CHECK_EQ(os_net_connect(bad[i].addr), bad[i].r);
    }
    memset(lengthy, 'a', sizeof lengthy);
    memcpy(lengthy, "unix:", 5);
    lengthy[sizeof lengthy - 1] = 0;
    CHECK_EQ(os_net_listen(lengthy), GE_TOOBIG);
    CHECK_EQ(os_net_connect(lengthy), GE_TOOBIG);
    memcpy(lengthy, "tty:", 4);
    strcpy(lengthy + 200, ":9600");
    CHECK_EQ(os_net_connect(lengthy), GE_TOOBIG);
    /* What is not open. */
    CHECK_EQ(os_net_accept(-1), GE_IO);
    CHECK_EQ(os_net_read(-1, in, 1), GE_EOF);
    CHECK_EQ(os_net_write(-1, in, 1), GE_EOF);
    os_net_close(-1);
}

/* The same for both kinds of sockets. */
static void ends(OsNet at, const char *addr)
{
    OsNet e[2];
    int i;

    for (i = 0; i < 2; i++) {           /* either side closes */
        if (!two(at, addr, e))
            return;
        CHECK_EQ(os_net_read(e[0], in, 10), 0);
        CHECK_EQ(os_net_read(e[1], in, 10), 0);
        CHECK(says(e[0], "first ") && says(e[0], "second"));
        CHECK(hears(e[1], "first second"));
        CHECK(says(e[1], "answer"));
        CHECK(hears(e[0], "ans"));      /* a part; the rest stays */
        CHECK(hears(e[0], "wer"));
        CHECK_EQ(os_net_read(e[0], in, 10), 0);
        CHECK_EQ(os_net_read(e[0], in, 0), 0);
        CHECK_EQ(os_net_write(e[0], in, 0), 0);
        /* What was written before the end still arrives. */
        CHECK(says(e[i], "last"));
        os_net_close(e[i]);
        CHECK(hears(e[1 - i], "last"));
        CHECK_EQ(next(e[1 - i]), GE_EOF);
        CHECK_EQ(next(e[1 - i]), GE_EOF);
        CHECK(write_gone(e[1 - i]) < 0);        /* and no signal ends us */
        os_net_close(e[1 - i]);
    }

    /* Closed before it was accepted: what it said is there, then the end, or
     * nobody has come at all. */
    e[0] = os_net_connect(addr);
    CHECK_EQ(wait_for(at, OS_NET_READ, LONG_MS), OS_NET_READ);
    CHECK(says(e[0], "hasty"));
    os_net_close(e[0]);
    e[1] = os_net_accept(at);
    if (e[1] != GE_NOTFOUND) {
        CHECK(hears(e[1], "hasty"));
        CHECK_EQ(next(e[1]), GE_EOF);
        os_net_close(e[1]);
    }

    /* Closed with something unread: the other side learns that it is over. */
    if (!two(at, addr, e))
        return;
    CHECK(says(e[0], "unread"));
    CHECK_EQ(wait_for(e[1], OS_NET_READ, LONG_MS), OS_NET_READ);
    os_net_close(e[1]);
    CHECK_EQ(next(e[0]), GE_EOF);
    CHECK(write_gone(e[0]) < 0);
    CHECK(wait_for(e[0], OS_NET_WRITE, LONG_MS) != 0);
    os_net_close(e[0]);
}

/* Byte i of a long stream. */
static u8 byte_at(u32 i)
{
    return (u8)(i ^ (i >> 8) ^ (i >> 15));
}

static void full(OsNet at, const char *addr)
{
    OsNet e[2];
    u32 sent = 0, got = 0, t;
    u16 i, n;
    i16 r = 0;
    int parts = 0;

    if (!two(at, addr, e))
        return;
    /* Until it takes no more; over TCP some of it is still on its way then. */
    do {
        for (;;) {
            n = (u16)(1000 + sent % 97);
            for (i = 0; i < n; i++)
                in[i] = byte_at(sent + i);
            r = os_net_write(e[0], in, n);
            if (r <= 0)
                break;
            parts += r < (i16)n;
            sent += (u32)r;
        }
        CHECK_EQ(r, 0);
    } while (sent < 50000000UL && wait_for(e[0], OS_NET_WRITE, WAIT_MS));
    CHECK(sent > 1000);
    t = os_ticks();
    CHECK_EQ(wait_for(e[0], OS_NET_WRITE, WAIT_MS), 0);
    CHECK(os_ticks() - t >= WAIT_MS / 2);
    /* The other direction is free. */
    CHECK(says(e[1], "slow down"));
    CHECK(hears(e[0], "slow down"));
    /* There is room again when enough was read, and every byte comes once. */
    while (got < sent && wait_for(e[1], OS_NET_READ, LONG_MS)) {
        r = os_net_read(e[1], in, sizeof in);
        CHECK(r > 0);
        if (r <= 0)
            break;
        for (i = 0; i < (u16)r && in[i] == byte_at(got + i); i++)
            ;
        CHECK_EQ(i, r);
        got += (u32)r;
    }
    CHECK_EQ(got, sent);
    CHECK_EQ(wait_for(e[0], OS_NET_WRITE, LONG_MS), OS_NET_WRITE);
    printf("  %s: %ld bytes wait in a full queue, %d times a part was taken\n",
           addr, (long)sent, parts);

    /* The reader goes while the queue is full: who waits for room is told. */
    while (os_net_write(e[0], in, 1000) > 0)
        ;
    os_net_close(e[1]);
    CHECK(wait_for(e[0], OS_NET_WRITE, LONG_MS) != 0);
    CHECK(write_gone(e[0]) < 0);
    os_net_close(e[0]);
}

static void test_unix(void)
{
    static const char addr[] = "unix:sock";
    OsNet at, e[2];
    OsStat st;
    OsFile f;

    CHECK_EQ(os_net_connect(addr), GE_NOTFOUND);
    at = os_net_listen(addr);
    CHECK(at >= 0);
    ends(at, addr);
    full(at, addr);
    /* It is in use: a second server does not take it away. */
    CHECK_EQ(os_net_listen(addr), GE_LOCKED);
    os_net_close(os_net_accept(at));    /* the look whether it is */
    /* A connection that is closed does not take the name away; who listens does,
     * and who was not accepted yet learns of it. */
    CHECK(two(at, addr, e));
    os_net_close(e[1]);
    os_net_close(e[0]);
    CHECK_EQ(os_stat("sock", &st), GE_OK);
    e[0] = os_net_connect(addr);
    CHECK(e[0] >= 0);
    os_net_close(at);
    CHECK_EQ(next(e[0]), GE_EOF);
    os_net_close(e[0]);
    CHECK_EQ(os_stat("sock", &st), GE_NOTFOUND);

    /* A program that was killed leaves the name behind. */
    at = os_net_listen(addr);
    close(os_net_fd(at));
    CHECK_EQ(os_stat("sock", &st), GE_OK);
    CHECK_EQ(os_net_connect(addr), GE_NOTFOUND);
    at = os_net_listen(addr);
    CHECK(at >= 0);
    CHECK(two(at, addr, e));
    os_net_close(e[0]);
    os_net_close(e[1]);
    /* The name has gone to somebody else since: it stays. */
    CHECK_EQ(os_remove("sock"), GE_OK);
    e[0] = os_net_listen(addr);
    CHECK(e[0] >= 0);
    os_net_close(at);
    CHECK_EQ(os_stat("sock", &st), GE_OK);
    os_net_close(os_net_accept(e[0]));
    os_net_close(e[0]);

    /* A file is no old socket. */
    f = os_open("plain", OS_WR | OS_CREATE);
    CHECK(f >= 0);
    os_close(f);
    CHECK_EQ(os_net_listen("unix:plain"), GE_EXISTS);
    CHECK_EQ(os_stat("plain", &st), GE_OK);
    CHECK_EQ(os_net_connect("unix:plain"), GE_NOTFOUND);
}

static void test_tcp(void)
{
    OsNet at = listen_tcp(), e[2];
    i16 r = 0;

    CHECK(at >= 0);
    if (at < 0)
        return;
    ends(at, tcp);
    full(at, tcp);
    CHECK_EQ(os_net_listen(tcp), GE_LOCKED);
    /* Started again at once, with connections that have just ended. */
    CHECK(two(at, tcp, e));
    os_net_close(at);
    os_net_close(e[1]);
    CHECK_EQ(next(e[0]), GE_EOF);
    os_net_close(e[0]);
    at = os_net_listen(tcp);
    CHECK(at >= 0);
    os_net_close(at);
    /* Nobody listens: told at once, or when the answer comes. */
    e[0] = os_net_connect(tcp);
    if (e[0] >= 0) {
        CHECK(wait_for(e[0], OS_NET_WRITE, LONG_MS) != 0);
        r = os_net_write(e[0], in, 1);
        CHECK(os_net_write(e[0], in, 1) < 0);
        os_net_close(e[0]);
        e[0] = r;
    }
    CHECK_EQ(e[0], GE_NOTFOUND);
    /* The port that needs not be said. */
    at = os_net_listen("tcp:127.0.0.1");
    CHECK(at >= 0 || at == GE_LOCKED);
    if (at >= 0)
        CHECK_EQ(os_net_listen("tcp:127.0.0.1:4870"), GE_LOCKED);
    os_net_close(at);
}

static void test_several(void)
{
    static const char addr[] = "unix:many";
    static OsNetWait many[OS_NET_WAITS + 1];
    OsNetWait w[6];
    OsNet a[2], b[2], at = os_net_listen(addr);
    u32 t;
    int i;

    CHECK(at >= 0);
    if (!two(at, addr, a) || !two(at, addr, b))
        return;
    for (i = 0; i < 6; i++) {
        w[i].want = OS_NET_READ;
        w[i].got = 0xFF;
    }
    w[0].net = at;
    w[1].net = a[1];
    w[2].net = b[1];
    w[3].net = -1;
    w[4].net = a[0];
    w[5].net = b[0];
    t = os_ticks();
    CHECK_EQ(os_net_wait(w, 6, WAIT_MS), 0);
    CHECK(os_ticks() - t >= WAIT_MS / 2);
    for (i = 0; i < 6; i++)
        CHECK_EQ(w[i].got, 0);
    CHECK_EQ(os_net_wait(w, 6, 0), 0);
    CHECK_EQ(os_net_wait(NULL, 0, 20), 0);      /* only the time */

    CHECK(says(b[0], "b"));
    CHECK_EQ(os_net_wait(w, 6, OS_NET_EVER), 1);
    CHECK_EQ(w[2].got, OS_NET_READ);
    CHECK(says(a[0], "a"));
    w[4].want = OS_NET_READ | OS_NET_WRITE;
    CHECK_EQ(os_net_wait(w, 6, LONG_MS), 3);
    CHECK_EQ(w[0].got, 0);
    CHECK_EQ(w[1].got, OS_NET_READ);
    CHECK_EQ(w[2].got, OS_NET_READ);
    CHECK_EQ(w[3].got, 0);
    CHECK_EQ(w[4].got, OS_NET_WRITE);
    CHECK_EQ(w[5].got, 0);
    w[4].want = OS_NET_READ;
    CHECK(hears(a[1], "a") && hears(b[1], "b"));
    CHECK_EQ(os_net_wait(w, 6, 0), 0);

    /* One that is gone, of which nothing is wanted, does not end the wait. */
    os_net_close(a[1]);
    w[1].net = -1;
    CHECK_EQ(os_net_wait(w, 6, LONG_MS), 1);
    CHECK_EQ(w[4].got, OS_NET_READ);
    w[4].want = 0;
    t = os_ticks();
    CHECK_EQ(os_net_wait(w, 6, WAIT_MS), 0);
    CHECK(os_ticks() - t >= WAIT_MS / 2);
    os_net_close(a[0]);
    os_net_close(b[0]);
    os_net_close(b[1]);

    for (i = 0; i <= OS_NET_WAITS; i++) {
        many[i].net = at;
        many[i].want = OS_NET_READ;
    }
    CHECK_EQ(os_net_wait(many, OS_NET_WAITS, 0), 0);
    CHECK_EQ(os_net_wait(many, OS_NET_WAITS + 1, 0), GE_TOOBIG);
    os_net_close(at);
}

/* Whose program has connected (os_net_peer()). The library of the CMMC-68 does not
 * know the accounts of the small system image: root and nobody are there. */
static void test_peer(void)
{
    static const char addr[] = "unix:door";
    const struct passwd *pw = getpwuid(geteuid());
    const mode_t mask = umask(077);
    OsNet at = os_net_listen(addr), e[2];
    struct stat sb;
    char name[64], own[64];
    u32 uid = 0xFFFFFFFFUL;

    umask(mask);
    CHECK_EQ(stat("door", &sb), 0);
    CHECK_EQ(sb.st_mode & 0777, 0666);
    strcpy(own, geteuid() == 0 ? "root" : pw != NULL ? pw->pw_name : "");
    if (!two(at, addr, e))
        return;
    CHECK_EQ(os_net_peer(e[1], &uid, name, sizeof name),
             own[0] ? GE_OK : GE_NOTFOUND);
    CHECK_EQ(uid, geteuid());
    CHECK_STR(name, own);
    printf("  the account here: %s, %ld\n", name, (long)uid);
    if (own[0]) {
        CHECK_EQ(os_net_peer(e[1], &uid, name, (u16)strlen(own)), GE_TOOBIG);
        CHECK_STR(name, "");
        CHECK_EQ(os_net_peer(e[1], &uid, name, (u16)(strlen(own) + 1)), GE_OK);
        CHECK_STR(name, own);
    }
    os_net_close(e[0]);                 /* known also when he has gone */
    uid = 0xFFFFFFFFUL;
    os_net_peer(e[1], &uid, name, sizeof name);
    CHECK_EQ(uid, geteuid());
    os_net_close(e[1]);
    CHECK_EQ(os_net_peer(at, &uid, name, sizeof name), GE_UNSUPPORTED);
    CHECK_EQ(os_net_peer(-1, &uid, name, sizeof name), GE_UNSUPPORTED);

#ifndef GUS_HOST
    /* Somebody else, as the test is root there: it is his account, not that of
     * the server, and the socket is open to him. */
    CHECK_EQ(geteuid(), 0);
    if (geteuid() == 0) {
        CHECK_EQ(seteuid(32767), 0);
        e[0] = os_net_connect(addr);
        CHECK_EQ(seteuid(0), 0);
        CHECK(e[0] >= 0);
        e[1] = os_net_accept(at);
        CHECK_EQ(os_net_peer(e[1], &uid, name, sizeof name), GE_OK);
        CHECK_EQ(uid, 32767);
        CHECK_STR(name, "nobody");
        os_net_close(e[0]);
        os_net_close(e[1]);
        CHECK_EQ(seteuid(54321), 0);    /* nobody's number */
        e[0] = os_net_connect(addr);
        CHECK_EQ(seteuid(0), 0);
        e[1] = os_net_accept(at);
        CHECK_EQ(os_net_peer(e[1], &uid, name, sizeof name), GE_NOTFOUND);
        CHECK_EQ(uid, 54321UL);
        os_net_close(e[0]);
        os_net_close(e[1]);
    }
#endif
    os_net_close(at);

    at = listen_tcp();
    if (at >= 0 && two(at, tcp, e)) {
        CHECK_EQ(os_net_peer(e[1], &uid, name, sizeof name), GE_UNSUPPORTED);
        os_net_close(e[0]);
        os_net_close(e[1]);
    }
    os_net_close(at);
}

#ifdef GUS_HOST
/* Linux tells of an end with POLLHUP alone if the queue is full: who waits for
 * room must learn of it, and who only reads from a terminal, too. */
static void test_hangup(void)
{
    OsNet e[2], at = os_net_listen("unix:hang");
    int tty, cable;

    if (!two(at, "unix:hang", e))
        return;
    memset(in, 0, sizeof in);
    while (os_net_write(e[0], in, 1000) > 0)
        ;
    CHECK_EQ(wait_for(e[0], OS_NET_WRITE, 0), 0);
    CHECK_EQ(shutdown(os_net_fd(e[1]), SHUT_RDWR), 0);
    CHECK_EQ(wait_for(e[0], OS_NET_WRITE, LONG_MS), OS_NET_WRITE);
    CHECK_EQ(os_net_write(e[0], in, 1), GE_EOF);
    os_net_close(e[0]);
    os_net_close(e[1]);
    os_net_close(at);

    cable = ut_pair(&tty);
    CHECK(cable >= 0);
    CHECK_EQ(wait_for(cable, OS_NET_READ, 0), 0);
    close(tty);
    CHECK_EQ(wait_for(cable, OS_NET_READ, LONG_MS), OS_NET_READ);
    close(cable);
}
#endif

static volatile sig_atomic_t rang;

static void ring(int sig)
{
    (void)sig;
    rang = 1;
}

/* A signal ends the wait, which then has nothing to tell. */
static void test_signal(void)
{
    OsNetWait w;
    struct sigaction sa, old;
    struct itimerval it;

    w.net = os_net_listen("unix:bell");
    CHECK(w.net >= 0);
    w.want = OS_NET_READ;
    w.got = 0xFF;
    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = ring;
    sigaction(SIGALRM, &sa, &old);
    memset(&it, 0, sizeof it);
    it.it_value.tv_usec = 200000;
    it.it_interval.tv_usec = 200000;    /* again, if it came too early */
    setitimer(ITIMER_REAL, &it, NULL);
    CHECK_EQ(os_net_wait(&w, 1, OS_NET_EVER), 0);
    it.it_value.tv_usec = it.it_interval.tv_usec = 0;
    setitimer(ITIMER_REAL, &it, NULL);
    CHECK(rang);
    CHECK_EQ(w.got, 0);
    sigaction(SIGALRM, &old, NULL);
    os_net_close(w.net);
}

/* What comes over a connection ends the wait for a key (os_wake_add()). */
static void test_wake(void)
{
    OsNet e[2], at = os_net_listen("unix:wake");
    u8 key[8];
    u32 t;

    if (!two(at, "unix:wake", e))
        return;
    CHECK_EQ(ut_open(), GE_OK);
    CHECK_EQ(os_wake_add(os_net_fd(e[0])), GE_OK);
    CHECK_EQ(os_tty_read(key, sizeof key, 100), 0);
    CHECK(!os_woke());
    CHECK(says(e[1], "come"));
    t = os_ticks();
    CHECK_EQ(os_tty_read(key, sizeof key, 20000), 0);
    CHECK(os_woke());
    CHECK(os_ticks() - t < 10000);
    CHECK(hears(e[0], "come"));
    CHECK_EQ(os_tty_read(key, sizeof key, 100), 0);
    CHECK(!os_woke());
    CHECK(ut_type("k"));
    CHECK_EQ(os_tty_read(key, sizeof key, 20000), 1);
    os_net_close(e[1]);                 /* so does its end */
    CHECK_EQ(os_tty_read(key, sizeof key, 20000), 0);
    CHECK(os_woke());
    os_wake_remove(os_net_fd(e[0]));
    os_net_close(e[0]);
    os_net_close(at);
    ut_close();
}

/* The name of a terminal. ttyname() of the CMMC-68 tells one that is not there
 * (/dev/pts/0) for the old kind of pseudo-terminals. */
static const char *name_of(int tty)
{
    static char old[] = "/dev/ttypX";
    const char *s = ttyname(tty);
    struct stat is, sb;
    int i;

    if (s != NULL && access(s, F_OK) == 0)
        return s;
    for (i = 0; i < 16; i++) {
        old[9] = "0123456789abcdef"[i];
        if (fstat(tty, &is) == 0 && stat(old, &sb) == 0 &&
            is.st_rdev == sb.st_rdev)
            return old;
    }
    return "nosuch";
}

static int cable_says(int cable, const char *s)
{
    return write(cable, s, strlen(s)) == (ssize_t)strlen(s);
}

static int cable_hears(int cable, const char *s)
{
    const u32 t0 = os_ticks();
    size_t have = 0;
    ssize_t r;

    while (have < strlen(s) && os_ticks() - t0 < LONG_MS) {
        r = read(cable, in + have, strlen(s) - have);
        if (r > 0)
            have += (size_t)r;
        else
            os_sleep(10);
    }
    if (have < strlen(s))
        return 0;
    return memcmp(in, s, have) == 0;
}

static void test_tty(void)
{
    char addr[80];
    OsSerInfo info;
    OsNetWait w[2];
    OsNet at, net;
    int tty, cable = ut_pair(&tty);

    CHECK(cable >= 0);
    if (cable < 0)
        return;
    fcntl(cable, F_SETFL, O_NONBLOCK);
    gus_fmt(addr, sizeof addr, "tty:%s:9600", name_of(tty));
    at = os_net_listen(addr);
    CHECK(at >= 0);
    if (at < 0)
        return;
    CHECK_EQ(os_net_listen(addr), GE_BUSY);     /* there is one line */
    CHECK_EQ(os_net_connect(addr), GE_BUSY);
    /* The first byte is a connection, and there is only one. */
    CHECK_EQ(os_net_accept(at), GE_NOTFOUND);
    CHECK_EQ(wait_for(at, OS_NET_READ, 50), 0);
    CHECK(cable_says(cable, "hello"));
    CHECK_EQ(wait_for(at, OS_NET_READ, LONG_MS), OS_NET_READ);
    net = os_net_accept(at);
    CHECK(net >= 0 && net != at);
    CHECK_EQ(os_net_accept(at), GE_NOTFOUND);
    w[0].net = at;
    w[1].net = net;
    w[0].want = w[1].want = OS_NET_READ;
    CHECK_EQ(os_net_wait(w, 2, LONG_MS), 1);    /* they are for him */
    CHECK_EQ(w[0].got, 0);
    CHECK_EQ(w[1].got, OS_NET_READ);
    CHECK(hears(net, "hello"));
    CHECK_EQ(os_net_read(net, in, 10), 0);
    CHECK(says(net, "\021raw\r\n\377"));
    CHECK(cable_hears(cable, "\021raw\r\n\377"));
    {
        char name[8];
        u32 uid;

        CHECK_EQ(os_net_peer(net, &uid, name, sizeof name), GE_UNSUPPORTED);
    }
    /* After its end the next one can come. */
    os_net_close(net);
    CHECK_EQ(wait_for(at, OS_NET_READ, 50), 0);
    CHECK(cable_says(cable, "again"));
    CHECK_EQ(wait_for(at, OS_NET_READ, LONG_MS), OS_NET_READ);
    net = os_net_accept(at);
    CHECK(hears(net, "again"));
    os_net_close(at);                   /* the connection still has the line */
    CHECK(says(net, "on"));
    CHECK(cable_hears(cable, "on"));
    os_net_close(net);
    os_ser_info(&info);
    CHECK_EQ(info.open, 0);

    net = os_net_connect(addr);
    CHECK(net >= 0);
    CHECK_EQ(wait_for(net, OS_NET_WRITE, LONG_MS), OS_NET_WRITE);
    CHECK(says(net, "client"));
    CHECK(cable_hears(cable, "client"));
    CHECK(cable_says(cable, "server"));
    CHECK(hears(net, "server"));
    os_net_close(net);

    /* The other end goes. */
    at = os_net_listen(addr);
    CHECK(cable_says(cable, "x"));
    CHECK_EQ(wait_for(at, OS_NET_READ, LONG_MS), OS_NET_READ);
    net = os_net_accept(at);
    CHECK(hears(net, "x"));
    close(tty);
    close(cable);
    CHECK_EQ(next(net), GE_EOF);
    CHECK_EQ(os_net_read(net, in, 1), GE_EOF);
    os_net_close(net);
    CHECK_EQ(wait_for(at, OS_NET_READ, LONG_MS), OS_NET_READ);
    CHECK_EQ(os_net_accept(at), GE_EOF);
    os_net_close(at);
}

#else

static void test_none(void)
{
    static const char *const addr[] = {
        "unix:sock", "tcp:127.0.0.1", "tty:COM1:9600"
    };
    OsNetWait w;
    char name[8];
    u32 uid;
    u8 c = 0;
    int i;

    for (i = 0; i < 3; i++) {
        CHECK_EQ(os_net_listen(addr[i]), GE_UNSUPPORTED);
        CHECK_EQ(os_net_connect(addr[i]), GE_UNSUPPORTED);
    }
    w.net = 0;
    w.want = OS_NET_READ;
    CHECK_EQ(os_net_accept(0), GE_UNSUPPORTED);
    CHECK_EQ(os_net_peer(0, &uid, name, sizeof name), GE_UNSUPPORTED);
    CHECK_EQ(os_net_read(0, &c, 1), GE_UNSUPPORTED);
    CHECK_EQ(os_net_write(0, &c, 1), GE_UNSUPPORTED);
    CHECK_EQ(os_net_wait(&w, 1, OS_NET_EVER), GE_UNSUPPORTED);
    os_net_close(0);
}
#endif

int main(int argc, char **argv)
{
    CHECK_EQ(os_init(argc, argv), GE_OK);
#ifdef GUS_UNIX
    signal(SIGPIPE, SIG_DFL);           /* os_init() has it ignored */
    GT_RUN(test_addresses);
    GT_RUN(test_unix);
    GT_RUN(test_tcp);
    GT_RUN(test_several);
    GT_RUN(test_peer);
#ifdef GUS_HOST
    GT_RUN(test_hangup);
#endif
    GT_RUN(test_signal);
    GT_RUN(test_wake);
    GT_RUN(test_tty);
#else
    GT_RUN(test_none);
#endif
    os_shutdown();
    return GT_END();
}
