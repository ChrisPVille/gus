/* rectext.c -- the text of the records that did not change: it stays in the
 * file, and pieces of it are read again when they are needed.
 *
 * A text is a list of pieces, whole lines each, with the checksum that every
 * piece had when it was read or written for the first time. The checksum is
 * looked at whenever a piece is read again, so what a record is said to hold
 * is what it held then, or the set has an error (s->err): no other program can
 * put something else in its place unseen.
 *
 * All sets share a few blocks for the pieces read last.
 *
 * Saving writes another file, in which the lines lie elsewhere. Whoever writes
 * it notes its pieces and the place of each record (RecOut), in the second
 * text of the set. When the file has its name the records go over to that
 * (rec_text_switch). Which of the two a record is in is said by its slot, so
 * they can do so in steps. Until then the old file must be readable. On Unix it
 * is, as long as it is open, whatever has its name; on DOS an open file must
 * not be replaced: there it is opened for every piece, and a piece that is not
 * what it was shows that the new file is there. */
#include "rec_int.h"
#include "gusos.h"
#include <string.h>

#define MIN_BLOCKS 3            /* one is locked, another is compared with it,
                                 * and one to spare */
#define MAX_BLOCKS 24           /* half of a file of 200 KB */
#define FEW_BLOCKS 6            /* enough to go through it in its order */
#define KEEP_FREE 60000UL       /* memory that is not taken for more of them */
#define PIECES 800U             /* of a file, about, at most */
#define SPARE 12U               /* bytes in front of a piece and behind it */

u8 rec_brief;
u8 rec_blocks_max = MAX_BLOCKS;
u16 rec_pieces_read;
/* Reading 2 KB instead, on the 68010, takes 55,000 cycles and not 75,000, but
 * dividing a file of 220 KB when it is opened 450,000 more, and looking through
 * all of it 2,000,000. */
u16 rec_piece = 4096;

/* Whether a file must not stay open. */
static int brief(void)
{
    if (rec_brief == 0)
        rec_brief = (u8)(os_names_83() ? 2 : 1);
    return rec_brief == 2;
}

/* ================= the blocks ================= */

typedef struct Block {
    MemH h;
    u16 size;
    const RecSet *set;          /* NULL: there is nothing in it */
    u8 which;                   /* text of the set */
    u16 piece;
    u16 used;                   /* when: the clock then */
} Block;

static Block block[MAX_BLOCKS];
static u16 nblocks, clock;
static MemH nothing;            /* an empty record */
static RecSet *sets;

static int block_new(u16 size)
{
    Block *b = &block[nblocks];

    if (nblocks >= rec_blocks_max || (b->h = mem_alloc(size)) == 0)
        return 0;
    b->size = size;
    b->set = NULL;
    b->used = 0;
    nblocks++;
    return 1;
}

static void block_empty(Block *b)
{
    if (b->set != NULL)
        b->set->text[b->which].piece[b->piece].h = 0;
    b->set = NULL;
    b->used = 0;
}

int rec_blocks_need(RecSet *s, u16 most)
{
    const u16 size = (u16)(GUS_MAX(most, rec_piece) + SPARE);
    u16 i, n = 0;

    for (i = 0; i < nblocks; i++)
        n = (u16)(n + (block[i].size >= size));
    for (i = 0; i < nblocks && n < MIN_BLOCKS; i++)
        if (block[i].size < size) {
            block_empty(&block[i]);
            if (mem_resize(block[i].h, size) != GE_OK)
                break;
            block[i].size = size;
            n++;
        }
    while (n < MIN_BLOCKS)
        if (block_new(size))
            n++;
        else if (s == NULL || (!rec_views_trim(s) && !rec_keys_trim(s)))
            return GE_NOMEM;
    return GE_OK;
}

int rec_blocks_trim(void)
{
    if (nblocks <= MIN_BLOCKS)
        return 0;
    /* The last ones were taken when there was memory to spare. */
    block_empty(&block[--nblocks]);
    mem_free(block[nblocks].h);
    return 1;
}

/* The block that takes the next piece of n bytes. There get to be many only
 * for one who does not go through a file from its beginning to its end. */
static Block *block_for(u16 n, int next)
{
    Block *b, *best = NULL;
    u16 i;

    for (i = 0; i < nblocks; i++) {
        b = &block[i];
        if (b->size >= n && (best == NULL || b->used < best->used))
            best = b;
    }
    if ((best == NULL || best->set != NULL) && nblocks < rec_blocks_max &&
        (nblocks < FEW_BLOCKS || !next) && mem_avail() > KEEP_FREE &&
        block_new((u16)GUS_MAX(n, rec_piece + SPARE)))
        best = &block[nblocks - 1];
    if (best != NULL)
        block_empty(best);
    return best;
}

/* The clock began anew. */
static void block_ages(void)
{
    u16 i;

    for (i = 0; i < nblocks; i++)
        block[i].used >>= 1;
    clock >>= 1;
}

/* ================= life ================= */

static const char *hint;

void rec_text_hint(const char *path)
{
    hint = path;
}

const char *rec_text_hinted(void)
{
    return hint;
}

int rec_text_init(RecSet *s)
{
    s->text[0].f = s->text[1].f = -1;
    if (nothing == 0) {
        nothing = mem_calloc(8);
        if (nothing == 0)
            return GE_NOMEM;
        memset(mem_lock(nothing), '\n', 8);
        mem_unlock(nothing);
    }
    s->next_set = sets;
    sets = s;
    return GE_OK;
}

static int file_opened;         /* DOS: how deep in rec_text_hold() */
static OsFile file = -1;        /* and the file open for it, */
static const RecText *file_of;  /* of this text */

static void file_close(void)
{
    if (file >= 0)
        os_close(file);
    file = -1;
}

void rec_text_hold(int on)
{
    file_opened += on;
    if (file_opened == 0)
        file_close();
}

/* Forgets a text. */
void rec_text_free(RecSet *s, int which)
{
    RecText *t = &s->text[which];
    u16 i;

    for (i = 0; i < nblocks; i++)
        if (block[i].set == s && block[i].which == which)
            block_empty(&block[i]);
    for (i = 0; i < t->n && t->held; i++)
        mem_free(t->piece[i].h);
    if (t->f >= 0)
        os_close(t->f);
    if (file_of == t)
        file_close();
    mem_pfree(t->piece);
    mem_free(t->list);
    memset(t, 0, sizeof *t);
    t->f = -1;
}

void rec_text_end(RecSet *s)
{
    RecSet **p;

    rec_text_free(s, 0);
    rec_text_free(s, 1);
    mem_pfree(s->out);
    mem_pfree(s->path);
    mem_free(s->map);
    for (p = &sets; *p != NULL && *p != s; p = &(*p)->next_set)
        ;
    if (*p != NULL)
        *p = s->next_set;
    if (sets != NULL)
        return;
    while (nblocks > 0)
        mem_free(block[--nblocks].h);
    mem_free(nothing);
    nothing = 0;
}

int rec_text_named(RecSet *s, const char *path)
{
    char *p;

    if (path != NULL && s->path != NULL && strcmp(path, s->path) == 0)
        return GE_OK;
    p = path != NULL ? (char *)mem_palloc((u16)(strlen(path) + 1)) : NULL;
    if (p == NULL && path != NULL)
        return GE_NOMEM;
    if (p != NULL)
        strcpy(p, path);
    mem_pfree(s->path);
    s->path = p;
    return GE_OK;
}

RecPiece *rec_text_add(RecText *t)
{
    RecPiece *p;
    u16 cap;

    if (t->n == t->cap) {
        cap = (u16)GUS_MIN(t->cap + t->cap / 2 + 16U,
                           MEM_BLOCK_MAX / sizeof *p);
        p = cap > t->cap ? (RecPiece *)mem_palloc((u16)(cap * sizeof *p))
            : NULL;
        if (p == NULL)
            return NULL;
        if (t->n > 0)
            memcpy(p, t->piece, (u16)(t->n * sizeof *p));
        mem_pfree(t->piece);
        t->piece = p;
        t->cap = cap;
    }
    p = &t->piece[t->n++];
    memset(p, 0, sizeof *p);
    return p;
}

/* ================= reading ================= */

/* The open file of a text. */
static OsFile text_file(const RecSet *s, RecText *t)
{
    OsFile f = t->f;

    if (brief())
        f = file_of == t ? file : -1;
    if (f >= 0)
        return f;
    if (brief())
        file_close();
    f = s->path != NULL ? os_open(s->path, OS_RD | OS_PLAIN) : -1;
    if (brief()) {
        file = f;
        file_of = t;
    } else {
        t->f = f;
    }
    return f;
}

/* Bytes of the file of a text. */
static int text_read(const RecSet *s, RecText *t, u32 at, u8 *p, u16 n)
{
    const OsFile f = text_file(s, t);
    const int ok = f >= 0 && os_seek(f, (i32)at, OS_SEEK_SET) >= 0 &&
        os_read(f, p, n) == (i16)n;

    if (file_opened == 0)
        file_close();
    return ok;
}

int rec_text_is_file(RecSet *s, int which)
{
    RecText *t = &s->text[which];
    const RecPiece *head = t->piece;
    GusSum sum;
    Block *b;
    u32 at;
    u16 n;
    u8 *q;
    OsFile f;
    int ok;

    if (s->path == NULL || t->n == 0 ||
        rec_blocks_need(s, t->most) != GE_OK)
        return 0;
    b = block_for(rec_piece, 1);
    if (b == NULL)
        return 0;
    q = (u8 *)mem_lock(b->h);
    rec_text_hold(1);
    f = text_file(s, t);
    ok = f >= 0 && os_seek(f, 0, OS_SEEK_END) == (i32)t->size;
    gus_sum_begin(&sum);
    for (at = 0; at < head->len && ok; at += n) {
        n = (u16)GUS_MIN(rec_piece & ~3U, head->len - at);
        ok = text_read(s, t, at, q, n);
        gus_sum_add(&sum, q, n);
    }
    mem_unlock(b->h);
    rec_text_hold(-1);
    gus_sum_end(&sum);
    ok = ok && sum.a == head->a && sum.b == head->b;
    if (!ok && t->f >= 0) {
        os_close(t->f);
        t->f = -1;
    }
    return ok;
}

static void block_set(Block *b, RecSet *s, int which, u16 i)
{
    b->set = s;
    b->which = (u8)which;
    b->piece = i;
    s->text[which].piece[i].h = b->h;
}

void rec_piece_keep(RecSet *s, int which, u16 i, const u8 *q)
{
    const RecPiece *p = &s->text[which].piece[i];
    const u16 lead = (u16)(p->at & 3), n = (u16)(lead + p->len);
    u16 k;
    u8 *to;

    for (k = 0; k < nblocks; k++)
        if (block[k].set == NULL && block[k].size >= n + 2U)
            break;
    if (k == nblocks)
        return;
    to = (u8 *)mem_lock(block[k].h);
    memcpy(to + lead, q, p->len);
    memset(to + n, '\n', 2);
    mem_unlock(block[k].h);
    block_set(&block[k], s, which, i);
}

/* Reads a piece into a block. 0: it is not what it was. */
static int piece_read(RecSet *s, int which, u16 i)
{
    RecText *t = &s->text[which];
    const RecPiece *p = &t->piece[i];
    const u16 lead = (u16)(p->at & 3), n = (u16)(lead + p->len);
    static u16 last;
    Block *b = block_for((u16)(n + SPARE - 3), (u16)(i - last) <= 1);
    GusSum sum;
    u8 *q;
    int ok;

    last = i;
    rec_pieces_read++;
    if (b == NULL)
        return 0;
    q = (u8 *)mem_lock(b->h);
    ok = text_read(s, t, p->at - lead, q, n);
    if (ok) {
        gus_sum_begin(&sum);
        gus_sum_add(&sum, q, n);
        gus_sum_end(&sum);
        ok = sum.a == p->a && sum.b == p->b;
        memset(q + n, '\n', 2);
    }
    mem_unlock(b->h);
    if (!ok)
        return 0;
    block_set(b, s, which, i);
    return 1;
}

/* Notes that a piece is in use now. */
static void piece_used(MemH h)
{
    Block *b = block;

    while (b->h != h)
        b++;
    if (++clock == 0xFFFFU)
        block_ages();
    b->used = clock;
}

/* On DOS the file may have been replaced by the one written last: then the
 * records are in that. Returns 1 if they have gone over to it. */
static int file_went(RecSet *s)
{
    const int was = s->cur;

    if (!brief() || s->switching == 2 || s->out != NULL)
        return 0;
    /* What is known of the file written last may be out of date, too, if a copy
     * of the document has written another one since: that frees it. */
    if (s->text[!was].done)
        (void)rec_text_switch(s, REC_MAX);
    return s->cur != was ||
        (!s->text[!was].done && rec_relink(s) &&
         rec_text_switch(s, REC_MAX) && s->cur != was);
}

static void went_wrong(RecSet *s)
{
    s->strange = 1;
    if (s->err == GE_OK)
        s->err = GE_IO;
}

int rec_text_check(RecSet *s)
{
    if (brief() && !s->text[s->cur].held && s->text[s->cur].n > 0 &&
        !s->strange && !rec_text_is_file(s, s->cur) && !file_went(s))
        went_wrong(s);
    return s->err;
}

const u8 *rec_piece_lock(const RecSet *cs, int which, u16 i, MemH *h)
{
    RecSet *s = cs->self;
    const RecPiece *p = &s->text[which].piece[i];

    if (p->h == 0 && (s->strange || !piece_read(s, which, i))) {
        if (s->strange)
            return NULL;
        if (which != s->cur || !file_went(s))
            went_wrong(s);
        return NULL;
    }
    *h = p->h;
    if (!s->text[which].held)
        piece_used(p->h);
    return (const u8 *)mem_lock(p->h) + (u16)(p->at & 3);
}

const u8 *rec_lock(const RecSet *s, RecNo no, u16 *len, MemH *h)
{
    const u8 *p;
    RecSlot t;

    for (;;) {
        rec_slot(s, no, &t);
        *len = REC_LEN(&t);
        if (!REC_IN_FILE(&t)) {
            *h = t.h;
            return (const u8 *)mem_lock(t.h) + t.off;
        }
        p = rec_piece_lock(s, REC_WHICH(&t), t.h, h);
        if (p != NULL)
            return p + t.off;
        if (s->strange) {
            *h = nothing;
            *len = 0;
            return (const u8 *)mem_lock(nothing);
        }
    }
}

/* ================= checksums ================= */

/* sum, of whole words, goes on with n words whose sum is a, b. */
static void sum_join(GusSum *sum, u32 a, u32 b, u16 n)
{
    sum->b += (u32)n * sum->a + b;
    sum->a += a;
}

void rec_piece_sum(RecPiece *p, GusSum *sum, GusSum *all, const u8 *q, u16 n)
{
    GusSum add;
    const u16 whole = n & ~3U;

    gus_sum_begin(&add);
    gus_sum_add(&add, q, whole);
    sum_join(sum, add.a, add.b, (u16)(whole >> 2));
    if (all != NULL)
        sum_join(all, add.a, add.b, (u16)(whole >> 2));
    if (p == NULL)
        return;
    gus_sum_add(sum, q + whole, (u16)(n - whole));
    gus_sum_end(sum);
    p->a = sum->a;
    p->b = sum->b;
}

/* ================= writing ================= */

struct RecOut {
    int which;                  /* text that is being made */
    GusSum all, sum;            /* of whole words: of all, of the piece */
    u32 pos;                    /* so far */
    u32 start;                  /* of the piece */
    u16 lo;                     /* place of its first record */
    u16 n, cap;                 /* records, and room for them in the list */
    u16 piece;                  /* bytes of a piece, about */
};

RecOut *rec_out_new(RecSet *s, u32 size, int crlf)
{
    RecOut *o;
    RecText *t;

    rec_out_free(s);
    if (s->path == NULL || (size <= rec_lazy && s->text[s->cur].held))
        return NULL;
    rec_text_free(s, !s->cur);
    o = (RecOut *)mem_pcalloc(sizeof *o);
    if (o == NULL)
        return NULL;
    s->out = o;
    o->which = !s->cur;
    o->cap = s->count;
    o->piece = rec_piece_for(size);
    t = &s->text[o->which];
    t->plain = 1;
    t->crlf = crlf != 0;
    t->rev = s->rev;
    while ((t->list = mem_alloc((u16)(4U * s->count + 4))) == 0)
        if (!rec_views_trim(s) && !rec_blocks_trim() && !rec_keys_trim(s)) {
            rec_out_free(s);
            return NULL;
        }
    gus_sum_begin(&o->all);
    gus_sum_begin(&o->sum);
    return o;
}

void rec_out_free(RecSet *s)
{
    if (s->out == NULL)
        return;
    rec_text_free(s, s->out->which);
    mem_pfree(s->out);
    s->out = NULL;
}

u16 rec_piece_for(u32 size)
{
    u16 n = rec_piece;

    while (n < 8192 && size / n > PIECES)
        n = (u16)(n << 1);
    return n;
}

/* Sums the whole words that are in the buffer. */
static void out_sum(RecOut *o, IoWr *w)
{
    const u32 base = w->total - w->len;
    const u16 from = (u16)(o->pos - base), to = w->len & ~3U;

    if (to <= from)
        return;
    rec_piece_sum(NULL, &o->sum, &o->all, w->buf + from, (u16)(to - from));
    o->pos = base + to;
    /* The stream needs not do it again. */
    if (w->sum_on) {
        w->sum = o->all;
        w->sum_from = to;
    }
}

void rec_out_put(RecOut *o, IoWr *w, const void *p, u16 n)
{
    const u8 *q = (const u8 *)p;
    u16 k;

    if (o == NULL) {
        io_write(w, p, n);
        return;
    }
    for (; n > 0 && w->err == GE_OK; n = (u16)(n - k), q += k) {
        if (w->len == w->cap) {
            out_sum(o, w);
            (void)io_flush(w);
        }
        k = (u16)GUS_MIN(n, (u16)(w->cap - w->len));
        io_write(w, q, k);
    }
}

u32 rec_out_len(const RecOut *o, const IoWr *w)
{
    return o != NULL ? w->total - o->start : 0;
}

int rec_out_full(const RecOut *o, const IoWr *w, u16 n)
{
    return o != NULL && rec_out_len(o, w) + n >= o->piece;
}

int rec_out_cut(RecSet *s, IoWr *w)
{
    RecOut *o = s->out;
    RecText *t = &s->text[o->which];
    RecPiece *p;
    const u32 len = rec_out_len(o, w);

    if (len == 0)
        return GE_OK;
    out_sum(o, w);
    p = rec_text_add(t);
    if (p == NULL || len > 0xFFFFU) {
        rec_out_free(s);
        return GE_NOMEM;
    }
    rec_piece_sum(p, &o->sum, NULL, w->buf + (u16)(o->pos -
                                                   (w->total - w->len)),
                  (u16)(w->total - o->pos));
    gus_sum_begin(&o->sum);
    p->at = o->start;
    p->len = (u16)len;
    p->lo = o->lo;
    p->n = (u16)(o->n - o->lo);
    if (t->n > 1)
        t->most = GUS_MAX(t->most, p->len);
    o->start = w->total;
    o->lo = o->n;
    return GE_OK;
}

void rec_out_record(RecSet *s, u16 off, RecNo no)
{
    RecOut *o = s->out;
    u16 *p;

    if (o == NULL || o->n >= o->cap)
        return;
    p = (u16 *)mem_lock(s->text[o->which].list) + 2 * o->n++;
    p[0] = off;
    p[1] = no;
    mem_unlock(s->text[o->which].list);
}

int rec_out_end(RecSet *s, IoWr *w)
{
    RecOut *o = s->out;
    RecText *t;
    int rc = o != NULL ? rec_out_cut(s, w) : GE_NOMEM;

    if (rc != GE_OK)
        return rc;
    t = &s->text[o->which];
    t->size = w->total;
    t->count = o->n;
    if (t->most > 0 && rec_blocks_need(s, t->most) != GE_OK) {
        rec_out_free(s);
        return GE_NOMEM;
    }
    t->done = 1;
    mem_pfree(o);
    s->out = NULL;
    return GE_OK;
}

/* ================= going over to the new file ================= */

/* Whether the line of a record at off of a piece says the same as the slot,
 * which is in memory. */
static int same_line(RecSet *s, int which, u16 i, u16 off, const RecSlot *t)
{
    const RecPiece *p = &s->text[which].piece[i];
    const u16 len = REC_LEN(t), lead = (u16)(rec_digits(t->id) + 1 +
                                             (len > 0));
    const u8 *q, *mine;
    char id[14];
    MemH h;
    int same;

    if (off < lead || (u32)off + len >= p->len)
        return 0;
    q = rec_piece_lock(s, which, i, &h);
    if (q == NULL)
        return 0;
    id[0] = '@';
    gus_utoa(t->id, id + 1);
    q += off;
    mine = (const u8 *)mem_lock(t->h) + t->off;
    same = memcmp(q - lead, id, (u16)(lead - (len > 0))) == 0 &&
        (len == 0 || (q[-1] == '\t' && memcmp(q, mine, len) == 0)) &&
        (q[len] == '\n' || (q[len] == '\r' && q[len + 1] == '\n'));
    mem_unlock(t->h);
    mem_unlock(h);
    return same;
}

/* Record `no` lies at off of piece i of the new text, unless it was changed
 * since then. */
static void go_over(RecSet *s, int which, u16 i, u16 off, RecNo no)
{
    RecSlot t;

    if (no >= s->top)
        return;
    rec_slot(s, no, &t);
    if (t.id == 0)
        return;
    if (!REC_IN_FILE(&t)) {
        if (!same_line(s, which, i, off, &t))
            return;
        rec_hole(&t);
    }
    t.h = i;
    t.off = off;
    t.len = (u16)(REC_LEN(&t) | REC_FILED | (which ? REC_SECOND : 0));
    rec_slot_put(s, no, &t);
}

/* Which record is in each place, if they are not in the order of their
 * numbers. Without memory for it finding a text takes longer. */
static void make_map(RecSet *s, const RecText *t)
{
    const u16 *p = (const u16 *)mem_lock(t->list) + 1;
    u16 i, *q;

    mem_free(s->map);
    s->map = 0;
    s->mapped = 1;
    for (i = 0; i < t->count && p[2 * i] == i; i++)
        ;
    if (i < t->count) {
        mem_unlock(t->list);
        s->map = mem_alloc((u16)(2 * t->count));
        p = (const u16 *)mem_lock(t->list) + 1;
        s->mapped = s->map != 0;
        q = s->map != 0 ? (u16 *)mem_lock(s->map) : NULL;
        for (i = 0; i < t->count && q != NULL; i++)
            q[i] = p[2 * i];
        if (q != NULL)
            mem_unlock(s->map);
    }
    mem_unlock(t->list);
}

int rec_text_switch(RecSet *s, u16 n)
{
    const int which = !s->cur;
    RecText *t = &s->text[which];
    const RecPiece *p;
    const u16 *list;
    u16 at[2];

    if (!t->done || s->switching > 1)
        return 0;
    if (!s->switching) {
        if (!rec_text_is_file(s, which)) {
            rec_text_free(s, which);    /* it did not get the name */
            return 0;
        }
        t->next = 0;
        t->place = 0;
    }
    s->switching = 2;                   /* reading must not begin it again */
    for (; n > 0 && t->place < t->count && s->err == GE_OK; n--) {
        for (p = &t->piece[t->next]; t->place >= p->lo + p->n; p++)
            t->next++;
        list = (const u16 *)mem_lock(t->list) + 2 * t->place;
        at[0] = list[0];
        at[1] = list[1];
        mem_unlock(t->list);
        go_over(s, which, t->next, at[0], at[1]);
        t->place++;
    }
    s->switching = 1;
    if (s->err != GE_OK || t->place < t->count)
        return s->err == GE_OK;
    make_map(s, t);
    mem_free(t->list);
    t->list = 0;
    t->done = 0;
    s->switching = 0;
    rec_text_free(s, s->cur);
    s->cur = (u8)which;
    rec_chunks_trim(s);
    rec_views_moved(s);
    return 1;
}

void rec_text_settle(RecSet *s)
{
    while (s->text[!s->cur].done && s->err == GE_OK)
        if (!rec_text_switch(s, REC_MAX))
            break;
}

const char *rec_text_path(const RecSet *not_this, const char *after)
{
    const RecSet *s = sets;

    if (after != NULL) {
        while (s != NULL && s->path != after)
            s = s->next_set;
        s = s != NULL ? s->next_set : NULL;
    }
    while (s != NULL && (s == not_this || s->path == NULL))
        s = s->next_set;
    return s != NULL ? s->path : NULL;
}
