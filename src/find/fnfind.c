/* fnfind.c -- a search: one file of the source after the other. */
#include "find_int.h"
#include "gusdoc.h"
#include <string.h>

struct Find {
    FindQuery q;
    FnText text;
    FnScan scan;
    const FindSource *source;
    void *state;
    FindStats stats;
    u32 bytes;                  /* read, below 1 KB */
    u16 hits;                   /* in this file */
    char path[GUS_PATH_MAX];
    char tmp[GUS_PATH_MAX];     /* what is read instead of it, or "" */
};

static const FindType *types[FIND_TYPES];
static u8 ntypes;
static const FindSource *index_source;

/* ================= kinds of files ================= */

int find_type_add(const FindType *t)
{
    u8 i;

    for (i = 0; i < ntypes; i++)
        if (types[i] == t)
            return GE_OK;
    if (ntypes == FIND_TYPES)
        return GE_TOOBIG;
    types[ntypes++] = t;
    return GE_OK;
}

const FindType *find_type_of(const char *path)
{
    const char *ext = os_path_ext(path);
    u8 i;

    for (i = 0; i < ntypes; i++)
        if (fn_in_list(types[i]->exts, ext))
            return types[i];
    return NULL;
}

void find_set_source(const FindSource *s)
{
    index_source = s;
}

/* ================= searching ================= */

int find_begin(Find **out, const FindQuery *q, const char *const *roots,
               int n)
{
    Find *f = (Find *)mem_pcalloc(sizeof *f);
    int rc;

    *out = NULL;
    if (f == NULL)
        return GE_NOMEM;
    f->q = *q;
    rc = fn_text_init(&f->text, q);
    fn_scan_init(&f->scan, &f->text);
    if (rc == GE_OK) {
        f->source = index_source;
        rc = f->source != NULL ? f->source->begin(&f->state, q, roots, n)
                               : GE_UNSUPPORTED;
        if (rc == GE_UNSUPPORTED) {
            f->source = &fn_walk_source;
            rc = f->source->begin(&f->state, q, roots, n);
        }
    }
    if (rc != GE_OK) {
        mem_pfree(f);
        return rc;
    }
    *out = f;
    return GE_OK;
}

static void close_file(Find *f)
{
    f->bytes += f->scan.done;
    f->stats.kb += f->bytes >> 10;
    f->bytes &= 1023;
    fn_scan_close(&f->scan);
    if (f->tmp[0])
        os_remove(f->tmp);
    f->tmp[0] = 0;
}

/* 1 if the file's date is in the range. */
static int in_time(const Find *f)
{
    OsStat st;

    if (f->q.from == 0 && f->q.to == 0)
        return 1;
    return os_stat(f->path, &st) == GE_OK && st.mtime >= f->q.from &&
           (f->q.to == 0 || st.mtime < f->q.to);
}

/* The file of a document may be older than what was saved, after a crash or
 * while another session writes it. */
static int open_file(Find *f)
{
    const char *read = f->path;
    int rc;

    f->tmp[0] = 0;
    if (find_type_of(f->path) != NULL ||
        fn_in_list("gw;gs", os_path_ext(f->path))) {
        rc = doc_as_saved(f->path, f->tmp, sizeof f->tmp);
        if (rc == 1)
            read = f->tmp;
        else
            f->tmp[0] = 0;              /* better the old text than none */
    }
    return fn_scan_open(&f->scan, read, f->path);
}

/* Takes the next file. GE_OK: it is a hit itself. */
static int next_file(Find *f, FindHit *hit)
{
    const int rc = f->source->next(f->state, f->path, sizeof f->path,
                                   &f->stats);

    if (rc != GE_OK)
        return rc;
    if (!in_time(f))
        return GE_BUSY;
    f->stats.files++;
    f->hits = 0;
    if (f->text.nterm == 0) {
        memset(hit, 0, sizeof *hit);
        return GE_OK;
    }
    if (open_file(f) != GE_OK) {
        f->scan.done = 0;
        close_file(f);
        f->stats.failed++;
    }
    return GE_BUSY;
}

int find_next(Find *f, u16 ms, FindHit *hit)
{
    const u32 t0 = ms != 0 ? os_ticks() : 0;
    int rc;

    do {
        if (f->scan.f < 0) {
            rc = next_file(f, hit);
            if (rc != GE_BUSY)
                return rc;
            continue;
        }
        rc = fn_scan_step(&f->scan, hit);
        if (rc == GE_OK) {
            if (++f->hits == f->q.per_file)
                close_file(f);
            return GE_OK;
        }
        if (rc != GE_BUSY) {
            if (rc != GE_EOF)
                f->stats.failed++;
            close_file(f);
        }
    } while (ms != 0 && os_ticks() - t0 < ms);
    return GE_BUSY;
}

void find_end(Find *f)
{
    if (f == NULL)
        return;
    close_file(f);
    f->source->end(f->state);
    mem_pfree(f);
}

const char *find_path(const Find *f)
{
    return f->path;
}

void find_stats(const Find *f, FindStats *s)
{
    *s = f->stats;
}
