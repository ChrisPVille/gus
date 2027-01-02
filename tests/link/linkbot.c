/* linkbot.c -- clients of a workgroup server without a screen, for tests of gusd
 * (docs/phase3/server.md, 8.2). Each has a document with a real DocLink and a link of
 * its own to a real gusd over the Unix socket of its store; what they change is made by
 * the generators of the fuzzer (tests/unit/t_xffuzz.c).
 *
 *   linkbot base TYPE SEED FILE          the document that a session SEED begins with
 *   linkbot sbase SESSION FILE           and a recorded one
 *   linkbot sum TYPE FILE                the checksum of a saved document
 *   linkbot touch FILE                   a word more in a text, by who runs this
 *   linkbot users STORE NAME:PASS...     users; no password: may log in by account only
 *   linkbot fuzz STORE NAME TYPE SEED CLIENTS STEPS
 *         a session of t_xffuzz in which gusd is the server: one step after the other
 *   linkbot play STORE NAME SESSION      a recorded session (tests/data/xf) the same way;
 *         its second part has the document 2-NAME
 *   linkbot free STORE NAME TYPE SEED FIRST LAST CHANGES
 *         the clients FIRST to LAST work at the same time, each when it likes; other
 *         processes can have others of the same document
 *   linkbot keep STORE NAME TYPE SEED FIRST LAST CHANGES PAUSE
 *         as free, while gusd ends and is started again: they come back until they have
 *         made their changes, half of them PAUSE ms after the others, and all is quiet.
 *         Who is told that his copy has what was lost (4.5) puts it aside, as N-NAME
 *   linkbot mark STORE NAME FIRST N MS   FIRST puts N words into a text, one each MS, and
 *         prints each that the server has acknowledged; ends well if the server stops
 *   linkbot load STORE NAME [MS]  opens NAME while another link asks for an answer all the
 *         time: how long the opening takes, and how long that link waits at the most.
 *         MS: what it may wait
 *   linkbot steps STORE FILE             what the lines of FILE say: see steps()
 *
 * In `fuzz` and `play` the calls of docserv.c that t_xf.h makes go over the line: the
 * server's document of the session is that of one more client, who only looks on. */
#include "gusform.h"
#include "gusres.h"
#include "gustui.h"
#define TR_SCHEMA tui_str(STR_CD_SCHEMA)
#include "guslink.h"
#include "lkauth.h"
#include "doclink.h"
#include "gusos.h"

static int r_srv_open(DocSrv **out, Doc *d, const DocSrvHost *host, void *ctx,
                      u32 rev);
static void r_srv_limit(DocSrv *s, u16 back, u16 mem);
static void r_srv_close(DocSrv *s);
static int r_srv_join(DocSrv *s, int no, const char *name);
static void r_srv_leave(DocSrv *s, int no);
static int r_srv_msg(DocSrv *s, int no, const DocMsg *m);
static void r_srv_check(DocSrv *s);
static u32 r_srv_rev(const DocSrv *s);
static u32 r_srv_seq(const DocSrv *s, int no);

#define doc_srv_open r_srv_open
#define doc_srv_limit r_srv_limit
#define doc_srv_close r_srv_close
#define doc_srv_join r_srv_join
#define doc_srv_leave r_srv_leave
#define doc_srv_msg r_srv_msg
#define doc_srv_check r_srv_check
#define doc_srv_rev r_srv_rev
#define doc_srv_seq r_srv_seq
#define main fuzz_main
int fuzz_main(int argc, char **argv);
#include "t_xffuzz.c"
#undef main
#define type_of ses_type_of
#include "t_xfses.h"
#undef type_of
#include "ca_rule.h"

/* ================= a link ================= */

#define BOTS 8
#define MIRROR (BOTS - 1)           /* who looks on */
#define PATIENCE 30000UL            /* ms that an answer may take */
#define OUT 65536U

typedef struct Bot {
    OsNet net;                      /* -1: none */
    LkReader rd;
    u8 buf[LK_FRAME_MAX];
    u8 out[OUT];                    /* not taken by the line yet */
    u16 nout;
    u16 frame, message;             /* what holds; message: what HELLO is to say */
    u8 up;                          /* logged in */
    int bye;                        /* the code of a BYE, or GE_EOF; 0: none */
    u32 pongs;
    u8 hello[2][300];
    u16 nhello[2];
    LkHelloS said;                  /* without its texts */
    LkAuth auth;                    /* the last one; its texts are gone */
    u32 auths;
    int error, done;                /* of the last request; 0: none yet */
    u8 code;
    u32 shuts;                      /* CLOSE */
    int shut;                       /* the code of the last one */
    u32 openeds;
    LkOpened opened;
    u32 replica;
    u8 slot;
    OsFile copy;                    /* the first copy, here */
    u32 copied, crc;
    int whole;                      /* SNAP_END came and was right */
    u32 there;                      /* bit of a slot: WHO said somebody is */
    u32 window;
    u32 rev;                        /* of the last answer */
    int answer;                     /* its kind, 0: none yet */
    u32 acked;                      /* the last batch that was acknowledged */
    u32 check_rev, check_sum, checks;
    int pass;                       /* answers are not for the document */
    u32 remotes;
    u32 epoch;                      /* of the last OPENED */
    u32 told;                       /* PROGRESS that came before it */
    u8 opening;                     /* OPEN went out */
    u8 half;                        /* only so much of a message goes out */
} Bot;

static Bot bots[BOTS];
static const char *store;
static u32 entry;
static char users[DOC_SRV_CLIENTS][LK_USER_MAX + 1];    /* by slot */
static void (*heard)(int b, const DocMsg *m);   /* a message of a document */
static int link_fails;

static void fail(const char *what, int b, long n)
{
    link_fails++;
    gt_fails++;
    printf("FAIL linkbot: link %d: %s (%ld)\n", b, what, n);
}

static void gone(int b, int why)
{
    Bot *t = &bots[b];

    if (t->net < 0)
        return;
    os_net_close(t->net);
    lk_reader_close(&t->rd);
    t->net = -1;
    t->up = 0;
    t->nout = 0;
    if (t->bye == 0)
        t->bye = why;
    if (t->copy >= 0)
        os_close(t->copy);
    t->copy = -1;
}

static void flush(int b)
{
    Bot *t = &bots[b];
    i16 n;

    if (t->net < 0 || t->nout == 0)
        return;
    n = os_net_write(t->net, t->out, (u16)GUS_MIN(t->nout, 32000U));
    /* After an error there can still be something to read. */
    if (n < 0)
        n = (i16)GUS_MIN(t->nout, 32000U);
    t->nout = (u16)(t->nout - n);
    memmove(t->out, t->out + n, t->nout);
}

static void raw(int b, const u8 *p, u16 n)
{
    Bot *t = &bots[b];

    if (t->net < 0)
        return;
    if (n > OUT - 1 - t->nout) {
        fail("too much waits to go out", b, t->nout);
        return;
    }
    memcpy(t->out + t->nout, p, n);
    t->nout = (u16)(t->nout + n);
    flush(b);
}

static void post(int b, LkMsg *m)
{
    static u8 p[32000];
    u16 n;
    const int rc = lk_msg_frames(m, LK_CLIENT, bots[b].frame, p, sizeof p, &n);

    if (rc != GE_OK)
        fail("a message cannot be made", b, m->kind * 1000L - rc);
    else
        raw(b, p, (u16)(bots[b].half ? n / 2 : n));
}

/* Messages that go to and fro and no time passes: one is the cause of the next, for ever.
 * The last ones are told. */
static void endless(int b, const DocMsg *d)
{
    static struct { u8 b, kind; int why; u32 rev, seq, most; } last[12];
    static u32 at, n;
    const u32 now = os_ticks();
    int i;

    if (now != at)
        n = 0;
    at = now;
    i = (int)(n++ % 12);
    last[i].b = (u8)b;
    last[i].kind = d->kind;
    last[i].why = d->why;
    last[i].rev = d->rev;
    last[i].seq = d->seq;
    last[i].most = d->most;
    if (n != 60000UL)
        return;
    for (i = 0; i < 12; i++)
        printf("ENDLESS %s message %d revision %lu batch %lu why %d most %lu\n",
               xf_name[last[i].b], last[i].kind, (unsigned long)last[i].rev,
               (unsigned long)last[i].seq, last[i].why, (unsigned long)last[i].most);
    fail("messages without end", b, d->kind);
}

static void post_doc(int b, const DocMsg *d)
{
    LkMsg m;

    endless(b, d);
    lk_doc_put(&m, d, 1, LK_NOBODY);
    bots[b].answer = 0;
    post(b, &m);
}

static void post_kind(int b, int kind, int channel)
{
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.kind = (u8)kind;
    m.channel = (u8)channel;
    post(b, &m);
}

static u32 since;

static void patient(void)
{
    since = os_ticks();
}

static void doc_came(int b, const LkMsg *m)
{
    Bot *t = &bots[b];
    const u8 slot = m->u.doc.slot;
    DocMsg d;

    if (lk_doc_get(&d, m, slot < DOC_SRV_CLIENTS &&
                          (m->kind == LK_REMOTE || m->kind == LK_NAK)
                              ? users[slot] : "") != GE_OK) {
        fail("no memory for a message", b, m->kind);
        return;
    }
    endless(b, &d);
    if (d.kind == DOC_M_CHECK) {
        t->check_rev = d.rev;
        t->check_sum = d.sum;
        t->checks++;
    }
    if (d.kind == DOC_M_REMOTE)
        t->remotes++;
    if (d.kind == DOC_M_ACK)
        t->acked = d.seq;
    if (d.kind != DOC_M_REMOTE && d.kind != DOC_M_CHECK) {
        t->answer = d.kind;
        t->rev = d.rev;
    }
    if (!t->pass && heard != NULL)
        heard(b, &d);
    lk_doc_free(&d);
}

static void came(int b, const LkRaw *r)
{
    Bot *t = &bots[b];
    LkMsg m;
    const int rc = lk_msg_get(&m, r, LK_SERVER);

    if (rc != GE_OK) {
        fail("what the server sent is no message", b, r->kind * 1000L - rc);
        gone(b, rc);
        return;
    }
    switch (m.kind) {
    case LK_HELLO:
        t->said = m.u.hello_s;
        t->nhello[1] = (u16)GUS_MIN(r->n, sizeof t->hello[1]);
        memcpy(t->hello[1], r->p, t->nhello[1]);
        t->frame = (u16)m.u.hello_s.frame;
        (void)lk_reader_limits(&t->rd, m.u.hello_s.frame, m.u.hello_s.message);
        break;
    case LK_AUTH:
        t->auth = m.u.auth;
        t->auths++;
        break;
    case LK_BYE:
        t->bye = m.u.end.code != 0 ? LK_RC(m.u.end.code) : GE_EOF;
        gone(b, t->bye);
        break;
    case LK_PONG:
        t->pongs++;
        break;
    case LK_ERROR:
        t->error++;
        t->code = m.u.end.code;
        break;
    case LK_DONE:
        t->done++;
        break;
    case LK_OPENED:
        t->opened = m.u.opened;
        t->openeds++;
        if (m.u.opened.status != 0) {
            lk_reader_open(&t->rd, m.channel, 0);
            break;
        }
        t->slot = m.u.opened.slot;
        t->epoch = m.u.opened.epoch;
        t->replica = m.u.opened.replica;
        t->copied = m.u.opened.offset;
        t->whole = 0;
        t->there = 0;
        break;
    case LK_SNAP:
        t->crc = gus_crc32(t->crc, m.u.bytes.p, m.u.bytes.n);
        t->copied += m.u.bytes.n;
        if (m.u.bytes.n > t->window)
            fail("more of a copy than it may send", b, m.u.bytes.n);
        t->window -= m.u.bytes.n;
        if (t->copy >= 0)
            (void)os_write(t->copy, m.u.bytes.p, m.u.bytes.n);
        if (t->window < 400 && t->pass != 2) {
            m.kind = LK_WINDOW;
            m.u.number = 600;
            t->window += 600;
            post(b, &m);
        }
        break;
    case LK_SNAP_END:
        t->whole = t->copied == m.u.whole.size && m.u.whole.size == t->opened.size &&
                   t->crc == m.u.whole.crc && m.u.whole.rev == t->opened.copy_rev;
        if (!t->whole)
            fail("the first copy is damaged", b, (long)t->copied);
        break;
    case LK_CLOSE:
        t->shuts++;
        t->shut = m.u.end.code;
        break;
    case LK_PROGRESS:
        /* The file is being written that he gets a copy of. */
        if (t->opening)
            patient();
        else
            fail("PROGRESS of nothing", b, 0);
        t->told++;
        break;
    case LK_WHO:                    /* each comes once, and goes once if he came */
        if (m.u.who.slot >= DOC_SRV_CLIENTS || m.u.who.slot == t->slot ||
            ((t->there >> m.u.who.slot) & 1) == (m.u.who.here != 0))
            fail("WHO about somebody it cannot be about", b, m.u.who.slot);
        else
            t->there ^= 1UL << m.u.who.slot;
        break;
    default:
        if (m.kind >= LK_OP && m.kind <= LK_CHECK)
            doc_came(b, &m);
        else
            fail("a message that nobody asked for", b, m.kind);
    }
}

static void take(int b)
{
    static u8 in[LK_FRAME_MAX];
    Bot *t = &bots[b];
    const u8 *p = in;
    LkRaw r;
    u16 n, used;
    i16 k = os_net_read(t->net, in, sizeof in);
    int rc = 1;

    if (k < 0) {
        gone(b, GE_EOF);
        return;
    }
    for (n = (u16)k; rc > 0 && t->net >= 0; p += used, n = (u16)(n - used)) {
        rc = lk_read(&t->rd, p, n, &used, &r);
        if (rc > 0)
            came(b, &r);
    }
    if (rc < 0 && t->net >= 0) {
        fail("what the server sent is no frame", b, rc);
        gone(b, rc);
    }
}

/* Lets all links work for at most so long; 1: something came. */
static int pump(u32 ms)
{
    OsNetWait w[BOTS];
    int i, any = 0;

    for (i = 0; i < BOTS; i++) {
        w[i].net = bots[i].net;
        w[i].want = (u8)(OS_NET_READ | (bots[i].nout > 0 ? OS_NET_WRITE : 0));
    }
    if (os_net_wait(w, BOTS, ms) <= 0)
        return 0;
    for (i = 0; i < BOTS; i++) {
        if (bots[i].net >= 0 && (w[i].got & OS_NET_WRITE))
            flush(i);
        if (bots[i].net >= 0 && (w[i].got & OS_NET_READ)) {
            take(i);
            any = 1;
        }
    }
    return any;
}

/* While a condition does not hold: 0 when patience is over or the link is. */
static int waits(int b)
{
    if (bots[b].net < 0 || os_ticks() - since > PATIENCE)
        return 0;
    (void)pump(200);
    return 1;
}

static int knock(int b)
{
    char addr[GUS_PATH_MAX + 20];
    Bot *t = &bots[b];

    gone(b, 0);
    gus_fmt(addr, sizeof addr, "unix:%s/sock", store);
    t->net = os_net_connect(addr);
    if (t->net < 0) {
        t->bye = t->net;
        t->net = -1;
        return t->bye;
    }
    lk_reader_init(&t->rd, t->buf, sizeof t->buf);
    t->frame = LK_FRAME_MIN;
    t->up = 0;
    t->bye = t->error = t->done = 0;
    t->auths = t->pongs = t->shuts = t->openeds = 0;
    t->copy = -1;
    t->pass = 0;
    t->nout = 0;
    return GE_OK;
}

static LkStr str(const char *s)
{
    LkStr r;

    r.p = (const u8 *)s;
    r.n = (u16)strlen(s);
    return r;
}

static void say_hello(int b, int account, u32 formula)
{
    static const u8 none[1] = { 0 }, logins[2] = { LK_LOGIN_ACCOUNT, LK_LOGIN_PASS };
    Bot *t = &bots[b];
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.kind = LK_HELLO;
    m.u.hello.major = LK_MAJOR;
    m.u.hello.oldest = LK_OLDEST;
    m.u.hello.frame = LK_FRAME_MAX;
    m.u.hello.message = t->message != 0 ? t->message : LK_MSG_MAX;
    m.u.hello.formula = formula;
    m.u.hello.edition = LK_ED_FULL;
    m.u.hello.protections.p = m.u.hello.exchanges.p = none;
    m.u.hello.protections.n = m.u.hello.exchanges.n = 1;
    m.u.hello.logins.p = account ? logins : logins + 1;
    m.u.hello.logins.n = account ? 2 : 1;
    m.u.hello.program = str("linkbot");
    m.u.hello.machine = str("here");
    (void)lk_msg_put(&m, LK_CLIENT, t->hello[0], sizeof t->hello[0], &t->nhello[0]);
    t->nhello[1] = 0;
    post(b, &m);
}

/* Logs in; pass NULL: by account. Returns what a BYE said. */
static int login(int b, const char *name, const char *pass)
{
    Bot *t = &bots[b];
    static LkLogin lg;
    LkHellos h;
    LkMsg m;
    int rc = knock(b);

    if (rc != GE_OK)
        return rc;
    patient();
    say_hello(b, pass == NULL, fm_code_version());
    while (t->nhello[1] == 0 && waits(b))
        ;
    if (t->net < 0 || t->nhello[1] == 0)
        return t->bye ? t->bye : GE_IO;
    if (t->said.login != (pass == NULL ? LK_LOGIN_ACCOUNT : LK_LOGIN_PASS))
        return GE_UNSUPPORTED;
    memset(&m, 0, sizeof m);
    m.kind = LK_AUTH;
    if (pass == NULL) {
        m.u.auth.step = 5;
        post(b, &m);
        while (t->auths == 0 && waits(b))
            ;
        t->up = t->auths == 1 && t->auth.step == 6;
        return t->up ? GE_OK : t->bye ? t->bye : GE_IO;
    }
    rc = lk_cli_begin(&lg, name);
    m.u.auth.step = 1;
    m.u.auth.name = str(name);
    memcpy(m.u.auth.number, lg.keep.nc, LK_NUM);
    post(b, &m);
    while (t->auths == 0 && waits(b))
        ;
    if (rc != GE_OK || t->auths != 1 || t->auth.step != 2)
        return t->bye ? t->bye : GE_IO;
    rc = lk_cli_asked(&lg, t->auth.salt, LK_NUM, t->auth.rounds, t->auth.number,
                      LK_NUM);
    if (rc == GE_OK)
        rc = lk_cli_password(&lg, (const u8 *)pass, (u16)strlen(pass));
    while (rc == GE_OK && lk_stretch(&lg, 64) > 0)
        ;
    h.client = t->hello[0];
    h.nclient = t->nhello[0];
    h.server = t->hello[1];
    h.nserver = t->nhello[1];
    memset(&m, 0, sizeof m);
    m.kind = LK_AUTH;
    m.u.auth.step = 3;
    if (rc == GE_OK)
        rc = lk_cli_proof(&lg, &h, m.u.auth.proof);
    if (rc != GE_OK)
        return rc;
    post(b, &m);
    /* After a wrong proof nobody hears this. */
    post_kind(b, LK_PING, 0);
    rc = (int)t->pongs;
    while (t->auths == 1 && waits(b))
        ;
    if (t->auths != 2)
        return (int)t->pongs != rc ? GE_FORMAT : t->bye ? t->bye : GE_IO;
    while ((int)t->pongs == rc && waits(b))
        ;
    rc = lk_cli_check(&lg, &h, t->auth.proof, LK_KEY, t->auth.flags);
    t->up = rc == GE_OK;
    return rc;
}

/* All that the server had for this link when it was asked has come. */
static void settled(int b)
{
    Bot *t = &bots[b];
    const u32 had = t->pongs;

    if (t->net < 0)
        return;
    patient();
    post_kind(b, LK_PING, 0);
    while (t->pongs == had && waits(b))
        ;
    if (t->pongs == had)
        fail("no answer to PING", b, t->bye);
}

/* OPEN; file: where a first copy goes, or NULL. Waits for OPENED and the copy. */
static int attach(int b, u32 no, int flags, u32 replica, u32 rev, u32 seq,
                  const char *file)
{
    Bot *t = &bots[b];
    const u32 had = t->openeds, shut = t->shuts;
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.kind = LK_OPEN;
    m.channel = 1;
    m.u.open.doc = no;
    m.u.open.replica = replica;
    m.u.open.epoch = replica != 0 ? t->epoch : 0;
    m.u.open.rev = rev;
    m.u.open.seq = seq;
    m.u.open.flags = (u8)flags;
    m.u.open.window = t->window = 500;
    t->crc = 0;
    if (file != NULL)
        t->copy = os_open(file, OS_WR | OS_CREATE | OS_TRUNC);
    lk_reader_open(&t->rd, 1, 1);
    t->opening = 1;
    post(b, &m);
    patient();
    while (t->openeds == had && waits(b))
        ;
    t->opening = 0;
    if (t->openeds == had)
        return t->bye ? t->bye : GE_IO;
    if (t->opened.status != 0)
        return LK_RC(t->opened.status);
    if (t->opened.then != LK_THEN_CATCHUP && t->pass != 2)
        while (!t->whole && t->shuts == shut && waits(b))
            ;
    if (t->copy >= 0)
        os_close(t->copy);
    t->copy = -1;
    /* He gave the document up before all of it had come. */
    if (t->opened.then != LK_THEN_CATCHUP && t->pass != 2 && !t->whole && t->net >= 0)
        return t->shuts != shut && t->shut != 0 ? LK_RC(t->shut) : GE_IO;
    return t->net >= 0 ? GE_OK : t->bye ? t->bye : GE_EOF;
}

/* CATCHUP whose answer nobody needs: a copy that is as the server is. */
static void now_live(int b, u32 rev)
{
    DocMsg d;
    Bot *t = &bots[b];

    memset(&d, 0, sizeof d);
    d.kind = DOC_M_CATCHUP;
    d.rev = rev;
    d.who = "";
    t->pass = 1;
    post_doc(b, &d);
    patient();
    while (t->answer == 0 && waits(b))
        ;
    t->pass = 0;
    if (t->answer != DOC_M_JOINED || t->rev != rev)
        fail("not joined", b, t->answer);
}

static void hang_up(int b)
{
    const u32 had = bots[b].shuts;

    post_kind(b, LK_CLOSE, 1);
    patient();
    while (bots[b].shuts == had && waits(b))
        ;
    if (bots[b].shuts == had || bots[b].shut != 0)
        fail("CLOSE is not answered", b, bots[b].shut);
    lk_reader_open(&bots[b].rd, 1, 0);
}

static u32 find_entry(const char *name)
{
    static char text[20000];
    char path[GUS_PATH_MAX];
    OsFile f;
    i16 n;
    char *p, *q;

    gus_fmt(path, sizeof path, "%s/index", store);
    f = os_open(path, OS_RD);
    n = f >= 0 ? os_read(f, text, sizeof text - 1) : 0;
    if (f >= 0)
        os_close(f);
    text[n > 0 ? n : 0] = '\0';
    for (p = text; (q = strchr(p, '\n')) != NULL; p = q + 1) {
        *q = '\0';
        if (strchr(p, ' ') != NULL && strcmp(strchr(p, ' ') + 1, name) == 0)
            return (u32)atol(p);
    }
    printf("linkbot: no %s in %s\n", name, path);
    exit(2);
}

static const char *pass_of(const char *name)
{
    static char s[30];

    gus_fmt(s, sizeof s, "pw-%s", name);
    return s;
}

/* ================= docserv.c over the line ================= */

static u32 last_check, last_sum;
static const char *played;          /* a recorded session can have several parts, */
static int part;                    /* each with a document: NAME, 2-NAME ... */

static void xf_heard(int b, const DocMsg *m)
{
    if (m->kind == DOC_M_CHECK) {
        last_check = m->rev;
        last_sum = m->sum;
        if (b == MIRROR && doc_link_msg(xf_d, m) != GE_OK)
            fail("CHECK", b, 0);
        return;                         /* see r_srv_check() */
    }
    if (b != MIRROR)
        xf_sv_send(NULL, xf_c[b].no, m);
    else if (doc_link_msg(xf_d, m) != GE_OK || doc_link(xf_d)->state != DOC_S_SYNCED)
        fail("who looks on cannot follow", b, m->kind);
}

static int mirror_send(void *ctx, Doc *d, const DocMsg *m)
{
    fail("who looks on sends something", MIRROR, m->kind);
    return GE_OK;
}

static void mirror_tell(void *ctx, Doc *d, const DocTold *t)
{
    fail("who looks on is told something", MIRROR, t->what);
}

static const DocHost mirror_host = { mirror_send, mirror_tell };

static int r_srv_open(DocSrv **out, Doc *d, const DocSrvHost *host, void *ctx,
                      u32 rev)
{
    static int dummy;
    char name[LK_NAME_MAX + 1];
    int i, rc;

    for (i = 0; i < BOTS; i++)
        bots[i].net = bots[i].copy = -1;
    *out = (DocSrv *)(void *)&dummy;
    if (played != NULL && part++ > 0) {
        gus_fmt(name, sizeof name, "%d-%s", part, played);
        entry = find_entry(name);
    }
    heard = xf_heard;
    last_check = 0xFFFFFFFFUL;
    rc = login(MIRROR, "", NULL);
    if (rc == GE_OK)
        rc = attach(MIRROR, entry, LK_OPEN_NEW, 0, 0, 0, "mirror.copy");
    if (rc != GE_OK)
        return rc;
    if (bots[MIRROR].opened.rev != 0 || bots[MIRROR].opened.then != LK_THEN_COPY)
        fail("the document is not new", MIRROR, (long)bots[MIRROR].opened.rev);
    (void)gus_strlcpy(users[bots[MIRROR].slot], "onlooker", LK_USER_MAX + 1);
    rc = doc_link_open(d, &mirror_host, NULL, 0, 0);
    if (rc == GE_OK)
        now_live(MIRROR, 0);
    return rc;
}

static void r_srv_limit(DocSrv *s, u16 back, u16 mem) { }

static void r_srv_close(DocSrv *s)
{
    int i;

    for (i = 0; i < BOTS; i++)
        gone(i, 0);
}

static u32 r_srv_rev(const DocSrv *s)
{
    return doc_link(xf_d)->srv_rev;
}

static u32 r_srv_seq(const DocSrv *s, int no)
{
    int c;

    for (c = 0; c < xf_n && xf_c[c].no != no; c++)
        ;
    return bots[c].opened.seq;
}

static int r_srv_join(DocSrv *s, int no, const char *name)
{
    const DocLink *l;
    Bot *t;
    int c, rc = GE_OK;

    for (c = 0; strcmp(xf_name[c], name) != 0; c++)
        ;
    t = &bots[c];
    if (t->net < 0)
        rc = login(c, name, pass_of(name));
    else if (no >= 0 && (t->rd.open & 2))        /* a session can have him come twice */
        hang_up(c);
    if (rc != GE_OK) {
        fail("login", c, rc);
        return rc;
    }
    l = doc_link(xf_c[c].d);
    if (l == NULL)                      /* his document is that of now */
        rc = attach(c, entry, LK_OPEN_NEW, no >= 0 ? t->replica : 0, 0, 0,
                    "client.copy");
    else
        rc = attach(c, entry, 0, t->replica, l->srv_rev, l->seq, NULL);
    if (rc != GE_OK) {
        fail("OPEN", c, rc);
        return rc;
    }
    (void)gus_strlcpy(users[t->slot], name, LK_USER_MAX + 1);
    if (no >= 0 && t->slot != no)
        fail("another slot than before", c, t->slot);
    if (l == NULL)
        now_live(c, r_srv_rev(s));
    else if (t->opened.then != LK_THEN_CATCHUP)
        fail("he is not known any more", c, t->opened.then);
    return t->slot;
}

static void r_srv_leave(DocSrv *s, int no)
{
    int c;

    for (c = 0; c < xf_n && xf_c[c].no != no; c++)
        ;
    /* The line breaks, or only the channel ends. */
    if (xf_count.drops % 2)
        gone(c, 0);
    else
        hang_up(c);
}

static int r_srv_msg(DocSrv *s, int no, const DocMsg *m)
{
    int c, i;

    for (c = 0; c < xf_n && xf_c[c].no != no; c++)
        ;
    post_doc(c, m);
    patient();
    while (bots[c].answer == 0 && waits(c))
        ;
    if (bots[c].answer == 0)
        return GE_IO;
    for (i = 0; i < BOTS; i++)          /* the others have theirs, too */
        if (i != c)
            settled(i);
    return GE_OK;
}

/* gusd sends CHECK when all has been quiet for 2 s, but not twice. */
static void r_srv_check(DocSrv *s)
{
    DocMsg m;
    const u32 rev = r_srv_rev(s);
    int c;

    patient();
    while (rev != 0 && last_check != rev && waits(MIRROR))
        ;
    if (rev != 0 && last_check != rev) {
        fail("no CHECK", MIRROR, (long)rev);
        return;
    }
    for (c = 0; c < xf_n; c++)
        settled(c);
    if (rev == 0)
        last_sum = xf->type->checksum(doc_model(xf_d));
    memset(&m, 0, sizeof m);
    m.kind = DOC_M_CHECK;
    m.rev = rev;
    m.sum = last_sum;
    m.who = "";
    if (last_sum != xf->type->checksum(doc_model(xf_d)))
        fail("gusd has another document", MIRROR, (long)rev);
    for (c = 0; c < xf_n; c++)
        if (xf_c[c].up)
            xf_sv_send(NULL, xf_c[c].no, &m);
}

/* ================= several at the same time ================= */

typedef struct Free {
    u32 next, left;                 /* when he does something, and how often yet */
    u32 back;                       /* when he comes back; 0: he is there */
    u32 quiet;                      /* nothing has come since */
    u32 checked;
    u32 was[64];                    /* his revision, every 100 ms */
    int nwas, aside;
    u32 was_at;
} Free;

static Free fr[XF_CLIENTS];

static void free_heard(int b, const DocMsg *m)
{
    Doc *d = xf_c[b].d;

    if (d == NULL || doc_link(d) == NULL)
        return;
    if (m->kind != DOC_M_CHECK)
        fr[b].quiet = os_ticks();
    else
        fr[b].checked = m->rev;
    if (doc_link_msg(d, m) != GE_OK)
        fail("a message for the document", b, m->kind);
    xf->took(b);
}

static int free_send(void *ctx, Doc *d, const DocMsg *m)
{
    const int c = (int)((XfClient *)ctx - xf_c);

    if (bots[c].net < 0)
        return GE_IO;
    post_doc(c, m);
    return GE_OK;
}

static const DocHost free_host = { free_send, xf_cl_tell };

static u32 keeping;                 /* `keep`: the pause */

/* His document from the first copy that attach() has got. */
static int free_take(int c, int rc)
{
    char path[16];
    Bot *t = &bots[c];

    gus_fmt(path, sizeof path, "f%d.%s", c, xf->type->ext);
    if (rc == GE_OK && xf_c[c].d != NULL)
        xf_forget(xf_c[c].d);
    if (rc == GE_OK)
        xf_c[c].d = NULL;
    if (rc == GE_OK)
        rc = doc_open(&xf_c[c].d, xf->type, path, DOC_NORECOVER, NULL);
    if (rc == GE_OK)
        rc = doc_link_open(xf_c[c].d, &free_host, &xf_c[c], t->opened.copy_rev,
                           t->opened.seq);
    if (rc != GE_OK)
        return rc;
    /* What came since the file was written. */
    doc_link_down(xf_c[c].d);
    doc_link_up(xf_c[c].d);
    return GE_OK;
}

static void free_fetch(int c)
{
    char path[16];
    int rc;

    /* It is written over that of his document, which goes first. */
    if (xf_c[c].d != NULL)
        xf_forget(xf_c[c].d);
    xf_c[c].d = NULL;
    gus_fmt(path, sizeof path, "f%d.%s", c, xf->type->ext);
    rc = free_take(c, attach(c, entry, LK_OPEN_NEW, bots[c].replica, 0, 0, path));
    if (rc != GE_OK) {
        fail("no first copy", c, rc);
        exit(1);
    }
}

/* ---- gusd can end and come back (4.5) ---- */

/* What he has goes into a file of its own, with what nobody else has. */
static int keep_aside(int c, const char *why)
{
    char path[24];
    Doc *d = xf_c[c].d;
    int rc;

    gus_fmt(path, sizeof path, "%d-f%d.%s", ++fr[c].aside, c, xf->type->ext);
    rc = xf_write(d, path);
    printf("ASIDE %s %s revision %lu checksum %08lx file %s\n", xf_name[c], why,
           (unsigned long)doc_link(d)->srv_rev,
           (unsigned long)xf->type->checksum(doc_model(d)), path);
    return rc;
}

/* 0: gusd is not there, or has ended again. */
static int keep_back(int c)
{
    char path[24];
    Bot *t = &bots[c];
    Doc *d = xf_c[c].d;
    const DocLink *l = d != NULL ? doc_link(d) : NULL;
    const int stale = l != NULL && l->state == DOC_S_LOST;
    const char *why;
    int rc = login(c, xf_name[c], pass_of(xf_name[c]));

    gus_fmt(path, sizeof path, "n%d.%s", c, xf->type->ext);
    if (rc == GE_OK)
        rc = attach(c, entry, l == NULL || stale ? LK_OPEN_NEW : 0, t->replica,
                    l != NULL ? l->srv_rev : 0, l != NULL ? l->seq : 0, path);
    if (rc != GE_OK) {
        printf("NOT YET %s %d\n", xf_name[c], rc);
        gone(c, 0);
        return 0;
    }
    why = stale ? "stale" : t->opened.then == LK_THEN_LOST ? "lost"
          : t->opened.then == LK_THEN_UNKNOWN ? "unknown" : "new";
    printf("BACK %s %s epoch %lu revision %lu of %lu copy %lu told %lu\n", xf_name[c],
           t->opened.then == LK_THEN_CATCHUP ? "known" : why,
           (unsigned long)t->epoch, (unsigned long)(l != NULL ? l->srv_rev : 0),
           (unsigned long)t->opened.rev, (unsigned long)t->opened.copy_rev,
           (unsigned long)t->told);
    if (t->opened.then == LK_THEN_CATCHUP) {
        doc_link_up(d);
        return 1;
    }
    if (d != NULL)
        rc = keep_aside(c, why);
    if (d != NULL)
        xf_forget(d);
    xf_c[c].d = NULL;
    gus_fmt(path, sizeof path, "f%d.%s", c, xf->type->ext);
    (void)os_remove(path);
    if (rc == GE_OK) {
        char from[24];

        gus_fmt(from, sizeof from, "n%d.%s", c, xf->type->ext);
        rc = os_rename(from, path);
    }
    rc = free_take(c, rc);
    if (rc != GE_OK)
        fail("no first copy", c, rc);
    fr[c].nwas = 0;
    return 1;
}

/* The line has broken, or gusd has given the document up. */
static void keep_down(int c, u32 now)
{
    const int n = fr[c].nwas;
    Doc *d = xf_c[c].d;

    if (d != NULL) {
        /* before: what he had 5.5 s ago. */
        printf("DOWN %s revision %lu before %lu why %d\n", xf_name[c],
               (unsigned long)doc_link(d)->srv_rev,
               (unsigned long)(n > 55 ? fr[c].was[(n - 56) % 64] : 0),
               bots[c].shuts ? bots[c].shut : bots[c].bye);
        doc_link_down(d);
    }
    gone(c, 0);
    fr[c].back = now + 200 + xf_rnd(300);
}

static void free_back(int c)
{
    Bot *t = &bots[c];
    const DocLink *l = doc_link(xf_c[c].d);
    int rc = login(c, xf_name[c], pass_of(xf_name[c]));

    if (rc == GE_OK && l->state == DOC_S_LOST) {
        free_fetch(c);
        return;
    }
    if (rc == GE_OK)
        rc = attach(c, entry, 0, t->replica, l->srv_rev, l->seq, NULL);
    if (rc != GE_OK || t->opened.then != LK_THEN_CATCHUP) {
        fail("cannot come back", c, rc);
        exit(1);
    }
    doc_link_up(xf_c[c].d);
}

static void free_change(int c, int alone)
{
    Doc *d = xf_c[c].d;
    const DocLink *l = doc_link(d);
    const u16 k = xf_rnd(100);

    fr[c].left--;
    if (l->state == DOC_S_LOST) {
        gone(c, 0);
        fr[c].back = os_ticks() + 1;
    } else if (k < 3 && !alone && fr[c].left > 0 && keeping) {
        keep_down(c, os_ticks());
        fr[c].back += xf_rnd(4000);
        xf_count.drops++;
    } else if (k < 3 && !alone && fr[c].left > 0) {
        gone(c, 0);
        doc_link_down(d);
        xf_count.drops++;
        fr[c].back = os_ticks() + 1 + xf_rnd(4000);
    } else if (k < 15) {
        xf_undo(c, k < 7);
    } else {
        xf->grant(d);
        xf->change(d, c);
        xf_count.ops++;
    }
}

static int free_run(u32 seed, int first, int last, long changes)
{
    u32 now, wait, d;
    int c, busy = 1, rc;
    const DocLink *l;

    xf_state = (seed * 31 + (u32)first) * 2654435761UL + 1;
    for (c = 0; c < 4; c++)
        (void)xf_next();
    xf_base = seed;
    xf_fresh = (u32)first * 100;
    xf_n = last + 1;
    heard = free_heard;
    for (c = first; c <= last; c++) {
        (void)gus_strlcpy(users[c], "", 1);
        rc = keeping ? GE_OK : login(c, xf_name[c], pass_of(xf_name[c]));
        if (rc != GE_OK) {
            fail("login", c, rc);
            return 1;
        }
        if (keeping)
            fr[c].back = os_ticks() + xf_rnd(300);
        else
            free_fetch(c);
        fr[c].left = (u32)changes;
        fr[c].next = os_ticks() + xf_rnd(300);
    }
    while (busy && link_fails == 0 && !xf_bad) {
        busy = 0;
        now = os_ticks();
        wait = 100;
        for (c = first; c <= last; c++) {
            l = xf_c[c].d != NULL ? doc_link(xf_c[c].d) : NULL;
            if (fr[c].back != 0) {
                busy = 1;
                if ((i32)(now - fr[c].back) >= 0) {
                    fr[c].back = 0;
                    if (!keeping)
                        free_back(c);
                    else if (!keep_back(c))
                        fr[c].back = now + 500;
                    now = os_ticks();
                    l = xf_c[c].d != NULL ? doc_link(xf_c[c].d) : NULL;
                }
                if (l == NULL)
                    continue;
            } else if (keeping && (bots[c].net < 0 || bots[c].shuts > 0)) {
                keep_down(c, now);
                busy = 1;
            } else if (bots[c].net < 0) {
                fail("the link has ended", c, bots[c].bye);
                break;
            }
            if (fr[c].left > 0) {
                busy = 1;
                if ((i32)(now - fr[c].next) >= 0) {
                    /* Without a link one goes on working. */
                    free_change(c, fr[c].back != 0);
                    fr[c].next = now + 20 + xf_rnd(400);
                    if (keeping && fr[c].left == (u32)changes / 2)
                        fr[c].next += keeping;
                    l = doc_link(xf_c[c].d);
                }
                d = fr[c].next - now;
                wait = (i32)d > 0 ? GUS_MIN(wait, d) : 0;
            } else if (fr[c].back == 0 && l->state == DOC_S_LOST) {
                busy = 1;
                gone(c, 0);
                fr[c].back = now + 1;
            } else if (l->state != DOC_S_SYNCED || l->buf.n > 0 ||
                       now - fr[c].quiet < 6000 ||
                       (!keeping && fr[c].checked != l->srv_rev)) {
                /* gusd has found that his document is right, and for so long nobody
                 * has changed anything. */
                busy = 1;
            }
            for (; l != NULL && keeping && now - fr[c].was_at >= 100; fr[c].nwas++) {
                fr[c].was_at = now - fr[c].was_at < 6400 ? fr[c].was_at + 100 : now;
                /* For a time in which nobody looked it is what he had before that. */
                fr[c].was[fr[c].nwas % 64] = now - fr[c].was_at < 100 ? l->srv_rev
                    : fr[c].nwas > 0 ? fr[c].was[(fr[c].nwas - 1) % 64] : 0;
            }
            doc_tick(xf_c[c].d, now);
        }
        if (busy)
            (void)pump(wait);
    }
    for (c = first; c <= last; c++) {
        l = doc_link(xf_c[c].d);
        printf("END %s revision %lu checksum %08lx whole %08lx\n", xf_name[c],
               (unsigned long)l->srv_rev,
               (unsigned long)xf->type->checksum(doc_model(xf_c[c].d)),
               (unsigned long)xf->whole(xf_c[c].d));
        if (!xf->sound(xf_c[c].d))
            fail("not sound", c, 0);
        gone(c, 0);
        xf_forget(xf_c[c].d);
    }
    printf("%ld changes, %ld undo and redo, %ld breaks, %ld taken back, %ld notes\n",
           (long)xf_count.ops, (long)xf_count.undos, (long)xf_count.drops,
           (long)xf_count.backs, (long)xf_count.notes);
    return link_fails != 0 || xf_bad;
}

/* ================= words that must not be lost ================= */

static int put_word(Doc *d, const char *w)
{
    u8 op[128];
    const u16 n = (u16)strlen(w);

    op[0] = TXO_INSERT;
    op[1] = 0;
    op[2] = (u8)n;
    memcpy(op + 3, w, n);
    return doc_apply(d, op, (u16)(n + 3), 0);
}

static int mark_run(int c, int n, u32 ms)
{
    char w[30];
    u32 next, now, seq = 0;
    int i = 0, rc, had = -1, flying = 0;
    const DocLink *l;

    heard = free_heard;
    xf_n = c + 1;
    rc = login(c, xf_name[c], pass_of(xf_name[c]));
    if (rc != GE_OK) {
        fail("login", c, rc);
        return 1;
    }
    free_fetch(c);
    l = doc_link(xf_c[c].d);
    next = os_ticks();
    while (bots[c].net >= 0 && bots[c].shuts == 0 && (i < n || had < i - 1)) {
        now = os_ticks();
        if (flying && bots[c].acked == seq && l->state == DOC_S_SYNCED) {
            had = i - 1;
            flying = 0;
            printf("KEPT %s-%d \n", xf_name[c], had);
        }
        /* One word is one batch. */
        if (i < n && (i32)(now - next) >= 0 && l->state == DOC_S_SYNCED &&
            l->buf.n == 0) {
            gus_fmt(w, sizeof w, "%s-%d ", xf_name[c], i);
            if (put_word(xf_c[c].d, w) != GE_OK)
                fail("cannot write", c, i);
            doc_link_send(xf_c[c].d);
            seq = l->seq;
            flying = 1;
            i++;
            next = now + ms;
        }
        (void)pump(ms);
    }
    /* What was acknowledged in the last moment. */
    if (flying && bots[c].acked == seq)
        printf("KEPT %s-%d \n", xf_name[c], i - 1);
    printf("END %s %d of %d, link %d, channel %d\n", xf_name[c], had + 1, i,
           bots[c].bye, bots[c].shuts ? bots[c].shut : -1);
    gone(c, 0);
    xf_forget(xf_c[c].d);
    return link_fails != 0;
}

/* ================= steps from a file ================= */

static u32 step_time;

static void wait_all(u32 ms)
{
    const u32 from = os_ticks();
    u32 d;

    while ((d = os_ticks() - from) < ms)
        (void)pump(ms - d);
}

/* He has the document open over a link that stands. */
static int takes_part(int c)
{
    return bots[c].net >= 0 && (bots[c].rd.open & 2) && xf_c[c].d != NULL &&
           doc_link(xf_c[c].d) != NULL;
}

static void steps_quiet(int same)
{
    const DocLink *l, *first = NULL;
    u32 sum = 0;
    int c, busy = 1, n = 0;

    while (busy && n++ < 300) {
        busy = 0;
        for (c = 0; c < XF_CLIENTS; c++) {
            if (!takes_part(c))
                continue;
            doc_link_send(xf_c[c].d);
            l = doc_link(xf_c[c].d);
            busy |= l->state != DOC_S_SYNCED || l->buf.n > 0;
        }
        if (busy)
            (void)pump(100);
    }
    if (busy)
        for (c = 0; c < XF_CLIENTS; c++)
            if (takes_part(c)) {
                l = doc_link(xf_c[c].d);
                printf("link %d: state %d, lost %d, revision %ld, to send %u, BYE %d\n", c,
                       l->state, l->lost, (long)l->srv_rev, (unsigned)l->buf.n, bots[c].bye);
            }
    if (busy)
        fail("does not come to rest", -1, 0);
    /* Who has his own acknowledged need not have the others' yet. */
    for (c = 0; c < XF_CLIENTS; c++)
        if (takes_part(c))
            settled(c);
    if (!same)
        return;
    wait_all(2500);                     /* and gusd says so, too */
    for (c = 0; c < XF_CLIENTS; c++) {
        if (!takes_part(c))
            continue;
        l = doc_link(xf_c[c].d);
        if (first == NULL) {
            first = l;
            sum = xf->type->checksum(doc_model(xf_c[c].d));
        }
        if (l->srv_rev != first->srv_rev || fr[c].checked != l->srv_rev ||
            xf->type->checksum(doc_model(xf_c[c].d)) != sum)
            fail("not the same", c, (long)l->srv_rev);
    }
}

static int find_text(Doc *d, const char *s)
{
    const TxDoc *t = (const TxDoc *)doc_model(d);
    const u32 len = tx_len(t->text), n = (u32)strlen(s);
    u32 p, k;

    for (p = 0; p + n <= len; p++) {
        for (k = 0; k < n && tx_char(t->text, p + k) == (u8)s[k]; k++)
            ;
        if (k == n)
            return 1;
    }
    return 0;
}

static void request(int b, LkMsg *m, int expect)
{
    Bot *t = &bots[b];

    t->error = t->done = 0;
    m->q = 7;
    post(b, m);
    patient();
    while (t->error == 0 && t->done == 0 && waits(b))
        ;
    if (expect == 0 ? t->done != 1 : t->error != 1 || t->code != expect)
        fail("another answer", b, t->error ? t->code : -t->done);
}

/* A line is a word and what it needs. Links are numbers from 0 on, each that of a user
 * of xf_name; codes are positive GE_ codes.
 *   login B [message]    with his password; message: the longest he takes
 *   account B            by account
 *   wrong B NAME PASS    must be refused, and not at once
 *   noaccount B          asks for the login by account and must not be offered it
 *   version B            HELLO of another version: BYE 7
 *   silent B             never logs in: BYE 12 after two minutes
 *   raw B HEX            bytes as they are, 00*20 is 20 zeros; B connects if it has no
 *                        link yet
 *   ended B CODE         BYE has come, or comes; 14: only the end
 *   alive B              PING is answered
 *   many B N             N times PING in one piece: all are answered
 *   unheard B MS         for so long nothing comes for him
 *   late B WORD          comes back; A writes WORD, and B hears nothing of that before
 *                        his CATCHUP, which then goes out
 *   early B NAME WORD    opens a document: A, who has it open, writes WORD, and B hears
 *                        nothing of that before his CATCHUP; an OP before it ends his link
 *   open B NAME [read]   first copy, attached
 *   noopen B NUMBER CODE
 *   write B WORD         at the beginning of the text; not sent yet
 *   long B N             N letters
 *   send B               now
 *   half B               half of a batch, then the line breaks
 *   cut B / back B       the line breaks; he is back
 *   unknown-back B       he is back, and his number is somebody else's
 *   close B              CLOSE, and the answer
 *   cross B C            C takes B's place, and B closes before he hears of it
 *   password B CODE, admin B WHAT CODE, list B CODE, unknown B
 *   takenback B CODE     he was told that, for this reason
 *   has B WORD / hasnot B WORD
 *   wait MS, quiet, same */
static int steps(const char *path)
{
    static char text[12000], *w[6];
    static u8 bytes[3000];
    char z[121];
    OsFile f = os_open(path, OS_RD);
    const i16 len = f >= 0 ? os_read(f, text, sizeof text - 1) : -1;
    char *p, *q, *line, *end;
    int b, rc, n, line_no = 0, i;
    u16 k;
    LkMsg m;
    Bot *t;
    u32 had;

    if (len < 0) {
        printf("linkbot: no %s\n", path);
        return 2;
    }
    os_close(f);
    text[len] = '\0';
    xf_n = XF_CLIENTS;
    heard = free_heard;
    for (line = text; *line != '\0' && link_fails == 0; line = end) {
        end = strchr(line, '\n');
        if (end == NULL)
            break;
        *end++ = '\0';
        line_no++;
        for (n = 0, p = line; n < 6; n++) {
            while (*p == ' ')
                p++;
            if (*p == '\0' || *p == '#')
                break;
            w[n] = p;
            while (*p != ' ' && *p != '\0')
                p++;
            if (*p != '\0')
                *p++ = '\0';
        }
        if (n == 0)
            continue;
        b = n > 1 ? atoi(w[1]) : 0;
        if (b < 0 || b >= BOTS)
            b = 0;
        t = &bots[b];
        memset(&m, 0, sizeof m);
        step_time = os_ticks();
#define IS(s, args) (strcmp(w[0], s) == 0 && n > (args))
        if (IS("login", 1)) {
            t->message = (u16)(n > 2 ? atoi(w[2]) : 0);
            rc = login(b, xf_name[b], pass_of(xf_name[b]));
            if (rc != GE_OK)
                fail("login", b, rc);
        } else if (IS("account", 1)) {
            rc = login(b, "", NULL);
            if (rc != GE_OK)
                fail("login by account", b, rc);
        } else if (IS("noaccount", 1)) {
            rc = login(b, "", NULL);
            if (rc != GE_UNSUPPORTED || t->said.login != LK_LOGIN_PASS)
                fail("login by account was offered", b, rc);
        } else if (IS("wrong", 3)) {
            rc = login(b, w[2], w[3]);
            if (rc != GE_PERM || os_ticks() - step_time < 1900 ||
                os_ticks() - step_time > 4000)
                fail("a wrong login, ms", b, rc == GE_PERM
                         ? (long)(os_ticks() - step_time) : rc);
        } else if (IS("version", 1)) {
            (void)knock(b);
            n = lk_frame_head(bytes, LK_HELLO, 0, 9);
            memcpy(bytes + n, "GUS\x09\x00\x09new", 9);
            raw(b, bytes, (u16)(n + 9));
            patient();
            while (waits(b))
                ;
            if (t->bye != GE_VERSION)
                fail("another version", b, t->bye);
        } else if (IS("silent", 1)) {
            (void)knock(b);
            wait_all(125000UL);
            if (t->bye != GE_CANCEL)
                fail("a link without a login", b, t->bye);
        } else if (IS("raw", 2)) {
            if (t->net < 0)
                (void)knock(b);
            for (k = 0, p = w[2]; p[0] != '\0' && p[1] != '\0'; p += 2) {
                char hex[3];

                hex[0] = p[0];
                hex[1] = p[1];
                hex[2] = '\0';
                rc = 1;
                if (p[2] == '*') {
                    rc = (int)strtol(p + 3, &q, 10);
                    p = q - 2;
                }
                while (rc-- > 0 && k < sizeof bytes)
                    bytes[k++] = (u8)strtol(hex, NULL, 16);
            }
            raw(b, bytes, k);
        } else if (IS("ended", 2)) {
            patient();
            while (waits(b))
                ;
            if (t->bye != -atoi(w[2]))
                fail("ended for another reason", b, t->bye);
        } else if (IS("alive", 1)) {
            settled(b);
        } else if (IS("many", 2)) {
            for (k = 0; k < 4 * atoi(w[2]); k++)
                bytes[k] = (u8)(k % 4 == 0 ? LK_PING : k % 4 == 2);
            had = t->pongs;
            raw(b, bytes, k);
            patient();
            while (t->pongs - had < k / 4 && waits(b))
                ;
            if (t->pongs - had != k / 4)
                fail("not all were answered", b, (long)(t->pongs - had));
        } else if (IS("unheard", 2)) {
            wait_all((u32)atol(w[2]));
            if (t->nhello[1] != 0 || t->bye != 0)
                fail("he was answered", b, t->bye);
        } else if (IS("early", 3)) {
            rc = attach(b, find_entry(w[2]), LK_OPEN_NEW, 0, 0, 0, "e.gw");
            if (rc != GE_OK)
                fail("open", b, rc);
            had = t->remotes;
            (void)put_word(xf_c[0].d, w[3]);
            steps_quiet(0);
            settled(b);
            if (t->remotes != had)
                fail("a batch before CATCHUP", b, (long)(t->remotes - had));
            /* A batch as any: a word at the beginning. */
            memcpy(bytes, "\x30\x01\x10\x00\x01\x0C\x00\x09\x00\x02\x00\x06" "early ", 19);
            raw(b, bytes, 19);
        } else if (IS("late", 2)) {
            rc = login(b, xf_name[b], pass_of(xf_name[b]));
            if (rc == GE_OK)
                rc = attach(b, entry, 0, t->replica, doc_link(xf_c[b].d)->srv_rev,
                            doc_link(xf_c[b].d)->seq, NULL);
            if (rc != GE_OK || t->opened.then != LK_THEN_CATCHUP)
                fail("cannot come back", b, rc);
            had = t->remotes;
            t->answer = 0;
            (void)put_word(xf_c[0].d, w[2]);
            doc_link_send(xf_c[0].d);
            settled(0);
            settled(b);
            if (t->remotes != had || t->answer != 0)
                fail("a batch before CATCHUP", b, (long)(t->remotes - had));
            doc_link_up(xf_c[b].d);
        } else if (IS("open", 2)) {
            entry = find_entry(w[2]);
            t->replica = 0;
            if (n > 3) {
                rc = attach(b, entry, LK_OPEN_NEW | LK_OPEN_READ, 0, 0, 0, "r.gw");
                if (rc != GE_OK || t->opened.role != 1)
                    fail("open to read", b, rc);
                rc = doc_open(&xf_c[b].d, xf->type, "r.gw", DOC_NORECOVER, NULL);
                if (rc == GE_OK)
                    rc = doc_link_open(xf_c[b].d, &free_host, &xf_c[b],
                                       t->opened.copy_rev, 0);
                doc_link_down(xf_c[b].d);
                doc_link_up(xf_c[b].d);
            } else {
                free_fetch(b);
            }
            (void)gus_strlcpy(users[t->slot], xf_name[b], LK_USER_MAX + 1);
        } else if (IS("noopen", 3)) {
            rc = attach(b, (u32)atol(w[2]), LK_OPEN_NEW, 0, 0, 0, NULL);
            if (rc != -atoi(w[3]))
                fail("OPEN has another answer", b, rc);
        } else if (IS("write", 2)) {
            if (put_word(xf_c[b].d, w[2]) != GE_OK)
                fail("cannot write", b, 0);
        } else if (IS("long", 2)) {
            memset(z, 'z', 120);        /* DOC_OWN_OPS limits their number */
            z[120] = '\0';
            for (i = atoi(w[2]); i > 0; i -= 120)
                if (put_word(xf_c[b].d, z))
                    fail("cannot write", b, i);
        } else if (IS("send", 1)) {
            doc_link_send(xf_c[b].d);
        } else if (IS("half", 1)) {
            had = t->frame;
            t->frame = LK_FRAME_MIN;    /* so that there are whole frames in it */
            t->half = 1;
            doc_link_send(xf_c[b].d);
            t->half = 0;
            t->frame = (u16)had;
            settled(b == 0 ? 1 : 0);
            gone(b, 0);
            doc_link_down(xf_c[b].d);
        } else if (IS("cut", 1)) {
            gone(b, 0);
            if (xf_c[b].d != NULL)
                doc_link_down(xf_c[b].d);
        } else if (IS("back", 1)) {
            free_back(b);
        } else if (IS("unknown-back", 1)) {
            rc = login(b, xf_name[b], pass_of(xf_name[b]));
            if (rc == GE_OK)
                rc = attach(b, entry, 0, t->replica, doc_link(xf_c[b].d)->srv_rev,
                            doc_link(xf_c[b].d)->seq, NULL);
            if (rc != GE_OK || t->opened.then != LK_THEN_UNKNOWN)
                fail("he is known", b, rc);
        } else if (IS("close", 1)) {
            hang_up(b);
            doc_link_down(xf_c[b].d);
        } else if (IS("cross", 2)) {
            i = atoi(w[2]);
            /* The same user, as only he can have this replica. */
            rc = login(i, xf_name[b], pass_of(xf_name[b]));
            had = t->shuts;
            t->pass = 1;
            (void)put_word(xf_c[b].d, "late ");
            /* B does not read while this happens. */
            t->net = -1 - t->net;
            if (rc == GE_OK)
                rc = attach(i, entry, 0, t->replica, 0, 0, NULL);
            t->net = -1 - t->net;
            if (rc != GE_OK || bots[i].opened.slot != t->slot)
                fail("cannot take his place", i, rc);
            doc_link_send(xf_c[b].d);
            post_kind(b, LK_CLOSE, 1);
            settled(b);
            if (t->shuts != had + 1 || t->shut != -GE_LOCKED)
                fail("CLOSE that has crossed", b, (long)(t->shuts - had));
            lk_reader_open(&t->rd, 1, 0);
            settled(b);
            doc_link_down(xf_c[b].d);
            t->pass = 0;
            gone(i, 0);
            /* The number of the channel is free again. */
            rc = attach(b, entry, 0, t->replica, doc_link(xf_c[b].d)->srv_rev,
                        doc_link(xf_c[b].d)->seq, NULL);
            if (rc != GE_OK)
                fail("the channel cannot be used again", b, rc);
            else
                doc_link_up(xf_c[b].d);
        } else if (IS("password", 2)) {
            m.kind = LK_PASSWORD;
            m.u.password.rounds = 16;
            request(b, &m, atoi(w[2]));
        } else if (IS("admin", 3)) {
            m.kind = LK_ADMIN;
            m.u.admin.what = (u8)atoi(w[2]);
            request(b, &m, atoi(w[3]));
        } else if (IS("list", 2)) {
            m.kind = LK_LIST;
            m.u.list.folder = 1;
            request(b, &m, atoi(w[2]));
        } else if (IS("unknown", 1)) {
            t->error = 0;
            raw(b, (const u8 *)"\x1F\x00\x01\x05" "\x4A\x00\x01\x05", 8);
            raw(b, (const u8 *)"\x64\x00\x01\x05" "\x3F\x00\x00", 7);
            settled(b);
            if (t->error != 2 || t->code != -GE_UNSUPPORTED)
                fail("requests nobody knows", b, t->error);
        } else if (IS("takenback", 2)) {
            if (xf_c[b].told[DOC_L_BACK] == 0 || xf_c[b].why != atoi(w[2]))
                fail("taken back", b, xf_c[b].why);
        } else if (IS("has", 2) || IS("hasnot", 2)) {
            if (find_text(xf_c[b].d, w[2]) != (w[0][3] == '\0'))
                fail(w[0], b, 0);
        } else if (IS("wait", 1)) {
            wait_all((u32)atol(w[1]));
        } else if (IS("quiet", 0)) {
            steps_quiet(0);
        } else if (IS("same", 0)) {
            steps_quiet(1);
        } else {
            fail("no such step", b, n);
        }
#undef IS
        if (link_fails != 0)
            printf("  in %s, line %d: %s %s\n", path, line_no, w[0],
                   n > 1 ? w[1] : "");
    }
    for (b = 0; b < BOTS; b++) {
        gone(b, 0);
        if (b < XF_CLIENTS && xf_c[b].d != NULL)
            xf_forget(xf_c[b].d);
    }
    printf("%s: %d lines\n", path, line_no);
    return link_fails != 0;
}

/* ================= what a store needs ================= */

static int load_run(const char *name, u32 most)
{
    Bot *t = &bots[0], *o = &bots[1];
    const u32 no = find_entry(name);
    u32 begun, asked = 0, now, longest = 0, total = 0, n = 0, was = 0;
    LkMsg m;

    if (login(0, "ann", "pw-ann") != GE_OK || login(1, "bob", "pw-bob") != GE_OK) {
        fail("cannot log in", 0, 0);
        return 1;
    }
    memset(&m, 0, sizeof m);
    m.kind = LK_OPEN;
    m.channel = 1;
    m.u.open.doc = no;
    m.u.open.flags = LK_OPEN_NEW;
    lk_reader_open(&t->rd, 1, 1);
    t->opening = 1;
    begun = os_ticks();
    post(0, &m);
    while (t->net >= 0 && o->net >= 0 && os_ticks() - begun < 10 * PATIENCE) {
        if (asked == 0 || (o->pongs == n && os_ticks() - asked >= 250)) {
            n = o->pongs + 1;
            asked = os_ticks();
            post_kind(1, LK_PING, 0);
        }
        now = os_ticks() - asked;
        (void)pump(o->pongs == n && now < 250 ? 250 - now : 1000);
        now = os_ticks();
        if (o->pongs == n && n != was) {
            longest = GUS_MAX(longest, now - asked);
            was = n;
        }
        if (t->openeds > 0 && total == 0)
            total = now - begun;
        if (total != 0 && o->pongs == n)
            break;
    }
    if (t->openeds == 0 || t->opened.status != 0)
        fail("it was not opened", 0, t->openeds ? t->opened.status : t->bye);
    printf("OPENED %s in %lu ms, another waited %lu ms, %lu PROGRESS\n", name,
           (unsigned long)total, (unsigned long)longest, (unsigned long)t->told);
    if (most != 0 && longest > most)
        fail("the server was busy for too long", 1, (long)longest);
    return link_fails != 0;
}

static int add_users(int n, char **v)
{
    char path[GUS_PATH_MAX], *p;
    static LkUser room[40];
    static LkLogin lg;
    LkUsers us;
    LkUser u;
    int i, rc;

    memset(&us, 0, sizeof us);
    us.u = room;
    us.max = 40;
    gus_fmt(path, sizeof path, "%s/users", store);
    rc = lk_users_read(&us, path);
    for (i = 0; i < n && rc == GE_OK; i++) {
        memset(&u, 0, sizeof u);
        p = strchr(v[i], ':');
        if (p != NULL)
            *p++ = '\0';
        (void)gus_strlcpy(u.name, v[i], sizeof u.name);
        if (strcmp(u.name, "@") == 0)   /* who runs this */
            rc = os_user_name(u.name, sizeof u.name);
        if (rc == GE_OK)
            rc = lk_new_begin(&lg, u.name, (const u8 *)(p ? p : "-"),
                              (u16)(p ? strlen(p) : 1), 4);
        while (rc == GE_OK && lk_stretch(&lg, 64) > 0)
            ;
        if (rc == GE_OK)
            rc = lk_new_form(&lg, &u.form);
        if (rc == GE_OK)
            rc = lk_users_put(&us, &u);
    }
    if (rc == GE_OK)
        rc = lk_users_write(&us, path);
    if (rc != GE_OK)
        printf("linkbot: %s: %d\n", path, rc);
    return rc != GE_OK;
}

static u8 ses_bytes[30000];

static u16 read_session(const char *path)
{
    OsFile f = os_open(path, OS_RD);
    const i16 n = f >= 0 ? os_read(f, ses_bytes, sizeof ses_bytes) : 0;

    if (n < 4) {
        printf("linkbot: no session %s\n", path);
        exit(2);
    }
    os_close(f);
    return (u16)n;
}

/* As xf_session() and ses_play() begin. */
static int make_base(const char *file)
{
    Doc *d = xf_empty();
    const int rc = d != NULL ? doc_save_as(d, file) : GE_NOMEM;

    if (rc != GE_OK)
        printf("linkbot: %s: %d\n", file, rc);
    if (d != NULL)
        doc_close(d);
    return rc != GE_OK;
}

static void seed_base(u32 seed)
{
    int i;

    xf_state = (seed * 2654435761UL + 0x9E3779B9UL) & 0xFFFFFFFFUL;
    if (xf_state == 0)
        xf_state = 1;
    for (i = 0; i < 4; i++)
        (void)xf_next();
    xf_base = xf_next();
}

static void ses_base(void)
{
    const u8 *p = ses_bytes + 3;

    ses.base = p;
    while (p[0] == SES_BASE || (p[0] == SES_WORD && p[1] == 0))
        p += p[0] == SES_WORD ? 4 + p[3] : 4 + gus_get16(p + 2);
    ses.end = p;
    xf = &ses_types[ses_bytes[1]];
}

static int sum_of(const char *file)
{
    Doc *d;
    const int rc = doc_open(&d, xf->type, file, DOC_READONLY, NULL);

    if (rc != GE_OK) {
        printf("linkbot: %s: %d\n", file, rc);
        return 1;
    }
    printf("END file checksum %08lx whole %08lx\n",
           (unsigned long)xf->type->checksum(doc_model(d)),
           (unsigned long)xf->whole(d));
    doc_close(d);
    return 0;
}

static int touch(const char *file)
{
    Doc *d;
    int rc = doc_open(&d, &ed_doctype_write, file, 0, NULL);

    if (rc == GE_OK)
        rc = put_word(d, "foreign ");
    if (rc == GE_OK)
        rc = doc_save(d);
    if (rc == GE_OK)
        doc_close(d);
    return rc != GE_OK;
}

int main(int argc, char **argv)
{
    const char *how = argc > 1 ? argv[1] : "";
    int i, rc = 2;
    u16 n;

    setvbuf(stdout, NULL, _IOLBF, 1024);
    (void)os_init(argc, argv);
    if (mem_init(HEAP, HEAP / 4, 0) != GE_OK)
        return 2;
    ca_func_add();
    for (i = 0; i < BOTS; i++)
        bots[i].net = bots[i].copy = -1;
    store = argc > 2 ? argv[2] : "";
    xf = &text_type;
    if (strcmp(how, "base") == 0 && argc == 5) {
        xf = type_of(argv[2]);
        seed_base((u32)atol(argv[3]));
        rc = make_base(argv[4]);
    } else if (strcmp(how, "sbase") == 0 && argc == 4) {
        (void)read_session(argv[2]);
        ses_base();
        rc = make_base(argv[3]);
    } else if (strcmp(how, "sum") == 0 && argc == 4) {
        xf = type_of(argv[2]);
        rc = sum_of(argv[3]);
    } else if (strcmp(how, "touch") == 0 && argc == 3) {
        rc = touch(argv[2]);
    } else if (strcmp(how, "users") == 0 && argc > 3) {
        rc = add_users(argc - 3, argv + 3);
    } else if (strcmp(how, "fuzz") == 0 && argc == 8) {
        entry = find_entry(argv[3]);
        xf = type_of(argv[4]);
        printf("END checksum %08lx\n",
               (unsigned long)xf_session((u32)atol(argv[5]), atoi(argv[6]),
                                         atoi(argv[7])));
        xf_report(argv[4]);
        rc = gt_fails != 0;
    } else if (strcmp(how, "play") == 0 && argc == 5) {
        played = argv[3];
        entry = find_entry(argv[3]);
        n = read_session(argv[4]);
        rc = !ses_play(argv[4], ses_bytes, n) || gt_fails != 0;
        printf("%s: %ld checks\n", argv[4], gt_checks);
    } else if (strcmp(how, "keep") == 0 && argc == 10) {
        entry = find_entry(argv[3]);
        xf = type_of(argv[4]);
        keeping = (u32)atol(argv[9]) + 1;
        rc = free_run((u32)atol(argv[5]), atoi(argv[6]), atoi(argv[7]),
                      atol(argv[8]));
    } else if (strcmp(how, "free") == 0 && argc == 9) {
        entry = find_entry(argv[3]);
        xf = type_of(argv[4]);
        rc = free_run((u32)atol(argv[5]), atoi(argv[6]), atoi(argv[7]),
                      atol(argv[8])) || gt_fails != 0;
    } else if (strcmp(how, "mark") == 0 && argc == 7) {
        entry = find_entry(argv[3]);
        rc = mark_run(atoi(argv[4]), atoi(argv[5]), (u32)atol(argv[6]));
    } else if (strcmp(how, "load") == 0 && (argc == 4 || argc == 5)) {
        rc = load_run(argv[3], argc == 5 ? (u32)atol(argv[4]) : 0);
    } else if (strcmp(how, "steps") == 0 && argc == 4) {
        rc = steps(argv[3]);
    } else {
        printf("linkbot: see the head of linkbot.c\n");
    }
    mem_shutdown();
    return rc;
}
