/* t_maint.c -- gus dump, journal and migrate (src/maint): good files, damaged
 * ones, and files that an older version wrote (tests/data/old, made by the
 * program of commit 104438d). */
#include "gusmaint.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusdoc.h"
#include "guscore.h"
#include "gtest.h"

static const GusModule none = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const GusModule *const gus_modules[] = { &dump_module, &none };

static char text[24000];        /* what a command wrote */

static u16 slurp(const char *path, char *buf, u16 size)
{
    OsFile f = os_open(path, OS_RD);
    i16 n = 0;
    u16 at = 0;

    if (f >= 0) {
        while (at < size - 1U &&
               (n = os_read(f, buf + at, (u16)(size - 1 - at))) > 0)
            at = (u16)(at + n);
        os_close(f);
    }
    buf[at] = 0;
    return at;
}

static void spit(const char *path, const void *p, u16 n)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK_EQ(os_write(f, p, n), (i16)n);
    os_close(f);
}

/* The text of a dump; its status. */
static int dump(const char *path)
{
    IoWr w;
    int r;

    io_wr_mem(&w, (u8 *)text, sizeof text - 1);
    r = mt_dump(path, &w);
    text[w.len] = 0;
    return r;
}

/* No damage may do more than end the dump: each byte of the file wrong once. */
static void batter(const char *path, u16 step)
{
    static char orig[9000];
    const u16 n = slurp(path, orig, sizeof orig);
    IoWr w;
    u16 i;
    int same = 1;
    static char now[9000];

    for (i = 0; i < n; i = (u16)(i + step)) {
        orig[i] = (char)~orig[i];
        spit("bad.bin", orig, n);
        io_wr_mem(&w, (u8 *)text, sizeof text - 1);
        (void)mt_dump("bad.bin", &w);
        same &= slurp("bad.bin", now, sizeof now) == n &&
                memcmp(now, orig, n) == 0;
        orig[i] = (char)~orig[i];
    }
    for (i = 0; i < n; i = (u16)(i + 7 * step)) {
        spit("bad.bin", orig, i);
        io_wr_mem(&w, (u8 *)text, sizeof text - 1);
        (void)mt_dump("bad.bin", &w);
    }
    CHECK(same);
}

/* ================= journals ================= */

#ifdef GUS_FULL
/* A journal with three entries, made by hand from gj.md. */
static u16 make_journal(u8 *b)
{
    static const u8 one[] = { 1, 0, 0, 1, 0, 0, 3, 'A', 'n', 'n' };
    u16 n = 0, i, c;

    memcpy(b, "GUSJ\003\004test", 10);
    gus_put16(b + 10, gus_crc16(0xFFFF, b, 10));
    n = 12;
    memset(b + n, 0, 104);
    n += 104;
    for (i = 0; i < 3; i++) {
        gus_put16(b + n, sizeof one);
        memcpy(b + n + 2, one, sizeof one);
        c = gus_crc16(0xFFFF, b + n + 2, sizeof one);
        gus_put16(b + n + 2 + sizeof one, c);
        n = (u16)(n + 4 + sizeof one);
    }
    return n;
}

static void test_journal(void)
{
    static u8 b[400], after[400];
    char path[GUS_PATH_MAX];
    MtJournal j;
    u16 n = make_journal(b), good;

    spit("a.gw", "%gus write 1\n@p x\n", 18);
    CHECK_EQ(mt_journal("a.gw", 0, &j), GE_OK);
    CHECK_EQ(j.state, MT_J_NONE);
    CHECK_EQ(mt_journal("nothere.gw", 0, &j), GE_NOTFOUND);
    CHECK_EQ(os_path_sidecar(path, sizeof path, "a.gw", 'j'), GE_OK);
    spit(path, b, n);
    CHECK(mt_is_journal(path) && !mt_is_journal("a.gw"));
    CHECK_EQ(mt_journal("a.gw", 0, &j), GE_OK);
    CHECK(j.state == MT_J_GOOD || j.state == MT_J_WORK);
    CHECK_EQ(j.entries, 3);
    CHECK_EQ(mt_journal(path, 0, &j), GE_OK);
    CHECK_EQ(j.entries, 3);
    CHECK_EQ(dump(path), GE_OK);
    CHECK(strstr(text, "# journal, ") != NULL && strstr(text, "AUTHOR") != NULL &&
          strstr(text, "Ann") != NULL);
    batter(path, 1);

    /* a torn end: told, then cut off, and the copy is as it was */
    good = (u16)(n - 14);
    b[n - 3] ^= 0x40;
    spit(path, b, n);
    CHECK_EQ(mt_journal("a.gw", 0, &j), GE_OK);
    CHECK(j.state == MT_J_TAIL && j.entries == 2);
    CHECK_EQ(slurp(path, (char *)after, sizeof after), n);
    CHECK_EQ(mt_journal("a.gw", 1, &j), GE_OK);
    CHECK(j.state == MT_J_FIXED && j.entries == 2);
    CHECK_EQ(slurp(j.kept, (char *)after, sizeof after), n);
    CHECK(memcmp(after, b, n) == 0);
    CHECK_EQ(slurp(path, (char *)after, sizeof after), good);
    CHECK(memcmp(after, b, good) == 0);
    CHECK_EQ(mt_journal("a.gw", 1, &j), GE_OK);
    CHECK(j.state == MT_J_GOOD || j.state == MT_J_WORK);
    os_remove(j.kept);

    /* no journal at all: never touched */
    b[1] = 'X';
    spit(path, b, n);
    CHECK_EQ(mt_journal("a.gw", 1, &j), GE_OK);
    CHECK_EQ(j.state, MT_J_HEAD);
    CHECK_EQ(slurp(path, (char *)after, sizeof after), n);
    CHECK(memcmp(after, b, n) == 0);
    os_remove(path);
}
#endif

/* ================= dumps ================= */

static void test_help(void)
{
    static u8 b[120];

    memcpy(b, "GUSHLP2\n\0\1\0\0\0\0", 14);
    memcpy(b + 14, "contents", 9);
    gus_put32(b + 46, 52);
    gus_put16(b + 50, 11);
    memcpy(b + 52, "Title\nText.", 11);
    spit("a.hlp", b, 63);
    CHECK_EQ(dump("a.hlp"), GE_OK);
    CHECK(strstr(text, "@topic contents at=52 len=11") != NULL &&
          strstr(text, "Title\nText.") != NULL);
    batter("a.hlp", 1);
    spit("a.hlp", b, 40);
    CHECK_EQ(dump("a.hlp"), GE_FORMAT);
    spit("some.txt", "Hello,\001 world.\n1234", 20);
    CHECK_EQ(dump("some.txt"), GE_OK);
    CHECK(strstr(text, "00000010  32 33 34 ") != NULL);
    CHECK(strstr(text, "Hello,. world..") != NULL);
    CHECK_EQ(dump("nothere"), GE_NOTFOUND);
}

/* A dictionary of one block, by gsd.md: bridge, kB (not suggested), London. */
static void test_dict(void)
{
    static u8 b[2048];
    u8 *p = b + 1024 + 5;
    u32 crc;

    memset(b, 0, sizeof b);
    memcpy(b, "GSD\032\001\000", 6);
    gus_put16(b + 6, 1024);
    gus_put32(b + 8, 3);
    gus_put16(b + 12, 1);
    gus_put16(b + 14, 1);
    memcpy(b + 32, "bri", 3);
    memcpy(p, "\004\200dge", 5);
    p += 5;
    memcpy(p, "\004kb\007\001", 5);
    p += 5;
    memcpy(p, "\007london\001", 8);
    p += 8;
    gus_put16(b + 1024, (u16)(p - (b + 1024)));
    b[1026] = 1;
    gus_put16(b + 1027, 5);
    crc = gus_crc32(0, b, 16);
    gus_put32(b + 16, gus_crc32(crc, b + 32, 16));
    gus_put32(b + 20, gus_crc32(0, b + 1024, 1024));
    spit("a.gsd", b, 2048);
    CHECK_EQ(dump("a.gsd"), GE_OK);
    CHECK(strstr(text, "words 3, blocks 1, codes 1") != NULL);
    CHECK(strstr(text, "bridge") != NULL && strstr(text, "kB!") != NULL &&
          strstr(text, "London") != NULL && strstr(text, "WRONG") == NULL);
    batter("a.gsd", 5);
    b[1040] ^= 1;
    spit("a.gsd", b, 2048);
    CHECK_EQ(dump("a.gsd"), GE_FORMAT);
    CHECK(strstr(text, "WRONG CHECKSUM of the blocks") != NULL);
}

static void sum_at(u8 *b, u16 at, u16 n, u8 *to)
{
    GusSum s;
    u32 v[2];
    int i, k;

    gus_sum_begin(&s);
    gus_sum_add(&s, b + at, n);
    gus_sum_end(&s);
    v[0] = s.a;
    v[1] = s.b;
    for (k = 0; k < 2; k++)
        for (i = 0; i < 4; i++)         /* big-endian, whoever tests */
            to[4 * k + i] = (u8)(v[k] >> (24 - 8 * i));
}

static void test_index(void)
{
    static u8 b[400];

    memset(b, 0, sizeof b);
    memcpy(b, "GUSGRI\r\n\0\1\0\2", 12);
    gus_put32(b + 12, 77);
    gus_put32(b + 24, 9);
    b[30] = 1;
    b[32] = 1;                          /* the ids */
    b[33] = 2;
    gus_put32(b + 44, 320);
    gus_put32(b + 48, 4);
    gus_put16(b + 320, 5);
    gus_put16(b + 322, 8);
    sum_at(b, 320, 4, b + 52);
    sum_at(b, 0, 312, b + 312);
    spit("a.gi", b, 324);
    CHECK_EQ(dump("a.gi"), GE_OK);
    CHECK(strstr(text, "records 2 of a file of 77 bytes") != NULL &&
          strstr(text, "part ID size=2 at=320 len=4  ok") != NULL &&
          strstr(text, "  1 8") != NULL);
    batter("a.gi", 1);
    b[323] = 7;
    spit("a.gi", b, 324);
    CHECK_EQ(dump("a.gi"), GE_FORMAT);
    CHECK(strstr(text, "WRONG CHECKSUM") != NULL);
}

/* ================= versions ================= */

/* The files of tests/data/old, which the other machines do not see. */
static const char *const old_calc[] = {
    "%gus calc 1",
    "%rev 0",
    "%code 33194",
    "%sheet 0 Sheet1",
    "A1\t\"Item",
    "B1\t\"Q1",
    "C1\t\"Q2",
    "D1\t\"Sum",
    "A2\t\"Pumps",
    "B2\t12",
    "C2\t30",
    "D2\t=B2+C2\t\t42\t1=92c09440000?>440000?\?13",
    "A3\t\"Valves",
    "B3\t7.5\t\t\t016=n401>000000000000",
    "C3\t2",
    "D3\t=B3+C3\t\t\t0>;=n4023000000000000c09440000?>440000?\?13",
    "A4\t\"Total",
    "B4\t=SUM(B2:B3)\t\t\t2>49n4033800000000000c0:601?\?>001?\??000;6"
    "801",
    "C4\t=SUM(C2:C3)\t\t32\t5<?:c0:601?\?>001?\??000;6801",
    "D4\t=SUM(D2:D3)\t\t\t2>91n4049<00000000000c0:601?\?>001?\??000;6"
    "801",
    "%check 36305",
    NULL
};
static const char *const old_cards[] = {
    "%gus rec 1",
    "%schema cards",
    "%sort name given",
    "%field name text:18 Last name",
    "%field given text:14 First name",
    "%field org text:20 Company",
    "%field title text Job title",
    "%field phone text:14 Phone",
    "%field home text:14 Home phone",
    "%field mobile text:14 Mobile",
    "%field fax text:14 Fax",
    "%field email text:24 E-mail",
    "%field web text Web page",
    "%field street text Street",
    "%field city text:14 City",
    "%field region text State",
    "%field postcode text:9 Postcode",
    "%field country text Country",
    "%field bday date Birthday",
    "%field cat tags:14 Categories",
    "%field note memo Notes",
    "%next 3",
    "%rev 2",
    "@1\tBabbage\tCharles\t\t\t555-0101\t\t\t\t\t\t\t\t\t\t\t\t\tOwes"
    " me a machine.\\nAsk again.",
    "@2\tLovelace\tAda",
    NULL
};

#ifdef GUS_FULL
static void fetch(const char *name, const char *const *lines)
{
    static char b[4000], real[4000];
    char from[GUS_PATH_MAX];
    const char *top = os_getenv("GUS_TOP");

    for (b[0] = 0; *lines != NULL; lines++) {
        gus_strlcat(b, *lines, sizeof b);
        gus_strlcat(b, "\n", sizeof b);
    }
    spit(name, b, (u16)strlen(b));
    if (top == NULL)
        return;
    gus_fmt(from, sizeof from, "%s/tests/data/old/%s", top, name);
    if (slurp(from, real, sizeof real) > 0)
        CHECK_STR(b, real);
}

static void test_migrate(void)
{
    static char was[4000], is[4000], old[4000];
    char kept[GUS_PATH_MAX];
    const char *kind = "", *p, *q;
    int major;
    u16 n;

    fetch("budget.gc", old_calc);
    slurp("budget.gc", was, sizeof was);
    CHECK_EQ(mt_version("budget.gc", &kind, &major), MT_V_OLD);
    CHECK_STR(kind, "calc");
    CHECK_EQ(mt_migrate("budget.gc", kept, sizeof kept), GE_OK);
    CHECK(gus_stricmp(kept, "budget.gc1") == 0);
    slurp(kept, old, sizeof old);
    CHECK_STR(old, was);
    slurp("budget.gc", is, sizeof is);
    CHECK(strstr(is, "\nD2\t=B2+C2\t\t42\n") != NULL);
    CHECK(strstr(is, "\nB3\t7.5\t\t\n") != NULL);
    CHECK(strstr(is, "%check 36305\n") != NULL && strstr(is, "440000") == NULL);
    CHECK_EQ(mt_version("budget.gc", &kind, &major), MT_V_NOW);
    CHECK_EQ(mt_migrate("budget.gc", kept, sizeof kept), GE_UNSUPPORTED);

    fetch("book.grf", old_cards);
    n = slurp("book.grf", was, sizeof was);
    CHECK_EQ(mt_version("book.grf", &kind, &major), MT_V_OLD);
    CHECK_EQ(mt_migrate("book.grf", kept, sizeof kept), GE_OK);
    CHECK(gus_stricmp(kept, "book.gr1") == 0);
    CHECK_EQ(slurp("book.grf", is, sizeof is), n + 30);
    p = strstr(is, "%field anniv date Anniversary\n");
    q = strstr(is, "%field note");
    CHECK(p != NULL && q != NULL && q < p);
    if (p != NULL)                      /* the rest is as it was */
        CHECK(memcmp(is, was, (size_t)(p - is)) == 0 &&
              strcmp(p + 30, was + (p - is)) == 0);
    CHECK_EQ(mt_version("book.grf", &kind, &major), MT_V_NOW);

    /* CR LF stays, and a line longer than a piece */
    memset(is, 'x', 1500);
    is[1500] = 0;
    n = gus_fmt(was, sizeof was, "%%gus calc 1\r\nA1\t\"");
    gus_strlcat(was, is, sizeof was);
    gus_strlcat(was, "\t\t\t2>4\r\nA2\t5\r\n", sizeof was);
    spit("long.gc", was, (u16)strlen(was));
    CHECK_EQ(mt_migrate("long.gc", kept, sizeof kept), GE_OK);
    CHECK_EQ(slurp("long.gc", old, sizeof old), n + 1500 + 4 + 6);
    CHECK_STR(old + n + 1500, "\t\t\r\nA2\t5\r\n");

    spit("new.gw", "%gus write 2\n@p x\n", 18);
    CHECK_EQ(mt_version("new.gw", &kind, &major), MT_V_NEWER);
    CHECK_EQ(mt_migrate("new.gw", kept, sizeof kept), GE_VERSION);
    spit("cal.grf", "%gus rec 1\n%schema cal\n%field a text A\n@1\tx\n", 45);
    CHECK_EQ(mt_version("cal.grf", &kind, &major), MT_V_NOW);
    spit("other.gc", "Hello\n", 6);
    CHECK_EQ(mt_version("other.gc", &kind, &major), MT_V_OTHER);
    CHECK_EQ(mt_version("some.txt", &kind, &major), MT_V_OTHER);
}

static int count(void *ctx, const char *path)
{
    (void)path;
    ++*(int *)ctx;
    return GE_OK;
}

static int run(const GusModule *m, const char *a, const char *b, const char *c)
{
    static char args[4][40];
    char *argv[5];
    int n = 1;

    gus_strlcpy(args[0], m->name, 40);
    argv[0] = args[0];
    if (a != NULL)
        argv[n++] = (gus_strlcpy(args[1], a, 40), args[1]);
    if (b != NULL)
        argv[n++] = (gus_strlcpy(args[2], b, 40), args[2]);
    if (c != NULL)
        argv[n++] = (gus_strlcpy(args[3], c, 40), args[3]);
    argv[n] = NULL;
    return m->batch(n, argv);
}

static void test_tree(void)
{
    int n = 0;

    os_mkdir("tree");
    os_mkdir("tree/sub");
    spit("tree/a.gw", "%gus write 1\n", 13);
    spit("tree/sub/b.gc", "%gus calc 1\nA1\t1\t\t\tx\n", 21);
    spit("tree/sub/c.txt", "c\n", 2);
    CHECK_EQ(mt_walk("tree", count, &n), GE_OK);
    CHECK_EQ(n, 3);
    CHECK_EQ(run(&migrate_module, "tree", "--all", NULL), 0);
    CHECK_EQ(run(&migrate_module, "--write", "tree", NULL), 0);
    CHECK_EQ(slurp("tree/sub/b.gc", text, sizeof text), 19);
    CHECK_EQ(run(&journal_module, "tree", NULL, NULL), 0);
    CHECK_EQ(run(&journal_module, "nothere.gw", NULL, NULL), 1);
    CHECK_EQ(run(&journal_module, "--frobnicate", "tree", NULL), 1);
    CHECK_EQ(run(&dump_module, NULL, NULL, NULL), 1);
    CHECK_EQ(run(&dump_module, "--help", NULL, NULL), 0);
    CHECK_EQ(run(&dump_module, "a.hlp", NULL, NULL), 1);
}
#endif

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(150000UL, 100000UL, 0), GE_OK);
#ifdef GUS_FULL
    GT_RUN(test_journal);
#endif
    GT_RUN(test_help);
    GT_RUN(test_dict);
    GT_RUN(test_index);
#ifdef GUS_FULL
    GT_RUN(test_migrate);
    GT_RUN(test_tree);
#endif
    CHECK_EQ(mem_locks(), 0);
    mem_shutdown();
    return GT_END();
}
