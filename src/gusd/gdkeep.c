/* gdkeep.c -- what the workgroup server keeps beside a document: what it knows about
 * it (.gm), and where its revisions are in the journal (.gx). docs/phase3/server.md,
 * 4.4 and 4.5.
 *
 * .gm is text and is written anew, seldom: before a client is told of anything that is
 * in it, and then it is on the disk. The journal is forced before it, as it must not
 * know batches that a power failure takes from the journal.
 * .gx only saves time: it is looked at with suspicion and can be made again. */
#include "gusd.h"
#include "guscore.h"
#include "gusio.h"
#include <string.h>

static int keep_path(const GdDoc *g, char *buf, char which)
{
    const int rc = os_path_sidecar(buf, GUS_PATH_MAX,
                                   g->d != NULL ? doc_path(g->d) : g->file, 'j');

    if (rc == GE_OK)
        buf[strlen(buf) - 1] = which;       /* .gj: .gm, .gx */
    return rc;
}

/* ================= .gm ================= */

/* The next word of a line; "" at its end. */
static char *word(char **p)
{
    char *w = *p, *q;

    for (q = w; *q != '\0' && *q != ' '; q++)
        ;
    if (*q != '\0')
        *q++ = '\0';
    while (*q == ' ')
        q++;
    *p = q;
    return w;
}

static int number(char **p, u16 base, u32 *v)
{
    const char *w = word(p);
    int c, n = 0;

    for (*v = 0; (c = (u8)w[n]) != '\0'; n++) {
        c = c >= '0' && c <= '9' ? c - '0'
            : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 16;
        if (c >= (int)base || *v > (0xFFFFFFFFUL - (u32)c) / base)
            return 0;
        *v = *v * base + (u32)c;
    }
    return n > 0;
}

static int numbers(char **p, int n, u32 *v)
{
    while (n-- > 0)
        if (!number(p, 10, v++))
            return 0;
    return 1;
}

/* slot NUMBER REPLICA USER MACHINE BATCH ITS-REVISION SEEN SINCE */
static int read_slot(GdDoc *g, char *p, DocSrvSlot *slot)
{
    const char *user, *machine;
    u32 no, replica, v[4];
    GdSlot *s;

    if (!number(&p, 10, &no) || no >= DOC_SRV_CLIENTS || !number(&p, 16, &replica) ||
        replica == 0)
        return 0;
    s = &g->slot[no];
    user = word(&p);
    machine = word(&p);
    if (s->replica != 0 || *user == '\0' || strlen(user) > LK_USER_MAX ||
        strlen(machine) > GD_MACHINE || !numbers(&p, 4, v))
        return 0;
    s->replica = replica;
    (void)gus_strlcpy(s->user, user, sizeof s->user);
    (void)gus_strlcpy(s->machine, machine, sizeof s->machine);
    s->seen = v[2];
    slot[no].name = s->user;
    slot[no].seq = v[0];
    slot[no].rev = v[1];
    slot[no].since = v[3];
    return 1;
}

static int read_line(GdDoc *g, const char *w, char *p, DocSrvSlot *slot, GdKept *k)
{
    u32 v[2];

    if (strcmp(w, "%gus") == 0) {
        k->good = strcmp(p, "shared 1") == 0;
        return k->good;
    }
    if (strcmp(w, "type") == 0)
        return strcmp(p, g->type->name) == 0;
    if (strcmp(w, "epoch") == 0)
        return number(&p, 10, &g->epoch) && g->epoch > 0;
    if (strcmp(w, "open") == 0) {
        if (!number(&p, 10, v))
            return 0;
        k->open = v[0] != 0;
        return 1;
    }
    if (strcmp(w, "saved") == 0)
        return numbers(&p, 2, k->saved);
    if (strcmp(w, "names") == 0)
        return number(&p, 10, &k->names);
    if (strcmp(w, "fork") == 0) {
        if (g->nforks == GD_FORKS || !numbers(&p, 2, v))
            return 0;
        g->fork[g->nforks].epoch = v[0];
        g->fork[g->nforks++].rev = v[1];
        return 1;
    }
    if (strcmp(w, "slot") == 0)
        return read_slot(g, p, slot);
    /* next, grant, role: steps L9 and L11. */
    return 1;
}

int gd_keep_read(GdDoc *g, DocSrvSlot *slot, GdKept *k)
{
    char path[GUS_PATH_MAX], line[200], *v;
    OsFile f;
    u16 no = 0;
    int rc = keep_path(g, path, 'm');

    memset(k, 0, sizeof *k);
    k->open = 1;
    if (rc == GE_OK)
        rc = gd_get_begin(path, &f);
    if (rc != GE_OK)
        return rc;
    while ((rc = gd_get_line(line, sizeof line, &v, &no)) > 0)
        if ((no == 1) != (strcmp(line, "%gus") == 0) ||
            !read_line(g, line, v, slot, k)) {
            rc = GE_FORMAT;
            break;
        }
    os_close(f);
    return rc != GE_OK ? rc : k->good && g->epoch > 0 ? GE_OK : GE_FORMAT;
}

int gd_keep_write(GdDoc *g, int open)
{
    char path[GUS_PATH_MAX], line[200];
    DocSrvSlot k;
    const GdSlot *s;
    IoWr *w;
    int i, rc = keep_path(g, path, 'm');

    if (rc == GE_OK)
        rc = doc_flush(g->d);
    if (rc != GE_OK)
        return rc;
    g->dirty = 0;
    rc = gd_put_begin(path, &w);
    if (rc != GE_OK)
        return rc;
    (void)gus_fmt(line, sizeof line,
                  "%%gus shared 1\nid %lu\ntype %s\nepoch %lu\n",
                  (unsigned long)g->no, g->type->name,
                  (unsigned long)g->epoch);
    io_puts(w, line);
    for (i = 0; i < g->nforks; i++) {
        (void)gus_fmt(line, sizeof line, "fork %lu %lu\n",
                      (unsigned long)g->fork[i].epoch,
                      (unsigned long)g->fork[i].rev);
        io_puts(w, line);
    }
    (void)gus_fmt(line, sizeof line, "open %d\nsaved %lu %lu\nnames %lu\n",
                  open, (unsigned long)g->saved_rev, (unsigned long)g->saved_off,
                  (unsigned long)doc_srv_names(g->d));
    io_puts(w, line);
    for (i = 0; i < DOC_SRV_CLIENTS; i++) {
        s = &g->slot[i];
        if (s->replica == 0)
            continue;
        doc_srv_slot(g->s, i, &k);
        (void)gus_fmt(line, sizeof line, "slot %d %lx %s %s %lu %lu %lu %lu\n", i,
                      (unsigned long)s->replica, s->user, s->machine,
                      (unsigned long)k.seq, (unsigned long)k.rev,
                      (unsigned long)s->seen, (unsigned long)k.since);
        io_puts(w, line);
    }
    rc = gd_put_end();
    if (rc == GE_OK)
        g->unkept = 0;
    return rc;
}

/* ================= .gx ================= */

/* 8 bytes for each revision that is a multiple of GD_EVERY: where it begins in the
 * journal, and its number. So the place in the file is known, too. */
static int put_place(OsFile f, u32 rev, u32 off)
{
    u8 b[8];
    i32 at = (i32)(rev / GD_EVERY * 8);

    gus_put32(b, off);
    gus_put32(b + 4, rev);
    at = os_seek(f, at, OS_SEEK_SET);
    if (at < 0)
        return (int)at;
    at = os_write(f, b, 8);
    return at == 8 ? GE_OK : at < 0 ? (int)at : GE_FULL;
}

static int tell_place(void *ctx, u32 rev, u32 off)
{
    OsFile *f = (OsFile *)ctx;
    const int rc = rev == 0 ? os_truncate(*f, 0) : GE_OK;

    return rc == GE_OK ? put_place(*f, rev, off) : rc;
}

int gd_places_make(GdDoc *g)
{
    char path[GUS_PATH_MAX];
    OsFile f;
    int rc = keep_path(g, path, 'x');

    if (rc != GE_OK)
        return rc;
    f = os_open(path, OS_RDWR | OS_CREATE | OS_TRUNC);
    if (f < 0)
        return f;
    rc = doc_srv_places(g->d, GD_EVERY, tell_place, &f);
    g->places_new = 1;
    os_close(f);
    return rc;
}

void gd_places_drop(const GdDoc *g)
{
    char path[GUS_PATH_MAX];

    if (keep_path(g, path, 'x') == GE_OK)
        (void)os_remove(path);
}

int gd_places_find(const GdDoc *g, u32 *rev, u32 *off)
{
    char path[GUS_PATH_MAX];
    OsFile f;
    u8 b[8];
    int rc = keep_path(g, path, 'x');

    *rev -= *rev % GD_EVERY;
    if (rc != GE_OK)
        return rc;
    f = os_open(path, OS_RD);
    if (f < 0)
        return f;
    rc = os_seek(f, (i32)(*rev / GD_EVERY * 8), OS_SEEK_SET) >= 0 &&
         os_read(f, b, 8) == 8 && gus_get32(b + 4) == *rev ? GE_OK : GE_NOTFOUND;
    os_close(f);
    *off = gus_get32(b);
    return rc;
}

/* After a power failure there can be places of revisions that were lost. */
int gd_places_keep(GdDoc *g, int cut)
{
    char path[GUS_PATH_MAX];
    const u32 last = doc_srv_rev(g->s) / GD_EVERY;
    OsFile f;
    u32 off;
    i32 n;
    int rc = GE_OK;

    if (!cut && g->places > last)
        return GE_OK;
    rc = keep_path(g, path, 'x');
    if (rc != GE_OK)
        return rc;
    f = os_open(path, OS_RDWR | OS_CREATE);
    if (f < 0)
        return f;
    n = os_seek(f, 0, OS_SEEK_END);
    if (n > (i32)((last + 1) * 8))
        rc = os_truncate(f, (last + 1) * 8);
    if (cut)
        g->places = n < 0 ? 0 : GUS_MIN((u32)n / 8, last + 1);
    for (; rc == GE_OK && g->places <= last; g->places++) {
        off = doc_srv_off(g->s, g->places * GD_EVERY);
        g->places_new = 1;
        rc = off != 0 ? put_place(f, g->places * GD_EVERY, off) : GE_NOTFOUND;
    }
    os_close(f);
    return rc;
}

/* After a power cut the places up to the saved revision are there; those after it are
 * found again when the document is loaded. */
void gd_places_sync(GdDoc *g)
{
    char path[GUS_PATH_MAX];
    OsFile f = -1;

    if (g->places_new && keep_path(g, path, 'x') == GE_OK)
        f = os_open(path, OS_RDWR);
    if (f < 0)
        return;
    if (os_sync(f) == GE_OK)
        g->places_new = 0;
    os_close(f);
}
