/* recload.c -- reading record files (docs/formats/grf.md).
 *
 * A file is read whole into the chunks of the set, in large pieces that end
 * with a line. The header is read at once. The lines of the records are only
 * looked at when they are needed, or in idle time (rec_scan): on the 68010
 * finding 2,000 of them, with their ids and their order, takes half as long
 * again as reading the file. */
#include "rec_int.h"
#include "gusos.h"
#include <string.h>

#define ID_LAST 0xFFFFFFF0UL
#define SEEN 1024U              /* bytes of the map of ids */
#define SPARE 8U                /* bytes behind a piece, for line_end() */
#define FIRST 32U               /* records looked at at once: a screen */
/* The longest line: a record with its id. */
#define LONGEST (REC_SIZE_MAX + 16U)

#if UINT_MAX > 0xFFFFU
u16 rec_piece = 24576;          /* three blocks of the disk */
#else
u16 rec_piece = 32000;          /* no memory left over in a segment */
#endif
u16 rec_lazy = 16384;

struct RecScan {
    MemH h;                     /* the chunk with the next line */
    u16 at;                     /* where that is in it */
    u16 prev;                   /* and the values before it; 0: elsewhere */
    u32 prev_id, max_id;
    u16 renumber;               /* records without a good id */
    u8 seen[SEEN];              /* ids, by their low bits */
};

typedef struct Loader {
    RecSet *s;
    IoRd *r;
    const char *schema;
    MemH last;                  /* the chunk read last, */
    RecChunk *c;                /* locked */
    u16 rest;                   /* bytes behind it, the start of a line */
    u32 bytes;                  /* of all pieces */
    u16 at;                     /* the next line of the header, in it */
    const u8 *line;             /* this one */
    u16 n;
    u8 eof;
} Loader;

/* ================= pieces of the file ================= */

/* Reads up to n bytes to p. If there is a file behind the stream they do not
 * go through its buffer; what the stream says of its place, its checksum and
 * its end stays right. Returns how many; fewer than n only at the end or after
 * an error. */
static u16 read_bytes(IoRd *r, u8 *p, u16 n)
{
    u16 got = (u16)GUS_MIN(n, (u16)(r->len - r->pos));
    i16 k;

    memcpy(p, r->data + r->pos, got);
    r->pos = (u16)(r->pos + got);
    if (got == n)
        return got;
    if (r->f < 0 || (r->whole && r->len > 0 && r->len < r->cap))
        r->eof = 1;
    if (r->eof || r->err != GE_OK)
        return got;
    if (r->sum_on && r->pos > r->sum_from)
        gus_sum_add(&r->sum, r->data + r->sum_from,
                    (u16)(r->pos - r->sum_from));
    r->offset += r->len;
    r->pos = r->len = r->sum_from = 0;
    while (got < n && !r->eof) {
        k = os_read(r->f, p + got, (u16)(n - got));
        if (k < 0) {
            r->err = k;
            break;
        }
        if (r->sum_on)
            gus_sum_add(&r->sum, p + got, (u16)k);
        r->offset += (u16)k;
        r->eof = (u8)(k == 0 || (r->whole && k < (i16)(n - got)));
        got = (u16)(got + k);
    }
    return got;
}

/* A chunk for a piece of the file behind the `rest` bytes of the last one: as
 * large as there is memory for. */
static MemH piece_new(u16 rest)
{
    u16 more = (u16)(sizeof(RecChunk) + rest + 3 + SPARE);
    u16 size = (u16)GUS_MIN((u32)rec_piece + more, MEM_BLOCK_MAX);
    MemH h = mem_alloc(size);

    while (h == 0 && size > 2 * LONGEST) {
        size >>= 1;
        h = mem_alloc(size);
    }
    return h;
}

/* Reads the next piece. It ends with a line; the start of the next one is
 * left for the piece after it. */
static int next_piece(Loader *l)
{
    RecSet *s = l->s;
    RecChunk *c;
    u16 at, end;
    MemH h;
    u8 *p;

    if (l->rest > LONGEST)
        return GE_TOOBIG;
    h = piece_new(l->rest);
    if (h == 0)
        return GE_NOMEM;
    c = (RecChunk *)mem_lock(h);
    p = (u8 *)c;
    c->next = 0;
    c->cap = mem_size(h);
    /* Read to an address that divides by 4: then the system and the checksum
     * are quick. */
    at = (u16)((sizeof(RecChunk) + l->rest + 3U) & ~3U);
    c->first = (u16)(at - l->rest);
    c->dead = c->lo = c->hi = 0;
    if (l->c != NULL) {
        memcpy(p + c->first, (u8 *)l->c + l->c->used, l->rest);
        l->c->next = h;
        mem_unlock(l->last);
    } else {
        s->chunk = h;
    }
    l->last = h;
    l->c = c;
    end = (u16)((c->cap - at - SPARE) & ~3U);
    end = read_bytes(l->r, p + at, (u16)GUS_MIN(end, rec_piece));
    l->bytes += end;
    end = (u16)(at + end);
    l->eof = l->r->eof;
    c->used = end;
    if (l->r->err != GE_OK)
        return l->r->err;
    if (l->eof && end > c->first && p[end - 1] != '\n') {
        p[end++] = '\n';                /* the last line has no end */
        s->plain = 0;
    }
    for (c->used = end; c->used > c->first && p[c->used - 1] != '\n'; )
        c->used--;
    l->rest = (u16)(end - c->used);
    /* A line that is longer than the piece? */
    return c->used == c->first && !l->eof ? GE_TOOBIG : GE_OK;
}

/* ================= looking for lines ================= */

/* The next '\n' from p on; there is one. */
static REC_APART const u8 *line_end(const u8 *p)
{
#if UINT_MAX > 0xFFFFU
    /* Volatile: then they are kept in registers, not in the code. */
    static const volatile u32 ones = 0x01010101UL;
    const u32 one = ones, nl = one * 10, sign = one << 7;
    const u32 *q;
    u32 x, y;

    for (; ((size_t)p & 3) != 0; p++)
        if (*p == '\n')
            return p;
    for (q = (const u32 *)(const void *)p; ; ) {
        x = *q++ ^ nl;
        y = *q++ ^ nl;
        /* Bytes above 0x8A do this too: then the search goes on. */
        if (((x - one) | (y - one)) & sign)
            for (p = (const u8 *)(q - 2); p < (const u8 *)q; p++)
                if (*p == '\n')
                    return p;
    }
#else
    while (*p != '\n')
        p++;
    return p;
#endif
}

/* The id at the start of the line "@id<tab>..." and where the values begin. */
static u32 take_id(RecSet *s, const u8 **line)
{
    RecScan *k = s->scan;
    const u8 *p = *line + 1;
    u8 *seen, bit, c;
    u16 low = 0;
    u32 id;

    while (low < 1000 && (c = (u8)(*p - '0')) <= 9) {
        low = (u16)((low << 3) + (low << 1) + c);
        p++;
    }
    for (id = low; (c = (u8)(*p - '0')) <= 9; p++)
        id = id < ID_LAST / 10 ? (id << 3) + (id << 1) + c : ID_LAST;
    if (*p == '\t') {
        p++;
    } else if (*p != '\n' && *p != '\r') {
        id = 0;                         /* "@7x": all of it is a value */
        p = *line + 1;
    }
    *line = p;
    if (id == 0 || id >= ID_LAST)
        return REC_ID_NEW;
    bit = (u8)(1U << ((u16)id & 7));
    seen = k->seen + ((u16)id >> 3 & (SEEN - 1));
    if ((*seen & bit) && rec_look(s, id) != REC_NONE)
        return REC_ID_NEW;
    *seen |= bit;
    return id;
}

/* Whether the record at p comes after the one before it. */
static int in_order(const RecSet *s, const RecChunk *c, const u8 *p, u32 id)
{
    RecSlot t;
    int k;

    if (s->scan->prev != 0) {
        k = rec_in_line(s, (const u8 *)c + s->scan->prev, p);
    } else {
        rec_slot(s, (RecNo)(s->top - 1U), &t);
        k = rec_in_line(s, (const u8 *)mem_lock(t.h) + t.off, p);
        mem_unlock(t.h);
    }
    return k > 0 || (k == 0 && id > s->scan->prev_id);
}

/* Adds the record with its values at p, which end before end. */
static int add_record(RecSet *s, RecChunk *c, u32 id, const u8 *p,
                      const u8 *end)
{
    RecScan *k = s->scan;
    const RecNo no = s->top;
    MemH *page = &s->page[no >> REC_PAGE_BITS];
    RecSlot *t;

    if (end - p > (int)REC_SIZE_MAX || no >= REC_MAX)
        return GE_TOOBIG;
    if (*page == 0)
        *page = mem_alloc((u16)(REC_PAGE * sizeof(RecSlot)));
    if (*page == 0)
        return GE_NOMEM;
    if (id == REC_ID_NEW) {
        k->renumber++;
        s->plain = 0;
    } else if (id > k->max_id) {
        k->max_id = id;
    }
    if (s->lined && no > 0)
        s->lined = (u8)in_order(s, c, p, id);
    k->prev_id = id;
    k->prev = (u16)(p - (const u8 *)c);
    t = (RecSlot *)mem_lock(*page) + (no & (REC_PAGE - 1));
    t->id = id;
    t->h = k->h;
    t->off = k->prev;
    t->len = (u16)(end - p);
    mem_unlock(*page);
    s->top++;
    s->count++;
    return GE_OK;
}

static int keep_line(RecBuf *b, const u8 *p, u16 n)
{
    int rc = rec_buf_add(b, (const char *)p, n);

    return rc == GE_OK ? rec_buf_add(b, "\n", 1) : rc;
}

/* Looks at up to n lines of a chunk. */
static int scan_chunk(RecSet *s, RecChunk *c, u16 n)
{
    RecScan *k = s->scan;
    const u8 *p = (const u8 *)c + k->at, *q, *end;
    const u8 *const last = (const u8 *)c + c->used;
    const u8 eol = (u8)(s->crlf ? '\r' : '\n');
    int rc = GE_OK;
    u32 id = 0;

    for (; n > 0 && p < last && rc == GE_OK; n--) {
        q = p;
        if (*p == '@')
            id = take_id(s, &q);
        end = line_end(q);
        k->at = (u16)(end - (const u8 *)c + 1);
        if (end > p && end[-1] == '\r')
            end--;
        if (*end != eol)
            s->plain = 0;
        if (*p == '@') {
            rc = add_record(s, c, id, q, end);
        } else {
            c->dead = (u16)(c->dead + (k->at - (u16)(p - (const u8 *)c)));
            if (end > p)
                rc = keep_line(&s->tail, p, (u16)(end - p));
        }
        p = (const u8 *)c + k->at;
    }
    return rc;
}

void rec_scan_free(RecSet *s)
{
    mem_pfree(s->scan);
    s->scan = NULL;
}

/* All lines were looked at: gives ids to the records that came without. */
static void end_scan(RecSet *s)
{
    u16 left = s->scan->renumber, i;
    RecSlot t;
    RecNo no;

    if (s->next <= s->scan->max_id)
        s->next = s->scan->max_id + 1;
    if (left > 0)
        s->lined = 0;
    rec_scan_free(s);
    for (no = 0; left > 0; no++) {
        rec_slot(s, no, &t);
        if (t.id != REC_ID_NEW)
            continue;
        t.id = s->next++;
        rec_slot_put(s, no, &t);
        left--;
    }
    /* Pages that were there to be safe. */
    for (i = (u16)((s->top + REC_PAGE - 1) >> REC_PAGE_BITS); i < REC_PAGES;
         i++) {
        mem_free(s->page[i]);
        s->page[i] = 0;
    }
}

void rec_scan_from(RecSet *s, MemH h, u16 at)
{
    RecScan *k = s->scan;

    k->h = h;
    k->at = at;
    k->prev = 0;
    k->renumber = 0;
}

int rec_scan(RecSet *s, u16 n)
{
    RecScan *k = s->scan;
    RecChunk *c;
    MemH h;
    u16 was = s->top;
    int rc;

    if (k == NULL)
        return 0;
    while (n > 0 && rec_ix_trying(s))
        if (rec_ix_try(s) && n < REC_MAX)
            return 1;
    h = k->h;
    c = (RecChunk *)mem_lock(h);
    rc = scan_chunk(s, c, n);
    c->hi = s->top;
    if (rc == GE_OK && k->at >= c->used) {
        k->h = c->next;
        k->at = 0;
    }
    mem_unlock(h);
    if (k->h != 0 && k->at == 0) {
        c = (RecChunk *)mem_lock(k->h);
        c->lo = c->hi = s->top;
        k->at = c->first;
        k->prev = 0;
        mem_unlock(k->h);
    }
    if (rc != GE_OK) {
        s->err = rc;
        rec_scan_free(s);
    } else if (k->h == 0) {
        end_scan(s);
    }
    if (s->top != was || s->scan == NULL)
        rec_views_grown(s);
    if (s->scan == NULL)
        rec_views_ready(s);
    return s->scan != NULL;
}

int rec_all(const RecSet *s)
{
    while (s->scan != NULL)
        (void)rec_scan(s->self, REC_MAX);
    return s->err;
}

int rec_look_on(RecSet *s, u16 n, RecNo *top)
{
    int more = rec_scan(s, n);

    *top = s->top;
    return more ? GE_BUSY : s->err;
}

/* ================= the header ================= */

/* Gets the next line of the header. GE_EOF after the last. */
static int header_line(Loader *l)
{
    const u8 *end;
    int rc;

    while (l->c == NULL || l->at >= l->c->used) {
        if (l->eof)
            return GE_EOF;
        rc = next_piece(l);
        if (rc != GE_OK)
            return rc;
        l->at = l->c->first;
    }
    l->line = (const u8 *)l->c + l->at;
    end = line_end(l->line);
    l->n = (u16)(end - l->line);
    if (l->n > 0 && end[-1] == '\r')
        l->n--;
    return GE_OK;
}

static void line_done(Loader *l)
{
    l->at = (u16)(line_end(l->line) - (const u8 *)l->c + 1);
}

/* Number after "%key ". Returns 0 if the line is another. */
static int number_line(const Loader *l, const char *key, u32 *v)
{
    u16 k = (u16)strlen(key), i;

    if (l->n <= k || memcmp(l->line, key, k) != 0)
        return 0;
    *v = 0;
    for (i = k; i < l->n && (u8)(l->line[i] - '0') <= 9 && i < k + 9U; i++)
        *v = *v * 10 + (u32)(l->line[i] - '0');
    return 1;
}

/* The header is complete: compares its schema with the module's. */
static int end_header(Loader *l)
{
    RecSet *s = l->s;
    const char *a, *b;
    u16 na, nb;
    int rc;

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

/* Reads up to the first record. */
static int read_header(Loader *l)
{
    static const char magic[] = "%gus rec ";
    RecSet *s = l->s;
    u32 v;
    int rc = header_line(l);

    if (rc == GE_EOF || rc == GE_TOOBIG)
        return GE_FORMAT;
    if (rc != GE_OK)
        return rc;
    if (!number_line(l, magic, &v) || v == 0)
        return GE_FORMAT;
    if (v != 1)
        return GE_VERSION;
    s->crlf = l->line[l->n] == '\r';
    for (line_done(l); (rc = header_line(l)) == GE_OK && *l->line != '@';
         line_done(l)) {
        if (l->n == 0 || number_line(l, "%next ", &s->next) ||
            number_line(l, "%rev ", &s->rev))
            continue;
        rc = keep_line(*l->line == '%' ? &s->head : &s->tail, l->line, l->n);
        if (rc != GE_OK)
            return rc;
    }
    return rc == GE_OK || rc == GE_EOF ? end_header(l) : rc;
}

/* ================= the file ================= */

/* All is read: which bytes they were, for the index. */
static void file_read(const Loader *l, MemH h, u16 at)
{
    GusSum sum = l->r->sum;

    if (!l->r->sum_on || l->bytes <= rec_lazy)
        return;
    if (l->r->pos > l->r->sum_from)
        gus_sum_add(&sum, l->r->data + l->r->sum_from,
                    (u16)(l->r->pos - l->r->sum_from));
    gus_sum_end(&sum);
    rec_ix_loaded(l->s, io_rd_tell(l->r), &sum, h, at);
}

/* Makes the scan and looks at the first records. If the file is large and all
 * is as usual the others are left for later: then there is memory for them
 * already, as far as can be told, since a file that does not fit has to be
 * refused now. */
static int begin_scan(Loader *l, MemH h, u16 at)
{
    RecSet *s = l->s;
    RecScan *k = (RecScan *)mem_pcalloc(sizeof *k);
    u32 n;
    u16 i;

    if (k == NULL)
        return GE_NOMEM;
    s->scan = k;
    k->h = h;
    k->at = at;
    s->lined = s->nlead > 0;
    if (l->bytes <= rec_lazy)
        return rec_all(s);
    if (!rec_scan(s, FIRST))
        return s->err;
    /* k->h is still the first chunk, or the numbers do not matter. */
    n = l->bytes / ((u16)(k->at - at) / FIRST + 1U);
    n += n >> 3;
    if (s->top < FIRST || k->h != h || n > REC_MAX)
        return rec_all(s);
    s->guess = (u16)n;
    for (i = 0; i <= (u16)n >> REC_PAGE_BITS && i < REC_PAGES; i++) {
        if (s->page[i] == 0)
            s->page[i] = mem_alloc((u16)(REC_PAGE * sizeof(RecSlot)));
        if (s->page[i] == 0)
            return rec_all(s);
    }
    return GE_OK;
}

static int read_file(Loader *l)
{
    MemH h;
    u16 at, used;
    int rc = read_header(l);

    h = l->last;
    at = l->at;
    if (rc == GE_OK) {
        l->c->first = at;
        l->c->lo = 0;
    }
    while (rc == GE_OK && !l->eof)
        rc = next_piece(l);
    if (l->c == NULL)
        return rc;
    used = l->c->used;
    l->c->cap = (u16)GUS_MIN(l->c->cap, used + SPARE);
    mem_unlock(l->last);
    if (rc != GE_OK)
        return rc;
    (void)mem_resize(l->last, (u16)(used + SPARE));
    rc = begin_scan(l, h, at);
    if (rc == GE_OK)
        file_read(l, h, at);
    return rc;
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
    l.s->plain = 1;
    rc = read_file(&l);
    if (rc != GE_OK) {
        rec_type_destroy(m);
        return rc;
    }
    *model = m;
    return GE_OK;
}
