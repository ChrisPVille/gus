/* t_docrem.c -- shared documents at a client (src/doc/docrem.c, src/link/lkclient.c):
 * the shelf and its files, every state of a link, and power failures at each point of a
 * first copy. A copy that cannot go on is in t_remlost.c. */
#include "t_rem.h"

/* ================= the shelf ================= */

static void test_shelf(void)
{
    DocRemGet g;
    u32 size;

    attached();
    CHECK_STR(called, ADDR);
    CHECK(there(doc_at) && !there(part_at) && there(gj_at));
    CHECK_EQ(crc_of(doc_at, &size), srv.crc);
    /* Attached: the revision is in the journal now, not in the link file. */
    CHECK_STR(file(link_at), "%gus link 1\nserver mill 0000000000000009\nid 42\n"
              "replica abcd1234\nepoch 1\nrole 3\n");
    CHECK_STR(file(list_at), "%gus servers 1\nmill\t" ADDR "\t\t0000000000000009\n");
    CHECK_EQ(srv.open.flags, LK_OPEN_NEW);
    CHECK_EQ(srv.opens, 1);             /* the channel of the copy goes on */
    end();
    CHECK_EQ(srv.byes, 1);

    /* It is on the shelf: no server is needed for it. */
    reachable = 0;
    connects = 0;
    begin();
    CHECK_EQ(doc_rem_get(ADDR, NO, "gw"), GE_OK);
    CHECK_EQ(doc_rem_got(&g), GE_OK);
    CHECK_STR(g.path, doc_at);
    CHECK_EQ(connects, 0);
    doc_rem_get_end();
    CHECK_EQ(doc_rem_got(&g), GE_NOTFOUND);
    /* What is asked for must be something. */
    CHECK_EQ(doc_rem_get(ADDR, 0, "gw"), GE_RANGE);
    CHECK_EQ(doc_rem_get(ADDR, NO, ""), GE_RANGE);
    CHECK_EQ(doc_rem_get(ADDR, NO, "gwxyz"), GE_RANGE);
    /* One at a time. */
    CHECK_EQ(doc_rem_get(ADDR, 43, "gw"), GE_OK);
    CHECK_EQ(doc_rem_get(ADDR, 44, "gw"), GE_BUSY);
    CHECK_EQ(doc_rem_got(&g), GE_IO);   /* nobody answers */
    doc_rem_get_end();
    end();
}

/* An ordinary document costs nothing and gets nothing. */
static void test_ordinary(void)
{
    Doc *x;

    begin();
    CHECK_EQ(doc_open(&x, &ed_doctype_write, "base.gw", 0, NULL), GE_OK);
    CHECK_EQ(doc_rem_on, 0);
    CHECK_EQ(doc_share(x), 0);
    CHECK(doc_link(x) == NULL);
    doc_discard(x);
    end();
}

/* Two servers of one name; and another store at a known address. */
static void test_names(void)
{
    static const char two[] = "%gus servers 1\n# mine\nmill\tunix:/other\t\t"
        "0000000000000005\n";
    Server s;
    LkClient c;
    OsFile f;
    u32 size, was;

    wipe();
    f = os_open(list_at, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(os_write(f, two, sizeof two - 1), sizeof two - 1);
    os_close(f);
    memset(&s, 0, sizeof s);
    memset(&c, 0, sizeof c);
    s.c = &c;
    strcpy(s.addr, ADDR);
    strcpy(c.name, "mill");
    c.store[7] = 9;
    CHECK_EQ(server_known(&s), GE_OK);
    CHECK_STR(s.name, "mill2");
    CHECK(strstr(file(list_at), "# mine\nmill\tunix:/other\t\t0000000000000005\n"
                 "mill2\t" ADDR "\t\t0000000000000009\n") != NULL);
    /* The same store at another address: its shelf, and the new address. */
    memset(&s, 0, sizeof s);
    s.c = &c;
    strcpy(s.addr, "unix:/new");
    c.store[7] = 5;
    CHECK_EQ(server_known(&s), GE_OK);
    CHECK_STR(s.name, "mill");
    CHECK(strstr(file(list_at), "unix:/other") == NULL);
    CHECK(strstr(file(list_at), "mill\tunix:/new\t\t0000000000000005\n") != NULL);
    c.store[7] = 6;
    CHECK_EQ(server_known(&s), GE_EXISTS);
    /* Nothing in a name leads out of the shelf. */
    memset(&s, 0, sizeof s);
    s.c = &c;
    strcpy(c.name, "../\xE9 a");
    CHECK_EQ(server_known(&s), GE_OK);
    CHECK_STR(s.name, "_____a");

    /* Another store there: nothing of ours goes to it. */
    attached();
    cut();
    srv.store = 10;
    settle();
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    srv.opens = 0;
    later(3000);
    CHECK_EQ(count(DOC_RT_REFUSED), 1);
    CHECK_EQ(last.rc, GE_EXISTS);
    connects = 0;
    later(60000UL);
    CHECK_EQ(connects, 0);
    CHECK_EQ(srv.opens, 0);
    end();
    /* A list that is full is left as it is: the others would be lost. */
    f = os_open(list_at, OS_WR | OS_CREATE | OS_TRUNC);
    for (size = 0; size < 8000; size += sizeof two - 1)
        CHECK_EQ(os_write(f, two, sizeof two - 1), sizeof two - 1);
    os_close(f);
    size = 0;
    was = crc_of(list_at, &size);
    strcpy(s.name, "other");
    CHECK_EQ(server_write(&s), GE_TOOBIG);
    CHECK_EQ(crc_of(list_at, &size), was);
}

/* ================= the first copy ================= */

static void test_part(void)
{
    static const char junk[500] = "%gus journal";
    OsFile f;
    DocRemGet g;
    u32 size;
    int i;

    wipe();
    new_server();
    begin();
    srv.give = 34000UL;
    CHECK_EQ(doc_rem_get(ADDR, NO, "gw"), GE_OK);
    for (i = 0; i < 200; i++)
        turn();
    CHECK_EQ(doc_rem_got(&g), GE_BUSY);
    CHECK_EQ(g.done, 34000UL);
    CHECK_EQ(g.size, srv.size);
    CHECK_STR(g.server, "mill");
    CHECK_STR(g.name, "0000002A.gw");
    CHECK(srv.windows > 0);
    CHECK(!there(doc_at));
    doc_rem_get_end();                  /* Esc */
    settle();
    CHECK_EQ(srv.closes, 1);
    CHECK_EQ(size_of(part_at), 34000UL);
    CHECK(strstr(file(link_at), " 34000\n") != NULL);
    /* In the same session, on the same line. */
    srv.give = 1000;
    CHECK_EQ(doc_rem_get(ADDR, NO, "gw"), GE_OK);
    settle();
    CHECK_EQ(srv.open.flags, LK_OPEN_NEW | LK_OPEN_PART);
    CHECK_EQ(srv.open.offset, 34000UL);
    CHECK_EQ(srv.open.copy_rev, 17);
    CHECK_EQ(srv.hellos, 1);
    /* The line breaks; then the session ends and there is another one. */
    cut();
    settle();
    CHECK_EQ(doc_rem_got(&g), GE_IO);
    doc_rem_get_end();
    end();
    CHECK_EQ(size_of(part_at), 35000UL);
    begin();
    srv.give = 0xFFFFFFFFUL;
    CHECK_EQ(fetch(), GE_OK);
    CHECK_EQ(srv.open.offset, 35000UL);
    CHECK(!there(part_at));
    CHECK_EQ(crc_of(doc_at, &size), srv.crc);
    open_it();
    settle();
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    end();

    /* The server has saved meanwhile: all of it, from the beginning. */
    wipe();
    begin();
    srv.give = 5000;
    CHECK_EQ(doc_rem_get(ADDR, NO, "gw"), GE_OK);
    settle();
    doc_rem_get_end();
    srv.newer = 1;
    srv.give = 0xFFFFFFFFUL;
    CHECK_EQ(fetch(), GE_OK);
    CHECK_EQ(srv.open.offset, 5000);
    CHECK_EQ(crc_of(doc_at, &size), srv.crc);
    doc_rem_get_end();
    end();

    /* Behind what the link file says there is more than the document has; and the journal
     * of a copy that went still lies there. */
    wipe();
    new_server();
    begin();
    srv.give = 5000;
    CHECK_EQ(doc_rem_get(ADDR, NO, "gw"), GE_OK);
    settle();
    doc_rem_get_end();
    f = os_open(part_at, OS_RDWR);
    (void)os_seek(f, 0, OS_SEEK_END);
    for (size = 5000; size < srv.size + 2000; size += sizeof junk)
        CHECK_EQ(os_write(f, junk, sizeof junk), sizeof junk);
    os_close(f);
    f = os_open(gj_at, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(os_write(f, junk, sizeof junk), sizeof junk);
    os_close(f);
    srv.give = 0xFFFFFFFFUL;
    CHECK_EQ(fetch(), GE_OK);
    CHECK_EQ(srv.open.offset, 5000);
    CHECK_EQ(crc_of(doc_at, &size), srv.crc);
    CHECK_EQ(size, srv.size);
    CHECK(!there(gj_at));
    doc_rem_get_end();
    end();

    /* The bytes are not the right ones: once more, and then it is an error. */
    wipe();
    new_server();
    begin();
    srv.spoil = 1;
    CHECK_EQ(fetch(), GE_OK);
    CHECK_EQ(srv.opens, 2);
    CHECK_EQ(srv.open.offset, 0);
    CHECK_EQ(crc_of(doc_at, &size), srv.crc);
    doc_rem_get_end();
    wipe();
    srv.spoil = 2;
    CHECK_EQ(fetch(), GE_FORMAT);
    doc_rem_get_end();
    CHECK(!there(doc_at) && !there(part_at) && !there(link_at));

    /* Nothing has come: nothing stays. */
    srv.give = 0;
    CHECK_EQ(doc_rem_get(ADDR, NO, "gw"), GE_OK);
    settle();
    CHECK(there(part_at));
    doc_rem_get_end();
    CHECK(!there(part_at) && !there(link_at));
    /* Refused. */
    srv.status = LK_CODE(GE_NOTFOUND);
    CHECK_EQ(fetch(), GE_NOTFOUND);
    doc_rem_get_end();
    CHECK(!there(part_at) && !there(link_at));
    end();
}

/* ================= the states ================= */

static void test_words(void)
{
    LkMsg m;

    attached();
    CHECK_EQ(n_told[DOC_RT_BACK] + n_told[DOC_RT_DOWN], 0);
    /* Typed: nothing to say, unless it takes long. */
    type("A");
    later(DOC_SEND_MS + 10);
    CHECK_EQ(srv.rev, 18);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    srv.mute = 1;
    type("B");
    later(DOC_SEND_MS + 10);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    later(SENDING_MS);
    CHECK_EQ(doc_share(d), DOC_R_SENDING);
    /* A PING is answered. */
    memset(&m, 0, sizeof m);
    m.u.ping = 33;
    srv_send(&m, LK_PING);
    srv.windows = 0;
    settle();
    CHECK_EQ(srv.windows, 100);
    /* The link goes: told once, whatever the tries give. */
    reachable = srv.mute = 0;
    cut();
    settle();
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    CHECK_EQ(count(DOC_RT_DOWN), 1);
    CHECK_STR(last.server, "mill");
    type("C");
    later(5000);
    later(5000);
    CHECK_EQ(count(DOC_RT_DOWN), 0);
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    /* It comes back: B was never taken, D and E are of others. */
    other("D", 0);
    other("E", 0);
    reachable = 1;
    later(40000UL);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    later(DOC_SEND_MS + 10);
    CHECK_EQ(srv.open.rev, 18);
    CHECK_EQ(srv.open.replica, 0xABCD1234UL);
    CHECK_EQ(count(DOC_RT_BACK), 1);
    CHECK_EQ(last.a, 2);
    CHECK_EQ(last.b, 2);
    CHECK_EQ(srv.rev, 22);              /* A, D, E, and his: B, then C */
    CHECK_EQ(strlen(head(5)), 5);
    CHECK(strchr(head(5), 'C') != NULL && strchr(head(5), 'D') != NULL);
    /* He may only read. */
    memset(&m, 0, sizeof m);
    m.channel = srv.channel;
    m.u.role = 1;
    srv_send(&m, LK_ROLE);
    settle();
    CHECK_EQ(doc_share(d), DOC_R_READING);
    m.u.role = 2;
    srv_send(&m, LK_ROLE);
    settle();
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    end();
}

/* Many changes come, and the line is slow. */
static void test_joining(void)
{
    DocAsk q;
    const char *name;
    u32 a, b, rev;
    int i;

    attached();
    CHECK_EQ(doc_rem_joining(&name, &a, &b), 0);
    cut();
    settle();
    for (i = 0; i < 6; i++)
        other("z", 0);
    CHECK_EQ(count(DOC_RT_DOWN), 1);
    clock_ms += 3000;
    no_catchup();
    CHECK_EQ(doc_share(d), DOC_R_JOINING);
    CHECK_EQ(n_told[DOC_RT_JOINING], 0);        /* not worth a word yet */
    for (rev = srv.first + 1; rev <= srv.first + 2; rev++)
        srv_remote(rev);
    clock_ms += SAY_MS;
    for (i = 0; i < 5; i++)
        doc_rem_idle(&due);
    CHECK_EQ(count(DOC_RT_JOINING), 1);
    CHECK_EQ(last.a, 2);
    CHECK_EQ(last.b, 6);
    /* What a merge has to ask goes to him. */
    memset(&q, 0, sizeof q);
    CHECK_EQ(link_host.ask(NULL, d, &q), DOC_ASK_KEEP);
    CHECK_EQ(asked, 1);
    /* That was no first catch-up: no box for it. */
    CHECK_EQ(doc_rem_joining(&name, &a, &b), 0);
    for (; rev <= srv.rev; rev++)
        srv_remote(rev);
    srv_joined();
    settle();
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    CHECK_EQ(count(DOC_RT_BACK), 1);
    CHECK_EQ(last.a, 0);
    CHECK_EQ(last.b, 6);
    CHECK_STR(head(6), "zzzzzz");
    end();

    /* After opening it is one. */
    begin();
    other("y", 0);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    no_catchup();
    CHECK_EQ(doc_rem_joining(&name, &a, &b), 1);
    CHECK_STR(name, "0000002A.gw");
    CHECK_EQ(a, 0);
    CHECK_EQ(b, 1);
    srv_remote(srv.rev);
    srv_joined();
    settle();
    CHECK_EQ(doc_rem_joining(&name, &a, &b), 0);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    CHECK_EQ(count(DOC_RT_BACK), 0);    /* it was never away */
    end();
}

/* When it is tried again: after 2, 4, 8, 16, 30 and 30 s. */
static void test_tries(void)
{
    static const u16 wait[] = { 2, 4, 8, 16, 30, 30 };
    u16 i;

    attached();
    reachable = 0;
    cut();
    settle();
    for (i = 0; i < GUS_COUNT(wait); i++) {
        connects = 0;
        later(wait[i] * 1000UL - 400);
        CHECK_EQ(connects, 0);
        CHECK(due > 0 && due <= 400);
        later(400);
        CHECK_EQ(connects, 1);
    }
    /* Up to 3 s more, by chance. */
    chance = 0xFF;                      /* 65535 % 3000 is 2535 */
    connects = 0;
    later(30000UL);
    CHECK_EQ(connects, 1);
    later(32000UL);
    CHECK_EQ(connects, 1);
    chance = 0;
    later(1000);
    CHECK_EQ(connects, 2);
    /* There, but it does not say a word: 30 s, then from the beginning. */
    reachable = srv.silent = 1;
    srv.hellos = 0;
    later(30000UL);
    CHECK_EQ(line_up, 1);
    connects = 0;
    later(29000UL);
    CHECK_EQ(line_up, 1);
    later(1100);
    CHECK_EQ(line_up, 0);
    srv.silent = 0;
    later(30000UL);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    /* After a success the first try is soon again. */
    cut();
    settle();
    connects = 0;
    later(2100);
    CHECK_EQ(connects, 1);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    /* Work Offline: no try at all, and no reproach. */
    count(DOC_RT_DOWN);
    doc_rem_offline(1);
    settle();
    CHECK_EQ(doc_rem_is_offline(), 1);
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    connects = 0;
    type("q");
    later(60000UL);
    CHECK_EQ(connects, 0);
    CHECK_EQ(n_told[DOC_RT_DOWN], 0);
    doc_rem_offline(0);
    settle();
    CHECK_EQ(connects, 1);              /* at once */
    later(DOC_SEND_MS + 10);
    CHECK_EQ(srv.rev, 18);
    end();
}

/* What a server can say against it. */
static void test_refused(void)
{
    LkMsg m;

    /* It ends with a word of its own. */
    attached();
    memset(&m, 0, sizeof m);
    m.u.end.code = LK_CODE(GE_EOF);
    m.u.end.text = str("back at \x1b[2Jnine");
    srv_send(&m, LK_BYE);
    settle();
    CHECK_EQ(count(DOC_RT_DOWN), 1);
    CHECK_STR(last_text, "back at ?[2Jnine");   /* nothing for the terminal */
    later(4000);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    /* It gives up this document. */
    memset(&m, 0, sizeof m);
    m.channel = srv.channel;
    m.u.end.code = LK_CODE(GE_PERM);
    srv_send(&m, LK_CLOSE);
    srv.ending = 1;
    srv.closes = 0;
    settle();
    CHECK_EQ(srv.closes, 1);            /* ours is the answer */
    CHECK_EQ(count(DOC_RT_SHUT), 1);
    CHECK_EQ(last.rc, GE_PERM);
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    srv.opens = 0;
    later(60000UL);
    CHECK_EQ(srv.opens, 0);
    /* With the next connection it is asked again, and he is told only of what changes. */
    srv.status = LK_CODE(GE_PERM);
    cut();
    settle();
    later(3000);
    CHECK_EQ(srv.opens, 1);
    CHECK_EQ(count(DOC_RT_SHUT), 0);
    srv.status = 0;
    type("on");
    cut();
    settle();
    later(5000);
    CHECK_EQ(srv.opens, 2);
    CHECK_EQ(count(DOC_RT_SERVED), 1);
    later(DOC_SEND_MS + 10);
    CHECK_EQ(srv.rev, 18);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    /* It has no memory for it: that passes. */
    memset(&m, 0, sizeof m);
    m.channel = srv.channel;
    m.u.end.code = LK_CODE(GE_NOMEM);
    srv_send(&m, LK_CLOSE);
    srv.ending = 1;
    settle();
    CHECK_EQ(count(DOC_RT_SHUT), 1);
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    type("and");
    later(29000UL);
    CHECK_EQ(srv.opens, 2);
    later(1100);
    CHECK_EQ(srv.opens, 3);
    later(DOC_SEND_MS + 10);
    CHECK_EQ(srv.rev, 19);
    CHECK_EQ(count(DOC_RT_SERVED), 1);
    end();

    /* It does not open it: for good, or for now. */
    begin();
    new_server();
    srv.status = LK_CODE(GE_BUSY);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    CHECK_EQ(srv.opens, 1);
    CHECK_EQ(count(DOC_RT_SHUT), 1);
    later(20000UL);
    CHECK_EQ(srv.opens, 1);
    srv.status = LK_CODE(GE_NOTFOUND);
    later(11000UL);
    CHECK_EQ(srv.opens, 2);
    CHECK_EQ(count(DOC_RT_SHUT), 0);    /* he knows */
    later(60000UL);
    CHECK_EQ(srv.opens, 2);
    end();

    /* It does not let him in: a password is wanted, step L12. */
    begin();
    new_server();
    srv.login = LK_LOGIN_PASS;
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    connects = 0;
    settle();
    CHECK_EQ(count(DOC_RT_REFUSED), 1);
    CHECK_EQ(last.rc, GE_PERM);
    later(60000UL);
    later(60000UL);
    CHECK_EQ(connects, 1);
    CHECK_EQ(n_told[DOC_RT_REFUSED] + n_told[DOC_RT_DOWN], 0);
    end();
}

/* What goes out waits for the line, and no more than so much. */
static void test_queue(void)
{
    LkClient *c;
    LkMsg m;
    int i;

    new_server();
    CHECK_EQ(lk_cl_open(&c, ADDR), GE_OK);
    takes = 5;
    memset(&m, 0, sizeof m);
    for (i = 0; i < 3; i++) {
        m.u.ping = (u8)i;
        m.kind = LK_PING;
        CHECK_EQ(lk_cl_send(c, &m), GE_OK);
    }
    CHECK(c->first != NULL);
    takes = LINE;
    lk_cl_flush(c);
    CHECK(c->first == NULL);
    CHECK_EQ(c->queued, 0);
    takes = 0;
    memset(&m, 0, sizeof m);
    m.kind = LK_BYE;
    m.u.end.text.p = srv.rbuf;
    m.u.end.text.n = 200;
    memset(srv.rbuf, 'x', 200);
    for (i = 0; i < 1000 && lk_cl_send(c, &m) == GE_OK; i++)
        ;
    CHECK(i > 50 && i < 1000);
    CHECK_EQ(c->rc, GE_IO);
    takes = LINE;
    lk_cl_close(c, 1);
    CHECK_EQ(line_up, 0);
}

/* ================= closing, and opening again ================= */

static void test_close(void)
{
    const char *name;
    u32 a, b;

    attached();
    other("o", 1);
    settle();
    type("now");
    CHECK(doc_link(d)->buf.n == 1);     /* not sent yet */
    /* The server answers only while doc_rem_wait() runs: it is called from there. */
    doc_link_send(d);
    srv_step();
    doc_close(d);
    d = NULL;
    CHECK_EQ(srv.rev, 19);
    end();
    /* Without the server it is as it was left, and then it goes on from there. */
    begin();
    reachable = 0;
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    CHECK_EQ(count(DOC_RT_DOWN), 1);
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    CHECK(doc_link(d) != NULL);
    reachable = 1;
    later(5000);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    CHECK(srv.open.rev == 19 || srv.open.rev == 18);
    /* Work that the server does not have when it closes: it goes there the next time. */
    cut();
    settle();
    type("only here");
    end();
    /* Opened and closed without the server it is the same. */
    begin();
    reachable = 0;
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    CHECK_EQ(doc_share(d), DOC_R_OFFLINE);
    end();
    reachable = 1;
    begin();
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    no_catchup();                       /* that of a merge */
    CHECK_EQ(doc_share(d), DOC_R_JOINING);
    CHECK_EQ(doc_rem_joining(&name, &a, &b), 1);
    cut();
    settle();
    later(3000);
    later(DOC_SEND_MS + 10);
    CHECK_STR(head(9), "only here");
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    CHECK(doc_rem_lost() == NULL);
    CHECK_EQ(srv.rev, 20);
    CHECK_EQ(srv.opens, 4);
    end();
    /* It was taken, and only the ACK did not come through: once is enough. */
    begin();
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    type("twice ");
    clock_ms += DOC_SEND_MS + 10;
    (void)doc_rem_idle(&due);
    srv_step();
    CHECK_EQ(srv.rev, 21);
    n_cl = 0;                           /* the answer */
    cut();
    settle();
    doc_link_close(d);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    d = NULL;
    end();
    begin();
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    later(DOC_SEND_MS + 10);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    CHECK_EQ(srv.rev, 21);
    CHECK_STR(head(15), "twice only here");
    end();
}

/* The journal says what revision the copy is. It has to go on saying so when it is made
 * smaller at closing, and for a user who keeps no history at all. */
static void test_history(void)
{
    static const u32 most[] = { 0, 1, 2000 };
    int i, k;

    for (i = 0; i < 3; i++) {
        attached();
        for (k = 0; k < 3; k++) {
            d->hist_max = most[i];
            if (k != 1)                 /* and one session without a change */
                other("o", 1);
            settle();
            if (k == 2) {               /* and one with work that stays here */
                cut();
                settle();
                type("here");
            }
            doc_close(d);
            d = NULL;
            end();
            begin();
            CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
            settle();
            later(DOC_SEND_MS + 10);
            CHECK_EQ(doc_share(d), DOC_R_SHARED);
            CHECK(doc_rem_lost() == NULL);
            CHECK_EQ(srv.rev, k == 2 ? 20 : 18);
        }
        end();
    }
}

/* It stopped while a batch of others was being put in: nobody knows how much of it is
 * there. doc_open() cuts it, and the server sends it again (transform.md, 3.5). */
static void test_torn(void)
{
    char was[40];
    u32 rev;

    attached();
    rev = doc_link(d)->srv_rev;
    was[0] = 'o';
    gus_strlcpy(was + 1, head(sizeof was - 2), sizeof was - 1);
    other("o", 0);                      /* revision 18, of which he was not told */
    CHECK_EQ(jr_server(&d->j, d->rev, d->clock, d->author, JRS_REV, 1, 18, 0, 0), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_link_close(d);
    doc_abandon(d);
    d = NULL;
    end();
    line_up = 0;
    begin();
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    CHECK(doc_share(d) != DOC_R_COPY);
    CHECK(doc_rem_lost() == NULL);
    CHECK_EQ(doc_link(d)->srv_rev, rev + 1);
    CHECK_STR(head(sizeof was - 1), was);
    end();
}

/* A key waits for eight messages at the most. */
static void test_turn(void)
{
    u32 was;
    int i;

    attached();
    for (i = 0; i < 12; i++)
        other("o", 1);
    was = doc_link(d)->srv_rev;
    CHECK_EQ(doc_rem_idle(&due), 1);
    CHECK_EQ(doc_link(d)->srv_rev, was + 8);
    settle();
    CHECK_EQ(doc_link(d)->srv_rev, was + 12);
    end();
}

/* ================= power failures ================= */

/* The machine stops before the n-th step of a first copy that is attached at the end.
 * 0: the copy was over before. */
static int stop_at(long n, int lose)
{
    const char *at, *noted;
    u32 size;
    OsFile f;
    new_server();
    begin();
    steps = 0;
    part_len = part_safe = 0;
    die_at = n;
    (void)fetch();
    if (!dead) {
        open_it();
        settle();
    }
    /* All that is in memory is gone. */
    if (d != NULL)
        doc_discard(d);
    d = NULL;
    doc_rem_end();
    line_up = 0;
    if (!dead)
        return 0;
    at = there(doc_at) ? doc_at : part_at;      /* it may have its name already */
    if (lose && there(at) && size_of(at) > part_safe) {
        f = os_open(at, OS_RDWR);
        CHECK_EQ(os_truncate(f, part_safe), GE_OK);
        os_close(f);
    }
    /* What the link file says is there is there. */
    noted = there(link_at) ? strstr(file(link_at), "\npart ") : NULL;
    if (noted != NULL && there(part_at))
        CHECK(strtoul(strrchr(noted, ' '), NULL, 10) <= size_of(part_at));
    /* Whole, or not there. */
    if (there(doc_at)) {
        CHECK_EQ(crc_of(doc_at, &size), srv.crc);
        CHECK_EQ(size, srv.size);
    }
    return 1;
}

static void test_power(void)
{
    long n;
    int lose, more = 1, resumed = 0, was_there = 0, kept;
    u32 size;

    for (n = 1; more; n++)
        for (lose = 0; lose < 2 && more; lose++) {
            wipe();
            more = stop_at(n, lose);
            if (!more)
                break;
            kept = there(doc_at);
            was_there += kept;
            new_server();
            begin();
            CHECK_EQ(fetch(), GE_OK);
            CHECK_EQ(srv.opens, kept ? 0 : 1);  /* and not twice: the part was good */
            if (!kept && srv.open.offset > 0)
                resumed++;
            CHECK_EQ(crc_of(doc_at, &size), srv.crc);
            CHECK(!there(part_at));
            open_it();
            settle();
            CHECK_EQ(doc_share(d), DOC_R_SHARED);
            CHECK(doc_rem_lost() == NULL);
            other("x", 1);
            settle();
            CHECK_STR(head(1), "x");
            type("w");
            later(DOC_SEND_MS + 10);
            CHECK_EQ(srv.rev, 19);
            end();
        }
    /* Right after it was attached for the first time: what the journal says of it was not
     * on the disk yet, or the link file still has it. */
    wipe();
    new_server();
    begin();
    CHECK_EQ(fetch(), GE_OK);
    open_it();
    (void)doc_rem_idle(&due);
    CHECK(doc_link(d) != NULL);
    doc_link_close(d);
    doc_abandon(d);
    d = NULL;
    end();
    line_up = 0;
    begin();
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    CHECK(doc_rem_lost() == NULL);
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    end();
    CHECK(n > 20);
    CHECK(resumed > 2);
    CHECK(was_there > 1);
    printf("%ld points, %d taken up again, %d whole\n", n - 1, resumed, was_there);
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
    GT_RUN(test_ordinary);
    GT_RUN(test_shelf);
    GT_RUN(test_names);
    GT_RUN(test_part);
    GT_RUN(test_words);
    GT_RUN(test_joining);
    GT_RUN(test_tries);
    GT_RUN(test_refused);
    GT_RUN(test_queue);
    GT_RUN(test_close);
    GT_RUN(test_history);
    GT_RUN(test_torn);
    GT_RUN(test_turn);
    GT_RUN(test_presence);
    GT_RUN(test_power);
    return GT_END();
}
