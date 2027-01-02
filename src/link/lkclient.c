/* lkclient.c -- a client's link to a workgroup server: see lkclient.h. */
#include "lkclient.h"
#include "guscore.h"
#include "gusform.h"
#include "gusmem.h"
#include <string.h>

#ifdef GUS_DOS
#define IN_MAX 512              /* bytes read at a time */
#else
#define IN_MAX 4096
#endif

static LkStr str(const char *s)
{
    LkStr r;

    r.p = (const u8 *)s;
    r.n = (u16)strlen(s);
    return r;
}

/* Text of the other side, for the user: nothing in it is obeyed. */
static void text_of(char *buf, u16 size, const LkStr *s)
{
    const u16 n = (u16)GUS_MIN(s->n, size - 1);
    u16 i;

    for (i = 0; i < n; i++)
        buf[i] = (char)(s->p[i] < ' ' || s->p[i] >= 127 ? '?' : s->p[i]);
    buf[n] = '\0';
}

/* ================= the end ================= */

static int over(LkClient *c, int rc)
{
    if (c->state != LK_CL_OVER) {
        c->state = LK_CL_OVER;
        c->rc = (i16)rc;
    }
    return c->rc;
}

void lk_cl_close(LkClient *c, int well)
{
    LkPiece *p;
    LkMsg m;

    if (c == NULL)
        return;
    if (well && c->state != LK_CL_OVER) {
        memset(&m, 0, sizeof m);
        m.kind = LK_BYE;
        m.u.end.text = str("");
        (void)lk_cl_send(c, &m);
    }
    if (c->net >= 0)
        os_net_close(c->net);
    while ((p = c->first) != NULL) {
        c->first = p->next;
        mem_pfree(p);
    }
    lk_reader_close(&c->rd);
    mem_pfree(c->rd.buf);
    mem_pfree(c->in);
    mem_pfree(c);
}

/* ================= out ================= */

void lk_cl_flush(LkClient *c)
{
    LkPiece *p;
    i16 n;

    while (c->state != LK_CL_OVER && (p = c->first) != NULL) {
        n = os_net_write(c->net, (u8 *)(p + 1) + p->at, (u16)(p->n - p->at));
        if (n < 0) {
            /* There can still be something to read: a BYE that says why. */
            c->queued = LK_CL_QUEUE;
            return;
        }
        p->at = (u16)(p->at + n);
        c->queued -= (u32)n;
        if (p->at < p->n)
            return;
        c->first = p->next;
        if (c->first == NULL)
            c->last = NULL;
        mem_pfree(p);
    }
}

int lk_cl_send(LkClient *c, LkMsg *m)
{
    LkPiece *p;
    u16 n, cap;
    int rc;

    if (c->state == LK_CL_OVER)
        return c->rc;
    rc = lk_msg_size(m, LK_CLIENT, &n);
    if (rc != GE_OK)
        return over(c, rc);
    cap = (u16)(n + LK_HEAD_MAX * (n / c->frame + 1));
    if (c->queued + cap > LK_CL_QUEUE)
        return over(c, GE_IO);          /* it takes nothing any more */
    p = (LkPiece *)mem_palloc((u16)(sizeof *p + cap));
    if (p == NULL)
        return over(c, GE_NOMEM);
    memset(p, 0, sizeof *p);
    rc = lk_msg_frames(m, LK_CLIENT, c->frame, (u8 *)(p + 1), cap, &p->n);
    if (rc != GE_OK) {
        mem_pfree(p);
        return over(c, rc);
    }
    if (c->last != NULL)
        c->last->next = p;
    else
        c->first = p;
    c->last = p;
    c->queued += p->n;
    lk_cl_flush(c);
    return GE_OK;
}

/* ================= the beginning ================= */

static int say_hello(LkClient *c)
{
    static const u8 none[1] = { 0 }, login[1] = { LK_LOGIN_ACCOUNT };
    LkMsg m;
    LkHelloC *h = &m.u.hello;

    memset(&m, 0, sizeof m);
    m.kind = LK_HELLO;
    h->major = LK_MAJOR;
    h->minor = LK_MINOR;
    h->oldest = LK_OLDEST;
    h->frame = LK_FRAME_MAX;
    h->message = LK_MSG_MAX;
    h->formula = FM_CODE_VERSION;      /* of the program, with or without Calc */
#ifndef GUS_DOS
    h->edition = LK_ED_FULL;
#endif
    h->protections.p = h->exchanges.p = none;
    h->logins.p = login;
    h->protections.n = h->exchanges.n = h->logins.n = 1;
    h->program = str("GUS " GUS_VERSION_STR);
    h->machine = str("");
    return lk_cl_send(c, &m);
}

int lk_cl_open(LkClient **out, const char *addr)
{
    const OsNet net = os_net_connect(addr);
    LkClient *c;
    u8 *buf;

    *out = NULL;
    if (net < 0)
        return net;
    c = (LkClient *)mem_pcalloc(sizeof *c);
    buf = (u8 *)mem_palloc(LK_FRAME_MAX);
    if (c != NULL)
        c->in = (u8 *)mem_palloc(IN_MAX);
    if (c == NULL || buf == NULL || c->in == NULL) {
        os_net_close(net);
        if (c != NULL)
            mem_pfree(c->in);
        mem_pfree(buf);
        mem_pfree(c);
        return GE_NOMEM;
    }
    c->net = net;
    c->frame = LK_FRAME_MIN;
    c->since = os_ticks();
    lk_reader_init(&c->rd, buf, LK_FRAME_MAX);
    (void)say_hello(c);
    *out = c;
    return GE_OK;
}

static int hello(LkClient *c, const LkHelloS *h)
{
    LkMsg m;

    if (c->state != LK_CL_HELLO || h->major < LK_OLDEST || h->major > LK_MAJOR ||
        h->protection != 0 || h->exchange != 0)
        return GE_FORMAT;
    if (h->login != LK_LOGIN_ACCOUNT)
        return h->login == LK_LOGIN_PASS ? GE_PERM : GE_FORMAT;
    if (h->frame > LK_FRAME_MAX || h->message > LK_MSG_MAX ||
        lk_reader_limits(&c->rd, h->frame, h->message) != GE_OK)
        return GE_FORMAT;
    c->frame = (u16)h->frame;
    memcpy(c->store, h->store, sizeof c->store);
    text_of(c->name, sizeof c->name, &h->name);
    c->state = LK_CL_LOGIN;
    memset(&m, 0, sizeof m);
    m.kind = LK_AUTH;
    m.u.auth.step = 5;
    return lk_cl_send(c, &m);
}

static int auth(LkClient *c, const LkAuth *a)
{
    if (c->state != LK_CL_LOGIN || a->step != 6)
        return GE_FORMAT;
    text_of(c->user, sizeof c->user, &a->name);
    c->flags = a->flags;
    c->state = LK_CL_UP;
    return GE_OK;
}

/* ================= in ================= */

/* A message of channel 0. 1: it is for who has the link. */
static int own(LkClient *c, const LkRaw *r)
{
    LkMsg m;
    int rc = lk_msg_get(&m, r, LK_SERVER);

    if (rc == GE_UNSUPPORTED)
        return 0;
    if (rc != GE_OK)
        return rc;
    switch (m.kind) {
    case LK_HELLO:
        return hello(c, &m.u.hello_s);
    case LK_AUTH:
        return auth(c, &m.u.auth);
    case LK_PING:
        m.kind = LK_PONG;
        return lk_cl_send(c, &m);
    case LK_PONG:
        return 0;
    case LK_BYE:
        text_of(c->text, sizeof c->text, &m.u.end.text);
        return m.u.end.code != 0 ? LK_RC(m.u.end.code) : GE_EOF;
    }
    return c->state == LK_CL_UP ? 1 : GE_FORMAT;
}

int lk_cl_next(LkClient *c, LkRaw *m)
{
    u16 used;
    i16 n;
    int rc;

    *m = c->raw;
    if (c->held)
        return 1;
    while (c->state != LK_CL_OVER) {
        if (c->at == c->nin) {
            n = os_net_read(c->net, c->in, IN_MAX);
            if (n < 0)
                return over(c, GE_EOF);
            c->at = 0;
            c->nin = (u16)n;
            if (n == 0) {
                if (c->state != LK_CL_UP &&
                    os_ticks() - c->since >= LK_CL_WAIT)
                    return over(c, GE_IO);
                return 0;
            }
        }
        rc = lk_read(&c->rd, c->in + c->at, (u16)(c->nin - c->at), &used, &c->raw);
        c->at = (u16)(c->at + used);
        if (rc > 0) {
            rc = c->raw.channel != 0 ? c->state == LK_CL_UP ? 1 : GE_FORMAT
                                     : own(c, &c->raw);
            if (rc > 0) {
                c->held = 1;
                *m = c->raw;
                return 1;
            }
            lk_read_done(&c->rd);
        }
        if (rc < 0)
            return over(c, rc);
    }
    return c->rc;
}

void lk_cl_done(LkClient *c)
{
    if (c->held)
        lk_read_done(&c->rd);
    c->held = 0;
}
