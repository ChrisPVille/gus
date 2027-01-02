/* t_spell.c -- the speller: the dictionary file, case rules, finding words
 * in text. */
#include "t_spell.h"

/* ---- every word of the list, and the gaps between them ---- */

static void each_word(void)
{
    static u8 buf[512];
    char line[48], gap[56], prev[48];
    IoRd in;
    OsFile f = os_open("spelltst.txt", OS_RD);
    SpWord w;
    u32 reads;
    u16 count = 0, blocks = 0;
    i16 n;
    int i, bad = 0;

    CHECK(f >= 0);
    spd_forget();
    io_rd_file(&in, f, buf, sizeof buf);
    prev[0] = '\0';
    while ((n = io_get_line(&in, line, sizeof line, NULL)) >= 0) {
        if (line[n - 1] == '!')
            line[--n] = '\0';
        count++;
        reads = spd_reads;
        if (!sp_prepare(&w, (u8 *)line, (u16)n) || spd_find(&w) != 1) {
            printf("not found: %s\n", line);
            bad++;
        }
        /* The words come in order, so a read means that a block starts
         * here: "<previous>'x" lies between the two blocks. */
#ifdef GUS_HOST
        i = 1;
#else
        i = spd_reads != reads || count % 8 == 0;
#endif
        blocks = (u16)(blocks + (spd_reads != reads));
        if (i && prev[0] != '\0') {
            gus_fmt(gap, sizeof gap, "%s'x", prev);
            if (strlen(gap) <= SP_WORD_MAX &&
                (!sp_prepare(&w, (u8 *)gap, (u16)strlen(gap)) ||
                 spd_find(&w) != 0)) {
                printf("found: %s\n", gap);
                bad++;
            }
        }
        strcpy(prev, line);
        for (i = 0; line[i] != '\0'; i++)
            line[i] = (char)gus_toupper(line[i]);
        if (count % 4 == 0 && !check(line)) {
            printf("not in capitals: %s\n", line);
            bad++;
        }
    }
    os_close(f);
    CHECK_EQ(bad, 0);
    CHECK(count > 3000);
    CHECK(blocks > 6);          /* more than the cache holds */
}

static void test_near_misses(void)
{
    static const char *const no[] = {
        "teh", "recieve", "wich", "thier", "beleive", "seperate", "aaaa",
        "a'a", "aardvar", "aardvarks'x", "zzz", "zygotez", "zz'z", "qqqq",
        "abracadabr", "abracadabraa", "internationa", "internationalx",
        "counterrevolutionariesq", "xx", "zq", "don'tt", "dont", "th'e",
        "compartmentalizatio",
        "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"
    };
    static const char *const yes[] = {
        "the", "aardvark", "zygote", "abracadabra", "international",
        "internationalizations", "electroencephalographs", "o'clock",
        "counterrevolutionaries", "darn", "don't"
    };
    u16 i;

    for (i = 0; i < GUS_COUNT(no); i++)
        if (check(no[i])) {
            printf("accepted: %s\n", no[i]);
            CHECK(0);
        }
    for (i = 0; i < GUS_COUNT(yes); i++)
        if (!check(yes[i])) {
            printf("rejected: %s\n", yes[i]);
            CHECK(0);
        }
}

static void test_case(void)
{
    CHECK(check("The"));
    CHECK(check("THE"));
    CHECK(!check("tHe"));
    CHECK(!check("thE"));
    CHECK(!check("THe"));
    CHECK(check("London"));
    CHECK(check("LONDON"));
    CHECK(!check("london"));
    CHECK(!check("LonDon"));
    CHECK(check("NASA"));
    CHECK(!check("Nasa"));
    CHECK(!check("nasa"));
    CHECK(check("McDonald"));
    CHECK(check("MCDONALD"));
    CHECK(!check("Mcdonald"));
    CHECK(!check("mcdonald"));
    CHECK(!check("McDOnald"));
    CHECK(check("eBay"));
    CHECK(check("EBAY"));
    CHECK(!check("EBay"));
    CHECK(!check("ebay"));
    CHECK(check("PhD"));
    CHECK(!check("Phd"));
    CHECK(check("O'Brien"));
    CHECK(!check("O'brien"));
    /* Again: now some come from the table of recent words. */
    CHECK(check("The"));
    CHECK(!check("tHe"));
    CHECK(!check("london"));
    CHECK(check("London"));
}

static void test_apostrophes(void)
{
    CHECK(check("don't"));
    CHECK(check("Don't"));
    CHECK(check("DON'T"));
    CHECK(check("I'm"));
    CHECK(!check("i'm"));
    CHECK(check("it's"));               /* the possessive rule */
    CHECK(check("bridge's"));
    CHECK(check("London's"));
    CHECK(check("LONDON'S"));
    CHECK(check("NASA's"));
    CHECK(!check("london's"));
    CHECK(!check("brigde's"));
    CHECK(!check("bridge't"));
    CHECK(check("x's"));
}

static void test_not_checked(void)
{
    CHECK(check(""));
    CHECK(check("q"));
    CHECK(check("Q"));
    CHECK(check("zx81"));
    CHECK(check("7zz"));
    CHECK(check("zz-zz"));
    CHECK(check("zz\xE9zz"));
    CHECK(check("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"));      /* 41 */
    CHECK(sp_check((const u8 *)"thexx", 3));
    CHECK(!sp_check((const u8 *)"thexx", 5));
}

/* ---- finding words ---- */

static void words_are(const char *text, const char *want)
{
    char got[160];
    u16 n = (u16)strlen(text), at = 0, start, len, k = 0;

    while (sp_next_word((const u8 *)text, n, at, &start, &len)) {
        CHECK(start >= at && len > 0 && start + len <= n);
        if (k > 0)
            got[k++] = ' ';
        memcpy(got + k, text + start, len);
        k = (u16)(k + len);
        at = (u16)(start + len);
    }
    got[k] = '\0';
    CHECK_STR(got, want);
}

static void test_next_word(void)
{
    static u8 big[2000];
    u16 s, n;

    words_are("", "");
    words_are(" ... 12 -- ", "");
    words_are("One two,three.", "One two three");
    words_are("well-known (old) \"quoted\" x", "well known old quoted x");
    words_are("don't 'quoted' dogs' rock'n'roll", "don't quoted dogs rock'n'roll");
    words_are("the 1960s a4 4th x86 B2B end", "the end");
    words_are("a snake_case name", "a name");
    words_are("write to joe.bloggs@example.com, today", "write to today");
    words_are("see http://www.x.org/a-b.html now", "see now");
    words_are("and/or either", "either");
    words_are("(see src/spell/x.c) or", "see or");
    words_are("a \\b{bold word}\\fn{note} b", "a bold word note b");
    words_are("caf\xE9 \xE9t\xE9 tea", "tea");
    /* A letter that no dictionary has: the word is not judged. */
    words_are("a {u+0141}ukasz Zd{u+0119}cie b", "a b");
    words_are("{u+fedc} {U+abcd} c", "U abcd c");
    words_are("end", "end");
    words_are("end'", "end");
    words_are("'", "");
    /* Starting inside a word skips the rest of it. */
    CHECK(sp_next_word((const u8 *)"hello world", 11, 2, &s, &n));
    CHECK_EQ(s, 6);
    CHECK_EQ(n, 5);
    CHECK(sp_next_word((const u8 *)"don't go", 8, 4, &s, &n));
    CHECK_EQ(s, 6);
    CHECK(sp_next_word((const u8 *)"hello world", 11, 5, &s, &n));
    CHECK_EQ(s, 6);
    CHECK(!sp_next_word((const u8 *)"hello", 5, 5, &s, &n));
    CHECK(!sp_next_word((const u8 *)"hello", 5, 9, &s, &n));
    memset(big, 'a', sizeof big);
    CHECK(sp_next_word(big, sizeof big, 0, &s, &n));
    CHECK_EQ(n, sizeof big);
    CHECK(sp_check(big, n));
}

/* ---- missing and damaged files ---- */

static u32 file_size(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK ? st.size : 0;
}

/* Makes bad.gsd: the test dictionary with one byte changed, or cut. */
static void damage(u32 at, int x, u32 size)
{
    OsFile f;
    u8 c;

    CHECK(copy_file("spelltst.gsd", "bad.gsd"));
    f = os_open("bad.gsd", OS_RDWR);
    CHECK(f >= 0);
    if (x != 0) {
        CHECK(os_seek(f, (i32)at, OS_SEEK_SET) >= 0);
        CHECK_EQ(os_read(f, &c, 1), 1);
        c = (u8)(c ^ x);
        CHECK(os_seek(f, (i32)at, OS_SEEK_SET) >= 0);
        CHECK_EQ(os_write(f, &c, 1), 1);
    }
    CHECK_EQ(os_truncate(f, size), GE_OK);
    CHECK_EQ(os_close(f), GE_OK);
}

static void refused(int want)
{
    u32 used = mem_used();

    CHECK_EQ(sp_open("bad"), want);
    CHECK(!sp_is_open());
    CHECK(check("zzxxqq"));
    CHECK_EQ(mem_used(), used);
}

static void test_missing(void)
{
    char out[2][SP_WORD_MAX + 1];

    sp_close();
    CHECK_EQ(sp_open("klingon"), GE_NOTFOUND);
    CHECK_EQ(sp_open(""), GE_NOTFOUND);
    CHECK_EQ(sp_open("a_very_long_language_name_indeed"), GE_NOTFOUND);
    CHECK(!sp_is_open());
    CHECK(check("zzxxqq"));         /* off: nothing is marked wrong */
    CHECK_EQ(sp_suggest((const u8 *)"teh", 3, out, 2), 0);
    CHECK_EQ(sp_add((const u8 *)"teh", 3), GE_NOTFOUND);
    CHECK_EQ(sp_ignore((const u8 *)"teh", 3), GE_NOTFOUND);
    sp_close();
}

static void test_damaged(void)
{
    static const u16 at[] = { 0, 3, 6, 8, 12, 13, 14, 16, 19, 32, 40 };
    u32 size = file_size("spelltst.gsd");
    u16 i;

    sp_close();
    CHECK_EQ(mem_used(), 0);
    for (i = 0; i < GUS_COUNT(at); i++) {
        damage(at[i], 0x41, size);
        refused(GE_FORMAT);
    }
    damage(4, 3, size);
    refused(GE_VERSION);
    damage(0, 0, size - 1);
    refused(GE_FORMAT);
    damage(0, 0, size - 1024);
    refused(GE_FORMAT);
    damage(0, 0, 100);
    refused(GE_FORMAT);
    damage(0, 0, 31);
    refused(GE_FORMAT);
    damage(0, 0, 0);
    refused(GE_FORMAT);
}

/* Blocks have no checksum of their own (reading them must be quick):
 * damage there must do no harm. */
static void test_damaged_blocks(void)
{
    static u8 b[1024];
    static const char *const words[] = {
        "the", "zygote", "zzzz", "aaaa", "international", "McDonald",
        "counterrevolutionaries", "bridge", "prexyz", "strng"
    };
    u32 size = file_size("spelltst.gsd"), seed = 1, at;
    u16 i, round, rounds = 6;
    OsFile f;
    int r = 0;
    char out[4][SP_WORD_MAX + 1];

#ifdef GUS_HOST
    rounds = 400;
#endif
    for (round = 0; round < rounds; round++) {
        damage(0, 0, size);
        f = os_open("bad.gsd", OS_RDWR);
        CHECK(f >= 0);
        /* From the second KB on: tables fit in the first two at most. */
        for (at = 2048; at < size; at += sizeof b) {
            CHECK(os_seek(f, (i32)at, OS_SEEK_SET) >= 0);
            CHECK_EQ(os_read(f, b, sizeof b), sizeof b);
            for (i = 0; i < sizeof b; i++) {
                seed = (seed << 7) - (seed << 2) + (seed >> 9) + 12345;
                if (round == 0)
                    b[i] = 0xFF;
                else if (round == 1)
                    b[i] = 0;
                else if ((seed >> 8 & 63) == 0 && (i > 20 || round % 3 == 0))
                    b[i] = (u8)(seed >> 16);
            }
            CHECK(os_seek(f, (i32)at, OS_SEEK_SET) >= 0);
            CHECK_EQ(os_write(f, b, sizeof b), sizeof b);
        }
        os_close(f);
        CHECK_EQ(sp_open("bad"), GE_OK);
        for (i = 0; i < GUS_COUNT(words); i++) {
            r = check(words[i]);
            CHECK(r == 0 || r == 1);
            if (round < 2)
                CHECK_EQ(r, 1);         /* unreadable: nothing is wrong */
        }
        if (round % 4 == 2)
            CHECK(sp_suggest((const u8 *)"strng", 5, out, 4) <= 4);
        CHECK_EQ(mem_check(), GE_OK);
        CHECK_EQ(mem_locks(), 0);
        sp_close();
    }
    CHECK_EQ(os_remove("bad.gsd"), GE_OK);
}

static void test_memory(void)
{
    MemH fill;

    sp_close();
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(sp_open("spelltst"), GE_OK);
    CHECK(mem_used() < 12000);
    sp_close();
    CHECK_EQ(mem_used(), 0);
    /* No room: refused, and works again later. */
    mem_shutdown();
    CHECK_EQ(mem_init(12000UL, 8000UL, 256), GE_OK);
    fill = mem_alloc((u16)(mem_largest() - 3000));
    CHECK_EQ(sp_open("spelltst"), GE_NOMEM);
    CHECK(!sp_is_open());
    mem_free(fill);
    CHECK_EQ(sp_open("spelltst"), GE_OK);
    CHECK(!check("teh"));
    sp_close();
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_check(), GE_OK);
}

int main(int argc, char **argv)
{
    if (!spell_setup(argc, argv))
        return 1;
    CHECK_EQ(sp_open("spelltst"), GE_OK);
    CHECK_EQ(sp_open("spelltst"), GE_OK);
    CHECK(sp_is_open());
    GT_RUN(each_word);
    GT_RUN(test_near_misses);
    GT_RUN(test_case);
    GT_RUN(test_apostrophes);
    GT_RUN(test_not_checked);
    GT_RUN(test_next_word);
    GT_RUN(test_missing);
    GT_RUN(test_damaged);
    GT_RUN(test_damaged_blocks);
    GT_RUN(test_memory);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
