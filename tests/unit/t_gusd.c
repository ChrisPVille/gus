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
#include "../../src/gusd/gdpres.c"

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

/* ================= who is in a document ================= */

GdStore gd;
static struct { GdLink *to; LkMsg m; } sent[40];
static int nsent;

void gd_send(GdLink *l, LkMsg *m, struct GdDoc *doc)
{
    CHECK(doc == NULL);                 /* it is not taken back with a batch */
    sent[nsent].to = l;
    sent[nsent++].m = *m;
}

static GdDoc doc;
static GdLink link_of[4];
static GdChan chan[4];

static void comes(int slot, const char *user, int state)
{
    GdSlot *s = &doc.slot[slot];

    chan[slot].state = (u8)state;
    chan[slot].role = 3;
    link_of[slot].ch[5] = &chan[slot];
    link_of[slot].queued = 0;
    s->link = &link_of[slot];
    s->channel = 5;
    gus_strlcpy(s->user, user, sizeof s->user);
    s->mark = (u8)gd_mark(&doc, slot, user);
}

static void t_who(void)
{
    LkMsg m;

    comes(0, "bob", GD_C_LIVE);
    comes(1, "bertram", GD_C_LIVE);
    comes(2, "", GD_C_LIVE);
    CHECK_EQ(doc.slot[0].mark, 'B');
    CHECK_EQ(doc.slot[1].mark, 'C');    /* B is taken */
    CHECK_EQ(doc.slot[2].mark, 'A');
    CHECK_EQ(gd_mark(&doc, 3, "zoe"), 'Z');
    CHECK_EQ(gd_mark(&doc, 3, "7up"), '7');
    doc.slot[0].mark = '9';
    CHECK_EQ(gd_mark(&doc, 3, "9"), 'B');       /* round the end, past A */
    doc.slot[0].mark = 'B';
    CHECK_EQ(gd_mark(&doc, 0, "bob"), 'B');     /* his own does not count */

    /* One whose document is still on its way is told, and nobody is told of him. */
    comes(3, "dee", GD_C_OPEN);
    nsent = 0;
    gd_who_all(&doc, 3);
    CHECK_EQ(nsent, 3);
    CHECK(sent[0].to == &link_of[3] && sent[0].m.kind == LK_WHO);
    CHECK_EQ(sent[1].m.u.who.slot, 1);
    CHECK_EQ(sent[1].m.u.who.mark, 'C');
    CHECK_EQ(sent[1].m.channel, 5);
    nsent = 0;
    gd_who_all(&doc, 0);
    CHECK_EQ(nsent, 2);
    chan[3].state = GD_C_LIVE;
    nsent = 0;
    gd_who_tell(&doc, 3, 1);
    CHECK_EQ(nsent, 3);
    CHECK_EQ(sent[2].m.u.who.here, 1);

    /* A cursor goes to all but its own, and to nobody whose line is behind. */
    memset(&m, 0, sizeof m);
    m.kind = LK_PRESENCE;
    m.u.presence.slot = 77;
    nsent = 0;
    gd_presence(&doc, 1, &m);
    CHECK_EQ(nsent, 3);
    CHECK_EQ(sent[0].m.u.presence.slot, 1);
    CHECK_EQ(sent[0].m.channel, 5);
    link_of[0].queued = BEHIND + 1;
    chan[3].state = GD_C_OPEN;
    nsent = 0;
    gd_presence(&doc, 1, &m);
    CHECK_EQ(nsent, 1);
    CHECK(sent[0].to == &link_of[2]);

    doc.slot[3].link = NULL;
    nsent = 0;
    gd_who_tell(&doc, 3, 0);
    CHECK_EQ(nsent, 3);
    CHECK_EQ(sent[0].m.u.who.here, 0);
    CHECK_EQ(sent[0].m.u.who.slot, 3);
}

int main(int argc, char **argv)
{
    CHECK_EQ(os_init(argc, argv), GE_OK);
    GT_RUN(t_may);
    GT_RUN(t_who);
    GT_RUN(t_background);
    GT_RUN(t_signals);
    GT_RUN(t_files);
    GT_RUN(t_secret);
    os_shutdown();
    return GT_END();
}
