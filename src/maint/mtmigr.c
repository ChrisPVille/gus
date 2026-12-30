/* mtmigr.c -- files of older versions (AD-2; docs/formats/versions.md).
 *
 * A format has a major version, which stands in the first line of its files,
 * and a chain of steps. A step brings files of one major version to the next, or
 * to the form that this program writes under the same number. It sees the
 * file line by line, in pieces if a line is long, and writes what it becomes;
 * so a file of any size goes through little memory. */
#include "mt_int.h"
#include <string.h>

#define PIECE 512U              /* longest header line */

typedef struct Up {
    IoWr *w;                    /* where it goes; NULL: only look */
    const char *nl;
    u8 changed;
    u8 a, b;                    /* for the step; 0 at the start */
} Up;

/* A piece of a line; first: its beginning, last: its end. The end of the line
 * is written by the caller unless the step returns 0. text NULL: the end of the
 * file. */
typedef int (*UpLine)(Up *u, const char *text, u16 n, int first, int last);

typedef struct Step {
    u8 from, to;                /* major versions */
    UpLine line;
} Step;

typedef struct Format {
    const char *kind;           /* second word of the first line */
    const char *exts;
    u8 major;                   /* that this program writes */
    const Step *steps;          /* by `from`; ends with one from 0 */
} Format;

static void put(Up *u, const char *s, u16 n)
{
    if (u->w != NULL)
        io_write(u->w, s, n);
}

/* ================= the steps ================= */

/* Workbooks had a fifth field of a cell, the byte code of its formula. */
static int calc_field5(Up *u, const char *text, u16 n, int first, int last)
{
    u16 i;

    (void)last;
    if (text == NULL)
        return 0;
    if (first)
        u->a = *text == '%' ? 255 : 0;          /* tabs so far; 255: header */
    if (u->a == 255) {
        put(u, text, n);
        return 1;
    }
    for (i = 0; i < n && u->a < 4; i++)
        if (text[i] == '\t' && ++u->a == 4)
            break;
    put(u, text, i);
    if (i < n)
        u->changed = 1;
    return 1;
}

/* Books of Cards had no anniversary. a: 1 in the header of one, 2 in that of
 * another file or behind the header; b: 1 fields were there, 2 this one, too. */
static int rec_anniversary(Up *u, const char *text, u16 n, int first, int last)
{
    static const char schema[] = "%schema ", cards[] = "%schema cards";
    static const char field[] = "%field ", mine[] = "%field anniv ";
    static const char line[] = "%field anniv date Anniversary";

    (void)last;
    if (first && u->a < 2) {
        if (text != NULL && strncmp(text, schema, sizeof schema - 1) == 0)
            u->a = strcmp(text, cards) == 0 ? 1 : 2;
        if (text != NULL && strncmp(text, mine, sizeof mine - 1) == 0) {
            u->b = 2;
        } else if (text != NULL && strncmp(text, field, sizeof field - 1) == 0) {
            u->b = (u8)GUS_MAX(u->b, 1);
        } else if (u->a == 1 && u->b == 1) {
            put(u, line, sizeof line - 1);
            put(u, u->nl, (u16)strlen(u->nl));
            u->changed = 1;
            u->a = 2;
        }
        if (text == NULL || *text != '%')
            u->a = 2;
    }
    if (text == NULL)
        return 0;
    put(u, text, n);
    return 1;
}

static const Step none[] = { { 0, 0, NULL } };
static const Step calc_steps[] = { { 1, 1, calc_field5 }, { 0, 0, NULL } };
static const Step rec_steps[] = { { 1, 1, rec_anniversary }, { 0, 0, NULL } };

/* A new major version: raise the number here and in the reader, and add the
 * step to it. */
static const Format formats[] = {
    { "write", "gw", 1, none },
    { "show", "gs", 1, none },
    { "calc", "gc", 1, calc_steps },
    { "rec", "grf", 1, rec_steps },
    { "style", "gss", 1, none }
};

/* ================= running them ================= */

typedef struct Run {
    char line[PIECE];
    IoRd r;
    IoWr w;
    u8 in[1024], out[1024];
    char from[GUS_PATH_MAX], to[GUS_PATH_MAX];
} Run;

/* The format of a file with this extension, else NULL. */
static const Format *format_of(const char *path)
{
    const char *e = os_path_ext(path);
    u16 i;

    for (i = 0; i < GUS_COUNT(formats); i++)
        if (gus_stricmp(e, formats[i].exts) == 0)
            return &formats[i];
    return NULL;
}

/* Major version out of the first line, 0 if it is another file. */
static int major_of(const char *line, const Format *m)
{
    const u16 n = (u16)strlen(m->kind);
    i32 v = 0;

    if ((u8)line[0] == 0xEF && (u8)line[1] == 0xBB && (u8)line[2] == 0xBF)
        line += 3;
    if (strncmp(line, "%gus ", 5) != 0 || strncmp(line + 5, m->kind, n) != 0 ||
        line[5 + n] != ' ' || gus_atoi(line + 6 + n, &v) <= 0 || v < 1 ||
        v > 30000)
        return 0;
    return (int)v;
}

/* Reads `from` through a step, to the file `to` or, if that is NULL, only to
 * see. 1: it changes something. *major: the version in the file, 0: none. */
static int through(Run *k, const Format *m, const Step *s, const char *from,
                   const char *to, int *major)
{
    OsFile f, g = -1;
    OsStat st;
    Up u;
    i16 n;
    int more, first = 1, r, r2, v, crlf;

    memset(&u, 0, sizeof u);
    f = os_open(from, OS_RD);
    if (f < 0)
        return f;
    io_rd_file(&k->r, f, k->in, sizeof k->in);
    n = io_get_line(&k->r, k->line, PIECE, &more);
    v = n >= 0 ? major_of(k->line, m) : 0;
    if (major != NULL)
        *major = v;
    if (v == 0 || v > m->major || s == NULL) {
        r = io_rd_err(&k->r);
        os_close(f);
        return r;
    }
    crlf = k->r.pos > 1 && k->in[k->r.pos - 2] == '\r';
    u.nl = crlf ? "\r\n" : "\n";
    if (to != NULL) {
        r = os_stat(from, &st);
        g = r == GE_OK ? os_create_like(to, &st) : r;
        if (g < 0) {
            os_close(f);
            return g;
        }
        io_wr_file(&k->w, g, k->out, sizeof k->out);
        u.w = &k->w;
        io_printf(&k->w, "%%gus %s %d%s", m->kind, (int)s->to, u.nl);
    }
    u.changed = s->to != s->from;
    while ((n = io_get_line(&k->r, k->line, PIECE, &more)) >= 0 ||
           n == GE_TOOBIG) {
        if (n < 0)
            n = PIECE - 1;
        if (s->line(&u, k->line, (u16)n, first, !more) && !more)
            put(&u, u.nl, (u16)strlen(u.nl));
        first = !more;
        if (u.changed && u.w == NULL)
            break;
    }
    (void)s->line(&u, NULL, 0, 1, 1);
    r = io_rd_err(&k->r);
    os_close(f);
    if (g >= 0) {
        if (r == GE_OK)
            r = io_flush(&k->w);
        r2 = os_close_sync(g);
        if (r == GE_OK)
            r = r2;
        if (r != GE_OK)
            os_remove(to);
    }
    return r == GE_OK ? u.changed : r;
}

/* The first step from version `major` on, of those from s on, that changes the
 * file, or NULL. */
static int next_step(Run *k, const Format *m, const Step **s, const char *path,
                     int major)
{
    int r;

    for (; (*s)->from != 0; ++*s)
        if ((*s)->from == major) {
            r = through(k, m, *s, path, NULL, NULL);
            if (r != 0)
                return r;
        }
    return 0;
}

int mt_version(const char *path, const char **kind, int *major)
{
    const Format *m = format_of(path);
    const Step *s;
    Run *k;
    int r;

    *major = 0;
    if (m == NULL)
        return MT_V_OTHER;
    *kind = m->kind;
    k = (Run *)mem_palloc(sizeof *k);
    if (k == NULL)
        return GE_NOMEM;
    r = through(k, m, NULL, path, NULL, major);
    if (r >= 0) {
        s = m->steps;
        r = *major == 0 ? MT_V_OTHER : *major > m->major ? MT_V_NEWER
            : next_step(k, m, &s, path, *major);
        if (r == 1 && *major <= m->major && *major > 0)
            r = MT_V_OLD;
        else if (r == 0 && *major > 0)
            r = *major == m->major ? MT_V_NOW : GE_VERSION;
    }
    mem_pfree(k);
    return r;
}

/* Two files take turns for the steps: k->to is the newest. */
static int chain(Run *k, const Format *m, const char *path, int major)
{
    const Step *s = m->steps;
    int r, n = 0;

    for (;;) {
        r = next_step(k, m, &s, n ? k->to : path, major);
        if (r <= 0)
            break;
        if (n) {
            gus_strlcpy(k->from, k->to, sizeof k->from);
            r = mt_beside(k->to, sizeof k->to, path, "$~");
        } else {
            r = mt_beside(k->to, sizeof k->to, path, "$~");
        }
        if (r == GE_OK)
            r = through(k, m, s, n ? k->from : path, k->to, NULL);
        if (n)
            os_remove(k->from);
        if (r < 0) {
            k->to[0] = 0;               /* through() has removed it */
            return r;
        }
        major = s->to;
        s++;
        n++;
    }
    if (r == GE_OK && (n == 0 || major != m->major))
        r = GE_VERSION;
    if (r != GE_OK && n)
        os_remove(k->to);
    return r;
}

int mt_migrate(const char *path, char *kept, u16 size)
{
    const Format *m;
    const char *kind;
    DocLockInfo who;
    Run *k;
    int major, r = mt_version(path, &kind, &major);

    if (r < 0)
        return r;
    if (r != MT_V_OLD)
        return r == MT_V_NEWER ? GE_VERSION : GE_UNSUPPORTED;
    /* What only the journal has would not find its file any more. */
    r = doc_check(path);
    if (r != GE_OK)
        return r;
    if (doc_lock_query(path, &who) == GE_OK && !who.stale)
        return GE_LOCKED;
    m = format_of(path);
    k = (Run *)mem_palloc(sizeof *k);
    if (k == NULL)
        return GE_NOMEM;
    r = mt_beside(kept, size, path, "123456789");
    if (r == GE_OK)
        r = chain(k, m, path, major);
    if (r == GE_OK) {
        r = mt_copy(path, kept);
        if (r == GE_OK && doc_lock_query(path, &who) == GE_OK && !who.stale) {
            os_remove(kept);
            r = GE_LOCKED;
        }
        if (r == GE_OK)
            r = os_rename(k->to, path);
        if (r != GE_OK)
            os_remove(k->to);
    }
    mem_pfree(k);
    return r;
}
