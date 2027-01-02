/* t_title.c -- the long titles of documents and names of eight letters (FF-5,
 * LT-4). */
#include "app_int.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gusrec.h"
#include "gtest.h"

/* The modules that have titles, without Desk and its windows. */
extern const GusModule write_module, calc_module, cards_module, cal_module,
    plan_module, show_module;
static const GusModule no_module = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const GusModule *const gus_modules[] = {
    &write_module, &calc_module, &cards_module, &cal_module, &plan_module,
    &show_module, &no_module
};

static char text[4000];

static void spit(const char *path, const char *s)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK_EQ(os_write(f, s, (u16)strlen(s)), (i16)strlen(s));
    os_close(f);
}

static const char *slurp(const char *path)
{
    OsFile f = os_open(path, OS_RD);
    i16 n = 0;

    if (f >= 0) {
        n = os_read(f, text, sizeof text - 1);
        os_close(f);
    }
    text[GUS_MAX(n, 0)] = 0;
    return text;
}

static void test_read(void)
{
    char t[APP_TITLE_MAX], small[8];

    spit("a.gw", "%gus write 1\n%rev 3\n%title The Garden, 2nd Year\n@p x\n");
    CHECK(app_title("a.gw", t, sizeof t));
    CHECK_STR(t, "The Garden, 2nd Year");
    CHECK(app_title("a.gw", small, sizeof small));
    CHECK_STR(small, "The Gar");
    spit("b.gc", "%gus calc 1\r\n%title Budget\r\nA1\t1\r\n");
    CHECK(app_title("b.gc", t, sizeof t));
    CHECK_STR(t, "Budget");
    spit("c.gw", "%gus write 1\n@p x\n%title no\n");
    CHECK(!app_title("c.gw", t, sizeof t) && t[0] == 0);
    spit("d.txt", "%gus write 1\n%title no\n");
    CHECK(!app_title("d.txt", t, sizeof t));
    spit("e.gw", "%title no\n");
    CHECK(!app_title("e.gw", t, sizeof t));
    CHECK(!app_title("nothere.gw", t, sizeof t));
    app_caption(t, sizeof t, "A.GW", "The Garden");
    CHECK_STR(t, "A.GW - The Garden");
    app_caption(t, sizeof t, "A.GW", "");
    CHECK_STR(t, "A.GW");
}

static const char *base_of(const char *title, const char *ext)
{
    static char path[GUS_PATH_MAX];

    CHECK_EQ(app_name_83(path, sizeof path, ".", title, ext), GE_OK);
    CHECK(app_is_83(os_path_base(path)));
    return os_path_base(path);
}

static void test_names(void)
{
    int i;

    CHECK(gus_stricmp(base_of("The Garden, 2nd Year", "gw"), "THEGARDE.GW") == 0);
    spit("thegarde.gw", "x");
    CHECK(gus_stricmp(base_of("The Garden, 2nd Year", "gw"), "THEGARD2.GW") == 0);
    CHECK(gus_stricmp(base_of("The Garden", "gc"), "THEGARDE.GC") == 0);
    spit("thegard2.gw", "x");
    CHECK(gus_stricmp(base_of("The Garden", "gw"), "THEGARD3.GW") == 0);
    CHECK(gus_stricmp(base_of("Con", "gw"), "CON_.GW") == 0);
    /* A letter without its accent. */
    CHECK(gus_stricmp(base_of("Caf\351 \304\326 ...", "gs"), "CAFEAO.GS") == 0);
    CHECK(gus_stricmp(base_of("{u+0141}\363d{u+017a} {u+03a9}", "gs"),
                      "LODZ.GS") == 0);
    CHECK(gus_stricmp(base_of("\264 ...", "gs"), "GUSDOC.GS") == 0);
    CHECK(gus_stricmp(base_of("", "gs"), "GUSDOC.GS") == 0);
    CHECK(gus_stricmp(base_of("A", "gs"), "A.GS") == 0);
    for (i = 0; i < 12; i++)
        spit(base_of("Minutes of", "gw"), "x");
    CHECK(gus_stricmp(base_of("Minutes of", "gw"), "MINUTE13.GW") == 0);
    CHECK(app_is_83("REPORT.GW") && app_is_83("a") && app_is_83("12345678.123"));
    CHECK(!app_is_83("123456789") && !app_is_83("a.html") && !app_is_83(".gw") &&
          !app_is_83("a b.gw") && !app_is_83("a.b.c") && !app_is_83("") &&
          !app_is_83("a+b"));
}

/* Every format takes a title, keeps the rest, and gives it up again. */
static void one_file(const char *path, const char *head, const char *body)
{
    char t[APP_TITLE_MAX];
    int rc;

    gus_strlcpy(text, head, sizeof text);
    gus_strlcat(text, body, sizeof text);
    spit(path, text);
    rc = app_title_set(path, "Spring & Summer");
    CHECK_EQ(rc, GE_OK);
    if (rc != GE_OK)
        printf("  %s\n", path);
    CHECK(app_title(path, t, sizeof t));
    CHECK_STR(t, "Spring & Summer");
    CHECK(strstr(slurp(path), "%title Spring & Summer") != NULL);
    CHECK(strstr(text, "Pumps") != NULL && strstr(text, "%keepme 7") != NULL);
    CHECK_EQ(app_title_set(path, "Autumn"), GE_OK);
    CHECK(app_title(path, t, sizeof t));
    CHECK_STR(t, "Autumn");
    CHECK_EQ(app_title_set(path, ""), GE_OK);
    CHECK(!app_title(path, t, sizeof t));
    CHECK(strstr(slurp(path), "Pumps") != NULL);
}

static void test_set(void)
{
    static const char field[] = "%field title text Title\n";
    char head[120];

    one_file("t1.gw", "%gus write 1\n%keepme 7\n", "@p Pumps\n");
    one_file("t2.gs", "%gus show 1\n%keepme 7\n", "@slide Pumps\n");
    one_file("t3.gc", "%gus calc 1\n%keepme 7\n%sheet 0 S\n", "A1\t\"Pumps\n");
    gus_fmt(head, sizeof head, "%%gus rec 1\n%%schema cards\n%%keepme 7\n%s",
            field);
    one_file("t4.grf", head, "@1\tPumps\n");
    gus_fmt(head, sizeof head, "%%gus rec 1\n%%schema plan\n%%keepme 7\n%s",
            field);
    one_file("t5.grf", head, "@1\tPumps\n");
    gus_fmt(head, sizeof head, "%%gus rec 1\n%%schema cal\n%%keepme 7\n%s",
            field);
    one_file("t6.grf", head, "@1\tPumps\n");
    CHECK_EQ(app_title_set("d.txt", "x"), GE_UNSUPPORTED);
    CHECK_EQ(app_title_set("nothere.gw", "x"), GE_NOTFOUND);
}

#ifdef GUS_UNIX
extern int putenv(char *);
#endif

static void test_recent(void)
{
#ifdef GUS_UNIX
    static char home[GUS_PATH_MAX + 5] = "HOME=";

    CHECK_EQ(os_getcwd(home + 5, GUS_PATH_MAX), GE_OK);
    putenv(home);
#endif
    app_recent_add("a.gw");
    app_recent_add("c.gw");
    CHECK_STR(app_recent_title(1), "");         /* not looked at yet */
    app_recent_flush();
    CHECK_STR(app_recent_title(1), "The Garden, 2nd Year");
    CHECK_STR(app_recent_title(0), "");
    CHECK_STR(os_path_base(app_recent(1)), "a.gw");
    app_recent_free();                          /* and read again */
    CHECK_EQ(app_recent_count(), 2);
    if (app_recent_count() != 2)
        return;
    CHECK_STR(app_recent_title(1), "The Garden, 2nd Year");
    CHECK(gus_stricmp(os_path_base(app_recent(1)), "a.gw") == 0);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(200000UL, 120000UL, 0), GE_OK);
    GT_RUN(test_read);
    GT_RUN(test_names);
    GT_RUN(test_set);
    GT_RUN(test_recent);
    app_reset();
    mem_shutdown();
    return GT_END();
}
