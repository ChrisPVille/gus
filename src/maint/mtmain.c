/* mtmain.c -- gus dump, gus journal and gus migrate: commands without a
 * screen. Exit status 0; 1 if something was wrong, with a line about it. */
#include "mt_int.h"
#include "gusres.h"
#include <string.h>

#define BUF 512U
#define DEPTH 16                /* directories below each other */

/* ================= output ================= */

int mt_complain(u16 fmt, const char *what, int status)
{
    char buf[200];

    gus_fmt(buf, sizeof buf, tui_str(fmt), what, tui_reason(status));
    gus_strlcat(buf, os_names_83() ? "\r\n" : "\n", sizeof buf);
    (void)os_write(OS_STDERR, buf, (u16)strlen(buf));
    return 1;
}

void mt_nl(IoWr *w)
{
    io_puts(w, os_names_83() ? "\r\n" : "\n");
}

static void put_text(IoWr *w, const char *s)
{
    for (; *s; s++)
        if (*s == '\n')
            mt_nl(w);
        else
            io_putc(w, (u8)*s);
}

/* ================= files ================= */

typedef struct Level {
    OsDir dir;
    OsDirEnt e;
    char path[GUS_PATH_MAX];
} Level;

static int walk(const char *path, MtFile fn, void *ctx, int depth)
{
    Level *v;
    int r;

    if (depth == DEPTH)
        return GE_TOOBIG;
    v = (Level *)mem_palloc(sizeof *v);
    if (v == NULL)
        return GE_NOMEM;
    r = os_opendir(&v->dir, path);
    if (r == GE_OK) {
        while ((r = os_readdir(&v->dir, &v->e)) == GE_OK) {
            if (v->e.is_link)
                continue;
            r = os_path_join(v->path, sizeof v->path, path, v->e.name);
            if (r == GE_OK)
                r = v->e.is_dir ? walk(v->path, fn, ctx, depth + 1)
                                : fn(ctx, v->path);
            if (r != GE_OK)
                break;
        }
        if (r == GE_EOF)
            r = GE_OK;
        os_closedir(&v->dir);
    }
    mem_pfree(v);
    return r;
}

int mt_walk(const char *path, MtFile fn, void *ctx)
{
    OsStat st;
    int r = os_stat(path, &st);

    if (r != GE_OK)
        return r;
    return st.is_dir ? walk(path, fn, ctx, 0) : fn(ctx, path);
}

int mt_beside(char *buf, u16 size, const char *path, const char *letters)
{
    OsStat st;
    u16 n = gus_strlcpy(buf, path, size);

    if (n + 2U > size || strlen(os_path_ext(path)) < 2)
        return GE_TOOBIG;
    if (strlen(os_path_ext(path)) == 2)
        n++;
    buf[n] = 0;
    for (; *letters; letters++) {
        buf[n - 1] = *letters;
        if (os_stat(buf, &st) == GE_NOTFOUND)
            return GE_OK;
    }
    return GE_EXISTS;
}

int mt_copy(const char *from, const char *to)
{
    u8 *buf = (u8 *)mem_palloc(4096);
    OsFile in, out;
    OsStat st;
    i16 n = 0;
    int r;

    if (buf == NULL)
        return GE_NOMEM;
    r = os_stat(from, &st);
    in = r == GE_OK ? os_open(from, OS_RD) : r;
    out = in >= 0 ? os_create_like(to, &st) : in;
    if (out < 0) {
        if (in >= 0)
            os_close(in);
        mem_pfree(buf);
        return out;
    }
    while ((n = os_read(in, buf, 4096)) > 0) {
        n = os_write(out, buf, (u16)n);
        if (n < 0)
            break;
    }
    os_close(in);
    r = os_close_sync(out);
    if (n < 0)
        r = n;
    if (r != GE_OK)
        os_remove(to);
    mem_pfree(buf);
    return r;
}

/* ================= the commands ================= */

typedef struct Job {
    IoWr w;
    u8 write;                   /* --repair, --write */
    u8 all;                     /* --all: also what is in order */
    u8 bad;
    u16 seen, wrong;
    MtJournal j;
    char path[GUS_PATH_MAX];
} Job;

#ifdef GUS_FULL
static void row(Job *k, const char *path, u16 text)
{
    io_puts(&k->w, path);
    io_puts(&k->w, ": ");
    io_puts(&k->w, tui_str(text));
}
#endif

static int one_dump(void *ctx, const char *path)
{
    Job *k = (Job *)ctx;
    int r = mt_dump(path, &k->w);

    io_flush(&k->w);
    if (io_wr_err(&k->w) != GE_OK)
        return io_wr_err(&k->w);
    if (r != GE_OK) {
        k->bad = 1;
        mt_complain(STR_MT_CANNOT, path, r);
    }
    return GE_OK;
}

#ifdef GUS_FULL
static int one_journal(void *ctx, const char *path)
{
    static const u16 texts[] = {
        STR_MT_J_NONE, STR_MT_J_GOOD, STR_MT_J_WORK, STR_MT_J_BUSY,
        STR_MT_J_TAIL, STR_MT_J_HEAD, STR_MT_J_FIXED
    };
    Job *k = (Job *)ctx;
    int r = mt_journal(path, k->write, &k->j);

    if (r != GE_OK) {
        k->bad = 1;
        mt_complain(STR_MT_CANNOT, path, r);
        return GE_OK;
    }
    if (k->j.state == MT_J_TAIL || k->j.state == MT_J_HEAD)
        k->bad = 1;
    k->seen++;
    if (k->j.state <= MT_J_GOOD && !k->all)
        return GE_OK;
    if (k->j.state > MT_J_BUSY)
        k->wrong++;
    row(k, path, texts[k->j.state]);
    if (k->j.state == MT_J_FIXED)
        io_puts(&k->w, k->j.kept);
    if (k->j.state != MT_J_NONE && k->j.state != MT_J_BUSY) {
        io_puts(&k->w, " (");
        io_put_u32(&k->w, k->j.entries);
        io_puts(&k->w, tui_str(STR_MT_ENTRIES));
        io_putc(&k->w, ')');
    }
    mt_nl(&k->w);
    return io_wr_err(&k->w);
}

/* Of a tree only the journals. */
static int tree_journal(void *ctx, const char *path)
{
    return mt_is_journal(path) ? one_journal(ctx, path) : GE_OK;
}

static int one_migrate(void *ctx, const char *path)
{
    Job *k = (Job *)ctx;
    const char *kind = "";
    int major = 0, r, v = mt_version(path, &kind, &major);

    if (v < 0) {
        k->bad = 1;
        mt_complain(STR_MT_CANNOT, path, v);
        return GE_OK;
    }
    if (v == MT_V_OTHER)
        return GE_OK;
    k->seen++;
    if (v == MT_V_NOW && !k->all)
        return GE_OK;
    if (v == MT_V_OLD && k->write) {
        r = mt_migrate(path, k->path, sizeof k->path);
        if (r != GE_OK) {
            k->bad = 1;
            mt_complain(r == GE_LOCKED || r == GE_BUSY ? STR_MT_V_OPEN
                        : STR_MT_CANNOT, path, r);
            return GE_OK;
        }
        row(k, path, STR_MT_V_DONE);
        io_puts(&k->w, k->path);
    } else {
        if (v == MT_V_NEWER)
            k->bad = 1;
        row(k, path, v == MT_V_NOW ? STR_MT_V_NOW : v == MT_V_OLD
                     ? STR_MT_V_OLD : STR_MT_V_NEWER);
        io_printf(&k->w, " (%s %d)", kind, major);
    }
    if (v != MT_V_NOW)
        k->wrong++;
    mt_nl(&k->w);
    return io_wr_err(&k->w);
}
#endif

/* gus dump|journal|migrate [OPTION]... FILE... ; `option` is the one that
 * allows changes, NULL if there is none. */
static int command(int argc, char **argv, u16 usage, const char *option,
                   MtFile one, MtFile tree)
{
    Job *k;
    u8 *buf;
    OsStat st;
    int i, r, files = 0, status;

    k = (Job *)mem_pcalloc(sizeof *k);
    buf = (u8 *)mem_palloc(BUF);
    if (k == NULL || buf == NULL) {
        mem_pfree(k);
        mem_pfree(buf);
        return mt_complain(STR_MT_CANNOT, argv[0], GE_NOMEM);
    }
    io_wr_file(&k->w, OS_STDOUT, buf, BUF);
    for (i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--", 2) != 0) {
            files++;
        } else if (strcmp(argv[i], "--all") == 0) {
            k->all = 1;
        } else if (option != NULL && strcmp(argv[i], option) == 0) {
            k->write = 1;
        } else {
            files = 0;
            break;
        }
    }
    if (files == 0) {
        r = i < argc && strcmp(argv[i], "--help") == 0;
        k->w.f = r ? OS_STDOUT : OS_STDERR;
        put_text(&k->w, tui_str(usage));
        io_flush(&k->w);
        mem_pfree(k);
        mem_pfree(buf);
        return !r;
    }
    for (i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--", 2) == 0)
            continue;
        r = os_stat(argv[i], &st);
        if (r == GE_OK)
            r = mt_walk(argv[i], st.is_dir ? tree : one, k);
        if (r != GE_OK) {
            k->bad = 1;
            mt_complain(STR_MT_CANNOT, argv[i], r);
        }
        if (io_wr_err(&k->w) != GE_OK)
            break;
    }
    if (option != NULL) {
        io_printf(&k->w, tui_str(STR_MT_SUM), (unsigned)k->seen,
                  (unsigned)k->wrong);
        mt_nl(&k->w);
    }
    r = io_flush(&k->w);
    status = r != GE_OK || k->bad;
    mem_pfree(k);
    mem_pfree(buf);
    return status;
}

static int dump_batch(int argc, char **argv)
{
    return command(argc, argv, STR_MT_USE_DUMP, NULL, one_dump, one_dump);
}

#ifdef GUS_FULL
static int journal_batch(int argc, char **argv)
{
    return command(argc, argv, STR_MT_USE_JOURNAL, "--repair", one_journal,
                   tree_journal);
}

static int migrate_batch(int argc, char **argv)
{
    return command(argc, argv, STR_MT_USE_MIGRATE, "--write", one_migrate,
                   one_migrate);
}
#endif

const GusModule dump_module = {
    "dump", "Print a binary file as text", NULL, NULL, NULL, dump_batch, NULL
};
#ifdef GUS_FULL
const GusModule journal_module = {
    "journal", "Check and repair journals", NULL, NULL, NULL, journal_batch,
    NULL
};
const GusModule migrate_module = {
    "migrate", "Bring files of older versions up to date", NULL, NULL, NULL,
    migrate_batch, NULL
};
#endif
