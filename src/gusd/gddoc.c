/* gddoc.c -- the documents of the workgroup server: OPEN and CLOSE, batches passed to
 * and from docserv.c, the first copy, journals and saving (docs/phase3/server.md, 1.6
 * to 1.8, 4.1, 4.3, 4.5).
 *
 * What a client is told has to be true after a crash, too: answers to batches are put
 * into the queues at once, and leave them only after gd_docs_keep() has written the
 * journals of this turn. If that fails they are taken out again. */
#include "gusd.h"
#include "guscore.h"
#include "gusform.h"
#include "gusmem.h"
#include "ca_int.h"
#include <string.h>

/* Until step L7 keeps the state of documents: every start of the server, or loading
 * of a document, is a beginning at revision 0, and no copy of before is known. */
#define EPOCH 1

GdDoc *gd_docs[GD_DOCS];

static u8 piece[LK_FRAME_MAX];

static int passed(u32 now, u32 since, u32 ms)
{
    return now - since >= ms;
}

static const char *name_of(const GdDoc *g)
{
    return os_path_base(doc_path(g->d));
}

/* ================= for docserv.c ================= */

static int slot_named(const GdDoc *g, const char *who)
{
    int i;

    if (*who == '\0')
        return LK_NOBODY;
    if (strcmp(g->slot[g->from].user, who) == 0)
        return g->from;
    for (i = 0; i < DOC_SRV_CLIENTS; i++)
        if (g->slot[i].replica != 0 && strcmp(g->slot[i].user, who) == 0)
            return i;
    return LK_NOBODY;
}

static void to_client(void *ctx, int c, const DocMsg *m)
{
    GdDoc *g = (GdDoc *)ctx;
    GdSlot *s = &g->slot[c];
    LkMsg out;

    if (s->link == NULL)
        return;
    if (m->kind == DOC_M_NAK)
        gd_log("%s: %s: changes refused: %s", s->user, name_of(g),
               m->why < 0 ? gd_why(m->why) : "they clash with a colleague's");
    lk_doc_put(&out, m, s->channel, slot_named(g, m->who));
    gd_send(s->link, &out, g);
}

static int may(void *ctx, int c, const u8 *op, u16 n)
{
    const GdDoc *g = (const GdDoc *)ctx;
    const GdSlot *s = &g->slot[c];

    (void)op;
    (void)n;
    if (s->link == NULL || s->link->ch[s->channel]->role < 3)
        return GE_PERM;
    /* His formulas would be read in another way here (1.5). */
    if (doc_type(g->d) == &ca_doctype && s->link->formula != fm_code_version())
        return GE_VERSION;
    return GE_OK;
}

static int fits(void *ctx, u16 ops, u16 names, u16 notes)
{
    const GdDoc *g = (const GdDoc *)ctx;
    u16 most = LK_MSG_MAX;
    int i;

    for (i = 0; i < DOC_SRV_CLIENTS; i++)
        if (g->slot[i].link != NULL)
            most = GUS_MIN(most, g->slot[i].link->message);
    return lk_remote_fits(ops, names, notes, most);
}

static const DocSrvHost host = { to_client, may, fits };

/* ================= loading ================= */

static void close_doc(GdDoc *g)
{
    int i;

    for (i = 0; i < GD_DOCS; i++)
        if (gd_docs[i] == g)
            gd_docs[i] = NULL;
    doc_srv_close(g->s);
    doc_close(g->d);
    mem_pfree(g);
}

/* Writes the file. */
static int save(GdDoc *g, int whole)
{
    const u32 rev = doc_srv_rev(g->s);
    int rc = whole ? doc_finish(g->d) : GE_OK;

    if (rc == GE_OK)
        rc = whole ? doc_save(g->d) : doc_save_begin(g->d);
    if (rc != GE_OK) {
        gd_log("%s: cannot be saved: %s", name_of(g), gd_why(rc));
        return rc;
    }
    g->saved_rev = rev;
    g->crc_ok = 0;
    return GE_OK;
}

static int unsaved(const GdDoc *g)
{
    return doc_srv_rev(g->s) != g->saved_rev || doc_modified(g->d);
}

/* Takes the document out of memory that nobody has used for the longest time. 0: all
 * are in use. */
static int make_room(void)
{
    GdDoc *old = NULL, *g;
    int i;

    for (i = 0; i < GD_DOCS; i++) {
        g = gd_docs[i];
        if (g != NULL && g->here == 0 && !g->dead &&
            (old == NULL || (i32)(g->left_at - old->left_at) < 0))
            old = g;
    }
    if (old == NULL || (unsaved(old) && save(old, 1) != GE_OK) ||
        doc_finish(old->d) != GE_OK)
        return 0;
    gd_log("%s: unloaded", name_of(old));
    close_doc(old);
    return 1;
}

static int load(const GdEntry *e, GdDoc **out)
{
    char path[GUS_PATH_MAX];
    DocOpenInfo info;
    GdDoc *g;
    int i, rc = gd_entry_path(e, path);

    for (i = 0; i < GD_DOCS && gd_docs[i] != NULL; i++)
        ;
    if (rc != GE_OK)
        return rc;
    if (i == GD_DOCS)
        return GE_NOMEM;
    g = (GdDoc *)mem_pcalloc(sizeof *g);
    if (g == NULL)
        return GE_NOMEM;
    rc = doc_open(&g->d, gd_types[e->type], path, 0, &info);
    if (rc == GE_OK && info.read_only)
        rc = info.locked_by_other ? GE_LOCKED : GE_PERM;
    else if (rc == GE_OK && info.recovered)
        gd_log("%s: %lu changes recovered from the journal", e->name,
               (unsigned long)info.recovered_ops);
    if (rc == GE_OK) {
        doc_journal_mode(g->d, DOC_JOURNAL_ASKED);
        rc = doc_srv_open(&g->s, g->d, &host, g, 0);
    }
    if (rc == GE_OK) {
        gd_docs[i] = g;
        g->no = e->no;
        g->batch_at = g->check_at = g->left_at = os_ticks();
        /* The file has to be revision 0. */
        if (doc_modified(g->d))
            rc = save(g, 1);
        if (rc == GE_OK) {
            *out = g;
            return GE_OK;
        }
        gd_docs[i] = NULL;
    }
    doc_srv_close(g->s);
    doc_close(g->d);
    mem_pfree(g);
    return rc;
}

static int get_doc(u32 no, GdDoc **g)
{
    const GdEntry *e = gd_entry(no);
    int i, rc;

    if (e == NULL)
        return GE_NOTFOUND;
    for (i = 0; i < GD_DOCS; i++)
        if (gd_docs[i] != NULL && gd_docs[i]->no == no) {
            *g = gd_docs[i];
            return (*g)->dead ? (*g)->dead : GE_OK;
        }
    do
        rc = load(e, g);
    while (rc == GE_NOMEM && make_room());
    if (rc != GE_OK)
        gd_log("%s: cannot be opened: %s", e->name, gd_why(rc));
    return rc;
}

/* ================= channels ================= */

static void no_copy(GdChan *k)
{
    if (k->copy >= 0)
        os_close(k->copy);
    k->copy = -1;
}

static void leave(GdLink *l, int channel)
{
    GdChan *k = l->ch[channel];
    GdDoc *g = k->doc;

    no_copy(k);
    if (g == NULL)
        return;
    k->doc = NULL;
    g->slot[k->slot].link = NULL;
    if (k->state == GD_C_LIVE)
        gd_who_tell(g, k->slot, 0);
    doc_srv_leave(g->s, k->slot);
    g->here--;
    g->left_at = os_ticks();
}

void gd_chan_free(GdLink *l, int channel)
{
    if (l->ch[channel] == NULL)
        return;
    leave(l, channel);
    mem_pfree(l->ch[channel]);
    l->ch[channel] = NULL;
    lk_reader_open(&l->rd, channel, 0);
}

static void send_close(GdLink *l, int channel, int rc)
{
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.kind = LK_CLOSE;
    m.channel = (u8)channel;
    m.u.end.code = rc < 0 ? LK_CODE(rc) : 0;
    gd_send(l, &m, NULL);
}

/* The server ends it. The channel stays taken until the client's CLOSE. */
static void shut(GdLink *l, int channel, int rc)
{
    leave(l, channel);
    l->ch[channel]->state = GD_C_SHUT;
    send_close(l, channel, rc);
}

/* ================= OPEN ================= */

/* The length and the sum of the saved file. */
static int measure(GdDoc *g, OsFile f)
{
    i16 n;

    g->crc = g->size = 0;
    while ((n = os_read(f, piece, sizeof piece)) > 0) {
        g->crc = gus_crc32(g->crc, piece, (u16)n);
        g->size += (u32)n;
    }
    g->crc_ok = n == 0;
    return n;
}

/* Opens the file for a first copy: the one that is open stays as it is when another
 * takes its name. */
static int begin_copy(GdDoc *g, GdChan *k, const LkOpen *o)
{
    int rc = doc_finish(g->d);      /* so that the file is what was saved last */

    if (rc == GE_OK && doc_srv_rev(g->s) - g->saved_rev > GD_COPY_OLD)
        rc = save(g, 1);
    if (rc != GE_OK)
        return rc;
    k->copy = os_open(doc_path(g->d), OS_RD);
    if (k->copy < 0)
        return k->copy;
    if (!g->crc_ok)
        rc = measure(g, k->copy);
    if (rc == GE_OK) {
        k->size = g->size;
        k->crc = g->crc;
        k->rev = g->saved_rev;
        k->window = o->window;
        if ((o->flags & LK_OPEN_PART) && o->copy_rev == k->rev &&
            o->copy_crc == k->crc && o->offset <= k->size)
            k->at = o->offset;
        rc = os_seek(k->copy, (i32)k->at, OS_SEEK_SET) < 0 ? GE_IO : GE_OK;
    }
    if (rc != GE_OK)
        no_copy(k);
    return rc;
}

/* His slot: the one he had, or a new one. *then: LK_THEN_*. */
static int take_slot(GdDoc *g, GdLink *l, const LkOpen *o, u8 *then)
{
    GdSlot *s;
    u8 no[4];
    int i, rc;

    *then = LK_THEN_COPY;
    for (i = 0; i < DOC_SRV_CLIENTS; i++) {
        s = &g->slot[i];
        if (o->replica == 0 || s->replica != o->replica ||
            strcmp(s->user, l->user) != 0)
            continue;
        /* The link of before, which the system has not ended yet. */
        if (s->link != NULL)
            shut(s->link, s->channel, GE_LOCKED);
        if (!(o->flags & LK_OPEN_NEW))
            *then = (u8)(o->epoch == EPOCH && o->rev <= doc_srv_rev(g->s)
                             ? LK_THEN_CATCHUP : LK_THEN_LOST);
        return i;
    }
    if (o->replica != 0 && !(o->flags & LK_OPEN_NEW))
        *then = LK_THEN_UNKNOWN;
    rc = os_random(no, sizeof no);
    if (rc < 0)
        return rc;
    i = doc_srv_join(g->s, -1, l->user);
    if (i < 0)
        return i;
    doc_srv_leave(g->s, i);             /* until CATCHUP */
    s = &g->slot[i];
    s->replica = gus_get32(no) | 1;
    (void)gus_strlcpy(s->user, l->user, sizeof s->user);
    return i;
}

static void refuse(GdLink *l, int channel, int rc)
{
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.kind = LK_OPENED;
    m.channel = (u8)channel;
    m.u.opened.status = LK_CODE(rc);
    gd_send(l, &m, NULL);
}

void gd_doc_open(GdLink *l, int channel, const LkOpen *o)
{
    GdDoc *g = NULL;
    GdChan *k = (GdChan *)mem_pcalloc(sizeof *k);
    LkMsg m;
    LkOpened *a = &m.u.opened;
    u8 then = 0;
    int rc = k != NULL ? GE_OK : GE_NOMEM, slot = 0;

    if (rc == GE_OK && (o->flags & LK_OPEN_PUT))
        rc = GE_UNSUPPORTED;            /* step L11 */
    if (rc == GE_OK)
        rc = get_doc(o->doc, &g);
    if (rc == GE_OK) {
        k->copy = -1;
        slot = take_slot(g, l, o, &then);
        rc = slot < 0 ? slot : GE_OK;
    }
    if (rc == GE_OK && then != LK_THEN_CATCHUP)
        rc = begin_copy(g, k, o);
    if (rc != GE_OK) {
        mem_pfree(k);
        refuse(l, channel, rc);
        return;
    }
    k->state = GD_C_OPEN;
    k->slot = (u8)slot;
    k->doc = g;
    /* Roles are step L11's: everybody edits, or reads if he says so. */
    k->role = (u8)((o->flags & LK_OPEN_READ) ? 1 :
                   (l->flags & LK_AUTH_ADMIN) ? 4 : 3);
    l->ch[channel] = k;
    g->slot[slot].link = l;
    g->slot[slot].channel = (u8)channel;
    g->here++;
    lk_reader_open(&l->rd, channel, 1);
    memset(&m, 0, sizeof m);
    m.kind = LK_OPENED;
    m.channel = (u8)channel;
    a->role = k->role;
    a->slot = k->slot;
    a->mark = g->slot[slot].mark = (u8)gd_mark(g, slot, l->user);
    a->replica = g->slot[slot].replica;
    a->epoch = EPOCH;
    a->rev = doc_srv_rev(g->s);
    a->seq = doc_srv_seq(g->s, slot);
    a->then = then;
    if (then != LK_THEN_CATCHUP) {
        a->size = k->size;
        a->copy_rev = k->rev;
        a->copy_crc = k->crc;
        a->offset = k->at;
    }
    gd_send(l, &m, NULL);
    gd_who_all(g, slot);
}

/* ================= messages ================= */

/* OP or CATCHUP. */
static int deal(GdLink *l, int channel, const LkMsg *m)
{
    GdChan *k = l->ch[channel];
    GdDoc *g = k->doc;
    const u32 rev = doc_srv_rev(g->s), now = os_ticks();
    DocMsg d;
    int rc = lk_doc_get(&d, m, "");

    if (rc != GE_OK)
        return rc;
    doc_tick(g->d, now);                /* its clock */
    g->from = k->slot;
    rc = doc_srv_msg(g->s, k->slot, &d);
    lk_doc_free(&d);
    g->changed = 1;
    if (!g->dirty) {
        g->dirty = 1;
        g->dirty_at = now;
    }
    if (doc_srv_rev(g->s) != rev)
        g->batch_at = now;
    if (rc != GE_OK)
        g->dead = (i16)rc;
    return GE_OK;
}

int gd_doc_msg(GdLink *l, int channel, const LkMsg *m)
{
    GdChan *k = l->ch[channel];

    if (m->kind == LK_CLOSE) {
        if (k->state != GD_C_SHUT)      /* else it is the answer, or has crossed */
            send_close(l, channel, GE_OK);
        gd_chan_free(l, channel);
        return GE_OK;
    }
    if (k->state == GD_C_SHUT || k->doc->dead)
        return GE_OK;
    switch (m->kind) {
    case LK_OPEN:
        return GE_FORMAT;
    case LK_WINDOW:
        k->window = m->u.number > 0xFFFFFFFFUL - k->window ? 0xFFFFFFFFUL
                                                           : k->window + m->u.number;
        return GE_OK;
    case LK_CATCHUP:
        no_copy(k);
        if (k->state != GD_C_LIVE) {
            k->state = GD_C_LIVE;
            gd_who_tell(k->doc, k->slot, 1);
        }
        (void)doc_srv_join(k->doc->s, k->slot, l->user);
        return deal(l, channel, m);
    case LK_OP:
        /* He has to have caught up. */
        return k->state == GD_C_LIVE ? deal(l, channel, m) : GE_FORMAT;
    case LK_PRESENCE:
        if (k->state == GD_C_LIVE)
            gd_presence(k->doc, k->slot, m);
        return GE_OK;
    }
    return GE_OK;                       /* of later steps */
}

/* ================= the first copy ================= */

static void feed(GdLink *l, int channel)
{
    GdChan *k = l->ch[channel];
    LkMsg m;
    u16 n = 0;

    memset(&m, 0, sizeof m);
    m.channel = (u8)channel;
    if (k->at == k->size) {
        m.kind = LK_SNAP_END;
        m.u.whole.rev = k->rev;
        m.u.whole.size = k->size;
        m.u.whole.crc = k->crc;
        no_copy(k);
    } else {
        n = (u16)GUS_MIN(GUS_MIN(k->size - k->at, k->window), l->frame);
        if (os_read(k->copy, piece, n) != (i16)n) {
            gd_log("%s: %s: the first copy cannot be read", l->user,
                   name_of(k->doc));
            shut(l, channel, GE_IO);
            return;
        }
        m.kind = LK_SNAP;
        m.u.bytes.p = piece;
        m.u.bytes.n = n;
        k->at += n;
        k->window -= n;
    }
    gd_send(l, &m, NULL);
}

int gd_doc_feed(GdLink *l)
{
    const GdChan *k;
    int i;

    if (l->state != GD_L_UP || l->broken || l->first != NULL)
        return 0;
    for (i = 1; i < LK_CHANNELS; i++) {
        k = l->ch[i];
        if (k != NULL && k->copy >= 0 && (k->window > 0 || k->at == k->size)) {
            feed(l, i);
            return 1;
        }
    }
    return 0;
}

/* ================= journals, saving ================= */

/* It is not served any more. Its journal has all that anybody was told of. */
static void give_up(GdDoc *g)
{
    int i;

    gd_log("%s: not served any more: %s", name_of(g), gd_why(g->dead));
    for (i = 0; i < DOC_SRV_CLIENTS; i++)
        if (g->slot[i].link != NULL)
            shut(g->slot[i].link, g->slot[i].channel, g->dead);
    close_doc(g);
}

void gd_docs_keep(void)
{
    GdDoc *g;
    int i, k, rc;

    for (i = 0; i < GD_DOCS; i++) {
        g = gd_docs[i];
        if (g == NULL || (!g->changed && !g->dead))
            continue;
        g->changed = 0;
        rc = doc_journal_write(g->d);
        if (rc != GE_OK) {
            for (k = 0; k < GD_LINKS_MAX; k++)
                if (gd_links[k] != NULL)
                    gd_unsend(gd_links[k], g);
            g->dead = (i16)rc;
        }
        if (g->dead)
            give_up(g);
    }
}

/* The earlier of two times from now. */
static void sooner(u32 *left, u32 now, u32 since, u32 ms)
{
    const u32 gone = now - since;

    *left = GUS_MIN(*left, gone >= ms ? 0 : ms - gone);
}

static void check(GdDoc *g, u32 now)
{
    u32 took;

    doc_srv_check(g->s);
    took = os_ticks() - now;
    g->slow = took > GD_SLOW_SUM;
    g->check_at = now;
    g->check_rev = doc_srv_rev(g->s);
}

/* What is due for one document. 1: it was done; else *left. */
static int work(GdDoc *g, u32 now, int idle, u32 *left)
{
    const u32 rev = doc_srv_rev(g->s), sync = gd.set.sync * 1000UL;
    const u32 often = g->slow ? GD_SLOW_MS : GD_CHECK_MS;
    int rc;

    if (g->dirty) {
        if (passed(now, g->dirty_at, sync)) {
            rc = doc_flush(g->d);
            g->dirty = rc != GE_OK;
            g->dirty_at = now;
            if (rc != GE_OK)
                gd_log("%s: the journal cannot be forced to the disk: %s",
                       name_of(g), gd_why(rc));
            return 1;
        }
        sooner(left, now, g->dirty_at, sync);
    }
    if (g->here > 0 && rev != g->check_rev) {
        if (passed(now, g->batch_at, GD_QUIET_MS) ||
            passed(now, g->check_at, often)) {
            check(g, now);
            return 1;
        }
        sooner(left, now, g->batch_at, GD_QUIET_MS);
        sooner(left, now, g->check_at, often);
    }
    if (doc_saving(g->d)) {
        if (!idle) {
            *left = 0;
            return 0;
        }
        doc_tick(g->d, now);
        if (doc_idle(g->d))
            return 1;
        if (!doc_saving(g->d) && doc_save_error(g->d) != GE_OK)
            gd_log("%s: the file cannot be written: %s", name_of(g),
                   gd_why(doc_save_error(g->d)));
        sooner(left, now, now, 250);
    } else if (rev != g->saved_rev && (i32)(now - g->try_at) >= 0) {
        if (passed(now, g->batch_at, GD_SAVE_MS) ||
            rev - g->saved_rev >= GD_SAVE_REVS) {
            g->try_at = now;
            if (save(g, 0) != GE_OK)
                g->try_at = now + GD_CHECK_MS;
            return 1;
        }
        sooner(left, now, g->batch_at, GD_SAVE_MS);
    } else if (rev != g->saved_rev) {
        sooner(left, now, now, g->try_at - now);
    }
    return 0;
}

u32 gd_docs_work(u32 now, int idle)
{
    static u16 next;                /* they take turns */
    u32 left = OS_NET_EVER;
    u16 i, k;

    for (i = 0; i < GD_DOCS; i++) {
        k = (u16)((next + i) % GD_DOCS);
        if (gd_docs[k] != NULL && work(gd_docs[k], now, idle, &left)) {
            next = (u16)(k + 1);
            return 0;
        }
    }
    return left;
}

void gd_docs_end(void)
{
    int i;

    /* First that nothing can be lost, then the files. */
    for (i = 0; i < GD_DOCS; i++)
        if (gd_docs[i] != NULL && doc_flush(gd_docs[i]->d) != GE_OK)
            gd_log("%s: the journal cannot be written", name_of(gd_docs[i]));
    for (i = 0; i < GD_DOCS; i++) {
        if (gd_docs[i] == NULL)
            continue;
        if (unsaved(gd_docs[i]))
            (void)save(gd_docs[i], 1);
        close_doc(gd_docs[i]);
    }
}
