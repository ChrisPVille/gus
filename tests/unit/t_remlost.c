/* t_remlost.c -- shared documents at a client whose server was started again, or has
 * nothing to join a copy to: another one is fetched and takes its place, with power failures
 * at each point of that; a server that needs time (docs/phase3/server.md, 4.5); and
 * colleagues (docpres.c). */
#define T_REM_WHO
#include "t_rem.h"

/* Begins another copy of the document, which is not whole yet. */
static void lose(int then)
{
    cut();
    settle();
    srv.then = (u8)then;
    srv.give = 3000;
    clock_ms += 3000;
    settle();
}

/* The rest of it comes, and it takes the place of the old one. */
static void swapped(int renew)
{
    DocRemGet g;
    u32 size;
    int had;

    srv.give = 0xFFFFFFFFUL;
    srv.then = LK_THEN_CATCHUP;
    settle();
    CHECK(doc_rem_lost() == d);
    CHECK(strstr(file(link_at), "\npart ") == NULL);    /* still that of the old one */
    CHECK_EQ(doc_rem_renew(d), renew);
    CHECK_EQ(doc_rem_has(doc_at), 1);
    if (!renew) {
        had = there(gj_at);             /* without a change there may be none */
        doc_rem_aside(d);
        CHECK(doc_link(d) == NULL);
        CHECK_EQ(doc_rem_fetch(), GE_EXISTS);   /* it still lies there */
        CHECK(there(doc_at) && there(part_at));
        CHECK_EQ(there(gj_at), had);
        CHECK_EQ(doc_save_as(d, "aside.gw"), GE_OK);
    }
    doc_close(d);
    d = NULL;
    CHECK_EQ(doc_rem_fetch(), GE_OK);
    CHECK_EQ(doc_rem_got(&g), GE_OK);
    CHECK_STR(g.path, doc_at);
    CHECK_EQ(crc_of(doc_at, &size), srv.crc);
    CHECK(!there(part_at) && !there(gj_at));
    open_it();
    settle();
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    CHECK(doc_rem_lost() == NULL);
    CHECK(strstr(file(link_at), "part") == NULL);
}

/* The server knows less than the copy has: it was restored. */
static void test_behind(void)
{
    attached();
    other("o", 1);
    settle();
    cut();
    settle();
    srv.rev--;
    later(5000);
    CHECK_EQ(doc_share(d), DOC_R_COPY);
    CHECK_EQ(srv.open.flags, LK_OPEN_NEW);      /* it does not say so itself */
    CHECK_EQ(doc_rem_why(d), LK_THEN_LOST);
    CHECK_EQ(doc_rem_renew(d), 0);      /* who knows whose words are only here */
    swapped(0);
    end();
    os_remove("aside.gw");
}

/* The server was started again: a new epoch. It is in the link file before the CATCHUP. */
static void test_epoch(void)
{
    attached();
    CHECK(strstr(file(link_at), "\nepoch 1\n") != NULL);
    cut();
    settle();
    srv.epoch = 2;
    srv.link_says = "\nepoch 2\n";
    type("x");
    later(3000);
    CHECK_EQ(srv.open.epoch, 1);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    later(DOC_SEND_MS + 10);
    CHECK_EQ(srv.rev, 18);
    /* It cannot be written: no CATCHUP, and it is tried again. */
    cut();
    settle();
    srv.epoch = 3;
    srv.link_says = "never";
    steps = 0;
    die_at = 1;
    clock_ms += 3000;
    settle();
    CHECK_EQ(srv.open.epoch, 2);
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    CHECK_EQ(count(DOC_RT_SHUT), 1);
    CHECK(strstr(file(link_at), "\nepoch 2\n") != NULL);
    dead = 0;
    die_at = 0;
    srv.link_says = "\nepoch 3\n";
    type("y");
    later(31000UL);
    CHECK_EQ(srv.open.epoch, 2);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    later(DOC_SEND_MS + 10);
    CHECK_EQ(srv.rev, 19);
    CHECK_EQ(count(DOC_RT_SERVED), 1);
    end();
}

/* The server has nothing to join it to. */
static void test_lost(void)
{
    u32 size, was;
    LkMsg m;
    int i;

    attached();
    CHECK(doc_rem_lost() == NULL);
    CHECK_EQ(doc_rem_why(d), 0);
    cut();
    settle();
    type("mine");
    CHECK_EQ(doc_flush(d), GE_OK);
    was = crc_of(link_at, &size);
    srv.epoch = 2;
    count(DOC_RT_ANEW);
    lose(LK_THEN_LOST);
    CHECK_EQ(doc_share(d), DOC_R_COPY);
    CHECK_EQ(srv.closes, 0);            /* it comes on this channel */
    CHECK_EQ(srv.opens, 2);
    CHECK(get != NULL && get->r->slot == 2);
    CHECK(there(part_at));
#ifdef GUS_HOST                         /* DOS writes that down when it is closed */
    CHECK_EQ(size_of(part_at), 3000);
#endif
    CHECK(doc_rem_lost() == NULL);      /* not all is there */
    later(1100);
    CHECK_EQ(count(DOC_RT_ANEW), 1);    /* he is told how far it is */
    CHECK_EQ(last.a, 3000);
    CHECK_EQ(last.b, srv.size);
    /* He goes on, and the files of the old copy are what they were. */
    type("more ");
    CHECK_EQ(crc_of(link_at, &size), was);
    CHECK(there(doc_at) && there(gj_at));
    /* The line breaks: it begins again. */
    cut();
    settle();
    CHECK(!there(part_at));
    CHECK(doc_rem_lost() == NULL);
    later(3000);
    CHECK_EQ(srv.opens, 3);
    CHECK_EQ(srv.open.flags, LK_OPEN_NEW);
    CHECK_EQ(srv.open.offset, 0);
    CHECK_EQ(doc_rem_why(d), LK_THEN_LOST);
    /* Who is there says the server before the copy has come: it is known after it. */
    srv_who(3, 1, "bob");
    settle();
    CHECK(doc_peers(d) == NULL);
    swapped(0);
    CHECK_EQ(srv.opens, 3);
    CHECK(doc_peers(d) != NULL && doc_peers(d)->slot == 3);
    CHECK_EQ(d->pres->own_slot, 2);
    CHECK(strstr(file(link_at), "\nepoch 2\n") != NULL);
    doc_close(d);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "aside.gw", 0, NULL), GE_OK);
    CHECK_STR(head(9), "more mine");
    CHECK_EQ(doc_share(d), 0);
    doc_close(d);
    d = NULL;
    end();
    os_remove("aside.gw");

    /* A server that forgot him, and has all that he had: nothing to put aside. */
    attached();
    lose(LK_THEN_UNKNOWN);
    CHECK_EQ(doc_rem_why(d), LK_THEN_UNKNOWN);
    swapped(1);
    CHECK(strstr(file(link_at), "\nreplica abcd5678\n") != NULL);
    /* But with work of his own there is, or if it began anew. */
    lose(LK_THEN_UNKNOWN);
    type("mine");
    swapped(0);
    os_remove("aside.gw");
    srv.epoch++;
    lose(LK_THEN_UNKNOWN);
    swapped(0);
    os_remove("aside.gw");

    /* It closes the channel meanwhile: again after a while. And the bytes are wrong. */
    srv.opens = 0;
    lose(LK_THEN_LOST);
    memset(&m, 0, sizeof m);
    m.channel = srv.channel;
    m.u.end.code = LK_CODE(GE_NOMEM);
    srv.copying = 0;
    srv_send(&m, LK_CLOSE);
    srv.ending = 1;
    settle();
    CHECK(!there(part_at));
    CHECK_EQ(doc_share(d), DOC_R_COPY);
    CHECK_EQ(srv.opens, 1);
    srv.spoil = 1;
    srv.give = 0xFFFFFFFFUL;
    later(31000UL);
    CHECK_EQ(srv.opens, 3);
    swapped(0);
    os_remove("aside.gw");

    /* He closes it before the new copy is there: the same when he opens it again. */
    lose(LK_THEN_LOST);
    type("kept");
    doc_close(d);
    d = NULL;
    settle();
    CHECK(!there(part_at));
    CHECK(there(doc_at));
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    srv.give = 3000;
    settle();
    CHECK_STR(head(4), "kept");
    CHECK_EQ(doc_share(d), DOC_R_COPY);
    /* Something else is asked for meanwhile: that goes first. */
    CHECK_EQ(doc_rem_get(ADDR, 43, "gw"), GE_OK);
    CHECK(!there(part_at));
    doc_rem_get_end();
    srv.then = LK_THEN_CATCHUP;
    srv.give = 0xFFFFFFFFUL;
    for (i = 0; i < 3; i++)
        later(1000);
    swapped(0);
    end();
    os_remove("aside.gw");
}

/* The copy is lost by itself: the checksum is another, or what the others did since he was
 * there is not in the journal of the server any more. */
static void test_self(void)
{
    LkMsg m;
    DocMsg q;

    attached();
    srv.opens = srv.closes = 0;
    memset(&m, 0, sizeof m);
    m.kind = LK_CHECK;
    m.channel = srv.channel;
    m.u.doc.rev = srv.rev;
    m.u.doc.sum = 12345;
    srv_send(&m, LK_CHECK);
    settle();
    CHECK_EQ(srv.closes, 1);
    CHECK_EQ(srv.opens, 1);
    CHECK_EQ(srv.open.flags, LK_OPEN_NEW);
    CHECK_EQ(srv.open.replica, 0xABCD1234UL);
    CHECK_EQ(doc_rem_why(d), 0);
    swapped(0);
    end();
    os_remove("aside.gw");

    /* The merge has saved his version already: it is not saved once more. */
    attached();
    cut();
    settle();
    type("mine");
    end();
    begin();
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    no_catchup();
    memset(&q, 0, sizeof q);
    q.kind = DOC_M_STALE;
    q.rev = srv.rev;
    q.why = GE_NOTFOUND;
    srv_doc(&q);
    settle();
    CHECK_EQ(doc_share(d), DOC_R_COPY);
    swapped(1);
    end();
}

/* The server reads the document first. */
static void test_progress(void)
{
    const char *name;
    DocRemGet g;
    LkMsg m;
    u32 a, b;
    int i;

    wipe();
    new_server();
    begin();
    srv.hold = 1;
    CHECK_EQ(doc_rem_get(ADDR, NO, "gw"), GE_OK);
    settle();
    memset(&m, 0, sizeof m);
    m.channel = srv.channel;
    m.u.progress.done = 250;
    m.u.progress.of = 1000;
    srv_send(&m, LK_PROGRESS);
    settle();
    CHECK_EQ(doc_rem_got(&g), GE_BUSY);
    CHECK_EQ(g.part, 250);
    CHECK_EQ(g.of, 1000);
    CHECK_EQ(g.size, 0);
    srv.hold = 0;
    srv_opened();
    settle();
    CHECK_EQ(doc_rem_got(&g), GE_OK);
    open_it();
    settle();
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    /* The same after the line was gone: a word now and then, and no box. */
    cut();
    settle();
    count(DOC_RT_LOADING);
    srv.hold = 1;
    later(3000);
    for (i = 1; i <= 3; i++) {
        m.u.progress.done = 100UL * (u16)i;
        m.channel = srv.channel;
        srv_send(&m, LK_PROGRESS);
        later(1100);
        CHECK_EQ(count(DOC_RT_LOADING), 1);
        CHECK_EQ(last.a, 100 * i);
        CHECK_EQ(last.b, 1000);
        CHECK_EQ(doc_rem_joining(&name, &a, &b), 0);
    }
    srv.hold = 0;
    srv_opened();
    settle();
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    end();
    /* And for one that is opened: a box. */
    begin();
    srv.hold = 1;
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    CHECK_EQ(doc_rem_joining(&name, &a, &b), 0);
    m.channel = srv.channel;
    srv_send(&m, LK_PROGRESS);
    later(1100);
    CHECK_EQ(doc_rem_joining(&name, &a, &b), 2);
    CHECK_EQ(a, 300);
    CHECK_EQ(b, 1000);
    CHECK_EQ(count(DOC_RT_LOADING), 0);
    srv.hold = 0;
    srv_opened();
    settle();
    CHECK_EQ(doc_rem_joining(&name, &a, &b), 0);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    end();
    /* But not when he works already: the server was not there when he opened it, or it did
     * not serve it then. */
    for (i = 0; i < 2; i++) {
        begin();
        reachable = i;
        srv.status = LK_CODE(GE_BUSY);
        CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
        settle();
        reachable = srv.hold = 1;
        srv.status = 0;
        later(31000UL);
        m.channel = srv.channel;
        srv_send(&m, LK_PROGRESS);
        later(1100);
        CHECK_EQ(doc_rem_joining(&name, &a, &b), 0);
        CHECK_EQ(count(DOC_RT_LOADING), 1);
        srv.hold = 0;
        srv_opened();
        settle();
        CHECK_EQ(doc_share(d), DOC_R_SHARED);
        end();
    }
}

/* What begins with "mine": the file, or the document with its journal. */
static int has_mine(const char *path)
{
    Doc *was = d;
    int yes = 0;

    if (!there(path))
        return 0;
    CHECK_EQ(doc_open(&d, &ed_doctype_write, path, 0, NULL), GE_OK);
    if (d != NULL) {
        yes = strcmp(head(4), "mine") == 0;
        doc_close(d);
    }
    d = was;
    return yes;
}

/* The machine stops before the n-th step of a new copy that takes the place of one with
 * work of his own: that is always somewhere, and in the end the document is the
 * server's. */
static void test_power_swap(void)
{
    long n;
    int over = 0, again = 0;
    u32 size;

    for (n = 1; !over; n++) {
        os_remove("aside.gw");
        attached();
        cut();
        settle();
        type("mine");
        CHECK_EQ(doc_flush(d), GE_OK);
        srv.then = LK_THEN_LOST;
        srv.epoch = 2;
        srv.fork = 1;
        steps = 0;
        die_at = n;
        later(3000);
        if (doc_rem_lost() == d) {
            doc_rem_aside(d);
            CHECK_EQ(doc_save_as(d, "aside.gw"), GE_OK);
            doc_close(d);
            d = NULL;
            if (doc_rem_fetch() == GE_OK) {
                open_it();
                settle();
            }
        }
        over = !dead;
        if (d != NULL) {
            if (doc_link(d) != NULL)
                doc_link_close(d);
            doc_abandon(d);
        }
        d = NULL;
        doc_rem_end();
        line_up = 0;
        CHECK(there(doc_at));
        CHECK(has_mine("aside.gw") || has_mine(doc_at));
        if (over)
            break;
        begin();
        CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
        settle();
        if (doc_share(d) == DOC_R_COPY) {       /* once more from the beginning */
            again++;
            swapped(0);
            CHECK(has_mine("aside.gw") || there("aside.gw"));
        }
        CHECK_EQ(doc_share(d), DOC_R_SHARED);
        CHECK_EQ(crc_of(doc_at, &size), srv.crc);
        CHECK(!there(part_at) || n > 1);
        end();
    }
    os_remove("aside.gw");
    srv.fork = 0;
    CHECK(n > 8);
    CHECK(again > 5 && again < n - 4);
    printf("%ld points, %d begun again\n", n - 1, again);
}

/* ================= colleagues ================= */

static struct {
    DocPlace own;               /* where the user is */
    int knows;
    u32 still;                  /* ms since his last key */
    int lists, shown;
} seat;

static int sits(Doc *dd, int what, const DocPeer *p, DocPlace *own)
{
    CHECK(dd == d || d == NULL);
    switch (what) {
    case DOC_PRES_MOVE:
        tx_place(dd->pres->op, dd->pres->opn, own);
        return 0;
    case DOC_PRES_STILL:
        own->at[0] = seat.still;
        own->at[1] = 1000 * seat.still + seat.own.at[0];
        break;
    case DOC_PRES_LIST:
        seat.lists++;
        break;
    case DOC_PRES_SHOW:
        seat.shown++;
        return 0;
    case DOC_PRES_REST:
        return 0;
    case DOC_PRES_ASK:
        *own = seat.own;
        return seat.knows;
    }
    return 1;
}

static void srv_place_of(int slot, u32 at)
{
    static u8 buf[10];
    LkMsg m;
    u16 n = 0;

    memset(&m, 0, sizeof m);
    m.channel = srv.channel;
    m.u.presence.slot = (u8)slot;
    m.u.presence.count = 2;
    CHECK_EQ(lk_num_put(at, buf, sizeof buf, &n), GE_OK);
    CHECK_EQ(lk_num_put(0, buf, sizeof buf, &n), GE_OK);
    m.u.presence.at.p = buf;
    m.u.presence.at.n = n;
    srv_send(&m, LK_PRESENCE);
}

static void test_presence(void)
{
    const DocPeer *p;
    u32 waits;
    int n;

    memset(&seat, 0, sizeof seat);
    seat.knows = 1;
    seat.own.n = 2;
    seat.own.at[0] = 3;
    seat.still = 5000;
    doc_pres_host = sits;
    attached();
    CHECK(doc_peers(d) == NULL);
    later(2000);
    CHECK_EQ(srv.places, 0);            /* nobody would see it */

    srv_who(3, 1, "bob");
    srv_place_of(3, 7);
    later(600);
    p = doc_peers(d);
    CHECK(p != NULL && p->next == NULL);
    if (p == NULL)
        return;
    CHECK_STR(p->user, "bob");
    CHECK_EQ(p->mark, 'B');
    CHECK_EQ(p->shown.at[0], 7);
    CHECK_EQ(seat.lists, 1);
    CHECK_EQ(seat.shown, 1);
    CHECK_EQ(srv.places, 1);
    CHECK_EQ(srv.place[0], 3);
    /* It is not said twice; where he goes is, when he rests, and once. */
    later(3000);
    CHECK_EQ(srv.places, 1);
    seat.own.at[0] = 5;
    seat.still = 0;
    later(3000);
    CHECK_EQ(srv.places, 1);
    seat.still = 5000;
    later(20);
    CHECK_EQ(srv.places, 2);
    CHECK_EQ(srv.place[0], 5);
    /* Not twice within half a second. */
    seat.own.at[0] = 6;
    later(20);
    CHECK_EQ(srv.places, 2);
    later(600);
    CHECK_EQ(srv.places, 3);

    /* Whose text comes: his cursor is behind it, and that needs no PRESENCE. */
    srv.bob = 1;
    other("abc", 1);
    settle();
    srv.bob = 0;
    CHECK_EQ(p->at.at[0], 3);
    srv_place_of(9, 1);                 /* nobody knows him */
    settle();

    /* A line that takes nothing gets no cursors behind what waits for it. */
    later(3000);
    n = srv.places;
    takes = 0;
    type("x");
    later(2000);
    waits = rems->s->c->queued;
    CHECK(waits > 0);
    seat.own.at[0] = 2;
    later(2000);
    CHECK_EQ(rems->s->c->queued, waits);
    takes = LINE;
    settle();
    later(2000);
    CHECK_EQ(srv.places, n + 1);
    CHECK_EQ(srv.place[0], 2);

    /* Another one, and the first goes. */
    srv_who(4, 1, "amy");
    srv_who(3, 0, NULL);
    settle();
    p = doc_peers(d);
    CHECK(p != NULL && p->slot == 4 && p->next == NULL);
    /* With the link they all go. */
    cut();
    settle();
    CHECK(doc_peers(d) == NULL);
    CHECK_EQ(doc_pres_any, 0);
    later(4000);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    CHECK_EQ(count(DOC_RT_BACK), 1);
    srv_who(3, 1, "bob");
    settle();
    CHECK(doc_peers(d) != NULL);
    CHECK_EQ(doc_rem_has(doc_path(d)), 1);
    end();                              /* closed while somebody is there */
    CHECK_EQ(doc_pres_any, 0);
    doc_pres_host = NULL;
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK_EQ(mem_init(MEMORY, 120000UL, 0), GE_OK);
    paths();
    make_base();
    GT_RUN(test_behind);
    GT_RUN(test_epoch);
    GT_RUN(test_lost);
    GT_RUN(test_self);
    GT_RUN(test_progress);
    GT_RUN(test_power_swap);
    GT_RUN(test_presence);
    return GT_END();
}
