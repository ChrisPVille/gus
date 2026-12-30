/* fnbuild.c -- making the index of a search (docs/formats/gfi.md).
 *
 * The files are taken in the order of a walk and numbered. Those that the old
 * index knows as they are now keep what it says of them; the words of the
 * others are collected in memory, each with the numbers of its files. When
 * that is full the words are sorted and written to a temporary file, a run.
 * At the end the runs and the words of the old index are merged. So any
 * number of files takes the same memory. */
#include "find_int.h"
#include "gusdoc.h"
#include <string.h>

#define PAGE 16000U             /* bytes of a block for words or places */
#define PAGES 8                 /* of either, */
#define PAGES_DOS 2             /* and with 640 KB */
#define HEADS 2048U             /* of the hash table */
#define CHUNK 8U                /* bytes of a group of places */
#define RUNS 100                /* temporary files; then they are merged */
#define MERGE 6                 /* runs read at once */
#define RBUF 512U
#define WBUF 1024U
#define STEP_WORDS 40           /* merged in a step */

typedef struct Word {           /* in a page, at an even address */
    u16 next;                   /* with the same hash */
    u16 first, last;            /* chunks of places */
    u16 file;                   /* the last file that has it */
    u8 fill;                    /* places in the last chunk */
    u8 n;
    u8 s[2];                    /* n bytes */
} Word;
#define WORD_SIZE 10U           /* without s */

typedef struct Chunk {
    u16 file[3];
    u16 next;
} Chunk;

/* A run being read, or the old index. */
typedef struct Run {
    OsFile f;
    IoRd r;
    u8 old;
    u8 done;
    u32 left;                   /* words of the old index */
    u32 len;                    /* bytes of the places of this word */
    u16 n;
    u8 word[FX_WORD + 1];
    u32 buf[RBUF / 4];
} Run;

/* Words being written. */
typedef struct Out {
    OsFile f;
    IoWr w;
    u32 words;
    u16 n;
    u8 word[FX_WORD + 1];
    u32 buf[WBUF / 4];
} Out;

enum { B_FILES, B_MERGE, B_FINAL, B_DONE };

struct FindIndexer {
    char dir[GUS_PATH_MAX];     /* of the index, with a slash */
    char path[GUS_PATH_MAX];
    OsFile lock;
    u8 what;
    u8 all;
    u8 fresh;                   /* there is no old index */
    FindIndexStats st;
    u32 begun;                  /* time */
    FxTable old, now;           /* now: only its directories */
    u16 *became;                /* the new number of an old file, from 1 */
    u16 no;                     /* files so far */
    /* the walk */
    void *walk;
    FindStats fst;
    FnScan *scan;
    FnText *text;
    u8 scanning;
    u32 mtime, size;            /* of the file, before it was read */
    u8 always;                  /* flags of the file being read */
    int bad;                    /* an error from the sink */
    char file[GUS_PATH_MAX], tmp[GUS_PATH_MAX];
    /* the list of files, written on the way */
    Out *list;
    char before[GUS_PATH_MAX];
    /* words in memory */
    u8 *wpage[PAGES], *cpage[PAGES];
    u8 pages;                   /* at most */
    u8 nw, nc;
    u16 wused, cused;           /* of the last page */
    u16 nword;
    u16 *head;
    /* runs */
    u16 run0, run1;             /* their files are run0 .. run1-1 */
    Run *run[MERGE + 1];
    u8 nrun;
    Out *out;
    u8 *set;                    /* the files of a word being merged */
};

/* ================= files ================= */

static void name_of(const FindIndexer *x, char *buf, const char *name)
{
    gus_strlcpy(buf, x->dir, GUS_PATH_MAX);
    gus_strlcat(buf, name, GUS_PATH_MAX);
}

static void run_name(const FindIndexer *x, char *buf, u16 no)
{
    char name[16];

    gus_fmt(name, sizeof name, "run%u.tmp", (unsigned)no);
    name_of(x, buf, name);
}

static Out *out_open(const char *path)
{
    Out *o = (Out *)mem_pcalloc(sizeof *o);

    if (o == NULL)
        return NULL;
    o->f = os_open(path, OS_RDWR | OS_CREATE | OS_TRUNC);
    if (o->f < 0) {
        mem_pfree(o);
        return NULL;
    }
    io_wr_file(&o->w, o->f, (u8 *)o->buf, sizeof o->buf);
    return o;
}

/* Ends a file that was written; it is freed in any case. */
static int out_close(Out *o)
{
    int rc = io_flush(&o->w), c;

    c = os_close(o->f);
    mem_pfree(o);
    return rc != GE_OK ? rc : c;
}

/* ================= words in memory ================= */

static Word *word_at(const FindIndexer *x, u16 ref)
{
    return (Word *)(void *)(x->wpage[ref >> 13] +
                            (u16)((ref & 8191) << 1));
}

static Chunk *chunk_at(const FindIndexer *x, u16 ref)
{
    return (Chunk *)(void *)x->cpage[ref >> 12] + (ref & 4095);
}

/* The next page, kept for all runs. 0: there are no more. */
static int next_page(u8 **page, u8 *n, u8 most)
{
    if (*n == most)
        return 0;
    if (page[*n] == NULL)
        page[*n] = (u8 *)mem_palloc(PAGE);
    if (page[*n] == NULL)
        return 0;
    ++*n;
    return 1;
}

static u16 new_chunk(FindIndexer *x)
{
    if (x->nc == 0 || x->cused + CHUNK > PAGE) {
        if (!next_page(x->cpage, &x->nc, x->pages))
            return FX_NONE;
        x->cused = 0;
    }
    x->cused += CHUNK;
    return (u16)(((u16)(x->nc - 1) << 12) + (x->cused - CHUNK) / CHUNK);
}

static u16 new_word(FindIndexer *x, u16 n)
{
    const u16 size = (u16)((WORD_SIZE + n + 1) & ~1);

    if (x->nw == 0 || x->wused + size > PAGE) {
        if (!next_page(x->wpage, &x->nw, x->pages))
            return FX_NONE;
        x->wused = 0;
    }
    x->wused = (u16)(x->wused + size);
    return (u16)(((u16)(x->nw - 1) << 13) + ((x->wused - size) >> 1));
}

static void empty(FindIndexer *x)
{
    memset(x->head, 0xFF, HEADS * 2);
    x->nw = x->nc = 0;
    x->wused = x->cused = x->nword = 0;
}

/* Notes that the file being read has a word, in small letters. GE_NOMEM: the
 * pages are full. */
static int note(FindIndexer *x, const u8 *s, u16 n)
{
    u16 h = 5381, i, ref, c;
    u16 *slot;
    Word *w;

    for (i = 0; i < n; i++)
        h = (u16)(h * 33 + s[i]);
    slot = &x->head[h % HEADS];
    for (ref = *slot; ref != FX_NONE; ref = w->next) {
        w = word_at(x, ref);
        if (w->n == n && memcmp(w->s, s, n) == 0)
            break;
    }
    if (ref == FX_NONE) {
        c = new_chunk(x);
        ref = c != FX_NONE ? new_word(x, n) : FX_NONE;
        if (ref == FX_NONE)
            return GE_NOMEM;
        w = word_at(x, ref);
        w->next = *slot;
        *slot = ref;
        w->first = w->last = c;
        w->fill = 0;
        w->n = (u8)n;
        memcpy(w->s, s, n);
        x->nword++;
    } else {
        w = word_at(x, ref);
        if (w->file == x->no)
            return GE_OK;
        if (w->fill == 3) {
            c = new_chunk(x);
            if (c == FX_NONE)
                return GE_NOMEM;
            chunk_at(x, w->last)->next = c;
            w->last = c;
            w->fill = 0;
        }
    }
    w->file = x->no;
    chunk_at(x, w->last)->file[w->fill++] = x->no;
    return GE_OK;
}

/* ================= writing words ================= */

/* A word and the length of its places, which the caller then writes. */
static void put_word(Out *o, const u8 *s, u16 n, u32 len)
{
    u16 same = 0;

    while (same < n && same < o->n && s[same] == o->word[same])
        same++;
    io_putc(&o->w, same);
    io_putc(&o->w, n - same);
    io_write(&o->w, s + same, (u16)(n - same));
    io_put_varint(&o->w, len);
    memcpy(o->word, s, n);
    o->n = n;
    o->words++;
}

static const FindIndexer *sorting;

static int by_word(const void *a, const void *b)
{
    const Word *v = word_at(sorting, *(const u16 *)a);
    const Word *w = word_at(sorting, *(const u16 *)b);
    const int d = memcmp(v->s, w->s, GUS_MIN(v->n, w->n));

    return d != 0 ? d : (int)v->n - (int)w->n;
}

/* Writes what is in memory as a run, and empties it. */
static int write_run(FindIndexer *x)
{
    char path[GUS_PATH_MAX];
    u16 *ref, i, h, c, k, at, last, cnt;
    const Word *w;
    const Chunk *p;
    u32 len;
    int pass;
    Out *o;

    if (x->nword == 0)
        return GE_OK;
    if (x->run1 - x->run0 == RUNS)
        return GE_TOOBIG;
    ref = (u16 *)mem_palloc((u16)(x->nword * 2));
    run_name(x, path, x->run1);
    o = ref != NULL ? out_open(path) : NULL;
    if (o == NULL) {
        mem_pfree(ref);
        return ref == NULL ? GE_NOMEM : GE_IO;
    }
    x->run1++;
    for (h = i = 0; h < HEADS; h++)
        for (at = x->head[h]; at != FX_NONE; at = word_at(x, at)->next)
            ref[i++] = at;
    sorting = x;
    gus_sort(ref, x->nword, 2, by_word);
    for (i = 0; i < x->nword; i++) {
        w = word_at(x, ref[i]);
        for (len = 0, pass = 0; pass < 2; pass++) {
            last = 0;
            for (c = w->first; ; c = p->next) {
                p = chunk_at(x, c);
                cnt = (u16)(c == w->last ? w->fill : 3);
                for (k = 0; k < cnt; k++) {
                    if (pass)
                        io_put_varint(&o->w, (u32)(p->file[k] - last));
                    else
                        len += (u32)gus_vlen((u32)(p->file[k] - last));
                    last = p->file[k];
                }
                if (c == w->last)
                    break;
            }
            if (!pass)
                put_word(o, w->s, w->n, len);
        }
    }
    mem_pfree(ref);
    empty(x);
    return out_close(o);
}

/* Gets each text of the file being read. */
static void sink(void *ctx, const u8 *p, u16 n)
{
    FindIndexer *x = (FindIndexer *)ctx;
    u8 s[FX_WORD];
    u16 i = 0, k;
    int rc;

    while (i < n && x->bad == GE_OK) {
        if (!fn_is_word(p[i])) {
            i++;
            continue;
        }
        for (k = 0; i < n && fn_is_word(p[i]); i++, k++)
            if (k < FX_WORD)
                s[k] = (u8)gus_tolower(p[i]);
        if (k > FX_WORD) {
            x->always = FX_ALWAYS;      /* it cannot be ruled out */
            continue;
        }
        rc = note(x, s, k);
        if (rc == GE_NOMEM) {
            rc = write_run(x);
            if (rc == GE_OK)
                rc = note(x, s, k);
        }
        x->bad = rc;
    }
}

/* ================= the files ================= */

/* Puts the file x->file into the list. */
static void list_file(FindIndexer *x, u8 dir, const char *rest,
                      const FxFile *f)
{
    IoWr *w = &x->list->w;
    u8 b[4];
    u16 same = 0;

    while (same < 255 && rest[same] && rest[same] == x->before[same])
        same++;
    io_putc(w, same);
    io_put_varint(w, (u32)strlen(rest + same));
    io_puts(w, rest + same);
    io_putc(w, dir);
    io_putc(w, f->flags);
    gus_put32(b, f->mtime);
    io_write(w, b, 4);
    gus_put32(b, f->size);
    io_write(w, b, 4);
    gus_strlcpy(x->before, rest, sizeof x->before);
}

/* The file has been read: x->no is its number. */
static int end_file(FindIndexer *x)
{
    const char *rest = x->file;
    const int dir = fnx_dir_of(&x->now, x->file, &rest);
    FxFile f;
    OsStat st;

    fn_scan_close(x->scan);
    x->scanning = 0;
    if (x->tmp[0])
        os_remove(x->tmp);
    x->tmp[0] = 0;
    if (x->bad != GE_OK)
        return x->bad;
    memset(&f, 0, sizeof f);
    f.mtime = x->mtime;
    f.size = x->size;
    f.flags = x->always;
    /* One changed while it was read, or so lately that another change would
     * not show in its time, is read by every search. */
    if (os_stat(x->file, &st) != GE_OK || st.mtime != f.mtime ||
        st.size != f.size || f.mtime + 3 > x->begun)
        f.flags |= FX_ALWAYS;
    list_file(x, (u8)dir, rest, &f);
    return GE_BUSY;
}

static int open_file(FindIndexer *x)
{
    const char *read = x->file, *rest = x->file;
    const int dir = fnx_dir_of(&x->now, x->file, &rest);
    FxFile f;
    OsStat st;
    u16 no;

    if (dir < 0 || os_stat(x->file, &st) != GE_OK || st.is_dir)
        return GE_BUSY;
    if (x->no == (os_names_83() ? FX_FILES_DOS : FX_FILES)) {
        x->st.full = 1;                 /* it is not in the index: read */
        return GE_BUSY;
    }
    no = x->fresh ? FX_NONE : fnx_find(&x->old, (u8)dir, rest, &f);
    if (no != FX_NONE && x->became[no] == 0 &&
        fnx_same(&x->old, &f, x->file, &st, 0)) {
        x->became[no] = ++x->no;
        list_file(x, (u8)dir, rest, &f);
        return GE_BUSY;
    }
    x->tmp[0] = 0;
    if (find_type_of(x->file) != NULL ||
        fn_in_list("gw;gs", os_path_ext(x->file))) {
        if (doc_as_saved(x->file, x->tmp, sizeof x->tmp) == 1)
            read = x->tmp;
        else
            x->tmp[0] = 0;
    }
    if (os_stat(x->file, &st) != GE_OK ||
        fn_scan_open(x->scan, read, x->file) != GE_OK) {
        if (x->tmp[0])
            os_remove(x->tmp);
        x->st.failed++;
        return GE_BUSY;
    }
    x->mtime = st.mtime;
    x->size = st.size;
    x->always = (u8)(x->tmp[0] ? FX_ALWAYS : 0);
    x->scanning = 1;
    x->no++;
    x->st.read++;
    return GE_BUSY;
}

static int step_files(FindIndexer *x)
{
    FindHit hit;
    int rc;

    if (x->scanning) {
        rc = fn_scan_step(x->scan, &hit);
        if (rc == GE_BUSY && x->bad == GE_OK)
            return rc;
        if (rc != GE_EOF && rc != GE_BUSY) {
            x->always = FX_ALWAYS;      /* it could not be read to its end */
            x->st.failed++;
        }
        return end_file(x);
    }
    rc = fn_walk_source.next(x->walk, x->file, sizeof x->file, &x->fst);
    if (rc == GE_OK)
        return open_file(x);
    if (rc != GE_EOF)
        return rc;
    rc = write_run(x);
    x->st.files = x->no;
    x->what = B_MERGE;
    return rc == GE_OK ? GE_BUSY : rc;
}

/* ================= merging ================= */

static int run_next(Run *r)
{
    int rc;

    if (r->old ? r->left-- == 0 : io_peek(&r->r) < 0) {
        r->done = 1;
        return io_rd_err(&r->r) == GE_OK || io_rd_err(&r->r) == GE_EOF
            ? GE_OK : io_rd_err(&r->r);
    }
    rc = fnx_read_word(&r->r, r->word, &r->n, &r->len);
    return rc;
}

static void close_runs(FindIndexer *x)
{
    while (x->nrun > 0) {
        x->nrun--;
        if (x->run[x->nrun]->f >= 0)
            os_close(x->run[x->nrun]->f);
        mem_pfree(x->run[x->nrun]);
    }
}

static Run *new_run(FindIndexer *x)
{
    Run *r = (Run *)mem_pcalloc(sizeof *r);

    if (r != NULL) {
        r->f = -1;
        x->run[x->nrun++] = r;
    }
    return r;
}

/* Opens the next runs, at most n, and the old index if it is the last time. */
static int open_runs(FindIndexer *x, int n, int final)
{
    char path[GUS_PATH_MAX];
    FxTable *t;
    Run *r;
    FxFile f;
    u32 i;
    int rc = GE_OK;

    for (; n > 0 && x->run0 < x->run1 && rc == GE_OK; n--) {
        r = new_run(x);
        if (r == NULL)
            return GE_NOMEM;
        run_name(x, path, x->run0++);
        r->f = os_open(path, OS_RD);
        if (r->f < 0)
            return r->f;
        io_rd_file(&r->r, r->f, (u8 *)r->buf, sizeof r->buf);
        rc = run_next(r);
    }
    if (rc != GE_OK || !final || x->fresh)
        return rc;
    r = new_run(x);
    t = (FxTable *)mem_palloc(sizeof *t);
    rc = r != NULL && t != NULL ? GE_OK : GE_NOMEM;
    if (rc == GE_OK)
        rc = fnx_open(t, &r->f, &r->r, (u8 *)r->buf, sizeof r->buf, x->path);
    if (rc == GE_OK && (t->head.time != x->old.head.time ||
                        t->head.words != x->old.head.words))
        rc = GE_BUSY;                   /* it is not the one we read */
    if (rc == GE_OK) {
        r->old = 1;
        r->left = t->head.words;
        x->file[0] = 0;
        for (i = 0; i < t->head.files && rc == GE_OK; i++)
            rc = fnx_read_file(&r->r, x->file, &f);
    }
    mem_pfree(t);
    return rc == GE_OK ? run_next(r) : rc;
}

/* Merges some words into x->out. GE_OK: that was all. */
static int merge(FindIndexer *x)
{
    int k, i, least, d, rc;
    u32 no, end, len, last;
    u16 lo, hi, b;
    u8 word[FX_WORD + 1];
    u16 n;
    Run *r;

    for (k = 0; k < STEP_WORDS; k++) {
        least = -1;
        for (i = 0; i < (int)x->nrun; i++) {
            r = x->run[i];
            if (r->done)
                continue;
            d = least < 0 ? -1
              : memcmp(r->word, x->run[least]->word,
                       GUS_MIN(r->n, x->run[least]->n));
            if (d < 0 || (d == 0 && r->n < x->run[least]->n))
                least = i;
        }
        if (least < 0)
            return io_wr_err(&x->out->w);
        n = x->run[least]->n;
        memcpy(word, x->run[least]->word, n);
        lo = 0xFFFF;
        hi = 0;
        for (i = 0; i < (int)x->nrun; i++) {
            r = x->run[i];
            if (r->done || r->n != n || memcmp(r->word, word, n) != 0)
                continue;
            end = io_rd_tell(&r->r) + r->len;
            for (last = 0; io_rd_tell(&r->r) < end; ) {
                if (io_get_varint(&r->r, &no) != GE_OK || no == 0)
                    return GE_FORMAT;
                last += no;
                if (last > (r->old ? x->old.head.files : (u32)x->no))
                    return GE_FORMAT;
                no = r->old ? x->became[(u16)last - 1] : last;
                if (no == 0)
                    continue;           /* that file is gone, or is read */
                b = (u16)((no - 1) >> 3);
                x->set[b] |= (u8)(1 << ((no - 1) & 7));
                lo = GUS_MIN(lo, b);
                hi = GUS_MAX(hi, b);
            }
            rc = run_next(r);
            if (rc != GE_OK)
                return rc;
        }
        if (lo > hi)
            continue;
        for (d = 0; d < 2; d++) {
            len = last = 0;
            for (b = lo; b <= hi; b++) {
                for (i = 0; x->set[b] >> i; i++)
                    if (x->set[b] & (1 << i)) {
                        no = ((u32)b << 3) + (u32)i + 1;
                        if (d)
                            io_put_varint(&x->out->w, no - last);
                        else
                            len += (u32)gus_vlen(no - last);
                        last = no;
                    }
            }
            if (!d)
                put_word(x->out, word, n, len);
        }
        memset(x->set + lo, 0, (u16)(hi - lo + 1));
    }
    return GE_BUSY;
}

/* Removes the runs that were merged. */
static void drop_runs(FindIndexer *x, u16 from)
{
    char path[GUS_PATH_MAX];

    for (; from < x->run0; from++) {
        run_name(x, path, from);
        os_remove(path);
    }
}

/* Makes one run of the first ones as long as they are too many. */
static int step_merge(FindIndexer *x)
{
    char path[GUS_PATH_MAX];
    int rc;

    if (x->out == NULL) {
        if (x->run1 - x->run0 <= MERGE) {
            x->what = B_FINAL;
            return GE_BUSY;
        }
        rc = open_runs(x, MERGE, 0);
        if (rc != GE_OK)
            return rc;
        run_name(x, path, x->run1);
        x->out = out_open(path);
        if (x->out == NULL)
            return GE_IO;
        x->run1++;
    }
    rc = merge(x);
    if (rc != GE_OK)
        return rc;
    close_runs(x);
    rc = out_close(x->out);
    x->out = NULL;
    drop_runs(x, (u16)(x->run0 - MERGE));
    return rc == GE_OK ? GE_BUSY : rc;
}

/* Begins the new index: header, directories, and the list of files, which was
 * written meanwhile. */
static int begin_final(FindIndexer *x)
{
    char path[GUS_PATH_MAX];
    u8 zero[FX_HEAD], buf[256];
    OsFile f;
    i16 n;
    int i, rc = out_close(x->list);

    x->list = NULL;
    if (rc != GE_OK)
        return rc;
    name_of(x, path, "words.tmp");
    x->out = out_open(path);
    if (x->out == NULL)
        return GE_IO;
    memset(zero, 0, sizeof zero);
    io_write(&x->out->w, zero, FX_HEAD);
    io_putc(&x->out->w, x->now.ndir);
    for (i = 0; i < (int)x->now.ndir; i++) {
        io_put_varint(&x->out->w, (u32)strlen(x->now.dir[i]));
        io_puts(&x->out->w, x->now.dir[i]);
    }
    x->now.head.at_files = io_wr_tell(&x->out->w);
    name_of(x, path, "files.tmp");
    f = os_open(path, OS_RD);
    if (f < 0)
        return f;
    while ((n = os_read(f, buf, sizeof buf)) > 0)
        io_write(&x->out->w, buf, (u16)n);
    os_close(f);
    if (n < 0)
        return n;
    os_remove(path);
    x->now.head.at_words = io_wr_tell(&x->out->w);
    io_wr_sum(&x->out->w, 1);
    return open_runs(x, MERGE, 1);
}

static int step_final(FindIndexer *x)
{
    char path[GUS_PATH_MAX];
    u8 h[FX_HEAD];
    Out *o;
    int rc;

    if (x->out == NULL) {
        rc = begin_final(x);
        return rc == GE_OK ? GE_BUSY : rc;
    }
    rc = merge(x);
    if (rc != GE_OK)
        return rc;
    o = x->out;
    io_wr_sum(&o->w, 0);
    gus_put32(h, o->w.sum.a);
    gus_put32(h + 4, o->w.sum.b);
    io_write(&o->w, h, 8);
    rc = io_flush(&o->w);
    x->st.words = o->words;
    x->st.bytes = io_wr_tell(&o->w);
    memcpy(h, FX_MAGIC, 8);
    gus_put16(h + 8, FX_VERSION);
    gus_put16(h + 10, 0);
    gus_put32(h + 12, x->begun);
    gus_put32(h + 16, x->st.files);
    gus_put32(h + 20, x->st.words);
    gus_put32(h + 24, x->now.head.at_files);
    gus_put32(h + 28, x->now.head.at_words);
    gus_put32(h + 32, x->st.bytes);
    gus_put32(h + 36, gus_crc32(0, h, 36));
    if (rc == GE_OK && (os_seek(o->f, 0, OS_SEEK_SET) < 0 ||
                        os_write(o->f, h, FX_HEAD) != (i16)FX_HEAD))
        rc = GE_IO;
    if (rc == GE_OK) {
        rc = os_close_sync(o->f);
        mem_pfree(o);
        x->out = NULL;
    }
    close_runs(x);
    if (rc == GE_OK) {
        name_of(x, path, "words.tmp");
        rc = os_rename(path, x->path);
    }
    x->what = B_DONE;
    return rc == GE_OK ? GE_EOF : rc;
}

/* ================= outside ================= */

int find_index_step(FindIndexer *x)
{
    switch (x->what) {
    case B_FILES:
        return step_files(x);
    case B_MERGE:
        return step_merge(x);
    case B_FINAL:
        return step_final(x);
    }
    return GE_EOF;
}

void find_index_stats(const FindIndexer *x, FindIndexStats *s)
{
    *s = x->st;
    if (x->what == B_FILES)
        s->files = x->no;
}

void find_index_end(FindIndexer *x)
{
    char path[GUS_PATH_MAX];
    int i;

    if (x == NULL)
        return;
    if (x->scanning)
        fn_scan_close(x->scan);
    if (x->tmp[0])
        os_remove(x->tmp);
    if (x->walk != NULL)
        fn_walk_source.end(x->walk);
    close_runs(x);
    if (x->list != NULL)
        (void)out_close(x->list);
    if (x->out != NULL)
        (void)out_close(x->out);
    if (x->lock >= 0) {                 /* the files are ours */
        x->run0 = x->run1;
        drop_runs(x, 0);
        name_of(x, path, "files.tmp");
        os_remove(path);
        name_of(x, path, "words.tmp");
        os_remove(path);
        (void)os_unlock(x->lock);
        os_close(x->lock);
    }
    for (i = 0; i < PAGES; i++) {
        mem_pfree(x->wpage[i]);
        mem_pfree(x->cpage[i]);
    }
    mem_pfree(x->head);
    mem_pfree(x->became);
    mem_pfree(x->set);
    mem_pfree(x->scan);
    mem_pfree(x->text);
    fnx_free(&x->old);
    mem_pfree(x);
}

/* Reads the list of files of the old index. Without one all are read. */
static int read_old(FindIndexer *x)
{
    u8 buf[256], sum[8];
    FxFile f;
    OsFile file;
    IoRd r;
    u16 i;
    int rc;

    x->fresh = 1;
    if (x->all)
        return GE_OK;
    rc = fnx_open(&x->old, &file, &r, buf, sizeof buf, x->path);
    if (rc != GE_OK)
        return GE_OK;
    /* Its numbers of directories must be ours. */
    if (x->old.ndir != x->now.ndir)
        rc = GE_RANGE;
    for (i = 0; i < x->now.ndir && rc == GE_OK; i++)
        if (strcmp(x->old.dir[i], x->now.dir[i]) != 0)
            rc = GE_RANGE;
    x->file[0] = 0;
    for (i = 0; i < x->old.head.files && rc == GE_OK; i++) {
        rc = fnx_read_file(&r, x->file, &f);
        if (rc == GE_OK)
            rc = fnx_add(&x->old, &f);
    }
    if (rc == GE_OK) {
        /* Its words are read only at the end: are they whole? */
        io_rd_sum(&r, 1);
        while (io_rd_tell(&r) < x->old.head.end - 8 && io_getc(&r) >= 0)
            ;
        io_rd_sum(&r, 0);
        if (io_read(&r, sum, 8) != GE_OK || gus_get32(sum) != r.sum.a ||
            gus_get32(sum + 4) != r.sum.b)
            rc = GE_FORMAT;
    }
    os_close(file);
    if (rc == GE_OK)
        x->became = (u16 *)mem_pcalloc((u16)(x->old.head.files * 2 + 2));
    if (rc == GE_OK && x->became != NULL)
        x->fresh = 0;
    else
        fnx_free(&x->old);
    return GE_OK;
}

int find_index_begin(FindIndexer **out, const char *path,
                     const char *const *roots, int n, int all)
{
    FindIndexer *x = (FindIndexer *)mem_pcalloc(sizeof *x);
    char tmp[GUS_PATH_MAX];
    FindQuery q;
    int i, rc = GE_OK;

    *out = NULL;
    if (x == NULL)
        return GE_NOMEM;
    x->lock = -1;
    x->all = (u8)all;
    x->pages = os_names_83() ? PAGES_DOS : PAGES;
    x->begun = os_time();
    if (n < 1 || n > FIND_ROOTS ||
        gus_strlcpy(x->path, path, sizeof x->path) >= sizeof x->path - 10)
        rc = GE_TOOBIG;
    if (rc == GE_OK) {
        gus_strlcpy(x->dir, path, sizeof x->dir);
        x->dir[os_path_base(path) - path] = 0;
        for (i = 0; i < n; i++)
            gus_strlcpy(x->now.dir[i], roots[i], GUS_PATH_MAX);
        x->now.ndir = (u8)n;
        name_of(x, tmp, "lock");
        x->lock = os_open(tmp, OS_RDWR | OS_CREATE);
        rc = x->lock < 0 ? x->lock : os_lock_try(x->lock, 1);
        if (rc == GE_UNSUPPORTED)
            rc = GE_OK;
        if (rc != GE_OK && x->lock >= 0) {
            os_close(x->lock);          /* its files are not ours */
            x->lock = -1;
        }
    }
    if (rc == GE_OK) {
        x->head = (u16 *)mem_palloc(HEADS * 2);
        x->set = (u8 *)mem_pcalloc(FX_FILES / 8 + 1);
        x->scan = (FnScan *)mem_palloc(sizeof *x->scan);
        x->text = (FnText *)mem_palloc(sizeof *x->text);
        name_of(x, tmp, "files.tmp");
        x->list = out_open(tmp);
        rc = x->head == NULL || x->set == NULL || x->scan == NULL ||
             x->text == NULL ? GE_NOMEM : x->list == NULL ? GE_IO : GE_OK;
    }
    if (rc == GE_OK) {
        empty(x);
        fn_text_sink(x->text, sink, x);
        fn_scan_init(x->scan, x->text);
        rc = read_old(x);
    }
    if (rc == GE_OK) {
        memset(&q, 0, sizeof q);        /* all documents */
        rc = fn_walk_source.begin(&x->walk, &q, roots, n);
    }
    if (rc != GE_OK) {
        find_index_end(x);
        return rc;
    }
    *out = x;
    return GE_OK;
}
