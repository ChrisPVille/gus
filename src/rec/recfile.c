/* recfile.c -- record sets as a document type, writing them
 * (docs/formats/grf.md), at once or in steps (DR-18).
 *
 * The records go to the file in its order. Lines that did not change and follow
 * each other in the old file are copied as one run, from the pieces of its text
 * (rectext.c). Where each record goes is noted (RecOut), so that later it is
 * read from the new file. */
#include "rec_int.h"
#include "gusos.h"
#include <string.h>

int rec_type_create(void **model, const char *schema)
{
    RecSet *s = (RecSet *)mem_pcalloc(sizeof *s);
    int rc;

    *model = NULL;
    if (s == NULL)
        return GE_NOMEM;
    s->self = s;
    s->next = 1;
    s->free = REC_NONE;
    s->lined = 1;
    rc = rec_text_init(s);
    if (rc != GE_OK) {
        mem_pfree(s);
        return rc;
    }
    if (schema != NULL)
        rc = rec_head_merge(s, schema);
    if (rc == GE_OK && schema != NULL)
        rc = rec_head_parse(s);
    if (rc != GE_OK) {
        rec_type_destroy(s);
        return rc;
    }
    *model = s;
    return GE_OK;
}

void rec_type_destroy(void *model)
{
    RecSet *s = (RecSet *)model;
    RecChunk *c;
    MemH h, next;
    u16 i;

    if (s == NULL)
        return;
    rec_ix_free(s);
    rec_scan_free(s);
    while (s->views != NULL)
        rec_view_free(s->views);
    mem_free(s->order);
    rec_text_end(s);
    for (h = s->chunk; h != 0; h = next) {
        c = (RecChunk *)mem_lock(h);
        next = c->next;
        mem_unlock(h);
        mem_free(h);
    }
    for (i = 0; i < REC_PAGES; i++)
        mem_free(s->page[i]);
    rec_buf_free(&s->head);
    rec_buf_free(&s->tail);
    mem_pfree(s->field);
    mem_pfree(s);
}

/* ================= writing ================= */

static void write_lines(IoWr *w, const RecBuf *b, int crlf)
{
    const char *p = b->p;
    u16 n;

    while (p != NULL && *p) {
        for (n = 0; p[n] != '\n'; n++)
            ;
        io_write(w, p, n);
        io_puts(w, crlf ? "\r\n" : "\n");
        p += n + 1;
    }
}

u16 rec_digits(u32 id)
{
    u16 n = 1, k;

    for (; id > 9999; id /= 10)
        n++;
    k = (u16)id;
    return (u16)(n + (k > 9) + (k > 99) + (k > 999));
}

/* Lines that lie one after the other in a piece of the file, to be written at
 * once. */
typedef struct Run {
    u8 on, which;               /* the text */
    u16 piece;
    u16 from, end;              /* end: of the last record, no CR LF */
} Run;

/* A save. In steps this is in the state that the document service keeps. */
typedef struct Saver {
    u8 phase;                   /* S_* */
    u8 crlf;
    u8 job;                     /* in steps */
    u8 listed;                  /* s->order has the records */
    u8 indexed;                 /* the index is being written */
    u8 begun;                   /* sorting has begun */
    u8 longer;                  /* its slices, as a power of two */
    u32 rev;
    u16 i;                      /* the next record */
    RecNo no;                   /* if they are not listed: the last one */
    RecView *own;               /* sorting */
} Saver;
enum { S_SORT, S_HEAD, S_RECORDS, S_TAIL, S_INDEX };

static void write_run(RecSet *s, IoWr *w, Run *r, u16 eol)
{
    const u8 *p;
    MemH h;

    if (r->on) {
        p = rec_piece_lock(s, r->which, r->piece, &h);
        if (p != NULL) {
            rec_out_put(s->out, w, p + r->from, (u16)(r->end - r->from + eol));
            mem_unlock(h);
        }
    }
    r->on = 0;
}

/* Whether a run can begin with a record: its line is in the file and has the
 * usual form. */
static int begin_run(const RecSet *s, Run *r, const RecSlot *t, int crlf)
{
    const RecText *x = &s->text[REC_WHICH(t)];
    const u16 id = (u16)(rec_digits(t->id) + 2);

    if (!REC_IN_FILE(t) || REC_LEN(t) == 0 || !x->plain ||
        x->crlf != (crlf != 0) || t->off < id)
        return 0;
    r->on = 1;
    r->which = (u8)REC_WHICH(t);
    r->piece = t->h;
    r->from = (u16)(t->off - id);
    r->end = (u16)(t->off + REC_LEN(t));
    return 1;
}

/* Whether the line of a record follows the run. Between two lines that follow
 * each other there is the end of the first, "@id" and a tab: never less, and
 * if it is as much, nothing else. */
static int goes_on(const Run *r, const RecSlot *t, u16 eol)
{
    return r->on && REC_IN_FILE(t) && t->h == r->piece &&
        REC_WHICH(t) == r->which && REC_LEN(t) > 0 && t->off > r->end &&
        t->off - r->end == eol + rec_digits(t->id) + 2;
}

/* Writes a record that is in no run. */
static void write_one(RecSet *s, IoWr *w, RecNo no, const RecSlot *t, int crlf)
{
    char id[14];
    u16 k, n;
    const u8 *p;
    MemH h;

    id[0] = '@';
    k = (u16)(1 + gus_utoa(t->id, id + 1));
    p = rec_lock(s, no, &n, &h);
    if (n > 0)
        id[k++] = '\t';
    rec_out_record(s, (u16)(rec_out_len(s->out, w) + k), no);
    rec_out_put(s->out, w, id, k);
    rec_out_put(s->out, w, p, n);
    mem_unlock(h);
    rec_out_put(s->out, w, crlf ? "\r\n" : "\n", (u16)(crlf ? 2 : 1));
}

static RecNo next_record(const RecSet *s, const Saver *v, MemH order)
{
    RecNo no;

    if (!v->listed)
        return rec_next(s, v->no);
    no = ((const u16 *)mem_lock(order))[v->i];
    mem_unlock(order);
    return no;
}

/* Writes the next records, about `bytes` bytes of them. */
static void write_records(RecSet *s, Saver *v, IoWr *w, MemH order, u32 bytes)
{
    const u16 eol = (u16)(v->crlf ? 2 : 1);
    const u32 stop = io_wr_tell(w) + bytes;
    RecNo no;
    RecSlot t;
    Run r;
    u16 n;

    memset(&r, 0, sizeof r);
    for (; v->i < s->count && w->err == GE_OK && s->err == GE_OK; v->i++) {
        n = r.on ? (u16)(r.end - r.from + eol) : 0;
        if (io_wr_tell(w) + n >= stop)
            break;
        if (s->out != NULL && rec_out_full(s->out, w, n)) {
            write_run(s, w, &r, eol);
            (void)rec_out_cut(s, w);
        }
        no = v->no = next_record(s, v, order);
        rec_slot(s, no, &t);
        if (goes_on(&r, &t, eol)) {
            r.end = (u16)(t.off + REC_LEN(&t));
        } else {
            write_run(s, w, &r, eol);
            if (!begin_run(s, &r, &t, v->crlf)) {
                write_one(s, w, no, &t, v->crlf);
                continue;
            }
        }
        rec_out_record(s, (u16)(rec_out_len(s->out, w) + (t.off - r.from)),
                       no);
    }
    write_run(s, w, &r, eol);
}

static void write_head(RecSet *s, IoWr *w, int crlf, u32 rev)
{
    const char *nl = crlf ? "\r\n" : "\n";

    if (s->out != NULL)
        s->text[!s->cur].rev = rev;

    io_printf(w, "%%gus rec 1%s", nl);
    write_lines(w, &s->head, crlf);
    io_printf(w, "%%next %lu%s%%rev %lu%s", (unsigned long)s->next, nl,
              (unsigned long)rev, nl);
}

#define LONGEST 9               /* 6 s: more than any sort takes */

/* Finds the order of the file, a slice at a time. Returns 1 while there is more
 * to do. What the user changed after the save is undone and done again around
 * every slice, and then the sort begins anew: so each time the next slice is
 * twice as long, or it would never end. */
static int sort_step(RecSet *s, Saver *v)
{
    if (v->own == NULL && !v->begun) {
        v->begun = 1;
        if (s->lined || rec_view_filed(s) != NULL ||
            rec_view_new(&v->own, s, NULL) != GE_OK)
            v->own = NULL;
    }
    if (v->own == NULL)
        return 0;
    if (!v->job) {
        rec_view_finish(v->own);
        return 0;
    }
    if (rec_view_again(v->own) && v->longer < LONGEST)
        v->longer++;
    return rec_view_slice(v->own, (u16)(12U << v->longer));
}

/* Lists the records in the order of the file, if that is not the order of
 * their numbers. */
static void list_order(RecSet *s, Saver *v, MemH *order)
{
    const RecView *f = rec_view_filed(s);

    if (f != NULL && s->count > 0) {
        *order = mem_alloc((u16)(2 * s->count));
        if (*order != 0) {
            memcpy(mem_lock(*order), mem_lock(rec_view_list(f)),
                   (u16)(2 * s->count));
            mem_unlock(rec_view_list(f));
            mem_unlock(*order);
            v->listed = 1;
        }
    }
    if (v->own != NULL)
        rec_view_keep(v->own);
    v->own = NULL;
}

/* The next part of a save. GE_BUSY: there is more. */
static int save_step(RecSet *s, Saver *v, IoWr *w, MemH *order, u32 bytes)
{
    const u8 was = s->switching;
    int rc = rec_all(s);

    if (rc == GE_OK && v->phase == S_HEAD)
        rc = rec_text_check(s);
    if (rc != GE_OK)
        return rc;
    switch (v->phase) {
    case S_SORT:
        if (sort_step(s, v))
            return GE_BUSY;
        list_order(s, v, order);
        break;
    case S_HEAD:
        write_head(s, w, v->crlf, v->rev);
        if (s->out != NULL)
            (void)rec_out_cut(s, w);
        break;
    case S_RECORDS:
        s->switching = 2;               /* a run must stay where it is */
        write_records(s, v, w, *order, bytes);
        s->switching = was;
        if (s->err != GE_OK)
            return s->err;
        if (v->i < s->count && w->err == GE_OK)
            return GE_BUSY;
        break;
    case S_TAIL:
        write_lines(w, &s->tail, v->crlf);
        if (s->out != NULL)
            (void)rec_out_end(s, w);
        (void)io_flush(w);
        if (w->err != GE_OK)
            return w->err;
        if (!v->job)
            rec_ix_saved(s, w, v->crlf);
        else if (v->indexed)
            v->indexed = (u8)rec_ix_hold(s, w, v->crlf);
        if (!v->indexed)
            return GE_OK;
        break;
    default:
        return rec_ix_slice(s, s->path) ? GE_BUSY : GE_OK;
    }
    v->phase++;
    return GE_BUSY;
}

/* Begins to note where the records go, unless a save in steps does. */
static void begin_out(RecSet *s, const IoWr *w, int crlf)
{
    rec_text_settle(s);
    (void)rec_text_check(s);
    if (s->out == NULL && w->f >= 0 && w->total == 0)
        (void)rec_out_new(s, s->text[s->cur].size, crlf);
}

#define BIG_IO 24576U           /* as in gusdoc: three blocks of the disk */

int rec_type_save(void *model, IoWr *w, int crlf)
{
    RecSet *s = (RecSet *)model;
    RecOut *const other = s->out;
    u8 *big = NULL, *buf = w->buf;
    u16 cap = w->cap;
    MemH order = 0;
    Saver v;
    int rc;

    memset(&v, 0, sizeof v);
    v.no = REC_NONE;
    v.rev = s->rev;
    v.crlf = (u8)(crlf != 0);
    /* A file goes to the disk in larger pieces, from a buffer at an address
     * for which the checksum is quick. */
    if (w->f >= 0 && !os_names_83() && w->len == 0 && s->count > 100)
        big = (u8 *)mem_palloc(BIG_IO);
    if (big != NULL) {
        w->buf = big;
        w->cap = BIG_IO;
    }
    rec_text_hold(1);
    if (other == NULL) {
        begin_out(s, w, crlf);
    } else {
        s->out = NULL;                  /* the notes of a save in steps: they */
        s->switching = 2;               /* are not to be touched */
    }
    do
        rc = save_step(s, &v, w, &order, 0x7FFFFFFFUL);
    while (rc == GE_BUSY);
    rec_text_hold(-1);
    if (other != NULL) {
        s->out = other;
        s->switching = 0;
    } else if (rc != GE_OK) {
        rec_out_free(s);
    }
    if (v.own != NULL)
        rec_view_free(v.own);
    mem_free(order);
    if (big != NULL) {
        (void)io_flush(w);
        w->buf = buf;
        w->cap = cap;
        mem_pfree(big);
    }
    return rc != GE_OK ? rc : io_wr_err(w);
}

/* ---- in steps ---- */

/* The state is the service's: 64 bytes at an address for longs. */
typedef char saver_fits[sizeof(Saver) <= DOC_STEP_BYTES ? 1 : -1];

static void steps_end(void *model, void *state, int done)
{
    RecSet *s = (RecSet *)model;
    Saver *v = (Saver *)state;

    if (v->own != NULL)
        rec_view_free(v->own);
    v->own = NULL;
    mem_free(s->order);
    s->order = 0;
    rec_ix_release(s);
    if (!done)
        rec_out_free(s);
}

static void steps_begin(void *model, void *state, int crlf)
{
    RecSet *s = (RecSet *)model;
    Saver *v = (Saver *)state;

    mem_free(s->order);
    s->order = 0;
    v->job = 1;
    v->crlf = (u8)(crlf != 0);
    v->no = REC_NONE;
    v->rev = s->rev;
    /* A recovery snapshot will not be the file. */
    v->indexed = (u8)(s->doc == NULL || doc_saving(s->doc));
}

static int steps_step(void *model, void *state, IoWr *w, u16 bytes)
{
    RecSet *s = (RecSet *)model;
    Saver *v = (Saver *)state;

    int rc;

    rec_text_hold(1);
    if (v->phase == S_HEAD && v->indexed)
        begin_out(s, w, v->crlf);
    rc = save_step(s, v, w, &s->order, bytes);
    rec_text_hold(-1);
    return rc;
}

const DocSteps rec_type_steps = { steps_begin, steps_step, steps_end };

/* ================= the rest of the type ================= */

void rec_type_set_rev(void *model, u32 rev)
{
    ((RecSet *)model)->rev = rev;
}

u32 rec_type_get_rev(void *model)
{
    return ((RecSet *)model)->rev;
}

RecSet *rec_of(Doc *d)
{
    return (RecSet *)doc_model(d);
}

int rec_doc_open(Doc **out, const DocType *type, const char *path, int flags,
                 DocOpenInfo *info)
{
    int rc;

    rec_text_hint(path);
    rc = doc_open(out, type, path, flags, info);
    rec_text_hint(NULL);
    return rc;
}

int rec_doc_read(void **model, const DocType *type, const char *path)
{
    int rc;

    rec_text_hint(path);
    rc = doc_read(model, type, path);
    rec_text_hint(NULL);
    return rc;
}

static const char *get_name(void *model, int i)
{
    const RecSet *s = (const RecSet *)model;

    return i < s->nfields ? s->field[i].name : NULL;
}

/* Another version of the program may have added fields in another order. */
static int set_name(void *model, int i, const char *name)
{
    RecSet *s = (RecSet *)model;
    char def[2 * REC_NAME_MAX + 8], *mine, *other;
    const char *p;
    u16 n, k;
    int j = rec_field(s, name), rc = rec_all(s);

    if (rc != GE_OK)
        return rc;
    if (j < 0) {
        j = s->nfields;
        n = gus_fmt(def, sizeof def, "%s text %s", name, name);
        rc = rec_head_def_set(s, j, def, n);
        if (rc == GE_OK)
            rc = rec_head_parse(s);
        if (rc != GE_OK)
            return rc;
    }
    if (i == j || i >= s->nfields)
        return i == j ? GE_OK : GE_RANGE;
    p = rec_head_def(s, i, &n);
    mine = (char *)mem_palloc((u16)(n + 1));
    if (mine != NULL)
        memcpy(mine, p, n);
    p = rec_head_def(s, j, &k);
    other = (char *)mem_palloc((u16)(k + 1));
    if (other != NULL)
        memcpy(other, p, k);
    rc = mine != NULL && other != NULL ? rec_swap_cols(s, i, j) : GE_NOMEM;
    if (rc == GE_OK)
        rc = rec_head_def_set(s, i, other, k);
    if (rc == GE_OK)
        rc = rec_head_def_set(s, j, mine, n);
    mem_pfree(mine);
    mem_pfree(other);
    s->lined = 0;
    rec_ix_changed(s, REC_NONE);
    return rc == GE_OK ? rec_head_parse(s) : rc;
}

const DocNames rec_type_names = { get_name, set_name };

int rec_file_schema(const char *path, char *buf, u16 size)
{
    static const char key[] = "%schema ";
    OsFile f = os_open(path, OS_RD);
    u8 *io;
    char line[80];
    IoRd r;
    int rc, i;

    buf[0] = 0;
    /* A power failure may have left it without its name. */
    if (f == GE_NOTFOUND && doc_settle(path) == GE_OK)
        f = os_open(path, OS_RD);
    if (f < 0)
        return (int)f;
    io = (u8 *)mem_palloc(512);
    rc = io != NULL ? GE_FORMAT : GE_NOMEM;
    if (io != NULL) {
        io_rd_file(&r, f, io, 512);
        for (i = 0; i < 16 && rc == GE_FORMAT &&
             io_get_line(&r, line, sizeof line, NULL) != GE_EOF; i++) {
            if (i == 0 && strncmp(line, "%gus rec ", 9) != 0)
                break;
            if (strncmp(line, key, sizeof key - 1) == 0) {
                gus_strlcpy(buf, line + sizeof key - 1, size);
                rc = GE_OK;
            }
        }
        if (r.err != GE_OK)
            rc = r.err;
    }
    mem_pfree(io);
    os_close(f);
    return rc;
}
