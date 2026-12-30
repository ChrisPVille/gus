/* recload.c -- reading record files (docs/formats/grf.md).
 *
 * A file is read once from its start to its end, a buffer at a time. The header
 * is taken in; of the rest only its division into pieces is noted, with their
 * checksums (rectext.c), and the bytes go. The lines of the records are looked
 * at when they are needed, or in idle time (rec_scan), by reading the pieces
 * again. A small file, and a stream that is not the file the set is known to
 * have, stays in memory: its pieces are kept, and are larger. */
#include "rec_int.h"
#include "gusos.h"
#include <string.h>

#define ID_LAST 0xFFFFFFF0UL
#define SEEN 1024U              /* bytes of the map of ids */
#define SPARE 12U               /* bytes behind a piece, for line_end() */
#define FIRST 32U               /* records looked at at once: a screen */
#define NO_PREV 0xFFFFU
#define OWN_BUF 16384U
#define HELD_PIECE 16000U       /* pieces that stay in memory */

u16 rec_lazy = 16384;

struct RecScan {
    u16 i;                      /* the piece with the next line */
    u16 at;                     /* where that is in it */
    u16 prev;                   /* and the values before it, NO_PREV: in
                                 * another piece */
    u32 prev_id, max_id;
    u16 renumber;               /* records without a good id */
    u8 seen[SEEN];              /* ids, by their low bits */
};

typedef struct Loader {
    RecSet *s;
    IoRd *r;
    const char *schema;
    RecText *t;
    u8 *buf, *own;              /* own: to be freed */
    u16 cap, len;               /* bytes in it */
    u32 base;                   /* place of the first in the file, a multiple
                                 * of 4 */
    u16 from;                   /* the piece begins here, */
    u16 summed;                 /* its words are summed up to here */
    u16 at;                     /* the next line of the header, */
    const u8 *line;             /* this one */
    u16 n;
    GusSum sum, all;            /* of the piece, of all */
    u16 piece;                  /* bytes of one, about */
    u8 eof;
    u8 skim;                    /* the header is known */
} Loader;

/* ================= bytes of the file ================= */

/* Reads up to n bytes to p. If there is a file behind the stream they do not
 * go through its buffer; what the stream says of its place, its checksum and
 * its end stays right. Returns how many; fewer than n only at the end or after
 * an error. */
static u16 read_bytes(IoRd *r, u8 *p, u16 n)
{
    u16 got = (u16)GUS_MIN(n, (u16)(r->len - r->pos));
    i16 k;

    if (got > 0)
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

/* Sums the words of the buffer before `end`. */
static void sum_to(Loader *l, u16 end)
{
    end &= ~3U;
    if (end > l->summed) {
        rec_piece_sum(NULL, &l->sum, &l->all, l->buf + l->summed,
                      (u16)(end - l->summed));
        l->summed = end;
    }
}

/* Reads on. The bytes from `keep` on stay, at the front of the buffer: a word
 * of the file is one of memory, which makes the checksum quick. GE_TOOBIG: the
 * buffer is full. */
static int read_on(Loader *l, u16 keep)
{
    u16 k = keep & ~3U, n;

    sum_to(l, keep);
    if (k > 0) {
        memmove(l->buf, l->buf + k, (u16)(l->len - k));
        l->base += k;
        l->len = (u16)(l->len - k);
        l->at = (u16)(l->at - k);
        l->from = (u16)(l->from - k);
        l->summed = (u16)(l->summed - k);
    }
    n = (u16)(l->cap - SPARE - l->len);
    if (n >= 8192)
        n &= ~8191U;                    /* whole blocks of the disk */
    else if (n >= 512)
        n &= ~511U;
    if (n == 0)
        return GE_TOOBIG;
    l->len = (u16)(l->len + read_bytes(l->r, l->buf + l->len, n));
    l->eof = l->r->eof;
    return l->r->err;
}

/* Keeps the piece from l->from to `end` in memory. */
static int hold_piece(Loader *l, RecPiece *p, u16 end)
{
    const u16 from = l->from & ~3U, n = (u16)(end - from);
    u8 *q;

    p->h = mem_alloc((u16)(n + SPARE));
    if (p->h == 0)
        return GE_NOMEM;
    q = (u8 *)mem_lock(p->h);
    memcpy(q, l->buf + from, n);
    memset(q + n, '\n', SPARE);
    mem_unlock(p->h);
    return GE_OK;
}

/* A piece ends before `end`. It began at `at` of the file. */
static int cut(Loader *l, u32 at, u16 end)
{
    RecText *t = l->t;
    RecPiece *p = rec_text_add(t);
    const u32 len = l->base + end - at;

    if (p == NULL)
        return GE_NOMEM;
    if (len > 0xFFFFU)
        return GE_TOOBIG;
    sum_to(l, end);
    rec_piece_sum(p, &l->sum, NULL, l->buf + l->summed,
                  (u16)(end - l->summed));
    gus_sum_begin(&l->sum);
    p->at = at;
    p->len = (u16)len;
    if (t->n > 1) {
        t->most = GUS_MAX(t->most, p->len);
        if (t->held && hold_piece(l, p, end) != GE_OK)
            return GE_NOMEM;
        if (!t->held && t->n <= 3)      /* the first screen is in them */
            rec_piece_keep(l->s, (int)(t - l->s->text), (u16)(t->n - 1),
                           l->buf + l->from);
    }
    l->from = end;
    return GE_OK;
}

/* Where the piece from l->from on ends: after the last line that is not longer
 * than l->piece, or the first one. 0: not in the buffer. */
static u16 piece_end(const Loader *l)
{
    const u16 want = (u16)GUS_MIN(l->piece, (u16)(l->len - l->from));
    const u8 *const from = l->buf + l->from, *p = from + want;

    if (want < l->piece)
        return l->eof ? l->len : 0;
    while (p > from && p[-1] != '\n')
        p--;
    if (p == from) {
        p = (const u8 *)memchr(from + want, '\n',
                               (u16)(l->len - l->from - want));
        if (p == NULL)
            return l->eof ? l->len : 0;
        p++;
    }
    return (u16)(p - l->buf);
}

/* Divides what follows the header. */
static int read_pieces(Loader *l)
{
    u16 end;
    int rc = GE_OK;

    l->piece = l->t->held ? (u16)GUS_MIN(HELD_PIECE, l->cap / 2) : l->piece;
    while (rc == GE_OK && (l->from < l->len || !l->eof)) {
        end = piece_end(l);
        rc = end != 0 ? cut(l, l->base + l->from, end) : read_on(l, l->from);
    }
    if (rc != GE_OK)
        return rc;
    l->t->size = l->base + l->len;
    gus_sum_add(&l->all, l->buf + l->summed, (u16)(l->len - l->summed));
    if (l->len > 0 && l->buf[l->len - 1] != '\n')
        l->s->plain = 0;                /* the last line has no end */
    return GE_OK;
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

/* Whether the record at off of the piece at c comes after the one before it. */
static int in_order(const RecSet *s, const u8 *c, u16 off, u32 id)
{
    const u8 *p;
    u16 len;
    MemH h;
    int k;

    if (s->scan->prev != NO_PREV) {
        k = rec_in_line(s, c + s->scan->prev, c + off);
    } else {
        p = rec_lock(s, (RecNo)(s->top - 1U), &len, &h);
        k = rec_in_line(s, p, c + off);
        mem_unlock(h);
    }
    return k > 0 || (k == 0 && id > s->scan->prev_id);
}

/* Adds the record with its values at off .. end - 1 of the piece at c. */
static int add_record(RecSet *s, const u8 *c, u32 id, u16 off, u16 end)
{
    RecScan *k = s->scan;
    const RecNo no = s->top;
    MemH *page = &s->page[no >> REC_PAGE_BITS];
    RecSlot *t;

    if ((u16)(end - off) > REC_SIZE_MAX || no >= REC_MAX)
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
        s->lined = (u8)in_order(s, c, off, id);
    k->prev_id = id;
    k->prev = off;
    t = (RecSlot *)mem_lock(*page) + (no & (REC_PAGE - 1));
    t->id = id;
    t->h = k->i;
    t->off = off;
    t->len = (u16)((end - off) | REC_FILED);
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

/* Looks at up to n lines of the piece at c, which has `len` bytes. */
static int scan_piece(RecSet *s, const u8 *c, u16 len, u16 n)
{
    RecScan *k = s->scan;
    const u8 *p = c + k->at, *q, *end;
    const u8 *const last = c + len;
    const u8 eol = (u8)(s->crlf ? '\r' : '\n');
    int rc = GE_OK;
    u32 id = 0;

    for (; n > 0 && p < last && rc == GE_OK; n--) {
        q = p;
        if (*p == '@')
            id = take_id(s, &q);
        end = line_end(q);
        k->at = (u16)(end - c + 1);
        if (end > p && end[-1] == '\r')
            end--;
        if (*end != eol)
            s->plain = 0;
        if (*p == '@')
            rc = add_record(s, c, id, (u16)(q - c), (u16)(end - c));
        else if (end > p)
            rc = keep_line(&s->tail, p, (u16)(end - p));
        p = c + k->at;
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
    s->text[0].count = s->top;
    s->text[0].plain = s->plain;
    s->text[0].crlf = s->crlf;
    s->mapped = 1;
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

void rec_scan_from(RecSet *s, u16 i, u16 at)
{
    RecScan *k = s->scan;

    k->i = i;
    k->at = at;
    k->prev = NO_PREV;
    k->renumber = 0;
}

/* Looks at up to n lines, up to the end of a piece. GE_BUSY: there are more. */
static int scan_some(RecSet *s, u16 n)
{
    RecScan *k = s->scan;
    RecPiece *p;
    const u8 *c;
    MemH h;
    int rc;

    if (k->i >= s->text[0].n)
        return GE_OK;
    c = rec_piece_lock(s, 0, k->i, &h);
    if (c == NULL)
        return s->err;
    p = &s->text[0].piece[k->i];
    if (k->at == 0)
        p->lo = s->top;
    rc = scan_piece(s, c, p->len, n);
    mem_unlock(h);
    p->n = (u16)(s->top - p->lo);
    if (rc != GE_OK)
        return rc;
    if (s->strange)
        return s->err;
    if (k->at >= p->len) {
        k->i++;
        k->at = 0;
        k->prev = NO_PREV;
    }
    return k->i < s->text[0].n ? GE_BUSY : GE_OK;
}

int rec_scan(RecSet *s, u16 n)
{
    u16 was = s->top;
    int rc;

    if (s->scan == NULL)
        return 0;
    while (n > 0 && rec_ix_trying(s))
        if (rec_ix_try(s) && n < REC_MAX)
            return 1;
    rc = scan_some(s, n);
    if (rc == GE_OK) {
        end_scan(s);
    } else if (rc != GE_BUSY) {
        s->err = rc;
        rec_scan_free(s);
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

    while ((end = (const u8 *)memchr(l->buf + l->at, '\n',
                                     (u16)(l->len - l->at))) == NULL) {
        if (l->eof && l->at == l->len)
            return GE_EOF;
        if (l->eof) {
            end = l->buf + l->len;      /* the last line has no end */
            break;
        }
        rc = read_on(l, l->at);
        if (rc != GE_OK)
            return rc;
    }
    l->line = l->buf + l->at;
    l->n = (u16)(end - l->line);
    if (l->n > 0 && end[-1] == '\r')
        l->n--;
    return GE_OK;
}

static void line_done(Loader *l)
{
    const u16 end = (u16)(l->line - l->buf + l->n);

    l->at = (u16)GUS_MIN((u16)(end + (l->buf[end] == '\r') + 1), l->len);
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

/* Reads up to the first record: that is piece 0. */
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
    l->t->crlf = l->line[l->n] == '\r';
    for (line_done(l); (rc = header_line(l)) == GE_OK && *l->line != '@';
         line_done(l)) {
        if (l->n == 0 || number_line(l, "%rev ", &l->t->rev))
            continue;
        if (number_line(l, "%next ", &v)) {
            if (!l->skim)
                s->next = v;
            continue;
        }
        if (l->skim)
            continue;
        rc = keep_line(*l->line == '%' ? &s->head : &s->tail, l->line, l->n);
        if (rc != GE_OK)
            return rc;
    }
    if (rc != GE_OK && rc != GE_EOF)
        return rc;
    rc = l->skim ? GE_OK : end_header(l);
    l->from = 0;
    return rc == GE_OK ? cut(l, 0, l->at) : rc;
}

/* ================= the file ================= */

/* Makes the scan and looks at the first records. If the file is large and all
 * is as usual the others are left for later: then there is memory for them
 * already, as far as can be told, since a file that does not fit has to be
 * refused now. */
static int begin_scan(RecSet *s)
{
    RecScan *k = (RecScan *)mem_pcalloc(sizeof *k);
    const RecText *t = &s->text[0];
    const u32 bytes = t->size - t->piece[0].len;
    u32 n;
    u16 i;

    if (k == NULL)
        return GE_NOMEM;
    s->scan = k;
    k->i = 1;
    k->prev = NO_PREV;
    s->lined = s->nlead > 0;
    if (t->size <= rec_lazy)
        return rec_all(s);
    while (s->top < FIRST)
        if (!rec_scan(s, (u16)(FIRST - s->top)))
            return s->err;
    n = t->piece[k->i].at + k->at - t->piece[1].at;
    n = bytes / ((u16)(n / FIRST) + 1U);
    n += n >> 3;
    if (n > REC_MAX)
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

/* A buffer: that of the stream if it is empty and large enough. */
static int take_buffer(Loader *l)
{
    IoRd *r = l->r;

    if (r->f >= 0 && r->len == 0 && r->cap >= 8192 &&
        ((size_t)r->buf & 3) == 0) {
        l->buf = r->buf;
        l->cap = (u16)GUS_MIN(r->cap, MEM_BLOCK_MAX) & ~3U;
        return GE_OK;
    }
    l->cap = OWN_BUF;
    l->buf = l->own = (u8 *)mem_palloc(l->cap);
    return l->own != NULL ? GE_OK : GE_NOMEM;
}

/* Reads the text of a stream that is at its start. The stream says of its
 * place, its checksum and its end what it would if it had been read as
 * usual. */
static int read_text(Loader *l)
{
    IoRd *r = l->r;
    const u8 on = r->sum_on;
    int rc = take_buffer(l);

    if (rc != GE_OK)
        return rc;
    gus_sum_begin(&l->sum);
    gus_sum_begin(&l->all);
    r->sum_on = 0;
    rc = read_header(l);
    if (rc == GE_OK)
        rc = read_pieces(l);
    mem_pfree(l->own);
    l->own = NULL;
    r->sum_on = on;
    r->sum_from = r->pos;
    if (on)
        r->sum = l->all;
    return rc;
}

/* The length of the file of a stream, 0 if it has none or is not at its
 * start. */
static u32 file_size(const IoRd *r)
{
    i32 n;

    if (r->f < 0 || r->offset != 0 || r->len != 0)
        return 0;
    n = os_seek(r->f, 0, OS_SEEK_END);
    return n > 0 && os_seek(r->f, 0, OS_SEEK_SET) == 0 ? (u32)n : 0;
}

/* Gives the set the next path that the file of `size` bytes can have, after
 * the one it was given last: that which the caller of the load named, or that
 * of another set. 0: there is none. */
static int next_path(RecSet *s, u32 size, const char **last)
{
    const char *p;
    OsStat st;

    do {
        p = *last == NULL ? rec_text_hinted() : NULL;
        if (p == NULL)
            p = rec_text_path(s, *last == rec_text_hinted() ? NULL : *last);
        *last = p;
    } while (p != NULL && p != rec_text_hinted() &&
             (os_stat(p, &st) != GE_OK || st.size != size));
    return p != NULL && rec_text_named(s, p) == GE_OK;
}

/* Loads with the text in the file, or in memory. */
static int load(RecSet *s, IoRd *r, const char *schema, int held)
{
    const char *last = NULL;
    const u32 size = file_size(r);
    Loader l;
    int rc;

    if (!held && (size <= rec_lazy || !next_path(s, size, &last) ||
                  rec_blocks_need(s, rec_piece) != GE_OK))
        return GE_UNSUPPORTED;
    memset(&l, 0, sizeof l);
    l.s = s;
    l.r = r;
    l.schema = schema;
    l.t = &s->text[0];
    l.t->held = (u8)held;
    l.piece = rec_piece_for(size);
    s->plain = 1;
    rc = read_text(&l);
    if (rc != GE_OK)
        return rc;
    s->rev = l.t->rev;
    s->crlf = l.t->crlf;
    while (!held && !rec_text_is_file(s, 0))
        if (!next_path(s, size, &last))
            return GE_UNSUPPORTED;
    rc = begin_scan(s);
    if (rc != GE_OK || !r->sum_on || l.t->size <= rec_lazy)
        return rc;
    gus_sum_end(&l.all);
    rec_ix_loaded(s, l.t->size, &l.all);
    return GE_OK;
}

int rec_type_load(void **model, IoRd *r, const char *schema)
{
    void *m;
    int held, rc = GE_UNSUPPORTED;

    *model = NULL;
    for (held = 0; held < 2 && rc == GE_UNSUPPORTED; held++) {
        rc = rec_type_create(&m, NULL);
        if (rc != GE_OK)
            return rc;
        rc = load((RecSet *)m, r, schema, held);
        if (rc == GE_OK) {
            *model = m;
            return GE_OK;
        }
        rec_type_destroy(m);
        if (rc == GE_UNSUPPORTED && r->f >= 0 && r->offset > 0) {
            /* It was no file that can be read again. */
            r->pos = r->len = r->eof = 0;
            r->offset = 0;
            if (os_seek(r->f, 0, OS_SEEK_SET) != 0)
                rc = GE_IO;
        }
    }
    return rc;
}

/* ================= a file written without notes ================= */

/* Notes the places of the records of a piece. Returns how many slots of the
 * text in use have their line there, REC_NONE if one is not as it was. */
static u16 relink_piece(RecSet *s, u16 i)
{
    RecText *t = &s->text[!s->cur];
    RecPiece *p = &t->piece[i];
    const u8 *c, *q, *end;
    u16 found = 0, *list;
    RecSlot slot;
    RecNo no;
    u32 id;
    MemH h;

    c = rec_piece_lock(s, !s->cur, i, &h);
    if (c == NULL)
        return REC_NONE;
    p->lo = t->count;
    for (q = c; q < c + p->len && found != REC_NONE; q = end + 1) {
        end = line_end(q);
        if (*q != '@')
            continue;
        for (id = 0, q++; (u8)(*q - '0') <= 9; q++)
            id = id * 10 + (u32)(*q - '0');
        q += *q == '\t';
        no = rec_look(s, id);
        if (no != REC_NONE) {
            rec_slot(s, no, &slot);
            if (REC_IN_FILE(&slot) && REC_WHICH(&slot) == s->cur) {
                if (REC_LEN(&slot) != (u16)(end - (end[-1] == '\r') - q))
                    found = REC_NONE;
                else
                    found++;
            }
        }
        if (t->count >= s->top) {
            found = REC_NONE;
        } else {
            list = (u16 *)mem_lock(t->list) + 2 * t->count++;
            list[0] = (u16)(q - c);
            list[1] = no;
            mem_unlock(t->list);
        }
    }
    mem_unlock(h);
    p->n = (u16)(t->count - p->lo);
    return found;
}

/* How many records are in the text in use. */
static u16 filed_count(const RecSet *s)
{
    RecSlot t;
    RecNo no;
    u16 n = 0;

    for (no = 0; no < s->top; no++) {
        rec_slot(s, no, &t);
        n = (u16)(n + (t.id != 0 && REC_IN_FILE(&t) &&
                       REC_WHICH(&t) == s->cur));
    }
    return n;
}

int rec_relink(RecSet *s)
{
    RecText *t = &s->text[!s->cur];
    OsFile f = s->path != NULL && s->scan == NULL
                   ? os_open(s->path, OS_RD | OS_PLAIN) : -1;
    u16 i, n = 0, k;
    Loader l;
    IoRd r;
    int rc;

    if (f < 0)
        return 0;
    rec_text_free(s, !s->cur);
    io_rd_file(&r, f, NULL, 0);
    memset(&l, 0, sizeof l);
    l.s = s;
    l.r = &r;
    l.t = t;
    l.skim = 1;
    l.piece = rec_piece_for(s->text[s->cur].size);
    rc = read_text(&l);
    os_close(f);
    /* Only a later revision can be one that this program wrote since. */
    if (rc == GE_OK && t->rev > s->text[s->cur].rev)
        t->list = mem_alloc((u16)(4 * s->top + 4));
    for (i = 1; i < t->n && t->list != 0 && n != REC_NONE; i++) {
        k = relink_piece(s, i);
        n = k == REC_NONE ? REC_NONE : (u16)(n + k);
    }
    if (t->list == 0 || n != filed_count(s)) {
        rec_text_free(s, !s->cur);
        return 0;
    }
    t->plain = 0;                       /* its lines were not looked at */
    t->done = 1;
    return 1;
}
