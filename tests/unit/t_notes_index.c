/* t_notes_index.c -- what the list knows of the notes: reading them, order,
 * filter, links, and the cache file: that it is used, and what happens when
 * it is old, damaged or gone. */
#include "gus.h"
#include "gtest.h"
#include "t_notes.h"

static NtBook book;
static NtInfo info;

static const char *cache_name(void)
{
    return os_names_83() ? "INDEX.DAT" : ".index";
}

static void open_book(int sort)
{
    CHECK_EQ(nt_book_open(&book, tn_dir, sort), GE_OK);
    nt_book_finish(&book);
}

/* Until the cache is written as well. */
static void run(void)
{
    int i = 0;

    while (nt_book_slice(&book, 5) & NT_MORE)
        CHECK(++i < 2000);
}

static void test_scan(void)
{
    static u8 buf[NT_BUF];

    tn_note("a.gw", "%gus write 1\n%tags home shop\n%pin 1\n"
            "@h1 The \\b{first} line\n@p See [[Other One]] and\n"
            "[[ third ]] or [[other one]], not [[]] or [[broken\n@p ]]\n");
    CHECK_EQ(nt_scan(tn_path("a.gw"), &info, buf), GE_OK);
    CHECK_STR(info.title, "The first line");
    CHECK_STR(info.tags, "home shop");
    CHECK_EQ(info.flags & NTF_PIN, NTF_PIN);
    CHECK_EQ(info.nlink, 2);
    CHECK(info.link[0] == nt_hash("OTHER ONE"));
    CHECK(info.link[1] == nt_hash("Third"));
    tn_note("b.gw", "%gus write 1\n@p\n@p\n@p Later\n");
    CHECK_EQ(nt_scan(tn_path("b.gw"), &info, buf), GE_OK);
    CHECK_STR(info.title, "Later");
    tn_note("c.gw", "");
    CHECK_EQ(nt_scan(tn_path("c.gw"), &info, buf), GE_OK);
    CHECK_STR(info.title, "");
    /* In UTF-8, and a link whose first letter is not ASCII. */
    tn_note("d.gw", "%gus write 1\n%charset utf-8\n%tags \xC3\xA9t\xC3\xA9\n"
            "@p Caf\xC3\xA9 5 \xE2\x82\xAC\n@p [[\xC3\x89t\xC3\xA9]]\n");
    CHECK_EQ(nt_scan(tn_path("d.gw"), &info, buf), GE_OK);
    CHECK_STR(info.title, "Caf\xE9 5 \x80");
    CHECK_STR(info.tags, "\xE9t\xE9");
    CHECK_EQ(info.nlink, 1);
    CHECK(info.link[0] == nt_hash("\xC9t\xE9"));
    CHECK(nt_scan(tn_path("none.gw"), &info, buf) != GE_OK);
}

static void test_tags(void)
{
    char t[NT_TAGS];

    strcpy(t, " #home,  shop;home #x ");
    nt_clean_tags(t);
    CHECK_STR(t, "home shop x");
    strcpy(t, " , ");
    nt_clean_tags(t);
    CHECK_STR(t, "");
    strcpy(t, "a ab a abc AB");
    nt_clean_tags(t);
    CHECK_STR(t, "a ab abc");
}

static void test_create(void)
{
    char path[GUS_PATH_MAX];

    tn_clear();
    CHECK_EQ(nt_create(tn_dir, "Shopping List!", "milk\nbread\n\nmore",
                       "#home", path, sizeof path), GE_OK);
    CHECK_EQ(gus_stricmp(os_path_base(path), "shopping.gw"), 0);
    CHECK(strstr(tn_read(path), "%tags home") != NULL);
    CHECK(strstr(tn_read(path), "@h1 Shopping List!") != NULL);
    CHECK(strstr(tn_read(path), "milk") != NULL);
    CHECK_EQ(nt_create(tn_dir, "Shopping two", NULL, NULL, path,
                       sizeof path), GE_OK);
    CHECK_EQ(gus_stricmp(os_path_base(path), "shoppin2.gw"), 0);
    CHECK_EQ(nt_create(tn_dir, "!?", NULL, NULL, path, sizeof path), GE_OK);
    CHECK_EQ(gus_stricmp(os_path_base(path), "note.gw"), 0);
    open_book(NT_BY_TITLE);
    CHECK_STR(tn_titles(&book), "!?/Shopping List!/Shopping two");
    nt_book_close(&book);
}

static void set_up(void)
{
    tn_clear();
    tn_note("a.gw", "%gus write 1\n%tags red\n@h1 Apple\n@p to [[Cherry]]\n");
    tn_note("b.gw", "%gus write 1\n%tags red dark\n@h1 banana\n");
    tn_note("c.gw", "%gus write 1\n%pin 1\n@h1 Cherry\n@p [[apple]]\n");
    tn_note("d.gw", "%gus write 1\n@h1 Date\n@p [[cherry]] [[Fig]]\n");
    tn_note("other.txt", "not a note\n");
}

static void test_list(void)
{
    u16 id, row;

    set_up();
    open_book(NT_BY_TITLE);
    CHECK_STR(tn_titles(&book), "Cherry/Apple/banana/Date");
    nt_filter(&book, "re");
    run();
    CHECK_STR(tn_titles(&book), "Apple/banana");
    nt_filter(&book, "#da a");
    run();
    CHECK_STR(tn_titles(&book), "banana");
    nt_filter(&book, "#ark");
    run();
    CHECK_STR(tn_titles(&book), "");
    nt_filter(&book, "");
    CHECK_EQ(nt_id_titled(&book, "BANANA"), nt_id_of(&book, "b.gw"));
    CHECK_EQ(nt_id_titled(&book, "d"), nt_id_of(&book, "d.gw"));
    CHECK_EQ(nt_id_titled(&book, "x"), NT_NONE);
    /* Notes that link to Cherry: Apple and Date. */
    row = nt_linking(&book, nt_hash("Cherry"), 0, &id);
    CHECK_EQ(id, nt_id_of(&book, "a.gw"));
    row = nt_linking(&book, nt_hash("Cherry"), (u16)(row + 1), &id);
    CHECK_EQ(id, nt_id_of(&book, "d.gw"));
    CHECK_EQ(nt_linking(&book, nt_hash("Cherry"), (u16)(row + 1), &id),
             NT_NONE);
    nt_drop(&book, nt_id_of(&book, "a.gw"));
    CHECK_STR(tn_titles(&book), "Cherry/banana/Date");
    nt_book_close(&book);
}

/* The time of a file cannot be set, but that in a record can. */
static void test_dates(void)
{
    static const char names[4][2] = { "x", "y", "z", "w" };
    u16 i;

    tn_clear();
    open_book(NT_BY_DATE);
    memset(&info, 0, sizeof info);
    for (i = 0; i < 4; i++) {
        strcpy(info.name, names[i]);
        strcpy(info.title, names[i]);
        info.mtime = 1000 + 10 * (i % 3);
        CHECK(nt_put(&book, &info) != NT_NONE);
    }
    CHECK_STR(tn_titles(&book), "z/y/w/x");
    info.mtime = 5000;                      /* w is changed */
    nt_put(&book, &info);
    CHECK_STR(tn_titles(&book), "w/z/y/x");
    nt_sort(&book, NT_BY_TITLE);
    CHECK_STR(tn_titles(&book), "w/x/y/z");
    nt_book_close(&book);
}

/* A cache with a wrong title shows whether it was used. */
static void fake(const char *from, const char *to)
{
    static char text[900];
    char *p;

    strcpy(text, tn_read(tn_path(cache_name())));
    p = strstr(text, from);
    CHECK(p != NULL);
    if (p != NULL)
        memcpy(p, to, strlen(to));
    tn_note(cache_name(), text);
}

static void test_cache(void)
{
    set_up();
    CHECK_EQ(nt_book_open(&book, tn_dir, NT_BY_TITLE), GE_OK);
    run();
    nt_book_close(&book);
    CHECK(tn_has(cache_name(), "%gus notes-index 2"));
    CHECK(tn_has(cache_name(), "%end 4"));
    /* What has not changed is taken from there. */
    fake("Apple", "Appfe");
    open_book(NT_BY_TITLE);
    CHECK_STR(tn_titles(&book), "Cherry/Appfe/banana/Date");
    CHECK_EQ(book.dirty, 0);
    nt_book_close(&book);
    /* Changed, new and removed files are seen. */
    tn_note("a.gw", "%gus write 1\n@h1 Apricot, long\n");
    tn_note("e.gw", "%gus write 1\n@h1 Elder\n");
    os_remove(tn_path("b.gw"));
    CHECK_EQ(nt_book_open(&book, tn_dir, NT_BY_TITLE), GE_OK);
    run();
    CHECK_STR(tn_titles(&book), "Cherry/Apricot, long/Date/Elder");
    CHECK(tn_has(cache_name(), "Apricot"));
    CHECK(!tn_has(cache_name(), "banana"));
    /* The same while it is open. */
    os_remove(tn_path("e.gw"));
    nt_book_refresh(&book, 1);
    run();
    CHECK_STR(tn_titles(&book), "Cherry/Apricot, long/Date");
    nt_book_close(&book);
}

static void test_bad_cache(void)
{
    static const char *const bad[] = {
        "", "garbage\n", "%gus notes-index 3 title\nx\n",
        "%gus notes-index 2 title\na.gw\t1\n%end 1\n",
        "%gus notes-index 2 title\nc.gw\t99999999999\t1\t0\tT\t\t12\n",
        "%gus notes-index 2 title\n../a.gw\t5\t5\t0\tT\t\t\n%end 1\n",
        "%gus notes-index 2 title\na.gw\t5\t5\t0\tT\t\tzz\n%end 1\n"
    };
    u16 i;

    set_up();
    for (i = 0; i < GUS_COUNT(bad); i++) {
        tn_note(cache_name(), bad[i]);
        CHECK_EQ(nt_book_open(&book, tn_dir, NT_BY_TITLE), GE_OK);
        run();
        CHECK_STR(tn_titles(&book), "Cherry/Apple/banana/Date");
        nt_book_close(&book);
        CHECK(tn_has(cache_name(), "%end 4"));
    }
}

int main(int argc, char **argv)
{
    tn_main(argc, argv);
    tn_clear();
    GT_RUN(test_scan);
    GT_RUN(test_tags);
    GT_RUN(test_create);
    GT_RUN(test_list);
    GT_RUN(test_dates);
    GT_RUN(test_cache);
    GT_RUN(test_bad_cache);
    app_reset();
    tk_end();
    return GT_END();
}
