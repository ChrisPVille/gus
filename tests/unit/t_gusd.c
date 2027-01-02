/* t_gusd.c -- what the workgroup server has that needs no second program: who may do
 * what over which link, and what gusos gives a program without a terminal. The rest is
 * tested by tests/link/link.py. */
#define _XOPEN_SOURCE 700       /* kill, getsid */
#include "gus.h"
#include "gusos.h"
#include "guscore.h"
#include "gtest.h"

#include "../../src/gusd/gusd.h"
#include "../../src/gusd/gdrule.c"

#include <signal.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>

/* Every link there can be: of this machine or not, root, the server's account and
 * another one, logged in or not, administering or not. */
static void t_may(void)
{
    static const u32 uids[] = { 0, 100, 200 };
    int local, u, in, admin, want;

    for (local = 0; local < 2; local++)
        for (u = 0; u < 3; u++)
            for (in = 0; in < 2; in++)
                for (admin = 0; admin < 2; admin++) {
                    const int flags = admin ? LK_AUTH_ADMIN : 0;

                    CHECK_EQ(gd_may(LK_PASSWORD, local, uids[u], 100, in, flags),
                             GE_UNSUPPORTED);
                    want = local && (u < 2 || (in && admin)) ? GE_OK : GE_PERM;
                    CHECK_EQ(gd_may(LK_ADMIN, local, uids[u], 100, in, flags), want);
                    CHECK_EQ(gd_may(LK_LIST, local, uids[u], 100, in, flags),
                             in ? GE_OK : GE_PERM);
                }
}

static int ready(OsNet n, u32 ms)
{
    OsNetWait w;

    w.net = n;
    w.want = OS_NET_READ;
    w.got = 0;
    return os_net_wait(&w, 1, ms) == 1;
}

static void t_signals(void)
{
    const OsNet n = os_srv_signals();

    CHECK(n >= 0);
    CHECK_EQ(os_srv_signals(), n);
    CHECK_EQ(os_srv_caught(), 0);
    CHECK(!ready(n, 0));
    /* One that came before the wait is not missed. */
    kill(getpid(), SIGTERM);
    CHECK(ready(n, 30000));
    CHECK_EQ(os_srv_caught(), OS_SRV_STOP);
    CHECK(!ready(n, 0));
    kill(getpid(), SIGHUP);
    CHECK(ready(n, 30000));
    kill(getpid(), SIGINT);
    CHECK_EQ(os_srv_caught(), OS_SRV_AGAIN | OS_SRV_STOP);
    /* These say nothing and end nothing. */
    kill(getpid(), SIGPIPE);
    kill(getpid(), SIGXFSZ);
    CHECK_EQ(os_srv_caught(), 0);
}

static void t_files(void)
{
    struct stat st;
    OsFile f;

    os_srv_private();
    f = os_open("mine", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    os_close(f);
    CHECK_EQ(stat("mine", &st), 0);
    CHECK_EQ(st.st_mode & 0777, 0600);
    CHECK_EQ(os_mkdir("store"), GE_OK);
    CHECK_EQ(os_srv_searchable("store"), GE_OK);
    CHECK_EQ(stat("store", &st), 0);
    CHECK_EQ(st.st_mode & 0777, 0711);
    CHECK_EQ(os_srv_searchable("no such"), GE_NOTFOUND);
    CHECK_EQ(os_srv_uid(), (long)geteuid());
}

static int secret(const char *given, char *buf, u16 size)
{
    int p[2], rc;
    const int was = dup(0);

    if (pipe(p) != 0 || was < 0)
        return GE_IO;
    if (write(p[1], given, strlen(given)) < 0)
        return GE_IO;
    close(p[1]);
    dup2(p[0], 0);
    close(p[0]);
    rc = os_srv_secret("?", buf, size);
    dup2(was, 0);
    close(was);
    return rc;
}

static void t_secret(void)
{
    char buf[8];

    CHECK_EQ(secret("open\nmore\n", buf, sizeof buf), 4);
    CHECK_STR(buf, "open");
    CHECK_EQ(secret("no end", buf, sizeof buf), 6);
    CHECK_EQ(secret("\n", buf, sizeof buf), 0);
    CHECK_EQ(secret("", buf, sizeof buf), GE_EOF);
    CHECK_EQ(secret("1234567\n", buf, sizeof buf), 7);
    CHECK_EQ(secret("12345678\n", buf, sizeof buf), GE_TOOBIG);
}

/* The one that goes on is another process, in a session of its own. */
static void t_background(void)
{
    int p[2], rc, status;
    long id[2];

    CHECK_EQ(pipe(p), 0);
    rc = os_srv_background();
    if (rc == 0) {
        id[0] = (long)getpid();
        id[1] = (long)getsid(0);
        _exit(write(p[1], id, sizeof id) == (ssize_t)sizeof id ? 0 : 1);
    }
    CHECK_EQ(rc, 1);
    CHECK_EQ(read(p[0], id, sizeof id), (long)sizeof id);
    CHECK(id[0] != (long)getpid());
    CHECK_EQ(id[0], id[1]);
    CHECK(wait(&status) > 0 && status == 0);
    close(p[0]);
    close(p[1]);
}

int main(int argc, char **argv)
{
    CHECK_EQ(os_init(argc, argv), GE_OK);
    GT_RUN(t_may);
    GT_RUN(t_background);
    GT_RUN(t_signals);
    GT_RUN(t_files);
    GT_RUN(t_secret);
    os_shutdown();
    return GT_END();
}
