/* gusdoc.c -- the document service, local back end. See gusdoc.h for the
 * contract and docs/formats/gj.md for the journal's life cycle.
 *
 * Everything is single-threaded, so the operation buffers are shared by all
 * documents. While an operation is being applied and its listeners run they
 * are in use: a listener that calls doc_open, doc_apply, doc_undo, doc_redo
 * or a save, on any document, gets GE_BUSY. It must not close a document. */
#include "doc_int.h"
#include "doclink.h"
#include "guscore.h"
#include <string.h>

#define SAY_BYTES 16384UL       /* a shorter file is read at once */
#define TICK_MS 900         /* between looks at the wall clock */
/* When doc_tick writes the journal. Forcing it to disk takes about 100 ms on
 * the 68010, so it waits for a pause in the typing, within reason. */
#define WRITE_MS 1000       /* age of the oldest entry in the buffer */
#define PAUSE_MS 500        /* without a new entry: the user paused */
#define SYNC_MS 5000        /* age of the oldest entry not on disk */
#define UNDO_SPARE 32       /* room doc_tick keeps free in the undo index */
#define BIG_IO 24576U       /* a multiple of the disk's blocks of 8 KB */
#define AUTHOR_LEN 46U      /* bytes of the first two entries of a journal, */
#define SNAP_LEN 33U        /* at most: with an operation there would be more */
#define OVERDUE_MS 30000U   /* a save point waits so long for pauses */
#define RETRY_MS 60000U     /* until a file is tried again after an error */
#define TELL_MS 10000U      /* until the user is told again of a journal that
                             * cannot be written */
#define RING 64             /* operations of a step collected without a block */

Doc *doc_list;
DocBufs *doc_bufs;
#define opfull doc_opfull
u8 doc_busy;
u16 doc_side_ops = SIDE_OPS;

/* ---- progress ---- */

static DocProgress progress;
static int said;            /* what the user was told last, 0: it is over */

void doc_progress_set(DocProgress fn)
{
    progress = fn;
}

int doc_say(int what, u32 done, u32 all)
{
    if (progress == NULL)
        return 0;
    said = what;
    all = all / 1000 + 1;
    return progress(what, (u16)GUS_MIN(done / all, 999));
}

static u32 load_all;            /* size of the file that is opened; 0: nobody
                                 * is told */

const DocSrvFrom *doc_from;

/* doc_srv_load(): a moment for the others. 1: it has to end. */
static int moment(void)
{
    return doc_from != NULL && doc_say(DOC_P_OPEN, 0, 1);
}

static int load_tell(u32 at)
{
    return doc_say(DOC_P_OPEN, at, load_all);
}

void doc_say_end(void)
{
    if (said != 0 && progress != NULL)
        (void)progress(said, 1000);
    said = 0;
}

/* ---- trouble ---- */

static DocTrouble trouble;

void doc_trouble_set(DocTrouble fn)
{
    trouble = fn;
}

void doc_tell(Doc *d, int what, int status)
{
    if (trouble != NULL && *doc_path(d) != '\0')
        trouble(d, what, status);
}

/* ---- undo index ---- */

/* The saved state can no longer be reached by undo or redo. */
void doc_lose_saved(Doc *d)
{
    d->save_pos = POS_NONE;
}

/* Forgets the oldest half of the undo steps. */
static void undo_drop(Doc *d)
{
    u16 k = (u16)GUS_MIN(d->undo_count / 2, d->undo_pos);
    u32 *idx = (u32 *)mem_lock(d->undo);

    memmove(idx, idx + k, (u16)((d->undo_count - k) * 4U));
    mem_unlock(d->undo);
    d->undo_count = (u16)(d->undo_count - k);
    d->undo_pos = (u16)(d->undo_pos - k);
    if (d->save_pos != POS_NONE)
        d->save_pos = d->save_pos < k ? POS_NONE : (u16)(d->save_pos - k);
}

/* Makes room for some more steps: a bigger block, else by forgetting. */
static void undo_reserve(Doc *d, u16 room)
{
    u16 cap;

    if (d->undo == 0 || d->undo_count + room <= d->undo_cap)
        return;
    cap = (u16)GUS_MIN((u16)(d->undo_cap * 2), UNDO_MAX);
    if (cap > d->undo_cap && mem_resize(d->undo, (u16)(cap * 4)) == GE_OK)
        d->undo_cap = cap;
    else
        undo_drop(d);
}

/* Records a new step that starts at journal offset off. */
static void undo_push(Doc *d, u32 off)
{
    u32 *idx;

    if (d->save_pos != POS_NONE && d->save_pos > d->undo_pos)
        doc_lose_saved(d);
    d->undo_count = d->undo_pos;            /* clears the redo list */
    undo_reserve(d, 1);
    idx = (u32 *)mem_lock(d->undo);
    idx[d->undo_pos] = off;
    mem_unlock(d->undo);
    d->undo_count = ++d->undo_pos;
}

static u32 undo_get(const Doc *d, u16 i)
{
    u32 off = ((u32 *)mem_lock(d->undo))[i];

    mem_unlock(d->undo);
    return off;
}

void doc_undo_clear(Doc *d)
{
    d->undo_pos = d->undo_count = 0;
    doc_lose_saved(d);
    if (d->link != NULL)
        doc_link_fail(d, DOC_L_BROKEN);
}

/* Moves the undo index to a copy of the journal. */
void doc_undo_shift(Doc *d, u32 from, u32 to)
{
    u32 *idx = (u32 *)mem_lock(d->undo);
    u16 i;

    for (i = 0; i < d->undo_count; i++)
        idx[i] = idx[i] - from + to;
    mem_unlock(d->undo);
    if (d->link != NULL) {
        u32 *off[3];

        off[0] = &d->link->clean_off;
        off[1] = &d->link->step_off;
        off[2] = &d->link->rest_off;
        for (i = 0; i < 3; i++)
            if (*off[i] != 0)
                *off[i] = *off[i] >= from ? *off[i] - from + to : 0;
    }
}

int doc_undo_init(Doc *d)
{
    if (d->undo != 0)
        return GE_OK;
    d->undo = mem_alloc(UNDO_MIN * 4);
    d->undo_cap = UNDO_MIN;
    return d->undo != 0 ? GE_OK : GE_NOMEM;
}

/* ---- document file ---- */

int doc_same_file(const FileId *x, const FileId *y)
{
    return x->size == y->size && x->a == y->a && x->b == y->b;
}

/* ---- journal of a document ---- */

u32 doc_journal_end(const Doc *d)
{
    return d->j.size + d->j.len;
}

int doc_put_name(Doc *d, u32 index, const char *name)
{
    u8 b[5 + 1 + 32];
    u16 n, len;

    len = (u16)GUS_MIN(strlen(name), 31);
    n = (u16)gus_vput(b, index);
    b[n++] = (u8)len;
    memcpy(b + n, name, len);
    return jr_append(&d->j, JR_AUTHOR, 0, d->rev, d->clock, index, b,
                     (u16)(n + len));
}

int doc_put_author(Doc *d, u32 index)
{
    char name[32];
    int rc;

    if (os_author_name(name, sizeof name) == GE_TOOBIG)
        name[sizeof name - 1] = '\0';
    rc = doc_put_name(d, index, name);
    if (rc == GE_OK)
        d->author = index;
    return rc;
}

int doc_put_state(Doc *d, int kind, const FileId *id, u32 at, u32 ops)
{
    u8 b[JR_STATE_MAX];
    u16 n = JR_ID;

    gus_put32(b, id->size);
    gus_put32(b + 4, id->a);
    gus_put32(b + 8, id->b);
    if (ops > 0) {
        n = (u16)(n + gus_vput(b + n, doc_journal_end(d) - at));
        n = (u16)(n + gus_vput(b + n, ops));
    }
    d->names_done = 0;
    return jr_append(&d->j, kind, 0, d->rev, d->clock, d->author, b, n);
}

/* Notes that the file on disk now is the current revision. */
int doc_put_snapshot(Doc *d, const FileId *id)
{
    int rc = doc_put_state(d, JR_SNAPSHOT, id, 0, 0);

    if (rc == GE_OK) {
        d->snap_end = doc_journal_end(d);
        d->snap_apart = 0;
        d->ops_since = d->side_ops = 0;
    }
    return rc;
}

/* The entries every journal begins with: who, and which file. */
static int begin_journal(Doc *d)
{
    int rc = doc_put_author(d, 1);

    if (rc == GE_OK)
        rc = doc_put_snapshot(d, &d->file);
    /* What the user did not type is written at the first pause. */
    if (d->made)
        d->side_ops = 0 - (u32)doc_side_ops;
    if (rc == GE_OK) {
        d->later = 0;
        d->sess_start = doc_journal_end(d);
    }
    return rc;
}

/* Before the first operation: the first entries of a journal that has none.
 * On DOS the journal itself is made here, or at the first pause if that comes
 * sooner. */
int doc_need_journal(Doc *d)
{
    int rc = GE_OK, made = d->j.f < 0;

    if (!d->later)
        return GE_OK;
    /* We have the lock, so nobody else can have made one. */
    if (made)
        rc = jr_create(&d->j, d->jpath, d->type->name, OS_EXCL);
    if (rc == GE_OK)
        rc = begin_journal(d);
    if (rc != GE_OK && made)
        jr_drop(&d->j, d->jpath);
    else if (rc != GE_OK)
        d->j.len = 0;
    return rc;
}

/* What reading a whole journal found. The *_all are numbers of OP entries from
 * its beginning. */
typedef struct Scan {
    u32 head;           /* length of the header, 0: it is no journal */
    u8 shared;          /* it is one of a shared document */
    u8 states;          /* there are SNAPSHOTs or POINTs */
    u32 good;           /* end of the last good entry */
    u32 rev, all;       /* there */
    u32 names, names_rev;       /* where WORD entries begin that nothing comes
                         * behind, 0: there are none */
    u8 open;            /* JRS_REV, JRS_BACK, JRS_MERGE: it may not be complete; */
    u32 cut, cut_all, cut_rev;  /* the state in front of it */
    u32 match;          /* the state of our file, by the last SNAPSHOT that
                         * describes it; 0: none does */
    u32 match_all, match_rev;
    u32 match_end;      /* end of that SNAPSHOT */
    u32 point;          /* end of the last POINT, 0: none */
    u32 point_all, point_rev;
    char temp, back;    /* the letters it names, see doc_letters */
    u32 side;           /* the state of the last RECOVER entry after the last
                         * SNAPSHOT of any file, 0: none */
    u32 side_all, side_rev;
    FileId side_id;     /* the file it describes */
    u32 author;         /* index of the current user, 0: none */
    u32 author_end;
    u32 next_author;
} Scan;

static void scan_author(Scan *s, const JrEntry *e, const char *user)
{
    const u8 *p = e->data, *end = p + e->n;
    u32 index, len;
    int k = gus_vget(p, end, &index);

    p += k;
    if (k == 0 || (k = gus_vget(p, end, &len)) == 0)
        return;
    p += k;
    if (index >= s->next_author)
        s->next_author = index + 1;
    if (len == (u32)(end - p) && len == strlen(user) &&
        memcmp(p, user, (u16)len) == 0) {
        s->author = index;
        s->author_end = e->end;
    }
}

/* Whether a journal of `end` bytes ends with a SNAPSHOT of our file, as
 * every cleanly closed one does. */
static int tail_matches(OsFile f, u32 end, const FileId *id, Scan *s)
{
    JrEntry e;
    JrState st;

    if (!jr_tail(f, end, &e, &st) || !doc_same_file(&st.id, id))
        return 0;
    s->good = s->match = s->match_end = end;
    s->rev = s->match_rev = e.rev;
    return 1;
}

/* CRC-32 of a document's file, for journals of version 1. */
static u32 file_crc(const Doc *d)
{
    OsFile f = os_open(d->path, OS_RD);
    u32 crc = 0;
    i16 n;

    if (f < 0)
        return 0;
    while ((n = os_read(f, doc_opbuf, doc_bufs->op_size)) > 0)
        crc = gus_crc32(crc, doc_opbuf, (u16)n);
    os_close(f);
    return crc;
}

/* Whether a SNAPSHOT entry describes our file; *st is the state then. *crc is
 * the file's CRC-32 if *have is set. */
static int is_ours(const Doc *d, const JrEntry *e, const FileId *id,
                   JrState *st, u32 *crc, int *have)
{
    u32 want;

    if (jr_get_state(e, st))
        return doc_same_file(&st->id, id);
    if (e->n != JR_ID1 || gus_get32(e->data) != id->size)
        return 0;
    st->at = e->end;
    st->ops = 0;
    want = gus_get32(e->data + 4);      /* file_crc uses the entry's buffer */
    if (!*have)
        *crc = file_crc(d);
    *have = 1;
    return *crc == want;
}

/* What changes a shared document in several entries is there as a whole or not at
 * all. Looks whether it begins or ends with e, before that is counted. */
static void look_open(Scan *s, const JrEntry *e)
{
    const u8 what = e->kind == JR_SERVER && e->n > 0 ? *e->data : 0;

    if (s->open == JRS_MERGE) {
        if (what == JRS_DONE)
            s->open = 0;
    } else if (what == JRS_REV || what == JRS_BACK || what == JRS_MERGE) {
        /* What is taken back can be a revision that failed. */
        if (what != JRS_BACK || s->open == 0) {
            s->cut = s->good;
            s->cut_all = s->all;
            s->cut_rev = s->rev;
        }
        s->open = what;
    } else if (what != 0 || e->kind == JR_SNAPSHOT || e->kind == JR_POINT ||
               (e->kind == JR_OP && !(e->flags & JRF_REMOTE) &&
                s->open == JRS_REV)) {
        s->open = 0;
    }
}

/* Reads the entries [off, end) into *s. GE_FORMAT: not all are good. */
static int scan_entries(const Doc *d, OsFile f, u32 off, u32 end,
                        const FileId *id, const char *user, Scan *s)
{
    u32 crc = 0;
    int have = 0;
    u16 n = 0;
    JrState st;
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_open(&jr, f, off, end);

    s->good = off;
    while (rc == GE_OK && (rc = jr_brief(&jr, &e)) == GE_OK) {
        if (doc_from != NULL && (++n & 15) == 0 && doc_say(DOC_P_OPEN, e.off, end))
            return GE_CANCEL;
        look_open(s, &e);
        if (e.kind != JR_WORD) {
            s->names = 0;
        } else if (s->names == 0) {
            s->names = s->good;
            s->names_rev = s->rev;
        }
        s->good = e.end;
        s->rev = e.rev;
        if (e.kind == JR_OP) {
            s->all++;
        } else if (e.kind == JR_AUTHOR) {
            scan_author(s, &e, user);
        } else if (e.kind == JR_SNAPSHOT) {
            s->states = 1;
            s->side = 0;
            /* Every operation counts the revision up by one. */
            if (is_ours(d, &e, id, &st, &crc, &have)) {
                s->match = st.at;
                s->match_all = s->all - st.ops;
                s->match_rev = e.rev - st.ops;
                s->match_end = e.end;
            }
        } else if (e.kind == JR_POINT) {
            s->states = 1;
            s->point = e.end;
            s->point_all = s->all;
            s->point_rev = e.rev;
            s->temp = s->back = 0;
            if (e.n >= 2 && os_names_83()) {
                s->temp = (char)e.data[0];
                s->back = (char)e.data[1];
            }
        } else if (e.kind == JR_RECOVER && jr_get_state(&e, &st)) {
            s->side = st.at;
            s->side_all = s->all - st.ops;
            s->side_rev = e.rev - st.ops;
            s->side_id = st.id;
        }
    }
    /* Names come before the operation that made them: without it there are none
     * such. For a record set they would be fields. */
    if (s->names != 0 && (rc == GE_EOF || rc == GE_FORMAT)) {
        s->good = s->names;
        s->rev = s->names_rev;
    }
    /* This counts as the torn end of a crash, too. */
    if (s->open != 0 && (rc == GE_EOF || rc == GE_FORMAT)) {
        s->good = s->cut;
        s->all = s->cut_all;
        s->rev = s->cut_rev;
    }
    return rc == GE_EOF ? GE_OK : rc;
}

/* Reads the journal f of `end` bytes, looking for the last SNAPSHOT of a file
 * like id. Not finding one, or a file that is no journal of
 * this type, is s->match == 0; the status is for read errors only. */
static int scan_journal(const Doc *d, OsFile f, u32 end, const FileId *id,
                        Scan *s)
{
    char user[32];
    JrHead head;
    JrReader jr;
    JrEntry e;
    Scan t;
    u32 start;
    int rc;

    memset(s, 0, sizeof *s);
    s->next_author = 1;
    if (os_author_name(user, sizeof user) == GE_TOOBIG)
        user[sizeof user - 1] = '\0';
    rc = jr_rd_open(&jr, f, 0, end);
    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &head);
    if (rc == GE_FORMAT || rc == GE_VERSION)
        return GE_OK;
    if (rc != GE_OK)
        return rc;
    s->head = head.len;
    s->shared = head.shared;
    if (strncmp(head.type, d->type->name, JR_NAME_MAX - 1) != 0)
        return GE_OK;
    /* The usual case, a clean end and the user who started the journal,
     * must not cost a walk through years of history. */
    start = head.len;
    if (jr_next(&jr, &e) == GE_OK && e.kind == JR_AUTHOR)
        scan_author(s, &e, user);
    if (s->author != 0 && tail_matches(f, end, id, s))
        return GE_OK;
    /* A server knows a place behind which the file is described. */
    rc = GE_FORMAT;
    if (doc_from != NULL && s->author != 0 && doc_from->off > start &&
        doc_from->off < end) {
        t = *s;
        rc = scan_entries(d, f, doc_from->off, end, id, user, s);
        if (s->match == 0 && (rc == GE_OK || rc == GE_FORMAT)) {
            *s = t;
            rc = GE_FORMAT;
        }
    }
    if (s->match == 0 && rc == GE_FORMAT)
        rc = scan_entries(d, f, start, end, id, user, s);
    if (rc != GE_FORMAT)
        return rc;
    /* Damage, or the torn end that a crash leaves. If the file is described
     * behind it, only history is lost; else what came before is good. */
    start = s->good + 1;
    if (jr_resync(f, &start, end) == GE_OK) {
        t = *s;
        s->match = s->point = s->side = 0;
        s->names = 0;
        s->open = 0;
        rc = scan_entries(d, f, start, end, id, user, s);
        if (s->match < start)
            *s = t;
    }
    return rc == GE_IO || rc == GE_CANCEL ? rc : GE_OK;
}

int doc_set_word(Doc *d, const JrEntry *e)
{
    const u8 *p = e->data, *end = p + e->n;
    const char *had;
    char name[32];
    u32 i, len;
    int k = gus_vget(p, end, &i);

    p += k;
    if (k == 0 || (k = gus_vget(p, end, &len)) == 0 ||
        len != (u32)(end - p - k) || len >= sizeof name || i > 0x7FFF)
        return GE_FORMAT;
    if (d->type->names == NULL)
        return GE_OK;
    memcpy(name, p + k, (u16)len);
    name[len] = '\0';
    /* After each save all come once more. */
    had = d->type->names->get(d->model, (int)i);
    return had != NULL && strcmp(had, name) == 0
               ? GE_OK : d->type->names->set(d->model, (int)i, name);
}

#define LONG_OP 200

int doc_replay(Doc *d, OsFile f, u32 off, u32 end, u32 expect, int what,
               u32 *done, u32 *stop)
{
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_open(&jr, f, off, end);

    *stop = end;
    while (rc == GE_OK && (rc = jr_next(&jr, &e)) == GE_OK) {
        if (e.kind == JR_OP)
            rc = d->type->apply(d->model, e.data, e.n);
        else if (e.kind == JR_WORD)
            rc = doc_set_word(d, &e);
        if (rc != GE_OK) {
            *stop = e.off;
            return rc;
        }
        d->rev = e.rev;
        /* A long operation alone takes a server too long already. */
        if (e.kind == JR_OP &&
            ((++*done & (doc_from != NULL ? 1 : 31)) == 0 ||
             (doc_from != NULL && e.n > LONG_OP)) &&
            (expect > SAY_OPS || doc_from != NULL) &&
            doc_say(what, *done, expect))
            return GE_CANCEL;
    }
    return rc == GE_EOF ? GE_OK : rc;
}

/* A bigger buffer for reading a whole document, if there is memory to spare:
 * each system call costs the 68010 as much as copying 5 KB. On DOS they are
 * cheap and memory is not, and a server does something else between two. Returns
 * NULL for doc_iobuf. (Writing is fastest in pieces of 8 KB.) */
#define SRV_IO 1024         /* of doc_iobuf: 0.1 s for a text on the 68010 */
static u8 *big_buffer(void)
{
    return os_names_83() || doc_from != NULL ? NULL : (u8 *)mem_palloc(BIG_IO);
}

int doc_load_model(Doc *d, const char *path, FileId *id)
{
    OsFile f = os_open(path, OS_RD | OS_PLAIN);
    IoRd r;
    u8 *big;
    int rc;

    if (f < 0)
        return f;
    big = big_buffer();
    if (big != NULL)
        io_rd_file(&r, f, big, BIG_IO);
    else
        io_rd_file(&r, f, doc_iobuf, doc_from != NULL ? SRV_IO : sizeof doc_iobuf);
    r.whole = 1;
    if (load_all != 0)
        r.tell = load_tell;
    io_rd_sum(&r, id != NULL);
    rc = d->type->load(&d->model, &r);
    if (rc != GE_OK)
        d->model = NULL;
    /* The sum is over the whole file, however far the type has read. */
    while (rc == GE_OK && id != NULL && io_peek(&r) >= 0)
        if (io_read(&r, doc_opbuf, doc_bufs->op_size) == GE_IO)
            break;
    if (rc == GE_OK)
        rc = io_rd_err(&r);
    if (id != NULL) {
        io_rd_sum(&r, 0);
        id->size = io_rd_tell(&r);
        id->a = r.sum.a;
        id->b = r.sum.b;
    }
    if (io_rd_err(&r) == GE_CANCEL)
        rc = GE_CANCEL;         /* whatever the type makes of half a file */
    mem_pfree(big);
    os_close(f);
    return rc;
}

int doc_file_id(const char *path, FileId *id)
{
    OsFile f = os_open(path, OS_RD);
    IoRd r;
    int rc;

    if (f < 0)
        return f;
    io_rd_file(&r, f, doc_iobuf, sizeof doc_iobuf);
    io_rd_sum(&r, 1);
    while (io_peek(&r) >= 0)
        if (io_read(&r, doc_opbuf, doc_bufs->op_size) == GE_IO)
            break;
    rc = io_rd_err(&r);
    io_rd_sum(&r, 0);
    id->size = io_rd_tell(&r);
    id->a = r.sum.a;
    id->b = r.sum.b;
    os_close(f);
    return rc;
}

void doc_drop_model(Doc *d)
{
    if (d->model != NULL)
        d->type->destroy(d->model);
    d->model = NULL;
}

/* Reads the document's file, or makes the empty one if there is none. */
static int load_file(Doc *d, FileId *id)
{
    return d->nofile ? d->type->create(&d->model)
                     : doc_load_model(d, d->path, id);
}

/* Replaces the model, which is the document's file, by the recovery snapshot
 * of the scan. There may not be memory for both. If the snapshot is not what
 * the journal says, the file is read again and *used is 0. */
static int load_side(Doc *d, const Scan *s, int *used)
{
    char path[GUS_PATH_MAX];
    FileId id;

    *used = 0;
    if (doc_side_path(d, path, sizeof path) != GE_OK)
        return GE_OK;
    doc_drop_model(d);
    if (doc_load_model(d, path, &id) == GE_OK &&
        doc_same_file(&id, &s->side_id)) {
        *used = 1;
        return GE_OK;
    }
    doc_drop_model(d);
    return d->made ? GE_FORMAT : load_file(d, NULL);
}

/* The journal does not belong to the file: keeps a copy under another name
 * and starts again in the same file, whose lock is that of the document. */
static int set_aside(Doc *d, u32 size, const DocLockInfo *me)
{
    int rc = jr_keep_aside(&d->j, size, d->jpath);

    if (rc == GE_OK)
        rc = jr_restart(&d->j, d->type->name, me);
    if (rc == GE_OK)
        d->later = 1;
    return rc;
}

/* Cuts the journal after the state of the file on disk. */
static int cut_to_file(Doc *d)
{
    Journal *j = &d->j;
    i32 end;
    int rc;

    if (!d->snap_apart) {
        if (j->size > d->snap_end)
            return jr_cut(j, d->snap_end);
        j->len = (u16)(d->snap_end - j->size);
        /* A write that failed because the disk was full can have left whole
         * entries in the file. */
        end = os_seek(j->f, 0, OS_SEEK_END);
        if (end < 0)
            return (int)end;
        if ((u32)end <= j->size)
            return GE_OK;
        j->unsynced = 1;
        return os_truncate(j->f, j->size);
    }
    /* The SNAPSHOT lies among what is to go. Another takes the place of the
     * first of that; the two zeros end the journal there if the power fails
     * before it is cut. */
    j->size = d->snap_end;
    j->len = 0;
    d->rev -= d->ops_since;
    rc = doc_put_snapshot(d, &d->file);
    if (rc != GE_OK)
        return rc;
    j->buf[j->len++] = 0;
    j->buf[j->len++] = 0;
    rc = jr_sync(j);
    return rc == GE_OK ? jr_cut(j, d->snap_end) : rc;
}

/* Continues the journal that is open in d->j.f, whose scan matched the
 * file: brings the model to the save point, recovers unsaved work, cuts what
 * is torn or unwanted. */
static int resume_journal(Doc *d, const Scan *s, u32 filesize, int norecover,
                          DocOpenInfo *info)
{
    const int pending = s->point > s->match;
    u32 save = pending ? s->point : s->match, stop, done = 0,
        save_all = pending ? s->point_all : s->match_all,
        cut = norecover && s->all > save_all ? save : s->good,
        want = cut == save ? save_all : s->all,
        from = s->match, base = s->match_all;
    int rc = GE_OK, used = 0;

    d->snap_end = s->match;
    d->snap_apart = s->match_end > s->match;
    d->rev = s->match_rev;
    /* On Unix nobody else uses the name; a crash can have left the file
     * without its entry. */
    d->side = s->side != 0 || (s->all > base && !os_names_83());
    if (s->side > s->match && s->side <= cut) {
        rc = load_side(d, s, &used);
        if (rc != GE_OK)
            return rc;
        if (used) {
            from = s->side;
            base = s->side_all;
            d->rev = s->side_rev;
        }
    }
    if (rc == GE_OK && want > base)
        rc = doc_replay(d, d->j.f, from, cut, want - base, DOC_P_REPLAY,
                        &done, &stop);
    else if (rc == GE_OK && !used)
        d->rev = s->all > save_all ? (pending ? s->point_rev : s->match_rev)
                                   : s->rev;
    if (rc != GE_OK && (rc == GE_NOMEM || rc == GE_CANCEL || want <= base ||
                        stop == cut))
        return rc;
    if (rc != GE_OK) {
        /* An operation that does not fit the model. What came before it is
         * kept; the whole journal stays aside. */
        cut = stop;
        info->journal_dropped = (u8)(rc == GE_VERSION ? DOC_DROPPED_OLD : 1);
        if (cut < s->match_end) {
            doc_drop_model(d);
            rc = load_file(d, NULL);
            return rc == GE_OK ? set_aside(d, filesize, &info->lock) : rc;
        }
        rc = GE_OK;
    }
    d->ops_since = base + done - s->match_all;
    d->side_ops = used ? s->side_all - s->match_all : 0;
    if (pending && cut >= save) {
        d->point = save;
        d->point_ops = save_all - s->match_all;
        d->point_rev = s->point_rev;
        d->temp = s->temp;
        d->back = s->back;
        d->work = 1;
        info->completed = 1;
    } else {
        save_all = s->match_all;
    }
    if (base + done > save_all) {
        info->recovered = 1;
        info->recovered_ops = GUS_MIN(done, base + done - save_all);
        doc_lose_saved(d);
    }
    if (norecover)
        doc_drop_side(d);
    if (cut < filesize) {
        if (info->journal_dropped)
            rc = jr_keep_aside(&d->j, filesize, d->jpath);
        if (rc == GE_OK && cut < s->match_end)
            rc = cut_to_file(d);
        else if (rc == GE_OK)
            rc = jr_cut(&d->j, cut);
        if (rc != GE_OK)
            return rc;
    }
    if (s->author != 0 && s->author_end <= d->j.size)
        d->author = s->author;
    else
        rc = doc_put_author(d, s->next_author);
    return rc;
}

/* Brings a document that is read without its lock to its last save point, if
 * the file, which is like id, is not complete. f: the journal. */
static int read_point(Doc *d, OsFile f, const FileId *id)
{
    i32 end = os_seek(f, 0, OS_SEEK_END);
    u32 done = 0, stop;
    Scan s;
    int rc;

    if (end <= 0)
        return (int)end;
    rc = scan_journal(d, f, (u32)end, id, &s);
    if (rc != GE_OK || s.match == 0 || s.point <= s.match)
        return rc;
    rc = doc_replay(d, f, s.match, s.point, s.point_all - s.match_all,
                    DOC_P_REPLAY, &done, &stop);
    d->rev = s.point_rev;
    if (rc != GE_OK && rc != GE_NOMEM && rc != GE_CANCEL && stop != s.point) {
        /* The file alone is a document, too. */
        doc_drop_model(d);
        rc = load_file(d, NULL);
    }
    return rc;
}

/* The operations of a shared document that the server does not have are read from
 * its journal, wherever they are in it: the model gives names the numbers that they
 * had there last. */
static int keep_numbers(Doc *d)
{
    JrReader jr;
    JrHead h;
    JrEntry e;
    u32 from = 0;
    u16 n = 0;
    int rc;

    /* Those of fields are their places, which operations see to. */
    if (d->type->names == NULL || d->type->co == NULL || d->type->co->words == NULL)
        return GE_OK;
    if (doc_from != NULL && doc_from->names != 0 && doc_from->names <= d->j.size) {
        /* A server knows where all of them are once more, or that there were none. */
        rc = jr_rd_open(&jr, d->j.f, doc_from->names, d->j.size);
        if (rc == GE_OK)
            rc = jr_brief(&jr, &e);
        if (rc == GE_OK || rc == GE_EOF)
            from = doc_from->names;
    }
    rc = jr_rd_open(&jr, d->j.f, from, d->j.size);
    if (rc == GE_OK && from == 0)
        rc = jr_rd_header(&jr, &h);
    while (rc == GE_OK && (rc = jr_pass(&jr, &e)) == GE_OK) {
        if (doc_from != NULL && (++n & 15) == 0 &&
            doc_say(DOC_P_OPEN, e.off, d->j.size))
            rc = GE_CANCEL;
        if (e.kind != JR_WORD)
            continue;
        if (e.n > 0 && e.data[0] == 0)  /* number 0: all follow */
            d->names_at = e.off;
        rc = doc_set_word(d, &e);
    }
    d->names_done = 0;
    return rc == GE_EOF ? GE_OK : rc;
}

/* Reads the journal of a locked document whose file is `file`. */
static int attach_journal(Doc *d, int flags, DocOpenInfo *info)
{
    Scan s;
    i32 end;
    int rc;

    if (d->later)
        return GE_OK;
    if (d->j.f < 0) {
        /* DOS: the lock did not open it. */
        d->j.f = os_open(d->jpath, OS_RDWR);
        if (d->j.f == GE_NOTFOUND) {
            d->j.f = -1;
            d->later = 1;
            return GE_OK;
        }
        if (d->j.f < 0)
            return d->j.f;
        end = os_seek(d->j.f, 0, OS_SEEK_END);
        if (end < 0)
            return (int)end;
        d->j.size = (u32)end;
    }
    end = (i32)d->j.size;
    if (end == 0) {
        /* DOS: nothing was written before a crash. */
        jr_drop(&d->j, d->jpath);
        d->later = 1;
        return GE_OK;
    }
    rc = scan_journal(d, d->j.f, (u32)end, &d->file, &s);
    if (rc == GE_OK && d->stray && s.match == 0) {
        d->made = 1;
        d->file.size = MADE_SIZE;
        rc = scan_journal(d, d->j.f, (u32)end, &d->file, &s);
        d->made = s.match != 0;
    }
    if (rc != GE_OK)
        return rc;
    if (s.head == (u32)end ||
        (s.head != 0 && s.match == 0 && s.all == 0 && !s.states &&
         (u32)end - s.good <= (s.good > s.head ? SNAP_LEN : AUTHOR_LEN))) {
        /* DOS: only a header, perhaps of another type. Or the power failed
         * while the first entries were written. */
        d->later = 1;
        return jr_restart(&d->j, d->type->name, &info->lock);
    }
    /* It is worth nothing without its file, or what stands for that. */
    if (d->stray && (s.match == 0 || (d->made && s.side == 0)))
        return GE_FORMAT;
    d->j.shared = s.shared;
    if (s.match != 0) {
        rc = resume_journal(d, &s, (u32)end, flags & DOC_NORECOVER, info);
        return rc == GE_OK && s.shared ? keep_numbers(d) : rc;
    }
    d->side = s.side != 0;
    doc_drop_side(d);
    rc = set_aside(d, (u32)end, &info->lock);
    if (rc == GE_OK)
        info->journal_dropped = 1;
    return rc;
}

/* Closes a journal. With drop != 0 the entries after the last save go;
 * else everything is written out for recovery. */
void doc_finish_journal(Doc *d, int drop)
{
    if (d->j.f < 0)
        return;
    if (d->later || d->path[0] == '\0' || (d->nofile && drop)) {
        /* It has no entries, or there is no document file this could be the
         * history of. */
        doc_drop_side(d);
        jr_drop(&d->j, d->jpath);
        return;
    }
    if (drop)
        doc_drop_side(d);
    if (drop && d->point != 0 && d->ops_since > d->point_ops) {
        (void)jr_cut(&d->j, d->point);
    } else if (drop && d->point == 0 && d->ops_since > 0 &&
               cut_to_file(d) != GE_OK) {
        /* If it cannot be cut the history goes too: dropped work must not
         * come back at the next opening. */
        jr_drop(&d->j, d->jpath);
        return;
    }
    /* Nobody is left to tell about an error. */
    if (jr_sync(&d->j) == GE_OK && drop && d->point == 0 &&
        (d->hist_max == 0 || d->j.size / HIST_OVER > d->hist_max) &&
        !doc_unsettled(d))
        doc_prune(d);
    jr_close(&d->j);
}

/* ---- opening and closing ---- */

/* The buffers go with the last document. */
static u16 buf_users;

int doc_bufs_get(void)
{
    if (doc_busy)
        return GE_BUSY;
    if (buf_users == 0) {
        doc_bufs = (DocBufs *)mem_palloc(sizeof *doc_bufs);
        if (doc_bufs == NULL)
            return GE_NOMEM;
        doc_bufs->win_f = -1;
        doc_bufs->op = doc_bufs->small;
        doc_bufs->op_size = OP_SMALL;
    }
    buf_users++;
    return GE_OK;
}

int doc_op_grow(void)
{
    u8 *p;

    if (doc_bufs->op_size >= JR_BODY_MAX)
        return GE_OK;
    p = (u8 *)mem_palloc(JR_BODY_MAX);
    if (p == NULL)
        return GE_NOMEM;
    doc_bufs->op = p;
    doc_bufs->op_size = JR_BODY_MAX;
    return GE_OK;
}

void doc_op_shrink(void)
{
    if (doc_bufs->op != doc_bufs->small)
        mem_pfree(doc_bufs->op);
    doc_bufs->op = doc_bufs->small;
    doc_bufs->op_size = OP_SMALL;
}

int doc_invert(const Doc *d, const u8 *op, u16 n, int in, u8 **out, u16 *len)
{
    int rc;

    *out = in == IN_FULL ? doc_opfull : doc_opbuf;
    rc = d->type->invert(op, n, *out, in == IN_FULL ? DOC_OP_MAX
                                                    : doc_bufs->op_size, len);
    if (rc != GE_TOOBIG || in == IN_FULL || doc_bufs->op_size >= JR_BODY_MAX)
        return rc;
    rc = doc_op_grow();
    *out = doc_opbuf;
    return rc == GE_OK ? d->type->invert(op, n, *out, doc_bufs->op_size, len)
                       : rc;
}

void doc_bufs_put(void)
{
    doc_op_shrink();
    if (--buf_users == 0) {
        mem_pfree(doc_bufs);
        doc_bufs = NULL;
    }
}

Doc *doc_alloc(const DocType *type)
{
    Doc *d = (Doc *)mem_pcalloc(sizeof *d);

    if (d == NULL)
        return NULL;
    if (doc_bufs_get() != GE_OK) {
        mem_pfree(d);
        return NULL;
    }
    d->type = type;
    d->j.f = -1;
    d->brk = 1;
    d->hist_max = doc_hist_bytes;
    return d;
}

/* Frees a document's memory and handles; files stay as they are. */
static void doc_free(Doc *d)
{
    Doc **p;

    for (p = &doc_list; *p != NULL; p = &(*p)->next) {
        if (*p == d) {
            *p = d->next;
            break;
        }
    }
    jr_close(&d->j);
    doc_job_free(d);
    doc_shrink_free(d);
    doc_link_free(d);
    doc_drop_model(d);
    doc_bufs_put();
    mem_free(d->undo);
    mem_pfree(d);
}

void doc_abandon(Doc *d)
{
    doc_free(d);
}

void doc_unlock(Doc *d)
{
    if (d->locked)
        lk_release(d->path, d->lock_time);
    d->locked = 0;
}

/* Notes that d has the lock it got. */
void doc_set_locked(Doc *d, const LkGot *got)
{
    d->locked = 1;
    d->lock_new = got->f < 0;
    d->lock_time = got->info.time;
}

/* Takes the lock for opening; not getting it makes the document read-only.
 * st describes the file, if there is one. */
static int lock_for_open(Doc *d, const OsStat *st, DocOpenInfo *info)
{
    static LkGot got;
    int rc = lk_take(d->path, d->jpath, d->type->name, d->nofile ? NULL : st,
                     &got);

    if (rc == GE_OK) {
        doc_set_locked(d, &got);
        info->lock = got.info;
        d->j.f = got.f;
        d->j.size = got.size;
        d->later = got.empty;
        return GE_OK;
    }
    d->read_only = 1;
    if (rc == GE_LOCKED) {
        info->lock = got.info;
        info->locked_by_other = 1;
    } else if (rc == GE_PERM || rc == GE_UNSUPPORTED) {
        info->no_journal = 1;
    } else {
        return rc;
    }
    return GE_OK;
}

static int open_named(Doc *d, const char *path, int flags, DocOpenInfo *info)
{
    char alt[GUS_PATH_MAX];
    OsFile f = -1;
    OsStat st;
    FileId id;
    int rc;

    if (gus_strlcpy(d->path, path, sizeof d->path) >= sizeof d->path)
        return GE_TOOBIG;
    /* The longest companion name must fit too, or a save would fail. */
    rc = os_path_sidecar(d->jpath, sizeof d->jpath, path, 'j');
    if (rc == GE_OK)
        rc = jr_alt_path(alt, sizeof alt, d->jpath, 't');
    if (rc != GE_OK)
        return rc;
    d->stray = (u8)doc_is_stray(path);
    doc_settle_yield(path);
    rc = os_stat(d->stray ? d->jpath : path, &st);
    if (rc == GE_NOTFOUND && !d->stray && doc_mend(path, d->jpath, d->type->name, 0)) {
        info->completed = 1;
        rc = os_stat(path, &st);
    }
    if (d->stray ? rc == GE_OK : rc == GE_NOTFOUND && (flags & DOC_CREATE))
        d->nofile = 1;
    else if (rc != GE_OK)
        return rc;
    else if (st.is_dir)
        return GE_PERM;
    d->read_only = (flags & DOC_READONLY) || (!d->nofile && st.read_only);
    if (!d->read_only && !d->batch) {
        rc = lock_for_open(d, &st, info);
        if (rc == GE_OK && d->stray && !d->locked)
            rc = info->locked_by_other ? GE_LOCKED : GE_PERM;
        if (rc != GE_OK)
            return rc;
        /* Someone may have saved it before we had the lock. */
        if (d->nofile && os_stat(path, &st) == GE_OK)
            d->nofile = 0;
    }
    /* First the journal: a file that is completed meanwhile is described by
     * the end of it. */
    if (!d->locked && !d->nofile)
        f = os_open(d->jpath, OS_RD);
    if (moment())
        return GE_CANCEL;
    if (!d->nofile && !(flags & DOC_NOJOURNAL) &&
        (st.size >= SAY_BYTES || doc_from != NULL))
        load_all = st.size;
    rc = load_file(d, d->locked ? &d->file : f >= 0 ? &id : NULL);
    load_all = 0;
    if (rc == GE_OK && d->type->get_rev != NULL)
        d->rev = d->type->get_rev(d->model);
    if (rc == GE_OK && f >= 0)
        rc = read_point(d, f, &id);
    if (f >= 0) {
        jr_forget();
        os_close(f);
    }
    if (rc != GE_OK || !d->locked)
        return rc;
    if (os_names_83() && !d->nofile)
        doc_tidy(path, d->jpath, &d->file);
    if (moment())
        return GE_CANCEL;
    rc = attach_journal(d, flags, info);
    if (rc == GE_PERM && !info->recovered) {
        /* The journal, or the directory, is someone else's: changes could
         * not be kept. */
        jr_close(&d->j);
        d->later = 0;
        doc_unlock(d);
        d->read_only = 1;
        info->no_journal = 1;
        return GE_OK;
    }
    return rc;
}

static int open_untitled(Doc *d)
{
    int rc = d->type->create(&d->model);

    if (rc != GE_OK)
        return rc;
    if (d->read_only)           /* a text only to be looked at */
        return GE_OK;
    if (d->type->get_rev != NULL)
        d->rev = d->type->get_rev(d->model);
    if (d->batch)
        return GE_OK;
    if (d->stray && doc_stray_begin(d) == GE_OK)
        return GE_OK;
    d->stray = d->made = 0;
    /* Undo needs a journal, even if nothing can be recovered from it. A
     * system without a usable temporary directory only loses undo. */
    if (os_tmp_name(d->jpath, sizeof d->jpath) != GE_OK)
        return GE_OK;
    d->later = 1;
    rc = doc_need_journal(d);
    d->later = 0;
    return d->j.f < 0 ? GE_OK : rc;
}

static const DocRemote *remote;

void doc_remote_set(const DocRemote *r)
{
    remote = r;
}

/* One look for a file, and only for those that have a link file more than that. */
static void tell_remote(Doc *d)
{
    char path[GUS_PATH_MAX];
    OsStat st;

    if (os_path_sidecar(path, sizeof path, d->path, 'k') == GE_OK &&
        os_stat(path, &st) == GE_OK)
        remote->opened(d);
}

int doc_open(Doc **out, const DocType *type, const char *path, int flags,
             DocOpenInfo *info)
{
    static DocOpenInfo unwanted;
    Doc *d;
    int rc;

    *out = NULL;
    if (info == NULL)
        info = &unwanted;
    memset(info, 0, sizeof *info);
    if (doc_busy)
        return GE_BUSY;
    if (path != NULL && *path == '\0')
        path = NULL;
    if (path == NULL && !(flags & DOC_CREATE))
        return GE_RANGE;
    d = doc_alloc(type);
    if (d == NULL)
        return GE_NOMEM;
    d->batch = (flags & DOC_NOJOURNAL) != 0;
    d->read_only = path == NULL && (flags & DOC_READONLY);
    d->stray = path == NULL && (flags & DOC_KEEP);
    d->made = d->stray && (flags & DOC_MADE);
    d->clock = doc_clock();
    d->tick = os_ticks() - TICK_MS;
    rc = path != NULL ? open_named(d, path, flags, info) : open_untitled(d);
    doc_op_shrink();
    doc_say_end();
    if (rc == GE_OK && (d->j.f >= 0 || d->later))
        rc = doc_undo_init(d);
    if (rc != GE_OK) {
        if (d->later)
            jr_drop(&d->j, d->jpath);
        doc_unlock(d);
        doc_free(d);
        return rc;
    }
    d->sess_start = doc_journal_end(d);
    /* Making the journal smaller takes that the file is what it ends with. */
    d->shrunk = d->later || d->j.f < 0 || !d->locked || d->ops_since != 0 ||
                d->snap_apart;
    d->j.fresh = 1;             /* the first tick sets the times */
    info->read_only = d->read_only;
    d->next = doc_list;
    doc_list = d;
    *out = d;
    if (remote != NULL && d->locked)
        tell_remote(d);
    return GE_OK;
}

int doc_read(void **model, const DocType *type, const char *path)
{
    Doc *d;
    int rc = doc_open(&d, type, path, DOC_READONLY | DOC_NOJOURNAL, NULL);

    *model = NULL;
    if (rc != GE_OK)
        return rc;
    *model = d->model;
    d->model = NULL;
    doc_free(d);
    return GE_OK;
}

static void close_doc(Doc *d, int drop)
{
    if (d == NULL || doc_busy)
        return;
    if (d->share != 0 && remote != NULL)
        remote->closing(d, drop);
    drop = drop || !doc_modified(d);
    if (d->point != 0)
        doc_settle_point(d, drop);
    doc_stop_slices(d);
    doc_finish_journal(d, drop);
    doc_unlock(d);
    doc_free(d);
}

void doc_close(Doc *d)
{
    close_doc(d, 0);
}

void doc_discard(Doc *d)
{
    close_doc(d, 1);
}

/* ---- queries ---- */

void *doc_model(Doc *d)
{
    return d->model;
}

const DocType *doc_type(const Doc *d)
{
    return d->type;
}

const char *doc_path(const Doc *d)
{
    return d->stray ? "" : d->path;
}

int doc_read_only(const Doc *d)
{
    return d->read_only;
}

int doc_modified(const Doc *d)
{
    return d->save_pos != d->undo_pos;
}

u8 doc_state(const Doc *d)
{
    u8 s = (u8)(1 + (d->share << 5));

    if (d->save_err)
        s |= 2;
    if (d->point)
        s |= 4;
    if (d->read_only)
        s |= 8;
    if (d->undo_pos != d->save_pos)
        s |= 16;
    return d->path[0] ? s : (u8)(s - 1);
}

int doc_share(const Doc *d)
{
    return d->share;
}

u32 doc_revision(const Doc *d)
{
    return d->rev;
}

/* ---- listeners ---- */

int doc_listen(Doc *d, DocListener fn, void *ctx)
{
    if (d->listeners >= DOC_LISTEN_MAX)
        return GE_NOMEM;
    d->listener[d->listeners].fn = fn;
    d->listener[d->listeners].ctx = ctx;
    d->listeners++;
    return GE_OK;
}

void doc_unlisten(Doc *d, DocListener fn, void *ctx)
{
    int i;

    for (i = 0; i < d->listeners; i++)
        if (d->listener[i].fn == fn && d->listener[i].ctx == ctx)
            break;
    if (i == d->listeners)
        return;
    d->listeners--;
    memmove(&d->listener[i], &d->listener[i + 1],
            (u16)((d->listeners - i) * sizeof d->listener[0]));
    if (i <= d->notifying)
        d->notifying--;         /* a listener removed itself or an earlier */
}

void doc_notify(Doc *d, const u8 *op, u16 n, int origin)
{
    for (d->notifying = 0; d->notifying < (i8)d->listeners; d->notifying++)
        d->listener[d->notifying].fn(d->listener[d->notifying].ctx, d, op, n,
                                     origin);
    d->notifying = -1;
}

/* ---- changing ---- */

/* Journals the names that are not in it yet: the next operation may use
 * them. */
static int put_names(Doc *d)
{
    const char *s;
    u8 b[5 + 5 + 32];
    u16 n, len;
    int rc = GE_OK;

    while (d->type->names != NULL && rc == GE_OK &&
           (s = d->type->names->get(d->model, d->names_done)) != NULL) {
        len = (u16)GUS_MIN(strlen(s), 31);
        n = (u16)gus_vput(b, (u32)d->names_done);
        n = (u16)(n + gus_vput(b + n, len));
        memcpy(b + n, s, len);
        if (d->names_done == 0)
            d->names_at = doc_journal_end(d);
        rc = jr_append(&d->j, JR_WORD, 0, d->rev, d->clock, d->author, b,
                       (u16)(n + len));
        if (rc == GE_OK)
            d->names_done++;
    }
    return rc;
}

/* The journal cannot be written, or can again (GE_OK). The user is told once,
 * and again from time to time. */
static void keep_state(Doc *d, int rc, u32 now)
{
    const int was = d->keep_err;

    d->keep_err = rc;
    if (rc == was && (rc == GE_OK || now - d->told_at < TELL_MS))
        return;
    d->told_at = now;
    doc_tell(d, DOC_T_JOURNAL, rc);
}

/* Applies a full operation, journals it and tells the listeners. spare: IN_*,
 * the buffer that is overwritten. */
static int perform(Doc *d, const u8 *op, u16 n, int spare, int jflags,
                   int origin)
{
    u8 *back;
    u16 len;
    int rc;

    doc_busy = 1;
    if (d->take != NULL)
        doc_take_room(d, n, spare);
    rc = d->served && d->read_only ? GE_NOMEM : d->type->apply(d->model, op, n);
    if (rc == GE_OK && d->j.f >= 0) {
        rc = put_names(d);
        if (rc == GE_OK)
            rc = jr_append(&d->j, JR_OP, jflags, d->rev + 1, d->clock,
                           d->author, op, n);
        /* The disk is full: what cannot be journalled must not happen. */
        if (rc != GE_OK &&
            (doc_invert(d, op, n, spare, &back, &len) != GE_OK ||
             d->type->apply(d->model, back, len) != GE_OK))
            doc_undo_clear(d);
        /* No change is refused before the user knows why. */
        if (rc != GE_OK && d->keep_err == GE_OK)
            keep_state(d, rc, os_ticks());
    }
    if (rc == GE_OK) {
        d->rev++;
        d->ops_since++;
        if (d->take != NULL)
            doc_take_add(d, op, n);
        doc_notify(d, op, n, origin);
    }
    doc_busy = 0;
    return rc;
}

#define SURE_OP 512         /* the inverse of an operation that is no longer fits
                             * into OP_SMALL: none grows to more than six times
                             * its length (a change of attributes, each run) */

/* The long operation in doc_opfull is about to be performed: sees to it that its
 * inverse has room in doc_opbuf. If the journal cannot be written the operation
 * has to be taken back, and memory may be as full as the disk. GE_NOMEM:
 * it must not be performed. The inverse is made only if there is no room for the
 * longest there is: that takes as long as the operation itself. */
static int back_ready(const Doc *d, u16 n)
{
    u8 *back;
    u16 len;

    return d->j.f >= 0 && doc_op_grow() != GE_OK &&
           doc_invert(d, doc_opfull, n, IN_OP, &back, &len) == GE_NOMEM
               ? GE_NOMEM : GE_OK;
}

int doc_apply_as(Doc *d, const u8 *op, u16 n, int jflags, int origin,
                 u32 author, DocDone *done)
{
    u32 me;
    u16 len = 0;
    int rc;

    done->len = 0;
    if (doc_busy)
        return GE_BUSY;
    if (d->read_only)
        return GE_PERM;
    rc = d->type->complete(d->model, op, n, opfull, sizeof opfull, &len);
    if (rc == GE_OK && len > 0)
        rc = doc_need_journal(d);
    if (rc != GE_OK || len == 0)
        return rc;
    done->off = doc_journal_end(d);
    if (len > SURE_OP)
        rc = back_ready(d, len);
    me = d->author;
    if (author != 0)
        d->author = author;
    if (rc == GE_OK)
        rc = perform(d, opfull, len, IN_OP, jflags, origin);
    if (author != 0)
        d->author = me;
    if (doc_bufs->op_size != OP_SMALL)
        doc_op_shrink();
    if (rc == GE_OK)
        done->len = len;
    /* Batches are no undo steps: without this doc_close() would take them for
     * nothing and cut them off the journal. */
    if (rc == GE_OK && d->served)
        doc_lose_saved(d);
    return rc;
}

int doc_apply(Doc *d, const u8 *op, u16 n, int flags)
{
    DocDone done;
    int rc, jflags = 0;

    if (flags & DOC_NOUNDO)
        jflags = JRF_NOUNDO;
    else if ((flags & DOC_JOIN) && !d->brk)
        jflags = JRF_JOIN;
    if (d->link != NULL && (flags & DOC_DERIVED))
        jflags |= JRF_DERIVED;
    rc = doc_apply_as(d, op, n, jflags, DOC_FROM_LOCAL, 0, &done);
    if (rc != GE_OK || done.len == 0)
        return rc;
    if (d->link != NULL) {
        doc_lose_saved(d);
        if (!(jflags & JRF_NOUNDO))
            d->brk = 0;
        doc_link_did(d, done.len, done.off, jflags, DOC_FROM_LOCAL);
    } else if (jflags == JRF_NOUNDO || d->j.f < 0) {
        doc_lose_saved(d);
    } else if (jflags == 0) {
        undo_push(d, done.off);
        d->brk = 0;
    }
    return GE_OK;
}

void doc_undo_break(Doc *d)
{
    d->brk = 1;
}

int doc_can_undo(const Doc *d)
{
    if (d->link != NULL)
        return d->link->undo.n > 0;
    return d->undo_pos > 0;
}

int doc_can_redo(const Doc *d)
{
    if (d->link != NULL)
        return d->link->redo.n > 0;
    return d->undo_pos < d->undo_count;
}

/* Reads the entry at offset off, which ends at or before limit, into
 * doc_opbuf. */
static int read_entry(Doc *d, u32 off, u32 limit, JrEntry *e)
{
    JrReader jr;
    int rc = jr_rd_near(&jr, &d->j, off, limit);

    if (rc == GE_OK)
        rc = jr_next(&jr, e);
    return rc == GE_EOF ? GE_FORMAT : rc;
}

/* Finds the journal range [*from, *to) that contains step i, and makes sure
 * it is in the file. */
static int step_range(Doc *d, u16 i, u32 *from, u32 *to)
{
    *from = undo_get(d, i);
    *to = i + 1U < d->undo_count ? undo_get(d, (u16)(i + 1))
                                 : doc_journal_end(d);
    return *to > d->j.size ? jr_write(&d->j) : GE_OK;
}

/* Walks the step (or rest of a step) that starts at offset from, not beyond
 * to; with all != 0 everything up to there. Counts its operations, keeps the offsets of the last cap of them in
 * ring (number i at i % cap; *next is where another would go) and finds the
 * end of the last one. */
static int scan_step(Doc *d, u32 from, u32 to, int all, u32 *ring, u16 cap,
                     u32 *count, u16 *next, u32 *end)
{
    JrReader jr;
    JrEntry e;
    int rc = jr_rd_near(&jr, &d->j, from, to);

    *count = 0;
    *next = 0;
    *end = from;
    while (rc == GE_OK && (rc = jr_next(&jr, &e)) == GE_OK) {
        if (e.kind != JR_OP || (!all && (e.flags & JRF_NOUNDO)))
            continue;
        if (!all && *count > 0 && (e.flags & (JRF_JOIN | JRF_UNDO | JRF_REDO)) !=
                              JRF_JOIN)
            return GE_OK;
        ring[*next] = e.off;
        if (++*next == cap)
            *next = 0;
        ++*count;
        *end = e.end;
    }
    return rc == GE_EOF ? GE_OK : rc;
}

/* A block for the offsets of a long step, or 0: then the small ring has to
 * do, with more passes over the journal. */
static MemH ring_alloc(u32 count, u16 *cap)
{
    u16 want = (u16)GUS_MIN(count, UNDO_MAX);
    MemH h = 0;

    for (; want > RING; want /= 2) {
        h = mem_alloc((u16)(want * 4));
        if (h != 0) {
            *cap = want;
            break;
        }
    }
    return h;
}

/* Applies the inverse of the operation at offset off, before limit. */
static int undo_entry(Doc *d, u32 off, u32 limit, int jflags)
{
    JrEntry e;
    u16 len = 0;
    int rc = read_entry(d, off, limit, &e);

    if (rc != GE_OK)
        return rc;
    rc = d->type->invert(e.data, e.n, opfull, sizeof opfull, &len);
    if (rc == GE_OK && len > SURE_OP)
        rc = back_ready(d, len);
    if (rc != GE_OK)
        return rc;
    return perform(d, opfull, len, IN_OP, jflags, DOC_FROM_UNDO);
}

/* Undoes the operations of one step within [from, to), last first; or all of
 * them, which is no undo and not part of it; what: for the progress. On an
 * error the operations from offset *stop on are undone, the others not. */
static int run_back(Doc *d, u32 from, u32 to, int all, int what, u32 *stop)
{
    static u32 small[RING];
    MemH block = 0;
    u32 count, end, off, *ring, done = 0, sum = 0;
    u16 cap = RING, next, i, k;
    int rc, jflags = all ? JRF_NOUNDO : JRF_UNDO, tried = 0;

    *stop = to;
    for (;;) {
        ring = block ? (u32 *)mem_lock(block) : small;
        rc = scan_step(d, from, to, all, ring, cap, &count, &next, &end);
        if (block)
            mem_unlock(block);
        if (rc != GE_OK || count == 0)
            break;
        if (count > cap && !tried) {
            tried = 1;
            block = ring_alloc(count, &cap);
            if (block)
                continue;
        }
        if (sum == 0)
            sum = count;
        k = (u16)GUS_MIN(count, cap);
        for (i = 0; i < k && rc == GE_OK; i++) {
            next = (u16)((next == 0 ? cap : next) - 1);
            /* The model may use memory blocks: do not hold a lock. */
            off = block ? ((u32 *)mem_lock(block))[next] : small[next];
            if (block)
                mem_unlock(block);
            rc = undo_entry(d, off, to, jflags);
            if (rc == GE_OK)
                *stop = to = off;
            if (!all)
                jflags = JRF_UNDO | JRF_JOIN;
            else if ((++done & 31) == 0 && sum > SAY_OPS)
                (void)doc_say(what, done, sum);
        }
        if (rc != GE_OK || count <= cap)
            break;
    }
    mem_free(block);
    return rc;
}

/* Applies the operations of one step within [from, to) again. On an error
 * those before offset *stop were applied. */
static int run_forward(Doc *d, u32 from, u32 to, u32 *stop)
{
    JrEntry e;
    int rc, join = 0;

    for (*stop = from; *stop < to; *stop = e.end) {
        rc = read_entry(d, *stop, to, &e);
        if (rc != GE_OK)
            return rc;
        if (e.kind != JR_OP || (e.flags & JRF_NOUNDO))
            continue;
        rc = perform(d, e.data, e.n, IN_FULL, JRF_REDO | join, DOC_FROM_REDO);
        if (rc != GE_OK)
            return rc;
        join = JRF_JOIN;
    }
    return GE_OK;
}

int doc_take_back(Doc *d, u32 from, u32 to, int what)
{
    u32 stop;
    int rc = doc_busy ? GE_BUSY : to > d->j.size ? jr_write(&d->j) : GE_OK;

    if (rc == GE_OK)
        rc = run_back(d, from, to, 1, what, &stop);
    doc_op_shrink();
    if (what == DOC_P_RESYNC)
        doc_say_end();
    return rc;
}

static int undo(Doc *d)
{
    static u32 ring[1];
    u32 from, to, stop, end, count;
    u16 next;
    int rc;

    if (doc_busy)
        return GE_BUSY;
    if (!doc_can_undo(d))
        return GE_NOTFOUND;
    rc = step_range(d, (u16)(d->undo_pos - 1), &from, &to);
    if (rc != GE_OK)
        return rc;
    d->brk = 1;
    rc = run_back(d, from, to, 0, 0, &stop);
    if (rc == GE_OK) {
        d->undo_pos--;
        return GE_OK;
    }
    /* Undone in part: go forward again to the state the index describes. */
    if (stop < to &&
        (scan_step(d, from, to, 0, ring, 1, &count, &next, &end) != GE_OK ||
         run_forward(d, stop, end, &stop) != GE_OK))
        doc_undo_clear(d);
    return rc;
}

static int redo(Doc *d)
{
    static u32 ring[1];
    u32 from, to, end, stop, count;
    u16 next;
    int rc;

    if (doc_busy)
        return GE_BUSY;
    if (!doc_can_redo(d))
        return GE_NOTFOUND;
    rc = step_range(d, d->undo_pos, &from, &to);
    if (rc != GE_OK)
        return rc;
    d->brk = 1;
    rc = scan_step(d, from, to, 0, ring, 1, &count, &next, &end);
    if (rc != GE_OK)
        return rc;
    rc = run_forward(d, from, end, &stop);
    if (rc == GE_OK) {
        d->undo_pos++;
        return GE_OK;
    }
    if (stop > from && run_back(d, from, stop, 0, 0, &end) != GE_OK)
        doc_undo_clear(d);
    return rc;
}

/* A long entry is kept in memory until the step is done, also for going back if
 * it cannot be. */
int doc_undo(Doc *d)
{
    int rc = d->link != NULL ? doc_link_step(d, 0) : undo(d);

    if (!doc_busy)
        doc_op_shrink();
    return rc;
}

int doc_redo(Doc *d)
{
    int rc = d->link != NULL ? doc_link_step(d, 1) : redo(d);

    if (!doc_busy)
        doc_op_shrink();
    return rc;
}

int doc_cancel(Doc *d)
{
    int rc;

    if (d->link != NULL) {
        rc = doc_link_cancel(d);
    } else {
        rc = undo(d);
        if (rc == GE_OK) {              /* as undo_push() clears it */
            if (d->save_pos != POS_NONE && d->save_pos > d->undo_pos)
                doc_lose_saved(d);
            d->undo_count = d->undo_pos;
        }
    }
    if (!doc_busy)
        doc_op_shrink();
    return rc;
}

/* ---- time ---- */

/* Writes the journal and forces it to disk as the policy above says. Returns
 * nonzero while the user pauses. */
static int tick_journal(Doc *d, u32 now)
{
    Journal *j = &d->j;
    int paused, rc = GE_OK, tried = 1;

    if (j->fresh)
        j->last = now;
    j->fresh = 0;
    paused = now - j->last >= PAUSE_MS;
    if (d->asked || (j->len == 0 && !j->unsynced))
        return paused;
    if (j->len > 0 && !j->wr_timed) {
        j->wr_since = now;
        j->wr_timed = 1;
    }
    if (!j->sy_timed) {
        j->sy_since = now;
        j->sy_timed = 1;
    }
    if (paused || now - j->sy_since >= SYNC_MS)
        rc = jr_sync(j);
    else if (j->len > 0 && now - j->wr_since >= WRITE_MS)
        rc = jr_write(j);
    else
        tried = 0;
    if (tried)
        keep_state(d, rc, now);
    if (rc != GE_OK) {
        /* The entries stay buffered for another try, but not at once; when
         * the buffer is full doc_apply takes no more. */
        j->last = j->wr_since = j->sy_since = now;
        return 0;
    }
    return paused;
}

/* The times of a save point whose file is not complete. */
static void tick_point(Doc *d, u32 now)
{
    if (!d->point_timed)
        d->point_since = now;
    d->point_timed = 1;
    if (now - d->point_since >= OVERDUE_MS)
        d->overdue = 1;
    if (d->save_err == GE_OK)
        return;
    if (d->err_at == 0)
        d->err_at = now | 1;
    else if (now - d->err_at >= RETRY_MS)
        d->save_err = GE_OK;
}

int (*doc_rest_hook)(void);
u32 (*doc_clock)(void) = os_time;

/* Whether the next slice may be done now: the user waits for it, or he rests. */
static int may_work(const Doc *d)
{
    return doc_rest_hook == NULL || (d->point != 0 && !d->leisure) ||
        doc_rest_hook();
}

void doc_tick(Doc *d, u32 now)
{
    if (now - d->tick >= TICK_MS) {
        d->tick = now;
        d->clock = doc_clock();
        /* Growing the index here keeps the copying off the keystroke path. */
        if (d->j.f >= 0)
            undo_reserve(d, UNDO_SPARE);
    }
    if (doc_busy || (d->j.f < 0 && !d->later))
        return;
    d->ticking = 1;
    if (d->path[0] == '\0') {
        /* Its journal is only for Undo, but saving others waits for a pause
         * here, too. */
        if (d->j.fresh)
            d->j.last = now;
        d->j.fresh = 0;
        d->paused = (u8)(now - d->j.last >= PAUSE_MS);
        return;
    }
    d->paused = (u8)tick_journal(d, now);
    if (d->point != 0)
        tick_point(d, now);
    /* One thing at a time; the last two are what opening leaves on DOS. */
    if (d->paused && (!d->work || (d->point != 0 && d->job == NULL &&
                                   (d->stuck || d->save_err != GE_OK)))) {
        if (d->ops_since - d->side_ops > doc_side_ops && doc_modified(d) &&
            !d->read_only) {
            if (may_work(d))
                doc_side_begin(d);
        } else if (d->lock_new) {
            d->lock_new = 0;
            lk_sync(d->path);
        } else if (d->later == 1 && d->j.f < 0) {
            if (doc_need_journal(d) != GE_OK)
                d->later = 2;   /* the first operation will report it */
        } else if (!d->shrunk) {
            d->work = 1;
        }
    }
    if (d->work && d->ticked && may_work(d))
        (void)doc_slice(d);
    d->ticked = 1;
    if (d->link != NULL)
        doc_link_tick(d, now);
    if (doc_bufs->op_size != OP_SMALL)
        doc_op_shrink();
}

int doc_idle(Doc *d)
{
    int more;

    d->ticked = 0;
    more = d->work && may_work(d) ? doc_slice(d) : 0;
    if (!doc_busy && doc_bufs->op_size != OP_SMALL)
        doc_op_shrink();
    return more;
}

int doc_keep_error(const Doc *d)
{
    return d->keep_err;
}

int doc_flush(Doc *d)
{
    return d->j.f >= 0 ? jr_sync(&d->j) : GE_OK;
}

void doc_journal_mode(Doc *d, int mode)
{
    d->asked = (u8)mode;
}

int doc_journal_write(Doc *d)
{
    return d->j.f >= 0 ? jr_write(&d->j) : GE_OK;
}
