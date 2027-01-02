/* docrem.c -- the remote back end: the shelf with its link files, the links with the
 * servers, attaching, the first copy (docs/phase3/server.md, 5.1). See docrem.h.
 *
 * What a link that is at rest or a colleague's change needs is in the first half and
 * lies in a section of its own on DOS (tools/mk/ovl.hot); making a link, opening and
 * the first copy follow. */
#include "docrem.h"
#include "doc_int.h"
#include "guscore.h"
#include "gusio.h"
#include "lkclient.h"
#include "docpres.h"
#include <string.h>

#define SENDING_MS 2000         /* so long "Sending" is not worth a word */
#define SAY_MS 1000             /* nor is catching up, */
#define AGAIN_MS 500            /* and then its count so often */
#define CLOSE_MS 2000           /* for the last changes of a document that closes */
#define RETRY_MS 30000UL        /* when the server could not serve a document just now */
#define PART_BYTES 32768UL      /* of a first copy between two notes of how far it is */

/* ================= what there is ================= */

/* The link file. */
typedef struct LinkFile {
    char server[DOC_REM_NAME];
    u8 store[8];
    u32 no, replica, epoch;
    u8 role;
    char name[LK_NAME_MAX + 1];
    /* A first copy: a part of it lies in the .gwt, or, where the document is there,
     * it is this and nothing has been attached to it yet. */
    u8 part;
    u32 rev, crc, bytes;
} LinkFile;

/* A server that this session has to do with. */
typedef struct Server {
    struct Server *next;
    char name[DOC_REM_NAME];    /* that of its directory; "": not known yet */
    char addr[DOC_REM_ADDR];
    u8 store[8];
    u8 known;                   /* store is */
    LkClient *c;                /* or NULL */
    u8 up;                      /* the login is done */
    u8 tries;                   /* without success since it was up */
    u8 refused;                 /* it is not tried again */
    u8 said;                    /* the user knows that the link is gone */
    u8 back;                    /* and is to be told of its coming back, with */
    u32 sent, came;             /* these */
    u8 waked;                   /* its descriptor ends the wait for a key */
    u32 next_at;                /* of the next try */
    u32 chans;                  /* channels in use, a bit each */
} Server;

/* A shared document that is open, or one that is being fetched. */
#define R_NONE 0                /* no channel */
#define R_ASKED 1               /* OPEN is on its way */
#define R_COPY 2                /* a first copy comes */
#define R_READY 3               /* it is there: the channel waits for CATCHUP */
#define R_LIVE 4                /* CATCHUP was sent */
#define R_SHUT 5                /* the server does not serve it: left alone until the
                                 * next connection, or until retry_at */
typedef struct Rem {
    struct Rem *next;
    Server *s;                  /* NULL: put aside */
    Doc *d;                     /* NULL: it is being fetched, perhaps in the place of one
                                 * that is open and has a Rem of its own, with lost */
    LinkFile f;
    u8 state, channel;
    u8 fresh;                   /* to be attached here first */
    u8 first;                   /* it has not caught up since it was opened */
    u8 lost;                    /* the server has nothing to join it to: another copy is
                                 * fetched, and then this one is put aside */
    u8 why;                     /* LK_THEN_*, if it was the server that said so */
    u8 same;                    /* but everything that it ever took is in its version */
    u32 copied;                 /* the merge has saved it elsewhere: its revision + 1 */
    u32 replica;                /* for the copy, if it got another one; 0 */
    u8 shut;                    /* he knows that it is not served */
    u32 done, of;               /* the server reads or saves it; of 0: it does not */
    u8 busy;                    /* something is under way, since */
    u32 busy_at;
    u8 told;                    /* of its catching up */
    u32 join_at, said_at;       /* when that began, and was last told */
    u32 at;                     /* while it is merged: the last revision that came */
    u32 from, to;               /* revisions */
    u32 sent;                   /* changes that had to wait for the link */
    u32 seq;                    /* the server's, for a new copy */
    u32 retry_at;               /* not before, if */
    u8 retry;                   /* is set: SHUT, lost, or not merged for now */
    u8 slot;                    /* of this replica */
    DocPres *pres;              /* colleagues, or NULL */
} Rem;

/* What is being fetched. */
typedef struct Getter {
    Rem *r;                     /* NULL: the shelf had it */
    Server *s;
    u32 no;
    char ext[5];
    char path[GUS_PATH_MAX];    /* "": not known yet */
    char show[20];
    int rc;                     /* GE_BUSY while it is under way */
    OsFile f;                   /* the part */
    u32 at, noted, size, crc, window;
    u8 again;                   /* the part was no good: once more */
    u32 done, of;               /* the server reads or saves it first */
    /* For one that is open and lost. What the link file says is true of the old copy
     * until the new one takes its place, so nothing of this is noted there, and it
     * begins anew when the line breaks. */
    u8 swap;
    u8 taken;                   /* whole, and the old one is being put aside */
    u32 said_at;
} Getter;

u8 doc_rem_on;
static const DocRemHost *host;
static Server *servers;
static Rem *rems;
static Getter *get;
static u8 offline;
static u8 working;              /* inside doc_rem_idle() */

static void channel_free(Server *s, int channel);
static int close_at(Server *s, int channel);
static void channel_close(Rem *r);
static void link_over(Server *s);
static int opened(Rem *r, const LkOpened *o);
static int piece(Rem *r, const LkMsg *m);
static void not_served(Rem *r, int rc);

/* ================= out ================= */

static int say(Rem *r, LkMsg *m, int kind)
{
    if (r->s == NULL || r->s->c == NULL || r->channel == 0)
        return GE_IO;
    m->kind = (u8)kind;
    m->channel = r->channel;
    return lk_cl_send(r->s->c, m);
}

/* DocHost.send */
static int send(void *ctx, Doc *d, const DocMsg *m)
{
    Rem *r = (Rem *)ctx;
    LkMsg out;

    (void)d;
    if (r->state != R_LIVE && r->state != R_READY)
        return GE_IO;
    lk_doc_put(&out, m, r->channel, LK_NOBODY);
    return say(r, &out, out.kind);
}

static void tell(void *ctx, Doc *d, const DocTold *t)
{
    Rem *r = (Rem *)ctx;

    if (t->what == DOC_L_STALE && t->name != NULL) {
        r->copied = d->rev + 1;
    } else if (t->what == DOC_L_MERGED) {
        r->sent = t->steps;
    } else if (t->what == DOC_L_LATER) {
        /* Not brought together. Unless that was his wish it is tried again; else with
         * the next connection. */
        r->to = r->sent = 0;
        r->first = 0;
        r->retry = (u8)(t->why != LK_CODE(GE_CANCEL));
        r->retry_at = os_ticks() + RETRY_MS;
    }
    /* That the server is back must not wipe off the line what became of his work. */
    if (r->s != NULL && t->what != DOC_L_GONE && t->what != DOC_L_KEPT)
        r->s->back = 0;
    if (host != NULL)
        host->tell(NULL, d, t);
}

static int ask(void *ctx, Doc *d, const DocAsk *a)
{
    (void)ctx;
    return host != NULL && host->ask != NULL ? host->ask(NULL, d, a) : DOC_ASK_KEEP;
}

static const DocHost link_host = { send, tell, ask };

static const char *name_of(const Rem *r)
{
    return r->f.name[0] ? r->f.name :
        r->d != NULL ? os_path_base(doc_path(r->d)) : "";
}

static void told(int what, const Server *s, const Rem *r, int rc, u32 a, u32 b)
{
    DocRemTold t;

    t.what = (u8)what;
    t.rc = rc;
    t.a = a;
    t.b = b;
    t.server = s->name[0] ? s->name : s->addr;
    t.name = r != NULL ? name_of(r) : "";
    t.text = s->c != NULL ? s->c->text : "";
    if (host != NULL)
        host->told(&t);
}

/* ================= in ================= */

static Rem *rem_at(const Server *s, int channel)
{
    Rem *r;

    for (r = rems; r != NULL; r = r->next)
        if (r->s == s && r->channel == channel)
            return r;
    return NULL;
}

/* A message of the document itself. GE_BUSY: it is to be given again. */
static int doc_came(Rem *r, const LkMsg *m)
{
    DocMsg d;
    int rc;

    if (r->state != R_LIVE || r->d == NULL || doc_link(r->d) == NULL)
        return GE_OK;
    rc = lk_doc_get(&d, m, doc_pres_name(r->pres, m->u.doc.slot));
    if (rc != GE_OK)
        return rc;
    if (d.kind == DOC_M_REMOTE)
        r->at = d.rev;
    if (r->pres != NULL)
        r->pres->from = m->kind == LK_REMOTE ? m->u.doc.slot : r->slot;
    rc = doc_link_msg(r->d, &d);
    lk_doc_free(&d);
    return rc;
}

/* One message. An error ends the link, but for GE_BUSY. */
static int came(Server *s, const LkRaw *raw)
{
    LkMsg m;
    Rem *r;
    int rc = lk_msg_get(&m, raw, LK_SERVER);

    if (rc == GE_UNSUPPORTED || (rc == GE_OK && m.channel == 0))
        return GE_OK;
    if (rc != GE_OK)
        return rc;
    r = rem_at(s, m.channel);
    if (m.kind == LK_CLOSE) {
        if (r != NULL) {                /* he ends it; else it is the answer */
            LkMsg back;

            memset(&back, 0, sizeof back);
            (void)say(r, &back, LK_CLOSE);
            doc_pres_end(&r->pres, r->d);
            r->channel = 0;
            r->state = R_SHUT;
            rc = LK_RC(m.u.end.code);
            if (r->d == NULL && get != NULL)
                get->rc = rc != GE_OK ? rc : GE_EOF;
            else if (r->d != NULL)
                not_served(r, rc);
        }
        channel_free(s, m.channel);
        return GE_OK;
    }
    if (r == NULL) {                    /* of before our CLOSE, or too late */
        if (m.kind == LK_OPENED && m.u.opened.status != 0)
            channel_free(s, m.channel);
        else if (m.kind == LK_OPENED)
            return close_at(s, m.channel);
        return GE_OK;
    }
    if (m.kind >= LK_OP && m.kind <= LK_CHECK)
        return doc_came(r, &m);
    switch (m.kind) {
    case LK_OPENED:
        return opened(r, &m.u.opened);
    case LK_SNAP:
    case LK_SNAP_END:
        return piece(r, &m);
    case LK_ROLE:
        r->f.role = m.u.role;
        break;
    case LK_PROGRESS:
        if (r->state != R_ASKED)
            break;
        if (get != NULL && get->r == r) {
            get->done = m.u.progress.done;
            get->of = m.u.progress.of;
        } else {
            r->done = m.u.progress.done;
            r->of = GUS_MAX(m.u.progress.of, 1);
        }
        break;
    case LK_WHO:
        return doc_pres_who(&r->pres, r->d, r->slot, &m);
    case LK_PRESENCE:
        if (r->state == R_LIVE && r->d != NULL)
            doc_pres_came(r->pres, r->d, &m);
        break;
    }
    return GE_OK;
}

/* ================= how it stands ================= */

static int word(Rem *r, u32 now)
{
    const DocLink *l = doc_link(r->d);
    int busy;

    if (r->s == NULL || r->lost || (l != NULL && l->state == DOC_S_LOST))
        return DOC_R_COPY;
    if (l == NULL || l->state == DOC_S_DETACHED)
        return DOC_R_OFFLINE;
    if (l->state == DOC_S_RESYNC || l->state == DOC_S_MERGE)
        return DOC_R_JOINING;
    if (r->f.role == 1)
        return DOC_R_READING;
    busy = l->state == DOC_S_WAITING || l->buf.n > 0;
    if (busy && !r->busy)
        r->busy_at = now;
    r->busy = (u8)busy;
    return busy && now - r->busy_at >= SENDING_MS ? DOC_R_SENDING : DOC_R_SHARED;
}

static void sooner(u16 *due, u32 ms)
{
    ms = GUS_MAX(ms, 1);
    if (*due == 0 || ms < *due)
        *due = (u16)GUS_MIN(ms, 60000UL);
}

/* So many of its revisions have come. */
static u32 come(const Rem *r)
{
    const DocLink *l = doc_link(r->d);
    const u32 at = l->state == DOC_S_MERGE ? r->at : l->srv_rev;

    return at <= r->from ? 0 : GUS_MIN(at, r->to) - r->from;
}

/* The server reads it first, or writes it, or a new copy of it comes: now and then a word
 * on the last line. One that was just opened gets a box (doc_rem_joining()). */
static void waiting(Rem *r, u32 now, u16 *due)
{
    Getter *g = r->lost && get != NULL && get->swap && get->s == r->s &&
                get->no == r->f.no && get->rc == GE_BUSY ? get : NULL;
    u32 *at = g != NULL ? &g->said_at : &r->said_at;

    if (g == NULL && (r->state != R_ASKED || r->of == 0))
        return;
    sooner(due, AGAIN_MS);
    if ((i32)(now - *at) < SAY_MS || (g == NULL && r->first))
        return;
    *at = now;
    if (g != NULL && g->size != 0)
        told(DOC_RT_ANEW, r->s, r, 0, g->at, g->size);
    else if (g == NULL || g->of != 0)
        told(DOC_RT_LOADING, r->s, r, 0, g != NULL ? g->done : r->done,
             g != NULL ? g->of : r->of);
}

/* The catch-up of one that is attached goes on, or is over. */
static void joining(Rem *r, u32 now, u16 *due)
{
    const DocLink *l = doc_link(r->d);
    Server *s = r->s;
    const Rem *o;

    if (l->state == DOC_S_RESYNC || l->state == DOC_S_MERGE) {
        if (!r->told) {
            r->told = 1;
            r->join_at = now;
            r->said_at = now - AGAIN_MS;
        }
        if (now - r->join_at >= SAY_MS && now - r->said_at >= AGAIN_MS &&
            !r->first && r->to > r->from) {
            r->said_at = now;
            told(DOC_RT_JOINING, s, r, 0, come(r), r->to - r->from);
        }
        sooner(due, AGAIN_MS);
        return;
    }
    if (r->to != 0 && l->state != DOC_S_LOST) {
        if (!r->first) {
            s->sent += r->sent;
            s->came += r->to - r->from;
        }
        r->to = r->sent = 0;
        r->first = 0;
    }
    r->told = 0;
    if (!s->back || !s->up)
        return;
    for (o = rems; o != NULL; o = o->next)
        if (o->s == s && o->d != NULL &&
            !o->lost && (o->state == R_ASKED || o->state == R_NONE || o->to != 0))
            return;
    s->back = 0;
    told(DOC_RT_BACK, s, NULL, 0, s->sent, s->came);
    s->sent = s->came = 0;
}

/* Colleagues' cursors are painted, and his own goes to them if nothing else waits to
 * (docpres.h). */
static void presence(Rem *r, u32 now, u16 *due)
{
    u8 buf[DOC_PRES_BUF];
    LkMsg m;

    if (r->s->c != NULL &&
        doc_pres_idle(r->pres, r->d, now, due, r->s->c->queued == 0 ? &m : NULL, buf))
        (void)say(r, &m, LK_PRESENCE);
}

/* Looks at one open document after its messages. 1: its word has changed. */
static int look(Rem *r, u32 now, u16 *due)
{
    DocLink *l = doc_link(r->d);
    int w;

    if (l != NULL && r->s != NULL) {
        if (l->state == DOC_S_LOST) {
            if (!r->lost)
                channel_close(r);       /* the copy comes on one of its own */
            r->lost = 1;
        } else if (r->state == R_LIVE) {
            if (l->state == DOC_S_DETACHED && r->retry) {
                if ((i32)(now - r->retry_at) >= 0) {
                    r->retry = 0;
                    doc_link_up(r->d);
                }
            }
            doc_link_tick(r->d, now);
            joining(r, now, due);
            if (l->state == DOC_S_SYNCED && l->buf.n > 0)
                sooner(due, l->sent_at + DOC_SEND_MS - now);
            if (r->pres != NULL)
                presence(r, now, due);
        }
    }
    if (r->s != NULL)
        waiting(r, now, due);
    w = word(r, now);
    if (r->busy && w == DOC_R_SHARED)
        sooner(due, r->busy_at + SENDING_MS - now);
    if (w == r->d->share)
        return 0;
    r->d->share = (u8)w;
    return 1;
}

/* Reads and deals with at most DOC_REM_TURN messages of one server. 1: there is more. */
static int serve(Server *s, u16 *due)
{
    LkRaw raw;
    int i, rc = 0;

    lk_cl_flush(s->c);
    for (i = 0; i < DOC_REM_TURN; i++) {
        rc = lk_cl_next(s->c, &raw);
        if (rc <= 0)
            break;
        rc = came(s, &raw);
        if (rc == GE_BUSY) {            /* an editor is at it: later */
            sooner(due, 20);
            return 0;
        }
        lk_cl_done(s->c);
        if (rc < 0) {
            s->c->state = LK_CL_OVER;
            s->c->rc = (i16)rc;
            break;
        }
    }
    if (s->c->state == LK_CL_OVER) {
        link_over(s);
        return 1;
    }
#ifdef GUS_DOS
    sooner(due, 50);
#else
    if (i < DOC_REM_TURN && !s->waked)
        s->waked = (u8)(os_wake_add(os_net_fd(s->c->net)) == GE_OK);
    if (!s->waked || s->c->first != NULL)
        sooner(due, 50);                /* no place there; or it goes out slowly */
#endif
    if (!s->up)
        sooner(due, 1000);
    return i == DOC_REM_TURN;
}

static void unwake(Server *s)
{
#ifndef GUS_DOS
    if (s->waked)
        os_wake_remove(os_net_fd(s->c->net));
#endif
    s->waked = 0;
}

#ifndef GUS_DOS
void doc_rem_woken(void)
{
    Server *s;

    for (s = servers; s != NULL; s = s->next)
        unwake(s);
}
#endif

/* ================= files ================= */

/* The next line of a small text file, its words parted by NULs. */
typedef struct Lines {
    OsFile f;
    IoRd r;
    u8 buf[256];
    char line[GUS_PATH_MAX + 60];
} Lines;

static Lines *lines_open(const char *path)
{
    const OsFile f = os_open(path, OS_RD);
    Lines *l;

    if (f < 0)
        return NULL;
    l = (Lines *)mem_palloc(sizeof *l);
    if (l == NULL) {
        os_close(f);
        return NULL;
    }
    l->f = f;
    io_rd_file(&l->r, f, l->buf, sizeof l->buf);
    return l;
}

static int lines_next(Lines *l)
{
    int more;

    return io_get_line(&l->r, l->line, sizeof l->line, &more) >= 0;
}

static void lines_close(Lines *l)
{
    os_close(l->f);
    mem_pfree(l);
}

/* Cuts off the first word, which ends at c; returns what follows. */
static char *word_end(char *p, int c)
{
    char *q = strchr(p, c);

    if (q == NULL)
        return p + strlen(p);
    *q = '\0';
    return q + 1;
}

/* A number of at most `most` digits; *p goes behind it and the blank after it.
 * (strtoul() would bring tables of its library into the resident part on DOS.) */
static u32 number(char **p, int base, int most)
{
    u32 v = 0;
    int c;

    for (; most > 0 && **p; most--, ++*p) {
        c = **p | 0x20;                 /* digits have that bit */
        c = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 99;
        if (c >= base)
            break;
        v = v * (u16)base + (u16)c;
    }
    *p += **p == ' ';
    return v;
}

static void store_read(u8 *store, char *p)
{
    int i;

    for (i = 0; i < 8; i++)
        store[i] = (u8)number(&p, 16, 2);
}

static void store_text(char *buf, const u8 *store)
{
    int i;

    for (i = 0; i < 8; i++)
        gus_fmt(buf + 2 * i, 3, "%02x", store[i]);
}

/* Writes a file so that a power cut leaves the old one or the new one whole. */
static int write_whole(const char *path, const char *text)
{
    char tmp[GUS_PATH_MAX];
    const u16 n = (u16)strlen(text);
    OsFile f;
    int rc;

    (void)gus_strlcpy(tmp, path, sizeof tmp);
    tmp[strlen(tmp) - 1] = '_';
    f = os_open(tmp, OS_WR | OS_CREATE | OS_TRUNC);
    if (f < 0)
        return f;
    rc = os_write(f, text, n) == (i16)n ? os_sync(f) : GE_IO;
    if (os_close(f) != GE_OK && rc == GE_OK)
        rc = GE_IO;
    if (rc == GE_OK)
        rc = os_rename(tmp, path);
    if (rc != GE_OK)
        (void)os_remove(tmp);
    return rc;
}

/* Its lines are told apart by their first letters. */
#define LINK_TEXT 80
static const char GUS_CODE link_text[LINK_TEXT] =
    "%%gus link 1\nserver %s %s\nid %lu\nreplica %08lx\nepoch %lu\nrole %u\n";
#define LINK_MARK_N 11          /* so many bytes from the second on begin the first line */

/* A copy of it, which has an address (GUS_CODE). */
static const char *link_form(char buf[LINK_TEXT])
{
    u16 i;

    for (i = 0; i < LINK_TEXT; i++)
        buf[i] = link_text[i];
    return buf;
}

static int link_read(const char *doc, LinkFile *f)
{
    char path[GUS_PATH_MAX], form[LINK_TEXT];
    Lines *l;
    char *p, *q;
    int rc = os_path_sidecar(path, sizeof path, doc, 'k');

    memset(f, 0, sizeof *f);
    if (rc != GE_OK)
        return rc;
    l = lines_open(path);
    if (l == NULL)
        return GE_NOTFOUND;
    rc = lines_next(l) && strncmp(l->line, link_form(form) + 1, LINK_MARK_N - 1) == 0
             ? GE_OK : GE_FORMAT;
    if (rc == GE_OK && strcmp(l->line + LINK_MARK_N - 1, "1") != 0)
        rc = GE_VERSION;
    while (rc == GE_OK && lines_next(l)) {
        p = word_end(l->line, ' ');
        switch (l->line[0]) {
        case 's':
            q = word_end(p, ' ');
            (void)gus_strlcpy(f->server, p, sizeof f->server);
            store_read(f->store, q);
            break;
        case 'i':
            f->no = number(&p, 10, 10);
            break;
        case 'e':
            f->epoch = number(&p, 10, 10);
            break;
        case 'n':
            (void)gus_strlcpy(f->name, p, sizeof f->name);
            break;
        case 'r':
            if (l->line[1] == 'e')
                f->replica = number(&p, 16, 8);
            else
                f->role = (u8)number(&p, 10, 1);
            break;
        case 'p':
            f->part = 1;
            f->rev = number(&p, 10, 10);
            f->crc = number(&p, 16, 8);
            f->bytes = number(&p, 10, 10);
            break;
        }
    }
    lines_close(l);
    return rc == GE_OK && (f->server[0] == '\0' || f->no == 0) ? GE_FORMAT : rc;
}

static int link_write(const char *doc, const LinkFile *f)
{
    char path[GUS_PATH_MAX], store[17], text[320], form[LINK_TEXT];
    u16 n;
    int rc = os_path_sidecar(path, sizeof path, doc, 'k');

    if (rc != GE_OK)
        return rc;
    store_text(store, f->store);
    n = gus_fmt(text, sizeof text,
                link_form(form), f->server, store, (unsigned long)f->no,
                (unsigned long)f->replica, (unsigned long)f->epoch,
                (unsigned)f->role);
    if (f->name[0])
        n = (u16)(n + gus_fmt(text + n, (u16)(sizeof text - n), "name %s\n",
                              f->name));
    if (f->part)
        (void)gus_fmt(text + n, (u16)(sizeof text - n), "part %lu %08lx %lu\n",
                      (unsigned long)f->rev, (unsigned long)f->crc,
                      (unsigned long)f->bytes);
    return write_whole(path, text);
}

/* The name of the part beside a document: .gw -> .gwt, .grf -> .grt. */
static int part_path(char *buf, u16 size, const char *doc)
{
    const u16 n = (u16)(os_path_ext(doc) - doc + 2);

    if (n + 2 > size)
        return GE_TOOBIG;
    memcpy(buf, doc, n);
    strcpy(buf + n, "t");
    return GE_OK;
}

/* The place of a document on the shelf of a server; its directories are made. */
static int shelf_path(char *buf, u16 size, const char *server, u32 no,
                      const char *ext)
{
    char dir[GUS_PATH_MAX], name[16];
    int rc = os_dir_data(dir, sizeof dir);

    if (rc == GE_OK)
        rc = os_path_join(buf, size, dir, os_names_83() ? "SHARED" : "shared");
    if (rc == GE_OK)
        rc = os_mkdir(buf);
    if (rc == GE_OK || rc == GE_EXISTS)
        rc = os_path_join(dir, sizeof dir, buf, server);
    if (rc == GE_OK)
        rc = os_mkdir(dir);
    gus_fmt(name, sizeof name, "%08lX.%s", (unsigned long)no, ext);
    return rc == GE_OK || rc == GE_EXISTS ? os_path_join(buf, size, dir, name) : rc;
}

/* ---- the file `servers` ----
 * In the settings directory, a line for each:
 *     NAME<tab>ADDRESS<tab>USER<tab>NUMBER
 * NAME is that of its directory on the shelf; USER is empty for who logs in by account;
 * NUMBER is that of its store in 16 hex digits. What may follow (P, step L12) is kept. */

static int servers_path(char *buf, u16 size)
{
    char dir[GUS_PATH_MAX];
    const int rc = os_dir_config(dir, sizeof dir);

    return rc == GE_OK ? os_path_join(buf, size, dir, "servers") : rc;
}

/* Looks for a line with this name, or if name is "" with s->addr, and fills s. */
static int server_read(Server *s, const char *name)
{
    char path[GUS_PATH_MAX];
    char *addr, *user, *no;
    Lines *l = NULL;
    int found = 0;

    if (servers_path(path, sizeof path) == GE_OK)
        l = lines_open(path);
    if (l == NULL)
        return GE_NOTFOUND;
    while (!found && lines_next(l)) {
        if (l->line[0] == '%' || l->line[0] == '\0')
            continue;
        addr = word_end(l->line, '\t');
        user = word_end(addr, '\t');
        no = word_end(user, '\t');
        (void)word_end(no, '\t');
        found = *name ? strcmp(l->line, name) == 0 : strcmp(addr, s->addr) == 0;
        if (!found)
            continue;
        (void)gus_strlcpy(s->name, l->line, sizeof s->name);
        (void)gus_strlcpy(s->addr, addr, sizeof s->addr);
        store_read(s->store, no);
        s->known = strlen(no) == 16;
    }
    lines_close(l);
    return found ? GE_OK : GE_NOTFOUND;
}

/* Adds it, or puts its address in the place of an old one. */
static int server_write(const Server *s)
{
    char path[GUS_PATH_MAX], line[DOC_REM_NAME + DOC_REM_ADDR + 24], store[17];
    Lines *l = NULL;
    char *text, *p;
    u16 n;
    int rc = servers_path(path, sizeof path);

    if (rc != GE_OK)
        return rc;
    text = (char *)mem_palloc(4096);
    if (text == NULL)
        return GE_NOMEM;
    n = gus_fmt(text, 4096, "%%gus servers 1\n");
    store_text(store, s->store);
    gus_fmt(line, sizeof line, "%s\t%s\t\t%s\n", s->name, s->addr, store);
    l = lines_open(path);
    while (l != NULL && lines_next(l)) {
        if (l->line[0] == '%')
            continue;
        p = strchr(l->line, '\t');
        if (p != NULL && strlen(s->name) == (u16)(p - l->line) &&
            strncmp(l->line, s->name, (u16)(p - l->line)) == 0)
            continue;
        if (n + strlen(l->line) + sizeof line + 2 > 4096) {
            rc = GE_TOOBIG;             /* rather than to lose the others */
            break;
        }
        n = (u16)(n + gus_fmt(text + n, (u16)(4096 - n), "%s\n", l->line));
    }
    if (l != NULL)
        lines_close(l);
    (void)gus_strlcpy(text + n, line, (u16)(4096 - n));
    if (rc == GE_OK)
        rc = write_whole(path, text);
    mem_pfree(text);
    return rc;
}

/* ================= servers and channels ================= */

static Server *server_new(const char *addr)
{
    Server *s;

    if (strlen(addr) >= sizeof s->addr)
        return NULL;
    s = (Server *)mem_pcalloc(sizeof *s);
    if (s == NULL)
        return NULL;
    (void)gus_strlcpy(s->addr, addr, sizeof s->addr);
    s->next = servers;
    servers = s;
    doc_rem_on = 1;
    return s;
}

/* The server of a link file. */
static Server *server_named(const char *name)
{
    Server *s, known;

    for (s = servers; s != NULL; s = s->next)
        if (strcmp(s->name, name) == 0)
            return s;
    memset(&known, 0, sizeof known);
    (void)server_read(&known, name);
    s = server_new(known.addr);
    if (s == NULL)
        return NULL;
    (void)gus_strlcpy(s->name, name, sizeof s->name);
    memcpy(s->store, known.store, sizeof s->store);
    s->known = known.known;
    if (known.addr[0] == '\0')
        s->refused = 1;                 /* nobody knows where it is */
    return s;
}

/* A new link has said who it is. Its name becomes that of a directory. */
static int server_known(Server *s)
{
    char base[DOC_REM_NAME];
    Server other;
    const u16 most = os_names_83() ? 8 : DOC_REM_NAME - 4;
    u16 i;

    if (s->known)
        return memcmp(s->store, s->c->store, sizeof s->store) == 0 ? GE_OK
                                                                   : GE_EXISTS;
    memcpy(s->store, s->c->store, sizeof s->store);
    s->known = 1;
    if (s->name[0])
        return server_write(s);
    for (i = 0; i < most && s->c->name[i]; i++)
        base[i] = (s->c->name[i] > 0 && s->c->name[i] < 127 &&  /* char is signed */
                   gus_isalnum(s->c->name[i])) || s->c->name[i] == '-'
                      ? s->c->name[i] : '_';
    base[i] = '\0';
    if (i == 0)
        (void)gus_strlcpy(base, "server", sizeof base);
    (void)gus_strlcpy(s->name, base, sizeof s->name);
    /* The same store at another address is the same shelf; another store is not. */
    for (i = 2; i < 100; i++) {
        memset(&other, 0, sizeof other);
        if (server_read(&other, s->name) != GE_OK ||
            memcmp(other.store, s->store, sizeof s->store) == 0)
            break;
        base[os_names_83() ? 6 : DOC_REM_NAME - 4] = '\0';
        gus_fmt(s->name, sizeof s->name, "%s%u", base, i);
    }
    return server_write(s);
}

static void channel_free(Server *s, int channel)
{
    s->chans &= ~(1UL << channel);
    if (s->c != NULL)
        lk_reader_open(&s->c->rd, channel, 0);
}

static int close_at(Server *s, int channel)
{
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.kind = LK_CLOSE;
    m.channel = (u8)channel;
    return lk_cl_send(s->c, &m);
}

/* Ours is the first CLOSE: the number stays taken until the answer. While OPEN is on
 * its way there may be nothing to close: came() sees to it then. */
static void channel_close(Rem *r)
{
    if (r->channel != 0 && r->state != R_ASKED && r->s->c != NULL)
        (void)close_at(r->s, r->channel);
    doc_pres_end(&r->pres, r->d);
    r->channel = 0;
    r->state = R_NONE;
}

static int ask_open(Rem *r, int flags, const Getter *g)
{
    const DocLink *l = r->d != NULL ? doc_link(r->d) : NULL;
    LkMsg m;
    LkOpen *o = &m.u.open;
    int i, rc;

    for (i = 1; i < LK_CHANNELS && (r->s->chans & (1UL << i)); i++)
        ;
    if (i == LK_CHANNELS)
        return GE_TOOBIG;
    memset(&m, 0, sizeof m);
    o->doc = r->f.no;
    o->replica = r->f.replica;
    o->epoch = r->f.epoch;
    o->flags = (u8)flags;
    o->window = LK_CL_WINDOW(r->s->c);
    if (l != NULL) {
        o->rev = l->srv_rev;
        o->seq = l->seq;
    }
    if (flags & LK_OPEN_PART) {
        o->copy_rev = r->f.rev;
        o->copy_crc = r->f.crc;
        o->offset = g->at;
    }
    r->channel = (u8)i;
    r->s->chans |= 1UL << i;
    lk_reader_open(&r->s->c->rd, i, 1);
    rc = say(r, &m, LK_OPEN);
    r->state = R_ASKED;
    return rc;
}

/* 2, 4, 8, 16 and 30 s, and up to 3 s more by chance, so that not all come at once. */
static void try_later(Server *s)
{
    u8 b[2];
    u32 ms = GUS_MIN(2000UL << GUS_MIN(s->tries, 4), 30000UL);

    if (os_random(b, sizeof b) >= 0)
        ms += gus_get16(b) % 3000U;
    if (s->tries < 100)
        s->tries++;
    s->next_at = os_ticks() + ms;
}

/* The link is gone: everybody works alone. */
static void link_over(Server *s)
{
    Rem *r;
    int n = 0;
    const int rc = s->c != NULL ? s->c->rc : GE_IO;
    const int out = rc == GE_PERM || rc == GE_VERSION || rc == GE_UNSUPPORTED ||
                    rc == GE_EXISTS;

    for (r = rems; r != NULL; r = r->next) {
        if (r->s != s)
            continue;
        doc_pres_end(&r->pres, r->d);
        r->channel = 0;
        r->to = r->retry = r->of = 0;
        r->state = R_NONE;
        if (r->d == NULL) {
            if (get != NULL && get->rc == GE_BUSY)
                get->rc = rc == GE_OK || rc == GE_EOF ? GE_IO : rc;
            continue;
        }
        r->first = 0;                   /* he works: no box when it is back */
        if (doc_link(r->d) != NULL)
            doc_link_down(r->d);
        n++;
    }
    if (get != NULL && get->s == s && get->rc == GE_BUSY)
        get->rc = rc == GE_OK || rc == GE_EOF ? GE_IO : rc;
    if (out && n > 0 && !s->refused)
        told(DOC_RT_REFUSED, s, NULL, rc, 0, 0);
    else if (n > 0 && !s->said && !offline)
        told(DOC_RT_DOWN, s, NULL, rc, 0, 0);
    s->said = 1;
    s->refused = (u8)(s->refused || out);
    if (s->c != NULL) {
        unwake(s);
        lk_cl_close(s->c, offline);
    }
    s->c = NULL;
    s->chans = 0;
    s->up = s->back = 0;
    s->sent = s->came = 0;
    try_later(s);
}

static void connect_to(Server *s)
{
    const int rc = lk_cl_open(&s->c, s->addr);

    if (rc == GE_OK)
        return;
    s->c = NULL;
    if (get != NULL && get->s == s && get->rc == GE_BUSY)
        get->rc = rc;
    link_over(s);
}

static void is_up(Server *s)
{
    const int rc = server_known(s);

    if (rc == GE_EXISTS) {              /* another store is at that address now */
        s->c->state = LK_CL_OVER;
        s->c->rc = GE_EXISTS;
        link_over(s);
        return;
    }
    s->up = 1;
    s->back = s->said;
    s->tries = s->said = 0;
}

/* ================= attaching ================= */

/* The document that was just opened gets its DocLink, whether the server is there or
 * not: from now on what the user does is kept for it. What he did before, and the server
 * does not have, is found in the journal. */
static void attach(Rem *r)
{
    Doc *d = r->d;
    int rc;

    r->fresh = 0;
    rc = doc_link_resume(d, &link_host, r);
    if (rc == GE_NOTFOUND && r->f.part && !doc_modified(d))
        rc = doc_link_open(d, &link_host, r, r->f.rev, r->seq);
    if (rc == GE_NOTFOUND) {            /* nobody knows what revision it is */
        r->lost = 1;
        return;
    }
    if (rc == GE_OK && r->f.part) {
        /* Only what is on the disk may take the place of that line. */
        rc = doc_flush(d);
        r->f.part = (u8)(rc != GE_OK);
        if (rc == GE_OK)
            rc = link_write(doc_path(d), &r->f);
    }
    if (doc_link(d) != NULL) {
        doc_link_down(d);
        return;
    }
    r->state = R_SHUT;
    told(DOC_RT_ALONE, r->s, r, rc, 0, 0);
}

/* The server does not serve it, or not any more: the work goes on without it. It is asked
 * again soon if that can pass, and else when there is another connection. */
static void not_served(Rem *r, int rc)
{
    r->channel = 0;
    r->state = R_SHUT;
    r->of = 0;
    r->first = 0;                       /* he works: no box any more */
    r->retry = (u8)(rc != GE_PERM && rc != GE_NOTFOUND);
    r->retry_at = os_ticks() + RETRY_MS;
    if (doc_link(r->d) != NULL)
        doc_link_down(r->d);
    if (!r->shut)
        told(DOC_RT_SHUT, r->s, r, rc, 0, 0);
    r->shut = 1;
}

/* It is at the server again. */
static void go_live(Rem *r, u32 rev)
{
    DocLink *l = doc_link(r->d);

    r->sent = (u32)l->buf.n + l->fly.n;
    r->from = r->at = l->srv_rev;
    r->to = GUS_MAX(rev, l->srv_rev);
    if (r->to == 0)
        r->to = r->from = 1;            /* 0 says: nothing is coming */
    r->state = R_LIVE;
    doc_pres_join(r->pres, r->d);
    r->retry = r->of = 0;
    if (r->shut)
        told(DOC_RT_SERVED, r->s, r, 0, 0, 0);
    r->shut = 0;
    doc_link_up(r->d);
}

/* ---- a new copy in the place of one that is lost ---- */

static int part_path(char *buf, u16 size, const char *doc);

/* The Getter for it. Its Rem has the channel, and the other one keeps the document. */
static int swap_begin(Rem *old)
{
    char path[GUS_PATH_MAX];
    Getter *g = (Getter *)mem_pcalloc(sizeof *g);
    Rem *r = (Rem *)mem_pcalloc(sizeof *r);
    int rc = g == NULL || r == NULL ? GE_NOMEM : GE_OK;

    if (rc == GE_OK)
        rc = part_path(path, sizeof path, doc_path(old->d));
    if (rc == GE_OK) {
        g->f = os_open(path, OS_RDWR | OS_CREATE | OS_TRUNC);
        rc = g->f < 0 ? g->f : GE_OK;
    }
    if (rc != GE_OK) {
        mem_pfree(g);
        mem_pfree(r);
        return rc;
    }
    r->s = old->s;
    r->f = old->f;
    r->f.part = 0;
    if (old->replica != 0)
        r->f.replica = old->replica;
    r->next = rems;
    rems = r;
    g->r = r;
    g->s = r->s;
    g->no = r->f.no;
    g->swap = 1;
    g->rc = GE_BUSY;
    g->said_at = os_ticks();
    (void)gus_strlcpy(g->path, doc_path(old->d), sizeof g->path);
    (void)gus_strlcpy(g->show, os_path_base(g->path), sizeof g->show);
    get = g;
    return GE_OK;
}

static Rem *swap_old(const Getter *g)
{
    Rem *r;

    for (r = rems; r != NULL; r = r->next)
        if (r->lost && r->d != NULL && r->s == g->s && r->f.no == g->no)
            return r;
    return NULL;
}

/* Not for now: the old copy stays what it is. */
static void swap_later(Rem *r)
{
    r->retry = 1;
    r->retry_at = os_ticks() + RETRY_MS;
}

/* The server has nothing to join it to, and a first copy comes on this channel: that goes
 * to a Rem of its own. NULL: there is no place for it now. */
static Rem *parted(Rem *r, const LkOpened *o)
{
    const DocLink *l = doc_link(r->d);

    r->lost = 1;
    r->retry = r->of = 0;
    r->why = o->then;
    /* Else there can be words in this copy that are nowhere else, his own or others',
     * though the server had taken them. */
    r->same = (u8)(o->then == LK_THEN_UNKNOWN && o->epoch == r->f.epoch &&
                   o->rev >= l->srv_rev);
    if (get != NULL || swap_begin(r) != GE_OK) {
        if (get == NULL)
            swap_later(r);
        r->state = R_READY;
        channel_close(r);
        return NULL;
    }
    get->r->channel = r->channel;
    get->r->slot = r->slot;
    get->r->state = R_ASKED;
    r->channel = 0;
    r->state = R_NONE;
    return get->r;
}

/* The answer to OPEN. */
static int opened(Rem *r, const LkOpened *o)
{
    Getter *g = get != NULL && get->r == r ? get : NULL;
    LinkFile now;
    int rc;

    if (r->state != R_ASKED)
        return GE_FORMAT;
    if (o->status != 0) {
        rc = LK_RC(o->status);
        channel_free(r->s, r->channel);
        if (g == NULL) {
            not_served(r, rc);
        } else {
            r->channel = 0;
            r->state = R_SHUT;
            g->rc = rc;
        }
        return GE_OK;
    }
    if (o->then == LK_THEN_PUT || (g != NULL) != (r->d == NULL))
        return GE_FORMAT;
    r->slot = o->slot;
    if (r->d != NULL && o->then == LK_THEN_CATCHUP) {
        if (o->rev < doc_link(r->d)->srv_rev) {
            r->state = R_READY;         /* it is not what it was, and does not know */
            channel_close(r);
            r->lost = 1;
            r->why = LK_THEN_LOST;
            return GE_OK;
        }
        if (r->f.replica != o->replica || r->f.epoch != o->epoch) {
            /* On the disk before he is told that we go on with it: with what comes now
             * and the epoch of before this copy would count as lost. */
            now = r->f;
            now.replica = o->replica;
            now.epoch = o->epoch;
            now.role = o->role;
            rc = link_write(doc_path(r->d), &now);
            if (rc != GE_OK) {
                r->state = R_READY;
                channel_close(r);
                not_served(r, rc);
                return GE_OK;
            }
            r->f = now;
        }
        r->f.role = o->role;
        go_live(r, o->rev);
        return GE_OK;
    }
    if (o->then == LK_THEN_CATCHUP)
        return GE_FORMAT;
    if (r->d != NULL) {
        r->replica = o->replica;
        r = parted(r, o);
        if (r == NULL)
            return GE_OK;
        g = get;
    }
    r->f.role = o->role;
    r->f.replica = o->replica;
    r->f.epoch = o->epoch;
    r->seq = o->seq;
    r->to = o->rev;
    r->state = R_COPY;
    g->size = o->size;
    if (o->offset != g->at || o->offset > o->size) {
        if (o->offset != 0)
            return GE_FORMAT;
        g->at = g->crc = 0;
        rc = os_truncate(g->f, 0);
        if (rc == GE_OK && os_seek(g->f, 0, OS_SEEK_SET) < 0)
            rc = GE_IO;
        if (rc != GE_OK) {
            g->rc = rc;
            return GE_OK;
        }
    }
    g->noted = g->at;
    g->window = LK_CL_WINDOW(r->s->c);
    r->f.part = 1;
    r->f.rev = o->copy_rev;
    r->f.crc = o->copy_crc;
    r->f.bytes = g->at;
    rc = g->swap ? GE_OK : link_write(g->path, &r->f);
    if (rc != GE_OK)
        g->rc = rc;
    return GE_OK;
}

/* ================= the first copy ================= */

/* What has come so far is on the disk, and the link file says how much that is. */
static int note_part(Getter *g)
{
    int rc = os_sync(g->f);

    if (rc != GE_OK || g->at == g->noted)
        return rc;
    g->r->f.bytes = g->noted = g->at;
    return g->swap ? GE_OK : link_write(g->path, &g->r->f);
}

/* All is there: it gets its name. */
static int is_whole(Getter *g, const LkMsg *m)
{
    Rem *r = g->r;
    char part[GUS_PATH_MAX];
    int rc;

    if (g->at != m->u.whole.size || g->at != g->size || g->crc != m->u.whole.crc ||
        g->crc != r->f.crc || m->u.whole.rev != r->f.rev) {
        /* What was kept of an earlier try was not what it seemed to be. */
        channel_close(r);
        (void)os_truncate(g->f, 0);
        (void)os_seek(g->f, 0, OS_SEEK_SET);
        r->f.part = 0;
        g->at = g->noted = g->crc = 0;
        if (!g->swap)
            (void)link_write(g->path, &r->f);
        if (g->again++)
            return GE_FORMAT;
        return ask_open(r, LK_OPEN_NEW, g);
    }
    rc = note_part(g);
    (void)os_close(g->f);
    g->f = -1;
    if (g->swap) {                      /* it waits until the old one is put aside */
        if (rc == GE_OK)
            r->state = R_READY;
        return rc;
    }
    /* What is left of a copy that went is no history of this one. */
    if (os_path_sidecar(part, sizeof part, g->path, 'j') == GE_OK)
        (void)os_remove(part);
    if (rc == GE_OK)
        rc = part_path(part, sizeof part, g->path);
    if (rc == GE_OK)
        rc = os_rename(part, g->path);
    if (rc == GE_OK)
        r->state = R_READY;
    return rc;
}

/* SNAP and SNAP_END. What goes wrong here is no fault of the link. */
static int piece(Rem *r, const LkMsg *m)
{
    Getter *g = get;
    LkMsg out;
    u16 n;
    int rc = GE_OK;

    if (g == NULL || g->r != r || r->state != R_COPY || g->rc != GE_BUSY)
        return GE_OK;                   /* it was given up */
    if (m->kind == LK_SNAP_END) {
        rc = is_whole(g, m);
        if (rc != GE_OK || r->state == R_READY)
            g->rc = rc;
        return GE_OK;
    }
    n = m->u.bytes.n;
    if (n > g->window || g->at + n > g->size)
        return GE_FORMAT;
    if (os_write(g->f, m->u.bytes.p, n) != (i16)n)
        rc = GE_IO;
    g->crc = gus_crc32(g->crc, m->u.bytes.p, n);
    g->at += n;
    g->window -= n;
    if (rc == GE_OK && g->at - g->noted >= PART_BYTES)
        rc = note_part(g);
    if (rc == GE_OK && g->window <= LK_CL_WINDOW(r->s->c) / 2) {
        memset(&out, 0, sizeof out);
        out.u.number = LK_CL_WINDOW(r->s->c) - g->window;
        g->window += out.u.number;
        rc = say(r, &out, LK_WINDOW);
    }
    if (rc != GE_OK)
        g->rc = rc;
    return GE_OK;
}

/* Opens the part, reads what is there of it, and asks for the document. */
static int ask_copy(Getter *g)
{
    LinkFile f;
    char part[GUS_PATH_MAX];
    u32 left;
    u8 *buf;
    i16 n = 0;
    Rem *r = g->r;
    int rc;

    if (g->swap)
        return ask_open(r, LK_OPEN_NEW, g);
    rc = part_path(part, sizeof part, g->path);
    if (rc != GE_OK)
        return rc;
    if (link_read(g->path, &f) == GE_OK && f.no == r->f.no &&
        memcmp(f.store, r->f.store, sizeof f.store) == 0)
        r->f = f;
    g->f = os_open(part, OS_RDWR | OS_CREATE | (r->f.part ? 0 : OS_TRUNC));
    if (g->f < 0)
        return g->f;
    if (r->f.part) {
        buf = (u8 *)mem_palloc(4096);
        if (buf == NULL)
            return GE_NOMEM;
        for (left = r->f.bytes; left > 0; left -= (u32)n) {
            n = os_read(g->f, buf, (u16)GUS_MIN(left, 4096UL));
            if (n <= 0)
                break;
            g->crc = gus_crc32(g->crc, buf, (u16)n);
            g->at += (u32)n;
        }
        mem_pfree(buf);
        if (left > 0)
            g->at = g->crc = 0;         /* it is not there: from the beginning */
        /* Behind it can be more, which never got as far as the link file. */
        rc = os_truncate(g->f, g->at);
        if (rc == GE_OK && os_seek(g->f, (i32)g->at, OS_SEEK_SET) < 0)
            rc = GE_IO;
        if (rc != GE_OK)
            return rc;
    }
    return ask_open(r, LK_OPEN_NEW | (g->at > 0 ? LK_OPEN_PART : 0), g);
}

/* The server is known: where the document lies, and whether it is there. */
static int get_place(Getter *g)
{
    OsStat st;
    Rem *r;
    int rc = shelf_path(g->path, sizeof g->path, g->s->name, g->no, g->ext);

    if (rc != GE_OK)
        return rc;
    (void)gus_strlcpy(g->show, os_path_base(g->path), sizeof g->show);
    if (os_stat(g->path, &st) == GE_OK)
        return GE_OK;
    r = (Rem *)mem_pcalloc(sizeof *r);
    if (r == NULL)
        return GE_NOMEM;
    r->s = g->s;
    r->f.no = g->no;
    (void)gus_strlcpy(r->f.server, g->s->name, sizeof r->f.server);
    memcpy(r->f.store, g->s->store, sizeof r->f.store);
    r->next = rems;
    rems = r;
    g->r = r;
    return GE_BUSY;
}

/* The next step of what is being fetched. */
static void get_on(Getter *g)
{
    int rc = GE_BUSY;

    if (!g->s->up)
        return;
    if (g->path[0] == '\0')
        rc = get_place(g);
    if (rc == GE_BUSY && g->r != NULL && g->r->state == R_NONE) {
        rc = ask_copy(g);
        if (rc == GE_OK)
            rc = GE_BUSY;
    }
    g->rc = rc;
}

static int get_begin(Server *s, u32 no, const char *ext)
{
    int rc = GE_BUSY;

    get = (Getter *)mem_pcalloc(sizeof *get);
    if (get == NULL)
        return GE_NOMEM;
    get->s = s;
    get->no = no;
    get->f = -1;
    get->rc = GE_BUSY;
    (void)gus_strlcpy(get->ext, ext, sizeof get->ext);
    gus_fmt(get->show, sizeof get->show, "%08lX.%s", (unsigned long)no, ext);
    if (s->known) {
        rc = get_place(get);
        get->rc = rc;
    }
    if (rc != GE_BUSY)
        return GE_OK;
    offline = 0;                        /* he asks for something that is there */
    if (s->refused && s->addr[0]) {
        s->refused = 0;
        s->tries = 0;
    }
    if (s->c == NULL) {
        s->next_at = os_ticks();
        connect_to(s);
    }
    return GE_OK;
}

int doc_rem_get(const char *addr, u32 no, const char *ext)
{
    Server *s, known;
    u16 n = (u16)strlen(ext);

    if (get != NULL && get->swap && !get->taken)
        doc_rem_get_end();              /* that can begin again */
    if (get != NULL)
        return GE_BUSY;
    if (no == 0 || n < 2 || n > 3 || strlen(addr) >= sizeof s->addr)
        return GE_RANGE;
    for (s = servers; s != NULL && strcmp(s->addr, addr) != 0; s = s->next)
        ;
    if (s == NULL) {
        memset(&known, 0, sizeof known);
        (void)gus_strlcpy(known.addr, addr, sizeof known.addr);
        s = server_read(&known, "") == GE_OK ? server_named(known.name)
                                             : server_new(addr);
        if (s == NULL)
            return GE_NOMEM;
    }
    return get_begin(s, no, ext);
}

int doc_rem_got(DocRemGet *g)
{
    memset(g, 0, sizeof *g);
    g->server = g->name = "";
    if (get == NULL || get->swap)
        return GE_NOTFOUND;
    g->server = get->s->name;
    g->name = get->show;
    g->done = get->at;
    g->size = get->size;
    g->part = get->done;
    g->of = get->of;
    (void)gus_strlcpy(g->path, get->path, sizeof g->path);
    return get->rc;
}

static void rem_free(Rem *r)
{
    Rem **at;

    for (at = &rems; *at != r; at = &(*at)->next)
        ;
    *at = r->next;
    if (get != NULL && get->r == r)
        get->r = NULL;
    doc_pres_end(&r->pres, r->d);
    mem_pfree(r);
}

/* Not a byte has come: nothing stays on the shelf. */
static void get_nothing(const Getter *g)
{
    char path[GUS_PATH_MAX];

    if (part_path(path, sizeof path, g->path) == GE_OK)
        (void)os_remove(path);
    if (os_path_sidecar(path, sizeof path, g->path, 'k') == GE_OK)
        (void)os_remove(path);
}

void doc_rem_get_end(void)
{
    char path[GUS_PATH_MAX];
    Getter *g = get;

    if (g == NULL)
        return;
    get = NULL;
    if (g->swap) {                      /* only the part is there of it */
        if (g->f >= 0)
            (void)os_close(g->f);
        if (part_path(path, sizeof path, g->path) == GE_OK)
            (void)os_remove(path);
    } else if (g->f >= 0) {
        if (g->r != NULL && g->r->f.part)
            (void)note_part(g);
        (void)os_close(g->f);
        if (g->at == 0)
            get_nothing(g);
    }
    if (g->r != NULL && g->r->d == NULL) {
        channel_close(g->r);
        rem_free(g->r);
    }
    mem_pfree(g);
}

/* ================= documents come and go ================= */

static void doc_opened(Doc *d)
{
    LinkFile f;
    Rem *r = get != NULL && !get->swap && get->r != NULL && get->r->d == NULL &&
             get->r->state == R_READY && strcmp(get->path, doc_path(d)) == 0
                 ? get->r : NULL;

    if (r == NULL) {
        if (link_read(doc_path(d), &f) != GE_OK)
            return;
        r = (Rem *)mem_pcalloc(sizeof *r);
        if (r == NULL)
            return;
        r->f = f;
        r->s = server_named(f.server);
        if (r->s == NULL) {
            mem_pfree(r);
            return;
        }
        r->next = rems;
        rems = r;
        if (r->s->c == NULL && r->s->tries == 0)
            r->s->next_at = os_ticks();
    }
    r->d = d;
    r->fresh = r->first = 1;
    d->share = DOC_R_OFFLINE;
    doc_rem_on = 1;
}

/* The last changes get some time to arrive; then the copy is saved, so that it lies on
 * the shelf as it was left. */
static void doc_closing(Doc *d, int drop)
{
    const u32 since = os_ticks();
    DocLink *l = doc_link(d);
    Rem *r;
    u16 due;
    u32 rev;
    int clean;

    for (r = rems; r != NULL && r->d != d; r = r->next)
        ;
    if (r == NULL)
        return;
    if (r->lost && get != NULL && get->swap && !get->taken && swap_old(get) == r)
        doc_rem_get_end();              /* begun again when it is opened again */
    if (l != NULL && r->s != NULL) {
        while (r->state == R_LIVE && !drop && !working &&
               (l->state == DOC_S_WAITING || l->state == DOC_S_RESYNC ||
                (l->state == DOC_S_SYNCED && l->buf.n > 0)) &&
               os_ticks() - since < CLOSE_MS) {
            doc_link_send(d);
            if (r->s->c == NULL)
                break;
            if (!serve(r->s, &due))
                doc_rem_wait(50);
        }
        /* Else its journal has what the server does not, and keeps it. */
        clean = !r->lost && l->state != DOC_S_LOST && l->state != DOC_S_MERGE &&
            l->buf.n + l->fly.n == 0 && l->rest_off == 0;
        rev = l->srv_rev;
        doc_link_close(d);
        /* doc_modified() is only what he did himself, and what nobody saved is cut
         * off the journal at closing. */
        if (!drop && (d->ops_since > 0 || doc_modified(d)))
            (void)doc_save(d);
        /* Behind the last version, where it stays when the journal is made smaller. */
        if (!drop && clean)
            (void)jr_server(&d->j, d->rev, d->clock, d->author, JRS_CLEAN, 1, rev,
                            0, 0);
        channel_close(r);
    }
    /* Who keeps no history has no journal after closing; but only that says what revision
     * this is. So the least there can be is kept. */
    if (d->hist_max == 0)
        doc_history_limit(d, 1);
    d->share = 0;
    rem_free(r);
}

static const DocRemote remote = { doc_opened, doc_closing };

/* ================= put aside ================= */

/* The server is back, and another document of it still joins: first he is told of that,
 * as the message of what is put aside must not be wiped off the line. */
static int others_join(const Rem *r)
{
    const Rem *o;

    if (r->s->back)
        for (o = rems; o != NULL; o = o->next)
            if (o->s == r->s && o->d != NULL && !o->lost && o->state != R_SHUT)
                return 1;
    return 0;
}

Doc *doc_rem_lost(void)
{
    Rem *r;

    if (get == NULL || !get->swap || get->taken || get->rc != GE_OK)
        return NULL;
    r = swap_old(get);
    return r != NULL && !r->fresh && !others_join(r) ? r->d : NULL;
}

static Rem *rem_of(const Doc *d)
{
    Rem *r;

    for (r = rems; r != NULL && (r->d != d || r->s == NULL); r = r->next)
        ;
    return r;
}

int doc_rem_why(Doc *d)
{
    const Rem *r = rem_of(d);

    return r == NULL || (r->why != LK_THEN_LOST && r->why != LK_THEN_UNKNOWN) ? 0
        : r->why;
}

/* The copy is going, one way or the other. */
static void swap_taken(Rem *r)
{
    r->s->back = 0;
    if (get != NULL && get->swap && swap_old(get) == r)
        get->taken = 1;
}

int doc_rem_has(const char *path)
{
    const Doc *d;

    for (d = doc_list; d != NULL && strcmp(d->path, path) != 0; d = d->next)
        ;
    return d != NULL;
}

int doc_rem_renew(Doc *d)
{
    const DocLink *l = doc_link(d);
    Rem *r = rem_of(d);

    if (r == NULL || l == NULL ||
        !(r->copied == d->rev + 1 ||
          (r->same && l->state != DOC_S_LOST && l->buf.n + l->fly.n == 0 &&
           l->rest_off == 0)))
        return 0;
    swap_taken(r);
    return 1;
}

void doc_rem_aside(Doc *d)
{
    Rem *r = rem_of(d);

    if (r == NULL)
        return;
    swap_taken(r);
    doc_link_close(d);
    channel_close(r);
    r->s = NULL;
    r->lost = 0;
    d->share = DOC_R_COPY;
}

int doc_rem_fetch(void)
{
    char path[GUS_PATH_MAX];
    Getter *g = get;
    int rc;

    if (g == NULL || !g->swap || g->rc != GE_OK)
        return GE_NOTFOUND;
    if (doc_rem_has(g->path))
        return GE_EXISTS;               /* it was not saved elsewhere */
    /* The journal goes first: a copy without one is put aside again when the power fails
     * now, and is never taken for what it is not. The link file is the last, since its
     * line `part` says that the document is that revision. */
    rc = os_path_sidecar(path, sizeof path, g->path, 'j');
    if (rc == GE_OK) {
        rc = os_remove(path);
        rc = rc == GE_NOTFOUND ? GE_OK : rc;
    }
    if (rc == GE_OK)
        rc = part_path(path, sizeof path, g->path);
    if (rc == GE_OK)
        rc = os_rename(path, g->path);
    if (rc == GE_OK) {
        g->swap = 0;
        rc = link_write(g->path, &g->r->f);
    }
    return rc;
}

/* ================= the slice ================= */

/* Whether anybody wants a link with it. */
static int wanted(const Server *s)
{
    const Rem *r;

    if (get != NULL && get->s == s && get->rc == GE_BUSY)
        return 1;
    for (r = rems; r != NULL; r = r->next)
        if (r->s == s && r->state != R_SHUT)
            return 1;
    return 0;
}

static void open_all(Server *s, u32 now)
{
    Rem *r;

    for (r = rems; r != NULL; r = r->next) {
        if (r->s != s || r->d == NULL || r->fresh)
            continue;
        if (r->state == R_SHUT && r->retry && (i32)(now - r->retry_at) >= 0) {
            r->retry = 0;
            r->state = R_NONE;
        }
        if (r->state != R_NONE)
            continue;
        if (r->lost) {
            if (get == NULL && (!r->retry || (i32)(now - r->retry_at) >= 0)) {
                r->retry = 0;
                if (swap_begin(r) != GE_OK)
                    swap_later(r);
            }
        } else if (doc_link(r->d) != NULL) {
            (void)ask_open(r, 0, NULL);
        }
    }
}

int doc_rem_idle(u16 *due)
{
    const u32 now = os_ticks();
    Server *s;
    Rem *r;
    int more = 0;

    *due = 0;
    if (working || doc_busy)
        return 0;
    working = 1;
    for (r = rems; r != NULL; r = r->next)
        if (r->fresh) {
            const int ready = r->state == R_READY;

            attach(r);
            if (ready && doc_link(r->d) != NULL)
                go_live(r, r->to);
            more = 1;
        }
    for (s = servers; s != NULL; s = s->next) {
        if (s->c == NULL) {
            if (s->refused && !s->said && wanted(s)) {
                s->said = 1;            /* no line in `servers` names it */
                told(DOC_RT_REFUSED, s, NULL, GE_NOTFOUND, 0, 0);
            }
            if (offline || s->refused || !wanted(s))
                continue;
            if ((i32)(now - s->next_at) < 0) {
                sooner(due, s->next_at - now);
                continue;
            }
            connect_to(s);
            if (s->c == NULL) {
                sooner(due, s->next_at - now);
                more = 1;
                continue;
            }
        }
        more |= serve(s, due);
        if (s->c != NULL && !s->up && s->c->state == LK_CL_UP)
            is_up(s);
        if (s->up)
            open_all(s, now);
    }
    if (get != NULL && get->rc == GE_BUSY)
        get_on(get);
    if (get != NULL && get->swap && !get->taken && get->rc != GE_OK &&
        get->rc != GE_BUSY) {
        r = swap_old(get);
        if (r != NULL && r->s->up)      /* else with the next connection */
            swap_later(r);
        doc_rem_get_end();
        more = 1;
    }
    for (r = rems; r != NULL; r = r->next) {
        if (r->d != NULL)
            more |= look(r, now, due);
        if (r->retry)
            sooner(due, 1000);
    }
    working = 0;
    return more;
}

void doc_rem_wait(u16 ms)
{
    OsNetWait w[4];
    const Server *s;
    u16 n = 0;

    for (s = servers; s != NULL && n < GUS_COUNT(w); s = s->next)
        if (s->c != NULL) {
            w[n].net = s->c->net;
            w[n++].want = (u8)(OS_NET_READ |
                               (s->c->first != NULL ? OS_NET_WRITE : 0));
        }
    if (n == 0 || os_net_wait(w, n, ms) < 0)
        os_sleep(ms);
}

int doc_rem_joining(const char **name, u32 *a, u32 *b)
{
    const DocLink *l;
    const Rem *r;

    for (r = rems; r != NULL; r = r->next) {
        if (!r->first || r->d == NULL || (l = doc_link(r->d)) == NULL)
            continue;
        *name = name_of(r);
        if (r->state == R_ASKED && r->of != 0) {
            *a = r->done;
            *b = r->of;
            return 2;
        }
        if (r->state != R_LIVE ||
            (l->state != DOC_S_RESYNC && l->state != DOC_S_MERGE))
            continue;
        *b = r->to - r->from;
        *a = come(r);
        return 1;
    }
    return 0;
}

void doc_rem_offline(int on)
{
    Server *s;

    offline = (u8)(on != 0);
    for (s = servers; s != NULL; s = s->next) {
        if (on && s->c != NULL)
            link_over(s);
        s->said = 1;
        s->tries = 0;
        s->next_at = os_ticks();
        if (!on && s->addr[0])
            s->refused = 0;
    }
}

int doc_rem_is_offline(void)
{
    return offline;
}

void doc_rem_begin(const DocRemHost *h)
{
    host = h;
    doc_remote_set(&remote);
}

void doc_rem_end(void)
{
    Server *s;

    doc_rem_get_end();
    while (rems != NULL) {
        if (rems->d != NULL)
            rems->d->share = 0;
        rem_free(rems);
    }
    while ((s = servers) != NULL) {
        servers = s->next;
        if (s->c != NULL)
            unwake(s);
        lk_cl_close(s->c, 1);
        mem_pfree(s);
    }
    doc_remote_set(NULL);
    host = NULL;
    doc_rem_on = offline = 0;
}
