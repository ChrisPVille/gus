/* fnindex.c -- searching with an index (docs/formats/gfi.md).
 *
 * A word of the query can be part of a longer one, so the words of the index
 * are read from the first to the last, and the files of each that fits are
 * noted in a set of bits. What a set does not hold cannot have the word. Then
 * the directories are walked as always, and a file is left out if the
 * index knows it as it is now and says no. */
#include "find_int.h"
#include <string.h>

#define FRAGS 8                 /* parts of words looked for at once */
#define SLICE 1024U             /* bytes of the index read in a slice */
#define WALK_MS 10

/* The index of the searches that begin now; NULL: none. */
static struct Place {
    char path[GUS_PATH_MAX], dirs[2 * GUS_PATH_MAX];
} *place;

void find_index_set(const char *path, const char *dirs)
{
    mem_pfree(place);
    place = NULL;
    if (path == NULL || *path == 0)
        return;
    place = (struct Place *)mem_pcalloc(sizeof *place);
    if (place == NULL)
        return;                 /* the search reads all files */
    gus_strlcpy(place->path, path, sizeof place->path);
    if (dirs != NULL)
        gus_strlcpy(place->dirs, dirs, sizeof place->dirs);
}

/* ================= the files of an index ================= */

static int get32(IoRd *r, u32 *v)
{
    u8 b[4];
    int rc = io_read(r, b, 4);

    *v = rc == GE_OK ? gus_get32(b) : 0;
    return rc;
}

int fnx_open(FxTable *t, OsFile *f, IoRd *r, u8 *buf, u16 size,
            const char *path)
{
    u8 h[FX_HEAD], n;
    u32 len;
    i32 end;
    int i, rc = GE_FORMAT;

    memset(t, 0, sizeof *t);
    *f = os_open(path, OS_RD);
    if (*f < 0)
        return *f;
    end = os_seek(*f, 0, OS_SEEK_END);
    if (end < (i32)FX_HEAD || os_seek(*f, 0, OS_SEEK_SET) < 0)
        goto bad;
    io_rd_file(r, *f, buf, size);
    if (io_read(r, h, FX_HEAD) != GE_OK || memcmp(h, FX_MAGIC, 8) != 0)
        goto bad;
    if (gus_get16(h + 8) != FX_VERSION) {
        rc = GE_VERSION;
        goto bad;
    }
    t->head.time = gus_get32(h + 12);
    t->head.files = gus_get32(h + 16);
    t->head.words = gus_get32(h + 20);
    t->head.at_files = gus_get32(h + 24);
    t->head.at_words = gus_get32(h + 28);
    t->head.end = gus_get32(h + 32);
    /* One that was not written to its end has another length. */
    if (gus_get32(h + 36) != gus_crc32(0, h, 36) ||
        t->head.end != (u32)end || t->head.files > FX_FILES ||
        t->head.at_files > t->head.at_words || t->head.at_words > (u32)end)
        goto bad;
    n = (u8)io_getc(r);
    if (n > FIND_ROOTS)
        goto bad;
    for (i = 0; i < (int)n; i++) {
        if (io_get_varint(r, &len) != GE_OK || len >= GUS_PATH_MAX ||
            io_read(r, t->dir[i], (u16)len) != GE_OK)
            goto bad;
        t->dir[i][len] = 0;
        t->ndir++;
    }
    if (io_rd_tell(r) != t->head.at_files)
        goto bad;
    return GE_OK;
bad:
    os_close(*f);
    *f = -1;
    return rc;
}

int fnx_read_file(IoRd *r, char *path, FxFile *x)
{
    const int same = io_getc(r);
    u32 len;

    memset(x, 0, sizeof *x);
    if (same < 0 || same > (int)strlen(path) ||
        io_get_varint(r, &len) != GE_OK || (u32)same + len >= GUS_PATH_MAX ||
        io_read(r, path + same, (u16)len) != GE_OK)
        return GE_FORMAT;
    path[same + (int)len] = 0;
    x->dir = (u8)io_getc(r);
    x->flags = (u8)io_getc(r);
    if (get32(r, &x->mtime) != GE_OK || get32(r, &x->size) != GE_OK ||
        x->dir >= FIND_ROOTS)
        return GE_FORMAT;
    x->hash = fnx_hash(x->dir, path);
    return GE_OK;
}

/* Capitals do not count: DOS has no others. Two files that differ in them
 * alone also differ in date or size, or both are read. */
u32 fnx_hash(u8 dir, const char *path)
{
    u32 h = 2166136261UL ^ dir;

    for (; *path; path++)
        h = (h ^ (u8)gus_tolower((u8)*path)) * 16777619UL;
    return h;
}

int fnx_add(FxTable *t, const FxFile *x)
{
    const u16 b = (u16)(t->n / FX_BLOCK);
    u16 *slot;
    FxFile *p;

    if (t->n == FX_FILES)
        return GE_TOOBIG;
    if (t->slots == 0) {
        t->slots = mem_alloc(FX_SLOTS * 2);
        if (t->slots == 0)
            return GE_NOMEM;
        memset(mem_lock(t->slots), 0xFF, FX_SLOTS * 2);
        mem_unlock(t->slots);
    }
    if (t->block[b] == 0) {
        t->block[b] = mem_alloc((u16)(FX_BLOCK * sizeof *p));
        if (t->block[b] == 0)
            return GE_NOMEM;
    }
    p = (FxFile *)mem_lock(t->block[b]) + t->n % FX_BLOCK;
    slot = (u16 *)mem_lock(t->slots) + (u16)(x->hash % FX_SLOTS);
    *p = *x;
    p->next = *slot;
    *slot = t->n++;
    mem_unlock(t->slots);
    mem_unlock(t->block[b]);
    return GE_OK;
}

void fnx_free(FxTable *t)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(t->block); i++)
        if (t->block[i] != 0)
            mem_free(t->block[i]);
    if (t->slots != 0)
        mem_free(t->slots);
    memset(t->block, 0, sizeof t->block);
    t->slots = 0;
    t->n = 0;
}

int fnx_dir_of(const FxTable *t, const char *path, const char **rest)
{
    int i, best = -1;
    u16 n, most = 0;

    for (i = 0; i < (int)t->ndir; i++) {
        n = (u16)strlen(t->dir[i]);
        while (n > 0 && t->dir[i][n - 1] == '/')
            n--;
        if (strncmp(path, t->dir[i], n) == 0 && path[n] == '/' &&
            (best < 0 || n > most)) {
            best = i;
            most = n;
        }
    }
    if (best >= 0)
        *rest = path + most + 1;
    return best;
}

u16 fnx_find(const FxTable *t, u8 dir, const char *rest, FxFile *x)
{
    const u32 h = fnx_hash(dir, rest);
    u16 i;

    if (t->slots == 0)
        return FX_NONE;
    i = ((const u16 *)mem_lock(t->slots))[(u16)(h % FX_SLOTS)];
    mem_unlock(t->slots);
    while (i != FX_NONE) {
        *x = ((const FxFile *)mem_lock(t->block[i / FX_BLOCK]))[i % FX_BLOCK];
        mem_unlock(t->block[i / FX_BLOCK]);
        if (x->hash == h && x->dir == dir)
            return i;
        i = x->next;
    }
    return FX_NONE;
}

int fnx_same(const FxTable *t, const FxFile *x, const char *path,
            const OsStat *st, int foreign)
{
    char j[GUS_PATH_MAX];
    u32 off = st->mtime > x->mtime ? st->mtime - x->mtime
                                   : x->mtime - st->mtime;
    OsStat js;

    if ((x->flags & FX_ALWAYS) || st->size != x->size)
        return 0;
    /* Another system may give the time of a file in its own zone, and in
     * steps of two seconds. */
    if (foreign && off <= 14 * 3600UL + 2)
        off = GUS_MIN(off % 900, 900 - off % 900) <= 2 ? 0 : off;
    if (off != 0)
        return 0;
    /* A document that is saved, but whose file is not complete, is newer. */
    return os_path_sidecar(j, sizeof j, path, 'j') != GE_OK ||
           os_stat(j, &js) != GE_OK || js.mtime < t->head.time;
}

int fnx_read_word(IoRd *r, u8 *word, u16 *n, u32 *len)
{
    const int same = io_getc(r), more = io_getc(r);

    if (same < 0 || more < 0 || same > (int)*n || same + more > FX_WORD ||
        same + more == 0 || io_read(r, word + same, (u16)more) != GE_OK ||
        io_get_varint(r, len) != GE_OK)
        return GE_FORMAT;
    *n = (u16)(same + more);
    word[*n] = 0;
    return GE_OK;
}

/* ================= the source ================= */

typedef struct Frag {
    u8 s[FX_WORD + 1];
    u8 n;
    u8 left, right;             /* it can go on there */
    u8 *set;                    /* the files that have it */
} Frag;

enum { X_FILES, X_WORDS, X_WALK };

typedef struct Look {
    FxTable t;
    Frag frag[FRAGS];
    u8 nfrag;
    u8 what;
    u8 foreign;
    u8 off;                     /* the index is of no use */
    void *walk;
    OsFile f;
    IoRd r;
    u16 no;                     /* files read */
    u32 words;                  /* and words */
    u16 nword;
    u8 word[FX_WORD + 1];
    char path[GUS_PATH_MAX];
    u32 buf[256];
} Look;

static void close_index(Look *x)
{
    if (x->f >= 0)
        os_close(x->f);
    x->f = -1;
}

/* The words in the terms of a query. */
static void take_terms(Look *x, const FnText *t)
{
    const u8 *s, *end, *p;
    Frag *g;
    u8 k;
    u16 i;

    for (k = 0; k < t->nterm; k++) {
        s = t->str + t->term[k].at;
        end = s + t->term[k].len;
        for (p = s; p < end; p++) {
            if (!fn_is_word(*p))
                continue;
            for (i = 0; p + i < end && fn_is_word(p[i]); i++)
                ;
            /* One too long for the index is in no file it leaves out. */
            if (x->nfrag < FRAGS && i <= FX_WORD) {
                g = &x->frag[x->nfrag++];
                g->n = (u8)i;
                g->left = p == s && !(t->flags & FQ_WORD);
                g->right = p + i == end && !(t->flags & FQ_WORD);
                for (i = 0; i < g->n; i++)
                    g->s[i] = (u8)gus_tolower(p[i]);
            }
            p += i;
        }
    }
}

static void look_end(void *state)
{
    Look *x = (Look *)state;
    u8 i;

    close_index(x);
    if (x->walk != NULL)
        fn_walk_source.end(x->walk);
    for (i = 0; i < x->nfrag; i++)
        mem_pfree(x->frag[i].set);
    fnx_free(&x->t);
    mem_pfree(x);
}

/* Directory i of an index made elsewhere, as it is called here. */
static void map_dirs(Look *x)
{
    const char *s = place->dirs;
    u16 n;
    u8 i;

    for (i = 0; i < x->t.ndir; i++) {
        n = (u16)strcspn(s, ";");
        x->t.dir[i][0] = 0;
        if (n > 0 && n < GUS_PATH_MAX) {
            memcpy(x->t.dir[i], s, n);
            x->t.dir[i][n] = 0;
        } else {
            strcpy(x->t.dir[i], "?");           /* no path begins so */
        }
        s += n + (s[n] == ';');
    }
}

static int look_begin(void **state, const FindQuery *q,
                      const char *const *roots, int n)
{
    FnText *t;
    Look *x;
    u8 i;
    u16 size;
    int rc;

    if (place == NULL || q->text[0] == 0 || (q->flags & FQ_REGEX))
        return GE_UNSUPPORTED;
    x = (Look *)mem_pcalloc(sizeof *x);
    t = (FnText *)mem_palloc(sizeof *t);
    rc = x != NULL && t != NULL ? fn_text_init(t, q) : GE_NOMEM;
    if (x != NULL)
        x->f = -1;
    if (rc == GE_OK)
        take_terms(x, t);
    mem_pfree(t);
    if (rc == GE_OK && x->nfrag > 0)
        rc = fnx_open(&x->t, &x->f, &x->r, (u8 *)x->buf, sizeof x->buf,
                     place->path);
    if (rc == GE_OK && x->nfrag > 0) {
        size = (u16)(x->t.head.files / 8 + 1);
        for (i = 0; i < x->nfrag && rc == GE_OK; i++) {
            x->frag[i].set = (u8 *)mem_pcalloc(size);
            if (x->frag[i].set == NULL)
                rc = GE_NOMEM;
        }
        if (place->dirs[0]) {
            x->foreign = 1;
            map_dirs(x);
        }
    }
    if (rc == GE_OK && x->nfrag > 0)
        rc = fn_walk_source.begin(&x->walk, q, roots, n);
    if (rc != GE_OK || x->nfrag == 0) {
        if (x != NULL)
            look_end(x);
        return GE_UNSUPPORTED;          /* the walk alone will do, or fail */
    }
    *state = x;
    return GE_OK;
}

/* 1 if a word of the index has the fragment where it may be. */
static int fits(const Frag *g, const u8 *w, u16 n)
{
    u16 i, last;

    if (n < g->n)
        return 0;
    last = (u16)(n - g->n);
    if (!g->left)
        return (g->right || last == 0) && memcmp(w, g->s, g->n) == 0;
    if (!g->right)
        return memcmp(w + last, g->s, g->n) == 0;
    for (i = 0; i <= last; i++)
        if (w[i] == g->s[0] && memcmp(w + i, g->s, g->n) == 0)
            return 1;
    return 0;
}

/* The files of a word go into the sets of the fragments in `which`. */
static int take_files(Look *x, u32 len, u8 which)
{
    const u32 end = io_rd_tell(&x->r) + len;
    u32 no = 0, d;
    u8 i;

    if (which == 0) {
        while (len > 0 && io_getc(&x->r) >= 0)
            len--;
        return len > 0 ? GE_FORMAT : GE_OK;
    }
    while (io_rd_tell(&x->r) < end) {
        if (io_get_varint(&x->r, &d) != GE_OK || d == 0 ||
            no + d > x->t.head.files)
            return GE_FORMAT;
        no += d;
        for (i = 0; i < x->nfrag; i++)
            if (which & (1 << i))
                x->frag[i].set[(no - 1) >> 3] |=
                    (u8)(1 << ((no - 1) & 7));
    }
    return io_rd_tell(&x->r) == end ? GE_OK : GE_FORMAT;
}

/* Reads on in the index. GE_BUSY, or GE_OK at its end. */
static int read_index(Look *x)
{
    const u32 stop = io_rd_tell(&x->r) + SLICE;
    FxFile file;
    u32 len;
    u8 i, which, sum[8];
    int rc;

    while (io_rd_tell(&x->r) < stop) {
        if (x->what == X_FILES) {
            if (x->no == x->t.head.files) {
                if (io_rd_tell(&x->r) != x->t.head.at_words)
                    return GE_FORMAT;
                io_rd_sum(&x->r, 1);
                x->what = X_WORDS;
                continue;
            }
            rc = fnx_read_file(&x->r, x->path, &file);
            if (rc == GE_OK)
                rc = fnx_add(&x->t, &file);
            if (rc != GE_OK)
                return rc;
            x->no++;
            continue;
        }
        if (x->words == x->t.head.words) {
            /* The sum of all words is behind them: a set that lacks a file
             * because of a bad sector would hide it. */
            io_rd_sum(&x->r, 0);
            if (io_read(&x->r, sum, 8) != GE_OK ||
                gus_get32(sum) != x->r.sum.a ||
                gus_get32(sum + 4) != x->r.sum.b)
                return GE_FORMAT;
            return GE_OK;
        }
        rc = fnx_read_word(&x->r, x->word, &x->nword, &len);
        if (rc != GE_OK)
            return rc;
        for (which = i = 0; i < x->nfrag; i++)
            if (fits(&x->frag[i], x->word, x->nword))
                which |= (u8)(1 << i);
        rc = take_files(x, len, which);
        if (rc != GE_OK)
            return rc;
        x->words++;
    }
    return GE_BUSY;
}

/* 1 if the index says that the file at path does not have the words. */
static int rules_out(const Look *x, const char *path)
{
    const char *rest = path;
    const int dir = fnx_dir_of(&x->t, path, &rest);
    FxFile file;
    OsStat st;
    u16 no;
    u8 i;

    if (x->off || dir < 0)
        return 0;
    no = fnx_find(&x->t, (u8)dir, rest, &file);
    if (no == FX_NONE)
        return 0;
    for (i = 0; i < x->nfrag; i++)
        if (!(x->frag[i].set[no >> 3] & (1 << (no & 7))))
            break;
    return i < x->nfrag && os_stat(path, &st) == GE_OK &&
           fnx_same(&x->t, &file, path, &st, x->foreign);
}

static int look_next(void *state, char *path, u16 size, FindStats *st)
{
    Look *x = (Look *)state;
    const u32 t0 = os_ticks();
    int rc;

    if (x->what != X_WALK) {
        rc = read_index(x);
        if (rc == GE_BUSY)
            return rc;
        x->off = rc != GE_OK;           /* then every file is read */
        x->what = X_WALK;
        close_index(x);
    }
    do {
        rc = fn_walk_source.next(x->walk, path, size, st);
        if (rc != GE_OK || !rules_out(x, path))
            return rc;
        st->spared++;
    } while (os_ticks() - t0 < WALK_MS);
    return GE_BUSY;
}

const FindSource find_index_source = { look_begin, look_next, look_end };

/* ================= beside searching ================= */

u32 find_index_time(u32 *files)
{
    FxTable *t = (FxTable *)mem_palloc(sizeof *t);
    u8 buf[128];
    OsFile f;
    IoRd r;
    u32 time = 0;

    if (files != NULL)
        *files = 0;
    if (t != NULL && place != NULL &&
        fnx_open(t, &f, &r, buf, sizeof buf, place->path) == GE_OK) {
        os_close(f);
        time = t->head.time;
        if (files != NULL)
            *files = t->head.files;
    }
    mem_pfree(t);
    return time;
}

int find_begin_links(Find **out, const char *path, const char *pos,
                     const char *const *roots, int n)
{
    FindQuery q;

    /* "cards.grf#17": the word ends there, so it is not number 170. */
    memset(&q, 0, sizeof q);
    q.flags = FQ_PHRASE | FQ_WORD;
    if (gus_fmt(q.text, sizeof q.text, "%s%s%s", os_path_base(path),
                pos != NULL && *pos ? "#" : "", pos != NULL ? pos : "") >=
        sizeof q.text - 1)
        return GE_TOOBIG;
    q.per_file = 1;
    return find_begin(out, &q, roots, n);
}

int find_index_dump(const char *path, IoWr *w)
{
    Look *x = (Look *)mem_pcalloc(sizeof *x);
    const char *nl = os_names_83() ? "\r\n" : "\n";
    FxFile file;
    u32 i, len, d, no, end;
    int rc;

    if (x == NULL)
        return GE_NOMEM;
    rc = fnx_open(&x->t, &x->f, &x->r, (u8 *)x->buf, sizeof x->buf, path);
    if (rc != GE_OK) {
        mem_pfree(x);
        return rc;
    }
    io_printf(w, "time %lu, %lu files, %lu words%s",
              (unsigned long)x->t.head.time, (unsigned long)x->t.head.files,
              (unsigned long)x->t.head.words, nl);
    for (i = 0; i < x->t.ndir; i++) {
        io_printf(w, "dir %lu ", (unsigned long)i);
        io_puts(w, x->t.dir[i]);
        io_puts(w, nl);
    }
    for (i = 0; i < x->t.head.files && rc == GE_OK; i++) {
        rc = fnx_read_file(&x->r, x->path, &file);
        if (rc != GE_OK)
            break;
        io_printf(w, "file %lu dir %u flags %u time %lu size %lu ",
                  (unsigned long)i + 1, (unsigned)file.dir,
                  (unsigned)file.flags, (unsigned long)file.mtime,
                  (unsigned long)file.size);
        io_puts(w, x->path);
        io_puts(w, nl);
    }
    for (i = 0; i < x->t.head.words && rc == GE_OK; i++) {
        rc = fnx_read_word(&x->r, x->word, &x->nword, &len);
        if (rc != GE_OK)
            break;
        io_puts(w, (const char *)x->word);
        end = io_rd_tell(&x->r) + len;
        for (no = 0; io_rd_tell(&x->r) < end && rc == GE_OK; no += d) {
            rc = io_get_varint(&x->r, &d) != GE_OK || d == 0 ? GE_FORMAT
                                                             : GE_OK;
            if (rc == GE_OK)
                io_printf(w, " %lu", (unsigned long)(no + d));
        }
        io_puts(w, nl);
    }
    close_index(x);
    mem_pfree(x);
    return rc;
}
