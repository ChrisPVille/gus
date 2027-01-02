/* dkpane.c -- the listing of a file manager pane: reading a directory in
 * slices, order, tags, the tree. No screen output here.
 *
 * An entry in the block: size, time (4 bytes each), local date (2, see
 * dk_pane_date), flags, depth, where the extension begins in the name, name
 * with its NUL.
 */
#include "gus.h"
#include "guscore.h"
#include "desk_int.h"
#include <string.h>

#define E_MTIME 4
#define E_DATE 8
#define E_FLAGS 10
#define E_DEPTH 11
#define E_EXT 12
#define E_NAME 13
#define FIRST_CAP 2048
#define NEAR_SECS (7 * 86400UL)
#define FIRST_MS 100            /* read before anything is shown */

/* gus_tolower as a table: ordering 1,000 names compares 100,000 letters. */
static u8 fold[256];

/* ================= the blocks ================= */

int dk_pane_init(DkPane *p)
{
    int i;

    for (i = 0; i < 256; i++)
        fold[i] = (u8)i;
    for (i = 'A'; i <= 'Z'; i++)
        fold[i] = (u8)gus_tolower(i);
    memset(p, 0, sizeof *p);
    p->rows = 1;
    p->cap = FIRST_CAP;
    p->ents = mem_alloc(FIRST_CAP);
    p->index = mem_alloc(DK_MAX * sizeof(u16));
    if (p->ents == 0 || p->index == 0) {
        dk_pane_free(p);
        return GE_NOMEM;
    }
    return GE_OK;
}

/* Ends the reading. The directory stays open while sizes are missing. */
static void stop(DkPane *p)
{
    if (p->od.impl != NULL && p->parts == 0)
        os_closedir(&p->od);
    p->reading = 0;
}

void dk_pane_free(DkPane *p)
{
    p->parts = 0;
    stop(p);
    mem_free(p->ents);
    mem_free(p->index);
    p->ents = p->index = 0;
}

static void clear(DkPane *p)
{
    p->parts = 0;
    stop(p);
    p->used = p->count = p->ntag = 0;
    p->resort = 0;
    p->cur = p->top = 0;
    p->more = p->anchored = 0;
    p->low = 0;
    p->want[0] = p->goal[0] = 0;
}

static void unpack(const u8 *b, DkEnt *e)
{
    e->size = gus_get32(b);
    e->mtime = gus_get32(b + E_MTIME);
    e->flags = b[E_FLAGS];
    e->depth = b[E_DEPTH];
    gus_strlcpy(e->name, (const char *)b + E_NAME, sizeof e->name);
}

/* Offset of entry i. */
static u16 offset(const DkPane *p, u16 i)
{
    u16 at = ((const u16 *)mem_lock(p->index))[i];

    mem_unlock(p->index);
    return at;
}

void dk_pane_get(const DkPane *p, u16 i, DkEnt *e)
{
    u16 at;

    if (i >= p->count) {
        memset(e, 0, sizeof *e);
        return;
    }
    at = offset(p, i);
    unpack((const u8 *)mem_lock(p->ents) + at, e);
    mem_unlock(p->ents);
}

static u8 get_byte(const DkPane *p, u16 i, int field)
{
    u16 at = offset(p, i);
    u8 v = ((const u8 *)mem_lock(p->ents))[at + field];

    mem_unlock(p->ents);
    return v;
}

static void set_flags(DkPane *p, u16 i, u8 clear_bits, u8 set_bits)
{
    u16 at = offset(p, i);
    u8 *b = (u8 *)mem_lock(p->ents) + at + E_FLAGS;

    *b = (u8)((*b & ~clear_bits) | set_bits);
    mem_unlock(p->ents);
}

/* os_tz_offset(), which takes as long as painting a line. Two changes of
 * the clocks are never within a week, so between two times that near to each
 * other with the same offset it is the same, too. */
static i32 tz_offset(u32 t)
{
    static u32 lo = 1, hi;      /* the offset is known from lo to hi */
    static i32 off;
    i32 o;

    if (t >= lo && t <= hi)
        return off;
    o = os_tz_offset(t);
    if (lo <= hi && o == off && t < lo && lo - t < NEAR_SECS) {
        lo = t;
    } else if (lo <= hi && o == off && t > hi && t - hi < NEAR_SECS) {
        hi = t;
    } else {
        lo = hi = t;
        off = o;
    }
    return o;
}

/* The time zone makes this slow, so it is worked out once for an entry, when
 * it is shown first, and kept as DOS does: year - 1980, month, day in 7, 4
 * and 5 bits. */
void dk_pane_date(DkPane *p, u16 i, GusDate *d)
{
    u16 at = offset(p, i), v;
    u8 *b = (u8 *)mem_lock(p->ents) + at;
    u32 t = gus_get32(b + E_MTIME);

    v = gus_get16(b + E_DATE);
    mem_unlock(p->ents);
    if (v == 0) {
        gus_date_from_time(t + (u32)tz_offset(t), d);
        v = (u16)(GUS_MAX(d->year - 1980, 0) << 9 | d->month << 5 | d->day);
        b = (u8 *)mem_lock(p->ents) + at;
        gus_put16(b + E_DATE, v);
        mem_unlock(p->ents);
    }
    d->year = (i16)((v >> 9) + 1980);
    d->month = (u8)(v >> 5 & 15);
    d->day = (u8)(v & 31);
}

/* ================= order ================= */

static int compare_names(const u8 *a, const u8 *b)
{
    while (fold[*a] == fold[*b] && *a) {
        a++;
        b++;
    }
    return (int)fold[*a] - (int)fold[*b];
}

static int by_number(u32 a, u32 b)
{
    return a > b ? -1 : a < b;
}

/* ".." first, then directories, then files in the order asked for; what is
 * equal goes by name. */
static int compare(const u8 *a, const u8 *b, int mode)
{
    const u8 *s = a + E_NAME, *t = b + E_NAME;
    u8 fa = (u8)(a[E_FLAGS] & (DKF_DIR | DKF_UP));
    u8 fb = (u8)(b[E_FLAGS] & (DKF_DIR | DKF_UP));
    int d = 0;

    if (fa != fb)
        return fa > fb ? -1 : 1;
    if (mode == DK_BY_DATE)
        d = by_number(gus_get32(a + E_MTIME), gus_get32(b + E_MTIME));
    else if (fa == 0 && mode == DK_BY_SIZE)
        d = by_number(gus_get32(a), gus_get32(b));
    else if (fa == 0 && mode == DK_BY_EXT)
        d = compare_names(s + a[E_EXT], t + b[E_EXT]);
    if (d == 0)
        d = compare_names(s, t);
    return d ? d : strcmp((const char *)s, (const char *)t);
}

/* Place for the entry at b among those from lo to hi, which are in order. */
static u16 place(const u8 *base, const u16 *ix, u16 lo, u16 hi, const u8 *b,
                 int mode)
{
    u16 mid;

    while (lo < hi) {
        mid = (u16)((lo + hi) >> 1);
        if (compare(b, base + ix[mid], mode) < 0)
            hi = mid;
        else
            lo = (u16)(mid + 1);
    }
    return lo;
}

static void move_index(u16 *to, const u16 *from, u16 n)
{
    memmove(to, from, (u16)(n * sizeof(u16)));
}

/* 1 if the order needs more than the names. */
static int by_details(int mode)
{
    return mode == DK_BY_SIZE || mode == DK_BY_DATE;
}

void dk_pane_sort(DkPane *p, int mode)
{
    const u8 *base;
    u16 *ix, at, cur, i, k;

    p->resort = 0;
    if (p->tree || p->count == 0) {
        p->sort = (u8)mode;
        return;
    }
    dk_pane_finish(p);
    p->sort = (u8)mode;
    if (p->parts != 0 && by_details(mode)) {
        p->resort = 1;
        return;
    }
    base = (const u8 *)mem_lock(p->ents);
    ix = (u16 *)mem_lock(p->index);
    cur = ix[p->cur];
    /* By insertion: comparing costs far more here than moving, and this
     * takes about half the comparisons of gus_sort. */
    for (i = 1; i < p->count; i++) {
        at = ix[i];
        k = place(base, ix, 0, i, base + at, mode);
        move_index(ix + k + 1, ix + k, (u16)(i - k));
        ix[k] = at;
    }
    for (i = 0; ix[i] != cur; i++)
        ;
    mem_unlock(p->index);
    mem_unlock(p->ents);
    p->cur = i;
    dk_pane_fit(p);
}

/* ================= adding entries ================= */

/* Makes room for n more bytes. */
static int room(DkPane *p, u16 n)
{
    u16 cap = p->cap;

    if (p->count == DK_MAX || n > MEM_BLOCK_MAX - p->used)
        return 0;
    while (cap < p->used + n)
        cap = (u16)(cap > MEM_BLOCK_MAX / 2 ? MEM_BLOCK_MAX : cap * 2);
    if (cap != p->cap && mem_resize(p->ents, cap) != GE_OK)
        return 0;
    p->cap = cap;
    return 1;
}

/* Puts an entry in its place among those from lo to hi. */
static void insert(DkPane *p, const DkEnt *e)
{
    u16 len = (u16)(strlen(e->name) + 1), n = (u16)(E_NAME + len);
    const char *ext = os_path_ext(e->name);
    u8 *base, *b;
    u16 *ix, lo;

    if (!room(p, n)) {
        p->more = 1;
        return;
    }
    base = (u8 *)mem_lock(p->ents);
    ix = (u16 *)mem_lock(p->index);
    b = base + p->used;
    gus_put32(b, e->size);
    gus_put32(b + E_MTIME, e->mtime);
    b[E_DATE] = b[E_DATE + 1] = 0;
    b[E_FLAGS] = e->flags;
    b[E_DEPTH] = e->depth;
    b[E_EXT] = (u8)(*ext ? ext - e->name : (int)len - 1);
    memcpy(b + E_NAME, e->name, len);
    lo = place(base, ix, p->lo, p->hi, b, p->tree ? DK_BY_NAME : p->sort);
    move_index(ix + lo + 1, ix + lo, (u16)(p->count - lo));
    ix[lo] = p->used;
    mem_unlock(p->index);
    mem_unlock(p->ents);
    p->used = (u16)(p->used + n);
    p->count++;
    p->hi++;
    if (e->flags & DKF_PART)
        p->parts++;
    p->low = GUS_MIN(p->low, lo);
    if (p->want[0] && (os_names_83() ? gus_stricmp(p->want, e->name)
                                     : strcmp(p->want, e->name)) == 0) {
        p->low = GUS_MIN(p->low, p->cur);
        p->cur = lo;
        p->want[0] = 0;
        p->anchored = 1;
    } else if (p->anchored && lo <= p->cur && p->count > 1) {
        p->cur++;
    }
}

/* ================= reading ================= */

/* 1 if ms have passed since start. Reading the clock takes the CMMC-68 a
 * millisecond, a third of what an entry does, so it looks every fourth time
 * only. */
static int time_over(u8 *count, u32 start, u16 ms)
{
    return (++*count & 3) == 0 && os_ticks() - start >= ms;
}

static void next_level(DkPane *p);

int dk_pane_slice(DkPane *p, u16 ms)
{
    OsDirEnt de;
    DkEnt e;
    const u32 start = os_ticks();
    u8 count = 0;
    /* The tree shows names only. */
    const int quick = p->tree || !by_details(p->sort);

    while (p->reading && !time_over(&count, start, ms)) {
        if (p->more || (quick ? os_readdir_quick(&p->od, &de)
                              : os_readdir(&p->od, &de)) != GE_OK) {
            stop(p);
            if (p->tree)
                next_level(p);
            else if (p->want[0])
                p->cur = p->instead;
            p->want[0] = 0;
            dk_pane_fit(p);
            continue;
        }
        if ((de.name[0] == '.' && !p->hidden) || (p->tree && !de.is_dir))
            continue;
        e.size = de.size;
        e.mtime = de.mtime;
        e.flags = (u8)((de.is_dir ? DKF_DIR : 0) |
                       (de.partial && !p->tree ? DKF_PART : 0));
        e.depth = p->level;
        gus_strlcpy(e.name, de.name, sizeof e.name);
        insert(p, &e);
    }
    return p->reading;
}

void dk_pane_finish(DkPane *p)
{
    while (dk_pane_slice(p, 1000))
        ;
}

/* Asks for size and time of entry i. */
static void complete(DkPane *p, u16 i)
{
    OsStat st;
    DkEnt e;
    u8 *b;

    /* One that has gone meanwhile stays, as empty, until the next reading. */
    dk_pane_get(p, i, &e);
    if (os_dir_stat(&p->od, e.name, &st) != GE_OK)
        st.size = st.mtime = 0;
    b = (u8 *)mem_lock(p->ents) + offset(p, i);
    gus_put32(b, st.size);
    gus_put32(b + E_MTIME, st.mtime);
    mem_unlock(p->ents);
    set_flags(p, i, DKF_PART, 0);
    if (--p->parts == 0)
        stop(p);
}

/* The first entry from i on that is not complete, or p->count. */
static u16 next_part(const DkPane *p, u16 i)
{
    const u8 *b = (const u8 *)mem_lock(p->ents) + E_FLAGS;
    const u16 *ix = (const u16 *)mem_lock(p->index);

    while (i < p->count && !(b[ix[i]] & DKF_PART))
        i++;
    mem_unlock(p->index);
    mem_unlock(p->ents);
    return i;
}

int dk_pane_details(DkPane *p, u16 ms, u16 *first)
{
    const u32 start = os_ticks();
    const u16 end = (u16)GUS_MIN((u32)p->top + p->rows, (u32)p->count);
    u16 i = p->top;
    u8 count = 0;
    int n = 0;

    *first = 0;
    while (p->parts != 0 && !p->reading && !time_over(&count, start, ms)) {
        i = next_part(p, i);
        if (i == p->count) {
            i = 0;              /* those above the rows shown */
            continue;
        }
        complete(p, i);
        if (i >= p->top && i < end) {
            if (n++ == 0)
                *first = (u16)(i - p->top);
            /* From the first to this one, though some were known. */
            n = (int)(i - p->top - *first) + 1;
        }
    }
    if (p->parts == 0 && p->resort) {
        dk_pane_sort(p, p->sort);
        *first = 0;
        n = (int)p->rows;
    }
    return n;
}

int dk_pane_unseen(DkPane *p)
{
    const u16 end = (u16)GUS_MIN((u32)p->top + p->rows, (u32)p->count);
    u16 i;

    if (p->tree || p->reading)
        return -1;
    for (i = p->top; i < end; i++)
        if (!(get_byte(p, i, E_FLAGS) & (DKF_DIR | DKF_SEEN))) {
            set_flags(p, i, 0, DKF_SEEN);
            return (int)i;
        }
    return -1;
}

int dk_pane_again(DkPane *p, const char *name)
{
    const u16 end = (u16)GUS_MIN((u32)p->top + p->rows, (u32)p->count);
    char path[GUS_PATH_MAX];
    OsStat st;
    DkEnt e;
    u8 *b;
    u16 i;

    for (i = p->top; i < end; i++) {
        dk_pane_get(p, i, &e);
        if (strcmp(e.name, name) != 0)
            continue;
        if (dk_pane_path(p, i, path, sizeof path) != GE_OK ||
            os_stat(path, &st) != GE_OK)
            break;
        b = (u8 *)mem_lock(p->ents) + offset(p, i);
        gus_put32(b, st.size);
        gus_put32(b + E_MTIME, st.mtime);
        mem_unlock(p->ents);
        return (int)(i - p->top);
    }
    return -1;
}

/* Name of the entry highlighted, "" if there is none. */
static void current_name(const DkPane *p, char *buf, u16 size)
{
    DkEnt e;

    dk_pane_get(p, p->cur, &e);
    gus_strlcpy(buf, e.name, size);
}

/* As dk_pane_list; `instead` is highlighted if there is no `want`. */
static int list(DkPane *p, const char *dir, const char *want, u16 instead)
{
    /* The one in the pane stays if this cannot be opened. */
    OsDir *od = (OsDir *)mem_palloc(sizeof *od);
    DkEnt up;
    int r = od == NULL ? GE_NOMEM : os_opendir(od, dir);

    if (r != GE_OK) {
        mem_pfree(od);
        return r;
    }
    if (dir != p->dir)
        gus_strlcpy(p->dir, dir, sizeof p->dir);
    clear(p);
    p->tree = 0;
    p->od = *od;
    mem_pfree(od);
    p->reading = 1;
    p->level = 0;
    p->lo = p->hi = 0;
    if (!dk_is_root(p->dir)) {
        memset(&up, 0, sizeof up);
        up.flags = DKF_DIR | DKF_UP;
        gus_strlcpy(up.name, "..", sizeof up.name);
        insert(p, &up);
    }
    if (want != NULL)
        gus_strlcpy(p->want, want, sizeof p->want);
    p->instead = instead;
    dk_pane_slice(p, FIRST_MS);
    dk_pane_fit(p);
    return GE_OK;
}

int dk_pane_list(DkPane *p, const char *dir, const char *want)
{
    return list(p, dir, want, 0);
}

int dk_pane_copy(DkPane *p, const DkPane *from)
{
    const u16 n = (u16)(from->count * sizeof(u16));

    if (from->reading || from->resort || from->tree || from->ntag ||
        from->hidden != p->hidden || from->sort != p->sort ||
        (from->cap != p->cap && mem_resize(p->ents, from->cap) != GE_OK))
        return 0;
    clear(p);
    if (from->parts != 0 && os_opendir(&p->od, from->dir) != GE_OK)
        return 0;
    p->parts = from->parts;
    p->tree = 0;
    p->cap = from->cap;
    gus_strlcpy(p->dir, from->dir, sizeof p->dir);
    memcpy(mem_lock(p->ents), mem_lock(from->ents), from->used);
    mem_unlock(from->ents);
    mem_unlock(p->ents);
    memcpy(mem_lock(p->index), mem_lock(from->index), n);
    mem_unlock(from->index);
    mem_unlock(p->index);
    p->used = from->used;
    p->count = from->count;
    p->lo = from->lo;
    p->hi = from->hi;
    p->more = from->more;
    dk_pane_fit(p);
    return 1;
}

int dk_pane_refresh(DkPane *p, const char *want)
{
    char name[OS_NAME_MAX], dir[GUS_PATH_MAX];
    u16 top = p->top;
    int r;

    if (p->tree) {
        r = dk_pane_path(p, p->cur, dir, sizeof dir);
        return r == GE_OK ? dk_pane_tree(p, dir) : r;
    }
    if (want == NULL) {
        current_name(p, name, sizeof name);
        want = name;
    }
    r = list(p, p->dir, want, p->cur);
    if (r != GE_OK)
        return r;
    p->top = top;
    dk_pane_fit(p);
    return GE_OK;
}

/* ================= places ================= */

int dk_pane_fit(DkPane *p)
{
    u16 top = p->top, last;

    if (p->cur >= p->count)
        p->cur = (u16)(p->count ? p->count - 1 : 0);
    last = (u16)(p->count > p->rows ? p->count - p->rows : 0);
    if (p->cur < p->top)
        p->top = p->cur;
    else if (p->cur >= p->top + p->rows)
        p->top = (u16)(p->cur - p->rows + 1);
    if (p->top > last)
        p->top = last;
    return top != p->top;
}

int dk_pane_go(DkPane *p, i32 row)
{
    if (row >= (i32)p->count)
        row = (i32)p->count - 1;
    p->cur = (u16)GUS_MAX(row, 0);
    p->anchored = 1;
    p->want[0] = 0;
    return dk_pane_fit(p);
}

void dk_pane_tag(DkPane *p, u16 i, int on)
{
    u8 f;

    if (i >= p->count)
        return;
    f = get_byte(p, i, E_FLAGS);
    if ((f & DKF_UP) || p->tree || ((f & DKF_TAG) != 0) == (on != 0))
        return;
    set_flags(p, i, DKF_TAG, (u8)(on ? DKF_TAG : 0));
    p->ntag = (u16)(on ? p->ntag + 1 : p->ntag - 1);
}

int dk_pane_find(const DkPane *p, const char *prefix, u16 from)
{
    const u8 *b = (const u8 *)mem_lock(p->ents);
    const u16 *ix = (const u16 *)mem_lock(p->index);
    u16 n = (u16)strlen(prefix), i, k = from;
    int found = -1;

    for (i = 0; i < p->count && found < 0; i++, k++) {
        if (k >= p->count)
            k = 0;
        if (!(b[ix[k] + E_FLAGS] & DKF_UP) &&
            gus_strnicmp((const char *)b + ix[k] + E_NAME, prefix, n) == 0)
            found = (int)k;
    }
    mem_unlock(p->index);
    mem_unlock(p->ents);
    return found;
}

/* ================= the tree ================= */

u16 dk_pane_parent(const DkPane *p, u16 i)
{
    u8 d;
    u16 k = i;

    if (i >= p->count || (d = get_byte(p, i, E_DEPTH)) == 0)
        return i;
    while (k > 0 && get_byte(p, k, E_DEPTH) >= d)
        k--;
    return k;
}

int dk_pane_path(const DkPane *p, u16 i, char *buf, u16 size)
{
    u16 way[DK_DEPTH + 1];
    int n = 0, r = GE_OK;
    DkEnt e;

    if (i >= p->count)
        return GE_NOTFOUND;
    if (!p->tree) {
        dk_pane_get(p, i, &e);
        if (!(e.flags & DKF_UP))
            return os_path_join(buf, size, p->dir, e.name);
        if (gus_strlcpy(buf, p->dir, size) >= size)
            return GE_TOOBIG;
        dk_cut_last(buf);
        return GE_OK;
    }
    for (; i > 0 && n <= DK_DEPTH; i = dk_pane_parent(p, i))
        way[n++] = i;
    if (gus_strlcpy(buf, p->dir, size) >= size)
        return GE_TOOBIG;
    while (n > 0 && r == GE_OK) {
        dk_pane_get(p, way[--n], &e);
        r = os_path_join(buf, size, buf, e.name);
    }
    return r;
}

int dk_pane_dir(const DkPane *p, char *buf, u16 size)
{
    if (p->tree)
        return dk_pane_path(p, p->cur, buf, size);
    return gus_strlcpy(buf, p->dir, size) < size ? GE_OK : GE_TOOBIG;
}

/* First entry after the branch of i. */
static u16 branch_end(const DkPane *p, u16 i)
{
    u8 d = get_byte(p, i, E_DEPTH);

    for (i++; i < p->count && get_byte(p, i, E_DEPTH) > d; i++)
        ;
    return i;
}

/* Starts reading the directory of entry i. */
static int open_branch(DkPane *p, u16 i)
{
    char path[GUS_PATH_MAX];
    u8 d = get_byte(p, i, E_DEPTH);
    int r;

    if (d >= DK_DEPTH)
        return GE_TOOBIG;
    r = dk_pane_path(p, i, path, sizeof path);
    if (r == GE_OK)
        r = os_opendir(&p->od, path);
    if (r != GE_OK)
        return r;
    set_flags(p, i, 0, DKF_OPEN);
    p->reading = 1;
    p->level = (u8)(d + 1);
    p->lo = p->hi = (u16)(i + 1);
    return GE_OK;
}

/* A directory was read: goes one step further on the way to the goal. */
static void next_level(DkPane *p)
{
    char name[OS_NAME_MAX];
    DkEnt e;
    u16 n, i;

    if (p->goal[0] == 0)
        return;
    for (n = 0; p->goal[n] && p->goal[n] != '/'; n++)
        ;
    if (n >= sizeof name) {
        p->goal[0] = 0;
        return;
    }
    memcpy(name, p->goal, n);
    name[n] = 0;
    n = (u16)(n + (p->goal[n] == '/'));
    memmove(p->goal, p->goal + n, strlen(p->goal + n) + 1);
    for (i = p->lo; i < p->hi; i++) {
        dk_pane_get(p, i, &e);
        if (os_names_83() ? gus_stricmp(e.name, name) == 0
                          : strcmp(e.name, name) == 0)
            break;
    }
    if (i == p->hi) {
        p->goal[0] = 0;         /* a hidden directory */
        return;
    }
    p->cur = i;
    if (p->goal[0] && open_branch(p, i) != GE_OK)
        p->goal[0] = 0;
}

int dk_pane_tree(DkPane *p, const char *dir)
{
    char root[GUS_PATH_MAX];
    DkEnt e;
    u16 n;
    int r;

    gus_strlcpy(root, dir, sizeof root);
    while (dk_cut_last(root) != NULL)
        ;
    n = (u16)strlen(root);
    clear(p);
    /* dir may be p->dir. */
    memmove(p->goal, dir + n, strlen(dir + n) + 1);
    gus_strlcpy(p->dir, root, sizeof p->dir);
    p->tree = 1;
    memset(&e, 0, sizeof e);
    e.flags = DKF_DIR;
    gus_strlcpy(e.name, root, sizeof e.name);
    p->lo = p->hi = 0;
    insert(p, &e);
    r = open_branch(p, 0);
    dk_pane_slice(p, FIRST_MS);
    p->anchored = 1;
    dk_pane_fit(p);
    return r;
}

int dk_pane_expand(DkPane *p, u16 i)
{
    int r;

    dk_pane_finish(p);
    if (!p->tree || i >= p->count || (get_byte(p, i, E_FLAGS) & DKF_OPEN))
        return GE_OK;
    p->anchored = 1;
    p->more = 0;
    r = open_branch(p, i);
    if (r == GE_OK) {
        dk_pane_slice(p, FIRST_MS);
        /* Show as much of the branch as there is room for. */
        if (p->hi > p->top + p->rows)
            p->top = (u16)GUS_MIN(p->hi - p->rows, (int)i);
    }
    dk_pane_fit(p);
    return r;
}

/* Copies the entries in use to a new block, so that branches opened and
 * closed many times do not fill it. Without memory they stay. */
static void compact(DkPane *p)
{
    MemH h = mem_alloc(p->cap);
    const u8 *from;
    u8 *to;
    u16 *ix, i, n, used = 0;

    if (h == 0)
        return;
    from = (const u8 *)mem_lock(p->ents);
    to = (u8 *)mem_lock(h);
    ix = (u16 *)mem_lock(p->index);
    for (i = 0; i < p->count; i++) {
        n = (u16)(E_NAME + 1 +
                  strlen((const char *)from + ix[i] + E_NAME));
        memcpy(to + used, from + ix[i], n);
        ix[i] = used;
        used = (u16)(used + n);
    }
    mem_unlock(p->index);
    mem_unlock(h);
    mem_unlock(p->ents);
    mem_free(p->ents);
    p->ents = h;
    p->used = used;
}

void dk_pane_collapse(DkPane *p, u16 i)
{
    u16 end, *ix;

    dk_pane_finish(p);
    if (!p->tree || i >= p->count || !(get_byte(p, i, E_FLAGS) & DKF_OPEN))
        return;
    end = branch_end(p, i);
    ix = (u16 *)mem_lock(p->index);
    move_index(ix + i + 1, ix + end, (u16)(p->count - end));
    mem_unlock(p->index);
    if (p->cur >= end)
        p->cur = (u16)(p->cur - (end - i - 1));
    else if (p->cur > i)
        p->cur = i;
    p->count = (u16)(p->count - (end - i - 1));
    p->more = 0;
    set_flags(p, i, DKF_OPEN, 0);
    compact(p);
    dk_pane_fit(p);
}
