/* t_rem.h -- for tests of shared documents at a client (src/doc/docrem.c,
 * src/link/lkclient.c). The server is played here: it does what the test tells it, message
 * by message. The line between the two lies in memory and the clock is the test's, so a
 * wait of thirty seconds is over at once; real lines and gusd are in tests/link. */
#ifndef T_REM_H
#define T_REM_H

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
    u8 hold;                    /* or does not answer an OPEN, */
    u8 mute;                    /* or nothing about batches */
    u8 then, status, role;
    u8 fork;                    /* `then` is only for who is of an older epoch */
    u8 login;
    u8 store;                   /* the last byte of its number */
    u32 epoch;
    u32 give;                   /* bytes of a copy that it sends now */
    u8 newer;                   /* the copy is not the one that he has a part of */
    u8 ending;                  /* it has sent a CLOSE */
    u8 bob;                     /* all batches are his who has slot 3 */
    u8 spoil;                   /* so many copies get there with a wrong byte */
    /* What it has. */
    LkReader rd;
    u8 rbuf[LK_FRAME_MAX];
    u32 rev, seq;
    u32 size, crc;
    u32 first;                  /* revision that the file is */
    u8 op[OPS][60];             /* of the revisions after `first` */
    u16 nop[OPS];
    u32 own[OPS];               /* seq, if it is a batch of his, with so many */
    u16 nown[OPS];              /* operations */
    /* What it saw. */
    LkOpen open;
    int opens, closes, oks, hellos, byes, windows;
    u32 window;
    u8 channel, copying;
    u32 at;
    u32 most;                   /* of the last CATCHUP */
    int places;                 /* PRESENCEs, and the last one */
    u8 state, count;
    u32 place[DOC_PLACE];
    const char *link_says;      /* in his link file when that comes */
} srv;

static char link_at[GUS_PATH_MAX];
static const char *file(const char *path);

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
    /* Some are by nobody: his slot was given to somebody else. */
    lk_doc_put(&m, d, srv.channel,
               d->kind == DOC_M_REMOTE && (srv.bob || (d->rev & 1)) ? 3 : LK_NOBODY);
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
    if (!srv.own[i]) {
        CHECK_EQ(doc_ops_add(&d.ops, srv.op[i], srv.nop[i], 0), GE_OK);
    } else {                            /* his own list as it came */
        d.ops.h = mem_alloc(srv.nop[i]);
        CHECK(d.ops.h != 0);
        memcpy(mem_lock(d.ops.h), srv.op[i], srv.nop[i]);
        mem_unlock(d.ops.h);
        d.ops.len = srv.nop[i];
        d.ops.n = srv.nown[i];
    }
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
        o->replica = in->replica == 0 ? 0xABCD1234UL
            : srv.then == LK_THEN_UNKNOWN && !copy ? 0xABCD5678UL : in->replica;
        o->epoch = srv.epoch;
        o->rev = srv.rev;
        o->seq = srv.seq;
        o->then = copy ? LK_THEN_COPY
            : srv.fork && in->epoch == srv.epoch ? LK_THEN_CATCHUP : srv.then;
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

#ifdef T_REM_WHO                /* for the tests that define it */
/* Somebody has come to the document, or gone. */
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
#endif

static void srv_batch(const LkMsg *m)
{
    const int i = (int)(srv.rev - srv.first);
    DocMsg d;
    u32 rev;

    CHECK_EQ(lk_doc_get(&d, m, ""), GE_OK);
    if (d.kind == DOC_M_CATCHUP) {
        srv.most = d.most;
        /* What he is told with OPENED is on the disk by now. */
        if (srv.link_says[0])
            CHECK(strstr(file(link_at), srv.link_says) != NULL);
    }
    if (d.kind == DOC_M_CATCHUP && d.most != 0 && srv.rev - d.rev > d.most) {
        lk_doc_free(&d);
        memset(&d, 0, sizeof d);
        d.kind = DOC_M_STALE;
        d.rev = srv.rev;
        srv_doc(&d);
    } else if (d.kind == DOC_M_CATCHUP) {
        for (rev = d.rev + 1; rev <= srv.rev; rev++)
            srv_remote(rev);
        srv_joined();
    } else if (d.kind == DOC_M_OP && !srv.mute) {
        CHECK_EQ(d.rev, srv.rev);       /* the test sees to that */
        CHECK(d.seq > srv.seq);
        CHECK(i < OPS);
        srv.own[i] = srv.seq = d.seq;
        srv.nop[i] = d.ops.len;
        srv.nown[i] = d.ops.n;
        CHECK(d.ops.len <= sizeof srv.op[i]);
        memcpy(srv.op[i], mem_lock(d.ops.h), GUS_MIN(d.ops.len, sizeof srv.op[i]));
        mem_unlock(d.ops.h);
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
        if (!srv.hold)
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

static int n_told[12];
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
static int asked;
static int on_ask(void *ctx, Doc *dd, const DocAsk *a) { asked++; return DOC_ASK_KEEP; }
static const DocRemHost rem_host = { on_tell, on_told, on_ask };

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

    srv.link_says = "";
    srv.then = LK_THEN_CATCHUP;
    srv.fork = srv.hold = 0;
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

static char doc_at[GUS_PATH_MAX], part_at[GUS_PATH_MAX], gj_at[GUS_PATH_MAX], list_at[GUS_PATH_MAX];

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

#endif
