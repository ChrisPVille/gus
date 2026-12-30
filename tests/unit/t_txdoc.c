/* t_txdoc.c -- styles, properties, line breaking and words. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gustext.h"
#include "gtest.h"

static void test_styles(void)
{
    TxDoc *d;
    char name[20];
    int i;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    CHECK_EQ(tx_style_count(d), TXS_USER);
    CHECK_STR(tx_style_name(d, TXS_P), "p");
    CHECK_STR(tx_style_name(d, TXS_OL3), "ol3");
    CHECK_STR(tx_style_name(d, TXS_CAPTION), "caption");
    CHECK_STR(tx_style_name(d, TXS_TH), "th");
    CHECK(tx_style_name(d, TXS_USER) == NULL);
    CHECK(tx_style_name(d, -1) == NULL);
    CHECK_EQ(tx_style_id(d, "quote", 0), TXS_QUOTE);
    CHECK_EQ(tx_style_id(d, "Quote", 0), GE_NOTFOUND);
    CHECK_EQ(tx_style_id(d, "Quote", 1), GE_RANGE);
    CHECK_EQ(tx_style_id(d, "", 1), GE_RANGE);
    CHECK_EQ(tx_style_id(d, "a-name_of-16-chr", 1), GE_RANGE);
    CHECK_EQ(tx_style_id(d, "a-name_of-15-ch", 1), TXS_USER);
    CHECK_EQ(tx_style_id(d, "a-name_of-15-ch", 1), TXS_USER);
    CHECK_STR(tx_style_name(d, TXS_USER), "a-name_of-15-ch");
    for (i = TXS_USER + 1; i < TXS_MAX; i++) {
        gus_fmt(name, sizeof name, "s%d", i);
        CHECK_EQ(tx_style_id(d, name, 1), i);
    }
    CHECK_EQ(tx_style_id(d, "more", 1), GE_TOOBIG);
    CHECK_EQ(tx_style_id(d, "s50", 0), 50);
    CHECK_EQ(tx_style_count(d), TXS_MAX);
    tx_doc_free(d);
    tx_doc_free(NULL);
    CHECK_EQ(mem_used(), 0);
}

static void test_props(void)
{
    static char value[260];
    TxDoc *d;
    char key[20];
    u8 op[40];
    int i;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    CHECK_EQ(tx_prop_count(d), 0);
    CHECK(tx_prop_get(d, "title") == NULL);
    CHECK(tx_prop_key(d, 0) == NULL);
    CHECK_EQ(tx_prop_set(d, "title", "One"), GE_OK);
    CHECK_EQ(tx_prop_set(d, "page", ""), GE_OK);
    CHECK_EQ(tx_prop_set(d, "title", "Two"), GE_OK);
    CHECK_EQ(tx_prop_count(d), 2);
    CHECK_STR(tx_prop_key(d, 0), "title");
    CHECK_STR(tx_prop_value(d, 0), "Two");
    CHECK_STR(tx_prop_value(d, 1), "");
    CHECK(tx_prop_value(d, 2) == NULL);
    CHECK(tx_prop_value(d, -1) == NULL);
    CHECK_EQ(tx_prop_set(d, "Bad", "x"), GE_RANGE);
    CHECK_EQ(tx_prop_set(d, "sixteen-letters-", "x"), GE_RANGE);
    memset(value, 'v', 256);
    CHECK_EQ(tx_prop_set(d, "title", value), GE_TOOBIG);
    value[255] = '\0';
    CHECK_EQ(tx_prop_set(d, "title", value), GE_OK);
    CHECK_STR(tx_prop_get(d, "title"), value);
    CHECK_EQ(tx_prop_set(d, "title", NULL), GE_OK);
    CHECK_EQ(tx_prop_set(d, "none", NULL), GE_OK);
    CHECK(tx_prop_get(d, "title") == NULL);
    CHECK_STR(tx_prop_key(d, 0), "page");
    CHECK_EQ(tx_prop_count(d), 1);

    /* The table fills up; removed entries are used again. */
    for (i = 1; i < 64; i++) {
        gus_fmt(key, sizeof key, "k%d", i);
        CHECK_EQ(tx_prop_set(d, key, "v"), GE_OK);
    }
    CHECK_EQ(tx_prop_count(d), 64);
    CHECK_EQ(tx_prop_set(d, "k64", "v"), GE_TOOBIG);
    CHECK_EQ(tx_prop_set(d, "k63", "w"), GE_OK);
    i = tx_op_prop(op, sizeof op, "k64", "v");
    CHECK_EQ(tx_op_apply(d, op, (u16)i), GE_TOOBIG);
    CHECK_EQ(tx_prop_set(d, "k5", NULL), GE_OK);
    CHECK_EQ(tx_op_apply(d, op, (u16)i), GE_OK);
    CHECK_EQ(tx_prop_count(d), 64);
    CHECK_STR(tx_prop_key(d, 63), "k64");
    CHECK_STR(tx_prop_key(d, 0), "page");
    tx_doc_free(d);
    CHECK_EQ(mem_used(), 0);
}

static TxStore *t;

/* Makes the text consist of s (which may hold marks) and the final mark. */
static void set_text(const char *s)
{
    u16 k;

    tx_delete(t, 0, tx_len(t) - 1);
    while (*s != '\0') {
        k = (u16)(*s == '\n' ? 1 : strcspn(s, "\n"));
        CHECK_EQ(tx_insert(t, tx_len(t) - 1, (const u8 *)s, k, 0), GE_OK);
        s += k;
    }
}

/* Breaks the paragraph at `from` and compares line starts and cells with
 * want: pairs, the last start being the one after the paragraph. */
static void lines(u32 from, u16 first, u16 width, const u16 *want, int n)
{
    u16 cells;
    int i;

    for (i = 0; i < n; i++, want += 2) {
        from = tx_wrap_line(t, from, first, width, &cells);
        CHECK_EQ(from, want[0]);
        CHECK_EQ(cells, want[1]);
    }
}

#ifdef GUS_HOST
static u16 asked;

static int not_long(u16 permille)
{
    CHECK(permille <= 1000);
    return ++asked == 3 ? GE_CANCEL : GE_OK;
}
#endif

#ifdef GUS_HOST
#define MEMORY 2000000UL
#define COPIED 170000UL         /* more chunks than a directory page has */
#else
#define MEMORY 60000UL
#define COPIED 8000UL
#endif

/* A copy is the same document, and one of its own. */
static void test_copy(void)
{
    static const char word[] = "a word and more of them ";
    TxDoc *d, *c;
    TxComment cm;
    u8 op[80];
    MemH hog[250];
    u32 sum, used, len;
    u16 i, n;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    CHECK_EQ(tx_style_id(d, "mine", 1), TXS_USER);
    CHECK_EQ(tx_prop_set(d, "title", "One"), GE_OK);
    CHECK_EQ(tx_prop_set(d, "gone", "x"), GE_OK);
    CHECK_EQ(tx_prop_set(d, "gone", NULL), GE_OK);
    for (i = 0; tx_len(d->text) < COPIED && gt_fails == 0; i++) {
        CHECK_EQ(tx_insert(d->text, tx_len(d->text) / 3, (const u8 *)word, 24,
                           (u16)(i & 7)), GE_OK);
        if (i % 9 == 0)
            CHECK_EQ(tx_insert(d->text, tx_len(d->text) / 2,
                               (const u8 *)"\n", 1, TXS_USER), GE_OK);
    }
    memset(&cm, 0, sizeof cm);
    cm.author = "Ann";
    cm.text = "";
    for (cm.id = 1; cm.id < 4; cm.id++) {
        cm.flags = (u8)(cm.id == 2 ? 0 : TXC_INS);  /* 2 is a comment */
        cm.from = 100UL * cm.id;
        cm.to = cm.from + 5;
        CHECK_EQ(tx_op_apply(d, op, tx_op_cmt(op, sizeof op, &cm)), GE_OK);
    }
    sum = tx_checksum(d->text);
    len = tx_len(d->text);
    used = mem_used();
#ifdef GUS_HOST
    asked = 0;
    CHECK_EQ(tx_doc_copy(&c, d, not_long), GE_CANCEL);
    CHECK(c == NULL);
#endif
    CHECK_EQ(mem_used(), used);
    /* Too little memory for all of it. */
    for (n = 0; n < GUS_COUNT(hog) && mem_avail() > COPIED - COPIED / 4; n++)
        hog[n] = mem_alloc(8000);
    CHECK_EQ(tx_doc_copy(&c, d, NULL), GE_NOMEM);
    while (n > 0)
        mem_free(hog[--n]);
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(tx_doc_copy(&c, d, NULL), GE_OK);
    if (c == NULL)
        return;
    CHECK_EQ(tx_check(c->text), GE_OK);
    CHECK_EQ(tx_checksum(c->text), sum);
    CHECK_EQ(tx_para_count(c->text), tx_para_count(d->text));
    CHECK_STR(tx_style_name(c, TXS_USER), "mine");
    CHECK_EQ(tx_prop_count(c), 1);
    CHECK_STR(tx_prop_get(c, "title"), "One");
    CHECK_EQ(tx_cmt_count(c), 2);
    CHECK_EQ(tx_cmt_get(c, 1, &cm), GE_OK);
    CHECK_EQ(cm.id, 3);
    CHECK_STR(cm.author, "Ann");
    /* Changes of one do not show in the other. */
    CHECK_EQ(tx_delete(c->text, 1000, 5000), GE_OK);
    CHECK_EQ(tx_insert(c->text, 0, (const u8 *)word, 24, 0), GE_OK);
    CHECK_EQ(tx_checksum(d->text), sum);
    CHECK_EQ(tx_delete(d->text, len / 2, 3000), GE_OK);
    CHECK_EQ(tx_check(d->text), GE_OK);
    tx_doc_free(d);
    CHECK_EQ(tx_check(c->text), GE_OK);
    CHECK_EQ(tx_cmt_get(c, 0, &cm), GE_OK);
    CHECK_STR(cm.author, "Ann");
    tx_doc_free(c);
    CHECK_EQ(mem_used(), 0);
}

static void test_wrap(void)
{
    static const u16 empty[] = { 1, 0 };
    static const u16 simple[] = { 8, 7, 15, 6, 18, 2 };
    static const u16 narrow[] = { 4, 3, 12, 7, 18, 5 };
    static const u16 longw[] = { 3, 2, 8, 5, 13, 5, 16, 2 };
    static const u16 spaces[] = { 9, 3, 13, 3 };
    static const u16 lead[] = { 6, 5 };
    static const u16 tabs[] = { 2, 1, 6, 11 };
    static const u16 tabs2[] = { 6, 11 };
    static const u16 exact[] = { 6, 5, 11, 4 };
    u16 cells;

    CHECK_EQ(tx_new(&t), GE_OK);
    lines(0, 10, 10, empty, 1);
    CHECK_EQ(tx_wrap_line(t, 1, 10, 10, &cells), 1);        /* past the end */
    set_text("the cat sat on it");
    lines(0, 9, 7, simple, 3);
    lines(0, 5, 9, narrow, 3);
    set_text("ab cdefghijklmn");                /* a word of 12 */
    lines(0, 5, 5, longw, 4);
    set_text("abc      def");                   /* blanks hang over */
    lines(0, 5, 5, spaces, 2);
    set_text("  abc");
    lines(0, 5, 5, lead, 1);
    set_text("a\tbcd");                         /* tab to cell 8 */
    lines(0, 8, 20, tabs, 1);
    lines(0, 11, 5, tabs2, 1);
    set_text("abcde fghi");                     /* exactly full */
    lines(0, 5, 5, exact, 2);
    set_text("first\nabc defg");                /* second paragraph */
    CHECK_EQ(tx_wrap_line(t, 6, 5, 9, &cells), 10);
    CHECK_EQ(cells, 3);
    CHECK_EQ(tx_wrap_line(t, 10, 2, 9, &cells), 15);
    CHECK_EQ(cells, 4);
    set_text("abc");                            /* a silly width still ends */
    CHECK_EQ(tx_wrap_line(t, 0, 0, 0, &cells), 1);
    CHECK_EQ(cells, 1);
    CHECK_EQ(mem_locks(), 0);
    tx_free(t);
}

/* Lines of a long paragraph cover it without gaps and are never too wide. */
static void test_wrap_long(void)
{
    u8 word[12];
    u32 pos, next, seed = 7;
    u16 i, n, cells;

    CHECK_EQ(tx_new(&t), GE_OK);
    for (i = 0; i < 500; i++) {
        seed = seed * 1103515245UL + 12345;
        n = (u16)(1 + (u16)(seed >> 16) % 10);
        memset(word, 'a' + (i & 15), n);
        word[n] = ' ';
        CHECK_EQ(tx_insert(t, tx_len(t) - 1, word, (u16)(n + 1), i & 1),
                 GE_OK);
    }
    for (pos = 0; pos < tx_len(t); pos = next) {
        next = tx_wrap_line(t, pos, 40, 60, &cells);
        CHECK(next > pos && cells <= (pos == 0 ? 40 : 60));
        CHECK(cells > (next == tx_len(t) ? 0 : pos == 0 ? 29 : 49));
        if (pos > 0)
            CHECK_EQ(tx_char(t, pos - 1), ' ');
        if (next <= pos)
            break;
    }
    CHECK_EQ(pos, tx_len(t));
    /* A line longer than what is read at a time. */
    next = tx_wrap_line(t, 0, 300, 300, &cells);
    CHECK(next > 280 && next <= 301 && cells == next - 1);
    CHECK_EQ(tx_char(t, next - 1), ' ');
    tx_free(t);
}

static void test_words(void)
{
    CHECK_EQ(tx_new(&t), GE_OK);
    CHECK_EQ(tx_word_start(t, 0), 0);
    CHECK_EQ(tx_word_next(t, 0), 0);
    /*        0123456789012345 6 78901234 */
    set_text("one  don't, (x)\n\n  last_1");
    CHECK_EQ(tx_word_start(t, 2), 0);
    CHECK_EQ(tx_word_start(t, 4), 0);
    CHECK_EQ(tx_word_start(t, 5), 5);
    CHECK_EQ(tx_word_start(t, 9), 5);
    CHECK_EQ(tx_word_start(t, 10), 10);
    CHECK_EQ(tx_word_start(t, 11), 10);
    CHECK_EQ(tx_word_start(t, 18), 14);         /* over paragraph marks */
    CHECK_EQ(tx_word_start(t, 24), 19);
    CHECK_EQ(tx_word_start(t, 99), 19);
    CHECK_EQ(tx_word_next(t, 0), 5);
    CHECK_EQ(tx_word_next(t, 3), 5);
    CHECK_EQ(tx_word_next(t, 5), 10);
    CHECK_EQ(tx_word_next(t, 10), 12);
    CHECK_EQ(tx_word_next(t, 12), 13);
    CHECK_EQ(tx_word_next(t, 14), 19);
    CHECK_EQ(tx_word_next(t, 20), 25);          /* the final mark */
    CHECK_EQ(tx_word_next(t, 99), 25);
    set_text("   x");
    CHECK_EQ(tx_word_start(t, 2), 0);
    /* Words longer than what is read at a time. */
    set_text("a 1234567890123456789012345678901234567890123456789 b");
    CHECK_EQ(tx_word_start(t, 50), 2);
    CHECK_EQ(tx_word_next(t, 2), 52);
    tx_free(t);
    CHECK_EQ(mem_used(), 0);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(MEMORY, MEMORY, 0), GE_OK);
    GT_RUN(test_styles);
    GT_RUN(test_props);
    GT_RUN(test_copy);
    GT_RUN(test_wrap);
    GT_RUN(test_wrap_long);
    GT_RUN(test_words);
    mem_shutdown();
    return GT_END();
}
