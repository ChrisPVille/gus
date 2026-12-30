/* recview.c -- sorted and filtered views.
 *
 * A view has the numbers of all records in its order (`all`), and with a
 * filter those of the rows that pass (`hits`), in the same order. Both are
 * kept up when a record changes: its row is looked for, taken out and put in
 * where a binary search says.
 *
 * In the order of the file a new view has the records of the set at once; if
 * the set is still being scanned they come as they are found. For another
 * order it waits for the end of the scan.
 *
 * Sorting is a quicksort by words of the sort key: a range of records gets
 * its next word loaded for all, is divided in three by it, and the middle
 * part, where the words are the same, goes on with the word after. The first
 * words are read once, before that, if there is memory for them. If the
 * records are sorted by all but the first field already, as the list of an
 * address book is by name when it is to be sorted by company, their rows there
 * take the place of all words after those of the first field.
 *
 * A filter that looks for a text does not go from record to record. It looks
 * through the chunks and then through the pieces of the file, where the lines
 * follow each other, and marks the records that have the text somewhere
 * (Sift). If there is more to test, that is done while the piece is there. So a
 * piece is read once, whatever the order of the rows.
 *
 * The order a view had before another one is kept in a view without a window,
 * up to date like the others: going back to it takes no sort. The order of the
 * file, which saving needs, is always among them. */
#include "rec_int.h"
#include "gusos.h"
#include <string.h>

#define SPARE 64U               /* free entries after growing */
#define STACK 40                /* the smallest part first: 2 log2(n) + 3 */
#define SMALL 8U                /* shorter ranges are sorted by insertion */
#define PREFIX 32               /* bytes of a prefix that count */
#define READ 8U                 /* records read at once before sorting, */
#define LOAD 32U                /* loaded, */
#define DIVIDE 128U             /* divided, */
#define KEYS 4U                 /* made at once, */
#define NEAR 3                  /* columns up to this one are found at once: a
                                 * text in one is looked for in the order of
                                 * the rows, the first of which come soon, if
                                 * that is the order of the file, too */
#define EARLY 24U               /* else so many rows are looked at like that:
                                 * a screen of them */
#define KEYBITS 256U            /* looked at, */
#define LOOK 8U                 /* tested by a filter, */
#define SCAN 8U                 /* found in the file */
#define FAR 32U                 /* or when someone waits for it */
#define AHEAD 5                 /* words read before sorting */
#define KEEP 2                  /* orders kept, */
#define PATIENCE 100            /* and changes until one not used goes */

typedef struct List {
    MemH h;
    u16 n, cap;
} List;

typedef struct Range {
    u16 lo, hi;                 /* hi: after the last */
    u16 word;                   /* of the key */
    u8 loaded;                  /* the words are in `key` */
} Range;

typedef struct Job {            /* a sort */
    RecSort sort;
    RecSort first;              /* what the words are made of: sort, or its
                                 * first field if there is a rank */
    MemH no, key;               /* u16 and u32 for each record */
    u16 cap;                    /* entries of no */
    MemH rank;                  /* u16 by record number, or 0 */
    u16 n;
    u16 at;                     /* next one to be loaded, 0: at the start */
    MemH ahead[AHEAD];          /* u32 by record number; all or none */
    u8 stage;                   /* of getting ready, to AHEAD + 1 */
    u16 read;                   /* those before it are read */
    u16 a, b, i;                /* of a range being divided */
    u32 pivot;
    u8 dividing;
    u8 depth;
    u8 again;                   /* records changed: start again */
    Range stack[STACK];
} Job;

typedef struct Sift {
    MemH bits;                  /* by record number: it has the text */
    u16 size;                   /* bytes of them */
    u8 on;
    u8 test;                    /* the test whose text it is */
    u8 exact;                   /* that is all there is to test */
    u8 over;                    /* all was looked through */
    u8 early;                   /* rows to look at before it begins */
    u8 keys;                    /* bits are of tests of keys, not of a text */
    MemH seen;                  /* a text: like bits, for the records that
                                 * were looked at */
    MemH h;                     /* the chunk being looked through, 0: all
                                 * were */
    u16 piece, at;              /* then the place in the text of the file, */
    u16 place;                  /* and that of the next record */
    RecNo no;                   /* keys: records before this one are known */
} Sift;

struct RecView {
    RecView *next;
    RecSet *set;
    RecViewFn fn;
    void *ctx;
    RecSort sort;
    RecSort want;               /* the order to come, if it waits */
    RecFilter filter;           /* n = 0: none */
    RecNeedle needle[REC_TESTS];        /* of its tests */
    List all, hits;
    Job *job;                   /* sorting, or NULL */
    u8 valid;                   /* `all` is complete, but for the scan */
    u8 old;                     /* the fields changed: it may be in no order */
    u8 grow;                    /* the scan adds to `all` */
    u8 wait;                    /* `want` is begun after the scan */
    u8 busy;                    /* the filter is at work: */
    u8 narrow;                  /* it looks at hits, not at all, */
    u16 at, end;                /* from here to there */
    u8 keyed;                   /* some tests look at keys; 2: all */
    Sift sift;
    u8 kept;                    /* no window: an order that was used */
    u8 age;                     /* changes since then */
};

/* ================= lists of numbers ================= */

static int list_room(List *l, u16 n)
{
    MemH h;
    int rc;

    if (n <= l->cap)
        return GE_OK;
    n = (u16)(n + SPARE);
    if (l->h == 0) {
        h = mem_alloc((u16)(2 * n));
        if (h == 0)
            return GE_NOMEM;
        l->h = h;
    } else {
        rc = mem_resize(l->h, (u16)(2 * n));
        if (rc != GE_OK)
            return rc;
    }
    l->cap = n;
    return GE_OK;
}

/* Frees what can be made again, when there is no memory. */
static int give_up(RecSet *s)
{
    return rec_blocks_trim() || rec_views_trim(s) || rec_keys_trim(s);
}

#define CHANGE_ROOM 16000U      /* a draft, its operation, how to undo it */

void rec_make_room(const RecSet *s)
{
    while (mem_avail() < CHANGE_ROOM && (rec_ix_trim(s->self) ||
                                         give_up(s->self)))
        ;
}

/* list_room() for a list that somebody waits for. */
static int list_need(RecSet *s, List *l, u16 n)
{
    int rc;

    do
        rc = list_room(l, n);
    while (rc != GE_OK && give_up(s));
    return rc;
}

static RecNo list_at(const List *l, u16 i)
{
    RecNo no = ((const u16 *)mem_lock(l->h))[i];

    mem_unlock(l->h);
    return no;
}

static u16 list_find(const List *l, RecNo no)
{
    const u16 *p;
    u16 k;

    if (l->n == 0)
        return REC_NONE;
    p = (const u16 *)mem_lock(l->h);
    for (k = l->n; k >= 8; k -= 8, p += 8)
        if (p[0] == no || p[1] == no || p[2] == no || p[3] == no ||
            p[4] == no || p[5] == no || p[6] == no || p[7] == no)
            break;
    for (; k > 0 && *p != no; k--)
        p++;
    mem_unlock(l->h);
    return k > 0 ? (u16)(l->n - k) : REC_NONE;
}

static void list_insert(List *l, u16 i, RecNo no)
{
    u16 *p = (u16 *)mem_lock(l->h) + i;

    memmove(p + 1, p, (u16)(2 * (l->n - i)));
    *p = no;
    l->n++;
    mem_unlock(l->h);
}

static void list_remove(List *l, u16 i)
{
    u16 *p = (u16 *)mem_lock(l->h) + i;

    l->n--;
    memmove(p, p + 1, (u16)(2 * (l->n - i)));
    mem_unlock(l->h);
}

/* Where a record belongs. */
static u16 list_place(const RecView *v, const List *l, RecNo no)
{
    u16 lo = 0, hi = l->n, mid;

    while (lo < hi) {
        mid = (u16)(lo + (hi - lo) / 2);
        if (rec_cmp(v->set, &v->sort, list_at(l, mid), no) < 0)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    return lo;
}

/* The numbers of all records, going up. */
static void list_fill(const RecSet *s, MemH h)
{
    u16 *p = (u16 *)mem_lock(h);
    const RecSlot *t;
    RecNo no = 0;
    MemH page;

    if (s->count == s->top) {
        for (; no < s->top; no++)
            *p++ = no;
    } else {
        while (no < s->top) {
            page = s->page[no >> REC_PAGE_BITS];
            t = (const RecSlot *)mem_lock(page);
            do {
                if (t->id != 0)
                    *p++ = no;
                t++;
            } while (++no < s->top && (no & (REC_PAGE - 1)) != 0);
            mem_unlock(page);
        }
    }
    mem_unlock(h);
}

/* ================= sorting ================= */

int rec_same_sort(const RecSort *a, const RecSort *b)
{
    int i;

    if (a->n != b->n || a->desc != b->desc)
        return 0;
    for (i = 0; i < a->n; i++)
        if (a->field[i] != b->field[i])
            return 0;
    return 1;
}

/* A view other than `but` that is in this order now. */
static RecView *sorted_so(const RecSet *s, const RecSort *o,
                          const RecView *but)
{
    RecView *v;

    for (v = s->views; v != NULL; v = v->next)
        if (v != but && v->valid && !v->old && !v->grow &&
            rec_same_sort(&v->sort, o))
            return v;
    return NULL;
}

static void job_free(Job *j)
{
    int i;

    if (j == NULL)
        return;
    for (i = 0; i < AHEAD; i++)
        mem_free(j->ahead[i]);
    mem_free(j->no);
    mem_free(j->key);
    mem_free(j->rank);
    mem_pfree(j);
}

/* If the records are sorted by all fields but the first: their rows. */
static void rank_rows(Job *j, const RecSet *s)
{
    RecSort rest;
    const RecView *v;
    const u16 *p;
    u16 *rank, i;

    memset(&rest, 0, sizeof rest);
    rest.n = (u8)(j->sort.n - 1);
    rest.field[0] = j->sort.field[1];
    rest.field[1] = j->sort.field[2];
    rest.desc = (u8)(j->sort.desc >> 1);
    if (j->sort.n < 2 || (v = sorted_so(s, &rest, NULL)) == NULL)
        return;
    j->rank = mem_alloc((u16)(2 * s->top));
    if (j->rank == 0)
        return;
    p = (const u16 *)mem_lock(v->all.h);
    rank = (u16 *)mem_lock(j->rank);
    for (i = 1; i <= v->all.n; i++)     /* 0 would be no rank */
        rank[*p++] = i;
    mem_unlock(j->rank);
    mem_unlock(v->all.h);
    j->first.n = 1;
    j->first.desc &= 1;
}

/* Sets a sort of all records up, in new blocks. */
static int job_new(Job **out, const RecSet *s, const RecSort *sort)
{
    Job *j = (Job *)mem_pcalloc(sizeof *j);
    u16 n = s->count;

    *out = NULL;
    if (j == NULL)
        return GE_NOMEM;
    j->sort = j->first = *sort;
    j->n = n;
    j->cap = (u16)(n + SPARE);
    j->no = mem_alloc((u16)(2 * j->cap));
    j->key = mem_alloc((u16)(4 * n + 4));
    if (j->no == 0 || j->key == 0) {
        job_free(j);
        return GE_NOMEM;
    }
    list_fill(s, j->no);
    j->read = n;
    j->stage = (u8)(n > SMALL ? 0 : AHEAD + 1);
    j->stack[0].hi = n;
    j->depth = 1;
    *out = j;
    return GE_OK;
}

/* The rest of that, a step at a time: the rows in another order, then the
 * blocks for the words. Returns how much work it was. */
static u16 job_prepare(Job *j, const RecSet *s)
{
    int i = j->stage++ - 1;

    if (i < 0) {
        rank_rows(j, s);
        return j->rank != 0 ? (u16)(s->top / 3) : 1;
    }
    j->ahead[i] = mem_alloc((u16)(4 * s->top));
    if (j->ahead[i] == 0) {
        /* It works without, but longer. */
        while (i > 0) {
            mem_free(j->ahead[--i]);
            j->ahead[i] = 0;
        }
        j->stage = AHEAD + 1;
    } else if (i == AHEAD - 1) {
        j->read = 0;
    }
    return 10;
}

/* The same; frees orders that are kept if there is no memory. */
static int job_make(Job **out, RecSet *s, const RecSort *sort)
{
    int rc = job_new(out, s, sort);

    while (rc == GE_NOMEM && give_up(s))
        rc = job_new(out, s, sort);
    return rc;
}

/* Words of the key of a record. */
static void key_words(const RecSet *s, const Job *j, RecNo no, u16 w, u32 *out,
                      u16 count)
{
    u32 last = 0;

    if (j->rank != 0) {
        last = ((const u16 *)mem_lock(j->rank))[no];
        mem_unlock(j->rank);
    }
    rec_key_words(s, &j->first, no, w, out, count, last);
}

static void push(Job *j, u16 lo, u16 hi, u16 word, int loaded)
{
    Range *r = &j->stack[j->depth];

    if (hi - lo < 2)
        return;
    r->lo = lo;
    r->hi = hi;
    r->word = word;
    r->loaded = (u8)loaded;
    j->depth++;
}

/* Divides a range by the words that are loaded: lo .. a smaller than the one
 * in the middle, a .. b the same, b .. hi larger. Does a part of it; returns 1
 * when the range is divided. */
static REC_APART int divide(Job *j, u16 *no, u32 *key, u16 lo, u16 hi)
{
    u32 x, y, z, k, *ka, *kb, *ki;
    u16 *na, *nb, *ni, t, left = DIVIDE;

    if (!j->dividing) {
        /* the median of three */
        x = key[lo];
        y = key[lo + (hi - lo) / 2];
        z = key[hi - 1];
        if (x > y) {
            k = x;
            x = y;
            y = k;
        }
        if (y > z)
            y = x > z ? x : z;
        j->dividing = 1;
        j->pivot = y;
        j->a = j->i = lo;
        j->b = hi;
    }
    y = j->pivot;
    ka = key + j->a;
    na = no + j->a;
    kb = key + j->b;
    nb = no + j->b;
    ki = key + j->i;
    ni = no + j->i;
    for (; ki != kb && left != 0; left--) {
        k = *ki;
        if (k < y) {
            *ki++ = *ka;
            *ka++ = k;
            t = *ni;
            *ni++ = *na;
            *na++ = t;
        } else if (k == y) {
            ki++;
            ni++;
        } else {
            *ki = *--kb;
            *kb = k;
            t = *ni;
            *ni = *--nb;
            *nb = t;
        }
    }
    j->a = (u16)(ka - key);
    j->b = (u16)(kb - key);
    j->i = (u16)(ki - key);
    if (ki == kb)
        j->dividing = 0;
    return !j->dividing;
}

/* Whether record a comes after b; their words before w are the same. */
static int comes_after(const RecSet *s, const Job *j, RecNo a, RecNo b, u16 w)
{
    const u32 *p;
    u32 x, y;

    for (; ; w++) {
        if (w < AHEAD && j->ahead[w] != 0) {
            p = (const u32 *)mem_lock(j->ahead[w]);
            x = p[a];
            y = p[b];
            mem_unlock(j->ahead[w]);
        } else {
            key_words(s, j, a, w, &x, 1);
            key_words(s, j, b, w, &y, 1);
        }
        if (x != y)
            return x > y;
    }
}

/* Sorts a short range by insertion. Its words are loaded; those after are
 * looked at only where these are the same. Returns how much work it was. */
static REC_APART u16 sort_small(const RecSet *s, const Job *j, const Range *r,
                                u16 *no, u32 *key)
{
    u16 i, k, x, looks = 1;
    u32 y;

    for (i = (u16)(r->lo + 1); i < r->hi; i++) {
        x = no[i];
        y = key[i];
        for (k = i; k > r->lo && key[k - 1] >= y; k--) {
            if (key[k - 1] == y) {
                looks = (u16)(looks + 6);
                if (!comes_after(s, j, no[k - 1], x, (u16)(r->word + 1)))
                    break;
            }
            no[k] = no[k - 1];
            key[k] = key[k - 1];
        }
        no[k] = x;
        key[k] = y;
    }
    return looks;
}

/* Reads the first words of the next records. */
static REC_APART void read_ahead(const RecSet *s, Job *j)
{
    static u32 word[READ][AHEAD];
    RecNo no[READ];
    u16 n = (u16)GUS_MIN(READ, (u16)(j->n - j->read)), k;
    u32 *p;
    int i;

    memcpy(no, (const u16 *)mem_lock(j->no) + j->read, 2 * n);
    mem_unlock(j->no);
    j->read = (u16)(j->read + n);
    for (k = 0; k < n; k++)
        key_words(s, j, no[k], 0, word[k], AHEAD);
    for (i = 0; i < AHEAD; i++) {
        p = (u32 *)mem_lock(j->ahead[i]);
        for (k = 0; k < n; k++)
            p[no[k]] = word[k][i];
        mem_unlock(j->ahead[i]);
    }
}

/* Loads word `word` of the n records from i on. */
static REC_APART void load_words(const RecSet *s, const Job *j, u16 word,
                                 u16 i, u16 n)
{
    const u16 *no = (const u16 *)mem_lock(j->no) + i;
    u32 *key = (u32 *)mem_lock(j->key) + i;
    const u32 *from;

    if (word < AHEAD && j->ahead[0] != 0) {
        from = (const u32 *)mem_lock(j->ahead[word]);
        for (; n > 0; n--)
            *key++ = from[*no++];
        mem_unlock(j->ahead[word]);
    } else {
        for (; n > 0; n--)
            key_words(s, j, *no++, word, key++, 1);
    }
    mem_unlock(j->key);
    mem_unlock(j->no);
}

/* What is to be done with the three parts of a divided range. */
static void push_parts(Job *j, const Range *r)
{
    u16 lo[3], hi[3], i, k, most, n;

    lo[0] = r->lo;
    hi[0] = lo[1] = j->a;
    hi[1] = lo[2] = j->b;
    hi[2] = r->hi;
    /* The largest part goes to the bottom, the smallest on top. */
    for (k = 0; k < 3; k++) {
        for (i = 0, most = 0, n = 0; i < 3; i++)
            if (hi[i] >= lo[i] && (u16)(hi[i] - lo[i]) >= n) {
                n = (u16)(hi[i] - lo[i]);
                most = i;
            }
        push(j, lo[most], hi[most], (u16)(r->word + (most == 1)), most != 1);
        hi[most] = 0;
        lo[most] = 1;
    }
}

/* Work is counted in units of some 250 cycles of a 68010. */
#define U_READ 26               /* reading the first words of a record, */
#define U_WORD 12               /* or one */
#define U_SCAN 20               /* finding one in the file */
#define U_TRY 400               /* a step of the index instead */
#define U_TEST 14               /* testing one, and for 8 bytes of it 1 */
#define U_KEYROW 6              /* a row by its key, eighths */
#define U_KEYS 100              /* making some keys */
#define U_PIECE 300U            /* reading a piece of the file again */
#define U_STEP 100              /* enough for a step */

/* Does some work. Returns how much, 0 at the end. */
static REC_APART u16 job_step(const RecSet *s, Job *j)
{
    Range r;
    u16 *no;
    u32 *key;
    u16 n;

    if (j->depth == 0)
        return 0;
    if (j->stage <= AHEAD)
        return job_prepare(j, s);
    if (j->read < j->n) {
        read_ahead(s, j);
        return READ * U_READ;
    }
    r = j->stack[j->depth - 1];
    n = (u16)(r.hi - r.lo);
    if (!r.loaded) {
        n = (u16)GUS_MIN(LOAD, (u16)(n - j->at));
        load_words(s, j, r.word, (u16)(r.lo + j->at), n);
        j->at = (u16)(j->at + n);
        if (r.lo + j->at == r.hi) {
            j->stack[j->depth - 1].loaded = 1;
            j->at = 0;
        }
        return (u16)(r.word < AHEAD && j->ahead[0] != 0 ? n / 4 + 2
                                                        : n * U_WORD);
    }
    no = (u16 *)mem_lock(j->no);
    key = (u32 *)mem_lock(j->key);
    if (n <= SMALL) {
        j->depth--;
        n = (u16)(sort_small(s, j, &r, no, key) + 6);
    } else {
        n = (u16)(GUS_MIN(n, DIVIDE) / 2 + 5);
        if (divide(j, no, key, r.lo, r.hi)) {
            j->depth--;
            push_parts(j, &r);
        }
    }
    mem_unlock(j->key);
    mem_unlock(j->no);
    return n;
}

/* ================= reports, filter ================= */

static int quiet;

void rec_views_quiet(int on)
{
    quiet = on;
}

static void tell(RecView *v, int what, u16 row)
{
    if (v->fn != NULL && !quiet)
        v->fn(v->ctx, v, what, row);
}

static int passes(const RecView *v, RecNo no)
{
    int i;

    for (i = 0; i < v->filter.n; i++)
        if (!rec_match(v->set, &v->filter.test[i], &v->needle[i], no))
            return 0;
    return 1;
}

#define SIFT 1024U              /* bytes looked through in a step */
#define WORTH 200U              /* rows for which it pays */

/* From the start: nothing was looked at. */
static void sift_restart(RecView *v)
{
    Sift *f = &v->sift;

    memset(mem_lock(f->bits), 0, f->size);
    mem_unlock(f->bits);
    if (f->seen != 0) {
        memset(mem_lock(f->seen), 0, f->size);
        mem_unlock(f->seen);
    }
    f->h = v->set->chunk;
    f->piece = 1;
    f->at = f->place = 0;
    f->no = 0;
    f->over = 0;
}

/* Blocks for the marks. */
static int sift_room(Sift *f, u16 size)
{
    if (f->size < size) {
        mem_free(f->bits);
        mem_free(f->seen);
        f->seen = 0;
        f->size = (u16)(size + 8);
        f->bits = mem_alloc(f->size);
    }
    if (f->bits != 0 && !f->keys && f->seen == 0)
        f->seen = mem_alloc(f->size);
    if (f->keys) {
        mem_free(f->seen);
        f->seen = 0;
    }
    if (f->bits != 0 && (f->keys || f->seen != 0))
        return 1;
    mem_free(f->bits);
    f->bits = 0;
    f->size = 0;
    return 0;
}

/* Whether the rows are in another order than the records in the file, where
 * their text is: going from row to row reads a piece for nearly each. */
static int scattered(const RecView *v)
{
    const RecText *t = &v->set->text[v->set->cur];

    return !t->held && t->n > rec_blocks_max && !rec_same_sort(&v->sort,
                                                               &v->set->sort);
}

/* Begins to look for the records with a text, if the filter has one. */
static void sift_begin(RecView *v)
{
    Sift *f = &v->sift;
    RecSet *s = v->set;
    const int far_off = scattered(v);
    const u16 left = (u16)(v->end - v->at);
    int i;

    f->on = 0;
    f->keys = (u8)(v->keyed == 2);
    for (i = 0; i < v->filter.n && !f->keys; i++)
        if (v->filter.test[i].op == REC_HAS && v->needle[i].n > 0 &&
            (far_off || v->filter.test[i].field > NEAR))
            break;
    if (!v->busy || (i == v->filter.n && !f->keys) || s->scan != NULL ||
        left < WORTH || (left < s->count / 2 &&
                         (f->keys || !far_off ||
                          left / 3 < s->text[s->cur].n)))
        return;
    /* It has to know in which text a record is. */
    if (!f->keys && s->switching)
        rec_text_settle(s);
    if ((!f->keys && !s->mapped) || !sift_room(f, (u16)(s->top / 8 + 1)))
        return;
    sift_restart(v);
    f->test = (u8)i;
    f->exact = (u8)(f->keys || (v->filter.n == 1 &&
                                v->filter.test[i].field == REC_ANY));
    f->early = (u8)(!f->keys && far_off ? EARLY : 0);
    f->on = 1;
}

void rec_views_moved(RecSet *s)
{
    RecView *v;

    for (v = s->views; v != NULL; v = v->next)
        if (v->busy && v->sift.on && !v->sift.keys)
            sift_restart(v);
}

#define MARK(bits, no) ((bits)[(no) >> 3] |= (u8)(1U << ((no) & 7)))
#define MARKED(bits, no) ((bits)[(no) >> 3] >> ((no) & 7) & 1)

/* The text of a needle in a record; NULL if it is not there. */
static const u8 *text_in(const u8 *p, const u8 *end, const RecNeedle *k)
{
    const u8 *q = p;

    while ((q = rec_find_text(q, end, k)) != end) {
        if (!rec_escaped(p, q))
            return q;
        q++;
    }
    return NULL;
}

/* Looks through a chunk of changed records. */
static void sift_chunk(Sift *f, const RecNeedle *k)
{
    const MemH h = f->h;
    const RecChunk *c = (const RecChunk *)mem_lock(h);
    const u8 *p = (const u8 *)(c + 1), *end = (const u8 *)c + c->used;
    u8 *bits = (u8 *)mem_lock(f->bits), *seen = (u8 *)mem_lock(f->seen);
    u16 no, n;

    while (p < end) {
        no = ((const u16 *)(const void *)p)[0];
        n = ((const u16 *)(const void *)p)[1];
        if (no != REC_NONE) {
            MARK(seen, no);
            if (text_in(p + REC_HEAD, p + REC_HEAD + n, k) != NULL)
                MARK(bits, no);
        }
        p += (REC_HEAD + n + 2) & ~1U;
    }
    f->h = c->next;
    mem_unlock(f->seen);
    mem_unlock(f->bits);
    mem_unlock(h);
}

/* The record in a place of the file. */
static RecNo in_place(const RecSet *s, u16 i)
{
    RecNo no = i;

    if (s->map != 0) {
        no = ((const u16 *)mem_lock(s->map))[i];
        mem_unlock(s->map);
    }
    return no;
}

/* The first record of the piece, from f->place on, that is still there and ends
 * after f->at. Those before it are done with. Returns its number, and its slot
 * in *t; REC_NONE: there is none. */
static REC_APART RecNo line_at(const RecSet *s, Sift *f, u16 end, u8 *seen,
                               RecSlot *t)
{
    const u16 flags = (u16)(REC_FILED | (s->cur ? REC_SECOND : 0));
    RecNo no;

    for (; f->place < end; f->place++) {
        no = in_place(s, f->place);
        if (no >= s->top)
            continue;
        rec_slot(s, no, t);
        if (t->id == 0 || t->h != f->piece ||
            (t->len & (REC_FILED | REC_SECOND)) != flags)
            continue;
        if ((u16)(t->off + REC_LEN(t)) > f->at)
            return no;
        MARK(seen, no);
    }
    return REC_NONE;
}

#define PLACES 24               /* with the text, looked at in a step */

/* Looks on in a piece of the file. Returns how many places had the text, and
 * the records that have it in found[], *n of them. */
static REC_APART u16 sift_piece(const RecSet *s, Sift *f, const RecNeedle *k,
                                const u8 *base, RecNo *found, u16 *n)
{
    const RecPiece *c = &s->text[s->cur].piece[f->piece];
    const u16 last = (u16)(c->lo + c->n);
    const u16 stop = (u16)((u16)(c->len - f->at) > SIFT ? f->at + SIFT
                                                        : c->len);
    u8 *seen = (u8 *)mem_lock(f->seen);
    const u8 *q, *end;
    u16 looked = 0, tail;
    RecNo no;
    RecSlot t;

    *n = 0;
    while (f->at < stop && looked < PLACES) {
        end = base + GUS_MIN(c->len, (u16)(stop + k->n - 1));
        q = rec_find_text(base + f->at, end, k);
        if (q == end) {
            f->at = stop;
            break;
        }
        f->at = (u16)(q - base);
        looked++;
        no = line_at(s, f, last, seen, &t);
        if (no == REC_NONE) {
            f->at = c->len;
            break;
        }
        tail = (u16)(t.off + REC_LEN(&t));
        if (t.off > f->at) {
            f->at = t.off;              /* it was in "@id" */
        } else {
            if ((q[-1] != '\\' && f->at + k->n <= tail) ||
                text_in(base + t.off, base + tail, k) != NULL)
                found[(*n)++] = no;
            MARK(seen, no);
            f->at = tail;
            f->place++;
        }
    }
    (void)line_at(s, f, last, seen, &t);
    mem_unlock(f->seen);
    return looked;
}

/* Marks those of n records that pass. Returns how much work it was. */
static REC_APART u16 sift_mark(RecView *v, const RecNo *no, u16 n)
{
    u16 i, work = 0;

    for (i = 0; i < n; i++) {
        rec_looked = 0;
        if (!v->sift.exact) {
            if (!passes(v, no[i]))
                continue;
            work = (u16)(work + rec_looked / 8 + U_TEST);
        }
        MARK((u8 *)mem_lock(v->sift.bits), no[i]);
        mem_unlock(v->sift.bits);
    }
    return work;
}

/* Looks through the next chunk or part of a piece. Returns how much work it
 * was. */
static REC_APART u16 sift_step(RecView *v)
{
    Sift *f = &v->sift;
    const RecSet *s = v->set;
    const RecText *t = &s->text[s->cur];
    const u8 *base;
    RecNo found[PLACES];
    u16 looked, n;
    MemH h;

    if (f->h != 0 && !f->exact)
        f->h = 0;                       /* these are tested one by one */
    if (f->h != 0) {
        sift_chunk(f, &v->needle[f->test]);
        return 300;
    }
    if (f->piece >= t->n) {
        f->over = 1;                    /* the rest one by one, if any */
        return 1;
    }
    base = rec_piece_lock(s, s->cur, f->piece, &h);
    if (base == NULL) {
        f->over = s->strange;
        return 1;
    }
    if (f->at == 0)
        f->place = t->piece[f->piece].lo;
    looked = sift_piece(s, f, &v->needle[f->test], base, found, &n);
    mem_unlock(h);
    n = sift_mark(v, found, n);
    if (f->at >= t->piece[f->piece].len) {
        f->piece++;
        f->at = 0;
    }
    return (u16)(180 + n + 9 * looked);
}

/* Begins the filter anew. There is room in hits. */
static void filter_begin(RecView *v)
{
    v->hits.n = 0;
    v->at = 0;
    v->end = v->all.n;
    v->narrow = 0;
    v->busy = (u8)(v->filter.n > 0 && v->valid);
    sift_begin(v);
}

#define SKIP 48U                /* rows passed over at once */

/* Takes the records that were found to pass over, among the next SKIP rows; it
 * ends at one that was not looked at. Returns how many rows it looked at. */
static REC_APART u16 take_rows(RecView *v, const List *from)
{
    const u8 *bits = (const u8 *)mem_lock(v->sift.bits);
    const u8 *seen = v->sift.seen != 0 ? (const u8 *)mem_lock(v->sift.seen)
        : NULL;
    const u16 *p = (const u16 *)mem_lock(from->h) + v->at;
    const u16 left = (u16)GUS_MIN(SKIP, (u16)(v->end - v->at)),
        was = v->hits.n;
    const RecNo known = v->sift.no;
    u16 n, no, k = 0;
    RecNo found[SKIP];

    for (n = left; n > 0; n--) {
        no = *p++;
        if (seen != NULL ? !MARKED(seen, no) : no >= known)
            break;
        if (MARKED(bits, no))
            found[k++] = no;
    }
    mem_unlock(from->h);
    if (seen != NULL)
        mem_unlock(v->sift.seen);
    mem_unlock(v->sift.bits);
    n = (u16)(left - n);
    v->at = (u16)(v->at + n);
    if (k > 0) {
        memcpy((u16 *)mem_lock(v->hits.h) + was, found, 2 * k);
        mem_unlock(v->hits.h);
        v->hits.n = (u16)(was + k);
    }
    if (v->at == v->end)
        v->busy = 0;
    if (k > 0 || !v->busy)
        tell(v, REC_CH_FROM, was);
    return n;
}

/* If keys that a test of record `no` needs are not ready yet: makes some.
 * Returns how much work it was, 0 if there is none. */
static u16 keys_step(const RecView *v, RecNo no)
{
    int i;
    RecKeys *k;

    for (i = 0; i < v->filter.n; i++) {
        k = v->needle[i].keys;
        if (k != NULL && !rec_keys_ready(k) && no >= rec_keys_known(k)) {
            (void)rec_keys_slice(k, KEYS);
            return U_KEYS;
        }
    }
    return 0;
}

/* Bits of the records that a test of keys lets pass, from number no on, n of
 * them; and: those that had one before. */
static REC_APART void key_bits(const RecTest *t, const RecKeys *k, RecNo no,
                               u16 n, u8 *bits, int and)
{
    const int wide = (t->op & ~REC_NOT) == REC_KEY16;
    const int out = (t->op & REC_NOT) != 0;
    const u16 lo = (u16)GUS_MAX(t->lo, 0),
        span = t->hi < (i32)lo ? 0 : (u16)(GUS_MIN(t->hi, 0xFFFEL) - lo + 1);
    const u8 step = rec_keys_size(k);
    const u8 *p;
    u16 some, v;
    u8 b = 0, m = 1;            /* a byte may need two pieces of keys */
    MemH h;

    bits += no >> 3;            /* no is a multiple of 8 */
    while (n > 0) {
        p = (const u8 *)rec_keys_lock(k, no, &some, &h);
        if (p == NULL)
            break;
        p += t->field;
        some = (u16)GUS_MIN(some, n);
        n = (u16)(n - some);
        no = (RecNo)(no + some);
        for (; some > 0; some--, p += step) {
            v = wide ? *(const u16 *)(const void *)p : *p;
            if (((u16)(v - lo) < span) != out)
                b |= m;
            m = (u8)(m << 1);
            if (m == 0) {
                *bits = (u8)(and ? *bits & b : b);
                bits++;
                b = 0;
                m = 1;
            }
        }
        mem_unlock(h);
    }
    if (m != 1)
        *bits = (u8)(and ? *bits & b : b);
}

/* Goes on with that; the keys of the next records are there. Returns how much
 * work it was. */
static u16 key_sift(RecView *v)
{
    Sift *f = &v->sift;
    u16 n = (u16)GUS_MIN(KEYBITS, (u16)(v->set->top - f->no));
    u8 *bits;
    int i;

    for (i = 0; i < v->filter.n; i++)
        n = (u16)GUS_MIN(n, (u16)(rec_keys_known(v->needle[i].keys) - f->no));
    if (f->no + n < v->set->top)
        n &= ~7U;
    bits = (u8 *)mem_lock(f->bits);
    for (i = 0; i < v->filter.n; i++)
        key_bits(&v->filter.test[i], v->needle[i].keys, f->no, n, bits,
                 i > 0);
    mem_unlock(f->bits);
    f->no = (RecNo)(f->no + n);
    if (f->no >= v->set->top)
        f->no = REC_NONE;
    return (u16)(n / 4 * v->filter.n + 10);
}

/* Takes those of n records that pass a test of keys. Returns how many. */
static REC_APART u16 key_rows(const RecTest *t, const RecKeys *k, u16 *no,
                              u16 n)
{
    const int wide = (t->op & ~REC_NOT) == REC_KEY16;
    const int in = (t->op & REC_NOT) == 0;
    const u16 lo = (u16)GUS_MAX(t->lo, 0),
        hi = (u16)GUS_MAX(GUS_MIN(t->hi, 0xFFFFL), 0);
    const u16 *key;
    u16 i, v, some, found = 0;
    MemH h;

    if (t->hi < 0)
        return in ? 0 : n;
    for (i = 0; i < n; i++) {
        key = (const u16 *)rec_keys_lock(k, no[i], &some, &h);
        if (key == NULL)
            continue;
        v = wide ? key[t->field / 2] : ((const u8 *)key)[t->field];
        mem_unlock(h);
        if ((v >= lo && v <= hi) == in)
            no[found++] = no[i];
    }
    return found;
}

/* The next rows if all tests look at keys, as far as these are known; that of
 * the first row is. Returns how much work it was. */
static REC_APART u16 key_step(RecView *v, const List *from)
{
    const u16 was = v->hits.n;
    RecNo no[SKIP], known;
    u16 k, n = (u16)GUS_MIN(SKIP, (u16)(v->end - v->at));
    int i;

    memcpy(no, (const u16 *)mem_lock(from->h) + v->at, 2 * n);
    mem_unlock(from->h);
    for (i = 0; i < v->filter.n; i++) {
        known = rec_keys_known(v->needle[i].keys);
        for (k = 0; k < n && no[k] < known; k++)
            ;
        n = k;
    }
    k = n;
    for (i = 0; i < v->filter.n && k > 0; i++)
        k = key_rows(&v->filter.test[i], v->needle[i].keys, no, k);
    if (k > 0) {
        memcpy((u16 *)mem_lock(v->hits.h) + was, no, 2 * k);
        mem_unlock(v->hits.h);
        v->hits.n = (u16)(was + k);
    }
    v->at = (u16)(v->at + n);
    if (v->at == v->end)
        v->busy = 0;
    if (k > 0 || !v->busy)
        tell(v, REC_CH_FROM, was);
    return (u16)(U_KEYROW * n / 8 + 10);
}

/* Whether to test this row by itself, and not to look through the file until
 * it is known. */
static int by_itself(const RecView *v, RecNo no)
{
    RecSlot t;

    if (!v->sift.on || v->sift.over || v->at < v->sift.early)
        return 1;
    rec_slot(v->set, no, &t);
    return !v->sift.exact && !REC_IN_FILE(&t);
}

/* Looks at the next records. Returns how much work it was. */
static REC_APART u16 filter_step(RecView *v)
{
    const List *from = v->narrow ? &v->hits : &v->all;
    u16 k, n = 0, found = 0, was = v->hits.n, work = 0;
    RecNo no[LOOK];

    if (v->keyed == 2 && v->sift.on) {
        if (list_at(from, v->at) < v->sift.no)
            return (u16)(take_rows(v, from) / 3 + 6);
        n = keys_step(v, (RecNo)GUS_MIN(v->sift.no + 7U, v->set->top - 1U));
        return n > 0 ? n : key_sift(v);
    }
    if (v->keyed) {
        n = keys_step(v, list_at(from, v->at));
        if (n > 0)
            return n;
        if (v->keyed == 2)
            return key_step(v, from);
    }
    if (v->sift.on && v->at >= v->sift.early && take_rows(v, from) > 0)
        return SKIP;
    if (!by_itself(v, list_at(from, v->at)))
        return sift_step(v);
    k = (u16)GUS_MIN(v->sift.on ? 1U : LOOK, (u16)(v->end - v->at));
    memcpy(no, (const u16 *)mem_lock(from->h) + v->at, 2 * k);
    mem_unlock(from->h);
    while (n < k && work < U_STEP && rec_pieces_read < 1) {
        rec_looked = 0;
        if (passes(v, no[n]))
            no[found++] = no[n];
        n++;
        work = (u16)(work + rec_looked / 8 + U_TEST);
    }
    v->at = (u16)(v->at + n);
    if (found > 0) {
        memcpy((u16 *)mem_lock(v->hits.h) + was, no, 2 * found);
        mem_unlock(v->hits.h);
        v->hits.n = (u16)(was + found);
    }
    if (v->at == v->end)
        v->busy = 0;
    if (found > 0 || !v->busy)
        tell(v, REC_CH_FROM, was);
    return work;
}

/* ================= following changes ================= */

static int reserve(RecSet *s, u16 more)
{
    RecView *v;
    u16 n = (u16)(s->count + more);
    int rc = GE_OK;

    for (v = s->views; v != NULL && rc == GE_OK; v = v->next) {
        rc = list_room(&v->all, n);
        if (rc == GE_OK && v->hits.h != 0)
            rc = list_room(&v->hits, n);
    }
    return rc;
}

static int make_room(RecSet *s, u16 more)
{
    int rc = reserve(s, more);

    while (rc == GE_NOMEM && give_up(s))
        rc = reserve(s, more);
    return rc;
}

int rec_views_reserve(RecSet *s)
{
    return make_room(s, 1);
}

/* The order kept that was not used for the longest time. */
static RecView *oldest_kept(const RecSet *s, int *count)
{
    RecView *v, *last = NULL;

    *count = 0;
    for (v = s->views; v != NULL; v = v->next)
        if (v->kept) {
            last = v;                   /* new ones are put in front */
            ++*count;
        }
    return last;
}

int rec_views_trim(RecSet *s)
{
    int n;
    RecView *v = oldest_kept(s, &n);

    rec_view_free(v);
    return v != NULL;
}

/* Before a change: an order that nobody went back to for long is not worth
 * the work of keeping it. */
static void grow_old(RecSet *s)
{
    RecView *v, *next;

    for (v = s->views; v != NULL; v = next) {
        next = v->next;
        if (v->kept && ++v->age > PATIENCE)
            rec_view_free(v);
    }
}

/* A sort at work starts again, a filter too. Returns 0 if the view has no
 * rows to be kept up. */
static int follow(RecView *v)
{
    if (v->job != NULL)
        v->job->again = 1;
    if (v->busy) {
        filter_begin(v);
        tell(v, REC_CH_ALL, 0);
    }
    return v->valid;
}

void rec_views_added(RecSet *s, RecNo no)
{
    RecView *v;
    u16 i;

    grow_old(s);
    for (v = s->views; v != NULL; v = v->next) {
        if (!follow(v))
            continue;
        i = list_place(v, &v->all, no);
        list_insert(&v->all, i, no);
        if (v->busy) {
            v->end++;
            continue;
        }
        if (v->filter.n > 0) {
            if (!passes(v, no))
                continue;
            i = list_place(v, &v->hits, no);
            list_insert(&v->hits, i, no);
        }
        tell(v, REC_CH_FROM, i);
    }
}

#define MANY 32                 /* more are not put into place one by one */

int rec_views_bulk(RecSet *s, u16 n, int *sort)
{
    RecView *v;

    *sort = n >= MANY;
    if (*sort)
        while (rec_views_trim(s))
            ;
    for (v = s->views; v != NULL && *sort; v = v->next)
        if (v->job == NULL && job_new(&v->job, s, &v->sort) != GE_OK)
            *sort = 0;
    return make_room(s, n);
}

void rec_views_append(RecSet *s, RecNo no)
{
    RecView *v;

    for (v = s->views; v != NULL; v = v->next)
        if (v->valid)
            list_insert(&v->all, v->all.n, no);
}

void rec_views_resort(RecSet *s)
{
    RecView *v;

    for (v = s->views; v != NULL; v = v->next) {
        v->old = 1;
        if (v->job != NULL)
            v->job->again = 1;
        if (v->valid && v->filter.n > 0)
            filter_begin(v);
        tell(v, REC_CH_ALL, 0);
    }
}

void rec_views_dropped(RecSet *s, RecNo no)
{
    RecView *v;
    u16 i;

    for (v = s->views; v != NULL; v = v->next) {
        if (!follow(v))
            continue;
        i = list_find(&v->all, no);
        if (i != REC_NONE)
            list_remove(&v->all, i);
        if (v->busy) {
            v->end--;
            continue;
        }
        if (v->filter.n > 0) {
            i = list_find(&v->hits, no);
            if (i != REC_NONE)
                list_remove(&v->hits, i);
        }
        if (i != REC_NONE)
            tell(v, REC_CH_FROM, i);
    }
}

static int sorts_by(const RecSort *o, int f)
{
    int i;

    for (i = 0; i < o->n; i++)
        if ((int)o->field[i] == f)
            return 1;
    return 0;
}

/* Puts a changed record into its new place. */
static u16 list_move(const RecView *v, List *l, RecNo no)
{
    u16 i;

    list_remove(l, list_find(l, no));
    i = list_place(v, l, no);
    list_insert(l, i, no);
    return i;
}

void rec_views_changed(RecSet *s, RecNo no, int f)
{
    RecView *v;
    List *l;
    u16 was, is;
    int moves;

    if (sorts_by(&s->sort, f))
        grow_old(s);
    for (v = s->views; v != NULL; v = v->next) {
        if (v->job != NULL && sorts_by(&v->job->sort, f))
            v->job->again = 1;
        if (!v->valid)
            continue;
        moves = sorts_by(&v->sort, f);
        l = v->filter.n > 0 ? &v->hits : &v->all;
        was = v->busy ? REC_NONE : list_find(l, no);
        is = was;
        if (moves) {
            is = list_move(v, &v->all, no);
            if (l == &v->hits && was != REC_NONE)
                is = list_move(v, l, no);
        }
        if (v->busy) {
            filter_begin(v);
            tell(v, REC_CH_ALL, 0);
            continue;
        }
        if (l == &v->hits) {
            if (was == REC_NONE && passes(v, no)) {
                is = list_place(v, l, no);
                list_insert(l, is, no);
            } else if (was == REC_NONE) {
                continue;
            } else if (!passes(v, no)) {
                list_remove(l, is);
                is = REC_NONE;
            }
        }
        if (was == is)
            tell(v, REC_CH_ROW, is);
        else
            tell(v, REC_CH_FROM, GUS_MIN(was, is));
    }
}

void rec_views_reset(RecSet *s)
{
    RecView *v;

    while (rec_views_trim(s))
        ;
    for (v = s->views; v != NULL; v = v->next) {
        v->old = 1;
        if (v->job != NULL)
            v->job->again = 1;
        else
            /* Without memory the rows stay as they are. */
            (void)job_new(&v->job, s, &v->sort);
        if (v->valid && v->filter.n > 0)
            filter_begin(v);
        tell(v, REC_CH_ALL, 0);
    }
}

void rec_views_tell(RecSet *s)
{
    RecView *v;

    for (v = s->views; v != NULL; v = v->next)
        tell(v, REC_CH_ALL, 0);
}

/* ================= views ================= */

const RecView *rec_view_filed(const RecSet *s)
{
    return sorted_so(s, &s->sort, NULL);
}

RecNo rec_view_all(const RecView *v, u16 i)
{
    return list_at(&v->all, i);
}

int rec_view_new(RecView **out, RecSet *s, const RecSort *sort)
{
    RecView *v = (RecView *)mem_pcalloc(sizeof *v);
    int rc;

    *out = NULL;
    if (v == NULL)
        return GE_NOMEM;
    v->set = s;
    rc = list_need(s, &v->all,
                   (u16)((s->scan != NULL ? s->guess : s->count) + 1));
    if (rc == GE_OK)
        rc = rec_view_sort(v, sort);
    if (rc != GE_OK) {
        mem_free(v->all.h);
        mem_pfree(v);
        return rc;
    }
    v->next = s->views;
    s->views = v;
    *out = v;
    return GE_OK;
}

void rec_view_free(RecView *v)
{
    RecView **p;

    if (v == NULL)
        return;
    for (p = &v->set->views; *p != NULL && *p != v; p = &(*p)->next)
        ;
    if (*p != NULL)
        *p = v->next;
    job_free(v->job);
    mem_free(v->all.h);
    mem_free(v->hits.h);
    mem_free(v->sift.bits);
    mem_free(v->sift.seen);
    mem_pfree(v);
}

void rec_view_keep(RecView *v)
{
    if (v->valid && !v->old && !v->grow && v->job == NULL) {
        v->kept = 1;
        v->age = 0;
    } else {
        rec_view_free(v);
    }
}

const RecView *rec_order_next(const RecSet *s, const RecView *v)
{
    for (v = v != NULL ? v->next : s->views; v != NULL; v = v->next)
        if (v->valid && !v->old && !v->grow && v->job == NULL)
            break;
    return v;
}

MemH rec_view_list(const RecView *v)
{
    return v->all.h;
}

int rec_views_busy(const RecSet *s)
{
    const RecView *v;

    for (v = s->views; v != NULL; v = v->next)
        if (v->job != NULL || v->busy || v->wait)
            return 1;
    return 0;
}

void rec_view_notify(RecView *v, RecViewFn fn, void *ctx)
{
    v->fn = fn;
    v->ctx = ctx;
}

RecSet *rec_view_set(const RecView *v)
{
    return v->set;
}

const RecSort *rec_view_order(const RecView *v)
{
    return v->job != NULL ? &v->job->sort : v->wait ? &v->want : &v->sort;
}

const RecFilter *rec_view_filtered(const RecView *v)
{
    return &v->filter;
}

/* `all` has a new order. */
static void ordered(RecView *v)
{
    v->valid = 1;
    v->old = 0;
    filter_begin(v);
    tell(v, REC_CH_ALL, 0);
}

/* Goes on with the order of the file as far as it is known. */
static void grow(RecView *v)
{
    v->sort = v->set->sort;
    v->wait = 0;
    if (v->grow)
        return;
    list_fill(v->set, v->all.h);
    v->all.n = v->set->count;
    v->grow = 1;
    ordered(v);
}

/* Gives a view another list, in the order o. The one it had is kept for
 * later, in a view of its own, if there is none like it. */
static void new_order(RecView *v, const List *l, const RecSort *o)
{
    RecSet *s = v->set;
    RecView *k = NULL;
    int n;

    if (v->valid && !v->old && !rec_same_sort(&v->sort, o) &&
        sorted_so(s, &v->sort, v) == NULL) {
        k = oldest_kept(s, &n);
        if (n >= KEEP)
            rec_view_free(k);
        k = (RecView *)mem_pcalloc(sizeof *k);
    }
    if (k != NULL) {
        k->set = s;
        k->sort = v->sort;
        k->all = v->all;
        k->valid = k->kept = 1;
        k->next = s->views;
        s->views = k;
    } else {
        mem_free(v->all.h);
    }
    v->all = *l;
    v->sort = *o;
    job_free(v->job);
    v->job = NULL;
    ordered(v);
}

/* A list like that of another view, or NULL: like the file. l may have a block
 * already. */
static int list_like(List *l, RecSet *s, const RecView *from)
{
    int rc;

    rc = list_need(s, l, (u16)(s->count + 1));
    if (rc != GE_OK)
        return rc;
    l->n = s->count;
    if (from == NULL) {
        list_fill(s, l->h);
        return GE_OK;
    }
    memcpy(mem_lock(l->h), mem_lock(from->all.h), (u16)(2 * l->n));
    mem_unlock(from->all.h);
    mem_unlock(l->h);
    return GE_OK;
}

int rec_view_sort(RecView *v, const RecSort *sort)
{
    RecSet *s = v->set;
    RecSort o = sort != NULL ? *sort : s->sort;
    int filed = s->lined && rec_same_sort(&o, &s->sort);
    RecView *other;
    List l;
    Job *j;
    int rc = GE_OK;

    /* The index knows other orders, and in no time all records. */
    if (!filed)
        while (rec_ix_trying(s))
            (void)rec_scan(s, 1);
    filed = s->lined && rec_same_sort(&o, &s->sort);
    if (s->scan != NULL) {
        v->want = o;
        v->wait = 1;
        if (filed)
            grow(v);
        return GE_OK;
    }
    if (v->valid && !v->old && rec_same_sort(&v->sort, &o)) {
        job_free(v->job);
        v->job = NULL;
        ordered(v);
        return GE_OK;
    }
    other = sorted_so(s, &o, v);
    if (other == NULL && !filed && rec_ix_order(s, &o, &l.h, &l.cap)) {
        l.n = s->count;
        new_order(v, &l, &o);
        return GE_OK;
    }
    if (other == NULL && !filed) {
        rc = job_make(&j, s, &o);
        if (rc != GE_OK)
            return rc;
        job_free(v->job);
        v->job = j;
        return GE_OK;
    }
    if (other != NULL && other->kept) {
        l = other->all;                 /* takes it over */
        memset(&other->all, 0, sizeof other->all);
        rec_view_free(other);
    } else {
        /* A new view has its list, which with a large file is 16 KB. */
        memset(&l, 0, sizeof l);
        if (!v->valid && v->job == NULL) {
            l = v->all;
            memset(&v->all, 0, sizeof v->all);
        }
        rc = list_like(&l, s, other);
        if (rc != GE_OK)
            mem_free(l.h);
    }
    if (rc == GE_OK)
        new_order(v, &l, &o);
    return rc;
}

/* Whether what passes f passes the filter of the view too. */
static int narrower(const RecView *v, const RecFilter *f)
{
    const RecTest *a, *b;
    int i;
    u16 k;

    if (v->filter.n == 0 || f->n != v->filter.n || v->busy || !v->valid ||
        v->set->scan != NULL)
        return 0;
    for (i = 0; i < f->n; i++) {
        a = &v->filter.test[i];
        b = &f->test[i];
        if (a->op != b->op || a->field != b->field || a->lo != b->lo ||
            a->hi != b->hi)
            return 0;
        k = (u16)strlen(a->text);
        if (strncmp(a->text, b->text, k) != 0 ||
            (b->text[k] && a->op != REC_HAS && a->op != REC_BEGINS))
            return 0;
    }
    return 1;
}

int rec_view_filter(RecView *v, const RecFilter *f)
{
    int rc, narrow, i;

    if (f == NULL || f->n == 0) {
        if (v->filter.n == 0)
            return GE_OK;
        v->filter.n = 0;
        v->busy = 0;
        mem_free(v->hits.h);
        memset(&v->hits, 0, sizeof v->hits);
        tell(v, REC_CH_ALL, 0);
        return GE_OK;
    }
    narrow = narrower(v, f);
    rc = list_need(v->set, &v->hits,
                   GUS_MAX(v->all.cap, (u16)(v->set->count + 1)));
    if (rc != GE_OK)
        return rc;
    v->filter = *f;
    v->keyed = 0;
    for (i = 0; i < f->n; i++) {
        rec_needle(&f->test[i], &v->needle[i]);
        v->needle[i].keys = NULL;
        if ((f->test[i].op & ~REC_NOT) < REC_KEY8)
            continue;
        v->needle[i].keys = rec_keys_of(v->set, f->test[i].text);
        v->keyed = (u8)(v->keyed + (v->needle[i].keys != NULL));
    }
    if (v->keyed > 0)
        v->keyed = (u8)(v->keyed == f->n ? 2 : 1);
    if (narrow) {
        v->end = v->hits.n;
        v->hits.n = 0;
        v->at = 0;
        v->narrow = 1;
        v->busy = 1;
        sift_begin(v);
    } else {
        filter_begin(v);
    }
    tell(v, REC_CH_ALL, 0);
    return GE_OK;
}

RecTest *rec_filter_add(RecFilter *f, int op, int field, const char *text)
{
    RecTest *t;

    if (f->n >= REC_TESTS)
        return NULL;
    t = &f->test[f->n++];
    memset(t, 0, sizeof *t);
    t->op = (u8)op;
    t->field = (u8)field;
    gus_strlcpy(t->text, text != NULL ? text : "", sizeof t->text);
    return t;
}

int rec_view_busy(const RecView *v)
{
    return v->job != NULL || v->busy || v->set->scan != NULL;
}

/* The sort is complete, or can not go on for lack of memory. */
static void job_end(RecView *v, int done)
{
    Job *j = v->job;
    List l;

    v->job = NULL;
    if (done) {
        l.h = j->no;
        l.n = j->n;
        l.cap = j->cap;
        j->no = 0;
        new_order(v, &l, &j->sort);
    } else if (!v->valid) {
        list_fill(v->set, v->all.h);    /* better than no rows */
        v->all.n = v->set->count;
        v->sort = j->sort;
        ordered(v);
    }
    job_free(j);
}

void rec_views_grown(RecSet *s)
{
    RecView *v;
    u16 was, *p;
    RecNo no;

    for (v = s->views; v != NULL; v = v->next) {
        was = v->all.n;
        if (!v->grow || was == s->top)
            continue;
        /* Not give_up(): that would free views of this list. */
        while (list_room(&v->all, s->top) != GE_OK ||
               (v->hits.h != 0 && list_room(&v->hits, s->top) != GE_OK)) {
            if (rec_keys_trim(s))
                continue;
            s->err = GE_NOMEM;
            rec_scan_free(s);
            return;
        }
        for (p = (u16 *)mem_lock(v->all.h) + was, no = was; no < s->top; no++)
            *p++ = no;
        v->all.n = s->top;
        mem_unlock(v->all.h);
        if (v->filter.n > 0) {
            v->end = v->all.n;
            v->busy = 1;
            v->sift.on = 0;
        } else {
            tell(v, REC_CH_FROM, was);
        }
    }
}

void rec_views_ready(RecSet *s)
{
    RecView *v, *next;

    for (v = s->views; v != NULL; v = next) {
        next = v->next;                 /* an order kept comes in front */
        if (v->grow && !s->lined && !v->wait) {
            v->want = v->sort;          /* it was not in order after all */
            v->wait = 1;
        }
        v->grow = 0;
        if (!v->wait)
            continue;
        v->wait = 0;
        if (s->err == GE_OK && rec_view_sort(v, &v->want) == GE_OK)
            continue;
        if (!v->valid && list_room(&v->all, (u16)(s->count + 1)) == GE_OK) {
            list_fill(s, v->all.h);
            v->all.n = s->count;
            v->sort = v->want;
            ordered(v);
        }
    }
}

/* Units done in a ms, as far as is known. A slice does the work for its time
 * without looking at the clock: that takes as long as three records, and on
 * DOS the clock moves on once in 55 ms. Some slices are measured. */
#define PACE_MIN 4U
#define PACE_MAX 2000U
#define PACE_MS 200U            /* measured until it is known better */
static u16 pace = 24;
static u32 work_done, work_ms;
static u8 turn;

static void learn(u32 units, u32 ms)
{
    work_done += units;
    work_ms += ms;
    if (work_ms < PACE_MS && work_done < 4UL * PACE_MS * pace)
        return;
    work_done /= work_ms | 1;
    pace = (u16)GUS_MIN(GUS_MAX(work_done, PACE_MIN), PACE_MAX);
    work_done = work_ms = 0;
}

/* One step of what there is to do. Returns how much it was. */
static u16 step(RecView *v)
{
    Job *j;
    u16 n;

    if (v->busy && v->job == NULL)
        return filter_step(v);
    if (v->set->scan != NULL) {
        n = rec_ix_trying(v->set) ? U_TRY : SCAN * U_SCAN;
        (void)rec_scan(v->set, SCAN);
        return n;
    }
    if (v->job->again) {
        RecSort o = v->job->sort;

        if (job_make(&j, v->set, &o) != GE_OK) {
            job_end(v, 0);
            return 100;
        }
        job_free(v->job);
        v->job = j;
        return 100;
    }
    n = job_step(v->set, v->job);
    if (n == 0)
        job_end(v, 1);
    return (u16)(n + 1);
}

int rec_view_slice(RecView *v, u16 ms)
{
    u32 t0 = 0, done = 0, most = (u32)pace * ms;
    const int timed = ms > 100 || (++turn & 3) == 0;
    u16 n;

    if (!rec_view_busy(v))
        return 0;
    if (timed)
        t0 = os_ticks();
    rec_text_hold(1);
    rec_pieces_read = 0;
    do {
        n = step(v);
        done += n + rec_pieces_read * U_PIECE;
        rec_pieces_read = 0;
    } while (done + n / 2 < most && rec_view_busy(v));
    rec_text_hold(-1);
    if (timed)
        learn(done, os_ticks() - t0);
    return rec_view_busy(v);
}

int rec_view_again(const RecView *v)
{
    return v->job != NULL && v->job->again;
}

void rec_view_finish(RecView *v)
{
    while (rec_view_slice(v, 1000))
        ;
}

#define WAIT_MS 20

int rec_view_wait(RecView *v, u16 row)
{
    while (rec_view_count(v) <= row && rec_view_slice(v, WAIT_MS))
        ;
    return rec_view_count(v) > row;
}

/* ================= rows ================= */

static const List *rows(const RecView *v)
{
    return v->filter.n > 0 ? &v->hits : &v->all;
}

u16 rec_view_count(const RecView *v)
{
    return v->valid ? rows(v)->n : 0;
}

RecNo rec_view_at(const RecView *v, u16 row)
{
    return row < rec_view_count(v) ? list_at(rows(v), row) : (RecNo)REC_NONE;
}

u16 rec_view_row(const RecView *v, RecNo no)
{
    return rec_view_count(v) > 0 ? list_find(rows(v), no) : REC_NONE;
}

/* The start of the first sort field of a record against k small letters:
 * < 0 before them, 0 begins with them, > 0 after, 2 empty. */
static int cmp_prefix(const RecView *v, RecNo no, const u8 *text, u16 k)
{
    const u8 *p;
    u16 len, n, i;
    MemH h;
    int c = 0;

    p = rec_lock(v->set, no, &len, &h);
    p = rec_col(p, p + len, (int)v->sort.field[0], &n);
    if (n == 0)
        c = 2;
    for (i = 0; i < k && c == 0; i++)
        c = i >= n || REC_FOLD(p[i]) < text[i] ? -1 :
            REC_FOLD(p[i]) > text[i];
    mem_unlock(h);
    return c;
}

/* Small letters of a prefix. Returns 0 if the rows are not sorted by a
 * text. */
static u16 fold_prefix(const RecView *v, const char *prefix, u8 *text)
{
    u16 k;
    int type;

    if (v->sort.n == 0)
        return 0;
    type = v->set->field[v->sort.field[0]].type;
    if (type != REC_T_TEXT && type != REC_T_MEMO && type != REC_T_TAGS)
        return 0;
    for (k = 0; k < PREFIX && prefix[k]; k++)
        text[k] = REC_FOLD((u8)prefix[k]);
    return k;
}

int rec_view_begins(const RecView *v, u16 row, const char *prefix)
{
    u8 text[PREFIX];
    u16 k = fold_prefix(v, prefix, text);

    return k > 0 && row < rec_view_count(v) &&
        cmp_prefix(v, rec_view_at(v, row), text, k) == 0;
}

/* What rows are looked for: a text in small letters, or a number. */
typedef struct Start {
    u8 text[PREFIX];
    u16 k;                      /* of text; 0: it is the number */
    i32 num;
} Start;

/* Like cmp_prefix(). */
static int cmp_start(const RecView *v, u16 row, const Start *at)
{
    RecNo no = rec_view_at(v, row);
    i32 num;

    if (at->k > 0)
        return cmp_prefix(v, no, at->text, at->k);
    if (!rec_get_num(v->set, no, v->sort.field[0], &num))
        return 2;
    return num < at->num ? -1 : num > at->num;
}

/* The first row that is not before `at` in the order of the view. */
static u16 first_row(const RecView *v, const Start *at)
{
    u16 lo = 0, hi, mid;
    int c, desc = v->sort.desc & 1;

    /* As far as the file must be known for it. */
    while (v->grow && (rec_view_count(v) == 0 || v->filter.n > 0 ||
                       cmp_start(v, (u16)(rec_view_count(v) - 1), at) < 1))
        (void)rec_scan(v->set, FAR);
    hi = rec_view_count(v);
    while (lo < hi) {
        mid = (u16)(lo + (hi - lo) / 2);
        c = cmp_start(v, mid, at);
        if (c == 2 || (desc ? c <= 0 : c >= 0))
            hi = mid;
        else
            lo = (u16)(mid + 1);
    }
    return lo;
}

u16 rec_view_seek(const RecView *v, const char *prefix)
{
    Start at;
    u16 row;

    at.k = fold_prefix(v, prefix, at.text);
    if (at.k == 0)
        return REC_NONE;
    row = first_row(v, &at);
    return rec_view_begins(v, row, prefix) ? row : REC_NONE;
}

u16 rec_view_from(const RecView *v, const char *value)
{
    const RecField *f;
    Start at;

    if (v->sort.n == 0 || *value == 0)
        return 0;
    f = &v->set->field[v->sort.field[0]];
    at.k = fold_prefix(v, value, at.text);
    if (at.k == 0 && !rec_num_parse(f->type, f->args, value, &at.num))
        return REC_NONE;
    return first_row(v, &at);
}
