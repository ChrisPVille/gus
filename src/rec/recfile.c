/* recfile.c -- reading and writing record files (docs/formats/grf.md). */
#include "rec_int.h"
#include "gusos.h"
#include <string.h>

#define ID_NEW 0xFFFFFFFFUL     /* gets an id when all are known */
#define ID_LAST 0xFFFFFFF0UL
#define SEEN 1024U              /* bytes of the map of ids */

typedef struct Loader {
    RecSet *s;
    IoRd *r;
    const char *schema;
    const u8 *p;                /* the line */
    u16 n;
    u8 *long_line;              /* one that crosses the end of a buffer */
    u8 *seen;                   /* ids, by their low bits */
    RecChunk *c;                /* the first chunk, locked */
    RecSlot *page;              /* the last page, locked */
    const u8 *prev;             /* the record before, in it */
    u16 nprev;
    u32 prev_id, max_id;
    u16 renumber;               /* records without a good id */
    u8 body;                    /* the header is over */
    u8 next_given;
} Loader;

#define ROW_BYTES (REC_SIZE_MAX + 16U)

#ifdef __GNUC__
#define APART __attribute__((noinline))     /* has registers of its own */
#else
#define APART
#endif

/* First '\n' in p .. end-1, or end. */
static APART const u8 *line_end(const u8 *p, const u8 *end)
{
#if UINT_MAX > 0xFFFFU
    const u32 nl = 0x0A0A0A0AUL, one = 0x01010101UL, sign = 0x80808080UL;
    const u32 *q;
    u32 x, y;
    u16 k;

    for (; ((size_t)p & 3) != 0; p++)
        if (p == end || *p == '\n')
            return p;
    q = (const u32 *)(const void *)p;
    for (k = (u16)(end - p) >> 3; k != 0; k--) {
        x = *q++ ^ nl;
        y = *q++ ^ nl;
        /* Bytes above 0x8A do this too: then the search goes on. */
        if (((x - one) | (y - one)) & sign)
            for (p = (const u8 *)(q - 2); p < (const u8 *)q; p++)
                if (*p == '\n')
                    return p;
    }
    p = (const u8 *)q;
#endif
    while (p < end && *p != '\n')
        p++;
    return p;
}

/* Gets the next line, without its end. GE_EOF after the last. */
static APART int read_line(Loader *l)
{
    IoRd *r = l->r;
    const u8 *p, *end, *q;
    u16 n = 0, k;

    if (io_peek(r) < 0)
        return r->err != GE_OK ? r->err : GE_EOF;
    for (;;) {
        p = r->data + r->pos;
        end = r->data + r->len;
        q = line_end(p, end);
        k = (u16)(q - p);
        r->pos = (u16)(r->pos + k + (q < end));
        if (q < end && n == 0) {
            l->p = p;
            l->n = k;
            break;
        }
        if ((u32)n + k > ROW_BYTES)
            return GE_TOOBIG;
        if (l->long_line == NULL) {
            l->long_line = (u8 *)mem_palloc(ROW_BYTES);
            if (l->long_line == NULL)
                return GE_NOMEM;
        }
        memcpy(l->long_line + n, p, k);
        n = (u16)(n + k);
        if (q < end || io_peek(r) < 0) {
            l->p = l->long_line;
            l->n = n;
            break;
        }
    }
    if (l->n > 0 && l->p[l->n - 1] == '\r')
        l->n--;
    return r->err;
}

/* Number after "%key ". Returns 0 if the line is another. */
static int number_line(const Loader *l, const char *key, u32 *v)
{
    u16 k = (u16)strlen(key), i;

    if (l->n <= k || memcmp(l->p, key, k) != 0)
        return 0;
    *v = 0;
    for (i = k; i < l->n && (u8)(l->p[i] - '0') <= 9 && i < k + 9U; i++)
        *v = *v * 10 + (u32)(l->p[i] - '0');
    return 1;
}

static int read_first(Loader *l)
{
    static const char magic[] = "%gus rec ";
    int rc = read_line(l);
    u32 v;

    if (rc == GE_EOF || rc == GE_TOOBIG)
        return GE_FORMAT;
    if (rc != GE_OK)
        return rc;
    if (!number_line(l, magic, &v))
        return GE_FORMAT;
    return v == 1 ? GE_OK : v == 0 ? GE_FORMAT : GE_VERSION;
}

/* The header is complete: compares its schema with the module's. */
static int end_header(Loader *l)
{
    RecSet *s = l->s;
    const char *a, *b;
    u16 na, nb;
    int rc;

    l->body = 1;
    a = rec_head_find(s->head.p, "schema", &na);
    b = rec_head_find(l->schema, "schema", &nb);
    if (a == NULL || (b != NULL && (na != nb || memcmp(a, b, na) != 0)))
        return GE_FORMAT;
    rc = rec_head_parse(s);
    na = s->head.len;
    if (rc == GE_OK)
        rc = rec_head_merge(s, l->schema);
    return rc == GE_OK && s->head.len != na ? rec_head_parse(s) : rc;
}

static int keep_line(RecBuf *b, const Loader *l)
{
    int rc = rec_buf_add(b, (const char *)l->p, l->n);

    return rc == GE_OK ? rec_buf_add(b, "\n", 1) : rc;
}

/* The blocks at the end of the set stay locked from line to line. */
static void unlock(Loader *l)
{
    RecSet *s = l->s;

    if (l->c != NULL)
        mem_unlock(s->chunk);
    if (l->page != NULL)
        mem_unlock(s->page[(s->top - 1U) >> REC_PAGE_BITS]);
    l->c = NULL;
    l->page = NULL;
}

static void relock(Loader *l)
{
    RecSet *s = l->s;

    if (s->top == 0)
        return;
    l->page = (RecSlot *)mem_lock(s->page[(s->top - 1U) >> REC_PAGE_BITS]);
    l->c = (RecChunk *)mem_lock(s->chunk);
    l->prev = (const u8 *)l->c + l->page[(s->top - 1U) &
                                         (REC_PAGE - 1)].off + REC_HEAD;
    l->prev += ((const u16 *)(const void *)l->prev)[-1] >> 15;
}

/* An id with the same low bits was there before: whether it was this one. */
static APART int seen_before(Loader *l, u32 id)
{
    int yes;

    unlock(l);                          /* rec_find() locks pages itself */
    yes = rec_find(l->s, id) != REC_NONE;
    relock(l);
    return yes;
}

/* The id at the start of the line "@id<tab>..."; the line becomes what
 * follows. */
static u32 take_id(Loader *l)
{
    const u8 *p = l->p + 1, *end = l->p + l->n;
    u8 *seen;
    u32 id = 0;
    u16 bit;

    while (p < end && (u8)(*p - '0') <= 9) {
        if (id > ID_LAST / 10 - 1)
            id = ID_LAST / 10;          /* no good */
        else
            id = (id << 3) + (id << 1) + (u32)(*p - '0');
        p++;
    }
    if (p < end && *p != '\t') {
        id = 0;                         /* "@7x": all of it is a value */
        p = l->p + 1;
    } else if (p < end) {
        p++;
    }
    l->n = (u16)(end - p);
    l->p = p;
    if (id == 0 || id >= ID_LAST / 10)
        return ID_NEW;
    bit = (u16)(1U << (id & 7));
    seen = l->seen + ((u16)id >> 3 & (SEEN - 1));
    if ((*seen & bit) && seen_before(l, id))
        return ID_NEW;
    *seen |= (u8)bit;
    return id;
}

/* Adds the line as a record. */
static APART int read_record(Loader *l)
{
    RecSet *s = l->s;
    RecSlot *t;
    u32 id = take_id(l);
    u16 n = l->n, need, pad, no = s->top;
    u16 *p;
    u8 *q;
    int k, rc;

    if (n > REC_SIZE_MAX || no >= REC_MAX)
        return GE_TOOBIG;
    if (id > l->max_id && id != ID_NEW)
        l->max_id = id;
    l->renumber = (u16)(l->renumber + (id == ID_NEW));
    if (s->lined && no > 0) {
        k = rec_in_line(s, l->prev, l->nprev, l->p, n);
        s->lined = (u8)(k > 0 || (k == 0 && id > l->prev_id));
    }
    pad = (u16)((size_t)l->p & 1);
    need = (u16)((REC_HEAD + 1 + n + 1) & ~1U);
    if (l->c == NULL || (u16)(l->c->cap - l->c->used) < need) {
        if (l->c != NULL)
            mem_unlock(s->chunk);
        l->c = NULL;
        rc = rec_chunk_new(s, n);
        if (rc != GE_OK)
            return rc;
        l->c = (RecChunk *)mem_lock(s->chunk);
    }
    if ((no & (REC_PAGE - 1)) == 0) {
        if (l->page != NULL)
            mem_unlock(s->page[(no - 1U) >> REC_PAGE_BITS]);
        l->page = NULL;
        if (rec_number(s) == REC_NONE)
            return GE_NOMEM;
        l->page = (RecSlot *)mem_lock(s->page[no >> REC_PAGE_BITS]);
    }
    t = l->page + (no & (REC_PAGE - 1));
    t->id = id;
    t->h = s->chunk;
    t->off = l->c->used;
    p = (u16 *)(void *)((u8 *)l->c + l->c->used);
    p[0] = no;
    p[1] = (u16)(pad != 0 ? n | REC_PAD : n);
    q = (u8 *)(p + 2) + pad;
    memcpy(q, l->p, n);
    l->c->used = (u16)(l->c->used + need);
    l->prev = q;
    l->nprev = n;
    l->prev_id = id;
    s->top++;
    s->count++;
    return GE_OK;
}

static int read_all(Loader *l)
{
    RecSet *s = l->s;
    int rc = read_first(l);

    while (rc == GE_OK && (rc = read_line(l)) == GE_OK) {
        if (l->n == 0)
            continue;
        if (*l->p == '@') {
            if (!l->body)
                rc = end_header(l);
            if (rc == GE_OK)
                rc = read_record(l);
        } else if (l->body || *l->p != '%') {
            rc = keep_line(&s->tail, l);
        } else if (number_line(l, "%next ", &s->next)) {
            l->next_given = 1;
        } else if (!number_line(l, "%rev ", &s->rev)) {
            rc = keep_line(&s->head, l);
        }
    }
    if (rc != GE_EOF)
        return rc;
    return l->body ? GE_OK : end_header(l);
}

/* Gives ids to the records that came without. */
static void number_rest(Loader *l)
{
    RecSet *s = l->s;
    RecSlot t;
    RecNo no;

    if (s->next <= l->max_id)
        s->next = l->max_id + 1;
    if (l->renumber > 0)
        s->lined = 0;
    for (no = 0; l->renumber > 0; no++) {
        rec_slot(s, no, &t);
        if (t.id != ID_NEW)
            continue;
        t.id = s->next++;
        rec_slot_put(s, no, &t);
        l->renumber--;
    }
}

int rec_type_create(void **model, const char *schema)
{
    RecSet *s = (RecSet *)mem_pcalloc(sizeof *s);
    int rc;

    *model = NULL;
    if (s == NULL)
        return GE_NOMEM;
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

int rec_type_load(void **model, IoRd *r, const char *schema)
{
    Loader l;
    void *m;
    int rc = rec_type_create(&m, NULL);

    *model = NULL;
    if (rc != GE_OK)
        return rc;
    memset(&l, 0, sizeof l);
    l.s = (RecSet *)m;
    l.r = r;
    l.schema = schema;
    l.seen = (u8 *)mem_pcalloc(SEEN);
    rc = l.seen != NULL ? read_all(&l) : GE_NOMEM;
    unlock(&l);
    mem_pfree(l.seen);
    mem_pfree(l.long_line);
    if (rc != GE_OK) {
        rec_type_destroy(m);
        return rc;
    }
    number_rest(&l);
    if (l.s->nlead == 0)
        l.s->lined = 0;
    *model = m;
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

int rec_type_save(void *model, IoWr *w, int crlf)
{
    RecSet *s = (RecSet *)model;
    const char *nl = crlf ? "\r\n" : "\n";
    const RecView *v = rec_view_filed(s);
    RecView *own = NULL;
    RecNo no = REC_NONE;
    const u8 *p;
    u16 i, n;
    MemH h;

    if (v == NULL && !s->lined && rec_view_new(&own, s, NULL) == GE_OK) {
        rec_view_finish(own);
        v = own;
    }
    io_printf(w, "%%gus rec 1%s", nl);
    write_lines(w, &s->head, crlf);
    io_printf(w, "%%next %lu%s%%rev %lu%s", (unsigned long)s->next, nl,
              (unsigned long)s->rev, nl);
    for (i = 0; i < s->count && w->err == GE_OK; i++) {
        /* Without memory for the order: as they come. */
        no = v != NULL ? rec_view_all(v, i) : rec_next(s, no);
        io_putc(w, '@');
        io_put_u32(w, rec_id(s, no));
        p = rec_lock(s, no, &n, &h);
        if (n > 0)
            io_putc(w, '\t');
        io_write(w, p, n);
        mem_unlock(h);
        io_write(w, nl, (u16)(crlf ? 2 : 1));
    }
    write_lines(w, &s->tail, crlf);
    rec_view_free(own);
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
    int j = rec_field(s, name), rc;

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
    return rc == GE_OK ? rec_head_parse(s) : rc;
}

int rec_open(Doc **out, const DocType *type, const char *path, int flags,
             DocOpenInfo *info)
{
    static const DocNames names = { get_name, set_name };

    doc_type_names(type->name, &names);
    return doc_open(out, type, path, flags, info);
}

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
