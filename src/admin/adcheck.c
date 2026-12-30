/* adcheck.c -- looks for what a crash, a full disk or another program has left
 * (AD-7). It changes nothing unless it is told to, and then only what loses
 * nothing: what is taken away goes to the trash or can be made again. */
#include "gusadmin.h"
#include "app_int.h"
#include "guscore.h"
#include "gusdoc.h"
#include "gusmaint.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusres.h"
#include "gussync.h"
#include "tui_dlg.h"
#include <string.h>

#define IO 1024U

#ifdef GUS_FULL
static void line(AdCheck *k, const char *path, u16 text, int status)
{
    char buf[160];

    gus_fmt(buf, sizeof buf, tui_str(text), tui_reason(status));
    io_puts(k->w, path);
    io_puts(k->w, ": ");
    io_puts(k->w, buf);
    io_puts(k->w, os_names_83() ? "\r\n" : "\n");
}

static void found(AdCheck *k, const char *path, u16 text)
{
    k->found++;
    line(k, path, text, GE_OK);
}

/* A repair was tried: says how it ended. */
static void mended(AdCheck *k, const char *path, int rc)
{
    if (rc == GE_OK)
        k->fixed++;
    line(k, path, rc == GE_OK ? STR_AD_FIXED : STR_AD_NOT_FIXED, rc);
}
#endif

/* ================= journals ================= */

/* Walks over the entries (docs/formats/gj.md): a change behind the last one
 * that says what was saved is work that nobody saved. */
int ad_unsaved(const char *path)
{
    char jpath[GUS_PATH_MAX];
    u8 h[6], *io;
    OsFile f;
    IoRd r;
    u16 n;
    int c, rc = os_path_sidecar(jpath, sizeof jpath, path, 'j'), work = 0;

    if (rc != GE_OK)
        return 0;
    f = os_open(jpath, OS_RD);
    if (f < 0)
        return f == GE_NOTFOUND ? 0 : (int)f;
    io = (u8 *)mem_palloc(IO);
    if (io == NULL) {
        os_close(f);
        return GE_NOMEM;
    }
    io_rd_file(&r, f, io, IO);
    if (io_read(&r, h, 6) != GE_OK || memcmp(h, "GUSJ", 4) != 0) {
        n = 0;                          /* empty, or not a journal */
        h[4] = 0;
    } else {
        n = (u16)(h[5] + 2 + (h[4] >= 3 ? 104 : 0));
    }
    while (n > 0) {
        while (n > 0 && io_getc(&r) >= 0)
            n--;
        if (n > 0 || io_read(&r, h, 2) != GE_OK)
            break;
        n = gus_get16(h);
        c = io_getc(&r);
        if (c == 3)
            work = 1;
        else if (c == 2 || c == 7)
            work = 0;
        n = (u16)(c < 0 || n == 0 ? 0 : n - 1 + 2);
    }
    mem_pfree(io);
    os_close(f);
    return work;
}

#ifdef GUS_FULL
static void journal(AdCheck *k, const char *path)
{
    char doc[GUS_PATH_MAX];
    MtJournal *j = (MtJournal *)mem_palloc(sizeof *j);
    int rc = j != NULL ? mt_journal(path, 0, j) : GE_NOMEM, has;

    if (rc != GE_OK) {
        k->failed++;
        line(k, path, STR_AD_CANNOT, rc);
        mem_pfree(j);
        return;
    }
    has = mt_doc_of(doc, sizeof doc, path) == GE_OK;
    if (j->state == MT_J_TAIL || j->state == MT_J_HEAD) {
        found(k, path, j->state == MT_J_TAIL ? STR_AD_TAIL : STR_AD_HEAD);
        if (k->repair && j->state == MT_J_TAIL) {
            rc = mt_journal(path, 1, j);
            mended(k, path, rc != GE_OK ? rc : j->state == MT_J_FIXED
                                               ? GE_OK : GE_LOCKED);
        }
    } else if (!has) {
        found(k, path, STR_AD_NO_DOC);
        if (k->repair)
            mended(k, path, app_trash(path));
    } else if (j->state != MT_J_BUSY) {
        if (doc_check(doc) == GE_BUSY) {
            found(k, doc, STR_AD_PENDING);
            if (k->repair)
                mended(k, doc, doc_settle(doc));
        }
        if (ad_unsaved(doc) == 1)
            found(k, doc, STR_AD_WORK);
    }
    mem_pfree(j);
}

/* ================= indexes of record files (gri.md) ================= */

static int is_index(const char *path)
{
    char b[8];
    OsFile f = os_open(path, OS_RD);
    int yes;

    if (f < 0)
        return 0;
    yes = os_read(f, b, 8) == 8 && memcmp(b, "GUSGRI\r\n", 8) == 0;
    os_close(f);
    return yes;
}

/* The record file of an index; its name on DOS has lost a letter. */
static int book_of(char *buf, u16 size, const char *path)
{
    u16 at = (u16)(os_path_base(path) - path), n;
    OsStat st;

    if (gus_strlcpy(buf, path, size) >= size)
        return GE_TOOBIG;
    n = (u16)strlen(buf);
    if (os_names_83()) {
        if (n < 3)
            return GE_NOTFOUND;
        buf[n - 1] = 'F';
    } else {
        if (buf[at] != '.' || n < at + 5U)
            return GE_NOTFOUND;
        memmove(buf + at, buf + at + 1, (u16)(n - at));
        buf[n - 4] = 0;
    }
    return os_stat(buf, &st);
}

static int file_sum(const char *path, GusSum *s, u32 *size, u8 *io)
{
    OsFile f = os_open(path, OS_RD);
    i16 n;

    if (f < 0)
        return (int)f;
    gus_sum_begin(s);
    *size = 0;
    while ((n = os_read(f, io, IO)) > 0) {
        gus_sum_add(s, io, (u16)n);
        *size += (u16)n;
    }
    gus_sum_end(s);
    os_close(f);
    return n;
}

static void index_file(AdCheck *k, const char *path)
{
    char book[GUS_PATH_MAX];
    u8 *io = (u8 *)mem_palloc(IO);
    u32 head[4], size = 0;      /* length and checksum, as the machine has it */
    DocLockInfo who;
    GusSum s;
    u16 version;
    int rc, stale = 0;
    OsFile f;

    if (io == NULL) {
        k->failed++;
        return;
    }
    rc = book_of(book, sizeof book, path);
    if (rc == GE_OK && doc_lock_query(book, &who) == GE_OK && !who.stale) {
        mem_pfree(io);                  /* it is being worked on */
        return;
    }
    if (rc != GE_OK) {
        stale = STR_AD_INDEX_ALONE;
    } else {
        f = os_open(path, OS_RD);
        memset(io, 0, 24);
        if (f >= 0) {
            (void)os_read(f, io, 24);
            os_close(f);
        }
        memcpy(&version, io + 8, 2);
        memcpy(head, io + 12, 12);
        rc = file_sum(book, &s, &size, io);
        if (rc != GE_OK) {
            k->failed++;
            line(k, book, STR_AD_CANNOT, rc);
        } else if (version != 1 || head[0] != size || head[1] != s.a ||
                   head[2] != s.b) {
            stale = STR_AD_INDEX;
        }
    }
    mem_pfree(io);
    if (!stale)
        return;
    found(k, path, (u16)stale);
    if (k->repair)
        mended(k, path, os_remove(path));
}

/* ================= all files ================= */

static int one(void *ctx, const char *path)
{
    AdCheck *k = (AdCheck *)ctx;
    const char *ext = os_path_ext(path), *kind;
    DocLockInfo who;
    SyncIn in;
    int rc, major;

    if (k->trash[0] && gus_strnicmp(path, k->trash, (u16)strlen(k->trash)) == 0)
        return GE_OK;
    k->files++;
    if (mt_is_journal(path)) {
        journal(k, path);
        return io_wr_err(k->w);
    }
    if (is_index(path)) {
        index_file(k, path);
        return io_wr_err(k->w);
    }
    if (gus_stricmp(ext, "gsp") == 0) {
        rc = sync_look(path, &in);
        if (rc == GE_FORMAT)
            found(k, path, STR_AD_PACKET);
        return io_wr_err(k->w);
    }
    if (*ext == 0 || app_module_for(path) == NULL ||
        gus_strnicmp(ext, "g", 1) != 0)
        return GE_OK;
    /* DOS leaves the lock of a session that was cut off. */
    if (doc_lock_query(path, &who) == GE_OK && who.stale) {
        found(k, path, STR_AD_LOCK);
        if (k->repair)
            mended(k, path, doc_lock_break(path));
    }
    if (mt_version(path, &kind, &major) == MT_V_NEWER)
        found(k, path, STR_AD_NEWER);
    return io_wr_err(k->w);
}

int ad_check(AdCheck *k, const char *path)
{
    char buf[100], full[GUS_PATH_MAX];
    u32 kb;
    u16 left;
    int rc = os_path_abs(full, sizeof full, path);

    if (rc == GE_OK)
        rc = os_disk_free(full, &kb, &left);
    path = full;
    if (app_trash_dir(k->trash, sizeof k->trash) != GE_OK)
        k->trash[0] = 0;

    if (rc == GE_OK && (left < k->percent * 10U || kb < k->min_kb)) {
        k->found++;
        gus_fmt(buf, sizeof buf, tui_str(STR_AD_ROOM), (unsigned long)kb,
                (unsigned)(left / 10));
        io_printf(k->w, "%s: %s%s", path, buf, os_names_83() ? "\r\n" : "\n");
    }
    if (rc == GE_OK)
        rc = mt_walk(path, one, k);
    if (rc != GE_OK) {
        k->failed++;
        line(k, path, STR_AD_CANNOT, rc);
    }
    return rc;
}
#endif
