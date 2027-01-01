/* t_admin.c -- gus admin: health checks (AD-7), usage statistics (AD-8). */
#include "gus.h"
#include "gtest.h"
#include "app_int.h"
#include "gusadmin.h"
#include "gusdoc.h"
#include "gusmaint.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusrec.h"
#include "gusres.h"
#include "gustui.h"
#include "gussync.h"
#include <stdlib.h>
#include <string.h>

#ifdef GUS_UNIX
extern int putenv(char *);
#endif

#define SCHEMA "%schema plan\n%sort pos\n%field pos text Position\n" \
    "%field title text Title\n"

static int create(void **m)
{
    return rec_type_create(m, SCHEMA);
}

static int load(void **m, IoRd *r)
{
    return rec_type_load(m, r, SCHEMA);
}

static const DocType type = { "plan", "grf", create, load, REC_TYPE_REST };

static int no_open(const char *path)
{
    (void)path;
    return GE_OK;
}

static const GusModule book = { "plan", "Plan", "grf", NULL, no_open, NULL,
                                NULL };
static const GusModule texts = { "write", "Write", "gw", NULL, no_open, NULL,
                                 NULL };
static const GusModule last = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const GusModule *const gus_modules[] = { &book, &texts, &sync_module,
                                         &admin_module, &last };

#define QUIET 400               /* ms: more than a pause in typing */

static char said[4000];

static int check(const char *path, int repair, AdCheck *k)
{
    IoWr w;
    int rc;

    io_wr_mem(&w, (u8 *)said, sizeof said - 1);
    memset(k, 0, sizeof *k);
    k->w = &w;
    k->repair = (u8)repair;
    rc = ad_check(k, path);
    said[w.len] = 0;
    return rc;
}

static int says(const char *s)
{
    if (gus_strstr(said, s, 0) != NULL)
        return 1;
    printf("said: %s\n", said);
    return 0;
}

static void put(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    os_write(f, text, (u16)strlen(text));
    os_close(f);
}

static int there(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK;
}

static void add(Doc *d, const char *title)
{
    RecDraft *r;
    u32 id;

    CHECK_EQ(rec_draft_new(&r, rec_of(d), REC_NONE), GE_OK);
    rec_draft_set(r, 1, title);
    CHECK_EQ(rec_draft_commit(d, r, 0, &id), GE_OK);
    rec_draft_free(r);
}

static u16 entry(u8 *b, u16 n, int kind, u16 len)
{
    gus_put16(b + n, len);
    memset(b + n + 2, 0, len);
    b[n + 2] = (u8)kind;
    gus_put16(b + n + 2 + len, gus_crc16(0xFFFF, b + n + 2, len));
    return (u16)(n + 4 + len);
}

/* A document with a journal as in gj.md: a change, saved, and with work another
 * change behind it. */
static void crash(const char *path, int work)
{
    static u8 b[300];
    char j[GUS_PATH_MAX];
    u16 n = 116;
    OsFile f;

    put(path, "%gus plan 1\n");
    memset(b, 0, sizeof b);
    memcpy(b, "GUSJ\003\004plan", 10);
    gus_put16(b + 10, gus_crc16(0xFFFF, b, 10));
    n = entry(b, n, 3, 9);
    n = entry(b, n, 2, 17);
    if (work)
        n = entry(b, n, 3, 9);
    CHECK_EQ(os_path_sidecar(j, sizeof j, path, 'j'), GE_OK);
    f = os_open(j, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(os_write(f, b, n), (i16)n);
    os_close(f);
}

static void test_journals(void)
{
    char j[GUS_PATH_MAX];
    AdCheck k;
    Doc *d = NULL;
    OsFile f;

    os_mkdir("ok");
    os_mkdir("bad");
    CHECK_EQ(rec_doc_open(&d, &type, "ok/a.grf", DOC_CREATE, NULL), GE_OK);
    add(d, "one");
    CHECK_EQ(rec_doc_save(d, 0), GE_OK);
    crash("bad/saved.grf", 0);
    CHECK_EQ(ad_unsaved("bad/saved.grf"), 0);
    add(d, "two");
    CHECK_EQ(doc_flush(d), GE_OK);
    crash("bad/work.grf", 1);
    CHECK_EQ(ad_unsaved("bad/work.grf"), 1);
    CHECK_EQ(check("ok", 1, &k), GE_OK);        /* open here: left alone */
    CHECK_EQ(k.found, 0);
    CHECK_EQ(rec_doc_save(d, 0), GE_OK);
    doc_close(d);
    CHECK_EQ(check("ok", 0, &k), GE_OK);
    CHECK_EQ(k.found, 0);
    CHECK_STR(said, "");

    CHECK_EQ(check("bad", 0, &k), GE_OK);
    CHECK_EQ(k.found, 1);
    CHECK(says("unsaved work"));

    /* One without its document, and one with a damaged end. */
    CHECK_EQ(os_remove("bad/work.grf"), GE_OK);
    CHECK_EQ(os_path_sidecar(j, sizeof j, "bad/saved.grf", 'j'), GE_OK);
    f = os_open(j, OS_RDWR);
    CHECK_EQ(os_truncate(f, (u32)os_seek(f, 0, OS_SEEK_END) - 3), GE_OK);
    os_close(f);
    CHECK_EQ(check("bad", 0, &k), GE_OK);
    CHECK_EQ(k.found, 2);
    CHECK_EQ(k.fixed, 0);
    CHECK(says("without its document"));
    CHECK(says("the end cannot be read"));
    CHECK_EQ(check("bad", 1, &k), GE_OK);
    CHECK_EQ(k.found, 2);
    CHECK_EQ(k.fixed, 2);
    CHECK(says("repaired"));
    CHECK_EQ(check("bad", 0, &k), GE_OK);
    CHECK(says("") && gus_strstr(said, "journal", 0) == NULL);
}

static void test_index(void)
{
    static u8 h[320];
    char i[GUS_PATH_MAX];
    const u16 version = 1;
    AdCheck k;
    GusSum s;
    OsFile f;
    u32 n[3];

    os_mkdir("idx");
    put("idx/b.grf", "%gus plan 1\n");
    gus_strlcpy(i, os_names_83() ? "idx/b.gri" : "idx/.b.grf.gi", sizeof i);
    memcpy(h, "GUSGRI\r\n", 8);
    memcpy(h + 8, &version, 2);
    gus_sum_begin(&s);
    gus_sum_add(&s, (const u8 *)"%gus plan 1\n", 12);
    gus_sum_end(&s);
    n[0] = 12;
    n[1] = s.a;
    n[2] = s.b;
    memcpy(h + 12, n, 12);
    f = os_open(i, OS_WR | OS_CREATE);
    CHECK_EQ(os_write(f, h, sizeof h), (i16)sizeof h);
    os_close(f);
    CHECK_EQ(check("idx", 1, &k), GE_OK);
    CHECK_EQ(k.found, 0);
    put("idx/b.grf", "%gus plan 1\n@1\tx\n");
    CHECK_EQ(check("idx", 0, &k), GE_OK);
    CHECK(says("another version of the file"));
    CHECK(there(i));
    os_remove("idx/b.grf");
    CHECK_EQ(check("idx", 1, &k), GE_OK);
    CHECK(says("index without its file"));
    CHECK_EQ(k.fixed, 1);
    CHECK(!there(i));
}

static void test_others(void)
{
    char old[GUS_PATH_MAX];
    AdCheck k;
    u32 kb = 0;
    u16 left = 0;

    os_mkdir("misc");
    put("misc/p.gsp", "GUSPKT1\nnonsense and more");
    put("misc/new.gw", "%gus write 9\n@p x\n");
    put("misc/note.txt", "x\n");
    CHECK_EQ(check("misc", 1, &k), GE_OK);
    CHECK_EQ(k.found, 2);
    CHECK_EQ(k.fixed, 0);
    CHECK_EQ(k.files, 3);
    CHECK(says("damaged packet"));
    CHECK(says("newer version"));
    CHECK_EQ(os_disk_free("misc", &kb, &left), GE_OK);
    CHECK(kb > 0 && left <= 1000);
    CHECK(os_disk_free("no/such/place", &kb, &left) != GE_OK ||
          os_names_83());
    CHECK(check("nothere", 0, &k) != GE_OK);
    CHECK_EQ(k.failed, 1);
    (void)old;
}

static int run(const char *a, const char *b, const char *c, const char *d)
{
    static char args[5][40];
    char *argv[6];
    const char *in[5];
    int i, n = 0;

    in[0] = "admin";
    in[1] = a;
    in[2] = b;
    in[3] = c;
    in[4] = d;
    for (i = 0; i < 5 && in[i] != NULL; i++) {
        gus_strlcpy(args[i], in[i], sizeof args[i]);
        argv[n++] = args[i];
    }
    argv[n] = NULL;
    return admin_module.batch(n, argv);
}

static void test_command(void)
{
    CHECK_EQ(run("check", "misc", NULL, NULL), 1);
    CHECK_EQ(run("check", "--percent", "0", "idx"), 0);
    CHECK_EQ(run("check", "--percent", "100", "idx"), 1);
    CHECK_EQ(run("check", "--room", "x", "idx"), 2);
    CHECK_EQ(run("check", "nothere", NULL, NULL), 2);
    CHECK_EQ(run("check", "--what", NULL, NULL), 2);
    CHECK_EQ(run("check", "--percent", "x", "idx"), 2);
    CHECK_EQ(run(NULL, NULL, NULL, NULL), 2);
    CHECK_EQ(run("--help", NULL, NULL, NULL), 0);
}

static int report(void)
{
    IoWr w;
    int rc;

    io_wr_mem(&w, (u8 *)said, sizeof said - 1);
    rc = ad_stats_print(&w);
    said[w.len] = 0;
    return rc;
}

static void test_stats(void)
{
    char path[GUS_PATH_MAX], tmp[GUS_PATH_MAX];
    int i;

    /* Nothing is counted, and no file made, if the user does not want it. */
    CHECK_EQ(app_config_path(path, sizeof path, "stats.txt"), GE_OK);
    CHECK_EQ(app_config_path(tmp, sizeof tmp, "stats.tmp"), GE_OK);
    CHECK(ad_stats_on());               /* without a setting */
    CHECK_EQ(app_setting_set("stats", "off"), GE_OK);
    CHECK_EQ(admin_module.init(), GE_OK);
    CHECK(tui_watch == NULL);
    CHECK(!ad_stats_on());
    CHECK_EQ(ad_stats_save(), GE_OK);
    CHECK(!there(path));
    CHECK_EQ(report(), GE_OK);
    CHECK(says("Nothing was counted"));

    CHECK_EQ(ad_stats_set(1), GE_OK);
    CHECK(tui_watch != NULL && ad_stats_on());
    if (tui_watch == NULL)
        return;
    for (i = 0; i < 3; i++)
        tui_watch(TUI_W_CMD, CMD_FILE_SAVE, NULL);
    CHECK(!there(path));                /* never after a key */
    put("secret.gw", "%gus write 1\n");
    CHECK_EQ(app_open("secret.gw"), GE_OK);
    CHECK_EQ(report(), GE_OK);
    CHECK(says("1 session"));
    CHECK(says("    3  file.save"));
    CHECK(says("write     below 4 KB          1  0."));
    CHECK(gus_strstr(said, "secret", 0) == NULL);

    /* A long task shows as a wait for its command. */
    tui_watch(TUI_W_CMD, CMD_APP_REDRAW, NULL);
    tui_watch(TUI_W_TASK, 700, NULL);
    tui_watch(TUI_W_CMD, CMD_FILE_OPEN, NULL);
    tui_watch(TUI_W_TASK, 400, NULL);   /* not long */
    tui_watch(TUI_W_CMD, CMD_FILE_SAVE, NULL);
    CHECK_EQ(report(), GE_OK);          /* saving adds, once */
    CHECK(says("    4  file.save"));
    CHECK(says("0.7 s  app.redraw"));
    CHECK(gus_strstr(said, "s  file.open", 0) == NULL);
    CHECK(says("1 session"));
    tui_watch(TUI_W_END, 0, NULL);
    CHECK(tui_watch == NULL);
    CHECK_EQ(ad_stats_start(), GE_OK);
    CHECK_EQ(report(), GE_OK);
    CHECK(says("2 sessions"));
    CHECK(says("    4  file.save"));
    /* In idle time the file is written if it is time and there is something
     * to write. */
    CHECK_EQ(os_remove(path), GE_OK);
    os_sleep(QUIET);
    CHECK(tui_quiet());
    ad_stats_pause = 0;
    ad_stats_every = 0;
    CHECK_EQ(ad_stats_idle(NULL), 0);
    CHECK(!there(path));                /* nothing was counted */
    tui_watch(TUI_W_CMD, CMD_FILE_SAVE, NULL);
    ad_stats_every = 600000UL;
    CHECK_EQ(ad_stats_idle(NULL), 0);
    CHECK(!there(path));                /* not yet */
    ad_stats_every = 0;
    CHECK_EQ(ad_stats_idle(NULL), 1);
    CHECK_EQ(ad_stats_idle(NULL), 1);
    tui_watch(TUI_W_CMD, CMD_FILE_SAVE, NULL);      /* it begins again */
    for (i = 0; i < 1000 && ad_stats_idle(NULL); i++)
        CHECK(!there(path));
    CHECK(i >= 2);                      /* in slices */
    CHECK(!there(tmp));
    CHECK(there(path));
    CHECK_EQ(ad_stats_idle(NULL), 0);
    for (i = 1; i <= 50; i++)
        tui_watch(TUI_W_CMD, (u32)i, NULL);
    for (i = 0; i < 1000 && ad_stats_idle(NULL); i++)
        ;
    CHECK(i > 10);                      /* in slices */
    /* The file is not made before nobody has typed for some time. */
    tui_watch(TUI_W_CMD, CMD_FILE_SAVE, NULL);
    ad_stats_pause = 60000U;
    scr_mem_size(80, 25);
    CHECK_EQ(tui_init(&scr_drv_mem), GE_OK);    /* as if one had typed now */
    os_sleep(QUIET);
    for (i = 0; i < 1000 && ad_stats_idle(NULL); i++)
        ;
    CHECK(i > 10 && !there(tmp));
    tui_shutdown();
    ad_stats_pause = 0;
    CHECK_EQ(ad_stats_idle(NULL), 1);
    CHECK(there(tmp));
    for (i = 0; i < 1000 && ad_stats_idle(NULL); i++)
        ;
    CHECK(i >= 4 && !there(tmp));
    /* Stopped in the middle of the file: the old one stays, and nothing of the
     * new one. */
    tui_watch(TUI_W_CMD, CMD_FILE_SAVE, NULL);
    for (i = 0; i < 1000 && !there(tmp); i++)
        CHECK_EQ(ad_stats_idle(NULL), 1);
    CHECK(there(tmp) && there(path));
    tui_watch(TUI_W_CMD, CMD_FILE_SAVE, NULL);
    CHECK_EQ(ad_stats_idle(NULL), 1);
    CHECK(!there(tmp) && there(path));
    for (i = 0; i < 1000 && ad_stats_idle(NULL); i++)
        ;
    CHECK_EQ(report(), GE_OK);
    CHECK(says("    5  file.save") || says("    6  file.save"));
    ad_stats_drop();
    CHECK_EQ(ad_stats_idle(NULL), 0);   /* off */
    put(path, "%gus stats 1\nsince 1\nsessions 2 0\n");
    /* gus admin itself is no session. */
    CHECK_EQ(ad_stats_start(), GE_OK);
    CHECK_EQ(run("stats", NULL, NULL, NULL), 0);
    CHECK(tui_watch == NULL);
    CHECK_EQ(report(), GE_OK);
    CHECK(says("2 sessions"));

    CHECK_EQ(ad_stats_reset(), GE_OK);
    CHECK_EQ(report(), GE_OK);
    CHECK(gus_strstr(said, "file.save", 0) == NULL);
    CHECK_EQ(ad_stats_set(0), GE_OK);
    CHECK(tui_watch == NULL && !ad_stats_on());

    /* A file with nonsense is replaced, not believed. */
    put(path, "%gus stats 1\nopen x 99 1 1 1\ncmd nothing.at.all 3\nwait\n"
        "open\ncmd file.save 99999999\n");
    CHECK_EQ(report(), GE_OK);
    CHECK(says("65535  file.save"));
    CHECK_EQ(run("stats", "--reset", NULL, NULL), 0);
    CHECK_EQ(run("stats", "--what", NULL, NULL), 2);
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char env[] = "HOME=.";

    putenv(env);
#endif
    os_init(argc, argv);
    CHECK_EQ(mem_init(150000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_journals);
    GT_RUN(test_index);
    GT_RUN(test_others);
    GT_RUN(test_command);
    GT_RUN(test_stats);
    app_reset();
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
