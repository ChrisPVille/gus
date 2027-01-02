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

static int place(void *ctx, u32 *rev, u32 *off)
{
    return gd_places_find((const GdDoc *)ctx, rev, off);
}

static const DocSrvHost host = { to_client, may, fits, place };

/* ================= loading ================= */

static void sum_end(GdDoc *g)
{
    if (g->crc_f >= 0)
        os_close(g->crc_f);
    g->crc_f = -1;
}

static void close_doc(GdDoc *g)
{
    int i;

    for (i = 0; i < GD_DOCS; i++)
        if (gd_docs[i] == g)
            gd_docs[i] = NULL;
    sum_end(g);
    doc_srv_close(g->s);
    doc_close(g->d);
    mem_pfree(g);
}

static void is_saved(GdDoc *g, u32 rev, u32 off)
{
    g->saved_rev = rev;
    g->saved_off = off;
    g->saving = 0;
    g->crc_ok = 0;
    sum_end(g);
    g->keep = 1;
}

/* A save in steps can have been completed anywhere, as by a batch that changes too
 * much. Called before anything that depends on what the file is. */
static void settle(GdDoc *g)
{
    if (doc_srv_lost(g->s) && !g->dead) {
        g->dead = GE_NOMEM;
        g->saving = 0;
    }
    if (g->saving && !doc_saving(g->d)) {
        g->saving = 0;
        if (doc_save_error(g->d) == GE_OK)
            is_saved(g, g->point_rev, g->point_off);
    }
}

static int not_saved(GdDoc *g, int rc)
{
    gd_log("%s: cannot be saved: %s", name_of(g), gd_why(rc));
    g->saving = 0;
    g->try_at = os_ticks() + GD_CHECK_MS;
    return rc;
}

/* Writes the file, here and now. */
static int save(GdDoc *g)
{
    int rc = g->saving ? doc_finish(g->d) : GE_OK;

    settle(g);
    if (rc == GE_OK)
        rc = doc_save(g->d);
    if (rc != GE_OK)
        return not_saved(g, rc);
    is_saved(g, doc_srv_rev(g->s), doc_srv_end(g->s));
    return GE_OK;
}

/* Whether the file need not be written yet. */
static int can_wait(const GdDoc *g)
{
    return g->waiting == 0 && doc_srv_rev(g->s) - g->saved_rev < GD_SAVE_MOST;
}

/* Begins to write it in steps. If too much is changed meanwhile, the others have to wait
 * until all is written; or, while it can be put off, it is given up. */
static int save_begin(GdDoc *g)
{
    int rc;

    g->point_rev = doc_srv_rev(g->s);
    g->point_off = doc_srv_end(g->s);
    rc = can_wait(g) && doc_modified(g->d) ? doc_save_auto(g->d)
                                           : doc_save_begin(g->d);
    if (rc != GE_OK)
        return not_saved(g, rc);
    g->saving = 1;
    g->step_at = os_ticks();
    settle(g);                          /* if it was done at once */
    return GE_OK;
}

static int unsaved(const GdDoc *g)
{
    return doc_srv_rev(g->s) != g->saved_rev || doc_modified(g->d);
}

/* Takes a document out of memory that nobody uses. If the file cannot be written the
 * journal has what it lacks. 0: that cannot be written either. */
static int unload(GdDoc *g, int saving)
{
    settle(g);
    if (saving && unsaved(g))
        (void)save(g);
    if (doc_flush(g->d) != GE_OK) {
        gd_log("%s: the journal cannot be written", name_of(g));
        return 0;
    }
    /* From here on it must go: .gm can say already that it was closed. */
    if (gd_keep_write(g, 0) != GE_OK)
        gd_log("%s: its state cannot be written", name_of(g));
    gd_log("%s: unloaded", name_of(g));
    close_doc(g);
    return 1;
}

/* Unloads the document that nobody has used for the longest time, but not `but`. 0:
 * all are in use. */
static int make_room(const GdDoc *but)
{
    u8 tried[GD_DOCS];
    GdDoc *g;
    int i, old;

    memset(tried, 0, sizeof tried);
    for (;;) {
        old = -1;
        for (i = 0; i < GD_DOCS; i++) {
            g = gd_docs[i];
            if (g != NULL && g != but && g->here == 0 && !g->dead && !tried[i] &&
                (old < 0 || (i32)(g->left_at - gd_docs[old]->left_at) < 0))
                old = i;
        }
        if (old < 0 || unload(gd_docs[old], 1))
            return old >= 0;
        tried[old] = 1;
    }
}

/* ---- what was before (4.5) ---- */

static DocSrvSlot kept[DOC_SRV_CLIENTS];

/* Goes on where the journal ends. GE_FORMAT: that is not possible. */
static int go_on(GdDoc *g, const GdKept *k)
{
    u32 rev = k->saved[0], off, zero = 0, from = 0;
    int rc = doc_srv_resume(&g->s, g->d, &host, g, rev, k->saved[1], kept,
                            DOC_SRV_CLIENTS);

    if (rc == GE_FORMAT) {
        /* Something is wrong there. The whole journal says where that revision is. */
        rc = gd_places_make(g);
        if (rc == GE_OK)
            rc = gd_places_find(g, &zero, &from);
        if (rc == GE_OK)
            rc = gd_places_find(g, &rev, &off);
        if (rc == GE_OK)
            rc = doc_srv_resume(&g->s, g->d, &host, g, rev, off, kept,
                                DOC_SRV_CLIENTS);
    }
    if (rc == GE_NOTFOUND)
        rc = GE_FORMAT;
    /* It began anew after .gm was written; or the journal is not that one. */
    if (rc == GE_OK && (from > k->saved[1] || doc_srv_rev(g->s) < k->saved[0])) {
        doc_srv_close(g->s);
        g->s = NULL;
        rc = GE_FORMAT;
    }
    return rc;
}

/* What the file is. */
static int find_saved(GdDoc *g, const GdKept *k)
{
    u32 rev;

    if (doc_srv_filed(g->s, &rev) != GE_OK)
        return save(g);
    /* Batches of which nothing was left are in no file. */
    if (rev > k->saved[0])
        is_saved(g, rev, doc_srv_off(g->s, rev));
    else
        is_saved(g, k->saved[0], k->saved[1]);
    if (doc_saving(g->d)) {             /* the crash came while it was written */
        if (doc_srv_pointed(g->s, &g->point_rev) != GE_OK)
            return save(g);
        /* It is written in steps, as it would have been. */
        g->point_off = doc_srv_off(g->s, g->point_rev);
        g->saving = 1;
        g->step_at = os_ticks();
    }
    return GE_OK;
}

static int resume(GdDoc *g, const GdKept *k, int lost)
{
    DocSrvSlot s;
    u32 rev;
    int i, rc = go_on(g, k);

    if (rc == GE_OK)
        rc = find_saved(g, k);
    if (rc != GE_OK)
        return rc;
    rev = doc_srv_rev(g->s);
    for (i = 0; i < DOC_SRV_CLIENTS; i++) {
        doc_srv_slot(g->s, i, &s);
        if (s.name != NULL && s.rev > rev) {
            doc_srv_forget(g->s, i);
            memset(&g->slot[i], 0, sizeof g->slot[i]);
        }
    }
    if (k->open || lost) {
        /* Somebody may have seen more than there is now. */
        if (g->nforks == GD_FORKS)
            memmove(g->fork, g->fork + 1, --g->nforks * sizeof g->fork[0]);
        g->fork[g->nforks].epoch = ++g->epoch;
        g->fork[g->nforks++].rev = rev;
        gd_log("%s: epoch %lu begins at revision %lu", name_of(g),
               (unsigned long)g->epoch, (unsigned long)rev);
    }
    return GE_OK;
}

/* A beginning: nobody's copy of before is known. */
static int begin(GdDoc *g)
{
    int rc;

    gd_places_drop(g);
    memset(g->slot, 0, sizeof g->slot);
    g->nforks = 0;
    g->epoch++;
    rc = doc_srv_open(&g->s, g->d, &host, g, 0);
    if (rc != GE_OK)
        return rc;
    if (doc_modified(g->d))             /* the file has to be revision 0 */
        return save(g);
    is_saved(g, 0, doc_srv_end(g->s));
    return GE_OK;
}

/* rc: what came of reading .gm. */
static int serve(GdDoc *g, const DocOpenInfo *info, const GdKept *k, int rc)
{
    if (rc == GE_FORMAT)
        gd_log("%s: its state cannot be read", name_of(g));
    else if (rc != GE_OK && rc != GE_NOTFOUND)
        return rc;
    if (rc == GE_OK)
        rc = resume(g, k, info->journal_dropped);
    if (rc == GE_FORMAT || rc == GE_NOTFOUND) {
        rc = begin(g);
        if (rc == GE_OK && g->epoch > 1)
            gd_log("%s: begins anew: no copy of before is known", name_of(g));
    }
    if (rc == GE_OK && gd_places_keep(g, 1) != GE_OK) {
        rc = gd_places_make(g);
        g->places = doc_srv_rev(g->s) / GD_EVERY + 1;
    }
    g->unkept = g->keep = 1;
    /* Nobody has made a batch since. */
    if (rc == GE_OK)
        g->check_rev = doc_srv_rev(g->s);
    return rc;
}

/* ---- the others meanwhile ---- */

/* The document that is being loaded. */
static struct Loading {
    u32 no;                     /* 0: none is */
    u8 inside;                  /* the others have a turn */
    u8 back;                    /* it reads what was before, the last of its parts */
    u16 part;                   /* of 1000 that are done */
    u32 last, longest;          /* the last turn ended then; the longest time without */
} loading;

/* Since the last turn nobody was served. */
static u32 held(void)
{
    const u32 now = os_ticks(), ms = now - loading.last;

    loading.longest = GUS_MAX(loading.longest, ms);
    loading.last = now;
    return ms;
}

int gd_docs_breathe(int what, u16 part)
{
    int stop;

    if (loading.no == 0 || loading.inside)
        return 0;
    part = loading.back ? (u16)(900 + part / 10) :
        what == DOC_P_REPLAY ? (u16)(300 + part / 10 * 6) : (u16)(part / 10 * 3);
    loading.part = GUS_MAX(loading.part, part);
    /* Without memory for that it goes on, sooner done. */
    if (os_ticks() - loading.last < GD_BREATH_MS || doc_apart(1) != GE_OK)
        return 0;
    (void)held();
    loading.inside = 1;
    stop = gd_serve_turn();
    loading.inside = 0;
    (void)doc_apart(0);
    loading.last = os_ticks();
    return stop;
}

static int load(const GdEntry *e, GdDoc **out)
{
    char path[GUS_PATH_MAX];
    const u32 from = os_ticks();
    DocOpenInfo info;
    DocSrvFrom at;
    GdKept k;
    GdDoc *g;
    int was;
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
    loading.no = g->no = e->no;
    loading.part = loading.back = 0;
    loading.longest = 0;
    loading.last = from;
    g->type = gd_types[e->type];
    g->crc_f = -1;
    g->file = path;
    memset(kept, 0, sizeof kept);
    was = gd_keep_read(g, kept, &k);
    at.off = was == GE_OK ? k.saved[1] : 0;
    at.names = was == GE_OK ? k.names : 0;
    rc = doc_srv_load(&g->d, g->type, path, &at, &info);
    loading.back = 1;
    if (rc == GE_OK && info.read_only)
        rc = info.locked_by_other ? GE_LOCKED : GE_PERM;
    else if (rc == GE_OK && info.recovered)
        gd_log("%s: %lu changes recovered from the journal", e->name,
               (unsigned long)info.recovered_ops);
    if (rc == GE_OK) {
        doc_journal_mode(g->d, DOC_JOURNAL_ASKED);
        g->batch_at = g->check_at = g->left_at = g->try_at = os_ticks();
        rc = serve(g, &info, &k, was);
    }
    (void)held();
    loading.no = 0;
    doc_apart_end();
    if (rc == GE_OK) {
        gd_docs[i] = g;
        *out = g;
        gd_log("%s: loaded in %lu ms, others waited %lu ms at most, revision %lu",
               e->name, (unsigned long)(os_ticks() - from),
               (unsigned long)loading.longest, (unsigned long)doc_srv_rev(g->s));
        return GE_OK;
    }
    doc_srv_close(g->s);
    doc_close(g->d);
    mem_pfree(g);
    return rc;
}

static u32 reserve(void)
{
    return GUS_MIN(GD_RESERVE, mem_total() / GD_RESERVE_PART);
}

static GdDoc *in_memory(u32 no)
{
    int i;

    for (i = 0; i < GD_DOCS; i++)
        if (gd_docs[i] != NULL && gd_docs[i]->no == no)
            return gd_docs[i];
    return NULL;
}

static int get_doc(u32 no, GdDoc **g)
{
    const GdEntry *e = gd_entry(no);
    int rc;

    if (e == NULL)
        return GE_NOTFOUND;
    do
        rc = load(e, g);
    while (rc == GE_NOMEM && make_room(NULL));
    /* The batches of those who are at work need memory, too. */
    while (rc == GE_OK && mem_avail() < reserve())
        if (!make_room(*g)) {
            if (unload(*g, 0))
                *g = NULL;
            rc = GE_NOMEM;
        }
    if (rc != GE_OK && rc != GE_CANCEL)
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
    if (k->state == GD_C_WAIT)
        g->waiting--;
    g->slot[k->slot].link = NULL;
    g->slot[k->slot].seen = os_time();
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

static void refuse(GdLink *l, int channel, int rc)
{
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.kind = LK_OPENED;
    m.channel = (u8)channel;
    m.u.opened.status = LK_CODE(rc);
    gd_send(l, &m, NULL);
}

/* The server ends it. The channel stays taken until the client's CLOSE. */
static void shut(GdLink *l, int channel, int rc)
{
    if (l->ch[channel]->state == GD_C_WAIT) {
        gd_chan_free(l, channel);
        refuse(l, channel, rc);         /* it never was open */
        return;
    }
    leave(l, channel);
    l->ch[channel]->state = GD_C_SHUT;
    send_close(l, channel, rc);
}

/* ================= OPEN ================= */

/* Reads some of the saved file for its length and its sum, from its beginning if that is
 * not under way. */
static int sum_some(GdDoc *g)
{
    const u32 from = os_ticks();
    i16 n;

    if (g->crc_f < 0) {
        g->crc = g->size = 0;
        g->crc_f = os_open(doc_path(g->d), OS_RD);
        if (g->crc_f < 0)
            return g->crc_f;
    }
    do {
        n = os_read(g->crc_f, piece, sizeof piece);
        if (n > 0) {
            g->crc = gus_crc32(g->crc, piece, (u16)n);
            g->size += (u32)n;
        }
    } while (n > 0 && os_ticks() - from < GD_BREATH_MS);
    if (n <= 0)
        sum_end(g);
    g->crc_ok = n == 0;
    return n < 0 ? n : GE_OK;
}

/* Opens the file for a first copy: the one that is open stays as it is when another
 * takes its name. */
static int begin_copy(GdDoc *g, GdChan *k)
{
    const LkOpen *o = &k->open;

    k->copy = os_open(doc_path(g->d), OS_RD);
    if (k->copy < 0)
        return k->copy;
    k->size = g->size;
    k->crc = g->crc;
    k->rev = g->saved_rev;
    if ((o->flags & LK_OPEN_PART) && o->copy_rev == k->rev &&
        o->copy_crc == k->crc && o->offset <= k->size)
        k->at = o->offset;
    if (os_seek(k->copy, (i32)k->at, OS_SEEK_SET) >= 0)
        return GE_OK;
    no_copy(k);
    return GE_IO;
}

/* Whether all that a replica has is here, too. */
static int is_known(const GdDoc *g, const LkOpen *o)
{
    u32 n = 0;
    int i;

    if (o->epoch == 0 || o->epoch > g->epoch || o->rev > doc_srv_rev(g->s))
        return 0;
    /* Each epoch since began with a loss, perhaps of what he had seen. */
    for (i = 0; i < g->nforks; i++)
        if (g->fork[i].epoch > o->epoch) {
            n++;
            if (o->rev > g->fork[i].rev)
                return 0;
        }
    return n == g->epoch - o->epoch;
}

/* Takes the number of who was not seen for the longest time. */
static int free_slot(GdDoc *g)
{
    int i, old = -1;

    for (i = 0; i < DOC_SRV_CLIENTS; i++)
        if (g->slot[i].link == NULL &&
            (old < 0 || g->slot[i].seen < g->slot[old].seen))
            old = i;
    if (old < 0)
        return GE_TOOBIG;
    gd_log("%s: the copy of %s on %s is forgotten: there are %d", name_of(g),
           g->slot[old].user, g->slot[old].machine, DOC_SRV_CLIENTS);
    doc_srv_forget(g->s, old);
    memset(&g->slot[old], 0, sizeof g->slot[old]);
    return GE_OK;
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
            *then = (u8)(is_known(g, o) ? LK_THEN_CATCHUP : LK_THEN_LOST);
        return i;
    }
    if (o->replica != 0 && !(o->flags & LK_OPEN_NEW))
        *then = LK_THEN_UNKNOWN;
    rc = os_random(no, sizeof no);
    if (rc < 0)
        return rc;
    i = doc_srv_join(g->s, -1, l->user);
    if (i == GE_TOOBIG && free_slot(g) == GE_OK)
        i = doc_srv_join(g->s, -1, l->user);
    if (i < 0)
        return i;
    doc_srv_leave(g->s, i);             /* until CATCHUP */
    s = &g->slot[i];
    s->replica = gus_get32(no) | 1;
    (void)gus_strlcpy(s->user, l->user, sizeof s->user);
    (void)gus_strlcpy(s->machine, l->machine, sizeof s->machine);
    s->seen = os_time();
    /* He will come back with the number that he is told now. */
    rc = gd_keep_write(g, 1);
    if (rc != GE_OK) {
        doc_srv_forget(g->s, i);
        memset(s, 0, sizeof *s);
        return rc;
    }
    return i;
}

static void send_opened(GdLink *l, int channel)
{
    const GdChan *k = l->ch[channel];
    const GdDoc *g = k->doc;
    LkMsg m;
    LkOpened *a = &m.u.opened;

    memset(&m, 0, sizeof m);
    m.kind = LK_OPENED;
    m.channel = (u8)channel;
    a->role = k->role;
    a->slot = k->slot;
    a->mark = g->slot[k->slot].mark;
    a->replica = g->slot[k->slot].replica;
    a->epoch = g->epoch;
    a->rev = doc_srv_rev(g->s);
    a->seq = doc_srv_seq(g->s, k->slot);
    a->then = k->then;
    if (k->then != LK_THEN_CATCHUP) {
        a->size = k->size;
        a->copy_rev = k->rev;
        a->copy_crc = k->crc;
        a->offset = k->at;
    }
    gd_send(l, &m, NULL);
    gd_who_all(g, k->slot);
}

/* Answers, or has him wait for the file: who gets a copy does not get a longer list
 * of batches to go with it than GD_COPY_OLD. */
static void opening(GdLink *l, int channel)
{
    GdChan *k = l->ch[channel];
    GdDoc *g = k->doc;
    int rc = GE_OK;

    if (k->state != GD_C_WAIT) {
        k->state = GD_C_WAIT;
        g->waiting++;
    }
    settle(g);
    if (k->then != LK_THEN_CATCHUP) {
        if (doc_srv_rev(g->s) - g->saved_rev > GD_COPY_OLD && !g->saving)
            rc = save_begin(g);
        if (rc == GE_OK && doc_srv_rev(g->s) - g->saved_rev > GD_COPY_OLD &&
            g->saving)
            return;
        if (rc == GE_OK && !g->crc_ok)
            rc = sum_some(g);
        if (rc == GE_OK && !g->crc_ok)
            return;                     /* work() goes on with it */
        if (rc == GE_OK)
            rc = begin_copy(g, k);
    }
    if (rc != GE_OK) {
        shut(l, channel, rc);
        return;
    }
    k->state = GD_C_OPEN;
    g->waiting--;
    send_opened(l, channel);
}

/* The document is there; or rc says why not. */
static void admit(GdLink *l, int channel, GdDoc *g, int rc)
{
    GdChan *k = l->ch[channel];
    int slot = 0;

    if (rc == GE_OK && g->dead)
        rc = g->dead;
    if (rc == GE_OK) {
        slot = take_slot(g, l, &k->open, &k->then);
        rc = slot < 0 ? slot : GE_OK;
    }
    if (rc == GE_OK && g->unkept)
        rc = gd_keep_write(g, 1);
    if (rc != GE_OK) {
        gd_chan_free(l, channel);
        refuse(l, channel, rc);
        return;
    }
    k->slot = (u8)slot;
    k->doc = g;
    g->slot[slot].link = l;
    g->slot[slot].channel = (u8)channel;
    g->slot[slot].mark = (u8)gd_mark(g, slot, l->user);
    g->here++;
    opening(l, channel);
}

void gd_doc_open(GdLink *l, int channel, const LkOpen *o)
{
    GdDoc *g;
    GdChan *k = (GdChan *)mem_pcalloc(sizeof *k);

    if (k == NULL || (o->flags & LK_OPEN_PUT)) {    /* PUT: step L11 */
        mem_pfree(k);
        refuse(l, channel, k == NULL ? GE_NOMEM : GE_UNSUPPORTED);
        return;
    }
    k->state = GD_C_LOAD;
    k->copy = -1;
    k->open = *o;
    k->window = o->window;
    /* Roles are step L11's: everybody edits, or reads if he says so. */
    k->role = (u8)((o->flags & LK_OPEN_READ) ? 1 :
                   (l->flags & LK_AUTH_ADMIN) ? 4 : 3);
    l->ch[channel] = k;
    lk_reader_open(&l->rd, channel, 1);
    g = in_memory(o->doc);
    if (g != NULL)
        admit(l, channel, g, GE_OK);
}

/* Somebody who waits for a document to be loaded, from link *i and channel *c on; no: for
 * this one, or 0. */
static GdChan *loads_next(int *i, int *c, u32 no)
{
    const GdLink *l;
    GdChan *k;

    for (; *i < GD_LINKS_MAX; ++*i, *c = 1) {
        l = gd_links[*i];
        for (; l != NULL && !l->broken && *c < LK_CHANNELS; ++*c) {
            k = l->ch[*c];
            if (k != NULL && k->state == GD_C_LOAD && (no == 0 || k->open.doc == no))
                return k;
        }
    }
    return NULL;
}

int gd_docs_load(void)
{
    static u8 next;             /* the links take turns */
    GdDoc *g = NULL;
    GdChan *k;
    u32 no;
    int i = next, c = 1, rc;

    k = loads_next(&i, &c, 0);
    if (k == NULL) {
        i = 0;
        c = 1;
        k = loads_next(&i, &c, 0);
    }
    if (k == NULL)
        return 0;
    next = (u8)((i + 1) % GD_LINKS_MAX);
    no = k->open.doc;
    /* Links can end while this goes on, and others come. */
    rc = get_doc(no, &g);
    for (i = 0, c = 1; rc != GE_CANCEL && loads_next(&i, &c, no) != NULL; c++)
        admit(gd_links[i], c, g, rc);
    return 1;
}

/* Who waits for that gets a sign of life. */
static void loads_tell(u32 now)
{
    static u32 told_at;
    LkMsg m;
    const GdChan *k;
    int i = 0, c = 1;

    if (!passed(now, told_at, GD_TELL_MS))
        return;
    told_at = now;
    for (; (k = loads_next(&i, &c, 0)) != NULL; c++) {
        memset(&m, 0, sizeof m);
        m.kind = LK_PROGRESS;
        m.channel = (u8)c;
        m.u.progress.done = k->open.doc == loading.no ? loading.part : 0;
        m.u.progress.of = 1000;
        gd_send(gd_links[i], &m, NULL);
    }
}

/* Those who wait for the file: it is there, or it cannot be written; or how far it
 * is. */
static void wake(GdDoc *g, u32 now)
{
    const int busy = g->saving || g->crc_f >= 0;
    const int tell = busy && passed(now, g->told_at, GD_TELL_MS);
    GdSlot *s;
    LkMsg m;
    int i;

    for (i = 0; i < DOC_SRV_CLIENTS; i++) {
        s = &g->slot[i];
        if (s->link == NULL || s->link->ch[s->channel]->state != GD_C_WAIT)
            continue;
        if (!busy) {
            if (doc_save_error(g->d) != GE_OK)
                shut(s->link, s->channel, doc_save_error(g->d));
            else
                opening(s->link, s->channel);
        } else if (tell) {
            memset(&m, 0, sizeof m);
            m.kind = LK_PROGRESS;
            m.channel = s->channel;
            doc_srv_saving(g->s, &m.u.progress.done, &m.u.progress.of);
            if (!g->saving)
                m.u.progress.done = GUS_MIN(g->size, m.u.progress.of);
            gd_send(s->link, &m, NULL);
        }
    }
    if (tell)
        g->told_at = now;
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
    if (k->state == GD_C_LOAD && m->kind != LK_WINDOW)
        return GE_FORMAT;
    if (k->state == GD_C_SHUT || (k->doc != NULL && k->doc->dead))
        return GE_OK;
    switch (m->kind) {
    case LK_OPEN:
        return GE_FORMAT;
    case LK_WINDOW:
        k->window = m->u.number > 0xFFFFFFFFUL - k->window ? 0xFFFFFFFFUL
                                                           : k->window + m->u.number;
        return GE_OK;
    case LK_CATCHUP:
        if (k->state == GD_C_WAIT)
            return GE_FORMAT;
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
        /* Without it all is found again in the journal, only later. */
        (void)gd_places_keep(g, 0);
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

/* A step of it, or all. */
static void check(GdDoc *g, u32 now)
{
    const int more = doc_srv_check_some(g->s) == GE_BUSY;

    if (!more)
        g->check_rev = doc_srv_rev(g->s);
    g->slow = more || os_ticks() - now > GD_SLOW_SUM;
    g->check_at = now;
}

/* What is due for one document. 1: it was done; else *left. */
static int work(GdDoc *g, u32 now, int idle, u32 *left)
{
    const u32 rev = doc_srv_rev(g->s), sync = gd.set.sync * 1000UL;
    const u32 often = g->slow ? GD_SLOW_MS : GD_CHECK_MS;
    int rc, more;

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
    settle(g);
    if (g->crc_f >= 0) {
        if (sum_some(g) != GE_OK)
            g->crc_ok = 0;
        wake(g, now);
        return 1;
    }
    if (g->saving) {
        if (!idle && g->waiting == 0 && !passed(now, g->step_at, GD_STEP_MS)) {
            *left = 0;
            return 0;
        }
        doc_tick(g->d, now);
        more = doc_idle(g->d);
        if (more)
            g->step_at = now;
        else if (doc_saving(g->d) && doc_save_error(g->d) != GE_OK)
            (void)not_saved(g, doc_save_error(g->d));
        else if (doc_saving(g->d) && !can_wait(g))
            (void)save_begin(g);
        else if (doc_saving(g->d)) {
            /* The changes have overtaken it. */
            g->saving = 0;
            g->try_at = now + GD_AGAIN_MS;
        }
        settle(g);
        if (g->waiting > 0)
            wake(g, now);
        if (more)
            return 1;
        sooner(left, now, now, 250);
    } else if (rev != g->saved_rev && (i32)(now - g->try_at) >= 0) {
        if (passed(now, g->batch_at, GD_SAVE_MS) ||
            rev - g->saved_rev >= GD_SAVE_REVS) {
            (void)save_begin(g);
            return 1;
        }
        sooner(left, now, g->batch_at, GD_SAVE_MS);
    } else if (rev != g->saved_rev) {
        sooner(left, now, now, g->try_at - now);
    }
    if (g->waiting > 0 && !g->saving)
        wake(g, now);
    if (g->keep && (i32)(now - g->keep_at) >= 0) {
        /* Each of these takes the disk a while: one in a turn. */
        if (g->dirty) {
            g->dirty = doc_flush(g->d) != GE_OK;
            g->dirty_at = now;
            if (!g->dirty)
                return 1;
        }
        if (g->places_new) {
            gd_places_sync(g);
            g->places_new = 0;
            return 1;
        }
        g->keep_at = now + GD_CHECK_MS;
        rc = gd_keep_write(g, 1);
        g->keep = rc != GE_OK;
        if (rc != GE_OK)
            gd_log("%s: its state cannot be written: %s", name_of(g), gd_why(rc));
        else
            g->keep_at = now;
        return 1;
    } else if (g->keep) {
        sooner(left, now, now, g->keep_at - now);
    }
    if (g->here == 0 && !g->saving) {
        if (passed(now, g->left_at, GD_UNLOAD_MS)) {
            if (unload(g, 1))
                return 1;
            g->left_at = now;
        }
        sooner(left, now, g->left_at, GD_UNLOAD_MS);
    }
    return 0;
}

u32 gd_docs_work(u32 now, int idle)
{
    static u16 next;                /* they take turns */
    u32 left = OS_NET_EVER;
    u16 i, k;

    if (loading.no != 0)
        loads_tell(now);
    /* Those that are in use have grown. */
    while (mem_avail() < reserve() / 2 && make_room(NULL))
        ;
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
    const u32 from = os_ticks();
    int i;

    /* First that nothing can be lost, then the files, as far as there is time. */
    for (i = 0; i < GD_DOCS; i++)
        if (gd_docs[i] != NULL && doc_flush(gd_docs[i]->d) != GE_OK)
            gd_log("%s: the journal cannot be written", name_of(gd_docs[i]));
    for (i = 0; i < GD_DOCS; i++)
        if (gd_docs[i] != NULL &&
            !unload(gd_docs[i], !passed(os_ticks(), from, GD_END_MS)))
            close_doc(gd_docs[i]);
}
