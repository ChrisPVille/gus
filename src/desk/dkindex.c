/* dkindex.c -- the search index as the user sees it (DK-17): gus index, for
 * cron, and the same in a dialog.
 *
 * Settings: index.dirs, up to four directories separated by ';' (else that of
 * the user's documents and that of the suite); index.file, an index made
 * elsewhere, whose directories are then those of index.dirs, in its order. */
#include "gus.h"
#include "guscore.h"
#include "gusfind.h"
#include "app_int.h"
#include "desk_int.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

typedef struct Roots {
    char dir[FIND_ROOTS][GUS_PATH_MAX];
    const char *root[FIND_ROOTS];
    int n;
} Roots;

/* <config>/index/words.gfi. */
static int own_path(char *buf, u16 size, int make)
{
    char dir[GUS_PATH_MAX];
    int rc = os_dir_config(buf, size);

    if (rc == GE_OK)
        rc = os_path_join(dir, sizeof dir, buf, "index");
    if (rc == GE_OK && make) {
        rc = os_mkdir(dir);
        if (rc == GE_EXISTS)
            rc = GE_OK;
    }
    return rc == GE_OK ? os_path_join(buf, size, dir, "words.gfi") : rc;
}

void dk_index_use(void)
{
    char path[GUS_PATH_MAX];
    const char *file = app_setting("index.file", "");

    if (*file)
        find_index_set(file, app_setting("index.dirs", ""));
    else
        find_index_set(own_path(path, sizeof path, 0) == GE_OK ? path : NULL,
                       NULL);
    find_set_source(&find_index_source);
}

static int add_root(Roots *r, const char *dir, u16 n)
{
    char typed[GUS_PATH_MAX], cwd[GUS_PATH_MAX];
    int rc;

    if (n == 0)
        return GE_OK;
    if (r->n == FIND_ROOTS || n >= sizeof typed)
        return GE_TOOBIG;
    memcpy(typed, dir, n);
    typed[n] = 0;
    rc = os_getcwd(cwd, sizeof cwd);
    if (rc == GE_OK)
        rc = dk_resolve(r->dir[r->n], GUS_PATH_MAX, cwd, typed);
    if (rc == GE_OK) {
        r->root[r->n] = r->dir[r->n];
        r->n++;
    }
    return rc;
}

/* The directories of the setting, or those that Find in Files looks in. */
static int usual_roots(Roots *r)
{
    char dir[GUS_PATH_MAX];
    const char *s = app_setting("index.dirs", "");
    u16 n;
    int rc = GE_OK;

    r->n = 0;
    for (; *s && rc == GE_OK; s += n + (s[n] == ';')) {
        n = (u16)strcspn(s, ";");
        rc = add_root(r, s, n);
    }
    if (rc != GE_OK || r->n > 0)
        return rc;
    rc = os_dir_home(dir, sizeof dir);
    s = app_setting("home.dir", dir);
    if (rc == GE_OK)
        rc = add_root(r, s, (u16)strlen(s));
    if (rc == GE_OK && os_dir_data(dir, sizeof dir) == GE_OK)
        rc = add_root(r, dir, (u16)strlen(dir));
    return rc;
}

/* Makes it. progress: called now and then, nonzero stops. */
static int make(const Roots *r, int all, int (*progress)(u16),
                FindIndexStats *st)
{
    char path[GUS_PATH_MAX];
    FindIndexer *x;
    u16 n = 0;
    int rc = own_path(path, sizeof path, 1);

    memset(st, 0, sizeof *st);
    dk_find_types();
    if (rc == GE_OK)
        rc = find_index_begin(&x, path, r->root, r->n, all);
    if (rc != GE_OK)
        return rc;
    do {
        rc = find_index_step(x);
        if (rc == GE_BUSY && progress != NULL && (++n & 15) == 0 &&
            progress((u16)(n >> 4) % 1000))
            rc = GE_CANCEL;
    } while (rc == GE_BUSY);
    find_index_stats(x, st);
    find_index_end(x);
    return rc == GE_EOF ? GE_OK : rc;
}

/* ================= gus index ================= */

static void say(int err, const char *s)
{
    char buf[400];
    const char *nl = os_names_83() ? "\r\n" : "\n";
    u16 n = 0;

    for (; *s && n < sizeof buf - 3; s++)
        if (*s == '\n') {
            strcpy(buf + n, nl);
            n = (u16)(n + strlen(nl));
        } else {
            buf[n++] = *s;
        }
    (void)os_write(err ? OS_STDERR : OS_STDOUT, buf, n);
}

static int index_batch(int argc, char **argv)
{
    Roots *r = (Roots *)mem_pcalloc(sizeof *r);
    FindIndexStats st;
    char buf[200];
    int i, all = 0, quiet = 0, rc = r != NULL ? GE_OK : GE_NOMEM;

    for (i = 1; i < argc && rc == GE_OK; i++) {
        if (strcmp(argv[i], "--all") == 0)
            all = 1;
        else if (strcmp(argv[i], "--quiet") == 0)
            quiet = 1;
        else if (strncmp(argv[i], "--", 2) == 0) {
            mem_pfree(r);
            rc = strcmp(argv[i], "--help") != 0;
            say(rc, tui_str(STR_DI_USE));
            return rc;
        } else {
            rc = add_root(r, argv[i], (u16)strlen(argv[i]));
        }
    }
    if (rc == GE_OK && r->n == 0)
        rc = usual_roots(r);
    if (rc == GE_OK)
        rc = make(r, all, NULL, &st);
    mem_pfree(r);
    if (rc != GE_OK) {
        gus_fmt(buf, sizeof buf, tui_str(STR_DI_FAILED),
                rc == GE_LOCKED ? tui_str(STR_DI_LOCKED) : tui_reason(rc));
        say(1, buf);
        return 1;
    }
    if (!quiet) {
        gus_fmt(buf, sizeof buf, tui_str(STR_DI_DONE),
                (unsigned long)st.files, (unsigned long)st.read,
                (unsigned long)st.words, (unsigned long)(st.bytes + 1023) /
                1024);
        gus_strlcat(buf, "\n", sizeof buf);
        say(0, buf);
    }
    if (st.full) {
        gus_fmt(buf, sizeof buf, tui_str(STR_DI_FULL),
                (unsigned long)st.files);
        gus_strlcat(buf, "\n", sizeof buf);
        say(1, buf);
    }
    return 0;
}

const GusModule index_module = {
    "index", "Make the index for Find in Files", NULL, NULL, NULL,
    index_batch, NULL
};

/* ================= from the menu ================= */

int dk_index(void)
{
    char buf[200], day[11], hm[6];
    FindIndexStats st;
    GusDate d;
    Roots *r;
    u32 time, files;
    int rc;

    dk_index_use();
    time = find_index_time(&files);
    find_index_set(NULL, NULL);
    if (time != 0) {
        gus_date_from_time(time + (u32)os_tz_offset(time), &d);
        gus_fmt_date(day, &d);
        gus_fmt_hm(hm, &d);
        gus_fmt(buf, sizeof buf, tui_str(STR_DI_IS), day, hm,
                (unsigned long)files);
    } else {
        gus_strlcpy(buf, tui_str(STR_DI_ISNT), sizeof buf);
    }
    if (*app_setting("index.file", "")) {
        tui_msgboxf(tui_str(STR_DI_TITLE), TUI_MB_OK, tui_str(STR_DI_OTHER),
                    buf);
        return GE_OK;
    }
    if (tui_msgboxf(tui_str(STR_DI_TITLE), TUI_MB_YESNO, tui_str(STR_DI_ASK),
                    buf) != IDYES)
        return GE_CANCEL;
    r = (Roots *)mem_pcalloc(sizeof *r);
    rc = r != NULL ? usual_roots(r) : GE_NOMEM;
    if (rc == GE_OK)
        rc = doc_finish_all();
    if (rc == GE_OK) {
        tui_progress_begin(tui_str(STR_DI_TITLE), tui_str(STR_DI_WORKING));
        rc = make(r, 0, tui_progress_update, &st);
        tui_progress_end();
    }
    mem_pfree(r);
    if (rc == GE_CANCEL)
        return rc;
    if (rc == GE_LOCKED)
        tui_msgbox(tui_str(STR_DI_TITLE), tui_str(STR_DI_LOCKED), TUI_MB_OK);
    else if (rc != GE_OK)
        tui_error(tui_str(STR_DI_CANNOT), rc);
    else {
        app_notifyf(tui_str(STR_DI_ENDED), (unsigned long)st.files);
        tui_msgboxf(tui_str(STR_DI_TITLE), TUI_MB_OK,
                    tui_str((u16)(st.full ? STR_DI_FULL : STR_DI_DONE)),
                    (unsigned long)st.files, (unsigned long)st.read,
                    (unsigned long)st.words,
                    (unsigned long)(st.bytes + 1023) / 1024);
    }
    return rc;
}

int desk_find_links(struct Find **out, const char *path, const char *pos,
                    const char *const *roots, int n)
{
    int rc;

    dk_find_types();
    dk_index_use();
    rc = find_begin_links(out, path, pos, roots, n);
    find_index_set(NULL, NULL);
    return rc;
}
