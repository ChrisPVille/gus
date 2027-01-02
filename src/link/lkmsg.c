/* lkmsg.c -- the messages of the wire protocol (SY-12, docs/phase3/server.md, 1.4
 * to 1.8, 2.1 to 2.4, 3.4, 5.5). The layout of each kind is written once, in
 * walk(): the same lines count the bytes of a message, write it and read it. */
#include "guslink.h"
#include "guscore.h"
#include <string.h>

/* ================= fields ================= */

#define COUNT 0
#define PUT 1
#define GET 2

typedef struct Io {
    u8 mode;
    i16 rc;                     /* the first error; after it nothing happens */
    const u8 *in;               /* GET */
    u8 *out;                    /* PUT */
    u16 at, end;
} Io;

static void begin(Io *c, int mode, u16 end)
{
    memset(c, 0, sizeof *c);
    c->mode = (u8)mode;
    c->end = end;
}

static void fail(Io *c, int rc)
{
    if (c->rc == GE_OK)
        c->rc = (i16)rc;
}

/* What the design demands of a value. */
static void must(Io *c, int cond)
{
    if (!cond)
        fail(c, c->mode == GET ? GE_FORMAT : GE_RANGE);
}

static int room(Io *c, u16 n)
{
    if (c->rc == GE_OK && n > (u16)(c->end - c->at))
        fail(c, c->mode == GET ? GE_FORMAT : GE_TOOBIG);
    return c->rc == GE_OK;
}

/* COUNT and PUT */
static void put(Io *c, const u8 *p, u16 n)
{
    if (!room(c, n))
        return;
    if (c->mode == PUT && n > 0)
        memcpy(c->out + c->at, p, n);
    c->at = (u16)(c->at + n);
}

static void raw(Io *c, u8 *p, u16 n)
{
    if (c->mode != GET) {
        put(c, p, n);
    } else if (room(c, n)) {
        memcpy(p, c->in + c->at, n);
        c->at = (u16)(c->at + n);
    } else {
        memset(p, 0, n);
    }
}

static void byte(Io *c, u8 *v)
{
    raw(c, v, 1);
}

static void fix32(Io *c, u32 *v)
{
    u8 b[4];

    gus_put32(b, *v);
    raw(c, b, 4);
    *v = gus_get32(b);
}

/* A number has one form only: as short as can be, and not over 32 bits, where
 * gus_vget() would lose some. */
static int get_num(const u8 *p, const u8 *end, u32 *v)
{
    const int k = gus_vget(p, end, v);

    return k > 0 && k == gus_vlen(*v) && (k < 5 || p[4] <= 0x0F) ? k : 0;
}

static void num(Io *c, u32 *v)
{
    u8 b[5];
    int k;

    if (c->mode != GET) {
        put(c, b, (u16)gus_vput(b, *v));
        return;
    }
    k = c->rc == GE_OK ? get_num(c->in + c->at, c->in + c->end, v) : 0;
    if (k == 0) {
        *v = 0;
        fail(c, GE_FORMAT);
    }
    c->at = (u16)(c->at + k);
}

/* n bytes that stay where they are. */
static void part(Io *c, LkStr *s, u32 n)
{
    if (c->mode != GET) {
        put(c, s->p, s->n);
        return;
    }
    must(c, n <= (u16)(c->end - c->at));
    s->p = c->in + c->at;
    s->n = c->rc == GE_OK ? (u16)n : 0;
    c->at = (u16)(c->at + s->n);
}

static void str(Io *c, LkStr *s)
{
    u32 n = s->n;

    num(c, &n);
    part(c, s, n);
}

/* All that is left. */
static void rest(Io *c, LkStr *s)
{
    part(c, s, (u16)(c->end - c->at));
}

/* A count in one byte and as many bytes. */
static void choice(Io *c, LkStr *s)
{
    u8 n = (u8)s->n;

    must(c, c->mode == GET || s->n <= 255);
    byte(c, &n);
    part(c, s, n);
}

static int has(const LkStr *s, u8 v)
{
    u16 i;

    for (i = 0; i < s->n; i++)
        if (s->p[i] == v)
            return 1;
    return 0;
}

static void list(Io *c, LkList *l)
{
    LkStr s;
    const u8 *op;
    u32 n = l->len;
    u16 off, k;
    u8 flags;

    num(c, &n);
    if (c->mode != GET) {
        put(c, l->h != 0 && l->len > 0 ? (const u8 *)mem_lock(l->h) : l->p,
            l->len);
        if (l->h != 0 && l->len > 0)
            mem_unlock(l->h);
        return;
    }
    part(c, &s, n);
    l->h = 0;
    l->p = s.p;
    l->len = s.n;
    for (off = l->n = 0; off < l->len; l->n++) {
        off = doc_ops_at(l->p, l->len, off, &op, &k, &flags);
        if (off == 0) {
            fail(c, GE_FORMAT);
            l->len = l->n = 0;
            return;
        }
    }
}

/* ================= what a value may be ================= */

/* also: what it may not have besides / and : and control characters. In a user's name
 * no comma, which stands between names in the file with the groups. */
static int name_is(const u8 *p, u16 n, u16 most, const char *also)
{
    u16 i;

    if (n == 0 || n > most)
        return 0;
    for (i = 0; i < n; i++)
        if (p[i] < ' ' || p[i] == 0x7F || p[i] == '/' || p[i] == ':' ||
            strchr(also, p[i]) != NULL)
            return 0;
    return 1;
}

int lk_user_ok(const u8 *p, u16 n)
{
    return name_is(p, n, LK_USER_MAX, " ,");
}

int lk_name_ok(const u8 *p, u16 n)
{
    return name_is(p, n, LK_NAME_MAX, "\\");
}

static void user(Io *c, LkStr *s)
{
    str(c, s);
    must(c, lk_user_ok(s->p, s->n));
}

static void name(Io *c, LkStr *s)
{
    str(c, s);
    must(c, lk_name_ok(s->p, s->n));
}

static void upto(Io *c, u8 *v, u8 least, u8 most)
{
    byte(c, v);
    must(c, *v >= least && *v <= most);
}

static void slot(Io *c, u8 *v)
{
    upto(c, v, 0, DOC_SRV_CLIENTS - 1);
}

static void mark(Io *c, u8 *v)
{
    upto(c, v, '!', '~');
}

/* ================= several in one message ================= */

static void walk_entry(Io *c, LkEntry *e)
{
    const u16 from = c->at;

    num(c, &e->no);
    byte(c, &e->flags);
    upto(c, &e->role, 1, 4);
    str(c, &e->type);
    name(c, &e->name);
    num(c, &e->kb);
    num(c, &e->time);
    str(c, &e->who);
    must(c, e->who.n == 0 || lk_user_ok(e->who.p, e->who.n));
    must(c, c->at - from <= LK_ENTRY_MAX);
}

static void walk_name(Io *c, int kind, LkName *e)
{
    byte(c, &e->flags);
    if (kind == LK_ROLES)
        upto(c, &e->role, 1, 4);
    user(c, &e->name);
    if (kind == LK_NAMES)
        str(c, &e->full);
}

/* To append, and to take off the front. */
static void more(Io *c, u8 *out, u16 cap, u16 len)
{
    begin(c, PUT, cap);
    c->out = out;
    c->at = len;
    if (len > cap)
        fail(c, GE_RANGE);
}

static int added(const Io *c, u16 *len)
{
    if (c->rc == GE_OK)
        *len = c->at;
    return c->rc;
}

static void next(Io *c, const LkStr *left)
{
    begin(c, GET, left->n);
    c->in = left->p;
}

static int taken(const Io *c, LkStr *left)
{
    if (c->rc != GE_OK)
        return c->rc;
    left->p += c->at;
    left->n = (u16)(left->n - c->at);
    return 1;
}

int lk_entry_put(LkEntry *e, u8 *out, u16 cap, u16 *len)
{
    Io c;

    more(&c, out, cap, *len);
    walk_entry(&c, e);
    return added(&c, len);
}

int lk_entry_get(LkStr *left, LkEntry *e)
{
    Io c;

    memset(e, 0, sizeof *e);
    if (left->n == 0)
        return 0;
    next(&c, left);
    walk_entry(&c, e);
    return taken(&c, left);
}

int lk_name_put(LkName *e, int kind, u8 *out, u16 cap, u16 *len)
{
    Io c;

    more(&c, out, cap, *len);
    walk_name(&c, kind, e);
    return added(&c, len);
}

int lk_name_get(LkStr *left, int kind, LkName *e)
{
    Io c;

    memset(e, 0, sizeof *e);
    if (left->n == 0)
        return 0;
    next(&c, left);
    walk_name(&c, kind, e);
    return taken(&c, left);
}

int lk_num_put(u32 v, u8 *out, u16 cap, u16 *len)
{
    Io c;

    more(&c, out, cap, *len);
    num(&c, &v);
    return added(&c, len);
}

int lk_num_get(LkStr *left, u32 *v)
{
    Io c;

    *v = 0;
    if (left->n == 0)
        return 0;
    next(&c, left);
    num(&c, v);
    return taken(&c, left);
}

/* ENTRY, ROLES, NAMES: to the end of the message. One that was read is looked at
 * here, so that nobody meets an error half-way. */
static void items(Io *c, int kind, LkStr *s)
{
    union { LkEntry e; LkName n; } x;
    LkStr left;
    int rc = 1;

    rest(c, s);
    if (c->mode != GET)
        return;
    left = *s;
    while (rc == 1)
        rc = kind == LK_ENTRY ? lk_entry_get(&left, &x.e)
                              : lk_name_get(&left, kind, &x.n);
    must(c, rc == 0);
}

/* ================= the kinds ================= */

/* Whether `from` sends this kind on such a channel. */
static int known(int kind, int from, int channel)
{
    const int client = from == LK_CLIENT;

    if (channel < 0 || channel >= LK_CHANNELS)
        return 0;
    switch (kind) {
    case LK_WINDOW:
        return 1;
    case LK_HELLO: case LK_AUTH: case LK_SECURE: case LK_PING: case LK_PONG:
    case LK_BYE:
        return channel == 0;
    case LK_LIST: case LK_MAKE: case LK_MOVE: case LK_TRASH:
    case LK_ROLES_ASK: case LK_ROLES_SET: case LK_NAMES_ASK:
    case LK_PASSWORD: case LK_ADMIN:
        return channel == 0 && client;
    case LK_ERROR: case LK_DONE: case LK_ENTRY: case LK_ROLES: case LK_NAMES:
    case LK_TEXT:
        return channel == 0 && !client;
    case LK_CLOSE: case LK_PRESENCE: case LK_VERSION:
        return channel != 0;
    case LK_OPEN: case LK_PUT: case LK_PUT_END: case LK_OP: case LK_CATCHUP:
    case LK_GRANT_ASK:
        return channel != 0 && client;
    case LK_OPENED: case LK_SNAP: case LK_SNAP_END: case LK_PROGRESS:
    case LK_ACK: case LK_REMOTE: case LK_NAK: case LK_STALE: case LK_JOINED:
    case LK_CHECK: case LK_GRANT: case LK_WHO: case LK_ROLE:
        return channel != 0 && !client;
    }
    return 0;
}

static void sizes(Io *c, u32 *frame, u32 *message)
{
    num(c, frame);
    num(c, message);
    must(c, *frame >= LK_FRAME_MIN && *message >= *frame);
}

static void hello_mark(Io *c)
{
    u8 b[3];

    b[0] = 0x47;
    b[1] = 0x55;
    b[2] = 0x53;
    raw(c, b, 3);
    must(c, b[0] == 0x47 && b[1] == 0x55 && b[2] == 0x53);
}

static void hello(Io *c, LkHelloC *h)
{
    u8 major, minor;

    hello_mark(c);
    byte(c, &h->major);
    byte(c, &h->minor);
    upto(c, &h->oldest, 1, h->major);
    /* What follows may be laid out in another way then. */
    if (c->rc == GE_OK && lk_version(h, &major, &minor) != GE_OK)
        fail(c, GE_VERSION);
    sizes(c, &h->frame, &h->message);
    num(c, &h->formula);
    byte(c, &h->edition);
    num(c, &h->speed);
    choice(c, &h->protections);
    must(c, has(&h->protections, 0));
    choice(c, &h->exchanges);
    must(c, has(&h->exchanges, 0));
    choice(c, &h->logins);
    str(c, &h->program);
    str(c, &h->machine);
}

static void hello_s(Io *c, LkHelloS *h)
{
    hello_mark(c);
    byte(c, &h->major);
    byte(c, &h->minor);
    if (c->rc == GE_OK && (h->major < LK_OLDEST || h->major > LK_MAJOR))
        fail(c, GE_VERSION);
    sizes(c, &h->frame, &h->message);
    num(c, &h->formula);
    byte(c, &h->protection);
    byte(c, &h->exchange);
    byte(c, &h->login);
    byte(c, &h->ping);
    num(c, &h->pace);
    raw(c, h->store, 8);
    num(c, &h->time);
    str(c, &h->name);
}

/* A false server could keep a client at work for ever. */
static void rounds(Io *c, u32 *n)
{
    num(c, n);
    must(c, *n <= LK_ROUNDS_MAX);
}

static void auth(Io *c, LkAuth *a, int from)
{
    upto(c, &a->step, 1, 6);
    must(c, (a->step & 1) == (from == LK_CLIENT));
    if (a->step == 1) {
        user(c, &a->name);
        raw(c, a->number, 8);
    } else if (a->step == 2) {
        raw(c, a->salt, 8);
        rounds(c, &a->rounds);
        raw(c, a->number, 8);
    } else if (a->step == 6) {
        user(c, &a->name);
        byte(c, &a->flags);
    } else if (a->step <= 4) {
        raw(c, a->proof, 16);
        if (a->step == 4)
            byte(c, &a->flags);
    }
}

static void open_doc(Io *c, LkOpen *o)
{
    num(c, &o->doc);
    fix32(c, &o->replica);
    num(c, &o->epoch);
    num(c, &o->rev);
    num(c, &o->seq);
    byte(c, &o->flags);
    num(c, &o->window);
    if (o->flags & LK_OPEN_PART) {
        num(c, &o->copy_rev);
        fix32(c, &o->copy_crc);
        num(c, &o->offset);
    }
}

static void opened(Io *c, LkOpened *o)
{
    byte(c, &o->status);
    if (o->status == 0) {
        upto(c, &o->role, 1, 4);
        slot(c, &o->slot);
        mark(c, &o->mark);
    } else {
        byte(c, &o->role);
        byte(c, &o->slot);
        byte(c, &o->mark);
    }
    fix32(c, &o->replica);
    num(c, &o->epoch);
    num(c, &o->rev);
    num(c, &o->seq);
    upto(c, &o->then, 0, LK_THEN_UNKNOWN);
    if (o->then != LK_THEN_CATCHUP && o->then != LK_THEN_PUT) {
        num(c, &o->size);
        num(c, &o->copy_rev);
        fix32(c, &o->copy_crc);
        num(c, &o->offset);
        must(c, o->offset <= o->size);
    }
}

static void doc(Io *c, int kind, LkDoc *d)
{
    if (kind == LK_ACK || kind == LK_NAK)       /* these begin with the batch */
        num(c, &d->seq);
    num(c, &d->rev);
    switch (kind) {
    case LK_OP:
        num(c, &d->seq);
        list(c, &d->ops);
        list(c, &d->names);
        break;
    case LK_CATCHUP:
        num(c, &d->seq);
        upto(c, &d->form, 0, 2);
        num(c, &d->most);
        break;
    case LK_REMOTE:
        /* NOBODY: who made it has lost his number to somebody else. */
        byte(c, &d->slot);
        must(c, d->slot < DOC_SRV_CLIENTS || d->slot == LK_NOBODY);
        num(c, &d->seq);
        list(c, &d->ops);
        list(c, &d->names);
        list(c, &d->notes);
        if (c->mode == GET)
            d->has_first = c->rc == GE_OK && c->at < c->end;
        if (d->has_first)
            num(c, &d->first);
        break;
    case LK_NAK:
        upto(c, &d->why, 1, LK_WHY_REFUSE);
        byte(c, &d->slot);
        must(c, d->slot < DOC_SRV_CLIENTS || d->slot == LK_NOBODY);
        break;
    case LK_STALE:
        num(c, &d->seq);
        byte(c, &d->why);
        break;
    case LK_JOINED:
        num(c, &d->seq);
        break;
    case LK_CHECK:
        fix32(c, &d->sum);
        break;
    }
}

static void presence(Io *c, LkMsg *m, int from)
{
    LkStr left;
    u32 i, v;

    if (from == LK_SERVER)
        slot(c, &m->u.presence.slot);
    byte(c, &m->u.presence.state);
    num(c, &m->u.presence.count);
    rest(c, &m->u.presence.at);
    left = m->u.presence.at;
    for (i = 0; i < m->u.presence.count && c->rc == GE_OK; i++)
        must(c, lk_num_get(&left, &v) == 1);
    if (c->mode == GET)         /* what follows them is not known here */
        m->u.presence.at.n = (u16)(m->u.presence.at.n - left.n);
    else
        must(c, left.n == 0);
}

static void walk(Io *c, LkMsg *m, int from)
{
    const u8 kind = m->kind;

    if (!known(kind, from, m->channel)) {
        fail(c, GE_UNSUPPORTED);
        return;
    }
    if (kind == LK_ERROR || kind == LK_DONE ||
        (kind >= LK_LIST && kind <= LK_TEXT))
        upto(c, &m->q, 1, 255);
    switch (kind) {
    case LK_HELLO:
        if (from == LK_CLIENT)
            hello(c, &m->u.hello);
        else
            hello_s(c, &m->u.hello_s);
        break;
    case LK_AUTH:
        auth(c, &m->u.auth, from);
        break;
    case LK_SECURE:
        byte(c, &m->u.secure.step);
        rest(c, &m->u.secure.data);
        break;
    case LK_PING:
    case LK_PONG:
        byte(c, &m->u.ping);
        break;
    case LK_BYE:
    case LK_ERROR:
        byte(c, &m->u.end.code);
        str(c, &m->u.end.text);
        break;
    case LK_CLOSE:
        if (from == LK_SERVER)
            byte(c, &m->u.end.code);
        break;
    case LK_DONE:
    case LK_WINDOW:
        num(c, &m->u.number);
        break;
    case LK_LIST:
        num(c, &m->u.list.folder);
        num(c, &m->u.list.first);
        break;
    case LK_ENTRY:
    case LK_ROLES:
    case LK_NAMES:
        items(c, kind, &m->u.items);
        break;
    case LK_MAKE:
        num(c, &m->u.make.folder);
        byte(c, &m->u.make.flags);
        str(c, &m->u.make.type);
        name(c, &m->u.make.name);
        break;
    case LK_MOVE:
        num(c, &m->u.move.entry);
        num(c, &m->u.move.folder);
        name(c, &m->u.move.name);
        break;
    case LK_TRASH:
        num(c, &m->u.trash.entry);
        upto(c, &m->u.trash.what, LK_TRASH_IN, LK_TRASH_GONE);
        break;
    case LK_ROLES_ASK:
        num(c, &m->u.roles.entry);
        break;
    case LK_ROLES_SET:
        num(c, &m->u.roles.entry);
        byte(c, &m->u.roles.flags);
        upto(c, &m->u.roles.role, 0, 4);
        user(c, &m->u.roles.name);
        break;
    case LK_NAMES_ASK:
        break;
    case LK_PASSWORD:
        raw(c, m->u.password.salt, 8);
        rounds(c, &m->u.password.rounds);
        raw(c, m->u.password.stored, 16);
        raw(c, m->u.password.server, 16);
        raw(c, m->u.password.check, 16);
        break;
    case LK_ADMIN:
        byte(c, &m->u.admin.what);
        str(c, &m->u.admin.arg);
        break;
    case LK_TEXT:
        str(c, &m->u.text);
        break;
    case LK_OPEN:
        open_doc(c, &m->u.open);
        break;
    case LK_OPENED:
        opened(c, &m->u.opened);
        break;
    case LK_SNAP:
    case LK_PUT:
        rest(c, &m->u.bytes);
        break;
    case LK_SNAP_END:
        num(c, &m->u.whole.rev);
        /* fall through */
    case LK_PUT_END:
        num(c, &m->u.whole.size);
        fix32(c, &m->u.whole.crc);
        break;
    case LK_PROGRESS:
        num(c, &m->u.progress.done);
        num(c, &m->u.progress.of);
        break;
    case LK_GRANT_ASK:
    case LK_GRANT:
        str(c, &m->u.grant.kind);
        if (kind == LK_GRANT)
            num(c, &m->u.grant.first);
        num(c, &m->u.grant.count);
        break;
    case LK_PRESENCE:
        presence(c, m, from);
        break;
    case LK_WHO:
        upto(c, &m->u.who.here, 0, 1);
        slot(c, &m->u.who.slot);
        if (m->u.who.here) {
            mark(c, &m->u.who.mark);
            upto(c, &m->u.who.role, 1, 4);
            user(c, &m->u.who.name);
            str(c, &m->u.who.full);
        }
        break;
    case LK_VERSION:
        if (from == LK_SERVER) {
            num(c, &m->u.version.rev);
            slot(c, &m->u.version.slot);
            num(c, &m->u.version.time);
        }
        str(c, &m->u.version.label);
        break;
    case LK_ROLE:
        upto(c, &m->u.role, 1, 4);
        break;
    default:
        doc(c, kind, &m->u.doc);
        break;
    }
}

int lk_msg_get(LkMsg *m, const LkRaw *r, int from)
{
    Io c;

    begin(&c, GET, r->n);
    c.in = r->p;
    memset(m, 0, sizeof *m);
    m->kind = r->kind;
    m->channel = r->channel;
    walk(&c, m, from);
    return c.rc;
}

int lk_msg_size(LkMsg *m, int from, u16 *n)
{
    Io c;

    begin(&c, COUNT, LK_MSG_MAX);
    walk(&c, m, from);
    *n = c.at;
    return c.rc;
}

int lk_msg_put(LkMsg *m, int from, u8 *out, u16 cap, u16 *n)
{
    Io c;

    begin(&c, PUT, GUS_MIN(cap, LK_MSG_MAX));
    c.out = out;
    walk(&c, m, from);
    *n = c.at;
    return c.rc;
}

int lk_version(const LkHelloC *h, u8 *major, u8 *minor)
{
    const u16 his = (u16)((u16)h->major << 8 | h->minor);
    const u16 ours = LK_MAJOR << 8 | LK_MINOR;
    const u16 v = GUS_MIN(his, ours);

    *major = (u8)(v >> 8);
    *minor = (u8)v;
    return *major < LK_OLDEST || *major < h->oldest ? GE_VERSION : GE_OK;
}

/* ================= DocMsg ================= */

static void point(LkList *l, const DocOps *o)
{
    l->h = o->h;
    l->len = o->len;
    l->n = o->n;
}

void lk_doc_put(LkMsg *m, const DocMsg *d, int channel, int at)
{
    LkDoc *k = &m->u.doc;

    memset(m, 0, sizeof *m);
    m->kind = (u8)(LK_OP - DOC_M_OP + d->kind);
    m->channel = (u8)channel;
    k->rev = d->rev;
    k->seq = d->seq;
    k->sum = d->sum;
    k->most = d->most;
    k->slot = (u8)at;
    k->why = d->why > 0 ? LK_WHY_REFUSE : LK_CODE(d->why);
    point(&k->ops, &d->ops);
    point(&k->names, &d->names);
    point(&k->notes, &d->notes);
}

static int keep(DocOps *o, const LkList *l)
{
    if (l->len == 0)
        return GE_OK;
    o->h = mem_alloc(l->len);
    if (o->h == 0)
        return GE_NOMEM;
    memcpy(mem_lock(o->h), l->p, l->len);
    mem_unlock(o->h);
    o->len = l->len;
    o->n = l->n;
    return GE_OK;
}

int lk_doc_get(DocMsg *d, const LkMsg *m, const char *who)
{
    const LkDoc *k = &m->u.doc;
    int rc;

    memset(d, 0, sizeof *d);
    d->who = who;
    if (m->kind < LK_OP || m->kind > LK_CHECK)
        return GE_RANGE;
    d->kind = (u8)(m->kind - LK_OP + DOC_M_OP);
    d->rev = k->rev;
    d->seq = k->seq;
    d->sum = k->sum;
    d->most = k->most;
    d->why = k->why == LK_WHY_REFUSE ? DOC_XF_REFUSE : LK_RC(k->why);
    rc = keep(&d->ops, &k->ops);
    if (rc == GE_OK)
        rc = keep(&d->names, &k->names);
    if (rc == GE_OK)
        rc = keep(&d->notes, &k->notes);
    if (rc != GE_OK)
        lk_doc_free(d);
    return rc;
}

int lk_remote_fits(u16 ops, u16 names, u16 notes, u16 most)
{
    /* Three numbers as long as can be (the first revision, too) and the slot. */
    const u32 bare = (u32)(3 * 5 + 1) + (u16)gus_vlen(ops) + ops +
                     (u16)gus_vlen(names) + names;

    if (bare + (u16)gus_vlen(notes) + notes <= most)
        return 1;
    return bare + 1 <= most ? 0 : GE_TOOBIG;
}

void lk_doc_free(DocMsg *d)
{
    doc_ops_free(&d->ops);
    doc_ops_free(&d->names);
    doc_ops_free(&d->notes);
}
