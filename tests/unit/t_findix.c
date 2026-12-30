/* t_findix.c -- the index of the search (DK-17): that a search finds the same
 * with and without one, whatever has happened to the files since; bringing it up
 * to date; damage, a power failure while it is written, and two sessions. */
#if defined(__unix__) || defined(__NetBSD__)
#define _XOPEN_SOURCE 500
#include <sys/types.h>
#include <utime.h>
#define CAN_DATE 1
#endif
#include "find_int.h"
#include "gtest.h"

#define FILES 150
#define IX "ix/words.gfi"

static char here[GUS_PATH_MAX], dir[2][GUS_PATH_MAX];
static const char *roots[2];
static u32 seed = 7;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

/* ================= files ================= */

static void path_of(char *buf, int i)
{
    static const char *const exts[] = { "txt", "gw", "md" };

    gus_fmt(buf, GUS_PATH_MAX, "%s/f%d.%s",
            i % 7 == 0 ? "b" : i % 5 == 0 ? "a/sub" : "a", i, exts[i % 3]);
}

/* Words of three syllables: many are part of others. */
static void word(char *buf)
{
    static const char *const s[] = {
        "ta", "Ro", "min", "e", "xu", "42", "_a", "\344r", "LO", "s"
    };
    int n = 1 + rnd(4);

    buf[0] = 0;
    while (n-- > 0)
        strcat(buf, s[rnd(10)]);
}

/* age: seconds before now. */
static void make(int i, int age)
{
    char path[GUS_PATH_MAX], w[60];
    OsFile f;
    int n;

    path_of(path, i);
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    if (i % 3 == 1)
        os_write(f, "%gus 1 write\n@p ", 16);
    for (n = 20 + rnd(60); n > 0; n--) {
        word(w);
        if (i % 3 == 1 && rnd(8) == 0) {
            os_write(f, "\\b{", 3);
            os_write(f, w, (u16)strlen(w));
            os_write(f, "}", 1);
        } else {
            os_write(f, w, (u16)strlen(w));
        }
        os_write(f, rnd(9) ? " " : rnd(2) ? "-" : i % 3 == 1 ? "\n@p "
                                                              : "\n",
                 (u16)1);
        if (i % 3 != 1 && rnd(40) == 0)
            for (; n > 0 && rnd(12); n--)
                os_write(f, "longlong", 8);
    }
    os_write(f, "\n", 1);
    os_close(f);
#ifdef CAN_DATE
    {
        struct utimbuf t;

        t.actime = t.modtime = (time_t)(os_time() - (u32)age);
        CHECK_EQ(utime(path, &t), 0);
    }
#endif
}

/* ================= searching ================= */

static FindStats stats;

/* A checksum of all hits, and their number. */
static u32 run(const FindQuery *q, u16 *hits)
{
    Find *f;
    FindHit h;
    u32 sum = 0;
    int rc = find_begin(&f, q, roots, 2);

    *hits = 0;
    if (rc != GE_OK)
        return (u32)rc;
    while ((rc = find_next(f, 1000, &h)) != GE_EOF) {
        if (rc == GE_BUSY)
            continue;
        CHECK_EQ(rc, GE_OK);
        ++*hits;
        sum = gus_crc32(sum, (const u8 *)find_path(f),
                        (u16)strlen(find_path(f)));
        sum = gus_crc32(sum, (const u8 *)&h.para, sizeof h.para);
    }
    find_stats(f, &stats);
    find_end(f);
    return sum;
}

static u32 spared;              /* by all searches of compare() */

/* Random queries with and without the index. */
static void compare(int times)
{
    static const u16 flags[] = {
        0, 0, FQ_CASE, FQ_WORD, FQ_PHRASE, FQ_WORD | FQ_PHRASE, FQ_REGEX
    };
    FindQuery q;
    char w[60];
    u32 a, b;
    u16 na, nb;

    spared = 0;
    while (times-- > 0) {
        memset(&q, 0, sizeof q);
        q.flags = flags[rnd(7)];
        word(q.text);
        if (rnd(2)) {
            word(w);
            strcat(q.text, rnd(3) ? " " : rnd(2) ? "-" : ".");
            strcat(q.text, w);
        }
        if (rnd(20) == 0)
            strcpy(q.text, "longlonglonglonglonglonglonglonglonglonglong");
        find_set_source(NULL);
        a = run(&q, &na);
        CHECK_EQ(stats.spared, 0);
        find_set_source(&find_index_source);
        b = run(&q, &nb);
        if (a != b)
            printf("text <%s> flags %x: %u, %u\n", q.text, q.flags, na, nb);
        CHECK_EQ(na, nb);
        CHECK_EQ(a, b);
        spared += stats.spared;
    }
}

static FindIndexStats st;

static int build(int all, int steps)
{
    FindIndexer *x;
    int rc = find_index_begin(&x, IX, roots, 2, all);

    if (rc != GE_OK)
        return rc;
    while ((rc = find_index_step(x)) == GE_BUSY && --steps != 0)
        ;
    find_index_stats(x, &st);
    find_index_end(x);
    return rc;
}

/* ================= tests ================= */

static void test_same(void)
{
    char path[GUS_PATH_MAX];
    u32 words;
    int i, k;

    for (i = 0; i < FILES; i++)
        make(i, 100 + i);
    find_index_set(IX, NULL);
    compare(3);                         /* there is none */
    CHECK_EQ(spared, 0);
    CHECK_EQ(build(0, 0), GE_EOF);
    CHECK_EQ(st.files, FILES);
    CHECK_EQ(st.read, FILES);
    CHECK(find_index_time(&words) != 0);
    CHECK_EQ(words, FILES);
    compare(60);
#ifdef CAN_DATE
    CHECK(spared > 500);
    /* Nothing has changed: the same index. */
    words = st.words;
    CHECK_EQ(build(0, 0), GE_EOF);
    CHECK_EQ(st.words, words);
    CHECK(st.read < FILES / 2);         /* those with too long words */
#endif
    for (k = 0; k < 6; k++) {
        for (i = 0; i < 12; i++) {
            const int no = rnd(FILES + 20);

            path_of(path, no);
            if (rnd(4) == 0)
                os_remove(path);
            else
                make(no, 10 + rnd(50) - (rnd(3) == 0 ? 10 : 0));
        }
        compare(15);                    /* the index is old */
        CHECK_EQ(build(0, 0), GE_EOF);
        compare(25);
        words = st.words;
        CHECK_EQ(build(1, 0), GE_EOF);  /* and made anew */
        CHECK_EQ(st.words, words);
    }
}

static void test_links(void)
{
    static const struct { const char *pos; int n; } want[] = {
        { "17", 1 }, { "170", 1 }, { "1", 0 }, { "", 2 }
    };
    OsFile f = os_open("a/l1.txt", OS_WR | OS_CREATE | OS_TRUNC);
    Find *s;
    FindHit h;
    int i, n, rc;

    os_write(f, "see [[gus:cards.grf#17|Ada]]\n", 29);
    os_close(f);
    f = os_open("a/l2.txt", OS_WR | OS_CREATE | OS_TRUNC);
    os_write(f, "see [[gus:../cards.grf#170]]\n", 29);
    os_close(f);
    for (i = 0; i < 4; i++) {
        CHECK_EQ(find_begin_links(&s, "/home/x/cards.grf", want[i].pos,
                                  roots, 2), GE_OK);
        for (n = 0; (rc = find_next(s, 1000, &h)) != GE_EOF; )
            n += rc == GE_OK;
        find_end(s);
        CHECK_EQ(n, want[i].n);
    }
    os_remove("a/l1.txt");
    os_remove("a/l2.txt");
}

static u8 whole[32000];

/* The index cut off or changed anywhere: a search finds the same. */
static void test_damage(void)
{
    static u8 bad[32000];
    OsFile f;
    i32 size;
    u16 n, at;
    int i;

    /* A small one, so that it can be read at once. */
    for (i = 20; i < FILES + 20; i++) {
        char path[GUS_PATH_MAX];

        path_of(path, i);
        os_remove(path);
    }
    CHECK_EQ(build(1, 0), GE_EOF);
    f = os_open(IX, OS_RD);
    size = os_seek(f, 0, OS_SEEK_END);
    CHECK(size > 0 && size < (i32)sizeof whole);
    os_seek(f, 0, OS_SEEK_SET);
    n = (u16)os_read(f, whole, (u16)size);
    os_close(f);
    for (i = 0; i < 150; i++) {
        memcpy(bad, whole, n);
        at = rnd(n);
        if (i & 1)
            bad[at] ^= (u8)(1 << rnd(8));
        f = os_open(IX, OS_WR | OS_CREATE | OS_TRUNC);
        os_write(f, bad, i & 1 ? n : at);
        os_close(f);
        compare(2);
        if (i % 10 == 1) {
            CHECK_EQ(build(0, 0), GE_EOF);
            compare(3);
        }
    }
    CHECK_EQ(build(1, 0), GE_EOF);
}

/* The machine stops after any step: the old index or the new one is there. */
static void test_power(void)
{
    int k, rc = GE_BUSY;

    CHECK_EQ(build(1, 0), GE_EOF);
    for (k = 1; rc == GE_BUSY && k < 3000; k += 1 + k / 8) {
        make(rnd(20), 50);
        rc = build(0, k);
        CHECK(rc == GE_BUSY || rc == GE_EOF);
        CHECK(find_index_time(NULL) != 0);
        compare(2);
    }
    CHECK_EQ(rc, GE_EOF);
    /* What such a stop leaves is no obstacle. */
    make(300, 50);
    rc = os_rename("a/sub/f300.txt", "ix/files.tmp");
    (void)rc;
    os_mkdir("ix/x");
    CHECK_EQ(build(0, 0), GE_EOF);
    compare(5);
}

static void test_lock(void)
{
    FindIndexer *x, *y;

    CHECK_EQ(find_index_begin(&x, IX, roots, 2, 0), GE_OK);
#ifdef CAN_DATE
    CHECK_EQ(find_index_begin(&y, IX, roots, 2, 0), GE_LOCKED);
#else
    y = NULL;
    (void)y;
#endif
    find_index_end(x);
    CHECK_EQ(build(0, 0), GE_EOF);
}

/* An index made where the directories have other names. */
static void test_elsewhere(void)
{
    char dirs[2 * GUS_PATH_MAX];

    CHECK_EQ(build(1, 0), GE_EOF);
    os_rename("a", "c");
    gus_strlcpy(dir[0] + strlen(dir[0]) - 1, "c", 2);
    gus_fmt(dirs, sizeof dirs, "%s;%s", dir[0], dir[1]);
    find_index_set(IX, NULL);
    compare(20);
    spared = 0;
    find_index_set(IX, dirs);
    compare(20);
#ifdef CAN_DATE
    CHECK(spared > 50);
#endif
}

static void test_dump(void)
{
    static u8 buf[30000];
    IoWr w;

    io_wr_mem(&w, buf, sizeof buf - 1);
    CHECK_EQ(find_index_dump(IX, &w), GE_OK);
    CHECK(strstr((const char *)buf, "\nfile 1 dir 0 flags ") != NULL);
    CHECK(strstr((const char *)buf, "\nta ") != NULL);
}

int main(int argc, char **argv)
{
    int i;

    os_init(argc, argv);
    CHECK_EQ(mem_init(260000UL, 200000UL, 0), GE_OK);
    CHECK_EQ(os_getcwd(here, sizeof here), GE_OK);
    os_mkdir("a");
    os_mkdir("a/sub");
    os_mkdir("b");
    os_mkdir("ix");
    for (i = 0; i < 2; i++) {
        os_path_join(dir[i], sizeof dir[i], here, i ? "b" : "a");
        roots[i] = dir[i];
    }
    GT_RUN(test_same);
    GT_RUN(test_links);
    GT_RUN(test_damage);
    GT_RUN(test_power);
    GT_RUN(test_lock);
    GT_RUN(test_elsewhere);
    GT_RUN(test_dump);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ(mem_locks(), 0);
    find_index_set(NULL, NULL);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
