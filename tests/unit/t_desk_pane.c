/* t_desk_pane.c -- the listing of a file manager pane and path arithmetic,
 * without a screen. */
#include "gus.h"
#include "gtest.h"
#include "t_desk.h"
#include "t_hog.h"

static DkPane p;

static const char *name(u16 i)
{
    static DkEnt e;

    dk_pane_get(&p, i, &e);
    return e.name;
}

/* The names in the order shown, in lower case. */
static const char *names(void)
{
    static char buf[400];
    u16 i;

    buf[0] = 0;
    for (i = 0; i < p.count; i++) {
        gus_strlcat(buf, name(i), sizeof buf);
        gus_strlcat(buf, " ", sizeof buf);
    }
    for (i = 0; buf[i]; i++)
        buf[i] = (char)gus_tolower((u8)buf[i]);
    return buf;
}

/* Sizes and times of all entries. */
static void details(void)
{
    u16 first;

    while (p.parts != 0)
        (void)dk_pane_details(&p, 1000, &first);
}

/* The calls that begin to read, and the rest of the reading. */
static int list(const char *dir, const char *want)
{
    int r = dk_pane_list(&p, dir, want);

    dk_pane_finish(&p);
    details();
    return r;
}

static int refresh(void)
{
    int r = dk_pane_refresh(&p, NULL);

    dk_pane_finish(&p);
    return r;
}

static int expand(u16 i)
{
    int r = dk_pane_expand(&p, i);

    dk_pane_finish(&p);
    return r;
}

static void test_paths(void)
{
    static const struct {
        const char *dir, *typed, *want;
    } t[] = {
        { "/a/b", "c", "/a/b/c" }, { "/a/b", "..", "/a" },
        { "/a/b", ".", "/a/b" }, { "/a/b", "../../..", "/" },
        { "/a", "/x/y/", "/x/y" }, { "/", "x", "/x" },
        { "/a", "./b//c/../d", "/a/b/d" }, { "/a", "/", "/" },
        { "/a", "/x/../y", "/y" }
    };
    char buf[GUS_PATH_MAX];
    u16 i;

    if (!os_names_83())         /* DOS puts the drive in front */
        for (i = 0; i < GUS_COUNT(t); i++) {
            CHECK_EQ(dk_resolve(buf, sizeof buf, t[i].dir, t[i].typed),
                     GE_OK);
            CHECK_STR(buf, t[i].want);
        }
    CHECK_EQ(dk_resolve(buf, sizeof buf, td_abs("work"), "../work/plans"),
             GE_OK);
    CHECK_STR(buf, td_abs("work/plans"));
    CHECK_EQ(dk_resolve(buf, 5, "/abc", "defg"), GE_TOOBIG);
    gus_strlcpy(buf, td_abs("work"), sizeof buf);
    CHECK(gus_stricmp(dk_cut_last(buf), "work") == 0);
    while (dk_cut_last(buf) != NULL)
        ;
    CHECK(dk_is_root(buf));
    /* What is cut off stays readable, at the root and in a full buffer, too. */
    gus_strlcpy(buf, "/a/bc", sizeof buf);
    CHECK_STR(dk_cut_last(buf), "bc");
    CHECK_STR(buf, "/a");
    CHECK_STR(dk_cut_last(buf), "a");
    CHECK_STR(buf, "/");
    CHECK(dk_cut_last(buf) == NULL);
    memset(buf, 'x', sizeof buf - 1);
    buf[0] = '/';
    buf[sizeof buf - 1] = 0;
    CHECK_EQ(strlen(dk_cut_last(buf)), sizeof buf - 3);
    CHECK_STR(buf, "/");
}

static void test_list(void)
{
    static const char all[] =
        ".. letters plans alpha.txt beta.toy gamma.c zeta ";
    DkEnt e;
    char buf[GUS_PATH_MAX];

    CHECK_EQ(list(td_abs("nothere"), NULL), GE_NOTFOUND);
    CHECK_EQ(list(td_abs("work"), "BETA.TOY" +
                          (os_names_83() ? 0 : 8)), GE_OK);
    CHECK(!p.reading);
    CHECK_STR(names(), all);
    hog(40);                            /* the old listing stays */
    CHECK_EQ(dk_pane_list(&p, td_abs("work/letters"), NULL), GE_NOMEM);
    unhog();
    CHECK_STR(names(), all);
    CHECK_EQ(p.cur, os_names_83() ? 4 : 0);
    dk_pane_get(&p, 3, &e);
    CHECK_EQ(e.size, 10);
    CHECK(e.mtime > 0);
    CHECK_EQ(dk_pane_path(&p, 3, buf, sizeof buf), GE_OK);
    CHECK_STR(buf, td_abs(os_names_83() ? "work/ALPHA.TXT" :
                          "work/alpha.txt"));
    CHECK_EQ(dk_pane_path(&p, 0, buf, sizeof buf), GE_OK);
    CHECK_STR(buf, td_abs("."));
    dk_pane_go(&p, 5);
    dk_pane_sort(&p, DK_BY_EXT);
    CHECK_STR(names(), ".. letters plans zeta gamma.c beta.toy alpha.txt ");
    CHECK_EQ(p.cur, 4);         /* still gamma.c */
    dk_pane_sort(&p, DK_BY_SIZE);
    CHECK_STR(names(), ".. letters plans gamma.c alpha.txt beta.toy zeta ");
    dk_pane_sort(&p, DK_BY_DATE);
    CHECK_EQ(p.count, 7);
    dk_pane_sort(&p, DK_BY_NAME);
    CHECK_STR(names(), all);
}

/* Names first, then sizes and times: of the rows shown before others. */
static void test_details(void)
{
    static const char sized[] =
        ".. letters plans gamma.c alpha.txt beta.toy zeta ";
    DkEnt e;
    u16 first, i;

    CHECK_EQ(dk_pane_list(&p, td_abs("work"), NULL), GE_OK);
    dk_pane_finish(&p);
    CHECK_EQ(p.count, 7);
    if (p.parts == 0) {
        printf("  this system tells all at once\n");
        dk_pane_sort(&p, DK_BY_SIZE);
        CHECK(!p.resort);
        CHECK_STR(names(), sized);
        dk_pane_sort(&p, DK_BY_NAME);
        return;
    }
    CHECK_EQ(p.parts, 6);
    p.rows = 2;
    dk_pane_go(&p, 4);
    CHECK_EQ(p.top, 3);
    while (p.parts > 4)
        CHECK(dk_pane_details(&p, 1, &first) >= 0);
    dk_pane_get(&p, 3, &e);
    CHECK(!(e.flags & DKF_PART) && e.size == 10 && e.mtime > 0);
    dk_pane_get(&p, 4, &e);
    CHECK(!(e.flags & DKF_PART));
    if (p.parts == 4) {         /* a slow machine */
        dk_pane_get(&p, 5, &e);
        CHECK(e.flags & DKF_PART);
    }
    details();
    for (i = 0; i < p.count; i++) {
        dk_pane_get(&p, i, &e);
        CHECK(!(e.flags & DKF_PART));
        CHECK((e.mtime > 0) == (i > 0));
    }
    /* All the rows shown at once are reported. */
    CHECK_EQ(dk_pane_refresh(&p, NULL), GE_OK);
    dk_pane_finish(&p);
    CHECK_EQ(p.parts, 6);
    CHECK_EQ(dk_pane_details(&p, 10000, &first), 2);
    CHECK_EQ(first, 0);
    CHECK_EQ(p.parts, 0);
    p.rows = 5;
    /* The order by size waits for them. */
    CHECK_EQ(dk_pane_list(&p, td_abs("work"), "beta.toy"), GE_OK);
    dk_pane_finish(&p);
    dk_pane_sort(&p, DK_BY_SIZE);
    CHECK(p.resort);
    CHECK_STR(name(4), "beta.toy");
    details();
    CHECK(!p.resort);
    CHECK_STR(names(), sized);
    CHECK_STR(name(p.cur), "beta.toy");
    /* In this order a directory is read with everything. */
    CHECK_EQ(dk_pane_refresh(&p, NULL), GE_OK);
    dk_pane_finish(&p);
    CHECK_EQ(p.parts, 0);
    CHECK_STR(names(), sized);
    /* A change of mind. */
    dk_pane_sort(&p, DK_BY_NAME);
    CHECK_EQ(dk_pane_refresh(&p, NULL), GE_OK);
    dk_pane_finish(&p);
    dk_pane_sort(&p, DK_BY_DATE);
    CHECK(p.resort);
    dk_pane_sort(&p, DK_BY_NAME);
    CHECK(!p.resort);
    /* A file that goes meanwhile. */
    td_write("work/gone", "x");
    CHECK_EQ(dk_pane_refresh(&p, NULL), GE_OK);
    dk_pane_finish(&p);
    os_remove("work/gone");
    details();
    CHECK_EQ(p.count, 8);
}

/* A second pane on the same directory. */
static void test_copy(void)
{
    static DkPane q;
    DkEnt a, b;
    u16 i;

    CHECK_EQ(dk_pane_init(&q), GE_OK);
    q.rows = 5;
    CHECK_EQ(dk_pane_list(&q, td_abs("work/plans"), NULL), GE_OK);
    CHECK_EQ(list(td_abs("work"), NULL), GE_OK);
    dk_pane_go(&p, 4);
    CHECK(dk_pane_copy(&q, &p));
    CHECK_STR(q.dir, p.dir);
    CHECK(!q.reading && q.cur == 0 && q.count == p.count);
    for (i = 0; i < p.count; i++) {
        dk_pane_get(&p, i, &a);
        dk_pane_get(&q, i, &b);
        CHECK_STR(a.name, b.name);
        CHECK(a.size == b.size && a.mtime == b.mtime && a.flags == b.flags);
    }
    q.hidden = 1;               /* would show others */
    CHECK(!dk_pane_copy(&q, &p));
    q.hidden = 0;
    CHECK_EQ(dk_pane_refresh(&q, NULL), GE_OK);
    dk_pane_finish(&q);
    CHECK_EQ(q.count, p.count);
    dk_pane_free(&q);
}

static void test_tags_find(void)
{
    CHECK_EQ(list(td_abs("work"), NULL), GE_OK);
    dk_pane_tag(&p, 0, 1);              /* ".." is never tagged */
    CHECK_EQ(p.ntag, 0);
    dk_pane_tag(&p, 3, 1);
    dk_pane_tag(&p, 3, 1);
    dk_pane_tag(&p, 5, 1);
    CHECK_EQ(p.ntag, 2);
    dk_pane_tag(&p, 3, 0);
    CHECK_EQ(p.ntag, 1);
    CHECK_EQ(dk_pane_find(&p, "g", 0), 5);
    CHECK_EQ(dk_pane_find(&p, "AL", 0), 3);
    CHECK_EQ(dk_pane_find(&p, "a", 4), 3);      /* round the end */
    CHECK_EQ(dk_pane_find(&p, "q", 0), -1);
    CHECK_EQ(dk_pane_find(&p, ".", 1), -1);
}

static void test_refresh(void)
{
    CHECK_EQ(list(td_abs("work"), NULL), GE_OK);
    dk_pane_go(&p, 5);
    td_write("work/aaa", "x");
    CHECK_EQ(refresh(), GE_OK);
    CHECK_EQ(p.cur, 6);                 /* gamma.c moved on */
    dk_pane_go(&p, 3);
    os_remove("work/aaa");
    CHECK_EQ(refresh(), GE_OK);
    CHECK_EQ(p.cur, 3);                 /* its place is taken by the next */
    td_write("work/.dot", "x");
    if (!os_names_83()) {
        CHECK_EQ(p.count, 7);
        p.hidden = 1;
        refresh();
        CHECK_EQ(p.count, 8);
        p.hidden = 0;
        os_remove("work/.dot");
    }
}

/* Row of a name in the tree. */
static u16 row_of(const char *want)
{
    u16 i;

    for (i = 0; i < p.count; i++)
        if (gus_stricmp(name(i), want) == 0)
            return i;
    CHECK(!"not in the tree");
    return 0;
}

static void test_tree(void)
{
    char dir[GUS_PATH_MAX];
    u16 n, i;
    DkEnt e;

    p.rows = 10;
    CHECK_EQ(dk_pane_tree(&p, td_abs("work/letters")), GE_OK);
    dk_pane_finish(&p);
    CHECK_EQ(dk_pane_dir(&p, dir, sizeof dir), GE_OK);
    CHECK(gus_stricmp(dir, td_abs("work/letters")) == 0);
    CHECK(gus_stricmp(name(p.cur), "letters") == 0);
    CHECK(p.cur >= p.top && p.cur < p.top + p.rows);
    i = row_of("work");
    CHECK_EQ(dk_pane_parent(&p, p.cur), i);
    CHECK_EQ(dk_pane_parent(&p, 0), 0);
    n = p.count;
    CHECK_EQ(expand(p.cur), GE_OK);
    CHECK_EQ(p.count, n + 1);
    CHECK(gus_stricmp(name((u16)(p.cur + 1)), "old") == 0);
    /* Closing a branch above takes the highlight along. */
    dk_pane_go(&p, p.cur + 1);
    dk_pane_collapse(&p, i);
    CHECK_EQ(p.cur, i);
    CHECK_EQ(p.count, n - 2);
    dk_pane_get(&p, i, &e);
    CHECK_EQ(e.flags, DKF_DIR);
    for (n = 0; n < 200; n++) {         /* the block does not fill up */
        expand(i);
        dk_pane_collapse(&p, i);
    }
    CHECK(p.used < 20000);
    CHECK_EQ(expand(i), GE_OK);
    CHECK(gus_stricmp(name((u16)(i + 1)), "letters") == 0);
    CHECK(gus_stricmp(name((u16)(i + 2)), "plans") == 0);
    CHECK(!p.more);
}

/* More files than a pane holds. Making them takes too long elsewhere than
 * on the build host. */
static void test_many(void)
{
    char path[40];
    int i;
    DkEnt a, b;

#ifdef GUS_HOST
    const int files = 1100;
#else
    const int files = 60;
#endif
    os_mkdir("many");
    for (i = 0; i < files; i++) {
        gus_fmt(path, sizeof path, "many/f%04d.x", i * 7919L % files);
        td_write(path, "");
    }
    CHECK_EQ(dk_pane_list(&p, td_abs("many"), "f0030.x"), GE_OK);
    dk_pane_go(&p, 20);         /* while it is read */
    gus_strlcpy(path, name(p.cur), sizeof path);
    i = 0;
    while (dk_pane_slice(&p, 1))
        i++;
    printf("  %d files: %d slices of 1 ms\n", files, i);
    CHECK_STR(name(p.cur), path);
    CHECK_EQ(p.count, GUS_MIN(files + 1, DK_MAX));
    CHECK_EQ(p.more, files >= DK_MAX);
    for (i = 1; i + 1 < (int)p.count; i++) {
        dk_pane_get(&p, (u16)i, &a);
        dk_pane_get(&p, (u16)(i + 1), &b);
        if (gus_stricmp(a.name, b.name) >= 0)
            break;
    }
    CHECK_EQ(i + 1, p.count);
}

int main(int argc, char **argv)
{
    td_main(argc, argv);
    td_tree();
    CHECK_EQ(dk_pane_init(&p), GE_OK);
    p.rows = 5;
    GT_RUN(test_paths);
    GT_RUN(test_list);
    GT_RUN(test_details);
    GT_RUN(test_copy);
    GT_RUN(test_tags_find);
    GT_RUN(test_refresh);
    GT_RUN(test_tree);
    GT_RUN(test_many);
    dk_pane_free(&p);
    (void)td_has;
    (void)td_mem;
    (void)td_tty;
    (void)td_end;
    (void)td_cmd;
    tk_end();
    return GT_END();
}
