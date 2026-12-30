/* t_wr_tmpl.c -- templates: those that come with GUS, the user's own, new
 * documents from them (WR-19). */
#include "gtest.h"
#include "t_wr.h"

static const char *const names[] = {
    "letter", "memo", "report", "article", "faxcover"
};

static char lib[GUS_PATH_MAX + 20];

/* The templates of the source tree, as if installed. */
static int install(void)
{
    char from[GUS_PATH_MAX], to[GUS_PATH_MAX];
    const char *top = os_getenv("GUS_TOP");
    char dir[GUS_PATH_MAX];
    OsStat st;
    u16 i;

    /* On a target they are where the rig has put them for the program. */
    if (top != NULL && *top)
        gus_fmt(dir, sizeof dir, "%s/src/res/tmpl", top);
    else if (os_dir_lib(dir, sizeof dir) != GE_OK ||
             gus_strlcat(dir, "/tmpl", sizeof dir) >= sizeof dir ||
             os_stat(dir, &st) != GE_OK) {
        printf("skipped: no templates here\n");
        return 0;
    }
    (void)os_mkdir("lib");
    (void)os_mkdir("lib/tmpl");
    for (i = 0; i < GUS_COUNT(names); i++) {
        gus_fmt(from, sizeof from, "%s/%s.gw", dir, names[i]);
        gus_fmt(to, sizeof to, "lib/tmpl/%s.gw", names[i]);
        CHECK_EQ(app_copy_file(from, to, NULL, NULL), GE_OK);
    }
    gus_strlcpy(lib, "GUSLIB=", sizeof lib);
    CHECK_EQ(os_path_abs(lib + 7, GUS_PATH_MAX, "lib"), GE_OK);
    CHECK_EQ(putenv(lib), 0);
    return 1;
}

/* A template is written as Write writes it, and it prints. */
static void test_files(void)
{
    char path[40];
    TxDoc *tx;
    u16 i;

    for (i = 0; i < GUS_COUNT(names); i++) {
        gus_fmt(path, sizeof path, "lib/tmpl/%s.gw", names[i]);
        CHECK_EQ(wr_read_file(&tx, path, WF_GW, 0), GE_OK);
        CHECK(tx_prop_get(tx, "template") != NULL);
        CHECK_EQ(wr_write_file(tx, "again.gw", WF_GW, 0), GE_OK);
        CHECK(wt_same(path, "again.gw"));
        tx_doc_free(tx);
    }
    CHECK_EQ(mem_used(), 0);
}

static void gold_list(void)
{
    dt_gold("write_templates_vt100");
}

static void see_own(void)
{
    CHECK(dt_sees("Our letter"));
}

static void put(const char *s)
{
    CHECK_EQ(ed_replace_selection(wt_win()->v, (const u8 *)s,
                                  (u16)strlen(s), ED_ATTR_KEEP), GE_OK);
    wt_drain();
}

static void test_ui(void)
{
    static const Step list[] = {
        { 0, 0, gold_list }, { 0, "\033[B\033[B", 0 }, { 0, "\r", 0 }
    };
    static const Step name[] = {
        { 0, "Our letter", 0 }, { 0, "\r", 0 }
    };
    static const Step again[] = {
        { 0, "Our letter", 0 }, { 0, "\r", 0 }, { 0, "y", 0 }
    };
    static const Step own[] = {
        { 0, 0, see_own }, { 0, "\033", 0 }
    };
    char day[12], path[GUS_PATH_MAX], dir[GUS_PATH_MAX];
    WrDoc *d;

    wt_open_tty();
    CHECK_EQ(app_setting_set("user.name", "Ada Lovelace"), GE_OK);
    CHECK_EQ(app_setting_set("paper", "letter"), GE_OK);
    CHECK_EQ(wr_open(NULL), GE_OK);
    ASKING(list, tui_cmd(CMD_FILE_TEMPLATE, NULL));
    /* Article, Fax, Letter */
    d = wt_win()->d;
    CHECK_EQ(d->number > 0, 1);
    CHECK(!doc_modified(d->doc));
    CHECK(tx_prop_get(d->tx, "template") == NULL);
    CHECK(tx_prop_get(d->tx, "author") != NULL);
    CHECK_STR(tx_prop_get(d->tx, "page"),
              "letter left=25mm right=25mm top=25mm");
    CHECK(strncmp(wt_text(), "Ada Lovelace/[Street]/", 22) == 0);
    /* The date of today, as text. */
    wr_today(day);
    CHECK(gus_strstr(wt_text(), day, 0) != NULL);
    CHECK(gus_strstr(wt_text(), "/date/", 0) == NULL);

    /* It becomes one of the user's own, twice. */
    put("Dear all ");
    ASKING(name, tui_cmd(CMD_FILE_SAVETEMPLATE, NULL));
    CHECK_EQ(os_dir_config(dir, sizeof dir), GE_OK);
    gus_fmt(path, sizeof path, "%s/tmpl/ourlette.gw", dir);
    CHECK(gus_strstr(wt_read(path), "%template Our letter\n", 0) != NULL);
    CHECK(gus_strstr(wt_read(path), "%rev", 0) == NULL);
    put("again ");
    ASKING(again, tui_cmd(CMD_FILE_SAVETEMPLATE, NULL));
    CHECK(gus_strstr(wt_read(path), "Dear all again Ada Lovelace", 0) != NULL);
    path[strlen(path) - 1] = '~';
    CHECK(!wt_exists(path));
    ASKING(own, tui_cmd(CMD_FILE_TEMPLATE, NULL));
    CHECK(doc_modified(wt_win()->d->doc));
    for (d = wr_docs; d != NULL; d = d->next) {
        d->asked = d->drop = 1;
        d->asked_rev = doc_revision(d->doc);
    }
    wt_close();
    CHECK_EQ(mem_used(), 0);
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    if (install()) {
        GT_RUN(test_files);
        GT_RUN(test_ui);
    }
    tk_end();
    return GT_END();
}
