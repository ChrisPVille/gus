/* fnwalk.c -- the files below some directories, in the order of their names.
 *
 * Of a directory as many names of files are kept as there is room for, the
 * first ones; if there are more, it is read again for those after them.
 * Nothing is remembered about directories on the way but how many
 * subdirectories are left: the next one is the first after the one the path
 * leads back from. So the size of a tree does not matter. */
#include "find_int.h"
#include <string.h>

#define NAMES 96                /* files of a directory taken at once */
#define DEPTH 16
#define WALK_MS 10              /* work in one call */

enum { W_ROOT, W_READ, W_FILES, W_DOWN, W_UP };

typedef struct Walk {
    FindQuery q;
    char root[FIND_ROOTS][GUS_PATH_MAX];
    u8 nroot, at;
    u8 what;                    /* W_*: what to do next */
    u8 open;                    /* dir is */
    u8 depth;
    u8 count;                   /* files kept */
    u8 out;                     /* of them given out */
    u8 first;                   /* reading this directory the first time */
    u8 dirs;                    /* reading only for directories */
    u8 more;                    /* files were left out */
    u16 left[DEPTH];            /* subdirectories not visited */
    char path[GUS_PATH_MAX];    /* the directory */
    char trash[GUS_PATH_MAX];   /* not searched but as a root */
    char after[OS_NAME_MAX];    /* only names after this one */
    char sub[OS_NAME_MAX];      /* the first subdirectory */
    OsDir dir;
    u8 order[NAMES];
    char name[NAMES][OS_NAME_MAX];
} Walk;

/* ================= names ================= */

/* The case does not matter, but two names are never equal. */
static int name_cmp(const char *a, const char *b)
{
    const int c = gus_stricmp(a, b);

    return c != 0 ? c : strcmp(a, b);
}

int fn_in_list(const char *list, const char *ext)
{
    const u16 n = (u16)strlen(ext);
    const char *end;

    while (*list) {
        for (end = list; *end && *end != ';'; end++)
            ;
        if (n > 0 && (u16)(end - list) == n && gus_strnicmp(list, ext, n) == 0)
            return 1;
        list = *end ? end + 1 : end;
    }
    return 0;
}

int find_name_fits(const char *name, const char *want)
{
    const char *star = NULL, *back = name;

    if (strpbrk(want, "*?") == NULL)
        return gus_strstr(name, want, 1) != NULL;
    while (*name) {
        if (*want == '*') {
            star = want++;
            back = name;
        } else if (*want == '?' ||
                   gus_tolower((u8)*want) == gus_tolower((u8)*name)) {
            want++;
            name++;
        } else if (star != NULL) {
            want = star + 1;
            name = ++back;
        } else {
            return 0;
        }
    }
    while (*want == '*')
        want++;
    return *want == 0;
}

int fn_wanted(const FindQuery *q, const char *name)
{
    const char *ext = os_path_ext(name);

    if (q->exts[0] == 0) {
        if (!fn_in_list("gw;gs;txt;md", ext) && find_type_of(name) == NULL)
            return 0;
    } else if (strcmp(q->exts, "*") != 0 && !fn_in_list(q->exts, ext)) {
        return 0;
    }
    return q->name[0] == 0 || find_name_fits(name, q->name);
}

/* ================= a directory ================= */

/* Keeps a name if it is among the first. */
static void keep(Walk *w, const char *name)
{
    u8 lo = 0, hi = w->count, mid, slot = w->count;

    if (w->count == NAMES) {
        slot = w->order[NAMES - 1];
        w->more = 1;
        if (name_cmp(name, w->name[slot]) > 0)
            return;
        hi = --w->count;
    }
    while (lo < hi) {
        mid = (u8)((lo + hi) >> 1);
        if (name_cmp(name, w->name[w->order[mid]]) > 0)
            lo = (u8)(mid + 1);
        else
            hi = mid;
    }
    memmove(w->order + lo + 1, w->order + lo, (size_t)(w->count - lo));
    w->order[lo] = slot;
    w->count++;
    gus_strlcpy(w->name[slot], name, OS_NAME_MAX);
}

static void see_dir(Walk *w, const OsDirEnt *e, FindStats *st)
{
    if (!w->first && !w->dirs)
        return;
    if (e->is_link) {
        if (w->first)
            st->skipped++;
        return;
    }
    if (w->first)
        w->left[w->depth]++;
    if (w->after[0] && w->dirs && name_cmp(e->name, w->after) <= 0)
        return;
    if (w->sub[0] == 0 || name_cmp(e->name, w->sub) < 0)
        gus_strlcpy(w->sub, e->name, sizeof w->sub);
}

/* Goes on reading the directory. GE_BUSY if there is more; t0 is when the call
 * of walk_next began. */
static int read_dir(Walk *w, FindStats *st, u32 t0)
{
    OsDirEnt e;
    u8 n = 0;

    if (!w->open) {
        w->count = w->out = w->more = 0;
        w->sub[0] = 0;
        if (os_opendir(&w->dir, w->path) != GE_OK) {
            st->failed++;
            w->what = W_UP;
            return GE_OK;
        }
        w->open = 1;
    }
    while (os_readdir_quick(&w->dir, &e) == GE_OK) {
        if (e.name[0] == '.' && !(w->q.flags & FQ_HIDDEN))
            ;
        else if (e.is_dir)
            see_dir(w, &e, st);
        else if (!w->dirs && fn_wanted(&w->q, e.name) &&
                 (w->first || name_cmp(e.name, w->after) > 0))
            keep(w, e.name);
        if ((++n & 15) == 0 && os_ticks() - t0 >= WALK_MS)
            return GE_BUSY;
    }
    os_closedir(&w->dir);
    w->open = 0;
    w->what = (u8)(w->dirs ? W_DOWN : W_FILES);
    return GE_OK;
}

/* Into the directory w->path. */
static void enter(Walk *w)
{
    w->what = W_READ;
    w->first = 1;
    w->dirs = 0;
    w->after[0] = 0;
    w->left[w->depth] = 0;
}

/* Reads the directory for the next subdirectory. */
static void next_sub(Walk *w)
{
    if (w->left[w->depth] > 0)
        w->left[w->depth]--;
    w->first = 0;
    w->dirs = 1;
    w->what = (u8)(w->left[w->depth] > 0 ? W_READ : W_UP);
}

/* Into the subdirectory found. */
static void down(Walk *w, FindStats *st)
{
    const u16 n = (u16)strlen(w->path);
    int fits;

    if (w->sub[0] == 0) {
        w->what = W_UP;         /* it is gone */
        return;
    }
    gus_strlcpy(w->after, w->sub, sizeof w->after);
    if (n > 0 && w->path[n - 1] != '/')
        gus_strlcat(w->path, "/", sizeof w->path);
    fits = w->depth + 1 < DEPTH &&
           gus_strlcat(w->path, w->sub, sizeof w->path) < sizeof w->path;
    if (!fits || strcmp(w->path, w->trash) == 0) {
        w->path[n] = 0;
        st->skipped += (u16)!fits;
        next_sub(w);
        return;
    }
    w->depth++;
    enter(w);
}

static void up(Walk *w)
{
    char *base;

    if (w->depth == 0) {
        w->at++;
        w->what = W_ROOT;
        return;
    }
    base = w->path + (os_path_base(w->path) - w->path);
    gus_strlcpy(w->after, base, sizeof w->after);
    if (base > w->path + 1)
        base--;
    *base = 0;
    w->depth--;
    next_sub(w);
}

/* ================= the source ================= */

/* 1 if path is dir or below it. */
static int is_below(const char *path, const char *dir)
{
    const u16 n = (u16)strlen(dir);

    return strncmp(path, dir, n) == 0 &&
           (path[n] == 0 || path[n] == '/' || (n > 0 && dir[n - 1] == '/'));
}

static int walk_begin(void **state, const FindQuery *q,
                      const char *const *roots, int n)
{
    Walk *w;
    int i, k;

    if (n > FIND_ROOTS)
        return GE_TOOBIG;
    w = (Walk *)mem_pcalloc(sizeof *w);
    if (w == NULL)
        return GE_NOMEM;
    w->q = *q;
    if (os_dir_data(w->trash, sizeof w->trash) != GE_OK ||
        gus_strlcat(w->trash, "/trash", sizeof w->trash) >= sizeof w->trash)
        w->trash[0] = 0;
    for (i = 0; i < n; i++) {
        for (k = 0; k < n; k++)
            if (k != i && is_below(roots[i], roots[k]) &&
                (k < i || strcmp(roots[i], roots[k]) != 0))
                break;
        if (k < n)
            continue;
        if (gus_strlcpy(w->root[w->nroot++], roots[i], GUS_PATH_MAX) >=
            GUS_PATH_MAX) {
            mem_pfree(w);
            return GE_TOOBIG;
        }
    }
    *state = w;
    return GE_OK;
}

static int walk_next(void *state, char *path, u16 size, FindStats *st)
{
    const u32 t0 = os_ticks();
    Walk *w = (Walk *)state;
    const char *name;

    for (;;) {
        switch (w->what) {
        case W_ROOT:
            if (w->at == w->nroot)
                return GE_EOF;
            gus_strlcpy(w->path, w->root[w->at], sizeof w->path);
            w->depth = 0;
            enter(w);
            break;
        case W_READ:
            /* Many small directories without a file that is wanted take as
             * long as a large one. */
            if (read_dir(w, st, t0) == GE_BUSY || os_ticks() - t0 >= WALK_MS)
                return GE_BUSY;
            break;
        case W_FILES:
            if (w->out < w->count) {
                name = w->name[w->order[w->out++]];
                if (os_path_join(path, size, w->path, name) == GE_OK)
                    return GE_OK;
                st->failed++;
            } else if (w->more) {
                gus_strlcpy(w->after, w->name[w->order[w->count - 1]],
                            sizeof w->after);
                w->first = 0;
                w->what = W_READ;
            } else if (w->left[w->depth] == 0) {
                w->what = W_UP;
            } else if (w->sub[0]) {
                w->what = W_DOWN;
            } else {            /* it was read more than once */
                w->after[0] = 0;
                w->dirs = 1;
                w->what = W_READ;
            }
            break;
        case W_DOWN:
            down(w, st);
            break;
        default:
            up(w);
        }
    }
}

static void walk_end(void *state)
{
    Walk *w = (Walk *)state;

    if (w->open)
        os_closedir(&w->dir);
    mem_pfree(w);
}

const FindSource fn_walk_source = { walk_begin, walk_next, walk_end };
