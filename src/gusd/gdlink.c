/* gdlink.c -- the links of the workgroup server: what comes is cut into messages,
 * HELLO and the login are dealt with here, and what goes out waits in a queue until the
 * line takes it (docs/phase3/server.md, 1.2, 1.5, 2, 4.1).
 *
 * Nothing that a client sends is trusted: the link ends at the first thing that cannot
 * be right, and the others go on. */
#include "gusd.h"
#include "guscore.h"
#include "gusform.h"
#include "gusmem.h"
#include "gustext.h"
#include "ca_int.h"
#include <string.h>

GdLink *gd_links[GD_LINKS_MAX];
u32 gd_turn;
u8 gd_stop;

static u8 inbuf[LK_FRAME_MAX];

/* ================= out ================= */

/* A place for n bytes at the end of the queue. */
static u8 *room(GdLink *l, struct GdDoc *doc, u16 n)
{
    GdOut *o = l->last;
    u16 cap;

    if (o == NULL || o->cap - o->n < n || o->turn != gd_turn || o->doc != doc) {
        if (l->queued + n > GD_QUEUE)
            return NULL;
        cap = (u16)GUS_MAX(n, n > 512 ? GD_PIECE - sizeof *o : 512 - sizeof *o);
        o = (GdOut *)mem_palloc((u16)(sizeof *o + cap));
        if (o == NULL)
            return NULL;
        memset(o, 0, sizeof *o);
        o->cap = cap;
        o->turn = gd_turn;
        o->doc = doc;
        if (l->last != NULL)
            l->last->next = o;
        else
            l->first = o;
        l->last = o;
    }
    return (u8 *)(o + 1) + o->n;
}

void gd_send(GdLink *l, LkMsg *m, struct GdDoc *doc)
{
    u16 n, len, cap;
    u8 *p;
    int rc;

    if (l->broken || l->state == GD_L_BYE)
        return;
    rc = lk_msg_size(m, LK_SERVER, &n);
    if (rc == GE_OK) {
        /* gd_bye() says what happened, so it must not come here again. */
        cap = (u16)(n + LK_HEAD_MAX * (n / l->frame + 1));
        p = room(l, doc, cap);
        if (p == NULL) {
            gd_log("%s: too much waits for this link", l->user);
            l->broken = 1;
            return;
        }
        rc = lk_msg_frames(m, LK_SERVER, l->frame, p, cap, &len);
        if (rc == GE_OK) {
            l->last->n = (u16)(l->last->n + len);
            l->queued += len;
        }
    }
    if (rc != GE_OK) {
        gd_log("%s: message %d cannot be sent: %s", l->user, m->kind, gd_why(rc));
        l->broken = 1;
    }
}

void gd_unsend(GdLink *l, const struct GdDoc *doc)
{
    GdOut **at = &l->first, *o;

    l->last = NULL;
    while ((o = *at) != NULL)
        if (o->doc == doc && o->turn == gd_turn) {
            *at = o->next;
            l->queued -= (u32)(o->n - o->at);
            mem_pfree(o);
        } else {
            l->last = o;
            at = &o->next;
        }
}

void gd_link_write(GdLink *l)
{
    GdOut *o;
    i16 n;

    while (!l->broken && (o = l->first) != NULL) {
        n = os_net_write(l->net, (u8 *)(o + 1) + o->at, (u16)(o->n - o->at));
        if (n < 0) {
            l->broken = 1;
            return;
        }
        o->at = (u16)(o->at + n);
        l->queued -= (u32)n;
        if (o->at < o->n)
            return;
        l->first = o->next;
        if (l->first == NULL)
            l->last = NULL;
        mem_pfree(o);
    }
    if (l->state == GD_L_BYE)
        l->broken = 1;              /* it is all out */
}

static LkStr str(const char *s)
{
    LkStr r;

    r.p = (const u8 *)s;
    r.n = (u16)strlen(s);
    return r;
}

static void leave_all(GdLink *l)
{
    int i;

    for (i = 1; i < LK_CHANNELS; i++)
        gd_chan_free(l, i);
}

void gd_bye(GdLink *l, int rc, const char *text)
{
    LkMsg m;

    if (l->state == GD_L_BYE)
        return;
    leave_all(l);
    memset(&m, 0, sizeof m);
    m.kind = LK_BYE;
    m.u.end.code = rc < 0 ? LK_CODE(rc) : 0;
    m.u.end.text = str(text);
    gd_send(l, &m, NULL);
    l->state = GD_L_BYE;
    l->due = os_ticks() + GD_BYE_MS;
}

/* ================= a link comes and goes ================= */

static void login_over(GdLink *l)
{
    if (l->lg != NULL)
        lk_wipe(l->lg, sizeof *l->lg);
    mem_pfree(l->lg);
    mem_pfree(l->hello);
    l->lg = NULL;
    l->hello = NULL;
}

void gd_link_free(GdLink *l)
{
    GdOut *o;
    int i;

    leave_all(l);
    login_over(l);
    while ((o = l->first) != NULL) {
        l->first = o->next;
        mem_pfree(o);
    }
    lk_reader_close(&l->rd);
    mem_pfree(l->buf);
    mem_pfree(l->left);
    os_net_close(l->net);
    for (i = 0; i < GD_LINKS_MAX; i++)
        if (gd_links[i] == l)
            gd_links[i] = NULL;
    mem_pfree(l);
}

void gd_link_new(OsNet net)
{
    GdLink *l = (GdLink *)mem_pcalloc(sizeof *l);
    int i, rc;

    if (l != NULL)
        l->buf = (u8 *)mem_palloc(LK_FRAME_MAX);
    for (i = 0; i < GD_LINKS_MAX && gd_links[i] != NULL; i++)
        ;
    if (l == NULL || l->buf == NULL || i == GD_LINKS_MAX) {
        gd_log("no memory for another link");
        mem_pfree(l);
        os_net_close(net);
        return;
    }
    l->net = net;
    l->frame = LK_FRAME_MIN;
    l->message = LK_MSG_MAX;
    l->due = os_ticks() + GD_LOGIN_MS;
    lk_reader_init(&l->rd, l->buf, LK_FRAME_MAX);
    rc = os_net_peer(net, &l->uid, l->account, sizeof l->account);
    l->local = rc == GE_OK || rc == GE_NOTFOUND || rc == GE_TOOBIG;
    if (rc != GE_OK)
        l->account[0] = '\0';
    gd_links[i] = l;
}

/* ================= HELLO ================= */

static void no_version(GdLink *l)
{
    char s[80];

    (void)gus_fmt(s, sizeof s, "This server speaks the versions %d to %d.%d",
                  LK_OLDEST, LK_MAJOR, LK_MINOR);
    gd_bye(l, GE_VERSION, s);
}

/* It gets into a line of .gm, as one word. */
static void machine(GdLink *l, const LkStr *name)
{
    u16 i;

    for (i = 0; i < name->n && i < GD_MACHINE; i++)
        l->machine[i] = name->p[i] > ' ' && name->p[i] != 0x7F ? (char)name->p[i]
                                                               : '_';
    l->machine[i] = '\0';
    if (i == 0)
        (void)gus_strlcpy(l->machine, "-", sizeof l->machine);
}

/* p, n: the payload as it came. */
static void hello(GdLink *l, const LkHelloC *h, const u8 *p, u16 n)
{
    static const u8 none[1] = { 0 };
    LkMsg m;
    LkHelloS *s = &m.u.hello_s;
    const LkUser *u = NULL;
    u16 ns;

    if (l->local && l->account[0] != '\0')
        u = lk_users_find(&gd.users, l->account, (u16)strlen(l->account));
    memset(&m, 0, sizeof m);
    m.kind = LK_HELLO;
    if (lk_version(h, &s->major, &s->minor) != GE_OK) {
        no_version(l);
        return;
    }
    s->frame = GUS_MIN(h->frame, LK_FRAME_MAX);
    s->message = GUS_MIN(h->message, LK_MSG_MAX);
    s->formula = fm_code_version();
    s->protection = s->exchange = none[0];
    s->login = (u8)lk_login_pick(h->logins.p, h->logins.n, l->local, u);
    s->ping = 0;                    /* unix: only, until step L15 */
    s->pace = gd.set.pace;
    memcpy(s->store, gd.number, 8);
    s->time = os_time();
    s->name = str(gd.set.name);
    if (s->login == 0) {
        gd_bye(l, GE_UNSUPPORTED, "There is no login that both sides can do");
        return;
    }
    if (lk_msg_size(&m, LK_SERVER, &ns) != GE_OK) {
        l->broken = 1;
        return;
    }
    l->lg = (LkLogin *)mem_pcalloc(sizeof *l->lg);
    l->hello = (u8 *)mem_palloc((u16)(n + ns));
    if (l->lg == NULL || l->hello == NULL) {
        gd_bye(l, GE_NOMEM, "The server has no memory");
        return;
    }
    memcpy(l->hello, p, n);
    (void)lk_msg_put(&m, LK_SERVER, l->hello + n, ns, &ns);
    l->nclient = n;
    l->nserver = ns;
    l->login = s->login;
    l->formula = h->formula;
    machine(l, &h->machine);
    gd_send(l, &m, NULL);               /* in frames of 256 still */
    l->frame = (u16)s->frame;
    l->message = (u16)s->message;
    if (lk_reader_limits(&l->rd, s->frame, s->message) != GE_OK)
        l->broken = 1;
    l->state = GD_L_LOGIN;
}

/* ================= login ================= */

static void wrong(GdLink *l, const char *name)
{
    gd_log("login refused: %s (account %s)", name, l->account);
    login_over(l);
    l->state = GD_L_WRONG;
    l->due = os_ticks() + GD_WRONG_MS;
}

static void is_in(GdLink *l, const char *name, u8 flags)
{
    (void)gus_strlcpy(l->user, name, sizeof l->user);
    l->flags = flags;
    l->state = GD_L_UP;
    gd_log("login: %s (%s)", l->user,
           l->login == LK_LOGIN_ACCOUNT ? "account" : "password");
}

static void auth(GdLink *l, const LkAuth *a)
{
    char name[LK_USER_MAX + 1];
    const LkUser *u = NULL;
    LkHellos h;
    LkMsg m;
    int rc = GE_FORMAT;

    memset(&m, 0, sizeof m);
    m.kind = LK_AUTH;
    if (l->login == LK_LOGIN_PASS && a->step == 1) {
        u = lk_users_find(&gd.users, (const char *)a->name.p, a->name.n);
        rc = lk_srv_begin(l->lg, u, gd.users.secret, gd.set.stretch,
                          (const char *)a->name.p, a->name.n, a->number, LK_NUM);
        m.u.auth.step = 2;
        memcpy(m.u.auth.salt, l->lg->form.salt, LK_NUM);
        m.u.auth.rounds = l->lg->form.n;
        memcpy(m.u.auth.number, l->lg->keep.ns, LK_NUM);
    } else if (l->login == LK_LOGIN_PASS && a->step == 3) {
        h.client = l->hello;
        h.nclient = l->nclient;
        h.server = l->hello + l->nclient;
        h.nserver = l->nserver;
        m.u.auth.step = 4;
        (void)gus_strlcpy(name, l->lg->name, sizeof name);
        rc = lk_srv_proof(l->lg, &h, a->proof, LK_KEY, m.u.auth.proof);
        m.u.auth.flags = l->lg->flags;
        if (rc == GE_PERM) {
            wrong(l, name);
            return;
        }
    } else if (a->step == 5) {
        if (l->account[0] != '\0')
            u = lk_users_find(&gd.users, l->account, (u16)strlen(l->account));
        rc = lk_srv_account(l->lg, l->login, l->local, u);
        m.u.auth.step = 6;
        m.u.auth.flags = l->lg->flags;
        if (rc == GE_PERM) {
            wrong(l, "by account");
            return;
        }
        m.u.auth.name = str(l->lg->name);
    }
    if (rc == GE_RANGE)
        rc = GE_FORMAT;
    if (rc != GE_OK) {
        gd_bye(l, rc, rc == GE_FORMAT ? "This is no login" :
                      "The server cannot log anybody in now");
        return;
    }
    gd_send(l, &m, NULL);
    if (m.u.auth.step != 2) {
        is_in(l, l->lg->name, m.u.auth.flags);
        login_over(l);
    }
}

/* ================= requests ================= */

static void answer(GdLink *l, int q, int rc, const char *text)
{
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.kind = rc == GE_OK ? LK_DONE : LK_ERROR;
    m.q = (u8)q;
    if (rc != GE_OK) {
        m.u.end.code = LK_CODE(rc);
        m.u.end.text = str(text);
    }
    gd_send(l, &m, NULL);
}

static int may(const GdLink *l, const LkMsg *m)
{
    return gd_may(m->kind, l->local, l->uid, os_srv_uid(), l->state == GD_L_UP,
                  l->flags);
}

static void admin(GdLink *l, const LkMsg *m)
{
    const int rc = may(l, m);

    if (rc != GE_OK) {
        gd_log("administration refused: %s (account %s)", l->user, l->account);
        answer(l, m->q, rc, l->local ? "You do not administer this server" :
               "Administration is possible on the server's machine only");
        return;
    }
    if (m->u.admin.what != LK_ADMIN_STOP) {
        answer(l, m->q, GE_UNSUPPORTED, "Not yet");     /* step L16 */
        return;
    }
    gd_log("told to stop by %s (account %s)", l->user, l->account);
    answer(l, m->q, GE_OK, "");
    gd_stop = 1;
}

/* A message on channel 0 once HELLO was there. 0: it may not be sent now. */
static int request(GdLink *l, LkMsg *m)
{
    switch (m->kind) {
    case LK_PING:
        m->kind = LK_PONG;
        gd_send(l, m, NULL);
        return 1;
    case LK_PONG:
        return 1;
    case LK_BYE:
        l->broken = 1;
        return 1;
    case LK_ADMIN:
        /* Root and the server's account need not be users, 4.8. */
        admin(l, m);
        return 1;
    case LK_AUTH:
        if (l->state != GD_L_LOGIN)
            return 0;
        auth(l, &m->u.auth);
        return 1;
    }
    if (l->state != GD_L_UP)
        return 0;
    switch (m->kind) {
    case LK_WINDOW:
        return 1;
    case LK_PASSWORD:
        gd_log("%s: a password is not changed over a link", l->user);
        answer(l, m->q, may(l, m),
               "A password is changed on the server's machine only");
        return 1;
    case LK_LIST: case LK_MAKE: case LK_MOVE: case LK_TRASH:
    case LK_ROLES_ASK: case LK_ROLES_SET: case LK_NAMES_ASK:
        answer(l, m->q, GE_UNSUPPORTED, "This server cannot do that");
        return 1;
    }
    return 0;
}

/* What the kinds are that are answered although nobody knows them (1.2). */
static int is_request(const LkRaw *r)
{
    return r->channel == 0 && r->n > 0 && r->p[0] != 0 &&
           ((r->kind >= 16 && r->kind <= 31) || (r->kind >= 72 && r->kind <= 79));
}

static void message(GdLink *l, const LkRaw *r)
{
    LkMsg m;
    int rc = lk_msg_get(&m, r, LK_CLIENT), i;

    if (l->state == GD_L_HELLO) {
        if (rc == GE_VERSION)
            no_version(l);
        else if (rc == GE_OK && m.kind == LK_HELLO)
            hello(l, &m.u.hello, r->p, r->n);
        else
            gd_bye(l, GE_FORMAT, "This is no GUS");
        return;
    }
    if (rc == GE_UNSUPPORTED) {
        if (l->state == GD_L_UP && is_request(r))
            answer(l, r->p[0], rc, "This server cannot do that");
        return;
    }
    if (rc == GE_OK && m.channel == 0) {
        rc = request(l, &m) ? GE_OK : GE_FORMAT;
    } else if (rc == GE_OK) {
        i = m.channel;
        if (l->state != GD_L_UP)
            rc = GE_FORMAT;
        else if (m.kind == LK_OPEN && l->ch[i] == NULL)
            gd_doc_open(l, i, &m.u.open);
        else if (l->ch[i] == NULL)
            rc = GE_FORMAT;
        else
            rc = gd_doc_msg(l, i, &m);
    }
    if (rc != GE_OK && !l->broken && l->state != GD_L_BYE) {
        gd_log("%s: message %d ends the link: %s", l->user, r->kind, gd_why(rc));
        gd_bye(l, rc, rc == GE_NOMEM ? "The server has no memory" :
                      "The server does not understand this");
    }
}

/* ================= in ================= */

/* Keeps what was not looked at. p can lie in l->left. */
static void keep(GdLink *l, const u8 *p, u16 n)
{
    if (n > 0 && l->left == NULL) {
        l->left = (u8 *)mem_palloc(n);
        if (l->left == NULL) {
            gd_bye(l, GE_NOMEM, "The server has no memory");
            return;
        }
        memcpy(l->left, p, n);
        l->nleft = n;
        l->leftat = 0;
    } else if (n > 0) {
        l->leftat = (u16)(p - l->left);
    } else {
        mem_pfree(l->left);
        l->left = NULL;
        l->nleft = l->leftat = 0;
    }
}

void gd_link_read(GdLink *l)
{
    const u8 *p = inbuf;
    LkRaw r;
    u16 used, n;
    i16 k;
    int i, rc = 0;

    if (l->left != NULL) {
        p = l->left + l->leftat;
        n = (u16)(l->nleft - l->leftat);
    } else {
        k = os_net_read(l->net, inbuf, sizeof inbuf);
        if (k < 0) {
            l->broken = 1;
            return;
        }
        n = (u16)k;
    }
    for (i = 0; n > 0 && i < GD_TURN; i++) {
        rc = lk_read(&l->rd, p, n, &used, &r);
        p += used;
        n = (u16)(n - used);
        if (rc <= 0)
            break;
        message(l, &r);
        lk_read_done(&l->rd);
        /* After a wrong login nothing counts any more. */
        if (l->broken || l->state == GD_L_WRONG || l->state == GD_L_BYE)
            n = 0;
    }
    if (rc < 0 && !l->broken && l->state != GD_L_BYE) {
        gd_log("%s: what came over the link is no message: %s", l->user,
               gd_why(rc));
        gd_bye(l, rc, rc == GE_NOMEM ? "The server has no memory" :
                      "The server does not understand this");
        n = 0;
    }
    if (!l->broken)
        keep(l, p, n);
}
