/* recview.c -- sorted and filtered views.
 *
 * A view has the numbers of all records in its order (`all`), and with a
 * filter those of the rows that pass (`hits`), in the same order. Both are
 * kept up when a record changes: its row is looked for, taken out and put in
 * where a binary search says.
 *
 * Sorting is a quicksort by words of the sort key: a range of records gets
 * its next word loaded for all, is divided in three by it, and the middle
 * part, where the words are the same, goes on with the word after. The first
 * words are read once, before that, if there is memory for them. */
#include "rec_int.h"
#include "gusos.h"
#include <string.h>

#define SPARE 64U               /* free entries after growing */
#define STACK 40                /* the smallest part first: 2 log2(n) + 3 */
#define SMALL 8U                /* shorter ranges are sorted by insertion */
#define PREFIX 32               /* bytes of a prefix that count */
#define STEP 32U                /* records between looks at the clock */
#define READ 8U                 /* records read before that */
#define DIVIDE 128U             /* the same when sorting in memory */
#define AHEAD 6                 /* words read before sorting */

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
    MemH no, key;               /* u16 and u32 for each record */
    u16 n;
    u16 at;                     /* next one to be loaded, 0: at the start */
    MemH ahead[AHEAD];          /* u32 by record number; all or none */
    u16 read;                   /* those before it are read */
    u16 a, b, i;                /* of a range being divided */
    u32 pivot;
    u8 dividing;
    u8 depth;
    u8 again;                   /* records changed: start again */
    Range stack[STACK];
} Job;

struct RecView {
    RecView *next;
    RecSet *set;
    RecViewFn fn;
    void *ctx;
    RecSort sort;
    RecFilter filter;           /* n = 0: none */
    u8 text[REC_TESTS][REC_NEEDLE];     /* of its tests, and how long */
    u8 ntext[REC_TESTS];
    List all, hits;
    Job *job;                   /* sorting, or NULL */
    u8 valid;                   /* `all` is complete */
    u8 busy;                    /* the filter is at work: */
    u8 narrow;                  /* it looks at hits, not at all, */
    u16 at, end;                /* from here to there */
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
    for (k = l->n; k > 0 && *p != no; k--)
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
        if (rec_cmp(v->set, &v->sort, list_at(l, mid), no, 0) < 0)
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
    RecNo no;

    if (s->count == s->top)
        for (no = 0; no < s->top; no++)
            *p++ = no;
    else
        for (no = REC_NONE; (no = rec_next(s, no)) != REC_NONE; )
            *p++ = no;
    mem_unlock(h);
}

/* ================= sorting ================= */

static void job_free(Job *j)
{
    int i;

    if (j == NULL)
        return;
    for (i = 0; i < AHEAD; i++)
        mem_free(j->ahead[i]);
    mem_free(j->no);
    mem_free(j->key);
    mem_pfree(j);
}

/* Sets a sort of all records up, in new blocks. */
static int job_new(Job **out, const RecSet *s, const RecSort *sort)
{
    Job *j = (Job *)mem_pcalloc(sizeof *j);
    u16 n = s->count;
    int i;

    *out = NULL;
    if (j == NULL)
        return GE_NOMEM;
    j->sort = *sort;
    j->n = n;
    j->no = mem_alloc((u16)(2 * n + 2));
    j->key = mem_alloc((u16)(4 * n + 4));
    if (j->no == 0 || j->key == 0) {
        job_free(j);
        return GE_NOMEM;
    }
    list_fill(s, j->no);
    for (i = 0; i < AHEAD && n > SMALL; i++) {
        j->ahead[i] = mem_alloc((u16)(4 * s->top));
        if (j->ahead[i] != 0)
            continue;
        /* It works without, but longer. */
        while (i > 0) {
            mem_free(j->ahead[--i]);
            j->ahead[i] = 0;
        }
        break;
    }
    j->read = (u16)(j->ahead[0] != 0 ? 0 : n);
    j->stack[0].hi = n;
    j->depth = 1;
    *out = j;
    return GE_OK;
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
static int divide(Job *j, u16 *no, u32 *key, u16 lo, u16 hi)
{
    u32 x, y, z, k;
    u16 a, b, i, t, left = DIVIDE;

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
    a = j->a;
    b = j->b;
    i = j->i;
    while (i < b && left-- != 0) {
        k = key[i];
        t = no[i];
        if (k < y) {
            key[i] = key[a];
            no[i] = no[a];
            key[a] = k;
            no[a] = t;
            a++;
            i++;
        } else if (k > y) {
            b--;
            key[i] = key[b];
            no[i] = no[b];
            key[b] = k;
            no[b] = t;
        } else {
            i++;
        }
    }
    j->a = a;
    j->b = b;
    j->i = i;
    if (i == b)
        j->dividing = 0;
    return !j->dividing;
}

/* Whether record a comes after b; their words before w are the same. */
static int comes_after(const RecSet *s, const Job *j, RecNo a, RecNo b, u16 w)
{
    const u32 *p;
    u32 x, y;

    for (; w < AHEAD && j->ahead[w] != 0; w++) {
        p = (const u32 *)mem_lock(j->ahead[w]);
        x = p[a];
        y = p[b];
        mem_unlock(j->ahead[w]);
        if (x != y)
            return x > y;
    }
    return rec_cmp(s, &j->sort, a, b, w) > 0;
}

/* Sorts a short range by insertion. Its words are loaded; those after are
 * looked at only where these are the same. Returns how much work it was. */
static u16 sort_small(const RecSet *s, const Job *j, const Range *r, u16 *no,
                      u32 *key)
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
static u16 read_ahead(const RecSet *s, Job *j)
{
    u32 word[AHEAD];
    u16 n = (u16)GUS_MIN(READ, (u16)(j->n - j->read)), k;
    RecNo no;
    int i;

    for (k = n; k > 0; k--) {
        no = ((const u16 *)mem_lock(j->no))[j->read++];
        mem_unlock(j->no);
        rec_key_words(s, &j->sort, no, 0, word, AHEAD);
        for (i = 0; i < AHEAD; i++) {
            ((u32 *)mem_lock(j->ahead[i]))[no] = word[i];
            mem_unlock(j->ahead[i]);
        }
    }
    return STEP;
}

/* Loads word `word` of the n records from i on. */
static void load_words(const RecSet *s, const Job *j, u16 word, u16 i, u16 n)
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
            *key++ = rec_key(s, &j->sort, *no++, word);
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

/* Does some work. Returns how many records it looked at, 0 at the end. */
static u16 job_step(const RecSet *s, Job *j)
{
    Range r;
    u16 *no;
    u32 *key;
    u16 n;

    if (j->depth == 0)
        return 0;
    if (j->read < j->n)
        return read_ahead(s, j);
    r = j->stack[j->depth - 1];
    n = (u16)(r.hi - r.lo);
    if (!r.loaded) {
        n = (u16)GUS_MIN(STEP, (u16)(n - j->at));
        load_words(s, j, r.word, (u16)(r.lo + j->at), n);
        j->at = (u16)(j->at + n);
        if (r.lo + j->at == r.hi) {
            j->stack[j->depth - 1].loaded = 1;
            j->at = 0;
        }
        return (u16)(r.word < AHEAD && j->ahead[0] != 0 ? n / 8 + 1 : n);
    }
    no = (u16 *)mem_lock(j->no);
    key = (u32 *)mem_lock(j->key);
    if (n <= SMALL) {
        j->depth--;
        n = sort_small(s, j, &r, no, key);
    } else {
        n = (u16)(GUS_MIN(n, DIVIDE) / 4 + 1);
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

static void tell(RecView *v, int what, u16 row)
{
    if (v->fn != NULL)
        v->fn(v->ctx, v, what, row);
}

static int passes(const RecView *v, RecNo no)
{
    int i;

    for (i = 0; i < v->filter.n; i++)
        if (!rec_match(v->set, &v->filter.test[i], v->text[i],
                       v->ntext[i], no))
            return 0;
    return 1;
}

/* Begins the filter anew. There is room in hits. */
static void filter_begin(RecView *v)
{
    v->hits.n = 0;
    v->at = 0;
    v->end = v->all.n;
    v->narrow = 0;
    v->busy = (u8)(v->filter.n > 0 && v->valid);
}

/* Looks at the next records. */
static void filter_step(RecView *v)
{
    const List *from = v->narrow ? &v->hits : &v->all;
    u16 k, old = v->hits.n;
    RecNo no;
    u16 *p;

    for (k = STEP / 2; k > 0 && v->at < v->end; k--) {
        no = list_at(from, v->at++);
        if (!passes(v, no))
            continue;
        p = (u16 *)mem_lock(v->hits.h);
        p[v->hits.n++] = no;
        mem_unlock(v->hits.h);
    }
    if (v->at == v->end)
        v->busy = 0;
    if (v->hits.n != old || !v->busy)
        tell(v, REC_CH_FROM, old);
}

/* ================= following changes ================= */

int rec_views_reserve(RecSet *s)
{
    RecView *v;
    u16 n = (u16)(s->count + 1);
    int rc = GE_OK;

    for (v = s->views; v != NULL && rc == GE_OK; v = v->next) {
        rc = list_room(&v->all, n);
        if (rc == GE_OK && v->hits.h != 0)
            rc = list_room(&v->hits, n);
    }
    return rc;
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

    for (v = s->views; v != NULL; v = v->next) {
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

/* ================= views ================= */

static int same_sort(const RecSort *a, const RecSort *b)
{
    int i;

    if (a->n != b->n || a->desc != b->desc)
        return 0;
    for (i = 0; i < a->n; i++)
        if (a->field[i] != b->field[i])
            return 0;
    return 1;
}

/* A view that is in this order now. */
static const RecView *sorted_so(const RecSet *s, const RecSort *o)
{
    const RecView *v;

    for (v = s->views; v != NULL; v = v->next)
        if (v->valid && v->job == NULL && same_sort(&v->sort, o))
            return v;
    return NULL;
}

const RecView *rec_view_filed(const RecSet *s)
{
    return sorted_so(s, &s->sort);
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
    rc = list_room(&v->all, (u16)(s->count + 1));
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
    mem_pfree(v);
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
    return v->job != NULL ? &v->job->sort : &v->sort;
}

const RecFilter *rec_view_filtered(const RecView *v)
{
    return &v->filter;
}

/* `all` has a new order. */
static void ordered(RecView *v)
{
    v->all.n = v->set->count;
    v->valid = 1;
    filter_begin(v);
    tell(v, REC_CH_ALL, 0);
}

int rec_view_sort(RecView *v, const RecSort *sort)
{
    RecSort o = sort != NULL ? *sort : v->set->sort;
    const RecView *other = sorted_so(v->set, &o);
    Job *j;
    int rc;

    if (other == NULL && !(v->set->lined && same_sort(&o, &v->set->sort))) {
        rc = job_new(&j, v->set, &o);
        if (rc != GE_OK)
            return rc;
        job_free(v->job);
        v->job = j;
        return GE_OK;
    }
    job_free(v->job);
    v->job = NULL;
    v->sort = o;
    if (other == NULL) {
        list_fill(v->set, v->all.h);
    } else if (other != v) {
        memcpy(mem_lock(v->all.h), mem_lock(other->all.h),
               (u16)(2 * other->all.n));
        mem_unlock(other->all.h);
        mem_unlock(v->all.h);
    }
    ordered(v);
    return GE_OK;
}

/* Whether what passes f passes the filter of the view too. */
static int narrower(const RecView *v, const RecFilter *f)
{
    const RecTest *a, *b;
    int i;
    u16 k;

    if (v->filter.n == 0 || f->n != v->filter.n || v->busy || !v->valid)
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
    rc = list_room(&v->hits, (u16)(v->set->count + 1));
    if (rc != GE_OK)
        return rc;
    v->filter = *f;
    for (i = 0; i < f->n; i++)
        v->ntext[i] = (u8)rec_needle(&f->test[i], v->text[i]);
    if (narrow) {
        v->end = v->hits.n;
        v->hits.n = 0;
        v->at = 0;
        v->narrow = 1;
        v->busy = 1;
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
    return v->job != NULL || v->busy;
}

/* The sort is complete, or can not go on for lack of memory. */
static void job_end(RecView *v, int done)
{
    Job *j = v->job;

    v->job = NULL;
    if (done) {
        memcpy(mem_lock(v->all.h), mem_lock(j->no), (u16)(2 * j->n));
        mem_unlock(j->no);
        mem_unlock(v->all.h);
        v->sort = j->sort;
    } else if (!v->valid) {
        list_fill(v->set, v->all.h);    /* better than no rows */
        v->sort = j->sort;
    }
    job_free(j);
    if (done || !v->valid)
        ordered(v);
}

int rec_view_slice(RecView *v, u16 ms)
{
    u32 t0 = os_ticks();
    u16 work = 0, k;
    Job *j;

    while (rec_view_busy(v)) {
        if (v->job == NULL) {
            filter_step(v);
            work = STEP;
        } else if (v->job->again) {
            RecSort o = v->job->sort;

            if (job_new(&j, v->set, &o) != GE_OK) {
                job_end(v, 0);
                continue;
            }
            job_free(v->job);
            v->job = j;
        } else {
            k = job_step(v->set, v->job);
            work = (u16)(work + k);
            if (k == 0)
                job_end(v, 1);
        }
        if (work >= STEP) {
            work = 0;
            if (os_ticks() - t0 >= ms)
                break;
        }
    }
    return rec_view_busy(v);
}

void rec_view_finish(RecView *v)
{
    while (rec_view_slice(v, 1000))
        ;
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

u16 rec_view_seek(const RecView *v, const char *prefix)
{
    u8 text[PREFIX];
    u16 k = fold_prefix(v, prefix, text);
    u16 lo = 0, hi = rec_view_count(v), mid;
    int c, desc = v->sort.desc & 1;

    if (k == 0)
        return REC_NONE;
    while (lo < hi) {
        mid = (u16)(lo + (hi - lo) / 2);
        c = cmp_prefix(v, rec_view_at(v, mid), text, k);
        if (c == 2 || (desc ? c <= 0 : c >= 0))
            hi = mid;
        else
            lo = (u16)(mid + 1);
    }
    return rec_view_begins(v, lo, prefix) ? lo : REC_NONE;
}
