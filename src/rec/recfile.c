/* recfile.c -- record sets as a document type, writing them
 * (docs/formats/grf.md). */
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
    rc = schema != NULL ? rec_head_merge(s, schema) : GE_OK;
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

/* Lines that lie one after the other in a read chunk, to be written at
 * once. */
typedef struct Run {
    MemH h;                     /* 0: none */
    u16 from, end;              /* end: of the last record, no CR LF */
} Run;

static void write_run(IoWr *w, Run *r, u16 eol)
{
    if (r->h != 0) {
        io_write(w, (const u8 *)mem_lock(r->h) + r->from,
                 (u16)(r->end - r->from + eol));
        mem_unlock(r->h);
    }
    r->h = 0;
}

/* Whether a run can begin with a record: its line is in a read chunk and has
 * the usual form. */
static int begin_run(Run *r, const RecSlot *t)
{
    const u16 id = (u16)(rec_digits(t->id) + 2);
    const RecChunk *c = (const RecChunk *)mem_lock(t->h);

    if (REC_IS_READ(c) && t->len > 0 &&
        ((const u8 *)c)[t->off - id] == '@') {
        r->h = t->h;
        r->from = (u16)(t->off - id);
        r->end = (u16)(t->off + t->len);
    }
    mem_unlock(t->h);
    return r->h != 0;
}

/* Writes the records in the order of the view, NULL: as they come. */
static void write_records(const RecSet *s, IoWr *w, const RecView *v, int crlf)
{
    const int plain = s->plain && (s->crlf != 0) == (crlf != 0);
    const u16 eol = (u16)(crlf ? 2 : 1);
    RecNo no = REC_NONE;
    RecSlot t;
    Run r;
    u16 i, n;
    const u8 *p;
    MemH h;

    r.h = 0;
    for (i = 0; i < s->count && w->err == GE_OK; i++) {
        no = v != NULL ? rec_view_all(v, i) : rec_next(s, no);
        rec_slot(s, no, &t);
        /* Between two lines that follow each other there is the end of the
         * first, "@id" and a tab: never less, and if it is as much, nothing
         * else. */
        if (t.h == r.h && t.len > 0 && t.off > r.end &&
            t.off - r.end == eol + rec_digits(t.id) + 2) {
            r.end = (u16)(t.off + t.len);
            continue;
        }
        write_run(w, &r, eol);
        if (plain && begin_run(&r, &t))
            continue;
        io_putc(w, '@');
        io_put_u32(w, t.id);
        p = rec_lock(s, no, &n, &h);
        if (n > 0)
            io_putc(w, '\t');
        io_write(w, p, n);
        mem_unlock(h);
        io_write(w, crlf ? "\r\n" : "\n", eol);
    }
    write_run(w, &r, eol);
}

#define BIG_IO 24576U           /* as in gusdoc: three blocks of the disk */

int rec_type_save(void *model, IoWr *w, int crlf)
{
    RecSet *s = (RecSet *)model;
    const char *nl = crlf ? "\r\n" : "\n";
    const RecView *v;
    RecView *own = NULL;
    u8 *big = NULL, *buf = w->buf;
    u16 cap = w->cap;
    int rc = rec_all(s);

    if (rc != GE_OK)
        return rc;
    v = rec_view_filed(s);
    if (v == NULL && !s->lined && rec_view_new(&own, s, NULL) == GE_OK) {
        rec_view_finish(own);
        v = own;
    }
    /* A file goes to the disk in larger pieces, from a buffer at an address
     * for which the checksum is quick. */
    if (w->f >= 0 && !os_names_83() && w->len == 0 && s->count > 100)
        big = (u8 *)mem_palloc(BIG_IO);
    if (big != NULL) {
        w->buf = big;
        w->cap = BIG_IO;
    }
    io_printf(w, "%%gus rec 1%s", nl);
    write_lines(w, &s->head, crlf);
    io_printf(w, "%%next %lu%s%%rev %lu%s", (unsigned long)s->next, nl,
              (unsigned long)s->rev, nl);
    write_records(s, w, v, crlf);
    write_lines(w, &s->tail, crlf);
    if (big != NULL) {
        (void)io_flush(w);
        w->buf = buf;
        w->cap = cap;
        mem_pfree(big);
    }
    if (own != NULL)
        rec_view_keep(own);
    (void)io_flush(w);
    rec_ix_saved(s, w, crlf);
    return io_wr_err(w);
}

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
