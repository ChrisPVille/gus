/* gdstore.c -- the store of the workgroup server: its settings, its users, the
 * library and the log (docs/phase3/server.md, 4.4). One flat library for now: every
 * document lies in lib/ itself. */
#include "gusd.h"
#include "guscore.h"
#include "gusio.h"
#include "gusmem.h"
#include "gusedit.h"
#include "gusrec.h"
#include "gusres.h"
#include "gustui.h"
#include "ca_int.h"
#include <string.h>

GdStore gd;

/* ================= types ================= */

/* Record sets by their schemas: the modules themselves, with their windows, are not in
 * this program. */
static int cards_create(void **m)
{
    return rec_type_create(m, tui_str(STR_CD_SCHEMA));
}

static int cards_load(void **m, IoRd *r)
{
    return rec_type_load(m, r, tui_str(STR_CD_SCHEMA));
}

static const DocType cards_type = { "cards", "grf", cards_create, cards_load,
                                    REC_TYPE_REST };

static int cal_create(void **m)
{
    return rec_type_create(m, tui_str(STR_CL_SCHEMA));
}

static int cal_load(void **m, IoRd *r)
{
    return rec_type_load(m, r, tui_str(STR_CL_SCHEMA));
}

static const DocType cal_type = { "cal", "grf", cal_create, cal_load,
                                  REC_TYPE_REST };

#define TYPES 4
const DocType *const gd_types[TYPES + 1] = {
    &ed_doctype_write, &ca_doctype, &cards_type, &cal_type, NULL
};

/* Whether a schema has this one's name: the first word in it. */
static int schema_is(const char *schema, const char *name)
{
    const char *p = gus_strstr(schema, "%schema ", 0);
    const u16 n = (u16)strlen(name);

    return p != NULL && strncmp(p + 8, name, n) == 0 &&
           (p[8 + n] == '\0' || p[8 + n] == ' ' || p[8 + n] == '\n');
}

static int type_of(const char *path, const char *name)
{
    const char *ext = os_path_ext(name);
    char schema[REC_NAME_MAX];
    int i;

    for (i = 0; i < TYPES; i++) {
        if (strcmp(ext, gd_types[i]->ext) != 0)
            continue;
        if (i < 2)
            return i;
        if (rec_file_schema(path, schema, sizeof schema) != GE_OK)
            return GE_UNSUPPORTED;
        if (schema_is(tui_str(i == 2 ? STR_CD_SCHEMA : STR_CL_SCHEMA), schema))
            return i;
    }
    return GE_UNSUPPORTED;
}

/* ================= the log ================= */

#define LOG_MAX 1048576UL

static OsFile log_file = -1;
static u32 log_size;
static u8 log_shown;

static void log_begin(void)
{
    char path[GUS_PATH_MAX];
    i32 at;

    log_file = -1;
    if (gd_path(path, "log") != GE_OK)
        return;
    log_file = os_open(path, OS_WR | OS_CREATE | OS_APPEND);
    at = log_file >= 0 ? os_seek(log_file, 0, OS_SEEK_END) : 0;
    log_size = at > 0 ? (u32)at : 0;
}

void gd_log_open(int shown)
{
    log_shown = (u8)shown;
    log_begin();
}

void gd_log_close(void)
{
    if (log_file >= 0)
        os_close(log_file);
    log_file = -1;
}

void gd_log(const char *fmt, ...)
{
    static char line[400];
    char was[GUS_PATH_MAX], old[GUS_PATH_MAX];
    const u32 now = os_time();
    GusDate d;
    va_list ap;
    u16 n, i;

    gus_date_from_time(now + (u32)os_tz_offset(now), &d);
    gus_fmt_date(line, &d);
    n = (u16)strlen(line);
    line[n++] = ' ';
    gus_fmt_hm(line + n, &d);
    n = (u16)strlen(line);
    n = (u16)(n + gus_fmt(line + n, 16, ":%02d ", (int)(now % 60)));
    va_start(ap, fmt);
    (void)gus_vfmt(line + n, (u16)(sizeof line - n - 1), fmt, ap);
    va_end(ap);
    n = (u16)strlen(line);
    for (i = 0; i < n; i++)
        if ((u8)line[i] < ' ' || line[i] == 0x7F)
            line[i] = '?';
    line[n++] = '\n';
    if (log_shown)
        (void)os_write(OS_STDOUT, line, n);
    if (log_file < 0)
        return;
    /* A full disk loses lines, and nothing else. */
    (void)os_write(log_file, line, n);
    log_size += n;
    if (log_size >= LOG_MAX && gd_path(was, "log") == GE_OK &&
        gd_path(old, "log.1") == GE_OK) {
        os_close(log_file);
        (void)os_rename(was, old);
        log_begin();
    }
}

const char *gd_why(int rc)
{
    switch (rc) {
    case GE_NOMEM: return "no memory";
    case GE_NOTFOUND: return "not found";
    case GE_EXISTS: return "it exists";
    case GE_LOCKED: return "somebody has it";
    case GE_FORMAT: return "damaged";
    case GE_VERSION: return "another version";
    case GE_RANGE: return "out of range";
    case GE_TOOBIG: return "too big";
    case GE_PERM: return "not allowed";
    case GE_UNSUPPORTED: return "not possible";
    case GE_EOF: return "ended by the other side";
    case GE_BUSY: return "busy";
    case GE_FULL: return "the disk is full";
    default: return "it could not be read or written";
    }
}

/* ================= files ================= */

int gd_path(char *buf, const char *name)
{
    return os_path_join(buf, GUS_PATH_MAX, gd.dir, name);
}

/* The file that is being written. */
static struct {
    IoWr w;
    OsFile f;
    char path[GUS_PATH_MAX], tmp[GUS_PATH_MAX];
    u8 buf[512];
} text;

int gd_put_begin(const char *path, IoWr **w)
{
    *w = &text.w;
    (void)gus_strlcpy(text.path, path, sizeof text.path);
    if (gus_fmt(text.tmp, sizeof text.tmp, "%s.new", path) >= sizeof text.tmp)
        return GE_TOOBIG;
    text.f = os_open(text.tmp, OS_WR | OS_CREATE | OS_TRUNC);
    if (text.f < 0)
        return text.f;
    io_wr_file(&text.w, text.f, text.buf, sizeof text.buf);
    return GE_OK;
}

static int put_begin(const char *name)
{
    char path[GUS_PATH_MAX];
    IoWr *w;
    int rc = gd_path(path, name);

    return rc == GE_OK ? gd_put_begin(path, &w) : rc;
}

int gd_put_end(void)
{
    int rc = io_flush(&text.w), rc2 = os_close_sync(text.f);

    if (rc == GE_OK)
        rc = rc2;
    if (rc == GE_OK)
        rc = os_rename(text.tmp, text.path);
    if (rc != GE_OK) {
        (void)os_remove(text.tmp);
        return rc;
    }
    /* It counts only when it has its name for good: what it says is told to clients. */
    text.path[os_path_base(text.path) - text.path] = '\0';
    return os_srv_dir_sync(text.path);
}

static IoRd rd;
static u8 rdbuf[1024];

int gd_get_begin(const char *path, OsFile *f)
{
    *f = os_open(path, OS_RD);
    if (*f < 0)
        return *f;
    io_rd_file(&rd, *f, rdbuf, sizeof rdbuf);
    return GE_OK;
}

static int get_begin(const char *name, OsFile *f)
{
    char path[GUS_PATH_MAX];
    const int rc = gd_path(path, name);

    return rc == GE_OK ? gd_get_begin(path, f) : rc;
}

int gd_get_line(char *line, u16 size, char **v, u16 *no)
{
    char *p;
    i16 n;
    int more;

    for (;;) {
        n = io_get_line(&rd, line, size, &more);
        if (n == GE_EOF)
            return 0;
        ++*no;
        if (n < 0)
            return n == GE_TOOBIG ? GE_FORMAT : n;
        while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\t'))
            line[--n] = '\0';
        if (n == 0 || line[0] == '#')
            continue;
        for (p = line; *p != '\0' && *p != ' ' && *p != '\t'; p++)
            ;
        while (*p == ' ' || *p == '\t')
            *p++ = '\0';
        *v = p;
        return 1;
    }
}

/* ================= settings ================= */

static int number(const char *s, i32 min, i32 max, i32 *v)
{
    const int n = gus_atoi(s, v);

    return n > 0 && s[n] == '\0' && *v >= min && *v <= max;
}

static void defaults(GdSet *s)
{
    memset(s, 0, sizeof *s);
    if (os_host_name(s->name, sizeof s->name) != GE_OK)
        (void)gus_strlcpy(s->name, "gusd", sizeof s->name);
    s->memory = 3072;
    s->links = 16;
    s->sync = 5;
    s->pace = 100;
    s->stretch = LK_STRETCH;
}

/* One word of gusd.conf. 0: it is not right. */
static int set_word(GdSet *s, const char *w, const char *v)
{
    i32 x;

    if (strcmp(w, "name") == 0)
        return *v != '\0' &&
               gus_strlcpy(s->name, v, sizeof s->name) < sizeof s->name;
    if (strcmp(w, "listen") == 0) {
        /* tcp: and tty: come with step L15. */
        if (strncmp(v, "unix:", 5) != 0 || s->nlisten == GD_LISTEN ||
            strlen(v) >= sizeof s->listen[0])
            return 0;
        (void)gus_strlcpy(s->listen[s->nlisten++], v, sizeof s->listen[0]);
        return 1;
    }
    if (strcmp(w, "memory") == 0 && number(v, 256, 262144L, &x))
        s->memory = (u32)x;
    else if (strcmp(w, "links") == 0 && number(v, 1, GD_LINKS_MAX, &x))
        s->links = (u16)x;
    else if (strcmp(w, "sync") == 0 && number(v, 1, 3600, &x))
        s->sync = (u16)x;
    else if (strcmp(w, "pace") == 0 && number(v, 100, 60000L, &x))
        s->pace = (u16)x;
    else if (strcmp(w, "stretch") == 0 && number(v, 1, LK_ROUNDS_MAX, &x))
        s->stretch = (u16)x;
    else if (strcmp(w, "protect") == 0 && strcmp(v, "none") == 0)
        return 1;
    else
        /* Known, and of later steps. */
        return strcmp(w, "gather") == 0 || strcmp(w, "nice") == 0 ||
               strcmp(w, "trash") == 0;
    return 1;
}

static int read_conf(char *why, u16 size)
{
    static GdSet s;
    char line[GUS_PATH_MAX + 32], sock[GUS_PATH_MAX], *v;
    OsFile f = -1;
    u16 no = 0;
    int rc = get_begin("gusd.conf", &f), k = 0;

    defaults(&s);
    if (rc == GE_OK) {
        while ((k = gd_get_line(line, sizeof line, &v, &no)) > 0)
            if (!set_word(&s, line, v)) {
                k = GE_FORMAT;
                break;
            }
        os_close(f);
        if (k < 0) {
            (void)gus_fmt(why, size, "gusd.conf, line %u: %s %s", (unsigned)no,
                          line, v);
            return k;
        }
    } else if (rc != GE_NOTFOUND) {
        (void)gus_fmt(why, size, "gusd.conf: %s", gd_why(rc));
        return rc;
    }
    if (s.nlisten == 0) {
        rc = gd_path(sock, "sock");
        if (rc != GE_OK)
            return rc;
        (void)gus_fmt(s.listen[0], sizeof s.listen[0], "unix:%s", sock);
        s.nlisten = 1;
    }
    gd.set = s;
    return GE_OK;
}

/* ================= the number of the store ================= */

static int write_number(void)
{
    char hex[3];
    u16 i;
    int rc = put_begin("store");

    if (rc != GE_OK)
        return rc;
    io_puts(&text.w, "%gus store 1\nnumber ");
    for (i = 0; i < 8; i++) {
        (void)gus_fmt(hex, sizeof hex, "%02x", (unsigned)gd.number[i]);
        io_puts(&text.w, hex);
    }
    (void)gus_fmt((char *)rdbuf, sizeof rdbuf, "\nnext %lu\n",
                  (unsigned long)gd.next);
    io_puts(&text.w, (char *)rdbuf);
    return gd_put_end();
}

static int nibble(int c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static int read_number(void)
{
    char line[80], *v;
    OsFile f;
    u16 no = 0, i;
    i32 next = 0;
    int rc = get_begin("store", &f), got = 0;

    if (rc != GE_OK)
        return rc;
    while ((rc = gd_get_line(line, sizeof line, &v, &no)) > 0) {
        if (strcmp(line, "%gus") == 0)
            got |= strcmp(v, "store 1") == 0 ? 1 : 0;
        else if (strcmp(line, "number") == 0 && strlen(v) == 16) {
            for (i = 0; i < 16 && nibble(v[i]) >= 0; i++)
                gd.number[i / 2] = (u8)(gd.number[i / 2] << 4 | nibble(v[i]));
            got |= i == 16 ? 2 : 0;
        } else if (strcmp(line, "next") == 0 &&
                   number(v, GD_FIRST, 0x7FFFFFFFL, &next)) {
            gd.next = (u32)next;
            got |= 4;
        }
    }
    os_close(f);
    return rc < 0 ? rc : got == 7 ? GE_OK : GE_FORMAT;
}

int gd_store_read(char *why, u16 size)
{
    int rc = read_number();

    if (rc != GE_OK) {
        (void)gus_fmt(why, size, "%s is no store: %s", gd.dir, gd_why(rc));
        return rc;
    }
    return read_conf(why, size);
}

/* ================= the lock ================= */

int gd_store_lock(void)
{
    char path[GUS_PATH_MAX], pid[16];
    u32 size;
    u16 n;
    int rc = gd_path(path, "gusd.pid");

    if (rc != GE_OK)
        return rc;
    gd.lock = os_open_locked(path, NULL, &size);
    if (gd.lock < 0)
        return gd.lock;
    (void)os_truncate(gd.lock, 0);
    (void)os_seek(gd.lock, 0, OS_SEEK_SET);
    n = gus_fmt(pid, sizeof pid, "%lu\n", (unsigned long)os_pid());
    (void)os_write(gd.lock, pid, n);
    return GE_OK;
}

void gd_store_unlock(void)
{
    if (gd.lock < 0)
        return;
    /* The file stays: who removed it could take the next one's. */
    (void)os_truncate(gd.lock, 0);
    os_close(gd.lock);
    gd.lock = -1;
}

/* ================= users ================= */

static int users_room(void)
{
    if (gd.users.u == NULL) {
        gd.users.u = (LkUser *)mem_palloc((u16)(GD_USERS * sizeof(LkUser)));
        gd.users.max = GD_USERS;
    }
    return gd.users.u != NULL ? GE_OK : GE_NOMEM;
}

int gd_users_read(void)
{
    char path[GUS_PATH_MAX];
    int rc = users_room();

    if (rc == GE_OK)
        rc = gd_path(path, "users");
    return rc == GE_OK ? lk_users_read(&gd.users, path) : rc;
}

int gd_users_write(void)
{
    char path[GUS_PATH_MAX];
    int rc = gd_path(path, "users");

    return rc == GE_OK ? lk_users_write(&gd.users, path) : rc;
}

int gd_form(const char *name, const char *pass, u16 n, LkForm *f)
{
    LkLogin *l = (LkLogin *)mem_pcalloc(sizeof *l);
    int rc;

    if (l == NULL)
        return GE_NOMEM;
    rc = lk_new_begin(l, name, (const u8 *)pass, n, gd.set.stretch);
    if (rc >= 0) {
        while (lk_stretch(l, 64) > 0)
            ;
        rc = lk_new_form(l, f);
    }
    lk_wipe(l, sizeof *l);
    mem_pfree(l);
    return rc < 0 ? rc : GE_OK;
}

/* ================= a new store ================= */

static const char conf[] =
    "# The settings of gusd: a word and a value. Lines with # are not read.\n"
    "#name     what clients show; else the name of the machine\n"
    "#listen   unix:PATH, may come several times; else the file sock here\n"
    "#memory   KB for documents and links: 3072\n"
    "#links    at a time: 16\n"
    "#sync     seconds after which changes are forced to the disk: 5\n"
    "#pace     ms between two batches of a client: 100\n"
    "#stretch  rounds of stretching for new passwords: 16\n";

int gd_store_make(const char *pass, u16 n)
{
    char path[GUS_PATH_MAX];
    LkUser u;
    LkB2s *b;
    OsStat st;
    int rc;

    rc = os_mkdir(gd.dir);
    if (rc != GE_OK && rc != GE_EXISTS)
        return rc;
    rc = gd_path(path, "store");
    if (rc != GE_OK)
        return rc;
    if (os_stat(path, &st) == GE_OK)
        return GE_EXISTS;
    rc = os_srv_searchable(gd.dir);
    if (rc == GE_OK)
        rc = gd_store_lock();
    if (rc != GE_OK)
        return rc;
    (void)gd_path(path, "lib");
    rc = os_mkdir(path);
    if (rc == GE_EXISTS)
        rc = GE_OK;
    defaults(&gd.set);
    if (rc == GE_OK)
        rc = users_room();
    if (rc == GE_OK)
        rc = lk_users_begin(&gd.users, gd.users.u, gd.users.max);
    memset(&u, 0, sizeof u);
    (void)gus_strlcpy(u.name, "admin", sizeof u.name);
    (void)gus_strlcpy(u.full, "Administrator", sizeof u.full);
    u.flags = LK_AUTH_ADMIN;
    if (rc == GE_OK)
        rc = gd_form(u.name, pass, n, &u.form);
    if (rc == GE_OK)
        rc = lk_users_put(&gd.users, &u);
    if (rc == GE_OK)
        rc = gd_users_write();
    if (rc == GE_OK)
        rc = put_begin("gusd.conf");
    if (rc == GE_OK) {
        io_puts(&text.w, conf);
        rc = gd_put_end();
    }
    b = (LkB2s *)mem_palloc(sizeof *b);
    if (rc == GE_OK && b == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK && (rc = lk_fresh(b, gd.number, 8)) > 0)
        rc = GE_OK;
    mem_pfree(b);
    gd.next = GD_FIRST;
    /* Last: with this file it is a store. */
    if (rc == GE_OK)
        rc = write_number();
    gd_store_unlock();
    return rc;
}

/* ================= the library ================= */

static GdEntry *entry_named(const char *name)
{
    u16 i;

    for (i = 0; i < gd.nentries; i++)
        if (strcmp(gd.entry[i].name, name) == 0)
            return &gd.entry[i];
    return NULL;
}

GdEntry *gd_entry(u32 no)
{
    u16 i;

    for (i = 0; i < gd.nentries; i++)
        if (gd.entry[i].no == no)
            return gd.entry[i].here ? &gd.entry[i] : NULL;
    return NULL;
}

int gd_entry_path(const GdEntry *e, char *buf)
{
    char lib[GUS_PATH_MAX];
    const int rc = gd_path(lib, "lib");

    return rc == GE_OK ? os_path_join(buf, GUS_PATH_MAX, lib, e->name) : rc;
}

static GdEntry *entry_add(u32 no, const char *name)
{
    GdEntry *e;

    if (gd.nentries == GD_ENTRIES)
        return NULL;
    e = &gd.entry[gd.nentries++];
    memset(e, 0, sizeof *e);
    e->no = no;
    (void)gus_strlcpy(e->name, name, sizeof e->name);
    return e;
}

static int read_index(void)
{
    char line[LK_NAME_MAX + 16], *v;
    OsFile f;
    u16 no = 0;
    i32 x;
    int rc = get_begin("index", &f);

    gd.nentries = 0;
    if (rc != GE_OK)
        return rc == GE_NOTFOUND ? GE_OK : rc;
    while ((rc = gd_get_line(line, sizeof line, &v, &no)) > 0)
        if (number(line, GD_FIRST, 0x7FFFFFFFL, &x) && (u32)x < gd.next &&
            gd_entry((u32)x) == NULL &&
            lk_name_ok((const u8 *)v, (u16)strlen(v)) && entry_named(v) == NULL)
            (void)entry_add((u32)x, v);
    os_close(f);
    return rc;
}

static int write_index(void)
{
    char line[LK_NAME_MAX + 16];
    u16 i;
    int rc = put_begin("index");

    if (rc != GE_OK)
        return rc;
    io_puts(&text.w, "%gus index 1\n");
    for (i = 0; i < gd.nentries; i++) {
        (void)gus_fmt(line, sizeof line, "%lu %s\n",
                      (unsigned long)gd.entry[i].no, gd.entry[i].name);
        io_puts(&text.w, line);
    }
    return gd_put_end();
}

/* Gives the new ones their numbers in the order of their names, whatever order the
 * directory has. */
static void number_new(void)
{
    GdEntry *a, *b, e;
    u16 i, k;

    for (i = 0; i < gd.nentries; i++) {
        a = &gd.entry[i];
        if (a->no != 0)
            continue;
        for (k = (u16)(i + 1); k < gd.nentries; k++) {
            b = &gd.entry[k];
            if (b->no == 0 && strcmp(b->name, a->name) < 0) {
                e = *a;
                *a = *b;
                *b = e;
            }
        }
        a->no = gd.next++;
    }
}

int gd_library(void)
{
    OsDir dir;
    OsDirEnt de;
    char lib[GUS_PATH_MAX], path[GUS_PATH_MAX];
    GdEntry *e;
    u16 fresh = 0;
    int rc, t;

    if (gd.entry == NULL)
        gd.entry = (GdEntry *)mem_palloc((u16)(GD_ENTRIES * sizeof(GdEntry)));
    if (gd.entry == NULL)
        return GE_NOMEM;
    rc = read_index();
    if (rc == GE_OK)
        rc = gd_path(lib, "lib");
    if (rc == GE_OK)
        rc = os_opendir(&dir, lib);
    if (rc != GE_OK)
        return rc;
    while (os_readdir(&dir, &de) == GE_OK) {
        if (de.is_dir || de.name[0] == '.' ||
            !lk_name_ok((const u8 *)de.name, (u16)strlen(de.name)) ||
            os_path_join(path, sizeof path, lib, de.name) != GE_OK)
            continue;
        t = type_of(path, de.name);
        if (t < 0) {
            gd_log("library: %s is no document that can be shared", de.name);
            continue;
        }
        e = entry_named(de.name);
        if (e == NULL) {
            e = entry_add(0, de.name);
            fresh++;
        }
        if (e == NULL) {
            gd_log("library: no room for %s: %d documents are the most", de.name,
                   GD_ENTRIES);
            fresh--;
            continue;
        }
        e->type = (u8)t;
        e->here = 1;
    }
    os_closedir(&dir);
    if (fresh == 0)
        return GE_OK;
    number_new();
    /* First that the numbers are used, then what has them. */
    rc = write_number();
    return rc == GE_OK ? write_index() : rc;
}
