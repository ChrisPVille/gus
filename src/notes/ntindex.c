/* ntindex.c -- the notes of a notebook: in memory a record each, in the
 * order they are shown; on disk a cache of the same.
 *
 * The cache is a text file, .index (on DOS INDEX.DAT):
 *
 *     %gus notes-index 2 <sort>
 *     <file> TAB <size> TAB <mtime> TAB <flags> TAB <title> TAB <tags> TAB
 *         <links as 8 hexadecimal digits each>
 *     %end <notes>
 *
 * Numbers are decimal. A line that is not like that ends the reading: what
 * is missing is found in the directory. */
#include "nt_int.h"
#include <string.h>

#define HEAD "%gus notes-index 2 "

typedef struct NtId {
    MemH h;                     /* NtRec; 0: the number is free */
    u16 hash;                   /* of the file's name */
    u8 seen;                    /* in the directory being read */
    u8 hold;                    /* HOLD, HIT */
} NtId;

#define HOLD 1                  /* its file is about to be written */
#define HIT 2                   /* its text has the words of the filter */

/* Then title, tags and name, each with its NUL, and the links. */
typedef struct NtRec {
    u32 size, mtime;
    u8 flags, nlink;
    u8 tags, name;              /* offsets in s */
    char s[4];
} NtRec;

#define HEAD_SIZE offsetof(NtRec, s)

/* Work to be done, in this order. */
enum { S_CACHE, S_OPEN, S_DIR, S_GONE, S_DONE };

/* ================= records ================= */

static u16 name_hash(const char *name)
{
    u16 h = 0;

    for (; *name; name++)
        h = (u16)(h * 31 + gus_tolower((u8)*name));
    return h;
}

static int same_name(const char *a, const char *b)
{
    return (os_names_83() ? gus_stricmp(a, b) : strcmp(a, b)) == 0;
}

static NtId get_id(const NtBook *b, u16 id)
{
    const NtId e = ((const NtId *)mem_lock(b->ids))[id];

    mem_unlock(b->ids);
    return e;
}

static void set_id(NtBook *b, u16 id, const NtId *e)
{
    ((NtId *)mem_lock(b->ids))[id] = *e;
    mem_unlock(b->ids);
}

/* For each note read from the cache this looks at all before it, so the loop
 * is a tight one. */
u16 nt_id_of(const NtBook *b, const char *name)
{
    const u16 h = name_hash(name);
    const NtId *ids = (const NtId *)mem_lock(b->ids), *e;
    const NtId *const end = ids + b->top_id;
    const NtRec *r;
    int same = 0;

    for (e = ids; e < end; e++) {
        if (e->hash != h || e->h == 0)
            continue;
        r = (const NtRec *)mem_lock(e->h);
        same = same_name(r->s + r->name, name);
        mem_unlock(e->h);
        if (same)
            break;
    }
    mem_unlock(b->ids);
    return same ? (u16)(e - ids) : NT_NONE;
}

u16 nt_id_titled(const NtBook *b, const char *title)
{
    const NtId *e = (const NtId *)mem_lock(b->ids);
    const NtRec *r;
    const char *ext;
    u16 i, id = NT_NONE;
    int by_title = 0;

    for (i = 0; i < b->top_id && !by_title; i++) {
        if (e[i].h == 0)
            continue;
        r = (const NtRec *)mem_lock(e[i].h);
        ext = os_path_ext(r->s + r->name);
        if (gus_stricmp(r->s, title) == 0) {
            by_title = 1;
            id = i;
        } else if (id == NT_NONE && *title &&
                   (gus_stricmp(r->s + r->name, title) == 0 ||
                    (strlen(title) == (size_t)(ext - r->s) - r->name - 1 &&
                     gus_strnicmp(r->s + r->name, title,
                                  (u16)strlen(title)) == 0))) {
            id = i;
        }
        mem_unlock(e[i].h);
    }
    mem_unlock(b->ids);
    return id;
}

int nt_get(const NtBook *b, u16 id, NtInfo *info)
{
    const MemH h = id < b->top_id ? get_id(b, id).h : 0;
    const NtRec *r;

    if (h == 0)
        return GE_NOTFOUND;
    r = (const NtRec *)mem_lock(h);
    info->size = r->size;
    info->mtime = r->mtime;
    info->flags = r->flags;
    info->nlink = r->nlink;
    gus_strlcpy(info->title, r->s, sizeof info->title);
    gus_strlcpy(info->tags, r->s + r->tags, sizeof info->tags);
    gus_strlcpy(info->name, r->s + r->name, sizeof info->name);
    memcpy(info->link, r->s + r->name + strlen(info->name) + 1,
           r->nlink * sizeof(u32));
    mem_unlock(h);
    return GE_OK;
}

int nt_str(const NtBook *b, u16 id, int what, char *buf, u16 size)
{
    const MemH h = id < b->top_id ? get_id(b, id).h : 0;
    const NtRec *r;
    const char *s;

    buf[0] = 0;
    if (h == 0)
        return GE_NOTFOUND;
    r = (const NtRec *)mem_lock(h);
    s = what == NT_S_TAGS ? r->s + r->tags : r->s;
    if (what == NT_S_NAME || (what == NT_S_TITLE && *s == 0))
        s = r->s + r->name;
    gus_strlcpy(buf, s, size);
    mem_unlock(h);
    return GE_OK;
}

int nt_flags(const NtBook *b, u16 id, u32 *mtime)
{
    const MemH h = id < b->top_id ? get_id(b, id).h : 0;
    const NtRec *r;
    int flags;

    if (h == 0)
        return -1;
    r = (const NtRec *)mem_lock(h);
    flags = r->flags;
    if (mtime != NULL)
        *mtime = r->mtime;
    mem_unlock(h);
    return flags;
}

int nt_path(const NtBook *b, u16 id, char *path, u16 size)
{
    char name[OS_NAME_MAX];
    const int rc = nt_str(b, id, NT_S_NAME, name, sizeof name);

    return rc == GE_OK ? os_path_join(path, size, b->dir, name) : rc;
}

static MemH make_rec(const NtInfo *info)
{
    const u16 title = (u16)(strlen(info->title) + 1);
    const u16 tags = (u16)(strlen(info->tags) + 1);
    const u16 name = (u16)(strlen(info->name) + 1);
    const u16 links = (u16)(info->nlink * sizeof(u32));
    const MemH h = mem_alloc((u16)(HEAD_SIZE + title + tags + name + links));
    NtRec *r;

    if (h == 0)
        return 0;
    r = (NtRec *)mem_lock(h);
    r->size = info->size;
    r->mtime = info->mtime;
    r->flags = info->flags;
    r->nlink = info->nlink;
    r->tags = (u8)title;
    r->name = (u8)(title + tags);
    memcpy(r->s, info->title, title);
    memcpy(r->s + r->tags, info->tags, tags);
    memcpy(r->s + r->name, info->name, name);
    memcpy(r->s + r->name + name, info->link, links);
    mem_unlock(h);
    return h;
}

/* ================= the order ================= */

/* Pinned notes first; then the latest, or by title. ids is locked. */
static int compare(const NtBook *b, const NtId *ids, u16 x, u16 y)
{
    const NtRec *p = (const NtRec *)mem_lock(ids[x].h);
    const NtRec *q = (const NtRec *)mem_lock(ids[y].h);
    int c = (q->flags & NTF_PIN) - (p->flags & NTF_PIN);

    if (c == 0 && b->sort == NT_BY_DATE)
        c = p->mtime > q->mtime ? -1 : p->mtime < q->mtime;
    if (c == 0)
        c = gus_stricmp(p->s, q->s);
    if (c == 0)
        c = strcmp(p->s + p->name, q->s + q->name);
    mem_unlock(ids[x].h);
    mem_unlock(ids[y].h);
    return c;
}

/* Puts note id into order. */
static void insert(NtBook *b, u16 id)
{
    const NtId *ids = (const NtId *)mem_lock(b->ids);
    u16 *o = (u16 *)mem_lock(b->order);
    u16 lo = 0, hi = b->n, mid;

    /* From the cache they come in order. */
    if (hi > 0 && compare(b, ids, o[hi - 1], id) < 0)
        lo = hi;
    while (lo < hi) {
        mid = (u16)((lo + hi) >> 1);
        if (compare(b, ids, o[mid], id) < 0)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    memmove(o + lo + 1, o + lo, (size_t)(b->n - lo) * sizeof *o);
    o[lo] = id;
    b->n++;
    b->low = GUS_MIN(b->low, lo);
    mem_unlock(b->order);
    mem_unlock(b->ids);
}

static void take_out(NtBook *b, u16 id)
{
    u16 *o = (u16 *)mem_lock(b->order), i;

    for (i = 0; i < b->n && o[i] != id; i++)
        ;
    if (i < b->n) {
        b->n--;
        memmove(o + i, o + i + 1, (size_t)(b->n - i) * sizeof *o);
        b->low = GUS_MIN(b->low, i);
    }
    mem_unlock(b->order);
}

/* The filter must look at all notes again. */
static void refilter(NtBook *b)
{
    b->tested = b->nview = 0;
    if (b->filter[0])
        b->low = 0;
}

void nt_sort(NtBook *b, int sort)
{
    u16 *o, i, n = b->n;

    if (b->sort == sort)
        return;
    b->sort = (u8)sort;
    b->dirty = 1;
    /* One after the other: n log n comparisons, and few when they are nearly
     * in order. */
    b->n = 0;
    for (i = 0; i < n; i++) {
        o = (u16 *)mem_lock(b->order);
        sort = o[i];
        mem_unlock(b->order);
        insert(b, (u16)sort);
    }
    refilter(b);
}

/* 1 if the cache would hold the same. */
static int same_rec(const NtBook *b, u16 id, const NtInfo *info)
{
    NtInfo old;

    return nt_get(b, id, &old) == GE_OK && old.size == info->size &&
           old.mtime == info->mtime && old.flags == info->flags &&
           old.nlink == info->nlink && strcmp(old.title, info->title) == 0 &&
           strcmp(old.tags, info->tags) == 0 &&
           memcmp(old.link, info->link, old.nlink * sizeof(u32)) == 0;
}

u16 nt_put(NtBook *b, const NtInfo *info)
{
    u16 id = nt_id_of(b, info->name);
    NtId e;

    if (id != NT_NONE && same_rec(b, id, info)) {
        e = get_id(b, id);
        e.seen = 1;
        set_id(b, id, &e);
        return id;
    }
    e.h = make_rec(info);
    e.hash = name_hash(info->name);
    e.seen = 1;
    e.hold = (u8)(id != NT_NONE ? get_id(b, id).hold & HIT : 0);
    if (e.h == 0)
        return NT_NONE;
    if (id != NT_NONE) {
        mem_free(get_id(b, id).h);
        take_out(b, id);
    } else {
        id = b->n == b->top_id ? b->top_id : 0;
        while (id < b->top_id && get_id(b, id).h != 0)
            id++;
        if (id == NT_MAX) {
            mem_free(e.h);
            b->full = 1;
            return NT_NONE;
        }
        if (id == b->top_id)
            b->top_id++;
    }
    set_id(b, id, &e);
    insert(b, id);
    refilter(b);
    b->dirty = 1;
    return id;
}

void nt_drop(NtBook *b, u16 id)
{
    NtId e = get_id(b, id);

    if (e.h == 0)
        return;
    mem_free(e.h);
    e.h = 0;
    set_id(b, id, &e);
    take_out(b, id);
    refilter(b);
    b->dirty = 1;
}

/* ================= the list ================= */

u16 nt_rows(const NtBook *b)
{
    return b->filter[0] ? b->nview : b->n;
}

u16 nt_row(const NtBook *b, u16 row)
{
    const MemH h = b->filter[0] ? b->view : b->order;
    u16 id;

    if (row >= nt_rows(b))
        return NT_NONE;
    id = ((const u16 *)mem_lock(h))[row];
    mem_unlock(h);
    return id;
}

u16 nt_row_of(const NtBook *b, u16 id)
{
    const MemH h = b->filter[0] ? b->view : b->order;
    const u16 *o = (const u16 *)mem_lock(h);
    const u16 n = nt_rows(b);
    u16 i;

    for (i = 0; i < n && o[i] != id; i++)
        ;
    mem_unlock(h);
    return i < n ? i : NT_NONE;
}

/* 1 if the word w[0..n) begins a tag. */
static int has_tag(const char *tags, const char *w, u16 n)
{
    for (; *tags; tags++) {
        if (gus_strnicmp(tags, w, n) == 0)
            return 1;
        while (*tags && *tags != ' ')
            tags++;
        if (*tags == 0)
            return 0;
    }
    return 0;
}

/* tags: the words that are none do not count. */
static int passes(const NtBook *b, const NtRec *r, int tags)
{
    const char *w = b->filter;
    char word[sizeof b->filter];
    u16 n;

    while (*w) {
        for (n = 0; w[n] && w[n] != ' '; n++)
            word[n] = w[n];
        word[n] = 0;
        w += n + (w[n] == ' ');
        if (word[0] == '#') {
            if (n > 1 && !has_tag(r->s + r->tags, word + 1, (u16)(n - 1)))
                return 0;
        } else if (n > 0 && !tags && gus_strstr(r->s, word, 1) == NULL &&
                   gus_strstr(r->s + r->tags, word, 1) == NULL) {
            return 0;
        }
    }
    return 1;
}

void nt_filter(NtBook *b, const char *text)
{
    NtId *e;
    u16 i;

    gus_strlcpy(b->filter, text, sizeof b->filter);
    b->texts = NT_T_NEW;
    if (b->nhit > 0) {
        b->nhit = 0;
        e = (NtId *)mem_lock(b->ids);
        for (i = 0; i < b->top_id; i++)
            e[i].hold &= HOLD;
        mem_unlock(b->ids);
    }
    b->low = 0;
    refilter(b);
}

static int does_pass(const NtBook *b, u16 id, int tags)
{
    const MemH h = get_id(b, id).h;
    const int yes = passes(b, (const NtRec *)mem_lock(h), tags);

    mem_unlock(h);
    return yes;
}

static void add_row(NtBook *b, u16 id)
{
    b->low = GUS_MIN(b->low, b->nview);
    ((u16 *)mem_lock(b->view))[b->nview++] = id;
    mem_unlock(b->view);
}

/* Shows a note to the filter. Behind the last come those found by text. */
static void test_next(NtBook *b)
{
    const u16 *o = (const u16 *)mem_lock(b->order);
    u16 i;

    if (does_pass(b, o[b->tested], 0))
        add_row(b, o[b->tested]);
    if (++b->tested == b->n && b->nhit > 0)
        for (i = 0; i < b->n; i++)
            if ((get_id(b, o[i]).hold & HIT) && !does_pass(b, o[i], 0))
                add_row(b, o[i]);
    mem_unlock(b->order);
}

int nt_hit(NtBook *b, const char *name)
{
    const u16 id = nt_id_of(b, name);
    NtId e;

    if (id == NT_NONE)
        return 0;
    e = get_id(b, id);
    if ((e.hold & HIT) || !does_pass(b, id, 1))
        return 0;
    e.hold |= HIT;
    set_id(b, id, &e);
    b->nhit++;
    if (b->tested < b->n || does_pass(b, id, 0))
        return 0;               /* its turn comes, or it is there */
    add_row(b, id);
    return 1;
}

int nt_filter_finish(NtBook *b)
{
    if (!b->filter[0] || b->tested >= b->n)
        return 0;
    while (b->tested < b->n)
        test_next(b);
    return 1;
}

u16 nt_linking(const NtBook *b, u32 hash, u16 from, u16 *id)
{
    const u16 *o = (const u16 *)mem_lock(b->order);
    const NtId *e = (const NtId *)mem_lock(b->ids);
    const NtRec *r;
    const char *link;
    u8 k;
    int found = 0;

    for (; from < b->n && !found; from++) {
        r = (const NtRec *)mem_lock(e[o[from]].h);
        if (r->nlink > 0) {
            link = r->s + r->name + strlen(r->s + r->name) + 1;
            for (k = 0; k < r->nlink && !found; k++, link += sizeof hash)
                found = memcmp(link, &hash, sizeof hash) == 0;
        }
        mem_unlock(e[o[from]].h);
        *id = o[from];
    }
    mem_unlock(b->ids);
    mem_unlock(b->order);
    return found ? (u16)(from - 1) : NT_NONE;
}

/* ================= the cache file ================= */

static int cache_path(const NtBook *b, char *buf, u16 size, int tmp)
{
    return os_path_join(buf, size, b->dir,
                        os_names_83() ? (tmp ? "INDEX.$$$" : "INDEX.DAT")
                                      : (tmp ? ".index.tmp" : ".index"));
}

static void close_cache(NtBook *b)
{
    if (b->f < 0)
        return;
    os_close(b->f);
    b->f = -1;
}

/* The next field of a line, or NULL. */
static char *field(char **p)
{
    char *s = *p, *tab;

    if (s == NULL)
        return NULL;
    tab = strchr(s, '\t');
    *p = tab != NULL ? tab + 1 : NULL;
    if (tab != NULL)
        *tab = 0;
    return s;
}

static int number(char **p, u32 *v)
{
    const char *s = field(p);

    *v = 0;
    if (s == NULL || *s == 0)
        return 0;
    for (; *s >= '0' && *s <= '9'; s++)
        *v = (*v << 3) + (*v << 1) + (u32)(*s - '0');
    return *s == 0;
}

/* Reads the hexadecimal digits of the links. */
static int links(const char *s, NtInfo *info)
{
    u32 v;
    u8 i;

    for (info->nlink = 0; *s; info->nlink++) {
        if (info->nlink == NT_LINKS)
            return 0;
        for (v = 0, i = 0; i < 8; i++, s++) {
            if (!gus_isxdigit(*s))
                return 0;
            v = v << 4 | (u32)(gus_isdigit(*s) ? *s - '0'
                                               : (*s | 0x20) - 'a' + 10);
        }
        info->link[info->nlink] = v;
    }
    return 1;
}

/* A line of the cache. 0 if it is none. */
static int parse(char *line, NtInfo *info)
{
    char *p = line;
    const char *name = field(&p), *title, *tags, *l;
    u32 flags;

    if (!number(&p, &info->size) || !number(&p, &info->mtime) ||
        !number(&p, &flags))
        return 0;
    title = field(&p);
    tags = field(&p);
    l = field(&p);
    if (l == NULL || p != NULL || *name == 0)
        return 0;
    info->flags = (u8)flags;
    return gus_strlcpy(info->name, name, OS_NAME_MAX) < OS_NAME_MAX &&
           gus_strlcpy(info->title, title, NT_TITLE) < NT_TITLE &&
           gus_strlcpy(info->tags, tags, NT_TAGS) < NT_TAGS &&
           links(l, info);
}

/* The next line of the cache, to be changed as the reader likes; NULL at the
 * end. Most are taken where they lie in the buffer. */
static char *next_line(NtBook *b)
{
    IoRd *r = &b->r;
    char *p = (char *)b->buf + r->pos, *lf;

    lf = (char *)memchr(p, '\n', (size_t)(r->len - r->pos));
    if (lf != NULL) {
        *lf = 0;
        r->pos = (u16)(r->pos + (lf - p) + 1);
        return p;
    }
    return io_get_line(r, b->line, sizeof b->line, NULL) >= 0 ? b->line : NULL;
}

/* Reads a line. Returns 0 at the end, or where the file is damaged. */
static int read_line(NtBook *b)
{
    char *line = next_line(b);
    NtId e;
    u16 id;

    if (line == NULL)
        return 0;
    if (line[0] == '%') {
        if (strncmp(line, "%end ", 5) == 0) {
            i32 n;

            b->dirty = b->other || gus_atoi(line + 5, &n) == 0 ||
                n != (i32)b->n;
            return 0;
        }
        /* Another version counts as none. */
        if (strncmp(line, HEAD, sizeof HEAD - 1) != 0)
            return 0;
        b->other = line[sizeof HEAD - 1] != '0' + b->sort;
        return 1;
    }
    if (!parse(line, &b->rec))
        return 0;
    id = nt_put(b, &b->rec);
    if (id == NT_NONE)
        return 0;
    e = get_id(b, id);
    e.seen = 0;                 /* that is for the directory to say */
    set_id(b, id, &e);
    return 1;
}

static int write_begin(NtBook *b)
{
    char tmp[GUS_PATH_MAX];
    int rc = cache_path(b, tmp, sizeof tmp, 1);

    if (rc != GE_OK)
        return rc;
    b->f = os_open(tmp, OS_WR | OS_CREATE | OS_TRUNC);
    if (b->f < 0) {
        rc = b->f;
        b->f = -1;
        return rc;
    }
    io_wr_file(&b->w, b->f, b->buf, NT_BUF);
    io_printf(&b->w, HEAD "%u\n", (unsigned)b->sort);
    b->at = 0;
    b->dirty = 0;               /* a change from now on sets it again */
    return GE_OK;
}

static void put_number(IoWr *w, u32 v)
{
    io_putc(w, '\t');
    io_put_u32(w, v);
}

/* Writes a note. Returns 0 after the last one. */
static int write_line(NtBook *b)
{
    IoWr *w = &b->w;
    u8 i;

    if (b->at == b->n)
        return 0;
    i = 0;
    if (nt_get(b, ((const u16 *)mem_lock(b->order))[b->at], &b->rec) == GE_OK) {
        io_puts(w, b->rec.name);
        put_number(w, b->rec.size);
        put_number(w, b->rec.mtime);
        put_number(w, b->rec.flags);
        io_putc(w, '\t');
        io_puts(w, b->rec.title);
        io_putc(w, '\t');
        io_puts(w, b->rec.tags);
        io_putc(w, '\t');
        for (; i < b->rec.nlink; i++)
            io_printf(w, "%08lx", (unsigned long)b->rec.link[i]);
        io_putc(w, '\n');
    }
    mem_unlock(b->order);
    b->at++;
    return 1;
}

int nt_book_known(const NtBook *b)
{
    OsStat st;

    return os_stat(b->dir, &st) == GE_OK && st.mtime == b->dir_time;
}

void nt_book_know(NtBook *b)
{
    OsStat st;

    if (os_stat(b->dir, &st) == GE_OK)
        b->dir_time = st.mtime;
}

static int write_end(NtBook *b)
{
    char tmp[GUS_PATH_MAX], path[GUS_PATH_MAX];
    const int known = nt_book_known(b);
    int rc;

    io_printf(&b->w, "%%end %u\n", (unsigned)b->n);
    rc = io_flush(&b->w);
    close_cache(b);
    cache_path(b, tmp, sizeof tmp, 1);
    cache_path(b, path, sizeof path, 0);
    if (rc == GE_OK && !b->dirty)
        rc = os_rename(tmp, path);
    else
        os_remove(tmp);
    if (known)
        nt_book_know(b);        /* no note was changed by this */
    return rc;
}

/* Gives up writing. */
static void write_stop(NtBook *b)
{
    char tmp[GUS_PATH_MAX];

    if (b->f < 0 || b->state != S_DONE)
        return;
    close_cache(b);
    if (cache_path(b, tmp, sizeof tmp, 1) == GE_OK)
        os_remove(tmp);
    b->dirty = 1;
}

int nt_book_save(NtBook *b)
{
    int rc;

    if (b->f < 0) {
        rc = write_begin(b);
        if (rc != GE_OK)
            return rc;
    }
    while (write_line(b))
        ;
    return write_end(b);
}

/* ================= the directory ================= */

static int same_file(const NtBook *b, u16 id, const OsStat *st)
{
    const MemH h = get_id(b, id).h;
    const NtRec *r = (const NtRec *)mem_lock(h);
    const int same = r->size == st->size && r->mtime == st->mtime;

    mem_unlock(h);
    return same;
}

/* Looks at an entry. Returns 0 after the last one. */
static int next_entry(NtBook *b)
{
    char path[GUS_PATH_MAX];
    OsDirEnt e;
    OsStat st;
    u16 id;
    NtId d;

    if (os_readdir_quick(&b->od, &e) != GE_OK)
        return 0;
    if (e.is_dir || e.name[0] == '.' ||
        gus_stricmp(os_path_ext(e.name), "gw") != 0)
        return 1;
    if (os_dir_stat(&b->od, e.name, &st) != GE_OK)
        return 1;
    id = nt_id_of(b, e.name);
    if (id != NT_NONE &&
        ((get_id(b, id).hold & HOLD) || same_file(b, id, &st))) {
        d = get_id(b, id);
        d.seen = 1;
        set_id(b, id, &d);
        return 1;
    }
    if (os_path_join(path, sizeof path, b->dir, e.name) != GE_OK)
        return 1;
    gus_strlcpy(b->rec.name, e.name, sizeof b->rec.name);
    b->rec.size = st.size;
    b->rec.mtime = st.mtime;
    if (nt_scan(path, &b->rec, b->buf) == GE_OK)
        nt_put(b, &b->rec);
    b->more = 1;                /* something to be shown */
    return 1;
}

static void open_dir(NtBook *b)
{
    OsStat st;
    NtId *e;
    u16 i;

    b->state = S_DONE;
    /* The time first: what changes from now on shows the next time. */
    if (os_stat(b->dir, &st) != GE_OK ||
        os_opendir(&b->od, b->dir) != GE_OK)
        return;
    b->dir_time = st.mtime;
    e = (NtId *)mem_lock(b->ids);
    for (i = 0; i < b->top_id; i++)
        e[i].seen = 0;
    mem_unlock(b->ids);
    b->dir_open = 1;
    b->state = S_DIR;
}

static void close_dir(NtBook *b)
{
    if (b->dir_open)
        os_closedir(&b->od);
    b->dir_open = 0;
}

static void drop_unseen(NtBook *b)
{
    u16 i;
    NtId e;

    for (i = 0; i < b->top_id; i++) {
        e = get_id(b, i);
        if (e.h != 0 && !e.seen)
            nt_drop(b, i);
    }
}

u16 nt_reread(NtBook *b, const char *name)
{
    char path[GUS_PATH_MAX];
    OsStat st;
    u8 *buf;
    int rc = os_path_join(path, sizeof path, b->dir, name);

    if (rc == GE_OK)
        rc = os_stat(path, &st);
    if (rc != GE_OK)
        return NT_NONE;
    gus_strlcpy(b->rec.name, name, sizeof b->rec.name);
    b->rec.size = st.size;
    b->rec.mtime = st.mtime;
    /* The buffer may be in use for the cache. */
    buf = (u8 *)mem_palloc(NT_BUF);
    if (buf == NULL)
        return nt_id_of(b, name);
    rc = nt_scan(path, &b->rec, buf);
    mem_pfree(buf);
    return rc == GE_OK ? nt_put(b, &b->rec) : NT_NONE;
}

static void set_hold(NtBook *b, u16 id, int on)
{
    NtId e;

    if (id == NT_NONE)
        return;
    e = get_id(b, id);
    e.hold = (u8)((e.hold & HIT) | (on ? HOLD : 0));
    set_id(b, id, &e);
}

u16 nt_pending(NtBook *b, const char *name, const TxDoc *d)
{
    u16 id;

    nt_scan_text(d, &b->rec);
    gus_strlcpy(b->rec.name, name, sizeof b->rec.name);
    b->rec.size = 0;            /* no note has that: if the cache gets it the
                                 * file is read again */
    b->rec.mtime = os_time();
    id = nt_put(b, &b->rec);
    set_hold(b, id, 1);
    return id;
}

void nt_complete(NtBook *b, const char *name, int done)
{
    char path[GUS_PATH_MAX];
    const u16 id = nt_id_of(b, name);
    OsStat st;

    set_hold(b, id, 0);
    if (!done || os_path_join(path, sizeof path, b->dir, name) != GE_OK ||
        os_stat(path, &st) != GE_OK || nt_get(b, id, &b->rec) != GE_OK)
        return;
    if (b->rec.size != 0) {        /* another session has read the old file */
        nt_reread(b, name);
        return;
    }
    b->rec.size = st.size;
    b->rec.mtime = st.mtime;
    nt_put(b, &b->rec);
}

/* ================= opening, idle work ================= */

int nt_book_open(NtBook *b, const char *dir, int sort)
{
    char path[GUS_PATH_MAX];

    memset(b, 0, sizeof *b);
    b->f = -1;
    b->sort = (u8)sort;
    gus_strlcpy(b->dir, dir, sizeof b->dir);
    b->ids = mem_alloc((u16)(NT_MAX * sizeof(NtId)));
    b->order = mem_alloc((u16)(NT_MAX * sizeof(u16)));
    b->view = mem_alloc((u16)(NT_MAX * sizeof(u16)));
    b->buf = (u8 *)mem_palloc(NT_BUF);
    if (b->ids == 0 || b->order == 0 || b->view == 0 || b->buf == NULL) {
        nt_book_close(b);
        return GE_NOMEM;
    }
    b->state = S_OPEN;
    b->dirty = 1;               /* until all of it was read */
    if (cache_path(b, path, sizeof path, 0) == GE_OK) {
        b->f = os_open(path, OS_RD | OS_PLAIN);
        if (b->f < 0) {
            b->f = -1;
        } else {
            io_rd_file(&b->r, b->f, b->buf, NT_BUF);
            b->r.whole = 1;
            b->state = S_CACHE;
        }
    }
    return GE_OK;
}

void nt_book_close(NtBook *b)
{
    u16 i;

    write_stop(b);
    close_cache(b);
    close_dir(b);
    if (b->ids != 0)
        for (i = 0; i < b->top_id; i++)
            mem_free(get_id(b, i).h);
    mem_free(b->ids);
    mem_free(b->order);
    mem_free(b->view);
    mem_pfree(b->buf);
    b->buf = NULL;
    b->ids = b->order = b->view = 0;
    b->n = b->nview = b->top_id = 0;
    b->state = S_DONE;
}

int nt_book_loading(const NtBook *b)
{
    return b->state != S_DONE;
}

void nt_book_refresh(NtBook *b, int must)
{
    if (b->state != S_DONE || (!must && nt_book_known(b)))
        return;
    write_stop(b);
    b->state = S_OPEN;
}

/* One step of reading. */
static void step(NtBook *b)
{
    switch (b->state) {
    case S_CACHE:
        b->more = 1;
        if (!read_line(b)) {
            close_cache(b);
            b->state = S_OPEN;
        }
        break;
    case S_OPEN:
        open_dir(b);
        break;
    case S_DIR:
        if (!next_entry(b)) {
            close_dir(b);
            b->state = S_GONE;
        }
        break;
    case S_GONE:
        b->more = 1;
        drop_unseen(b);
        b->state = S_DONE;
        break;
    }
}

int nt_book_slice(NtBook *b, u16 ms)
{
    const u32 t0 = os_ticks();
    u8 k;

    b->more = 0;
    do {
        if (b->filter[0] && b->tested < b->n) {
            b->more = 1;
            for (k = 0; k < 16 && b->tested < b->n; k++)
                test_next(b);
        } else if (b->state != S_DONE) {
            /* Of the cache several lines between looks at the clock. */
            for (k = 0; k < 8; k++) {
                step(b);
                if (b->state != S_CACHE)
                    break;
            }
        } else if (b->f >= 0) {
            for (k = 0; k < 4; k++)
                if (!write_line(b)) {
                    write_end(b);
                    break;
                }
        } else if (b->dirty && !b->wait) {
            if (write_begin(b) != GE_OK)
                b->dirty = 0;           /* then it stays as it is */
        } else {
            return b->more ? NT_CHANGED : 0;
        }
    } while (os_ticks() - t0 < ms);
    return NT_MORE | (b->more ? NT_CHANGED : 0);
}

int nt_book_busy(const NtBook *b)
{
    return b->state != S_DONE || b->f >= 0 || (b->dirty && !b->wait) ||
           (b->filter[0] && b->tested < b->n);
}

void nt_book_finish(NtBook *b)
{
    while (b->state != S_DONE || (b->filter[0] && b->tested < b->n))
        nt_book_slice(b, 1000);
}
