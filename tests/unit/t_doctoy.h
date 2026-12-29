/* t_doctoy.h -- a toy document type for the gusdoc tests: a byte string.
 * File: "toy <rev>\n" and the bytes. Operations (big-endian 16-bit fields):
 *   'I' pos n bytes[n]    insert (its own full form)
 *   'D' pos n             delete, bare
 *   'd' pos n bytes[n]    delete, full: carries what it deletes */
#ifndef T_DOCTOY_H
#define T_DOCTOY_H

#include "gus.h"
#include "guscore.h"
#include "gusdoc.h"
#include "gusio.h"
#include "gusmem.h"
#include "gusos.h"
#include "doc_int.h"
#include "gtest.h"
#include "t_lockhelp.h"

#define TOY_MAX 6000

typedef struct Toy {
    u16 len;
    u32 rev;
    u8 data[TOY_MAX];
} Toy;

static int toy_fail;        /* n > 0: the n-th apply from now fails */
static int toy_more;        /* and so many after it */
static int toy_models;      /* models alive */

static int toy_create(void **model)
{
    Toy *t = (Toy *)mem_pcalloc(sizeof(Toy));

    if (t == NULL)
        return GE_NOMEM;
    toy_models++;
    *model = t;
    return GE_OK;
}

static void toy_destroy(void *model)
{
    toy_models--;
    mem_pfree(model);
}

static int toy_load(void **model, IoRd *r)
{
    char line[32];
    Toy *t;
    i32 rev;
    int c, rc = toy_create(model);

    if (rc != GE_OK)
        return rc;
    t = (Toy *)*model;
    if (io_get_line(r, line, sizeof line, NULL) < 5 ||
        strncmp(line, "toy ", 4) != 0 || gus_atoi(line + 4, &rev) == 0) {
        toy_destroy(t);
        return GE_FORMAT;
    }
    t->rev = (u32)rev;
    while ((c = io_getc(r)) >= 0)
        if (t->len < TOY_MAX)
            t->data[t->len++] = (u8)c;
    return GE_OK;
}

static int toy_save(void *model, IoWr *w, int crlf)
{
    Toy *t = (Toy *)model;

    io_printf(w, crlf ? "toy %lu\r\n" : "toy %lu\n", (unsigned long)t->rev);
    io_write(w, t->data, t->len);
    return io_wr_err(w);
}

static int toy_complete(void *model, const u8 *op, u16 n, u8 *out, u16 cap,
                        u16 *outlen)
{
    Toy *t = (Toy *)model;
    u16 pos, k;

    if (n < 5)
        return GE_FORMAT;
    pos = gus_get16(op + 1);
    k = gus_get16(op + 3);
    if (op[0] != 'D') {
        if (n > cap)
            return GE_TOOBIG;
        memcpy(out, op, n);
        *outlen = n;
        return GE_OK;
    }
    if ((u32)pos + k > t->len)
        return GE_RANGE;
    if (k + 5U > cap)
        return GE_TOOBIG;
    out[0] = 'd';
    memcpy(out + 1, op + 1, 4);
    memcpy(out + 5, t->data + pos, k);
    *outlen = (u16)(k + 5);
    return GE_OK;
}

static int toy_apply(void *model, const u8 *op, u16 n)
{
    Toy *t = (Toy *)model;
    u16 pos, k;

    if (toy_fail > 0 && --toy_fail == 0) {
        if (toy_more > 0) {
            toy_more--;
            toy_fail = 1;
        }
        return GE_NOMEM;
    }
    if (n < 5)
        return GE_FORMAT;
    pos = gus_get16(op + 1);
    k = gus_get16(op + 3);
    if (op[0] == 'I') {
        if (n != k + 5U || pos > t->len || (u32)t->len + k > TOY_MAX)
            return GE_RANGE;
        memmove(t->data + pos + k, t->data + pos, (u16)(t->len - pos));
        memcpy(t->data + pos, op + 5, k);
        t->len = (u16)(t->len + k);
        return GE_OK;
    }
    if ((op[0] != 'd' && op[0] != 'D') || (u32)pos + k > t->len)
        return GE_RANGE;
    memmove(t->data + pos, t->data + pos + k, (u16)(t->len - pos - k));
    t->len = (u16)(t->len - k);
    return GE_OK;
}

static int toy_invert(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    if (n > cap)
        return GE_TOOBIG;
    if (op[0] != 'I' && op[0] != 'd')
        return GE_FORMAT;
    memcpy(out, op, n);
    out[0] = (u8)(op[0] == 'I' ? 'd' : 'I');
    *outlen = n;
    return GE_OK;
}

static void toy_set_rev(void *model, u32 rev)
{
    ((Toy *)model)->rev = rev;
}

static u32 toy_get_rev(void *model)
{
    return ((Toy *)model)->rev;
}

/* The same as toy_save, TOY_STEP bytes at a time. */
#define TOY_STEP 300
typedef struct ToyStep {
    u16 pos;
    u8 started, crlf;
} ToyStep;

static int toy_steps_open;  /* begins without end */

static void toy_begin(void *model, void *state, int crlf)
{
    CHECK_EQ(((ToyStep *)state)->started, 0);
    ((ToyStep *)state)->crlf = (u8)crlf;
    toy_steps_open++;
}

static int toy_step(void *model, void *state, IoWr *w, u16 bytes)
{
    Toy *t = (Toy *)model;
    ToyStep *s = (ToyStep *)state;
    u16 n = (u16)GUS_MIN(t->len - s->pos, TOY_STEP);

    if (!s->started)
        io_printf(w, s->crlf ? "toy %lu\r\n" : "toy %lu\n",
                  (unsigned long)t->rev);
    s->started = 1;
    io_write(w, t->data + s->pos, n);
    s->pos = (u16)(s->pos + n);
    return s->pos < t->len ? GE_BUSY : GE_OK;
}

static void toy_end(void *model, void *state, int done)
{
    toy_steps_open--;
}

static const DocSteps toy_steps = { toy_begin, toy_step, toy_end };

static const DocType toy_type = {
    "toy", "ty", toy_create, toy_load, toy_save, toy_destroy, toy_complete,
    toy_apply, toy_invert, toy_set_rev, toy_get_rev, NULL, NULL, &toy_steps
};
/* The same without steps. */
static const DocType toy_plain = {
    "toy", "ty", toy_create, toy_load, toy_save, toy_destroy, toy_complete,
    toy_apply, toy_invert, toy_set_rev, toy_get_rev, NULL, NULL
};
static const DocType *toy_use = &toy_type;      /* what open_ok takes */

/* ---- helpers ---- */

static int ins(Doc *d, u16 pos, const char *s, int flags)
{
    u8 op[64];
    u16 n = (u16)strlen(s);

    op[0] = 'I';
    gus_put16(op + 1, pos);
    gus_put16(op + 3, n);
    memcpy(op + 5, s, n);
    return doc_apply(d, op, (u16)(n + 5), flags);
}

static int del(Doc *d, u16 pos, u16 n, int flags)
{
    u8 op[5];

    op[0] = 'D';
    gus_put16(op + 1, pos);
    gus_put16(op + 3, n);
    return doc_apply(d, op, 5, flags);
}

/* The document's text as a string (short texts). */
static const char *text(Doc *d)
{
    static char s[512];
    Toy *t = (Toy *)doc_model(d);
    u16 n = (u16)GUS_MIN(t->len, sizeof s - 1);

    memcpy(s, t->data, n);
    s[n] = '\0';
    return s;
}

static Doc *open_ok(const char *path, int flags, DocOpenInfo *info)
{
    Doc *d = NULL;

    CHECK_EQ(doc_open(&d, toy_use, path, flags, info), GE_OK);
    if (d == NULL) {            /* nothing sensible can follow */
        printf("cannot open %s\n", path ? path : "(untitled)");
        os_exit(GT_END());
    }
    return d;
}

/* All that is to do in idle time, if the last tick found a pause. */
static int idle_all(Doc *d)
{
    int n = 1;

    while (doc_idle(d) && n < 5000)
        n++;
    return n;
}

/* What was forced to disk can be read through another handle. The emulator of
 * the DOS tests needs help with that: it keeps written bytes to itself and
 * does nothing for "commit file", but writing no bytes brings them out. */
static void to_disk(Doc *d)
{
    if (os_names_83() && d->j.f >= 0)
        CHECK_EQ(os_truncate(d->j.f, d->j.size), GE_OK);
}

/* Path of a companion: 'j', 'l', or an alternative of the journal. */
static const char *side(const char *path, char which)
{
    static char buf[GUS_PATH_MAX];
    char j[GUS_PATH_MAX];

    if (which == 'l') {
        CHECK_EQ(os_path_sidecar(buf, sizeof buf, path, 'l'), GE_OK);
        return buf;
    }
    CHECK_EQ(os_path_sidecar(j, sizeof j, path, 'j'), GE_OK);
    if (which == 'j')
        gus_strlcpy(buf, j, sizeof buf);
    else
        CHECK_EQ(jr_alt_path(buf, sizeof buf, j, which), GE_OK);
    return buf;
}

/* Size of a file, or -1 when there is none. */
static long fsize(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK ? (long)st.size : -1L;
}

static void put_file(const char *path, const void *p, u16 n)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, p, n), n);
    os_close(f);
}

/* Removes a document and all its companions. */
static void wipe(const char *path)
{
    os_remove(path);
    os_remove(side(path, 'j'));
    os_remove(side(path, 'l'));
    os_remove(side(path, 'o'));
    os_remove(side(path, 'n'));
    if (gus_stricmp(side(path, 't'), path) != 0)
        os_remove(side(path, 't'));
    os_remove(side(path, 's'));
}

/* A new saved document with this text, closed. */
static void make_doc(const char *path, const char *s)
{
    Doc *d;

    wipe(path);
    d = open_ok(path, DOC_CREATE, NULL);
    if (*s)
        CHECK_EQ(ins(d, 0, s, 0), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
}

/* At the end of a test: nothing leaked, the allocator is sound; removes the
 * test's document (the CMMC-68 test disk has few inodes). */
static void check_clean(const char *path)
{
    wipe(path);
    CHECK_EQ(toy_models, 0);
    CHECK_EQ(toy_steps_open, 0);
    CHECK_EQ(mem_locks(), 0);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK(doc_list == NULL);
}

#endif
