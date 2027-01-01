/* syrec.c -- merging a record file with what a packet has of it.
 *
 * WHO CHANGED WHAT. For each record this machine keeps the checksums of its text
 * here and there when the two last had the same (SyRec); the packet has the
 * checksum of the text of this machine that the sender has merged last (seen).
 * So for a record that comes:
 *
 *     unchanged here:   its text is the one of SyRec, or the one the sender saw
 *     unchanged there:  what comes is what came last time
 *
 * If one side has changed it that one wins; if both have, the text here stays
 * and the other one goes into a file beside the document. A deletion wins over
 * a change, and the changed record goes there, too (spec: "Delete beats
 * update"). Ids can differ on the two machines, as both make new records;
 * fields that hold ids are translated in a second pass, when all are known. */
#include "sy_int.h"
#include "gusrec.h"
#include "gusres.h"
#include <string.h>

#define HEAD 6000U

/* Fields that hold ids of records of the same file, separated by commas. */
static const struct { const char *schema, *field; } refs[] = {
    { "plan", "after" }, { "cal", "series" }
};

enum { P_KIN, P_MERGE, P_REFS };

typedef struct Merge {
    IoRd *r;
    OsFile f;
    u32 at;                     /* where the records begin */
    SyState *s;
    Doc *doc;
    RecSet *set;
    int join;                   /* DOC_JOIN after the first change */
    i8 col[REC_FIELDS];         /* field here -> column there, -1: none */
    i8 ref;                     /* the field with ids, -1: none */
    u8 kin;                     /* the same file from before they met */
    u8 open;                    /* ids were met that are not known yet */
    char *head;                 /* header lines of the packet */
    u8 *line, *out;             /* SY_LINE each */
    char *val;                  /* REC_TEXT_MAX + 1 */
    u16 added, changed, deleted, lost;
    char beside[GUS_PATH_MAX];  /* file for the texts that lost */
    OsFile bf;
    IoWr bw;
    u8 *bio;
} Merge;

/* ================= the document ================= */

static char type_name[REC_NAME_MAX], type_schema[REC_NAME_MAX + 10];

static int create(void **m)
{
    return rec_type_create(m, type_schema);
}

static int load(void **m, IoRd *r)
{
    return rec_type_load(m, r, type_schema);
}

static const DocType type = { type_name, "grf", create, load, REC_TYPE_REST };

static int open_doc(Merge *m, const char *schema)
{
    DocOpenInfo info;
    DocLockInfo who;
    int rc;

    gus_strlcpy(type_name, schema, sizeof type_name);
    gus_fmt(type_schema, sizeof type_schema, "%%schema %s", type_name);
    if (doc_lock_query(m->s->path, &who) == GE_OK && !who.stale)
        return GE_LOCKED;
    rc = rec_doc_open(&m->doc, &type, m->s->path, 0, &info);
    if (rc != GE_OK)
        return rc;
    if (info.read_only)
        rc = info.locked_by_other ? GE_LOCKED : GE_PERM;
    else if (info.recovered)
        rc = GE_BUSY;           /* unsaved work: not ours to keep or drop */
    if (rc != GE_OK) {
        doc_close(m->doc);
        m->doc = NULL;
        return rc;
    }
    m->set = rec_of(m->doc);
    return GE_OK;
}

/* ================= columns ================= */

static const char *next_line(const char *p)
{
    p = strchr(p, '\n');
    return p != NULL ? p + 1 : "";
}

/* Finds for each field here the column there; what is missing here is added. */
static int map_columns(Merge *m, const char *schema)
{
    static const char key[] = "%field ";
    char def[160], name[REC_NAME_MAX];
    const char *p, *e;
    int j = 0, f, i, rc = GE_OK;

    memset(m->col, -1, sizeof m->col);
    for (p = m->head; *p && rc == GE_OK; p = next_line(p)) {
        if (strncmp(p, key, sizeof key - 1) != 0)
            continue;
        p += sizeof key - 1;
        e = strchr(p, '\n');
        gus_strlcpy(def, p, (u16)GUS_MIN((u16)(e - p + 1), sizeof def));
        for (i = 0; def[i] > ' ' && i < REC_NAME_MAX - 1; i++)
            name[i] = def[i];
        name[i] = 0;
        f = rec_field(m->set, name);
        if (f < 0) {
            rc = rec_field_add(m->doc, def, m->join);
            m->join = DOC_JOIN;
            f = rec_field(m->set, name);
        }
        if (f >= 0 && f < REC_FIELDS && j < REC_FIELDS)
            m->col[f] = (i8)j;
        j++;
    }
    m->ref = -1;
    for (i = 0; i < (int)GUS_COUNT(refs); i++)
        if (strcmp(refs[i].schema, schema) == 0)
            m->ref = (i8)rec_field(m->set, refs[i].field);
    return rc;
}

/* Copies a list of ids of there as those of here. */
static u16 put_ids(Merge *m, u16 at, const u8 *p, u16 n)
{
    const u16 from = at;
    u32 id = 0, mine;
    u16 i;

    for (i = 0; i <= n; i++) {
        if (i < n && gus_isdigit(p[i])) {
            id = id * 10 + (u32)(p[i] - '0');
            continue;
        }
        if (id != 0) {
            mine = m->kin && rec_find(m->set, id) != REC_NONE &&
                sy_mine(m->s, id) == 0 ? id : sy_mine(m->s, id);
            if (mine == 0)
                m->open = 1;
            else if (at + 12U < SY_LINE)
                at = (u16)(at + gus_fmt((char *)m->out + at, 12, "%s%lu",
                                        at > from ? "," : "",
                                        (unsigned long)mine));
        }
        id = 0;
    }
    return at;
}

/* Puts a text of there into m->out as it would stand here. Fields that they do
 * not have stay as those of record `no`. Returns its length, 0: too long. */
static u16 translate(Merge *m, const u8 *p, u16 n, RecNo no)
{
    const int nf = rec_field_count(m->set);
    const u8 *c;
    MemH h;
    u16 at = 0, k, len;
    int f;

    for (f = 0; f < nf; f++) {
        if (f > 0)
            m->out[at++] = '\t';
        if (m->col[f] >= 0) {
            c = rec_col(p, p + n, m->col[f], &k);
            if (f == m->ref) {
                at = put_ids(m, at, c, k);
                continue;
            }
            if ((u32)at + k + REC_FIELDS >= SY_LINE)
                return 0;
            memcpy(m->out + at, c, k);
            at = (u16)(at + k);
        } else if (no != REC_NONE) {
            c = rec_lock(m->set, no, &len, &h);
            c = rec_col(c, c + len, f, &k);
            if ((u32)at + k + REC_FIELDS < SY_LINE) {
                memcpy(m->out + at, c, k);
                at = (u16)(at + k);
            }
            mem_unlock(h);
        }
    }
    at = GUS_MAX(at, 1);
    m->out[at] = '\n';          /* rec_col() wants an end */
    return at;
}

static u32 sum_here(const Merge *m, RecNo no)
{
    const u8 *p;
    MemH h;
    u16 n;
    u32 v;

    p = rec_lock(m->set, no, &n, &h);
    v = sy_sum(p, n);
    mem_unlock(h);
    return v;
}

/* ================= changes ================= */

/* Makes record `no`, or a new one, what m->out holds. *id is its id. */
static int take(Merge *m, RecNo no, u16 n, u32 *id)
{
    RecDraft *d;
    const u8 *p;
    char *q;
    u16 k, i;
    int f, rc = rec_draft_new(&d, m->set, no);

    if (rc != GE_OK)
        return rc;
    for (f = 0; f < rec_field_count(m->set) && rc == GE_OK; f++) {
        p = rec_col(m->out, m->out + n, f, &k);
        k = (u16)GUS_MIN(k, REC_TEXT_MAX);
        for (i = 0, q = m->val; i < k; i++) {
            if (p[i] == '\\' && i + 1 < k) {
                i++;
                *q++ = (char)(p[i] == 'n' ? '\n' : p[i] == 't' ? '\t' : p[i]);
            } else {
                *q++ = (char)p[i];
            }
        }
        *q = 0;
        rc = rec_draft_set(d, f, m->val);
    }
    if (rc == GE_OK)
        rc = rec_draft_commit(m->doc, d, m->join, id);
    m->join = DOC_JOIN;
    rec_draft_free(d);
    return rc;
}

/* Begins the file for the texts that lost, with the header of the document. */
static int begin_beside(Merge *m)
{
    IoRd r;
    u8 *io;
    OsFile f;
    char *line = m->val;
    int rc = sy_beside(m->beside, sizeof m->beside, m->s->path);

    if (rc != GE_OK)
        return rc;
    m->bio = (u8 *)mem_palloc(512);
    io = (u8 *)mem_palloc(512);
    f = io != NULL && m->bio != NULL ? os_open(m->s->path, OS_RD) : GE_NOMEM;
    m->bf = f >= 0 ? os_open(m->beside, OS_WR | OS_CREATE | OS_EXCL) : f;
    if (m->bf >= 0) {
        io_wr_file(&m->bw, m->bf, m->bio, 512);
        io_rd_file(&r, f, io, 512);
        while (io_get_line(&r, line, REC_TEXT_MAX, NULL) > 0 &&
               line[0] == '%')
            if (strncmp(line, "%rev ", 5) != 0)
                io_printf(&m->bw, "%s\n", line);
    }
    if (f >= 0)
        os_close(f);
    mem_pfree(io);
    return m->bf >= 0 ? GE_OK : (int)m->bf;
}

/* Keeps a text that lost. */
static int keep(Merge *m, u32 id, const u8 *p, u16 n)
{
    int rc;

    if (m->bf < 0) {
        rc = begin_beside(m);
        if (rc != GE_OK)
            return rc;
    }
    io_printf(&m->bw, "@%lu\t", (unsigned long)id);
    io_write(&m->bw, p, n);
    io_putc(&m->bw, '\n');
    m->lost++;
    return io_wr_err(&m->bw);
}

static int keep_record(Merge *m, RecNo no)
{
    const u8 *p;
    MemH h;
    u16 n;

    p = rec_lock(m->set, no, &n, &h);
    memcpy(m->out, p, GUS_MIN(n, SY_LINE));
    mem_unlock(h);
    return keep(m, rec_id(m->set, no), m->out, (u16)GUS_MIN(n, SY_LINE));
}

/* ================= one record ================= */

static int have(Merge *m, u32 theirs, u32 mine, u32 seen, u16 n)
{
    const u32 sum = sy_sum(m->line, n);
    SyRec e;
    RecNo no;
    u32 here, id = 0;
    u16 k;
    int rc;

    if (mine == 0)
        mine = sy_mine(m->s, theirs);
    if (mine == 0 && m->kin && rec_find(m->set, theirs) != REC_NONE)
        mine = theirs;
    memset(&e, 0, sizeof e);
    no = REC_NONE;
    if (mine != 0) {
        sy_get(m->s, mine, &e);
        no = rec_find(m->set, mine);
    }
    k = translate(m, m->line, n, no);
    if (k == 0)
        return GE_TOOBIG;
    if (no == REC_NONE && e.theirs != 0) {
        /* Deleted here: that wins. The next packet tells them. */
        rc = GE_OK;
        if (sum != e.their_sum)
            rc = keep(m, mine, m->out, k);
        e.theirs = theirs;
        e.their_sum = sum;
        return rc == GE_OK ? sy_put(m->s, mine, &e) : rc;
    }
    if (no != REC_NONE) {
        here = sum_here(m, no);
        if (here == sy_sum(m->out, k)) {
            e.mine_sum = here;          /* the same on both */
            e.flags = SYF_ACK;
            e.sent = 0;
        } else if (here == e.mine_sum || here == seen) {
            rc = take(m, no, k, &id);
            if (rc != GE_OK)
                return rc;
            m->changed++;
            e.mine_sum = sum_here(m, rec_find(m->set, mine));
            e.flags = SYF_ACK | SYF_TAKEN;
            e.sent = 0;
        } else if (sum != e.their_sum) {
            rc = keep(m, mine, m->out, k);
            if (rc != GE_OK)
                return rc;
            e.flags = 0;
        }
    } else {
        rc = take(m, REC_NONE, k, &mine);
        if (rc != GE_OK)
            return rc;
        m->added++;
        e.mine_sum = sum_here(m, rec_find(m->set, mine));
        e.flags = SYF_ACK | SYF_TAKEN;
        e.sent = 0;
    }
    e.theirs = theirs;
    e.their_sum = sum;
    return sy_put(m->s, mine, &e);
}

static int gone(Merge *m, u32 theirs, u32 mine, u32 seen)
{
    SyRec e;
    RecNo no;
    u32 here;
    int rc = GE_OK;

    if (mine == 0)
        mine = sy_mine(m->s, theirs);
    if (mine == 0)
        return GE_OK;
    sy_get(m->s, mine, &e);
    no = rec_find(m->set, mine);
    if (no != REC_NONE) {
        here = sum_here(m, no);
        if (here != seen && here != e.mine_sum)
            rc = keep_record(m, no);
        if (rc == GE_OK)
            rc = rec_delete(m->doc, mine, m->join);
        m->join = DOC_JOIN;
        m->deleted++;
    }
    memset(&e, 0, sizeof e);
    return rc == GE_OK ? sy_put(m->s, mine, &e) : rc;
}

/* Now that all ids are known: the fields that hold some. */
static int mend(Merge *m, u32 theirs, u16 n)
{
    const u32 mine = sy_mine(m->s, theirs);
    SyRec e;
    RecNo no;
    u32 id;
    u16 k;
    int rc = GE_OK;

    sy_get(m->s, mine, &e);
    if (mine == 0 || !(e.flags & SYF_TAKEN))
        return GE_OK;
    no = rec_find(m->set, mine);
    k = translate(m, m->line, n, no);
    if (k > 0 && no != REC_NONE && sy_sum(m->out, k) != e.mine_sum) {
        rc = take(m, no, k, &id);
        if (rc == GE_OK)
            e.mine_sum = sum_here(m, rec_find(m->set, mine));
    }
    e.flags &= (u8)~SYF_TAKEN;
    return rc == GE_OK ? sy_put(m->s, mine, &e) : rc;
}

/* ================= the packet's records ================= */

/* Reads one: its kind, 0 at the end, or an error. n: length of the text in
 * line; sum: the first checksum, other: that of an 'A'. */
static int read_one(IoRd *r, u8 *line, u32 *theirs, u32 *mine, u32 *sum,
                    u32 *other, u16 *n)
{
    const int kind = io_getc(r);
    u32 len;
    int rc;

    *n = 0;
    if (kind == 0)
        return 0;
    if (kind != 'S' && kind != 'D' && kind != 'A')
        return GE_FORMAT;
    rc = io_get_varint(r, theirs);
    if (rc == GE_OK)
        rc = io_get_varint(r, mine);
    if (rc == GE_OK)
        rc = sy_get32(r, sum);
    if (rc == GE_OK && kind == 'A')
        rc = sy_get32(r, other);
    if (rc == GE_OK && kind == 'S') {
        rc = io_get_varint(r, &len);
        if (rc != GE_OK || len >= SY_LINE)
            return GE_FORMAT;
        *n = (u16)len;
        rc = len > 0 ? io_read(r, line, *n) : GE_OK;
        line[len] = '\n';           /* rec_col() wants an end */
    }
    return rc == GE_OK && *theirs != 0 ? kind : GE_FORMAT;
}

int sy_skip_records(IoRd *r, char *line)
{
    u32 a, b, c, d;
    u16 n;
    int k;

    while (sy_get_text(r, line, SY_LINE) == GE_OK && line[0])
        ;
    while ((k = read_one(r, (u8 *)line, &a, &b, &c, &d, &n)) > 0)
        ;
    return k;
}

static void rewind_to(Merge *m)
{
    os_seek(m->f, (i32)m->at, OS_SEEK_SET);
    io_rd_file(m->r, m->f, m->r->buf, m->r->cap);
    m->r->tell = app_tell_only;
    m->r->offset = m->at;
}

/* Goes through the records. P_KIN: returns 1 if this is the same file, that is
 * if at least half of what comes stands here with the same id. */
static int pass(Merge *m, int what)
{
    SyRec e;
    RecNo no;
    u32 theirs, mine, sum, other;
    u16 n, all = 0, same = 0;
    int kind, rc = GE_OK;

    while (rc == GE_OK && (kind = read_one(m->r, m->line, &theirs, &mine, &sum,
                                           &other, &n)) != 0) {
        if (kind < 0)
            return kind;
        if (what == P_KIN) {
            all++;
            no = rec_find(m->set, theirs);
            same = (u16)(same + (kind == 'S' && no != REC_NONE &&
                                 sum_here(m, no) == sy_sum(m->line, n)));
        } else if (what == P_REFS) {
            if (kind == 'S')
                rc = mend(m, theirs, n);
        } else if (kind == 'S') {
            rc = have(m, theirs, mine, sum, n);
        } else if (kind == 'D') {
            rc = gone(m, theirs, mine, sum);
        } else if (mine != 0) {
            memset(&e, 0, sizeof e);
            e.theirs = theirs;
            e.their_sum = sum;
            e.mine_sum = other;
            rc = sy_put(m->s, mine, &e);
        }
    }
    return what == P_KIN ? all > 0 && same >= all - all / 2 : rc;
}

/* There is no such file here: writes it as it is there, with the same ids. */
static int write_new(Merge *m)
{
    const char *end = os_names_83() ? "\r\n" : "\n", *p;
    char tmp[GUS_PATH_MAX];
    OsFile f;
    IoWr w;
    SyRec e;
    u8 *io;
    u32 theirs, mine, sum, other;
    u16 n;
    int kind = 0, rc, rc2;

    sy_state_clear(m->s);
    if (gus_strlcpy(tmp, m->s->path, sizeof tmp) >= sizeof tmp ||
        sy_beside(tmp, sizeof tmp, m->s->path) != GE_OK)
        return GE_TOOBIG;
    io = (u8 *)mem_palloc(SY_IO);
    f = io != NULL ? os_open(tmp, OS_WR | OS_CREATE | OS_EXCL) : GE_NOMEM;
    if (f < 0) {
        mem_pfree(io);
        return (int)f;
    }
    io_wr_file(&w, f, io, SY_IO);
    for (p = m->head; *p; p = next_line(p)) {
        if (strncmp(p, "%rev ", 5) == 0)
            continue;
        io_write(&w, p, (u16)(strchr(p, '\n') - p));
        io_puts(&w, end);
    }
    rc = GE_OK;
    while (rc == GE_OK && (kind = read_one(m->r, m->line, &theirs, &mine, &sum,
                                           &other, &n)) > 0) {
        if (kind != 'S')
            continue;
        io_printf(&w, "@%lu\t", (unsigned long)theirs);
        io_write(&w, m->line, n);
        io_puts(&w, end);
        memset(&e, 0, sizeof e);
        e.theirs = theirs;
        e.mine_sum = e.their_sum = sy_sum(m->line, n);
        e.flags = SYF_ACK;
        rc = sy_put(m->s, theirs, &e);
        m->added++;
    }
    if (rc == GE_OK && kind < 0)
        rc = kind;
    if (rc == GE_OK)
        rc = io_flush(&w);
    rc2 = os_close_sync(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc == GE_OK)
        rc = os_rename(tmp, m->s->path);
    if (rc != GE_OK)
        os_remove(tmp);
    mem_pfree(io);
    return rc;
}

/* ================= the whole ================= */

static int read_header(Merge *m)
{
    u16 at = 0;
    int rc;

    while ((rc = sy_get_text(m->r, m->head + at, (u16)(HEAD - at - 2))) ==
           GE_OK && m->head[at]) {
        at = (u16)(at + strlen(m->head + at));
        m->head[at++] = '\n';
    }
    m->head[at] = 0;
    m->at = io_rd_tell(m->r);
    return rc;
}

static int merge(Merge *m, const char *schema, int known)
{
    int rc = open_doc(m, schema);

    if (rc != GE_OK)
        return rc;
    if (!known) {
        m->kin = (u8)(rec_field_count(m->set) > 0);
        rc = pass(m, P_KIN);
        if (rc <= 0)
            return rc < 0 ? rc : GE_EXISTS;
        rewind_to(m);
    }
    rc = map_columns(m, schema);
    if (rc == GE_OK)
        rc = pass(m, P_MERGE);
    if (rc == GE_OK && m->open && m->ref >= 0) {
        rewind_to(m);
        rc = pass(m, P_REFS);
    }
    if (rc == GE_OK && m->bf >= 0) {
        rc = io_flush(&m->bw);
        if (rc == GE_OK)
            rc = os_close_sync(m->bf);
        else
            os_close(m->bf);
        m->bf = -1;
    }
    if (rc == GE_OK && m->join)
        rc = rec_doc_save(m->doc, 0);
    return rc;
}

static void report(const Merge *m, IoWr *sum)
{
    const char *name = os_path_base(m->s->path);

    if (m->added)
        sy_line(sum, STR_SY_ADDED, name, m->added);
    if (m->changed)
        sy_line(sum, STR_SY_CHANGED, name, m->changed);
    if (m->deleted)
        sy_line(sum, STR_SY_DELETED, name, m->deleted);
    if (m->lost)
        sy_line(sum, STR_SY_LOST, os_path_base(m->beside), m->lost);
    if (!m->added && !m->changed && !m->deleted && !m->lost)
        sy_line(sum, STR_SY_NOTHING, name, 0);
}

int sy_merge_records(IoRd *r, OsFile f, SyState *s, const char *schema,
                     int new_file, int known, IoWr *sum)
{
    Merge *m = (Merge *)mem_pcalloc(sizeof *m);
    int rc = GE_NOMEM;

    if (m == NULL)
        return rc;
    m->r = r;
    m->f = f;
    m->s = s;
    m->bf = -1;
    m->head = (char *)mem_palloc(HEAD);
    m->line = (u8 *)mem_palloc(SY_LINE);
    m->out = (u8 *)mem_palloc(SY_LINE + REC_FIELDS);
    m->val = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (m->head != NULL && m->line != NULL && m->out != NULL &&
        m->val != NULL)
        rc = read_header(m);
    if (rc == GE_OK)
        rc = new_file ? write_new(m) : merge(m, schema, known);
    if (m->doc != NULL) {
        if (rc != GE_OK)
            doc_discard(m->doc);
        else
            doc_close(m->doc);
    }
    if (m->bf >= 0)
        os_close(m->bf);
    if (rc == GE_OK)
        report(m, sum);
    else if (m->beside[0])
        os_remove(m->beside);
    mem_pfree(m->bio);
    mem_pfree(m->val);
    mem_pfree(m->out);
    mem_pfree(m->line);
    mem_pfree(m->head);
    mem_pfree(m);
    return rc;
}
