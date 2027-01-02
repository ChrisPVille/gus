/* gdloop.c -- the loop of the workgroup server (docs/phase3/server.md, 4.1): one
 * wait for everything, then read, keep, send, and one piece of other work.
 * With nothing to do it makes no system call. */
#include "gusd.h"
#include "guscore.h"
#include "ca_rule.h"
#include <string.h>

static OsNet at[GD_LISTEN];
static OsNet signals;
static u8 caught;                   /* there was a signal */
static u8 full;                     /* no room for another link: nobody is accepted */

static int count(void)
{
    int i, n = 0;

    for (i = 0; i < GD_LINKS_MAX; i++)
        n += gd_links[i] != NULL;
    return n;
}

static int listen_all(void)
{
    int i;

    for (i = 0; i < GD_LISTEN; i++)
        at[i] = -1;
    for (i = 0; i < gd.set.nlisten; i++) {
        at[i] = os_net_listen(gd.set.listen[i]);
        if (at[i] < 0) {
            gd_log("cannot listen at %s: %s", gd.set.listen[i], gd_why(at[i]));
            return at[i];
        }
        gd_log("listening at %s", gd.set.listen[i]);
    }
    return GE_OK;
}

static void listen_end(void)
{
    int i;

    for (i = 0; i < GD_LISTEN; i++)
        if (at[i] >= 0)
            os_net_close(at[i]);
}

/* Waits at most so long. Returns whether anything came. */
static int wait(u32 ms, int reading)
{
    /* Only links that are there: an entry costs the system something each turn. */
    static OsNetWait w[GD_LISTEN + 1 + GD_LINKS_MAX];
    static GdLink *who[GD_LINKS_MAX];
    GdLink *l;
    OsNet net;
    u16 n = 0;
    int i, k, links = 0, any = 0;

    caught = 0;
    full = count() >= gd.set.links ? 1 : full;
    w[n].net = signals;
    w[n++].want = OS_NET_READ;
    for (i = 0; i < GD_LISTEN; i++) {
        w[n].net = at[i];
        w[n++].want = !full && reading ? OS_NET_READ : 0;
    }
    for (i = 0; i < GD_LINKS_MAX; i++) {
        l = gd_links[i];
        if (l == NULL)
            continue;
        who[links++] = l;
        w[n].net = l->net;
        w[n].want = 0;
        l->got = 0;
        if (reading && l->state != GD_L_WRONG && l->state != GD_L_BYE) {
            w[n].want = OS_NET_READ;
            if (l->left != NULL) {
                l->got = OS_NET_READ;
                any = 1;
            }
        }
        if (l->first != NULL)
            w[n].want |= OS_NET_WRITE;
        n++;
    }
    k = os_net_wait(w, n, any ? 0 : ms);
    if (k > 0)
        caught = w[0].got;
    for (i = 0; k > 0 && i < links; i++) {
        who[i]->got |= w[1 + GD_LISTEN + i].got;
        any |= w[1 + GD_LISTEN + i].got & OS_NET_READ;
    }
    for (i = 0; k > 0 && i < GD_LISTEN; i++)
        while (w[1 + i].got && !full) {
            net = os_net_accept(at[i]);
            if (net == GE_NOMEM)
                full = 1;               /* until a link ends */
            if (net < 0)
                break;
            gd_link_new(net);
            any = 1;
            full = count() >= gd.set.links;
        }
    return any;
}

/* Ends the links that are over. */
static void sweep(void)
{
    GdLink *l;
    int i;

    for (i = 0; i < GD_LINKS_MAX; i++) {
        l = gd_links[i];
        if (l == NULL || !l->broken)
            continue;
        if (l->user[0] != '\0')
            gd_log("%s: the link has ended", l->user);
        gd_link_free(l);
        full = 0;
    }
}

static void send_all(void)
{
    int i;

    for (i = 0; i < GD_LINKS_MAX; i++)
        if (gd_links[i] != NULL &&
            (gd_links[i]->first != NULL || gd_links[i]->state == GD_L_BYE))
            gd_link_write(gd_links[i]);
}

/* The links that wait for a time; returns that until the next. */
static u32 link_times(u32 now)
{
    u32 left = OS_NET_EVER;
    GdLink *l;
    i32 d;
    int i;

    for (i = 0; i < GD_LINKS_MAX; i++) {
        l = gd_links[i];
        if (l == NULL || l->state == GD_L_UP)
            continue;
        d = (i32)(l->due - now);
        if (d <= 0) {
            if (l->state == GD_L_BYE)
                l->broken = 1;
            else if (l->state == GD_L_WRONG)
                gd_bye(l, GE_PERM, "The name or the password is not right");
            else
                gd_bye(l, GE_CANCEL, "Nobody has logged in");
            d = 0;
        }
        left = GUS_MIN(left, (u32)d);
    }
    return left;
}

static void again(void)
{
    const int rc = gd_users_read();

    if (rc != GE_OK)
        gd_log("users, line %u: %s: those of before stay", gd.users.line,
               gd_why(rc));
    else
        gd_log("%u users", gd.users.n);
}

/* Says goodbye to all and gives them a moment to hear it. */
static void part(void)
{
    const u32 from = os_ticks();
    u32 gone;
    int i;

    for (i = 0; i < GD_LINKS_MAX; i++)
        if (gd_links[i] != NULL)
            gd_bye(gd_links[i], GE_CANCEL, "The server was stopped");
    for (;;) {
        gd_turn++;
        send_all();
        sweep();
        gone = os_ticks() - from;
        if (count() == 0 || gone >= GD_BYE_MS)
            break;
        (void)wait(GD_BYE_MS - gone, 0);
        /* A second signal changes nothing. */
        (void)os_srv_caught();
    }
    for (i = 0; i < GD_LINKS_MAX; i++)
        if (gd_links[i] != NULL)
            gd_link_free(gd_links[i]);
}

/* One turn, which waits at most so long. Returns the time until the next. */
static u32 turn(u32 ms)
{
    u32 left, now;
    int i, busy, sig, fed;

    busy = wait(ms, 1);
    gd_turn++;
    sig = caught ? os_srv_caught() : 0;
    if (sig & OS_SRV_STOP)
        gd_stop = 1;
    if (gd_stop)
        return 0;
    if (sig & OS_SRV_AGAIN)
        again();
    for (i = 0; i < GD_LINKS_MAX; i++)
        if (gd_links[i] != NULL && (gd_links[i]->got & OS_NET_READ))
            gd_link_read(gd_links[i]);
    gd_docs_keep();
    now = os_ticks();
    left = link_times(now);
    send_all();
    fed = 0;
    for (i = 0; i < GD_LINKS_MAX; i++)
        if (gd_links[i] != NULL)
            fed |= gd_doc_feed(gd_links[i]);
    now = gd_docs_work(now, !busy && !fed);
    left = fed ? 0 : GUS_MIN(left, now);
    send_all();
    sweep();
    return left;
}

int gd_serve_turn(void)
{
    (void)turn(0);
    return gd_stop;
}

int gd_serve(int shown)
{
    u32 left = 0;
    int rc;

    gd_log_open(shown);
    ca_func_add();                      /* fm_code_version() counts it */
    /* No journal is made shorter when its document is closed: .gx and what clients
     * can still ask for need it (step L8). */
    doc_history_policy(0xFFFFFFFFUL, NULL);
    signals = os_srv_signals();
    rc = signals < 0 ? signals : gd_library();
    if (rc != GE_OK)
        gd_log("the library cannot be read: %s", gd_why(rc));
    if (rc == GE_OK)
        rc = listen_all();
    if (rc == GE_OK)
        gd_log("gusd %s \"%s\" serves %u documents", GUS_VERSION_STR, gd.set.name,
               gd.nentries);
    doc_progress_set(gd_docs_breathe);
    while (rc == GE_OK && !gd_stop) {
        left = turn(left);
        if (!gd_stop && gd_docs_load())
            left = 0;
    }
    if (rc == GE_OK) {
        gd_log("stopping");
        part();
    }
    listen_end();
    gd_docs_end();
    gd_log(rc == GE_OK ? "stopped" : "not started");
    gd_log_close();
    return rc;
}
