/* t_spellp.c -- the speller: suggestions, the personal dictionary, words
 * ignored, and the real dictionary if there is one. */
#include "t_spell.h"

#define MAX 10
static char got[MAX][SP_WORD_MAX + 1];
static char personal[GUS_PATH_MAX];

static int add(const char *w)
{
    return sp_add((const u8 *)w, (u16)strlen(w));
}

static int ignore(const char *w)
{
    return sp_ignore((const u8 *)w, (u16)strlen(w));
}

static int suggest(const char *w, int max)
{
    return sp_suggest((const u8 *)w, (u16)strlen(w), got, max);
}

/* Is `want` suggested for w? All suggestions must be correct and unlike. */
static void leads_to(const char *w, const char *want)
{
    int i, j, n = suggest(w, MAX), found = 0;

    CHECK(n <= MAX);
    for (i = 0; i < n; i++) {
        found |= strcmp(got[i], want) == 0;
        if (strchr(got[i], ' ') == NULL)
            CHECK(check(got[i]));
        CHECK(strcmp(got[i], w) != 0);
        for (j = 0; j < i; j++)
            CHECK(strcmp(got[i], got[j]) != 0);
    }
    if (!found) {
        printf("%s -> %s not among", w, want);
        for (i = 0; i < n; i++)
            printf(" [%s]", got[i]);
        printf("\n");
    }
    CHECK(found);
}

static void test_suggest(void)
{
    leads_to("teh", "the");
    CHECK_STR(got[0], "the");           /* a swap comes first */
    leads_to("recieve", "receive");
    leads_to("receeve", "receive");
    leads_to("recive", "receive");
    leads_to("receiive", "receive");
    leads_to("hte", "the");
    leads_to("xhe", "the");
    leads_to("ridge", "bridge");
    leads_to("zebraz", "zebras");
    leads_to("bridg", "bridge");
    leads_to("dont", "don't");
    leads_to("alot", "a lot");
    leads_to("infact", "in fact");
    leads_to("catdog", "cat dog");
}

static void test_suggest_case(void)
{
    leads_to("Teh", "The");
    leads_to("TEH", "THE");
    leads_to("london", "London");
    leads_to("Lodnon", "London");
    leads_to("LODNON", "LONDON");
    leads_to("lodnon", "London");
    leads_to("tHe", "the");
    leads_to("mcdonald", "McDonald");
    leads_to("McDonadl", "McDonald");
    leads_to("Alot", "A lot");
    leads_to("brigde's", "bridge's");
}

static void test_suggest_limits(void)
{
    int all = suggest("cet", MAX), n, i;
    char first[SP_WORD_MAX + 1];

    CHECK(all > 1);
    strcpy(first, got[0]);
    strcpy(got[1], "untouched");
    CHECK_EQ(suggest("cet", 1), 1);
    CHECK_STR(got[0], first);
    CHECK_STR(got[1], "untouched");
    CHECK_EQ(suggest("cet", 0), 0);
    CHECK_EQ(suggest("", MAX), 0);
    CHECK_EQ(suggest("x9", MAX), 0);
    CHECK_EQ(suggest("qqqqqqqq", MAX), 0);
    CHECK_EQ(suggest("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz", MAX), 0);
    CHECK_EQ(suggest("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz", MAX), 0);
    /* A word marked in the list is right but never offered. */
    CHECK(check("darn"));
    n = suggest("darnn", MAX);
    for (i = 0; i < n; i++)
        CHECK(strcmp(got[i], "darn") != 0);
}

/* ---- the personal dictionary ---- */

static void put(const char *text)
{
    OsFile f = os_open(personal, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, (u16)strlen(text)), strlen(text));
    CHECK_EQ(os_close(f), GE_OK);
}

static void file_is(const char *want)
{
    static char text[400];
    OsFile f = os_open(personal, OS_RD);
    i16 n;

    CHECK(f >= 0);
    n = os_read(f, text, sizeof text - 1);
    text[n > 0 ? n : 0] = '\0';
    os_close(f);
    CHECK_STR(text, want);
}

static void reopen(void)
{
    sp_close();
    CHECK_EQ(sp_open("spelltst"), GE_OK);
}

static void test_personal(void)
{
    OsStat st;

    CHECK_EQ(os_stat(personal, &st), GE_NOTFOUND);
    CHECK(!check("gusmem"));
    CHECK_EQ(add("gusmem"), GE_OK);
    CHECK_EQ(add("Aldermoor"), GE_OK);
    CHECK_EQ(add("gusmem"), GE_OK);
    CHECK_EQ(add("Gusmem"), GE_OK);     /* allowed already */
    file_is("gusmem\nAldermoor\n");
    reopen();
    CHECK(check("gusmem"));
    CHECK(check("Gusmem"));
    CHECK(check("GUSMEM"));
    CHECK(!check("gusMem"));
    CHECK(check("gusmem's"));
    CHECK(check("Aldermoor"));
    CHECK(check("ALDERMOOR"));
    CHECK(!check("aldermoor"));
    CHECK(!check("gusme"));
    CHECK(!check("gusmemm"));
    leads_to("gusmen", "gusmem");
    leads_to("aldermoor", "Aldermoor");
    leads_to("Aldermor", "Aldermoor");
    CHECK_EQ(add("aldermoor"), GE_OK);
    CHECK(check("aldermoor"));
    file_is("gusmem\nAldermoor\naldermoor\n");
    CHECK_EQ(add(""), GE_RANGE);
    CHECK_EQ(add("two words"), GE_RANGE);
    CHECK_EQ(add("x86"), GE_RANGE);
    CHECK_EQ(add("'x"), GE_RANGE);
    CHECK_EQ(add("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"), GE_RANGE);
}

/* The file belongs to the user: what else is in it stays. */
static void test_personal_file(void)
{
    put("# mine\r\nzork\r\n\r\nfrobnitz zz\n12\n"
        "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzyyyy\n"
        "blorb");
    reopen();
    CHECK(check("zork"));
    CHECK(check("blorb"));
    CHECK(!check("frobnitz"));
    CHECK(!check("mine"));
    CHECK(!check("yyyy"));
    CHECK(!check("gusmem"));
    /* Another session adds a word meanwhile. */
    put("zork\nblorb\nxyzzy");
    CHECK_EQ(add("plugh"), GE_OK);
    file_is("zork\nblorb\nxyzzy\nplugh\n");
    reopen();
    CHECK(check("xyzzy"));
    CHECK(check("plugh"));
}

/* A dictionary with `n` made-up words in no order. */
static void test_personal_many(void)
{
    char w[8];
    OsFile f = os_open(personal, OS_WR | OS_CREATE | OS_TRUNC);
    u16 i, k, n = 1000;
    int bad = 0;

    CHECK(f >= 0);
#ifndef GUS_HOST
    n = 200;
#endif
    for (i = 0; i <= n; i++) {          /* one more than fits on the host */
        k = (u16)((u32)i * 389 % 1009);
        gus_fmt(w, sizeof w, "zq%c%c%cq\n", 'a' + k % 26, 'a' + k / 26 % 26,
                'a' + k / 676);
        if (os_write(f, w, 7) != 7)
            bad++;
    }
    os_close(f);
    reopen();
    for (i = 0; i <= n; i++) {
        k = (u16)((u32)i * 389 % 1009);
        gus_fmt(w, sizeof w, "zq%c%c%cq", 'a' + k % 26, 'a' + k / 26 % 26,
                'a' + k / 676);
        if (check(w) != (i < 1000))
            bad++;
        w[5] = 'x';
        if (i % 8 == 0 && check(w))
            bad++;
    }
    CHECK_EQ(bad, 0);
    CHECK_EQ(add("zyxwv"), n == 1000 ? GE_TOOBIG : GE_OK);
    CHECK_EQ(check("zyxwv"), n != 1000);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ(os_remove(personal), GE_OK);
    reopen();
    CHECK(!check("zyxwv"));
}

static void test_ignore(void)
{
    char w[8];
    int i;
    OsStat st;

    CHECK(!check("Fnord"));
    CHECK_EQ(ignore("Fnord"), GE_OK);
    CHECK_EQ(ignore("Fnord"), GE_OK);
    CHECK_EQ(ignore("x-y"), GE_RANGE);
    CHECK(check("Fnord"));
    CHECK(check("FNORD"));
    CHECK(!check("fnord"));
    CHECK_EQ(os_stat(personal, &st), GE_NOTFOUND);
    for (i = 1; i < 64; i++) {
        gus_fmt(w, sizeof w, "zz%c%cq", 'a' + i % 26, 'a' + i / 26);
        CHECK_EQ(ignore(w), GE_OK);
    }
    CHECK_EQ(ignore("onemore"), GE_TOOBIG);
    CHECK(check("Fnord"));
    CHECK(check(w));
    CHECK(mem_used() < 16384);
    reopen();
    CHECK(!check("Fnord"));
}

static void test_english(void)
{
    static const char *const good[] = {
        "the", "bridges", "survey", "stopped", "happiest", "quickly",
        "London", "NASA", "couldn't", "council's", "unnecessarily", "zygote"
    };
    static const char *const bad[] = {
        "teh", "recieve", "runing", "londn", "seperate", "couldnt", "zzz"
    };
    u16 i;

    sp_close();
    if (sp_open("english") != GE_OK) {
        printf("no english.gsd\n");
        return;
    }
    for (i = 0; i < GUS_COUNT(good); i++)
        if (!check(good[i])) {
            printf("rejected: %s\n", good[i]);
            CHECK(0);
        }
    for (i = 0; i < GUS_COUNT(bad); i++)
        if (check(bad[i])) {
            printf("accepted: %s\n", bad[i]);
            CHECK(0);
        }
    leads_to("recieve", "receive");
    leads_to("couldnt", "couldn't");
    leads_to("seperate", "separate");
    CHECK(mem_used() < 13000);
}

int main(int argc, char **argv)
{
    char dir[GUS_PATH_MAX];

    if (!spell_setup(argc, argv))
        return 1;
    CHECK_EQ(os_dir_config(dir, sizeof dir), GE_OK);
    CHECK_EQ(os_path_join(personal, sizeof personal, dir, "personal.dic"),
             GE_OK);
    CHECK_EQ(sp_open("spelltst"), GE_OK);
    GT_RUN(test_suggest);
    GT_RUN(test_suggest_case);
    GT_RUN(test_suggest_limits);
    GT_RUN(test_personal);
    GT_RUN(test_personal_file);
    GT_RUN(test_personal_many);
    GT_RUN(test_ignore);
    GT_RUN(test_english);
    sp_close();
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
