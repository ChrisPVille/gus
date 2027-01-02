/* t_xf.h -- several people change one document: a server and its clients in one
 * process, without a line between them (docs/phase3/transform.md, 6). Each has a
 * model of its own and runs the code of doclink.c or docserv.c unchanged; a message
 * lies in a queue until a step of the session takes it out. A session is made from
 * four numbers and is the same on all machines. */
#ifndef T_XF_H
#define T_XF_H

#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusio.h"
#include "gusdoc.h"
#include "doc_int.h"
#include "doclink.h"
#include "gtest.h"
#ifdef GUS_DOS
#include "docserv.c"                  /* no part of the program there */
#endif

#define XF_CLIENTS 5

/* ================= numbers ================= */

static u32 xf_state = 1;

static u32 xf_next(void)
{
    xf_state ^= (xf_state << 13) & 0xFFFFFFFFUL;
    xf_state ^= xf_state >> 17;
    xf_state ^= (xf_state << 5) & 0xFFFFFFFFUL;
    return xf_state;
}

static u16 xf_rnd(u16 n)
{
    return (u16)((u16)((xf_next() >> 8) & 0x7FFF) % n);
}

/* ================= a type ================= */

typedef struct XfType {
    const char *name;
    const DocType *type;
    void (*begin)(Doc *d);          /* what every document begins with */
    void (*grant)(Doc *d);          /* more numbers, if it has few left */
    void (*change)(Doc *d, int who);        /* one change of a user */
    /* What others than `who` have done that an undo of his may not touch:
     * looked at before it (0), and compared after it (1). 0: it is gone. */
    int (*others)(Doc *d, int who, int after);
    /* All that is in the document, by other code than DocType.checksum. */
    u32 (*whole)(Doc *d);
    int (*sound)(Doc *d);           /* the model itself: 1 */
    void (*took)(int c);            /* a message has come to him */
    void (*show)(Doc *d);           /* what a file does not have */
} XfType;

static const XfType *xf;
static int xf_loud;
static u32 xf_base;                     /* what begin() makes its numbers from */
static u32 xf_fresh;                    /* grants given in this session */

/* ================= the line ================= */

typedef struct XfMail {
    struct XfMail *next;
    i16 c;                          /* to the server: from whom */
    char who[32];
    DocMsg m;
} XfMail;

typedef struct XfClient {
    Doc *d;
    i16 no;                         /* at the server */
    u8 up;
    XfMail *in;                     /* what he has not looked at yet */
    u32 gave_up;                    /* a batch that he took back by himself */
    u16 told[16];                   /* how often of each, */
    u8 why;                         /* and what the last one said */
    u16 steps, lost, both, theirs;
    char copy[GUS_PATH_MAX];        /* DocTold.name */
    u32 missed;                     /* steps of his that he was told are gone */
    u32 own;                        /* steps that merges put in */
    u32 before;                     /* so many of them before he last lost some */
    u16 fell;                       /* crashes */
    u32 safe;                       /* bytes of his journal that are on the disk */
    u32 sent;                       /* and when his last batch went out */
    char who[32];
    DocNote note;
} XfClient;

static XfClient xf_c[XF_CLIENTS];
static int xf_n;                    /* clients */
static XfMail *xf_to;               /* what the server has not looked at */
static Doc *xf_d;                   /* the server's */
static DocSrv *xf_s;
/* If a test wants to hear of it, too. */
static void (*xf_told)(void *ctx, Doc *d, const DocTold *t);
static int xf_redoing;
static u32 xf_used;             /* before the session */
static int xf_keep_copies;          /* the test looks at them */
static int xf_expect;               /* this is what is to happen */
static int xf_no_undo;
static int xf_bad;                  /* the session has failed */
static int xf_strict;               /* nobody is refused for his role */
static int xf_refuse;               /* but the next operation is, with this */
static int (*xf_fits)(u16 ops, u16 names, u16 notes);   /* DocSrvHost.fits */
static struct {
    u32 sessions, ops, batches, naks, backs, gone, kept, undos, notes, anew,
        stale, drops, checks, saves, merges, lost, later, crashes;
} xf_count;
static const char *const xf_name[XF_CLIENTS] = {
    "ann", "bob", "cy", "dee", "eve"
};

static void xf_fail(const char *what, int c, long n)
{
    gt_checks++;
    GT_FAIL_AT();
    printf("client %d: %s (%ld)\n", c, what, n);
    xf_bad = 1;
}

static void xf_put(XfMail **at, const DocMsg *m, int c)
{
    XfMail *q = (XfMail *)mem_pcalloc(sizeof *q);

    if (q == NULL) {
        xf_fail("no memory for a message", c, 0);
        return;
    }
    q->c = (i16)c;
    q->m = *m;
    gus_strlcpy(q->who, m->who, sizeof q->who);
    memset(&q->m.ops, 0, sizeof q->m.ops);
    memset(&q->m.names, 0, sizeof q->m.names);
    memset(&q->m.notes, 0, sizeof q->m.notes);
    if (doc_ops_append(&q->m.ops, &m->ops) != GE_OK ||
        doc_ops_append(&q->m.names, &m->names) != GE_OK ||
        doc_ops_append(&q->m.notes, &m->notes) != GE_OK)
        xf_fail("no memory for a message's list", c, 0);
    while (*at != NULL)
        at = &(*at)->next;
    *at = q;
}

static XfMail *xf_take(XfMail **at)
{
    XfMail *q = *at;

    *at = q->next;
    q->m.who = q->who;
    return q;
}

static void xf_drop(XfMail *q)
{
    doc_ops_free(&q->m.ops);
    doc_ops_free(&q->m.names);
    doc_ops_free(&q->m.notes);
    mem_pfree(q);
}

static void xf_hex(const char *head, const DocOps *l)
{
    const u8 *p, *op;
    u16 off = 0, n, i;
    u8 flags;

    printf("%s", head);
    if (l->n == 0) {
        printf(" -\n");
        return;
    }
    p = (const u8 *)mem_lock(l->h);
    while (off < l->len &&
           (off = doc_ops_at(p, l->len, off, &op, &n, &flags)) != 0) {
        printf(" [%x]", flags);
        for (i = 0; i < n; i++)
            printf(op[i] > ' ' && op[i] < 127 ? "%c" : "\\%02x", op[i]);
    }
    mem_unlock(l->h);
    printf("\n");
}

static void xf_say(const char *what, int c, const DocMsg *m)
{
    if (!xf_loud)
        return;
    printf("%s %d: kind %d rev %ld seq %ld why %d who %s", what, c, m->kind,
           (long)m->rev, (long)m->seq, m->why, m->who);
    xf_hex("", &m->ops);
}

static int xf_who(const Doc *d)
{
    int c;

    for (c = 0; c < xf_n && xf_c[c].d != d; c++)
        ;
    return c;
}

/* ---- a client's surroundings ---- */

static int xf_cl_send(void *ctx, Doc *d, const DocMsg *m)
{
    XfClient *k = (XfClient *)ctx;

    if (!d->j.unsynced)
        k->safe = doc_journal_end(d);
    if (m->kind == DOC_M_OP)
        k->sent = doc_journal_end(d);
    if (!k->up)
        return GE_IO;
    xf_say("from", (int)(k - xf_c), m);
    xf_put(&xf_to, m, (int)(k - xf_c));
    return GE_OK;
}

static void xf_cl_tell(void *ctx, Doc *d, const DocTold *t)
{
    XfClient *k = (XfClient *)ctx;

    k->told[t->what]++;
    if (xf_told != NULL)
        xf_told(ctx, d, t);
    k->why = t->why;
    k->steps = t->steps;
    k->lost = t->lost;
    k->both = t->both;
    k->theirs = t->theirs;
    gus_strlcpy(k->copy, t->name != NULL ? t->name : "", sizeof k->copy);
    if (t->name != NULL && !xf_keep_copies)
        os_remove(t->name);
    gus_strlcpy(k->who, t->who, sizeof k->who);
    if (t->note != NULL)
        k->note = *t->note;
    if (xf_loud)
        printf("told %d: %d why %d steps %d lost %d theirs %d who %s %s.%s %s\n",
               (int)(k - xf_c), t->what, t->why, t->steps, t->lost, t->theirs,
               t->who,
               t->note ? t->note->where : "", t->note ? t->note->of : "",
               t->note ? t->note->was : "");
    switch (t->what) {
    case DOC_L_NOTE:
        xf_count.notes++;
        break;
    case DOC_L_BACK:
        xf_count.backs++;
        k->missed += t->steps;
        k->before = k->own;
        break;
    case DOC_L_GONE:
        xf_count.gone++;
        break;
    case DOC_L_KEPT:
        xf_count.kept++;
        break;
    case DOC_L_MERGED:
        xf_count.merges++;
        xf_count.lost += t->lost;
        k->missed += t->lost;
        if (t->lost > 0)
            k->before = k->own;
        k->own += t->steps;
        break;
    case DOC_L_LATER:
        xf_count.later++;
        break;
    case DOC_L_BROKEN:
    case DOC_L_DIVERGED:
        if (!xf_expect)
            xf_fail("the link is dead", (int)(k - xf_c), t->what);
        break;
    }
}

/* His answer. */
static int xf_answer = DOC_ASK_KEEP;
static DocAsk xf_asked;
static u16 xf_asks;
static int xf_cl_ask(void *ctx, Doc *d, const DocAsk *a)
{
    xf_asked = *a;
    xf_asks++;
    return xf_answer;
}

static const DocHost xf_cl_host = { xf_cl_send, xf_cl_tell, xf_cl_ask };

/* ---- and the server's ---- */

static void xf_sv_send(void *ctx, int no, const DocMsg *m)
{
    int c;

    for (c = 0; c < xf_n && xf_c[c].no != no; c++)
        ;
    if (c == xf_n || !xf_c[c].up)
        return;
    xf_say("  to", c, m);
    if (m->kind == DOC_M_NAK)
        xf_count.naks++;
    if (m->kind == DOC_M_STALE)
        xf_count.stale++;
    if (m->kind == DOC_M_ACK && xf_c[c].gave_up == m->seq)
        xf_fail("gave up a batch that the server took", c, (long)m->seq);
    xf_put(&xf_c[c].in, m, c);
}

static int xf_sv_may(void *ctx, int c, const u8 *op, u16 n)
{
    const int rc = xf_refuse;

    xf_refuse = 0;
    if (rc != 0)
        return rc;
    return !xf_strict && xf_rnd(60) == 0 ? GE_PERM : GE_OK;
}

static int xf_sv_fits(void *ctx, u16 ops, u16 names, u16 notes)
{
    return xf_fits == NULL ? 1 : xf_fits(ops, names, notes);
}

static const DocSrvHost xf_sv_host = { xf_sv_send, xf_sv_may, xf_sv_fits, NULL };

/* ================= a session ================= */

static int xf_write(Doc *d, const char *path)
{
    static u8 buf[2048];
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    IoWr w;
    int rc;

    io_wr_file(&w, f, buf, sizeof buf);
    rc = doc_write(d, &w, 0);
    if (rc == GE_OK)
        rc = io_flush(&w);
    os_close(f);
    return rc;
}

/* Only when one session is looked at, since it takes long: each replica is
 * compared whenever it is at a revision of the server, not when all are quiet. */
static u32 xf_sum[1024];

static void xf_look(int c)
{
    const u32 rev = doc_srv_rev(xf_s);
    const DocLink *l;
    char path[20];

    if (!xf_loud)
        return;
    if (!xf_bad && !xf->sound(c < 0 ? xf_d : xf_c[c].d))
        xf_fail("no longer sound", c, 0);
    if (c < 0) {
        xf_sum[rev % 1024] = xf->type->checksum(doc_model(xf_d));
        gus_fmt(path, sizeof path, "s%d.%s", (int)rev, xf->type->ext);
        (void)xf_write(xf_d, path);
        return;
    }
    l = doc_link(xf_c[c].d);
    if (l->fly.n + l->buf.n == 0 && l->state != DOC_S_LOST && !xf_bad &&
        l->rest_off == 0 &&
        xf->type->checksum(doc_model(xf_c[c].d)) != xf_sum[l->srv_rev % 1024]) {
        xf_fail("another document at revision", c, (long)l->srv_rev);
        printf("compare s%ld.%s and bad.%s\n", (long)l->srv_rev,
               xf->type->ext, xf->type->ext);
        gus_fmt(path, sizeof path, "bad.%s", xf->type->ext);
        (void)xf_write(xf_c[c].d, path);
        xf->show(xf_c[c].d);
        if (doc_srv_rev(xf_s) == l->srv_rev)
            xf->show(xf_d);
    }
}

static void xf_server_step(void)
{
    XfMail *q;
    u32 sum = 0, all = 0, was;
    int rc, look;

    if (xf_to == NULL)
        return;
    q = xf_take(&xf_to);
    /* Now and then: what the checksum leaves out nobody would ever miss. */
    look = q->m.kind == DOC_M_OP && xf_count.batches % 4 == 0;
    if (look) {
        all = xf->whole(xf_d);
        sum = xf->type->checksum(doc_model(xf_d));
    }
    xf_count.batches += q->m.kind == DOC_M_OP;
    was = doc_srv_rev(xf_s);
    rc = doc_srv_msg(xf_s, xf_c[q->c].no, &q->m);
    /* One that was taken can come once more. */
    if (rc == GE_OK && doc_srv_rev(xf_s) != was && xf_rnd(30) == 0)
        rc = doc_srv_msg(xf_s, xf_c[q->c].no, &q->m);
    if (rc != GE_OK)
        xf_fail("the server", q->c, rc);
    if (look && xf->type->checksum(doc_model(xf_d)) == sum &&
        xf->whole(xf_d) != all)
        xf_fail("the checksum is as before the change", q->c, 0);
    xf_drop(q);
    xf_look(-1);
}

static void xf_client_step(int c)
{
    XfClient *k = &xf_c[c];
    DocLink *l;
    XfMail *q;
    u32 flying;
    int rc;

    if (k->in == NULL)
        return;
    l = doc_link(k->d);
    flying = l->flying && l->buf.n == 0 ? l->seq : 0;
    q = xf_take(&k->in);
    xf_say("take", c, &q->m);
    rc = doc_link_msg(k->d, &q->m);
    xf->took(c);
    if (rc == GE_OK && xf_rnd(30) == 0) {
        rc = doc_link_msg(k->d, &q->m);
        xf->took(c);
    }
    if (rc != GE_OK)
        xf_fail("a message", c, rc);
    if (flying != 0 && q->m.kind == DOC_M_REMOTE && !l->flying &&
        l->state == DOC_S_RESYNC && q->m.seq != flying)
        k->gave_up = flying;
    if (q->m.kind == DOC_M_NAK && l->flying && l->seq == q->m.seq)
        xf_fail("kept a batch that was refused", c, (long)q->m.seq);
    xf_drop(q);
    xf_look(c);
}

/* His line breaks: some of what is on it still arrives. */
static void xf_break(int c)
{
    XfMail **at = &xf_to, *q;
    const int arrives = xf_rnd(2);

    xf_count.drops++;
    if (xf_loud)
        printf("break %d, %s\n", c, arrives ? "sent" : "lost");
    while ((q = *at) != NULL) {
        if (q->c != c) {
            at = &q->next;
            continue;
        }
        *at = q->next;
        q->m.who = q->who;
        if (arrives && doc_srv_msg(xf_s, xf_c[c].no, &q->m) != GE_OK)
            xf_fail("the server, after a break", c, 0);
        xf_look(-1);
        xf_drop(q);
    }
    doc_srv_leave(xf_s, xf_c[c].no);
    xf_c[c].up = 0;
    while (xf_c[c].in != NULL)
        xf_drop(xf_take(&xf_c[c].in));
    doc_link_down(xf_c[c].d);
}

static void xf_mend(int c)
{
    if (xf_loud)
        printf("mend %d\n", c);
    (void)doc_srv_join(xf_s, xf_c[c].no, xf_name[c]);
    xf_c[c].up = 1;
    doc_link_up(xf_c[c].d);
}

static Doc *xf_empty(void)
{
    Doc *d;
    u32 was;

    if (doc_open(&d, xf->type, NULL, DOC_CREATE, NULL) != GE_OK) {
        xf_fail("cannot open a document", -1, 0);
        return NULL;
    }
    was = xf_state;
    xf_state = xf_base;
    xf->begin(d);
    xf_state = was;
    return d;
}

/* The server's document as it is now, from a file. */
static Doc *xf_snapshot(int c)
{
    char path[16];
    Doc *d = NULL;
    int rc;

    gus_fmt(path, sizeof path, "c%d.%s", c, xf->type->ext);
    rc = xf_write(xf_d, path);
    if (rc == GE_OK)
        rc = doc_open(&d, xf->type, path, DOC_NORECOVER, NULL);
    if (rc != GE_OK)
        xf_fail("no snapshot", c, rc);
    return d;
}

static void xf_attach(int c, u32 rev)
{
    XfClient *k = &xf_c[c];
    int rc;

    if (k->d == NULL)
        return;
    k->no = (i16)doc_srv_join(xf_s, k->no, xf_name[c]);
    k->up = 1;
    k->gave_up = 0;
    rc = doc_link_open(k->d, &xf_cl_host, k, rev, doc_srv_seq(xf_s, k->no));
    if (rc != GE_OK)
        xf_fail("cannot attach", c, rc);
    xf->grant(k->d);
    /* What was known of the journal of the document before is nothing here. */
    k->safe = doc_journal_end(k->d);
    k->sent = 0;
}

static void xf_forget(Doc *d)
{
    char path[GUS_PATH_MAX];

    if (d == NULL)
        return;
    gus_strlcpy(path, doc_path(d), sizeof path);
    doc_discard(d);
    if (path[0]) {
        char side[GUS_PATH_MAX];

        os_remove(path);
        if (os_path_sidecar(side, sizeof side, path, 'j') == GE_OK)
            os_remove(side);
    }
}

/* He gets the document anew, as after a divergence; what he had not sent is
 * lost. */
static void xf_anew(int c)
{
    XfClient *k = &xf_c[c];

    xf_count.anew++;
    if (xf_loud)
        printf("anew %d at %ld\n", c, (long)doc_srv_rev(xf_s));
    if (k->up)
        xf_break(c);
    xf_forget(k->d);
    k->d = xf_snapshot(c);
    xf_attach(c, doc_srv_rev(xf_s));
}

static void xf_send(int c)
{
    doc_link_send(xf_c[c].d);
}

static void xf_undo(int c, int redo)
{
    Doc *d = xf_c[c].d;
    int rc;

    if (xf_no_undo || (!redo && !doc_can_undo(d)))
        return;
    xf_redoing = redo;
    (void)xf->others(d, c, 0);
    if (xf_loud) {
        xf_hex(redo ? "redo" : "undo", redo ? &doc_link(d)->redo
                                            : &doc_link(d)->undo);
    }
    rc = redo ? doc_redo(d) : doc_undo(d);
    xf_count.undos++;
    if (rc != GE_OK && rc != GE_NOTFOUND)
        xf_fail(redo ? "redo" : "undo", c, rc);
    if (doc_link(d)->state != DOC_S_LOST && !xf->others(d, c, 1))
        xf_fail(redo ? "a redo took away what others did"
                : "an undo took away what others did", c, 0);
}

/* Everything is delivered and nobody has anything that the others do not. */
static void xf_quiet(void)
{
    int c, busy = 1, rounds = 0;
    DocLink *l;

    xf_strict = 1;
    while (busy && !xf_bad) {
        busy = 0;
        for (c = 0; c < xf_n; c++) {
            if (doc_link(xf_c[c].d)->state == DOC_S_LOST)
                xf_anew(c);
            /* He tries again what he did not want, or what was not possible. */
            if (xf_c[c].up && doc_link(xf_c[c].d)->state == DOC_S_DETACHED)
                xf_break(c);
            if (!xf_c[c].up)
                xf_mend(c);
            while (xf_c[c].in != NULL && !xf_bad)
                xf_client_step(c);
            xf_send(c);
        }
        while (xf_to != NULL && !xf_bad)
            xf_server_step();
        for (c = 0; c < xf_n; c++) {
            l = doc_link(xf_c[c].d);
            if (xf_c[c].in != NULL || l->state != DOC_S_SYNCED ||
                l->buf.n > 0 || l->rest_off != 0)
                busy = 1;
        }
        if (++rounds > 400) {
            xf_fail("does not come to rest", -1, 0);
            for (c = 0; c < xf_n; c++) {
                l = doc_link(xf_c[c].d);
                printf("%d: state %d rev %ld of %ld buf %d rest %ld clean %ld"
                       " why %d\n", c, l->state, (long)l->srv_rev,
                       (long)doc_srv_rev(xf_s), l->buf.n, (long)l->rest_off,
                       (long)l->clean_off, xf_c[c].why);
            }
            break;
        }
    }
    xf_strict = 0;
}

static void xf_same(void)
{
    u32 sum = xf->type->checksum(doc_model(xf_d)), whole = xf->whole(xf_d);
    int c;

    xf_count.checks++;
    gt_checks++;
    if (!xf->sound(xf_d))
        xf_fail("the server's model is not sound", -1, 0);
    for (c = 0; c < xf_n && !xf_bad; c++) {
        gt_checks++;
        if (doc_link(xf_c[c].d)->srv_rev != doc_srv_rev(xf_s))
            xf_fail("another revision", c, (long)doc_link(xf_c[c].d)->srv_rev);
        if (xf->type->checksum(doc_model(xf_c[c].d)) != sum)
            xf_fail("another checksum", c, 0);
        else if (xf->whole(xf_c[c].d) != whole)
        {
            xf_fail("another document", c, 0);
            if (xf_loud) {
                (void)xf_write(xf_c[c].d, "bad");
                (void)xf_write(xf_d, "good");
            }
        }
        if (!xf->sound(xf_c[c].d))
            xf_fail("the model is not sound", c, 0);
    }
    /* As the server finds out. */
    doc_srv_check(xf_s);
    for (c = 0; c < xf_n; c++)
        while (xf_c[c].in != NULL && !xf_bad)
            xf_client_step(c);
}

/* He saves, for the first time or again, and has his journal made smaller. */
static void xf_save(int c)
{
    Doc *d = xf_c[c].d;
    char path[16];
    int rc;

    gus_fmt(path, sizeof path, "n%d.%s", c, xf->type->ext);
    xf_count.saves++;
    doc_history_limit(d, 200);
    rc = xf_rnd(3) == 0 || doc_path(d)[0] == '\0' ? doc_save_as(d, path)
                                                  : doc_save(d);
    while (doc_idle(d))
        ;
    if (rc != GE_OK)
        xf_fail("cannot save", c, rc);
    (void)doc_save(xf_d);
}

/* ---- starting again ---- */

static void xf_copy(const char *from, const char *to, u32 most)
{
    static u8 part[1024];
    OsFile f = os_open(from, OS_RD), g;
    i16 n;

    os_remove(to);
    if (f < 0)
        return;
    g = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    while (most > 0 &&
           (n = os_read(f, part, (u16)GUS_MIN(most, sizeof part))) > 0) {
        if (os_write(g, part, (u16)n) != n)
            xf_fail("cannot copy", -1, 0);
        most -= (u32)n;
    }
    os_close(f);
    os_close(g);
}

static u32 xf_rnd32(u32 n)
{
    return n < 30000 ? xf_rnd((u16)n) : ((u32)xf_rnd(30000) * 30000UL + xf_rnd(30000)) % n;
}

/* The files of a document as a crash leaves them, with the first `most` bytes of
 * the journal, and opened again. */
static Doc *xf_again(Doc *d, u32 most)
{
    char path[GUS_PATH_MAX], side[GUS_PATH_MAX];
    const char *ext = xf->type->ext;
    char keep[16], jrnl[16];
    DocOpenInfo info;
    int rc;

    gus_strlcpy(path, doc_path(d), sizeof path);
    (void)os_path_sidecar(side, sizeof side, path, 'j');
    gus_fmt(keep, sizeof keep, "keep.%s", ext);
    gus_fmt(jrnl, sizeof jrnl, "keep.jjj");
    if (jr_write(&d->j) != GE_OK)
        xf_fail("cannot write the journal", -1, 0);
    if (os_names_83())                  /* as in to_disk() of t_linkpow.c */
        (void)os_truncate(d->j.f, d->j.size);
    xf_copy(path, keep, 0xFFFFFFFFUL);
    xf_copy(side, jrnl, most);
    doc_discard(d);
    xf_copy(keep, path, 0xFFFFFFFFUL);
    xf_copy(jrnl, side, 0xFFFFFFFFUL);
    if (!xf_loud) {
        os_remove(keep);
        os_remove(jrnl);
    }
    memset(&info, 0, sizeof info);
    d = NULL;
    rc = doc_open(&d, xf->type, path, 0, &info);
    if (rc != GE_OK || info.journal_dropped)
        xf_fail("cannot open after a crash", -1, rc);
    return rc == GE_OK ? d : NULL;
}

/* His machine stops, with `most` bytes of the journal on the disk; he starts again,
 * but the line is not there yet. */
static void xf_crash(int c, u32 most)
{
    XfClient *k = &xf_c[c];
    int rc;

    xf_count.crashes++;
    k->fell++;
    if (k->up)
        xf_break(c);
    if (xf_loud)
        printf("crash %d: %ld of %ld\n", c, (long)most, (long)k->d->j.size);
    k->d = xf_again(k->d, most);
    /* A command that makes several operations can be there in part, as in a
     * document of one user: the first cells of an array. What follows from that
     * is not what is tested here, so that one goes as a whole. */
    while (k->d != NULL && !xf->sound(k->d) && most > k->safe) {
        most = most - k->safe > 16 ? most - 16 : k->safe;
        k->d = xf_again(k->d, most);
    }
    if (k->d == NULL)
        return;
    k->gave_up = 0;
    rc = doc_link_resume(k->d, &xf_cl_host, k);
    if (rc == GE_NOTFOUND) {            /* it had ended */
        xf_forget(k->d);
        k->d = xf_snapshot(c);
        xf_attach(c, doc_srv_rev(xf_s));
        return;
    }
    if (rc != GE_OK)
        xf_fail("cannot go on", c, rc);
    xf->grant(k->d);
    k->safe = k->d->j.size;
    k->sent = 0;
    xf_look(c);
}

/* How much of his journal is there after a power failure. */
static u32 xf_torn(int c)
{
    Doc *d = xf_c[c].d;
    u32 least, end;

    (void)jr_write(&d->j);
    end = d->j.size;
    if (!d->j.unsynced || xf_rnd(3) == 0)
        return end;
    least = GUS_MAX(d->sess_start, d->snap_end);
    if (xf_c[c].safe <= end)
        least = GUS_MAX(least, xf_c[c].safe);
    /* What was sent is known to the journal, or it may not be. */
    if (xf_c[c].sent <= end && xf_rnd(4) != 0)
        least = GUS_MAX(least, xf_c[c].sent);
    return least < end ? least + xf_rnd32(end - least + 1) : end;
}

/* One message, and the machine stops while that is done, if it is a merge. */
static void xf_stage(int c)
{
    XfClient *k = &xf_c[c];
    const u16 was = k->told[DOC_L_MERGED];
    u32 from;

    (void)jr_write(&k->d->j);
    from = k->d->j.size;
    xf_client_step(c);
    if (k->told[DOC_L_MERGED] != was && k->d != NULL && !xf_bad) {
        (void)jr_write(&k->d->j);
        xf_crash(c, from + xf_rnd32(k->d->j.size - from + 1));
    }
}

typedef struct XfPlace {
    u32 rev, off;
} XfPlace;

static int xf_place(void *ctx, u32 rev, u32 off)
{
    XfPlace *p = (XfPlace *)ctx;

    p->rev = rev;
    p->off = off;
    return GE_OK;
}

/* Serves xf_d again from its journal alone, as far back as there are numbers in it.
 * It is told who the clients are, and not what they have sent. */
static int xf_resume(int n)
{
    DocSrvSlot slot[XF_CLIENTS];
    XfPlace p;
    int c, rc;

    memset(slot, 0, sizeof slot);
    for (c = 0; c < n; c++)
        slot[c].name = xf_name[c];
    memset(&p, 0, sizeof p);
    rc = doc_srv_places(xf_d, 65535U, xf_place, &p);
    return rc == GE_OK ? doc_srv_resume(&xf_s, xf_d, &xf_sv_host, NULL, p.rev, p.off,
                                        slot, n) : rc;
}

/* The server starts again, and has all that it has told. */
static void xf_restart(void)
{
    u32 rev, sum;
    int c, rc;

    for (c = 0; c < xf_n; c++)
        if (xf_c[c].up)
            xf_break(c);
    rev = doc_srv_rev(xf_s);
    while (xf_to != NULL)
        xf_drop(xf_take(&xf_to));
    if (xf_loud)
        printf("the server again at %ld\n", (long)rev);
    doc_srv_close(xf_s);
    (void)jr_write(&xf_d->j);
    sum = xf->type->checksum(doc_model(xf_d));
    xf_d = xf_again(xf_d, xf_d->j.size);
    if (xf_d != NULL && xf->type->checksum(doc_model(xf_d)) != sum)
        xf_fail("the server has another document after its start", -1, 0);
    rc = xf_d == NULL ? GE_IO : xf_resume(xf_n);
    if (rc == GE_OK && doc_srv_rev(xf_s) != rev)
        xf_fail("the server has another revision after its start", -1,
                (long)doc_srv_rev(xf_s));
    if (rc != GE_OK)
        xf_fail("the server does not start", -1, rc);
}

/* ---- being away ---- */

static int xf_away;                     /* sessions have that, too */

/* He works alone for so long. */
static void xf_alone(int c, int n)
{
    XfClient *k = &xf_c[c];

    if (k->up)
        xf_break(c);
    while (n-- > 0 && !xf_bad && doc_link(k->d)->state != DOC_S_LOST) {
        xf->grant(k->d);
        if (xf_rnd(12) == 0) {
            xf_undo(c, xf_rnd(3) == 0);
        } else {
            xf_count.ops++;
            xf->change(k->d, c);
        }
        /* Now and then others do something, too. */
        if (xf_rnd(4) == 0) {
            const int o = xf_rnd((u16)xf_n);

            if (o != c && doc_link(xf_c[o].d)->state != DOC_S_LOST) {
                xf->grant(xf_c[o].d);
                xf->change(xf_c[o].d, o);
                xf_send(o);
                xf_server_step();
                xf_client_step(o);
            }
        }
    }
}

static void xf_away_step(void)
{
    const int c = xf_rnd((u16)xf_n);
    const u16 k = xf_rnd(20);

    if (doc_link(xf_c[c].d)->state == DOC_S_LOST)
        return;
    xf_answer = xf_rnd(6) == 0 ? DOC_ASK_LATER : xf_rnd(2) ? DOC_ASK_KEEP
                                                           : DOC_ASK_DROP;
    if (doc_path(xf_c[c].d)[0] == '\0')
        xf_save(c);
    if (k < 8)
        xf_crash(c, xf_torn(c));
    else if (k < 12)
        xf_alone(c, 1 + xf_rnd(40));
    else if (k == 12)
        xf_alone(c, 1 + xf_rnd(500));
    else if (k < 19)
        xf_stage(c);
    else
        xf_restart();
    xf_answer = DOC_ASK_KEEP;
}

static void xf_step(void)
{
    const int c = xf_rnd((u16)xf_n);
    const u16 k = xf_rnd(200);
    DocLink *l = doc_link(xf_c[c].d);

    if (l->state == DOC_S_LOST) {
        xf_anew(c);
    } else if (k < 78) {
        xf_count.ops++;
        if (xf_loud)
            printf("change %d\n", c);
        xf->grant(xf_c[c].d);
        xf->change(xf_c[c].d, c);
    } else if (k < 91) {
        xf_undo(c, 0);
    } else if (k < 98) {
        xf_undo(c, 1);
    } else if (k < 128) {
        xf_send(c);
    } else if (k < 158) {
        xf_server_step();
    } else if (k < 197) {
        xf_client_step(c);
    } else if (xf_rnd(3) == 0) {
        xf_save(c);
    } else if (!xf_c[c].up) {
        xf_mend(c);
    } else if (xf_rnd(8) == 0 && l->state == DOC_S_SYNCED && l->buf.n == 0) {
        xf_anew(c);
    } else {
        xf_break(c);
    }
    if (xf_loud && l == doc_link(xf_c[c].d))
        printf("  %d: state %d rev %ld flying %d/%d buf %d undo %d redo %d\n",
               c, l->state, (long)l->srv_rev, l->flying, l->fly.n, l->buf.n,
               l->undo.n, l->redo.n);
}

static int xf_open(int clients)
{
    char path[16];
    int c, rc;

    xf_used = mem_used();
    xf_bad = 0;
    xf_fresh = 0;
    xf_n = clients;
    memset(xf_c, 0, sizeof xf_c);
    xf_d = xf_empty();
    gus_fmt(path, sizeof path, "server.%s", xf->type->ext);
    rc = xf_d == NULL ? GE_NOMEM : doc_save_as(xf_d, path);
    if (rc == GE_OK)
        rc = doc_srv_open(&xf_s, xf_d, &xf_sv_host, NULL, 0);
    if (rc != GE_OK) {
        xf_fail("no server", -1, rc);
        return 0;
    }
    xf_look(-1);
    if (!xf_strict && xf_rnd(2))
        doc_srv_limit(xf_s, (u16)(1 + xf_rnd(20)), xf_rnd(400));
    for (c = 0; c < clients; c++) {
        xf_c[c].no = -1;
        xf_c[c].d = xf_empty();
        xf_attach(c, 0);
    }
    return 1;
}

static void xf_close(void)
{
    int c;

    while (xf_to != NULL)
        xf_drop(xf_take(&xf_to));
    for (c = 0; c < xf_n; c++) {
        while (xf_c[c].in != NULL)
            xf_drop(xf_take(&xf_c[c].in));
        xf_forget(xf_c[c].d);
    }
    doc_srv_close(xf_s);
    xf_forget(xf_d);
    gt_checks++;
    if (mem_used() != xf_used || mem_locks() != 0)
        xf_fail("memory is left", -1, (long)mem_used() - (long)xf_used);
}

/* Returns the checksum of what the document became; 0 if it failed. */
static u32 xf_session(u32 seed, int clients, int steps)
{
    u32 sum = 0;
    int c, i;

    xf_state = seed * 2654435761UL + 0x9E3779B9UL;
    xf_state &= 0xFFFFFFFFUL;
    if (xf_state == 0)
        xf_state = 1;
    for (i = 0; i < 4; i++)
        (void)xf_next();
    xf_base = xf_next();
    xf_count.sessions++;
    if (!xf_open(clients))
        return 0;
    for (i = 1; i <= steps && !xf_bad; i++) {
        if (xf_away && xf_rnd(25) == 0)
            xf_away_step();
        if (!xf_bad)
            xf_step();
        if (i % 16 == 0 && xf_rnd(3) == 0 && !xf_bad) {
            xf_quiet();
            if (!xf_bad)
                xf_same();
        }
    }
    if (!xf_bad)
        xf_quiet();
    if (!xf_bad)
        xf_same();
    /* What one of them can still take back he can take back. */
    c = xf_rnd((u16)clients);
    for (i = 0; !xf_bad && doc_can_undo(xf_c[c].d) && i < 2000; i++)
        xf_undo(c, 0);
    if (!xf_bad)
        xf_quiet();
    if (!xf_bad)
        xf_same();
    if (!xf_bad)
        sum = xf->type->checksum(doc_model(xf_d));
    xf_close();
    return xf_bad ? 0 : sum;
}

/* Runs one; if it fails says how to have it again, as short as it still
 * fails. */
static u32 xf_run(const XfType *type, u32 seed, int clients, int steps)
{
    u32 sum;
    int least = steps;
#ifdef GUS_HOST
    int k, tries = 0;
#endif

    xf = type;
    sum = xf_session(seed, clients, steps);
    if (!xf_bad)
        return sum;
    printf("t_xffuzz %s%s %ld %d %d\n", xf_away ? "away " : "", type->name, (long)seed, clients, steps);
#ifdef GUS_HOST
    for (k = steps / 2; k > 0 && tries < 12; tries++) {
        xf_session(seed, clients, k);
        if (xf_bad) {
            least = k;
            k = k > 1 ? k / 2 : 0;
        } else {
            k += (least - k + 1) / 2;
            if (k >= least)
                break;
        }
    }
#endif
    printf("shortest: t_xffuzz %s%s %ld %d %d\n",
           xf_away ? "away " : "", type->name, (long)seed, clients,
           least);
    xf_bad = 1;
    return 0;
}

static void xf_report(const char *name)
{
    printf("%s: %ld sessions, %ld changes, %ld undo and redo, %ld batches, "
           "%ld refused, %ld times taken back, %ld notes, %ld breaks, "
           "%ld new copies, %ld stale, %ld comparisons, undo %ld empty %ld "
           "impossible, %ld saves, %ld merges, %ld lost, %ld later, "
           "%ld crashes\n", name, (long)xf_count.sessions, (long)xf_count.ops,
           (long)xf_count.undos, (long)xf_count.batches, (long)xf_count.naks,
           (long)xf_count.backs, (long)xf_count.notes, (long)xf_count.drops,
           (long)xf_count.anew, (long)xf_count.stale, (long)xf_count.checks,
           (long)xf_count.gone, (long)xf_count.kept, (long)xf_count.saves,
           (long)xf_count.merges, (long)xf_count.lost, (long)xf_count.later,
           (long)xf_count.crashes);
    memset(&xf_count, 0, sizeof xf_count);
}

/* Not every test uses all of it. */
void xf_unused(void);
void xf_unused(void)
{
    (void)xf_run;
    (void)xf_report;
    (void)xf_who;
    (void)xf_anew;
    (void)xf_away_step;
}

#endif
