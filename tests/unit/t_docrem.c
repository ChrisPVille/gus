/* t_docrem.c -- shared documents at a client (src/doc/docrem.c, src/link/lkclient.c):
 * the shelf and its files, every state of a link, and power failures at each point of a
 * first copy. The server is played here: it does what the test tells it, message by
 * message. The line between the two lies in memory and the clock is the test's, so a
 * wait of thirty seconds is over at once; real lines and gusd are in tests/link. */
#include "gustext.h"
#include "gusedit.h"
#include "guslink.h"
#include "doc_int.h"
#include "gusmem.h"
#include "gusio.h"
#include "gtest.h"
#include <stdlib.h>

/* ================= what stands below the two modules ================= */

static u32 clock_ms = 0xFFFFF000UL;     /* it wraps around in every test */
static u32 t_ticks(void) { return ++clock_ms; }

/* The line: bytes to the server and from it. */
#define LINE 24000
static u8 to_srv[LINE], to_cl[LINE];
static u16 n_srv, n_cl;
static int line_up;             /* there is a connection */
static int line_broken;         /* the server's end is closed */
static int reachable;           /* there is a server */
static int connects;            /* ever */
static int takes = LINE;        /* bytes that the line takes now */
static int wakes;               /* os_wake_add() without its remove */
static char called[120];

static OsNet t_connect(const char *addr)
{
    connects++;
    gus_strlcpy(called, addr, sizeof called);
    if (!reachable)
        return GE_IO;
    CHECK(!line_up);
    line_up = 1;
    line_broken = n_srv = n_cl = 0;
    return 7;
}

static i16 t_read(OsNet net, u8 *buf, u16 n)
{
    CHECK(net == 7 && line_up);
    n = GUS_MIN(n, n_cl);
    if (n == 0)
        return line_broken ? GE_EOF : 0;
    memcpy(buf, to_cl, n);
    memmove(to_cl, to_cl + n, (u16)(n_cl - n));
    n_cl = (u16)(n_cl - n);
    return (i16)n;
}

static i16 t_write(OsNet net, const u8 *buf, u16 n)
{
    CHECK(net == 7 && line_up);
    if (line_broken)
        return GE_IO;
    n = (u16)GUS_MIN(n, GUS_MIN(takes, LINE - n_srv));
    memcpy(to_srv + n_srv, buf, n);
    n_srv = (u16)(n_srv + n);
    if (takes != LINE)
        takes -= n;
    return (i16)n;
}

static void t_close(OsNet net)
{
    CHECK(net == 7 && line_up);
    CHECK_EQ(wakes, 0);                 /* or the loop waits for what is gone */
    line_up = 0;
}

static int t_wait(OsNetWait *w, u16 n, u32 ms) { clock_ms += ms; return 0; }
#ifndef GUS_DOS
static int t_fd(OsNet net) { return 99; }
static int t_wake_add(int fd) { CHECK_EQ(fd, 99); wakes++; return GE_OK; }
static void t_wake_remove(int fd) { CHECK_EQ(fd, 99); wakes--; }
#endif
static void t_sleep(u16 ms) { clock_ms += ms; }
static u8 chance;
static int t_random(u8 *b, u16 n) { memset(b, chance, n); return GE_OK; }

/* Files: the machine can stop just before the step die_at; after that nothing happens
 * to a file any more. */
static long steps, die_at;
static int dead;
static u32 part_safe;           /* bytes of the part that are on the disk for certain */
static u32 part_len;
static OsFile part_f = -1;
static int next(void)
{
    if (die_at && ++steps == die_at)
        dead = 1;
    return !dead;
}
static int t_rename(const char *a, const char *b)
    { return next() ? os_rename(a, b) : GE_IO; }
static int t_remove(const char *a) { return next() ? os_remove(a) : GE_IO; }
static OsFile t_open(const char *a, int mode)
{
    const char end = a[strlen(a) - 1];
    OsFile f = (mode & OS_CREATE) == 0 || next() ? os_open(a, mode) : GE_IO;

    if (end == 't' || end == 'T')
        part_f = f;
    else if (f == part_f)               /* the number is used again */
        part_f = -1;
    return f;
}
static i16 t_fwrite(OsFile f, const void *p, u16 n)
{
    if (!next())
        return GE_IO;
    if (f == part_f)
        part_len += n;
    return os_write(f, p, n);
}
static int t_sync(OsFile f)
{
    if (!next())
        return GE_IO;
    if (f == part_f)
        part_safe = part_len;
    return os_sync(f);
}
static int t_truncate(OsFile f, u32 n)
{
    if (!next())
        return GE_IO;
    if (f == part_f)
        part_len = part_safe = n;
    return os_truncate(f, n);
}

#define os_ticks t_ticks
#define os_net_connect t_connect
#define os_net_read t_read
#define os_net_write t_write
#define os_net_close t_close
#define os_net_wait t_wait
#define os_net_fd t_fd
#define os_wake_add t_wake_add
#define os_wake_remove t_wake_remove
#define os_sleep t_sleep
#define os_random t_random
#define os_rename t_rename
#define os_remove t_remove
#define os_open t_open
#define os_write t_fwrite
#define os_sync t_sync
#define os_truncate t_truncate
#include "lkclient.c"
#include "docrem.c"
#include "docpres.c"
#undef os_ticks
#undef os_rename
#undef os_remove
#undef os_open
#undef os_write
#undef os_sync
#undef os_truncate

/* ================= the server ================= */

#ifdef GUS_HOST
#define LENGTH 100000UL
#define MEMORY 2000000UL
#else
#define LENGTH 36000UL
#define MEMORY 300000UL
#endif
#define NO 42
#define OPS 12

static struct {
    /* What the test decides. */
    u8 silent;                  /* it says nothing, */
    u8 mute;                    /* or nothing about batches */
    u8 then, status, role;
    u8 login;
    u8 store;                   /* the last byte of its number */
    u32 epoch;
    u32 give;                   /* bytes of a copy that it sends now */
    u8 newer;                   /* the copy is not the one that he has a part of */
    u8 ending;                  /* it has sent a CLOSE */
    u8 spoil;                   /* so many copies get there with a wrong byte */
    /* What it has. */
    LkReader rd;
    u8 rbuf[LK_FRAME_MAX];
    u32 rev, seq;
    u32 size, crc;
    u32 first;                  /* revision that the file is */
    u8 op[OPS][60];             /* of the revisions after `first` */
    u16 nop[OPS];
    u32 own[OPS];               /* seq, if it is a batch of his */
    /* What it saw. */
    LkOpen open;
    int opens, closes, oks, hellos, byes, windows;
    u32 window;
    u8 channel, copying;
    u32 at;
    int places;                 /* PRESENCEs, and the last one */
    u8 state, count;
    u32 place[DOC_PLACE];
} srv;

static void srv_send(LkMsg *m, int kind)
{
    static u8 buf[6000];
    u16 n;

    m->kind = (u8)kind;
    CHECK_EQ(lk_msg_frames(m, LK_SERVER, kind <= LK_AUTH ? LK_FRAME_MIN : LK_FRAME_MAX,
                           buf, sizeof buf, &n), GE_OK);
    CHECK(n_cl + n <= LINE);
    if (n_cl + n > LINE)
        return;
    memcpy(to_cl + n_cl, buf, n);
    n_cl = (u16)(n_cl + n);
}

static void srv_doc(DocMsg *d)
{
    LkMsg m;

    d->who = "";
    lk_doc_put(&m, d, srv.channel, d->kind == DOC_M_REMOTE ? 3 : LK_NOBODY);
    srv_send(&m, m.kind);
}

static void srv_remote(u32 rev)
{
    const int i = (int)(rev - srv.first - 1);
    DocMsg d;

    memset(&d, 0, sizeof d);
    d.kind = DOC_M_REMOTE;
    d.rev = rev;
    d.seq = srv.own[i];
    if (!srv.own[i])
        CHECK_EQ(doc_ops_add(&d.ops, srv.op[i], srv.nop[i], 0), GE_OK);
    srv_doc(&d);
    doc_ops_free(&d.ops);
}

static void srv_joined(void)
{
    DocMsg d;

    memset(&d, 0, sizeof d);
    d.kind = DOC_M_JOINED;
    d.rev = srv.rev;
    d.seq = srv.seq;
    srv_doc(&d);
}

/* Somebody else puts s at the beginning. */
static void other(const char *s, int tell)
{
    const int i = (int)(srv.rev - srv.first);

    CHECK(i < OPS);
    srv.nop[i] = tx_op_insert(srv.op[i], sizeof srv.op[i], 0, (const u8 *)s,
                              (u16)strlen(s), 0);
    srv.own[i] = 0;
    srv.rev++;
    if (tell)
        srv_remote(srv.rev);
}

static void srv_opened(void)
{
    LkMsg m;
    LkOpened *o = &m.u.opened;
    const LkOpen *in = &srv.open;
    const int copy = in->flags & LK_OPEN_NEW;

    memset(&m, 0, sizeof m);
    m.channel = srv.channel;
    o->status = srv.status;
    if (srv.status == 0) {
        o->role = srv.role;
        o->slot = 2;
        o->mark = 'A';
        o->replica = copy || in->replica == 0 ? 0xABCD1234UL : in->replica;
        o->epoch = srv.epoch;
        o->rev = srv.rev;
        o->seq = srv.seq;
        o->then = copy ? LK_THEN_COPY : srv.then;
        if (o->then != LK_THEN_CATCHUP) {
            o->size = srv.size;
            o->copy_rev = srv.first;
            o->copy_crc = srv.crc;
            if ((in->flags & LK_OPEN_PART) && in->copy_rev == srv.first &&
                in->copy_crc == srv.crc && !srv.newer)
                o->offset = in->offset;
            srv.copying = 1;
            srv.at = o->offset;
            srv.window = in->window;
        }
        srv.oks++;
    }
    srv_send(&m, LK_OPENED);
}

static void srv_copy(void)
{
    static u8 buf[LK_FRAME_MAX];
    OsFile f;
    LkMsg m;
    u16 n;

    if (!srv.copying)
        return;
    f = os_open("base.gw", OS_RD);
    CHECK(f >= 0);
    os_seek(f, (i32)srv.at, OS_SEEK_SET);
    memset(&m, 0, sizeof m);
    m.channel = srv.channel;
    while (srv.at < srv.size && srv.give > 0 && srv.window > 0 &&
           n_cl < LINE - LK_FRAME_MAX - 100) {
        n = (u16)GUS_MIN(GUS_MIN(srv.give, srv.window), LK_FRAME_MAX - 10);
        n = (u16)os_read(f, buf, n);
        if (srv.spoil && srv.at < 3000)
            buf[n / 2] ^= 1;
        m.u.bytes.p = buf;
        m.u.bytes.n = n;
        srv_send(&m, LK_SNAP);
        srv.at += n;
        srv.window -= n;
        srv.give -= n;
    }
    os_close(f);
    if (srv.at == srv.size) {
        srv.copying = 0;
        srv.spoil = (u8)(srv.spoil ? srv.spoil - 1 : 0);
        memset(&m, 0, sizeof m);
        m.channel = srv.channel;
        m.u.whole.rev = srv.first;
        m.u.whole.size = srv.size;
        m.u.whole.crc = srv.crc;
        srv_send(&m, LK_SNAP_END);
    }
}

static void srv_batch(const LkMsg *m)
{
    const int i = (int)(srv.rev - srv.first);
    DocMsg d;
    u32 rev;

    CHECK_EQ(lk_doc_get(&d, m, ""), GE_OK);
    if (d.kind == DOC_M_CATCHUP) {
        for (rev = d.rev + 1; rev <= srv.rev; rev++)
            srv_remote(rev);
        srv_joined();
    } else if (d.kind == DOC_M_OP && !srv.mute) {
        CHECK_EQ(d.rev, srv.rev);       /* the test sees to that */
        CHECK(d.seq > srv.seq);
        CHECK(i < OPS);
        srv.own[i] = srv.seq = d.seq;
        srv.rev++;
        lk_doc_free(&d);
        memset(&d, 0, sizeof d);
        d.kind = DOC_M_ACK;
        d.rev = srv.rev;
        d.seq = srv.seq;
        srv_doc(&d);
        return;
    }
    lk_doc_free(&d);
}

static void srv_place(const LkMsg *m)
{
    LkStr left = m->u.presence.at;

    srv.places++;
    srv.state = m->u.presence.state;
    for (srv.count = 0; lk_num_get(&left, &srv.place[srv.count]) == 1; srv.count++)
        ;
    CHECK_EQ(srv.count, m->u.presence.count);
}

static void srv_msg(const LkRaw *raw)
{
    LkMsg m, out;

    CHECK_EQ(lk_msg_get(&m, raw, LK_CLIENT), GE_OK);
    memset(&out, 0, sizeof out);
    switch (m.kind) {
    case LK_HELLO:
        srv.hellos++;
        /* That of the program, though nothing of Calc has run here. */
        CHECK_EQ(m.u.hello.formula, FM_CODE_VERSION);
        if (srv.silent)
            return;
        out.u.hello_s.major = LK_MAJOR;
        out.u.hello_s.frame = LK_FRAME_MAX;
        out.u.hello_s.message = LK_MSG_MAX;
        out.u.hello_s.login = srv.login;
        out.u.hello_s.ping = 60;
        out.u.hello_s.store[7] = srv.store;
        out.u.hello_s.name = str("mill");
        srv_send(&out, LK_HELLO);
        CHECK_EQ(lk_reader_limits(&srv.rd, LK_FRAME_MAX, LK_MSG_MAX), GE_OK);
        return;
    case LK_AUTH:
        CHECK_EQ(m.u.auth.step, 5);
        out.u.auth.step = 6;
        out.u.auth.name = str("ann");
        srv_send(&out, LK_AUTH);
        return;
    case LK_BYE:
        srv.byes++;
        return;
    case LK_OPEN:
        srv.opens++;
        srv.open = m.u.open;
        srv.channel = m.channel;
        CHECK_EQ(m.u.open.doc, NO);
        lk_reader_open(&srv.rd, m.channel, 1);
        srv_opened();
        return;
    case LK_CLOSE:
        srv.closes++;
        srv.copying = 0;
        if (srv.ending) {               /* the answer to ours */
            srv.ending = 0;
            return;
        }
        out.channel = m.channel;
        srv_send(&out, LK_CLOSE);
        lk_reader_open(&srv.rd, m.channel, 0);
        return;
    case LK_WINDOW:
        srv.windows++;
        srv.window += m.u.number;
        return;
    case LK_PRESENCE:
        srv_place(&m);
        return;
    case LK_PONG:
        CHECK_EQ(m.u.ping, 33);
        srv.windows += 100;
        return;
    }
    srv_batch(&m);
}

static void srv_step(void)
{
    LkRaw raw;
    u16 at = 0, used;
    int rc;

    if (!line_up || line_broken)
        return;
    while (at < n_srv) {
        rc = lk_read(&srv.rd, to_srv + at, (u16)(n_srv - at), &used, &raw);
        CHECK(rc >= 0);
        if (rc < 0)
            break;
        at = (u16)(at + used);
        if (rc > 0) {
            srv_msg(&raw);
            lk_read_done(&srv.rd);
        }
    }
    n_srv = 0;
    srv_copy();
}

static void cut(void)
{
    line_broken = 1;
}

/* ================= the client ================= */

static int n_told[8];
static DocRemTold last;
static char last_text[60];
static Doc *d;
static u16 due;

static void on_told(const DocRemTold *t)
{
    n_told[t->what]++;
    last = *t;
    gus_strlcpy(last_text, t->text, sizeof last_text);
}
static void on_tell(void *ctx, Doc *dd, const DocTold *t) { }
static const DocRemHost rem_host = { on_tell, on_told };

static int count(int what)
{
    const int n = n_told[what];

    n_told[what] = 0;
    return n;
}

/* A connection begins anew at the server, too. */
static void srv_turn(void)
{
    static int had;

    if (connects != had) {
        had = connects;
        lk_reader_close(&srv.rd);
        lk_reader_init(&srv.rd, srv.rbuf, sizeof srv.rbuf);
        srv.copying = 0;
    }
    if (!srv.silent || srv.hellos == 0)
        srv_step();
}

static void turn(void)
{
    srv_turn();
    (void)doc_rem_idle(&due);
}

/* He is let in, but his CATCHUP gets no answer: the test gives it. */
static void no_catchup(void)
{
    const int want = srv.oks + 1;
    int i;

    for (i = 0; i < 60 && srv.oks < want; i++)
        turn();
    CHECK_EQ(srv.oks, want);
    CHECK(n_srv > 0);
    n_srv = 0;
    (void)doc_rem_idle(&due);
}

/* Until nothing more happens; no time passes that is worth speaking of. */
static void settle(void)
{
    int i;

    for (i = 0; i < 60; i++)
        turn();
}

static void later(u32 ms)
{
    clock_ms += ms;
    settle();
}

static void begin(void)
{
    memset(n_told, 0, sizeof n_told);
    dead = 0;
    die_at = 0;
    doc_rem_begin(&rem_host);
}

static void end(void)
{
    if (d != NULL)
        doc_close(d);
    d = NULL;
    doc_rem_end();
    CHECK_EQ(line_up, 0);
    line_up = 1;                        /* what he said at last */
    srv_step();
    line_up = 0;
    CHECK_EQ(wakes, 0);
    CHECK_EQ(doc_rem_on, 0);
}

static void new_server(void)
{
    int i;

    srv.silent = srv.mute = srv.status = srv.newer = srv.spoil = 0;
    srv.login = LK_LOGIN_ACCOUNT;
    srv.role = 3;
    srv.store = 9;
    srv.epoch = 1;
    srv.give = 0xFFFFFFFFUL;
    srv.rev = srv.first = 17;
    srv.seq = 0;
    srv.opens = srv.closes = srv.oks = srv.hellos = srv.byes = srv.windows = 0;
    for (i = 0; i < OPS; i++)
        srv.nop[i] = 0;
    reachable = 1;
}

/* ---- files ---- */

static char doc_at[GUS_PATH_MAX], part_at[GUS_PATH_MAX], link_at[GUS_PATH_MAX],
    gj_at[GUS_PATH_MAX], list_at[GUS_PATH_MAX];

static int there(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK;
}

static u32 size_of(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK ? st.size : 0;
}

static void wipe(void)
{
    os_remove(doc_at);
    os_remove(part_at);
    os_remove(link_at);
    os_remove(gj_at);
    os_remove(list_at);
}

static const char *file(const char *path)
{
    static char buf[600];
    OsFile f = os_open(path, OS_RD);
    i16 n = 0;

    if (f >= 0) {
        n = os_read(f, buf, sizeof buf - 1);
        os_close(f);
    }
    buf[GUS_MAX(n, 0)] = '\0';
    return buf;
}

static u32 crc_of(const char *path, u32 *size)
{
    static u8 buf[2000];
    OsFile f = os_open(path, OS_RD);
    u32 crc = 0;
    i16 n;

    *size = 0;
    if (f < 0)
        return 0;
    while ((n = os_read(f, buf, sizeof buf)) > 0) {
        crc = gus_crc32(crc, buf, (u16)n);
        *size += (u32)n;
    }
    os_close(f);
    return crc;
}

/* The document that the server has: LENGTH letters. */
static void make_base(void)
{
    static u8 op[1100];
    static char line[1000];
    Doc *b;
    u32 n;
    u16 i;

    for (i = 0; i < sizeof line; i++)
        line[i] = (char)(i % 9 == 8 ? ' ' : 'a' + (i * 7 + i / 80) % 26);
    CHECK_EQ(doc_open(&b, &ed_doctype_write, "base.gw", DOC_CREATE, NULL), GE_OK);
    for (n = 0; n < LENGTH; n += sizeof line + 1) {
        CHECK_EQ(doc_apply(b, op, tx_op_insert(op, sizeof op, 0, (const u8 *)"\n", 1,
                                               0), 0), GE_OK);
        CHECK_EQ(doc_apply(b, op, tx_op_insert(op, sizeof op, 0, (const u8 *)line,
                                               sizeof line, 0), 0), GE_OK);
    }
    CHECK_EQ(doc_save(b), GE_OK);
    doc_close(b);
    srv.crc = crc_of("base.gw", &srv.size);
    CHECK(srv.size > LENGTH);
}

static void paths(void)
{
    char dir[GUS_PATH_MAX], a[GUS_PATH_MAX];
    const int dos = os_names_83();

    CHECK_EQ(os_dir_data(dir, sizeof dir), GE_OK);
    CHECK_EQ(os_path_join(a, sizeof a, dir, dos ? "SHARED" : "shared"), GE_OK);
    CHECK_EQ(os_path_join(dir, sizeof dir, a, "mill"), GE_OK);
    CHECK_EQ(os_path_join(doc_at, sizeof doc_at, dir, "0000002A.gw"), GE_OK);
    CHECK_EQ(os_path_join(part_at, sizeof part_at, dir, "0000002A.gwt"), GE_OK);
    CHECK_EQ(os_path_sidecar(link_at, sizeof link_at, doc_at, 'k'), GE_OK);
    CHECK_EQ(os_path_sidecar(gj_at, sizeof gj_at, doc_at, 'j'), GE_OK);
    CHECK_EQ(os_dir_config(dir, sizeof dir), GE_OK);
    CHECK_EQ(os_path_join(list_at, sizeof list_at, dir, "servers"), GE_OK);
}

/* ---- what he does ---- */

#define ADDR "unix:/srv/sock"

static int fetch(void)
{
    DocRemGet g;
    int i, rc = doc_rem_get(ADDR, NO, "gw");

    if (rc != GE_OK)
        return rc;
    for (i = 0; i < 400 && (rc = doc_rem_got(&g)) == GE_BUSY; i++) {
        turn();
        clock_ms += 10;
    }
    if (rc == GE_OK)
        CHECK_STR(g.path, doc_at);
    return rc;
}

static void open_it(void)
{
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    if (d == NULL)
        exit(GT_END());                 /* there is nothing to go on with */
    doc_rem_get_end();
}

/* A session with the document, attached. */
static void attached(void)
{
    wipe();
    new_server();
    begin();
    CHECK_EQ(fetch(), GE_OK);
    open_it();
    settle();
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
}

static void type(const char *s)
{
    u8 op[60];

    CHECK_EQ(doc_apply(d, op, tx_op_insert(op, sizeof op, 0, (const u8 *)s,
                                           (u16)strlen(s), 0), 0), GE_OK);
}

/* What the document begins with. */
static const char *head(int n)
{
    static char buf[40];
    const TxDoc *t = (const TxDoc *)doc_model(d);
    int i;

    for (i = 0; i < n; i++)
        buf[i] = (char)tx_char(t->text, (u32)i);
    buf[n] = '\0';
    return buf;
}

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
    end();

    /* It does not open it: for good, or for now. */
    begin();
    new_server();
    srv.status = LK_CODE(GE_BUSY);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    CHECK_EQ(srv.opens, 1);
    CHECK_EQ(n_told[DOC_RT_SHUT], 0);
    later(20000UL);
    CHECK_EQ(srv.opens, 1);
    srv.status = LK_CODE(GE_NOTFOUND);
    later(11000UL);
    CHECK_EQ(srv.opens, 2);
    CHECK_EQ(count(DOC_RT_SHUT), 1);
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
    /* Work that the server does not have when it closes: until step 10 of transform.md
     * a copy like that cannot go on, but it is there. */
    cut();
    settle();
    type("only here");
    end();
    begin();
    CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
    settle();
    CHECK_STR(head(9), "only here");
    CHECK_EQ(doc_share(d), DOC_R_COPY);
    CHECK(doc_rem_lost() == d);
    CHECK_EQ(doc_rem_renew(d), 0);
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
            doc_close(d);
            d = NULL;
            end();
            begin();
            CHECK_EQ(doc_open(&d, &ed_doctype_write, doc_at, 0, NULL), GE_OK);
            settle();
            CHECK_EQ(doc_share(d), DOC_R_SHARED);
            CHECK(doc_rem_lost() == NULL);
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
    CHECK(doc_rem_lost() == d);
    end();
}

/* The server has nothing to join it to. */
static void test_lost(void)
{
    u32 size;

    attached();
    CHECK(doc_rem_lost() == NULL);
    cut();
    settle();
    type("mine");
    srv.then = LK_THEN_UNKNOWN;
    srv.epoch = 2;
    later(3000);
    CHECK_EQ(doc_share(d), DOC_R_COPY);
    CHECK(doc_rem_lost() == d);
    CHECK_EQ(srv.closes, 1);            /* the copy is not wanted on this channel */
    CHECK_EQ(doc_rem_renew(d), 0);      /* there is work of his in it */
    doc_rem_aside(d);
    CHECK(doc_link(d) == NULL);
    CHECK(doc_rem_lost() == NULL);
    CHECK_EQ(doc_rem_fetch(), GE_EXISTS);       /* it still lies there */
    CHECK(there(doc_at));
    srv.then = LK_THEN_CATCHUP;
    /* The same again, saved elsewhere. */
    doc_close(d);
    d = NULL;
    attached();
    cut();
    settle();
    type("mine");
    srv.then = LK_THEN_LOST;
    later(3000);
    CHECK(doc_rem_lost() == d);
    doc_rem_aside(d);
    CHECK_EQ(doc_save_as(d, "aside.gw"), GE_OK);
    srv.then = LK_THEN_CATCHUP;
    CHECK_EQ(doc_rem_fetch(), GE_OK);
    settle();
    CHECK_STR(head(4), "mine");
    CHECK_EQ(doc_share(d), DOC_R_COPY);
    doc_close(d);
    CHECK_EQ(crc_of(doc_at, &size), srv.crc);
    open_it();
    settle();
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    /* Nothing of his own: there is nothing to put aside. */
    cut();
    settle();
    srv.then = LK_THEN_UNKNOWN;
    later(3000);
    CHECK(doc_rem_lost() == d);
    CHECK_EQ(doc_rem_renew(d), 1);
    CHECK_EQ(doc_rem_has(doc_at), 1);
    doc_close(d);
    CHECK_EQ(doc_rem_has(doc_at), 0);
    srv.then = LK_THEN_CATCHUP;
    CHECK_EQ(doc_rem_fetch(), GE_OK);
    settle();
    open_it();
    settle();
    CHECK_EQ(doc_share(d), DOC_R_SHARED);
    end();
    os_remove("aside.gw");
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

static void srv_who(int slot, int here, const char *name)
{
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.channel = srv.channel;
    m.u.who.here = (u8)here;
    m.u.who.slot = (u8)slot;
    if (here) {
        m.u.who.mark = (u8)gus_toupper((u8)*name);
        m.u.who.role = 3;
        m.u.who.name = str(name);
        m.u.who.full = str("Somebody");
    }
    srv_send(&m, LK_WHO);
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
    other("abc", 1);
    settle();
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
    GT_RUN(test_behind);
    GT_RUN(test_lost);
    GT_RUN(test_presence);
    GT_RUN(test_power);
    return GT_END();
}
