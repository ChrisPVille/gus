/* appclipf.c -- the clipboard: clips in files (docs/formats/gcb.md).
 *
 * <config>/clip/NNNNNNNN.gcb, one file a clip, numbered as they were made. A
 * file is written as .tmp and renamed when it is complete, so that another
 * session never meets a part of one. */
#include "clip_int.h"
#include <string.h>

#define HEAD 118U

/* The file of a number; its directory for 0. GE_UNSUPPORTED: none is used. */
static int path_of(char *buf, u16 size, u32 number, int tmp)
{
    char name[16];
    u16 n;
    int rc;

    if (!clip_st->open)
        return GE_UNSUPPORTED;
    rc = os_dir_config(buf, size);
    n = (u16)strlen(buf);
    if (rc != GE_OK || n + 20 > size)
        return rc != GE_OK ? rc : GE_TOOBIG;
    gus_strlcat(buf, "/clip", size);
    if (number == 0)
        return GE_OK;
    gus_fmt(name, sizeof name, "/%08lu.%s", number, tmp ? "tmp" : "gcb");
    gus_strlcat(buf, name, size);
    return GE_OK;
}

/* ================= the header ================= */

static void put_head(const Clip *c, u8 *h)
{
    int k;

    memset(h, 0, HEAD);
    memcpy(h, "GUSC", 4);
    h[4] = 1;
    h[5] = c->forms;
    gus_put16(h + 6, HEAD);
    gus_put32(h + 8, c->time);
    for (k = 0; k < CLIP_FORMS; k++) {
        gus_put32(h + 12 + 8 * k, c->at[k]);
        gus_put32(h + 16 + 8 * k, c->len[k]);
    }
    memcpy(h + 44, c->from, 8);
    memcpy(h + 52, c->first, CLIP_FIRST);
    gus_put32(h + 112, c->size);
    gus_put16(h + 116, gus_crc16(0xFFFF, h, 116));
}

static int get_head(Clip *c, const u8 *h, u32 file_size)
{
    int k;

    if (memcmp(h, "GUSC", 4) != 0 || h[4] != 1 || gus_get16(h + 6) != HEAD ||
        gus_get16(h + 116) != gus_crc16(0xFFFF, h, 116))
        return GE_FORMAT;
    c->forms = (u8)(h[5] & ((1 << CLIP_FORMS) - 1));
    c->time = gus_get32(h + 8);
    c->size = gus_get32(h + 112);
    if (c->size > CLIP_MAX || HEAD + c->size > file_size)
        return GE_FORMAT;
    for (k = 0; k < CLIP_FORMS; k++) {
        c->at[k] = gus_get32(h + 12 + 8 * k);
        c->len[k] = gus_get32(h + 16 + 8 * k);
        if ((c->forms & (1 << k)) &&
            (c->at[k] > c->size || c->len[k] > c->size - c->at[k]))
            return GE_FORMAT;
    }
    memcpy(c->from, h + 44, 8);
    c->from[7] = 0;
    memcpy(c->first, h + 52, CLIP_FIRST);
    c->first[CLIP_FIRST - 1] = 0;
    return GE_OK;
}

/* ================= other sessions ================= */

/* The number in a file's name, 0 if it is not one of a clip. */
static u32 number_of(const char *name, int *tmp)
{
    u32 n = 0;
    int i;

    for (i = 0; i < 8; i++) {
        if (!gus_isdigit((u8)name[i]))
            return 0;
        n = n * 10 + (u32)(name[i] - '0');
    }
    *tmp = gus_stricmp(name + 8, ".tmp") == 0;
    return *tmp || gus_stricmp(name + 8, ".gcb") == 0 ? n : 0;
}

/* Reads the header of a file and puts the clip in its place in the list. */
static void take_in(u32 number)
{
    ClipState *s = clip_st;
    Clip *const c = &s->in;
    char path[GUS_PATH_MAX];
    u8 h[HEAD];
    OsFile f;
    i32 size;
    int i, rc = GE_IO;

    if (path_of(path, sizeof path, number, 0) != GE_OK)
        return;
    f = os_open(path, OS_RD);
    if (f < 0)
        return;
    memset(c, 0, sizeof *c);
    size = os_seek(f, 0, OS_SEEK_END);
    if (size >= (i32)HEAD && os_seek(f, 0, OS_SEEK_SET) == 0 &&
        os_read(f, h, HEAD) == (i16)HEAD)
        rc = get_head(c, h, (u32)size);
    os_close(f);
    if (rc != GE_OK)
        return;                 /* of a later version, or damaged */
    c->file = number;
    c->saved = 1;
    c->seen = 1;
    for (i = 0; i < s->count; i++)
        if (s->c[i].time < c->time ||
            (s->c[i].time == c->time && s->c[i].file && s->c[i].file < number))
            break;
    if (i == CLIP_KEEP) {
        os_remove(path);
        return;
    }
    if (i == 0)
        app_clip_settle(NULL);
    if (s->count == CLIP_KEEP) {
        clip_unload(&s->c[CLIP_KEEP - 1]);
        clip_file_remove(&s->c[CLIP_KEEP - 1]);
        s->count--;
    }
    memmove(&s->c[i + 1], &s->c[i], (u16)((s->count - i) * sizeof(Clip)));
    c->serial = ++s->serial;
    s->c[i] = *c;
    s->count++;
}

/* Whether the clips are to be read from the disk again. */
static int changed(const char *dir)
{
    ClipState *s = clip_st;
    OsStat st;
    u32 now = os_time();
    int same;

    if (s->look) {
        s->look = 0;
        if (os_stat(dir, &st) != GE_OK)
            return 0;
    } else {
        if (os_names_83() || os_stat(dir, &st) != GE_OK)
            return 0;
        same = st.mtime == s->mtime && s->settled;
        if (same)
            return 0;
    }
    s->mtime = st.mtime;
    s->settled = now > st.mtime + 1;
    return 1;
}

int clip_look(void)
{
    ClipState *s = clip_st;
    char path[GUS_PATH_MAX];
    OsDir d;
    OsDirEnt e;
    u32 number;
    int i, n = 0, tmp;

    if (!s->open || s->fresh || s->doing ||
        path_of(path, sizeof path, 0, 0) != GE_OK || !changed(path))
        return 0;
    clip_file_stop();
    if (os_opendir(&d, path) != GE_OK)
        return 0;
    for (i = 0; i < s->count; i++)
        s->c[i].seen = 0;
    while (os_readdir_quick(&d, &e) == GE_OK) {
        number = e.is_dir ? 0 : number_of(e.name, &tmp);
        if (number == 0 || tmp)
            continue;
        for (i = 0; i < s->count && s->c[i].file != number; i++)
            ;
        if (i < s->count)
            s->c[i].seen = 1;
        else if (n < CLIP_NEW)
            s->found[n++] = number;
    }
    os_closedir(&d);
    for (i = s->count - 1; i >= 0; i--) {
        if (s->c[i].seen || !s->c[i].saved)
            continue;
        /* Another session has let it go. */
        clip_file_shut();
        if (s->c[i].loaded && i == 0) {
            s->c[i].saved = 0;
            s->c[i].file = 0;
            continue;
        }
        clip_unload(&s->c[i]);
        s->count--;
        memmove(&s->c[i], &s->c[i + 1],
                (u16)((s->count - i) * sizeof(Clip)));
    }
    for (i = 0; i < n; i++)
        take_in(s->found[i]);
    return n > 0;
}

/* ================= writing ================= */

/* A number that no clip has: one more than the largest, then on until the
 * temporary file can be made, which only one session can. */
static int new_file(Clip *c)
{
    ClipState *s = clip_st;
    char path[GUS_PATH_MAX], done[GUS_PATH_MAX];
    OsStat st, like;
    OsDir d;
    OsDirEnt e;
    u32 top = 0, number;
    int rc, tmp;

    rc = path_of(path, sizeof path, 0, 0);
    if (rc != GE_OK)
        return rc;
    if (os_stat(path, &like) != GE_OK) {
        rc = os_mkdir(path);
        if (rc == GE_OK || rc == GE_EXISTS)
            rc = os_stat(path, &like);
        if (rc != GE_OK)
            return rc;
    }
    like.perm = 0600;           /* nobody else's business */
    if (os_opendir(&d, path) == GE_OK) {
        while (os_readdir_quick(&d, &e) == GE_OK) {
            number = number_of(e.name, &tmp);
            top = GUS_MAX(top, number);
            /* What a session left that ended while it wrote. */
            if (number && tmp && os_dir_stat(&d, e.name, &st) == GE_OK &&
                st.mtime + 86400UL < os_time() &&
                path_of(done, sizeof done, number, 1) == GE_OK)
                os_remove(done);
        }
        os_closedir(&d);
    }
    for (number = top + 1; ; number++) {
        rc = path_of(path, sizeof path, number, 1);
        if (rc != GE_OK)
            return rc;
        s->f = os_create_like(path, &like);
        if (s->f == GE_EXISTS && number < top + 20)
            continue;
        if (s->f < 0) {
            rc = s->f;
            s->f = -1;
            return rc;
        }
        if (path_of(done, sizeof done, number, 0) == GE_OK &&
            os_stat(done, &st) == GE_OK) {
            os_close(s->f);
            s->f = -1;
            os_remove(path);
            continue;
        }
        break;
    }
    if (c->file != 0)
        clip_file_remove(c);    /* the one before of the same clip */
    c->file = number;
    c->tmp = 1;
    return GE_OK;
}

static int put_at(u32 pos, const void *p, u16 n)
{
    if (os_seek(clip_st->f, (i32)pos, OS_SEEK_SET) < 0)
        return GE_IO;
    return os_write(clip_st->f, p, n) == (i16)n ? GE_OK : GE_IO;
}

static int write_piece(Clip *c, u16 k)
{
    u32 pos = (u32)k * CLIP_PIECE;
    int rc = put_at(HEAD + pos, mem_lock(c->piece[k]),
                    (u16)GUS_MIN(CLIP_PIECE, c->size - pos));

    mem_unlock(c->piece[k]);
    return rc;
}

int clip_file_spill(Clip *c)
{
    u8 h[HEAD];
    u16 k;
    int rc = new_file(c);

    if (rc != GE_OK)
        return rc == GE_UNSUPPORTED ? GE_TOOBIG : rc;
    put_head(c, h);
    h[0] = 0;                   /* not valid yet */
    rc = put_at(0, h, HEAD);
    for (k = 0; rc == GE_OK && (u32)k * CLIP_PIECE < c->size; k++)
        rc = write_piece(c, k);
    if (rc != GE_OK) {
        clip_file_drop(c);
        return rc;
    }
    clip_unload(c);
    return GE_OK;
}

int clip_file_add(Clip *c, const u8 *p, u16 n)
{
    char path[GUS_PATH_MAX];
    int rc;

    if (clip_st->f < 0) {
        rc = path_of(path, sizeof path, c->file, c->tmp);
        if (rc != GE_OK)
            return rc;
        clip_st->f = os_open(path, OS_RDWR | OS_PLAIN);
        if (clip_st->f < 0) {
            rc = clip_st->f;
            clip_st->f = -1;
            return rc;
        }
    }
    return put_at(HEAD + c->size, p, n);
}

int clip_file_done(Clip *c)
{
    char path[GUS_PATH_MAX], tmp[GUS_PATH_MAX];
    u8 h[HEAD];
    int rc;

    if (clip_st->f < 0)
        return GE_OK;
    clip_file_shut();
    put_head(c, h);
    rc = put_at(0, h, HEAD);
    if (os_close(clip_st->f) != GE_OK)
        rc = GE_IO;
    clip_st->f = -1;
    if (rc == GE_OK && c->tmp) {
        path_of(path, sizeof path, c->file, 0);
        path_of(tmp, sizeof tmp, c->file, 1);
        rc = os_rename(tmp, path);
        if (rc == GE_OK)
            c->tmp = 0;
    }
    c->saved = (u8)(rc == GE_OK);
    return rc;
}

void clip_file_drop(Clip *c)
{
    char path[GUS_PATH_MAX];

    if (clip_st->f >= 0) {
        os_close(clip_st->f);
        clip_st->f = -1;
    }
    clip_file_shut();
    if (c->file != 0 && path_of(path, sizeof path, c->file, c->tmp) == GE_OK)
        os_remove(path);
    c->file = 0;
    c->tmp = 0;
    c->saved = 0;
}

/* ================= saving what is in memory ================= */

int clip_file_slice(int i)
{
    ClipState *s = clip_st;
    Clip *c;
    int rc;

    if (s->saving == 0) {
        rc = new_file(&s->c[i]);
        if (rc != GE_OK) {
            s->dirty = 0;       /* not again before the next clip */
            return rc;
        }
        s->saving = i + 1;
        s->next = 0;
        return 1;
    }
    c = &s->c[s->saving - 1];
    if ((u32)s->next * CLIP_PIECE < c->size) {
        rc = write_piece(c, s->next++);
        if (rc == GE_OK)
            return 1;
    } else {
        rc = clip_file_done(c);
    }
    s->saving = 0;
    if (rc != GE_OK) {
        s->dirty = 0;
        clip_file_drop(c);
    }
    return rc;
}

void clip_file_stop(void)
{
    while (clip_st->saving)
        (void)clip_file_slice(0);
}

int clip_file_save(int i)
{
    int rc;

    clip_file_stop();
    do
        rc = clip_file_slice(i);
    while (rc == 1);
    return rc;
}

void clip_file_abort(void)
{
    if (clip_st->saving)
        clip_file_drop(&clip_st->c[clip_st->saving - 1]);
    clip_st->saving = 0;
    if (clip_st->f >= 0)
        os_close(clip_st->f);
    clip_st->f = -1;
    clip_file_shut();
}

/* ================= reading ================= */

void clip_file_shut(void)
{
    if (clip_st->rf >= 0)
        os_close(clip_st->rf);
    clip_st->rf = -1;
}

i16 clip_file_read(Clip *c, u32 pos, void *buf, u16 n)
{
    ClipState *s = clip_st;
    char path[GUS_PATH_MAX];
    int rc;

    if (s->rf >= 0 && s->rfile != c->file)
        clip_file_shut();
    if (s->rf < 0) {
        rc = path_of(path, sizeof path, c->file, c->tmp);
        if (rc != GE_OK)
            return (i16)rc;
        s->rf = os_open(path, OS_RD | OS_PLAIN);
        if (s->rf < 0) {
            rc = s->rf;
            s->rf = -1;
            return (i16)rc;
        }
        s->rfile = c->file;
    }
    if (os_seek(s->rf, (i32)(HEAD + pos), OS_SEEK_SET) < 0)
        return GE_IO;
    return os_read(s->rf, buf, n);
}

void clip_file_remove(Clip *c)
{
    char path[GUS_PATH_MAX];

    clip_file_shut();
    if (path_of(path, sizeof path, c->file, c->tmp) == GE_OK)
        os_remove(path);
    c->file = 0;
    c->tmp = 0;
    c->saved = 0;
}

int clip_file_again(Clip *c)
{
    char from[GUS_PATH_MAX], to[GUS_PATH_MAX];
    u32 old = c->file;
    int rc;

    rc = path_of(from, sizeof from, old, 0);
    if (rc != GE_OK)
        return rc;
    c->file = 0;                /* new_file() must not remove it */
    rc = new_file(c);
    if (rc != GE_OK) {
        c->file = old;
        return rc;
    }
    /* The old file under the new name, over the empty one. */
    os_close(clip_st->f);
    clip_st->f = -1;
    path_of(to, sizeof to, c->file, 1);
    rc = os_rename(from, to);
    if (rc != GE_OK) {
        os_remove(to);
        c->file = 0;
        c->tmp = 0;
        return rc;
    }
    clip_st->f = os_open(to, OS_RDWR | OS_PLAIN);
    if (clip_st->f < 0) {
        clip_st->f = -1;
        return GE_IO;
    }
    return clip_file_done(c);
}
